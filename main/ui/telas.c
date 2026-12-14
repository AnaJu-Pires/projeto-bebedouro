/*
 * telas.c - uma função por tela do OLED 128x64. Recebem uma CÓPIA da struct
 * (feita pela task_display com o mutex), então desenham sem segurar o mutex.
 *
 * Estilo "fliperama":
 *   DESLIGADA  a máquina vista de frente com o letreiro e o vidro apagados + power piscando
 *   ABERTURA   uma ficha cai na fenda, a tela pisca e o letreiro acende ("PRESS START")
 *   STANDBY    "modo atração" com 4 cenas de ~3 s: letreiro com lâmpadas correndo,
 *              garra DEMO passeando, HIGH SCORE e "INSIRA FICHA" com a moeda pulando.
 *              Ao apertar BT2 aparece o menu de nível por 4 s.
 *   RESULTADO  prêmio: confete, pelúcia grande pulando e pontos contando;
 *              derrota: garra vazia balançando no cabo
 *   RESFRIANDO garra soltando vapor e quanto falta para liberar
 *
 * Telas de texto (menu, páginas) usam a barra do topo (y 0..9) e o rodapé (y 54..63),
 * onde os avisos rápidos aparecem invertidos.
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
#include <math.h>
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
// Uma ficha cai na fenda, a tela pisca e o letreiro acende com "PRESS START"
void tela_abertura(uint32_t quadro){
    int q = (int)quadro;
    if (q < 12) {
        int y_moeda = -8 + q * 4;
        if (y_moeda < 34) desenho_moeda(64, y_moeda, 7);
        oled_retangulo_cheio(48, 34, 33, 16, false);
        oled_retangulo(48, 34, 33, 16, true);              // moedeiro
        oled_retangulo_cheio(63, 37, 3, 10, true);         // fenda
        oled_texto_centralizado(56, "INSIRA FICHA", 1, true);
        return;
    }
    if (q == 12 || q == 14) {                               // "flash" de quando a ficha entra
        oled_retangulo_cheio(0, 0, OLED_LARGURA, OLED_ALTURA, true);
        return;
    }
    desenho_lampadas(0, 0, OLED_LARGURA, 42, quadro);
    oled_texto_centralizado(10, "PELUCIA", 2, true);
    oled_texto_centralizado(29, "RTOS", 1, true);
    if ((q / 3) % 2) oled_texto_centralizado(46, "PRESS START", 1, true);
    oled_texto_centralizado(56, "FreeRTOS + ESP32", 1, true);
}

// ---------------- desligada: o fliperama apagado ----------------

static void tela_desligado(const dados_compartilhados_t *s, uint32_t quadro){
    char txt[16];
    desenho_maquina_frente(42, 5, false, quadro);
    oled_texto(4, 14, "DIP", 1, true);
    oled_texto(2, 24, "OFF", 2, true);
    if ((quadro / 8) % 3 != 0) desenho_power(112, 20, 7);     // power piscando devagar
    if (s->dht_valido) {
        snprintf(txt, sizeof(txt), "%d" OLED_GRAU "C", s->temp_ambiente_c);
        oled_texto(OLED_LARGURA - oled_texto_largura(txt, 1), 40, txt, 1, true);
        snprintf(txt, sizeof(txt), "%d%%", s->umidade_pct);
        oled_texto(OLED_LARGURA - oled_texto_largura(txt, 1), 50, txt, 1, true);
    }
    if (tem_aviso(s)) faixa_aviso(s);
}

// ---------------- standby: menu de nível (aparece ao apertar BT2) ----------------

static void tela_menu_nivel(const dados_compartilhados_t *s){
    char txt[32];
    topo(s, "ESCOLHA O NIVEL", NULL);
    static const char *nomes[DIF_QTD] = { "FACIL", "NORMAL", "DIFIC" };
    for (int d = 0; d < DIF_QTD; d++) {
        int x = 2 + d * 42, y = 12;
        bool sel = (int)s->dificuldade == d;
        if (sel) oled_retangulo_cheio(x, y, 40, 21, true);
        else     oled_retangulo(x, y, 40, 21, true);
        oled_texto(x + (40 - oled_texto_largura(nomes[d], 1)) / 2, y + 3, nomes[d], 1, !sel);
        for (int b = 0; b <= d; b++) {                     // "força" do nível em barrinhas
            oled_retangulo_cheio(x + 12 + b * 6, y + 17 - (b + 1) * 2, 4, (b + 1) * 2, !sel);
        }
    }
    dificuldade_t d = s->dificuldade;
    int qtd = jogo_qtd_pelucias(d);
    snprintf(txt, sizeof(txt), "%d %s  %ds", qtd,
             jogo_pelucias_escondidas(d) ? "escondida" : "visiveis", jogo_tempo_partida_s(d));
    oled_texto(2, 36, txt, 1, true);
    oled_texto(2, 45, jogo_pelucias_escondidas(d) ? "LED verde = RADAR" : "LED verde = TURBO", 1, true);
    rodape(s, "BT1 ficha  BT2 nivel");
}

// ---------------- standby: "modo atração" de fliperama (4 cenas de ~3 s) ----------------

static void cena_letreiro(uint32_t quadro){
    desenho_lampadas(0, 0, OLED_LARGURA, 50, quadro);
    oled_texto_centralizado(12, "PELUCIA", 2, true);
    oled_texto_centralizado(32, "a maquina de garra", 1, true);
}

static void cena_demo(uint32_t quadro){
    static const struct { int x, y; tipo_pelucia_t t; } monte[] = {
        { 20, 14, PELUCIA_URSO }, { 52, 36, PELUCIA_COELHO }, { 86, 18, PELUCIA_GATO },
        { 108, 38, PELUCIA_URSO }, { 36, 40, PELUCIA_GATO },
    };
    oled_retangulo(0, 0, OLED_LARGURA, 51, true);
    for (size_t i = 0; i < sizeof(monte) / sizeof(monte[0]); i++) {
        desenho_pelucia_mini(monte[i].x, monte[i].y, monte[i].t, true);
    }
    float t = (float)quadro;
    int cx = 64 + (int)(50.0f * sinf(t * 0.07f));        // garra passeando sozinha
    int cy = 25 + (int)(17.0f * sinf(t * 0.11f));
    desenho_garra_topo(cx, cy, 6, quadro);
    texto_invertido(OLED_LARGURA - 26, 2, "DEMO");
}

static void cena_recorde(const dados_compartilhados_t *s, uint32_t quadro){
    char txt[40];
    desenho_trofeu_grande(8, 10);
    for (int i = 0; i < 4; i++) {                         // brilhos em volta do troféu
        int fase = ((int)quadro + i * 3) % 12;
        if (fase < 4) {
            int x = i % 2 ? 32 : 4, y = i < 2 ? 8 : 34;
            oled_linha_h(x - fase / 2, y, fase + 1, true);
            oled_linha_v(x, y - fase / 2, fase + 1, true);
        }
    }
    oled_texto(40, 6, "HIGH SCORE", 1, true);
    snprintf(txt, sizeof(txt), "%lu", (unsigned long)s->recordes.melhor_pontos);
    oled_texto(40, 18, txt, 2, true);
    snprintf(txt, sizeof(txt), "premios %lu/%lu", (unsigned long)s->recordes.premios,
             (unsigned long)s->recordes.partidas);
    oled_texto(40, 40, txt, 1, true);
}

static void cena_ficha(uint32_t quadro){
    int pulo = (int)(10.0f * fabsf(sinf((float)quadro * 0.25f)));
    desenho_moeda(20, 36 - pulo, 9);
    oled_linha_h(6, 47, 28, true);                        // "chão" da moeda
    if ((quadro / 4) % 2) {
        oled_texto(44, 8, "INSIRA", 2, true);
        oled_texto(50, 28, "FICHA", 2, true);
    }
}

static void tela_standby(const dados_compartilhados_t *s, uint32_t quadro){
    if (agora_ms() < s->menu_ate_ms) {
        tela_menu_nivel(s);
        return;
    }
    switch ((quadro / 38) % 4) {
    case 0:  cena_letreiro(quadro); break;
    case 1:  cena_demo(quadro); break;
    case 2:  cena_recorde(s, quadro); break;
    default: cena_ficha(quadro); break;
    }
    rodape(s, (quadro / 10) % 2 ? "BT1 ficha  BT2 nivel" : jogo_nome_dificuldade(s->dificuldade));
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
    if (s->eixo_travado) {
        // Eixo travado: seta piscando mostra para que lado girar o POT até "encontrar" a garra
        if ((quadro / 3) % 2) oled_texto(OLED_LARGURA - 12, 26, s->trava_dir > 0 ? ">>" : "<<", 1, true);
    } else {
        snprintf(txt, sizeof(txt), "%d", (int)(s->eixo_y ? s->garra_y : s->garra_x));
        oled_texto(OLED_LARGURA - oled_texto_largura(txt, 1), 26, txt, 1, true);
    }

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
    } else {
        // Medidor de sopro: enche conforme a umidade/temperatura sobe (cheio = turbo)
        icone_vento(PAINEL_X, 48);
        desenho_barra(PAINEL_X + 9, 49, OLED_LARGURA - PAINEL_X - 9, 7, s->forca_sopro_pct);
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
    char txt[32];
    int64_t t = agora_ms() - s->estado_desde_ms;
    if (t < REVELACAO_MS) {
        tela_revelacao(s, quadro);
        return;
    }
    t -= REVELACAO_MS;
    if (s->ganhou) {
        // Confete na tela toda, pelúcia grande pulando e pontos "contando"
        desenho_confete(quadro);
        oled_retangulo_cheio(38, 2, OLED_LARGURA - 38, 50, false);
        oled_retangulo_cheio(0, RODAPE_LINHA_Y - 1, OLED_LARGURA, OLED_ALTURA, false);
        int pulo = (int)(4.0f * fabsf(sinf((float)quadro * 0.4f)));
        oled_retangulo_cheio(4, 14 - pulo, 28, 28, false);
        desenho_pelucia_grande(18, 28 - pulo, tipo_pega(s), 3);
        oled_texto(40, 4, "PREMIO!", 2, true);
        uint32_t mostrados = t >= 800 ? s->pontos : (uint32_t)(s->pontos * t / 800);
        snprintf(txt, sizeof(txt), "+%lu pontos", (unsigned long)mostrados);
        oled_texto(40, 24, txt, 1, true);
        if (s->novo_recorde) {
            if ((quadro / 4) % 2) texto_invertido(40, 36, "NOVO RECORDE!");
        } else {
            icone_trofeu(40, 36);
            snprintf(txt, sizeof(txt), "recorde %lu", (unsigned long)s->recordes.melhor_pontos);
            oled_texto(50, 36, txt, 1, true);
        }
    } else {
        // Garra vazia balançando no cabo
        float ang = 0.35f * sinf((float)quadro * 0.3f);
        int ex = 18 + (int)(22.0f * sinf(ang)), ey = 2 + (int)(22.0f * cosf(ang));
        oled_linha(18, 0, ex, ey, true);
        desenho_garra_lado(ex, ey, 70);
        bool quase = s->pegada != PEGADA_ERROU;
        oled_texto(40, 4, quase ? "QUASE!" : "ERROU!", 2, true);
        oled_texto(40, 24, s->escorregou ? "Escorregou..." : "Garra vazia", 1, true);
        snprintf(txt, sizeof(txt), "dist %.0f > %.0f", s->distancia, jogo_margem(s->dificuldade, s->turbo));
        if (s->pegada == PEGADA_ERROU) oled_texto(40, 34, txt, 1, true);
        else oled_texto(40, 34, s->pegada == PEGADA_FIRME ? "pegada firme" : "de raspao", 1, true);
    }
    if (s->tempo_esgotou) oled_texto(40, 45, "(tempo esgotou)", 1, true);
    else if (s->turbo)    oled_texto(40, 45, "(com turbo)", 1, true);
    rodape(s, "BT1/BT2: continuar");
}

// ---------------- resfriando (proteção térmica) ----------------

static void tela_resfriando(const dados_compartilhados_t *s, uint32_t quadro){
    char txt[32];
    topo(s, "GARRA ESFRIANDO", NULL);

    // Garra parada soltando vapor
    oled_linha_v(30, TOPO_LINHA_Y + 1, 23, true);
    desenho_garra_lado(30, 33, 20);
    desenho_vapor(6, 50, quadro);                       // vapor subindo da garra quente

    snprintf(txt, sizeof(txt), "~%.0f" OLED_GRAU "C", s->bobina_c);
    oled_texto(44, 13, txt, 2, true);

    // Quanto falta: T(t) = Ta + (T0 - Ta) e^(-k t)  =>  t = ln((T0 - Ta)/(Tf - Ta)) / k
    float amb = (float)s->temp_ambiente_c;
    if (s->bobina_c > BOBINA_FRIA_C && BOBINA_FRIA_C > amb) {
        int falta = (int)(logf((s->bobina_c - amb) / (BOBINA_FRIA_C - amb)) / BOBINA_RESFRIA_POR_S + 0.5f);
        snprintf(txt, sizeof(txt), "libera em ~%ds", falta);
    } else {
        snprintf(txt, sizeof(txt), "libera <%.0f" OLED_GRAU "C", (double)BOBINA_FRIA_C);
    }
    oled_texto(44, 32, txt, 1, true);
    int pct = (int)((BOBINA_QUENTE_C - s->bobina_c) * 100 / (BOBINA_QUENTE_C - BOBINA_FRIA_C));
    desenho_barra(44, 42, OLED_LARGURA - 44, 7, pct);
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
