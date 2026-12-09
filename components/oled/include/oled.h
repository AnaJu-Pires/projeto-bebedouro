/*
 * oled.h - barramento I2C da placa + display OLED SSD1306 (U3) + primitivas gráficas
 *
 * O mesmo barramento atende os conectores J2 e J3, por isso a varredura (scan)
 * também fica neste módulo.
 *
 * Todo desenho é feito num buffer na RAM (1 KB). Só oled_atualizar() conversa com o
 * display pelo I2C, então só UMA task (task_oled) deve chamar as funções deste módulo.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

// Display comprado: 0,96" 128x64. Se usar o de 0,91" (128x32), troque para 32.
#define OLED_LARGURA        128
#define OLED_ALTURA         64
#define OLED_LINHAS_TEXTO   (OLED_ALTURA / 8)   // 8 linhas de texto (fonte 5x7 + espaço)
#define OLED_COLUNAS_TEXTO  21                  // 128 / 6 pixels por caractere

#define OLED_I2C_FREQ_HZ    400000

// Caractere especial da fonte: símbolo de grau (use "\x7F" dentro de strings)
#define OLED_GRAU           "\x7F"

esp_err_t i2c_placa_configurar(void);

// Procura dispositivos no barramento. Preenche 'enderecos' e retorna quantos achou.
int i2c_placa_escanear(uint8_t *enderecos, int maximo);

// Inicializa o SSD1306 no endereço indicado (0x3C ou 0x3D).
esp_err_t oled_configurar(uint8_t endereco);

void      oled_limpar(void);
void      oled_escrever(int linha, int coluna, const char *texto);   // texto por linha/coluna
esp_err_t oled_atualizar(void);                                     // envia o buffer ao display

// ---------------- Primitivas gráficas (coordenadas em pixels, cor true = aceso) ----------------
void oled_pixel(int x, int y, bool cor);
void oled_linha(int x0, int y0, int x1, int y1, bool cor);
void oled_linha_h(int x, int y, int largura, bool cor);
void oled_linha_v(int x, int y, int altura, bool cor);
void oled_retangulo(int x, int y, int largura, int altura, bool cor);
void oled_retangulo_cheio(int x, int y, int largura, int altura, bool cor);
void oled_retangulo_arredondado(int x, int y, int largura, int altura, bool cor);
void oled_circulo(int xc, int yc, int raio, bool cor);
void oled_circulo_cheio(int xc, int yc, int raio, bool cor);

// Bitmap 1 bit por pixel, linha a linha, bit mais significativo = pixel da esquerda.
// Pixels 0 do bitmap são transparentes.
void oled_bitmap(int x, int y, const uint8_t *bitmap, int largura, int altura, bool cor);

// Texto em qualquer posição, com escala 1 (6x8), 2 (12x16) ou 3 (18x24).
// Retorna a coordenada x logo depois do último caractere.
int  oled_texto(int x, int y, const char *texto, int escala, bool cor);
int  oled_texto_largura(const char *texto, int escala);
void oled_texto_centralizado(int y, const char *texto, int escala, bool cor);
