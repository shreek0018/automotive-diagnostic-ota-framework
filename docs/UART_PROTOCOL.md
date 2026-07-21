# UART Protocol

## Physical layer — two separate ports

This board exposes two independent USB-serial paths:
- **Native USB-Serial/JTAG** — carries ESP-IDF's `esp_log` console output (`idf.py monitor`). Configured via `sdkconfig`'s console-output redirect.
- **UART0, bridged via a CH34x/CP210x chip** (GPIO43 TX / GPIO44 RX) — carries this binary protocol exclusively, driven directly by our own driver code.

These must never be the same port in use at the same time for two different purposes — mixing human-readable log text with binary frame bytes on one wire will desync the parser.

## Frame format

```
[START_BYTE 0xAA] [LENGTH 1B] [CMD_ID 1B] [PAYLOAD 0-N bytes] [CRC16 2B]
```
- `LENGTH` = size of `CMD_ID` + `PAYLOAD` combined (not including START_BYTE, LENGTH itself, or the CRC).
- `CRC16` is CRC-16/CCITT-FALSE (init `0xFFFF`, polynomial `0x1021`, no reflection, no final XOR), computed over `LENGTH + CMD_ID + PAYLOAD`.
- Maximum frame payload (`CMD_ID` + `PAYLOAD`): 250 bytes.

## Receive state machine

`WAIT_START → READ_LEN → READ_PAYLOAD → CHECK_CRC → (back to WAIT_START, always)`

Driven by the UART driver's interrupt-based event queue (`uart_event_t`), never polled. A bad CRC, invalid length, or driver-level FIFO/buffer overflow resets the parser to `WAIT_START` without crashing or requiring external intervention — verified in Phase 3 by deliberately corrupting a frame and confirming the very next valid frame still parses correctly.

## Command reference

| CMD_ID | Name | Direction | Payload |
|---|---|---|---|
| `0x01` | `GET_STATUS` | host→device / device→host | none / 1 byte (`0x01` = alive) |
| `0x02` | `TRIGGER_OTA` | host→device / device→host | sub-opcode + chunk data (see [`OTA_DESIGN.md`](OTA_DESIGN.md)) / status + running byte count |
| `0x03` | `SEND_DIAGNOSTIC` | host→device / device→host | none / 1 byte (queued=`0x01`, failed=`0x00`) — triggers a simulated ECU reset over CAN |
| `0x04` | `GET_TASK_STATS` | host→device / device→host | none / packed task report (see below) |

### `GET_TASK_STATS` response payload format
```
[task_count 1B]
repeated task_count times:
  [name_len 1B][name name_len bytes][priority 1B]
  [stack_hwm_words 2B BE][cpu_x10_percent 2B BE]
```
`stack_hwm_words` is in **words** (4 bytes each on Xtensa), not bytes — `host_tool.py` converts for display. `cpu_x10_percent` is tenths of a percent (e.g. `123` = 12.3%).

## Host tooling

`tools/host_tool.py` implements the full client side: frame building/parsing, CRC verification, a demo sequence, chunked OTA transfer (`ota <path>`), task-stats decoding, and a stress-test mode (`stress <n>`).
