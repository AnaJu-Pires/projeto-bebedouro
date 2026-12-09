/*
 * task_dht11 - sensor U2 (GPIO25)
 * Periódica (params->periodo_ms = 2 s; o DHT11 não aceita leituras mais rápidas que 1 s).
 *
 * A temperatura ambiente é a temperatura da ÁGUA NATURAL (o reservatório natural fica em
 * equilíbrio com o ambiente) e é também o ponto de partida do modelo da água gelada.
 *
 * A leitura vai para a fila_dht como UM struct (temperatura + umidade + validade juntas),
 * como no Exemplo 8 da aula ("fila com struct"). A fila tem tamanho 1 e é escrita com
 * xQueueOverwrite: quem lê sempre pega a leitura mais nova.
 */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "bebedouro.h"
#include "dht11.h"

void task_dht11(void *pvParameters)
{
    params_dht_t *params = (params_dht_t *)pvParameters;
    leitura_dht_t leitura = { 0 };
    bool primeira = true;

    vTaskDelay(pdMS_TO_TICKS(1200));   // o DHT11 precisa de ~1 s depois de energizado

    while (1) {
        int temp = 0, umid = 0;
        esp_err_t err = ESP_FAIL;
        for (int i = 0; i < params->tentativas && err != ESP_OK; i++) {
            err = dht11_ler(&temp, &umid);
            if (err != ESP_OK) {
                vTaskDelay(pdMS_TO_TICKS(1100));
            }
        }

        if (err == ESP_OK) {
            leitura.valida        = true;
            leitura.temperatura_c = temp;
            leitura.umidade_pct   = umid;
        } else {
            leitura.falhas++;      // mantém a última leitura boa (se houver)
        }
        xQueueOverwrite(fila_dht, &leitura);

        if (primeira) {
            primeira = false;
            if (err == ESP_OK) {
                printf("[task_dht11] Ambiente: %d C, %d %% UR (agua natural)\n", temp, umid);
            } else {
                printf("[task_dht11] DHT11 nao respondeu (%s)\n", esp_err_to_name(err));
            }
        }
        vTaskDelay(pdMS_TO_TICKS(params->periodo_ms));
    }
}
