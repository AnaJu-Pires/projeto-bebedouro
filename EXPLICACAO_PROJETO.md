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
| Botões por interrupção na borda de subida | Varredura de 10 ms com debounce, separando clique de pressão longa (os botões da placa têm pull-up e são ativos em 0) |
| Buzzer passivo tocando notas com PWM | O buzzer da placa é **ativo**, então as músicas viraram ritmos de bipes |
| `delay()` nas animações travava tudo por segundos | A descida da garra é feita em **fases com tempo**, e o resto continua funcionando |
| Ao trocar de eixo, a posição "pulava" para onde o POT estava | A garra **anda** até o POT na velocidade do motor |
| Sem OLED, relé, DHT11, DIP, UART e NVS | Todos usados, com um papel de verdade no jogo |
| `main/CMakeLists.txt` com `SRCS` vazio (não compilava) | Compila sem avisos no ESP-IDF 5.5.6 |

## 2. Como se joga

1. **Chave DIP em ON** liga a máquina. O OLED mostra o ursinho e "INSIRA FICHA".
2. **BT2** troca a dificuldade. O LED da cor acende: verde = FÁCIL, azul = NORMAL,
   vermelho = DIFÍCIL.
3. **BT1** é a ficha e começa a partida (30 s; 45 s no difícil). As pelúcias são
   sorteadas no campo. No fácil e no normal elas aparecem no OLED; no **difícil ficam
   escondidas**.
4. O **POT** move a garra. O carrinho anda até a posição do POT na velocidade do motor.
   **BT1** troca o eixo (LED vermelho = X, LED azul = Y).
5. O **LED verde** muda de papel conforme o nível:
   - **Difícil:** é o **radar**, como no original, e a única pista. Pisca mais rápido
     quanto mais perto da pelúcia mais próxima e fica aceso fixo dentro da margem.
   - **Fácil e normal:** as pelúcias já aparecem no OLED, então ele não é radar. Ele
     **acende quando a GARRA TURBO está ativa**.
6. **Soprar no DHT11** durante a partida ativa a **GARRA TURBO**: a margem fica 1,5 vez
   maior e a pegada firme não escorrega. No OLED aparece "SOPRO! GARRA TURBO" no rodapé,
   "TURBO!" no painel e o círculo da margem cresce.
7. **BT2** desce a garra. Se o tempo acabar, ela desce sozinha.
8. A garra desce, fecha, sobe (a pelúcia **pode escorregar**), leva até a saída e solta.
9. O OLED **revela onde as pelúcias estavam** (2,5 s), com um "X" onde a garra desceu.
   Depois aparece o resultado com os pontos. Recorde, partidas e prêmios ficam na NVS.
10. **BT1 segurado 1,5 s** no standby passa pelas páginas: Recordes, Sensores e FreeRTOS.

### Dificuldades

| | Fácil | Normal | Difícil |
|---|---|---|---|
| LED no standby | verde | azul | vermelho |
| Pelúcias no campo | 4, visíveis | 3, visíveis | 2, **escondidas** |
| LED verde na partida | turbo ativo | turbo ativo | **radar** |
| Tempo da partida | 30 s | 30 s | 45 s |
| Margem para pegada firme | 9 | 6 | 4 |
| Chance de escorregar com pegada firme | 0 % | 15 % | 30 % |
| Chance de escorregar "de raspão" (até 2× a margem) | 50 % | 65 % | 80 % |
| Pontos do prêmio | 100 | 200 | 300 |

Os pontos são `100 × nível + 5 × segundos que sobraram`. Com turbo, a margem é 1,5×,
a pegada firme nunca escorrega e a de raspão escorrega só 25 % das vezes.

## 3. Hardware: o que cada periférico faz

| Periférico | GPIO | Uso |
|---|---|---|
| BT1 (SW1) | 23 | ficha / troca eixo / páginas (pull-up, apertado = 0) |
| BT2 (SW2) | 18 | dificuldade / desce a garra |
| Chave DIP (SW3) | 4 | liga/desliga: suspende a task de potência e zera as saídas |
| POT (RV1) | 34, ADC1_CH6 | posição pedida para a garra (0 a 100) |
| LED1 / LED2 / LED3 | 26 / 27 / 14 | vermelho / verde / azul (ordem em `config_pelucia.h`) |
| Buzzer ativo BZ1 | 13 (Q2) | ritmos: ficha, tic-tac, garra, prêmio, recorde, turbo... |
| Relé K1 | 19 (PC817 + Q3) | **garra**: liga = eletroímã/solenoide fecha a garra |
| PWM J5 | 32 (PC817 + MOSFET) | **motor** do carrinho e do guincho, 200 Hz, com rampa |
| DHT11 | 25 | **detector de sopro** (umidade) e temperatura ambiente |
| OLED 128×64 | SDA 21 / SCL 22 | telas do jogo |
| UART2 (J4) | TX 17 / RX 16 | comandos e telemetria, 115200 8N1 |
| NVS (flash interna) | - | placar permanente |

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
  ui/desenhos.c       ursinho, pelúcias 8x8, garra de cima e de lado, ícones
  ui/telas.c          uma função por tela do OLED
