/* dht11.h - driver do sensor de temperatura e umidade DHT11 (U2) */
#pragma once

#include "esp_err.h"

esp_err_t dht11_configurar(void);

// Faz uma leitura completa (~25 ms). Não chamar com intervalo menor que 1 s.
// Retorna ESP_OK, ESP_ERR_TIMEOUT (sensor não respondeu) ou ESP_ERR_INVALID_CRC (checksum errado).
esp_err_t dht11_ler(int *temperatura_c, int *umidade_pct);
