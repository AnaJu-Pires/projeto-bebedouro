/*
 * task_bomba - PWM da válvula/bomba no J5 (GPIO32 -> PC817 -> MOSFET)
 * Periódica (params->periodo_ms = 50 ms). Fica suspensa com o bebedouro desligado.
 *
 * Servindo água (natural ou gelada): o duty segue a vazão do potenciômetro (0 a 100 %),
 * a mesma vazão que no projeto da Nathalie só mudava a piscada do LED. Agora ela também
 * vira potência real na saída J5. Parado: 0 %.
 * A mudança é em rampa (passo_rampa_pct por período): partida e parada suaves,
 * sem golpe de aríete na tubulação nem pico de corrente no MOSFET.
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "bebedouro.h"
#include "config_bebedouro.h"
#include "placa.h"

void task_bomba(void *pvParameters)
{
    params_bomba_t *params = (params_bomba_t *)pvParameters;
    int duty = 0;
    TickType_t ultimo_acordar = xTaskGetTickCount();

    while (1) {
        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        bool servindo = sistema.estado == ESTADO_AGUA_NATURAL ||
                        sistema.estado == ESTADO_AGUA_GELADA;
        int alvo = servindo ? sistema.vazao_pct : 0;
        if (sistema.bomba_duty == 0) duty = 0;   // a rotina de desligamento zerou
        xSemaphoreGive(mutex_sistema);

        if (alvo < VAZAO_MINIMA_PCT) alvo = 0;
        if (duty < alvo) {
            duty += params->passo_rampa_pct;
            if (duty > alvo) duty = alvo;
        } else if (duty > alvo) {
            duty -= params->passo_rampa_pct;
            if (duty < alvo) duty = alvo;
        }
        bomba_definir_pct(duty);

        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        sistema.bomba_duty = duty;
        xSemaphoreGive(mutex_sistema);

        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
