#ifndef HEALTH_MONITOR_H
#define HEALTH_MONITOR_H

#include <stdint.h>

#define HEALTH_SIGNAL_UART_READY  0xA1
#define HEALTH_SIGNAL_CAN_READY   0xA2

#define TASK_STATS_MAX_TASKS   10
#define TASK_STATS_NAME_MAX    16

void watchdog_task(void *pvParameters);
void health_task(void *pvParameters);

/* Builds a compact binary report of all current FreeRTOS tasks' stack
 * headroom (in words) and CPU usage (in tenths of a percent) into `buffer`
 * (caller-allocated, buffer_max_len bytes). Returns bytes written, or 0
 * on failure. Format: [task_count][per-task: name_len][name][priority]
 * [stack_hwm_words_be16][cpu_x10_percent_be16] ... */
uint16_t health_monitor_build_stats_report(uint8_t *buffer, uint16_t buffer_max_len);

#endif /* HEALTH_MONITOR_H */