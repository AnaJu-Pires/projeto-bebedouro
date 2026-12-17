/*
 * main.c - ponto de partida do firmware da máquina de pelúcia (ESP32 + FreeRTOS)
 *
 * É o primeiro código executado depois do boot. A função app_main() faz 4 passos:
 *   1) configura os periféricos da placa (pinos, PWM, ADC, UART, I2C, NVS);
 *   2) cria os recursos de comunicação do RTOS (mutex, 3 filas e 1 semáforo);
 *   3) cria as 7 tasks a partir de uma tabela (prioridade, núcleo, parâmetros e handle);
 *   4) libera a task_jogo com uma task notification.
 * Depois disso o app_main termina e todo o trabalho fica com as tasks.
 */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "tarefas.h"
#include "maquina.h"
#include "config_pelucia.h"
#include "placa.h"

// Handles das tasks: o "identificador" de cada task, preenchido na criação.
// Ficam guardados para:
//   - a rotina de desligamento suspender/retomar a task_atuadores (chave DIP);
//   - o app_main enviar a notificação para a task_jogo;
//   - a task_comunicacao listar as tasks no monitor serial (prioridade, núcleo, pilha).
TaskHandle_t handle_task_entradas    = NULL;
TaskHandle_t handle_task_jogo        = NULL;
TaskHandle_t handle_task_ambiente    = NULL;
TaskHandle_t handle_task_atuadores   = NULL;
TaskHandle_t handle_task_sinalizacao = NULL;
TaskHandle_t handle_task_display     = NULL;
TaskHandle_t handle_task_comunicacao = NULL;

// Parâmetros de cada task. Cada struct é entregue à task pelo pvParameters na criação
// (exigência do Exemplo 5 da aula). Assim os períodos e limites ficam reunidos aqui,
// e não espalhados como números soltos dentro das tasks. São "static" porque a task
// usa o ponteiro durante toda a execução, então a variável precisa existir sempre.
// Entradas: varredura a cada 10 ms, debounce de 40 ms, pressão longa de 1,5 s
static params_entradas_t config_task_entradas = {
    .periodo_ms   = 10,
    .debounce_ms  = DEBOUNCE_MS,
    .longo_ms     = BOTAO_LONGO_MS,
    .pot_a_cada   = 5,              // POT lido a cada 5 voltas = 50 ms
    .pot_amostras = AMOSTRAS_ADC,
};

// Jogo: um passo de lógica a cada 20 ms (ou antes, quando chega um evento)
static params_jogo_t config_task_jogo = {
    .periodo_ms = 20,               // 50 passos por segundo
};

// Ambiente: DHT11 a cada 1 s (limite do sensor), 2 tentativas e ajuste do detector de sopro
static params_ambiente_t config_task_ambiente = {
    .periodo_ms      = DHT_PERIODO_MS,
    .tentativas      = 2,
    .limiar_sopro_ur = SOPRO_LIMIAR_UR,
    .alfa_base       = SOPRO_BASE_ALFA,
};

// Atuadores: a cada 20 ms; tamanho do passo da rampa do motor e limites de uso da garra
static params_atuadores_t config_task_atuadores = {
    .periodo_ms      = 20,
    .passo_rampa_pct = MOTOR_RAMPA_PCT_POR_PASSO,
    .limite_uso_ms   = USO_LIMITE_MS,
    .libera_uso_ms   = USO_LIBERA_MS,
};

// Sinalização: LEDs e buzzer a cada 10 ms; pausa de 40 ms entre dois sons
static params_sinalizacao_t config_task_sinalizacao = {
    .periodo_ms          = 10,
    .pausa_entre_sons_ms = 40,
};

// Display: um quadro a cada ~80 ms; endereço I2C do OLED
static params_display_t config_task_display = {
    .quadro_ms    = 80,
    .endereco_i2c = 0x3C,
};

// Comunicação: CSV no J4 a cada 1 s, linha no monitor a cada 1 s, tabela de tasks a cada 15 s
static params_comunicacao_t config_task_comunicacao = {
    .periodo_telemetria_ms = 1000,
    .espera_leitura_ms     = 50,
    .periodo_monitor_ms    = 1000,
    .vezes_por_tabela      = 15,    // tabela de tasks a cada 15 s
};

