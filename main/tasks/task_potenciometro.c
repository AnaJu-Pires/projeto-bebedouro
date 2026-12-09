/*
 * task_potenciometro - RV1 no ADC1 canal 6 (GPIO34)
 * Periódica (params->periodo_ms = 50 ms). Faz a média de 'amostras' leituras descartando
 * a menor e a maior (o ADC do ESP32 é ruidoso) e converte em vazão de 0 a 100 %,
 * igual ao placa_ler_vazao() do projeto da Nathalie (lá era média móvel de 8 amostras).
 * Fica suspensa com o bebedouro desligado.
 */
#include <limits.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "bebedouro.h"
#include "config_bebedouro.h"
#include "placa.h"

void task_potenciometro(void *pvParameters)
{
    params_adc_t *params = (params_adc_t *)pvParameters;
    TickType_t ultimo_acordar = xTaskGetTickCount();

    while (1) {
        int soma = 0, menor = INT_MAX, maior = INT_MIN, validas = 0;
        for (int i = 0; i < params->amostras; i++) {
            int bruto;
            if (pot_ler_bruto(&bruto) == ESP_OK) {
                soma += bruto;
                if (bruto < menor) menor = bruto;
                if (bruto > maior) maior = bruto;
                validas++;
            }
        }
        if (validas > 2) {
            int media = (soma - menor - maior) / (validas - 2);
            int vazao = media * 100 / (POT_ESCALA - 1);
            if (vazao > 100) vazao = 100;

            xSemaphoreTake(mutex_sistema, portMAX_DELAY);
            sistema.pot_bruto = media;
            sistema.vazao_pct = vazao;
            xSemaphoreGive(mutex_sistema);
        }
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
