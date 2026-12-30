# Solari Udine AutoPilot (ESP32-C3 / Native ESP-IDF)

Minimalist, WiFi-connected (and standalone offline-capable) controller for electromechanical **Solari Udine** and compatible European slave flip clocks (e.g. Cifra 12, Dator, Boselli Icon 30, French 6V/12V/24V impulse clocks), built on **ESP32-C3** and native **ESP-IDF v5.5** (PlatformIO).

> **Evolution of the Arduino-Based Project**
>
> This repository is the direct evolution of the original Arduino-based controller: **[maunope/solariUdineAutoPilotArduino](https://github.com/maunope/solariUdineAutoPilotArduino)**.
>
> While keeping the same core goal (driving vintage slave flip clocks reliably without modifying their original mechanics), this ESP32-C3 generation was redesigned from scratch to replace the discrete Arduino + external RTC + external EEPROM + 555 hardware timer architecture with a single integrated WiFi MCU, adding:
> - **Automatic NTP timekeeping & POSIX DST** (no external RTC module or backup battery drift) plus a quartz-anchored **Offline Mode**;
> - **Internal 128 KB wear-leveled Flash journal** (replacing the external EEPROM) with persist-before-pulse brownout protection;
> - **Onboard OLED QR provisioning, mobile Web UI, Web OTA firmware updates, and Multi-Clock Unison** (`:00.000` synchronized clicks across multiple clocks);
> - **Ultrasonic 25 kHz PWM voltage scaling** (`6V / 9V / 12V / 24V` from a single switchable boost stage) and a compact **JLCPCB Full-SMT PCBA + 3D-printable enclosure**.

## Web Interface

<table>
  <tr>
    <td align="center"><img src="docs/images/web-ui-control.png" alt="Web UI Control" width="340"/><br/><sub><b>Control &amp; Live Split-Flap Status</b></sub></td>
    <td align="center"><img src="docs/images/web-ui-settings.png" alt="Web UI Settings" width="340"/><br/><sub><b>Pulse, PWM, DST, Timezone &amp; OLED Settings</b></sub></td>
  </tr>
</table>

## Hardware Editions

This repository maintains **two hardware tracks** side by side, both supported by the same firmware:

### 1. v2.6 Full-SMT JLCPCB PCBA (`kicad-v2-pcba/`, 64 × 37 mm) + 3D Enclosure (`case-v2-pcba/`)
All-in-one single-side SMT board manufactured and verified on **JLCPCB Economic PCBA** (KiCad 10 DRC verified, `0` errors, `0` unconnected, `BOM.csv`, `CPL.csv`, and `solari-v2-pcba-gerbers.zip` included). `v2.6` keeps the proven `v2.5` power/RF/driver layout 100% identical and upgrades `J2` to a full-size classic `5.0 mm` screw terminal:
- **MCU & Native USB-C**: `ESP32-C3-WROOM-02-N4` (`C2934560`) with native USB-Serial/JTAG flashing (`IO2`/`IO8` pull-ups + `TS-1187A-B-A-B` `QR/BOOT` & `RST` buttons) and `AMS1117-3.3` LDO.
- **12V / 24V Switchable Boost + Ultrasonic 25 kHz PWM (6V/9V/12V/24V)**: `MT3608` boost converter (`SWPA6045S220MT` `22 uH` `Isat=2.2A / Irms=1.8A`, `100 uF 35V`) with onboard 2-way slide switch (`SW3`) selecting `12.3V` (fail-safe open) or `24.0V` exact, combined with hardware `25 kHz` Drive/Brake (Slow Decay) PWM (`25-100%`) so a single board cleanly drives `6V` (`50%` @ `12V`), `9V`, `12V`, and `24V` electromechanical coils without series resistors.
- **MOSFET H-Bridge & Classic 5.0 mm Terminal**: TI `DRV8870DDAR` (`45V`, `3.6A`, up to `100 kHz` PWM) with full-size classic `5.0 mm` pitch screw terminal block **`J2`** (`KEFA KF301-5.0-2P`, `C474881`, `14-22 AWG`, `1.4 mm` drills fitting both `5.00 mm` and `5.08 mm` blocks).
- **Status LEDs & OLED**: Dual LEDs (`RUN` white `C2290` on `GPIO8`, `TX` red `C2286` on `GPIO21`, both software-disableable) and 4-pin I2C header `J3` supporting a flush `0.42"`/`0.49"` OLED or a low-soldered dual-color **`0.96" 128×64` SSD1306 OLED**.
- **Expansion Header (`J4`, DNP)**: Unpopulated `1×7` `2.54 mm` header omitted from `BOM.csv`/`CPL.csv`: `5V, 3V3, GND, GPIO0 (ADC), GPIO1 (ADC), GPIO20 (RX), GPIO10` (GPIOs are `3.3V` logic). *(Note: earlier `v2.5` boards also had an unpopulated `1×2` `J5` boost-rail header, removed on `v2.6` to give full clearance to the `KF301` block.)*
- **Print-Tested 3D Snap-Fit Enclosure (`case-v2-pcba/`, `68.9 × 41.9 × 18.85 mm`)**: Watertight manifold STLs (`solari_v25_base.stl` + `solari_v25_lid.stl`, 0 supports, fits **both `v2.6` `KF301-5.0-2P` and `v2.5` `KF350-3.5-2P`**) plus parametric Python (`manifold3d`) and OpenSCAD sources. Features a chamfered `0.96"` OLED window with internal light-shroud collar, horizontal `0.8 mm` flexure spring buttons with offset feet clearing the OLED overhang, dedicated anti-flex PCB posts under `QR` and `RST`, baffled LED peepholes, `J3`/`J2` ceiling relief pockets, and `SW3` sealed safely inside.

> **Warning (v2.5 / v2.6 Short-Circuit Protection & PSU Sizing):** The coil output **`J2`** is protected by the `DRV8870` internal OCP (typ. `4.5 A`, hiccup retry), UVLO (`~6.4 V`), and thermal shutdown, though partial shorts can still sag the `5V` USB rail and the firmware has no `nFAULT` feedback. The unpopulated expansion pins on **`J4` (`5V`/`3V3`)** (and **`J5` (`V+`/`G`)** on earlier `v2.5` boards) have **no onboard fuse or limiter** — see [docs/HARDWARE.md](docs/HARDWARE.md#v25--v26-power-ratings--short-circuit-behavior) for datasheet current limits, PSU sizing, and optional `R8` current limiting.

![v2.6 Full-SMT PCBA Layout](docs/images/pcba-v2.5-full-smt.png)

![v2.6 3D-Printable Snap-Fit Enclosure](case-v2-pcba/preview_3d.png)

### 2. v1.5 DIY Breakout PCB (`kicad/`, 84 × 36 mm) + 3D Enclosure (`case/`)
Through-hole breakout carrier for off-the-shelf modules (**ESP32-C3 0.42" OLED** + **L293D DIP-16** + **MT3608 USB boost**), with 4× M3 mounting holes, matching unpopulated `2.54 mm` expansion headers **`J2`** (`1×7`: `5V, 3V3, GND, GPIO0, GPIO1, GPIO20, GPIO10`) and **`J3`** (`1×2`: `24V, GND`), and a snap-fit 3D-printable enclosure (`solari_case_base.stl` + `solari_case_lid.stl`):

![v1.5 Breakout PCB Layout](docs/images/pcb-v1.5-breakout.png)

## Key Features (`v2.4.3` / `v1.4.3`)

- **Web UI OTA Firmware Update & Automatic Rollback**: Dual `1.75 MB` OTA partition layout (`ota_0` / `ota_1`, preserving NVS and the `clock_state` ring-buffer at `0x1E0000`) with browser upload (`POST /api/ota`), board-target mismatch guard (`v1.x` vs `v2.x`), and ESP-IDF automatic rollback if a new image fails startup verification.
- **Multi-Clock Unison (`Scatto Unisono`)**: Precision `:00.000` firing via `gettimeofday()`, automatic 15-minute SNTP resync (30-minute standard), automatic Light Sleep bypass (keeping the `40 MHz` quartz active while OLED Auto-Off still turns the screen off), and a `0-500 ms` fine mechanical delay to align different clock models to a single audible click.
- **Cool Low-Power Operation (`80 MHz` CPU + Wi-Fi Modem Sleep)**: Runs the ESP32-C3 at `80 MHz` with `WIFI_PS_MIN_MODEM` in STA mode (cutting active ESP32 current by ~65% while keeping the `40 MHz` crystal, Web UI, and OTA always live; switches to `WIFI_PS_NONE` automatically during OTA uploads).
- **Configurable Wi-Fi TX Power & v1.5 RF Watchdog**: Live `esp_wifi_set_max_tx_power()` selector across all 11 ESP32-C3 hardware steps (`2.0-20.0 dBm`, plus board-aware `Auto`: `8.5 dBm` on v1.5 `0.42"` OLED, `20.0 dBm` on v2.5/v2.6 `WROOM-02`), with `<= 15 dBm` STA ceiling, `8.5 dBm` AP lock, and automatic 3-retry fallback to `8.5 dBm` on v1.5.
- **Custom Clock Name & DHCP Hostname**: Optional per-clock name (up to 32 chars in **Settings**) displayed in the Web UI header, browser tab `<title>`, clock flap label, OLED boot splash, `/api/status` & `/api/config`, and automatically applied as STA DHCP hostname (`solari-<slug>`).

- **Ultrasonic `25 kHz` Hardware PWM (Drive / Low-Side Slow Decay)**: Configurable `25-100%` duty cycle (`100%` = pure steady DC; `50%` with `SW3 = 12V` outputs `~6.15V` effective on pure electromagnetic coils regardless of coil resistance, halving boost/PSU draw). Verified on a `57 Ohm` 6V Boselli Icon 30 across full-hour flips (`0.66 W`).
- **Offline / No-Internet Standalone Mode**: Runs as a pure `1 pulse / 60.000 s` impulse generator anchored on the `40 MHz` quartz crystal (`±10 ppm`, ~`26 s/month`, Light Sleep disabled to avoid internal RC drift), offering the `Solari-Autopilot` AP (`192.168.4.1`) on demand (auto-off after idle timeout when no clients are connected; wakes on `QR`/`BOOT` press; saved WiFi credentials preserved).
- **Persist-Before-Pulse & Brownout Guard**: Persists the Flash ring-buffer *before* energizing the coil (clean writes at stable `3.3V` and zero infinite retry loops on the same minute), detects mid-pulse ESP32-C3 brownouts via `RTC_NOINIT` + NVS counter (`BOD WARN` / `BROWNOUT` halt after 2 consecutive failures + dismissible Web UI banner), applies a `5 s` boot delay and `15 s` post-brownout backoff.
- **No External RTC or EEPROM**: Uses ESP32-C3 NTP synchronization (with automatic DST via standard POSIX `TZ` strings) and a dedicated 128 KB `clock_state` Flash wear-leveling ring-buffer (`32 sectors × 128 slots = 4,096 slots`, ~`128` erase cycles/year).
- **Single & Double Pulse Modes + Mechanical Protection**: Configurable pulse duration (`100-1500 ms`), double-pulse gap, minimum inter-pulse interval, max catch-up limit (auto-handles Autumn DST fall-back), one-click phase flip, static IPv4 or DHCP, and software disable for all onboard LEDs.
- **OLED Dashboard & QR Provisioning**:
  - **0.96" `128×64` dual-color OLED**: Shows engine state + pulse/PWM/DST mode in the yellow bar, large physical clock `HH:MM` in the blue center, and live `NTP HH:MM:SS` (plus minute offset when syncing/ahead) on the bottom line.
  - **Short press `QR`/`BOOT`**: Displays a scannable QR code + full LAN IP + RSSI cleanly inside the blue zone (`WEB UI  SCAN QR` in yellow) for 30 s, or wakes the board from Light Sleep / Offline AP idle.
  - **Hold `QR`/`BOOT` 10 s**: Countdown bar + full Factory Reset.

## Repository Structure

```text
solari-udine-esp32/
├── LICENSE                 # MIT License (root software license)
├── LICENSE-SOFTWARE        # MIT License (firmware & software)
├── LICENSE-HARDWARE        # CERN-OHL-P v2.0 (PCB, Gerbers, BOM & 3D enclosures)
├── platformio.ini          # PlatformIO ESP-IDF v5.5 envs (v1.5 OLED & v2.5/v2.6 PCBA)
├── partitions.csv          # 4MB flash layout with 128KB clock_state ring-buffer
├── sdkconfig.defaults      # USB Serial/JTAG console, task stacks, HTTP/SNTP defaults
├── src/                    # Native ESP-IDF C firmware + embedded Web UI (MIT)
├── kicad/                  # v1.5 DIY Breakout PCB (84x36mm) + Gerbers (CERN-OHL-P v2)
├── kicad-v2-pcba/          # v2.6 Full-SMT JLCPCB PCBA (64x37mm, KF301 5.0mm) + BOM/CPL/Gerbers (CERN-OHL-P v2)
├── case/                   # 3D-printable snap-fit enclosure for v1.5 (CERN-OHL-P v2)
├── case-v2-pcba/           # Print-tested 3D snap-fit enclosure for v2.5/v2.6 + 0.96" OLED (CERN-OHL-P v2)
└── docs/
    ├── images/             # PCB layouts, enclosure previews & Web UI screenshots
    ├── HARDWARE.md         # BOM, pinout, power ratings, short-circuit & wiring guide
    ├── ARCHITECTURE.md     # Flash wear-leveling math, OLED QR & state machine
    └── USAGE.md            # First-time setup, offline mode, PWM, API & troubleshooting
```

## Quick Start

### Option 1: Precompiled Binaries (Recommended — No Build Tools Needed)

Download the ready-to-flash `.bin` files built directly from source on the **[Releases](https://github.com/maunope/solari-udine-esp32/releases/latest)** page:

| Hardware Edition | First-Time USB Flash (`0x0`) | Web UI OTA Update |
| :--- | :--- | :--- |
| **v1.5 DIY Breakout** (0.42" OLED + L293D) | `solari-udine-v1.5-esp32c3-oled-factory.bin` | `solari-udine-v1.5-esp32c3-oled-ota.bin` |
| **v2.5 / v2.6 Full-SMT PCBA** (DRV8870 + 0.96" OLED) | `solari-udine-v2.6-esp32c3-pcba-factory.bin` | `solari-udine-v2.6-esp32c3-pcba-ota.bin` |

- **From Browser (Chrome / Edge, zero install):** Open [Espressif esptool-js](https://espressif.github.io/esptool-js/), click **Connect**, set Flash Address to **`0x0`**, select the `*-factory.bin` for your board, and click **Program**.
- **From Terminal (`esptool`):**
  ```bash
  # v1.5 DIY Breakout
  esptool.py --chip esp32c3 write_flash 0x0 solari-udine-v1.5-esp32c3-oled-factory.bin

  # v2.5 / v2.6 Full-SMT PCBA
  esptool.py --chip esp32c3 write_flash 0x0 solari-udine-v2.6-esp32c3-pcba-factory.bin
  ```
- **Future Updates (OTA):** Upload the matching `*-ota.bin` directly from the Web UI (**System -> Firmware OTA Update**, with automatic rollback protection).

### Option 2: Build from Source (PlatformIO)

1. Open this folder in **VS Code** with the **PlatformIO IDE** extension installed (or use the `pio` CLI).
2. Build and upload for your hardware edition (`scripts/merge_bin.py` also generates `firmware-factory.bin` alongside `firmware.bin`):
   ```bash
   # v1.5 DIY Breakout (ESP32-C3 0.42" OLED + L293D)
   pio run -e esp32-c3-oled -t upload

   # v2.5 / v2.6 Full-SMT PCBA (ESP32-C3-WROOM-02-N4 + DRV8870 + 0.96" OLED)
   pio run -e esp32-c3-v2-pcba -t upload
   ```

### First-Time Hardware Calibration & WiFi Setup
3. Before connecting your clock coil, measure its DC resistance with a multimeter and verify the output voltage:
   - **v2.5 / v2.6 PCBA**: Set `SW3` to `12V` (recommended starting point; use `50%` PWM in Web UI for `6V` coils) or `24V` only for high-resistance `24V` coils (`>= 80 Ohm`), and power via USB-C (a `5V / 2-3A` adapter is recommended for high-load `24V` pulses).
   - **v1.5 DIY Breakout**: Disconnect the ESP32-C3 USB-C, calibrate the MT3608 trimpot, and power via the MT3608 USB port.
4. Connect to WiFi `Solari-Autopilot`, scan the QR code on the OLED (or open `http://192.168.4.1`), configure WiFi (or enable **Offline Mode**), select pulse mode / PWM duty, and calibrate the physical clock time.

## Documentation

- [Hardware, BOM, Power Ratings & Wiring Guide](docs/HARDWARE.md)
- [Firmware Architecture & Flash Wear-Leveling](docs/ARCHITECTURE.md)
- [Setup, Web UI, Offline Mode, PWM, REST API & Troubleshooting](docs/USAGE.md)

## Disclaimer & Electrical Safety

> **IMPORTANT — Educational & Amateur Documentation Only**
>
> - **Design documentation provided "AS IS"**: All firmware, schematics, PCB layouts, Gerber files, BOMs, and 3D case models in this repository are shared free of charge solely for educational, experimental, and amateur purposes. They do **not** constitute a finished, certified commercial product (no CE, RED, EMC, LVD, FCC, UL, or RoHS certification).
> - **Builder responsibility**: Anyone who manufactures, assembles, modifies, or operates this hardware assumes **sole and full responsibility** for electrical safety, thermal management, compliance with local regulations (including CE/RED/EMC/RoHS/WEEE rules), and any damage to vintage clock mechanisms or property.
> - **Electrical warnings**: This is an extra-low-voltage (**SELV**) DC controller (`5 V DC` USB-C input, max `24.0 V DC` coil output — **never** connect directly to `110-230 V AC` mains). Power the board exclusively from a certified, double-insulated (**Class II**) external `5 V` USB power supply isolated from `230 V AC` mains, and protect the power input/coil circuit with an appropriately rated fuse (optional `R8` hardware current limiting on `v2.5`/`v2.6`; unpopulated `J4`/`J5` headers are unfused). Always measure your clock coil DC resistance and verify the boost converter output voltage with a multimeter **before** connecting a vintage clock mechanism.

## License

This project uses separate open-source licenses for software and hardware:

- **Firmware & Software** (`src/`, `platformio.ini`, scripts): licensed under the **MIT License** (`MIT`) — see [LICENSE-SOFTWARE](LICENSE-SOFTWARE), [LICENSE](LICENSE), and [src/LICENSE.txt](src/LICENSE.txt).
- **Hardware & 3D Enclosures** (`kicad/`, `kicad-v2-pcba/`, `case/`, `case-v2-pcba/` — schematics, PCBs, Gerbers, BOM/CPL, OpenSCAD & STL models): licensed under the **CERN Open Hardware Licence Version 2 - Permissive (`CERN-OHL-P-2.0`)** — see [LICENSE-HARDWARE](LICENSE-HARDWARE) and the per-folder `LICENSE.txt` files.

Both licenses include explicit **AS IS** warranty disclaimers and limitations of liability.
