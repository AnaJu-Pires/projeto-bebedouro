/*
 * task_jogo - DECISÃO: o "cérebro" da máquina (máquina de estados e regras do jogo)
 *
 * Prioridade 3, núcleo 1. Acorda quando chega um evento na fila_eventos ou a cada 20 ms.
 *
 * O que ela faz:
 *   - recebe EVENTOS (botões, DIP, comandos da UART) pela fila_eventos;
 *   - recebe a leitura do DHT11 (com o sopro) pela fila_dht;
 *   - move a garra, conta o tempo, decide se pegou a pelúcia, soma pontos e recordes.
 *
 * O que ela NÃO faz: não lê nem escreve pino. Ela deixa PEDIDOS na struct
 * (motor_pedido_pct, garra_fechada) que a task_atuadores aplica; pede sons pela
 * fila_sons e avisa a tela pelo semaforo_tela. "O jogo decide, os atuadores executam."
 *
 * Estados: DESLIGADO -> STANDBY -> JOGANDO -> GARRA -> RESULTADO -> STANDBY
 *          + DESCANSO (garra usada demais no último minuto)
 *          + TESTE    (BT1 segurado 1,5 s no standby)
 */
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

// Variáveis só desta task (não precisam de mutex):
//   salvar_recordes_pendente: marca que o placar mudou; a gravação na flash é feita
//                             no laço, FORA do mutex, porque a flash demora alguns ms.
//   ultimo_tic_s: último segundo em que tocou o bipe final (para bipar 1 vez por segundo)
static bool salvar_recordes_pendente = false;
static int  ultimo_tic_s = -1;

// ===================== funções de apoio =====================
// Todas são chamadas de dentro do laço principal, com o mutex_sistema JÁ PEGO.

// Mostra uma mensagem rápida na tela (ex.: "SOPRO! GARRA TURBO") por um tempo.
// strncpy com o tamanho do vetor evita estourar a memória; o '\0' garante o fim do texto.
static void definir_aviso(const char *texto, uint32_t duracao_ms)
{
    strncpy(sistema.aviso, texto, sizeof(sistema.aviso) - 1);
    sistema.aviso[sizeof(sistema.aviso) - 1] = '\0';
    sistema.aviso_ate_ms = agora_ms() + duracao_ms;
}

// Troca o estado e anota QUANDO trocou (tempos e animações contam a partir daí)
static void mudar_estado(estado_sistema_t novo)
{
    printf("[task_jogo] %s -> %s\n", estado_nome(sistema.estado), estado_nome(novo));
    sistema.estado          = novo;
    sistema.estado_desde_ms = agora_ms();
}

// Troca a fase da garra e anota quando trocou (cada fase dura um tempo fixo)
static void mudar_fase(fase_garra_t fase)
{
    sistema.fase          = fase;
    sistema.fase_desde_ms = agora_ms();
}

// Volta para "insira a ficha" garantindo motor parado e garra aberta
static void entrar_standby(void)
{
    mudar_estado(ESTADO_STANDBY);
    sistema.teste_passo      = -1;
    sistema.motor_pedido_pct = 0;
    sistema.garra_fechada    = false;
}

// Fácil -> normal -> difícil -> fácil (o % DIF_QTD faz dar a volta)
static void trocar_dificuldade(void)
{
    sistema.dificuldade = (dificuldade_t)((sistema.dificuldade + 1) % DIF_QTD);
    printf("[task_jogo] Dificuldade: %s (margem %.0f, %d pelucias)\n",
           jogo_nome_dificuldade(sistema.dificuldade), jogo_margem(sistema.dificuldade, false),
           jogo_qtd_pelucias(sistema.dificuldade));
    tocar_som(SOM_CLIQUE);
}

// FICHA: começa uma partida.
// Sorteia as pelúcias (esp_random = gerador aleatório de hardware), coloca a garra no
// canto da saída, zera tudo da partida anterior e marca o início do relógio.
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
    // Turbo só aceita um sopro NOVO: se o sensor ainda está "molhado" do sopro anterior,
    // sopro_armado começa falso e só arma quando o sensor secar
    sistema.sopro_armado = !sistema.sopro;
    ultimo_tic_s = -1;

    // Mostra no monitor onde ficaram as pelúcias (útil na demonstração)
    printf("\n=== FICHA INSERIDA! %s, %d pelucias ===\n", jogo_nome_dificuldade(dif),
           sistema.qtd_pelucias);
    for (int i = 0; i < sistema.qtd_pelucias; i++) {
        printf("[task_jogo]   pelucia %d em X=%d Y=%d\n", i, sistema.pelucias[i].x,
               sistema.pelucias[i].y);
    }
    mudar_estado(ESTADO_JOGANDO);
    tocar_som(SOM_FICHA);
}

