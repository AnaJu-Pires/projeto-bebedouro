/*
 * desenhos.c - ilustrações feitas só com as primitivas do driver do OLED
 * (pixel, linha, círculo, retângulo e bitmaps pequenos). 'quadro' é o contador de
 * quadros da task_oled (~10 por segundo) e serve para animar.
 */
#include <math.h>
#include "desenhos.h"
#include "oled.h"

#define PI_F 3.14159265f


// ---------------- bitmaps (1 = pixel aceso, bit mais significativo à esquerda) ----------------
static const uint8_t bmp_gota[]          = { 0x20, 0x20, 0x70, 0x70, 0xF8, 0xF8, 0x70 };      // 5x7
static const uint8_t bmp_floco[]         = { 0x10, 0x92, 0x54, 0x38, 0x54, 0x92, 0x10 };      // 7x7 (floco de neve)
static const uint8_t bmp_coracao[]       = { 0x6C, 0xFE, 0xFE, 0x7C, 0x38, 0x10 };            // 7x6
static const uint8_t bmp_coracao_mini[]  = { 0x50, 0xF8, 0xF8, 0x70, 0x20 };                  // 5x5

void icone_gota(int x, int y)                  { oled_bitmap(x, y, bmp_gota, 5, 7, true); }
void icone_floco(int x, int y)                 { oled_bitmap(x, y, bmp_floco, 7, 7, true); }
void icone_coracao(int x, int y)               { oled_bitmap(x, y, bmp_coracao, 7, 6, true); }

// Arco de circunferência de 'de' a 'ate' graus (0° = direita, 90° = para baixo)
static void arco(int cx, int cy, float r, int de, int ate, bool cor){
    for (int a = de; a <= ate; a += 4) {
        float rad = a * PI_F / 180.0f;
        oled_pixel(cx + (int)lroundf(r * cosf(rad)), cy + (int)lroundf(r * sinf(rad)), cor);
    }
}

// ---------------- carinhas ----------------

void desenho_carinha(int cx, int cy, int r, expressao_t expressao, uint32_t quadro){
    oled_circulo_cheio(cx, cy, r, false);   // apaga o fundo
    oled_circulo(cx, cy, r, true);

    int ex  = r / 3;                 // distância dos olhos ao centro
    int ey  = cy - r / 4;
    int er  = r >= 12 ? 2 : 1;       // raio dos olhos
    bool piscou = (quadro % 45) < 2; // pisca rapidinho de vez em quando

    // ---- olhos ----
    switch (expressao) {
    case CARA_DORMINDO:
        for (int lado = -1; lado <= 1; lado += 2) {
            arco(cx + lado * ex, ey - 1, er + 1, 20, 160, true);   // pálpebra fechada (curva para baixo)
        }
        break;
    case CARA_SORRISAO:
        for (int lado = -1; lado <= 1; lado += 2) {               // olhos "^ ^"
            int x = cx + lado * ex;
            oled_linha(x - er - 1, ey + 1, x, ey - er, true);
            oled_linha(x, ey - er, x + er + 1, ey + 1, true);
        }
        break;
    case CARA_APAIXONADA:
        for (int lado = -1; lado <= 1; lado += 2) {
            oled_bitmap(cx + lado * ex - 2, ey - 2, bmp_coracao_mini, 5, 5, true);
        }
        break;
    case CARA_SURPRESA:
        for (int lado = -1; lado <= 1; lado += 2) {
            oled_circulo(cx + lado * ex, ey, er + 1, true);
            oled_pixel(cx + lado * ex, ey, true);
        }
        break;
    case CARA_PISCANDO:
        oled_circulo_cheio(cx - ex, ey, er, true);
        oled_linha_h(cx + ex - er - 1, ey, 2 * er + 3, true);
        break;
    default:   // feliz, triste, concentrada
        for (int lado = -1; lado <= 1; lado += 2) {
            if (piscou) oled_linha_h(cx + lado * ex - er, ey, 2 * er + 1, true);
            else        oled_circulo_cheio(cx + lado * ex, ey, er, true);
        }
        break;
    }

    // ---- boca e detalhes ----
    float rb = r * 0.5f;
    switch (expressao) {
    case CARA_FELIZ:
    case CARA_APAIXONADA:
    case CARA_PISCANDO:
        arco(cx, cy, rb, 25, 155, true);
        break;
    case CARA_SORRISAO:
        for (int dy = 0; dy <= (int)rb; dy++) {                   // meia-lua cheia
            int meia = (int)sqrtf(rb * rb - dy * dy);
            oled_linha_h(cx - meia, cy + r / 8 + dy, 2 * meia + 1, true);
        }
        break;
    case CARA_TRISTE: {
        arco(cx, cy + (int)(r * 0.8f), r * 0.4f, 205, 335, true);
        int y_lagrima = ey + er + 2 + (int)(quadro % 8);         // lágrima escorrendo
        if (y_lagrima < cy + r - 2) {
            oled_pixel(cx - ex, y_lagrima, true);
            oled_pixel(cx - ex, y_lagrima + 1, true);
        }
        break;
    }
    case CARA_DORMINDO: {
        int rr = (quadro / 5) % 2 ? 2 : 1;                       // boquinha "respirando"
        oled_circulo(cx, cy + r / 2, rr, true);
        break;
    }
    case CARA_CONCENTRADA: {
        oled_linha_h(cx - r / 4, cy + r / 2, r / 2 + 1, true);
        int gx = cx + (int)(r * 0.75f), gy = cy - r / 2 + (int)((quadro / 3) % 3);
        oled_bitmap(gx, gy, bmp_gota, 5, 7, true);              // gotinha de suor
        break;
    }
    case CARA_SURPRESA:
        oled_circulo(cx, cy + r / 2, r / 6 + 1, true);
        break;
    }
}

