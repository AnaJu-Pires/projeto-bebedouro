/*
 * Máquina de pelúcia (jogo de garra) com FreeRTOS - placa GRUSEMB (Sistemas Embarcados)
 *
 * ESP-IDF v5.5.x + FreeRTOS | ESP32 DevKit 38 pinos
 * Baseado no "maquinaPelucia" do Lucas (superloop, 2 estados), agora com tasks agrupadas
 * por funcionalidade e TODOS os periféricos da placa do Gabriel.
 *
 * Como se joga (o mesmo do original, com o que a placa acrescenta):
 *   DIP     liga/desliga a máquina
 *   STANDBY BT2 troca a dificuldade (LED verde/azul/vermelho), BT1 = "ficha" (começa)
 *           BT1 segurado 1,5 s = páginas: recordes, sensores, RTOS
 *   JOGANDO POT = joystick: meio parado, girar anda (mais giro = mais rápido),
 *           BT1 troca o eixo X/Y, BT2 desce a garra. 30 s (45 s no difícil); depois desce sozinha.
 *           FÁCIL/NORMAL: pelúcias visíveis no OLED, LED verde = turbo ativo.
 *           DIFÍCIL: pelúcias escondidas, LED verde = RADAR (pisca mais rápido perto).
 *           Depois da descida o OLED revela onde estavam.
 *           SOPRAR no DHT11 = GARRA TURBO (a umidade do sopro é detectada)
 *   GARRA   desce (motor PWM J5), fecha (relé K1), sobe (pode escorregar!), leva, solta
 *   OLED    vista de cima do campo com as pelúcias, cronômetro, radar, animação da garra
 *   NVS     partidas, prêmios e recorde continuam salvos depois de desligar
 *   UART J4 comandos (FICHA, NIVEL, EIXO, GARRA, SOPRO, STATUS, ZERAR) e telemetria CSV
 *
 * Organização:
 *   main/placa.c          -> configuração dos periféricos por struct (gpio_config_t etc.)
 *   main/maquina.c        -> estrutura compartilhada, mutex, filas, semáforo, desligamento
 *   main/jogo.c           -> regras do jogo (funções puras, sem RTOS)
 *   main/recordes.c       -> placar na NVS
 *   main/tasks/task_*.c   -> as 7 tasks, uma por funcionalidade
 *   main/ui/              -> desenhos e telas do OLED
 *   components/           -> drivers do OLED (SSD1306) e do DHT11, mapa de pinos
 *
 * A explicação completa está em EXPLICACAO_PROJETO.md.
 */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
#include "placa.h"

// ---------------- handles das tasks (Requisito do Exemplo 5) ----------------
TaskHandle_t handle_task_entradas    = NULL;
TaskHandle_t handle_task_jogo        = NULL;
TaskHandle_t handle_task_ambiente    = NULL;
TaskHandle_t handle_task_atuadores   = NULL;
TaskHandle_t handle_task_sinalizacao = NULL;
TaskHandle_t handle_task_display     = NULL;
TaskHandle_t handle_task_comunicacao = NULL;

// ---------------- parâmetros passados na criação das tasks ----------------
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
    .aquece_c_por_s  = BOBINA_AQUECE_C_POR_S,
    .resfria_por_s   = BOBINA_RESFRIA_POR_S,
    .quente_c        = BOBINA_QUENTE_C,
    .fria_c          = BOBINA_FRIA_C,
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

// ---------------- tabela de criação das tasks ----------------
// Prioridade: entradas (4) > decisão e sensor (3) > atuadores e sinalização (2) > interface (1)
static const config_tarefa_t tarefas[] = {
    // funcao             nome                pilha  parametros                 prio handle
    { task_entradas,     "task_entradas",    3072, &config_task_entradas,      4, &handle_task_entradas },
    { task_jogo,         "task_jogo",        4096, &config_task_jogo,          3, &handle_task_jogo },
    { task_ambiente,     "task_ambiente",    3072, &config_task_ambiente,      3, &handle_task_ambiente },
    { task_atuadores,    "task_atuadores",   3072, &config_task_atuadores,     2, &handle_task_atuadores },
    { task_sinalizacao,  "task_sinaliz",     3072, &config_task_sinalizacao,   2, &handle_task_sinalizacao },
    { task_display,      "task_display",     4096, &config_task_display,       1, &handle_task_display },
    { task_comunicacao,  "task_comunic",     4096, &config_task_comunicacao,   1, &handle_task_comunicacao },
};
#define QTD_TAREFAS (sizeof(tarefas) / sizeof(tarefas[0]))

void app_main(void)
{
    printf("\n=============================================\n");
    printf(" MAQUINA DE PELUCIA RTOS - PLACA GRUSEMB\n");
    printf(" DIP: liga/desliga\n");
    printf(" Standby: BT2 dificuldade | BT1 ficha | BT1 1,5 s paginas\n");
    printf(" Jogando: POT joystick (meio = parado) | BT1 troca eixo | BT2 desce a garra\n");
    printf(" Sopre no DHT11 durante a partida: GARRA TURBO\n");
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
        printf("[app_main] %-15s prio %u pilha %4lu B: %s\n", t->nome, (unsigned)t->prioridade,
               (unsigned long)t->pilha_bytes, ok == pdPASS ? "criada" : "ERRO");
        configASSERT(ok == pdPASS);
    }

    // 4) Task Notification: só agora a task_jogo pode começar. Ela é criada antes da
    //    task_atuadores e, se a chave DIP estiver em OFF no boot, precisa que todos os
    //    handles já existam para conseguir suspendê-la.
    xTaskNotifyGive(handle_task_jogo);
}
