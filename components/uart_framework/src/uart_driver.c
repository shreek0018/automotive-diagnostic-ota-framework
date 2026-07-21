#include "esp_log.h"
#include "uart_driver.h"
#include "uart_protocol.h"
#include "crc16.h"

static const char *TAG = "UART_DRIVER";

esp_err_t uart_driver_setup(QueueHandle_t *out_event_queue)
{
    uart_config_t uart_config = {
        .baud_rate  = UART_PROTOCOL_BAUD_RATE,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_param_config(UART_PROTOCOL_PORT, &uart_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_param_config failed: %s", esp_err_to_name(err));
        return err;
    }

    err = uart_set_pin(UART_PROTOCOL_PORT, UART_PROTOCOL_TXD_PIN, UART_PROTOCOL_RXD_PIN,
                        UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_set_pin failed: %s", esp_err_to_name(err));
        return err;
    }

    err = uart_driver_install(UART_PROTOCOL_PORT, UART_PROTOCOL_RX_BUF_SIZE, UART_PROTOCOL_TX_BUF_SIZE,
                               UART_PROTOCOL_EVENT_QUEUE_SIZE, out_event_queue, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_driver_install failed: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "UART%d ready at %d baud on TX=%d RX=%d (event-driven)",
             UART_PROTOCOL_PORT, UART_PROTOCOL_BAUD_RATE, UART_PROTOCOL_TXD_PIN, UART_PROTOCOL_RXD_PIN);

    return ESP_OK;
}

esp_err_t uart_send_frame(uint8_t cmd_id, const uint8_t *payload, uint8_t payload_len)
{
    if (payload_len > (UART_FRAME_MAX_PAYLOAD - 1)) {
        ESP_LOGE(TAG, "payload too large: %d bytes", payload_len);
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t length = 1 + payload_len;

    uint8_t crc_input[1 + UART_FRAME_MAX_PAYLOAD];
    crc_input[0] = length;
    crc_input[1] = cmd_id;
    for (uint8_t i = 0; i < payload_len; i++) {
        crc_input[2 + i] = payload[i];
    }
    uint16_t crc = crc16_ccitt(crc_input, 1 + length);

    uint8_t frame[3 + UART_FRAME_MAX_PAYLOAD + 2];
    size_t idx = 0;
    frame[idx++] = UART_FRAME_START_BYTE;
    frame[idx++] = length;
    frame[idx++] = cmd_id;
    for (uint8_t i = 0; i < payload_len; i++) {
        frame[idx++] = payload[i];
    }
    frame[idx++] = (uint8_t)(crc >> 8);
    frame[idx++] = (uint8_t)(crc & 0xFF);

    int written = uart_write_bytes(UART_PROTOCOL_PORT, (const char *)frame, idx);
    if (written != (int)idx) {
        ESP_LOGE(TAG, "uart_write_bytes wrote %d of %d bytes", written, (int)idx);
        return ESP_FAIL;
    }

    return ESP_OK;
}
esp_err_t uart_send_response_frame(uint8_t cmd_id, const uint8_t *payload, uint8_t payload_len)
{
    return uart_send_frame(cmd_id, payload, payload_len);
}