/*
 * telas.c - uma função por tela do OLED 128x64. Recebem uma CÓPIA da struct
 * (feita pela task_oled com o mutex), então desenham sem segurar o mutex.
 *
 * Todas as telas seguem o mesmo gabarito (o mesmo da cafeteira):
 *
 *   y  0..8   BARRA DO TOPO   título à esquerda; floco (relé ligado) + temperatura ambiente à direita
 *   y  9      linha
 *   y 11..52  CONTEÚDO        carinha sempre com raio 12, na coluna da esquerda
 *   y 54      linha
 *   y 56..63  RODAPÉ          dica dos botões; os avisos rápidos aparecem AQUI,
 *                             no lugar da dica, sem cobrir o conteúdo
 *
 * Regra: só aparece o que vem de um sensor, do estado real do bebedouro ou que ajuda quem
 * está usando. A temperatura da água gelada é estimada (não há sensor no reservatório),
 * por isso aparece sempre com "~" na frente.
 */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "telas.h"
#include "desenhos.h"
#include "oled.h"
#include "config_bebedouro.h"

// ---------------- gabarito ----------------
#define TOPO_LINHA_Y     9
#define CONTEUDO_Y       11      // primeira linha útil
#define CONTEUDO_FIM_Y   52      // última linha útil
#define RODAPE_LINHA_Y   54
#define RODAPE_TEXTO_Y   56
#define LINHA_PASSO      8       // espaçamento das linhas de texto
#define COLUNA_TEXTO_X   32      // texto ao lado da carinha
#define CARA_RAIO        12      // tamanho padrão de todas as carinhas
#define CARA_X           14      // posição padrão (coluna da esquerda)
#define CARA_Y           31

static int limitar(int v, int min, int max){ return v < min ? min : (v > max ? max : v); }

// y da linha n de texto na área de conteúdo (0 a 4)
static int linha_y(int n){ return CONTEUDO_Y + n * LINHA_PASSO; }

static bool servindo(const dados_compartilhados_t *s){
    return s->estado == ESTADO_AGUA_NATURAL || s->estado == ESTADO_AGUA_GELADA;
}

// Barra do topo: título à esquerda; à direita, texto extra (ex.: "2/5") ou a temperatura ambiente
static void topo(const dados_compartilhados_t *s, const char *titulo, const char *direita){
    char temp[16];
    oled_texto(0, 0, titulo, 1, true);
    if (direita == NULL) {
        if (s->dht_valido) snprintf(temp, sizeof(temp), "%d" OLED_GRAU "C", s->temp_ambiente_c);
        else               snprintf(temp, sizeof(temp), "--" OLED_GRAU "C");
        direita = temp;
    }
    int largura = oled_texto_largura(direita, 1);
    oled_texto(OLED_LARGURA - largura, 0, direita, 1, true);
    if (s->rele_ligado) {
        icone_floco(OLED_LARGURA - largura - 9, 0);
    }
    oled_linha_h(0, TOPO_LINHA_Y, OLED_LARGURA, true);
}

// Rodapé: mostra o aviso rápido (invertido) se houver; senão, a dica da tela
static void rodape(const dados_compartilhados_t *s, const char *dica){
    if (agora_ms() < s->aviso_ate_ms && s->aviso[0]) {
        oled_retangulo_cheio(0, RODAPE_LINHA_Y, OLED_LARGURA, OLED_ALTURA - RODAPE_LINHA_Y, true);
        oled_texto((OLED_LARGURA - oled_texto_largura(s->aviso, 1)) / 2, RODAPE_TEXTO_Y, s->aviso, 1, false);
        return;
    }
    oled_linha_h(0, RODAPE_LINHA_Y, OLED_LARGURA, true);
    if (dica && dica[0]) {
        oled_texto_centralizado(RODAPE_TEXTO_Y, dica, 1, true);
    }
}

static void carinha(expressao_t expressao, uint32_t quadro){
    desenho_carinha(CARA_X, CARA_Y, CARA_RAIO, expressao, quadro);
}

// "~8°C" (gelada é estimada) ou "26°C" (natural vem do DHT11)
static void texto_temp_agua(char *txt, size_t tam, const dados_compartilhados_t *s, bool gelada){
    if (gelada)             snprintf(txt, tam, "~%d" OLED_GRAU "C", (int)(s->temp_gelada_c + 0.5f));
    else if (s->dht_valido) snprintf(txt, tam, "%d" OLED_GRAU "C", s->temp_ambiente_c);
    else                    snprintf(txt, tam, "--" OLED_GRAU "C");
}

// ---------------- abertura ----------------

void tela_abertura(uint32_t quadro){
    int pct = limitar((int)quadro * 5, 0, 100);
    desenho_gotejando(64, 4, 6 + 26 - pct * 22 / 100, quadro, pct < 100 ? 100 : 0);
    desenho_copo(54, 6, pct, false, quadro);
    oled_texto_centralizado(36, "BEBEDOURO", 2, true);
    oled_texto_centralizado(55, "FreeRTOS + ESP32", 1, true);
}

