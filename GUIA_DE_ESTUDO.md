# Guia de estudo: máquina de pelúcia com FreeRTOS

Este guia é para **estudar e apresentar** o firmware da máquina de pelúcia. Ele explica:

1. o que cada peça da placa faz no jogo;
2. passo a passo, o que acontece desde que a placa liga até o prêmio cair na saída;
3. como o FreeRTOS organiza tudo (tasks, prioridades, filas, semáforo, mutex, notificação,
   suspensão), com trechos do código de verdade;
4. o caminho completo de um clique e de um sopro, do sensor até o LED, o buzzer e o OLED;
5. **como, onde (arquivo e função) e por quê** de cada botão, periférico, mutex, semáforo
   e fila (Parte 4, o "mapa" para estudar o código);
6. perguntas que o professor pode fazer, com respostas prontas para falar.

O resumo técnico está em `EXPLICACAO_PROJETO.md`. As telas do OLED estão em
`docs/telas_oled.png`.

---

## Parte 1. O que cada peça faz (em uma frase)

| Peça | Função no jogo | De onde veio |
|---|---|---|
| **BT1** (GPIO23) | Standby: põe a **ficha**. Partida: **troca o eixo** X/Y. Segurado 1,5 s: **MODO TESTE** | Projeto do Lucas (+ MODO TESTE) |
| **BT2** (GPIO18) | Standby: **troca o nível**. Partida: **desce a garra** | Projeto do Lucas |
| **POT** (GPIO34) | **Joystick**: meio = parada, girar = anda, mais giro = mais rápido | Lucas usava como posição; aqui virou velocidade |
| **LED vermelho** (GPIO26) | Standby: nível difícil. Partida: eixo X ativo | Lucas (cores adaptadas) |
| **LED verde** (GPIO27) | Standby: nível fácil. Partida: **radar** no difícil, **turbo** no fácil/normal | Radar é do Lucas |
| **LED azul** (GPIO14) | Standby: nível normal. Partida: eixo Y ativo | Novo |
| **Buzzer ativo** (GPIO13) | Partituras de bipes: ficha, tic-tac, garra, prêmio, recorde, turbo | Lucas tocava notas (buzzer passivo) |
| **Chave DIP** (GPIO4) | Liga e desliga a máquina | Novo |
| **DHT11** (GPIO25) | **Soprar = GARRA TURBO**; mostra temperatura e umidade | Novo |
| **Relé K1** (GPIO19) | **Garra**: liga = fecha (eletroímã/solenoide), no máximo 9 s por minuto | Novo |
| **PWM no J5** (GPIO32) | **Motor** do carrinho e do guincho, com rampa | Novo |
| **OLED** (I2C 21/22) | Campo visto de cima, garra de lado, revelação, prêmio, telas de fliperama | Novo |
| **UART J4** (17/16) | Comandos de texto e telemetria CSV | Novo |
| **NVS** (flash) | Guarda partidas, prêmios e recorde mesmo desligada | Novo |

---

## Parte 2. Passo a passo do funcionamento

### Passo 0. Com o que alimentar a placa

Conferido no layout da placa do Gabriel:

- O ESP32 é alimentado **só pelo USB**. O pino 5V da DevKit não está ligado na placa.
- A entrada **J1 (15 a 25 V)** passa pelo fusível F1, vira **+12 V** no LM7812 e **+5 V**
  no LM7805.
- **Precisam da fonte:** relé K1 (bobina de 12 V), buzzer (5 V), saída J5 (o PC817 e o
  MOSFET puxam dos 12 V) e o +5 V do conector J4.
- **Funcionam só com o USB:** LEDs, botões, DIP, POT, DHT11, OLED e os dados do J4.
- Para **tudo** funcionar: **USB e fonte ao mesmo tempo**. Foi por isso que, no teste só
  com USB, o relé não estalou e o buzzer não tocou.

### Passo 1. A placa liga (`app_main`, em `main/main.c`)

O `app_main` faz quatro coisas, nesta ordem:

```c
configurar_perifericos();   // 1) pinos, PWM, ADC, UART, DHT11, I2C e NVS por struct (placa.c)
criar_recursos_rtos();      // 2) mutex, filas e semáforo (maquina.c)
for (...) xTaskCreatePinnedToCore(...); // 3) as 7 tasks, a partir de uma tabela
xTaskNotifyGive(handle_task_jogo);  // 4) libera a task_jogo
```

A ordem importa: os recursos do RTOS precisam existir **antes** de qualquer task tentar
usar uma fila ou o mutex. E a `task_jogo` só começa quando **todas** as tasks já foram
criadas, porque se a DIP estiver em OFF no boot ela precisa do handle da
`task_atuadores` para suspendê-la.

### Passo 2. As tasks começam

- A `task_display` mostra a **abertura**: uma ficha cai na fenda, a tela pisca e o
  letreiro "PELUCIA" acende com "PRESS START".
- A `task_entradas` lê a DIP e manda `EVT_DIP_LIGOU` ou `EVT_DIP_DESLIGOU` para a
  `task_jogo`.
- A `task_jogo` lê os recordes da **NVS** ("primeira vez" se nunca jogou).
- A `task_ambiente` espera 1,2 s (o DHT11 precisa estabilizar) e faz a primeira leitura,
  que vira a **base** da umidade e da temperatura.

### Passo 3. Chave DIP em OFF: a máquina apagada

- A `task_jogo` chama `rotina_desligamento_sistema()`: zera motor e relé, apaga os LEDs e
  **suspende a `task_atuadores`** pelo handle.
- O OLED mostra a máquina vista de frente com letreiro e vidro **apagados**, "DIP OFF",
  o símbolo de power piscando e a temperatura e umidade do DHT11.

### Passo 4. Chave DIP em ON: a máquina acesa (standby)

- `rotina_ligamento_sistema()` **retoma** a `task_atuadores` e o estado vira STANDBY.
- O OLED mostra uma tela **fixa**: a **mesma máquina, agora acesa** (lâmpadas correndo no
  letreiro e a garra passeando no vidro), com o nível, o recorde e "INSIRA FICHA!"
  piscando (alterna com a dica "BT1 ficha / BT2 nivel").
- O LED da cor do nível acende: verde = fácil, azul = normal, vermelho = difícil.

### Passo 5. BT2 no standby: escolher o nível

Cada clique passa para o próximo nível e o menu de nível aparece por 4 s: três caixas
(a escolhida fica acesa), quantas pelúcias, o tempo e o papel do LED verde.

