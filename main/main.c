/*
 * Bebedouro / purificador de água com FreeRTOS - placa GRUSEMB (Sistemas Embarcados)
 *
 * ESP-IDF v5.5.x + FreeRTOS | ESP32 DevKit 38 pinos
 * Baseado no purificador-agua da Nathalie (loop único em app_main), agora com
 * uma task por periférico e todos os periféricos da placa em uso.
 *
 * Funcionamento (o mesmo do projeto original):
 *   BT1  água NATURAL  (clicar de novo para)
 *   BT2  água GELADA   (clicar de novo para)
 *   POT  vazão de 0 a 100 %
 *   Buzzer bipa 100 ms a cada clique; o LED da água escolhida pisca mais rápido
 *   quanto maior a vazão.
 * O que a placa nova acrescenta:
 *   DIP    liga/desliga geral (suspende as tasks de atuação)
 *   DHT11  temperatura ambiente = temperatura da água natural, mostrada no OLED
 *   Relé   refrigeração do reservatório de água gelada (termostato com histerese)
 *   PWM J5 válvula/bomba com a vazão do POT
 *   OLED   telas com carinhas; UART J4 telemetria e comandos
 *
 * Organização:
 *   main/placa.c          -> configuração dos periféricos por struct (gpio_config_t etc.)
 *   main/bebedouro.c      -> estrutura compartilhada, mutex, filas, semáforo, desligamento
 *   main/tasks/task_*.c   -> uma task por periférico + a máquina de estados
 *   main/ui/              -> desenhos e telas do OLED
 *   components/           -> drivers do OLED (SSD1306) e do DHT11, mapa de pinos
 *
 * A explicação completa está em EXPLICACAO_PROJETO.md.
 */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "tarefas.h"
#include "bebedouro.h"
#include "config_bebedouro.h"
#include "placa.h"

// ---------------- handles das tasks (Requisito do Exemplo 5) ----------------
TaskHandle_t handle_task_botoes       = NULL;
TaskHandle_t handle_task_pot          = NULL;
TaskHandle_t handle_task_dht11        = NULL;
TaskHandle_t handle_task_estado       = NULL;
TaskHandle_t handle_task_refrigeracao = NULL;
TaskHandle_t handle_task_bomba        = NULL;
TaskHandle_t handle_task_leds         = NULL;
TaskHandle_t handle_task_buzzer       = NULL;
TaskHandle_t handle_task_oled         = NULL;
TaskHandle_t handle_task_uart         = NULL;
TaskHandle_t handle_task_monitor      = NULL;

// ---------------- parâmetros passados na criação das tasks ----------------
static params_botoes_t config_task_botoes = {
    .periodo_ms  = 10,
    .debounce_ms = DEBOUNCE_MS,
    .longo_ms    = BOTAO_LONGO_MS,
};

static params_adc_t config_task_pot = {
    .canal      = ADC_CHANNEL_6,
    .periodo_ms = 50,
    .amostras   = AMOSTRAS_ADC,
};

static params_dht_t config_task_dht11 = {
    .periodo_ms = 2000,
    .tentativas = 3,
};

static params_estado_t config_task_estado = {
    .periodo_ms           = 100,
    .tempo_max_servindo_s = TEMPO_MAX_SERVINDO_S,
};

static params_refrigeracao_t config_task_refrigeracao = {
    .periodo_ms       = 200,
    .alvo_c           = GELADA_ALVO_C,
    .histerese_c      = GELADA_HISTERESE_C,
    .min_desligado_ms = RELE_MIN_DESLIGADO_MS,
};

static params_bomba_t config_task_bomba = {
    .periodo_ms      = 50,
    .passo_rampa_pct = 10,     // 0 -> 100 % em 0,5 s
};

static params_leds_t config_task_leds = {
    .periodo_ms          = 10,
    .meio_periodo_max_ms = VAZAO_MEIO_PERIODO_MAX_MS,
    .meio_periodo_min_ms = VAZAO_MEIO_PERIODO_MIN_MS,
};

