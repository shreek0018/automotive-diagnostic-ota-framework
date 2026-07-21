#include "esp_log.h"
#include "twai_driver.h"

static const char *TAG = "TWAI_DRIVER";

typedef enum {
    BUS_STATE_RUNNING = 0,
    BUS_STATE_BUS_OFF,
    BUS_STATE_RECOVERING
} bus_state_t;

static bus_state_t s_bus_state = BUS_STATE_RUNNING;

esp_err_t twai_driver_setup(void)
{
    twai_general_config_t g_config =
        TWAI_GENERAL_CONFIG_DEFAULT(TWAI_PROTOCOL_TX_GPIO, TWAI_PROTOCOL_RX_GPIO, TWAI_MODE_NO_ACK);

    g_config.alerts_enabled = TWAI_ALERT_TX_SUCCESS | TWAI_ALERT_TX_FAILED |
                               TWAI_ALERT_RX_DATA | TWAI_ALERT_RX_QUEUE_FULL |
                               TWAI_ALERT_BUS_ERROR | TWAI_ALERT_ERR_PASS |
                               TWAI_ALERT_BUS_OFF | TWAI_ALERT_BUS_RECOVERED;

    twai_timing_config_t t_config = TWAI_TIMING_CONFIG_125KBITS();
    twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

    esp_err_t err = twai_driver_install(&g_config, &t_config, &f_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "twai_driver_install failed: %s", esp_err_to_name(err));
        return err;
    }

    err = twai_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "twai_start failed: %s", esp_err_to_name(err));
        return err;
    }

    s_bus_state = BUS_STATE_RUNNING;
    ESP_LOGI(TAG, "TWAI started at 125 kbit/s - TX=GPIO%d RX=GPIO%d",
             TWAI_PROTOCOL_TX_GPIO, TWAI_PROTOCOL_RX_GPIO);

    return ESP_OK;
}

bool can_is_operational(void)
{
    return s_bus_state == BUS_STATE_RUNNING;
}

esp_err_t can_send_frame(uint32_t identifier, const uint8_t *data, uint8_t dlc)
{
    if (dlc > 8) {
        ESP_LOGE(TAG, "can_send_frame: dlc %d exceeds 8", dlc);
        return ESP_ERR_INVALID_ARG;
    }

    twai_message_t message = {0};
    message.identifier = identifier;
    message.data_length_code = dlc;
    message.self = 1;
    for (int i = 0; i < dlc; i++) {
        message.data[i] = data[i];
    }

    esp_err_t err = twai_transmit(&message, pdMS_TO_TICKS(1000));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "twai_transmit failed: %s", esp_err_to_name(err));
    }
    return err;
}

esp_err_t can_receive_frame(twai_message_t *out_msg, TickType_t timeout_ticks)
{
    esp_err_t err = twai_receive(out_msg, timeout_ticks);
    if (err != ESP_OK && err != ESP_ERR_TIMEOUT) {
        ESP_LOGE(TAG, "twai_receive failed: %s", esp_err_to_name(err));
    }
    return err;
}

void can_check_alerts(void)
{
    uint32_t alerts = 0;
    esp_err_t err = twai_read_alerts(&alerts, 0);
    if (err != ESP_OK) {
        return;
    }

    if (alerts & TWAI_ALERT_TX_FAILED)     { ESP_LOGW(TAG, "alert: TX_FAILED"); }
    if (alerts & TWAI_ALERT_RX_QUEUE_FULL) { ESP_LOGW(TAG, "alert: RX_QUEUE_FULL"); }
    if (alerts & TWAI_ALERT_BUS_ERROR)     { ESP_LOGW(TAG, "alert: BUS_ERROR"); }
    if (alerts & TWAI_ALERT_ERR_PASS)      { ESP_LOGW(TAG, "alert: controller entered ERROR_PASSIVE state"); }

    if (alerts & TWAI_ALERT_BUS_OFF) {
        ESP_LOGE(TAG, "alert: BUS_OFF - initiating recovery");
        s_bus_state = BUS_STATE_RECOVERING;
        esp_err_t recovery_err = twai_initiate_recovery();
        if (recovery_err != ESP_OK) {
            ESP_LOGE(TAG, "twai_initiate_recovery failed: %s", esp_err_to_name(recovery_err));
        }
    }

    if (alerts & TWAI_ALERT_BUS_RECOVERED) {
        ESP_LOGI(TAG, "alert: BUS_RECOVERED - restarting driver");
        esp_err_t start_err = twai_start();
        if (start_err == ESP_OK) {
            s_bus_state = BUS_STATE_RUNNING;
        } else {
            ESP_LOGE(TAG, "twai_start after recovery failed: %s", esp_err_to_name(start_err));
        }
    }
}