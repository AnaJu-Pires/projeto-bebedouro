# Máquina de pelúcia com FreeRTOS: como funciona

## 1. De onde veio e o que mudou

O ponto de partida é o projeto `maquinaPelucia` do Lucas, um **superloop** em ESP-IDF:

- dois estados (`STANDBY` e `JOGANDO`) dentro de um `while(1)` com `delay(15)`;
- BT2 troca a dificuldade (LED verde, amarelo ou vermelho) e BT1 é a "ficha";
- na partida, o POT dá a posição de 0 a 100 no eixo escolhido e BT1 troca o eixo X/Y;
- a pelúcia fica numa posição secreta sorteada e o LED verde é um **radar** que pisca
  mais rápido quanto mais perto ela está;
- BT2 desce a garra (ou ela desce sozinha em 60 s). Se |posição − alvo| ≤ margem nos
  dois eixos, é vitória.

Esse projeto tinha alguns problemas, que foram corrigidos aqui:

| No original | Nesta versão |
|---|---|
| Superloop, sem RTOS | 7 tasks do FreeRTOS, uma por **funcionalidade** |
| Pinos de outra placa (LEDs 25/26/27, botões 18/19 com pull-down, POT 33, buzzer passivo 23) | Pinos da placa do Gabriel (tabela na seção 3) |
| Botões por interrupção na borda de subida | Varredura de 10 ms com **filtro de contagem** (integrador), separando clique de pressão longa (os botões da placa têm pull-up e são ativos em 0) |
| Buzzer passivo tocando notas com PWM | O buzzer da placa é **ativo**, então as músicas viraram **partituras de texto** (`"xx..xx"`) |
| `delay()` nas animações travava tudo por segundos | A descida da garra é feita em **fases com tempo**, e o resto continua funcionando |
| Ao trocar de eixo, a posição "pulava" para onde o POT estava | O POT virou **joystick de velocidade**: trocar de eixo não faz a garra pular |
| Sem OLED, relé, DHT11, DIP, UART e NVS | Todos usados, com um papel de verdade no jogo |
| `main/CMakeLists.txt` com `SRCS` vazio (não compilava) | Compila sem avisos no ESP-IDF 5.5.6 |

## 2. Como se joga

1. **Chave DIP em ON** liga a máquina. O OLED mostra a máquina **acesa** esperando a ficha.
2. **BT2** troca a dificuldade. O LED da cor acende: verde = FÁCIL, azul = NORMAL,
   vermelho = DIFÍCIL.
3. **BT1** é a ficha e começa a partida (30 s; 45 s no difícil). As pelúcias são
   sorteadas no campo. No fácil e no normal elas aparecem no OLED; no **difícil há uma
   pelúcia escondida** (a "pelúcia secreta" do original).
4. O **POT é o joystick** da máquina (controla a **velocidade**, não a posição):
   - POT no **meio** (40 a 60 %) = garra **parada**;
   - girou para **cima de 60 %** = a garra anda para frente; para **baixo de 40 %** = anda
     para trás. Quanto mais girar, mais rápido (de 6 até 40 unidades por segundo);
   - no fim do trilho (0 ou 100) ela para sozinha.
   **BT1** troca o eixo (LED vermelho = X, LED azul = Y). Como o POT não guarda posição,
   trocar de eixo **não faz a garra pular** e não há nada para "encontrar": volte o POT
   para o meio, troque o eixo e gire de novo. O OLED mostra `>`/`<` (devagar) ou `>>`/`<<`
   (rápido) enquanto ela anda, e a posição quando ela está parada.
   O PWM do J5 é proporcional a essa velocidade: o motor do carrinho gira junto.

   **Filtro do POT:** o ADC do ESP32 tem ruído e às vezes dá um pico. A cada 50 ms a
   `task_entradas` lê o ADC **16 vezes**, **ordena** as leituras, descarta as duas pontas
   (a **menor e a maior**) e tira a **média das 14** do meio (média aparada). O pico cai
   numa ponta e some, e o ruído normal é suavizado.
