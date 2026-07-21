#ifndef UART_FRAMEWORK_H
#define UART_FRAMEWORK_H

#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

/* OTA wire-format constants live here (transport layer), not in ota_manager,
 * to avoid a circular component dependency: ota_manager depends on
 * uart_framework, never the reverse. */
#define OTA_SUBCMD_BEGIN     0x01
#define OTA_SUBCMD_DATA      0x02
#define OTA_SUBCMD_END       0x03
#define OTA_CHUNK_MAX_DATA   248  /* = UART_FRAME_MAX_PAYLOAD(250) - cmd_id(1) - sub_opcode(1) */

typedef struct {
    uint8_t sub_opcode;
    uint8_t data[OTA_CHUNK_MAX_DATA];
    uint8_t data_len;
} ota_message_t;

typedef struct {
    QueueHandle_t command_queue; /* to can_task - ECU reset trigger */
    QueueHandle_t ota_queue;     /* to ota_task - OTA chunk messages */
    QueueHandle_t health_queue;  /* to watchdog_task - "I'm ready" pings */
} uart_task_queues_t;

void uart_task(void *pvParameters);
esp_err_t uart_send_response_frame(uint8_t cmd_id, const uint8_t *payload, uint8_t payload_len);

#endif /* UART_FRAMEWORK_H */