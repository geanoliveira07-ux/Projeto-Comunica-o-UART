## 3. Etapa 1 – Echo Bot (UART Polling/Interrupt)

### 3.1 Descrição do Funcionamento
A aplicação implementa um sistema de eco (*loopback* lógico) via comunicação serial UART utilizando a arquitetura orientada a interrupções (*Interrupt-Driven*) para recepção e *polling* para transmissão, baseada no exemplo oficial `echo_bot` do Zephyr RTOS.

O fluxo de dados ocorre em quatro etapas:

1. **Inicialização:** O firmware obtém a referência do dispositivo UART configurado na placa (`uart0`), verifica se o periférico está pronto (`device_is_ready`) e registra uma função de *callback* (`serial_cb`) associada à interrupção de recepção (RX). Em seguida, envia uma mensagem inicial de boas-vindas via *polling*.

2. **Recepção via Interrupção (ISR):** Sempre que um byte chega ao hardware da UART, a interrupção é disparada. A rotina `serial_cb` lê os bytes da FIFO (`uart_fifo_read`) e os armazena em um *buffer* temporário (`rx_buf` de 32 bytes).

3. **Enfileiramento (`k_msgq`):** Ao detectar um caractere de quebra de linha (`\r` ou `\n`), ou quando o *buffer* atinge o limite máximo (`MSG_SIZE - 1`), a string acumulada é finalizada com terminador nulo (`\0`) e enviada para uma fila de mensagens do kernel (`uart_msgq` com capacidade para 10 mensagens).

4. **Processamento e Eco (`main`):** A thread principal permanece bloqueada aguardando itens na fila (`k_msgq_get(..., K_FOREVER)`). Assim que uma mensagem é retirada da fila, a thread transmite o prefixo `"Echo: "` seguido do conteúdo recebido de volta ao terminal do computador utilizando `uart_poll_out`.

---

### 3.2 Casos de Teste Planejados (TDD)

**Condições iniciais (Pré-requisitos):** Comunicação serial configurada em **115200 bps, 8N1**, terminador de linha `CR+LF` (`\r\n`), tamanho máximo do buffer `MSG_SIZE = 32` bytes e placa FRDM-KL25Z inicializada exibindo o banner `"Hello! I'm your echo bot. Tell me something and press enter:"`.

* **CT1 – Eco básico**
  * **Entrada:** `Hello World!\r\n`
  * **Saída esperada:** `Echo: Hello World!`
  * **Critério de Aceitação:** A string enviada deve ser recebida via interrupção (`serial_cb`), enfileirada na `k_msgq` e retransmitida pela thread `main` com o prefixo `"Echo: "`, mantendo integridade total dos caracteres sem perda ou corrupção.

* **CT2 – Linha vazia**
  * **Entrada:** `\r\n` (pressionar `Enter` sem inserir caracteres)
  * **Saída esperada:** `Echo: `
  * **Critério de Aceitação:** Ao detectar o delimitador de fim de linha (`\n`) com o índice do buffer em zero (`rx_buf_pos == 0`), a ISR deve enfileirar uma string vazia (`""`) sem travar a interrupção, fazendo o sistema responder apenas o prefixo `"Echo: "` seguido de nova linha e permanecendo pronto para os próximos comandos.

* **CT3 – Linha longa (Acumulação completa antes do Echo)**
  * **Entrada:** `12345678901234567890123456789012345\r\n` (35 caracteres úteis digitados integralmente antes do `Enter`)
  * **Saída esperada:**
    ```text
    Echo: 1234567890123456789012345678901
    Echo: 2345
    ```
  * **Critério de Aceitação:** O firmware deve permitir a digitação completa da linha sem disparar o `Echo:` prematuramente ao atingir 31 bytes. Somente após o recebimento de `\n`, a resposta deve ser exibida com os primeiros 31 caracteres na primeira linha (`Echo: ...`), seguida de quebra de linha (`\r\n`) e o restante dos caracteres excedentes na linha subsequente.

* **CT4 – Limite exato do buffer (Fronteira de 31 caracteres)**
  * **Entrada:** `1234567890123456789012345678901\r\n` (31 caracteres úteis + terminador, preenchendo exatamente `MSG_SIZE - 1`)
  * **Saída esperada:** `Echo: 1234567890123456789012345678901`
  * **Critério de Aceitação:** Todos os 31 caracteres devem ser preservados e ecoados em uma única linha, sem truncamento prematuro do último byte e sem gerar uma segunda linha vazia na sequência.

* **CT5 – Rajada de mensagens consecutivas (Capacidade nominal da `k_msgq`)**
  * **Entrada:** Envio sequencial sem pausa de 5 mensagens dentro do limite da fila (`K_MSGQ_DEFINE` com 10 posições):
    ```text
    Msg 1\r\nMsg 2\r\nMsg 3\r\nMsg 4\r\nMsg 5\r\n
    ```
  * **Saída esperada:**
    ```text
    Echo: Msg 1
    Echo: Msg 2
    Echo: Msg 3
    Echo: Msg 4
    Echo: Msg 5
    ```
  * **Critério de Aceitação:** A fila `uart_msgq` deve absorver todas as mensagens geradas pela ISR e entregá-las à thread `main` em ordem estrita FIFO, sem perda ou mistura de caracteres.

