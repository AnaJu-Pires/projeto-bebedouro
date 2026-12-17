/*
 * oled.c - driver do display OLED SSD1306 128x64 por I2C (driver i2c_master do ESP-IDF v5)
 *
 * Funciona com um BUFFER na memória (1 bit por pixel = 1024 bytes). As funções de
 * desenho (pixel, linha, círculo, texto) só alteram o buffer; oled_atualizar() envia
 * o buffer inteiro para o display pelo I2C (~25 ms). Só a task_display usa este driver,
 * por isso o barramento I2C não precisa de mutex.
 */
#include <stdlib.h>
#include <string.h>
#include "oled.h"
#include "placa_pinos.h"
#include "driver/i2c_master.h"

#define I2C_TIMEOUT_MS   50

extern const uint8_t fonte5x7[][5];   // fonte5x7.c (ASCII 0x20 a 0x7E + grau em 0x7F)

// Handles do barramento I2C e do dispositivo OLED, e o buffer da imagem
static i2c_master_bus_handle_t s_barramento = NULL;
static i2c_master_dev_handle_t s_oled       = NULL;
static uint8_t s_buffer[OLED_LARGURA * OLED_ALTURA / 8];

// Cria o barramento I2C nos pinos SDA 21 / SCL 22
esp_err_t i2c_placa_configurar(void){
    i2c_master_bus_config_t bus_conf = {
        .i2c_port            = I2C_NUM_0,
        .sda_io_num          = PINO_I2C_SDA,
        .scl_io_num          = PINO_I2C_SCL,
        .clk_source          = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt   = 7,
        .flags.enable_internal_pullup = true,   // a placa já tem R2/R13 de 4k7
    };
    return i2c_new_master_bus(&bus_conf, &s_barramento);
}

// Procura endereços que respondem no barramento (diagnóstico no monitor)
int i2c_placa_escanear(uint8_t *enderecos, int maximo){
    int qtd = 0;
    for (uint8_t end = 0x08; end < 0x78 && qtd < maximo; end++) {
        if (i2c_master_probe(s_barramento, end, I2C_TIMEOUT_MS) == ESP_OK) {
            enderecos[qtd++] = end;
        }
    }
    return qtd;
}

// Envia uma lista de comandos de configuração para o SSD1306
static esp_err_t oled_comandos(const uint8_t *cmds, size_t qtd){
    uint8_t buf[32];
    buf[0] = 0x00;   // byte de controle: comandos
    memcpy(&buf[1], cmds, qtd);
    return i2c_master_transmit(s_oled, buf, qtd + 1, I2C_TIMEOUT_MS);
}

// Adiciona o OLED no barramento e envia a sequência de inicialização do SSD1306
esp_err_t oled_configurar(uint8_t endereco){
    i2c_device_config_t dev_conf = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = endereco,
        .scl_speed_hz    = OLED_I2C_FREQ_HZ,
    };
    esp_err_t err = i2c_master_bus_add_device(s_barramento, &dev_conf, &s_oled);
    if (err != ESP_OK) {
        return err;
    }

    const uint8_t init[] = {
        0xAE,                               // display desligado
        0xD5, 0x80,                         // clock
        0xA8, OLED_ALTURA - 1,              // multiplex (63 ou 31)
        0xD3, 0x00,                         // offset
        0x40,                               // linha inicial 0
        0x8D, 0x14,                         // charge pump ligado
        0x20, 0x00,                         // endereçamento horizontal
        0xA1,                               // espelha colunas
        0xC8,                               // varredura COM invertida
        0xDA, (OLED_ALTURA == 64) ? 0x12 : 0x02,   // pinos COM
        0x81, 0xCF,                         // contraste
        0xD9, 0xF1,                         // pré-carga
        0xDB, 0x40,                         // VCOMH
        0xA4,                               // mostra a RAM
        0xA6,                               // modo normal (não invertido)
        0xAF                                // display ligado
    };
    err = oled_comandos(init, sizeof(init));
    if (err == ESP_OK) {
        oled_limpar();
        err = oled_atualizar();
    }
    return err;
}

// Apaga a imagem no buffer (não envia nada ao display)
void oled_limpar(void){
    memset(s_buffer, 0, sizeof(s_buffer));
}

// Texto na grade de caracteres (linha/coluna)
void oled_escrever(int linha, int coluna, const char *texto){
    oled_texto(coluna * 6, linha * 8, texto, 1, true);
}

// ---------------- Primitivas gráficas ----------------

// Acende/apaga um pixel no buffer: cada byte é uma coluna de 8 pixels de uma página
void oled_pixel(int x, int y, bool cor){
    if (x < 0 || x >= OLED_LARGURA || y < 0 || y >= OLED_ALTURA) {
        return;   // fora da tela: ignora (permite desenhar parcialmente fora)
    }
    // SSD1306: cada byte é uma coluna de 8 pixels de uma "página" (bit0 = pixel de cima)
    uint8_t *byte = &s_buffer[(y / 8) * OLED_LARGURA + x];
    if (cor) {
        *byte |=  (uint8_t)(1 << (y % 8));
    } else {
        *byte &= (uint8_t)~(1 << (y % 8));
    }
}

// Linha horizontal
void oled_linha_h(int x, int y, int largura, bool cor){
    for (int i = 0; i < largura; i++) oled_pixel(x + i, y, cor);
}

// Linha vertical
void oled_linha_v(int x, int y, int altura, bool cor){
    for (int i = 0; i < altura; i++) oled_pixel(x, y + i, cor);
}

