/*
 * placa_pinos.h
 *
 * Mapa de pinos da placa do projeto PCB do Gabriel (GRUSEMB_Projeto_PCB).
 * Tirado das redes do arquivo GRUSEMB_Projeto_PCB.kicad_pcb (footprint ESP32/38PINS1).
 *
 * Se algum pino mudar na placa, altere SOMENTE este arquivo.
 */
#pragma once

#include "driver/gpio.h"

// ---------------- Saídas digitais ----------------
#define PINO_LED1           GPIO_NUM_26   // rede /LED1 -> R3 220R -> D2 (ativo em nível alto)
#define PINO_LED2           GPIO_NUM_27   // rede /LED2 -> R4 220R -> D3
#define PINO_LED3           GPIO_NUM_14   // rede /LED3 -> R5 220R -> D4
#define PINO_BUZZER         GPIO_NUM_13   // rede /BUZZER -> R6 1k -> Q2 BC337 -> BZ1 (buzzer ATIVO 5 V)
#define PINO_RELE           GPIO_NUM_19   // rede /RELE -> R10 330R -> U6 PC817 -> Q3 BC337 -> bobina K1
#define PINO_PWM_CARGA      GPIO_NUM_32   // rede /PWM -> R7 330R -> U1 PC817 -> Q1 MOSFET -> carga no J5

// ---------------- Entradas digitais ----------------
// Todas com pull-up externo de 10k para 3,3 V e fechando para GND (pressionado/ligado = 0)
#define PINO_BOTAO1         GPIO_NUM_23   // rede /BT1 -> SW1 (pull-up R14)
#define PINO_BOTAO2         GPIO_NUM_18   // rede /BT2 -> SW2 (pull-up R15)
#define PINO_CHAVE          GPIO_NUM_4    // rede /CHAVE -> SW3 chave DIP (pull-up R16)

// ---------------- Analógica ----------------
#define PINO_POT            GPIO_NUM_34   // rede /POT -> cursor do RV1 (ADC1, canal 6). Só entrada.

// ---------------- Sensor DHT11 ----------------
#define PINO_DHT11          GPIO_NUM_25   // rede /DHT11 -> U2 DATA (pull-up R1 4k7)

// ---------------- Barramento I2C (OLED U3 + conectores J2 e J3) ----------------
#define PINO_I2C_SDA        GPIO_NUM_21   // rede /SDA (pull-up R13 4k7)
#define PINO_I2C_SCL        GPIO_NUM_22   // rede /SCL (pull-up R2 4k7)

// ---------------- UART externa (conector J4 "USART") ----------------
// J4: pino 1 = +5V, pino 2 = GND, pino 3 = TX, pino 4 = RX
#define PINO_UART_TX        GPIO_NUM_17   // rede /TX -> J4 pino 3
#define PINO_UART_RX        GPIO_NUM_16   // rede /RX -> J4 pino 4
