// task_jogo - o "cérebro": máquina de estados do jogo, a cada 20 ms ou quando chega evento.
// Não lê nem escreve pino: recebe eventos pela fila_eventos e deixa pedidos na struct
// (a task_atuadores liga motor/relé, a sinalização os LEDs e o som, o display a tela).
// Estados: DESLIGADO -> STANDBY -> JOGANDO -> GARRA -> RESULTADO -> STANDBY
//          (+ DESCANSO quando a garra foi muito usada, + TESTE com BT1 segurado)
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_random.h"
#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
#include "jogo.h"
#include "recordes.h"

static bool salvar_recordes_pendente = false;
static int  ultimo_tic_s = -1;

// funções de apoio: todas são chamadas com o mutex já pego

static void definir_aviso(const char *texto, uint32_t duracao_ms)
{
    strncpy(sistema.aviso, texto, sizeof(sistema.aviso) - 1);
    sistema.aviso[sizeof(sistema.aviso) - 1] = '\0';
    sistema.aviso_ate_ms = agora_ms() + duracao_ms;
}

static void mudar_estado(estado_sistema_t novo)
{
    printf("[task_jogo] %s -> %s\n", estado_nome(sistema.estado), estado_nome(novo));
    sistema.estado          = novo;
    sistema.estado_desde_ms = agora_ms();
}

static void mudar_fase(fase_garra_t fase)
{
    sistema.fase          = fase;
    sistema.fase_desde_ms = agora_ms();
}

static void entrar_standby(void)
{
    mudar_estado(ESTADO_STANDBY);
    sistema.teste_passo      = -1;
    sistema.motor_pedido_pct = 0;
    sistema.garra_fechada    = false;
}

static void trocar_dificuldade(void)
{
    sistema.dificuldade = (dificuldade_t)((sistema.dificuldade + 1) % DIF_QTD);
    printf("[task_jogo] Dificuldade: %s (margem %.0f, %d pelucias)\n",
           jogo_nome_dificuldade(sistema.dificuldade), jogo_margem(sistema.dificuldade, false),
           jogo_qtd_pelucias(sistema.dificuldade));
    tocar_som(SOM_CLIQUE);
}

// ficha: sorteia as pelúcias, zera a partida e começa o relógio
static void comecar_partida(void)
{
    dificuldade_t dif = sistema.dificuldade;
    sistema.qtd_pelucias = jogo_qtd_pelucias(dif);
    jogo_sortear_pelucias(sistema.pelucias, sistema.qtd_pelucias, esp_random);

    // garra começa no canto da saída de prêmios
    sistema.garra_x = 0;
    sistema.garra_y = 0;
    sistema.garra_vel = 0;
    sistema.altura_pct = 0;
    sistema.eixo_y = false;
    sistema.garra_dir = 0;
    sistema.turbo = false;
    sistema.carregando = false;
    sistema.escorregou = false;
    sistema.ganhou = false;
    sistema.tempo_esgotou = false;
    sistema.novo_recorde = false;
    sistema.pontos = 0;
    sistema.inicio_partida_ms = agora_ms();
    sistema.tempo_restante_s = jogo_tempo_partida_s(dif);
    // se o sensor ainda está "molhado" do sopro anterior, o turbo só arma depois que secar
    sistema.sopro_armado = !sistema.sopro;
    ultimo_tic_s = -1;

    printf("\n=== FICHA INSERIDA! %s, %d pelucias ===\n", jogo_nome_dificuldade(dif),
           sistema.qtd_pelucias);
    for (int i = 0; i < sistema.qtd_pelucias; i++) {
        printf("[task_jogo]   pelucia %d em X=%d Y=%d\n", i, sistema.pelucias[i].x,
               sistema.pelucias[i].y);
    }
    mudar_estado(ESTADO_JOGANDO);
    tocar_som(SOM_FICHA);
}

// soprou: turbo ligado (margem maior), aviso na tela e som
static void ativar_turbo(void)
{
    if (sistema.estado != ESTADO_JOGANDO || sistema.turbo) return;
    sistema.forca_sopro_pct = 100;
    sistema.turbo = true;
    definir_aviso("SOPRO! GARRA TURBO", 2500);
    tocar_som(SOM_TURBO);
    printf("[task_jogo] Sopro detectado: GARRA TURBO (margem x1,5)\n");
}

