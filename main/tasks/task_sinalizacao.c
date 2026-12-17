/*
 * task_sinalizacao - FEEDBACK: 3 LEDs (vermelho, verde, azul) e buzzer ativo
 *
 * Prioridade 2, núcleo 1, período de 10 ms. Nenhum delay travando: LEDs e buzzer são
 * controlados pelo RELÓGIO (agora_ms), então um som longo não congela o pisca dos LEDs.
 *
 * LEDs (escolhidos pelo estado da máquina, lido de uma cópia da struct):
 *   STANDBY   LED do nível: verde = fácil, azul = normal, vermelho = difícil
 *   JOGANDO   vermelho = eixo X, azul = eixo Y; verde = turbo (fácil/normal) ou radar (difícil)
 *   GARRA     "corrida" de cores; todos acesos no fechamento
 *   RESULTADO festa (ganhou) ou vermelho piscando (perdeu)
 *   DESCANSO  vermelho "respirando";  TESTE: um LED por vez;  DESLIGADO: tudo apagado
 *
 * Buzzer: os pedidos chegam pela fila_sons e são tocados um de cada vez.
 * Precisa da fonte de bancada (o buzzer é alimentado em 5 V pela placa).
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

// "Partituras" do buzzer. O buzzer é ATIVO: tem tom fixo e só liga ou desliga.
// Cada som é um texto em que cada caractere vale 30 ms: 'x' = ligado, '.' = desligado.
// Ex.: "xx..xx" = bipe de 60 ms, pausa de 60 ms, bipe de 60 ms.
// [SOM_X] = "..." coloca cada partitura na posição do número do seu som.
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

// O "tocador": aponta para o caractere atual da partitura e guarda quando avançar
typedef struct {
    const char *nota;       // caractere atual da partitura (NULL = buzzer livre)
    int64_t     proximo_ms; // quando avançar
} tocador_t;

// Um passo do tocador (chamado a cada 10 ms):
//   - ainda não deu a hora? volta;
//   - livre? pega o próximo som da fila_sons SEM esperar (timeout 0);
//   - fim do texto ('\0')? desliga e dá uma pausa antes do próximo som;
//   - senão liga/desliga conforme o caractere e marca a próxima troca para daqui a 30 ms.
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

// Pisca pelo relógio: alterna verdadeiro/falso a cada meio período, sem delay
static bool piscando(int64_t agora, uint32_t meio_periodo_ms)
{
    return (agora / meio_periodo_ms) % 2 == 0;
}

// Acende/apaga os 3 LEDs de uma vez
static void leds(bool vermelho, bool verde, bool azul)
{
    leds_definir(LED_VERMELHO, vermelho);
    leds_definir(LED_VERDE, verde);
    leds_definir(LED_AZUL, azul);
}

// Escolhe os LEDs de acordo com o estado da máquina.
// radar e radar_ms guardam se o verde do radar está aceso e quando trocou pela última vez.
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
        // Fácil/normal: vermelho = eixo X, azul = eixo Y, verde = turbo ligado
        if (!jogo_pelucias_escondidas(s->dificuldade)) {
            leds(!s->eixo_y, s->turbo, s->eixo_y);
            break;
        }
        // Difícil: o verde vira RADAR. Dentro da margem fica aceso fixo; fora, pisca com
        // meio período proporcional à distância (mais perto = mais rápido; turbo = 2x)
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

// Corpo da task: a cada 10 ms copia a struct, atualiza os LEDs e dá um passo no buzzer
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
        copiar_sistema(&s);     // copia a struct (mutex só pelo tempo da cópia)
        atualizar_leds(&s, agora, &radar, &radar_ms);
        tocador_passo(&tocador, agora, params->pausa_entre_sons_ms);
        esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
    }
}
