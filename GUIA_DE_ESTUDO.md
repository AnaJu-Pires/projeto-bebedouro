# Guia de estudo: bebedouro com FreeRTOS

Este guia é para **estudar e apresentar** o firmware do bebedouro. Ele explica, passo a passo:

1. o que acontece desde que a placa liga até a água sair;
2. como o FreeRTOS organiza tudo (tasks, prioridades, filas, semáforo, mutex, notificação,
   suspensão), com trechos do código de verdade;
3. o caminho completo de um clique, do botão até o buzzer, o LED, a bomba e o OLED;
4. perguntas que o professor pode fazer, com respostas prontas para falar.

O resumo técnico do projeto está em `EXPLICACAO_PROJETO.md`. As telas do OLED estão em
`docs/telas_oled.png`.

---

## Parte 1. O que o bebedouro faz (em uma frase cada)

| Peça | Função | De onde veio |
|---|---|---|
| **BT1** (GPIO23) | Liga a água **natural**. Clicar de novo para | Projeto da Nathalie |
| **BT2** (GPIO18) | Liga a água **gelada**. Clicar de novo para | Projeto da Nathalie |
| **POT** (GPIO34) | Escolhe a **vazão** de 0 a 100 % | Projeto da Nathalie |
| **Buzzer** (GPIO13) | Bipe de 100 ms a cada clique e sons de aviso | Projeto da Nathalie (mais sons novos) |
| **LED verde** (GPIO27) | Água natural saindo; pisca mais rápido com mais vazão | Ideia da Nathalie (LED de fluxo) |
| **LED azul** (GPIO14) | Água gelada saindo; pisca mais rápido com mais vazão | Ideia da Nathalie (LED de fluxo) |
| **LED vermelho** (GPIO26) | Refrigeração ligada (relé energizado) | Novo |
| **Chave DIP** (GPIO4) | Liga e desliga o bebedouro todo | Novo |
| **DHT11** (GPIO25) | Mede a temperatura ambiente, que é a temperatura da água natural | Novo |
| **Relé K1** (GPIO19) | Liga a refrigeração do reservatório de água gelada | Novo |
| **PWM no J5** (GPIO32) | Abre a válvula/bomba com a vazão escolhida no POT | Novo |
| **OLED** (I2C 21/22) | Mostra tudo com telas e carinhas | Novo |
| **UART J4** (17/16) | Manda telemetria para o PC e recebe comandos de texto | Novo |

---

## Parte 2. Passo a passo do funcionamento

### Passo 0. Com o que alimentar a placa

- **Só USB:** a lógica de 3,3 V funciona. LEDs, botões, chave DIP, POT, DHT11, OLED, UART e o
  monitor serial funcionam. **O buzzer, o relé e o PWM do J5 não funcionam**, porque estão do
  lado de 12–18 V da placa, atrás dos optoacopladores PC817. O firmware roda igual. O LED
  vermelho e a tela mostram quando o relé *estaria* ligado, e o monitor serial mostra o PWM.
- **USB + fonte de bancada (15–18 V):** tudo funciona, inclusive o bipe, o clique do relé e a
  carga no J5.

### Passo 1. A placa liga (`app_main`)

O `app_main` faz 4 coisas, nesta ordem (arquivo `main/main.c`):

```c
configurar_perifericos();     // 1) todos os periféricos por struct (placa.c)
criar_recursos_rtos();        // 2) mutex, filas e semáforo (bebedouro.c)
for (...) xTaskCreate(...);   // 3) cria as 11 tasks a partir da tabela
xTaskNotifyGive(handle_task_estado);   // 4) libera a máquina de estados
```

No monitor serial aparece:

```
 BEBEDOURO RTOS - PLACA GRUSEMB
[placa] Configurando LEDs          : OK
[placa] Configurando buzzer/rele   : OK
[placa] Configurando botoes/DIP    : OK
[placa] Configurando PWM J5        : OK
[placa] Configurando potenciometro : OK
[placa] Configurando UART J4       : OK
[placa] Configurando DHT11         : OK
[placa] Configurando I2C (OLED)    : OK
[app_main] task_botoes   prio 4 pilha 3072 B: criada
... (uma linha por task)
```

**Por que nessa ordem?**
- Os periféricos vêm antes das tasks porque as tasks já usam os pinos na primeira volta.
- O mutex e as filas vêm antes das tasks porque a `task_botoes` manda um evento logo que nasce;
  se a fila não existisse, o programa travaria.
- A notificação vem por último (explicado no Passo 2).

### Passo 2. As tasks começam

Assim que uma task é criada, o escalonador pode colocá-la para rodar na hora, se ela tiver
prioridade maior que o `app_main` (que tem prioridade 1). Por isso:

1. A **`task_botoes`** (prioridade 4) começa primeiro. Ela lê a chave DIP e manda para a fila
   o evento `EVT_DIP_LIGOU` ou `EVT_DIP_DESLIGOU`, conforme a posição da chave no boot.
2. A **`task_estado`** começa parada em `ulTaskNotifyTake()`, esperando o "pode ir" do
   `app_main`. Isso é necessário porque, se a DIP estiver em OFF, ela vai suspender as tasks
   de atuação, e essas tasks ainda não foram criadas nesse momento. Sem a notificação, ela
   tentaria suspender um handle vazio (`NULL`) e as tasks nasceriam rodando.
3. Depois que todas existem, o `app_main` chama `xTaskNotifyGive(handle_task_estado)` e a
   máquina de estados lê o evento da DIP que estava esperando na fila.
4. A **`task_oled`** procura dispositivos no I2C, liga o display e mostra a **abertura**
   (um copo enchendo e "BEBEDOURO", 25 quadros de 100 ms = 2,5 s).
5. A **`task_dht11`** espera 1,2 s (o sensor precisa disso depois de energizado) e faz a
   primeira leitura.

### Passo 3. Chave DIP em OFF: tela "DESLIGADO"

