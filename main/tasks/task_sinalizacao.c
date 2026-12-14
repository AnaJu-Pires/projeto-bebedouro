/*
 * task_sinalizacao - grupo FEEDBACK: 3 LEDs (GPIO 26/27/14) e buzzer ativo (GPIO13 -> Q2)
 *
 * Periódica (params->periodo_ms = 10 ms). Nenhum delay bloqueante: os LEDs e o buzzer
 * são controlados por TEMPO (como o "ultimoBlinkRadar" do projeto original), então um
 * som longo não congela o pisca dos LEDs, e vice-versa.
 *
 * LEDs (cores em config_pelucia.h):
 *   STANDBY    acende só o LED da dificuldade: verde = fácil, azul = normal, vermelho = difícil
 *   JOGANDO    vermelho = movendo eixo X, azul = movendo eixo Y (igual ao original)
 *              verde, FÁCIL/NORMAL: aceso = GARRA TURBO ativa
 *              verde, DIFÍCIL: RADAR do eixo que está sendo movido (como no original): pisca
 *              mais rápido perto da pelúcia, aceso fixo quando aquele eixo está na margem (no turbo o radar fica "nervoso": pisca no dobro da velocidade)
 *   GARRA      descendo/subindo: corrida de LEDs | fechando: todos acesos
 *   RESULTADO  prêmio: festa (todos piscando) | derrota: vermelho piscando devagar
 *   RESFRIANDO vermelho "respirando" (bobina quente)
 *   DESLIGADO  tudo apagado
 *
 * Buzzer: é ATIVO (tom fixo, não toca notas). As músicas do original viraram RITMOS
 * de bipes. Os pedidos chegam pela fila_sons e são tocados um de cada vez.
 * Obs.: o buzzer é 5 V e só toca com a fonte de bancada ligada (não pelo USB).
 */
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
#include "jogo.h"
#include "placa.h"

// ---------------- ritmos do buzzer ----------------
typedef struct { uint16_t ligado_ms, desligado_ms; } bipe_t;
typedef struct { const bipe_t *bipes; int qtd; } ritmo_t;

#define RITMO(...) { .bipes = (const bipe_t[]){ __VA_ARGS__ }, \
                     .qtd = sizeof((const bipe_t[]){ __VA_ARGS__ }) / sizeof(bipe_t) }

static const ritmo_t ritmos[SOM_QTD] = {
    [SOM_CLIQUE]         = RITMO({60, 0}),
    [SOM_LIGAR]          = RITMO({60, 60}, {60, 60}, {150, 0}),
    [SOM_DESLIGAR]       = RITMO({150, 60}, {60, 0}),
    [SOM_FICHA]          = RITMO({100, 50}, {300, 0}),                 // igual ao original
    [SOM_TIC]            = RITMO({40, 0}),
    [SOM_TEMPO_ESGOTADO] = RITMO({400, 100}, {400, 0}),
    [SOM_GARRA]          = RITMO({70, 80}, {70, 80}, {70, 80}, {70, 0}),
    [SOM_PEGOU]          = RITMO({45, 45}, {45, 45}, {45, 45}, {45, 0}),
    [SOM_ESCORREGOU]     = RITMO({500, 0}),
    [SOM_VITORIA]        = RITMO({150, 150}, {150, 150}, {150, 150}, {150, 150}, {400, 0}),
    [SOM_DERROTA]        = RITMO({300, 100}, {300, 100}, {300, 100}, {600, 0}),
    [SOM_RECORDE]        = RITMO({80, 60}, {80, 60}, {80, 60}, {80, 60}, {80, 60},
                                 {80, 60}, {500, 0}),
    [SOM_TURBO]          = RITMO({30, 30}, {30, 30}, {30, 30}, {30, 30}, {30, 30}, {200, 0}),
    [SOM_NEGADO]         = RITMO({250, 0}),
};

typedef struct {
    const ritmo_t *ritmo;   // NULL = buzzer livre
    int            indice;
    bool           ligado;
    int64_t        proximo_ms;
} tocador_t;

