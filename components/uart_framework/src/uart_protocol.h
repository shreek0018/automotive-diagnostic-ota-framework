#ifndef UART_PROTOCOL_H
#define UART_PROTOCOL_H

#include <stdint.h>

#define UART_FRAME_START_BYTE   0xAA
#define UART_FRAME_MAX_PAYLOAD  250   /* widened from 128 to speed up OTA chunk transfer */

#define CMD_GET_STATUS       0x01
#define CMD_TRIGGER_OTA      0x02
#define CMD_SEND_DIAGNOSTIC  0x03
#define CMD_GET_TASK_STATS   0x04

typedef enum {
    PARSER_STATE_WAIT_START = 0,
    PARSER_STATE_READ_LEN,
    PARSER_STATE_READ_PAYLOAD,
    PARSER_STATE_CHECK_CRC
} uart_parser_state_t;

typedef struct {
    uart_parser_state_t state;
    uint8_t length;
    uint8_t buffer[UART_FRAME_MAX_PAYLOAD];
    uint8_t buffer_index;
    uint8_t crc_bytes[2];
    uint8_t crc_index;
} uart_parser_t;

typedef void (*uart_frame_handler_t)(uint8_t cmd_id, const uint8_t *payload, uint8_t payload_len);

void uart_parser_init(uart_parser_t *parser);
void uart_parser_process_byte(uart_parser_t *parser, uint8_t byte, uart_frame_handler_t handler);

#endif /* UART_PROTOCOL_H */