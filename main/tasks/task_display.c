/*
 * task_display - grupo INTERFACE: OLED SSD1306 128x64 no I2C (SDA 21 / SCL 22, 0x3C)
 *
 * Primeiro procura o OLED no I2C. Depois, ~12 quadros por segundo: espera o semaforo_tela por até params->quadro_ms.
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
#define TENTAR_DE_NOVO_MS 5000

// Procura o OLED: lista o que respondeu no I2C e tenta os dois endereços do SSD1306
static bool achar_oled(uint8_t endereco_preferido)
{
    uint8_t achados[8];
    int n = i2c_placa_escanear(achados, sizeof(achados));
    printf("[task_display] Barramento I2C (SDA 21 / SCL 22): %d resposta(s)\n", n);

    const uint8_t candidatos[] = { endereco_preferido, 0x3D };   // alguns módulos vêm em 0x3D
    for (size_t i = 0; i < sizeof(candidatos); i++) {
        if (oled_configurar(candidatos[i]) == ESP_OK) {
            printf("[task_display] OLED em 0x%02X\n", candidatos[i]);
            return true;
        }
    }
    return false;
}

void task_display(void *pvParameters)
{
    params_display_t *params = (params_display_t *)pvParameters;
    while (!achar_oled(params->endereco_i2c)) {
        printf("[task_display] OLED sem resposta; nova tentativa em %d s\n", TENTAR_DE_NOVO_MS / 1000);
        vTaskDelay(pdMS_TO_TICKS(TENTAR_DE_NOVO_MS));
    }

    // Um laço só: os primeiros quadros são a abertura (ficha caindo), depois o jogo.
    // Na abertura o semáforo é ignorado; depois, um "Give" da task_jogo adianta o quadro.
    dados_compartilhados_t copia;
    uint32_t falhas_i2c = 0;
    for (uint32_t quadro = 0; ; quadro++) {
        oled_limpar();
        if (quadro < QUADROS_ABERTURA) {
            tela_abertura(quadro);
            vTaskDelay(pdMS_TO_TICKS(params->quadro_ms));
        } else {
            xSemaphoreTake(semaforo_tela, pdMS_TO_TICKS(params->quadro_ms));
            copiar_sistema(&copia);
            telas_desenhar(&copia, quadro - QUADROS_ABERTURA);
        }
        if (oled_atualizar() == ESP_OK) continue;
        if (++falhas_i2c % 20 == 1) {                 // não enche o monitor de mensagens
            printf("[task_display] Erro no I2C (falhas: %lu)\n", (unsigned long)falhas_i2c);
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}
