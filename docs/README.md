# Automotive-Grade Diagnostic & OTA Firmware Framework (ESP32-S3)

A single ESP32-S3 running FreeRTOS that behaves like a real automotive/industrial ECU: it responds to diagnostic requests over CAN using a simplified UDS (ISO 14229) protocol, accepts commands over a custom framed UART protocol, receives firmware updates over that same link with automatic A/B rollback on failure, and reports its own real-time task health — all on one board, with no external transceivers, sensors, or displays.

Built with **ESP-IDF v5.5.4** (not Arduino), pure C, on a single **ESP32-S3** dev board.

## Why this project exists

Most beginner ESP32 projects are "sensor → WiFi → cloud dashboard" demos. This one deliberately avoids sensors, WiFi, and cloud services, and instead focuses on what firmware teams actually own in production: multi-tasking system design, low-level peripheral drivers written directly against ESP-IDF, a safety-critical OTA update mechanism with rollback, protocol design (UART framing + UDS-over-CAN), and system observability.

## The four pillars

| Pillar | What it demonstrates |
|---|---|
| **Custom UART protocol** | Interrupt-driven UART, byte-level framing, CRC16 validation, defensive parsing that survives corrupted/malformed frames |
| **CAN (TWAI) + UDS-lite** | Real automotive diagnostic protocol (session control, ECU reset, read/write data by identifier) over self-test CAN loopback, with correct negative-response handling |
| **OTA with A/B partitions + rollback** | Chunked firmware transfer, self-check-gated confirmation, fully automatic rollback to the last-known-good image on failure — no manual reflash |
| **RTOS health monitor** | Live per-task stack headroom and CPU usage, on demand over the same UART protocol |

## Hardware

- ESP32-S3 dev board (tested on a WROOM-based board with dual USB-C — native USB-Serial/JTAG **and** a UART-USB bridge chip)
- **One jumper wire** between GPIO6 and GPIO7, enabling TWAI self-test loopback (see [`docs/CAN_PROTOCOL.md`](docs/CAN_PROTOCOL.md) for why this specific pin pair matters on this board)
- No CAN transceiver, no sensors, no displays

## Quick start

### 1. One-time environment setup
```
idf.py menuconfig
```
Required settings:
- `Partition Table` → `Partition Table` → **Custom partition table CSV**
- `Serial flasher config` → `Flash size` → **16 MB**
- `Bootloader config` → **Enable app rollback support**

### 2. Build and flash
```
idf.py fullclean
idf.py build
idf.py -p <UART_BRIDGE_PORT_OR_NATIVE_USB> flash monitor
```
The first flash writes into `ota_0`. Keep the native-USB port for `idf.py monitor` (application logs) and the UART-bridge port for `host_tool.py` (the binary protocol) — see [`docs/UART_PROTOCOL.md`](docs/UART_PROTOCOL.md) for why these must be two different physical ports.

### 3. Talk to the device
```
cd tools
python host_tool.py <UART_BRIDGE_PORT>
```
Runs a demo sequence: `GET_STATUS`, `SEND_DIAGNOSTIC` (triggers a simulated ECU reset over CAN), and `GET_TASK_STATS`.

### 4. Push a firmware update over UART
```
python host_tool.py <UART_BRIDGE_PORT> ota ../build/auto_fw_framework.bin
```

### 5. Stress test
```
python host_tool.py <UART_BRIDGE_PORT> stress 200
```

## Documentation

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — task list, priorities, queues, module dependency graph
- [`docs/UART_PROTOCOL.md`](docs/UART_PROTOCOL.md) — frame format, CRC16, command reference
- [`docs/CAN_PROTOCOL.md`](docs/CAN_PROTOCOL.md) — TWAI self-test setup, the GPIO4/5 → GPIO6/7 story, alert/recovery handling
- [`docs/UDS_PROTOCOL.md`](docs/UDS_PROTOCOL.md) — services, sessions, negative response codes, data identifiers
- [`docs/OTA_DESIGN.md`](docs/OTA_DESIGN.md) — partition layout, chunk protocol, rollback state machine
- [`docs/CODING_STANDARD.md`](docs/CODING_STANDARD.md) — naming, logging, error handling, concurrency rules followed throughout
 possible extensions

## Non-goals (explicitly out of scope)

No WiFi, no cloud connectivity, no external CAN transceiver, no full ISO 14229 compliance, no secure boot / flash encryption, no Arduino framework.