components/           drivers do OLED e do DHT11 e o mapa de pinos (os mesmos do bebedouro)
```

O arquivo `jogo.c` não sabe nada de FreeRTOS. Recebe números e devolve números (sortear
pelúcias, distância, margem, pegada, chance de escorregar, pontos). Assim cada regra
pode ser explicada sozinha, separada da parte de tempo real.

## 5. As 7 tasks (agrupadas por funcionalidade)

| Task | Grupo | Prio | Período | O que faz |
|---|---|---|---|---|
| `task_entradas` | ENTRADAS | 4 | 10 ms | BT1, BT2 e DIP com debounce (clique e pressão longa); POT a cada 50 ms (16 amostras sem a maior e a menor) |
| `task_jogo` | DECISÃO | 3 | 20 ms ou evento | máquina de estados, física da garra, relógio, fases da garra, pontos, NVS |
| `task_ambiente` | SENSOR | 3 | 1 s | DHT11: temperatura, umidade, base da umidade e detecção de sopro |
| `task_atuadores` | POTÊNCIA | 2 | 20 ms | rampa do PWM do motor, relé da garra e modelo térmico da bobina |
| `task_sinalizacao` | FEEDBACK | 2 | 10 ms | padrões dos 3 LEDs e sequenciador do buzzer (sem delay bloqueante) |
| `task_display` | INTERFACE | 1 | ~80 ms ou semáforo | desenha as telas no OLED |
| `task_comunicacao` | COMUNICAÇÃO | 1 | 50 ms | comandos e telemetria no J4, linha de estado e tabela de tasks no USB |

**Por que essas prioridades:** entradas são as mais altas para nenhum clique se perder.
Decisão e sensor vêm depois, atuadores e feedback em seguida, e o que é só visual
(OLED, monitor serial) fica por último. Se o OLED atrasar um quadro, o jogo não sente.

**Por que agrupar:** antes era uma task por periférico (o bebedouro tinha 11). Aqui cada
task é um **assunto**. Por exemplo, a `task_atuadores` concentra tudo que é potência e
segurança (motor + relé + proteção térmica), e a `task_sinalizacao` junta LEDs e buzzer
porque os dois são feedback para o jogador. Menos tasks significa menos pilhas na RAM e
menos troca de contexto, e cada uma é mais fácil de explicar.

## 6. Comunicação entre as tasks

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
     ^                ^   ^                                                   |
     | DIP OFF        |   | bobina esfriou                          5 fases   |
     | (de qualquer   |   +------------- RESFRIANDO <---+                     v
     |  estado)       +----------- (6,5 s ou botão) ----+------------- RESULTADO
                                                        bobina quente
```

A `task_jogo` espera um evento na fila por até 20 ms. Chegando ou não, ela faz um
"passo de tempo":

