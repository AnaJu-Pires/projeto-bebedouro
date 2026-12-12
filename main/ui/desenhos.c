/*
 * desenhos.c - ilustrações da máquina de pelúcia, feitas só com as primitivas do OLED
 * (pixel, linha, círculo, retângulo e bitmaps pequenos). 'quadro' é o contador de
 * quadros da task_display (~10 por segundo) e serve para animar.
 */
#include <math.h>
#include "desenhos.h"
#include "oled.h"

#define PI_F 3.14159265f


// ---------------- bitmaps (1 = pixel aceso, bit mais significativo à esquerda) ----------------
static const uint8_t bmp_gota[]          = { 0x20, 0x20, 0x70, 0x70, 0xF8, 0xF8, 0x70 };      // 5x7
static const uint8_t bmp_coracao[]       = { 0x6C, 0xFE, 0xFE, 0x7C, 0x38, 0x10 };            // 7x6
static const uint8_t bmp_coracao_mini[]  = { 0x50, 0xF8, 0xF8, 0x70, 0x20 };                  // 5x5

void icone_gota(int x, int y)                  { oled_bitmap(x, y, bmp_gota, 5, 7, true); }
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

// ---------------- pelúcias ----------------

// Pelúcias pequenas 8x8 (vista de cima no campo). Os "buracos" são os olhos e o focinho.
static const uint8_t bmp_pelucias[PELUCIA_TIPOS][8] = {
    [PELUCIA_URSO]   = { 0x66, 0xFF, 0xFF, 0xDB, 0xFF, 0xE7, 0x7E, 0x3C },   // orelhas redondas
    [PELUCIA_COELHO] = { 0x24, 0x24, 0x24, 0x7E, 0xDB, 0xFF, 0xE7, 0x7E },   // orelhas compridas
    [PELUCIA_GATO]   = { 0x81, 0xC3, 0xFF, 0xDB, 0xFF, 0xE7, 0x7E, 0x3C },   // orelhas pontudas
};

void desenho_pelucia_mini(int cx, int cy, tipo_pelucia_t tipo, bool cor){
    oled_bitmap(cx - 4, cy - 4, bmp_pelucias[tipo % PELUCIA_TIPOS], 8, 8, cor);
}

void desenho_urso(int cx, int cy, int r, expressao_t expressao, uint32_t quadro){
    // Orelhas (desenhadas antes: a carinha apaga o que ficar dentro do rosto)
    int ox = r * 7 / 10, oy = r * 3 / 4, ro = r / 3 + 1;
    for (int lado = -1; lado <= 1; lado += 2) {
        oled_circulo_cheio(cx + lado * ox, cy - oy, ro, true);
        oled_circulo_cheio(cx + lado * ox, cy - oy, ro - 2, false);
        oled_pixel(cx + lado * ox, cy - oy, true);
    }
    desenho_carinha(cx, cy, r, expressao, quadro);
}

// ---------------- garra ----------------

// Mira da garra vista de cima: cruz no centro e círculo pontilhado = zona de pegada
void desenho_garra_topo(int cx, int cy, int raio_zona, uint32_t quadro){
    for (int a = 0; a < 360; a += 15) {                       // círculo pontilhado girando
        int ang = a + (int)(quadro * 5) % 15;
        float rad = ang * PI_F / 180.0f;
        oled_pixel(cx + (int)lroundf(raio_zona * cosf(rad)), cy + (int)lroundf(raio_zona * sinf(rad)), true);
    }
    oled_retangulo_cheio(cx - 3, cy - 3, 7, 7, false);        // fundo limpo para a garra
    oled_linha_h(cx - 3, cy, 7, true);
    oled_linha_v(cx, cy - 3, 7, true);
    oled_retangulo(cx - 1, cy - 1, 3, 3, true);
}

// Garra vista de lado. (x, y) = ponto onde o cabo prende. abertura 0 = fechada, 100 = aberta.
void desenho_garra_lado(int x, int y, int abertura){
    if (abertura < 0) abertura = 0;
    if (abertura > 100) abertura = 100;
    oled_retangulo_cheio(x - 4, y, 9, 3, true);               // corpo
    int abre = 2 + abertura * 5 / 100;                        // quanto os braços se afastam
    for (int lado = -1; lado <= 1; lado += 2) {
        int x_cotovelo = x + lado * (3 + abre);
        int x_ponta    = x + lado * (abertura > 30 ? 2 + abre / 2 : 1);
        oled_linha(x + lado * 3, y + 3, x_cotovelo, y + 7, true);
        oled_linha(x_cotovelo, y + 7, x_ponta, y + 11, true);
    }
}

// Monte de pelúcias no fundo da máquina (vista de lado), a partir de x, com a base em y
void desenho_monte(int x, int y, int largura){
    int tipo = 0;
    for (int px = x + 4; px < x + largura - 3; px += 9) {
        desenho_pelucia_mini(px, y - 4, (tipo_pelucia_t)(tipo++ % PELUCIA_TIPOS), true);
        if (px + 9 < x + largura - 8) {
            desenho_pelucia_mini(px + 4, y - 11, (tipo_pelucia_t)(tipo % PELUCIA_TIPOS), true);
        }
    }
}

// ---------------- ícones ----------------

static const uint8_t bmp_vento[]  = { 0x0C, 0x12, 0x02, 0xFC, 0x00, 0xF8, 0x04, 0x18 };  // 7x8
static const uint8_t bmp_trofeu[] = { 0xFE, 0xFE, 0xFE, 0x7C, 0x38, 0x10, 0x38, 0x7C };  // 7x8
static const uint8_t bmp_raio[]   = { 0x18, 0x30, 0x60, 0xFC, 0x18, 0x30, 0x60, 0x40 };  // 6x8

void icone_vento(int x, int y)  { oled_bitmap(x, y, bmp_vento, 7, 8, true); }
void icone_trofeu(int x, int y) { oled_bitmap(x, y, bmp_trofeu, 7, 8, true); }
void icone_raio(int x, int y)   { oled_bitmap(x, y, bmp_raio, 6, 8, true); }
