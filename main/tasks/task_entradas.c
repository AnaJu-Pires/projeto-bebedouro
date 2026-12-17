/*
 * task_entradas - ENTRADAS: botões BT1 e BT2, chave DIP e potenciômetro
 *
 * Prioridade 4 (a mais alta), núcleo 1, período de 10 ms.
 * Função: transformar o nível dos pinos em EVENTOS para a task_jogo. Ela não decide
 * nada do jogo, só avisa "BT1 foi clicado", "DIP desligou" etc. pela fila_eventos.
 *
 * Por que varredura e não interrupção?
 *   - o ressalto (bounce) do botão geraria várias interrupções seguidas para um aperto;
 *   - é preciso medir quanto tempo o botão ficou apertado (pressão longa de 1,5 s);
 *   - dentro de uma ISR não se pode usar mutex nem printf.
 *   Ler 3 pinos a cada 10 ms custa quase nada e é muito mais rápido que um dedo.
 *
 * O potenciômetro é lido a cada 50 ms (16 amostras, média sem a maior e a menor)
 * e o valor em % vai para a struct, onde a task_jogo usa como joystick.
 */
#include <stdio.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
#include "placa.h"

// Estado do filtro de cada botão (debounce por CONTAGEM / integrador).
// A cada 10 ms: leu apertado -> contador sobe; leu solto -> contador desce.
// O estado só vira APERTADO quando o contador chega ao topo (4 leituras = 40 ms)
// e só vira SOLTO quando volta a 0. O ressalto sobe e desce o contador no meio do
// caminho e nunca chega nas pontas, então não gera clique falso.
// "ler" é um ponteiro para função: o mesmo código serve para BT1, BT2 e DIP.
typedef struct {
    bool  (*ler)(void);         // função da placa.c que lê o pino
    uint8_t contador;           // 0 .. topo
    bool    apertado;           // estado já filtrado
    uint32_t ticks_apertado;    // quantos períodos está apertado (para a pressão longa)
    bool    longo_ja_saiu;      // a pressão longa já gerou evento neste aperto
} filtro_botao_t;

// Resultado de uma passada do filtro: nada mudou, acabou de apertar ou acabou de soltar
typedef enum { MUDOU_NADA = 0, MUDOU_APERTOU, MUDOU_SOLTOU } mudanca_t;

// Uma passada do filtro de debounce para um botão.
// 1) lê o pino e sobe/desce o contador (sem passar de 0 nem do topo);
// 2) se chegou ao topo e estava solto -> APERTOU; se chegou a 0 e estava apertado -> SOLTOU.
static mudanca_t filtrar(filtro_botao_t *f, uint8_t topo)
{
    if (f->ler()) { if (f->contador < topo) f->contador++; }
    else          { if (f->contador > 0)    f->contador--; }

    if (!f->apertado && f->contador == topo) { f->apertado = true;  return MUDOU_APERTOU; }
    if (f->apertado  && f->contador == 0)    { f->apertado = false; return MUDOU_SOLTOU; }
    return MUDOU_NADA;
}

// Transforma o botão filtrado em eventos de jogo:
//   - CLIQUE: soltou antes de 1,5 s -> enviar_evento(clique)
//   - LONGO : continua apertado por 1,5 s -> enviar_evento(longo) ainda com o botão
//             apertado, e o soltar depois NÃO vira clique (longo_ja_saiu = true).
// Com ticks_longo = 0 (BT2) não existe pressão longa.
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

// Filtro do potenciômetro (média aparada):
// lê 16 vezes o ADC, coloca cada leitura em ORDEM no vetor (ordenação por inserção:
// empurra as maiores para a direita até achar o lugar) e faz a média SEM a primeira
// (menor) e a última (maior). Um pico de ruído do ADC cai numa ponta e é descartado.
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

