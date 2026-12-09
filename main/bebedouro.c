/* bebedouro.c - estrutura compartilhada, mutex, filas, semáforo e rotinas de desligamento */
#include <stdio.h>
#include <string.h>
#include "bebedouro.h"
#include "config_bebedouro.h"
#include "tarefas.h"
#include "placa.h"
#include "esp_timer.h"

#define TAMANHO_FILA_EVENTOS  10
#define TAMANHO_FILA_SONS     6
#define TAMANHO_FILA_DHT      1     // só interessa a leitura mais nova (xQueueOverwrite)

// Instância global dos dados compartilhados (protegida por mutex_sistema)
dados_compartilhados_t sistema;

SemaphoreHandle_t mutex_sistema = NULL;
QueueHandle_t     fila_eventos  = NULL;
QueueHandle_t     fila_sons     = NULL;
QueueHandle_t     fila_dht      = NULL;
SemaphoreHandle_t semaforo_tela = NULL;

void criar_recursos_rtos(void)
{
    memset(&sistema, 0, sizeof(sistema));
    sistema.estado          = ESTADO_DESLIGADO;
    sistema.pagina          = PAG_PRINCIPAL;
    sistema.temp_ambiente_c = TEMP_PADRAO_C;
    sistema.temp_gelada_c   = TEMP_PADRAO_C;   // reservatório começa na temperatura ambiente

    mutex_sistema = xSemaphoreCreateMutex();
    fila_eventos  = xQueueCreate(TAMANHO_FILA_EVENTOS, sizeof(evento_t));
    fila_sons     = xQueueCreate(TAMANHO_FILA_SONS, sizeof(som_t));
    fila_dht      = xQueueCreate(TAMANHO_FILA_DHT, sizeof(leitura_dht_t));
    semaforo_tela = xSemaphoreCreateBinary();
    configASSERT(mutex_sistema != NULL);
    configASSERT(fila_eventos != NULL && fila_sons != NULL && fila_dht != NULL);
    configASSERT(semaforo_tela != NULL);
}

void copiar_sistema(dados_compartilhados_t *destino)
{
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    *destino = sistema;
    xSemaphoreGive(mutex_sistema);
}

void enviar_evento(tipo_evento_t tipo, origem_evento_t origem)
{
    evento_t evento = { .tipo = tipo, .origem = origem, .instante_ms = agora_ms() };
    xQueueSend(fila_eventos, &evento, 0);
}

void tocar_som(som_t som)
{
    xQueueSend(fila_sons, &som, 0);   // fila cheia: o som é descartado, ninguém trava
}

void pedir_redesenho(void)
{
    xSemaphoreGive(semaforo_tela);
}

// Tasks que mexem em atuadores: ficam suspensas com o bebedouro desligado.
// Botões (precisa ver a DIP), estado, DHT11, buzzer, OLED, UART e monitor continuam rodando.
static TaskHandle_t *const tasks_operacionais[] = {
    &handle_task_pot, &handle_task_refrigeracao, &handle_task_bomba, &handle_task_leds,
};
#define QTD_OPERACIONAIS (sizeof(tasks_operacionais) / sizeof(tasks_operacionais[0]))

// Chamada pela task_estado quando a chave DIP vai para OFF
void rotina_desligamento_sistema(void)
{
    // Segura o mutex durante a suspensão: assim nenhuma task é suspensa no meio de
    // uma escrita na struct (ela não consegue estar com o mutex, porque está conosco).
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.estado      = ESTADO_DESLIGADO;
    sistema.pagina      = PAG_PRINCIPAL;
    sistema.rele_ligado = false;
    sistema.bomba_duty  = 0;
    sistema.gelada_pronta = false;

    for (size_t i = 0; i < QTD_OPERACIONAIS; i++) {
        if (*tasks_operacionais[i] != NULL) vTaskSuspend(*tasks_operacionais[i]);
    }

    // Desativa imediatamente todas as saídas físicas
    bomba_definir_pct(0);
    rele_definir(false);
    apagar_todos_leds();
    xSemaphoreGive(mutex_sistema);

    printf("[Sistema] Rotina de desligamento executada. Tasks de atuacao SUSPENSAS.\n");
}

// Chamada pela task_estado quando a chave DIP vai para ON
void rotina_ligamento_sistema(void)
{
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.estado          = ESTADO_PARADO;
    sistema.pagina          = PAG_PRINCIPAL;
    sistema.ligado_desde_ms = agora_ms();
    xSemaphoreGive(mutex_sistema);

    for (size_t i = 0; i < QTD_OPERACIONAIS; i++) {
        if (*tasks_operacionais[i] != NULL) vTaskResume(*tasks_operacionais[i]);
    }
    printf("[Sistema] Bebedouro LIGADO. Tasks de atuacao retomadas.\n");
}

const char *estado_nome(estado_sistema_t estado)
{
    static const char *nomes[] = { "DESLIGADO", "PARADO", "NATURAL", "GELADA" };
    return nomes[estado];
}

int64_t agora_ms(void)
{
    return esp_timer_get_time() / 1000;
}