5. O **LED verde** muda de papel conforme o nível:
   - **Difícil:** é o **radar**, como no original, e a única pista. Ele mede **só o eixo
     que você está movendo**: pisca mais rápido quanto mais perto e fica aceso fixo
     quando aquele eixo está dentro da margem. Acerte o X até o LED ficar fixo, troque
     para o Y e faça o mesmo.
   - **Fácil e normal:** as pelúcias já aparecem no OLED, então ele não é radar. Ele
     **acende quando a GARRA TURBO está ativa**.
6. **Soprar no DHT11** durante a partida ativa a **GARRA TURBO**: a margem fica 1,5 vez
   maior e a pegada firme não escorrega. Um **medidor de sopro** no painel mostra quanto
   falta. Quando ativa, aparece "SOPRO! GARRA TURBO" no rodapé, "TURBO!" no painel e o
   círculo da margem cresce.
7. **BT2** desce a garra. Se o tempo acabar, ela desce sozinha.
8. A garra desce, fecha, sobe (a pelúcia **pode escorregar**), leva até a saída e solta.
9. O OLED **revela onde as pelúcias estavam** (2,5 s), com um "X" onde a garra desceu.
   Depois aparece o resultado com os pontos. Recorde, partidas e prêmios ficam na NVS.
10. **BT1 segurado 1,5 s** no standby abre o **MODO TESTE** do fliperama (seção 10).

### Dificuldades

| | Fácil | Normal | Difícil |
|---|---|---|---|
| LED no standby | verde | azul | vermelho |
| Pelúcias no campo | 4, visíveis | 3, visíveis | 1, **escondida** |
| LED verde na partida | turbo ativo | turbo ativo | **radar** |
| Tempo da partida | 30 s | 30 s | 45 s |
| Margem para pegada firme | 9 (linha reta) | 6 (linha reta) | 5 **em cada eixo** |
| Chance de escorregar com pegada firme | 0 % | 15 % | 30 % |
| Chance de escorregar "de raspão" (até 2× a margem) | 50 % | 65 % | 80 % |
| Pontos do prêmio | 100 | 200 | 300 |

No fácil e no normal a distância é em linha reta (Pitágoras), que é o círculo do OLED.
No difícil vale a regra do original: os **dois eixos** precisam estar dentro da margem,
ou seja, `max(|dx|, |dy|) ≤ 5`.

Os pontos são `100 × nível + 5 × segundos que sobraram`. Com turbo, a margem é 1,5×,
a pegada firme nunca escorrega e a de raspão escorrega só 25 % das vezes.

## 3. Hardware: o que cada periférico faz

| Periférico | GPIO | Uso |
|---|---|---|
| BT1 (SW1) | 23 | ficha / troca eixo / MODO TESTE (pull-up, apertado = 0) |
| BT2 (SW2) | 18 | dificuldade / desce a garra |
| Chave DIP (SW3) | 4 | liga/desliga: suspende a task de potência e zera as saídas |
| POT (RV1) | 34, ADC1_CH6 | **joystick**: meio = parada, girar = anda (mais giro = mais rápido) |
| LED1 / LED2 / LED3 | 26 / 27 / 14 | vermelho / verde / azul (ordem em `config_pelucia.h`) |
| Buzzer ativo BZ1 | 13 (Q2) | partituras: ficha, tic-tac, garra, prêmio, recorde, turbo... |
| Relé K1 | 19 (PC817 + Q3) | **garra**: liga = eletroímã/solenoide fecha a garra |
| PWM J5 | 32 (PC817 + MOSFET) | **motor** do carrinho e do guincho, 200 Hz, com rampa |
| DHT11 | 25 | **detector de sopro** (umidade) e temperatura ambiente |
| OLED 128×64 | SDA 21 / SCL 22 | telas do jogo |
| UART2 (J4) | TX 17 / RX 16 | comandos e telemetria, 115200 8N1 |
| NVS (flash interna) | - | placar permanente |

