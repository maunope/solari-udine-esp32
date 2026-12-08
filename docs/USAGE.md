# Setup, Web UI, REST API & Troubleshooting

## First-Time Activation Workflow

1. **Power On (Unconfigured)**:
   - The ESP32-C3 starts WiFi Access Point **`Solari-Autopilot`** (open network, IP `192.168.4.1`).
   - The 0.42" OLED displays a **QR code** for `HTTP://192.168.4.1` alongside `SETUP / SOLARI`.
2. **Connect & Configure WiFi**:
   - Connect your phone/laptop to WiFi `Solari-Autopilot`.
   - Scan the QR code on the OLED (or follow the automatic Captive Portal pop-up, or open `http://192.168.4.1`).
   - In the **WiFi & System** tab, click **Scan WiFi Networks**, select your home WiFi, enter the password, and click **Save WiFi & Reboot**.
3. **Initial Clock Calibration**:
   - After reboot, the controller connects to your WiFi and syncs NTP.
   - Press the **`BOOT` button** briefly to display the QR code with the controller's new LAN IP address and open the Web UI.
   - In the **Control** tab:
     1. Select your **Pulse Mode** (`Single` or `Double`) under **Settings** if needed.
     2. Click **`+1 Min Pulse`** once to test motor movement. In **Single Pulse** mode, if the flap does not advance on the first click, click **`Flip Polarity`** (or click `+1 Min Pulse` again) to prime the coil phase.
     3. Enter the exact `HH:MM` currently shown on the physical Solari flaps and click **Save Clock Time** (or **Align to NTP** if you already matched it to current time).
   - The controller will now keep the clock synchronized automatically.

## Physical Button (`BOOT` on `GPIO9`)

| Action | Behavior |
|---|---|
| **Short press (< 2 s)** | Shows QR code with the current LAN IP address for 30 seconds (press again to dismiss). Also wakes the OLED if auto-off is enabled. |
| **Hold 2 s .. 10 s** | Displays `RESET IN Xs` with a progress bar. Release before 10 s to cancel. |
| **Hold 10 s** | Erases WiFi credentials, settings, and Flash clock journal, then reboots into Setup AP mode (`Solari-Autopilot`). |

## OLED Status & Error Codes

| OLED Message | Meaning |
|---|---|
| `SETUP` + QR | Unconfigured AP mode (`Solari-Autopilot`, `192.168.4.1`). |
| `HH:MM` + `OK` | Clock in sync with NTP local time. Bottom line shows `1P(+)`/`1P(-)`/`2P(+-)` and `DST`/`STD`. |
| `SYNCING` | Catching up missed minutes (1 pulse every 3 s). |
| `HOLD>MAX` | Clock is more than `max_catchup_minutes` behind (or ahead during Autumn DST); waiting to realign. |
| `ADJ TIME` | Clock physical time has not been set yet. Open Web UI and set the displayed time. |
| `PAUSED` | Automatic motor drive disabled via Web UI. |
| `WIFI...` | Connecting to configured WiFi network. |
| `ERR WIFI` + QR | Failed to connect to configured WiFi after 10 retries; automatically raises fallback AP `Solari-Autopilot` (`192.168.4.1`) with QR code so you can reconfigure WiFi, while retrying the saved network every 30 s in background. |
| `ERR NTP` | WiFi connected, but NTP time not yet received (check internet/NTP server). |
| `ERR FLASH` | Flash journal partition error; motor automatically halted for safety. |

## REST API Reference

| Method | Endpoint | Description |
|---|---|---|
| `GET` | `/` | Embedded single-page Web UI |
| `GET` | `/api/status` | Live clock state, WiFi info, NTP time, Flash wear-leveling stats |
| `GET` | `/api/config` | Current NVS configuration (excludes WiFi password) |
| `POST` | `/api/config` | Update pulse mode, timings, TZ, NTP server, OLED settings, `motor_enabled` |
| `POST` | `/api/clock/pulse` | Fire a manual +1 minute pulse and persist state |
| `POST` | `/api/clock/flip` | Invert `next_polarity` without advancing minute counter |
| `POST` | `/api/clock/set` | `{"hour": 14, "minute": 30}` — set physical clock time |
| `POST` | `/api/clock/align` | Set physical clock time to current local NTP `HH:MM` |
| `GET` | `/api/wifi/scan` | Scan and return nearby WiFi SSIDs and RSSI |
| `POST` | `/api/wifi/save` | `{"ssid": "...", "pass": "..."}` — save WiFi credentials and reboot |
| `POST` | `/api/factory-reset` | Erase NVS & Flash journal and reboot into AP setup mode |