| | Fácil | Normal | Difícil |
|---|---|---|---|
| Pelúcias | 4, visíveis | 3, visíveis | 1, **escondida** |
| LED verde | turbo ativo | turbo ativo | **radar** |
| Tempo | 30 s | 30 s | 45 s |
| Margem para pegada firme | 9 (linha reta) | 6 (linha reta) | 5 **em cada eixo** |
| Chance de escorregar (firme / raspão) | 0 % / 50 % | 15 % / 65 % | 30 % / 80 % |
| Pontos | 100 | 200 | 300 |

### Passo 6. BT1 no standby: a ficha

- Se a garra passou do limite de uso no último minuto, a ficha é **recusada** ("GARRA DESCANSANDO").
- Senão, `comecar_partida()` sorteia as pelúcias (`esp_random`, o gerador de números
  aleatórios por hardware), põe a garra no canto da saída (0, 0), zera o relógio e toca o
  som da ficha.
- Também decide se o sopro está **armado** (passo 9).

### Passo 7. Mover a garra com o POT (joystick)

A cada 50 ms a `task_entradas` lê o POT com o **filtro de média aparada**: 16 leituras do
ADC, **ordena**, joga fora as duas pontas (a menor e a maior) e tira a média das 14 do meio. Depois converte para
0 a 100 %.

A cada 20 ms a `task_jogo` transforma esse valor em **velocidade**:

```c
float pedida = jogo_velocidade_joystick(sistema.pot_pct, JOY_ZONA_MORTA,
                                        GARRA_VELOCIDADE_MIN, GARRA_VELOCIDADE_MAX);
*eixo = jogo_andar_eixo(*eixo, pedida, dt_s, &vel);
```

- POT entre **40 e 60 %** (zona morta): velocidade 0, a garra fica parada.
- Acima de 60 %: anda para frente. Abaixo de 40 %: anda para trás.
- Logo fora da zona morta ela anda devagar (6 unidades/s, para o ajuste fino). No fim do
  curso ela anda a 40 unidades/s (atravessa o campo em 2,5 s).
- `jogo_andar_eixo` faz `posição = posição + velocidade × dt` e **para no fim do trilho**
  (0 ou 100).
- O **PWM do J5** é proporcional à velocidade real: com a garra parada, o motor para.

No OLED, o campo 64×64 mostra as pelúcias, a garra com um **círculo do tamanho da
margem** e uma linha pontilhada no eixo ativo. O painel mostra `>`/`<` (devagar) ou
`>>`/`<<` (rápido) enquanto ela anda, e a posição quando está parada.

### Passo 8. BT1 na partida: trocar o eixo

BT1 alterna X e Y (LED vermelho = X, LED azul = Y). Como o POT controla a velocidade e
não a posição, **a garra não pula** quando o eixo troca. O jeito natural de jogar é:
voltar o POT para o meio, apertar BT1, girar de novo.

> **Por que mudou:** no 1º teste o POT era posição. Um POT só para dois eixos fazia a
> garra pular ao trocar de eixo. A 1ª correção foi uma trava ("encontre a garra"), que
> funcionava mas era difícil de explicar. O joystick resolve na raiz e é como funciona uma
> máquina de verdade.

### Passo 9. Soprar no DHT11: GARRA TURBO

A `task_ambiente` lê o DHT11 a cada 1 s e calcula três sinais (basta um disparar):

1. **Subida rápida:** a umidade subiu 3 pontos ou mais desde a leitura anterior.
2. **Calor:** a temperatura passou 2 °C acima da média lenta.
3. **Nível:** a umidade passou o limiar acima da média lenta (8 pontos em sala seca,
   até 3 quando a umidade se aproxima de 90 %, o limite do DHT11).

A maior fração vira a **força do sopro** (0 a 100 %), que enche o medidor do painel.

- **Histerese:** o sopro **começa** com força 100 % e só **termina** abaixo de 50 %.
- **Rearme:** a `task_jogo` só aceita um sopro **novo**. Se ao pôr a ficha o sensor
  ainda estiver "molhado" de um sopro antigo, o painel mostra **"secando"** e o turbo
  fica desarmado. Quando o sopro termina, ele arma e o medidor aparece.

```c
if (!sistema.sopro) sistema.sopro_armado = true;     // sensor secou: pode soprar
else if (sistema.sopro_armado) ativar_turbo();        // sopro novo: TURBO
```

Com turbo: a margem fica **1,5×** maior (o círculo cresce), a pegada firme **nunca
escorrega** e a de raspão escorrega só 25 %. Aparece "SOPRO! GARRA TURBO", toca o som do
turbo e, no fácil/normal, o **LED verde acende**.

> **Por que mudou:** no 2º teste a partida seguinte começava com o medidor cheio e o
> turbo ligava sozinho. Enquanto o sensor secava, o sinal piscava em volta do limiar e
> cada piscada parecia um sopro novo. Histerese + rearme resolveram.

### Passo 10. Difícil: o radar no LED verde

- A pelúcia fica **escondida** no OLED (o painel mostra "RADAR:LED").
- O LED verde pisca mais rápido quanto mais perto, como no original:
  meio período = `50 + distância × 5,5` ms.
- O radar mede **só o eixo que você está movendo**. Quando aquele eixo está dentro da
  margem (5), o LED fica **aceso fixo**. Então: acerte o X até o LED ficar fixo, troque
  para o Y e repita.
- A pegada vale se os **dois eixos** estiverem dentro da margem: `max(|dx|, |dy|) ≤ 5`.

### Passo 11. BT2 na partida (ou o tempo acaba): a garra desce

Nos últimos 10 s toca um bipe por segundo e o cronômetro pisca. Com BT2, ou quando o
tempo acaba, começam as **5 fases**, cada uma com tempo fixo (sem `delay`):

| Fase | Duração | Motor (J5) | Relé (K1) | O que acontece |
|---|---|---|---|---|
| DESCENDO | 1,4 s | 70 % | aberto | cabo desce (OLED de lado) |
| FECHANDO | 0,6 s | 0 % | **fecha** (estala) | decide: firme, raspão ou vazio |
| SUBINDO | 1,4 s | 70 % | fechado | se o sorteio disse "escorrega", a pelúcia cai na metade |
| LEVANDO | 1,1 s | 55 % | fechado | vai até a saída (OUT) |
| SOLTANDO | 0,6 s | 0 % | **abre** | a pelúcia cai na saída |

O sorteio de escorregar é feito no fechamento, mas só aparece na subida: dá suspense.

### Passo 12. Revelação e resultado

- **Revelação (2,5 s):** o campo mostra onde estavam as pelúcias, um "X" onde a garra
  desceu, a distância, a margem e a pegada.
- **Prêmio:** confete, pelúcia grande pulando, pontos contando até o total
  (`100 × nível + 5 × segundos que sobraram`) e "NOVO RECORDE!" se for o caso.