**Alimentação (conferida no layout da placa):** o ESP32 é alimentado **só pelo USB**
(o pino 5V da DevKit não está ligado na placa). A entrada J1 (15 a 25 V) passa pelo
fusível F1 e vira **+12 V** no LM7812 e **+5 V** no LM7805.
- **Precisa da fonte:** relé K1 (bobina de 12 V), buzzer (5 V), saída J5 (o PC817 e o
  MOSFET puxam dos 12 V) e o +5 V do conector J4.
- **Funciona só com o USB:** LEDs, botões, DIP, POT, DHT11, OLED e os dados do J4.
- Para tudo funcionar: **USB e fonte ao mesmo tempo**.

Todos os números de pino estão só em `components/placa_pinos/include/placa_pinos.h`.
A configuração é feita por struct em `configurar_perifericos()` (`main/placa.c`), como
no Exemplo 5 da aula U2.4.

## 4. Organização do código

```
main/
  main.c              tabela de criação das tasks (config_tarefa_t) e app_main
  config_pelucia.h    TODOS os números do jogo (tempos, margens, chances, limiares)
  placa.c / placa.h   configuração por struct e funções de acesso ao hardware
  maquina.c / .h      struct compartilhada, mutex, filas, semáforo, desligamento
  jogo.c / jogo.h     regras do jogo em funções puras (sem RTOS, sem hardware)
  recordes.c / .h     placar na NVS
  tarefas.h           structs de parâmetros, handles e protótipos das tasks
  tasks/task_*.c      as 7 tasks
  ui/desenhos.c       pelúcias, garra de cima e de lado, máquina de frente, moeda, confete, ícones
  ui/telas.c          uma função por tela do OLED
components/           drivers do OLED e do DHT11 e o mapa de pinos (os mesmos do bebedouro)
```

O arquivo `jogo.c` não sabe nada de FreeRTOS. Recebe números e devolve números (sortear
pelúcias, distância, margem, pegada, chance de escorregar, pontos). Assim cada regra
pode ser explicada sozinha, separada da parte de tempo real.

## 5. As 7 tasks (agrupadas por funcionalidade)

| Task | Grupo | Prio | Núcleo | Período | O que faz |
|---|---|---|---|---|---|
| `task_entradas` | ENTRADAS | 4 | 1 | 10 ms | BT1, BT2 e DIP com filtro de contagem (clique e pressão longa); POT a cada 50 ms (16 amostras ordenadas, sem as pontas) |
| `task_jogo` | DECISÃO | 3 | 1 | 20 ms ou evento | máquina de estados, física da garra, relógio, fases da garra, pontos, NVS |
| `task_ambiente` | SENSOR | 3 | 1 | 1 s | DHT11: temperatura, umidade, base da umidade e detecção de sopro |
| `task_atuadores` | POTÊNCIA | 2 | 1 | 20 ms | rampa do PWM do motor, relé da garra e limite de uso da garra (janela de 60 s) |
| `task_sinalizacao` | FEEDBACK | 2 | 1 | 10 ms | padrões dos 3 LEDs e sequenciador do buzzer (sem delay bloqueante) |
| `task_display` | INTERFACE | 1 | 0 | ~80 ms ou semáforo | desenha as telas no OLED |
| `task_comunicacao` | COMUNICAÇÃO | 1 | 0 | 50 ms | comandos e telemetria no J4, linha de estado e tabela de tasks no USB |

**Por que essas prioridades:** entradas são as mais altas para nenhum clique se perder.
Decisão e sensor vêm depois, atuadores e feedback em seguida, e o que é só visual
(OLED, monitor serial) fica por último. Se o OLED atrasar um quadro, o jogo não sente.

**Por que dois núcleos:** o ESP32 tem dois núcleos (0 = PRO_CPU, 1 = APP_CPU). As tasks
são criadas com `xTaskCreatePinnedToCore`, e a tabela `config_tarefa_t` em `main.c` tem
uma coluna `nucleo`. O jogo inteiro (entradas, decisão, sensor, potência e feedback) fica
no **núcleo 1**; o que é só interface (OLED e serial) fica no **núcleo 0**, junto com as
tasks do ESP-IDF. Assim os ~25 ms de I2C de cada quadro do OLED nunca atrasam um clique.
O mutex continua necessário, porque agora duas tasks podem rodar **ao mesmo tempo** em
núcleos diferentes. Para provar na banca: a tabela do monitor mostra o núcleo de cada
task (`xTaskGetCoreID`) e a tela FreeRTOS do MODO TESTE também.

