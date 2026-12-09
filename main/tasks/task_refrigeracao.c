/*
 * task_refrigeracao - relé K1 (GPIO19) como compressor / pastilha do reservatório gelado
 * Periódica (params->periodo_ms = 200 ms). Fica suspensa com o bebedouro desligado.
 *
 * A placa não tem sensor dentro do reservatório, então a temperatura da água gelada é
 * ESTIMADA por um modelo térmico que parte da temperatura ambiente do DHT11:
 *
 *   perda para o ambiente (exata):  T = T_amb + (T - T_amb) * e^(-k*dt)
 *   relé ligado:                    T -= RESFRIA * dt
 *   água gelada saindo:             T += MISTURA * vazão * dt  (entra água natural no lugar)
 *
 * O 'dt' é medido com o relógio. Assim, se a task ficou suspensa (DIP em OFF), a água
 * "esquenta" corretamente pelo tempo que ficou desligada quando ela volta.
 *
 * Termostato com histerese: liga acima de alvo + histerese, desliga no alvo. Depois de
 * desligar, o relé só pode religar após min_desligado_ms (proteção do compressor).
 */
#include <math.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "bebedouro.h"
#include "config_bebedouro.h"
#include "placa.h"

void task_refrigeracao(void *pvParameters)
{
    params_refrigeracao_t *params = (params_refrigeracao_t *)pvParameters;
    bool    rele = false;
    int64_t desligou_em = -(int64_t)params->min_desligado_ms;   // pode ligar logo no início
    int64_t anterior = agora_ms();
    TickType_t ultimo_acordar = xTaskGetTickCount();

    while (1) {
        int64_t agora = agora_ms();
        float dt = (agora - anterior) / 1000.0f;
        if (dt > 1.0f) {
            // Voltou de uma suspensão: a rotina de desligamento já tinha cortado o relé
            rele = false;
            desligou_em = anterior;
        }
        anterior = agora;

        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        float t_amb = (float)sistema.temp_ambiente_c;
        float t     = sistema.temp_gelada_c;
        bool  saindo_gelada = sistema.estado == ESTADO_AGUA_GELADA;
        int   vazao = sistema.vazao_pct;
        bool  ja_estava_pronta = sistema.gelada_pronta;
        xSemaphoreGive(mutex_sistema);

        // Modelo térmico
        t = t_amb + (t - t_amb) * expf(-PERDA_POR_S * dt);
        if (rele)          t -= RESFRIA_C_POR_S * dt;
        if (saindo_gelada) t += MISTURA_C_POR_S * (vazao / 100.0f) * dt;
        if (t > t_amb && !rele && !saindo_gelada) t = t_amb;   // não passa do ambiente
        if (t < 2.0f) t = 2.0f;                                // não congela

        // Termostato com histerese + tempo mínimo desligado
        if (rele && t <= params->alvo_c) {
            rele = false;
            desligou_em = agora;
        } else if (!rele && t >= params->alvo_c + params->histerese_c &&
                   agora - desligou_em >= (int64_t)params->min_desligado_ms) {
            rele = true;
        }
        rele_definir(rele);

        bool pronta_agora = !ja_estava_pronta && t <= params->alvo_c + 0.5f;

        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        sistema.temp_gelada_c = t;
        sistema.rele_ligado   = rele;
        if (pronta_agora) sistema.gelada_pronta = true;
        xSemaphoreGive(mutex_sistema);

        if (pronta_agora) {
            printf("[task_refrig] Agua gelada pronta (%.1f C)\n", t);
            tocar_som(SOM_GELADA_PRONTA);
        }
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
