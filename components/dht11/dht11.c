/*
 * dht11.c - driver do sensor DHT11, implementado a partir do DATASHEET
 *
 * O ESP-IDF não tem driver pronto para o DHT11, então o protocolo de 1 fio foi feito
 * por software (bit-bang), medindo a largura dos pulsos:
 *   1) o ESP32 puxa a linha para 0 por >= 18 ms (sinal de início) e solta;
 *   2) o sensor responde: ~80 us em 0 e ~80 us em 1;
 *   3) vêm 40 bits: cada bit começa com ~50 us em 0; depois, o tempo em 1 diz o valor:
 *      26-28 us = bit 0, ~70 us = bit 1;
 *   4) 5 bytes: umidade, decimal da umidade, temperatura, decimal da temperatura e
 *      checksum (soma dos 4 primeiros).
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

// "Trava" da seção crítica. No ESP32 (2 núcleos) ela é um spinlock: enquanto está
// pega, este núcleo não atende interrupções nem troca de task.
static portMUX_TYPE s_dht_mux = portMUX_INITIALIZER_UNLOCKED;

// Fica olhando o pino enquanto ele estiver em "nivel" e devolve QUANTO TEMPO (us)
// ficou nele. Se passar de timeout_us, devolve -1 (o sensor não respondeu).
static int esperar_nivel_mudar(int nivel, int timeout_us){
    int64_t inicio = esp_timer_get_time();
    while (gpio_get_level(PINO_DHT11) == nivel) {
        if ((esp_timer_get_time() - inicio) > timeout_us) {
            return -1;
        }
    }
    return (int)(esp_timer_get_time() - inicio);
}

// Configura o pino 25 em DRENO ABERTO: o ESP32 só puxa para 0 ou solta a linha, e quem
// leva a 1 é o pull-up. Assim o mesmo fio serve para falar e para ouvir.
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

// Faz uma leitura completa. Devolve ESP_OK, ESP_ERR_TIMEOUT (sensor não respondeu)
// ou ESP_ERR_INVALID_CRC (checksum errado: algum bit chegou trocado).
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

    // Lê os 40 bits. i / 8 diz em qual dos 5 bytes o bit entra; "<<= 1" abre espaço
    // e "|= 1" coloca o 1 quando o pulso em nível alto passou de 40 us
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
    // Fim da parte crítica: interrupções e trocas de task voltam ao normal
    portEXIT_CRITICAL(&s_dht_mux);

    if (falhou) {
        return ESP_ERR_TIMEOUT;
    }
    // confere o checksum: o 5º byte tem que ser a soma dos 4 primeiros
    uint8_t soma = dados[0] + dados[1] + dados[2] + dados[3];
    if (soma != dados[4]) {
        return ESP_ERR_INVALID_CRC;
    }
    // Byte 0 = umidade, byte 2 = temperatura (os decimais do DHT11 são sempre zero)
    *umidade_pct   = dados[0];
    *temperatura_c = dados[2];
    return ESP_OK;
}
