#include <stdbool.h>
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "health_monitor.h"

static const char *TAG = "WATCHDOG_TASK";

#define SELF_CHECK_TIMEOUT_MS  10000

static void run_self_check(QueueHandle_t health_queue)
{
    bool uart_ready = false;
    bool can_ready = false;
    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(SELF_CHECK_TIMEOUT_MS);

    ESP_LOGW(TAG, "Booted into a PENDING_VERIFY OTA image - running self-check (timeout %d ms)",
             SELF_CHECK_TIMEOUT_MS);

    while (xTaskGetTickCount() < deadline && !(uart_ready && can_ready)) {
        uint8_t signal;
        if (health_queue != NULL && xQueueReceive(health_queue, &signal, pdMS_TO_TICKS(500)) == pdPASS) {
            if (signal == HEALTH_SIGNAL_UART_READY) {
                uart_ready = true;
                ESP_LOGI(TAG, "self-check: uart_task reported ready");
            } else if (signal == HEALTH_SIGNAL_CAN_READY) {
                can_ready = true;
                ESP_LOGI(TAG, "self-check: can_task reported ready");
            }
        }
    }

    if (uart_ready && can_ready) {
        esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "self-check PASSED - image marked valid, rollback cancelled");
        } else {
            ESP_LOGE(TAG, "esp_ota_mark_app_valid_cancel_rollback failed: %s", esp_err_to_name(err));
        }
    } else {
        ESP_LOGE(TAG, "self-check FAILED (uart_ready=%d can_ready=%d) - rolling back to previous image",
                 uart_ready, can_ready);
        esp_ota_mark_app_invalid_rollback_and_reboot(); /* does not return if a previous valid image exists */
        ESP_LOGE(TAG, "rollback call returned - no valid previous image was found!");
    }
}

void watchdog_task(void *pvParameters)
{
    QueueHandle_t health_queue = (QueueHandle_t)pvParameters;

    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t ota_state;

    if (esp_ota_get_state_partition(running, &ota_state) == ESP_OK &&
        ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
        run_self_check(health_queue);
    } else {
        ESP_LOGI(TAG, "running from a confirmed partition ('%s') - no self-check needed", running->label);
    }

    while (1) {
        ESP_LOGI(TAG, "heartbeat - watchdog_task alive");
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}