// Corpo da task: configuração inicial e depois o laço infinito a cada 10 ms
void task_entradas(void *pvParameters)
{
    params_entradas_t *params = (params_entradas_t *)pvParameters;
    // Converte o void* para a struct de parâmetros e calcula em "voltas" de 10 ms:
    // topo do filtro = 40 / 10 = 4; pressão longa = 1500 / 10 = 150 voltas
    const uint8_t  topo        = (uint8_t)(params->debounce_ms / params->periodo_ms);
    const uint32_t ticks_longo = params->longo_ms / params->periodo_ms;

    // Um filtro para cada entrada, cada um apontando para a função de leitura do seu pino
    filtro_botao_t bt1 = { .ler = botao1_pressionado };
    filtro_botao_t bt2 = { .ler = botao2_pressionado };
    filtro_botao_t dip = { .ler = chave_dip_ligada };

    // Cada filtro começa no nível atual do pino: um botão já apertado ao ligar não vira clique
    filtro_botao_t *todos[] = { &bt1, &bt2, &dip };
    for (size_t i = 0; i < sizeof(todos) / sizeof(todos[0]); i++) {
        todos[i]->apertado      = todos[i]->ler();
        todos[i]->contador      = todos[i]->apertado ? topo : 0;
        todos[i]->longo_ja_saiu = true;
    }

    // Informa como a DIP estava no boot e envia o evento correspondente: é assim que a
    // máquina já liga sozinha se a placa for energizada com a DIP em ON
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.chave_dip = dip.apertado;
    xSemaphoreGive(mutex_sistema);
    printf("[task_entradas] Chave DIP no boot: %s\n", dip.apertado ? "ON" : "OFF");
    enviar_evento(dip.apertado ? EVT_DIP_LIGOU : EVT_DIP_DESLIGOU, ORIGEM_BOTOES);

    // ciclo conta as voltas (para ler o POT a cada 5); ultimo_acordar é o marco do
    // vTaskDelayUntil, que mantém o período de 10 ms fixo
    uint32_t ciclo = 0;
    TickType_t ultimo_acordar = xTaskGetTickCount();
    while (1) {
        // BT1: clique (ficha / troca eixo / próxima tela) e longo (MODO TESTE)
        botao_de_jogo(&bt1, topo, ticks_longo, EVT_BT1_CLIQUE, EVT_BT1_LONGO);
        // BT2: só clique (nível / desce a garra)
        botao_de_jogo(&bt2, topo, 0,           EVT_BT2_CLIQUE, EVT_BT2_CLIQUE);
        // Estado filtrado dos botões na struct (o MODO TESTE mostra ao vivo)
        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        sistema.bt1_apertado = bt1.apertado;
        sistema.bt2_apertado = bt2.apertado;
        xSemaphoreGive(mutex_sistema);

        // DIP: usa só o filtro. Quando muda, atualiza a struct e envia LIGOU ou DESLIGOU
        if (filtrar(&dip, topo) != MUDOU_NADA) {
            xSemaphoreTake(mutex_sistema, portMAX_DELAY);
            sistema.chave_dip = dip.apertado;
            xSemaphoreGive(mutex_sistema);
            enviar_evento(dip.apertado ? EVT_DIP_LIGOU : EVT_DIP_DESLIGOU, ORIGEM_BOTOES);
        }

        // POT a cada 5 voltas (50 ms): converte 0..4095 em 0..100 % e grava na struct
        int media;
        if (ciclo++ % params->pot_a_cada == 0 && ler_potenciometro(params->pot_amostras, &media)) {
            int pct = media * 100 / (POT_ESCALA - 1);     // 0..4095 -> 0..100 %
            if (pct > 100) pct = 100;
            xSemaphoreTake(mutex_sistema, portMAX_DELAY);
            sistema.pot_bruto = media;
            sistema.pot_pct   = pct;
            xSemaphoreGive(mutex_sistema);
        }
        // Dorme até o próximo instante de 10 ms (vTaskDelayUntil: período fixo)
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