- **Derrota:** a garra vazia balançando, com "QUASE!" (escorregou) ou "ERROU!".
- Os recordes são gravados na **NVS** fora do mutex. Depois de 6,5 s, ou com qualquer
  botão, volta para o standby.

### Passo 13. Limite de uso da garra

Um eletroímã não foi feito para ficar ligado o tempo todo. A `task_atuadores` conta quanto
tempo a garra ficou **fechada no último minuto** com uma **janela deslizante**: um vetor de
60 "baldes", um por segundo (buffer circular).

- A cada 20 ms, com o relé ligado, soma 20 ms no balde do segundo atual.
- A cada segundo novo, anda uma posição e **esvazia o balde mais velho**. A soma dos 60
  baldes é o uso do último minuto.
- Uso ≥ **9 s**: a máquina entra em **DESCANSO** ("GARRA EM PAUSA") e recusa fichas.
- Uso ≤ **6,5 s**: libera de novo (histerese: sobra espaço para uma jogada, ~3,1 s).
- O OLED mostra quanto falta, calculado tirando os baldes mais velhos até a soma cair
  abaixo de 6,5 s. Na prática, 3 jogadas seguidas pedem uns 20 s de pausa.

### Passo 14. MODO TESTE (BT1 segurado 1,5 s no standby)

Como o "service mode" das máquinas de fliperama. BT1 clique passa de tela, BT1 segurado
sai, e 30 s sem botão sai sozinho.

1. **SAÍDAS:** BT2 testa LED vermelho, verde, azul, buzzer, relé K1 e motor do J5, um por
   vez (0,6 s cada). A caixinha da saída em teste acende.
2. **ENTRADAS:** BT1, BT2 e DIP ao vivo, POT em barra, DHT11 e o medidor de sopro.
3. **FreeRTOS:** tasks no chip, memória livre, tempo ligado e UART.
4. **PLACAR:** recordes da NVS e uso da garra no último minuto.

Na banca, abra o MODO TESTE antes de jogar: mostra cada periférico funcionando.

### Passo 15. DIP em OFF no meio da partida

Motor e relé desligam **na hora**, a `task_atuadores` é suspensa e o OLED volta para a
máquina apagada. No monitor, a tabela de tasks mostra `task_atuadores SUSPENSA`.

### Passo 16. UART do J4 (opcional)

Com um conversor USB-serial a 115200 8N1: `FICHA`, `NIVEL`, `EIXO`, `GARRA`, `SOPRO`,
`ZERAR`, `STATUS`. A cada 1 s sai uma linha CSV (tempo, estado, nível, garra, distância,
turbo, motor, relé, uso da garra, ambiente, umidade, recorde), pronta para plotar.
Comando errado responde com a tabela de comandos e a ajuda de cada um.

---

## Parte 3. Como funciona o RTOS neste projeto

### 3.1 Por que usar RTOS (e não um `while(1)` como no original)

No original do Lucas tudo ficava num `while(1)` com `delay(15)`. Enquanto uma animação
rodava com `delay()`, **nada mais acontecia**: botão, radar e tempo paravam.

Com o FreeRTOS cada assunto vira uma **task** independente, com sua prioridade e seu
período. O escalonador troca entre elas: enquanto a garra desce, o LED pisca, o buzzer
toca, o DHT11 é lido e o OLED anima, tudo ao mesmo tempo. Quando uma task está esperando
(`vTaskDelayUntil`, fila, semáforo), ela **não gasta CPU**.

### 3.2 As 7 tasks (agrupadas por funcionalidade)

| Task | Grupo | Prio | Período | O que faz |
|---|---|---|---|---|
| `task_entradas` | ENTRADAS | 4 | 10 ms | botões e DIP com filtro de contagem; POT a cada 50 ms (média aparada) |
| `task_jogo` | DECISÃO | 3 | 20 ms ou evento | máquina de estados, joystick, sopro, relógio, fases da garra, pontos, NVS |
| `task_ambiente` | SENSOR | 3 | 1 s | DHT11, bases, força e detecção do sopro |
| `task_atuadores` | POTÊNCIA | 2 | 20 ms | rampa do motor, relé da garra, limite de uso (janela de 60 s) |
| `task_sinalizacao` | FEEDBACK | 2 | 10 ms | 3 LEDs e sequenciador do buzzer |
| `task_display` | INTERFACE | 1 | ~80 ms ou semáforo | telas do OLED |
| `task_comunicacao` | COMUNICAÇÃO | 1 | 50 ms | comandos e CSV no J4, estado e tabela no USB |

**Prioridades:** entrada é a mais alta para nenhum clique se perder. O que é só visual
fica por último: se o OLED atrasar um quadro, o jogo não sente.

**Agrupar por funcionalidade:** em vez de uma task por periférico (o bebedouro tinha 11),
cada task é um **assunto**. A `task_atuadores` junta motor, relé e limite de uso
(potência e segurança). A `task_sinalizacao` junta LEDs e buzzer (feedback). Menos tasks =
menos pilhas na RAM e menos troca de contexto.

**Tasks do sistema:** a tela FreeRTOS do MODO TESTE mostra o total do chip. Na placa apareceram **11**:
as 7 nossas + **4 do ESP-IDF**. As candidatas são `IDLE0` e `IDLE1` (uma por núcleo, roda
quando ninguém mais está pronto), `ipc0` e `ipc1` (um núcleo pede ao outro para executar
uma função) e `esp_timer` (callbacks do relógio de alta resolução). A tabela do monitor
termina com a linha `sistema (ESP-IDF): ...`, que mostra exatamente quais existem na placa:
confira antes da banca. A task `main` do `app_main` se apaga quando ele termina.

### 3.3 Como uma task é criada: structs (igual ao Exemplo 5 da aula U2.4)

Cada task recebe um struct de parâmetros pelo `pvParameters`:

```c
static params_entradas_t config_task_entradas = {
    .periodo_ms   = 10,
    .debounce_ms  = DEBOUNCE_MS,
    .longo_ms     = BOTAO_LONGO_MS,
    .pot_a_cada   = 5,              // POT a cada 50 ms
    .pot_amostras = AMOSTRAS_ADC,   // 16
};
```

E a criação sai de uma **tabela** (`config_tarefa_t`), com função, nome, pilha,
parâmetros, prioridade, **núcleo** e onde guardar o handle:

