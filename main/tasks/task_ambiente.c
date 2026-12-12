/*
 * task_ambiente - grupo SENSOR: DHT11 (U2, GPIO25)
 *
 * Periódica (params->periodo_ms = 1 s; o DHT11 não aceita leituras mais rápidas).
 * O DHT11 tem DOIS papéis na máquina:
 *
 * 1) DETECTOR DE SOPRO (GARRA TURBO)
 *    O ar que sai do pulmão é quente e quase saturado de vapor d'água. Soprando no
 *    sensor, a umidade relativa sobe muito em 1 ou 2 leituras. A task guarda uma
 *    "base" = média móvel exponencial lenta da umidade:
 *        base = base + alfa * (umidade - base)        (alfa = 0,10)
 *    Se umidade >= base + limiar (8 pontos) => sopro = true. Durante o sopro a base
 *    fica congelada (senão ela "subiria junto" e o sopro sumiria).
 *    Se o sopro durar demais (o ambiente mudou de verdade), a base é recalibrada.
 *
 * 2) TEMPERATURA AMBIENTE PARA A PROTEÇÃO TÉRMICA
 *    A task_atuadores estima a temperatura da bobina da garra partindo da temperatura
 *    ambiente: sala quente = bobina esquenta antes = a máquina pede pausa antes.
 *
 * A leitura vai para a fila_dht como UM struct (Exemplo 8 da aula, "fila com struct").
 * A fila tem tamanho 1 e é escrita com xQueueOverwrite: quem lê pega sempre a mais nova.
 */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
#include "dht11.h"

void task_ambiente(void *pvParameters)
{
    params_ambiente_t *params = (params_ambiente_t *)pvParameters;
    leitura_dht_t leitura = { 0 };
    bool tem_base = false;
    int segundos_em_sopro = 0;

    vTaskDelay(pdMS_TO_TICKS(1200));   // o DHT11 precisa de ~1 s depois de energizado

    TickType_t ultimo_acordar = xTaskGetTickCount();
    while (1) {
        int temp = 0, umid = 0;
        esp_err_t err = ESP_FAIL;
        for (int i = 0; i < params->tentativas && err != ESP_OK; i++) {
            err = dht11_ler(&temp, &umid);
            if (err != ESP_OK && i + 1 < params->tentativas) vTaskDelay(pdMS_TO_TICKS(1100));
        }

        if (err == ESP_OK) {
            leitura.valida        = true;
            leitura.temperatura_c = temp;
            leitura.umidade_pct   = umid;

            if (!tem_base) {                       // primeira leitura: base = umidade atual
                leitura.umidade_base = (float)umid;
                tem_base = true;
                printf("[task_ambiente] Ambiente: %d C, %d %% UR (base do sopro)\n", temp, umid);
            }

            bool sopro = umid >= leitura.umidade_base + params->limiar_sopro_ur;
            if (sopro && !leitura.sopro) {
                printf("[task_ambiente] SOPRO: umidade %d %% (base %.1f %%)\n", umid,
                       leitura.umidade_base);
            }
            leitura.sopro = sopro;

            if (sopro) {
                segundos_em_sopro += params->periodo_ms / 1000;
                if (segundos_em_sopro >= SOPRO_RECALIBRA_S) {   // não é sopro, é o clima
                    leitura.umidade_base = (float)umid;
                    segundos_em_sopro = 0;
                    printf("[task_ambiente] Base recalibrada: %d %%\n", umid);
                }
            } else {
                segundos_em_sopro = 0;
                leitura.umidade_base += params->alfa_base * ((float)umid - leitura.umidade_base);
            }
        } else {
            leitura.falhas++;                      // mantém a última leitura boa (se houver)
            if (leitura.falhas == 1 || leitura.falhas % 30 == 0) {
                printf("[task_ambiente] DHT11 nao respondeu (%s), falhas: %lu\n",
                       esp_err_to_name(err), (unsigned long)leitura.falhas);
            }
        }
        xQueueOverwrite(fila_dht, &leitura);
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
