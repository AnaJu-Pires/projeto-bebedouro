# Bebedouro (purificador de água) com FreeRTOS na placa GRUSEMB

Aplicação com RTOS rodando na placa fabricada (placa do Gabriel) para Sistemas Embarcados.

O firmware transforma a placa num bebedouro/purificador de água com saída **natural** e
**gelada**. A base é o projeto `purificador-agua` da Nathalie
(github.com/xgeilahtan/purificador-agua): o funcionamento é o mesmo (BT1 natural, BT2 gelada,
POT regula a vazão, bipe a cada clique, LED piscando no ritmo da vazão), agora reescrito em
FreeRTOS com **uma task por periférico** e usando **todos** os periféricos da placa nova.

- **Plataforma:** ESP32 DevKit 38 pinos (ESP32-WROOM-32), ESP-IDF v5.5.6, FreeRTOS
- **Estilo de código:** o do Exemplo 5 da aula U2.4 (prof. Rogério Dantas): periféricos
  configurados por struct numa função `configurar_perifericos()`, parâmetros das tasks em
  structs `params_xxx_t` passados pelo `pvParameters`, handles `TaskHandle_t` guardados e
  usados na rotina de desligamento, estrutura compartilhada protegida por mutex
- **Telas do OLED:** `docs/telas_oled.png` (geradas a partir do próprio código de desenho)
- **Guia de estudo:** `GUIA_DE_ESTUDO.md` (passo a passo do uso, RTOS em detalhe e perguntas do professor)

---

## 1. A placa: o que tem e para que o bebedouro usa

| Bloco da placa | GPIO | Papel no bebedouro |
|---|---|---|
| LED1 vermelho | 26 | Refrigeração ligada (relé K1 energizado) |
| LED2 verde | 27 | Água **natural** saindo (pisca no ritmo da vazão) |
| LED3 azul | 14 | Água **gelada** saindo (pisca no ritmo da vazão) |
| Buzzer ativo 5 V (BZ1 + Q2) | 13 | Bipe de 100 ms a cada clique (igual ao original), sons de ligar, desligar, parar, tempo máximo e "água gelada pronta" |
| Relé K1 (PC817 U6 + Q3) | 19 | **Refrigeração** do reservatório de água gelada (compressor/pastilha), com termostato |
| PWM de potência (PC817 U1 + MOSFET, borne J5) | 32 | **Válvula/bomba** de água: duty = vazão do POT |
| Botão BT1 (SW1) | 23 | Água **natural** (clicar de novo para). Segurado 1,5 s: páginas de informação |
| Botão BT2 (SW2) | 18 | Água **gelada** (clicar de novo para) |
| Chave DIP (SW3) | 4 | **Liga/desliga geral**: OFF corta tudo e suspende as tasks de atuação |
| Potenciômetro RV1 | 34 (ADC1 canal 6) | Vazão de 0 a 100 % |
| Sensor DHT11 (U2) | 25 | Temperatura ambiente = temperatura da **água natural**, e umidade |
| OLED 0,96" SSD1306 | SDA 21 / SCL 22 (0x3C) | Telas com carinhas, copo enchendo, temperaturas, vazão |
| UART externa (J4) | TX 17 / RX 16 | Telemetria CSV e comandos de texto (115200 8N1) |

**Alimentação:** pelo USB funcionam LEDs, botões, DIP, POT, DHT11, OLED e UART.
**Buzzer, relé e PWM só funcionam com a fonte de bancada** (eles ficam do lado de 12–18 V da
placa, atrás dos optoacopladores).

---

## 2. O que veio do projeto da Nathalie e o que mudou