```c
static const config_tarefa_t tarefas[] = {
    // funcao        nome             pilha  parametros            prio nucleo handle
    { task_entradas, "task_entradas", 3072, &config_task_entradas, 4,   1, &handle_task_entradas },
    { task_jogo,     "task_jogo",     4096, &config_task_jogo,     3,   1, &handle_task_jogo },
    ...
    { task_display,  "task_display",  4096, &config_task_display,  1,   0, &handle_task_display },
};
for (size_t i = 0; i < QTD_TAREFAS; i++)
    xTaskCreatePinnedToCore(t->funcao, t->nome, t->pilha_bytes, t->parametros,
                            t->prioridade, t->handle, t->nucleo);
```

`xTaskCreatePinnedToCore` é o `xTaskCreate` com um parâmetro a mais: o núcleo onde a task
vai rodar (seção 3.13).

Dentro da task, o primeiro passo é converter o ponteiro:

```c
void task_entradas(void *pvParameters) {
    params_entradas_t *params = (params_entradas_t *)pvParameters;
```

No ESP-IDF a pilha do `xTaskCreate` é em **bytes** (no FreeRTOS "puro" é em words).

### 3.4 Configuração dos pinos: structs (igual ao slide)

Em `configurar_perifericos()` (`main/placa.c`) cada grupo de pinos é configurado por um
`gpio_config_t`, com máscara de bits:

```c
gpio_config_t btn_conf = {
    .pin_bit_mask = (1ULL << PINO_BOTAO1) | (1ULL << PINO_BOTAO2) | (1ULL << PINO_CHAVE),
    .mode         = GPIO_MODE_INPUT,
    .pull_up_en   = GPIO_PULLUP_ENABLE,     // apertado = 0
    .pull_down_en = GPIO_PULLDOWN_DISABLE,
    .intr_type    = GPIO_INTR_DISABLE       // leitura por varredura, não por interrupção
};
gpio_config(&btn_conf);
```

O mesmo padrão vale para o PWM (`ledc_timer_config_t` + `ledc_channel_config_t`, 200 Hz,
10 bits), o ADC (`adc_oneshot_unit_init_cfg_t` + `adc_oneshot_chan_cfg_t`, atenuação 12 dB)
e a UART (`uart_config_t`, 115200 8N1). Todos os números de pino ficam num lugar só:
`components/placa_pinos/include/placa_pinos.h`.

### 3.5 A memória compartilhada e o mutex

Todas as tasks enxergam uma struct global `sistema` (`dados_compartilhados_t`), protegida
pelo `mutex_sistema`.

**Regra de ouro:** cada campo tem **uma task dona**, a única que escreve nele. Exemplos:
`pot_pct` é da `task_entradas`; `garra_x`, `turbo` e `sopro_armado` são da `task_jogo`;
`motor_pct`, `rele_ligado` e `garra_uso_ms` são da `task_atuadores`. Os comentários em
`maquina.h` dizem quem é dono de quê.

Quem só lê e demora (display e monitor) faz uma **cópia** rápida:

```c
void copiar_sistema(dados_compartilhados_t *destino) {
    xSemaphoreTake(mutex_sistema, portMAX_DELAY);
    *destino = sistema;               // alguns microssegundos
    xSemaphoreGive(mutex_sistema);
}
```

Assim o mutex não fica preso durante os ~25 ms de I2C do OLED.

**Por que mutex e não semáforo binário:** o mutex tem **herança de prioridade**. Se a
`task_display` (prio 1) estiver com o mutex e a `task_entradas` (prio 4) precisar dele, a
display sobe temporariamente para prio 4 até soltar, e uma task média não consegue
"atravessar" no meio (inversão de prioridade).

**Pedido × execução:** a `task_jogo` nunca mexe em pino. Ela escreve
`motor_pedido_pct` e `garra_fechada`, e a `task_atuadores` decide como aplicar (rampa,
proteção). Lógica de controle separada do driver de potência.

### 3.6 As filas

| Fila | Conteúdo | De → para |
|---|---|---|
| `fila_eventos` (10) | `evento_t {tipo, origem, instante}` | entradas e comunicação → jogo |
| `fila_sons` (6) | `som_t` | qualquer uma → sinalização |
| `fila_dht` (1) | `leitura_dht_t` (temperatura, umidade, bases, força, sopro) | ambiente → jogo |

- **Eventos:** um clique vira uma mensagem. A `task_jogo` dorme em `xQueueReceive` por até
  20 ms. Se chegar um evento ela acorda na hora; se não, faz o passo de tempo mesmo assim.
- **Sons:** `tocar_som()` usa `xQueueSend(..., 0)`: não espera. Se a fila estiver cheia,
  o som é descartado e ninguém trava.
- **DHT11:** fila de tamanho 1 escrita com `xQueueOverwrite`. Só interessa a leitura
  **mais nova**, então a anterior é substituída. É o padrão "fila com struct" do
  Exemplo 8 da aula.

### 3.7 O semáforo binário

`semaforo_tela` avisa a `task_display` que algo mudou. Ela espera assim:

```c
xSemaphoreTake(semaforo_tela, pdMS_TO_TICKS(params->quadro_ms));   // até 80 ms
```

Se a `task_jogo` der `xSemaphoreGive` (um botão, uma troca de estado), a tela redesenha
**na hora**. Se não, redesenha depois de 80 ms para as animações continuarem.

### 3.8 A notificação de task (task notification)

A `task_jogo` começa com `ulTaskNotifyTake(pdTRUE, portMAX_DELAY)` e fica parada até o
`app_main` dar `xTaskNotifyGive(handle_task_jogo)` depois de criar **todas** as tasks. É o
mecanismo mais leve do FreeRTOS para "acordar uma task específica" (não precisa criar um
objeto, usa um contador dentro da própria task).

### 3.9 Suspensão pelos handles (rotina de desligamento)

Com a DIP em OFF, `rotina_desligamento_sistema()`:

```c
xSemaphoreTake(mutex_sistema, portMAX_DELAY);
sistema.estado = ESTADO_DESLIGADO;
...
vTaskSuspend(handle_task_atuadores);   // potência parada
motor_definir_pct(0);
rele_definir(false);
apagar_todos_leds();
xSemaphoreGive(mutex_sistema);
```

- Ela segura o mutex durante a suspensão, então a `task_atuadores` não pode ser suspensa
  no meio de uma escrita na struct (ela não estaria com o mutex).
- Só a task de **potência** é suspensa. Entradas (precisa ver a DIP voltar), jogo,
  ambiente, sinalização (toca o som de desligar), display e comunicação continuam.
- Com a DIP em ON, `vTaskResume` retoma. A `task_atuadores` relê o estado físico da struct
  e a janela de uso esvazia os baldes dos segundos em que ficou suspensa.

### 3.10 `vTaskDelay` × `vTaskDelayUntil`

- `vTaskDelay(10)` espera 10 ms **a partir de agora**: se o trabalho levou 3 ms, o período
  real vira 13 ms.
