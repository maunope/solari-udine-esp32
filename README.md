# Solari Udine AutoPilot (ESP32-C3 / Native ESP-IDF)

Minimalist, WiFi-connected (and standalone offline-capable) controller for electromechanical **Solari Udine** and compatible European slave flip clocks (e.g. Cifra 12, Dator, Boselli Icon 30, French 6V/12V/24V impulse clocks), built on **ESP32-C3** and native **ESP-IDF v5.5** (PlatformIO).

Successor to [solariUdineAutoPilotArduino](https://github.com/maunope/solariUdineAutoPilotArduino), redesigned from scratch to eliminate external RTC, external EEPROM, and the 555 hardware timer while adding WiFi provisioning via OLED QR code, NTP + automatic DST, wear-leveled internal Flash persistence, ultrasonic 25 kHz PWM voltage scaling (6V/9V/12V/24V), offline pulse-only mode, brownout detection, and a mobile-friendly Web UI.

## Web Interface

<table>
  <tr>
    <td align="center"><img src="docs/images/web-ui-control.png" alt="Web UI Control" width="340"/><br/><sub><b>Control &amp; Live Split-Flap Status</b></sub></td>
    <td align="center"><img src="docs/images/web-ui-settings.png" alt="Web UI Settings" width="340"/><br/><sub><b>Pulse, PWM, DST, Timezone &amp; OLED Settings</b></sub></td>
  </tr>
</table>

## Hardware Editions

This repository maintains **two hardware tracks** side by side, both supported by the same firmware:

### 1. v2.5 Full-SMT JLCPCB PCBA (`kicad-v2-pcba/`, 64 × 37 mm) + 3D Enclosure (`case-v2-pcba/`)
All-in-one single-side SMT board manufactured and verified on **JLCPCB Economic PCBA** (KiCad 9 DRC verified, `0` shorts, `BOM.csv`, `CPL.csv`, and `solari-v2-pcba-gerbers.zip` included):
- **MCU & Native USB-C**: `ESP32-C3-WROOM-02-N4` (`C2934560`) with native USB-Serial/JTAG flashing (`IO2`/`IO8` pull-ups + `TS-1187A-B-A-B` `QR/BOOT` & `RST` buttons) and `AMS1117-3.3` LDO.
- **12V / 24V Switchable Boost + Ultrasonic 25 kHz PWM (6V/9V/12V/24V)**: `MT3608` boost converter (`SWPA6045S220MT` `22 uH` `Isat=2.2A / Irms=1.8A`, `100 uF 35V`) with onboard 2-way slide switch (`SW3`) selecting `12.3V` (fail-safe open) or `24.0V` exact, combined with hardware `25 kHz` Drive/Brake (Slow Decay) PWM (`25-100%`) so a single board cleanly drives `6V` (`50%` @ `12V`), `9V`, `12V`, and `24V` electromechanical coils without series resistors.
- **MOSFET H-Bridge**: TI `DRV8870DDAR` (`45V`, `3.6A`, up to `100 kHz` PWM) with compact `3.5 mm` coil screw terminal (`KF350-3.5-2P`).
- **Status LEDs & OLED**: Dual LEDs (`RUN` white `C2290` on `GPIO8`, `TX` red `C2286` on `GPIO21`, both software-disableable) and 4-pin I2C header `J3` supporting a flush `0.42"`/`0.49"` OLED or a low-soldered dual-color **`0.96" 128×64` SSD1306 OLED**.
- **Expansion & Aux Power Headers (`J4` & `J5`, DNP)**: Unpopulated `2.54 mm` headers omitted from `BOM.csv`/`CPL.csv`:
  - **`J4` (`1×7`, `EXT`)**: `5V, 3V3, GND, GPIO0 (ADC), GPIO1 (ADC), GPIO20 (RX), GPIO10` (GPIOs are `3.3V` logic).
  - **`J5` (`1×2`, `V+ / G`)**: Pre-H-bridge boost rail (`12.3V` or `24.0V` per `SW3`) + `GND`.
- **Print-Tested 3D Snap-Fit Enclosure (`case-v2-pcba/`, `68.9 × 41.9 × 18.85 mm`)**: Watertight manifold STLs (`solari_v25_base.stl` + `solari_v25_lid.stl`, 0 supports) plus parametric Python (`manifold3d`) and OpenSCAD sources. Features a chamfered `0.96"` OLED window with internal light-shroud collar, horizontal `0.8 mm` flexure spring buttons with offset feet clearing the OLED overhang, dedicated anti-flex PCB posts under `QR` and `RST`, baffled LED peepholes, `J3` pin ceiling relief, and `SW3` sealed safely inside.

> **Warning (v2.5 Short-Circuit Protection & PSU Sizing):** The coil output **`J2`** is protected by the `DRV8870` internal OCP (typ. `4.5 A`, hiccup retry), UVLO (`~6.4 V`), and thermal shutdown, though partial shorts can still sag the `5V` USB rail and the firmware has no `nFAULT` feedback. The auxiliary power pins on **`J5` (`V+`/`G`)** and **`J4` (`5V`/`3V3`)** have **no onboard fuse or limiter** — a direct DC path exists from `+5V` through `L1` and `D1` to `J5`, so shorting them relies solely on the upstream USB supply and can damage `L1`/`D1`. See [docs/HARDWARE.md](docs/HARDWARE.md#v25-power-ratings--short-circuit-behavior) for datasheet current limits, PSU sizing, and optional `R8` current limiting.

![v2.5 3D-Printable Snap-Fit Enclosure](case-v2-pcba/preview_3d.png)

### 2. v1.5 DIY Breakout PCB (`kicad/`, 84 × 36 mm) + 3D Enclosure (`case/`)
Through-hole breakout carrier for off-the-shelf modules (**ESP32-C3 0.42" OLED** + **L293D DIP-16** + **MT3608 USB boost**), with 4× M3 mounting holes, matching unpopulated `2.54 mm` expansion headers **`J2`** (`1×7`: `5V, 3V3, GND, GPIO0, GPIO1, GPIO20, GPIO10`) and **`J3`** (`1×2`: `24V, GND`), and a snap-fit 3D-printable enclosure (`solari_case_base.stl` + `solari_case_lid.stl`):

![v1.5 Breakout PCB Layout](docs/images/pcb-v1.5-breakout.png)

## Key Features (`v2.2.0` / `v1.2.0`)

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
├── platformio.ini          # PlatformIO ESP-IDF v5.5 envs (v1.5 OLED & v2.5 PCBA)
├── partitions.csv          # 4MB flash layout with 128KB clock_state ring-buffer
├── sdkconfig.defaults      # USB Serial/JTAG console, task stacks, HTTP/SNTP defaults
├── src/                    # Native ESP-IDF C firmware + embedded Web UI
├── kicad/                  # v1.5 DIY Breakout PCB (84x36mm) + Gerbers
├── kicad-v2-pcba/          # v2.5 Full-SMT JLCPCB PCBA (64x37mm) + BOM/CPL/Gerbers
├── case/                   # 3D-printable snap-fit enclosure for v1.5 (OpenSCAD + STLs)
├── case-v2-pcba/           # Print-tested 3D snap-fit enclosure for v2.5 + 0.96" OLED
└── docs/
    ├── images/             # PCB layouts, enclosure previews & Web UI screenshots
    ├── HARDWARE.md         # BOM, pinout, power ratings, short-circuit & wiring guide
    ├── ARCHITECTURE.md     # Flash wear-leveling math, OLED QR & state machine
    └── USAGE.md            # First-time setup, offline mode, PWM, API & troubleshooting
```

## Quick Start (PlatformIO)

1. Open this folder in **VS Code** with the **PlatformIO IDE** extension installed (or use the `pio` CLI).
2. Build and upload for your hardware edition:
   ```bash
   # v1.5 DIY Breakout (ESP32-C3 0.42" OLED + L293D)
   pio run -e esp32-c3-oled -t upload

   # v2.5 Full-SMT PCBA (ESP32-C3-WROOM-02-N4 + DRV8870 + 0.96" OLED)
   pio run -e esp32-c3-v2-pcba -t upload
   ```
3. Before connecting your clock coil, measure its DC resistance with a multimeter and verify the output voltage:
   - **v2.5 PCBA**: Set `SW3` to `12V` (recommended starting point; use `50%` PWM in Web UI for `6V` coils) or `24V` only for high-resistance `24V` coils (`>= 80 Ohm`), and power via USB-C (a `5V / 2-3A` adapter is recommended for high-load `24V` pulses).
   - **v1.5 DIY Breakout**: Disconnect the ESP32-C3 USB-C, calibrate the MT3608 trimpot, and power via the MT3608 USB port.
4. Connect to WiFi `Solari-Autopilot`, scan the QR code on the OLED (or open `http://192.168.4.1`), configure WiFi (or enable **Offline Mode**), select pulse mode / PWM duty, and calibrate the physical clock time.

## Documentation

- [Hardware, BOM, Power Ratings & Wiring Guide](docs/HARDWARE.md)
- [Firmware Architecture & Flash Wear-Leveling](docs/ARCHITECTURE.md)
- [Setup, Web UI, Offline Mode, PWM, REST API & Troubleshooting](docs/USAGE.md)

## Disclaimer & Electrical Safety

> **IMPORTANT — Educational & Amateur Documentation Only**
>
> - **Design documentation provided "AS IS"**: All firmware, schematics, PCB layouts, Gerber files, BOMs, and 3D case models in this repository are shared solely for educational, experimental, and amateur purposes. They do **not** constitute a finished, certified commercial product (no CE, RED, FCC, UL, or RoHS certification).
> - **Builder responsibility**: Anyone who manufactures, assembles, modifies, or operates this hardware assumes **sole and full responsibility** for electrical safety, thermal management, compliance with local regulations (including EMC/RoHS/radio rules), and any damage to vintage clock mechanisms or property.
> - **Electrical warnings**: Power the board exclusively from a certified, double-insulated (**Class II**) external 5V USB power supply isolated from 230V AC mains. Protect the power input/coil circuit with an appropriately rated fuse. Always measure your clock coil DC resistance and verify the boost converter output voltage (max 24V DC) with a multimeter **before** connecting a vintage clock mechanism.

## License

This project uses separate open-source licenses for software and hardware:

- **Firmware & Software** (`src/`, scripts): licensed under the **MIT License** — see [LICENSE-SOFTWARE](LICENSE-SOFTWARE) (and [LICENSE](LICENSE)).
- **Hardware** (`kicad/`, `kicad-v2-pcba/`, `case/`, schematics, PCBs, Gerbers, BOM/CPL, 3D models): licensed under the **CERN Open Hardware Licence Version 2 - Permissive (CERN-OHL-P v2)** — see [LICENSE-HARDWARE](LICENSE-HARDWARE).

Both licenses include explicit **AS IS** warranty disclaimers and limitations of liability.
