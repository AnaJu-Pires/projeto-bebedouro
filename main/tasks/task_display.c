/*
 * task_display - INTERFACE: telas no OLED SSD1306 128x64 (I2C, SDA 21 / SCL 22)
 *
 * Prioridade 1, núcleo 0 (o I2C leva ~25 ms por quadro e não pode atrasar o jogo).
 *
 * Funcionamento:
 *   - procura o OLED no barramento I2C (endereço 0x3C, ou 0x3D);
 *   - mostra 30 quadros de animação de abertura;
 *   - depois, em laço: espera o semaforo_tela por até 80 ms. Se a task_jogo deu o
 *     semáforo (algo mudou), acorda na hora; senão acorda pelo tempo, para as
 *     animações continuarem. Copia a struct (copiar_sistema) e desenha a tela do estado.
 * O desenho usa a CÓPIA, então o mutex fica preso só alguns microssegundos.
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

// Procura o OLED: mostra quantos dispositivos responderam no I2C e tenta configurar
// o display no endereço padrão (0x3C) e, se não der, no 0x3D (alguns módulos vêm assim)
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

// Corpo da task
void task_display(void *pvParameters)
{
    params_display_t *params = (params_display_t *)pvParameters;
    // Sem OLED, tenta de novo a cada 5 s (o resto da placa funciona sem a tela)
    while (!achar_oled(params->endereco_i2c)) {
        printf("[task_display] OLED sem resposta; nova tentativa em %d s\n", TENTAR_DE_NOVO_MS / 1000);
        vTaskDelay(pdMS_TO_TICKS(TENTAR_DE_NOVO_MS));
    }

    // Laço infinito contando quadros: os 30 primeiros são a abertura, depois as telas do jogo.
    // oled_limpar apaga a imagem na memória; oled_atualizar envia a imagem pelo I2C.
    dados_compartilhados_t copia;
    uint32_t falhas_i2c = 0;
    for (uint32_t quadro = 0; ; quadro++) {
        oled_limpar();
        if (quadro < QUADROS_ABERTURA) {
            tela_abertura(quadro);
            vTaskDelay(pdMS_TO_TICKS(params->quadro_ms));
        } else {
            // Espera o SEMÁFORO por até 80 ms: acorda no aviso do jogo ou pelo tempo
            xSemaphoreTake(semaforo_tela, pdMS_TO_TICKS(params->quadro_ms));
            // Copia a struct e desenha a tela do estado atual (telas.c)
            copiar_sistema(&copia);
            telas_desenhar(&copia, quadro - QUADROS_ABERTURA);
        }
        // Envia o quadro pelo I2C; se falhar, avisa de vez em quando e espera 200 ms
        if (oled_atualizar() == ESP_OK) continue;
        if (++falhas_i2c % 20 == 1) {                 // não enche o monitor de mensagens
            printf("[task_display] Erro no I2C (falhas: %lu)\n", (unsigned long)falhas_i2c);
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}
