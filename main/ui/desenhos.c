/*
 * desenhos.c - ilustrações da máquina de pelúcia, feitas só com as primitivas do OLED
 * (pixel, linha, círculo, retângulo e bitmaps pequenos). 'quadro' é o contador de
 * quadros da task_display (~10 por segundo) e serve para animar.
 */
#include <math.h>
#include "desenhos.h"
#include "oled.h"

#define PI_F 3.14159265f


// ---------------- barra de nível ----------------

// Barra no estilo fliperama: contorno e "blocos" de 3 px separados por 1 px.
void desenho_barra(int x, int y, int largura, int altura, int pct){
    pct = pct < 0 ? 0 : (pct > 100 ? 100 : pct);
    oled_retangulo(x, y, largura, altura, true);
    int blocos_max = (largura - 3) / 4;                      // cabem quantos blocos
    int blocos = (blocos_max * pct + 50) / 100;              // arredonda
    for (int b = 0; b < blocos; b++) {
        oled_retangulo_cheio(x + 2 + b * 4, y + 2, 3, altura - 4, true);
    }
}

// ---------------- pelúcias ----------------

// Pelúcias pequenas 8x8 (vista de cima no campo). Os "buracos" são os olhos e o focinho.
static const uint8_t bmp_pelucias[PELUCIA_TIPOS][8] = {
    [PELUCIA_URSO]   = { 0x66, 0xFF, 0xFF, 0xDB, 0xFF, 0xE7, 0x7E, 0x3C },   // orelhas redondas
    [PELUCIA_COELHO] = { 0x24, 0x24, 0x24, 0x7E, 0xDB, 0xFF, 0xE7, 0x7E },   // orelhas compridas
    [PELUCIA_GATO]   = { 0x81, 0xC3, 0xFF, 0xDB, 0xFF, 0xE7, 0x7E, 0x3C },   // orelhas pontudas
};

// Pelúcia pequena (8x8) no campo
void desenho_pelucia_mini(int cx, int cy, tipo_pelucia_t tipo, bool cor){
    oled_bitmap(cx - 4, cy - 4, bmp_pelucias[tipo % PELUCIA_TIPOS], 8, 8, cor);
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

// Ícones pequenos em bitmap (cada byte é uma coluna de 8 pixels)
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

// Pelúcia grande na tela de prêmio
void desenho_pelucia_grande(int cx, int cy, tipo_pelucia_t tipo, int escala){
    bitmap_escala(cx - 4 * escala, cy - 4 * escala, bmp_pelucias[tipo % PELUCIA_TIPOS], 8, 8, escala);
}

// Ficha/moeda
void desenho_moeda(int cx, int cy, int r){
    oled_circulo_cheio(cx, cy, r, false);
    oled_circulo(cx, cy, r, true);
    if (r >= 4) oled_circulo(cx, cy, r - 2, true);
    oled_linha_v(cx, cy - r / 2, r, true);              // o "1" da ficha
}

// Símbolo de liga/desliga: círculo com uma "abertura" em cima e o tracinho no meio
void desenho_power(int cx, int cy, int r){
    oled_circulo(cx, cy, r, true);
    oled_retangulo_cheio(cx - r / 2, cy - r - 1, r + 1, r / 2 + 2, false);   // abre o topo
    oled_linha_v(cx, cy - r - 1, r + 1, true);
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