static params_buzzer_t config_task_buzzer = {
    .pausa_entre_sons_ms = 40,
};

static params_oled_t config_task_oled = {
    .quadro_ms    = 100,
    .endereco_i2c = 0x3C,
};

static params_uart_t config_task_uart = {
    .periodo_telemetria_ms = 1000,
    .espera_leitura_ms     = 100,
};

static params_monitor_t config_task_monitor = {
    .periodo_ms       = 500,     // igual ao log de 500 ms do projeto da Nathalie
    .vezes_por_tabela = 20,      // tabela de tasks a cada 10 s
};

// ---------------- tabela de criação das tasks ----------------
// Prioridade: entradas (4) > decisão (3) > atuadores (2) > interface (1)
static const config_tarefa_t tarefas[] = {
    // funcao              nome            pilha  parametros                 prio handle
    { task_botoes,        "task_botoes",  3072, &config_task_botoes,        4, &handle_task_botoes },
    { task_estado,        "task_estado",  4096, &config_task_estado,        3, &handle_task_estado },
    { task_potenciometro, "task_pot",     2560, &config_task_pot,           3, &handle_task_pot },
    { task_dht11,         "task_dht11",   3072, &config_task_dht11,         3, &handle_task_dht11 },
    { task_refrigeracao,  "task_refrig",  3072, &config_task_refrigeracao,  2, &handle_task_refrigeracao },
    { task_bomba,         "task_bomba",   2560, &config_task_bomba,         2, &handle_task_bomba },
    { task_leds,          "task_leds",    2560, &config_task_leds,          2, &handle_task_leds },
    { task_buzzer,        "task_buzzer",  2560, &config_task_buzzer,        2, &handle_task_buzzer },
    { task_uart_ext,      "task_uart",    4096, &config_task_uart,          1, &handle_task_uart },
    { task_oled,          "task_oled",    4096, &config_task_oled,          1, &handle_task_oled },
    { task_monitor,       "task_monitor", 4096, &config_task_monitor,       1, &handle_task_monitor },
};
#define QTD_TAREFAS (sizeof(tarefas) / sizeof(tarefas[0]))

void app_main(void)
{
    printf("\n=============================================\n");
    printf(" BEBEDOURO RTOS - PLACA GRUSEMB\n");
    printf(" DIP: liga/desliga geral\n");
    printf(" BT1 (GPIO23): agua NATURAL | BT2 (GPIO18): agua GELADA\n");
    printf(" POT (GPIO34): vazao 0 a 100%%\n");
    printf(" BT1 segurado 1,5 s: paginas de informacao no OLED\n");
    printf("=============================================\n");

    // 1) Periféricos configurados por struct (placa.c)
    configurar_perifericos();

    // 2) Mutex, filas e semáforo antes de qualquer task
    criar_recursos_rtos();

    // 3) Tasks com prioridades, parâmetros e armazenamento de handles
    for (size_t i = 0; i < QTD_TAREFAS; i++) {
        const config_tarefa_t *t = &tarefas[i];
        BaseType_t ok = xTaskCreate(t->funcao, t->nome, t->pilha_bytes, t->parametros,
                                    t->prioridade, t->handle);
        printf("[app_main] %-13s prio %u pilha %4lu B: %s\n", t->nome, (unsigned)t->prioridade,
               (unsigned long)t->pilha_bytes, ok == pdPASS ? "criada" : "ERRO");
        configASSERT(ok == pdPASS);
    }

    // 4) Task Notification: só agora a task_estado pode começar. Ela é criada antes das tasks
    //    de atuação e, se a chave DIP estiver em OFF no boot, precisa que todos os handles já
    //    existam para conseguir suspendê-las.
    xTaskNotifyGive(handle_task_estado);
}
