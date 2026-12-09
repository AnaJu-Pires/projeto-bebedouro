/*
 * config_bebedouro.h - todos os números do bebedouro em um lugar só.
 *
 * O funcionamento segue o purificador da Nathalie (github.com/xgeilahtan/purificador-agua):
 *   BT1 = água natural, BT2 = água gelada (clicar de novo para), POT = vazão 0..100 %,
 *   bipe de 100 ms a cada clique e LED de fluxo piscando mais rápido quanto maior a vazão.
 * Os valores novos (refrigeração, tempo máximo, etc.) usam os periféricos extras da placa.
 */
#pragma once

// ---------------- LEDs (cor de cada LED da placa) ----------------
// LED1 = GPIO26, LED2 = GPIO27, LED3 = GPIO14. Se a ordem das cores na sua placa
// for outra, troque só estes índices.
#define LED_VERMELHO         0      // refrigeração (relé) ligada
#define LED_VERDE            1      // água NATURAL
#define LED_AZUL             2      // água GELADA

// ---------------- vazão (igual ao projeto da Nathalie) ----------------
#define VAZAO_MEIO_PERIODO_MAX_MS  500   // vazão 1 %: LED pisca devagar
#define VAZAO_MEIO_PERIODO_MIN_MS  80    // vazão 100 %: LED pisca rápido
#define VAZAO_MINIMA_PCT           1     // abaixo disso a válvula fica fechada

// ---------------- copo ----------------
// O copo enche conforme a água que a válvula deixa passar (PWM do J5): quanto MAIOR a
// vazão, MAIS RÁPIDO ele enche. Com 20 ml/s a 100 %: copo cheio em 10 s; a 50 %, em 20 s.
#define COPO_ML                    200     // para sozinho quando o copo enche
#define VAZAO_MAX_ML_POR_S         20.0f   // ml por segundo com o PWM em 100 %

// ---------------- segurança ----------------
// Com vazão muito baixa o copo demora a encher; este limite garante que a válvula
// nunca fica aberta mais que 60 s seguidos (trocar de água NÃO zera esta conta).
#define TEMPO_MAX_SERVINDO_S       60

// ---------------- refrigeração (relé K1 = compressor / pastilha) ----------------
// A placa não tem sensor dentro do reservatório, então a temperatura da água gelada é
// ESTIMADA por um modelo térmico que parte da temperatura ambiente medida pelo DHT11:
//   dT/dt = -RESFRIA*rele  +  PERDA*(T_amb - T)  +  MISTURA*vazao
// Os tempos foram acelerados para a demonstração (um bebedouro real leva ~1 h).
#define GELADA_ALVO_C              6.0f  // desliga o relé ao chegar aqui
#define GELADA_HISTERESE_C         3.0f  // religa acima de alvo + histerese (9 °C)
#define RESFRIA_C_POR_S            0.40f // relé ligado: ~50 s de 26 °C até 6 °C
#define PERDA_POR_S                0.004f// troca de calor com o ambiente (lei de Newton)
#define MISTURA_C_POR_S            0.06f // água natural entrando no lugar da gelada (por 100 % de vazão)
#define RELE_MIN_DESLIGADO_MS      10000 // proteção do compressor: espera 10 s antes de religar
#define TEMP_PADRAO_C              25    // usada se o DHT11 ainda não respondeu

// ---------------- botões e chave ----------------
#define DEBOUNCE_MS                40
#define BOTAO_LONGO_MS             1500  // BT1 segurado: troca a página de informações
#define PAGINA_VOLTA_MS            20000 // páginas voltam sozinhas para a tela principal

// ---------------- potenciômetro ----------------
#define POT_ESCALA                 4096
#define AMOSTRAS_ADC               16    // média de 16 leituras sem a maior e a menor

// ---------------- conferências em tempo de compilação ----------------
_Static_assert(VAZAO_MEIO_PERIODO_MAX_MS > VAZAO_MEIO_PERIODO_MIN_MS, "faixa de pisca invertida");
_Static_assert(AMOSTRAS_ADC > 2, "a media descarta 2 amostras");
_Static_assert(LED_VERMELHO != LED_VERDE && LED_VERDE != LED_AZUL && LED_AZUL != LED_VERMELHO,
               "cada cor precisa de um LED");
