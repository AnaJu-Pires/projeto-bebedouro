// task_atuadores - parte de potência: motor (PWM no J5) e garra (relé K1), a cada 20 ms.
// O jogo só PEDE (motor_pedido_pct, garra_fechada); aqui é que mexe no pino.
// Também conta quanto a garra ficou fechada no último minuto (proteção da bobina do relé).
// Fica suspensa com a DIP em OFF.
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
#include "placa.h"

// janela de 60 s: um "balde" por segundo com os ms de garra fechada (vetor circular)
typedef struct {
    uint16_t ms[USO_JANELA_S];   // ms de garra fechada em cada segundo
    int      atual;              // balde do segundo atual
    int64_t  segundo;            // segundo (desde o boot) do balde atual
} janela_uso_t;

// passa para o segundo atual e esvazia os baldes que ficaram velhos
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

// soma dos 60 baldes = uso da garra no último minuto
static uint32_t janela_soma(const janela_uso_t *j)
{
    uint32_t total = 0;
    for (int i = 0; i < USO_JANELA_S; i++) total += j->ms[i];
    return total;
}

// quantos segundos faltam para liberar (vai tirando os baldes mais velhos)
static int janela_segundos_ate(const janela_uso_t *j, uint32_t uso, uint32_t alvo_ms)
{
    for (int k = 1; k <= USO_JANELA_S; k++) {
        uso -= j->ms[(j->atual + k) % USO_JANELA_S];     // atual+1 = o mais velho
        if (uso <= alvo_ms) return k;
    }
    return USO_JANELA_S;
}

// rampa: chega perto do alvo de "passo" em "passo"
static int aproximar(int atual, int alvo, int passo)
{
    if (atual < alvo) return atual + passo > alvo ? alvo : atual + passo;
    if (atual > alvo) return atual - passo < alvo ? alvo : atual - passo;
    return atual;
}

void task_atuadores(void *pvParameters)
{
    params_atuadores_t *params = (params_atuadores_t *)pvParameters;
    janela_uso_t janela = { .segundo = agora_ms() / 1000 };
    bool descanso = false;
    int64_t ultimo = agora_ms();

    TickType_t ultimo_acordar = xTaskGetTickCount();
    while (1) {
        int64_t agora = agora_ms();
        int64_t dt_ms = agora - ultimo;
        ultimo = agora;

        // lê o que o jogo pediu e como as saídas estão agora
        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        int  pedido_motor = sistema.motor_pedido_pct;
        bool pedido_garra = sistema.garra_fechada;
        int  motor        = sistema.motor_pct;
        bool rele         = sistema.rele_ligado;
        xSemaphoreGive(mutex_sistema);

        // 0) soma o tempo de garra fechada no balde deste segundo
        janela_avancar(&janela, agora / 1000);
        if (rele) {
            uint32_t novo = janela.ms[janela.atual] + (uint32_t)dt_ms;
            janela.ms[janela.atual] = novo > 1000 ? 1000 : (uint16_t)novo;
        }

        // 1) motor com rampa (10 % por passo): evita pico de corrente
        motor = aproximar(motor, pedido_motor, params->passo_rampa_pct);
        motor_definir_pct(motor);

        // 2) relé só muda quando o pedido muda
        if (pedido_garra != rele) {
            rele = pedido_garra;
            rele_definir(rele);
            printf("[task_atuadores] Rele K1 (garra): %s\n", rele ? "FECHOU" : "ABRIU");
        }

        // 3) limite: 9 s no minuto = descanso; só libera abaixo de 6,5 s
        uint32_t uso = janela_soma(&janela);
        if (!descanso && uso >= params->limite_uso_ms) {
            descanso = true;
            printf("[task_atuadores] Garra usada %.1f s no ultimo minuto: DESCANSO\n", uso / 1000.0f);
        } else if (descanso && uso <= params->libera_uso_ms) {
            descanso = false;
            printf("[task_atuadores] Garra liberada (%.1f s no ultimo minuto)\n", uso / 1000.0f);
        }
        int libera_em = descanso ? janela_segundos_ate(&janela, uso, params->libera_uso_ms) : 0;

        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        sistema.motor_pct      = motor;
        sistema.rele_ligado    = rele;
        sistema.garra_uso_ms   = uso;
        sistema.garra_descanso = descanso;
        sistema.libera_em_s    = libera_em;
        xSemaphoreGive(mutex_sistema);

        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