// ---------------- telas por estado ----------------

static void tela_desligado(const dados_compartilhados_t *s, uint32_t quadro){
    char txt[40];
    topo(s, "DESLIGADO", NULL);

    desenho_carinha(64, 28, CARA_RAIO, CARA_DORMINDO, quadro);
    desenho_zzz(78, 18, quadro);   // sobe de y=30 até y=11 (não invade a barra do topo)

    if (s->dht_valido) {
        snprintf(txt, sizeof(txt), "amb %d" OLED_GRAU "C  %d%% UR", s->temp_ambiente_c, s->umidade_pct);
    } else {
        snprintf(txt, sizeof(txt), "DHT11 sem leitura");
    }
    oled_texto_centralizado(linha_y(4) - 1, txt, 1, true);
    rodape(s, "Chave DIP: ligar");
}

static void tela_parado(const dados_compartilhados_t *s, uint32_t quadro){
    char txt[40], temp[12];
    topo(s, "PRONTO", NULL);

    expressao_t cara = (quadro / 60) % 4 == 3 ? CARA_PISCANDO : CARA_FELIZ;
    carinha(cara, quadro);

    // Natural = temperatura ambiente medida pelo DHT11
    icone_gota(COLUNA_TEXTO_X, linha_y(0));
    texto_temp_agua(temp, sizeof(temp), s, false);
    snprintf(txt, sizeof(txt), "Natural %s", temp);
    oled_texto(COLUNA_TEXTO_X + 9, linha_y(0), txt, 1, true);

    // Gelada = estimada pelo modelo térmico, com a situação da refrigeração
    icone_floco(COLUNA_TEXTO_X - 1, linha_y(1));
    texto_temp_agua(temp, sizeof(temp), s, true);
    snprintf(txt, sizeof(txt), "Gelada  %s", temp);
    oled_texto(COLUNA_TEXTO_X + 9, linha_y(1), txt, 1, true);
    if (s->rele_ligado)        oled_texto(COLUNA_TEXTO_X + 9, linha_y(2), "gelando...", 1, true);
    else if (s->gelada_pronta) oled_texto(COLUNA_TEXTO_X + 9, linha_y(2), "no ponto", 1, true);

    snprintf(txt, sizeof(txt), "Vazao %d%%", s->vazao_pct);
    oled_texto(COLUNA_TEXTO_X, linha_y(3) + 1, txt, 1, true);
    desenho_barra(COLUNA_TEXTO_X, linha_y(4) + 1, OLED_LARGURA - COLUNA_TEXTO_X, 6, s->vazao_pct);

    rodape(s, "BT1 natur. BT2 gelada");
}

static void tela_servindo(const dados_compartilhados_t *s, uint32_t quadro){
    char txt[40];
    bool gelada = s->estado == ESTADO_AGUA_GELADA;
    topo(s, gelada ? "AGUA GELADA" : "AGUA NATURAL", NULL);

    // Torneira + copo à esquerda. O copo enche com a água que passou pela válvula:
    // mais vazão = água caindo mais rápido e copo enchendo mais rápido.
    const int copo_x = 4, copo_y = 26, bico_x = 14, bico_y = 15;
    bool aberta = s->vazao_pct >= VAZAO_MINIMA_PCT;
    int nivel = (int)(s->copo_ml * 100 / COPO_ML);
    desenho_gotejando(bico_x, bico_y, copo_y + 24 - nivel * 22 / 100, quadro,
                      aberta ? s->vazao_pct : 0);
    desenho_copo(copo_x, copo_y, nivel, gelada, quadro);

    // Temperatura da água que está saindo (grande)
    texto_temp_agua(txt, sizeof(txt), s, gelada);
    int x = oled_texto(36, 12, txt, 2, true);
    oled_texto(x + 2, 19, gelada ? "estim." : "DHT11", 1, true);

    snprintf(txt, sizeof(txt), "Vazao %d%%", s->vazao_pct);
    oled_texto(36, 30, txt, 1, true);
    desenho_barra(36, 38, OLED_LARGURA - 36, 6, s->vazao_pct);
    snprintf(txt, sizeof(txt), "Copo %d/%dml", (int)s->copo_ml, COPO_ML);
    oled_texto(36, 46, txt, 1, true);

    if (!aberta) rodape(s, "Gire o POT: vazao 0");
    else         rodape(s, gelada ? "BT2 para" : "BT1 para");
}

// ---------------- páginas de informação (BT1 segurado) ----------------

static void topo_pagina(const dados_compartilhados_t *s, const char *titulo, pagina_t pagina){
    char num[16];
    snprintf(num, sizeof(num), "%d/%d", pagina, PAG_QTD - 1);
    topo(s, titulo, num);
}