**Por que agrupar:** antes era uma task por periférico (o bebedouro tinha 11). Aqui cada
task é um **assunto**. Por exemplo, a `task_atuadores` concentra tudo que é potência e
segurança (motor + relé + limite de uso), e a `task_sinalizacao` junta LEDs e buzzer
porque os dois são feedback para o jogador. Menos tasks significa menos pilhas na RAM e
menos troca de contexto, e cada uma é mais fácil de explicar.

### Quantas tasks aparecem no total

A tela FreeRTOS do MODO TESTE e a tabela do monitor mostram `uxTaskGetNumberOfTasks()`, que
conta **todas** as tasks do chip, não só as nossas. Na placa apareceram **11**: as
**7 da aplicação** e mais **4 criadas pelo próprio ESP-IDF**. As candidatas são:

| Task do sistema | Para que serve |
|---|---|
| `IDLE0` e `IDLE1` | uma por núcleo; roda quando nenhuma outra está pronta e libera a memória de tasks apagadas |
| `ipc0` e `ipc1` | uma por núcleo; deixa um núcleo pedir para o outro executar uma função (usado por drivers e pelo Wi-Fi/flash) |
| `esp_timer` | executa os callbacks do `esp_timer` (o relógio de alta resolução que `agora_ms()` usa) |

Quais delas existem depende da versão e da configuração do ESP-IDF. Para não ter dúvida
na banca, a tabela do monitor (a cada 15 s) termina com a linha `sistema (ESP-IDF): ...`,
que procura cada uma pelo nome (`xTaskGetHandle`) e mostra exatamente as que existem na
placa. A task `main`, que roda o `app_main`, apaga a si mesma quando o `app_main` termina,
e a task de software timers do FreeRTOS (`Tmr Svc`) só é criada quando o código usa
`xTimerCreate`, o que não é o caso aqui.

## 6. Comunicação entre as tasks

> Mapa completo de **como, onde (arquivo e função) e por quê** de botões, periféricos,
> mutex, filas e semáforo: `GUIA_DE_ESTUDO.md`, Parte 4.

| Recurso | Tipo | De → para | Para quê |
|---|---|---|---|
| `mutex_sistema` | mutex | todas | protege a struct `sistema` |
| `fila_eventos` | fila de struct `evento_t` | entradas, comunicação → jogo | botões, DIP e comandos da UART |
| `fila_sons` | fila de `som_t` | jogo → sinalização | pedir um som sem esperar ele tocar |
| `fila_dht` | fila de struct (tamanho 1, `xQueueOverwrite`) | ambiente → jogo | leitura mais nova do DHT11 com o sopro |
| `semaforo_tela` | semáforo binário | jogo → display | redesenhar na hora quando algo muda |
| task notification | `xTaskNotifyGive` | app_main → jogo | só começa depois que todas as tasks existem |

**Regra de ouro:** cada campo da struct `sistema` tem **uma única task dona**, a única
que escreve nele (os comentários em `maquina.h` mostram quem é). As outras só leem. O
display e o monitor fazem `copiar_sistema()`: pegam o mutex, copiam a struct inteira e
soltam. Assim o mutex fica preso só alguns microssegundos, e não os ~25 ms do I2C.

**Separação pedido × execução:** a `task_jogo` nunca mexe em pino. Ela escreve
`motor_pedido_pct` e `garra_fechada` na struct, e a `task_atuadores` decide como aplicar
(rampa, proteção). É o mesmo padrão de um sistema real, em que a lógica de controle e
o driver de potência ficam separados.

## 7. Máquina de estados (task_jogo)

```
            DIP ON                 BT1 (ficha)               BT2 ou tempo
 DESLIGADO --------> STANDBY ------------------> JOGANDO -----------------> GARRA
     ^              ^  |  ^  ^                                                |
     | DIP OFF      |  |  |  | garra liberada                        5 fases  |
     | (de qualquer |  |  |  +------------ DESCANSO <---+                    v
     |  estado)     |  |  +--------- (6,5 s ou botão) --+------------ RESULTADO
                    |  | BT1 1,5 s                  garra usada demais
                    |  v
                    +- TESTE  (BT1 1,5 s de novo ou 30 s parado)
```

