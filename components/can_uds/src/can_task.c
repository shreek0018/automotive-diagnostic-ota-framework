#include <string.h>
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "can_uds.h"
#include "twai_driver.h"
#include "uds_handler.h"
#include "health_monitor.h"
static const char *TAG = "CAN_TASK";

#define UDS_REQUEST_CAN_ID   0x7E0
#define UDS_RESPONSE_CAN_ID  0x7E8

static esp_err_t send_uds_message(uint32_t can_id, const uint8_t *uds_bytes, uint8_t uds_len)
{
    uint8_t frame_data[8];
    frame_data[0] = uds_len; /* ISO-TP-style single-frame PCI byte */
    memcpy(&frame_data[1], uds_bytes, uds_len);
    return can_send_frame(can_id, frame_data, 1 + uds_len);
}

static void handle_incoming_frame(const twai_message_t *msg)
{
    uint8_t uds_len = msg->data[0];

    if (msg->identifier == UDS_REQUEST_CAN_ID) {
        uint8_t resp[8];
        uint8_t resp_len = uds_handler_process_request(&msg->data[1], uds_len, resp);
        ESP_LOGI(TAG, "processed request SID=0x%02X -> response SID=0x%02X",
                 msg->data[1], resp[0]);
        send_uds_message(UDS_RESPONSE_CAN_ID, resp, resp_len);

    } else if (msg->identifier == UDS_RESPONSE_CAN_ID) {
        ESP_LOGI(TAG, "final UDS response observed: SID=0x%02X len=%d", msg->data[1], uds_len);
    }
}

static void run_demo_step(uint8_t step)
{
    uint8_t req[8];

    switch (step) {
    case 0: /* switch to programming session */
        req[0] = 0x10; req[1] = 0x02;
        ESP_LOGI(TAG, "--- demo: DiagnosticSessionControl -> programming ---");
        send_uds_message(UDS_REQUEST_CAN_ID, req, 2);
        break;
    case 1: /* write user config (allowed - in programming session) */
        req[0] = 0x2E; req[1] = 0x10; req[2] = 0x03; req[3] = 0x00; req[4] = 0x00; req[5] = 0x00; req[6] = 0x2A;
        ESP_LOGI(TAG, "--- demo: WriteDataByIdentifier user_config=42 (should succeed) ---");
        send_uds_message(UDS_REQUEST_CAN_ID, req, 7);
        break;
    case 2: /* read it back */
        req[0] = 0x22; req[1] = 0x10; req[2] = 0x03;
        ESP_LOGI(TAG, "--- demo: ReadDataByIdentifier user_config ---");
        send_uds_message(UDS_REQUEST_CAN_ID, req, 3);
        break;
    case 3: /* switch back to default session */
        req[0] = 0x10; req[1] = 0x01;
        ESP_LOGI(TAG, "--- demo: DiagnosticSessionControl -> default ---");
        send_uds_message(UDS_REQUEST_CAN_ID, req, 2);
        break;
    case 4: /* attempt write again - should be REJECTED now */
        req[0] = 0x2E; req[1] = 0x10; req[2] = 0x03; req[3] = 0x00; req[4] = 0x00; req[5] = 0x00; req[6] = 0x63;
        ESP_LOGI(TAG, "--- demo: WriteDataByIdentifier in default session (should be REJECTED) ---");
        send_uds_message(UDS_REQUEST_CAN_ID, req, 7);
        break;
    case 5:
        req[0] = 0x22; req[1] = 0x10; req[2] = 0x00;
        ESP_LOGI(TAG, "--- demo: ReadDataByIdentifier firmware version ---");
        send_uds_message(UDS_REQUEST_CAN_ID, req, 3);
        break;
    case 6:
        req[0] = 0x22; req[1] = 0x10; req[2] = 0x01;
        ESP_LOGI(TAG, "--- demo: ReadDataByIdentifier uptime ---");
        send_uds_message(UDS_REQUEST_CAN_ID, req, 3);
        break;
    case 7:
        req[0] = 0x22; req[1] = 0x10; req[2] = 0x02;
        ESP_LOGI(TAG, "--- demo: ReadDataByIdentifier boot count ---");
        send_uds_message(UDS_REQUEST_CAN_ID, req, 3);
        break;
    case 8:
        req[0] = 0x22; req[1] = 0x99; req[2] = 0x99;
        ESP_LOGI(TAG, "--- demo: ReadDataByIdentifier unknown DID (should be REJECTED) ---");
        send_uds_message(UDS_REQUEST_CAN_ID, req, 3);
        break;
    default:
        break;
    }
}

void can_task(void *pvParameters)
{
    can_task_params_t *params = (can_task_params_t *)pvParameters;
    QueueHandle_t command_queue = params->command_queue;

    if (twai_driver_setup() != ESP_OK) {
        ESP_LOGE(TAG, "TWAI driver setup failed - task exiting");
        vTaskDelete(NULL);
        return;
    }

    uds_handler_init();

    if (params->health_queue != NULL) {
        if (!params->suppress_health_signal) {
            uint8_t signal = HEALTH_SIGNAL_CAN_READY;
            xQueueSend(params->health_queue, &signal, 0);
        } else {
            ESP_LOGW(TAG, "DEMO: suppressing CAN health signal to simulate a broken image");
        }
    }

    uint8_t demo_step = 0;

    while (1) {
        can_check_alerts();

        if (can_is_operational()) {
            uint8_t trigger;
            if (command_queue != NULL && xQueueReceive(command_queue, &trigger, 0) == pdPASS &&
                trigger == CAN_TRIGGER_ECU_RESET) {
                ESP_LOGI(TAG, "--- UART-triggered: simulating ECUReset request ---");
                uint8_t req[2] = { 0x11, 0x01 };
                send_uds_message(UDS_REQUEST_CAN_ID, req, 2);
            } else {
                run_demo_step(demo_step);
                demo_step = (demo_step + 1) % 9;
            }

            twai_message_t received;
            while (can_receive_frame(&received, pdMS_TO_TICKS(200)) == ESP_OK) {
                handle_incoming_frame(&received);
            }

            if (uds_handler_reset_pending()) {
                ESP_LOGW(TAG, "ECUReset confirmed - restarting in 500ms");
                uds_handler_clear_reset_pending();
                vTaskDelay(pdMS_TO_TICKS(500));
                esp_restart();
            }
        } else {
            ESP_LOGW(TAG, "bus not operational (recovering from bus-off) - skipping this cycle");
        }

        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}