- `vTaskDelayUntil(&ultimo, 10)` acorda **a cada 10 ms exatos**, descontando o tempo do
  trabalho. Todas as tasks periódicas usam ele, pela função `esperar_proximo_periodo()`.
- Depois de uma suspensão o `ultimo` fica velho e a task rodaria várias vezes seguidas
  para "alcançar". Por isso `esperar_proximo_periodo()` reinicia o marco se ficou mais de
  2 períodos atrasado.

### 3.11 O caminho completo de um clique no BT2 (descer a garra)

1. Dedo aperta BT2: o GPIO18 vai a 0 (pull-up, botão para o GND).
2. `task_entradas` (10 ms) lê o pino: o contador do filtro sobe 1 por leitura; com 4
   leituras (40 ms) o botão vira "apertado". Quando volta a zero ("solto") sem ter
   passado de 1,5 s: `enviar_evento(EVT_BT2_CLIQUE)` na `fila_eventos`.
3. `task_jogo` acorda no `xQueueReceive`, pega o mutex e, no estado JOGANDO, chama
   `descer_garra()`: estado GARRA, fase DESCENDO, `tocar_som(SOM_GARRA)`.
4. `tocar_som` põe `SOM_GARRA` na `fila_sons`; a `task_sinalizacao` toca a partitura `"xx..xx..xx..xx"`
   sem bloquear.
5. A `task_jogo` dá `xSemaphoreGive(semaforo_tela)`: a `task_display` acorda e desenha a
   garra de lado.
6. No passo de tempo a fase pede `motor_pedido_pct = 70`; a `task_atuadores` sobe o PWM do
   J5 em rampa (10 % a cada 20 ms).
7. Na fase FECHANDO a `task_jogo` faz `garra_fechada = true`; a `task_atuadores` liga o
   relé K1 (estala) e a janela de uso começa a contar o tempo de garra fechada.
8. A `task_sinalizacao` acende os 3 LEDs no fechamento e faz a "corrida" de cores no
   resto.

### 3.12 O caminho de um sopro

1. Sopro quente e úmido no DHT11.
2. `task_ambiente` (1 s) lê, calcula os três sinais e a força; força ≥ 100 % → `sopro = true`.
3. Manda a `leitura_dht_t` inteira com `xQueueOverwrite(fila_dht, ...)`.
4. `task_jogo` pega a leitura (`xQueueReceive(fila_dht, ..., 0)`, sem esperar), copia para
   a struct e, se `sopro_armado`, chama `ativar_turbo()`.
5. Turbo: aviso no OLED, `SOM_TURBO`, círculo maior, LED verde aceso (fácil/normal).

### 3.13 Dois núcleos

O ESP32 tem 2 núcleos: o **0** (PRO_CPU) e o **1** (APP_CPU). Cada task é fixada num
núcleo pela coluna `nucleo` da tabela:

| Núcleo | Tasks | Por quê |
|---|---|---|
| **1** | entradas, jogo, ambiente, atuadores, sinalização | é o **tempo real do jogo**: botões, regras, sensor, potência e feedback |
| **0** | display, comunicação (+ tasks do sistema: IDLE0, ipc0, esp_timer) | é a **interface lenta**: ~25 ms de I2C por quadro e a UART |

Assim o OLED nunca rouba tempo das tasks do jogo, que estão em outro núcleo.

**Como ver o núcleo de cada task:** a tabela do monitor (a cada 15 s) mostra a coluna
`nucleo`, lida com `xTaskGetCoreID(handle)`. Dentro de uma task, `xPortGetCoreID()` diz
em qual núcleo ela está rodando naquele instante.

**O mutex continua necessário?** Sim, por dois motivos: no mesmo núcleo uma task de
prioridade maior pode interromper outra no meio de uma escrita (preempção), e as tasks do
núcleo 0 (display, comunicação) leem a mesma struct ao mesmo tempo que as do núcleo 1. O
mutex do FreeRTOS funciona entre núcleos. O único trecho com seção crítica é o bit-bang do
DHT11 (~5 ms), que precisa de tempo exato de microssegundos.

---

## Parte 4. Mapa: como, onde e por quê

Esta parte responde, para cada coisa do projeto: **onde é configurada**, **onde é usada**
(arquivo e função) e **por que foi feita assim**. É o roteiro para ler o código.

### 4.1 Botões e chave DIP: varredura com filtro (e não interrupção)

**Caminho de um botão, do pino até o jogo:**

| Etapa | Onde | O que acontece |
|---|---|---|
| 1. Configuração | `main/placa.c`, `configurar_perifericos()` | `gpio_config_t btn_conf`: entrada, **pull-up**, `GPIO_INTR_DISABLE` |
| 2. Leitura do pino | `main/placa.c`, `botao1_pressionado()` | `gpio_get_level(...) == 0` (apertado = 0) |
| 3. Filtro | `task_entradas.c`, `filtrar()` | a cada 10 ms: contador sobe (apertado) ou desce (solto); muda o estado só nas pontas (0 ou 4) |
| 4. Clique ou longo | `task_entradas.c`, `botao_de_jogo()` | soltou antes de 1,5 s = clique; segurou 1,5 s = longo |
| 5. Evento | `maquina.c`, `enviar_evento()` | `xQueueSend(fila_eventos, ...)` |
| 6. Decisão | `task_jogo.c`, `tratar_evento()` | o mesmo clique vira ficha, troca de eixo ou próximo teste, conforme o estado |

A DIP passa pelas mesmas etapas 1 a 3 e gera `EVT_DIP_LIGOU`/`EVT_DIP_DESLIGOU`.

**Por que varredura a cada 10 ms e não interrupção?**
1. **O bounce:** um aperto gera vários pulsos em poucos ms. Com interrupção, cada pulso
   viraria uma interrupção, e ainda precisaríamos de um filtro depois.
2. **A pressão longa:** precisamos medir **quanto tempo** o botão ficou apertado (1,5 s).
   A varredura já mede isso contando períodos.
3. **Simplicidade e segurança:** dentro de uma ISR não pode `printf`, nem mutex, só funções
   `...FromISR`. Na task, o código é normal.
4. **Custo baixo:** ler 3 pinos a cada 10 ms é quase nada de CPU, e 10 ms é muito mais
   rápido que um clique humano (mais de 50 ms).

**Por que o filtro de contagem?** É o debounce por software que o Exemplo 2 da aula pede,
só que sem `vTaskDelay` no meio (a task nunca para). Um ressalto sobe e desce o contador
no meio do caminho e nunca chega a 4: não vira clique falso.

### 4.2 Cada periférico: onde é configurado, quem usa e por quê

Regra do projeto: **cada periférico tem uma única task dona**. Assim duas tasks nunca
brigam pelo mesmo pino ou barramento.