// BT2 ou tempo acabou: a garra começa a descer
static void descer_garra(void)
{
    sistema.motor_pedido_pct = 0;
    sistema.garra_vel = 0;
    mudar_estado(ESTADO_GARRA);
    mudar_fase(FASE_DESCENDO);
    tocar_som(SOM_GARRA);
    printf(">>> ABAIXANDO A GARRA em X=%.0f Y=%.0f <<<\n", sistema.garra_x, sistema.garra_y);
}

// garra fechou: vê se pegou e já sorteia se vai escorregar na subida
static void fechar_garra(void)
{
    float margem = jogo_margem(sistema.dificuldade, sistema.turbo);
    sistema.pegada = jogo_avaliar_pegada(sistema.distancia, margem);
    sistema.carregando = sistema.pegada != PEGADA_ERROU;
    int chance = jogo_chance_escorregar(sistema.dificuldade, sistema.pegada, sistema.turbo);
    sistema.escorregou = sistema.carregando && (int)(esp_random() % 100) < chance;

    static const char *nomes[] = { "VAZIO...", "DE RASPAO!", "PEGOU FIRME!" };
    definir_aviso(nomes[sistema.pegada], 1500);
    printf(">>> FECHANDO: distancia %.1f, margem %.1f -> %s (chance de escorregar %d%%)\n",
           sistema.distancia, margem, nomes[sistema.pegada], chance);
    if (sistema.carregando) tocar_som(SOM_PEGOU);
}

// fim: soma pontos e recordes (a NVS grava depois, fora do mutex)
static void finalizar_partida(void)
{
    sistema.ganhou = sistema.carregando;
    sistema.carregando = false;
    recordes_t *r = &sistema.recordes;
    r->partidas++;
    if (sistema.ganhou) {
        sistema.pontos = jogo_pontos(sistema.dificuldade, sistema.tempo_restante_s);
        r->premios++;
        if (sistema.pontos > r->melhor_pontos) {
            r->melhor_pontos = sistema.pontos;
            r->melhor_dificuldade = (uint8_t)sistema.dificuldade;
            sistema.novo_recorde = true;
        }
        tocar_som(sistema.novo_recorde ? SOM_RECORDE : SOM_VITORIA);
        printf(">>> VITORIA! +%lu pontos%s <<<\n", (unsigned long)sistema.pontos,
               sistema.novo_recorde ? " (NOVO RECORDE)" : "");
    } else {
        tocar_som(SOM_DERROTA);
        printf(">>> DERROTA! %s <<<\n", sistema.escorregou ? "A pelucia escorregou"
                                                            : "A garra voltou vazia");
    }
    salvar_recordes_pendente = true;     // grava na NVS fora do mutex
    mudar_estado(ESTADO_RESULTADO);
}

static void sair_do_resultado(void)
{
    if (sistema.garra_descanso) {
        mudar_estado(ESTADO_DESCANSO);
        sistema.motor_pedido_pct = 0;
        sistema.garra_fechada = false;
        printf("[task_jogo] Garra fechada %.1f s no ultimo minuto: descanso\n",
               sistema.garra_uso_ms / 1000.0f);
    } else {
        entrar_standby();
    }
}

// MODO TESTE: testa saídas e entradas e mostra o RTOS

static void entrar_modo_teste(void)
{
    mudar_estado(ESTADO_TESTE);
    sistema.teste_item     = TESTE_SAIDAS;
    sistema.teste_passo    = -1;
    sistema.teste_desde_ms = agora_ms();
    tocar_som(SOM_CLIQUE);
    printf("[task_jogo] MODO TESTE\n");
}

static void parar_teste_saidas(void)
{
    sistema.teste_passo      = -1;
    sistema.motor_pedido_pct = 0;
    sistema.garra_fechada    = false;
}

// testa uma saída por vez: 3 LEDs, buzzer, relé e motor (600 ms cada)
static void passo_teste(int64_t agora)
{
    if (agora - sistema.teste_desde_ms > TESTE_VOLTA_MS) {   // esquecido: volta sozinho
        parar_teste_saidas();
        entrar_standby();
        return;
    }
    if (sistema.teste_passo < 0) return;
    int passo = (int)((agora - sistema.teste_passo_desde_ms) / TESTE_PASSO_MS);
    if (passo >= TESTE_PASSOS) {
        parar_teste_saidas();
        definir_aviso("TESTE OK", 1500);
        return;
    }
    if (passo == 3 && sistema.teste_passo != 3) tocar_som(SOM_TIC);
    sistema.teste_passo      = passo;
    sistema.garra_fechada    = passo == 4;
    sistema.motor_pedido_pct = passo == 5 ? 60 : 0;
}

