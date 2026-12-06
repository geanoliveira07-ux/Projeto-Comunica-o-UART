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

* **CT3 – Linha longa**
  * **Entrada:** `12345678901234567890123456789012345\r\n` (35 caracteres úteis, excedendo o limite de 31 caracteres + `\0` do `MSG_SIZE = 32`)
  * **Saída esperada:**
    ```text
    Echo: 1234567890123456789012345678901
    Echo: 2345
    ```
  * **Critério de Aceitação:** O firmware deve evitar estouro de buffer (*buffer overflow*) segmentando automaticamente a entrada: os primeiros 31 bytes devem ser enfileirados e ecoados no primeiro pacote, e os 4 bytes excedentes devem ser armazenados no início do buffer reiniciado e ecoados na linha seguinte ao receber `\r\n`.