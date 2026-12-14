/*
 * config_pelucia.h - todos os números da máquina de pelúcia em um lugar só.
 *
 * Jogo baseado no projeto "maquinaPelucia" do Lucas (superloop com 2 botões, 3 LEDs,
 * potenciômetro e buzzer): alvo sorteado, POT move a garra no eixo escolhido,
 * BT1 troca o eixo, BT2 desce a garra, margem de acerto pela dificuldade e LED "radar".
 * Aqui o jogo ganhou a placa inteira: OLED, DHT11, relé, PWM, chave DIP, UART e NVS.
 */
#pragma once

// ---------------- LEDs (cor de cada LED da placa) ----------------
// LED1 = GPIO26, LED2 = GPIO27, LED3 = GPIO14. Se a ordem das cores na sua placa
// for outra, troque só estes índices.
#define LED_VERMELHO              0      // eixo X / dificuldade DIFÍCIL / garra em descanso
#define LED_VERDE                 1      // RADAR / dificuldade FÁCIL
#define LED_AZUL                  2      // eixo Y / dificuldade NORMAL

// ---------------- campo de jogo ----------------
// Coordenadas lógicas de 0 a 100 nos dois eixos (iguais ao projeto original).
#define CAMPO_MIN                 6      // pelúcias nunca nascem coladas na parede
#define CAMPO_MAX                 94
#define PELUCIAS_MAX              4
#define PELUCIAS_DISTANCIA_MIN    18     // distância mínima entre duas pelúcias sorteadas

// ---------------- partida ----------------
// Original: 60 s. Fácil e normal mostram as pelúcias no OLED: 30 s bastam.
// No difícil elas ficam escondidas e só o LED radar guia: mais tempo.
#define TEMPO_PARTIDA_FACIL_S     30
#define TEMPO_PARTIDA_NORMAL_S    30
#define TEMPO_PARTIDA_DIFICIL_S   45
#define TEMPO_TIC_FINAL_S         10     // últimos 10 s: um bipe por segundo

// ---------------- motor do carrinho (PWM no J5) ----------------
// O POT funciona como o JOYSTICK de uma máquina de verdade (modo VELOCIDADE):
//   POT no meio (50 % +- JOY_ZONA_MORTA)  -> garra parada
//   girou para cima de 60 %               -> anda para frente (+), mais giro = mais rápido
//   girou para baixo de 40 %              -> anda para trás (-)
// Assim, trocar de eixo não faz a garra pular e não há posição para "encontrar".
// O PWM do J5 é proporcional à velocidade em que o carrinho está andando.
#define JOY_ZONA_MORTA            10     // +-10 % em volta do meio = parada
#define GARRA_VELOCIDADE_MIN      6.0f   // logo fora da zona morta (ajuste fino)
#define GARRA_VELOCIDADE_MAX      40.0f  // POT no fim do curso (unidades do campo por s)
#define MOTOR_PCT_MIN_ANDANDO     35     // abaixo disso um motor DC real nem sai do lugar
#define MOTOR_PCT_GUINCHO         70     // descendo / subindo a garra
#define MOTOR_PCT_LEVANDO         55     // levando até a saída de prêmios
#define MOTOR_RAMPA_PCT_POR_PASSO 10     // partida suave: 0 -> 100 % em 10 passos de 20 ms

// ---------------- sequência da garra (milissegundos) ----------------
#define FASE_DESCENDO_MS          1400
#define FASE_FECHANDO_MS          600    // relé liga aqui (eletroímã/solenoide da garra)
#define FASE_SUBINDO_MS           1400
#define FASE_LEVANDO_MS           1100
#define FASE_SOLTANDO_MS          600    // relé desliga aqui
#define REVELACAO_MS              2500   // depois da garra: mostra onde as pelúcias estavam
#define RESULTADO_MS              6500   // revelação + resultado, antes de voltar ao standby

// ---------------- dificuldade ----------------
// margem   = distância máxima (unidades) entre a garra e a pelúcia para pegar FIRME
// raspão   = até 2x a margem: a garra pega, mas pode escorregar
// pelúcias = quantas são sorteadas. No FÁCIL e no NORMAL aparecem no OLED (distância em
//            linha reta, o círculo da tela). No DIFÍCIL há UMA pelúcia escondida e o LED
//            verde vira RADAR do eixo que está sendo movido, como no projeto original;
//            para pegar, os DOIS eixos precisam estar dentro da margem.
#define MARGEM_FACIL              9
#define MARGEM_NORMAL             6
#define MARGEM_DIFICIL            5      // por eixo
#define PELUCIAS_FACIL            4
#define PELUCIAS_NORMAL           3
#define PELUCIAS_DIFICIL          1      // a "pelúcia secreta" do original
#define ESCORREGA_FIRME_FACIL     0      // chance (%) de escorregar com pegada firme
#define ESCORREGA_FIRME_NORMAL    15
#define ESCORREGA_FIRME_DIFICIL   30
#define ESCORREGA_RASPAO_FACIL    50     // chance (%) de escorregar pegando de raspão
#define ESCORREGA_RASPAO_NORMAL   65
#define ESCORREGA_RASPAO_DIFICIL  80

