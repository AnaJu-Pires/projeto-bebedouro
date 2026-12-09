/*
 * tarefas.h - tasks do bebedouro: structs de parâmetros, handles e protótipos
 *
 * Igual ao Exemplo 5 da aula U2.4:
 *   - cada task periódica recebe um struct de parâmetros pelo pvParameters
 *     (params_xxx_t), em vez de números fixos dentro da task;
 *   - os identificadores (TaskHandle_t) ficam guardados para a rotina de
 *     desligamento suspender e retomar as tasks;
 *   - a criação é feita a partir de uma tabela de config_tarefa_t (main.c).
 */
#pragma once

#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_adc/adc_oneshot.h"

// ---------------- configuração de criação de uma task ----------------
typedef struct {
    TaskFunction_t funcao;        // função da task
    const char    *nome;          // nome (aparece no monitor serial)
    uint32_t       pilha_bytes;   // ESP-IDF: pilha em BYTES (não em words)
    void          *parametros;    // ponteiro para o struct params_xxx_t (ou NULL)
    UBaseType_t    prioridade;    // maior número = mais prioridade
    TaskHandle_t  *handle;        // onde guardar o identificador
} config_tarefa_t;

// ---------------- parâmetros passados no pvParameters ----------------
typedef struct {
    uint32_t periodo_ms;          // varredura dos botões
    uint32_t debounce_ms;
    uint32_t longo_ms;            // BT1 segurado: próxima página
} params_botoes_t;

typedef struct {
    adc_channel_t canal;          // ADC1_CH6 = GPIO34 (só documenta; a placa.c lê o canal)
    uint32_t      periodo_ms;
    uint8_t       amostras;       // leituras por média
} params_adc_t;

typedef struct {
    uint32_t periodo_ms;          // DHT11 não aceita leitura mais rápida que 1 s
    uint8_t  tentativas;
} params_dht_t;

typedef struct {
    uint32_t periodo_ms;          // espera máxima na fila de eventos
    uint32_t tempo_max_servindo_s;
} params_estado_t;

typedef struct {
    uint32_t periodo_ms;          // passo do modelo térmico
    float    alvo_c;
    float    histerese_c;
    uint32_t min_desligado_ms;    // proteção do compressor
} params_refrigeracao_t;

typedef struct {
    uint32_t periodo_ms;
    int      passo_rampa_pct;     // quanto o PWM sobe/desce por período (partida suave)
} params_bomba_t;

typedef struct {
    uint32_t periodo_ms;
    uint32_t meio_periodo_max_ms; // vazão baixa: pisca devagar
    uint32_t meio_periodo_min_ms; // vazão alta: pisca rápido
} params_leds_t;

typedef struct {
    uint32_t pausa_entre_sons_ms;
} params_buzzer_t;

typedef struct {
    uint32_t quadro_ms;           // ~10 quadros por segundo
    uint8_t  endereco_i2c;        // 0x3C (tenta 0x3D se não responder)
} params_oled_t;

typedef struct {
    uint32_t periodo_telemetria_ms;
    uint32_t espera_leitura_ms;
} params_uart_t;

typedef struct {
    uint32_t periodo_ms;          // linha de estado no monitor serial
    uint32_t vezes_por_tabela;    // a cada N linhas imprime a tabela de tasks
} params_monitor_t;

// ---------------- handles (definidos em main.c) ----------------
extern TaskHandle_t handle_task_botoes;
extern TaskHandle_t handle_task_pot;
extern TaskHandle_t handle_task_dht11;
extern TaskHandle_t handle_task_estado;
extern TaskHandle_t handle_task_refrigeracao;
extern TaskHandle_t handle_task_bomba;
extern TaskHandle_t handle_task_leds;
extern TaskHandle_t handle_task_buzzer;
extern TaskHandle_t handle_task_oled;
extern TaskHandle_t handle_task_uart;
extern TaskHandle_t handle_task_monitor;

// ---------------- espera periódica ----------------
// vTaskDelayUntil mantém o período exato. Se a task ficou suspensa (bebedouro desligado),
// o "último acordar" ficou velho e ela rodaria várias vezes seguidas para "alcançar" o
// tempo perdido; por isso, depois de uma suspensão, o marco de tempo é reiniciado.
static inline void esperar_proximo_periodo(TickType_t *ultimo_acordar, uint32_t periodo_ms)
{
    TickType_t periodo = pdMS_TO_TICKS(periodo_ms);
    if (xTaskGetTickCount() - *ultimo_acordar > 2 * periodo) {
        *ultimo_acordar = xTaskGetTickCount();
    }
    vTaskDelayUntil(ultimo_acordar, periodo);
}

// ---------------- tasks ----------------
void task_botoes(void *pvParameters);         // BT1, BT2 e chave DIP -> fila_eventos
void task_potenciometro(void *pvParameters);  // ADC do RV1 -> vazão %
void task_dht11(void *pvParameters);          // temperatura/umidade -> fila_dht
void task_estado(void *pvParameters);         // máquina de estados do bebedouro
void task_refrigeracao(void *pvParameters);   // modelo térmico + termostato no relé K1
void task_bomba(void *pvParameters);          // PWM da válvula/bomba no J5
void task_leds(void *pvParameters);           // LEDs natural / gelada / refrigeração
void task_buzzer(void *pvParameters);         // toca os sons da fila_sons
void task_oled(void *pvParameters);           // telas e carinhas
void task_uart_ext(void *pvParameters);       // telemetria e comandos pelo J4
void task_monitor(void *pvParameters);        // monitor serial (USB)
