// placa.c - configura todos os periféricos com struct (gpio_config_t, ledc, adc, uart)
// e tem uma função curta para cada ação (ligar LED, ler botão...). As tasks só chamam essas.
#include <stdio.h>
#include "placa.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/uart.h"
#include "esp_adc/adc_oneshot.h"
#include "dht11.h"
#include "oled.h"
#include "nvs_flash.h"

// ---------------- PWM (LEDC) da carga no J5 ----------------
#define PWM_MODO        LEDC_LOW_SPEED_MODE
#define PWM_TIMER       LEDC_TIMER_0
#define PWM_CANAL       LEDC_CHANNEL_0
#define PWM_RESOLUCAO   LEDC_TIMER_10_BIT
#define PWM_DUTY_MAX    1023

// ---------------- ADC do potenciômetro ----------------
#define POT_ADC_UNIDADE ADC_UNIT_1
#define POT_ADC_CANAL   ADC_CHANNEL_6       // GPIO34

// ---------------- UART2 no J4 ----------------
#define UART_EXT_PORTA  UART_NUM_2
#define UART_EXT_BUF_RX 512

static adc_oneshot_unit_handle_t adc1_handle = NULL;
static const gpio_num_t pinos_leds[LEDS_QTD] = { PINO_LED1, PINO_LED2, PINO_LED3 };

static void mostrar(const char *nome, esp_err_t resultado){
    printf("[placa] Configurando %-14s: %s\n", nome,
           resultado == ESP_OK ? "OK" : esp_err_to_name(resultado));
}

void configurar_perifericos(void)
{
    // Configuração dos LEDs como saída digital
    gpio_config_t led_conf = {
        .pin_bit_mask = (1ULL << PINO_LED1) |
                        (1ULL << PINO_LED2) |
                        (1ULL << PINO_LED3),
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE
    };
    mostrar("LEDs", gpio_config(&led_conf));
    apagar_todos_leds();

    // Buzzer ativo e relé: saídas digitais (os dois começam desligados)
    gpio_config_t saidas_conf = {
        .pin_bit_mask = (1ULL << PINO_BUZZER) |
                        (1ULL << PINO_RELE),
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE
    };
    mostrar("buzzer/rele", gpio_config(&saidas_conf));
    buzzer_definir(false);
    rele_definir(false);

    // botões e DIP: entrada com pull-up, sem interrupção (lidos por varredura na task_entradas)
    gpio_config_t btn_conf = {
        .pin_bit_mask = (1ULL << PINO_BOTAO1) |
                        (1ULL << PINO_BOTAO2) |
                        (1ULL << PINO_CHAVE),
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE
    };
    mostrar("botoes/DIP", gpio_config(&btn_conf));

    // PWM (LEDC) do motor no J5: 200 Hz, 10 bits
    ledc_timer_config_t ledc_timer = {
        .speed_mode      = PWM_MODO,
        .duty_resolution = PWM_RESOLUCAO,
        .timer_num       = PWM_TIMER,
        .freq_hz         = PWM_CARGA_FREQ_HZ,
        .clk_cfg         = LEDC_AUTO_CLK
    };
    esp_err_t err = ledc_timer_config(&ledc_timer);

    ledc_channel_config_t ledc_channel = {
        .speed_mode = PWM_MODO,
        .channel    = PWM_CANAL,
        .timer_sel  = PWM_TIMER,
        .intr_type  = LEDC_INTR_DISABLE,
        .gpio_num   = PINO_PWM_CARGA,
        .duty       = 0,                // motor começa parado
        .hpoint     = 0
    };
    if (err == ESP_OK) err = ledc_channel_config(&ledc_channel);
    mostrar("PWM J5", err);

    // ADC1 (ESP-IDF v5.5): potenciômetro no GPIO34
    adc_oneshot_unit_init_cfg_t init_config = {
        .unit_id  = POT_ADC_UNIDADE,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    err = adc_oneshot_new_unit(&init_config, &adc1_handle);

    adc_oneshot_chan_cfg_t chan_config = {
        .atten    = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    if (err == ESP_OK) err = adc_oneshot_config_channel(adc1_handle, POT_ADC_CANAL, &chan_config);
    mostrar("potenciometro", err);

    // UART2 no conector J4: 115200 8N1
    uart_config_t uart_conf = {
        .baud_rate  = UART_EXT_BAUDRATE,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    err = uart_driver_install(UART_EXT_PORTA, UART_EXT_BUF_RX, 0, 0, NULL, 0);
    if (err == ESP_OK) err = uart_param_config(UART_EXT_PORTA, &uart_conf);
    if (err == ESP_OK) err = uart_set_pin(UART_EXT_PORTA, PINO_UART_TX, PINO_UART_RX,
                                          UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    mostrar("UART J4", err);

    // DHT11 (dreno aberto) e barramento I2C do OLED: structs dentro dos drivers em components/
    mostrar("DHT11", dht11_configurar());
    mostrar("I2C (OLED)", i2c_placa_configurar());

    // NVS (memória flash não volátil): guarda os recordes mesmo com a placa desligada
    err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();          // partição cheia ou de outra versão: apaga e recomeça
        err = nvs_flash_init();
    }
    mostrar("NVS (recordes)", err);
}

// ---------------- saídas ----------------

void leds_definir(int indice, bool ligado)
{
    if (indice >= 0 && indice < LEDS_QTD) {
        gpio_set_level(pinos_leds[indice], ligado ? 1 : 0);   // LEDs da placa: ativo em nível alto
    }
}

void apagar_todos_leds(void)
{
    for (int i = 0; i < LEDS_QTD; i++) {
        leds_definir(i, false);
    }
}

void buzzer_definir(bool ligado) { gpio_set_level(PINO_BUZZER, ligado ? 1 : 0); }
void rele_definir(bool ligado)   { gpio_set_level(PINO_RELE, ligado ? 1 : 0); }

void motor_definir_pct(int duty_pct)
{
    if (duty_pct < 0)   duty_pct = 0;
    if (duty_pct > 100) duty_pct = 100;
    uint32_t duty = (uint32_t)(duty_pct * PWM_DUTY_MAX) / 100;
    ledc_set_duty(PWM_MODO, PWM_CANAL, duty);
    ledc_update_duty(PWM_MODO, PWM_CANAL);
}

// ---------------- entradas ----------------

bool botao1_pressionado(void) { return gpio_get_level(PINO_BOTAO1) == 0; }
bool botao2_pressionado(void) { return gpio_get_level(PINO_BOTAO2) == 0; }
bool chave_dip_ligada(void)   { return gpio_get_level(PINO_CHAVE)  == 0; }

esp_err_t pot_ler_bruto(int *valor)
{
    return adc_oneshot_read(adc1_handle, POT_ADC_CANAL, valor);
}

// ---------------- UART J4 ----------------

int uart_ext_enviar(const char *dados, size_t tamanho)
{
    return uart_write_bytes(UART_EXT_PORTA, dados, tamanho);
}

int uart_ext_receber(char *buffer, size_t tamanho_max, int timeout_ms)
{
    return uart_read_bytes(UART_EXT_PORTA, buffer, tamanho_max, pdMS_TO_TICKS(timeout_ms));
}