// cada evento (botão, DIP, UART) faz uma coisa diferente dependendo do estado

static void tratar_evento(const evento_t *ev)
{
    // Chave DIP vale em qualquer estado
    if (ev->tipo == EVT_DIP_DESLIGOU) {
        if (sistema.estado != ESTADO_DESLIGADO) {
            tocar_som(SOM_DESLIGAR);
            xSemaphoreGive(mutex_sistema);          // a rotina pega o mutex sozinha
            rotina_desligamento_sistema();
            xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        }
        return;
    }
    if (ev->tipo == EVT_DIP_LIGOU) {
        if (sistema.estado == ESTADO_DESLIGADO) {
            xSemaphoreGive(mutex_sistema);
            rotina_ligamento_sistema();
            xSemaphoreTake(mutex_sistema, portMAX_DELAY);
            entrar_standby();
            tocar_som(SOM_LIGAR);
        }
        return;
    }

    bool ficha  = ev->tipo == EVT_BT1_CLIQUE || ev->tipo == EVT_CMD_FICHA;
    bool nivel  = ev->tipo == EVT_BT2_CLIQUE || ev->tipo == EVT_CMD_NIVEL;
    bool eixo   = ev->tipo == EVT_BT1_CLIQUE || ev->tipo == EVT_CMD_EIXO;
    bool garra  = ev->tipo == EVT_BT2_CLIQUE || ev->tipo == EVT_CMD_GARRA;

    switch (sistema.estado) {
    case ESTADO_DESLIGADO:
        break;                                      // tudo ignorado com a DIP em OFF

    case ESTADO_STANDBY:
        if (ev->tipo == EVT_BT1_LONGO) {
            entrar_modo_teste();
        } else if (nivel) {
            trocar_dificuldade();
            sistema.menu_ate_ms = agora_ms() + 4000;    // mostra o menu de nível por 4 s
        } else if (ficha) {
            if (sistema.garra_descanso) {           // limite de uso da garra
                tocar_som(SOM_NEGADO);
                definir_aviso("GARRA DESCANSANDO", 2000);
            } else {
                comecar_partida();
            }
        } else if (ev->tipo == EVT_CMD_ZERAR) {
            memset(&sistema.recordes, 0, sizeof(sistema.recordes));
            salvar_recordes_pendente = true;
            definir_aviso("RECORDES ZERADOS", 2000);
        }
        break;

    case ESTADO_JOGANDO:
        if (eixo) {
            sistema.eixo_y = !sistema.eixo_y;       // igual ao original: BT1 troca o eixo
            tocar_som(SOM_CLIQUE);                  // joystick: nada pula, nada para encontrar
        } else if (garra) {
            descer_garra();
        } else if (ev->tipo == EVT_CMD_SOPRO) {
            ativar_turbo();
        }
        break;

    case ESTADO_GARRA:
        break;                                      // garra em movimento: espera acabar

    case ESTADO_RESULTADO:
        if (ficha || nivel) sair_do_resultado();    // qualquer botão pula o resultado
        break;

    case ESTADO_DESCANSO:
        if (ficha) {
            tocar_som(SOM_NEGADO);
            definir_aviso("ESPERE A GARRA", 1500);
        } else if (nivel) {
            trocar_dificuldade();
        }
        break;

    case ESTADO_TESTE:
        sistema.teste_desde_ms = agora_ms();
        if (ev->tipo == EVT_BT1_LONGO) {                // sai do MODO TESTE
            parar_teste_saidas();
            tocar_som(SOM_CLIQUE);
            entrar_standby();
        } else if (ev->tipo == EVT_BT1_CLIQUE) {        // próxima tela de teste
            parar_teste_saidas();
            sistema.teste_item = (teste_item_t)((sistema.teste_item + 1) % TESTE_QTD);
            tocar_som(SOM_CLIQUE);
        } else if (ev->tipo == EVT_BT2_CLIQUE && sistema.teste_item == TESTE_SAIDAS) {
            sistema.teste_passo = 0;                    // roda o teste das saídas
            sistema.teste_passo_desde_ms = agora_ms();
        } else if (ev->tipo == EVT_CMD_ZERAR && sistema.teste_item == TESTE_PLACAR) {
            memset(&sistema.recordes, 0, sizeof(sistema.recordes));
            salvar_recordes_pendente = true;
            definir_aviso("RECORDES ZERADOS", 2000);
        }
        break;
    }
}

