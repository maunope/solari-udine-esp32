# Solari Udine AutoPilot (ESP32-C3 / Native ESP-IDF)

Minimalist, WiFi-connected controller for electromechanical **Solari Udine** flip clocks (e.g. Cifra 12, Dator, slave clocks driven by 24V alternating or double pulses), built on **ESP32-C3 with integrated 0.42" OLED (72x40)** and native **ESP-IDF v5.5** (PlatformIO).

Successor to [solariUdineAutoPilotArduino](https://github.com/maunope/solariUdineAutoPilotArduino), redesigned from scratch to eliminate external RTC, external EEPROM, and the 555 hardware timer while adding WiFi provisioning via OLED QR code, NTP + automatic DST, wear-leveled internal Flash persistence, and a mobile-friendly Web UI.

## Web Interface

<table>
  <tr>
    <td align="center"><img src="docs/images/web-ui-control.png" alt="Web UI Control" width="340"/><br/><sub><b>Control &amp; Live Split-Flap Status</b></sub></td>
    <td align="center"><img src="docs/images/web-ui-settings.png" alt="Web UI Settings" width="340"/><br/><sub><b>Pulse, DST, Timezone &amp; OLED Settings</b></sub></td>
  </tr>
</table>

## Hardware Editions

This repository maintains **two hardware tracks** side by side, both supported by the same firmware:

### 1. v2.5 Full-SMT JLCPCB PCBA (`kicad-v2-pcba/`, 68 × 44 mm)
All-in-one single-side SMT board ready for **JLCPCB Economic PCBA** (KiCad 9 DRC verified, `0` shorts, `BOM.csv`, `CPL.csv`, and `solari-v2-pcba-gerbers.zip` included):
- **MCU & Native USB-C**: `ESP32-C3-MINI-1-N4` with native USB-Serial/JTAG flashing (`IO2`/`IO8` pull-ups + `QR/BOOT` & `RST` buttons) and `AMS1117-3.3` LDO.
- **12V / 24V Switchable Boost**: `MT3608` boost converter with onboard 2-way slide switch (`SW3`) selecting `12.3V` (fail-safe open) or `24.0V` exact.
- **MOSFET H-Bridge**: TI `DRV8870DDAR` (45V, 3.6A) with compact `3.5 mm` coil screw terminal (`KF350-3.5-2P`).
- **Status LEDs & OLED**: Dual LEDs (`RUN` green on `GPIO8`, `TX` red on `GPIO21/U0TXD`), 4-pin I2C header `J3`, and 4× M2 (`23.0 × 23.5 mm`) standoff holes for a standard `0.96" 128×64` OLED.
- **Expansion & Aux Power Headers (`J4` & `J5`, DNP)**: Unpopulated `2.54 mm` headers omitted from `BOM.csv`/`CPL.csv`:
  - **`J4` (`1×7`, `EXT`, clear of OLED edge)**: `5V, 3V3, GND, GPIO0 (ADC), GPIO1 (ADC), GPIO20 (RX), GPIO10` (GPIOs are `3.3V` logic).
  - **`J5` (`1×2`, `12/24V`, isolated below `COIL`)**: Pre-H-bridge boost rail (`12.3V` or `24.0V` per `SW3`) + `GND`.

![v2.5 Full-SMT PCBA Layout](docs/images/pcba-v2.5-full-smt.png)

### 2. v1.5 DIY Breakout PCB (`kicad/`, 84 × 36 mm) + 3D Enclosure (`case/`)
Through-hole breakout carrier for off-the-shelf modules (**ESP32-C3 0.42" OLED** + **L293D DIP-16** + **MT3608 USB boost**), with 4× M3 mounting holes, matching unpopulated `2.54 mm` expansion headers **`J2`** (`1×7`: `5V, 3V3, GND, GPIO0, GPIO1, GPIO20, GPIO10`) and **`J3`** (`1×2`: `24V, GND`), and a snap-fit 3D-printable enclosure (`solari_case_base.stl` + `solari_case_lid.stl`):

![v1.5 Breakout PCB Layout](docs/images/pcb-v1.5-breakout.png)

> **Note:** The 3D-printable enclosure (`case/`) is still untested on a physical printer — fit tolerances and snap-fit catches may require minor adjustments after the first test print.

![v1.5 3D-Printable Enclosure](docs/images/case-v1.5-enclosure.png)

## Key Features

- **Ultra-minimal BOM**: ESP32-C3 0.42" OLED board + L293D H-Bridge (both channels paralleled for 1.2A drive) + MT3608 USB 5V-to-24V boost converter + 3 decoupling capacitors + 1 pull-down resistor.
- **No external RTC**: Uses the ESP32-C3 internal RTC (kept continuously active, no deep sleep) synchronized via SNTP, with automatic DST via standard POSIX `TZ` strings.
- **No external EEPROM (Flash Wear-Leveling)**: Dedicated 128 KB `clock_state` flash partition structured as a power-fail-safe append-only ring-buffer (32 sectors x 128 slots = 4,096 slots). Writing once per minute yields ~128 sector erase cycles/year (~780 years theoretical endurance on 100k-cycle NOR flash).
- **Single & Double Pulse Modes**:
  - **Single Pulse (Alternating)**: Alternates `+24V` and `-24V` on each minute tick, persisting `next_polarity` in Flash so power losses never lose phase. Includes a one-click `Flip Polarity` control in the Web UI.
  - **Double Pulse**: Sends `+24V`, configurable gap, then `-24V` for each minute tick.
- **Mechanical Protection**: Configurable pulse duration (default `600 ms`), minimum interval between automatic pulses (default `3 s`), and max catch-up limit (default `120 min`, beyond which the clock pauses until real time aligns again — also handling Autumn DST fall-back automatically).
- **Zero-Hassle OLED QR Provisioning**:
  - When unconfigured, raises WiFi AP `Solari-Autopilot` (`192.168.4.1`) with Captive Portal and displays a scannable **QR Version 1 (21x21)** on the 72x40 OLED.
  - Once configured in WiFi STA mode, a **short press** of the onboard `BOOT` button displays the QR code of the current LAN IP address for 30 seconds.
  - Holding `BOOT` for **10 seconds** shows a countdown bar and performs a full Factory Reset.
- **Onboard Error Reporting**: Clearly displays `ERR WIFI`, `ERR NTP`, `ERR FLASH`, and `ADJ TIME` on the 0.42" OLED.
- **KiCad 8 Hardware Design**: Complete schematic, inline 84x35 mm double-sided PCB (4x M3 corner mounting holes at 77x28 mm pitch, USB 5V on left short edge, 24V coil terminal on right short edge, dual B.Cu/F.Cu GND copper pours), and custom footprints for the ESP32-C3 0.42" OLED (20x25 mm) and MT3608 USB (30x17 mm, 14.5x25.3 mm hole pitch) modules in [`kicad/`](kicad/).

## Repository Structure

```text
solari-udine-esp32/
├── platformio.ini          # PlatformIO ESP-IDF v5.5 envs (v1.5 OLED & v2.5 PCBA)
├── partitions.csv          # 4MB flash layout with 128KB clock_state ring-buffer
├── sdkconfig.defaults      # USB Serial/JTAG console, no PM sleep, HTTP/SNTP defaults
├── src/                    # Native ESP-IDF C firmware + embedded Web UI
├── kicad/                  # v1.5 DIY Breakout PCB (84x36mm) + Gerbers
├── kicad-v2-pcba/          # v2.5 Full-SMT JLCPCB PCBA (68x44mm) + BOM/CPL/Gerbers
├── case/                   # 3D-printable snap-fit enclosure for v1.5 (OpenSCAD + STLs)
└── docs/
    ├── images/             # PCB layouts, 3D enclosure preview & Web UI screenshots
    ├── HARDWARE.md         # BOM, pinout, wiring, perfboard/PCB build & power notes
    ├── ARCHITECTURE.md     # Flash wear-leveling math, OLED QR & state machine
    └── USAGE.md            # First-time setup, Web UI, API reference & troubleshooting
```

## Quick Start (PlatformIO)

1. Open this folder in **VS Code** with the **PlatformIO IDE** extension installed (or use the `pio` CLI).
2. Build and upload for your hardware edition:
   ```bash
   # v1.5 DIY Breakout (ESP32-C3 0.42" OLED + L293D)
   pio run -e esp32-c3-oled -t upload

   # v2.5 Full-SMT PCBA (ESP32-C3-MINI-1 + DRV8870 + 0.96" OLED)
   pio run -e esp32-c3-v2-pcba -t upload
   ```
4. Disconnect ESP32-C3 USB-C, verify the MT3608 output is adjusted to **24.0 V** with a multimeter, connect the Solari coil, and power the board via the MT3608 USB port.
5. Connect to WiFi `Solari-Autopilot`, scan the QR code on the OLED (or browse to `http://192.168.4.1`), configure your WiFi network, and set the physical time shown on your flip clock.

## Documentation

- [Hardware, BOM & Wiring Guide](docs/HARDWARE.md)
- [Firmware Architecture & Flash Wear-Leveling](docs/ARCHITECTURE.md)
- [Setup, Web UI, REST API & Troubleshooting](docs/USAGE.md)

## Disclaimer

This is a DIY hardware/firmware project. Always verify the MT3608 boost output voltage with a multimeter **before** connecting your Solari Udine clock coil. Use at your own risk.