static void pagina_ajuda(const dados_compartilhados_t *s){
    topo_pagina(s, "CONTROLES", PAG_AJUDA);
    oled_texto(0, linha_y(0), "DIP  liga/desliga", 1, true);
    oled_texto(0, linha_y(1), "BT1  agua natural", 1, true);
    oled_texto(0, linha_y(2), "BT2  agua gelada", 1, true);
    oled_texto(0, linha_y(3), "POT  vazao 0-100%", 1, true);
    oled_texto(0, linha_y(4), "BT1 1,5s  paginas", 1, true);
    rodape(s, "BT1 1,5s: proxima >");
}

static void pagina_sensores(const dados_compartilhados_t *s){
    char txt[40];
    topo_pagina(s, "SENSORES", PAG_SENSORES);
    if (s->dht_valido) {
        snprintf(txt, sizeof(txt), "DHT11 %d" OLED_GRAU "C  %d%% UR", s->temp_ambiente_c, s->umidade_pct);
    } else {
        snprintf(txt, sizeof(txt), "DHT11 falhas: %lu", (unsigned long)s->dht_falhas);
    }
    oled_texto(0, linha_y(0), txt, 1, true);
    snprintf(txt, sizeof(txt), "Gelada ~%.1f" OLED_GRAU "C estim.", s->temp_gelada_c);
    oled_texto(0, linha_y(1), txt, 1, true);
    snprintf(txt, sizeof(txt), "Refrigeracao %s", s->rele_ligado ? "LIGADA" : "deslig.");
    oled_texto(0, linha_y(2), txt, 1, true);
    snprintf(txt, sizeof(txt), "POT %d%%  PWM J5 %d%%", s->vazao_pct, s->bomba_duty);
    oled_texto(0, linha_y(3), txt, 1, true);
    snprintf(txt, sizeof(txt), "ADC %d  DIP %s", s->pot_bruto, s->chave_dip ? "ON" : "OFF");
    oled_texto(0, linha_y(4), txt, 1, true);
    rodape(s, "BT1 1,5s: proxima >");
}

static void pagina_numeros(const dados_compartilhados_t *s){
    char txt[40];
    topo_pagina(s, "NUMEROS", PAG_NUMEROS);
    snprintf(txt, sizeof(txt), "Natural: %lu vezes", (unsigned long)s->servidos_natural);
    oled_texto(0, linha_y(0), txt, 1, true);
    snprintf(txt, sizeof(txt), "Gelada:  %lu vezes", (unsigned long)s->servidos_gelada);
    oled_texto(0, linha_y(1), txt, 1, true);
    snprintf(txt, sizeof(txt), "Servindo: %lum%02lus", (unsigned long)(s->segundos_servindo / 60),
             (unsigned long)(s->segundos_servindo % 60));
    oled_texto(0, linha_y(2), txt, 1, true);
    int seg = (int)((agora_ms() - s->ligado_desde_ms) / 1000);
    snprintf(txt, sizeof(txt), "Ligado ha %dm%02ds", seg / 60, seg % 60);
    oled_texto(0, linha_y(3), txt, 1, true);
    snprintf(txt, sizeof(txt), "UART tx %lu cmd %lu", (unsigned long)s->uart_linhas_enviadas,
             (unsigned long)s->uart_comandos);
    oled_texto(0, linha_y(4), txt, 1, true);
    rodape(s, "BT1 1,5s: proxima >");
}

static void pagina_rtos(const dados_compartilhados_t *s){
    char txt[40];
    topo_pagina(s, "FreeRTOS", PAG_RTOS);
    snprintf(txt, sizeof(txt), "Tasks rodando: %u", (unsigned)uxTaskGetNumberOfTasks());
    oled_texto(0, linha_y(0), txt, 1, true);
    snprintf(txt, sizeof(txt), "Memoria livre: %luKB", (unsigned long)(esp_get_free_heap_size() / 1024));
    oled_texto(0, linha_y(1), txt, 1, true);
    int seg = (int)(agora_ms() / 1000);
    snprintf(txt, sizeof(txt), "Placa ligada %02d:%02d:%02d", seg / 3600, (seg / 60) % 60, seg % 60);
    oled_texto(0, linha_y(2), txt, 1, true);
    oled_texto(0, linha_y(3), "Mutex+3 filas+semaf.", 1, true);
    rodape(s, "BT1 1,5s: volta");
}

// ---------------- ponto de entrada ----------------

void telas_desenhar(const dados_compartilhados_t *s, uint32_t quadro){
    oled_limpar();

    if (s->estado == ESTADO_PARADO && s->pagina != PAG_PRINCIPAL) {
        switch (s->pagina) {
        case PAG_AJUDA:    pagina_ajuda(s); break;
        case PAG_SENSORES: pagina_sensores(s); break;
        case PAG_NUMEROS:  pagina_numeros(s); break;
        case PAG_RTOS:     pagina_rtos(s); break;
        default: break;
        }
        return;
    }

    if (s->estado == ESTADO_DESLIGADO) tela_desligado(s, quadro);
    else if (servindo(s))              tela_servindo(s, quadro);
    else                               tela_parado(s, quadro);
}
