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
 *   DESCANSO   vermelho "respirando" (garra passou do limite de uso)
 *   TESTE      teste das saídas: vermelho, verde e azul, um de cada vez
 *   DESLIGADO  tudo apagado
 *
 * Buzzer: é ATIVO (tom fixo, não toca notas). As músicas do original viraram
 * PARTITURAS de texto ('x' = liga, '.' = desliga, 30 ms cada). Os pedidos chegam pela
 * fila_sons e são tocados um de cada vez.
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

// ---------------- buzzer: "partituras" ----------------
// O buzzer é ATIVO: só liga e desliga. Cada som é uma PARTITURA em texto, em que cada
// caractere vale um "tempo" de PASSO_SOM_MS:
//     'x' = buzzer ligado     '.' = buzzer desligado
// Ex.: "xx..xx" = bipe de 60 ms, pausa de 60 ms, bipe de 60 ms. Fica fácil de ler e de
// mudar, e o tocador anda um caractere por vez, sem vTaskDelay.
#define PASSO_SOM_MS 30

static const char *const partituras[SOM_QTD] = {
    [SOM_CLIQUE]         = "xx",
    [SOM_LIGAR]          = "xx..xx..xxxxx",
    [SOM_DESLIGAR]       = "xxxxx..xx",
    [SOM_FICHA]          = "xxx..xxxxxxxxxx",                       // a ficha caindo
    [SOM_TIC]            = "x",
    [SOM_TEMPO_ESGOTADO] = "xxxxxxxxxxxxx...xxxxxxxxxxxxx",
    [SOM_GARRA]          = "xx..xx..xx..xx",                        // motor descendo
    [SOM_PEGOU]          = "x.x.x.x",
    [SOM_ESCORREGOU]     = "xxxxxxxxxxxxxxxxx",
    [SOM_VITORIA]        = "xxxxx.....xxxxx.....xxxxx.....xxxxx.....xxxxxxxxxxxxx",
    [SOM_DERROTA]        = "xxxxxxxxxx...xxxxxxxxxx...xxxxxxxxxx...xxxxxxxxxxxxxxxxxxxx",
    [SOM_RECORDE]        = "xxx..xxx..xxx..xxx..xxx..xxx..xxxxxxxxxxxxxxxxx",
    [SOM_TURBO]          = "x.x.x.x.x.xxxxxxx",
    [SOM_NEGADO]         = "xxxxxxxx",
};

typedef struct {
    const char *nota;       // caractere atual da partitura (NULL = buzzer livre)
    int64_t     proximo_ms; // quando avançar
} tocador_t;

static void tocador_passo(tocador_t *t, int64_t agora, uint32_t pausa_ms)
{
    if (agora < t->proximo_ms) return;
    if (t->nota == NULL) {                              // livre: pega o próximo pedido
        som_t som;
        if (xQueueReceive(fila_sons, &som, 0) != pdTRUE || som >= SOM_QTD) return;
        t->nota = partituras[som];
    }
    if (*t->nota == '\0') {                            // fim da partitura
        buzzer_definir(false);
        t->nota = NULL;
        t->proximo_ms = agora + pausa_ms;               // respiro entre dois sons
        return;
    }
    buzzer_definir(*t->nota == 'x');
    t->nota++;
    t->proximo_ms = agora + PASSO_SOM_MS;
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

    case ESTADO_DESCANSO:
        leds((agora % 1000) < 150, false, false);       // vermelho "respirando"
        break;

    case ESTADO_TESTE:                                  // teste das saídas: um LED por vez
        leds(s->teste_passo == 0, s->teste_passo == 1, s->teste_passo == 2);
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
