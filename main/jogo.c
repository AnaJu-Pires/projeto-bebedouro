/*
 * jogo.c - REGRAS do jogo de garra (só contas: sem FreeRTOS e sem hardware)
 *
 * Funções "puras": recebem valores e devolvem um resultado. Como não dependem de
 * pino nem de task, dá para testar no PC. A task_jogo chama estas funções para
 * sortear as pelúcias, medir distâncias, avaliar a pegada, calcular pontos,
 * transformar o POT em velocidade (joystick) e definir o ritmo do radar.
 */
#include <math.h>
#include "jogo.h"

// Nome do nível em texto (para tela e monitor)
const char *jogo_nome_dificuldade(dificuldade_t dif)
{
    static const char *nomes[DIF_QTD] = { "FACIL", "NORMAL", "DIFICIL" };
    return dif < DIF_QTD ? nomes[dif] : "?";
}

// Quantas pelúcias o nível tem (consulta numa tabela)
int jogo_qtd_pelucias(dificuldade_t dif)
{
    static const int qtd[DIF_QTD] = { PELUCIAS_FACIL, PELUCIAS_NORMAL, PELUCIAS_DIFICIL };
    return qtd[dif];
}

// No difícil as pelúcias ficam escondidas na tela e o LED verde vira radar
bool jogo_pelucias_escondidas(dificuldade_t dif)
{
    return dif == DIF_DIFICIL;
}

// Duração da partida: 30 s no fácil/normal, 45 s no difícil
int jogo_tempo_partida_s(dificuldade_t dif)
{
    static const int tempo[DIF_QTD] = { TEMPO_PARTIDA_FACIL_S, TEMPO_PARTIDA_NORMAL_S,
                                        TEMPO_PARTIDA_DIFICIL_S };
    return tempo[dif];
}

// Número aleatório entre min e max. O gerador vem por parâmetro
// (na placa é o esp_random, o gerador de hardware do ESP32)
static int sortear_entre(int min, int max, gerador_aleatorio_t aleatorio)
{
    return min + (int)(aleatorio() % (uint32_t)(max - min + 1));
}

// Sorteia a posição de cada pelúcia: tenta até 30 vezes achar um lugar longe das
// que já foram colocadas (distância por Pitágoras) e sorteia o desenho de cada uma
void jogo_sortear_pelucias(pelucia_t *pelucias, int qtd, gerador_aleatorio_t aleatorio)
{
    for (int i = 0; i < qtd; i++) {
        for (int tentativa = 0; tentativa < 30; tentativa++) {
            pelucias[i].x = (uint8_t)sortear_entre(CAMPO_MIN, CAMPO_MAX, aleatorio);
            pelucias[i].y = (uint8_t)sortear_entre(CAMPO_MIN, CAMPO_MAX, aleatorio);
            bool longe = true;
            for (int j = 0; j < i; j++) {
                float dx = (float)pelucias[i].x - pelucias[j].x;
                float dy = (float)pelucias[i].y - pelucias[j].y;
                if (sqrtf(dx * dx + dy * dy) < PELUCIAS_DISTANCIA_MIN) longe = false;
            }
            if (longe) break;
        }
        pelucias[i].tipo = (tipo_pelucia_t)(aleatorio() % PELUCIA_TIPOS);
    }
}

// Acha a pelúcia mais perto da garra e devolve a distância.
// por_eixo = true (difícil): usa o PIOR eixo, max(|dx|, |dy|), então os dois eixos
// precisam estar dentro da margem (regra do original). Senão: linha reta.
int jogo_mais_perto(const pelucia_t *pelucias, int qtd, float x, float y, bool por_eixo,
                    float *distancia)
{
    int melhor = -1;
    float menor = 1e9f;
    for (int i = 0; i < qtd; i++) {
        float dx = x - pelucias[i].x;
        float dy = y - pelucias[i].y;
        float d = por_eixo ? fmaxf(fabsf(dx), fabsf(dy))   // pior eixo (original)
                           : sqrtf(dx * dx + dy * dy);     // linha reta (Pitágoras)
        if (d < menor) {
            menor = d;
            melhor = i;
        }
    }
    if (distancia) *distancia = menor;
    return melhor;
}

