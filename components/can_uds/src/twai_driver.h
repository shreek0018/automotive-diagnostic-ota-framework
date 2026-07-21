#ifndef TWAI_DRIVER_H
#define TWAI_DRIVER_H

#include "driver/twai.h"
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#define TWAI_PROTOCOL_TX_GPIO   6
#define TWAI_PROTOCOL_RX_GPIO   7

esp_err_t twai_driver_setup(void);
esp_err_t can_send_frame(uint32_t identifier, const uint8_t *data, uint8_t dlc);
esp_err_t can_receive_frame(twai_message_t *out_msg, TickType_t timeout_ticks);
void can_check_alerts(void);
bool can_is_operational(void);

#endif /* TWAI_DRIVER_H */