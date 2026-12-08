# Hardware, BOM & Wiring Guide

## Bill of Materials (Minimal)

| Ref | Component | Specification | Notes |
|---|---|---|---|
| `U1` | ESP32-C3 0.42" OLED | SuperMini / 01Space 2x8 pin (700 mil), 72x40 SSD1306 | Onboard OLED on GPIO5/6, BOOT on GPIO9, LED on GPIO8 |
| `U2` | L293D | DIP-16 Quad Half-H Driver (with internal flyback diodes) | Channels 1 & 2 paralleled for 1.2A drive |
| `U3` | MT3608 Boost Module | 5V-to-24V 2A DC-DC with Micro-USB or USB-C (30 x 17 mm) | Main 5V USB power entry; adjust trimpot to 24.0 V |
| `J1` | Screw Terminal | 2-pin 5.08 mm pitch (Phoenix MKDS 1.5) | Connects to Solari Udine motor coil |
| `C1` | Electrolytic Cap | 470 uF / 10V (or 16V) | 5V rail reservoir (prevents ESP32 brownout during pulses) |
| `C2` | Electrolytic Cap | 220 uF / 35V | 24V rail reservoir (delivers peak coil pulse current) |
| `C3` | Ceramic Cap | 100 nF / 50V | Logic decoupling near L293D `Vcc1` (Pin 16) |
| `R1` | Resistor | 10 kOhm, 1/4W | Pull-down on `MOTOR_EN` (GPIO7 -> GND) for glitch-free boot |

## Pinout & Wiring Table

### ESP32-C3 0.42" OLED (`U1`)

| ESP32-C3 Pin | Function | Connects To |
|---|---|---|
| `5V` (Pin 1, top-left) | +5V Power Rail | `U3` MT3608 `IN+`, `U2` L293D Pin 16 (`Vcc1`), `C1+`, `C3` |
| `GND` (Pin 2, left) | Common Ground | `U3` `IN-` & `OUT-`, `U2` Pins 4,5,12,13, `C1-`, `C2-`, `C3`, `R1` |
| `GPIO3` (Pin 9, bottom-right) | `MOTOR_IN1` | `U2` L293D Pin 2 (`1A`) + Pin 15 (`4A`) |
| `GPIO4` (Pin 10, right) | `MOTOR_IN2` | `U2` L293D Pin 7 (`2A`) + Pin 10 (`3A`) |
| `GPIO7` (Pin 13, right) | `MOTOR_EN` | `U2` L293D Pin 1 (`1,2EN`) + Pin 9 (`3,4EN`) + `R1` (10k to GND) |
| `GPIO5` (Pin 11, right) | Onboard OLED SDA | Internal (do not connect externally) |
| `GPIO6` (Pin 12, right) | Onboard OLED SCL | Internal (do not connect externally) |
| `GPIO8` (Pin 14, right) | Onboard LED | Internal (active LOW, blinks on motor pulse) |
| `GPIO9` (Pin 15, right) | Onboard BOOT Button | Internal (short press = QR IP / wake, 10s hold = Factory Reset) |

### L293D Paralleled H-Bridge (`U2`)

Paralleling both H-bridge channels on a single L293D DIP-16 requires zero extra components and doubles drive capacity from 600 mA to **1,200 mA** while reducing thermal dissipation:

| L293D Pins | Net | Description |
|---|---|---|
| Pin 1 (`1,2EN`) + Pin 9 (`3,4EN`) | `MOTOR_EN` | Enable (ESP32 `GPIO7`, pulled LOW by `R1` at boot) |
| Pin 2 (`1A`) + Pin 15 (`4A`) | `MOTOR_IN1` | Direction A (ESP32 `GPIO3`) |
| Pin 7 (`2A`) + Pin 10 (`3A`) | `MOTOR_IN2` | Direction B (ESP32 `GPIO4`) |
| Pin 3 (`1Y`) + Pin 14 (`4Y`) | `COIL_A` | Output to Solari coil (`J1` Pin 1) |
| Pin 6 (`2Y`) + Pin 11 (`3Y`) | `COIL_B` | Output to Solari coil (`J1` Pin 2) |
| Pin 16 (`Vcc1`) | `+5V` | Logic supply (L293D `VIH >= 2.3V`, compatible with 3.3V ESP32 GPIO) |
| Pin 8 (`Vcc2`) | `+24V` | Motor supply from MT3608 `OUT+` + `C2+` |
| Pins 4, 5, 12, 13 | `GND` | Ground & heat dissipation |

## Power Supply Safety Rules

1. **Normal Operation**: Power the board through the **USB port on the MT3608 boost module (`U3`)**. This routes the high peak current of the boost converter directly from the 5V USB supply instead of through the ESP32-C3's tiny onboard Schottky diode, while cleanly feeding 5V from `MT3608 IN+` to the ESP32-C3 `5V` pin and L293D `Vcc1`.
2. **Firmware Flashing**: **Disconnect the MT3608 USB cable** before plugging a USB-C cable into the ESP32-C3 (`U1`) for flashing/serial monitoring, so two 5V USB power supplies are never tied together.
3. **24V Calibration**: Before connecting the Solari clock coil to `J1`, power the MT3608 via USB and turn its multi-turn potentiometer while measuring `OUT+` / `OUT-` with a multimeter until it reads **24.0 V** (or **12.0 V** if your specific Solari clock coil is wired for 12V).

## KiCad 8 Project & Custom Footprints

The [`kicad/`](../kicad/) directory contains:
- `solari-udine-esp32.kicad_pro` — KiCad 8 project with `Default` (0.3 mm) and `Power` (0.8 mm) netclasses.
- `solari-udine-esp32.kicad_sch` — Complete schematic with embedded symbols (no external library dependencies).
- `solari-udine-esp32.kicad_pcb` — Inline **84 x 35 mm** double-sided PCB with **4x M3 mounting holes** (`3.2 mm` drill, `77 x 28 mm` pitch), dual `B.Cu`/`F.Cu` GND copper pours + stitching vias, MT3608 USB 5V input on the **left short edge**, ESP32-C3 USB-C on the top long edge, and screw terminal `J1` on the **right short edge**.
- `solari_custom.pretty/ESP32_C3_042_OLED.kicad_mod` — 2x8 pin THT footprint (2.54 mm pitch, 17.78 mm / 700 mil row spacing, 20.0 x 25.0 mm outline; Left: `5V, GD, 3V, RX, TX, 2, 1, 0`; Right: `10..3`).
- `solari_custom.pretty/MT3608_USB_30x17.kicad_mod` — 30.0 x 17.0 mm footprint with exact `14.5 x 25.3 mm` `IN+`/`IN-`/`OUT+`/`OUT-` pad spacing (1.2 mm drill).