// Margem de acerto do nível; com turbo, multiplicada por 1,5
float jogo_margem(dificuldade_t dif, bool turbo)
{
    static const int margem[DIF_QTD] = { MARGEM_FACIL, MARGEM_NORMAL, MARGEM_DIFICIL };
    float m = (float)margem[dif];
    return turbo ? m * TURBO_MARGEM_X10 / 10.0f : m;
}

// Avalia a pegada: dentro da margem = FIRME, até o dobro = RASPÃO, mais longe = ERROU
pegada_t jogo_avaliar_pegada(float distancia, float margem)
{
    if (distancia <= margem)        return PEGADA_FIRME;
    if (distancia <= 2.0f * margem) return PEGADA_RASPAO;
    return PEGADA_ERROU;
}

// Chance (%) da pelúcia escorregar na subida; com turbo, a pegada firme nunca escorrega
int jogo_chance_escorregar(dificuldade_t dif, pegada_t pegada, bool turbo)
{
    static const int firme[DIF_QTD]  = { ESCORREGA_FIRME_FACIL, ESCORREGA_FIRME_NORMAL,
                                         ESCORREGA_FIRME_DIFICIL };
    static const int raspao[DIF_QTD] = { ESCORREGA_RASPAO_FACIL, ESCORREGA_RASPAO_NORMAL,
                                         ESCORREGA_RASPAO_DIFICIL };
    switch (pegada) {
    case PEGADA_FIRME:  return turbo ? 0 : firme[dif];
    case PEGADA_RASPAO: return turbo ? ESCORREGA_TURBO_RASPAO : raspao[dif];
    default:            return 100;   // não pegou nada
    }
}

// Pontos = valor do nível (fácil 100, normal 200, difícil 300) + 5 por segundo que sobrou
uint32_t jogo_pontos(dificuldade_t dif, int segundos_restantes)
{
    if (segundos_restantes < 0) segundos_restantes = 0;
    return (uint32_t)(PONTOS_POR_NIVEL * ((int)dif + 1) + PONTOS_POR_SEGUNDO * segundos_restantes);
}

// POT como JOYSTICK de velocidade:
//   desvio = quanto o POT está longe do meio (-50 a +50);
//   dentro da zona morta -> 0 (garra parada);
//   fora dela -> velocidade cresce de vel_min até vel_max conforme gira; o sinal é o sentido.
float jogo_velocidade_joystick(int pot_pct, int zona_morta, float vel_min, float vel_max)
{
    float desvio = (float)pot_pct - 50.0f;            // -50..+50 em volta do meio
    float fora   = fabsf(desvio) - (float)zona_morta;  // quanto passou da zona morta
    if (fora <= 0) return 0;                           // no meio: parada
    float curso  = 50.0f - (float)zona_morta;          // o que sobra até o fim do POT
    float v = vel_min + (vel_max - vel_min) * fora / curso;
    if (v > vel_max) v = vel_max;
    return desvio > 0 ? v : -v;
}

// Anda a garra: novo = atual + velocidade x tempo, preso entre 0 e 100 (bordas).
// A velocidade REAL é 0 quando bate no fim do trilho (aí o motor não é acionado).
float jogo_andar_eixo(float atual, float velocidade, float dt_s, float *velocidade_real)
{
    float novo = atual + velocidade * dt_s;
    if (novo < 0)   novo = 0;                          // fim do trilho
    if (novo > 100) novo = 100;
    if (velocidade_real) *velocidade_real = dt_s > 0 ? fabsf(novo - atual) / dt_s : 0;
    return novo;
}

// radar do difícil: mais perto = LED verde pisca mais rápido (50 a 600 ms)
uint32_t jogo_radar_meio_periodo_ms(float distancia)
{
    if (distancia > 100) distancia = 100;
    return 50 + (uint32_t)(distancia * 550.0f / 100.0f);
}