- Estado: `ESTADO_DESLIGADO`.
- A `rotina_desligamento_sistema()` suspendeu 4 tasks: `task_pot`, `task_refrig`,
  `task_bomba` e `task_leds`. As saídas estão zeradas: PWM 0, relé desligado, LEDs apagados.
- OLED: carinha dormindo com "Zzz", temperatura e umidade do ambiente (o DHT11 continua
  lendo) e no rodapé "Chave DIP: ligar".
- Se apertar BT1 ou BT2: nada liga; o rodapé mostra "Ligue a chave DIP".
- No monitor serial, a tabela de tasks (a cada 10 s) mostra as 4 como **SUSPENSA**.

### Passo 4. Chave DIP em ON: tela "PRONTO"

- A `task_botoes` vê a DIP mudar, confirma por 40 ms (debounce) e manda `EVT_DIP_LIGOU`.
- A `task_estado` chama `rotina_ligamento_sistema()`: estado vira `ESTADO_PARADO` e as 4
  tasks voltam com `vTaskResume`. Toca o som de **ligar** (bi-bi-biiip).
- OLED "PRONTO":
  - carinha feliz (de vez em quando pisca o olho);
  - **Natural 26 °C**: é a temperatura do DHT11;
  - **Gelada ~14 °C**: temperatura estimada do reservatório gelado (o "~" avisa que é estimada);
  - "gelando..." enquanto o relé está ligado, ou "no ponto" quando já chegou a 6 °C;
  - **Vazão 65 %** com uma barra que acompanha o POT;
  - rodapé: "BT1 natur. BT2 gelada".
- No canto de cima à direita: temperatura ambiente e um **floco de neve** quando a
  refrigeração está ligada.

### Passo 5. A refrigeração gela a água (sozinha, em segundo plano)

- Logo que liga, a água "gelada" ainda está na temperatura ambiente (ex.: 26 °C). Como está
  acima de 9 °C, a `task_refrig` liga o **relé** (LED vermelho acende, floco aparece no topo).
- A cada 200 ms ela recalcula a temperatura estimada. Com o relé ligado ela cai cerca de
  0,4 °C por segundo, então em ~50 s chega a 6 °C.
- Em 6 °C o relé desliga, toca o som de **água gelada pronta** e a tela mostra "no ponto".
- A água esquenta devagar (troca de calor com o ambiente). Quando passa de 9 °C o relé religa,
  mas só se já tiverem passado 10 s desde que desligou (proteção do compressor).
- Isso tudo acontece com o bebedouro parado ou servindo; é independente dos botões.

### Passo 6. Escolher a vazão no POT

- Gire o POT. A `task_pot` lê 16 vezes o ADC a cada 50 ms, joga fora a maior e a menor leitura,
  tira a média e converte para 0 a 100 %.
- A barra da tela "PRONTO" acompanha. Pode girar também com a água saindo: a vazão muda na hora.

### Passo 7. Apertar BT1: água natural

- O clique vale quando **solta** o botão (o BT1 também tem a função de segurar, então só dá
  para saber que foi clique quando ele é solto antes de 1,5 s).
- Bipe de 100 ms (igual ao original).
- Estado vira `ESTADO_AGUA_NATURAL`. O monitor serial imprime
  `>>> Agua NATURAL selecionada! (vazao 65%, copo 0 ml)`.
- **Válvula/bomba (J5):** o PWM sobe de 10 em 10 % a cada 50 ms até a vazão do POT
  (0 → 100 % em 0,5 s, partida suave).
- **LED verde** pisca: com vazão 1 % o meio período é 500 ms (devagar); com 100 % é 80 ms
  (rápido). Com o POT em 0, o LED fica **fixo** e a válvula fica fechada.
- OLED "AGUA NATURAL": torneira com água caindo (mais vazão = gotas mais rápidas e em maior
  número; a partir de 75 % vira um fio contínuo), copo enchendo, **26 °C** em letra grande
  com "DHT11" do lado, vazão com barra e "Copo 120/200ml". Rodapé
  "BT1 para". Com vazão 0 o rodapé muda para "Gire o POT: vazao 0".

### Passo 8. Apertar BT2: água gelada

- Igual ao natural, mas: estado `ESTADO_AGUA_GELADA`, **LED azul** piscando, cubos de gelo
  no copo, temperatura "~8 °C estim." e rodapé "BT2 para".
- Enquanto sai água gelada, entra água natural no reservatório, então a temperatura estimada
  sobe um pouco (mais vazão, sobe mais rápido). Se passar de 9 °C, o relé religa.

### Passo 9. Parar ou trocar

- **Mesmo botão de novo** (BT1 com natural saindo, BT2 com gelada): para. Bipe, estado
  `ESTADO_PARADO`, PWM desce em rampa até 0, LED apaga, volta a tela "PRONTO".
- **Outro botão**: troca direto de natural para gelada (ou o contrário), sem passar por
  "PRONTO", como era no original. É o **mesmo copo**: o nível, os ml e o tempo continuam de
  onde estavam (não zeram).
- **Copo cheio:** a `task_estado` soma a água que passou pela válvula
  (`copo_ml += PWM% × 20 ml/s × dt`). Com 100 % de vazão o copo de 200 ml enche em 10 s; com
  50 %, em 20 s. Cheio, para sozinho, toca o som de copo cheio e o rodapé mostra "Copo cheio!".
- **Tempo máximo (segurança):** se a vazão estiver tão baixa que o copo não enche, depois de
  60 s servindo para sozinho, toca 3 bipes longos e o rodapé mostra "Tempo maximo: parou".

### Passo 10. Páginas de informação (BT1 segurado 1,5 s)

Só com o bebedouro **parado**. Cada vez que segura o BT1 por 1,5 s, passa para a próxima:

1. **Controles**: cola dos botões.
2. **Sensores**: DHT11 (temperatura e umidade), gelada estimada, refrigeração ligada ou não,
   POT, PWM, valor bruto do ADC, chave DIP.
3. **Números**: quantas vezes serviu natural e gelada, tempo total servindo, há quanto tempo
   está ligado, linhas e comandos da UART.
