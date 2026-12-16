// dht11.c - driver do DHT11 feito por nós (o ESP-IDF não tem um pronto).
// Protocolo de 1 fio: puxo a linha 20 ms para 0, o sensor responde e manda 40 bits.
// Bit 0 = ~27 us em 1, bit 1 = ~70 us em 1. O 5º byte é o checksum.
#include <stdbool.h>
#include <stdint.h>
#include "dht11.h"
#include "placa_pinos.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "rom/ets_sys.h"

static portMUX_TYPE s_dht_mux = portMUX_INITIALIZER_UNLOCKED;

// espera a linha mudar e devolve quanto tempo (us) ficou no nível (-1 = sensor não respondeu)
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

    // início: 20 ms em 0 (aqui não precisa de precisão, pode usar vTaskDelay)
    gpio_set_level(PINO_DHT11, 0);
    vTaskDelay(pdMS_TO_TICKS(20));

    // daqui pra frente conta microssegundos: seção crítica (~5 ms) para nada interromper
    portENTER_CRITICAL(&s_dht_mux);
    gpio_set_level(PINO_DHT11, 1);
    ets_delay_us(30);

    // sensor responde: ~80 us em 0 e ~80 us em 1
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
    // confere o checksum: o 5º byte tem que ser a soma dos 4 primeiros
    uint8_t soma = dados[0] + dados[1] + dados[2] + dados[3];
    if (soma != dados[4]) {
        return ESP_ERR_INVALID_CRC;
    }
    *umidade_pct   = dados[0];
    *temperatura_c = dados[2];
    return ESP_OK;
}
