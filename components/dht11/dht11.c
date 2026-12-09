/*
 * dht11.c - protocolo de 1 fio do DHT11, implementado por software.
 *
 * 1) ESP32 puxa a linha para 0 por >= 18 ms (sinal de início) e solta.
 * 2) Sensor responde: 80 us em 0 e 80 us em 1.
 * 3) 40 bits: cada bit começa com ~50 us em 0; depois 26-28 us em 1 = bit 0, ~70 us em 1 = bit 1.
 * 4) Bytes: umidade int, umidade dec, temperatura int, temperatura dec, checksum.
 *
 * O pino trabalha em dreno aberto com o pull-up externo R1 (4k7).
 */
#include <stdbool.h>
#include <stdint.h>
#include "dht11.h"
#include "placa_pinos.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "rom/ets_sys.h"

static portMUX_TYPE s_dht_mux = portMUX_INITIALIZER_UNLOCKED;

// Espera a linha sair do nível 'nivel'. Retorna quanto tempo (us) ela ficou nele, ou -1 em timeout.
static int esperar_nivel_mudar(int nivel, int timeout_us){
    int64_t inicio = esp_timer_get_time();
    while (gpio_get_level(PINO_DHT11) == nivel) {
        if ((esp_timer_get_time() - inicio) > timeout_us) {
            return -1;
        }
    }
    return (int)(esp_timer_get_time() - inicio);
}

esp_err_t dht11_configurar(void){
    gpio_config_t dht_conf = {
        .pin_bit_mask = (1ULL << PINO_DHT11),
        .mode         = GPIO_MODE_INPUT_OUTPUT_OD,   // dreno aberto: escreve 0 ou solta a linha
        .pull_up_en   = GPIO_PULLUP_ENABLE,          // reforça o pull-up externo
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE
    };
    esp_err_t err = gpio_config(&dht_conf);
    gpio_set_level(PINO_DHT11, 1);   // linha solta (repouso em 1)
    return err;
}

esp_err_t dht11_ler(int *temperatura_c, int *umidade_pct){
    uint8_t dados[5] = {0};
    bool falhou = false;

    // Sinal de início: 20 ms em nível baixo (aqui pode bloquear a task, não precisa de precisão)
    gpio_set_level(PINO_DHT11, 0);
    vTaskDelay(pdMS_TO_TICKS(20));

    // A partir daqui o tempo é crítico (~5 ms): sem interrupções neste núcleo
    portENTER_CRITICAL(&s_dht_mux);
    gpio_set_level(PINO_DHT11, 1);
    ets_delay_us(30);

    // Resposta do sensor: 0 por ~80 us, depois 1 por ~80 us
    if (esperar_nivel_mudar(1, 60) < 0 ||
        esperar_nivel_mudar(0, 100) < 0 ||
        esperar_nivel_mudar(1, 100) < 0) {
        falhou = true;
    }

    for (int i = 0; i < 40 && !falhou; i++) {
        if (esperar_nivel_mudar(0, 80) < 0) {          // ~50 us em 0
            falhou = true;
            break;
        }
        int tempo_alto = esperar_nivel_mudar(1, 100);   // 26-28 us = 0 | ~70 us = 1
        if (tempo_alto < 0) {
            falhou = true;
            break;
        }
        dados[i / 8] <<= 1;
        if (tempo_alto > 40) {
            dados[i / 8] |= 1;
        }
    }
    portEXIT_CRITICAL(&s_dht_mux);

    if (falhou) {
        return ESP_ERR_TIMEOUT;
    }
    uint8_t soma = dados[0] + dados[1] + dados[2] + dados[3];
    if (soma != dados[4]) {
        return ESP_ERR_INVALID_CRC;
    }
    *umidade_pct   = dados[0];
    *temperatura_c = dados[2];
    return ESP_OK;
}
