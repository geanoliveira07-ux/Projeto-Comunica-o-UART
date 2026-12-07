#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <string.h>

/* change this to any other UART peripheral if desired */
#define UART_DEVICE_NODE DT_CHOSEN(zephyr_shell_uart)

#define MSG_SIZE 32
#define MAX_LINE_SIZE 160	//Suporta comandos longos

/* queue to store up to 10 messages (aligned to 4-byte boundary) */
K_MSGQ_DEFINE(uart_msgq, MSG_SIZE, 10, 4);

static const struct device *const uart_dev = DEVICE_DT_GET(UART_DEVICE_NODE);

// Buffer de acumulação na ISR até o usuário pressionar Enter
static char linha_buf[MAX_LINE_SIZE];
static int linha_pos;

/*	
 * Read characters from UART until line end is detected. Afterwards push the
 * data to the message queue.
 */
void serial_cb(const struct device *dev, void *user_data)
{
	uint8_t c;
	char chunk[MSG_SIZE];

	if (!uart_irq_update(uart_dev))			return;

	if (uart_irq_rx_ready(uart_dev) <= 0)	return;

	/* read until FIFO empty */
	while (uart_fifo_read(uart_dev, &c, 1) == 1) {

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

/*
 * Print a null-terminated string character by character to the UART interface
 */
void print_uart(char *buf)
{
	int msg_len = strlen(buf);

	for (int i = 0; i < msg_len; i++) {
		uart_poll_out(uart_dev, buf[i]);
	}
}

int main(void)
{
	char tx_buf[MSG_SIZE];

	if (!device_is_ready(uart_dev)) {
		printk("UART device not found!");
		return 0;
	}

	/* configure interrupt and callback to receive data */
	int ret = uart_irq_callback_user_data_set(uart_dev, serial_cb, NULL);

	if (ret < 0) {
		if (ret == -ENOTSUP) {
			printk("Interrupt-driven UART API support not enabled\n");
		} else if (ret == -ENOSYS) {
			printk("UART device does not support interrupt-driven API\n");
		} else {
			printk("Error setting UART callback: %d\n", ret);
		}
		return 0;
	}
	uart_irq_rx_enable(uart_dev);

	print_uart("Hello! I'm your echo bot.\r\n");
	print_uart("Tell me something and press enter:\r\n");

	/* indefinitely wait for input from the user */
	while (k_msgq_get(&uart_msgq, &tx_buf, K_FOREVER) == 0) {
		print_uart("Echo: ");
		print_uart(tx_buf);
		print_uart("\r\n");
	}
	return 0;
}