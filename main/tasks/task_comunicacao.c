// task_comunicacao - UART2 no J4 e monitor serial do USB. Prioridade baixa, núcleo 0.
// J4: manda uma linha CSV por segundo e aceita comandos (FICHA, NIVEL, EIXO, GARRA, SOPRO,
// ZERAR, STATUS), que viram eventos na fila como se fossem botões.
// USB: linha de estado a cada 1 s e tabela das tasks (prioridade, núcleo, pilha) a cada 15 s.
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "tarefas.h"
#include "maquina.h"
#include "jogo.h"
#include "placa.h"


static void enviar(const char *texto)
{
    uart_ext_enviar(texto, strlen(texto));
}

// linha CSV com o estado do jogo (dá para abrir no Excel / plotar)
static void enviar_status(bool cabecalho)
{
    dados_compartilhados_t s;
    copiar_sistema(&s);
    char linha[160];
    if (cabecalho) {
        enviar("t_ms;estado;nivel;tempo_s;garra_x;garra_y;dist;turbo;motor_pct;rele;"
               "uso_garra_ms;amb_C;umid_pct;base_pct;premios;recorde\r\n");
    }
    snprintf(linha, sizeof(linha), "%lld;%s;%s;%d;%.0f;%.0f;%.1f;%d;%d;%d;%lu;%d;%d;%.1f;%lu;%lu\r\n",
             (long long)agora_ms(), estado_nome(s.estado), jogo_nome_dificuldade(s.dificuldade),
             s.tempo_restante_s, s.garra_x, s.garra_y, s.distancia, s.turbo, s.motor_pct,
             s.rele_ligado, (unsigned long)s.garra_uso_ms, s.temp_ambiente_c, s.umidade_pct, s.umidade_base,
             (unsigned long)s.recordes.premios, (unsigned long)s.recordes.melhor_pontos);
    enviar(linha);

    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.uart_linhas_enviadas++;
    xSemaphoreGive(mutex_sistema);
}

// tabela de comandos: nome, evento que gera e ajuda. STATUS responde aqui mesmo (sem evento)
#define SEM_EVENTO ((tipo_evento_t)-1)
typedef struct { const char *nome; tipo_evento_t evento; const char *ajuda; } comando_t;

static const comando_t comandos[] = {
    { "FICHA",  EVT_CMD_FICHA, "poe uma ficha" },
    { "NIVEL",  EVT_CMD_NIVEL, "troca a dificuldade" },
    { "EIXO",   EVT_CMD_EIXO,  "troca o eixo X/Y" },
    { "GARRA",  EVT_CMD_GARRA, "desce a garra" },
    { "SOPRO",  EVT_CMD_SOPRO, "simula um sopro (turbo)" },
    { "ZERAR",  EVT_CMD_ZERAR, "apaga os recordes" },
    { "STATUS", SEM_EVENTO,    "manda o CSV agora" },
};
#define QTD_COMANDOS (sizeof(comandos) / sizeof(comandos[0]))

static const comando_t *procurar_comando(const char *texto)
{
    for (size_t i = 0; i < QTD_COMANDOS; i++) {
        if (strcasecmp(texto, comandos[i].nome) == 0) return &comandos[i];   // ignora maiúsc.
    }
    return NULL;
}

static void executar_comando(const char *texto)
{
    const comando_t *c = procurar_comando(texto);
    if (c == NULL) {                                  // desconhecido: lista a tabela
        enviar("? comandos:\r\n");
        for (size_t i = 0; i < QTD_COMANDOS; i++) {
            char linha[48];
            snprintf(linha, sizeof(linha), "  %-6s %s\r\n", comandos[i].nome, comandos[i].ajuda);
            enviar(linha);
        }
        return;
    }
    if (c->evento == SEM_EVENTO) {
        enviar_status(true);
        return;
    }
    enviar_evento(c->evento, ORIGEM_UART);
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.uart_comandos++;
    xSemaphoreGive(mutex_sistema);
    printf("[task_comunic] Comando recebido no J4: %s\n", c->nome);
    enviar("OK\r\n");
}

// junta as letras que chegam até virar uma palavra (Enter, espaço etc. fecham a palavra)
typedef struct { char texto[12]; uint8_t tam; } leitor_t;

static void leitor_receber(leitor_t *l, char ch)
{
    if (isalpha((unsigned char)ch)) {
        if (l->tam < sizeof(l->texto) - 1) l->texto[l->tam++] = ch;
        return;
    }
    if (l->tam == 0) return;                          // separador repetido
    l->texto[l->tam] = '\0';
    executar_comando(l->texto);
    l->tam = 0;
}


