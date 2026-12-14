/*
 * task_display - grupo INTERFACE: OLED SSD1306 128x64 no I2C (SDA 21 / SCL 22, 0x3C)
 *
 * ~12 quadros por segundo: espera o semaforo_tela por até params->quadro_ms.
 * Se a task_jogo sinalizar (botão, troca de estado), redesenha na hora;
 * senão redesenha por tempo, para as animações continuarem.
 * Copia a struct com o mutex e desenha com a cópia (o mutex fica preso só
 * alguns microssegundos, e não os ~25 ms da transferência I2C).
 */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "tarefas.h"
#include "maquina.h"
#include "oled.h"
#include "telas.h"

#define QUADROS_ABERTURA  30

static bool iniciar_display(uint8_t endereco)
{
    uint8_t enderecos[8];
    int qtd = i2c_placa_escanear(enderecos, 8);
    printf("[task_display] I2C: %d dispositivo(s):", qtd);
    for (int i = 0; i < qtd; i++) printf(" 0x%02X", enderecos[i]);
    printf("\n");

    if (oled_configurar(endereco) == ESP_OK) return true;
    if (oled_configurar(0x3D) == ESP_OK) return true;    // alguns módulos vêm em 0x3D
    return false;
}

void task_display(void *pvParameters)
{
    params_display_t *params = (params_display_t *)pvParameters;

    while (!iniciar_display(params->endereco_i2c)) {
        printf("[task_display] OLED nao respondeu. Tentando de novo em 5 s.\n");
        vTaskDelay(pdMS_TO_TICKS(5000));
    }

    // Animação de abertura: a garra desce e pega o ursinho
    for (uint32_t q = 0; q < QUADROS_ABERTURA; q++) {
        oled_limpar();
        tela_abertura(q);
        oled_atualizar();
        vTaskDelay(pdMS_TO_TICKS(params->quadro_ms));
    }

    uint32_t quadro = 0;
    dados_compartilhados_t copia;
    while (1) {
        xSemaphoreTake(semaforo_tela, pdMS_TO_TICKS(params->quadro_ms));
        copiar_sistema(&copia);
        telas_desenhar(&copia, quadro++);
        if (oled_atualizar() != ESP_OK) {
            printf("[task_display] Falha no I2C ao atualizar o display\n");
            vTaskDelay(pdMS_TO_TICKS(500));
        }
    }
}
