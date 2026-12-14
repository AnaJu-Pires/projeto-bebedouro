/*
 * task_ambiente - grupo SENSOR: DHT11 (U2, GPIO25)
 *
 * Periódica (params->periodo_ms = 1 s; o DHT11 não aceita leituras mais rápidas).
 * O DHT11 tem DOIS papéis na máquina:
 *
 * 1) DETECTOR DE SOPRO (GARRA TURBO)
 *    O ar que sai do pulmão é quente (~34 °C) e quase saturado de vapor d'água.
 *    A task guarda médias lentas ("bases") da umidade e da temperatura:
 *        base = base + alfa * (leitura - base)        (alfa = 0,10)
 *    e considera SOPRO se qualquer um dos três sinais aparecer:
 *      a) subida rápida: umidade subiu >= 3 pontos desde a leitura anterior (1 s);
 *      b) calor: temperatura >= base da temperatura + 2 °C;
 *      c) nível: umidade >= base + limiar. O limiar é 8 pontos em sala seca e diminui
 *         (até 3) quando a base chega perto de 90 %, o fim da faixa do DHT11.
 *    No teste na placa a umidade estava em 90-95 %: com a regra antiga (só "base + 8")
 *    o sensor precisaria ler 98-103 %, o que ele não mede. Por isso os sinais a) e b).
 *    Histerese: o sopro começa com força >= 100 % e só termina quando cai abaixo de 50 %.
 *    Durante o sopro as bases ficam congeladas (senão subiriam junto e o sopro sumiria).
 *    Se o "sopro" durar demais, era o ambiente que mudou: as bases são recalibradas.
 *    Também calcula forca_sopro_pct (0..100), o medidor de sopro do OLED.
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

static float maior(float a, float b) { return a > b ? a : b; }
static int   limitar_pct(float v)    { return v < 0 ? 0 : (v > 100 ? 100 : (int)v); }

void task_ambiente(void *pvParameters)
{
    params_ambiente_t *params = (params_ambiente_t *)pvParameters;
    leitura_dht_t leitura = { 0 };
    bool tem_base = false;
    int umidade_anterior = 0;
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

            if (!tem_base) {                       // primeira leitura: bases = leitura atual
                leitura.umidade_base     = (float)umid;
                leitura.temperatura_base = (float)temp;
                umidade_anterior = umid;
                tem_base = true;
                printf("[task_ambiente] Ambiente: %d C, %d %% UR (bases do sopro)\n", temp, umid);
            }

            // Limiar de nível: 8 pontos, menor quando a base está perto do fim da faixa
            float folga = (float)DHT_UR_MAX - leitura.umidade_base;
            float limiar = folga / 2.0f;
            if (limiar > params->limiar_sopro_ur) limiar = params->limiar_sopro_ur;
            if (limiar < SOPRO_LIMIAR_MIN_UR)     limiar = SOPRO_LIMIAR_MIN_UR;
            leitura.limiar_ur = limiar;

            // Os três sinais, cada um como fração (1,0 = dispara)
            float f_subida = (float)(umid - umidade_anterior) / SOPRO_SUBIDA_UR;
            float f_calor  = ((float)temp - leitura.temperatura_base) / SOPRO_SUBIDA_C;
            float f_nivel  = ((float)umid - leitura.umidade_base) / limiar;
            float forca    = maior(f_subida, maior(f_calor, f_nivel));
            umidade_anterior = umid;

            // Histerese: começa com força >= 100 %, só termina abaixo de 50 %.
            // Sem isso, o sensor "secando" perto do limiar fazia o sopro piscar
            // liga/desliga e cada piscada parecia um sopro novo.
            bool sopro = leitura.sopro ? forca >= SOPRO_FIM_FRACAO : forca >= 1.0f;
            leitura.forca_sopro_pct = limitar_pct(forca * 100.0f);
            if (sopro && !leitura.sopro) {
                printf("[task_ambiente] SOPRO: %d %% UR (base %.1f, limiar %.0f), %d C (base %.1f)\n",
                       umid, leitura.umidade_base, limiar, temp, leitura.temperatura_base);
            }
            leitura.sopro = sopro;

            if (sopro || f_nivel >= 1.0f) {
                segundos_em_sopro += params->periodo_ms / 1000;
                if (segundos_em_sopro >= SOPRO_RECALIBRA_S) {   // não é sopro, é o clima
                    leitura.umidade_base     = (float)umid;
                    leitura.temperatura_base = (float)temp;
                    segundos_em_sopro = 0;
                    printf("[task_ambiente] Bases recalibradas: %d %% UR, %d C\n", umid, temp);
                }
            } else {
                segundos_em_sopro = 0;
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
        xQueueOverwrite(fila_dht, &leitura);
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
