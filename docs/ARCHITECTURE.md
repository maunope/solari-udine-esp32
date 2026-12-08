# Firmware Architecture

The firmware is written in pure C using **ESP-IDF v5.5** (`framework = espidf` in PlatformIO), with zero Arduino dependencies.

## Module Overview

| Module | Files | Responsibility |
|---|---|---|
| Entry & OLED UI Loop | `src/main.c` | Boot sequence, 100 ms UI loop, BOOT button actions, OLED screen priority |
| Configuration Store | `src/nvs_config.h/.c` | Persistent WiFi credentials & user settings in NVS (`solari_cfg` namespace) |
| Flash Wear-Leveling | `src/flash_journal.h/.c` | 128 KB append-only ring-buffer in `clock_state` partition with CRC32 |
| H-Bridge Driver | `src/motor_driver.h/.c` | Mutex-protected L293D single/double pulse generation + status LED |
| Clock State Machine | `src/clock_engine.h/.c` | Internal RTC + SNTP + POSIX TZ/DST, catch-up & mechanical protection |
| 0.42" OLED Driver | `src/oled_72x40.h/.c` | Native ESP-IDF `i2c_master` SSD1306 driver (72x40, col offset 28, IREF `0xAD 0x30`) |
| QR Code Generator | `src/qrcodegen.h/.c` | Zero-heap Version 1-4 QR encoder (Alphanumeric + Byte mode, ECC Low) |
| User Button | `src/button_handler.h/.c` | Debounced polling on `GPIO9` (short press < 2s, factory reset at 10s) |
| WiFi & Captive Portal | `src/wifi_manager.h/.c` | APSTA setup mode + UDP/53 DNS captive portal, STA auto-reconnect, WiFi scan |
| Web Server & UI | `src/web_server.h/.c`, `src/web_ui.html` | `esp_http_server` REST API + single-page responsive Web UI embedded in Flash |

## Flash Wear-Leveling ("Smearing")

Because a Solari flip clock has no physical position feedback, the controller must persist the current displayed minute and next pulse polarity to non-volatile memory once per minute.

To protect the ESP32-C3's internal NOR Flash (rated ~100,000 erase cycles per 4 KB sector), `partitions.csv` reserves a dedicated **128 KB (`0x20000`) raw data partition** named `clock_state`:

- **Record size**: 32 bytes (`magic = 0x534F4C31`, monotonic `seq`, `clock_minute`, `next_polarity`, `flags`, `last_pulse_epoch`, `total_pulses`, `crc32`).
- **Capacity**: 32 sectors x 128 slots/sector = **4,096 slots**.
- **Power-fail safety**: Records are appended sequentially without erasing until a sector boundary is crossed. When wrapping into the next 4 KB sector, only that next sector is erased while the previous sector still holds the latest valid record. On boot, the controller scans all 4,096 slots (< 15 ms) and restores the highest-`seq` record with a valid CRC32.
- **Endurance math**:
  - 1 write/minute = `525,600` writes/year.
  - `525,600 / 4,096` = **128.3 erase cycles per sector per year**.
  - `100,000 / 128.3` = **~779 years** of continuous operation.

## OLED 72x40 & Compact QR Code

The 0.42" OLED panel is a 72x40 pixel window mapped inside the SSD1306's 128x64 GDDRAM starting at **column 28** (`0x1C`), with multiplex ratio `40` (`0xA8 0x27`) and internal IREF (`0xAD 0x30`).

To fit a reliably scannable QR code within the 40-pixel height:
- URLs are encoded in **uppercase QR Alphanumeric mode** (`HTTP://192.168.4.1` or any `HTTP://<IPv4>` <= 22 chars).
- QR Version 1-L Alphanumeric holds up to 25 characters, so **any IPv4 URL always fits in a 21x21 QR matrix**.
- The renderer draws a **white quiet-zone background** (`29x29` px including a 4 px border) and clears the dark QR modules inside it (positive polarity), leaving 41 horizontal pixels on the right for human-readable status text.

## Pulse Modes & Clock Sync Logic

1. **Single Pulse Mode (`PULSE_MODE_SINGLE`)**:
   - Fires one pulse of `pulse_duration_ms` with `next_polarity` (`+1` => `IN1=1, IN2=0`; `-1` => `IN1=0, IN2=1`).
   - Immediately flips `next_polarity = -next_polarity` and appends to the Flash journal.
2. **Double Pulse Mode (`PULSE_MODE_DOUBLE`)**:
   - Fires `+1` for `pulse_duration_ms`, waits `double_pulse_gap_ms`, then fires `-1` for `pulse_duration_ms`.
3. **Catch-up & DST Handling**:
   - Every 500 ms, the engine computes forward minute difference `diff = (now_min - clock_min + 1440) % 1440` using local POSIX-TZ time.
   - If `0 < diff <= max_catchup_minutes` (default 120): advances 1 minute every `min_pulse_interval_ms` (default 3 s).
   - If `diff > max_catchup_minutes` (including Autumn DST fall-back where the clock is 60 min ahead -> `diff = 1380`): pauses (`HOLD>MAX`) until real time naturally catches up to the physical clock.
