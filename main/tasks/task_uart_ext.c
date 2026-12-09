/*
 * task_uart_ext - UART2 no conector J4 (TX = GPIO17 / pino 3, RX = GPIO16 / pino 4)
 *
 * 1) Telemetria: a cada params->periodo_telemetria_ms envia uma linha CSV com o estado
 *    (dá para abrir num conversor USB-serial e plotar no PC, 115200 8N1).
 * 2) Comandos: recebe linhas de texto e transforma em eventos para a task_estado:
 *      NATURAL | GELADA | PARAR | STATUS
 *    (com a chave DIP em OFF os comandos são recusados, igual aos botões)
 */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tarefas.h"
#include "bebedouro.h"
#include "placa.h"

static void enviar(const char *texto)
{
    uart_ext_enviar(texto, strlen(texto));
}

static void enviar_status(bool cabecalho)
{
    dados_compartilhados_t s;
    copiar_sistema(&s);
    char linha[128];
    if (cabecalho) {
        enviar("t_ms;estado;vazao_pct;pwm_pct;amb_C;umid_pct;gelada_C;rele;servindo_s;copo_ml\r\n");
    }
    snprintf(linha, sizeof(linha), "%lld;%s;%d;%d;%d;%d;%.1f;%d;%d;%d\r\n",
             (long long)agora_ms(), estado_nome(s.estado), s.vazao_pct, s.bomba_duty,
             s.temp_ambiente_c, s.umidade_pct, s.temp_gelada_c, s.rele_ligado, s.servindo_s,
             (int)s.copo_ml);
    enviar(linha);

    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.uart_linhas_enviadas++;
    xSemaphoreGive(mutex_sistema);
}

static void tratar_comando(char *cmd)
{
    for (char *p = cmd; *p; p++) *p = (char)toupper((unsigned char)*p);
    tipo_evento_t evt;
    if      (strcmp(cmd, "NATURAL") == 0) evt = EVT_CMD_NATURAL;
    else if (strcmp(cmd, "GELADA") == 0)  evt = EVT_CMD_GELADA;
    else if (strcmp(cmd, "PARAR") == 0)   evt = EVT_CMD_PARAR;
    else if (strcmp(cmd, "STATUS") == 0)  { enviar_status(true); return; }
    else {
        enviar("? comandos: NATURAL GELADA PARAR STATUS\r\n");
        return;
    }
    enviar_evento(evt, ORIGEM_UART);

    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.uart_comandos++;
    xSemaphoreGive(mutex_sistema);

    printf("[task_uart] Comando recebido no J4: %s\n", cmd);
    enviar("OK\r\n");
}

void task_uart_ext(void *pvParameters)
{
    params_uart_t *params = (params_uart_t *)pvParameters;
    char linha[32];
    int  tam = 0;
    int64_t proxima_telemetria = agora_ms();

    enviar("\r\nBebedouro RTOS - comandos: NATURAL GELADA PARAR STATUS\r\n");
    enviar_status(true);

    while (1) {
        char buf[16];
        int lidos = uart_ext_receber(buf, sizeof(buf), params->espera_leitura_ms);
        for (int i = 0; i < lidos; i++) {
            char ch = buf[i];
            if (ch == '\r' || ch == '\n') {
                if (tam > 0) {
                    linha[tam] = '\0';
                    tratar_comando(linha);
                    tam = 0;
                }
            } else if (tam < (int)sizeof(linha) - 1) {
                linha[tam++] = ch;
            }
        }
        if (agora_ms() >= proxima_telemetria) {
            proxima_telemetria += params->periodo_telemetria_ms;
            enviar_status(false);
        }
    }
}