* **CT6 – Caracteres especiais, pontuação e espaços**
  * **Entrada:** `Teste @#$%&*()-_=+[]{}!? 123\r\n`
  * **Saída esperada:** `Echo: Teste @#$%&*()-_=+[]{}!? 123`
  * **Critério de Aceitação:** Símbolos ASCII imprimíveis e espaços intermediários devem trafegar pela FIFO e pela `k_msgq` sem serem interpretados como caracteres de controle ou delimitadores de fim de linha.

---

  ### 3.3 Implementação

* **Arquivo(s) modificados:**
  * `src/main.c`
  * `zephyr/prj.conf`
  * `platformio.ini`

* **Justificativa das alterações:**
  1. **Compatibilidade de dispositivo UART (`src/main.c`):** Verificação/ajuste do nó `UART_DEVICE_NODE` para apontar para a interface serial da placa FRDM-KL25Z (`uart0` via OpenSDA), garantindo que `device_is_ready(uart_dev)` retorne verdadeiro.
  2. **Tratamento de terminador CRLF (`src/main.c`):** Adicionado descarte explícito do caractere `\r` dentro da ISR (`serial_cb`), impedindo que terminais configurados em `CR+LF` deixem um `\n` residual no início da mensagem seguinte.
  3. **Suporte a linha vazia – CT2 (`src/main.c`):** Removida a restrição `rx_buf_pos > 0` no tratamento do `\n`. Ao pressionar `Enter` com o buffer vazio, a ISR enfileira uma string vazia (`""`), garantindo a resposta `Echo: ` sem travamento ou acúmulo de lixo no buffer.
  4. **Buffer de acumulação para linhas longas – CT3 (`src/main.c`):** Criado o buffer intermediário `line_buf[MAX_LINE_SIZE]` (160 bytes) na ISR para permitir que o usuário digite comandos com mais de 31 caracteres integralmente sem ser interrompido por um `Echo:` prematuro. Somente ao detectar `\n`, a ISR fatia a linha completa em blocos de até `MSG_SIZE - 1` (31 bytes) e os enfileira na `uart_msgq`.
  5. **Formatação de quebra de linha no eco – CT3 (`src/main.c`):** Ajustado o laço `while` da thread `main` para imprimir o prefixo `"Echo: "` no primeiro bloco retirado da fila e drenar imediatamente os blocos excedentes da mesma frase (`k_msgq_get` com `K_NO_WAIT`) nas linhas subsequentes.
  6. **Configuração de Kconfig e Monitor (`zephyr/prj.conf` e `platformio.ini`):** Habilitadas as opções `CONFIG_SERIAL=y` e `CONFIG_UART_INTERRUPT_DRIVEN=y` no Zephyr, além de `monitor_speed = 115200`, `monitor_echo = yes` e `monitor_eol = CRLF` no PlatformIO para facilitar a validação em bancada.

---

### 3.4 Evidências de Funcionamento

Todos os testes planejados na seção 3.2 foram executados na placa **FRDM-KL25Z** (115200 bps, 8N1) e registrados em arquivos de log na pasta `docs/evidence/echo_bot/`.

| Caso de Teste | Descrição | Entrada Aplicada | Log de Evidência | Status |
| :--- | :--- | :--- | :--- | :---: |
| **CT1** | Eco básico | `Hello World!\r\n` | [Ver log CT1](docs/evidence/echo_bot/ct1_output.txt) | Aprovado |
| **CT2** | Linha vazia | `\r\n` | [Ver log CT2](docs/evidence/echo_bot/ct2_output.txt) | Aprovado |
| **CT3** | Linha longa (> 31 bytes) | 35 caracteres + `\r\n` | [Ver log CT3](docs/evidence/echo_bot/ct3_output.txt) | Aprovado |
| **CT4** | Limite exato do buffer | 31 caracteres + `\r\n` | [Ver log CT4](docs/evidence/echo_bot/ct4_output.txt) | Aprovado |
| **CT5** | Rajada de mensagens (`k_msgq`) | 5 linhas seguidas (`Msg 1` a `Msg 5`) | [Ver log CT5](docs/evidence/echo_bot/ct5_output.txt) | ??? |
| **CT6** | Caracteres especiais e espaços | `Teste @#$%&*()-_=+[]{}!? 123\r\n` | [Ver log CT6](docs/evidence/echo_bot/ct6_output.txt) | Aprovado |

---

### 3.5 Diagramas de Sequência D2

O diagrama abaixo representa o fluxo completo de execução da aplicação **Echo Bot**, destacando o desacoplamento entre a rotina de interrupção (`serial_cb`), o buffer de acumulação (`line_buf`), a fila de mensagens do kernel (`uart_msgq`) e a transmissão via *polling* na thread `main`.

* **Código-base D2:** [docs/sequence-diagrams/echo_bot.d2](docs/sequence-diagrams/echo_bot.d2)
* **Diagrama renderizado:** [docs/sequence-diagrams/echo_bot.svg](docs/sequence-diagrams/echo_bot.svg)

![Diagrama de Sequência - Echo Bot](docs/sequence-diagrams/echo_bot.svg)