// GARRA TURBO (sopro no DHT11): só vale jogando e uma vez por partida.
// Aumenta a margem de acerto (x1,5), mostra o aviso e toca o som.
static void ativar_turbo(void)
{
    if (sistema.estado != ESTADO_JOGANDO || sistema.turbo) return;
    sistema.forca_sopro_pct = 100;
    sistema.turbo = true;
    definir_aviso("SOPRO! GARRA TURBO", 2500);
    tocar_som(SOM_TURBO);
    printf("[task_jogo] Sopro detectado: GARRA TURBO (margem x1,5)\n");
}

// BT2 (ou fim do tempo): para o carrinho e começa a sequência da garra pela fase DESCENDO
static void descer_garra(void)
{
    sistema.motor_pedido_pct = 0;
    sistema.garra_vel = 0;
    mudar_estado(ESTADO_GARRA);
    mudar_fase(FASE_DESCENDO);
    tocar_som(SOM_GARRA);
    printf(">>> ABAIXANDO A GARRA em X=%.0f Y=%.0f <<<\n", sistema.garra_x, sistema.garra_y);
}

// Garra chegou ao fundo: decide se pegou.
// Compara a distância até a pelúcia mais próxima com a margem do nível:
// dentro da margem = FIRME, até o dobro = RASPÃO, mais longe = ERROU.
// Se pegou, já sorteia AGORA se vai escorregar (o resultado aparece na subida).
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

// Fim da partida: ganhou se a pelúcia chegou à saída ainda presa na garra.
// Conta partida, prêmio, pontos e recorde, toca o som e marca para gravar na NVS
// (a gravação acontece no laço principal, depois de soltar o mutex).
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

// Depois do resultado: se a garra passou do limite de uso vai para DESCANSO, senão standby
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

// ===================== MODO TESTE =====================
// Como o "service mode" das máquinas de fliperama: 4 telas (saídas, entradas, RTOS e
// placar). BT1 clique troca a tela, BT2 roda o teste das saídas, BT1 longo sai.

// Entra no MODO TESTE pela primeira tela (saídas), com o teste parado
static void entrar_modo_teste(void)
{
    mudar_estado(ESTADO_TESTE);
    sistema.teste_item     = TESTE_SAIDAS;
    sistema.teste_passo    = -1;
    sistema.teste_desde_ms = agora_ms();
    tocar_som(SOM_CLIQUE);
    printf("[task_jogo] MODO TESTE\n");
}

// Para o teste das saídas, desligando o motor e abrindo a garra
static void parar_teste_saidas(void)
{
    sistema.teste_passo      = -1;
    sistema.motor_pedido_pct = 0;
    sistema.garra_fechada    = false;
}

// Teste das saídas: uma por vez, 600 ms cada.
// Passo 0..2 = LEDs (a task_sinalizacao acende pelo teste_passo), 3 = buzzer,
// 4 = relé K1 (pede garra_fechada), 5 = motor no J5 (pede 60 %).
// Sem botão por 30 s, o MODO TESTE volta sozinho para o standby.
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

// ===================== TRATAMENTO DE EVENTOS =====================
// A máquina de estados: o mesmo evento faz coisas diferentes conforme o estado atual.