4. **FreeRTOS**: quantas tasks estão rodando, memória livre, tempo desde que a placa ligou.

Depois da última volta para a tela principal. Se ninguém mexer, volta sozinha em 20 s.
Um clique em BT1 ou BT2 numa página liga a água normalmente (e sai da página).

### Passo 11. Chave DIP em OFF de novo

- Mesmo no meio da água saindo: a conta do tempo servindo é fechada, a rotina de desligamento
  suspende as 4 tasks e corta PWM, relé e LEDs **na hora**. Toca o som de desligar.
- Tela volta para "DESLIGADO".
- A água gelada "esquenta" enquanto está desligado. Quando religar, a `task_refrig` mede
  quanto tempo passou e calcula a temperatura certa (ver Parte 4, pergunta 15).

### Passo 12. Pela UART do J4 (opcional)

- Ligue um conversor USB-serial: J4 pino 3 (TX) no RX do conversor, pino 4 (RX) no TX,
  GND no GND. Terminal a 115200 8N1.
- A cada 1 s chega uma linha CSV:
  `t_ms;estado;vazao_pct;pwm_pct;amb_C;umid_pct;gelada_C;rele;servindo_s;copo_ml`
- Comandos (digitar e dar Enter): `NATURAL`, `GELADA`, `PARAR`, `STATUS`.
  Pela UART, `NATURAL`/`GELADA` só ligam (não alternam como o botão). O rodapé do OLED mostra
  "Comando pela UART". Com a DIP em OFF os comandos são recusados.

### Resumo: o que cada coisa faz em cada tela

| Tela | BT1 clique | BT2 clique | BT1 segurado | POT | DIP |
|---|---|---|---|---|---|
| Desligado | aviso "Ligue a chave DIP" | idem | nada | nada (task suspensa) | ON liga |
| Pronto | água natural | água gelada | página Controles | vazão (barra) | OFF desliga |
| Água natural | para | troca para gelada | nada | vazão na hora | OFF desliga |
| Água gelada | troca para natural | para | nada | vazão na hora | OFF desliga |
| Páginas | água natural | água gelada | próxima página | vazão | OFF desliga |

---

## Parte 3. Como funciona o RTOS neste projeto

### 3.1 Por que usar RTOS (e não um `while(1)` como no original)

No projeto da Nathalie tudo estava num laço só, com `delay_ms(15)` no fim. Isso tem três
problemas:

1. **Um bloqueia o outro.** O bipe era `placa_bip(100)`, que parava o laço inteiro por 100 ms.
   Nesse tempo ninguém lia o POT nem atualizava os LEDs.
2. **Tudo no mesmo ritmo.** O DHT11 só pode ser lido a cada 1 s ou mais, o OLED leva ~25 ms
   por quadro, os botões precisam ser lidos a cada ~10 ms. Num laço só, o mais lento atrasa
   todos.
3. **Difícil crescer.** Cada periférico novo deixa o laço maior e mais lento.

Com FreeRTOS cada periférico tem a sua **task**, com o seu período e a sua prioridade. Quando
uma task espera (`vTaskDelay`, fila, semáforo), ela fica **bloqueada** e não gasta CPU; o
escalonador roda outra.

### 3.2 As 11 tasks

| Task | Prioridade | Ritmo | Estado quando a DIP está OFF |
|---|---|---|---|
| `task_botoes` | **4** | a cada 10 ms | roda (precisa ver a DIP) |
| `task_estado` | 3 | quando chega evento, ou a cada 100 ms | roda |
| `task_pot` | 3 | a cada 50 ms | **suspensa** |
| `task_dht11` | 3 | a cada 2 s | roda (mostra ambiente na tela desligado) |
| `task_refrig` | 2 | a cada 200 ms | **suspensa** |
| `task_bomba` | 2 | a cada 50 ms | **suspensa** |
| `task_leds` | 2 | a cada 10 ms | **suspensa** |
| `task_buzzer` | 2 | quando chega som na fila | roda (toca o som de desligar) |
| `task_uart` | 1 | 100 ms (leitura) / 1 s (telemetria) | roda |
| `task_oled` | 1 | 100 ms ou quando o semáforo é liberado | roda |
| `task_monitor` | 1 | a cada 500 ms | roda |

Além delas, o ESP-IDF cria as suas: duas IDLE (uma por núcleo), o timer do FreeRTOS, a task
do `esp_timer` e as de IPC. Por isso a página FreeRTOS mostra mais tasks do que 11.

**Regra das prioridades:** quanto mais importante não atrasar, mais alta.

- **4: entrada do usuário.** Um clique não pode se perder.
- **3: decisão e aquisição.** Decide o que fazer e lê os sensores.
- **2: atuadores.** Aplicam a decisão nos pinos.
- **1: interface.** OLED e UART são lentos e podem esperar alguns milissegundos.

É a mesma lógica da tabela do Exemplo 4/5 do slide (aquisição 3, atuação 2, exibição 1).

### 3.3 Como uma task é criada: structs (igual ao slide)

**1) O struct de parâmetros** (em `main/tarefas.h`), igual ao `params_adc_t` do slide:

```c
typedef struct {
    adc_channel_t canal;          // ADC1_CH6 = GPIO34
    uint32_t      periodo_ms;
    uint8_t       amostras;       // leituras por média
} params_adc_t;
```

**2) Os valores** (em `main/main.c`):

```c
static params_adc_t config_task_pot = {
    .canal      = ADC_CHANNEL_6,
    .periodo_ms = 50,
    .amostras   = AMOSTRAS_ADC,      // 16
};
```

**3) A task recebe pelo `pvParameters`** e converte o ponteiro:

```c
void task_potenciometro(void *pvParameters)
{
    params_adc_t *params = (params_adc_t *)pvParameters;
    ...
    esperar_proximo_periodo(&ultimo_acordar, params->periodo_ms);
}
```

**4) A tabela de criação** (struct `config_tarefa_t`):

