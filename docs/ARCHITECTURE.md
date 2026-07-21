# Architecture

## Task list and priorities

| Task | Priority | Stack | Reasoning |
|---|---|---|---|
| `uart_task` | 6 | 4096 B | Interrupt-driven UART event handling; missing an event risks a dropped/garbled frame. Time-sensitive. |
| `can_task` | 6 | 4096 B | CAN bus timing is externally driven; given equal priority to UART for the same reason. |
| `watchdog_task` | 5 | 3072 B | Must be able to preempt OTA and health reporting to enforce safety decisions (self-check, rollback) promptly. |
| `ota_task` | 4 | 4096 B | Important but not microsecond-critical; must always be preemptable by the watchdog. |
| `health_task` | 2 | 3072 B | Purely periodic reporting — lowest priority in the system by design. |

Actual stack headroom for each task, measured live, is available via the `GET_TASK_STATS` UART command (see [`UART_PROTOCOL.md`](UART_PROTOCOL.md)) rather than assumed from these initial estimates.

## Queues (the only approved cross-task communication path)

| Queue | Producer(s) | Consumer(s) | Payload |
|---|---|---|---|
| `command_queue` | `uart_task` | `can_task` | 1-byte sentinel (`CAN_TRIGGER_ECU_RESET`) |
| `ota_queue` | `uart_task` | `ota_task` | `ota_message_t` (sub-opcode + chunk data) |
| `health_queue` | `uart_task`, `can_task` | `watchdog_task` | 1-byte health signal (`HEALTH_SIGNAL_UART_READY` / `HEALTH_SIGNAL_CAN_READY`) |

No task calls another task's internal logic directly, and no mutable state is shared without synchronization. The two exceptions — `uart_send_response_frame()` (called by `ota_task`) and `health_monitor_build_stats_report()` (called by `uart_task`) — are stateless, internally-synchronized utility functions (backed by the UART driver's own thread-safe write path, and by FreeRTOS's own `uxTaskGetSystemState()`, which briefly disables interrupts to take a consistent snapshot), which is a different category from unsynchronized shared data.

## Module dependency graph

```
        health_monitor  (leaf: app_update, esp_partition, freertos)
             ▲      ▲
             │      │
        can_uds   uart_framework
                        ▲
                        │
                   ota_manager

main depends on all four.
```

This is acyclic by design — `uart_framework` owns the OTA wire-format constants (`ota_message_t`, `OTA_SUBCMD_*`) precisely so that `ota_manager` can depend on `uart_framework` without `uart_framework` needing to depend back on `ota_manager`.

## Full system diagram

```
┌───────────────────────┐
│      app_main()        │
│  (task + queue setup)  │
└───────────┬─────────────┘
            │
┌───────┬───┴────┬────────────┬──────────────┐
▼        ▼        ▼            ▼              ▼
uart_task  can_task  ota_task  watchdog_task  health_task
   │          │         │            │              │
   └───command_queue────┘            │              │
   │                                 │              │
   └──────ota_queue──────────────────┘              │
   │                                                 │
   └──────────────health_queue──────────────────────┘
```
