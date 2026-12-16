// task_ambiente - lê o DHT11 a cada 1 s (mais rápido o sensor não responde).
// Usa a leitura para duas coisas: temperatura/umidade na tela e detectar o SOPRO (turbo).
// Sopro = ar quente e úmido. Comparo com uma média lenta (base) e com a leitura anterior.
// Manda tudo numa struct pela fila_dht (tamanho 1, xQueueOverwrite = sempre a mais nova).
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
#include "dht11.h"

static float maior(float a, float b) { return a > b ? a : b; }
static int   limitar_pct(float v)    { return v < 0 ? 0 : (v > 100 ? 100 : (int)v); }

void task_ambiente(void *pvParameters)
{
    params_ambiente_t *params = (params_ambiente_t *)pvParameters;
    leitura_dht_t leitura = { 0 };
    bool tem_base = false;
    int umidade_anterior = 0;
    int segundos_em_sopro = 0;

    vTaskDelay(pdMS_TO_TICKS(1200));   // DHT11 precisa de ~1 s depois de ligar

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

            if (!tem_base) {                       // primeira leitura: bases = leitura atual
                leitura.umidade_base     = (float)umid;
                leitura.temperatura_base = (float)temp;
                umidade_anterior = umid;
                tem_base = true;
                printf("[task_ambiente] Ambiente: %d C, %d %% UR (bases do sopro)\n", temp, umid);
            }

            // limiar de 8 pontos; diminui se o ar já está úmido (DHT11 só vai até ~95 %)
            float folga = (float)DHT_UR_MAX - leitura.umidade_base;
            float limiar = folga / 2.0f;
            if (limiar > params->limiar_sopro_ur) limiar = params->limiar_sopro_ur;
            if (limiar < SOPRO_LIMIAR_MIN_UR)     limiar = SOPRO_LIMIAR_MIN_UR;
            leitura.limiar_ur = limiar;

            // 3 jeitos de detectar: umidade subiu rápido, esquentou, ou passou do limiar (1,0 = sopro)
            float f_subida = (float)(umid - umidade_anterior) / SOPRO_SUBIDA_UR;
            float f_calor  = ((float)temp - leitura.temperatura_base) / SOPRO_SUBIDA_C;
            float f_nivel  = ((float)umid - leitura.umidade_base) / limiar;
            float forca    = maior(f_subida, maior(f_calor, f_nivel));
            umidade_anterior = umid;

            // histerese: liga em 100 %, só desliga abaixo de 50 % (senão fica piscando)
            bool sopro = leitura.sopro ? forca >= SOPRO_FIM_FRACAO : forca >= 1.0f;
            leitura.forca_sopro_pct = limitar_pct(forca * 100.0f);
            if (sopro && !leitura.sopro) {
                printf("[task_ambiente] SOPRO: %d %% UR (base %.1f, limiar %.0f), %d C (base %.1f)\n",
                       umid, leitura.umidade_base, limiar, temp, leitura.temperatura_base);
            }
            leitura.sopro = sopro;

            if (sopro || f_nivel >= 1.0f) {
                segundos_em_sopro += params->periodo_ms / 1000;
                if (segundos_em_sopro >= SOPRO_RECALIBRA_S) {   // "sopro" longo demais = o clima mudou
                    leitura.umidade_base     = (float)umid;
                    leitura.temperatura_base = (float)temp;
                    segundos_em_sopro = 0;
                    printf("[task_ambiente] Bases recalibradas: %d %% UR, %d C\n", umid, temp);
                }
            } else {
                segundos_em_sopro = 0;    // sem sopro: a base acompanha o ambiente devagar
                leitura.umidade_base     += params->alfa_base * ((float)umid - leitura.umidade_base);
                leitura.temperatura_base += params->alfa_base * ((float)temp - leitura.temperatura_base);
            }
        } else {
            leitura.falhas++;                      // mantém a última leitura boa (se houver)
            if (leitura.falhas == 1 || leitura.falhas % 30 == 0) {
                printf("[task_ambiente] DHT11 nao respondeu (%s), falhas: %lu\n",
                       esp_err_to_name(err), (unsigned long)leitura.falhas);
            }
        }
        xQueueOverwrite(fila_dht, &leitura);   // a task_jogo pega quando puder
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