| Periférico | Configurado em (`placa.c`) | Acesso | Task dona (função) | Por quê |
|---|---|---|---|---|
| **LEDs** (26/27/14) | `gpio_config_t led_conf` | `leds_definir()` | `task_sinalizacao`, `atualizar_leds()` | só o feedback mexe nos LEDs; o estado vem da struct |
| **Buzzer** (13) | `gpio_config_t saidas_conf` | `buzzer_definir()` | `task_sinalizacao`, `tocador_passo()` | pedidos chegam pela `fila_sons`; toca sem bloquear |
| **Relé K1** (19) | `gpio_config_t saidas_conf` | `rele_definir()` | `task_atuadores` (passo 2) | potência isolada: o jogo só pede `garra_fechada` |
| **PWM J5** (32) | `ledc_timer_config_t` + `ledc_channel_config_t` (200 Hz, 10 bits) | `motor_definir_pct()` | `task_atuadores` (rampa) | o jogo pede `motor_pedido_pct`; a rampa evita pico |
| **POT** (34) | `adc_oneshot_unit_init_cfg_t` + `adc_oneshot_chan_cfg_t` (12 dB, 12 bits) | `pot_ler_bruto()` | `task_entradas`, `ler_potenciometro()` | 16 leituras ordenadas, média sem as pontas |
| **Botões e DIP** | `gpio_config_t btn_conf` | `botao1_pressionado()`... | `task_entradas` | seção 4.1 |
| **DHT11** (25) | `dht11_configurar()` (`components/dht11`) | `dht11_ler()` | `task_ambiente` | o sensor só aceita 1 leitura por segundo: task própria de 1 s |
| **OLED** (I2C 21/22) | `i2c_placa_configurar()` + `oled_configurar()` | `oled_*()` | `task_display` | só uma task usa o barramento I2C: não precisa de mutex no I2C |
| **UART J4** (17/16) | `uart_config_t` + `uart_driver_install()` | `uart_ext_enviar/receber()` | `task_comunicacao` | o driver tem buffer próprio; a task espera bytes por até 50 ms |
| **NVS** (flash) | `nvs_flash_init()` | `recordes_carregar/salvar()` (`recordes.c`) | `task_jogo` | grava no fim da partida, **fora do mutex** (a flash demora alguns ms) |

Exceção de propósito: com a DIP em OFF, `rotina_desligamento_sistema()` (`maquina.c`)
desliga relé, motor e LEDs direto, **com o mutex pego e a `task_atuadores` suspensa**,
para cortar a potência na hora.

### 4.3 Mutex, semáforo, filas e notificação: onde são criados e usados

Todos são criados em `criar_recursos_rtos()` (`main/maquina.c`), chamada pelo `app_main`
**antes** de criar as tasks.

| Recurso | Criação | Quem coloca / libera | Quem pega / espera | Por quê |
|---|---|---|---|---|
| `mutex_sistema` | `xSemaphoreCreateMutex()` | todas as tasks: `xSemaphoreGive` depois de mexer na struct | todas: `xSemaphoreTake` antes de mexer; display, sinalização e comunicação usam `copiar_sistema()` | protege a struct `sistema`; herança de prioridade |
| `fila_eventos` (10) | `xQueueCreate(10, sizeof(evento_t))` | `task_entradas` (`botao_de_jogo`, DIP) e `task_comunicacao` (`executar_comando`), via `enviar_evento()` | `task_jogo`: `xQueueReceive(..., 20 ms)` no laço | nenhum clique se perde, a ordem é mantida e o jogo dorme até ter algo |
| `fila_sons` (6) | `xQueueCreate(6, sizeof(som_t))` | `task_jogo` e as rotinas, via `tocar_som()` (timeout 0) | `task_sinalizacao`: `xQueueReceive(..., 0)` em `tocador_passo()` | quem pede o som não espera ele tocar |
| `fila_dht` (1) | `xQueueCreate(1, sizeof(leitura_dht_t))` | `task_ambiente`: `xQueueOverwrite()` | `task_jogo`: `xQueueReceive(..., 0)` | "fila com struct" (Exemplo 8): todos os campos da mesma leitura; só a mais nova importa |
| `semaforo_tela` | `xSemaphoreCreateBinary()` | `task_jogo`: `pedir_redesenho()` (`xSemaphoreGive`) quando algo muda | `task_display`: `xSemaphoreTake(..., 80 ms)` | redesenha na hora; sem aviso, redesenha por tempo |
| task notification | (não precisa criar) | `app_main`: `xTaskNotifyGive(handle_task_jogo)` | `task_jogo`: `ulTaskNotifyTake()` no início | o jogo só começa com todas as tasks criadas |
| suspensão | (handles da tabela) | `rotina_desligamento_sistema()`: `vTaskSuspend` | `rotina_ligamento_sistema()`: `vTaskResume` | DIP OFF corta a potência |

**Por que fila para eventos e mutex para o estado?** Um **evento** acontece uma vez e não
pode se perder (um clique): vai numa **fila**. Um **estado** é um valor que todo mundo lê
a qualquer hora (posição da garra, LED, temperatura): fica na **struct com mutex**.

## Parte 5. Perguntas que o professor pode fazer

### Sobre o RTOS

**1. Por que vocês usaram FreeRTOS?**
Para fazer várias coisas ao mesmo tempo sem uma travar a outra. No original, um `delay()`
na animação parava o radar e os botões. Aqui cada assunto é uma task com prioridade e
período próprios.

**2. Por que 7 tasks e não uma por periférico?**
Agrupamos por funcionalidade: entradas, decisão, sensor, potência, feedback, interface e
comunicação. Cada task é um assunto coerente, gasta menos RAM (menos pilhas) e menos troca
de contexto, e fica mais fácil de explicar.

**3. Por que a `task_entradas` tem a maior prioridade?**
Ela roda a cada 10 ms e é rápida. Se uma task pesada (como o OLED) estivesse na frente,
um clique curto poderia se perder.

**4. Por que o display tem prioridade 1?**
É só visual. Se um quadro atrasar, ninguém percebe, e ele não atrapalha o jogo.

**5. O OLED mostra 11 tasks. Vocês não tinham 7?**
São 7 nossas e 4 que o próprio ESP-IDF cria. A linha `sistema (ESP-IDF)` do monitor
lista quais são (entre `IDLE0`/`IDLE1`, uma por núcleo, `ipc0`/`ipc1`, comunicação entre
núcleos, e `esp_timer`, callbacks do relógio de alta resolução).

**6. Para que serve a task IDLE?**
Roda quando nenhuma outra está pronta. Também libera a memória de tasks apagadas e
alimenta o watchdog de tarefas.