| No `purificador-agua` (Nathalie) | Agora |
|---|---|
| Tudo num `while(1)` no `app_main`, com `delay_ms(15)` | 11 tasks FreeRTOS com prioridades, mutex, 3 filas, semáforo binário e task notification |
| `placa_inicializar()` com `gpio_config_t` | `configurar_perifericos()` em `placa.c`, no mesmo formato do slide: uma struct por periférico (`gpio_config_t`, `ledc_timer_config_t`, `ledc_channel_config_t`, `adc_oneshot_*_cfg_t`, `uart_config_t`) |
| BT1 natural / BT2 gelada, clicar de novo para | **Igual** (e dá para trocar direto de uma para a outra, como no original) |
| POT = vazão 0–100 % (média móvel de 8) | **Igual**, com média de 16 leituras sem a maior e a menor. A vazão agora também vira **PWM real no J5** (válvula/bomba), com rampa |
| LED1 natural, LED2 gelada, LED3 fluxo piscando (500 ms → 80 ms conforme a vazão) | Mesma conta de piscada, mas no LED da água escolhida (verde = natural, azul = gelada). O terceiro LED (vermelho) mostra a refrigeração |
| Bipe de 100 ms a cada clique (o loop parava enquanto bipava) | Mesmo bipe, mas numa task própria pela fila de sons: quem pede o som não espera |
| Botões por interrupção (ISR) com debounce de 200 ms | Varredura a 10 ms com debounce de 40 ms (separa clique de pressão longa; nenhum clique se perde) |
| Log no monitor serial a cada 500 ms: "Estado / Vazão" | `task_monitor` com o mesmo log, mais temperaturas e relé, e a tabela das tasks a cada 10 s |
| "Água gelada" era só um nome | **Relé K1** refrigera o reservatório com termostato e histerese; a temperatura estimada aparece no OLED |
| Não sabia a temperatura da água natural | **DHT11**: temperatura ambiente = temperatura da água natural, mostrada no OLED |
| Sem desligamento | **Chave DIP** liga/desliga: rotina de desligamento suspende as tasks de atuação pelos handles |
| Sem limite de tempo | O copo (200 ml) enche conforme a vazão e para sozinho quando fica cheio; limite de segurança de 60 s |
| Só monitor serial | OLED com telas e carinhas; UART J4 com telemetria e comandos |

---

## 3. Arquitetura do firmware

```
components/
  placa_pinos/     mapa de pinos (único lugar onde os GPIOs aparecem)
  oled/            driver do SSD1306 + primitivas gráficas (mesmo da cafeteira)
  dht11/           protocolo de 1 fio do DHT11 (mesmo da cafeteira)
main/
  main.c           structs de parâmetros, handles, tabela de tasks e app_main
  placa.c/.h       configurar_perifericos() com as structs + funções de acesso aos pinos
  bebedouro.c/.h   struct compartilhada, mutex, filas, semáforo, rotinas de ligar/desligar
  config_bebedouro.h  todos os números (cores dos LEDs, vazão, temperaturas, tempos)
  tarefas.h        config_tarefa_t, params_xxx_t, handles e protótipos
  tasks/task_*.c   uma task por periférico + a máquina de estados + monitor
  ui/desenhos.c    copo, torneira, carinhas, termômetro, ícones
  ui/telas.c       uma função de desenho por tela
```

### 3.1 Configuração por struct (como no slide)

`placa.c` segue o `configurar_perifericos()` do Exemplo 5 da U2.4. Exemplo dos LEDs:

```c
gpio_config_t led_conf = {
    .pin_bit_mask = (1ULL << PINO_LED1) | (1ULL << PINO_LED2) | (1ULL << PINO_LED3),
    .mode         = GPIO_MODE_OUTPUT,
    .pull_up_en   = GPIO_PULLUP_DISABLE,
    .pull_down_en = GPIO_PULLDOWN_DISABLE,
    .intr_type    = GPIO_INTR_DISABLE
};
gpio_config(&led_conf);
```

Do mesmo jeito: `btn_conf` (BT1, BT2, DIP com pull-up), `saidas_conf` (buzzer e relé),
`ledc_timer`/`ledc_channel` (PWM de 200 Hz e 10 bits no J5), `init_config`/`chan_config`
(ADC1 canal 6, 12 bits, 12 dB) e `uart_conf` (UART2 a 115200). O DHT11 e o I2C do OLED
também são configurados por struct, dentro dos drivers em `components/`.

### 3.2 Tasks por struct (como no slide)

Cada task recebe um struct de parâmetros pelo `pvParameters`, igual ao `params_adc_t` e
`params_leds_t` do slide:

```c
typedef struct {
    adc_channel_t canal;
    uint32_t      periodo_ms;
    uint8_t       amostras;
} params_adc_t;

static params_adc_t config_task_pot = { .canal = ADC_CHANNEL_6, .periodo_ms = 50, .amostras = 16 };

void task_potenciometro(void *pvParameters) {
    params_adc_t *params = (params_adc_t *)pvParameters;
    ...
}
```

E a criação usa uma tabela de `config_tarefa_t` (função, nome, pilha, parâmetros,
prioridade e onde guardar o handle). O `app_main` percorre a tabela chamando `xTaskCreate`:

```c
static const config_tarefa_t tarefas[] = {
    { task_botoes,  "task_botoes", 3072, &config_task_botoes, 4, &handle_task_botoes },
    { task_estado,  "task_estado", 4096, &config_task_estado, 3, &handle_task_estado },
    ...
};
for (i...) xTaskCreate(t->funcao, t->nome, t->pilha_bytes, t->parametros, t->prioridade, t->handle);
```

A pilha está em **bytes** (no ESP-IDF não é em words, como o slide avisa).

### 3.3 As 11 tasks

| Task | Prio | Período | Parâmetros | O que faz |
|---|---|---|---|---|
| `task_botoes` | 4 | 10 ms | `params_botoes_t` | Debounce de BT1, BT2 e DIP; clique e pressão longa viram eventos na `fila_eventos` |
| `task_estado` | 3 | evento ou 100 ms | `params_estado_t` | Máquina de estados (o antigo `while(1)` da Nathalie). Só decide, nunca mexe em GPIO |
| `task_pot` | 3 | 50 ms | `params_adc_t` | Média do ADC e vazão 0–100 % |
| `task_dht11` | 3 | 2 s | `params_dht_t` | Lê temperatura e umidade e manda um struct pela `fila_dht` |
| `task_refrig` | 2 | 200 ms | `params_refrigeracao_t` | Modelo térmico da água gelada e termostato no relé K1 |
| `task_bomba` | 2 | 50 ms | `params_bomba_t` | PWM da válvula/bomba no J5 com rampa |
| `task_leds` | 2 | 10 ms | `params_leds_t` | LED da água escolhida piscando no ritmo da vazão; vermelho = refrigeração |
| `task_buzzer` | 2 | aperiódica | `params_buzzer_t` | Dorme na `fila_sons` e toca o ritmo pedido |
| `task_uart` | 1 | 100 ms / 1 s | `params_uart_t` | Comandos e telemetria pelo J4 |
| `task_oled` | 1 | 100 ms ou semáforo | `params_oled_t` | Desenha a tela (~10 quadros por segundo) |
| `task_monitor` | 1 | 500 ms | `params_monitor_t` | Log no monitor serial e tabela das tasks |

**Por que essas prioridades:** a entrada do usuário (4) nunca pode ser perdida; a decisão e a
aquisição (3) vêm logo depois; os atuadores (2) aplicam a decisão; a interface (1) é a mais
demorada (um quadro do OLED leva ~25 ms de I2C) e pode esperar. É a mesma ordem da tabela do
Exemplo 4/5 do slide (aquisição 3 > atuação 2 > exibição 1).

As tasks periódicas usam `vTaskDelayUntil` (período exato, sem acumular atraso), dentro de
`esperar_proximo_periodo()`, que reinicia o marco de tempo quando a task volta de uma suspensão.

### 3.4 Comunicação entre tasks

| Mecanismo | Nome | De → para | Por quê |
|---|---|---|---|
| **Mutex** | `mutex_sistema` | todas | Protege a struct `sistema` (`dados_compartilhados_t`), como o `mutex_sistema` do slide. Cada campo tem **uma task dona** que escreve; as outras só leem |
| **Fila de struct** | `fila_eventos` (10 × `evento_t`) | botões, DIP, UART → estado | Nenhum clique se perde. O evento leva tipo, origem e instante juntos (Exemplo 8: "fila com struct") |
| **Fila de struct** | `fila_dht` (1 × `leitura_dht_t`) | DHT11 → estado | Temperatura, umidade e validade chegam juntas. Tamanho 1 com `xQueueOverwrite`: sempre a leitura mais nova |
| **Fila** | `fila_sons` (6 × `som_t`) | qualquer task → buzzer | Quem pede o som não fica parado esperando o bipe acabar (no original o loop parava 100 ms) |
| **Semáforo binário** | `semaforo_tela` | estado → OLED | Apertou um botão, a tela atualiza na hora, sem esperar o próximo quadro |
| **Task notification** | `xTaskNotifyGive` | `app_main` → estado | A `task_estado` só começa depois que todas as tasks foram criadas (precisa dos handles para suspender) |

A `task_oled`, a `task_uart` e a `task_monitor` **copiam** a struct com o mutex
(`copiar_sistema`, alguns microssegundos) e trabalham com a cópia. Assim o mutex nunca fica
preso durante o I2C ou o `printf`.

