# Solari Udine AutoPilot (ESP32-C3 / Native ESP-IDF)

Minimalist, WiFi-connected controller for electromechanical **Solari Udine** flip clocks (e.g. Cifra 12, Dator, slave clocks driven by 24V alternating or double pulses), built on **ESP32-C3 with integrated 0.42" OLED (72x40)** and native **ESP-IDF v5.5** (PlatformIO).

Successor to [solariUdineAutoPilotArduino](https://github.com/maunope/solariUdineAutoPilotArduino), redesigned from scratch to eliminate external RTC, external EEPROM, and the 555 hardware timer while adding WiFi provisioning via OLED QR code, NTP + automatic DST, wear-leveled internal Flash persistence, and a mobile-friendly Web UI.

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
├── platformio.ini          # PlatformIO ESP-IDF v5.5 configuration
├── partitions.csv          # 4MB flash layout with 128KB clock_state ring-buffer
├── sdkconfig.defaults      # USB Serial/JTAG console, no PM sleep, HTTP/SNTP defaults
├── src/                    # Native ESP-IDF C firmware + embedded Web UI
├── kicad/                  # KiCad 8 schematic, PCB, and custom footprints
└── docs/
    ├── HARDWARE.md         # BOM, pinout, wiring, perfboard/PCB build & power notes
    ├── ARCHITECTURE.md     # Flash wear-leveling math, OLED 72x40 QR & state machine
    └── USAGE.md            # First-time setup, Web UI, API reference & troubleshooting
```

## Quick Start (PlatformIO)

1. Open this folder in **VS Code** with the **PlatformIO IDE** extension installed (or use the `pio` CLI).
2. Connect the **ESP32-C3 0.42" OLED** via its USB-C port (**disconnect the MT3608 USB cable while flashing**).
3. Build and upload:
   ```bash
   pio run -t upload
   pio device monitor
   ```
4. Disconnect ESP32-C3 USB-C, verify the MT3608 output is adjusted to **24.0 V** with a multimeter, connect the Solari coil, and power the board via the MT3608 USB port.
5. Connect to WiFi `Solari-Autopilot`, scan the QR code on the OLED (or browse to `http://192.168.4.1`), configure your WiFi network, and set the physical time shown on your flip clock.

## Documentation

- [Hardware, BOM & Wiring Guide](docs/HARDWARE.md)
- [Firmware Architecture & Flash Wear-Leveling](docs/ARCHITECTURE.md)
- [Setup, Web UI, REST API & Troubleshooting](docs/USAGE.md)

## Disclaimer

This is a DIY hardware/firmware project. Always verify the MT3608 boost output voltage with a multimeter **before** connecting your Solari Udine clock coil. Use at your own risk.
