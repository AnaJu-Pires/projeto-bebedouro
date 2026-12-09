/*
 * task_botoes - SW1 (BT1), SW2 (BT2) e chave DIP SW3
 * Periódica (params->periodo_ms = 10 ms). Debounce por tempo, sem vTaskDelay no meio,
 * então nenhum clique é perdido. Cada ação vira um evento (struct) na fila_eventos.
 *
 *   BT1 clique      -> água NATURAL (liga / para)          [igual ao projeto da Nathalie]
 *   BT2 clique      -> água GELADA  (liga / para)          [igual ao projeto da Nathalie]
 *   BT1 segurado    -> próxima página de informação no OLED
 *   Chave DIP       -> liga / desliga geral
 *
 * No projeto da Nathalie os botões eram lidos por interrupção (ISR) com debounce de 200 ms.
 * Aqui a varredura de 10 ms com debounce de 40 ms responde mais rápido e ainda separa
 * clique curto de pressão longa, coisa que a ISR por borda não fazia.
 */
#include <stdio.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "bebedouro.h"
#include "placa.h"

typedef struct {
    bool (*ler)(void);          // função da placa.c que lê o pino
    uint32_t      longo_ms;     // 0 = sem pressão longa
    tipo_evento_t evt_clique;
    tipo_evento_t evt_longo;
    bool    bruto;              // última leitura
    bool    estavel;            // nível depois do debounce
    bool    longo_enviado;
    int64_t mudou_em;
    int64_t apertou_em;
} botao_t;

// Retorna true quando o nível estável mudou (debounce por tempo)
static bool debounce(botao_t *b, int64_t agora, uint32_t debounce_ms)
{
    bool leitura = b->ler();
    if (leitura != b->bruto) {
        b->bruto    = leitura;
        b->mudou_em = agora;
    }
    if (leitura != b->estavel && agora - b->mudou_em >= debounce_ms) {
        b->estavel = leitura;
        return true;
    }
    return false;
}

static void atualizar_botao(botao_t *b, int64_t agora, uint32_t debounce_ms)
{
    if (debounce(b, agora, debounce_ms)) {
        if (b->estavel) {                          // acabou de apertar
            b->apertou_em    = agora;
            b->longo_enviado = false;
        } else if (!b->longo_enviado) {            // soltou antes do tempo longo: clique
            enviar_evento(b->evt_clique, ORIGEM_BOTOES);
        }
    }
    if (b->estavel && b->longo_ms > 0 && !b->longo_enviado &&
        agora - b->apertou_em >= b->longo_ms) {
        b->longo_enviado = true;                   // segurou: evento sai ainda apertado
        enviar_evento(b->evt_longo, ORIGEM_BOTOES);
    }
}

void task_botoes(void *pvParameters)
{
    params_botoes_t *params = (params_botoes_t *)pvParameters;
    int64_t agora = agora_ms();

    botao_t bt1 = { .ler = botao1_pressionado, .longo_ms = params->longo_ms,
                    .evt_clique = EVT_BT1_CLIQUE, .evt_longo = EVT_BT1_LONGO };
    botao_t bt2 = { .ler = botao2_pressionado,
                    .evt_clique = EVT_BT2_CLIQUE };
    botao_t dip = { .ler = chave_dip_ligada };

    // Botão já apertado no boot não gera clique
    botao_t *todos[] = { &bt1, &bt2, &dip };
    for (int i = 0; i < 3; i++) {
        todos[i]->bruto = todos[i]->estavel = todos[i]->ler();
        todos[i]->longo_enviado = true;
        todos[i]->mudou_em = agora;
    }

    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.chave_dip = dip.estavel;
    xSemaphoreGive(mutex_sistema);
    printf("[task_botoes] Chave DIP no boot: %s\n", dip.estavel ? "ON" : "OFF");
    enviar_evento(dip.estavel ? EVT_DIP_LIGOU : EVT_DIP_DESLIGOU, ORIGEM_BOTOES);

    TickType_t ultimo_acordar = xTaskGetTickCount();
    while (1) {
        agora = agora_ms();
        atualizar_botao(&bt1, agora, params->debounce_ms);
        atualizar_botao(&bt2, agora, params->debounce_ms);

        if (debounce(&dip, agora, params->debounce_ms)) {
            xSemaphoreTake(mutex_sistema, portMAX_DELAY);
            sistema.chave_dip = dip.estavel;
            xSemaphoreGive(mutex_sistema);
            enviar_evento(dip.estavel ? EVT_DIP_LIGOU : EVT_DIP_DESLIGOU, ORIGEM_BOTOES);
        }
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