**7. O que é o mutex e por que não usar uma variável global direto?**
Duas tasks escrevendo e lendo a mesma struct ao mesmo tempo podem ver dados pela metade.
O mutex garante que só uma mexe por vez. E cada campo tem uma task dona.

**8. Qual a diferença entre mutex e semáforo binário?**
O mutex tem dono e **herança de prioridade** (evita inversão de prioridade); é para
proteger recurso. O semáforo binário é para **sinalizar** um evento (usamos para avisar o
display).

**9. O que é inversão de prioridade?**
Uma task baixa segura o recurso, uma alta espera, e uma média roda no meio, atrasando a
alta. Com a herança de prioridade do mutex, a baixa sobe até soltar.

**10. Por que o display copia a struct em vez de segurar o mutex?**
Desenhar e mandar pelo I2C leva ~25 ms. Copiando, o mutex fica preso só alguns
microssegundos e as outras tasks não esperam.

**11. Para que servem as filas?**
Para mandar mensagens entre tasks sem variáveis soltas: eventos dos botões e da UART,
pedidos de som e leituras do DHT11.

**12. Por que a fila do DHT11 tem tamanho 1?**
Só interessa a leitura mais nova. Com `xQueueOverwrite` a antiga é substituída e o jogo
nunca usa uma leitura velha.

**13. O que acontece se a fila de sons encher?**
O som é descartado (`xQueueSend` com timeout 0). Perder um bipe é melhor do que travar
a task que pediu.

**14. Para que serve a task notification?**
Para a `task_jogo` só começar depois que todas as tasks existirem. É o mecanismo mais leve
do FreeRTOS para acordar uma task específica.

**15. Por que a `task_jogo` precisa esperar as outras?**
Se a DIP estiver em OFF no boot, ela suspende a `task_atuadores` pelo handle. Se o handle
ainda não existisse, a suspensão falharia.

**16. O que acontece quando a DIP vai para OFF?**
A `task_jogo` chama a rotina de desligamento: zera motor e relé, apaga LEDs e suspende a
`task_atuadores` pelo handle, tudo com o mutex pego.

**17. Por que só a `task_atuadores` é suspensa?**
É a única de potência. As outras precisam continuar: a de entradas para ver a DIP voltar,
o display para mostrar a máquina apagada, a sinalização para tocar o som de desligar.

**18. Qual a diferença entre `vTaskDelay` e `vTaskDelayUntil`?**
O `vTaskDelay` espera a partir de agora (o período "escorrega"). O `vTaskDelayUntil`
mantém o período exato, descontando o tempo do trabalho.

**19. Como as tasks recebem configurações?**
Por um struct de parâmetros no `pvParameters`, como no Exemplo 5 da aula. A criação sai
de uma tabela `config_tarefa_t` e os handles ficam guardados.

**20. Como a `task_jogo` faz a garra descer sem `delay`?**
Cada fase tem uma duração. A cada 20 ms ela compara o tempo desde o começo da fase com a
duração e passa para a próxima. A task nunca fica bloqueada.

**21. E os dois núcleos? Como saber em qual núcleo cada task roda?**
Cada task é fixada num núcleo com `xTaskCreatePinnedToCore`: as 5 do jogo no núcleo 1 e
as 2 de interface (OLED e UART) no núcleo 0, junto com as do sistema. O monitor mostra o
núcleo de cada uma com `xTaskGetCoreID(handle)`; dentro da task, `xPortGetCoreID()`. A
struct continua protegida por mutex, que funciona entre núcleos.

### Sobre o hardware e os periféricos

**22. Como o potenciômetro é lido? Tem filtro?**
ADC1 canal 6 (GPIO34), 12 bits, atenuação de 12 dB. A cada 50 ms lemos 16 vezes,
descartamos a maior e a menor e fazemos a média das 14 (média aparada). O ADC do ESP32 é
ruidoso e às vezes dá um pico; descartando os extremos o pico some e a média suaviza o
resto.

**23. Por que o POT é joystick e não posição?**
Um POT só controla dois eixos. Como posição, ao trocar de eixo ele estava no valor do eixo
anterior e a garra pulava. Como velocidade, o meio é "parado", e trocar de eixo não muda
nada. É como o joystick de uma máquina de verdade.

**24. Por que tem zona morta no meio?**
O POT nunca para exatamente em 50 %, e o ADC oscila. Sem zona morta a garra ficaria
andando devagar sozinha.

**25. Como funcionam os botões?**
Pull-up de 10 k na placa (e o interno também), apertado = 0. Varredura a cada 10 ms com
um **filtro de contagem**: cada leitura "apertado" sobe um contador, cada "solto" desce.
O botão só vira apertado quando o contador chega a 4 (40 ms) e só vira solto quando volta
a 0. Um ressalto sobe e desce no meio e nunca chega nas pontas. Clique = soltou antes de
1,5 s; segurou 1,5 s = pressão longa.

**26. Por que não usaram interrupção nos botões, como o original?**
A interrupção na borda não separa clique de pressão longa e sofre com o bounce. A
varredura de 10 ms é simples, não perde clique e já filtra o bounce.

**27. Como o PWM é configurado?**
LEDC, 200 Hz, 10 bits (0 a 1023), no GPIO32. Passa pelo PC817 (isolação) e pelo MOSFET do
J5. O duty muda em rampa de 10 % a cada 20 ms (partida suave).

**28. Para que a rampa?**
Um motor partindo de 0 a 100 % de uma vez puxa pico de corrente e dá tranco. A rampa
leva 200 ms de 0 a 100 %.

**29. O J5 não tem nada ligado. Então o PWM não serve?**
O sinal sai de verdade, mas sem carga não move nada. Na banca dá para ligar um motorzinho,
ventoinha ou LED com resistor no J5 (com a fonte). O MODO TESTE liga o J5 em 60 % e o
valor aparece no CSV.

**30. O relé é o quê no jogo?**
A garra: um eletroímã ou solenoide que fecha quando o relé liga. Ele estala no fechamento
e no soltar.

**31. O que é o limite de uso da garra?**
Um eletroímã não pode ficar ligado o tempo todo. A `task_atuadores` soma o tempo de garra
fechada no último minuto numa **janela deslizante** (60 baldes de 1 s num buffer
circular). Passou de 9 s, a máquina pausa e recusa fichas.

**32. Por que histerese no limite (9 s para pausar, 6,5 s para liberar)?**
Sem ela, a máquina liberaria e, na jogada seguinte, já bloquearia de novo. Com 6,5 s
sempre sobra espaço para uma jogada inteira (~3,1 s de garra fechada).