// Algoritmo de Bresenham (só soma e compara inteiros)
void oled_linha(int x0, int y0, int x1, int y1, bool cor){
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int erro = dx + dy;
    while (1) {
        oled_pixel(x0, y0, cor);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * erro;
        if (e2 >= dy) { erro += dy; x0 += sx; }
        if (e2 <= dx) { erro += dx; y0 += sy; }
    }
}

// Contorno de retângulo
void oled_retangulo(int x, int y, int largura, int altura, bool cor){
    oled_linha_h(x, y, largura, cor);
    oled_linha_h(x, y + altura - 1, largura, cor);
    oled_linha_v(x, y, altura, cor);
    oled_linha_v(x + largura - 1, y, altura, cor);
}

// Retângulo preenchido
void oled_retangulo_cheio(int x, int y, int largura, int altura, bool cor){
    for (int i = 0; i < altura; i++) oled_linha_h(x, y + i, largura, cor);
}

// Retângulo com cantos arredondados
void oled_retangulo_arredondado(int x, int y, int largura, int altura, bool cor){
    oled_linha_h(x + 2, y, largura - 4, cor);
    oled_linha_h(x + 2, y + altura - 1, largura - 4, cor);
    oled_linha_v(x, y + 2, altura - 4, cor);
    oled_linha_v(x + largura - 1, y + 2, altura - 4, cor);
    oled_pixel(x + 1, y + 1, cor);
    oled_pixel(x + largura - 2, y + 1, cor);
    oled_pixel(x + 1, y + altura - 2, cor);
    oled_pixel(x + largura - 2, y + altura - 2, cor);
}

// Algoritmo do ponto médio: desenha os 8 octantes de uma vez
void oled_circulo(int xc, int yc, int raio, bool cor){
    int x = raio, y = 0, erro = 1 - raio;
    while (x >= y) {
        oled_pixel(xc + x, yc + y, cor); oled_pixel(xc - x, yc + y, cor);
        oled_pixel(xc + x, yc - y, cor); oled_pixel(xc - x, yc - y, cor);
        oled_pixel(xc + y, yc + x, cor); oled_pixel(xc - y, yc + x, cor);
        oled_pixel(xc + y, yc - x, cor); oled_pixel(xc - y, yc - x, cor);
        y++;
        if (erro < 0) {
            erro += 2 * y + 1;
        } else {
            x--;
            erro += 2 * (y - x) + 1;
        }
    }
}

// Círculo preenchido
void oled_circulo_cheio(int xc, int yc, int raio, bool cor){
    for (int dy = -raio; dy <= raio; dy++) {
        for (int dx = -raio; dx <= raio; dx++) {
            if (dx * dx + dy * dy <= raio * raio + raio) {
                oled_pixel(xc + dx, yc + dy, cor);
            }
        }
    }
}

// Desenha um bitmap (cada byte = uma coluna de 8 pixels)
void oled_bitmap(int x, int y, const uint8_t *bitmap, int largura, int altura, bool cor){
    int bytes_por_linha = (largura + 7) / 8;
    for (int j = 0; j < altura; j++) {
        for (int i = 0; i < largura; i++) {
            if (bitmap[j * bytes_por_linha + i / 8] & (0x80 >> (i % 8))) {
                oled_pixel(x + i, y + j, cor);
            }
        }
    }
}

// Texto com a fonte 5x7 em qualquer posição e escala; devolve a largura usada
int oled_texto(int x, int y, const char *texto, int escala, bool cor){
    if (escala < 1) escala = 1;
    for (; *texto; texto++) {
        unsigned char c = (unsigned char)*texto;
        if (c < 0x20 || c > 0x7F) {
            c = '?';
        }
        const uint8_t *glifo = fonte5x7[c - 0x20];
        for (int col = 0; col < 5; col++) {
            for (int lin = 0; lin < 7; lin++) {
                if (glifo[col] & (1 << lin)) {
                    if (escala == 1) {
                        oled_pixel(x + col, y + lin, cor);
                    } else {
                        oled_retangulo_cheio(x + col * escala, y + lin * escala, escala, escala, cor);
                    }
                }
            }
        }
        x += 6 * escala;
    }
    return x;
}

// Largura em pixels que um texto vai ocupar
int oled_texto_largura(const char *texto, int escala){
    int n = (int)strlen(texto);
    return n == 0 ? 0 : n * 6 * escala - escala;   // sem o espaço depois do último
}

// Texto centralizado na horizontal
void oled_texto_centralizado(int y, const char *texto, int escala, bool cor){
    oled_texto((OLED_LARGURA - oled_texto_largura(texto, escala)) / 2, y, texto, escala, cor);
}

// Envia o buffer inteiro para o display pelo I2C (8 páginas de 128 bytes)
esp_err_t oled_atualizar(void){
    if (s_oled == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t janela[] = {
        0x21, 0, OLED_LARGURA - 1,           // colunas
        0x22, 0, (OLED_ALTURA / 8) - 1       // páginas
    };
    esp_err_t err = oled_comandos(janela, sizeof(janela));

    // Envia o buffer em blocos de 128 bytes (uma página por vez)
    uint8_t bloco[OLED_LARGURA + 1];
    bloco[0] = 0x40;   // byte de controle: dados
    for (int pagina = 0; pagina < OLED_ALTURA / 8 && err == ESP_OK; pagina++) {
        memcpy(&bloco[1], &s_buffer[pagina * OLED_LARGURA], OLED_LARGURA);
        err = i2c_master_transmit(s_oled, bloco, sizeof(bloco), I2C_TIMEOUT_MS);
    }
    return err;
}