A `task_jogo` espera um evento na fila por até 20 ms. Chegando ou não, ela faz um
"passo de tempo":

- **JOGANDO:** transforma o POT em velocidade (`jogo_velocidade_joystick`) e anda o eixo
  escolhido (`jogo_andar_eixo`, que para no fim do trilho). Calcula a pelúcia mais próxima e a distância (linha reta no
  fácil/normal, pior eixo no difícil) e a distância do radar (no difícil, só o eixo
  ativo). Vê se chegou um sopro novo, conta o relógio (bipe por segundo
  nos últimos 10 s) e desce a garra sozinha quando o tempo acaba.
- **GARRA:** 5 fases, cada uma com duração fixa (sem `delay`):

| Fase | Duração | Motor (J5) | Relé (K1) | O que acontece |
|---|---|---|---|---|
| DESCENDO | 1,4 s | 70 % | aberto | cabo desce no OLED |
| FECHANDO | 0,6 s | 0 % | **fecha** | decide a pegada: firme, raspão ou vazio |
| SUBINDO | 1,4 s | 70 % | fechado | se o sorteio disse "escorrega", a pelúcia cai na metade |
| LEVANDO | 1,1 s | 55 % | fechado | garra vai até a saída (OUT) |
| SOLTANDO | 0,6 s | 0 % | **abre** | pelúcia cai na saída e vira prêmio |

O sorteio de escorregar é feito **no fechamento**, mas só aparece **na subida**. Isso
dá suspense e imita a garra fraca das máquinas de verdade.

## 8. DHT11: soprar = GARRA TURBO

**Ideia:** o ar que sai do pulmão é quente (~34 °C) e quase saturado de vapor d'água.
Soprando no DHT11, a umidade e a temperatura que ele mede sobem.

**O que deu errado no primeiro teste:** a umidade estava em 90 a 95 %. O DHT11 só mede de
20 a 90 % (erro de ±5 %), então ele estava **saturado**. A regra antiga pedia
"base + 8 pontos", o que daria 98 a 103 %, um valor que ele não mede. Além disso, depois de
muitos sopros a água condensa no sensor e ele fica "preso" lá em cima por alguns minutos.

**Como a `task_ambiente` detecta agora** (basta UM dos três sinais):

1. **Subida rápida:** a umidade subiu **3 pontos ou mais** desde a leitura anterior
   (1 s antes). Não importa quanto a umidade já está, então funciona em sala úmida.
2. **Calor:** a temperatura passou **2 °C** acima da média lenta da temperatura.
3. **Nível:** a umidade passou o limiar acima da média lenta da umidade (a "base"). O
   limiar é 8 pontos em sala seca e diminui até 3 quando a base chega perto de 90 %.

As médias lentas são médias móveis exponenciais: `base = base + 0,10 × (leitura − base)`.
Durante o sopro elas ficam congeladas, senão subiriam junto e o sopro "sumiria".

**Histerese:** o sopro **começa** quando a força chega a 100 % e só **termina** quando
cai abaixo de 50 %. Sem isso, enquanto o sensor "seca" ele fica perto do limiar e o sinal
pisca liga/desliga, e cada piscada parecia um sopro novo. Se o
"sopro" durar mais de 40 s, era o ambiente que mudou, e as bases são recalibradas.

Cada sinal vira uma fração (1,0 = dispara). A maior delas é o **medidor de sopro**
(`forca_sopro_pct`), a barrinha ao lado do ícone de vento no painel da partida. Ela vai
para a `fila_dht` junto com a leitura, num struct só.

**Rearme (só vale sopro NOVO):** no 2º teste, depois de ganhar com turbo, a partida
seguinte já começava com o medidor cheio e o turbo ligava sozinho, porque o sensor ainda
estava "molhado" do sopro anterior. Agora a `task_jogo` guarda `sopro_armado`:
- ao pôr a ficha, se o sensor ainda indica sopro, o turbo começa **desarmado** e o painel
  mostra "secando" no lugar do medidor;