```c
typedef struct {
    TaskFunction_t funcao;        // função da task
    const char    *nome;
    uint32_t       pilha_bytes;   // ESP-IDF: pilha em BYTES
    void          *parametros;    // ponteiro para o params_xxx_t
    UBaseType_t    prioridade;
    TaskHandle_t  *handle;        // onde guardar o identificador
} config_tarefa_t;

static const config_tarefa_t tarefas[] = {
    { task_botoes, "task_botoes", 3072, &config_task_botoes, 4, &handle_task_botoes },
    { task_estado, "task_estado", 4096, &config_task_estado, 3, &handle_task_estado },
    { task_potenciometro, "task_pot", 2560, &config_task_pot, 3, &handle_task_pot },
    ...
};

for (size_t i = 0; i < QTD_TAREFAS; i++) {
    const config_tarefa_t *t = &tarefas[i];
    xTaskCreate(t->funcao, t->nome, t->pilha_bytes, t->parametros, t->prioridade, t->handle);
}
```

**Vantagem:** para mudar o período, a prioridade ou a pilha de uma task, mexe-se só na tabela
ou no struct, sem abrir o código da task. E todas as tasks ficam visíveis num lugar só.

**Cuidado que o slide destaca:** no ESP-IDF a pilha é em **bytes**, não em words de 4 bytes
como no FreeRTOS original. 2560 aqui são 2560 bytes.

**Por que os structs de parâmetro são `static`:** a task recebe um *ponteiro*. Se o struct
fosse uma variável local do `app_main`, ele sumiria quando o `app_main` terminasse e a task
ficaria apontando para lixo.

### 3.4 Configuração dos pinos: structs (igual ao slide)

Em `main/placa.c`, a função `configurar_perifericos()` segue o Exemplo 5. Um struct para cada
grupo de pinos:

```c
// Botões e chave DIP: entradas com pull-up
gpio_config_t btn_conf = {
    .pin_bit_mask = (1ULL << PINO_BOTAO1) |
                    (1ULL << PINO_BOTAO2) |
                    (1ULL << PINO_CHAVE),
    .mode         = GPIO_MODE_INPUT,
    .pull_up_en   = GPIO_PULLUP_ENABLE,
    .pull_down_en = GPIO_PULLDOWN_DISABLE,
    .intr_type    = GPIO_INTR_DISABLE
};
gpio_config(&btn_conf);
```

| Struct | O que configura |
|---|---|
| `led_conf` (`gpio_config_t`) | LED1, LED2, LED3 como saída |
| `saidas_conf` (`gpio_config_t`) | buzzer e relé como saída (começam desligados) |
| `btn_conf` (`gpio_config_t`) | BT1, BT2 e DIP como entrada com pull-up |
| `ledc_timer` (`ledc_timer_config_t`) | timer do PWM: 200 Hz, 10 bits |
| `ledc_channel` (`ledc_channel_config_t`) | canal do PWM no GPIO32, começa em 0 |
| `init_config` (`adc_oneshot_unit_init_cfg_t`) | unidade ADC1 |
| `chan_config` (`adc_oneshot_chan_cfg_t`) | canal 6, atenuação 12 dB, 12 bits |
| `uart_conf` (`uart_config_t`) | UART2: 115200, 8 bits, sem paridade, 1 stop |
| dentro de `components/dht11` | DHT11 em dreno aberto com pull-up |
| dentro de `components/oled` | barramento I2C (`i2c_master_bus_config_t`) e o display |

`1ULL << PINO` monta a **máscara de bits**: cada bit do número de 64 bits é um GPIO. Com `|`
vários pinos são configurados de uma vez.

### 3.5 A memória compartilhada e o mutex

Todas as tasks trocam informação por um struct global, como o `dados_compartilhados_t` do
slide (`main/bebedouro.h`):

```c
typedef struct {
    // task_estado
    estado_sistema_t estado;
    ...
    // task_potenciometro
    int pot_bruto;
    int vazao_pct;
    // task_refrigeracao
    float temp_gelada_c;
    bool  rele_ligado;
    ...
} dados_compartilhados_t;

dados_compartilhados_t sistema;
SemaphoreHandle_t mutex_sistema;
```

**Problema sem mutex (condição de corrida):** a `task_oled` está copiando a struct para desenhar
e, no meio da cópia, a `task_estado` (prioridade maior) interrompe e muda `estado` e
`servindo_desde_ms`. A tela pode desenhar o estado novo com o tempo velho, ou o contrário.

**Solução:** toda leitura ou escrita na struct fica entre `xSemaphoreTake` e `xSemaphoreGive`:

```c
xSemaphoreTake(mutex_sistema, portMAX_DELAY);
sistema.pot_bruto = media;
sistema.vazao_pct = vazao;
xSemaphoreGive(mutex_sistema);
```

**Duas regras usadas no projeto:**

1. **Cada campo tem uma task dona**, a única que escreve nele. As outras só leem. Ex.: só a
   `task_pot` escreve `vazao_pct`; só a `task_refrig` escreve `rele_ligado`. Isso evita que
   duas tasks briguem pelo mesmo valor.
2. **O mutex fica preso o mínimo possível.** A `task_oled` não desenha segurando o mutex:
   ela copia a struct inteira (alguns microssegundos) e desenha com a cópia, porque mandar um
   quadro pelo I2C leva ~25 ms:

```c
void copiar_sistema(dados_compartilhados_t *destino)
{
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    *destino = sistema;
    xSemaphoreGive(mutex_sistema);
}
```

**Por que mutex e não semáforo binário aqui:** o mutex tem **herança de prioridade**. Se a
`task_oled` (prioridade 1) estiver com o mutex e a `task_botoes` (prioridade 4) precisar dele,
o FreeRTOS sobe a prioridade da `task_oled` temporariamente para ela terminar rápido e
devolver. Isso evita a **inversão de prioridade** (uma task média, como a de prioridade 2,
passar na frente e deixar a de prioridade 4 esperando).

### 3.6 As filas

Uma fila é uma caixa de mensagens com tamanho fixo. Quem manda (`xQueueSend`) coloca uma cópia
do dado; quem recebe (`xQueueReceive`) tira na ordem em que chegou. Quem espera numa fila vazia
fica **bloqueado** sem gastar CPU.

