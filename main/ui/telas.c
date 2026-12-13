/*
 * telas.c - uma função por tela do OLED 128x64. Recebem uma CÓPIA da struct
 * (feita pela task_display com o mutex), então desenham sem segurar o mutex.
 *
 * Gabarito das telas "de menu" (o mesmo do bebedouro e da cafeteira):
 *   y  0..8   BARRA DO TOPO   título à esquerda; temperatura ambiente à direita
 *   y 11..52  CONTEÚDO        ursinho com raio 12 na coluna da esquerda
 *   y 56..63  RODAPÉ          dica dos botões; avisos rápidos aparecem aqui, invertidos
 *
 * As telas do JOGO usam a tela inteira:
 *   JOGANDO  vista de CIMA: campo 64x64 à esquerda com as pelúcias (no DIFÍCIL ficam
 *            escondidas e a pista é o LED verde) e a mira da garra; painel à direita
 *   REVELAÇÃO depois da garra: o mesmo campo mostrando onde as pelúcias estavam
 *   GARRA    vista de LADO: trilho, cabo, garra abrindo/fechando, monte de pelúcias
 *            e a saída de prêmios
 */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "telas.h"
#include "desenhos.h"
#include "oled.h"
#include "config_pelucia.h"
#include "jogo.h"

// ---------------- gabarito ----------------
#define TOPO_LINHA_Y     9
#define CONTEUDO_Y       11
#define RODAPE_LINHA_Y   54
#define RODAPE_TEXTO_Y   56
#define LINHA_PASSO      8
#define COLUNA_TEXTO_X   32
#define CARA_RAIO        12
#define CARA_X           14
#define CARA_Y           33

// ---------------- campo (vista de cima) ----------------
#define CAMPO_PX         64      // quadrado 64x64 no canto esquerdo
#define CAMPO_BORDA      5       // 0..100 vira 5..59 px
#define CAMPO_ESCALA     54      // px para 100 unidades (mesma escala em X e Y)
#define PAINEL_X         68

static int limitar(int v, int min, int max){ return v < min ? min : (v > max ? max : v); }
static int linha_y(int n){ return CONTEUDO_Y + n * LINHA_PASSO; }
static int campo_px(float v){ return CAMPO_BORDA + (int)(v * CAMPO_ESCALA / 100.0f + 0.5f); }

static void topo(const dados_compartilhados_t *s, const char *titulo, const char *direita){
    char temp[16];
    oled_texto(0, 0, titulo, 1, true);
    if (direita == NULL) {
        if (s->dht_valido) snprintf(temp, sizeof(temp), "%d" OLED_GRAU "C", s->temp_ambiente_c);
        else               snprintf(temp, sizeof(temp), "--" OLED_GRAU "C");
        direita = temp;
    }
    oled_texto(OLED_LARGURA - oled_texto_largura(direita, 1), 0, direita, 1, true);
    oled_linha_h(0, TOPO_LINHA_Y, OLED_LARGURA, true);
}

static bool tem_aviso(const dados_compartilhados_t *s){
    return agora_ms() < s->aviso_ate_ms && s->aviso[0];
}

static void faixa_aviso(const dados_compartilhados_t *s){
    oled_retangulo_cheio(0, RODAPE_LINHA_Y, OLED_LARGURA, OLED_ALTURA - RODAPE_LINHA_Y, true);
    oled_texto((OLED_LARGURA - oled_texto_largura(s->aviso, 1)) / 2, RODAPE_TEXTO_Y, s->aviso, 1, false);
}

static void rodape(const dados_compartilhados_t *s, const char *dica){
    if (tem_aviso(s)) {
        faixa_aviso(s);
        return;
    }
    oled_linha_h(0, RODAPE_LINHA_Y, OLED_LARGURA, true);
    if (dica && dica[0]) oled_texto_centralizado(RODAPE_TEXTO_Y, dica, 1, true);
}

// Texto invertido (caixa acesa com letra apagada)
static void texto_invertido(int x, int y, const char *texto){
    int largura = oled_texto_largura(texto, 1);
    oled_retangulo_cheio(x - 1, y - 1, largura + 2, 9, true);
    oled_texto(x, y, texto, 1, false);
}

// ---------------- abertura ----------------