- quando o sopro termina (força abaixo de 50 %), ele **arma** e o medidor aparece;
- só então um sopro liga o turbo, uma vez por partida.
Quem soprou antes de pôr a ficha não ganha turbo.

**Dica:** sopre de perto e com força por 1 a 2 s. Se o sensor ficar molhado (umidade
"travada" em 90 % ou mais), espere ele secar, ou use o comando `SOPRO` pela UART do J4.

## 9. Limite de uso da garra (relé K1)

Um eletroímã ou solenoide não foi feito para ficar ligado o tempo todo. A máquina limita
quanto tempo a garra pode ficar **fechada por minuto**, como um "ciclo de trabalho".

**Como a `task_atuadores` conta:** uma **janela deslizante de 60 s** feita com um vetor de
60 "baldes", um por segundo (buffer circular):

```
baldes: [ 0 | 0 | 620 | 1000 | 1000 | 480 | 0 | ... ]   ms de garra fechada em cada segundo
               ^ mais velho                     ^ segundo atual
```

- A cada 20 ms, se o relé está ligado, soma 20 ms no balde do segundo atual.
- Quando começa um segundo novo, anda uma posição e **esvazia** o balde mais velho
  (que tem mais de 60 s). Assim a soma dos 60 baldes é sempre o uso do **último minuto**.
- Passou de **9 s** por minuto: `garra_descanso = true`. Depois do resultado a máquina
  vai para **DESCANSO** e recusa fichas (som de negado).
- Só libera quando o uso cai para **6,5 s** (histerese: sobra espaço para mais uma jogada,
  que fecha a garra ~3,1 s).
- **Quanto falta** sai do próprio vetor: a task vai "tirando" os baldes do mais velho
  para o mais novo até a soma ficar abaixo de 6,5 s.
- Na prática, **3 jogadas rápidas seguidas** pedem uns 20 s de pausa.
- Com a DIP em OFF a task fica suspensa. Na volta, os segundos que passaram esvaziam os
  baldes correspondentes (mais de 60 s parado = janela zerada).

## 10. OLED

Imagem com todas as telas: [docs/telas_oled.png](docs/telas_oled.png). O estilo é de
**fliperama**:

- **Desligada (DIP OFF):** a máquina vista de frente, com o letreiro "PELUCIA" e o vidro
  apagados, "DIP OFF", o símbolo de power piscando devagar, e a temperatura e a umidade.
- **Abertura:** uma ficha cai na fenda, a tela pisca e o letreiro acende com lâmpadas
  correndo e "PRESS START".
- **Standby (máquina acesa):** uma tela **fixa**, sem trocar de cena. À esquerda, a mesma
  máquina da tela DIP OFF, agora **acesa**: lâmpadas correndo em cima do letreiro e a
  garra passeando no trilho, subindo e descendo o cabo. À direita, o nível, o recorde
  com o troféu e "INSIRA FICHA!" piscando (alterna com a dica "BT1 ficha / BT2 nivel").
  A ideia: DIP OFF = máquina apagada; DIP ON = a mesma máquina acesa esperando.
- **Menu de nível:** aparece por 4 s quando você aperta BT2. Mostra os 3 níveis em caixas
  (a escolhida fica acesa), quantas pelúcias, o tempo e o papel do LED verde.
- **Jogando (vista de cima):** campo 64×64 com as pelúcias (urso, coelho, gato), a mira
  da garra e um **círculo do tamanho da margem**. No **difícil** a pelúcia fica escondida
  e a pista é o LED verde. Uma linha pontilhada mostra o eixo que o POT move. À direita
  ficam o cronômetro, a letra do nível, o eixo com a posição (ou a seta `>`/`>>` do
  sentido enquanto anda), a margem (ou "RADAR:LED" no difícil) e o **medidor de sopro**
  ("secando" até o sensor secar, "TURBO!" quando ativo).
