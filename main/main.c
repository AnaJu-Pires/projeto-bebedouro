// main.c - ponto de partida: configura a placa, cria mutex/filas e sobe as 7 tasks.
// Máquina de pelúcia (jogo de garra) com FreeRTOS na placa do Gabriel.
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
#include "placa.h"

// handles das tasks: guardo para poder suspender/retomar depois (DIP OFF)
TaskHandle_t handle_task_entradas    = NULL;
TaskHandle_t handle_task_jogo        = NULL;
TaskHandle_t handle_task_ambiente    = NULL;
TaskHandle_t handle_task_atuadores   = NULL;
TaskHandle_t handle_task_sinalizacao = NULL;
TaskHandle_t handle_task_display     = NULL;
TaskHandle_t handle_task_comunicacao = NULL;

// parâmetros de cada task (vão pelo pvParameters), assim não fica número solto no código
static params_entradas_t config_task_entradas = {
    .periodo_ms   = 10,
    .debounce_ms  = DEBOUNCE_MS,
    .longo_ms     = BOTAO_LONGO_MS,
    .pot_a_cada   = 5,              // POT a cada 50 ms
    .pot_amostras = AMOSTRAS_ADC,
};

static params_jogo_t config_task_jogo = {
    .periodo_ms = 20,               // 50 passos por segundo
};

static params_ambiente_t config_task_ambiente = {
    .periodo_ms      = DHT_PERIODO_MS,
    .tentativas      = 2,
    .limiar_sopro_ur = SOPRO_LIMIAR_UR,
    .alfa_base       = SOPRO_BASE_ALFA,
};

static params_atuadores_t config_task_atuadores = {
    .periodo_ms      = 20,
    .passo_rampa_pct = MOTOR_RAMPA_PCT_POR_PASSO,
    .limite_uso_ms   = USO_LIMITE_MS,
    .libera_uso_ms   = USO_LIBERA_MS,
};

static params_sinalizacao_t config_task_sinalizacao = {
    .periodo_ms          = 10,
    .pausa_entre_sons_ms = 40,
};

static params_display_t config_task_display = {
    .quadro_ms    = 80,
    .endereco_i2c = 0x3C,
};

static params_comunicacao_t config_task_comunicacao = {
    .periodo_telemetria_ms = 1000,
    .espera_leitura_ms     = 50,
    .periodo_monitor_ms    = 1000,
    .vezes_por_tabela      = 15,    // tabela de tasks a cada 15 s
};

// tabela das tasks: botão tem a maior prioridade (não pode perder clique), tela e serial a menor.
// jogo no núcleo 1, OLED/serial no núcleo 0 -> o I2C lento não atrasa o jogo
static const config_tarefa_t tarefas[] = {
    // funcao             nome                pilha  parametros                 prio nucleo handle
    { task_entradas,     "task_entradas",    3072, &config_task_entradas,      4,   1, &handle_task_entradas },
    { task_jogo,         "task_jogo",        4096, &config_task_jogo,          3,   1, &handle_task_jogo },
    { task_ambiente,     "task_ambiente",    3072, &config_task_ambiente,      3,   1, &handle_task_ambiente },
    { task_atuadores,    "task_atuadores",   3072, &config_task_atuadores,     2,   1, &handle_task_atuadores },
    { task_sinalizacao,  "task_sinaliz",     3072, &config_task_sinalizacao,   2,   1, &handle_task_sinalizacao },
    { task_display,      "task_display",     4096, &config_task_display,       1,   0, &handle_task_display },
    { task_comunicacao,  "task_comunic",     4096, &config_task_comunicacao,   1,   0, &handle_task_comunicacao },
};
#define QTD_TAREFAS (sizeof(tarefas) / sizeof(tarefas[0]))

void app_main(void)
{
    printf("\n=============================================\n");
    printf(" MAQUINA DE PELUCIA RTOS - PLACA GRUSEMB\n");
    printf(" DIP: liga/desliga\n");
    printf(" Standby: BT2 dificuldade | BT1 ficha | BT1 1,5 s MODO TESTE\n");
    printf(" Jogando: POT joystick (meio = parado) | BT1 troca eixo | BT2 desce a garra\n");
    printf(" Sopre no DHT11 durante a partida: GARRA TURBO\n");
    printf("=============================================\n");

    // 1) pinos, ADC, PWM, I2C e UART (tudo em placa.c)
    configurar_perifericos();

    // 2) mutex, filas e semáforo: têm que existir antes das tasks usarem
    criar_recursos_rtos();

    // 3) cria cada task da tabela no seu núcleo
    for (size_t i = 0; i < QTD_TAREFAS; i++) {
        const config_tarefa_t *t = &tarefas[i];
        BaseType_t ok = xTaskCreatePinnedToCore(t->funcao, t->nome, t->pilha_bytes, t->parametros,
                                                t->prioridade, t->handle, t->nucleo);
        printf("[app_main] %-15s prio %u nucleo %d pilha %4lu B: %s\n", t->nome,
               (unsigned)t->prioridade, (int)t->nucleo, (unsigned long)t->pilha_bytes,
               ok == pdPASS ? "criada" : "ERRO");
        configASSERT(ok == pdPASS);
    }

    // 4) libera a task_jogo: ela espera todas existirem (se a DIP já estiver em OFF,
    //    ela precisa do handle da task_atuadores para suspender)
    xTaskNotifyGive(handle_task_jogo);
}
