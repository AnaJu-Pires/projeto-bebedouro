/*
 * tarefas.h - tasks da máquina de pelúcia: structs de parâmetros, handles e protótipos
 *
 * As tasks são AGRUPADAS POR FUNCIONALIDADE (e não uma por periférico):
 *
 *   task_entradas     ENTRADAS      BT1, BT2, chave DIP e potenciômetro
 *   task_jogo         DECISÃO       máquina de estados e regras do jogo
 *   task_ambiente     SENSOR        DHT11: temperatura, umidade e detector de sopro
 *   task_atuadores    POTÊNCIA      motor (PWM J5), garra (relé K1) e limite de uso da garra
 *   task_sinalizacao  FEEDBACK      3 LEDs + buzzer
 *   task_display      INTERFACE     OLED
 *   task_comunicacao  COMUNICAÇÃO   UART do J4 (comandos + telemetria) e monitor serial USB
 *
 * Igual ao Exemplo 5 da aula U2.4:
 *   - cada task recebe um struct de parâmetros pelo pvParameters (params_xxx_t);
 *   - os identificadores (TaskHandle_t) ficam guardados para a rotina de
 *     desligamento suspender e retomar as tasks;
 *   - a criação é feita a partir de uma tabela de config_tarefa_t (main.c).
 */
#pragma once

#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// ---------------- configuração de criação de uma task ----------------
// Uma linha da tabela tarefas[] do main.c: tudo que o xTaskCreatePinnedToCore precisa.
typedef struct {
    TaskFunction_t funcao;        // função da task
    const char    *nome;          // nome (aparece no monitor serial)
    uint32_t       pilha_bytes;   // ESP-IDF: pilha em BYTES (não em words)
    void          *parametros;    // ponteiro para o struct params_xxx_t (ou NULL)
    UBaseType_t    prioridade;    // maior número = mais prioridade
    BaseType_t     nucleo;        // 0 = PRO_CPU (interface + sistema), 1 = APP_CPU (jogo)
    TaskHandle_t  *handle;        // onde guardar o identificador
} config_tarefa_t;

// ---------------- parâmetros passados no pvParameters ----------------
// Cada task recebe um ponteiro para a sua struct e converte o void* de volta no início:
//     params_entradas_t *params = (params_entradas_t *)pvParameters;
typedef struct {
    uint32_t periodo_ms;          // varredura dos botões e da DIP
    uint32_t debounce_ms;
    uint32_t longo_ms;            // BT1 segurado: entra/sai do MODO TESTE
    uint32_t pot_a_cada;          // lê o POT a cada N períodos (10 ms x 5 = 50 ms)
    uint8_t  pot_amostras;        // leituras por média
} params_entradas_t;

typedef struct {
    uint32_t periodo_ms;          // passo da física da garra e espera máxima na fila
} params_jogo_t;

typedef struct {
    uint32_t periodo_ms;          // >= 1 s (limite do DHT11)
    uint8_t  tentativas;
    uint8_t  limiar_sopro_ur;
    float    alfa_base;
} params_ambiente_t;

typedef struct {
    uint32_t periodo_ms;
    int      passo_rampa_pct;     // quanto o PWM sobe/desce por período (partida suave)
    uint32_t limite_uso_ms;       // garra fechada no máximo isso por janela de 60 s
    uint32_t libera_uso_ms;       // histerese: sai do descanso abaixo disso
} params_atuadores_t;

typedef struct {
    uint32_t periodo_ms;          // LEDs e sequenciador do buzzer (sem delay bloqueante)
    uint32_t pausa_entre_sons_ms;
} params_sinalizacao_t;

typedef struct {
    uint32_t quadro_ms;           // ~12 quadros por segundo
    uint8_t  endereco_i2c;        // 0x3C (tenta 0x3D se não responder)
} params_display_t;

typedef struct {
    uint32_t periodo_telemetria_ms;   // linha CSV no J4
    uint32_t espera_leitura_ms;
    uint32_t periodo_monitor_ms;      // linha de estado no USB
    uint32_t vezes_por_tabela;        // a cada N linhas imprime a tabela de tasks
} params_comunicacao_t;

// ---------------- handles (definidos em main.c) ----------------
// extern: as variáveis existem em main.c e ficam visíveis para maquina.c (suspender/retomar)
// e para task_comunicacao.c (tabela de tasks no monitor).
extern TaskHandle_t handle_task_entradas;
extern TaskHandle_t handle_task_jogo;
extern TaskHandle_t handle_task_ambiente;
extern TaskHandle_t handle_task_atuadores;
extern TaskHandle_t handle_task_sinalizacao;
extern TaskHandle_t handle_task_display;
extern TaskHandle_t handle_task_comunicacao;

// ---------------- espera periódica ----------------
// vTaskDelayUntil mantém o período exato. Se a task ficou suspensa (máquina desligada),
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
// Toda task do FreeRTOS tem este formato: recebe um void* e nunca retorna (laço infinito).
void task_entradas(void *pvParameters);
void task_jogo(void *pvParameters);
void task_ambiente(void *pvParameters);
void task_atuadores(void *pvParameters);
void task_sinalizacao(void *pvParameters);
void task_display(void *pvParameters);
void task_comunicacao(void *pvParameters);