// o que acontece a cada 20 ms, mesmo sem evento

// jogando: move a garra, mede a distância, vê o sopro e conta o tempo
static void passo_jogando(int64_t agora, float dt_s)
{
    // 1) POT como joystick: só o eixo escolhido anda; o motor (J5) acompanha a velocidade
    float pedida = jogo_velocidade_joystick(sistema.pot_pct, JOY_ZONA_MORTA,
                                            GARRA_VELOCIDADE_MIN, GARRA_VELOCIDADE_MAX);
    float *eixo = sistema.eixo_y ? &sistema.garra_y : &sistema.garra_x;
    float vel = 0;
    *eixo = jogo_andar_eixo(*eixo, pedida, dt_s, &vel);
    sistema.garra_dir = vel > 0.01f ? (pedida > 0 ? +1 : -1) : 0;   // no fim do trilho: 0
    sistema.garra_vel = vel;
    sistema.motor_pedido_pct = vel > 0.5f
        ? MOTOR_PCT_MIN_ANDANDO + (int)((100 - MOTOR_PCT_MIN_ANDANDO) * vel / GARRA_VELOCIDADE_MAX)
        : 0;

    // 2) pelúcia mais perto (no difícil o radar mede só o eixo que está andando)
    bool por_eixo = jogo_pelucias_escondidas(sistema.dificuldade);
    sistema.mais_perto = jogo_mais_perto(sistema.pelucias, sistema.qtd_pelucias,
                                         sistema.garra_x, sistema.garra_y, por_eixo,
                                         &sistema.distancia);
    if (por_eixo && sistema.mais_perto >= 0) {
        const pelucia_t *p = &sistema.pelucias[sistema.mais_perto];
        sistema.distancia_radar = sistema.eixo_y ? fabsf(sistema.garra_y - p->y)
                                                 : fabsf(sistema.garra_x - p->x);
    } else {
        sistema.distancia_radar = sistema.distancia;
    }

    // 3) sopro novo = turbo (precisa "secar" antes de valer outro)
    if (!sistema.sopro) sistema.sopro_armado = true;
    else if (sistema.sopro_armado) ativar_turbo();

    // 4) relógio: bipe no final e a garra desce sozinha quando o tempo acaba
    int decorrido_ms = (int)(agora - sistema.inicio_partida_ms);
    int total_s = jogo_tempo_partida_s(sistema.dificuldade);
    int restante = total_s - decorrido_ms / 1000;
    if (restante < 0) restante = 0;
    sistema.tempo_restante_s = restante;
    if (restante <= TEMPO_TIC_FINAL_S && restante > 0 && restante != ultimo_tic_s) {
        ultimo_tic_s = restante;
        tocar_som(SOM_TIC);
    }
    if (decorrido_ms >= total_s * 1000) {
        sistema.tempo_esgotou = true;
        definir_aviso("TEMPO ESGOTADO!", 1500);
        tocar_som(SOM_TEMPO_ESGOTADO);
        printf("\n>>> TEMPO ESGOTADO! DESCIDA AUTOMATICA! <<<\n");
        descer_garra();
    }
}

// garra: desce, fecha (relé), sobe, leva até a saída e solta, cada fase com seu tempo
static void passo_garra(int64_t agora)
{
    int t = (int)(agora - sistema.fase_desde_ms);
    switch (sistema.fase) {
    case FASE_DESCENDO:
        sistema.motor_pedido_pct = MOTOR_PCT_GUINCHO;
        sistema.altura_pct = t * 100 / FASE_DESCENDO_MS;
        if (t >= FASE_DESCENDO_MS) {
            sistema.altura_pct = 100;
            sistema.garra_fechada = true;            // relé K1 liga: garra fecha
            fechar_garra();
            mudar_fase(FASE_FECHANDO);
        }
        break;
    case FASE_FECHANDO:
        sistema.motor_pedido_pct = 0;
        if (t >= FASE_FECHANDO_MS) mudar_fase(FASE_SUBINDO);
        break;
    case FASE_SUBINDO:
        sistema.motor_pedido_pct = MOTOR_PCT_GUINCHO;
        sistema.altura_pct = 100 - t * 100 / FASE_SUBINDO_MS;
        if (sistema.escorregou && sistema.carregando && t >= FASE_SUBINDO_MS * 45 / 100) {
            sistema.carregando = false;              // a pelúcia cai no meio da subida
            definir_aviso("ESCORREGOU!", 1500);
            tocar_som(SOM_ESCORREGOU);
            printf("--- A PELUCIA ESCORREGOU! ---\n");
        }
        if (t >= FASE_SUBINDO_MS) {
            sistema.altura_pct = 0;
            mudar_fase(FASE_LEVANDO);
        }
        break;
    case FASE_LEVANDO:
        sistema.motor_pedido_pct = MOTOR_PCT_LEVANDO;
        if (t >= FASE_LEVANDO_MS) {
            sistema.garra_fechada = false;           // relé K1 desliga: garra abre na saída
            mudar_fase(FASE_SOLTANDO);
        }
        break;
    case FASE_SOLTANDO:
        sistema.motor_pedido_pct = 0;
        if (t >= FASE_SOLTANDO_MS) finalizar_partida();
        break;
    }
}

