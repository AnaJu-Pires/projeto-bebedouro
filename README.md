# Máquina de pelúcia com FreeRTOS (placa GRUSEMB)

Jogo de máquina de garra para a placa do projeto PCB de Sistemas Embarcados
(ESP32 DevKit 38 pinos, ESP-IDF v5.5.x). É baseado no projeto `maquinaPelucia`
do Lucas, que era um superloop com 2 botões, 3 LEDs, um potenciômetro e um buzzer.
Aqui ele foi reescrito com **7 tasks do FreeRTOS agrupadas por funcionalidade** e usa
**todos os periféricos da placa do Gabriel**.

| Periférico | GPIO | Papel no jogo |
|---|---|---|
| BT1 (SW1) | 23 | ficha / troca o eixo X-Y / segurado = MODO TESTE |
| BT2 (SW2) | 18 | dificuldade / desce a garra |
| Chave DIP (SW3) | 4 | liga/desliga a máquina |
| Potenciômetro (RV1) | 34 (ADC1_CH6) | **joystick**: meio = parada, girar = anda (mais giro = mais rápido) |
| LED1/LED2/LED3 | 26/27/14 | eixo X e eixo Y; verde = turbo (fácil/normal) ou **radar** (difícil, pelúcias escondidas); cor da dificuldade |
| Buzzer ativo | 13 | partituras de bipes (cronômetro, prêmio, etc.) |
| Relé K1 | 19 | eletroímã/solenoide que fecha a garra (no máximo 9 s por minuto) |
| PWM no J5 | 32 | motor do carrinho e do guincho (com rampa); ligue um motorzinho ou LED no J5 para ver |
| DHT11 | 25 | **soprar no sensor = GARRA TURBO** + temperatura e umidade ambiente |
| OLED SSD1306 (I2C) | 21/22 | campo visto de cima, animação da garra, placar |
| UART2 no J4 | 17/16 | comandos (`FICHA`, `GARRA`, `SOPRO`...) e telemetria CSV |
| NVS (flash) | - | recorde, partidas e prêmios continuam salvos depois de desligar |

A explicação completa (tasks, estados, regras, DHT11, limite de uso, MODO TESTE, roteiro de
demonstração) está em [EXPLICACAO_PROJETO.md](EXPLICACAO_PROJETO.md).
Para estudar e apresentar (passo a passo, RTOS com trechos do código e 49 perguntas com resposta): [GUIA_DE_ESTUDO.md](GUIA_DE_ESTUDO.md).
As telas do OLED estão em [docs/telas_oled.png](docs/telas_oled.png).

## Compilar e gravar

```bash
. $HOME/esp/esp-idf/export.sh
idf.py set-target esp32
idf.py build
idf.py -p COMx flash monitor
```

O ESP32 é alimentado só pelo USB. O relé (12 V), o buzzer (5 V) e a saída J5 precisam
da fonte no J1 (15 a 25 V). Para tudo funcionar, ligue **USB e fonte juntos**; só com o
USB o jogo inteiro roda, mas sem relé, som e motor.