void tela_abertura(uint32_t quadro){
    // A garra desce, fecha no ursinho e sobe com ele
    int q = (int)quadro;
    int y_garra, abertura;
    bool levando;
    if (q < 12)      { y_garra = 2 + q * 18 / 12; abertura = 100; levando = false; }
    else if (q < 16) { y_garra = 20; abertura = 100 - (q - 12) * 33; levando = q >= 15; }
    else             { y_garra = 20 - (q - 16) * 18 / 13; abertura = 0; levando = true; }
    y_garra = limitar(y_garra, 2, 20);

    oled_linha_h(0, 0, OLED_LARGURA, true);
    oled_linha_v(64, 1, y_garra - 1, true);
    desenho_garra_lado(64, y_garra, abertura);
    int y_urso = levando ? y_garra + 16 : 36;
    desenho_pelucia_mini(64, y_urso, PELUCIA_URSO, true);

    oled_texto_centralizado(38, "PELUCIA", 2, true);
    oled_texto_centralizado(57, "FreeRTOS + ESP32", 1, true);
}

// ---------------- desligado ----------------

static void tela_desligado(const dados_compartilhados_t *s, uint32_t quadro){
    char txt[40];
    topo(s, "DESLIGADA", NULL);
    desenho_urso(64, 32, CARA_RAIO, CARA_DORMINDO, quadro);
    desenho_zzz(80, 18, quadro);
    if (s->dht_valido) snprintf(txt, sizeof(txt), "amb %d" OLED_GRAU "C  %d%% UR", s->temp_ambiente_c, s->umidade_pct);
    else               snprintf(txt, sizeof(txt), "DHT11 sem leitura");
    oled_texto_centralizado(linha_y(4) - 1, txt, 1, true);
    rodape(s, "Chave DIP: ligar");
}

// ---------------- standby ("insira a ficha") ----------------

static void tela_standby(const dados_compartilhados_t *s, uint32_t quadro){
    char txt[40];
    topo(s, "PELUCIA RTOS", NULL);

    // Ursinho chamando o jogador: pisca, sorri, fica apaixonado...
    static const expressao_t humor[] = { CARA_FELIZ, CARA_PISCANDO, CARA_SORRISAO, CARA_APAIXONADA };
    desenho_urso(CARA_X, CARA_Y + 2, CARA_RAIO, humor[(quadro / 30) % 4], quadro);

    // Dificuldade com setas (BT2 troca)
    oled_texto(COLUNA_TEXTO_X, linha_y(0), "Nivel:", 1, true);
    snprintf(txt, sizeof(txt), "<%s>", jogo_nome_dificuldade(s->dificuldade));
    int largura = oled_texto_largura(txt, 1);
    texto_invertido(OLED_LARGURA - largura - 1, linha_y(0), txt);

    // Quantas pelúcias e se estão escondidas (DIFÍCIL)
    snprintf(txt, sizeof(txt), "%d %s", jogo_qtd_pelucias(s->dificuldade),
             jogo_pelucias_escondidas(s->dificuldade) ? "escondidas" : "pelucias");
    oled_texto(COLUNA_TEXTO_X, linha_y(1) + 1, txt, 1, true);

    icone_trofeu(COLUNA_TEXTO_X, linha_y(2) + 2);
    snprintf(txt, sizeof(txt), "Recorde %lu", (unsigned long)s->recordes.melhor_pontos);
    oled_texto(COLUNA_TEXTO_X + 10, linha_y(2) + 2, txt, 1, true);

    icone_coracao(COLUNA_TEXTO_X, linha_y(3) + 4);
    snprintf(txt, sizeof(txt), "Premios %lu/%lu", (unsigned long)s->recordes.premios,
             (unsigned long)s->recordes.partidas);
    oled_texto(COLUNA_TEXTO_X + 10, linha_y(3) + 3, txt, 1, true);

    // "INSIRA A FICHA" piscando no rodapé, alternando com a dica dos botões
    if (tem_aviso(s)) faixa_aviso(s);
    else rodape(s, (quadro / 8) % 2 ? "BT1 ficha  BT2 nivel" : "  >> INSIRA FICHA <<");
}

// ---------------- jogando (vista de cima) ----------------

