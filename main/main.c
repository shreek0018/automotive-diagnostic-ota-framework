#include <stdio.h>
#include "esp_log.h"
#include "esp_idf_version.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "uart_framework.h"
#include "can_uds.h"
#include "ota_manager.h"
#include "health_monitor.h"

static const char *TAG = "APP_MAIN";

/* Set to 1 to deliberately simulate a broken firmware image for the OTA
 * rollback demonstration: can_task will skip sending its "ready" health
 * signal, causing watchdog_task's post-OTA self-check to time out and
 * trigger an automatic rollback to the previous known-good image.
 * Build with this set to 1, push it via a REAL OTA transfer (not idf.py
 * flash), then set it back to 0 afterward. */
#define DEMO_FORCE_ROLLBACK_TEST  0

#define UART_TASK_PRIORITY      6
#define CAN_TASK_PRIORITY       6
#define WATCHDOG_TASK_PRIORITY  5
#define OTA_TASK_PRIORITY       4
#define HEALTH_TASK_PRIORITY    2

#define UART_TASK_STACK_SIZE     4096
#define CAN_TASK_STACK_SIZE      4096
#define WATCHDOG_TASK_STACK_SIZE 3072
#define OTA_TASK_STACK_SIZE      4096
#define HEALTH_TASK_STACK_SIZE   3072

#define COMMAND_QUEUE_LENGTH   5
#define OTA_QUEUE_LENGTH       3
#define HEALTH_QUEUE_LENGTH    5

/* static storage duration - these MUST outlive app_main()'s own task,
 * which is deleted shortly after app_main() returns. A stack-local struct
 * here would leave the other tasks holding dangling pointers. */
static uart_task_queues_t s_uart_queues;
static can_task_params_t  s_can_params;

static void init_nvs(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS partition needs erase (ret=%s) - erasing and retrying", esp_err_to_name(ret));
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
}

void app_main(void)
{
    ESP_LOGI(TAG, "Phase 6 boot: IDF version %s", IDF_VER);
    
    init_nvs();

    QueueHandle_t command_queue = xQueueCreate(COMMAND_QUEUE_LENGTH, sizeof(uint8_t));
    QueueHandle_t ota_queue     = xQueueCreate(OTA_QUEUE_LENGTH, sizeof(ota_message_t));
    QueueHandle_t health_queue  = xQueueCreate(HEALTH_QUEUE_LENGTH, sizeof(uint8_t));

    if (command_queue == NULL || ota_queue == NULL || health_queue == NULL) {
        ESP_LOGE(TAG, "Queue creation failed - halting startup");
        return;
    }

    s_uart_queues.command_queue = command_queue;
    s_uart_queues.ota_queue     = ota_queue;
    s_uart_queues.health_queue  = health_queue;

    s_can_params.command_queue          = command_queue;
    s_can_params.health_queue           = health_queue;
    s_can_params.suppress_health_signal = DEMO_FORCE_ROLLBACK_TEST ? true : false;

    xTaskCreate(uart_task, "uart_task", UART_TASK_STACK_SIZE,
                (void *)&s_uart_queues, UART_TASK_PRIORITY, NULL);

    xTaskCreate(can_task, "can_task", CAN_TASK_STACK_SIZE,
                (void *)&s_can_params, CAN_TASK_PRIORITY, NULL);

    xTaskCreate(ota_task, "ota_task", OTA_TASK_STACK_SIZE,
                (void *)ota_queue, OTA_TASK_PRIORITY, NULL);

    xTaskCreate(watchdog_task, "watchdog_task", WATCHDOG_TASK_STACK_SIZE,
                (void *)health_queue, WATCHDOG_TASK_PRIORITY, NULL);

    xTaskCreate(health_task, "health_task", HEALTH_TASK_STACK_SIZE,
                NULL, HEALTH_TASK_PRIORITY, NULL);

    ESP_LOGI(TAG, "All 5 tasks created. Scheduler already running.");
}