### 3.5 Rotina de desligamento (handles, como no slide)

Igual à `rotina_desligamento_sistema()` do Exemplo 5. Quando a chave DIP vai para OFF:

1. toma o `mutex_sistema` e põe o estado em `DESLIGADO`;
2. **suspende** pelos handles as tasks de atuação: `task_pot`, `task_refrig`, `task_bomba`,
   `task_leds` (`vTaskSuspend`);
3. desliga na hora as saídas: PWM em 0, relé desligado, LEDs apagados;
4. devolve o mutex.

O mutex fica com a rotina durante a suspensão de propósito: assim nenhuma task é suspensa
no meio de uma escrita na struct (ela não pode estar com o mutex, porque ele está com a rotina).

Com a DIP em ON, `rotina_ligamento_sistema()` faz o contrário com `vTaskResume`. Botões,
estado, DHT11, buzzer, OLED, UART e monitor continuam rodando com o bebedouro desligado
(precisam ver a DIP, mostrar a tela "desligado" e o log). Na tabela do monitor serial dá para
ver as 4 tasks aparecendo como **SUSPENSA**.

---

## 4. Máquina de estados

```
DESLIGADO --DIP ON--> PARADO --BT1--> AGUA_NATURAL --BT1--> PARADO
                      PARADO --BT2--> AGUA_GELADA  --BT2--> PARADO
                      AGUA_NATURAL --BT2--> AGUA_GELADA   (troca direto, continua o MESMO copo)
                      AGUA_GELADA  --BT1--> AGUA_NATURAL
                      copo cheio (200 ml) --> PARADO      (aviso "Copo cheio!" e som)
                      servindo há 60 s --> PARADO         (segurança, com aviso e som)
qualquer estado --DIP OFF--> DESLIGADO
```

| Estado | LEDs | Saídas | OLED |
|---|---|---|---|
| Desligado | Apagados | Tudo desligado; 4 tasks suspensas | Carinha dormindo, "Zzz", ambiente e umidade, "Chave DIP: ligar" |
| Parado | Vermelho = refrigeração ligada | Relé pelo termostato; PWM 0 | Carinha feliz, natural (DHT11), gelada (~estimada, "gelando..." ou "no ponto"), vazão do POT |
| Água natural | Verde pisca no ritmo da vazão (fixo com vazão 0) | PWM = vazão | Torneira (água cai mais rápido com mais vazão) e copo enchendo no ritmo da vazão, temperatura grande (DHT11), vazão, ml no copo |
| Água gelada | Azul pisca no ritmo da vazão | PWM = vazão; relé pelo termostato | Igual, com cubos de gelo no copo e temperatura "~X °C estim." |

Páginas de informação (BT1 segurado 1,5 s com o bebedouro parado; voltam sozinhas depois de
20 s): **Controles**, **Sensores** (DHT11, gelada estimada, relé, POT, PWM, ADC, DIP),
**Números** (quantas vezes serviu cada água, tempo servindo, tempo ligado, UART) e
**FreeRTOS** (tasks rodando, memória livre, tempo ligado).

**Regra das telas:** só aparece o que vem de um sensor, do estado real ou que ajuda quem usa.
A temperatura da água natural vem do DHT11. A da gelada **não tem sensor**, então ela aparece
sempre com "~" e a palavra "estim." (ver 5.1). Os avisos rápidos ("Tempo maximo: parou",
"Ligue a chave DIP", "Comando pela UART") aparecem no lugar da dica do rodapé, sem cobrir
o conteúdo.

---

## 5. Detalhes técnicos que o professor pode perguntar

### 5.1 Água gelada: termostato e modelo térmico

A placa não tem sensor dentro do reservatório. Para o relé funcionar como termostato, a
`task_refrig` estima a temperatura da água gelada a cada 200 ms, partindo da temperatura
ambiente medida pelo DHT11:

```
perda para o ambiente (lei de Newton, forma exata):  T = T_amb + (T − T_amb)·e^(−0,004·dt)
relé ligado (compressor):                            T −= 0,40 °C/s · dt
água gelada saindo (entra água natural no lugar):   T += 0,06 °C/s · vazão · dt
```

