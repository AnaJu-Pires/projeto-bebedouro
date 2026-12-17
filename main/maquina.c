/*
 * maquina.c - comunicação entre as tasks e rotinas de liga/desliga
 *
 * Aqui são criados e usados os recursos do FreeRTOS que as tasks compartilham:
 *   - sistema        : struct com o estado de toda a máquina (memória compartilhada)
 *   - mutex_sistema  : protege a struct (só uma task mexe nela por vez)
 *   - fila_eventos   : botões, DIP e comandos da UART -> task_jogo
 *   - fila_sons      : pedidos de som -> task_sinalizacao
 *   - fila_dht       : leitura do DHT11 -> task_jogo
 *   - semaforo_tela  : aviso para a task_display redesenhar na hora
 * Também ficam aqui as funções "atalho" (enviar_evento, tocar_som, pedir_redesenho)
 * e as rotinas chamadas pela chave DIP (desligamento e ligamento do sistema).
 */
#include <stdio.h>
#include <string.h>
#include "maquina.h"
#include "config_pelucia.h"
#include "tarefas.h"
#include "placa.h"
#include "esp_timer.h"

// Capacidade de cada fila (quantos itens cabem esperando para serem lidos)
#define TAMANHO_FILA_EVENTOS  10    // sobra espaço para vários cliques seguidos
#define TAMANHO_FILA_SONS     6     // sons pedidos enquanto outro ainda toca
#define TAMANHO_FILA_DHT      1     // só interessa a leitura mais nova (xQueueOverwrite)

// A struct compartilhada: aqui ela é criada de verdade (o maquina.h só a anuncia com extern).
// Qualquer leitura ou escrita nela é feita com o mutex_sistema pego.
dados_compartilhados_t sistema;

// Handles dos recursos do RTOS. Começam NULL e são criados em criar_recursos_rtos().
SemaphoreHandle_t mutex_sistema = NULL;
QueueHandle_t     fila_eventos  = NULL;
QueueHandle_t     fila_sons     = NULL;
QueueHandle_t     fila_dht      = NULL;
SemaphoreHandle_t semaforo_tela = NULL;

// Chamada pelo app_main ANTES de criar as tasks.
// Coloca os valores iniciais na struct e cria o mutex, as 3 filas e o semáforo.
void criar_recursos_rtos(void)
{
    // Zera a struct inteira e define o estado inicial: máquina desligada, teste parado,
    // nível fácil, garra no meio e temperatura padrão até o DHT11 responder.
    memset(&sistema, 0, sizeof(sistema));
    sistema.estado          = ESTADO_DESLIGADO;
    sistema.teste_passo     = -1;
    sistema.dificuldade     = DIF_FACIL;
    sistema.garra_x         = 50;
    sistema.garra_y         = 50;
    sistema.temp_ambiente_c = TEMP_PADRAO_C;
    sistema.mais_perto      = -1;

    // Mutex: protege a struct; tem herança de prioridade (evita inversão de prioridade)
    mutex_sistema = xSemaphoreCreateMutex();
    // Filas: xQueueCreate(quantidade de itens, tamanho de cada item em bytes)
    fila_eventos  = xQueueCreate(TAMANHO_FILA_EVENTOS, sizeof(evento_t));
    fila_sons     = xQueueCreate(TAMANHO_FILA_SONS, sizeof(som_t));
    fila_dht      = xQueueCreate(TAMANHO_FILA_DHT, sizeof(leitura_dht_t));
    // Semáforo binário: funciona como um aviso "acorda" (começa vazio)
    semaforo_tela = xSemaphoreCreateBinary();
    // Se faltar memória para criar algum recurso, o programa para aqui
    configASSERT(mutex_sistema != NULL);
    configASSERT(fila_eventos != NULL && fila_sons != NULL && fila_dht != NULL);
    configASSERT(semaforo_tela != NULL);
}

// Tira uma "foto" da struct: pega o mutex, copia a struct inteira e solta.
// Usada pelo display, pelos LEDs e pela serial: elas trabalham em cima da cópia e
// seguram o mutex só alguns microssegundos (e não os ~25 ms de um quadro no I2C).
void copiar_sistema(dados_compartilhados_t *destino)
{
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    *destino = sistema;
    xSemaphoreGive(mutex_sistema);
}

