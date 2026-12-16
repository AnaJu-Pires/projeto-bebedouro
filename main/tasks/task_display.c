// task_display - desenha as telas no OLED (I2C). Prioridade baixa e no núcleo 0.
// Espera o semaforo_tela até 80 ms: se o jogo avisar, redesenha na hora; senão, por tempo.
// Desenha a partir de uma cópia da struct, para não segurar o mutex durante o I2C (~25 ms).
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

// procura o OLED no I2C (0x3C, ou 0x3D em alguns módulos)
static bool achar_oled(uint8_t endereco_preferido)
{
    uint8_t achados[8];
    int n = i2c_placa_escanear(achados, sizeof(achados));
    printf("[task_display] Barramento I2C (SDA 21 / SCL 22): %d resposta(s)\n", n);

    const uint8_t candidatos[] = { endereco_preferido, 0x3D };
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

    // primeiros 30 quadros = animação de abertura, depois as telas do jogo
    dados_compartilhados_t copia;
    uint32_t falhas_i2c = 0;
    for (uint32_t quadro = 0; ; quadro++) {
        oled_limpar();
        if (quadro < QUADROS_ABERTURA) {
            tela_abertura(quadro);
            vTaskDelay(pdMS_TO_TICKS(params->quadro_ms));
        } else {
            xSemaphoreTake(semaforo_tela, pdMS_TO_TICKS(params->quadro_ms));   // acorda no aviso ou no tempo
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