static void tocador_passo(tocador_t *t, int64_t agora, uint32_t pausa_ms)
{
    if (t->ritmo == NULL) {
        som_t som;
        if (xQueueReceive(fila_sons, &som, 0) != pdTRUE || som >= SOM_QTD) return;
        t->ritmo = &ritmos[som];
        t->indice = 0;
        t->ligado = true;
        buzzer_definir(true);
        t->proximo_ms = agora + t->ritmo->bipes[0].ligado_ms;
        return;
    }
    if (agora < t->proximo_ms) return;

    const bipe_t *b = &t->ritmo->bipes[t->indice];
    if (t->ligado) {                                  // fim do bipe: silêncio
        buzzer_definir(false);
        t->ligado = false;
        bool ultimo = t->indice == t->ritmo->qtd - 1;
        t->proximo_ms = agora + (ultimo ? pausa_ms : b->desligado_ms);
    } else if (++t->indice < t->ritmo->qtd) {         // próximo bipe
        buzzer_definir(true);
        t->ligado = true;
        t->proximo_ms = agora + t->ritmo->bipes[t->indice].ligado_ms;
    } else {
        t->ritmo = NULL;                              // acabou o ritmo
    }
}

// ---------------- LEDs ----------------
static bool piscando(int64_t agora, uint32_t meio_periodo_ms)
{
    return (agora / meio_periodo_ms) % 2 == 0;
}

static void leds(bool vermelho, bool verde, bool azul)
{
    leds_definir(LED_VERMELHO, vermelho);
    leds_definir(LED_VERDE, verde);
    leds_definir(LED_AZUL, azul);
}

static void atualizar_leds(const dados_compartilhados_t *s, int64_t agora, bool *radar,
                           int64_t *radar_ms)
{
    int64_t no_estado = agora - s->estado_desde_ms;
    switch (s->estado) {
    case ESTADO_DESLIGADO:
        leds(false, false, false);
        break;

    case ESTADO_STANDBY:
        leds(s->dificuldade == DIF_DIFICIL, s->dificuldade == DIF_FACIL,
             s->dificuldade == DIF_NORMAL);
        break;

    case ESTADO_JOGANDO: {
        // FÁCIL/NORMAL: as pelúcias aparecem no OLED, então o LED verde não é radar:
        // ele acende quando a GARRA TURBO está ativa (soprou no DHT11).
        if (!jogo_pelucias_escondidas(s->dificuldade)) {
            leds(!s->eixo_y, s->turbo, s->eixo_y);
            break;
        }
        // DIFÍCIL: radar no LED verde (igual ao original: map(distancia) -> velocidade do pisca)
        float margem = jogo_margem(s->dificuldade, s->turbo);
        if (s->distancia_radar <= margem) {
            *radar = true;
        } else {
            uint32_t meio = jogo_radar_meio_periodo_ms(s->distancia_radar);
            if (s->turbo) meio /= 2;
            if (agora - *radar_ms >= meio) {
                *radar_ms = agora;
                *radar = !*radar;
            }
        }
        leds(!s->eixo_y, *radar, s->eixo_y);
        break;
    }

    case ESTADO_GARRA:
        if (s->fase == FASE_FECHANDO) {
            leds(true, true, true);
        } else {
            int passo = (int)((no_estado / 120) % 3);   // corrida vermelho -> verde -> azul
            leds(passo == 0, passo == 1, passo == 2);
        }
        break;

    case ESTADO_RESULTADO:
        if (s->ganhou) {
            int passo = (int)((no_estado / 150) % 4);   // festa
            leds(passo != 1, passo != 2, passo != 3);
        } else {
            leds(piscando(agora, 400), false, false);
        }
        break;

    case ESTADO_RESFRIANDO:
        leds((agora % 1000) < 150, false, false);       // vermelho "respirando"
        break;
    }
}

void task_sinalizacao(void *pvParameters)
{
    params_sinalizacao_t *params = (params_sinalizacao_t *)pvParameters;
    tocador_t tocador = { 0 };
    bool radar = false;
    int64_t radar_ms = 0;
    dados_compartilhados_t s;

    TickType_t ultimo_acordar = xTaskGetTickCount();
    while (1) {
        int64_t agora = agora_ms();
        copiar_sistema(&s);
        atualizar_leds(&s, agora, &radar, &radar_ms);
        tocador_passo(&tocador, agora, params->pausa_entre_sons_ms);
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
