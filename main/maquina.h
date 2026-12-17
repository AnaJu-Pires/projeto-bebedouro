/*
 * maquina.h - tipos e recursos de comunicação entre as tasks da máquina de pelúcia
 *
 * Mecanismos do FreeRTOS usados (aula U2.4):
 *   - mutex_sistema  (mutex)            protege a struct compartilhada 'sistema'
 *   - fila_eventos   (fila de struct)   botões, chave DIP e UART -> task_jogo
 *   - fila_sons      (fila)             qualquer task -> task_sinalizacao (buzzer)
 *   - fila_dht       (fila de struct)   task_ambiente -> task_jogo (leitura + sopro juntos)
 *   - semaforo_tela  (semáforo binário) task_jogo avisa a task_display para redesenhar já
 *   - task notification                 app_main libera a task_jogo depois de criar tudo
 *
 * Regra: cada campo de 'sistema' tem UMA task dona, que escreve nele. As outras só leem.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "jogo.h"

// ---------------- estados da máquina (FSM da task_jogo) ----------------
// A task_jogo é uma máquina de estados: o mesmo botão faz coisas diferentes em cada estado.
typedef enum {
    ESTADO_DESLIGADO = 0,   // chave DIP em OFF: saídas desligadas, task_atuadores suspensa
    ESTADO_STANDBY,         // "insira a ficha": escolhe dificuldade (igual ao original)
    ESTADO_JOGANDO,         // partida: POT move a garra, BT1 troca eixo, BT2 desce
    ESTADO_GARRA,           // sequência automática: desce, fecha, sobe, leva, solta
    ESTADO_RESULTADO,       // prêmio ou derrota, pontos e recorde
    ESTADO_DESCANSO,        // garra usada demais no último minuto: pausa obrigatória
    ESTADO_TESTE,           // MODO TESTE do fliperama (BT1 segurado no standby)
} estado_sistema_t;

// Sub-estados do ESTADO_GARRA. Cada fase dura um tempo fixo e a troca é feita pelo
// relógio (agora - fase_desde_ms), sem delay bloqueante: as outras tasks continuam rodando.
typedef enum {
    FASE_DESCENDO = 0,
    FASE_FECHANDO,
    FASE_SUBINDO,
    FASE_LEVANDO,
    FASE_SOLTANDO,
} fase_garra_t;

// Itens do MODO TESTE (como o "service mode" das máquinas de fliperama)
typedef enum {
    TESTE_SAIDAS = 0,       // BT2 testa LED a LED, buzzer, relé e motor
    TESTE_ENTRADAS,         // botões, DIP, POT e DHT11 ao vivo
    TESTE_RTOS,             // tasks, memória, tempo ligado, UART
    TESTE_PLACAR,           // recordes gravados na NVS
    TESTE_QTD
} teste_item_t;

#define TESTE_PASSOS 6      // vermelho, verde, azul, buzzer, relé, motor

// ---------------- eventos para a task_jogo (fila com struct, Exemplo 8) ----------------
// Tudo que "acontece uma vez" e não pode se perder vira um evento na fila_eventos.
typedef enum {
    EVT_BT1_CLIQUE,         // standby: ficha | jogando: troca eixo
    EVT_BT1_LONGO,          // standby: entra no MODO TESTE (no teste: sai)
    EVT_BT2_CLIQUE,         // standby: dificuldade | jogando: desce a garra
    EVT_DIP_LIGOU,
    EVT_DIP_DESLIGOU,
    EVT_CMD_FICHA,          // comandos de texto pela UART do J4
    EVT_CMD_NIVEL,
    EVT_CMD_EIXO,
    EVT_CMD_GARRA,
    EVT_CMD_SOPRO,          // simula um sopro (para testar sem o DHT11)
    EVT_CMD_ZERAR,          // apaga os recordes da NVS
} tipo_evento_t;

// De onde veio o evento: botões da placa ou comando de texto pelo J4
typedef enum { ORIGEM_BOTOES = 0, ORIGEM_UART } origem_evento_t;

// O item da fila_eventos: o que aconteceu, de onde veio e quando
typedef struct {
    tipo_evento_t   tipo;
    origem_evento_t origem;
    int64_t         instante_ms;
} evento_t;

// ---------------- leitura do DHT11 (fila com struct) ----------------
// O item da fila_dht. Vai tudo junto numa struct para o jogo nunca misturar valores
// de leituras diferentes (temperatura de uma, umidade de outra).
typedef struct {
    bool     valida;
    int      temperatura_c;
    int      umidade_pct;
    float    umidade_base;          // média lenta da umidade (sem sopro)
    float    temperatura_base;      // média lenta da temperatura (sem sopro)
    float    limiar_ur;             // limiar de nível em uso (diminui em sala úmida)
    bool     sopro;                 // algum dos 3 sinais de sopro
    int      forca_sopro_pct;       // 0..100: quão perto de ativar (medidor no OLED)
    uint32_t falhas;
} leitura_dht_t;

// ---------------- sons do buzzer ATIVO (partituras de bipes) ----------------
// O item da fila_sons: só o número do som. A partitura de cada um fica na task_sinalizacao.
typedef enum {
    SOM_CLIQUE,
    SOM_LIGAR,
    SOM_DESLIGAR,
    SOM_FICHA,
    SOM_TIC,                // cronômetro nos últimos segundos
    SOM_TEMPO_ESGOTADO,
    SOM_GARRA,              // garra descendo
    SOM_PEGOU,
    SOM_ESCORREGOU,
    SOM_VITORIA,
    SOM_DERROTA,
    SOM_RECORDE,
    SOM_TURBO,
    SOM_NEGADO,             // botão sem efeito (ex.: ficha com a garra em descanso)
    SOM_QTD
} som_t;

// ---------------- recordes (gravados na NVS) ----------------
// Placar que continua salvo depois de desligar a placa (memória flash).
typedef struct {
    uint32_t partidas;
    uint32_t premios;
    uint32_t melhor_pontos;
    uint8_t  melhor_dificuldade;
} recordes_t;

// ---------------- estrutura compartilhada (protegida por mutex_sistema) ----------------
// Tudo que as tasks precisam saber umas das outras. Está dividida em blocos pela task
// DONA: só a dona escreve naqueles campos, as outras apenas leem (sempre com o mutex).
// Os pedidos motor_pedido_pct e garra_fechada são escritos pelo jogo e EXECUTADOS pela
// task_atuadores: o jogo decide, os atuadores aplicam no hardware.
typedef struct {
    // ===== task_jogo =====
    estado_sistema_t estado;
    fase_garra_t     fase;
    int64_t          fase_desde_ms;
    int64_t          estado_desde_ms;
    teste_item_t     teste_item;          // MODO TESTE: tela atual
    int64_t          teste_desde_ms;      // último botão no MODO TESTE (sai sozinho)
    int              teste_passo;         // teste das saídas: -1 parado, 0..TESTE_PASSOS-1
    int64_t          teste_passo_desde_ms;
    dificuldade_t    dificuldade;
    bool             eixo_y;              // false = movendo X, true = movendo Y
    int              garra_dir;           // joystick: -1 = para trás, 0 = parada, +1 = para frente
    bool             sopro_armado;        // turbo só aceita sopro NOVO (sensor "secou" antes)
    int64_t          menu_ate_ms;         // standby: mostra o menu de nível até este instante
    float            garra_x, garra_y;    // posição da garra (0..100)
    float            garra_vel;           // velocidade atual do carrinho (unidades/s, >= 0)
    int              altura_pct;          // 0 = lá em cima, 100 = no fundo (animação)
    pelucia_t        pelucias[PELUCIAS_MAX];
    int              qtd_pelucias;
    int              mais_perto;          // índice da pelúcia mais próxima
    float            distancia;           // até a pelúcia mais próxima (regra da pegada)
    float            distancia_radar;     // o que o LED radar mostra (difícil: só o eixo ativo)
    int              tempo_restante_s;
    int64_t          inicio_partida_ms;
    bool             turbo;               // soprou no DHT11 nesta partida
    pegada_t         pegada;              // resultado do fechamento da garra
    bool             carregando;          // pelúcia presa na garra (animação)
    bool             escorregou;
    bool             ganhou;
    bool             tempo_esgotou;
    uint32_t         pontos;              // desta partida
    bool             novo_recorde;
    recordes_t       recordes;
    char             aviso[22];           // mensagem rápida no rodapé do OLED
    int64_t          aviso_ate_ms;
    int              motor_pedido_pct;    // o que o jogo quer no motor (J5)
    bool             garra_fechada;       // o que o jogo quer no relé (K1)
    bool             dht_valido;          // cópia da fila_dht
    int              temp_ambiente_c;
    int              umidade_pct;
    float            umidade_base;
    float            limiar_ur;
    bool             sopro;
    int              forca_sopro_pct;
    uint32_t         dht_falhas;

    // ===== task_entradas =====
    bool chave_dip;
    bool bt1_apertado, bt2_apertado;      // estado filtrado (MODO TESTE mostra ao vivo)
    int  pot_bruto;                       // média 0..4095
    int  pot_pct;                         // 0..100 = joystick (50 = parada)

    // ===== task_atuadores =====
    int   motor_pct;                      // PWM aplicado agora (com rampa)
    bool  rele_ligado;
    uint32_t garra_uso_ms;                // tempo de garra FECHADA nos últimos 60 s
    bool     garra_descanso;              // passou do limite: pausa até sobrar espaço
    int      libera_em_s;                 // quanto falta para sair do descanso

    // ===== task_comunicacao =====
    uint32_t uart_linhas_enviadas;
    uint32_t uart_comandos;
} dados_compartilhados_t;

// Recursos do RTOS (criados em criar_recursos_rtos(), antes das tasks).
// "extern" avisa que as variáveis existem em maquina.c; assim todo arquivo que inclui
// este .h consegue usar a mesma struct, o mesmo mutex e as mesmas filas.
extern dados_compartilhados_t sistema;
extern SemaphoreHandle_t      mutex_sistema;
extern QueueHandle_t          fila_eventos;
extern QueueHandle_t          fila_sons;
extern QueueHandle_t          fila_dht;
extern SemaphoreHandle_t      semaforo_tela;

void criar_recursos_rtos(void);

// Copia a struct inteira com o mutex (para desenhar/imprimir sem segurar o mutex)
void copiar_sistema(dados_compartilhados_t *destino);

// Atalhos que não bloqueiam quem chama
void enviar_evento(tipo_evento_t tipo, origem_evento_t origem);
void tocar_som(som_t som);
void pedir_redesenho(void);

// Rotinas de desligamento/religamento (suspendem/retomam tasks pelos handles, Exemplo 5)
void rotina_desligamento_sistema(void);
void rotina_ligamento_sistema(void);

const char *estado_nome(estado_sistema_t estado);
const char *fase_nome(fase_garra_t fase);
int64_t     agora_ms(void);
