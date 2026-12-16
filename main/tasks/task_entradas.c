// task_entradas - lê BT1, BT2, DIP (a cada 10 ms) e o POT (a cada 50 ms).
// Prioridade mais alta (4) para não perder clique. Cada clique vira evento na fila_eventos.
// Botão por varredura + filtro de contagem, não interrupção: o bounce geraria várias
// interrupções e eu preciso medir quanto tempo ficou apertado (pressão longa de 1,5 s).
#include <stdio.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
#include "placa.h"

// debounce: apertado -> contador sobe, solto -> desce. Só muda de estado quando chega
// em 4 (40 ms) ou em 0. O bounce fica subindo e descendo no meio e não vira clique.
typedef struct {
    bool  (*ler)(void);         // função da placa.c que lê o pino
    uint8_t contador;           // 0 .. topo
    bool    apertado;           // estado já filtrado
    uint32_t ticks_apertado;    // quantos períodos está apertado (para a pressão longa)
    bool    longo_ja_saiu;      // a pressão longa já gerou evento neste aperto
} filtro_botao_t;

typedef enum { MUDOU_NADA = 0, MUDOU_APERTOU, MUDOU_SOLTOU } mudanca_t;

// roda o filtro de um botão e diz se ele acabou de apertar ou de soltar
static mudanca_t filtrar(filtro_botao_t *f, uint8_t topo)
{
    if (f->ler()) { if (f->contador < topo) f->contador++; }
    else          { if (f->contador > 0)    f->contador--; }

    if (!f->apertado && f->contador == topo) { f->apertado = true;  return MUDOU_APERTOU; }
    if (f->apertado  && f->contador == 0)    { f->apertado = false; return MUDOU_SOLTOU; }
    return MUDOU_NADA;
}

// clique = soltou antes de 1,5 s; longo = segurou 1,5 s (sai ainda apertado)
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
        f->longo_ja_saiu = true;
        enviar_evento(longo, ORIGEM_BOTOES);
    }
}

// POT: lê 16 vezes, ordena e tira a média sem a menor e a maior (some com pico do ADC)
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

    // começa o filtro no nível atual: botão já apertado ao ligar não vira clique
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
            int pct = media * 100 / (POT_ESCALA - 1);     // 0..4095 -> 0..100 %
            if (pct > 100) pct = 100;
            xSemaphoreTake(mutex_sistema, portMAX_DELAY);
            sistema.pot_bruto = media;
            sistema.pot_pct   = pct;
            xSemaphoreGive(mutex_sistema);
        }
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);   // vTaskDelayUntil: período fixo
    }
}
