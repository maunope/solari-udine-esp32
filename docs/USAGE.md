# Setup, Web UI, REST API & Troubleshooting

## First-Time Activation Workflow

1. **Power On (Unconfigured)**:
   - The ESP32-C3 starts WiFi Access Point **`Solari-Autopilot`** (open network, IP `192.168.4.1`).
   - The OLED displays a **QR code** for `HTTP://192.168.4.1` alongside `SETUP AP` / `SOLARI`.
2. **Connect & Configure Network**:
   - Connect your phone/laptop to WiFi `Solari-Autopilot`.
   - Scan the QR code on the OLED (or follow the automatic Captive Portal pop-up, or open `http://192.168.4.1`).
   - In the **WiFi & System** tab:
     - **Normal WiFi + NTP mode**: click **Scan WiFi Networks**, select your WiFi, enter the password (optional: enable **Static IPv4**), and click **Save WiFi & Reboot**.
     - **Offline / No-Internet mode**: check **Offline Mode**, then click **Enable Offline & Reboot**. Saved WiFi credentials remain stored in NVS if you switch back later.
3. **Initial Clock Calibration & PWM Voltage Selection**:
   - In **Settings -> Motor & Pulse Settings**, choose **Pulse Mode** (`Single` or `Double`) and **Effective Voltage (25 kHz PWM)**:
     - `100%`: full steady DC (`12.3V` or `24.0V` per `SW3`).
     - `50%`: ultrasonic `25 kHz` Drive/Brake (Slow Decay) PWM — outputs `~6.15V` effective with `SW3 = 12V` on pure electromagnetic coils (ideal for `6V` French/Boselli slave clocks, while halving boost/PSU draw).
     - `75%` (`~9.2V`), `35%` (`~4.3V`), or any custom `25-100%` duty.
   - In the **Control** tab:
     1. Click **`+1 Min Pulse`** once to test motor movement. In **Single Pulse** mode, if the flap does not advance on the first click, click **`Flip Polarity`** to invert the next polarity without changing stored time.
     2. Enter the exact `HH:MM` currently shown on the physical flaps and click **Save Clock Time** (or **Align to NTP** in WiFi mode).

## Offline / No-Internet Mode

- Disables WiFi STA and SNTP; fires `1` pulse every `60.000 s` anchored on the ESP32-C3 `40 MHz` quartz crystal (`±10 ppm`, ~`26 s/month`).
- Does **not** enter Light Sleep (to avoid internal `136 kHz` RC clock drift); instead, after `sleep_timeout_sec` of inactivity with no connected AP clients, turns off the `Solari-Autopilot` AP and OLED while continuing 60 s pulses.
- Press **`QR`/`BOOT`** briefly at any time to wake the OLED and re-enable `Solari-Autopilot` (`192.168.4.1`) with its QR code.

## Persist-Before-Pulse & Brownout Guard

- State (`clock_minute`, `next_polarity`, `total_pulses`) is appended to the Flash journal **before** energizing the coil, so Flash writes happen while `3.3V` is stable and a brownout never causes an infinite retry loop on the same minute.
- On boot, automatic pulses wait `5 s` (`BOOT_PULSE_DELAY_MS`).
- Mid-pulse resets (including ESP32-C3 brownouts that report `RTC_SW_SYS_RST`) are caught via an `RTC_NOINIT` guard and persisted in NVS (`brownout_count`):
  - After **1** mid-pulse reset: applies a `15 s` power-recovery backoff and shows `BOD WARN` on the OLED + an amber warning banner in **Control** (stays visible until you click **Dismiss warning** or re-enable the motor).
  - After **2 consecutive** mid-pulse resets: pauses automatic pulses (`BROWNOUT` on OLED, red banner in Web UI) until you check the power supply / `SW3` / PWM setting and click **Resume Motor**.

## Physical Button (`QR` / `BOOT` on `GPIO9`)

| Action | Behavior |
|---|---|
| **Short press (< 2 s)** | Shows QR code + full IP + RSSI for 30 seconds (press again to dismiss). Also wakes the board from Light Sleep or wakes the Offline AP & OLED. |
| **Hold 2 s .. 10 s** | Displays `RESET IN Xs` with a progress bar. Release before 10 s to cancel. |
| **Hold 10 s** | Erases WiFi credentials, settings, and Flash clock journal, then reboots into Setup AP mode (`Solari-Autopilot`). |

## OLED Status & Error Codes

On the `0.96"` `128x64` dual-color OLED, the top yellow bar shows status + pulse/PWM/DST mode, the large blue center shows physical clock `HH:MM`, and the bottom blue line shows live `NTP HH:MM:SS` (plus minute offset when syncing/ahead) or `NEXT PULSE 00:XX` in Offline mode.

| OLED Message | Meaning |
|---|---|
| `SETUP AP` + QR | Unconfigured AP mode (`Solari-Autopilot`, `192.168.4.1`). |
| `OK` | Clock in sync with NTP local time. |
| `OFFLINE` | Standalone 60 s impulse mode active (no WiFi STA / NTP). |
| `BOD WARN` | At least one brownout was recorded in NVS; dismiss in Web UI **Control** tab. |
| `BROWNOUT` | Automatic pulses halted after 2 consecutive mid-pulse resets; check PSU / `SW3` / PWM and resume in Web UI. |
| `SYNCING` | Catching up missed minutes (1 pulse every `min_pulse_interval_ms`). |
| `AHEAD` | Clock is slightly ahead of NTP time; waiting for real time to catch up. |
| `HOLD>MAX` | Clock is more than `max_catchup_minutes` behind (or ahead during Autumn DST); waiting to realign. |
| `ADJ TIME` | Clock physical time has not been set yet. Open Web UI and set the displayed time. |
| `PAUSED` | Automatic motor drive disabled via Web UI. |
| `WIFI...` | Connecting to configured WiFi network. |
| `ERR WIFI` + QR | Failed to connect after 10 retries; raises fallback AP `Solari-Autopilot` (`192.168.4.1`) while retrying STA every 30 s. |
| `ERR NTP` | WiFi connected, waiting for NTP sync. |
| `ERR FLASH` | Flash journal partition error; motor halted for safety. |

## REST API Reference

| Method | Endpoint | Description |
|---|---|---|
| `GET` | `/` | Embedded single-page Web UI |
| `GET` | `/api/status` | Live clock state, WiFi info, NTP time, PWM duty, brownout/reset stats, Flash wear-leveling stats |
| `GET` | `/api/config` | Current NVS configuration (excludes WiFi password) |
| `POST` | `/api/config` | Update `pulse_mode`, `pulse_pwm_pct` (`25-100`), timings, TZ/DST, NTP server, OLED/sleep timeouts, `leds_disabled`, `motor_enabled`, `clear_brownout` |
| `POST` | `/api/clock/pulse` | Fire a manual +1 minute pulse and persist state |
| `POST` | `/api/clock/flip` | Invert `next_polarity` without advancing minute counter |
| `POST` | `/api/clock/set` | `{"hour": 14, "minute": 30}` — set physical clock time |
| `POST` | `/api/clock/align` | Set physical clock time to current local NTP `HH:MM` |
| `GET` | `/api/wifi/scan` | Scan and return nearby WiFi SSIDs and RSSI |
| `POST` | `/api/wifi/save` | Save WiFi credentials + optional static IPv4 (`{"ssid", "pass", "static_ip_enabled", ...}`) or enable offline mode (`{"offline_mode": true}`) and reboot |
| `POST` | `/api/factory-reset` | Erase NVS & Flash journal and reboot into AP setup mode |
