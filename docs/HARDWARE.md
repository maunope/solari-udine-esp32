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

## v2.5 / v2.6 Power Ratings & Short-Circuit Behavior

### Datasheet Output Current Limits & USB-C Supply Sizing
The v2.5 / v2.6 PCBA (`64 x 37 mm`, `ESP32-C3-WROOM-02-N4`, `MT3608` boost, `SWPA6045S220MT` `22 uH` `Isat = 2.2 A` / `Irms = 1.8 A`, `SS34`, `C8 = 100 uF 35V`, `DRV8870DDAR`) has the following practical coil ratings (`v2.6` upgrades `J2` from `KF350-3.5-2P` to a full-size `5.0 mm` `KF301-5.0-2P` `C474881` screw terminal and removes unused `J5`, leaving the power/RF/driver circuit identical):

| Mode (`SW3` / Web UI PWM) | Effective Voltage | Nominal Coil Current (Min `R`) | Peak Coil Current (Min `R`) | Recommended `5V` USB-C Supply |
|---|---|---|---|---|
| `12V` + `50%` PWM (`25 kHz` Slow Decay) | `~6.15 V` | Up to `650 mA` (typical 6V coils draw `100-250 mA`) | `~800 mA` | `5V / 0.5-1 A` (runs even on laptop USB) |
| `12V` + `100%` DC | `12.3 V` | `650 mA` (`R >= 19 Ohm`) | `~790-800 mA` (`R >= 15 Ohm`) | `5V / 1-2 A` |
| `24V` + `100%` DC (`eta ~80%` est.) | `24.0 V` | `300 mA` (`R >= 80 Ohm`) | `~360 mA` (`R >= 67 Ohm`) | `5V / 2-3 A` dedicated charger |

> **Tip:** Never assume an unmarked slave clock is `24V`. Because `P = V^2 / R`, driving a `6V` (`~57 Ohm`) coil at `24V` demands `10.1 W` (`421 mA` / `~2.5 A` on `5V` USB) — **16x** its rated power — and triggers ESP32 brownouts on `500 mA` or `10W` supplies. Always start at `SW3 = 12V` with `50%` PWM (`~6V`) and step up only if needed across the `:59 -> :00` hour flip.

### Coil Output (`J2`: `COIL_A` / `COIL_B`)
- **Idle (between pulses):** With `IN1 = IN2 = 0`, the `DRV8870DDAR` (`U4`) holds both outputs in high-impedance (coast), so a short across `J2` draws no current at rest.
- **Dead short during a pulse:** The initial discharge of `C8` (`100 uF`) and `C3` (`10 uF`) triggers the `DRV8870` internal overcurrent protection (`I_OCP` typ. `4.5 A` after `t_OCP` typ. `1.5 us`), disabling the H-bridge MOSFETs for `t_RETRY` typ. `3 ms` in hiccup mode until the pulse ends. Once the boosted rail drops below `V_UVLO` (`~6.4 V` falling), undervoltage lockout also shuts the outputs off; thermal shutdown (`TSD`) adds a further safeguard. A brief accidental dead short typically leaves the board undamaged.
- **Partial short / too-low load resistance (e.g., `10-20 Ohm`):** By default `R8 = 0 Ohm` (`ISEN` tied straight to `GND`), so `DRV8870` PWM current regulation is disabled. If the fault current stays below `I_OCP`, the `MT3608` boost cannot sustain the load from `5V` USB and the boosted rail collapses until UVLO; on a current-limited host USB port (e.g., a laptop), this can also sag the `5V` rail, reboot the ESP32-C3, or trip the host port protection.
- **No firmware fault detection:** The `DRV8870` has no `nFAULT` pin, so the firmware cannot detect a short circuit and continues counting the pulse as executed.

### Auxiliary Power Headers (`J4` and v2.5 `J5`) — Unprotected
- **`J5` (`V+` / `GND`, `12.3V` or `24.0V`, present on `v2.5` only — removed on `v2.6`):** Located **before** the `DRV8870`, with **no onboard fuse or series current limiter**. Because the `MT3608` is a non-isolated boost converter, there is a direct DC path from `+5V` through `L1` (`22 uH`) and `D1` (`SS34`) to `J5 V+`. Shorting `J5` draws continuous current straight from the `5V` USB input; unless the upstream USB supply trips promptly, `L1` and `D1` can overheat or be damaged.
- **`J4` (`5V` / `3V3` / `GND`):** Also carries no onboard fuse. Keep unused DNP headers unpopulated (or covered with insulating tape).

### Optional Hardware Current Limiting (`R8`) & Testing Notes
- With `VREF` wired to `3.3 V` and internal `ISEN` gain `A_V = 10 V/V`, replacing `R8` (`0 Ohm` default) enables active `DRV8870` current chopping at `I_TRIP = 3.3 / (10 * R8)` (for example, `0.68 Ohm` -> `~0.49 A`, `0.33 Ohm` -> `~1.0 A`).
- Measure the clock coil DC resistance with a multimeter before connecting it, and run initial pulse tests from a standalone USB-C wall adapter rather than a computer USB port.
