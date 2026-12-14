/*
 * placa.h - acesso ao hardware da placa GRUSEMB (placa do Gabriel)
 *
 * Mesmo placa.c usado no bebedouro e na cafeteira: TODOS os periféricos da placa.
 * A configuração é feita como nos slides da aula U2.4 (Exemplo 5): uma função
 * configurar_perifericos() que preenche as structs do ESP-IDF (gpio_config_t,
 * ledc_timer_config_t, ledc_channel_config_t, adc_oneshot_*_cfg_t, uart_config_t)
 * e chama a função de configuração de cada uma.
 *
 * Os números dos GPIOs ficam em components/placa_pinos/include/placa_pinos.h.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "placa_pinos.h"

#define LEDS_QTD            3
#define PWM_CARGA_FREQ_HZ   200     // PC817 é lento: frequência baixa protege o MOSFET
#define UART_EXT_BAUDRATE   115200

// Configura todos os periféricos. Imprime OK/erro de cada um no monitor serial.
void configurar_perifericos(void);

// Saídas
void leds_definir(int indice, bool ligado);     // índice 0, 1 ou 2 (LED1, LED2, LED3)
void apagar_todos_leds(void);
void buzzer_definir(bool ligado);                // buzzer ATIVO: nível alto = som
void rele_definir(bool ligado);                  // relé K1 = eletroímã/solenoide da garra
void motor_definir_pct(int duty_pct);            // PWM no J5 = motor do carrinho/guincho, 0..100 %

// Entradas (todas com pull-up: apertado/ligado = nível 0)
bool botao1_pressionado(void);                   // BT1 = ficha / troca eixo
bool botao2_pressionado(void);                   // BT2 = dificuldade / desce a garra
bool chave_dip_ligada(void);                     // DIP = liga/desliga geral
esp_err_t pot_ler_bruto(int *valor);             // ADC1 canal 6, 0..4095

// UART2 no conector J4
int  uart_ext_enviar(const char *dados, size_t tamanho);
int  uart_ext_receber(char *buffer, size_t tamanho_max, int timeout_ms);