**a) `fila_eventos`: botões, DIP e UART → `task_estado`** (10 posições)

Cada mensagem é um struct (como o Exemplo 8 do slide, "fila com struct"):

```c
typedef struct {
    tipo_evento_t   tipo;          // EVT_BT1_CLIQUE, EVT_DIP_LIGOU, EVT_CMD_GELADA...
    origem_evento_t origem;        // ORIGEM_BOTOES ou ORIGEM_UART
    int64_t         instante_ms;
} evento_t;
```

Quem manda:

```c
void enviar_evento(tipo_evento_t tipo, origem_evento_t origem)
{
    evento_t evento = { .tipo = tipo, .origem = origem, .instante_ms = agora_ms() };
    xQueueSend(fila_eventos, &evento, 0);
}
```

Quem recebe (a `task_estado` dorme aqui até chegar algo, por no máximo 100 ms):

```c
if (xQueueReceive(fila_eventos, &evt, pdMS_TO_TICKS(params->periodo_ms)) == pdTRUE) {
    tratar_evento(&evt);
    pedir_redesenho();
}
```

**Por que fila e não uma variável "botão apertado = true":** se o usuário clicar duas vezes
rápido enquanto a `task_estado` está ocupada, uma variável guardaria só um clique; a fila
guarda os dois, na ordem.

**b) `fila_dht`: `task_dht11` → `task_estado`** (1 posição)

```c
typedef struct {
    bool     valida;
    int      temperatura_c;
    int      umidade_pct;
    uint32_t falhas;
} leitura_dht_t;

xQueueOverwrite(fila_dht, &leitura);   // na task_dht11
```

A fila tem tamanho **1** e é escrita com `xQueueOverwrite`: se a leitura anterior ainda não foi
lida, ela é substituída. Só interessa a temperatura **mais nova**. Mandar temperatura e umidade
no mesmo struct garante que as duas são da **mesma leitura**.

**c) `fila_sons`: qualquer task → `task_buzzer`** (6 posições)

```c
void tocar_som(som_t som)
{
    xQueueSend(fila_sons, &som, 0);   // fila cheia: o som é descartado, ninguém trava
}
```

A `task_buzzer` dorme em `xQueueReceive(fila_sons, &som, portMAX_DELAY)` e toca o ritmo.
Quem pediu o som **não espera** o bipe acabar. No original o laço parava 100 ms a cada bipe.
O tempo de espera 0 no envio significa: se a fila estiver cheia, desiste em vez de travar.

### 3.7 O semáforo binário

`semaforo_tela` serve para **avisar** que algo aconteceu (não leva dado).

- A `task_oled` desenha ~10 vezes por segundo esperando o semáforo por até 100 ms:
  ```c
  xSemaphoreTake(semaforo_tela, pdMS_TO_TICKS(params->quadro_ms));
  copiar_sistema(&copia);
  telas_desenhar(&copia, quadro++);
  oled_atualizar();
  ```
- Quando a `task_estado` trata um evento, ela libera o semáforo (`pedir_redesenho()` faz
  `xSemaphoreGive`). A `task_oled` acorda **na hora**, sem esperar terminar os 100 ms.

Resultado: as animações continuam (redesenha a cada 100 ms) e a resposta ao botão é imediata.

### 3.8 A notificação de task (task notification)

Usada uma vez, na partida (Passo 2):

```c
// task_estado, primeira linha
ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

// app_main, última linha
xTaskNotifyGive(handle_task_estado);
```

É o mecanismo mais leve do FreeRTOS para uma task acordar outra: não precisa criar fila nem
semáforo, usa um contador que já existe dentro de cada task.

### 3.9 Suspensão pelos handles (rotina de desligamento)

Igual à `rotina_desligamento_sistema()` do Exemplo 5 (`main/bebedouro.c`):

```c
static TaskHandle_t *const tasks_operacionais[] = {
    &handle_task_pot, &handle_task_refrigeracao, &handle_task_bomba, &handle_task_leds,
};

void rotina_desligamento_sistema(void)
{
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    sistema.estado = ESTADO_DESLIGADO;
    ...
    for (...) vTaskSuspend(*tasks_operacionais[i]);
    bomba_definir_pct(0);
    rele_definir(false);
    apagar_todos_leds();
    xSemaphoreGive(mutex_sistema);
}
```

- `vTaskSuspend` tira a task do escalonador: ela não roda mais até um `vTaskResume`.
- **Por que segurar o mutex durante a suspensão:** se uma task fosse suspensa *com o mutex na
  mão*, ninguém mais conseguiria pegar o mutex e o sistema inteiro travaria (deadlock). Como a
  rotina está com o mutex, nenhuma das 4 tasks pode estar com ele naquele instante.
- **Por que zerar as saídas depois de suspender:** se zerasse antes, a `task_bomba` poderia
  rodar entre uma coisa e outra e religar o PWM com o valor velho.

**Por que suspender e não deletar (`vTaskDelete`):** deletar libera a memória da task e para
religar seria preciso criar de novo (alocar pilha, etc.). Suspender só "congela"; o
`vTaskResume` continua exatamente de onde parou.

**O que acontece quando a task volta:** ela estava dormindo num `vTaskDelayUntil` com o marco
de tempo antigo. Para não rodar dezenas de vezes seguidas "recuperando o atraso", todas usam
este ajudante (`main/tarefas.h`):

```c
static inline void esperar_proximo_periodo(TickType_t *ultimo_acordar, uint32_t periodo_ms)
{
    TickType_t periodo = pdMS_TO_TICKS(periodo_ms);
    if (xTaskGetTickCount() - *ultimo_acordar > 2 * periodo) {
        *ultimo_acordar = xTaskGetTickCount();     // voltou de suspensão: recomeça a contar
    }
    vTaskDelayUntil(ultimo_acordar, periodo);
}
```

### 3.10 `vTaskDelay` x `vTaskDelayUntil`