static void tratar_evento(const evento_t *ev)
{
    // Chave DIP vale em qualquer estado.
    // As rotinas de desligar/ligar (maquina.c) pegam o mutex sozinhas, então ele é
    // SOLTO antes de chamá-las e pego de novo depois (senão a task esperaria por ela mesma).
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

    // Junta botão e comando da UART com o mesmo significado. Repare que o BT1 é "ficha"
    // no standby e "eixo" jogando; o BT2 é "nível" no standby e "garra" jogando.
    bool ficha  = ev->tipo == EVT_BT1_CLIQUE || ev->tipo == EVT_CMD_FICHA;
    bool nivel  = ev->tipo == EVT_BT2_CLIQUE || ev->tipo == EVT_CMD_NIVEL;
    bool eixo   = ev->tipo == EVT_BT1_CLIQUE || ev->tipo == EVT_CMD_EIXO;
    bool garra  = ev->tipo == EVT_BT2_CLIQUE || ev->tipo == EVT_CMD_GARRA;

    switch (sistema.estado) {
    case ESTADO_DESLIGADO:
        break;                                      // tudo ignorado com a DIP em OFF

    // STANDBY: BT1 longo = MODO TESTE, BT2 = nível, BT1 = ficha (negada se a garra descansa)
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

    // JOGANDO: BT1 troca o eixo X/Y, BT2 desce a garra, comando SOPRO simula o turbo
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

    // RESULTADO: qualquer botão pula a tela de resultado
    case ESTADO_RESULTADO:
        if (ficha || nivel) sair_do_resultado();    // qualquer botão pula o resultado
        break;

    // DESCANSO: ficha negada até a garra ser liberada; o nível pode ser trocado
    case ESTADO_DESCANSO:
        if (ficha) {
            tocar_som(SOM_NEGADO);
            definir_aviso("ESPERE A GARRA", 1500);
        } else if (nivel) {
            trocar_dificuldade();
        }
        break;

    // TESTE: qualquer botão renova o tempo de "esquecido" de 30 s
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

// ===================== PASSO DE TEMPO =====================
// O que acontece a cada 20 ms, mesmo sem nenhum evento (a garra anda, o relógio corre).

// JOGANDO, a cada 20 ms: (1) move a garra pelo joystick, (2) mede a distância até a
// pelúcia mais próxima, (3) verifica o sopro/turbo e (4) atualiza o relógio.
// dt_s = segundos desde a última volta (espaço = velocidade x tempo).
static void passo_jogando(int64_t agora, float dt_s)
{
    // 1) POT como joystick: meio = parado, girar = andar (mais giro = mais rápido).
    //    "eixo" é um PONTEIRO para garra_x ou garra_y: o mesmo código move qualquer eixo.
    //    O motor do J5 recebe um pedido proporcional à velocidade (0 quando parado).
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

    // 2) Pelúcia mais perto. Fácil/normal: distância em linha reta. Difícil: o pior eixo
    //    (regra do projeto original), e o radar do LED mede só o eixo que está andando.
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

    // 3) Turbo: sem sopro, "arma"; com sopro e armado, ativa. Exige um sopro NOVO.
    if (!sistema.sopro) sistema.sopro_armado = true;
    else if (sistema.sopro_armado) ativar_turbo();

    // 4) Relógio: calcula o tempo que falta, bipa 1 vez por segundo no final e, quando o
    //    tempo acaba, a garra desce sozinha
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

// SEQUÊNCIA DA GARRA, sem delay: t = há quanto tempo está na fase atual.
// Cada fase pede um valor ao motor, atualiza a altura (animação) e, quando dá o tempo,
// passa para a próxima: DESCENDO -> FECHANDO -> SUBINDO -> LEVANDO -> SOLTANDO.
// O relé FECHA no fundo (garra_fechada = true) e ABRE na saída (false).
// Aqui só se escrevem PEDIDOS; quem liga o motor e o relé é a task_atuadores.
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
        // Se o sorteio do fechamento disse "escorrega", a pelúcia cai no meio da subida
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

// Chama o passo certo para o estado atual. No DESCANSO quem decide a liberação é a
// task_atuadores (ela escreve garra_descanso); o jogo só reage.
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

// Passa para a struct a leitura que chegou pela fila_dht.
// Com o turbo ligado, a barra de força do sopro fica cheia (não é atualizada).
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

// ===================== CORPO DA TASK =====================
void task_jogo(void *pvParameters)
{
    params_jogo_t *params = (params_jogo_t *)pvParameters;

    // Fica BLOQUEADA aqui até o app_main dar xTaskNotifyGive (task notification),
    // ou seja, até todas as tasks terem sido criadas
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    // Lê o placar salvo na NVS e coloca na struct (com o mutex)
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
        // Dorme na fila_eventos até chegar um evento OU passar 20 ms, o que vier primeiro.
        // Por isso um clique é atendido na hora, e sem clique o jogo anda a cada 20 ms.
        bool chegou = xQueueReceive(fila_eventos, &ev, pdMS_TO_TICKS(params->periodo_ms)) == pdTRUE;

        leitura_dht_t leitura;
        // Leitura do DHT11: timeout 0 = só pega se tiver uma nova, sem esperar
        bool chegou_dht = xQueueReceive(fila_dht, &leitura, 0) == pdTRUE;

        int64_t agora = agora_ms();
        float dt_s = (float)(agora - ultimo) / 1000.0f;
        ultimo = agora;

        // Pega o mutex UMA vez e faz tudo: copia o DHT, trata o evento e dá o passo de
        // tempo. Guarda se algo mudou e copia os recordes se for preciso gravar.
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

        // Grava na flash FORA do mutex: a NVS leva alguns ms e as outras tasks não
        // podem ficar esperando por isso
        if (salvar) {
            err = recordes_salvar(&para_salvar);
            printf("[task_jogo] Recordes gravados na NVS: %s\n", esp_err_to_name(err));
        }
        // Algo mudou: dá o semáforo para a task_display redesenhar na hora
        if (mudou) pedir_redesenho();
    }
}