static void desenhar_campo(const dados_compartilhados_t *s, uint32_t quadro, bool revelar){
    oled_retangulo(0, 0, CAMPO_PX, CAMPO_PX, true);

    // Saída de prêmios no canto (de onde a garra sai)
    for (int i = 0; i < 6; i++) oled_linha(1, 1 + i, 1 + i, 1, true);

    // Pelúcias: visíveis no FÁCIL/NORMAL; no DIFÍCIL só aparecem na revelação
    if (revelar || !jogo_pelucias_escondidas(s->dificuldade)) {
        for (int i = 0; i < s->qtd_pelucias; i++) {
            desenho_pelucia_mini(campo_px(s->pelucias[i].x), campo_px(s->pelucias[i].y),
                                 s->pelucias[i].tipo, true);
        }
    }

    // Guia pontilhada do eixo que o POT está movendo
    int gx = campo_px(s->garra_x), gy = campo_px(s->garra_y);
    if (!revelar) for (int i = 2; i < CAMPO_PX - 2; i += 3) {
        if (s->eixo_y) oled_pixel(gx, i, true);
        else           oled_pixel(i, gy, true);
    }

    if (revelar) {                     // onde a garra desceu: um "X" sem apagar a pelúcia
        oled_linha(gx - 3, gy - 3, gx + 3, gy + 3, true);
        oled_linha(gx - 3, gy + 3, gx + 3, gy - 3, true);
        return;
    }

    // Garra + zona de pegada (círculo = margem; maior no turbo)
    int raio = (int)(jogo_margem(s->dificuldade, s->turbo) * CAMPO_ESCALA / 100.0f + 0.5f);
    desenho_garra_topo(gx, gy, raio < 4 ? 4 : raio, quadro);
}

static void tela_jogando(const dados_compartilhados_t *s, uint32_t quadro){
    char txt[24];
    desenhar_campo(s, quadro, false);

    // Cronômetro grande + barra
    snprintf(txt, sizeof(txt), "%02d", s->tempo_restante_s);
    bool urgente = s->tempo_restante_s <= TEMPO_TIC_FINAL_S;
    if (!urgente || (quadro / 3) % 2) {
        int x = oled_texto(PAINEL_X, 0, txt, 2, true);
        oled_texto(x + 1, 7, "s", 1, true);
    }
    static const char *letra[DIF_QTD] = { "F", "N", "D" };          // nível no canto
    texto_invertido(OLED_LARGURA - 6, 1, letra[s->dificuldade]);
    desenho_barra(PAINEL_X, 17, OLED_LARGURA - PAINEL_X, 5, s->tempo_restante_s * 100 / jogo_tempo_partida_s(s->dificuldade));

    // Eixo que o POT move agora (BT1 troca)
    texto_invertido(PAINEL_X + 1, 26, s->eixo_y ? "EIXO Y" : "EIXO X");
    snprintf(txt, sizeof(txt), "%d", (int)(s->eixo_y ? s->garra_y : s->garra_x));
    oled_texto(OLED_LARGURA - oled_texto_largura(txt, 1), 26, txt, 1, true);

    // DIFÍCIL: o radar é SÓ o LED verde (o OLED não entrega a distância)
    // FÁCIL/NORMAL: mostra a margem de pegada (o tamanho do círculo)
    if (jogo_pelucias_escondidas(s->dificuldade)) {
        oled_texto(PAINEL_X, 37, "RADAR:LED", 1, true);
    } else {
        snprintf(txt, sizeof(txt), "margem %d", (int)jogo_margem(s->dificuldade, s->turbo));
        oled_texto(PAINEL_X, 37, txt, 1, true);
    }

    // Turbo (sopro no DHT11)
    if (s->turbo) {
        icone_raio(PAINEL_X, 48);
        texto_invertido(PAINEL_X + 9, 48, "TURBO!");
    } else if ((quadro / 10) % 2) {
        icone_vento(PAINEL_X, 48);
        oled_texto(PAINEL_X + 9, 48, "sopre!", 1, true);
    }

    if (tem_aviso(s)) faixa_aviso(s);
}

// ---------------- garra (vista de lado) ----------------

static tipo_pelucia_t tipo_pega(const dados_compartilhados_t *s){
    return s->mais_perto >= 0 ? s->pelucias[s->mais_perto].tipo : PELUCIA_URSO;
}

#define LADO_TRILHO_Y    12
#define LADO_CABO_MIN    15      // garra lá em cima
#define LADO_CABO_MAX    38      // garra no fundo
#define LADO_X_MONTE     52      // onde a garra desce
#define LADO_X_SAIDA     116     // saída de prêmios