- `vTaskDelay(50)`: espera 50 ms **a partir de agora**. Se o trabalho da task levou 3 ms, o
  período real vira 53 ms, e o erro se acumula.
- `vTaskDelayUntil(&ultimo, 50)`: acorda 50 ms **depois do último acordar**. O período fica
  exato, não importa quanto o trabalho demorou.

As tasks periódicas (botões, POT, refrigeração, bomba, LEDs, monitor) usam `vTaskDelayUntil`.
A `task_dht11` usa `vTaskDelay` porque o tempo de cada leitura varia (pode ter até 3 tentativas)
e o que importa é só dar pelo menos 1 s de folga ao sensor.

### 3.11 O caminho completo de um clique no BT2

Suponha o bebedouro em "PRONTO", POT em 65 %, e a pessoa aperta e solta o BT2.

| # | Quem | O que acontece |
|---|---|---|
| 1 | hardware | O pino 18 vai de 1 para 0 (pull-up de 10 kΩ, botão fecha para o GND) |
| 2 | `task_botoes` (10 ms) | Vê o 0. Espera ficar 40 ms estável (debounce). Marca "apertado" |
| 3 | `task_botoes` | A pessoa solta. Mais 40 ms estável em 1 → é um **clique**: `enviar_evento(EVT_BT2_CLIQUE)` |
| 4 | `fila_eventos` | O struct `evento_t` entra na fila |
| 5 | `task_estado` | Estava bloqueada em `xQueueReceive`. Acorda na hora (prioridade 3 > as que estavam rodando) |
| 6 | `task_estado` | Pega o mutex, `escolher(ESTADO_AGUA_GELADA)` → `servir()`: estado = gelada, conta +1, marca o instante. Devolve o mutex |
| 7 | `task_estado` | `tocar_som(SOM_CLIQUE)` → `fila_sons`; `pedir_redesenho()` → libera `semaforo_tela` |
| 8 | `task_buzzer` | Acorda com o som na fila: buzzer ligado 100 ms, desliga |
| 9 | `task_oled` | Acorda pelo semáforo, copia a struct, desenha "AGUA GELADA", manda pelo I2C |
| 10 | `task_leds` (até 10 ms depois) | Lê estado = gelada e vazão 65 % → LED azul piscando com meio período de 227 ms |
| 11 | `task_bomba` (até 50 ms depois) | Lê estado = gelada → PWM sobe 10 %, 20 %, ... até 65 % em ~0,35 s |
| 12 | `task_refrig` (até 200 ms depois) | Começa a somar o aquecimento por água entrando no reservatório |
| 13 | `task_monitor`, `task_uart` | Na próxima volta mostram o estado novo no serial e na telemetria |

**Ponto importante:** a `task_estado` **nunca mexe em pino**. Ela só muda o estado. Cada task
de periférico lê o estado e aplica no seu pino. Isso é o **desacoplamento**: dá para trocar
como a bomba funciona sem mexer na máquina de estados, e vice-versa.

### 3.12 Dois núcleos

O ESP32 tem dois núcleos. As tasks foram criadas com `xTaskCreate` (sem fixar núcleo), então o
escalonador do ESP-IDF (SMP) pode rodá-las em qualquer um dos dois. Uma observação do slide:
uma task que usa `float` (como a `task_refrig`) fica presa ao núcleo onde usou a FPU pela
primeira vez; isso é automático e não atrapalha.

---

## Parte 4. Perguntas que o professor pode fazer

### Sobre o RTOS

**1. Por que usar FreeRTOS se o projeto original funcionava num `while(1)`?**
Porque no laço único uma coisa lenta atrasa todas: o bipe parava o laço por 100 ms. Com tasks,
cada periférico tem seu período e sua prioridade, e quem espera fica bloqueado sem gastar CPU.
Também ficou fácil acrescentar periféricos novos sem deixar o resto mais lento.

**2. Quantas tasks tem e por que essas prioridades?**
11 tasks da aplicação. Botões 4 (o usuário não pode perder clique), estado, POT e DHT11 3
(decisão e aquisição), refrigeração, bomba, LEDs e buzzer 2 (atuadores), OLED, UART e monitor
1 (interface, a parte mais lenta e que pode esperar).

**3. O que acontece se duas tasks tiverem a mesma prioridade?**
O escalonador do FreeRTOS reveza entre elas (round-robin), trocando a cada tick (1 ms aqui,
`CONFIG_FREERTOS_HZ=1000`) se as duas estiverem prontas.

**4. Uma task de prioridade maior sempre roda primeiro?**
Sim, se estiver **pronta**. Mas quase sempre ela está bloqueada (esperando o período ou a
fila). Por isso as de prioridade baixa conseguem rodar: as altas passam a maior parte do tempo
dormindo. Se a `task_botoes` (4) nunca dormisse, as outras nunca rodariam (inanição).

**5. Qual a diferença entre mutex, semáforo e fila?**
- **Fila:** leva **dados** de uma task para outra (eventos, sons, leitura do DHT11).
- **Semáforo binário:** só **avisa** que algo aconteceu (`semaforo_tela`: "redesenha agora").
- **Mutex:** **protege** um recurso compartilhado, só uma task por vez (`mutex_sistema`
  protege a struct). Tem herança de prioridade e só quem pegou pode devolver.

**6. O que é condição de corrida e onde ela poderia acontecer aqui?**
É quando duas tasks acessam o mesmo dado ao mesmo tempo e o resultado depende de quem chegou
primeiro. Aqui seria a `task_oled` lendo a struct no meio de uma atualização da `task_estado`
(estado novo com tempo velho). O mutex impede.

**7. O que é inversão de prioridade e como o mutex resolve?**
Uma task alta espera um recurso que está com uma baixa, e uma média passa na frente da baixa,
deixando a alta esperando indefinidamente. O mutex do FreeRTOS sobe temporariamente a
prioridade de quem está com ele (herança de prioridade), então a baixa termina rápido e devolve.

