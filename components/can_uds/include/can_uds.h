#ifndef CAN_UDS_H
#define CAN_UDS_H

#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#define CAN_TRIGGER_ECU_RESET  0xEC

typedef struct {
    QueueHandle_t command_queue;
    QueueHandle_t health_queue;
    bool suppress_health_signal; /* Phase 6 rollback demo only - see main.c */
} can_task_params_t;

void can_task(void *pvParameters);

#endif /* CAN_UDS_H */