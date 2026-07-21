# OTA Design

## Partition layout (`partitions.csv`)

| Name | Type | Offset | Size |
|---|---|---|---|
| `nvs` | data (nvs) | `0x9000` | `0x6000` |
| `otadata` | data (ota) | `0xf000` | `0x2000` |
| `phy_init` | data (phy) | `0x11000` | `0x1000` |
| `ota_0` | app (ota_0) | `0x20000` | `0x180000` (1.5 MB) |
| `ota_1` | app (ota_1) | `0x1A0000` | `0x180000` (1.5 MB) |

No `factory` partition — this is a pure A/B OTA layout. Requires `Serial flasher config → Flash size` set to **16 MB** (matching this board's actual chip; the default 2 MB assumption is far too small).

## Required Kconfig settings

- `Bootloader config → Enable app rollback support` (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`) — a **bootloader** feature. OTA can only ever update the *app*, never the bootloader, so this must be baked in via a full `idf.py flash`, not delivered via an OTA update itself.

## Chunk transfer protocol (over `CMD_TRIGGER_OTA`, `0x02`)

| Sub-opcode | Meaning | Payload |
|---|---|---|
| `0x01` `OTA_BEGIN` | Start transfer | 4-byte big-endian image size |
| `0x02` `OTA_DATA` | One chunk | up to 248 raw firmware bytes |
| `0x03` `OTA_END` | Finalize | none |

Each chunk is one UART frame, already CRC16-protected by the framing layer (Phase 3) — this **is** the per-chunk integrity check; no second CRC layer was added. Chunk size (248 bytes) is deliberately sized against the widened UART frame payload limit (250 bytes: 1 `CMD_ID` + 1 sub-opcode + 248 data).

## Update sequence

1. Host sends `OTA_BEGIN` → `ota_task` calls `esp_ota_get_next_update_partition()` (automatically alternates `ota_0` ↔ `ota_1`) and `esp_ota_begin()`.
2. Host sends the image in chunks → each triggers `esp_ota_write()`, ACKed with a running byte total.
3. Host sends `OTA_END` → `esp_ota_end()` validates the image, `esp_ota_set_boot_partition()` sets the new boot target, device reboots.

## Rollback state machine

1. New image boots with OTA state `ESP_OTA_IMG_PENDING_VERIFY`.
2. `watchdog_task` waits up to 10 seconds for **both** `uart_task` and `can_task` to report ready via `health_queue` — a genuine subsystem health check, not a rubber-stamp confirmation.
3. **Pass** → `esp_ota_mark_app_valid_cancel_rollback()`. Image is now `VALID` and stays active.
4. **Fail** → `esp_ota_mark_app_invalid_rollback_and_reboot()` — immediately switches the boot partition back to the previous (already-confirmed) image and reboots. No manual reflash required.

This has been demonstrated live on hardware: a real firmware image transferred, booted, and self-confirmed; and separately, a deliberately broken image (built with `DEMO_FORCE_ROLLBACK_TEST=1`, which suppresses `can_task`'s health signal) pushed via a genuine OTA transfer, failing its self-check, and automatically reverting to the last-known-good image.

## Why the self-check must be a real check

Calling `esp_ota_mark_app_valid_cancel_rollback()` unconditionally on the first line of `app_main()` would defeat rollback protection entirely — an image that boots far enough to reach that line but whose UART or CAN driver silently fails to initialize would be permanently confirmed as "good," with no path back except a physical reflash. The self-check exists specifically to prevent that failure mode.
