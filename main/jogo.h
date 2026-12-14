/*
 * jogo.h - regras do jogo de garra, sem nada de FreeRTOS nem de hardware.
 *
 * Funções "puras": recebem números e devolvem números. Por isso dá para explicar
 * (e testar no PC) cada regra separada da parte de tempo real.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "config_pelucia.h"

typedef enum {
    DIF_FACIL = 0,      // LED verde  (igual ao original)
    DIF_NORMAL,         // LED azul   (no original era o amarelo)
    DIF_DIFICIL,        // LED vermelho
    DIF_QTD
} dificuldade_t;

typedef enum {
    PELUCIA_URSO = 0,
    PELUCIA_COELHO,
    PELUCIA_GATO,
    PELUCIA_TIPOS
} tipo_pelucia_t;

typedef struct {
    uint8_t        x, y;    // 0..100
    tipo_pelucia_t tipo;
} pelucia_t;

typedef enum {
    PEGADA_ERROU = 0,       // longe demais: a garra fecha no vazio
    PEGADA_RASPAO,          // entre 1x e 2x a margem: pegou, mas pode escorregar
    PEGADA_FIRME,           // dentro da margem
} pegada_t;

// Gerador de números aleatórios usado pelo jogo (no ESP32 é o esp_random, por hardware)
typedef uint32_t (*gerador_aleatorio_t)(void);

const char *jogo_nome_dificuldade(dificuldade_t dif);
int   jogo_qtd_pelucias(dificuldade_t dif);

// DIFÍCIL: pelúcias escondidas no OLED e LED verde como radar
bool  jogo_pelucias_escondidas(dificuldade_t dif);
int   jogo_tempo_partida_s(dificuldade_t dif);

// Sorteia 'qtd' pelúcias sem deixar duas muito perto uma da outra
void  jogo_sortear_pelucias(pelucia_t *pelucias, int qtd, gerador_aleatorio_t aleatorio);

// Índice da pelúcia mais próxima de (x, y) e a distância até ela.
// por_eixo = false: distância em linha reta (Pitágoras), o círculo do OLED (fácil/normal)
// por_eixo = true:  maior erro entre os dois eixos, max(|dx|, |dy|): só é <= margem se
//                   os DOIS eixos estiverem dentro da margem (regra do original, difícil)
int   jogo_mais_perto(const pelucia_t *pelucias, int qtd, float x, float y, bool por_eixo,
                      float *distancia);

// Margem de acerto (unidades do campo). Turbo = margem x1,5.
float jogo_margem(dificuldade_t dif, bool turbo);

pegada_t jogo_avaliar_pegada(float distancia, float margem);

// Chance (0..100 %) de a pelúcia escorregar enquanto a garra sobe
int   jogo_chance_escorregar(dificuldade_t dif, pegada_t pegada, bool turbo);

uint32_t jogo_pontos(dificuldade_t dif, int segundos_restantes);

// Joystick: converte o POT (0..100 %) em velocidade com sinal (unidades/s).
// Zona morta no meio = 0; fora dela cresce de vel_min até vel_max no fim do curso.
float jogo_velocidade_joystick(int pot_pct, int zona_morta, float vel_min, float vel_max);

// Anda o eixo com a velocidade pedida, sem sair do campo (0..100). Devolve a nova
// posição e escreve a velocidade real (unidades/s, >= 0; vira 0 ao bater no limite).
float jogo_andar_eixo(float atual, float velocidade, float dt_s, float *velocidade_real);

// Meio período (ms) do pisca do LED radar: perto = rápido, longe = devagar (igual ao original)
uint32_t jogo_radar_meio_periodo_ms(float distancia);
