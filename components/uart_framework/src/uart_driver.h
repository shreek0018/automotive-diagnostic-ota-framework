#ifndef UART_DRIVER_H
#define UART_DRIVER_H

#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "esp_err.h"
#include <stdint.h>

#define UART_PROTOCOL_PORT              UART_NUM_0
#define UART_PROTOCOL_BAUD_RATE         115200
#define UART_PROTOCOL_TXD_PIN           43
#define UART_PROTOCOL_RXD_PIN           44
#define UART_PROTOCOL_RX_BUF_SIZE       1024
#define UART_PROTOCOL_TX_BUF_SIZE       0
#define UART_PROTOCOL_EVENT_QUEUE_SIZE  20

esp_err_t uart_driver_setup(QueueHandle_t *out_event_queue);
esp_err_t uart_send_frame(uint8_t cmd_id, const uint8_t *payload, uint8_t payload_len);

#endif /* UART_DRIVER_H */