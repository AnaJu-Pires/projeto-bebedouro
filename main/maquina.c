// maquina.c - a struct que todas as tasks compartilham, o mutex, as filas e o liga/desliga
#include <stdio.h>
#include <string.h>
#include "maquina.h"
#include "config_pelucia.h"
#include "tarefas.h"
#include "placa.h"
#include "esp_timer.h"

#define TAMANHO_FILA_EVENTOS  10
#define TAMANHO_FILA_SONS     6
#define TAMANHO_FILA_DHT      1     // só interessa a leitura mais nova (xQueueOverwrite)

// estado da máquina inteira; só mexe com o mutex na mão
dados_compartilhados_t sistema;

SemaphoreHandle_t mutex_sistema = NULL;
QueueHandle_t     fila_eventos  = NULL;
QueueHandle_t     fila_sons     = NULL;
QueueHandle_t     fila_dht      = NULL;
SemaphoreHandle_t semaforo_tela = NULL;

// valores iniciais da struct + criação do mutex, das 3 filas e do semáforo
void criar_recursos_rtos(void)
{
    memset(&sistema, 0, sizeof(sistema));
    sistema.estado          = ESTADO_DESLIGADO;
    sistema.teste_passo     = -1;
    sistema.dificuldade     = DIF_FACIL;
    sistema.garra_x         = 50;
    sistema.garra_y         = 50;
    sistema.temp_ambiente_c = TEMP_PADRAO_C;
    sistema.mais_perto      = -1;

    mutex_sistema = xSemaphoreCreateMutex();
    fila_eventos  = xQueueCreate(TAMANHO_FILA_EVENTOS, sizeof(evento_t));
    fila_sons     = xQueueCreate(TAMANHO_FILA_SONS, sizeof(som_t));
    fila_dht      = xQueueCreate(TAMANHO_FILA_DHT, sizeof(leitura_dht_t));
    semaforo_tela = xSemaphoreCreateBinary();
    configASSERT(mutex_sistema != NULL);
    configASSERT(fila_eventos != NULL && fila_sons != NULL && fila_dht != NULL);
    configASSERT(semaforo_tela != NULL);
}

// tira uma "foto" da struct: segura o mutex só o tempo de copiar
void copiar_sistema(dados_compartilhados_t *destino)
{
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    *destino = sistema;
    xSemaphoreGive(mutex_sistema);
}

// botões e UART mandam eventos por aqui; quem recebe é a task_jogo
void enviar_evento(tipo_evento_t tipo, origem_evento_t origem)
{
    evento_t evento = { .tipo = tipo, .origem = origem, .instante_ms = agora_ms() };
    xQueueSend(fila_eventos, &evento, 0);
}

void tocar_som(som_t som)
{
    xQueueSend(fila_sons, &som, 0);   // fila cheia: o som é descartado, ninguém trava
}

// acorda a task_display na hora (semáforo binário)
void pedir_redesenho(void)
{
    xSemaphoreGive(semaforo_tela);
}

// só a task de potência é suspensa no DIP OFF; as outras continuam (a de entradas
// precisa continuar lendo a DIP para ligar de novo)
static TaskHandle_t *const tasks_operacionais[] = {
    &handle_task_atuadores,
};
#define QTD_OPERACIONAIS (sizeof(tasks_operacionais) / sizeof(tasks_operacionais[0]))

// DIP OFF (chamada pela task_jogo): zera os pedidos, suspende a task_atuadores e desliga tudo
void rotina_desligamento_sistema(void)
{
    // pego o mutex antes de suspender: assim a task não fica parada no meio de uma escrita
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.estado           = ESTADO_DESLIGADO;
    sistema.estado_desde_ms  = agora_ms();
    sistema.teste_passo      = -1;
    sistema.motor_pedido_pct = 0;
    sistema.garra_fechada    = false;
    sistema.motor_pct        = 0;
    sistema.rele_ligado      = false;
    sistema.carregando       = false;

    for (size_t i = 0; i < QTD_OPERACIONAIS; i++) {
        if (*tasks_operacionais[i] != NULL) vTaskSuspend(*tasks_operacionais[i]);
    }

    // corta motor, relé e LEDs na hora
    motor_definir_pct(0);
    rele_definir(false);
    apagar_todos_leds();
    xSemaphoreGive(mutex_sistema);

    printf("[Sistema] Rotina de desligamento executada. task_atuadores SUSPENSA.\n");
}

// DIP ON: volta para o standby e retoma a task_atuadores
void rotina_ligamento_sistema(void)
{
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.estado          = ESTADO_STANDBY;
    sistema.estado_desde_ms = agora_ms();
    xSemaphoreGive(mutex_sistema);

    for (size_t i = 0; i < QTD_OPERACIONAIS; i++) {
        if (*tasks_operacionais[i] != NULL) vTaskResume(*tasks_operacionais[i]);
    }
    printf("[Sistema] Maquina LIGADA. task_atuadores retomada.\n");
}

const char *estado_nome(estado_sistema_t estado)
{
    static const char *nomes[] = { "DESLIGADO", "STANDBY", "JOGANDO", "GARRA", "RESULTADO",
                                   "DESCANSO", "TESTE" };
    return nomes[estado];
}

const char *fase_nome(fase_garra_t fase)
{
    static const char *nomes[] = { "DESCENDO", "FECHANDO", "SUBINDO", "LEVANDO", "SOLTANDO" };
    return nomes[fase];
}

int64_t agora_ms(void)
{
    return esp_timer_get_time() / 1000;
}
