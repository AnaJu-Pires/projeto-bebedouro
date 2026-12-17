/*
 * task_ambiente - SENSOR: DHT11 (temperatura e umidade) e detector de SOPRO
 *
 * Prioridade 3, núcleo 1, período de 1 s (o DHT11 não aceita leituras mais rápidas).
 *
 * A leitura tem dois usos:
 *   1) temperatura e umidade do ambiente (tela desligada, MODO TESTE, telemetria);
 *   2) detectar o SOPRO do jogador, que ativa a GARRA TURBO.
 *
 * O ar do sopro é quente e úmido. A task guarda médias lentas do ambiente ("bases") e
 * considera sopro quando aparece um de três sinais:
 *   a) SUBIDA: a umidade subiu rápido desde a leitura anterior (>= 3 pontos em 1 s);
 *   b) CALOR : a temperatura passou 2 °C acima da base;
 *   c) NÍVEL : a umidade passou do limiar acima da base (8 pontos, menos em sala úmida).
 *
 * Tudo vai numa struct pela fila_dht, que tem tamanho 1 e é escrita com xQueueOverwrite:
 * a leitura nova substitui a antiga e a task_jogo sempre pega a mais recente.
 */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
#include "dht11.h"

// Ajudantes: o maior de dois números e "prender" um valor entre 0 e 100
static float maior(float a, float b) { return a > b ? a : b; }
static int   limitar_pct(float v)    { return v < 0 ? 0 : (v > 100 ? 100 : (int)v); }

// Corpo da task: espera o sensor estabilizar e depois lê a cada 1 s
void task_ambiente(void *pvParameters)
{
    params_ambiente_t *params = (params_ambiente_t *)pvParameters;
    // leitura: o pacote enviado pela fila (mantém as bases entre uma volta e outra)
    // tem_base: as médias lentas já foram iniciadas?  umidade_anterior: para o sinal de subida
    // segundos_em_sopro: há quanto tempo o "sopro" dura (para recalibrar se for o clima)
    leitura_dht_t leitura = { 0 };
    bool tem_base = false;
    int umidade_anterior = 0;
    int segundos_em_sopro = 0;

    // O DHT11 precisa de ~1 s depois de energizado antes da primeira leitura
    vTaskDelay(pdMS_TO_TICKS(1200));

    TickType_t ultimo_acordar = xTaskGetTickCount();
    while (1) {
        int temp = 0, umid = 0;
        esp_err_t err = ESP_FAIL;
        // Tenta ler até 2 vezes. Se falhar, espera 1,1 s antes da próxima tentativa,
        // porque o sensor não aceita leituras com menos de 1 s de intervalo
        for (int i = 0; i < params->tentativas && err != ESP_OK; i++) {
            err = dht11_ler(&temp, &umid);
            if (err != ESP_OK && i + 1 < params->tentativas) vTaskDelay(pdMS_TO_TICKS(1100));
        }

        if (err == ESP_OK) {
            leitura.valida        = true;
            leitura.temperatura_c = temp;
            leitura.umidade_pct   = umid;

            // Primeira leitura boa: as bases (médias lentas) começam iguais à leitura
            if (!tem_base) {
                leitura.umidade_base     = (float)umid;
                leitura.temperatura_base = (float)temp;
                umidade_anterior = umid;
                tem_base = true;
                printf("[task_ambiente] Ambiente: %d C, %d %% UR (bases do sopro)\n", temp, umid);
            }

            // Limiar do sinal de NÍVEL: normalmente 8 pontos de umidade. Se o ar já está
            // úmido (perto do máximo que o DHT11 mede), o limiar diminui até 3 pontos.
            float folga = (float)DHT_UR_MAX - leitura.umidade_base;
            float limiar = folga / 2.0f;
            if (limiar > params->limiar_sopro_ur) limiar = params->limiar_sopro_ur;
            if (limiar < SOPRO_LIMIAR_MIN_UR)     limiar = SOPRO_LIMIAR_MIN_UR;
            leitura.limiar_ur = limiar;

            // Os três sinais de sopro, cada um como fração (1,0 = dispara):
            //   f_subida: umidade subiu rápido | f_calor: esquentou | f_nivel: passou do limiar
            // A "força" do sopro é o maior dos três (vira a barrinha na tela).
            float f_subida = (float)(umid - umidade_anterior) / SOPRO_SUBIDA_UR;
            float f_calor  = ((float)temp - leitura.temperatura_base) / SOPRO_SUBIDA_C;
            float f_nivel  = ((float)umid - leitura.umidade_base) / limiar;
            float forca    = maior(f_subida, maior(f_calor, f_nivel));
            umidade_anterior = umid;

            // Histerese: o sopro COMEÇA com força >= 100 % e só TERMINA abaixo de 50 %.
            // Sem isso, perto do limiar o sopro ficaria ligando e desligando.
            bool sopro = leitura.sopro ? forca >= SOPRO_FIM_FRACAO : forca >= 1.0f;
            leitura.forca_sopro_pct = limitar_pct(forca * 100.0f);
            if (sopro && !leitura.sopro) {
                printf("[task_ambiente] SOPRO: %d %% UR (base %.1f, limiar %.0f), %d C (base %.1f)\n",
                       umid, leitura.umidade_base, limiar, temp, leitura.temperatura_base);
            }
            leitura.sopro = sopro;

            // Durante o sopro as bases ficam CONGELADAS (senão subiriam junto e o sopro sumiria).
            // Se o "sopro" durar demais, na verdade o ambiente mudou: as bases são recalibradas.
            if (sopro || f_nivel >= 1.0f) {
                segundos_em_sopro += params->periodo_ms / 1000;
                if (segundos_em_sopro >= SOPRO_RECALIBRA_S) {
                    leitura.umidade_base     = (float)umid;
                    leitura.temperatura_base = (float)temp;
                    segundos_em_sopro = 0;
                    printf("[task_ambiente] Bases recalibradas: %d %% UR, %d C\n", umid, temp);
                }
            } else {
                // Sem sopro: as bases andam devagar na direção da leitura (média móvel
                // exponencial, alfa = 0,10: anda 10 % da diferença a cada segundo)
                segundos_em_sopro = 0;
                leitura.umidade_base     += params->alfa_base * ((float)umid - leitura.umidade_base);
                leitura.temperatura_base += params->alfa_base * ((float)temp - leitura.temperatura_base);
            }
        } else {
            // Leitura falhou: conta a falha e mantém a última leitura boa.
            // Avisa no monitor só na 1ª falha e a cada 30, para não encher a tela.
            leitura.falhas++;
            if (leitura.falhas == 1 || leitura.falhas % 30 == 0) {
                printf("[task_ambiente] DHT11 nao respondeu (%s), falhas: %lu\n",
                       esp_err_to_name(err), (unsigned long)leitura.falhas);
            }
        }
        // Envia pela fila_dht com xQueueOverwrite: a fila tem 1 lugar e é sempre
        // substituída, então a task_jogo pega a leitura mais nova quando puder
        xQueueOverwrite(fila_dht, &leitura);
        // Dorme até o próximo segundo (vTaskDelayUntil)
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