static void tela_garra(const dados_compartilhados_t *s, uint32_t quadro){
    int64_t t = agora_ms() - s->fase_desde_ms;
    static const char *titulos[] = { "DESCENDO...", "FECHANDO!", "SUBINDO...", "LEVANDO...",
                                     "SOLTANDO" };
    oled_texto(0, 0, titulos[s->fase], 1, true);
    if (s->turbo) {
        icone_raio(OLED_LARGURA - 6, 0);
    }

    // Trilho, saída de prêmios e monte de pelúcias
    oled_linha_h(0, LADO_TRILHO_Y, OLED_LARGURA, true);
    oled_linha_v(LADO_X_SAIDA - 10, 40, 24, true);
    oled_linha_v(OLED_LARGURA - 1, 40, 24, true);
    oled_texto(LADO_X_SAIDA - 8, 31, "OUT", 1, true);
    desenho_monte(0, OLED_ALTURA, LADO_X_SAIDA - 14);

    // Posição horizontal: só muda levando para a saída
    int x = LADO_X_MONTE;
    if (s->fase == FASE_LEVANDO) x = LADO_X_MONTE + (int)((LADO_X_SAIDA - LADO_X_MONTE) * t / FASE_LEVANDO_MS);
    if (s->fase == FASE_SOLTANDO) x = LADO_X_SAIDA;
    x = limitar(x, LADO_X_MONTE, LADO_X_SAIDA);

    int y = LADO_CABO_MIN + (LADO_CABO_MAX - LADO_CABO_MIN) * limitar(s->altura_pct, 0, 100) / 100;
    int abertura = 100;
    if (s->fase == FASE_FECHANDO) abertura = 100 - (int)(t * 100 / FASE_FECHANDO_MS);
    else if (s->fase == FASE_SUBINDO || s->fase == FASE_LEVANDO) abertura = 0;
    else if (s->fase == FASE_SOLTANDO) abertura = (int)(t * 100 / FASE_SOLTANDO_MS);

    oled_retangulo_cheio(x - 3, LADO_TRILHO_Y - 3, 7, 3, true);   // carrinho no trilho
    oled_linha_v(x, LADO_TRILHO_Y, y - LADO_TRILHO_Y, true);       // cabo
    if (s->fase == FASE_DESCENDO || s->fase == FASE_SUBINDO) {     // motor girando
        oled_pixel(x + 5 + (int)(quadro % 3), LADO_TRILHO_Y - 2, true);
    }
    oled_retangulo_cheio(x - 9, y + 2, 19, 14, false);             // limpa atrás da garra
    desenho_garra_lado(x, y, abertura);

    // Pelúcia presa, caindo de volta (escorregou) ou caindo na saída
    if (s->carregando && s->fase != FASE_SOLTANDO) {
        desenho_pelucia_mini(x, y + 15, tipo_pega(s), true);
    } else if (s->escorregou && s->fase == FASE_SUBINDO) {
        int64_t desde = t - FASE_SUBINDO_MS * 45 / 100;           // momento em que escorregou
        int queda = (int)(desde * desde / 2000);                   // cai acelerando
        int yp = limitar(y + 15 + queda, 0, OLED_ALTURA - 8);
        if (yp < OLED_ALTURA - 8) desenho_pelucia_mini(x, yp, tipo_pega(s), true);
    } else if (s->fase == FASE_SOLTANDO && s->carregando) {
        int yp = limitar(y + 15 + (int)(t * t / 3000), 0, OLED_ALTURA - 4);
        desenho_pelucia_mini(x, yp, tipo_pega(s), true);
    }

    if (tem_aviso(s)) {
        int largura = oled_texto_largura(s->aviso, 1);
        texto_invertido(OLED_LARGURA - largura - 2, 15, s->aviso);
    }
}

// ---------------- revelação (onde as pelúcias estavam) ----------------