**8. Por que a `task_oled` copia a struct em vez de desenhar com o mutex?**
Porque mandar um quadro pelo I2C leva ~25 ms. Se desenhasse com o mutex, a `task_botoes` e a
`task_estado` ficariam até 25 ms esperando. Copiar leva microssegundos.

**9. Por que a `fila_dht` tem tamanho 1 e usa `xQueueOverwrite`?**
Porque só interessa a leitura mais nova. Uma leitura velha de temperatura não tem valor. Com
tamanho 1 e sobrescrita, a fila nunca enche e a `task_dht11` nunca fica bloqueada.

**10. Por que o envio para as filas usa tempo de espera 0?**
Para quem manda nunca travar. Se a fila de sons estiver cheia, perder um bipe é melhor do que a
`task_estado` parar esperando o buzzer.

**11. Para que serve o semáforo da tela se o OLED já redesenha a cada 100 ms?**
Para o OLED responder **na hora** ao botão. Sem o semáforo, a tela poderia demorar até 100 ms
para mudar depois do clique. Com o semáforo, a `task_oled` acorda assim que a `task_estado`
libera.

**12. Para que serve a task notification no início?**
A `task_estado` é criada antes das tasks de atuação. Se a DIP estiver em OFF no boot, ela
precisa suspender essas tasks, mas elas ainda não existem. A notificação faz ela esperar o
`app_main` terminar de criar todas.

**13. Diferença entre `vTaskSuspend` e `vTaskDelete`?**
Suspender congela a task e ela continua de onde parou com `vTaskResume`. Deletar destrói a task
e libera a memória; para voltar teria que criar de novo. Para ligar e desligar várias vezes,
suspender é o certo.

**14. Por que a rotina de desligamento segura o mutex enquanto suspende as tasks?**
Para nenhuma task ser suspensa segurando o mutex. Se isso acontecesse, o mutex nunca seria
devolvido e todas as tasks que precisam dele travariam (deadlock).

**15. A água gelada esquenta enquanto o bebedouro está desligado. Como, se a task está suspensa?**
A `task_refrig` mede o tempo real entre uma volta e outra com o relógio (`esp_timer`). Quando
volta da suspensão, esse tempo é grande (por exemplo, 5 minutos), e a fórmula exponencial da
perda de calor aplica esses 5 minutos de uma vez. Ela também considera o relé como desligado
nesse período, porque a rotina de desligamento cortou o relé.

**16. Por que a pilha é em bytes?**
No ESP-IDF o parâmetro de pilha do `xTaskCreate` é em bytes (no FreeRTOS padrão é em words de
4 bytes). Passar 256 daria só 256 bytes e estouraria a pilha. A tabela do monitor serial mostra
a pilha livre de cada task (`uxTaskGetStackHighWaterMark`), e dá para ver que todas sobram.

**17. Como verificar a memória e o estado das tasks?**
A `task_monitor` imprime a cada 10 s uma tabela com nome, prioridade, situação (rodando,
pronta, bloqueada, SUSPENSA) e pilha livre de cada task, usando os handles (`pcTaskGetName`,
`uxTaskPriorityGet`, `eTaskGetState`, `uxTaskGetStackHighWaterMark`), e a memória livre com
`esp_get_free_heap_size()`. A página FreeRTOS do OLED mostra o resumo.

**18. Por que `vTaskDelayUntil` e não `vTaskDelay`?**
`vTaskDelayUntil` mantém o período exato, sem acumular atraso. Com `vTaskDelay` o período real
seria "tempo de espera + tempo de trabalho".

**19. O que é o watchdog e por que ele não dispara?**
O Task Watchdog reinicia a placa se a task IDLE não rodar por 5 s (sinal de que alguma task
nunca dorme). Aqui todas as tasks dormem a cada volta (período, fila ou semáforo), então a IDLE
sempre roda.

**20. Onde estão os "structs como no slide"?**
Três lugares: (1) `configurar_perifericos()` em `placa.c`, com `gpio_config_t` e os structs do
LEDC, ADC e UART; (2) os `params_xxx_t` passados pelo `pvParameters` de cada task; (3) a tabela
de `config_tarefa_t` que o `app_main` usa para criar as tasks e guardar os handles. Também há
structs nas filas (`evento_t`, `leitura_dht_t`) e a struct compartilhada `dados_compartilhados_t`.

### Sobre o hardware e os periféricos

**21. Por que o pull-up nos botões e o que é "ativo em 0"?**
O pino fica em 3,3 V pelo resistor de 10 kΩ. Apertar o botão liga o pino ao GND, então
"apertado" = 0. O firmware também liga o pull-up interno como reforço.

**22. O que é debounce e por que 40 ms?**
O contato mecânico "pula" alguns milissegundos quando fecha ou abre, gerando vários 0 e 1. O
firmware só aceita a mudança depois que o nível fica 40 ms estável. A Nathalie usava 200 ms na
interrupção; 40 ms com varredura de 10 ms responde mais rápido.

**23. Por que trocar a interrupção (ISR) do original por varredura?**
Com a varredura dá para medir quanto tempo o botão ficou apertado (clique x segurar 1,5 s), o
que a interrupção só de borda não fazia. A varredura a cada 10 ms custa muito pouco e não perde
clique, porque qualquer aperto humano dura bem mais que 10 ms.

**24. Por que média de 16 leituras no ADC, sem a maior e a menor?**
O ADC do ESP32 é ruidoso. Descartar os extremos tira picos de ruído; a média estabiliza o valor
e a barra da vazão não fica tremendo.

**25. Por que o PWM é de 200 Hz e não 5 kHz?**
O PWM passa por um optoacoplador PC817, que demora dezenas de microssegundos para desligar. Em
frequência alta o MOSFET ficaria muito tempo meio ligado (região linear) e esquentaria. A
200 Hz o tempo de transição é pequeno perto do período.

**26. Para que a rampa no PWM?**
Partida e parada suaves: não dá golpe de aríete na tubulação nem pico de corrente no MOSFET
e na fonte.

