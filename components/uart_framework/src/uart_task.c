#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/uart.h"

#include "uart_framework.h"
#include "uart_driver.h"
#include "uart_protocol.h"
#include "can_uds.h"
#include "health_monitor.h"

static const char *TAG = "UART_TASK";

static QueueHandle_t s_command_queue = NULL;
static QueueHandle_t s_ota_queue = NULL;

static void handle_valid_frame(uint8_t cmd_id, const uint8_t *payload, uint8_t payload_len)
{
    switch (cmd_id) {
    case CMD_GET_STATUS: {
        uint8_t status_payload = 0x01;
        uart_send_frame(CMD_GET_STATUS, &status_payload, 1);
        ESP_LOGI(TAG, "responded to GET_STATUS");
        break;
    }
    case CMD_GET_TASK_STATS: {
        uint8_t report_buf[248];
        uint16_t len = health_monitor_build_stats_report(report_buf, sizeof(report_buf));
        if (len > 0 && len <= 249) {
            uart_send_frame(CMD_GET_TASK_STATS, report_buf, (uint8_t)len);
        } else {
            uint8_t err_payload = 0x00;
            uart_send_frame(CMD_GET_TASK_STATS, &err_payload, 1);
            ESP_LOGE(TAG, "failed to build task stats report");
        }
        break;
    }
    case CMD_SEND_DIAGNOSTIC: {
        uint8_t trigger = CAN_TRIGGER_ECU_RESET;
        BaseType_t queued = pdFAIL;
        if (s_command_queue != NULL) {
            queued = xQueueSend(s_command_queue, &trigger, 0);
        }
        uint8_t status_payload = (queued == pdPASS) ? 0x01 : 0x00;
        uart_send_frame(CMD_SEND_DIAGNOSTIC, &status_payload, 1);
        break;
    }
    case CMD_TRIGGER_OTA: {
        if (payload_len < 1) {
            ESP_LOGW(TAG, "CMD_TRIGGER_OTA: empty payload, ignoring");
            break;
        }
        uint8_t chunk_len = payload_len - 1;
        if (chunk_len > OTA_CHUNK_MAX_DATA) {
            ESP_LOGE(TAG, "CMD_TRIGGER_OTA: chunk too large (%d > %d)", chunk_len, OTA_CHUNK_MAX_DATA);
            break;
        }
        ota_message_t msg;
        msg.sub_opcode = payload[0];
        memcpy(msg.data, &payload[1], chunk_len);
        msg.data_len = chunk_len;

        if (s_ota_queue == NULL || xQueueSend(s_ota_queue, &msg, pdMS_TO_TICKS(200)) != pdPASS) {
            ESP_LOGW(TAG, "ota_queue full or missing - chunk dropped");
        }
        break;
    }
    default:
        ESP_LOGW(TAG, "unknown command 0x%02X", cmd_id);
        break;
    }
}

void uart_task(void *pvParameters)
{
    uart_task_queues_t *queues = (uart_task_queues_t *)pvParameters;
    s_command_queue = queues->command_queue;
    s_ota_queue = queues->ota_queue;

    QueueHandle_t uart_event_queue;
    if (uart_driver_setup(&uart_event_queue) != ESP_OK) {
        ESP_LOGE(TAG, "UART driver setup failed - task exiting");
        vTaskDelete(NULL);
        return;
    }

    if (queues->health_queue != NULL) {
        uint8_t signal = HEALTH_SIGNAL_UART_READY;
        xQueueSend(queues->health_queue, &signal, 0);
    }

    uart_parser_t parser;
    uart_parser_init(&parser);

    uart_event_t event;
    uint8_t read_buf[256];

    while (1) {
        if (xQueueReceive(uart_event_queue, &event, portMAX_DELAY) == pdPASS) {
            switch (event.type) {
            case UART_DATA: {
                int len = uart_read_bytes(UART_PROTOCOL_PORT, read_buf, event.size, pdMS_TO_TICKS(100));
                for (int i = 0; i < len; i++) {
                    uart_parser_process_byte(&parser, read_buf[i], handle_valid_frame);
                }
                break;
            }
            case UART_FIFO_OVF:
            case UART_BUFFER_FULL:
                ESP_LOGW(TAG, "UART buffer condition (type=%d) - flushing and resyncing parser", (int)event.type);
                uart_flush_input(UART_PROTOCOL_PORT);
                xQueueReset(uart_event_queue);
                uart_parser_init(&parser);
                break;
            case UART_BREAK:
            case UART_PARITY_ERR:
            case UART_FRAME_ERR:
                ESP_LOGW(TAG, "UART line error (type=%d) - resyncing parser", (int)event.type);
                uart_parser_init(&parser);
                break;
            default:
                break;
            }
        }
    }
}