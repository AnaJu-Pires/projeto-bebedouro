/*
 * task_buzzer - buzzer ATIVO BZ1 (GPIO13 -> Q2)
 * Aperiódica: fica bloqueada na fila_sons até alguma task pedir um som.
 * Como o buzzer é ativo (tom fixo), cada som é um ritmo de bipes.
 *
 * No projeto da Nathalie o bipe era feito dentro do loop principal (o loop parava 100 ms
 * a cada clique). Aqui quem pede o som só coloca na fila e segue; quem espera é esta task.
 *
 * Obs.: o buzzer é 5 V e só toca com a fonte de bancada ligada (não pelo USB).
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "tarefas.h"
#include "bebedouro.h"
#include "placa.h"

typedef struct { uint16_t ligado_ms, desligado_ms; } bipe_t;

#define RITMO(...) { .bipes = (const bipe_t[]){ __VA_ARGS__ }, \
                     .qtd = sizeof((const bipe_t[]){ __VA_ARGS__ }) / sizeof(bipe_t) }

typedef struct { const bipe_t *bipes; int qtd; } ritmo_t;

static const ritmo_t ritmos[] = {
    [SOM_CLIQUE]        = RITMO({100, 0}),                         // igual ao original
    [SOM_LIGAR]         = RITMO({60, 60}, {60, 60}, {150, 0}),
    [SOM_DESLIGAR]      = RITMO({150, 60}, {60, 0}),
    [SOM_PARAR]         = RITMO({250, 0}),
    [SOM_TEMPO_MAXIMO]  = RITMO({200, 120}, {200, 120}, {200, 0}),
    [SOM_GELADA_PRONTA] = RITMO({70, 70}, {70, 70}, {250, 0}),
    [SOM_COPO_CHEIO]    = RITMO({80, 60}, {80, 60}, {300, 0}),
};

void task_buzzer(void *pvParameters)
{
    params_buzzer_t *params = (params_buzzer_t *)pvParameters;
    som_t som;
    while (1) {
        if (xQueueReceive(fila_sons, &som, portMAX_DELAY) == pdTRUE) {
            const ritmo_t *r = &ritmos[som];
            for (int i = 0; i < r->qtd; i++) {
                buzzer_definir(true);
                vTaskDelay(pdMS_TO_TICKS(r->bipes[i].ligado_ms));
                buzzer_definir(false);
                if (r->bipes[i].desligado_ms) {
                    vTaskDelay(pdMS_TO_TICKS(r->bipes[i].desligado_ms));
                }
            }
            vTaskDelay(pdMS_TO_TICKS(params->pausa_entre_sons_ms));   // separa um som do próximo
        }
    }
}