- **Garra (vista de lado):** trilho, carrinho, cabo, garra abrindo e fechando, monte de
  pelúcias, saída OUT, pelúcia presa, escorregando ou caindo na saída.
- **Revelação:** o mesmo campo mostrando as pelúcias, um "X" onde a garra desceu, a
  distância, a margem e a pegada (vazio, raspão, firme).
- **Prêmio:** confete caindo, a pelúcia ganha em tamanho grande pulando e os pontos
  "contando" até o total, com "NOVO RECORDE!" piscando.
- **Derrota:** a garra vazia balançando no cabo, com "QUASE!" ou "ERROU!" e o motivo.
- **Garra em pausa (descanso):** a garra aberta balançando, **quanto falta para liberar**
  (em segundos, calculado pela janela) e o uso do último minuto em barra.
- **Letreiro do topo e rodapé:** as telas de texto usam uma faixa acesa no topo (como a
  marquise do fliperama) e um rodapé tracejado com a dica dos botões.

### MODO TESTE (BT1 segurado 1,5 s no standby)

Toda máquina de fliperama tem um "service mode" para o técnico conferir as peças. Aqui
são 4 telas (BT1 clique = próxima, BT1 segurado = sai, 30 s sem botão = sai sozinho):

1. **SAÍDAS:** BT2 roda o teste: LED vermelho, verde, azul, buzzer, relé K1 e motor no J5,
   um por vez (0,6 s cada). A caixinha da saída em teste fica acesa.
2. **ENTRADAS:** BT1, BT2 e DIP ao vivo, POT em barra, DHT11 (temperatura, umidade, base)
   e o medidor de sopro.
3. **FreeRTOS:** tasks no chip, memória livre, tempo ligado e contadores da UART.
4. **PLACAR (NVS):** recorde, partidas, prêmios e uso da garra no último minuto.

É também a melhor forma de **demonstrar o hardware na banca** antes de jogar.

## 11. UART (J4) e monitor serial

Pelo J4, a 115200 8N1:

| Comando | Efeito |
|---|---|
| `FICHA` | põe ficha (igual ao BT1 no standby), como um moedeiro externo faria |
| `NIVEL` | troca a dificuldade |
| `EIXO` | troca o eixo na partida |
| `GARRA` | desce a garra |
| `SOPRO` | simula um sopro (turbo) |
| `ZERAR` | apaga os recordes da NVS (só no standby) |
| `STATUS` | envia o cabeçalho e uma linha CSV na hora |

A cada 1 s sai uma linha CSV com tempo, estado, nível, garra X/Y, distância, turbo,
motor, relé, uso da garra, ambiente, umidade, base, prêmios e recorde, pronta para plotar.