// chama o passo certo conforme o estado
static void passo_de_tempo(int64_t agora, float dt_s)
{
    switch (sistema.estado) {
    case ESTADO_TESTE:
        passo_teste(agora);
        break;
    case ESTADO_JOGANDO:
        passo_jogando(agora, dt_s);
        break;
    case ESTADO_GARRA:
        passo_garra(agora);
        break;
    case ESTADO_RESULTADO:
        if (agora - sistema.estado_desde_ms >= RESULTADO_MS) sair_do_resultado();
        break;
    case ESTADO_DESCANSO:
        if (!sistema.garra_descanso) {
            definir_aviso("GARRA PRONTA!", 2000);
            tocar_som(SOM_LIGAR);
            entrar_standby();
        }
        break;
    default:
        break;
    }
}

static void copiar_leitura_dht(const leitura_dht_t *l)
{
    sistema.dht_valido = l->valida;
    if (l->valida) {
        sistema.temp_ambiente_c = l->temperatura_c;
        sistema.umidade_pct     = l->umidade_pct;
        sistema.umidade_base    = l->umidade_base;
        sistema.limiar_ur       = l->limiar_ur;
        sistema.sopro           = l->sopro;
        if (!sistema.turbo) sistema.forca_sopro_pct = l->forca_sopro_pct;
    }
    sistema.dht_falhas = l->falhas;
}

void task_jogo(void *pvParameters)
{
    params_jogo_t *params = (params_jogo_t *)pvParameters;

    // espera o "pode começar" do app_main (task notification)
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    recordes_t rec;
    esp_err_t err = recordes_carregar(&rec);
    printf("[task_jogo] Recordes da NVS: %lu partidas, %lu premios, melhor %lu (%s)\n",
           (unsigned long)rec.partidas, (unsigned long)rec.premios,
           (unsigned long)rec.melhor_pontos, err == ESP_OK ? "lido" : "primeira vez");
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.recordes = rec;
    xSemaphoreGive(mutex_sistema);

    int64_t ultimo = agora_ms();
    while (1) {
        evento_t ev;
        // dorme até chegar evento ou passar 20 ms
        bool chegou = xQueueReceive(fila_eventos, &ev, pdMS_TO_TICKS(params->periodo_ms)) == pdTRUE;

        leitura_dht_t leitura;
        bool chegou_dht = xQueueReceive(fila_dht, &leitura, 0) == pdTRUE;   // DHT: só se tiver, sem esperar

        int64_t agora = agora_ms();
        float dt_s = (float)(agora - ultimo) / 1000.0f;
        ultimo = agora;

        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        estado_sistema_t antes = sistema.estado;
        if (chegou_dht) copiar_leitura_dht(&leitura);
        if (chegou)     tratar_evento(&ev);
        passo_de_tempo(agora, dt_s);
        bool mudou = chegou || sistema.estado != antes;
        recordes_t para_salvar = sistema.recordes;
        bool salvar = salvar_recordes_pendente;
        salvar_recordes_pendente = false;
        xSemaphoreGive(mutex_sistema);

        if (salvar) {
            err = recordes_salvar(&para_salvar);     // flash: alguns ms, sem segurar o mutex
            printf("[task_jogo] Recordes gravados na NVS: %s\n", esp_err_to_name(err));
        }
        if (mudou) pedir_redesenho();    // avisa o display pelo semáforo
    }
}