- **JOGANDO:** move a garra (`jogo_mover_eixo`), calcula a pelúcia mais próxima e a
  distância (Pitágoras), procura o início de um sopro, conta o relógio (bipe por segundo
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

**Ideia:** o ar que sai do pulmão é quente e quase saturado de vapor d'água. Quando
alguém sopra no DHT11, a umidade relativa sobe 10 a 40 pontos em 1 ou 2 leituras.

**Como a `task_ambiente` detecta:**

1. Guarda uma **base**, que é a média móvel exponencial lenta da umidade:
   `base = base + 0,10 × (umidade − base)`.
2. Se `umidade ≥ base + 8`, é **sopro**. Durante o sopro a base fica congelada, senão
   ela subiria junto e o sopro "sumiria".
3. Se o "sopro" durar mais de 40 s, não era sopro, era o clima que mudou. Nesse caso a
   base é recalibrada.
4. A leitura vai para a `fila_dht` como um struct (temperatura, umidade, base e sopro).

A `task_jogo` só ativa o turbo na **borda de subida** do sopro, durante a partida e uma
vez por partida. Quem soprou antes de pôr a ficha não ganha turbo.

**Para testar sem o sensor:** mande `SOPRO` pela UART do J4.

## 9. Proteção térmica da bobina (relé K1)

Um eletroímã esquenta enquanto está ligado. A placa não tem sensor na bobina, então a
temperatura é **estimada** por um modelo de 1ª ordem (lei de Newton do resfriamento),
partindo da **temperatura ambiente do DHT11**:

```
dT/dt = 6 °C/s × (relé ligado)  −  0,03 × (T − T_ambiente)
```

A `task_atuadores` resolve essa equação de forma exata a cada passo:
`T = T_final + (T − T_final) × e^(−0,03·dt)`. Por ser exata, funciona com qualquer dt,
até depois de a task ficar suspensa com a DIP em OFF.

- Acima de **60 °C** a bobina fica "quente". Depois do resultado a máquina vai para
  **RESFRIANDO** e recusa fichas (som de negado).
- Abaixo de **42 °C** libera de novo. A histerese evita ficar liga e desliga.
- Na prática, **3 jogadas rápidas seguidas** esquentam a bobina e a máquina pede uns
  30 s de pausa. Numa sala mais quente isso acontece antes. É o segundo uso do DHT11.

## 10. OLED

Imagem com todas as telas: [docs/telas_oled.png](docs/telas_oled.png).

- **Abertura:** a garra desce e pega o ursinho.
- **Standby:** o ursinho muda de expressão, mostra a dificuldade, o recorde e os prêmios,
  e o rodapé pisca "INSIRA FICHA".
- **Jogando (vista de cima):** campo 64×64 com as pelúcias (urso, coelho, gato), a mira
  da garra e um **círculo do tamanho da margem**. No **difícil** as pelúcias ficam
  escondidas e a pista é o LED verde. No turbo o círculo cresce. Uma linha pontilhada
  mostra o eixo que o POT move. À direita ficam o cronômetro, a letra do nível, o eixo,
  a margem (ou "RADAR:LED" no difícil) e o "sopre!/TURBO!".
- **Garra (vista de lado):** trilho, carrinho, cabo, garra abrindo e fechando, monte de
  pelúcias, saída OUT, pelúcia presa, escorregando ou caindo na saída.
- **Revelação:** o mesmo campo mostrando as pelúcias (urso, coelho, gato), um "X" onde a
  garra desceu, a distância até a mais próxima, a margem e a pegada (vazio, raspão, firme).
- **Resultado:** "PREMIO!" com pontos e "NOVO RECORDE!", ou "QUASE!"/"ERROU!" com o
  motivo (escorregou, raspão, distância).
- **Resfriando:** termômetro, temperatura estimada da bobina e barra até liberar.
- **Páginas:** Recordes (NVS), Sensores (DHT11, base do sopro, bobina, POT, motor, relé)
  e FreeRTOS (tasks, memória livre, tempo ligado, contadores da UART).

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
motor, relé, bobina, ambiente, umidade, base, prêmios e recorde, pronta para plotar.

No USB (monitor serial) sai a mesma linha de estado do original ("Tempo | Movendo |
Garra -> X , Y | Distancia") e, a cada 15 s, a tabela das tasks com prioridade, situação
(SUSPENSA aparece com a DIP em OFF) e pilha livre.

## 12. NVS (recordes)

`recordes.c` grava uma struct (`partidas`, `premios`, `melhor_pontos`,
`melhor_dificuldade`) como blob no namespace `pelucia`. A gravação acontece no fim de
cada partida, **fora do mutex**, porque escrever na flash leva alguns milissegundos.
Desligando e ligando a placa, o recorde continua lá.

## 13. Roteiro de demonstração (banca)

1. Ligue com a DIP em OFF: o ursinho dorme. Passe a DIP para ON: som de ligar e standby.
2. BT2 algumas vezes: o LED troca de cor e o OLED mostra o nível e quantas pelúcias.
3. BT1 (ficha) no NORMAL: mostre o campo com as pelúcias, mova o POT, troque o eixo com
   BT1 e mostre o círculo da margem.
4. **Sopre no DHT11:** "SOPRO! GARRA TURBO", o círculo cresce e o LED verde acende.
5. BT2: garra desce, relé estala ao fechar, motor gira, pelúcia escorrega ou sai no OUT.
6. Mostre a revelação, o resultado e o recorde. Segure BT1 para ver as páginas (NVS e
   Sensores).
7. Jogue uma no DIFÍCIL: as pelúcias somem e o LED verde vira radar (pisca mais rápido
   perto delas). Depois da descida, a revelação mostra onde estavam.
8. Jogue 3 vezes rápido: aparece "GARRA ESFRIANDO" (proteção térmica estimada).
9. Durante a partida, passe a DIP para OFF: motor e relé param na hora e a tabela de
   tasks mostra `task_atuadores SUSPENSA`.
10. No J4 (conversor USB-serial), mande `FICHA`, `SOPRO` e `GARRA`.

## 14. Limitações conhecidas (para responder com segurança)

- **Não há garra física:** a mecânica da garra é simulada no OLED. O relé K1 estala de
  verdade quando a garra fecha e abre. O PWM do J5 sai de verdade (passa pelo PC817 e
  pelo MOSFET), mas **sem nada ligado no J5 ele não move nada**. Para mostrar na banca,
  ligue no J5 um motorzinho DC, uma ventoinha ou um LED com resistor (com a fonte da
  placa). Ele acelera quando a garra anda e gira no guincho, com a rampa de partida suave.
  O valor do PWM também aparece na página Sensores e na telemetria do J4.
- **A temperatura da bobina é estimada,** não medida. O "~" no OLED indica isso.
- **Detecção de sopro depende do DHT11,** que é lento (1 leitura por segundo, resolução
  de 1 %). Por isso o turbo pode aparecer 1 a 2 s depois do sopro.
- **Buzzer e J5 precisam da fonte da placa;** pelo USB o resto funciona normalmente.
- O DHT11 é lido por bit-bang com seção crítica de ~5 ms (o mesmo driver do bebedouro).
  O periférico RMT seria a evolução natural.
