#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "health_monitor.h"

static const char *TAG = "HEALTH_TASK";

#define STACK_WARNING_THRESHOLD_WORDS  300  /* ~1200 bytes headroom - flag if lower */

uint16_t health_monitor_build_stats_report(uint8_t *buffer, uint16_t buffer_max_len)
{
    UBaseType_t task_count = uxTaskGetNumberOfTasks();
    if (task_count > TASK_STATS_MAX_TASKS) {
        task_count = TASK_STATS_MAX_TASKS;
    }

    TaskStatus_t task_status_array[TASK_STATS_MAX_TASKS];
    uint32_t total_run_time = 0;

    UBaseType_t actual_count = uxTaskGetSystemState(task_status_array, task_count, &total_run_time);
    if (actual_count == 0 || total_run_time == 0) {
        ESP_LOGE(TAG, "uxTaskGetSystemState failed or returned zero total runtime");
        return 0;
    }

    uint16_t offset = 0;
    if (offset + 1 > buffer_max_len) {
        return 0;
    }
    buffer[offset++] = (uint8_t)actual_count;

    for (UBaseType_t i = 0; i < actual_count; i++) {
        TaskStatus_t *ts = &task_status_array[i];

        uint8_t name_len = (uint8_t)strnlen(ts->pcTaskName, TASK_STATS_NAME_MAX);
        uint16_t entry_size = 1 + name_len + 1 + 2 + 2;
        if (offset + entry_size > buffer_max_len) {
            ESP_LOGW(TAG, "stats report truncated - buffer too small for all tasks");
            break;
        }

        buffer[offset++] = name_len;
        memcpy(&buffer[offset], ts->pcTaskName, name_len);
        offset += name_len;

        buffer[offset++] = (uint8_t)ts->uxCurrentPriority;

        uint16_t stack_hwm_words = (uint16_t)ts->usStackHighWaterMark;
        buffer[offset++] = (uint8_t)(stack_hwm_words >> 8);
        buffer[offset++] = (uint8_t)(stack_hwm_words & 0xFF);

        uint16_t cpu_x10_percent = (uint16_t)(((uint64_t)ts->ulRunTimeCounter * 1000) / total_run_time);
        buffer[offset++] = (uint8_t)(cpu_x10_percent >> 8);
        buffer[offset++] = (uint8_t)(cpu_x10_percent & 0xFF);

        if (stack_hwm_words < STACK_WARNING_THRESHOLD_WORDS) {
            ESP_LOGW(TAG, "task '%s' stack headroom low: %u words (~%u bytes)",
                     ts->pcTaskName, (unsigned)stack_hwm_words, (unsigned)(stack_hwm_words * 4));
        }
    }

    return offset;
}

void health_task(void *pvParameters)
{
    (void)pvParameters;
    uint8_t report_buf[248];

    while (1) {
        ESP_LOGI(TAG, "heartbeat - health_task alive");

        uint16_t len = health_monitor_build_stats_report(report_buf, sizeof(report_buf));
        if (len > 0) {
            ESP_LOGI(TAG, "periodic stats check: %d tasks reported, %d bytes packed",
                     report_buf[0], len);
        }

        vTaskDelay(pdMS_TO_TICKS(30000));
    }
}