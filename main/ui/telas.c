/*
 * telas.c - uma função por tela do OLED 128x64. Recebem uma CÓPIA da struct
 * (feita pela task_display com o mutex), então desenham sem segurar o mutex.
 *
 * Estilo "fliperama":
 *   DESLIGADA  a máquina vista de frente com o letreiro e o vidro apagados + power piscando
 *   ABERTURA   uma ficha cai na fenda, a tela pisca e o letreiro acende ("PRESS START")
 *   STANDBY    tela FIXA: a mesma máquina, agora ACESA (letreiro piscando, garra
 *              passeando no vidro) + nível, recorde e "INSIRA FICHA" piscando.
 *              Ao apertar BT2 aparece o menu de nível por 4 s.
 *   RESULTADO  prêmio: confete, pelúcia grande pulando e pontos contando;
 *              derrota: garra vazia balançando no cabo
 *   DESCANSO   garra balançando, uso no último minuto e quanto falta para liberar
 *   TESTE      MODO TESTE do fliperama: saídas, entradas, FreeRTOS e placar
 *
 * Telas de texto (menu, teste) usam a barra do topo (y 0..9) e o rodapé (y 54..63),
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

// ---------------- campo (vista de cima) ----------------
#define CAMPO_PX         64      // quadrado 64x64 no canto esquerdo
#define CAMPO_BORDA      5       // 0..100 vira 5..59 px
#define CAMPO_ESCALA     54      // px para 100 unidades (mesma escala em X e Y)
#define PAINEL_X         68

// Prende um valor entre min e max
static int limitar(int v, int min, int max){ return v < min ? min : (v > max ? max : v); }
// Converte a posição lógica (0 a 100) em pixel dentro do campo desenhado
static int campo_px(float v){ return CAMPO_BORDA + (int)(v * CAMPO_ESCALA / 100.0f + 0.5f); }

// Letreiro do topo: faixa ACESA com o título apagado (como a marquise do fliperama)
// e, à direita, a temperatura ambiente do DHT11 (ou o texto pedido).
static void topo(const dados_compartilhados_t *s, const char *titulo, const char *direita){
    char lado[16];
    if (direita == NULL) {
        snprintf(lado, sizeof(lado), s->dht_valido ? "%d" OLED_GRAU "C" : "--" OLED_GRAU "C",
                 s->temp_ambiente_c);
        direita = lado;
    }
    oled_retangulo_cheio(0, 0, OLED_LARGURA, TOPO_LINHA_Y, true);
    oled_texto(1, 1, titulo, 1, false);
    oled_texto(OLED_LARGURA - 1 - oled_texto_largura(direita, 1), 1, direita, 1, false);
}

// Existe um aviso rápido ainda dentro do prazo? (ex.: "SOPRO! GARRA TURBO")
static bool tem_aviso(const dados_compartilhados_t *s){
    return s->aviso[0] != '\0' && agora_ms() < s->aviso_ate_ms;
}

// Aviso rápido: faixa acesa no rodapé com o texto apagado no meio
static void faixa_aviso(const dados_compartilhados_t *s){
    int y = RODAPE_LINHA_Y;
    oled_retangulo_cheio(0, y, OLED_LARGURA, OLED_ALTURA - y, true);
    oled_texto_centralizado(y + 2, s->aviso, 1, false);
}

// Rodapé: o aviso, se houver; senão uma linha tracejada e a dica dos botões
static void rodape(const dados_compartilhados_t *s, const char *dica){
    if (tem_aviso(s)) { faixa_aviso(s); return; }
    for (int x = 0; x < OLED_LARGURA; x += 4) oled_linha_h(x, RODAPE_LINHA_Y, 2, true);
    if (dica != NULL && *dica) oled_texto_centralizado(RODAPE_LINHA_Y + 2, dica, 1, true);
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

// DIP em OFF: máquina apagada, temperatura/umidade e o símbolo de power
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

// Menu de nível (4 s depois de apertar BT2 no standby)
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

// ---------------- standby: a mesma máquina da tela DIP OFF, agora ACESA ----------------
// Tela fixa (sem trocar de cena): à esquerda a máquina com o letreiro piscando e a garra
// passeando no vidro; à direita o nível, o recorde e "INSIRA FICHA" piscando.

// Standby: máquina acesa, nível, recorde e "INSIRA FICHA"
static void tela_standby(const dados_compartilhados_t *s, uint32_t quadro){
    char txt[24];
    if (agora_ms() < s->menu_ate_ms) {
        tela_menu_nivel(s);
        return;
    }
    desenho_maquina_frente(6, 5, true, quadro);

    const int x = 60;
    oled_texto(x, 2, "NIVEL", 1, true);
    texto_invertido(x, 11, jogo_nome_dificuldade(s->dificuldade));
    icone_trofeu(x, 24);
    snprintf(txt, sizeof(txt), "%lu", (unsigned long)s->recordes.melhor_pontos);
    oled_texto(x + 10, 24, txt, 1, true);
    oled_linha_h(x, 35, OLED_LARGURA - x, true);
    if ((quadro / 6) % 2) {                                // alterna a chamada e a ajuda
        oled_texto(x, 40, "INSIRA", 1, true);
        oled_texto(x, 50, "FICHA!", 1, true);
        desenho_moeda(x + 50, 49, 5);
    } else {
        oled_texto(x, 40, "BT1 ficha", 1, true);
        oled_texto(x, 50, "BT2 nivel", 1, true);
    }
    if (tem_aviso(s)) faixa_aviso(s);
}

// ---------------- jogando (vista de cima) ----------------

// Campo visto de cima: pelúcias (visíveis ou não), garra e zona de acerto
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

// Partida: campo à esquerda; tempo, eixo, margem e medidor de sopro à direita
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
    if (s->garra_dir != 0) {
        // Joystick fora do meio: seta no sentido do movimento (dupla = rápido)
        bool rapido = s->garra_vel > (GARRA_VELOCIDADE_MIN + GARRA_VELOCIDADE_MAX) / 2;
        const char *seta = s->garra_dir > 0 ? (rapido ? ">>" : ">") : (rapido ? "<<" : "<");
        oled_texto(OLED_LARGURA - oled_texto_largura(seta, 1), 26, seta, 1, true);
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
    } else if (!s->sopro_armado) {
        // O sensor ainda está "molhado" de um sopro anterior: espera secar
        icone_vento(PAINEL_X, 48);
        if ((quadro / 4) % 2) oled_texto(PAINEL_X + 10, 48, "secando", 1, true);
    } else {
        // Medidor de sopro: enche conforme a umidade/temperatura sobe (cheio = turbo)
        icone_vento(PAINEL_X, 48);
        desenho_barra(PAINEL_X + 9, 49, OLED_LARGURA - PAINEL_X - 9, 7, s->forca_sopro_pct);
    }

    if (tem_aviso(s)) faixa_aviso(s);
}

// ---------------- garra (vista de lado) ----------------

// Qual desenho de pelúcia está preso na garra
static tipo_pelucia_t tipo_pega(const dados_compartilhados_t *s){
    return s->mais_perto >= 0 ? s->pelucias[s->mais_perto].tipo : PELUCIA_URSO;
}

#define LADO_TRILHO_Y    12
#define LADO_CABO_MIN    15      // garra lá em cima
#define LADO_CABO_MAX    38      // garra no fundo
#define LADO_X_MONTE     52      // onde a garra desce
#define LADO_X_SAIDA     116     // saída de prêmios

// Garra de lado: desce, fecha, sobe (e pode escorregar), leva até a saída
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

// Depois da garra: revela onde estavam as pelúcias e a distância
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

// Prêmio (confete, pelúcia e pontos) ou derrota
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

// ---------------- descanso (limite de uso da garra) ----------------

// Garra em descanso: uso no último minuto e quanto falta para liberar
static void tela_descanso(const dados_compartilhados_t *s, uint32_t quadro){
    char txt[32];
    topo(s, "GARRA EM PAUSA", NULL);

    // Garra parada, aberta, balançando devagar no cabo
    int dx = (int)lroundf(2.0f * sinf((float)quadro * 0.15f));
    oled_linha(20, TOPO_LINHA_Y + 1, 20 + dx, 30, true);
    desenho_garra_lado(20 + dx, 30, 90);

    snprintf(txt, sizeof(txt), "%ds", s->libera_em_s);
    oled_texto(44, 12, txt, 2, true);
    oled_texto(44, 29, "para liberar", 1, true);

    // Uso no último minuto: barra de 0 até o limite
    snprintf(txt, sizeof(txt), "uso %.1fs de %ds", s->garra_uso_ms / 1000.0f, USO_LIMITE_MS / 1000);
    oled_texto(44, 38, txt, 1, true);
    desenho_barra(44, 47, OLED_LARGURA - 44, 6, (int)(s->garra_uso_ms * 100 / USO_LIMITE_MS));
    rodape(s, "BT2 troca nivel");
}

// ---------------- MODO TESTE (BT1 segurado no standby) ----------------
// Igual ao "service mode" das máquinas de fliperama: o técnico confere cada peça.

// Posição vertical da linha n nas telas do MODO TESTE
static int teste_y(int n){ return CONTEUDO_Y + 1 + n * 8; }

// Título do MODO TESTE com a página (1/4 a 4/4)
static void topo_teste(const dados_compartilhados_t *s, const char *titulo){
    char num[8];
    snprintf(num, sizeof(num), "%d/%d", s->teste_item + 1, TESTE_QTD);
    topo(s, titulo, num);
}

// Caixinha 6x7: cheia = ativo agora
static void caixa(int x, int y, bool ativo){
    if (ativo) oled_retangulo_cheio(x, y, 6, 7, true);
    else       oled_retangulo(x, y, 6, 7, true);
}

// Uma linha "[x] NOME  detalhe"
static void linha_teste(int n, bool ativo, const char *nome, const char *detalhe){
    int y = teste_y(n);
    caixa(0, y, ativo);
    oled_texto(9, y, nome, 1, true);
    if (detalhe) oled_texto(OLED_LARGURA - oled_texto_largura(detalhe, 1), y, detalhe, 1, true);
}

// MODO TESTE 1: saídas (LEDs, buzzer, relé, motor) acesas uma por vez
static void teste_saidas(const dados_compartilhados_t *s){
    char txt[16];
    topo_teste(s, "TESTE: SAIDAS");
    int p = s->teste_passo;
    int y = teste_y(0);                                  // os 3 LEDs numa linha só
    oled_texto(0, y, "LEDs", 1, true);
    static const char *cor[3] = { "R", "G", "B" };
    for (int i = 0; i < 3; i++) {
        caixa(40 + i * 18, y, p == i);
        oled_texto(48 + i * 18, y, cor[i], 1, true);
    }
    linha_teste(1, p == 3, "Buzzer", "GPIO13");
    linha_teste(2, p == 4, "Rele K1", s->rele_ligado ? "LIGADO" : "GPIO19");
    snprintf(txt, sizeof(txt), "%d%%", s->motor_pct);
    linha_teste(3, p == 5, "Motor J5", p == 5 ? txt : "GPIO32");
    oled_texto(0, teste_y(4), p < 0 ? "BT2 = testar tudo" : "uma saida por vez", 1, true);
    rodape(s, "BT1 prox  1,5s sai");
}

// MODO TESTE 2: botões, DIP, POT e DHT11 ao vivo
static void teste_entradas(const dados_compartilhados_t *s){
    char txt[32];
    topo_teste(s, "TESTE: ENTRADAS");
    int y = teste_y(0);                                  // botões e DIP numa linha
    caixa(0, y, s->bt1_apertado);  oled_texto(9, y, "BT1", 1, true);
    caixa(36, y, s->bt2_apertado); oled_texto(45, y, "BT2", 1, true);
    caixa(72, y, s->chave_dip);    oled_texto(81, y, "DIP", 1, true);
    snprintf(txt, sizeof(txt), "POT%3d%%", s->pot_pct);
    oled_texto(0, teste_y(1), txt, 1, true);
    desenho_barra(46, teste_y(1), OLED_LARGURA - 46, 7, s->pot_pct);
    if (s->dht_valido) snprintf(txt, sizeof(txt), "DHT %d" OLED_GRAU "C %d%% base %.0f", s->temp_ambiente_c,
                                s->umidade_pct, s->umidade_base);
    else               snprintf(txt, sizeof(txt), "DHT falhas: %lu", (unsigned long)s->dht_falhas);
    oled_texto(0, teste_y(2), txt, 1, true);
    icone_vento(0, teste_y(3));
    desenho_barra(9, teste_y(3), OLED_LARGURA - 9, 7, s->forca_sopro_pct);
    oled_texto(0, teste_y(4), "sopre: a barra enche", 1, true);
    rodape(s, "BT1 prox  1,5s sai");
}

// MODO TESTE 3: total de tasks, núcleo do jogo, memória livre, tempo ligado, UART
static void teste_rtos(const dados_compartilhados_t *s){
    char txt[40];
    topo_teste(s, "TESTE: FreeRTOS");
    snprintf(txt, sizeof(txt), "Tasks no chip: %u", (unsigned)uxTaskGetNumberOfTasks());
    oled_texto(0, teste_y(0), txt, 1, true);
    oled_texto(0, teste_y(1), " jogo: nucleo 1 (5)", 1, true);
    snprintf(txt, sizeof(txt), "Memoria livre %luKB", (unsigned long)(esp_get_free_heap_size() / 1024));
    oled_texto(0, teste_y(2), txt, 1, true);
    int seg = (int)(agora_ms() / 1000);
    snprintf(txt, sizeof(txt), "Ligada %02d:%02d:%02d", seg / 3600, (seg / 60) % 60, seg % 60);
    oled_texto(0, teste_y(3), txt, 1, true);
    snprintf(txt, sizeof(txt), "UART tx %lu cmd %lu", (unsigned long)s->uart_linhas_enviadas,
             (unsigned long)s->uart_comandos);
    oled_texto(0, teste_y(4), txt, 1, true);
    rodape(s, "BT1 prox  1,5s sai");
}

// MODO TESTE 4: recordes salvos na NVS
static void teste_placar(const dados_compartilhados_t *s){
    char txt[40];
    const recordes_t *r = &s->recordes;
    topo_teste(s, "TESTE: PLACAR NVS");
    icone_trofeu(0, teste_y(0));
    snprintf(txt, sizeof(txt), "Melhor: %lu pts", (unsigned long)r->melhor_pontos);
    oled_texto(10, teste_y(0), txt, 1, true);
    snprintf(txt, sizeof(txt), "  no nivel %s", r->melhor_pontos ? jogo_nome_dificuldade((dificuldade_t)r->melhor_dificuldade) : "-");
    oled_texto(0, teste_y(1), txt, 1, true);
    snprintf(txt, sizeof(txt), "Partidas: %lu", (unsigned long)r->partidas);
    oled_texto(0, teste_y(2), txt, 1, true);
    snprintf(txt, sizeof(txt), "Premios:  %lu (%lu%%)", (unsigned long)r->premios,
             (unsigned long)(r->partidas ? r->premios * 100 / r->partidas : 0));
    oled_texto(0, teste_y(3), txt, 1, true);
    snprintf(txt, sizeof(txt), "Garra %.1fs/min", s->garra_uso_ms / 1000.0f);
    oled_texto(0, teste_y(4), txt, 1, true);
    rodape(s, "BT1 prox  1,5s sai");
}

// Escolhe qual das 4 telas do MODO TESTE desenhar
static void tela_teste(const dados_compartilhados_t *s){
    switch (s->teste_item) {
    case TESTE_SAIDAS:   teste_saidas(s); break;
    case TESTE_ENTRADAS: teste_entradas(s); break;
    case TESTE_RTOS:     teste_rtos(s); break;
    default:             teste_placar(s); break;
    }
}

// ---------------- ponto de entrada ----------------

// Função chamada pela task_display: escolhe a tela pelo estado atual da máquina
void telas_desenhar(const dados_compartilhados_t *s, uint32_t quadro){
    oled_limpar();
    switch (s->estado) {
    case ESTADO_DESLIGADO:  tela_desligado(s, quadro); break;
    case ESTADO_JOGANDO:    tela_jogando(s, quadro); break;
    case ESTADO_GARRA:      tela_garra(s, quadro); break;
    case ESTADO_RESULTADO:  tela_resultado(s, quadro); break;
    case ESTADO_DESCANSO:   tela_descanso(s, quadro); break;
    case ESTADO_TESTE:      tela_teste(s); break;
    case ESTADO_STANDBY:    tela_standby(s, quadro); break;
    }
}