// ---------------- copo ----------------

void desenho_copo(int x, int y, int nivel_pct, bool gelada, uint32_t quadro){
    // Copo de 20x26 px, mais largo em cima (trapézio): canto superior esquerdo em (x, y)
    const int altura = 26;
    oled_linha(x, y, x + 3, y + altura - 1, true);              // lateral esquerda
    oled_linha(x + 19, y, x + 16, y + altura - 1, true);        // lateral direita
    oled_linha_h(x + 3, y + altura - 1, 14, true);              // fundo
    oled_linha_h(x + 3, y + altura - 2, 14, true);              // fundo grosso

    if (nivel_pct > 100) nivel_pct = 100;
    if (nivel_pct > 0) {
        int util   = altura - 4;
        int linhas = (util * nivel_pct + 99) / 100;
        int topo   = y + altura - 2 - linhas;
        for (int yy = topo; yy < y + altura - 2; yy++) {
            int recuo = (yy - y) * 3 / altura + 1;              // acompanha a parede inclinada
            for (int xx = x + recuo + 1; xx < x + 19 - recuo; xx++) {
                // água pontilhada; a superfície ondula
                if (yy == topo) {
                    if ((xx + (int)quadro) % 4 != 0) oled_pixel(xx, yy, true);
                } else if ((xx + yy) % 2 == 0) {
                    oled_pixel(xx, yy, true);
                }
            }
        }
        if (gelada && nivel_pct > 30) {                         // cubos de gelo boiando
            int gy = topo + 2 + (int)((quadro / 6) % 2);
            oled_retangulo_cheio(x + 5, gy, 4, 4, false);
            oled_retangulo(x + 5, gy, 4, 4, true);
            oled_retangulo_cheio(x + 11, gy + 1, 4, 4, false);
            oled_retangulo(x + 11, gy + 1, 4, 4, true);
        }
    }
}

void desenho_gotejando(int x, int y_bico, int y_fim, uint32_t quadro, int vazao_pct){
    // Bico da torneira do bebedouro
    oled_retangulo_cheio(x - 5, y_bico - 4, 11, 3, true);
    oled_retangulo_cheio(x - 2, y_bico - 1, 5, 2, true);

    int altura = y_fim - y_bico - 2;
    if (altura <= 0 || vazao_pct <= 0) return;
    if (vazao_pct > 100) vazao_pct = 100;

    // Quanto maior a vazão, mais rápido a água desce: 1 px/quadro (1 %) até 6 px/quadro (100 %)
    uint32_t descida = quadro * (uint32_t)(1 + vazao_pct * 5 / 100);

    if (vazao_pct >= 75) {
        // vazão alta: fio contínuo de água; as falhas descem na velocidade da água
        int fase = (int)(descida % 7);
        for (int yy = y_bico + 1; yy < y_fim; yy++) {
            if ((yy - fase + 7) % 7 != 0) oled_pixel(x, yy, true);
        }
        return;
    }
    int gotas = 2 + vazao_pct * 3 / 100;   // 2 a 4 gotas no ar
    for (int k = 0; k < gotas; k++) {
        int yy = y_bico + 2 + (int)((descida + (uint32_t)(k * altura / gotas)) % (uint32_t)altura);
        oled_pixel(x, yy, true);
        oled_pixel(x, yy + 1, true);
    }
}

// ---------------- instrumentos ----------------

void desenho_termometro(int x, int y, int h, int pct){
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    int tubo = h - 8;
    oled_retangulo_arredondado(x, y, 7, tubo, true);
    oled_circulo_cheio(x + 3, y + h - 5, 4, true);
    int util = tubo - 3;
    int cheio = util * pct / 100;
    oled_retangulo_cheio(x + 2, y + tubo - cheio - 1, 3, cheio + 2, true);
    for (int marca = y + 3; marca < y + tubo - 2; marca += 5) {
        oled_linha_h(x + 8, marca, 2, true);
    }
}

void desenho_barra(int x, int y, int largura, int altura, int pct){
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    oled_retangulo(x, y, largura, altura, true);
    int cheio = (largura - 4) * pct / 100;
    oled_retangulo_cheio(x + 2, y + 2, cheio, altura - 4, true);
}

void desenho_zzz(int x, int y, uint32_t quadro){
    for (int i = 0; i < 2; i++) {
        int fase = (int)((quadro / 2 + i * 10) % 20);    // cada "z" sobe e some
        int escala = fase > 10 ? 2 : 1;
        oled_texto(x + fase / 2, y + 12 - fase, "z", escala, true);
    }
}

void desenho_tanque(int x, int y, int largura, int altura, int pct, uint32_t quadro){
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    oled_retangulo(x, y, largura, altura, true);
    int util  = altura - 4;
    int cheio = util * pct / 100;
    int topo  = y + 2 + util - cheio;
    for (int yy = topo; yy < y + altura - 2; yy++) {
        // água "pontilhada" para não parecer café
        for (int xx = x + 2; xx < x + largura - 2; xx++) {
            if (yy == topo || ((xx + yy) % 2 == 0)) oled_pixel(xx, yy, true);
        }
    }
    if (cheio > 2) {   // ondinha na superfície
        for (int xx = x + 2; xx < x + largura - 2; xx++) {
            oled_pixel(xx, topo - 1 + ((xx + (int)quadro) % 4 == 0 ? 0 : 1), true);
        }
    }
}
