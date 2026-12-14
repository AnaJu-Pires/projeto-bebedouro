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

// ---------------- peças do "fliperama" ----------------

// Bitmap ampliado: cada pixel vira um quadrado escala x escala
static void bitmap_escala(int x, int y, const uint8_t *bmp, int largura, int altura, int escala){
    int bytes_linha = (largura + 7) / 8;
    for (int j = 0; j < altura; j++) {
        for (int i = 0; i < largura; i++) {
            if (bmp[j * bytes_linha + i / 8] & (0x80 >> (i % 8))) {
                oled_retangulo_cheio(x + i * escala, y + j * escala, escala, escala, true);
            }
        }
    }
}

void desenho_pelucia_grande(int cx, int cy, tipo_pelucia_t tipo, int escala){
    bitmap_escala(cx - 4 * escala, cy - 4 * escala, bmp_pelucias[tipo % PELUCIA_TIPOS], 8, 8, escala);
}

void desenho_trofeu_grande(int x, int y){
    bitmap_escala(x, y, bmp_trofeu, 7, 8, 3);
}

void desenho_moeda(int cx, int cy, int r){
    oled_circulo_cheio(cx, cy, r, false);
    oled_circulo(cx, cy, r, true);
    if (r >= 4) oled_circulo(cx, cy, r - 2, true);
    oled_linha_v(cx, cy - r / 2, r, true);              // o "1" da ficha
}

void desenho_power(int cx, int cy, int r){
    arco(cx, cy, (float)r, -60, 240, true);              // círculo aberto em cima
    oled_linha_v(cx, cy - r - 1, r + 1, true);           // tracinho
}

// Lâmpadas em volta de um retângulo: a cada quadro a luz "corre" uma posição
void desenho_lampadas(int x, int y, int largura, int altura, uint32_t quadro){
    int perimetro = 2 * (largura + altura), passo = 6, n = 0;
    for (int p = 0; p < perimetro; p += passo, n++) {
        int px, py;
        if (p < largura)                       { px = x + p;                         py = y; }
        else if (p < largura + altura)         { px = x + largura - 1;               py = y + (p - largura); }
        else if (p < 2 * largura + altura)     { px = x + largura - 1 - (p - largura - altura); py = y + altura - 1; }
        else                                   { px = x;                             py = y + altura - 1 - (p - 2 * largura - altura); }
        if ((n + (int)quadro) % 3 == 0) oled_retangulo_cheio(px - 1, py - 1, 3, 3, true);
        else                           oled_pixel(px, py, true);
    }
}

// Máquina de pelúcia vista de frente (x, y = canto do letreiro). acesa = vidro com pelúcias.
void desenho_maquina_frente(int x, int y, bool acesa, uint32_t quadro){
    // letreiro
    oled_retangulo(x - 2, y, 48, 11, true);
    oled_texto(x + 1, y + 2, "PELUCIA", 1, true);
    if (!acesa) {                                         // letreiro apagado: só o contorno
        for (int yy = y + 2; yy < y + 9; yy++)
            for (int xx = x + 1; xx < x + 44; xx++)
                if ((xx + yy) % 2) oled_pixel(xx, yy, false);
    } else {                                              // acesa: lâmpadas correndo no letreiro
        for (int i = 0; i < 12; i++) {
            if ((i + (int)quadro) % 3 == 0) {
                oled_pixel(x - 1 + i * 4, y - 2, true);
                oled_pixel(x - 1 + i * 4, y - 3, true);
            }
        }
    }
    // corpo e vidro
    oled_retangulo(x - 2, y + 11, 48, 42, true);
    oled_retangulo(x + 2, y + 14, 40, 24, true);
    oled_linha_h(x + 3, y + 16, 38, true);                // trilho
    // Apagada: garra parada no meio. Acesa: a garra passeia pelo trilho e o cabo sobe/desce
    int gx = x + 22, cabo = 7;
    if (acesa) {
        gx   = x + 22 + (int)lroundf(13.0f * sinf((float)quadro * 0.10f));
        cabo = 5 + (int)lroundf(3.0f * (1.0f + sinf((float)quadro * 0.23f)));
    }
    oled_linha_v(gx, y + 17, cabo, true);                 // cabo
    desenho_garra_lado(gx, y + 16 + cabo, 30);
    desenho_pelucia_mini(x + 9, y + 33, PELUCIA_URSO, true);
    desenho_pelucia_mini(x + 35, y + 33, PELUCIA_GATO, true);
    if (!acesa) {                                         // vidro escuro: apaga metade dos pixels
        for (int yy = y + 15; yy < y + 37; yy++)
            for (int xx = x + 3; xx < x + 41; xx++)
                if ((xx + yy) % 2) oled_pixel(xx, yy, false);
    }
    // painel: botões, saída de prêmios e fenda da ficha
    oled_circulo(x + 8, y + 44, 2, true);
    oled_circulo(x + 16, y + 44, 2, true);
    oled_retangulo(x + 27, y + 41, 12, 8, true);          // saída
    oled_linha_v(x + 42, y + 41, 6, true);                // fenda da ficha
    (void)quadro;
}

// Fumaça/vapor subindo a partir de (x, y): três fios ondulando
void desenho_vapor(int x, int y, uint32_t quadro){
    for (int fio = 0; fio < 3; fio++) {
        for (int k = 0; k < 14; k++) {
            int yy = y - k;
            float fase = (k + (int)quadro + fio * 5) * 0.6f;
            int xx = x + fio * 6 + (int)lroundf(2.0f * sinf(fase));
            if ((k + (int)quadro) % 5 != 0) oled_pixel(xx, yy, true);
        }
    }
}

// Confete caindo na tela inteira (posições pseudoaleatórias fixas, deslocadas pelo quadro)
void desenho_confete(uint32_t quadro){
    for (int i = 0; i < 26; i++) {
        uint32_t semente = (uint32_t)i * 2654435761u;
        int x  = (int)(semente % 128);
        int v  = 1 + (int)((semente >> 8) % 3);           // velocidade
        int y  = (int)((semente >> 16) % 64 + quadro * v) % 72 - 4;
        if ((i + (int)quadro / 2) % 2) oled_pixel(x, y, true), oled_pixel(x + 1, y + 1, true);
        else                           oled_linha_h(x, y, 2, true);
    }
}
