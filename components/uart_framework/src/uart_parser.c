#include "esp_log.h"
#include "uart_protocol.h"
#include "crc16.h"

static const char *TAG = "UART_PARSER";

void uart_parser_init(uart_parser_t *parser)
{
    parser->state = PARSER_STATE_WAIT_START;
    parser->length = 0;
    parser->buffer_index = 0;
    parser->crc_index = 0;
}

static void parser_reset(uart_parser_t *parser)
{
    parser->state = PARSER_STATE_WAIT_START;
    parser->buffer_index = 0;
    parser->crc_index = 0;
}

void uart_parser_process_byte(uart_parser_t *parser, uint8_t byte, uart_frame_handler_t handler)
{
    switch (parser->state) {

    case PARSER_STATE_WAIT_START:
        if (byte == UART_FRAME_START_BYTE) {
            parser->buffer_index = 0;
            parser->crc_index = 0;
            parser->state = PARSER_STATE_READ_LEN;
        }
        break;

    case PARSER_STATE_READ_LEN:
        if (byte == 0 || byte > UART_FRAME_MAX_PAYLOAD) {
            ESP_LOGW(TAG, "invalid LEN byte 0x%02X - discarding frame", byte);
            parser_reset(parser);
        } else {
            parser->length = byte;
            parser->buffer_index = 0;
            parser->state = PARSER_STATE_READ_PAYLOAD;
        }
        break;

    case PARSER_STATE_READ_PAYLOAD:
        parser->buffer[parser->buffer_index++] = byte;
        if (parser->buffer_index == parser->length) {
            parser->crc_index = 0;
            parser->state = PARSER_STATE_CHECK_CRC;
        }
        break;

    case PARSER_STATE_CHECK_CRC:
        parser->crc_bytes[parser->crc_index++] = byte;
        if (parser->crc_index == 2) {
            uint16_t received_crc = ((uint16_t)parser->crc_bytes[0] << 8) | parser->crc_bytes[1];

            uint8_t crc_input[1 + UART_FRAME_MAX_PAYLOAD];
            crc_input[0] = parser->length;
            for (uint8_t i = 0; i < parser->length; i++) {
                crc_input[1 + i] = parser->buffer[i];
            }
            uint16_t calculated_crc = crc16_ccitt(crc_input, 1 + parser->length);

            if (calculated_crc == received_crc) {
                uint8_t cmd_id = parser->buffer[0];
                uint8_t payload_len = parser->length - 1;
                const uint8_t *payload = (payload_len > 0) ? &parser->buffer[1] : NULL;

                ESP_LOGI(TAG, "valid frame: cmd_id=0x%02X payload_len=%d", cmd_id, payload_len);

                if (handler != NULL) {
                    handler(cmd_id, payload, payload_len);
                }
            } else {
                ESP_LOGW(TAG, "CRC mismatch: got 0x%04X expected 0x%04X - frame discarded",
                         received_crc, calculated_crc);
            }

            parser_reset(parser);
        }
        break;

    default:
        parser_reset(parser);
        break;
    }
}