// Tabela de criação das tasks: uma linha por task (struct config_tarefa_t, em tarefas.h).
// As 7 tasks são agrupadas por FUNCIONALIDADE, não uma por periférico.
//
// Prioridade (maior número = mais prioridade):
//   4 entradas      -> nenhum clique pode ser perdido
//   3 jogo, ambiente -> decisão e sensor
//   2 atuadores, sinalização -> potência e retorno ao jogador
//   1 display, comunicação   -> só visual; se atrasar um quadro, o jogo não sente
//
// Núcleo: o ESP32 tem 2 núcleos. As tasks do jogo ficam no núcleo 1 (APP_CPU).
// O OLED (I2C, ~25 ms por quadro) e a serial ficam no núcleo 0 (PRO_CPU), junto com as
// tasks do próprio ESP-IDF. Assim o I2C lento nunca atrasa a leitura dos botões.
//
// Pilha em BYTES (no ESP-IDF; no FreeRTOS puro seria em words).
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
// Quantidade de linhas da tabela (tamanho total / tamanho de uma linha = 7)
#define QTD_TAREFAS (sizeof(tarefas) / sizeof(tarefas[0]))

// app_main: equivale ao main() no ESP-IDF. Roda dentro de uma task criada pelo sistema
// e, quando retorna, essa task é apagada. As 7 tasks criadas aqui continuam rodando.
void app_main(void)
{
    // Mensagem no monitor serial explicando os controles
    printf("\n=============================================\n");
    printf(" MAQUINA DE PELUCIA RTOS - PLACA GRUSEMB\n");
    printf(" DIP: liga/desliga\n");
    printf(" Standby: BT2 dificuldade | BT1 ficha | BT1 1,5 s MODO TESTE\n");
    printf(" Jogando: POT joystick (meio = parado) | BT1 troca eixo | BT2 desce a garra\n");
    printf(" Sopre no DHT11 durante a partida: GARRA TURBO\n");
    printf("=============================================\n");

    // 1) Periféricos: LEDs, buzzer, relé, botões, PWM, ADC, UART, DHT11, I2C e NVS.
    //    Tudo configurado por struct em placa.c.
    configurar_perifericos();

    // 2) Recursos do RTOS (maquina.c): mutex_sistema, fila_eventos, fila_sons, fila_dht
    //    e semaforo_tela. Precisam existir ANTES das tasks, que os usam logo ao começar.
    criar_recursos_rtos();

    // 3) Criação das tasks: percorre a tabela e cria cada uma no seu núcleo.
    //    xTaskCreatePinnedToCore = xTaskCreate + o número do núcleo.
    //    Parâmetros: função, nome, pilha, pvParameters, prioridade, onde guardar o handle, núcleo.
    for (size_t i = 0; i < QTD_TAREFAS; i++) {
        const config_tarefa_t *t = &tarefas[i];
        BaseType_t ok = xTaskCreatePinnedToCore(t->funcao, t->nome, t->pilha_bytes, t->parametros,
                                                t->prioridade, t->handle, t->nucleo);
        // Mostra no monitor cada task criada (ou ERRO se faltou memória)
        printf("[app_main] %-15s prio %u nucleo %d pilha %4lu B: %s\n", t->nome,
               (unsigned)t->prioridade, (int)t->nucleo, (unsigned long)t->pilha_bytes,
               ok == pdPASS ? "criada" : "ERRO");
        // Se a criação falhar, o programa para aqui: melhor parar no boot do que rodar pela metade
        configASSERT(ok == pdPASS);
    }

    // 4) Task notification: libera a task_jogo, que começou bloqueada em ulTaskNotifyTake().
    //    Ela só pode começar depois que TODAS as tasks existem: se a chave DIP já estiver em
    //    OFF no boot, a task_jogo precisa do handle da task_atuadores para suspendê-la.
    xTaskNotifyGive(handle_task_jogo);
}
