#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "ota_manager.h"
#include "uart_framework.h"

static const char *TAG = "OTA_TASK";

#define CMD_TRIGGER_OTA   0x02
#define OTA_STATUS_OK     0x00
#define OTA_STATUS_ERROR  0x01

static esp_ota_handle_t s_ota_handle = 0;
static const esp_partition_t *s_update_partition = NULL;
static size_t s_bytes_written = 0;
static size_t s_expected_size = 0;
static bool s_ota_in_progress = false;

static void send_ota_response(uint8_t sub_opcode, uint8_t status, uint32_t running_total)
{
    uint8_t resp[6];
    resp[0] = sub_opcode;
    resp[1] = status;
    resp[2] = (running_total >> 24) & 0xFF;
    resp[3] = (running_total >> 16) & 0xFF;
    resp[4] = (running_total >> 8) & 0xFF;
    resp[5] = running_total & 0xFF;
    uart_send_response_frame(CMD_TRIGGER_OTA, resp, sizeof(resp));
}

static void handle_ota_begin(const ota_message_t *msg)
{
    if (msg->data_len != 4) {
        ESP_LOGE(TAG, "OTA_BEGIN: expected 4-byte size, got %d", msg->data_len);
        send_ota_response(OTA_SUBCMD_BEGIN, OTA_STATUS_ERROR, 0);
        return;
    }

    s_expected_size = ((uint32_t)msg->data[0] << 24) | ((uint32_t)msg->data[1] << 16) |
                       ((uint32_t)msg->data[2] << 8) | msg->data[3];

    s_update_partition = esp_ota_get_next_update_partition(NULL);
    if (s_update_partition == NULL) {
        ESP_LOGE(TAG, "OTA_BEGIN: no free OTA partition found");
        send_ota_response(OTA_SUBCMD_BEGIN, OTA_STATUS_ERROR, 0);
        return;
    }

    ESP_LOGI(TAG, "OTA_BEGIN: image size=%u bytes, target partition '%s' at 0x%lx",
             (unsigned)s_expected_size, s_update_partition->label,
             (unsigned long)s_update_partition->address);

    esp_err_t err = esp_ota_begin(s_update_partition, s_expected_size, &s_ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
        send_ota_response(OTA_SUBCMD_BEGIN, OTA_STATUS_ERROR, 0);
        return;
    }

    s_bytes_written = 0;
    s_ota_in_progress = true;
    send_ota_response(OTA_SUBCMD_BEGIN, OTA_STATUS_OK, 0);
}

static void handle_ota_data(const ota_message_t *msg)
{
    if (!s_ota_in_progress) {
        ESP_LOGE(TAG, "OTA_DATA received but no OTA_BEGIN was done - ignoring");
        send_ota_response(OTA_SUBCMD_DATA, OTA_STATUS_ERROR, (uint32_t)s_bytes_written);
        return;
    }

    esp_err_t err = esp_ota_write(s_ota_handle, msg->data, msg->data_len);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_write failed: %s", esp_err_to_name(err));
        send_ota_response(OTA_SUBCMD_DATA, OTA_STATUS_ERROR, (uint32_t)s_bytes_written);
        return;
    }

    s_bytes_written += msg->data_len;
    send_ota_response(OTA_SUBCMD_DATA, OTA_STATUS_OK, (uint32_t)s_bytes_written);
}

static void handle_ota_end(void)
{
    if (!s_ota_in_progress) {
        ESP_LOGE(TAG, "OTA_END received but no OTA in progress - ignoring");
        send_ota_response(OTA_SUBCMD_END, OTA_STATUS_ERROR, (uint32_t)s_bytes_written);
        return;
    }

    ESP_LOGI(TAG, "OTA_END: %u bytes written, expected %u - finalizing image",
             (unsigned)s_bytes_written, (unsigned)s_expected_size);

    esp_err_t err = esp_ota_end(s_ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end failed (image validation failed): %s", esp_err_to_name(err));
        send_ota_response(OTA_SUBCMD_END, OTA_STATUS_ERROR, (uint32_t)s_bytes_written);
        s_ota_in_progress = false;
        return;
    }

    err = esp_ota_set_boot_partition(s_update_partition);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(err));
        send_ota_response(OTA_SUBCMD_END, OTA_STATUS_ERROR, (uint32_t)s_bytes_written);
        s_ota_in_progress = false;
        return;
    }

    ESP_LOGW(TAG, "New image validated and set as boot partition - rebooting in 1s");
    send_ota_response(OTA_SUBCMD_END, OTA_STATUS_OK, (uint32_t)s_bytes_written);
    s_ota_in_progress = false;

    vTaskDelay(pdMS_TO_TICKS(1000));
    esp_restart();
}

void ota_task(void *pvParameters)
{
    QueueHandle_t ota_queue = (QueueHandle_t)pvParameters;
    ota_message_t msg;

    while (1) {
        if (ota_queue != NULL && xQueueReceive(ota_queue, &msg, pdMS_TO_TICKS(5000)) == pdPASS) {
            switch (msg.sub_opcode) {
            case OTA_SUBCMD_BEGIN: handle_ota_begin(&msg); break;
            case OTA_SUBCMD_DATA:  handle_ota_data(&msg);  break;
            case OTA_SUBCMD_END:   handle_ota_end();       break;
            default:
                ESP_LOGW(TAG, "unknown OTA sub-opcode 0x%02X", msg.sub_opcode);
                break;
            }
        } else {
            ESP_LOGI(TAG, "heartbeat - ota_task alive (idle, no transfer in progress)");
        }
    }
}