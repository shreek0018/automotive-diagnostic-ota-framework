# CAN (TWAI) Protocol

## Self-test loopback — how it actually works on this board

The TWAI controller's TX and RX are separate physical GPIO pins, meant to interface with an external CAN transceiver. Without one, self-reception (`TWAI_MODE_NO_ACK` + the `.self` message flag) still requires the RX pin to physically see what the TX pin drives — which means **a real jumper wire between the TX and RX GPIO pins**, exactly as Espressif's own official `twai_self_test` example describes. This is not a workaround; it is the documented way to bench-test TWAI without a transceiver.

## Pin selection: GPIO6 / GPIO7 (not GPIO4/5)

GPIO4/GPIO5 were tried first and produced persistent, unrecoverable bus errors on this specific board even with a solid physical connection. An isolated single-frame test confirmed GPIO6/GPIO7 work reliably with the exact same code — this points to board-specific noise or routing near GPIO4/5 on this particular module, not a software or protocol-level bug. **The jumper wire must connect GPIO6 to GPIO7.**

## Configuration

- Mode: `TWAI_MODE_NO_ACK`
- Bit rate: 125 kbit/s (reduced from the initial 500 kbit/s attempt — a slower rate gives more tolerance for the electrical imperfection of a bare-wire loopback versus a real transceiver+bus)
- Filter: accept-all

## Bus-off detection and automatic recovery

The driver is configured with alerts for `BUS_ERROR`, `ERR_PASS`, `BUS_OFF`, and `BUS_RECOVERED`. On `BUS_OFF`, the code calls `twai_initiate_recovery()`; once `BUS_RECOVERED` fires, it calls `twai_start()` again to resume normal operation — fully automatic, no manual intervention. This has been demonstrated live: the bus recovers from bus-off and resumes correct TX/RX operation without any code path requiring a reset.

## UDS transport framing

Since this is a single-node loopback bus (no separate physical tester), the device simulates the tester's role itself: it builds a request frame with the real tester→ECU CAN ID, transmits it via self-reception, and — upon receiving that same frame back — processes it through the UDS handler exactly as an external tester's message would be processed, then transmits the ECU→tester response, which also loops back and is logged as the final observed result.

| CAN ID | Direction |
|---|---|
| `0x7E0` | Tester → ECU (request) |
| `0x7E8` | ECU → Tester (response) |

Each CAN frame carries a single-byte ISO-TP-style PCI (Protocol Control Information) length prefix followed by the raw UDS bytes: `[uds_len][SID][params...]`.

See [`UDS_PROTOCOL.md`](UDS_PROTOCOL.md) for the diagnostic services themselves.
