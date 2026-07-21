# UDS-lite Protocol

A deliberately simplified subset of ISO 14229 (Unified Diagnostic Services), the standard automotive diagnostic protocol, running over the CAN transport described in [`CAN_PROTOCOL.md`](CAN_PROTOCOL.md).

## Sessions

| Session | Value | Notes |
|---|---|---|
| Default | `0x01` | Power-on default. Restrictive — write/reset operations are rejected here. |
| Programming | `0x02` | Must be explicitly requested before `WriteDataByIdentifier` or `ECUReset` is permitted. |

## Services implemented

| SID (request) | Service | Positive response SID | Session-gated? |
|---|---|---|---|
| `0x10` | DiagnosticSessionControl | `0x50` | No |
| `0x11` | ECUReset | `0x51` | Yes — programming session only |
| `0x22` | ReadDataByIdentifier | `0x62` | No |
| `0x2E` | WriteDataByIdentifier | `0x6E` | Yes — programming session only |

Positive responses always use `request_SID + 0x40`.

## Negative responses

Format: `[0x7F][original_SID][NRC]`

| NRC | Meaning | Used for |
|---|---|---|
| `0x11` | serviceNotSupported | Unrecognized SID |
| `0x12` | subFunctionNotSupported | Invalid session value or reset type |
| `0x13` | incorrectMessageLengthOrInvalidFormat | Wrong parameter length for the service |
| `0x22` | conditionsNotCorrect | Session-gating failure (write/reset attempted outside programming session) |
| `0x31` | requestOutOfRange | Unknown Data Identifier |

## Data Identifiers (DIDs)

| DID | Name | Access | Notes |
|---|---|---|---|
| `0x1000` | Firmware version | Read-only | Static 3-byte version |
| `0x1001` | Uptime (seconds) | Read-only | Computed live via `esp_timer_get_time()` |
| `0x1002` | Boot count | Read-only | Persisted in NVS, increments every boot |
| `0x1003` | User config value | Read/write | Persisted in NVS; write is session-gated |

## Demonstrated behaviors (all verified live on hardware)

- All 4 services succeed on their happy path
- `WriteDataByIdentifier` correctly rejected with NRC `0x22` when attempted in the default session
- `ECUReset` correctly rejected with NRC `0x22` when attempted in the default session
- `ReadDataByIdentifier` correctly rejected with NRC `0x31` for an unknown DID
- A UART `SEND_DIAGNOSTIC` command correctly triggers a real `ECUReset` request over CAN, cross-task via `command_queue`
