#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <string.h>

#define UART_COMM_NODE 		DT_NODELABEL(uart1)
#define MSG_SIZE 			32
#define MAX_LINE_SIZE 		160	//Suporta comandos longos

static const struct device *const uart_comm = DEVICE_DT_GET(UART_COMM_NODE);

K_MSGQ_DEFINE(uart_msgq, MSG_SIZE, 10, 4);

// Buffer de acumulação na ISR até o usuário pressionar Enter
static char linha_buf[MAX_LINE_SIZE];
static int linha_pos;

static void serial_cb(const struct device *dev, void *user_data)
{
	uint8_t c;
	char chunk[MSG_SIZE];
	ARG_UNUSED(user_data);

	if (!uart_irq_update(dev))			return;

	if (uart_irq_rx_ready(dev) <= 0)	return;

	/* read until FIFO empty */
	while (uart_fifo_read(dev, &c, 1) == 1) {

		if (c == '\r')	continue;	// Ignora '\r' para evitar lixo em terminais CRLF (\r\n)

		if (c == '\n')	{		

			if (linha_pos == 0) {
				chunk[0] = '\0';
				k_msgq_put(&uart_msgq, &chunk, K_NO_WAIT);
				continue;
			}

			int offset = 0;
			int chunk_len = MSG_SIZE - 1;

			while (offset < linha_pos) {
				int len = linha_pos - offset;
				if (len > chunk_len) {
					len = chunk_len;
				}
				
				memcpy(chunk, &linha_buf[offset], len);
				chunk[len] = '\0';
				k_msgq_put(&uart_msgq, &chunk, K_NO_WAIT);
				offset += len;
			}
			
			linha_pos = 0;
			continue;
		}

		if (linha_pos < (MAX_LINE_SIZE - 1))		linha_buf[linha_pos++] = c;

	}
}

static void print_uart(const struct device *dev, const char *buf)
{
	int len = strlen(buf);
	for (int i = 0; i < len; i++) {
		uart_poll_out(dev, buf[i]);
	}
}

int main(void)
{
	char tx_buf[MSG_SIZE];

	if (!device_is_ready(uart_comm)) {
		printk("ERRO: UART1 nao encontrada na Placa B!\r\n");
		return 0;
	}

	/* configure interrupt and callback to receive data */
	int ret = uart_irq_callback_user_data_set(uart_comm, serial_cb, NULL);

	if (ret < 0) {
			printk("ERRO ao configurar callback IRQ na UART1: %d\r\n", ret);
			return 0;
	}
	uart_irq_rx_enable(uart_comm);
	printk("[PLACA B - ECHO BOT] Ativo na UART1 (115200 8N1).\r\n");

	print_uart(uart_comm, "Hello! I'm your echo bot.\r\n");
	print_uart(uart_comm, "Tell me something and press enter:\r\n");

	/* indefinitely wait for input from the user */
	while (k_msgq_get(&uart_msgq, &tx_buf, K_FOREVER) == 0) {
		print_uart(uart_comm, "Echo: ");
		print_uart(uart_comm, tx_buf);
		print_uart(uart_comm, "\r\n");

		while (k_msgq_get(&uart_msgq, &tx_buf, K_NO_WAIT) == 0) {
			print_uart(uart_comm, tx_buf);
			print_uart(uart_comm, "\r\n");
		}
	}
	return 0;
}