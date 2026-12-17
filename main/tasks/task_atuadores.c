/*
 * task_atuadores - POTÊNCIA: motor (PWM no J5) e garra (relé K1)
 *
 * Prioridade 2, núcleo 1, período de 20 ms. Fica SUSPENSA com a chave DIP em OFF.
 *
 * Separação "pedido x execução": a task_jogo só escreve na struct o que QUER
 * (motor_pedido_pct e garra_fechada). Esta task decide COMO aplicar no hardware:
 *   1) MOTOR: rampa de 10 % a cada 20 ms (0 -> 100 % em 200 ms), sem pico de corrente;
 *   2) RELÉ : liga/desliga só quando o pedido muda;
 *   3) LIMITE DE USO: conta quanto tempo a garra ficou fechada no último minuto
 *      (proteção da bobina do relé). Passou de 9 s -> DESCANSO; só libera abaixo de 6,5 s.
 */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
#include "placa.h"

// Janela deslizante de 60 s: um vetor de 60 "baldes", um por segundo, cada um com
// quantos ms a garra ficou fechada naquele segundo. É um vetor CIRCULAR: quando chega
// ao fim, volta ao começo reaproveitando o balde mais velho.
typedef struct {
    uint16_t ms[USO_JANELA_S];   // ms de garra fechada em cada segundo
    int      atual;              // balde do segundo atual
    int64_t  segundo;            // segundo (desde o boot) do balde atual
} janela_uso_t;

// Avança a janela até o segundo atual: para cada segundo novo, anda um balde
// (o % 60 faz dar a volta) e esvazia esse balde, que era o mais velho.
static void janela_avancar(janela_uso_t *j, int64_t agora_s)
{
    if (agora_s - j->segundo >= USO_JANELA_S) {          // passou mais de 1 min: zera tudo
        memset(j->ms, 0, sizeof(j->ms));
        j->segundo = agora_s;
        return;
    }
    while (j->segundo < agora_s) {
        j->segundo++;
        j->atual = (j->atual + 1) % USO_JANELA_S;
        j->ms[j->atual] = 0;
    }
}

// Soma dos 60 baldes = tempo de garra fechada no último minuto
static uint32_t janela_soma(const janela_uso_t *j)
{
    uint32_t total = 0;
    for (int i = 0; i < USO_JANELA_S; i++) total += j->ms[i];
    return total;
}

// Quantos segundos faltam para liberar: simula o tempo passando, tirando os baldes
// do mais velho para o mais novo até o uso cair abaixo do alvo ("faltam 14 s" na tela)
static int janela_segundos_ate(const janela_uso_t *j, uint32_t uso, uint32_t alvo_ms)
{
    for (int k = 1; k <= USO_JANELA_S; k++) {
        uso -= j->ms[(j->atual + k) % USO_JANELA_S];     // atual+1 = o mais velho
        if (uso <= alvo_ms) return k;
    }
    return USO_JANELA_S;
}

// Rampa: anda "passo" na direção do alvo sem passar dele.
// Ex.: atual 0, alvo 70, passo 10 -> 10, 20, 30 ... 70 (uma vez a cada 20 ms)
static int aproximar(int atual, int alvo, int passo)
{
    if (atual < alvo) return atual + passo > alvo ? alvo : atual + passo;
    if (atual > alvo) return atual - passo < alvo ? alvo : atual - passo;
    return atual;
}

// Corpo da task: a cada 20 ms lê os pedidos, aplica no hardware e atualiza a struct
void task_atuadores(void *pvParameters)
{
    params_atuadores_t *params = (params_atuadores_t *)pvParameters;
    // A janela começa vazia no segundo atual; dt_ms mede o tempo entre duas voltas
    janela_uso_t janela = { .segundo = agora_ms() / 1000 };
    bool descanso = false;
    int64_t ultimo = agora_ms();

    TickType_t ultimo_acordar = xTaskGetTickCount();
    while (1) {
        int64_t agora = agora_ms();
        int64_t dt_ms = agora - ultimo;
        ultimo = agora;

        // Lê com o mutex o que o jogo PEDIU e como as saídas ESTÃO agora
        // (a rotina de desligamento pode ter zerado tudo enquanto a task estava suspensa)
        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        int  pedido_motor = sistema.motor_pedido_pct;
        bool pedido_garra = sistema.garra_fechada;
        int  motor        = sistema.motor_pct;
        bool rele         = sistema.rele_ligado;
        xSemaphoreGive(mutex_sistema);

        // 0) Se o relé está ligado, soma o tempo que passou no balde do segundo atual
        //    (no máximo 1000 ms por balde)
        janela_avancar(&janela, agora / 1000);
        if (rele) {
            uint32_t novo = janela.ms[janela.atual] + (uint32_t)dt_ms;
            janela.ms[janela.atual] = novo > 1000 ? 1000 : (uint16_t)novo;
        }

        // 1) Motor com rampa: chega ao valor pedido aos poucos (10 % por volta),
        //    evitando pico de corrente e tranco na mecânica
        motor = aproximar(motor, pedido_motor, params->passo_rampa_pct);
        motor_definir_pct(motor);

        // 2) Relé da garra: só mexe no pino quando o pedido muda
        if (pedido_garra != rele) {
            rele = pedido_garra;
            rele_definir(rele);
            printf("[task_atuadores] Rele K1 (garra): %s\n", rele ? "FECHOU" : "ABRIU");
        }

        // 3) Limite de uso com HISTERESE: entra em descanso com 9 s de garra fechada no
        //    minuto e só sai abaixo de 6,5 s (com o mesmo valor, ficaria entrando e saindo)
        uint32_t uso = janela_soma(&janela);
        if (!descanso && uso >= params->limite_uso_ms) {
            descanso = true;
            printf("[task_atuadores] Garra usada %.1f s no ultimo minuto: DESCANSO\n", uso / 1000.0f);
        } else if (descanso && uso <= params->libera_uso_ms) {
            descanso = false;
            printf("[task_atuadores] Garra liberada (%.1f s no ultimo minuto)\n", uso / 1000.0f);
        }
        // Quanto falta para liberar (mostrado na tela de descanso)
        int libera_em = descanso ? janela_segundos_ate(&janela, uso, params->libera_uso_ms) : 0;

        // Escreve na struct os campos que esta task é DONA: PWM real, relé, uso e descanso
        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        sistema.motor_pct      = motor;
        sistema.rele_ligado    = rele;
        sistema.garra_uso_ms   = uso;
        sistema.garra_descanso = descanso;
        sistema.libera_em_s    = libera_em;
        xSemaphoreGive(mutex_sistema);

        // Dorme até o próximo instante de 20 ms
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
