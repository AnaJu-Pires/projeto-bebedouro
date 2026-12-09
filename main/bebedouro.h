/*
 * bebedouro.h - tipos e recursos de comunicação entre as tasks
 *
 * Mecanismos do FreeRTOS usados (aula U2.4):
 *   - mutex_sistema  (mutex)            protege a struct compartilhada 'sistema'
 *   - fila_eventos   (fila de struct)   botões, chave DIP e UART -> task_estado
 *   - fila_sons      (fila)             qualquer task -> task_buzzer
 *   - fila_dht       (fila de struct)   task_dht11 -> task_estado (temperatura + umidade juntas)
 *   - semaforo_tela  (semáforo binário) task_estado avisa a task_oled para redesenhar já
 *
 * Regra: cada campo de 'sistema' tem UMA task dona, que escreve nele. As outras só leem.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

// ---------------- estados (os 3 do purificador da Nathalie + desligado pela DIP) ----------------
typedef enum {
    ESTADO_DESLIGADO = 0,   // chave DIP em OFF: tudo desligado, tasks de atuação suspensas
    ESTADO_PARADO,          // ligado, esperando o usuário escolher a água
    ESTADO_AGUA_NATURAL,    // servindo água natural (temperatura ambiente, DHT11)
    ESTADO_AGUA_GELADA,     // servindo água gelada (reservatório refrigerado pelo relé)
} estado_sistema_t;

// Páginas de informação (BT1 segurado 1,5 s passa para a próxima, só com o bebedouro parado)
typedef enum {
    PAG_PRINCIPAL = 0,
    PAG_AJUDA,
    PAG_SENSORES,
    PAG_NUMEROS,
    PAG_RTOS,
    PAG_QTD
} pagina_t;

// ---------------- eventos para a task_estado (fila com struct, Exemplo 8) ----------------
typedef enum {
    EVT_BT1_CLIQUE,         // água natural
    EVT_BT1_LONGO,          // próxima página de informação
    EVT_BT2_CLIQUE,         // água gelada
    EVT_DIP_LIGOU,
    EVT_DIP_DESLIGOU,
    EVT_CMD_NATURAL,        // comandos de texto que chegam pela UART do J4
    EVT_CMD_GELADA,
    EVT_CMD_PARAR,
} tipo_evento_t;

typedef enum { ORIGEM_BOTOES = 0, ORIGEM_UART } origem_evento_t;

typedef struct {
    tipo_evento_t   tipo;
    origem_evento_t origem;
    int64_t         instante_ms;    // quando aconteceu (para o log)
} evento_t;

// ---------------- leitura do DHT11 (fila com struct) ----------------
typedef struct {
    bool     valida;
    int      temperatura_c;
    int      umidade_pct;
    uint32_t falhas;                // leituras que falharam desde o boot
} leitura_dht_t;

// ---------------- sons do buzzer ativo ----------------
typedef enum {
    SOM_CLIQUE,             // bipe de 100 ms (igual ao projeto da Nathalie)
    SOM_LIGAR,
    SOM_DESLIGAR,
    SOM_PARAR,
    SOM_TEMPO_MAXIMO,
    SOM_GELADA_PRONTA,
    SOM_COPO_CHEIO,
} som_t;

// ---------------- estrutura compartilhada (protegida por mutex_sistema) ----------------
typedef struct {
    // task_estado
    estado_sistema_t estado;
    pagina_t         pagina;
    int64_t          pagina_desde_ms;
    int64_t          servindo_desde_ms;
    int              servindo_s;          // há quantos segundos está servindo (este copo)
    float            copo_ml;             // água que já caiu no copo atual
    uint32_t         servidos_natural;    // quantas vezes serviu cada tipo
    uint32_t         servidos_gelada;
    uint32_t         segundos_servindo;   // tempo total com a válvula aberta
    int64_t          ligado_desde_ms;
    char             aviso[22];           // mensagem rápida no rodapé do OLED
    int64_t          aviso_ate_ms;
    // (task_estado também copia a fila_dht para cá)
    bool             dht_valido;
    int              temp_ambiente_c;     // = temperatura da água NATURAL
    int              umidade_pct;
    uint32_t         dht_falhas;

    // task_potenciometro
    int pot_bruto;                        // média 0..4095
    int vazao_pct;                        // 0..100 % (igual ao placa_ler_vazao da Nathalie)

    // task_refrigeracao
    float temp_gelada_c;                  // estimada pelo modelo térmico
    bool  rele_ligado;
    bool  gelada_pronta;                  // já chegou no alvo desde que ligou

    // task_bomba
    int bomba_duty;                       // PWM aplicado agora no J5 (com rampa)

    // task_botoes
    bool chave_dip;

    // task_uart_ext
    uint32_t uart_linhas_enviadas;
    uint32_t uart_comandos;
} dados_compartilhados_t;

// Recursos do RTOS (criados em criar_recursos_rtos(), antes das tasks)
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

// Rotinas de desligamento/religamento (suspendem/retomam tasks pelos handles, como no Exemplo 5)
void rotina_desligamento_sistema(void);
void rotina_ligamento_sistema(void);

const char *estado_nome(estado_sistema_t estado);
int64_t     agora_ms(void);