// ---------------- pontuação ----------------
#define PONTOS_POR_NIVEL          100    // prêmio: 100 (fácil), 200 (normal), 300 (difícil)
#define PONTOS_POR_SEGUNDO        5      // + 5 por segundo que sobrou no relógio

// ---------------- DHT11: sopro = GARRA TURBO ----------------
// O ar que sai do pulmão é quente (~34 °C) e quase saturado de vapor. Três sinais de
// sopro (basta um):
//   1) SUBIDA RÁPIDA: a umidade sobe SOPRO_SUBIDA_UR pontos de uma leitura para a outra
//      (não depende de quanto a umidade já está: funciona até em sala úmida);
//   2) CALOR: a temperatura passa SOPRO_SUBIDA_C acima da média lenta;
//   3) NÍVEL: a umidade passa o limiar acima da média lenta (a "base"). O limiar
//      diminui quando a base está alta, porque o DHT11 só mede até ~90 % UR.
// Na partida, o sopro vira TURBO (margem x1,5 e não escorrega pegando firme; de
// raspão a chance cai para ESCORREGA_TURBO_RASPAO).
#define SOPRO_LIMIAR_UR           8      // pontos de umidade acima da base (sala seca)
#define SOPRO_LIMIAR_MIN_UR       3      // limiar mínimo (sala muito úmida)
#define SOPRO_SUBIDA_UR           3      // subida entre duas leituras seguidas (1 s)
#define SOPRO_SUBIDA_C            2      // °C acima da média lenta da temperatura
#define DHT_UR_MAX                90     // fim da faixa de medida do DHT11 (datasheet)
#define SOPRO_FIM_FRACAO          0.5f   // histerese: o sopro só termina abaixo de 50 %
#define SOPRO_BASE_ALFA           0.10f  // média móvel exponencial da base (sem sopro)
#define SOPRO_RECALIBRA_S         40     // sopro "eterno" (ambiente mudou): base = leitura
#define TURBO_MARGEM_X10          15     // margem x1,5
#define ESCORREGA_TURBO_RASPAO    25
#define DHT_PERIODO_MS            1000   // o DHT11 não aceita leitura mais rápida que 1 s

// ---------------- limite de uso da garra (relé K1) ----------------
// Um eletroímã/solenoide não foi feito para ficar ligado o tempo todo. A task_atuadores
// conta quanto tempo a garra ficou FECHADA numa JANELA DESLIZANTE de 60 s (60 "baldes"
// de 1 s). Passou de LIMITE, a máquina entra em DESCANSO e recusa fichas; volta quando
// o uso cai para LIBERA (sobra espaço para mais uma jogada, que fecha a garra ~3,1 s).
// Na prática: 3 jogadas rápidas seguidas pedem uma pausa.
#define USO_JANELA_S              60
#define USO_LIMITE_MS             9000   // no máximo 9 s de garra fechada por minuto
#define USO_LIBERA_MS             6500   // histerese: só libera abaixo disso
#define TEMP_PADRAO_C             25     // usada enquanto o DHT11 não respondeu

// ---------------- botões e potenciômetro ----------------
#define DEBOUNCE_MS               40
#define BOTAO_LONGO_MS            1500   // BT1 segurado no standby: MODO TESTE
#define TESTE_VOLTA_MS            30000  // MODO TESTE sem botão por 30 s: volta ao standby
#define TESTE_PASSO_MS            600    // duração de cada saída no teste das saídas
#define POT_ESCALA                4096
#define AMOSTRAS_ADC              16     // média de 16 leituras sem a maior e a menor

// ---------------- conferências em tempo de compilação ----------------
_Static_assert(LED_VERMELHO != LED_VERDE && LED_VERDE != LED_AZUL && LED_AZUL != LED_VERMELHO,
               "cada cor precisa de um LED");
_Static_assert(PELUCIAS_FACIL <= PELUCIAS_MAX && PELUCIAS_NORMAL <= PELUCIAS_MAX,
               "aumente PELUCIAS_MAX");
_Static_assert(USO_LIBERA_MS < USO_LIMITE_MS, "histerese do limite de uso invertida");
_Static_assert(AMOSTRAS_ADC > 2, "a media descarta 2 amostras");