No USB (monitor serial) sai a mesma linha de estado do original ("Tempo | Movendo |
Garra -> X , Y | Distancia") e, a cada 15 s, a tabela das tasks com prioridade, situação
(SUSPENSA aparece com a DIP em OFF) e pilha livre.

## 12. NVS (recordes)

`recordes.c` grava uma struct (`partidas`, `premios`, `melhor_pontos`,
`melhor_dificuldade`) como blob no namespace `pelucia`. A gravação acontece no fim de
cada partida, **fora do mutex**, porque escrever na flash leva alguns milissegundos.
Desligando e ligando a placa, o recorde continua lá.

## 13. Roteiro de demonstração (banca)

Antes de tudo, ligue **USB e fonte** (sem a fonte não há relé, buzzer nem J5).
1. Ligue com a DIP em OFF: o fliperama apagado. Passe a DIP para ON: som de ligar e a
   máquina acende.
2. BT2 algumas vezes: o LED troca de cor e aparece o menu de nível.
3. BT1 (ficha) no NORMAL: mostre o campo com as pelúcias, use o POT como joystick (meio =
   parado, mais giro = mais rápido) e troque o eixo com BT1: a garra não pula.
4. **Sopre no DHT11:** o medidor enche, aparece "SOPRO! GARRA TURBO", o círculo cresce e
   o LED verde acende.
5. BT2: garra desce, relé estala ao fechar, motor gira, pelúcia escorrega ou sai no OUT.
6. Mostre a revelação, o resultado e o recorde. Segure BT1 para abrir o **MODO TESTE**:
   BT2 testa as saídas uma por uma; BT1 passa para Entradas, FreeRTOS e Placar.
7. Jogue uma no DIFÍCIL: a pelúcia some e o LED verde vira radar do eixo ativo. Acerte o
   X até o LED ficar fixo, troque para o Y e repita. A revelação mostra onde ela estava.
8. Jogue 3 vezes rápido: aparece "GARRA EM PAUSA" (limite de uso da garra).
9. Durante a partida, passe a DIP para OFF: motor e relé param na hora e a tabela de
   tasks mostra `task_atuadores SUSPENSA`.
10. No J4 (conversor USB-serial), mande `FICHA`, `SOPRO` e `GARRA`.

## 14. O que este projeto NÃO repete da cafeteira

Na banca anterior o professor achou o código parecido com o da cafeteira. Aqui está o que
é diferente, para responder com segurança:

| Assunto | Cafeteira | Máquina de pelúcia |
|---|---|---|
| Divisão em tasks | 10 tasks, **uma por periférico** | 7 tasks, **uma por funcionalidade** |
| Criação das tasks | `xTaskCreate` direto, sem parâmetros, sem handles | **tabela** `config_tarefa_t`, struct de parâmetros no `pvParameters` e handles guardados (Exemplo 5) |
| Desligar pela DIP | tasks continuam rodando | `vTaskSuspend` da task de potência pelo handle |
| Início | tasks começam soltas | **task notification**: a `task_jogo` espera o `app_main` |
| Botões | debounce por tempo da última mudança | **filtro de contagem** (integrador) |
| Buzzer | task bloqueada em `vTaskDelay` por bipe | **partitura de texto** tocada sem bloquear, junto com os LEDs |
| POT | posição/receita | **joystick de velocidade**, média aparada por **ordenação** |
| Relé + DHT11 | termostato da água com temperatura **estimada** | relé = garra com **limite de uso** por janela deslizante; DHT11 = **sopro** |
| BT1 segurado | páginas de informação | **MODO TESTE** de fliperama (testa cada saída e entrada) |
| UART | `if/else` com `strcmp` | **tabela de comandos** com ajuda, aceita minúsculas |
| Regras | dentro da task | `jogo.c`: funções **puras**, testáveis no PC |
| OLED | carinhas e xícara | fliperama: campo de cima, garra de lado, revelação, máquina acesa/apagada |

O que é igual de propósito: os **drivers** do OLED e do DHT11 (`components/`) e o mapa de
pinos, porque a placa é a mesma. Driver é reaproveitado em qualquer projeto de verdade.

## 15. Limitações conhecidas (para responder com segurança)

- **Não há garra física:** a mecânica da garra é simulada no OLED. O relé K1 estala de
  verdade quando a garra fecha e abre. O PWM do J5 sai de verdade (passa pelo PC817 e
  pelo MOSFET), mas **sem nada ligado no J5 ele não move nada**. Para mostrar na banca,
  ligue no J5 um motorzinho DC, uma ventoinha ou um LED com resistor (com a fonte da
  placa). Ele acelera quando a garra anda e gira no guincho, com a rampa de partida suave.
  O valor do PWM também aparece no MODO TESTE e na telemetria do J4.
- **O limite de uso conta tempo, não temperatura.** É uma regra de segurança simples (como
  o ciclo de trabalho de um solenoide), não uma medição.
- **Detecção de sopro depende do DHT11,** que é lento (1 leitura por segundo, resolução
  de 1 % e 1 °C) e satura acima de ~90 % de umidade. Por isso o turbo pode aparecer 1 a
  2 s depois do sopro, e com o sensor molhado é preciso esperar secar.
- **Relé, buzzer e J5 precisam da fonte da placa** (12 V e 5 V vêm dela); pelo USB o
  resto funciona normalmente. A fonte não alimenta o ESP32: use USB e fonte juntos.
- O DHT11 é lido por bit-bang com seção crítica de ~5 ms (o mesmo driver do bebedouro).
  O periférico RMT seria a evolução natural.