// Monta um evento (o que aconteceu, de onde veio e quando) e coloca na fila_eventos.
// Chamada pela task_entradas (botões e DIP) e pela task_comunicacao (comandos do J4).
// Quem recebe é a task_jogo. O timeout 0 faz quem chama nunca travar.
void enviar_evento(tipo_evento_t tipo, origem_evento_t origem)
{
    evento_t evento = { .tipo = tipo, .origem = origem, .instante_ms = agora_ms() };
    xQueueSend(fila_eventos, &evento, 0);
}

// Pede um som: só coloca o número do som na fila_sons e volta na hora.
// Quem toca de fato é a task_sinalizacao, sem bloquear quem pediu.
void tocar_som(som_t som)
{
    xQueueSend(fila_sons, &som, 0);   // fila cheia: o som é descartado, ninguém trava
}

// "Dá" o semáforo binário. A task_display, que está esperando nele, acorda e
// redesenha a tela na hora. Chamada pela task_jogo quando algo muda.
void pedir_redesenho(void)
{
    xSemaphoreGive(semaforo_tela);
}

// Lista das tasks suspensas com a máquina desligada: só a de potência (motor e relé).
// As outras continuam rodando: a task_entradas precisa ler a DIP para religar, e a
// tela e a serial continuam mostrando o estado "desligada".
static TaskHandle_t *const tasks_operacionais[] = {
    &handle_task_atuadores,
};
#define QTD_OPERACIONAIS (sizeof(tasks_operacionais) / sizeof(tasks_operacionais[0]))

// ROTINA DE DESLIGAMENTO (chave DIP em OFF). Chamada pela task_jogo ao receber
// EVT_DIP_DESLIGOU. Zera os pedidos, SUSPENDE a task_atuadores pelo handle
// (vTaskSuspend) e desliga motor, relé e LEDs imediatamente.
void rotina_desligamento_sistema(void)
{
    // O mutex é pego ANTES de suspender a task. Assim a task_atuadores não pode estar no
    // meio de uma escrita na struct (o mutex está aqui), e não fica suspensa segurando-o.
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.estado           = ESTADO_DESLIGADO;
    sistema.estado_desde_ms  = agora_ms();
    sistema.teste_passo      = -1;
    sistema.motor_pedido_pct = 0;
    sistema.garra_fechada    = false;
    sistema.motor_pct        = 0;
    sistema.rele_ligado      = false;
    sistema.carregando       = false;

    // Suspende a task de potência: ela para de rodar até o vTaskResume
    for (size_t i = 0; i < QTD_OPERACIONAIS; i++) {
        if (*tasks_operacionais[i] != NULL) vTaskSuspend(*tasks_operacionais[i]);
    }

    // Corta as saídas direto no hardware, sem esperar nenhuma task
    motor_definir_pct(0);
    rele_definir(false);
    apagar_todos_leds();
    xSemaphoreGive(mutex_sistema);

    printf("[Sistema] Rotina de desligamento executada. task_atuadores SUSPENSA.\n");
}

// ROTINA DE LIGAMENTO (chave DIP em ON). Volta para o standby ("insira a ficha") e
// RETOMA a task_atuadores com vTaskResume.
void rotina_ligamento_sistema(void)
{
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.estado          = ESTADO_STANDBY;
    sistema.estado_desde_ms = agora_ms();
    xSemaphoreGive(mutex_sistema);

    // Retoma a task de potência pelo handle
    for (size_t i = 0; i < QTD_OPERACIONAIS; i++) {
        if (*tasks_operacionais[i] != NULL) vTaskResume(*tasks_operacionais[i]);
    }
    printf("[Sistema] Maquina LIGADA. task_atuadores retomada.\n");
}

// Converte o número do estado em texto (para o monitor serial e a telemetria)
const char *estado_nome(estado_sistema_t estado)
{
    static const char *nomes[] = { "DESLIGADO", "STANDBY", "JOGANDO", "GARRA", "RESULTADO",
                                   "DESCANSO", "TESTE" };
    return nomes[estado];
}

// Converte o número da fase da garra em texto
const char *fase_nome(fase_garra_t fase)
{
    static const char *nomes[] = { "DESCENDO", "FECHANDO", "SUBINDO", "LEVANDO", "SOLTANDO" };
    return nomes[fase];
}

// Relógio do sistema: milissegundos desde o boot (o esp_timer conta em microssegundos)
int64_t agora_ms(void)
{
    return esp_timer_get_time() / 1000;
}
