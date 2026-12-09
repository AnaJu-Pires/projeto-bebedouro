/* desenhos.h - ilustrações do bebedouro para o OLED (copo, torneira, carinhas, ícones) */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    CARA_FELIZ,
    CARA_SORRISAO,       // boca aberta, olhos fechados de alegria (^ ^)
    CARA_TRISTE,
    CARA_DORMINDO,
    CARA_CONCENTRADA,    // boca reta e gotinha de suor
    CARA_SURPRESA,       // boca em "o"
    CARA_APAIXONADA,     // olhos de coração
    CARA_PISCANDO,
} expressao_t;

// Rosto redondo de raio r centrado em (cx, cy). 'quadro' anima piscadas e detalhes.
void desenho_carinha(int cx, int cy, int r, expressao_t expressao, uint32_t quadro);

// Copo de 20x26 px: canto superior esquerdo em (x, y). nivel_pct = água dentro (0..100).
// gelada = desenha cubos de gelo boiando.
void desenho_copo(int x, int y, int nivel_pct, bool gelada, uint32_t quadro);

// Bico (torneira) com água caindo até y_fim. vazao_pct 0..100: mais vazão = água descendo
// mais rápido e mais gotas; a partir de 75 % vira um fio contínuo. 0 = só o bico.
void desenho_gotejando(int x, int y_bico, int y_fim, uint32_t quadro, int vazao_pct);

// Termômetro vertical (x, y = topo), altura h, preenchido em pct
void desenho_termometro(int x, int y, int h, int pct);

// Barra de progresso com borda
void desenho_barra(int x, int y, int largura, int altura, int pct);

// Ícones pequenos
void icone_gota(int x, int y);       // 5x7
void icone_floco(int x, int y);      // 7x7 (refrigeração ligada)
void icone_coracao(int x, int y);    // 7x6

// "Zzz" subindo (bebedouro desligado)
void desenho_zzz(int x, int y, uint32_t quadro);

// Reservatório com nível
void desenho_tanque(int x, int y, int largura, int altura, int pct, uint32_t quadro);
