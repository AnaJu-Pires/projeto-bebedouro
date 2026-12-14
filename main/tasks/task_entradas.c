/*
 * task_entradas - grupo ENTRADAS: BT1 (SW1), BT2 (SW2), chave DIP (SW3) e potenciômetro (RV1)
 *
 * Periódica (params->periodo_ms = 10 ms), prioridade mais alta (4): nenhum clique se perde.
 *
 * Botões: debounce por tempo, sem vTaskDelay no meio. Cada ação vira um evento (struct)
 * na fila_eventos para a task_jogo:
 *   BT1 clique   -> EVT_BT1_CLIQUE   (standby: ficha | jogando: troca o eixo)
 *   BT1 segurado -> EVT_BT1_LONGO    (standby: entra no MODO TESTE; no teste: sai)
 *   BT2 clique   -> EVT_BT2_CLIQUE   (standby: dificuldade | jogando: desce a garra)
 *   DIP          -> EVT_DIP_LIGOU / EVT_DIP_DESLIGOU
 *
 * No projeto original os botões eram lidos por interrupção na borda de SUBIDA com
 * pull-down interno. Na placa do Gabriel os botões têm pull-up de 10 k e fecham para o
 * GND (apertado = 0), então aqui a lógica é invertida e a leitura é por varredura
 * (10 ms) com um FILTRO DE CONTAGEM (integrador): o botão só muda de estado depois de
 * 4 leituras seguidas iguais (40 ms). Isso também separa clique curto de pressão longa,
 * o que a ISR por borda não fazia.
 *
 * Potenciômetro: a cada params->pot_a_cada períodos (50 ms) lê 16 amostras do ADC1_CH6
 * (GPIO34), ORDENA, descarta as duas pontas (menor e maior) e faz a média das 14 do meio
 * (média aparada). O original fazia média móvel de 8.
 */
#include <stdio.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
#include "placa.h"

// Filtro de CONTAGEM (integrador) para cada botão:
//   a cada 10 ms, leu "apertado" -> contador sobe; leu "solto" -> contador desce.
//   O estado só vira APERTADO quando o contador chega no topo (4 leituras = 40 ms)
//   e só vira SOLTO quando volta a zero. Um ressalto (bounce) sobe e desce o contador
//   no meio do caminho e nunca chega nas pontas, então não gera clique falso.
typedef struct {
    bool  (*ler)(void);         // função da placa.c que lê o pino
    uint8_t contador;           // 0 .. topo
    bool    apertado;           // estado já filtrado
    uint32_t ticks_apertado;    // quantos períodos está apertado (para a pressão longa)
    bool    longo_ja_saiu;      // a pressão longa já gerou evento neste aperto
} filtro_botao_t;

typedef enum { MUDOU_NADA = 0, MUDOU_APERTOU, MUDOU_SOLTOU } mudanca_t;

static mudanca_t filtrar(filtro_botao_t *f, uint8_t topo)
{
    if (f->ler()) { if (f->contador < topo) f->contador++; }
    else          { if (f->contador > 0)    f->contador--; }

    if (!f->apertado && f->contador == topo) { f->apertado = true;  return MUDOU_APERTOU; }
    if (f->apertado  && f->contador == 0)    { f->apertado = false; return MUDOU_SOLTOU; }
    return MUDOU_NADA;
}

// Botão de jogo: clique ao SOLTAR (se não foi longo) e longo ao completar o tempo
static void botao_de_jogo(filtro_botao_t *f, uint8_t topo, uint32_t ticks_longo,
                          tipo_evento_t clique, tipo_evento_t longo)
{
    mudanca_t m = filtrar(f, topo);
    if (m == MUDOU_APERTOU) {
        f->ticks_apertado = 0;
        f->longo_ja_saiu  = false;
    } else if (m == MUDOU_SOLTOU && !f->longo_ja_saiu) {
        enviar_evento(clique, ORIGEM_BOTOES);
    }
    if (f->apertado && ticks_longo > 0 && !f->longo_ja_saiu && ++f->ticks_apertado >= ticks_longo) {
        f->longo_ja_saiu = true;                    // segurou: o evento sai ainda apertado
        enviar_evento(longo, ORIGEM_BOTOES);
    }
}

// Filtro do POT: ordena as N leituras e faz a média SEM as duas pontas
// (a menor e a maior). É a "média aparada": um pico do ADC cai numa ponta e some.
static bool ler_potenciometro(int amostras, int *media)
{
    int v[32];
    int n = 0;
    if (amostras > 32) amostras = 32;
    for (int i = 0; i < amostras; i++) {
        int bruto;
        if (pot_ler_bruto(&bruto) != ESP_OK) continue;
        int j = n++;                                // ordenação por inserção
        while (j > 0 && v[j - 1] > bruto) { v[j] = v[j - 1]; j--; }
        v[j] = bruto;
    }
    if (n < 3) return false;
    long total = 0;
    for (int i = 1; i < n - 1; i++) total += v[i];  // pula v[0] (menor) e v[n-1] (maior)
    *media = (int)(total / (n - 2));
    return true;
}

void task_entradas(void *pvParameters)
{
    params_entradas_t *params = (params_entradas_t *)pvParameters;
    const uint8_t  topo        = (uint8_t)(params->debounce_ms / params->periodo_ms);
    const uint32_t ticks_longo = params->longo_ms / params->periodo_ms;

    filtro_botao_t bt1 = { .ler = botao1_pressionado };
    filtro_botao_t bt2 = { .ler = botao2_pressionado };
    filtro_botao_t dip = { .ler = chave_dip_ligada };

    // Começa com o filtro "cheio" no nível atual: botão já apertado no boot não vira clique
    filtro_botao_t *todos[] = { &bt1, &bt2, &dip };
    for (size_t i = 0; i < sizeof(todos) / sizeof(todos[0]); i++) {
        todos[i]->apertado      = todos[i]->ler();
        todos[i]->contador      = todos[i]->apertado ? topo : 0;
        todos[i]->longo_ja_saiu = true;
    }

    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.chave_dip = dip.apertado;
    xSemaphoreGive(mutex_sistema);
    printf("[task_entradas] Chave DIP no boot: %s\n", dip.apertado ? "ON" : "OFF");
    enviar_evento(dip.apertado ? EVT_DIP_LIGOU : EVT_DIP_DESLIGOU, ORIGEM_BOTOES);

    uint32_t ciclo = 0;
    TickType_t ultimo_acordar = xTaskGetTickCount();
    while (1) {
        botao_de_jogo(&bt1, topo, ticks_longo, EVT_BT1_CLIQUE, EVT_BT1_LONGO);
        botao_de_jogo(&bt2, topo, 0,           EVT_BT2_CLIQUE, EVT_BT2_CLIQUE);
        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        sistema.bt1_apertado = bt1.apertado;           // o MODO TESTE mostra ao vivo
        sistema.bt2_apertado = bt2.apertado;
        xSemaphoreGive(mutex_sistema);

        if (filtrar(&dip, topo) != MUDOU_NADA) {
            xSemaphoreTake(mutex_sistema, portMAX_DELAY);
            sistema.chave_dip = dip.apertado;
            xSemaphoreGive(mutex_sistema);
            enviar_evento(dip.apertado ? EVT_DIP_LIGOU : EVT_DIP_DESLIGOU, ORIGEM_BOTOES);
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
