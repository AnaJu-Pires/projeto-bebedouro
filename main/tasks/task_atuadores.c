/*
 * task_atuadores - grupo POTÊNCIA: motor (PWM no J5) e garra (relé K1)
 *
 * Periódica (params->periodo_ms = 20 ms). A task_jogo só diz O QUE quer
 * (motor_pedido_pct, garra_fechada); esta task decide COMO aplicar com segurança:
 *
 * 1) MOTOR DO CARRINHO/GUINCHO (PWM 200 Hz no J5 -> PC817 -> MOSFET)
 *    Rampa: o duty muda no máximo params->passo_rampa_pct por período (partida suave,
 *    0 -> 100 % em 200 ms). Evita pico de corrente e tranco na mecânica.
 *
 * 2) GARRA (relé K1 = eletroímã/solenoide que fecha a garra)
 *
 * 3) PROTEÇÃO TÉRMICA DA BOBINA (temperatura ESTIMADA, não há sensor na bobina)
 *    Modelo de 1ª ordem (lei de Newton do resfriamento), resolvido de forma exata:
 *        T_final = T_amb + AQUECE/RESFRIA * rele        (para onde a bobina "quer ir")
 *        T = T_final + (T - T_final) * e^(-RESFRIA * dt)
 *    A temperatura ambiente vem do DHT11 (task_ambiente -> task_jogo -> struct).
 *    Histerese: acima de 60 °C bobina_quente = true; só volta abaixo de 42 °C.
 *    Fórmula exata = funciona com qualquer dt, até depois de a task ficar suspensa.
 *
 * Fica SUSPENSA com a chave DIP em OFF (rotina_desligamento_sistema).
 */
#include <stdio.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "maquina.h"
#include "placa.h"

static int aproximar(int atual, int alvo, int passo)
{
    if (atual < alvo) return atual + passo > alvo ? alvo : atual + passo;
    if (atual > alvo) return atual - passo < alvo ? alvo : atual - passo;
    return atual;
}

void task_atuadores(void *pvParameters)
{
    params_atuadores_t *params = (params_atuadores_t *)pvParameters;
    int   motor = 0;
    bool  rele = false;
    float bobina;
    int64_t ultimo = agora_ms();

    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    bobina = sistema.bobina_c;
    xSemaphoreGive(mutex_sistema);

    TickType_t ultimo_acordar = xTaskGetTickCount();
    while (1) {
        int64_t agora = agora_ms();
        float dt_s = (float)(agora - ultimo) / 1000.0f;
        ultimo = agora;

        // Lê os pedidos do jogo e a temperatura ambiente
        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        int   pedido_motor = sistema.motor_pedido_pct;
        bool  pedido_garra = sistema.garra_fechada;
        float ambiente     = (float)sistema.temp_ambiente_c;
        bool  quente       = sistema.bobina_quente;
        // Estado físico atual (a rotina de desligamento pode ter zerado as saídas
        // enquanto esta task estava suspensa)
        motor = sistema.motor_pct;
        rele  = sistema.rele_ligado;
        xSemaphoreGive(mutex_sistema);

        // 0) Modelo térmico da bobina no intervalo que passou (com o relé como estava)
        float final_c = ambiente + (rele ? params->aquece_c_por_s / params->resfria_por_s : 0.0f);
        bobina = final_c + (bobina - final_c) * expf(-params->resfria_por_s * dt_s);

        // 1) Motor com rampa
        motor = aproximar(motor, pedido_motor, params->passo_rampa_pct);
        motor_definir_pct(motor);

        // 2) Garra
        if (pedido_garra != rele) {
            rele = pedido_garra;
            rele_definir(rele);
            printf("[task_atuadores] Rele K1 (garra): %s | bobina ~%.1f C\n",
                   rele ? "FECHOU" : "ABRIU", bobina);
        }

        // 3) Proteção térmica com histerese
        if (!quente && bobina >= params->quente_c) {
            quente = true;
            printf("[task_atuadores] Bobina QUENTE (~%.1f C): protecao termica ativada\n", bobina);
        } else if (quente && bobina <= params->fria_c) {
            quente = false;
            printf("[task_atuadores] Bobina fria de novo (~%.1f C)\n", bobina);
        }

        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        sistema.motor_pct     = motor;
        sistema.rele_ligado   = rele;
        sistema.bobina_c      = bobina;
        sistema.bobina_quente = quente;
        xSemaphoreGive(mutex_sistema);

        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