**Termostato com histerese:** liga acima de 9 °C (alvo 6 °C + 3 °C) e desliga ao chegar em
6 °C. Sem histerese o relé ficaria ligando e desligando sem parar perto do alvo.
**Proteção do compressor:** depois de desligar, o relé só religa após 10 s (num compressor
de verdade são ~3 min, para a pressão do gás equalizar).

O `dt` é medido com o relógio (`esp_timer`), e não suposto. Por isso, quando a task volta de
uma suspensão (DIP desligada por alguns minutos), a água "esquenta" na conta pelo tempo real
que ficou desligada. Os tempos foram acelerados para a demonstração (~50 s de 26 °C a 6 °C;
um bebedouro real leva perto de 1 h). Tudo isso está em `config_bebedouro.h`.

### 5.2 Vazão: POT → PWM → LED

A `task_pot` faz a média de 16 leituras do ADC (descarta a maior e a menor) e calcula a vazão
de 0 a 100 %, como o `placa_ler_vazao()` original. A `task_bomba` aplica essa vazão como duty
do PWM no J5 só enquanto está servindo, subindo/descendo 10 % a cada 50 ms (0 → 100 % em
0,5 s), o que evita golpe de aríete e pico de corrente. PWM a 200 Hz porque o PC817 é lento
para desligar. A `task_leds` usa a mesma conta da Nathalie para a piscada:
`meio_periodo = 500 − vazão·420/100` ms (mínimo 80 ms).

### 5.3 Botões sem perder clique

A `task_botoes` lê os pinos a cada 10 ms e só aceita uma mudança depois de 40 ms estável
(debounce por tempo, sem `vTaskDelay` no meio). Soltar antes de 1,5 s = clique; segurar
1,5 s = evento longo (enviado ainda com o botão apertado). Cada ação vira um `evento_t` na
fila, então mesmo que a `task_estado` esteja ocupada, nada se perde.

### 5.4 Partida segura (task notification)

A `task_estado` é criada antes das tasks de atuação. Se a DIP estiver em OFF no boot, ela
precisa suspender tasks que ainda não existiriam. Por isso ela começa em
`ulTaskNotifyTake()` e o `app_main` só dá `xTaskNotifyGive()` depois de criar todas.

### 5.5 UART no J4

Telemetria a cada 1 s em CSV:
`t_ms;estado;vazao_pct;pwm_pct;amb_C;umid_pct;gelada_C;rele;servindo_s;copo_ml`.
Comandos (uma linha, qualquer caixa): `NATURAL`, `GELADA`, `PARAR`, `STATUS`. Pela UART o
`NATURAL`/`GELADA` só liga (não alterna como o botão). Com a DIP em OFF os comandos são
recusados, igual aos botões. Ligação: J4 pino 3 (TX) no RX do conversor, pino 4 (RX) no TX,
GND com GND.

---

## 6. Como usar

1. Grave o firmware e abra o monitor serial (115200).
2. **Chave DIP em ON**: bipe de ligar, tela "PRONTO". O LED vermelho acende enquanto a
   refrigeração gela o reservatório; quando chega em 6 °C toca o som de "gelada pronta" e a
   tela mostra "no ponto".
3. Gire o **POT** para escolher a vazão (a barra na tela acompanha).
4. **BT1**: sai água natural. LED verde pisca mais rápido quanto maior a vazão. BT1 de novo
   para. **BT2**: água gelada, LED azul. Dá para trocar direto de uma para a outra: o copo
   continua de onde estava (não zera).
5. O copo enche conforme a vazão (100 % = 10 s, 50 % = 20 s) e para sozinho quando fica
   cheio ("Copo cheio!"). Com vazão muito baixa, o limite de segurança de 60 s para antes.
6. **BT1 segurado 1,5 s** (parado): páginas Controles → Sensores → Números → FreeRTOS.
7. **DIP em OFF**: desliga tudo; no monitor serial as tasks de atuação aparecem SUSPENSA.

Sem a fonte de bancada (só USB) tudo funciona menos buzzer, relé e PWM; os LEDs, o OLED e o
monitor serial continuam mostrando o que estaria acontecendo.

---

## 7. Compilar e gravar

```
idf.py set-target esp32
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor     (no Windows: -p COMx)
```

Compilado com ESP-IDF v5.5.6: sem erros nem avisos, binário de ~250 KB (76 % da partição livre).

Se as cores dos LEDs da placa estiverem em outra ordem, troque `LED_VERMELHO`, `LED_VERDE` e
`LED_AZUL` em `main/config_bebedouro.h`.