static void tela_revelacao(const dados_compartilhados_t *s, uint32_t quadro){
    char txt[24];
    desenhar_campo(s, quadro, true);
    // Liga a garra à pelúcia mais próxima com uma linha pontilhada
    if (s->mais_perto >= 0) {
        int x0 = campo_px(s->garra_x), y0 = campo_px(s->garra_y);
        int x1 = campo_px(s->pelucias[s->mais_perto].x), y1 = campo_px(s->pelucias[s->mais_perto].y);
        for (int i = 1; i < 16; i += 2) {
            oled_pixel(x0 + (x1 - x0) * i / 16, y0 + (y1 - y0) * i / 16, true);
        }
    }
    oled_texto(PAINEL_X, 0, "ONDE", 1, true);
    oled_texto(PAINEL_X, 9, "ESTAVAM:", 1, true);
    snprintf(txt, sizeof(txt), "dist %.0f", s->distancia);
    oled_texto(PAINEL_X, 24, txt, 1, true);
    snprintf(txt, sizeof(txt), "margem %.0f", jogo_margem(s->dificuldade, s->turbo));
    oled_texto(PAINEL_X, 34, txt, 1, true);
    static const char *pegadas[] = { "vazio", "raspao", "firme" };
    texto_invertido(PAINEL_X + 1, 47, pegadas[s->pegada]);
}

// ---------------- resultado ----------------

static void tela_resultado(const dados_compartilhados_t *s, uint32_t quadro){
    if (agora_ms() - s->estado_desde_ms < REVELACAO_MS) {
        tela_revelacao(s, quadro);
        return;
    }
    char txt[32];
    if (s->ganhou) {
        desenho_urso(18, 34, 13, (quadro / 6) % 2 ? CARA_SORRISAO : CARA_APAIXONADA, quadro);
        oled_texto(40, 6, "PREMIO!", 2, true);
        snprintf(txt, sizeof(txt), "+%lu pontos", (unsigned long)s->pontos);
        oled_texto(40, 26, txt, 1, true);
        if (s->novo_recorde) {
            if ((quadro / 4) % 2) texto_invertido(40, 36, "NOVO RECORDE!");
        } else {
            icone_trofeu(40, 36);
            snprintf(txt, sizeof(txt), "recorde %lu", (unsigned long)s->recordes.melhor_pontos);
            oled_texto(50, 36, txt, 1, true);
        }
    } else {
        bool quase = s->pegada != PEGADA_ERROU;
        desenho_urso(18, 34, 13, quase ? CARA_SURPRESA : CARA_TRISTE, quadro);
        oled_texto(40, 6, quase ? "QUASE!" : "ERROU!", 2, true);
        oled_texto(40, 26, s->escorregou ? "Escorregou..." : "Garra vazia", 1, true);
        snprintf(txt, sizeof(txt), "dist %.0f > %.0f", s->distancia, jogo_margem(s->dificuldade, s->turbo));
        if (s->pegada == PEGADA_ERROU) oled_texto(40, 36, txt, 1, true);
        else oled_texto(40, 36, s->pegada == PEGADA_FIRME ? "pegada firme" : "de raspao", 1, true);
    }
    if (s->tempo_esgotou) oled_texto(40, 46, "(tempo esgotou)", 1, true);
    else if (s->turbo)    oled_texto(40, 46, "(com turbo)", 1, true);
    rodape(s, "BT1/BT2: continuar");
}

// ---------------- resfriando (proteção térmica) ----------------

static void tela_resfriando(const dados_compartilhados_t *s, uint32_t quadro){
    char txt[32];
    topo(s, "GARRA ESFRIANDO", NULL);
    int pct = (int)((s->bobina_c - TEMP_PADRAO_C) * 100 / (BOBINA_QUENTE_C + 10 - TEMP_PADRAO_C));
    desenho_termometro(4, CONTEUDO_Y + 1, 40, pct);
    desenho_carinha(30, 30, 9, CARA_CONCENTRADA, quadro);

    snprintf(txt, sizeof(txt), "~%.0f" OLED_GRAU "C", s->bobina_c);
    oled_texto(44, CONTEUDO_Y + 2, txt, 2, true);
    snprintf(txt, sizeof(txt), "libera <%.0f" OLED_GRAU "C", (double)BOBINA_FRIA_C);
    oled_texto(44, CONTEUDO_Y + 20, txt, 1, true);
    int falta = (int)((BOBINA_QUENTE_C - s->bobina_c) * 100 / (BOBINA_QUENTE_C - BOBINA_FRIA_C));
    desenho_barra(44, CONTEUDO_Y + 30, OLED_LARGURA - 44, 7, falta);
    rodape(s, "BT2 troca nivel");
}