**33. Como o sopro é detectado?**
O ar do pulmão é quente e úmido. Três sinais: a umidade subir rápido (3 pontos em 1 s),
a temperatura subir 2 °C acima da média lenta, ou a umidade passar um limiar acima da
média lenta. Basta um.

**34. Por que três sinais e não só a umidade?**
No teste a sala estava com 90 a 95 % de umidade. O DHT11 só mede até 90 %, então "base +
8" nunca aconteceria. A subida rápida e o calor funcionam mesmo com a umidade alta.

**35. Por que o turbo ligava sozinho no jogo seguinte, e como resolveram?**
Depois de um sopro o sensor demora para secar; o sinal ficava em volta do limiar e cada
oscilação parecia um sopro novo. Resolvemos com **histerese** (o sopro só termina abaixo de
50 %) e **rearme** (o sensor precisa secar dentro da partida antes de um sopro valer). O
painel mostra "secando" enquanto isso.

**36. O que é a "base" do sopro?**
Uma média móvel exponencial: `base = base + 0,10 × (leitura − base)`. Ela acompanha o
clima devagar. Durante o sopro fica congelada; se o "sopro" durar mais de 40 s, era o
clima que mudou e ela é recalibrada.

**37. Como o DHT11 é lido?**
Por bit-bang no GPIO25, com uma seção crítica de ~5 ms para medir os pulsos em
microssegundos. A evolução seria usar o periférico RMT, que mede os pulsos por hardware.

**38. O que é a NVS?**
Uma área da flash do ESP32 para guardar dados que sobrevivem ao desligamento. Gravamos um
struct (partidas, prêmios, recorde) como blob no namespace `pelucia`, fora do mutex
porque gravar na flash leva alguns milissegundos.

**39. O que vai pela UART do J4?**
Comandos de texto (`FICHA`, `NIVEL`, `EIXO`, `GARRA`, `SOPRO`, `ZERAR`, `STATUS`) e uma
linha CSV por segundo, a 115200 8N1.

**40. Por que o relé e o buzzer não funcionam só com USB?**
A bobina do relé é de 12 V e o buzzer está no 5 V, e os dois vêm dos reguladores
alimentados pela fonte do J1. O ESP32 vem só do USB (o 5 V da DevKit não está ligado na
placa). Então é USB e fonte juntos.

### Sobre o projeto

**41. O que vocês mudaram em relação ao projeto do Lucas?**
RTOS com 7 tasks, pinos da placa do Gabriel, botões ativos em 0 com filtro de contagem, buzzer
ativo, POT como joystick, fases da garra sem `delay`, e o uso de OLED, DHT11, relé, PWM,
DIP, UART e NVS. E o projeto passou a compilar (o `SRCS` estava vazio).

**42. Por que o radar só no difícil?**
No fácil e no normal as pelúcias aparecem no OLED, então o radar não teria sentido; lá o
LED verde mostra o turbo. No difícil a pelúcia some e o radar é a única pista, como no
original.

**43. Por que o radar mede só um eixo no difícil?**
Você move um eixo de cada vez. Se o radar medisse a distância 2D, o LED nunca ficaria
fixo enquanto o outro eixo estivesse longe. Medindo o eixo ativo, você acerta o X até o
LED ficar fixo, troca para o Y e repete.

**44. Como a pegada é decidida?**
No fechamento: distância ≤ margem = firme; até 2× a margem = raspão; mais longe = vazio.
Depois um sorteio decide se escorrega (chance pelo nível), mostrado na subida.

**45. Onde estão as regras do jogo?**
Em `main/jogo.c`, funções puras sem RTOS e sem hardware (recebem números, devolvem números).
Dá para testar no PC e explicar cada regra sozinha.

**46. Onde mudar um número do jogo (tempo, margem, velocidade)?**
Tudo em `main/config_pelucia.h`.

**47. Quais as limitações?**
Garra física simulada no OLED, limite de uso por tempo (não mede temperatura), DHT11 lento
(1 leitura por segundo) e saturando acima de 90 %, e relé, buzzer e J5 dependem da fonte.

**48. Esse código não é igual ao da cafeteira?**
Não. A cafeteira tinha uma task por periférico, criada sem parâmetros; aqui são 7 tasks por
funcionalidade, criadas por tabela com parâmetros e handles, com suspensão e task
notification. Os botões usam filtro de contagem, o buzzer toca partituras sem bloquear, o
relé tem limite de uso por janela deslizante (não é termostato), o DHT11 detecta sopro,
o BT1 abre um MODO TESTE de fliperama e as regras estão em funções puras. Só os drivers
do OLED e do DHT11 são os mesmos, porque a placa é a mesma.

**49. Como vocês testam o hardware rapidinho?**
Pelo MODO TESTE: BT1 segurado no standby. BT2 acende cada LED, toca o buzzer, estala o
relé e liga o J5, um por vez; as outras telas mostram as entradas ao vivo, o FreeRTOS e o
placar.

---

## Parte 6. Mapa dos arquivos (onde procurar cada coisa)

| Quero ver... | Arquivo |
|---|---|
| criação das tasks, prioridades, parâmetros | `main/main.c` |
| structs de parâmetros, handles, `esperar_proximo_periodo` | `main/tarefas.h` |
| configuração dos pinos por struct | `main/placa.c` |
| números dos pinos | `components/placa_pinos/include/placa_pinos.h` |
| struct compartilhada, mutex, filas, desligamento | `main/maquina.h`, `main/maquina.c` |
| todos os números do jogo | `main/config_pelucia.h` |
| regras (joystick, distância, margem, pegada, pontos) | `main/jogo.c` |
| botões, DIP e filtro do POT | `main/tasks/task_entradas.c` |
| máquina de estados, sopro armado, fases da garra | `main/tasks/task_jogo.c` |
| detecção de sopro (DHT11) | `main/tasks/task_ambiente.c` |
| rampa, relé e limite de uso (janela deslizante) | `main/tasks/task_atuadores.c` |
| LEDs e buzzer | `main/tasks/task_sinalizacao.c` |
| OLED | `main/tasks/task_display.c`, `main/ui/telas.c`, `main/ui/desenhos.c` |
| UART e monitor | `main/tasks/task_comunicacao.c` |
| recordes na NVS | `main/recordes.c` |

---

## Parte 7. Como gravar na placa (terminal do ESP-IDF no VS Code)

```
cd projeto-bebedouro
git fetch origin
git checkout firmware-maquina-pelucia-rtos
git pull
idf.py set-target esp32      (só na primeira vez)
idf.py build flash monitor
```

Para sair do monitor: `Ctrl + ]`. Se a porta não for encontrada sozinha, use
`idf.py -p COM5 flash monitor` (troque COM5 pela porta da placa).
