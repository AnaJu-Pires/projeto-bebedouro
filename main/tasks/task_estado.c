/*
 * task_estado - máquina de estados do bebedouro (o "while(1)" do app_main da Nathalie,
 * agora como task)
 *
 * Aperiódica: dorme na fila_eventos (até params->periodo_ms) e acorda quando chega um
 * evento dos botões, da chave DIP ou da UART. A cada volta também:
 *   - pega a leitura mais nova do DHT11 na fila_dht;
 *   - conta o tempo servindo e para sozinha no tempo máximo;
 *   - devolve as páginas de informação para a tela principal depois de 20 s.
 *
 * Esta task NUNCA escreve em GPIO: só decide o estado. Quem aplica nos pinos são as tasks
 * de cada periférico (bomba, LEDs, refrigeração, buzzer), lendo a struct 'sistema'.
 *
 *   DESLIGADO --DIP ON--> PARADO --BT1--> AGUA_NATURAL --BT1--> PARADO
 *                         PARADO --BT2--> AGUA_GELADA  --BT2--> PARADO
 *                         AGUA_NATURAL --BT2--> AGUA_GELADA (troca direto, como no original)
 *                         AGUA_GELADA  --BT1--> AGUA_NATURAL
 *                         servindo há 60 s --> PARADO (segurança)
 *   qualquer estado --DIP OFF--> DESLIGADO
 */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "tarefas.h"
#include "bebedouro.h"
#include "config_bebedouro.h"

#define AVISO_MS  2500

// As funções abaixo são chamadas COM o mutex_sistema já tomado
static void avisar(const char *texto)
{
    strncpy(sistema.aviso, texto, sizeof(sistema.aviso) - 1);
    sistema.aviso[sizeof(sistema.aviso) - 1] = '\0';
    sistema.aviso_ate_ms = agora_ms() + AVISO_MS;
}

static void encerrar_servico(void)
{
    if (sistema.estado == ESTADO_AGUA_NATURAL || sistema.estado == ESTADO_AGUA_GELADA) {
        sistema.segundos_servindo += (uint32_t)((agora_ms() - sistema.servindo_desde_ms) / 1000);
    }
    sistema.servindo_s = 0;
}

static void servir(estado_sistema_t agua)
{
    encerrar_servico();                 // se estava servindo a outra, fecha a conta dela
    sistema.estado            = agua;
    sistema.pagina            = PAG_PRINCIPAL;
    sistema.servindo_desde_ms = agora_ms();
    if (agua == ESTADO_AGUA_NATURAL) sistema.servidos_natural++;
    else                             sistema.servidos_gelada++;
    printf(">>> Agua %s selecionada! (vazao %d%%)\n",
           agua == ESTADO_AGUA_NATURAL ? "NATURAL" : "GELADA", sistema.vazao_pct);
}

static void parar(void)
{
    encerrar_servico();
    sistema.estado = ESTADO_PARADO;
    printf(">>> Fluxo DESLIGADO.\n");
}

// Botão: clicar na água que já está saindo para (igual ao original). UART: só liga.
static void escolher(estado_sistema_t agua, bool alterna)
{
    if (sistema.estado == agua) {
        if (alterna) parar();
    } else {
        servir(agua);
    }
}

static void tratar_evento(const evento_t *evt)
{
    // Chave DIP: rotinas de ligar/desligar (tomam o mutex por conta própria)
    if (evt->tipo == EVT_DIP_DESLIGOU) {
        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        bool estava_ligado = sistema.estado != ESTADO_DESLIGADO;
        encerrar_servico();
        xSemaphoreGive(mutex_sistema);
        rotina_desligamento_sistema();     // também roda no boot com a DIP em OFF
        if (estava_ligado) tocar_som(SOM_DESLIGAR);
        return;
    }
    if (evt->tipo == EVT_DIP_LIGOU) {
        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        bool estava_desligado = sistema.estado == ESTADO_DESLIGADO;
        xSemaphoreGive(mutex_sistema);
        if (estava_desligado) {
            rotina_ligamento_sistema();
            tocar_som(SOM_LIGAR);
        }
        return;
    }

    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    if (sistema.estado == ESTADO_DESLIGADO) {
        avisar("Ligue a chave DIP");
        xSemaphoreGive(mutex_sistema);
        return;
    }

    som_t som = SOM_CLIQUE;     // bipe de 100 ms a cada clique, como no original
    switch (evt->tipo) {
    case EVT_BT1_CLIQUE:  escolher(ESTADO_AGUA_NATURAL, true);  break;
    case EVT_BT2_CLIQUE:  escolher(ESTADO_AGUA_GELADA, true);   break;
    case EVT_CMD_NATURAL: escolher(ESTADO_AGUA_NATURAL, false); break;
    case EVT_CMD_GELADA:  escolher(ESTADO_AGUA_GELADA, false);  break;
    case EVT_CMD_PARAR:
        if (sistema.estado != ESTADO_PARADO) { parar(); som = SOM_PARAR; }
        break;
    case EVT_BT1_LONGO:
        if (sistema.estado == ESTADO_PARADO) {
            sistema.pagina = (pagina_t)((sistema.pagina + 1) % PAG_QTD);
            sistema.pagina_desde_ms = agora_ms();
        }
        break;
    default:
        break;
    }
    if (evt->origem == ORIGEM_UART) {
        avisar("Comando pela UART");
    }
    xSemaphoreGive(mutex_sistema);
    tocar_som(som);
}

void task_estado(void *pvParameters)
{
    params_estado_t *params = (params_estado_t *)pvParameters;

    // Espera o app_main terminar de criar todas as tasks (Task Notification)
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    printf("[task_estado] Todas as tasks criadas. Maquina de estados rodando.\n");

    while (1) {
        evento_t evt;
        if (xQueueReceive(fila_eventos, &evt, pdMS_TO_TICKS(params->periodo_ms)) == pdTRUE) {
            tratar_evento(&evt);
            pedir_redesenho();          // semáforo: a tela atualiza na hora
        }

        // Leitura nova do DHT11? (fila com struct, sem esperar)
        leitura_dht_t leitura;
        bool chegou_dht = xQueueReceive(fila_dht, &leitura, 0) == pdTRUE;

        bool mudou = false;
        xSemaphoreTake(mutex_sistema, portMAX_DELAY);
        if (chegou_dht) {
            sistema.dht_falhas = leitura.falhas;
            if (leitura.valida) {
                sistema.dht_valido      = true;
                sistema.temp_ambiente_c = leitura.temperatura_c;
                sistema.umidade_pct     = leitura.umidade_pct;
            }
        }

        if (sistema.estado == ESTADO_AGUA_NATURAL || sistema.estado == ESTADO_AGUA_GELADA) {
            sistema.servindo_s = (int)((agora_ms() - sistema.servindo_desde_ms) / 1000);
            if (sistema.servindo_s >= (int)params->tempo_max_servindo_s) {
                parar();
                avisar("Tempo maximo: parou");
                tocar_som(SOM_TEMPO_MAXIMO);
                mudou = true;
            }
        }

        if (sistema.pagina != PAG_PRINCIPAL &&
            agora_ms() - sistema.pagina_desde_ms > PAGINA_VOLTA_MS) {
            sistema.pagina = PAG_PRINCIPAL;
            mudou = true;
        }
        xSemaphoreGive(mutex_sistema);

        if (mudou) pedir_redesenho();
    }
}
