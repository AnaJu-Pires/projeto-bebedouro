/*
 * task_monitor - monitor serial pelo USB (o mesmo log do projeto da Nathalie)
 * Periódica (params->periodo_ms = 500 ms): "Estado: NATURAL | Vazao:  65%" e, agora,
 * as temperaturas e o relé. A cada params->vezes_por_tabela linhas imprime a tabela das
 * tasks (nome, prioridade, situação e pilha livre), como a task_monitor do Exemplo 5.
 */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "tarefas.h"
#include "bebedouro.h"

static const char *situacao(TaskHandle_t h)
{
    switch (eTaskGetState(h)) {
    case eRunning:   return "Rodando";
    case eReady:     return "Pronta";
    case eBlocked:   return "Bloqueada";
    case eSuspended: return "SUSPENSA";
    default:         return "?";
    }
}

static void imprimir_tabela_tasks(void)
{
    TaskHandle_t *handles[] = {
        &handle_task_botoes, &handle_task_estado, &handle_task_pot, &handle_task_dht11,
        &handle_task_refrigeracao, &handle_task_bomba, &handle_task_leds, &handle_task_buzzer,
        &handle_task_uart, &handle_task_oled, &handle_task_monitor,
    };
    printf("\n--- TASKS (%u no total, heap livre %lu B) ---\n",
           (unsigned)uxTaskGetNumberOfTasks(), (unsigned long)esp_get_free_heap_size());
    for (size_t i = 0; i < sizeof(handles) / sizeof(handles[0]); i++) {
        TaskHandle_t h = *handles[i];
        if (h == NULL) continue;
        printf("  %-13s prio %u  %-9s  pilha livre %4u B\n", pcTaskGetName(h),
               (unsigned)uxTaskPriorityGet(h), situacao(h),
               (unsigned)uxTaskGetStackHighWaterMark(h));
    }
    printf("\n");
}

void task_monitor(void *pvParameters)
{
    params_monitor_t *params = (params_monitor_t *)pvParameters;
    uint32_t contador = 0;
    TickType_t ultimo_acordar = xTaskGetTickCount();

    while (1) {
        dados_compartilhados_t s;
        copiar_sistema(&s);

        printf("Estado: %-9s | Vazao: %3d%% | PWM: %3d%% | Ambiente: %2d C %2d%% | "
               "Gelada: %4.1f C | Rele: %s | Copo: %3d ml\n",
               estado_nome(s.estado), s.vazao_pct, s.bomba_duty, s.temp_ambiente_c,
               s.umidade_pct, s.temp_gelada_c, s.rele_ligado ? "ON " : "OFF", (int)s.copo_ml);

        if (++contador % params->vezes_por_tabela == 0) {
            imprimir_tabela_tasks();
        }
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