static const char *situacao(TaskHandle_t h)
{
    switch (eTaskGetState(h)) {
    case eRunning:   return "Rodando";
    case eReady:     return "Pronta";
    case eBlocked:   return "Bloqueada";
    case eSuspended: return "SUSPENSA";
    default:         return "?";
    }
}

// tabela das tasks no monitor: prova que as 7 estão rodando, com prioridade e núcleo
static void imprimir_tabela_tasks(void)
{
    TaskHandle_t *handles[] = {
        &handle_task_entradas, &handle_task_jogo, &handle_task_ambiente, &handle_task_atuadores,
        &handle_task_sinalizacao, &handle_task_display, &handle_task_comunicacao,
    };
    printf("\n--- TASKS (%u no total, heap livre %lu B) ---\n",
           (unsigned)uxTaskGetNumberOfTasks(), (unsigned long)esp_get_free_heap_size());
    for (size_t i = 0; i < sizeof(handles) / sizeof(handles[0]); i++) {
        TaskHandle_t h = *handles[i];
        if (h == NULL) continue;
        BaseType_t nucleo = xTaskGetCoreID(h);      // núcleo em que a task foi fixada
        printf("  %-15s prio %u  nucleo %d  %-9s  pilha livre %4u B\n", pcTaskGetName(h),
               (unsigned)uxTaskPriorityGet(h), (int)nucleo, situacao(h),
               (unsigned)uxTaskGetStackHighWaterMark(h));
    }
    // Tasks criadas pelo próprio ESP-IDF (entram no total acima): procura pelo nome
    static const char *const do_sistema[] = { "IDLE0", "IDLE1", "IDLE", "ipc0", "ipc1",
                                              "esp_timer", "Tmr Svc", "main" };
    printf("  sistema (ESP-IDF):");
    for (size_t i = 0; i < sizeof(do_sistema) / sizeof(do_sistema[0]); i++) {
        if (xTaskGetHandle(do_sistema[i]) != NULL) printf(" %s", do_sistema[i]);
    }
    printf("\n\n");
}

static void imprimir_linha_estado(void)
{
    dados_compartilhados_t s;
    copiar_sistema(&s);
    if (s.estado == ESTADO_JOGANDO) {
        printf("Tempo: %2ds | Movendo: %s | Garra -> X: %3.0f , Y: %3.0f | Distancia: %5.1f | "
               "Motor: %3d%% | Turbo: %s\n",
               s.tempo_restante_s, s.eixo_y ? "[EIXO Y]" : "[EIXO X]", s.garra_x, s.garra_y,
               s.distancia, s.motor_pct, s.turbo ? "SIM" : "nao");
    } else {
        printf("Estado: %-10s | Nivel: %-7s | Amb: %2d C %2d%% (base %4.1f) | Garra: %4.1f s/min%s | "
               "Premios: %lu | Recorde: %lu\n",
               estado_nome(s.estado), jogo_nome_dificuldade(s.dificuldade), s.temp_ambiente_c,
               s.umidade_pct, s.umidade_base, s.garra_uso_ms / 1000.0f, s.garra_descanso ? " DESCANSO" : "",
               (unsigned long)s.recordes.premios, (unsigned long)s.recordes.melhor_pontos);
    }
}

void task_comunicacao(void *pvParameters)
{
    params_comunicacao_t *params = (params_comunicacao_t *)pvParameters;
    leitor_t leitor = { 0 };
    int64_t proxima_telemetria = agora_ms();
    int64_t proximo_monitor = agora_ms();
    uint32_t linhas_monitor = 0;

    enviar("\r\nMaquina de pelucia RTOS - comandos: FICHA NIVEL EIXO GARRA SOPRO ZERAR STATUS\r\n");
    enviar_status(true);

    while (1) {
        // espera até 50 ms por bytes do J4 (a task dorme enquanto isso)
        char buf[16];
        int lidos = uart_ext_receber(buf, sizeof(buf), params->espera_leitura_ms);
        for (int i = 0; i < lidos; i++) leitor_receber(&leitor, buf[i]);

        int64_t agora = agora_ms();
        if (agora >= proxima_telemetria) {
            proxima_telemetria = agora + params->periodo_telemetria_ms;
            enviar_status(false);
        }
        if (agora >= proximo_monitor) {
            proximo_monitor = agora + params->periodo_monitor_ms;
            imprimir_linha_estado();
            if (++linhas_monitor % params->vezes_por_tabela == 0) imprimir_tabela_tasks();
        }
    }
}