// ---------------- páginas de informação (BT1 segurado no standby) ----------------

static void topo_pagina(const dados_compartilhados_t *s, const char *titulo, pagina_t pagina){
    char num[16];
    snprintf(num, sizeof(num), "%d/%d", pagina, PAG_QTD - 1);
    topo(s, titulo, num);
}

static void pagina_recordes(const dados_compartilhados_t *s){
    char txt[40];
    const recordes_t *r = &s->recordes;
    topo_pagina(s, "RECORDES (NVS)", PAG_RECORDES);
    icone_trofeu(0, linha_y(0));
    snprintf(txt, sizeof(txt), "Melhor: %lu pts", (unsigned long)r->melhor_pontos);
    oled_texto(10, linha_y(0), txt, 1, true);
    snprintf(txt, sizeof(txt), "  no nivel %s", r->melhor_pontos ? jogo_nome_dificuldade((dificuldade_t)r->melhor_dificuldade) : "-");
    oled_texto(0, linha_y(1), txt, 1, true);
    snprintf(txt, sizeof(txt), "Partidas: %lu", (unsigned long)r->partidas);
    oled_texto(0, linha_y(2), txt, 1, true);
    snprintf(txt, sizeof(txt), "Premios:  %lu (%lu%%)", (unsigned long)r->premios,
             (unsigned long)(r->partidas ? r->premios * 100 / r->partidas : 0));
    oled_texto(0, linha_y(3), txt, 1, true);
    oled_texto(0, linha_y(4), "Salvo mesmo deslig.", 1, true);
    rodape(s, "BT1 1,5s: proxima >");
}

static void pagina_sensores(const dados_compartilhados_t *s){
    char txt[40];
    topo_pagina(s, "SENSORES", PAG_SENSORES);
    if (s->dht_valido) snprintf(txt, sizeof(txt), "DHT11 %d" OLED_GRAU "C  %d%% UR", s->temp_ambiente_c, s->umidade_pct);
    else               snprintf(txt, sizeof(txt), "DHT11 falhas: %lu", (unsigned long)s->dht_falhas);
    oled_texto(0, linha_y(0), txt, 1, true);
    icone_vento(0, linha_y(1));
    snprintf(txt, sizeof(txt), "base %.0f%% sopro>%.0f%%", s->umidade_base, s->umidade_base + SOPRO_LIMIAR_UR);
    oled_texto(9, linha_y(1), txt, 1, true);
    snprintf(txt, sizeof(txt), "Bobina ~%.1f" OLED_GRAU "C %s", s->bobina_c, s->bobina_quente ? "QUENTE" : "ok");
    oled_texto(0, linha_y(2), txt, 1, true);
    snprintf(txt, sizeof(txt), "POT %d%% (ADC %d)", s->pot_pct, s->pot_bruto);
    oled_texto(0, linha_y(3), txt, 1, true);
    snprintf(txt, sizeof(txt), "Motor %d%% Rele %s", s->motor_pct, s->rele_ligado ? "ON" : "OFF");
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
    snprintf(txt, sizeof(txt), "UART tx %lu cmd %lu", (unsigned long)s->uart_linhas_enviadas,
             (unsigned long)s->uart_comandos);
    oled_texto(0, linha_y(3), txt, 1, true);
    oled_texto(0, linha_y(4), "Mutex+3 filas+semaf.", 1, true);
    rodape(s, "BT1 1,5s: volta");
}

// ---------------- ponto de entrada ----------------

void telas_desenhar(const dados_compartilhados_t *s, uint32_t quadro){
    oled_limpar();
    switch (s->estado) {
    case ESTADO_DESLIGADO:  tela_desligado(s, quadro); break;
    case ESTADO_JOGANDO:    tela_jogando(s, quadro); break;
    case ESTADO_GARRA:      tela_garra(s, quadro); break;
    case ESTADO_RESULTADO:  tela_resultado(s, quadro); break;
    case ESTADO_RESFRIANDO: tela_resfriando(s, quadro); break;
    case ESTADO_STANDBY:
        switch (s->pagina) {
        case PAG_RECORDES: pagina_recordes(s); break;
        case PAG_SENSORES: pagina_sensores(s); break;
        case PAG_RTOS:     pagina_rtos(s); break;
        default:           tela_standby(s, quadro); break;
        }
        break;
    }
}