**27. Para que o optoacoplador no relé e no PWM?**
Isolação: o ESP32 só acende o LED dentro do PC817. O lado de potência (12–18 V, bobina do
relé, carga) fica eletricamente separado, então um surto na carga não volta para o
microcontrolador.

**28. Para que o diodo no relé?**
A bobina é indutiva. Quando o transistor corta, ela gera um pico de tensão reverso; o diodo de
roda livre absorve esse pico e protege o transistor.

**29. Como o DHT11 é lido?**
Protocolo de 1 fio feito por software: o ESP32 puxa a linha para 0 por 20 ms, solta, o sensor
responde e manda 40 bits. Cada bit é medido pelo tempo em nível alto (~27 µs = 0, ~70 µs = 1).
Essa parte (~5 ms) roda numa seção crítica (sem interrupções no núcleo) para não errar o tempo.
Os 5 bytes são umidade, temperatura e um checksum que confere se chegou certo.

**30. A temperatura da água gelada é medida?**
Não. A placa não tem sensor dentro do reservatório, então ela é **estimada** por um modelo
térmico que parte da temperatura ambiente do DHT11 (perda de calor pela lei de Newton,
resfriamento quando o relé está ligado, aquecimento quando sai água gelada). Por isso aparece
sempre com "~" e "estim." na tela. Num produto real colocaria um sensor (NTC ou DS18B20) no
reservatório, e a mesma `task_refrig` usaria a medida no lugar do modelo.

**31. Por que a água natural é a temperatura ambiente?**
O reservatório de água natural não tem aquecimento nem refrigeração, então fica em equilíbrio
com o ar em volta. O DHT11 mede o ar, então essa é a temperatura da água natural.

**32. O que é a histerese do termostato?**
Ligar em um valor e desligar em outro (liga acima de 9 °C, desliga em 6 °C). Sem isso, perto
de 6 °C o relé ficaria ligando e desligando várias vezes por segundo e se desgastaria.

**33. Por que esperar 10 s para religar o relé?**
Num compressor de verdade, religar logo depois de desligar força o motor contra a pressão do
gás (o normal é esperar uns 3 minutos). No projeto o tempo foi reduzido para 10 s para a
demonstração.

**34. Por que o buzzer, o relé e o PWM não funcionam só com o USB?**
Eles são alimentados pelo lado de 12–18 V da placa (o buzzer é de 5 V, gerado a partir dessa
fonte). Pelo USB só existe a alimentação da lógica.

**35. O que a UART do J4 faz?**
Manda a cada 1 s uma linha CSV com o estado (dá para abrir no PC e fazer gráfico) e recebe
comandos de texto (`NATURAL`, `GELADA`, `PARAR`, `STATUS`). Os comandos viram eventos na mesma
fila dos botões, então a máquina de estados trata os dois do mesmo jeito.

### Sobre o projeto

**36. O que foi mantido do projeto da Nathalie?**
O funcionamento inteiro: BT1 natural, BT2 gelada, clicar de novo para, trocar direto de uma
para a outra, POT de 0 a 100 %, bipe de 100 ms a cada clique, a conta da piscada do LED (500 ms
a 80 ms), o log a cada 500 ms no monitor serial e o nome dos estados.

**37. O que mudou em relação ao original?**
Laço único virou 11 tasks com mutex, filas, semáforo e notificação. Entraram a chave DIP
(liga/desliga com suspensão de tasks), o DHT11 (água natural), o relé (refrigeração com
termostato), o PWM (válvula com rampa), o OLED, a UART, o copo que enche conforme a vazão
e o limite de 60 s. Os botões passaram
de interrupção para varredura com debounce e pressão longa.

**38. Por que o LED de fluxo sumiu?**
Ele não sumiu: virou o próprio LED da água escolhida. O verde pisca no ritmo da vazão quando
sai água natural e o azul quando sai gelada. Assim o terceiro LED (vermelho) ficou livre para
mostrar a refrigeração.

**39. Por que a máquina de estados não mexe nos pinos?**
Desacoplamento: a `task_estado` só decide ("está servindo gelada"); cada periférico tem a sua
task que aplica. Assim cada parte pode ser mudada ou testada sem mexer nas outras, e um
periférico lento não atrasa a decisão.

**40. Se eu quiser mudar o tempo máximo, a temperatura alvo ou as cores dos LEDs?**
Tudo está em `main/config_bebedouro.h` (`TEMPO_MAX_SERVINDO_S`, `COPO_ML`,
`VAZAO_MAX_ML_POR_S`, `GELADA_ALVO_C`,
`LED_VERMELHO`/`LED_VERDE`/`LED_AZUL`...). Os períodos e as prioridades das tasks estão nos
structs e na tabela do `main/main.c`. Os pinos estão em
`components/placa_pinos/include/placa_pinos.h`.

---

## Parte 5. Mapa dos arquivos (onde procurar cada coisa)

| Quero ver... | Arquivo |
|---|---|
| Os números dos GPIOs | `components/placa_pinos/include/placa_pinos.h` |
| A configuração dos pinos por struct | `main/placa.c` → `configurar_perifericos()` |
| A criação das tasks, structs de parâmetro e handles | `main/main.c` e `main/tarefas.h` |
| A struct compartilhada, filas, mutex e semáforo | `main/bebedouro.h` e `main/bebedouro.c` |
| A rotina de desligamento/ligamento | `main/bebedouro.c` |
| A máquina de estados | `main/tasks/task_estado.c` |
| Debounce e clique/segurar | `main/tasks/task_botoes.c` |
| Termostato e modelo térmico | `main/tasks/task_refrigeracao.c` |
| PWM com rampa | `main/tasks/task_bomba.c` |
| Piscada dos LEDs | `main/tasks/task_leds.c` |
| Sons | `main/tasks/task_buzzer.c` |
| Telas | `main/ui/telas.c` (desenhos em `main/ui/desenhos.c`) |
| Telemetria e comandos | `main/tasks/task_uart_ext.c` |
| Log e tabela de tasks | `main/tasks/task_monitor.c` |
| Todos os números ajustáveis | `main/config_bebedouro.h` |
