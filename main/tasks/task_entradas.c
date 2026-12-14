/*
 * task_entradas - grupo ENTRADAS: BT1 (SW1), BT2 (SW2), chave DIP (SW3) e potenciômetro (RV1)
 *
 * Periódica (params->periodo_ms = 10 ms), prioridade mais alta (4): nenhum clique se perde.
 *
 * Botões: debounce por tempo, sem vTaskDelay no meio. Cada ação vira um evento (struct)
 * na fila_eventos para a task_jogo:
 *   BT1 clique   -> EVT_BT1_CLIQUE   (standby: ficha | jogando: troca o eixo)
 *   BT1 segurado -> EVT_BT1_LONGO    (standby: próxima página de informação)
 *   BT2 clique   -> EVT_BT2_CLIQUE   (standby: dificuldade | jogando: desce a garra)
 *   DIP          -> EVT_DIP_LIGOU / EVT_DIP_DESLIGOU
 *
 * No projeto original os botões eram lidos por interrupção na borda de SUBIDA com
 * pull-down interno. Na placa do Gabriel os botões têm pull-up de 10 k e fecham para o
 * GND (apertado = 0), então aqui a lógica é invertida e a leitura é por varredura:
 * 10 ms de período com 40 ms de debounce separa clique curto de pressão longa,
 * o que a ISR por borda não fazia.
 *
 * Potenciômetro: a cada params->pot_a_cada períodos (50 ms) lê 16 amostras do ADC1_CH6
 * (GPIO34), descarta a maior e a menor e faz a média. O original fazia média móvel de 8.
 */
#include <stdio.h>
#include <stdbool.h>
#include <limits.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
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

// Média de 'amostras' leituras sem a maior e a menor (o ADC do ESP32 é ruidoso)
static bool ler_potenciometro(int amostras, int *media)
{
    int soma = 0, menor = INT_MAX, maior = INT_MIN, validas = 0;
    for (int i = 0; i < amostras; i++) {
        int bruto;
        if (pot_ler_bruto(&bruto) == ESP_OK) {
            soma += bruto;
            if (bruto < menor) menor = bruto;
            if (bruto > maior) maior = bruto;
            validas++;
        }
    }
    if (validas <= 2) return false;
    *media = (soma - menor - maior) / (validas - 2);
    return true;
}

void task_entradas(void *pvParameters)
{
    params_entradas_t *params = (params_entradas_t *)pvParameters;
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
    printf("[task_entradas] Chave DIP no boot: %s\n", dip.estavel ? "ON" : "OFF");
    enviar_evento(dip.estavel ? EVT_DIP_LIGOU : EVT_DIP_DESLIGOU, ORIGEM_BOTOES);

    uint32_t ciclo = 0;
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

        int media;
        if (ciclo++ % params->pot_a_cada == 0 && ler_potenciometro(params->pot_amostras, &media)) {
            int pct = media * 100 / (POT_ESCALA - 1);     // = map(valor, 0, 4095, 0, 100)
            if (pct > 100) pct = 100;
            xSemaphoreTake(mutex_sistema, portMAX_DELAY);
            sistema.pot_bruto = media;
            sistema.pot_pct   = pct;
            xSemaphoreGive(mutex_sistema);
        }
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
