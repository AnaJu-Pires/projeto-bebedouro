/*
 * task_leds - LED1 vermelho, LED2 verde, LED3 azul (GPIO 26/27/14)
 * Periódica (params->periodo_ms = 10 ms). Fica suspensa com o bebedouro desligado
 * (a rotina de desligamento apaga todos).
 *
 * No projeto da Nathalie: LED1 = natural, LED2 = gelada, LED3 = fluxo piscando conforme
 * a vazão. Aqui as cores ganham significado e o LED da água escolhida faz o papel do LED
 * de fluxo, então o terceiro LED ficou livre para mostrar a refrigeração (relé):
 *
 *   VERDE     água NATURAL: fixo com vazão 0, pisca mais rápido quanto maior a vazão
 *   AZUL      água GELADA:  idem
 *   VERMELHO  refrigeração ligada (relé K1 energizado)
 *
 * A piscada usa a mesma conta do original: meio período de 500 ms (vazão 1 %)
 * até 80 ms (vazão 100 %). O índice de cada cor está em config_bebedouro.h.
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "bebedouro.h"
#include "config_bebedouro.h"
#include "placa.h"

void task_leds(void *pvParameters)
{
    params_leds_t *params = (params_leds_t *)pvParameters;
    bool    fluxo_aceso = false;
    int64_t ultimo_toggle_ms = agora_ms();
    TickType_t ultimo_acordar = xTaskGetTickCount();

    while (1) {
        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        estado_sistema_t estado = sistema.estado;
        int  vazao = sistema.vazao_pct;
        bool rele  = sistema.rele_ligado;
        xSemaphoreGive(mutex_sistema);

        bool servindo = estado == ESTADO_AGUA_NATURAL || estado == ESTADO_AGUA_GELADA;
        int64_t agora = agora_ms();

        bool led_agua;
        if (!servindo) {
            led_agua = false;
        } else if (vazao < VAZAO_MINIMA_PCT) {
            led_agua = true;                       // escolhida, mas com a válvula fechada
        } else {
            // Quanto maior a vazão, menor o meio período da piscada (conta do original)
            uint32_t faixa = params->meio_periodo_max_ms - params->meio_periodo_min_ms;
            uint32_t meio_periodo = params->meio_periodo_max_ms - (uint32_t)vazao * faixa / 100;
            if (meio_periodo < params->meio_periodo_min_ms) meio_periodo = params->meio_periodo_min_ms;
            if (agora - ultimo_toggle_ms >= meio_periodo) {
                ultimo_toggle_ms = agora;
                fluxo_aceso = !fluxo_aceso;
            }
            led_agua = fluxo_aceso;
        }

        leds_definir(LED_VERDE,    estado == ESTADO_AGUA_NATURAL && led_agua);
        leds_definir(LED_AZUL,     estado == ESTADO_AGUA_GELADA  && led_agua);
        leds_definir(LED_VERMELHO, rele);

        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
