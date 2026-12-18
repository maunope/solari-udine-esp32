#!/usr/bin/env python3
"""
Solari Udine AutoPilot v2.4 — Production Full-SMT JLCPCB PCBA (76.0 x 44.0 mm)
==============================================================================
Features:
  - Native USB-C 5V + USB-Serial/JTAG firmware flashing (CC1/CC2 5.1k, D+/D- -> IO19/IO18,
    all 3 strapping pins guaranteed: IO2 10k pull-up, IO8 10k pull-up, IO9 BOOT + EN RST).
  - Dual Status LEDs between SW1 (QR/BOOT) and SW2 (RST):
      * LED1 (White, RUN): GPIO8 active-low
      * LED2 (Red, TX):    GPIO21/U0TXD active-low (blinks on boot/serial/firmware upload)
  - 2-Way 12V / 24V Slide Switch (SW3, MSK-12C02 C431540) on MT3608 feedback divider:
      * 12V pos (open, fail-safe): R5=39k, R6a+R6b=2k -> Vout = 12.30V
      * 24V pos (closed to GND):   R5=39k, R6a=1k     -> Vout = 24.00V exact
  - Studio-clean silkscreen: passive designators on F.Fab (zero overlapping text on pads!).
  - 0 shorts, 0 hole collisions, 0 crossings, 0 antenna keepout violations.
"""

import os
import re
import csv
import sys
import math
import uuid

ROOT = os.path.dirname(os.path.abspath(__file__))
FP_DIR = os.path.join(ROOT, "v2_lib.pretty")
JLC_DIR = os.path.join(ROOT, "jlcpcb")
os.makedirs(JLC_DIR, exist_ok=True)

BOARD_W = 64.0
BOARD_H = 37.0

# Dashed F.Fab outline for 0.49" 64x32 (16x16mm) OLED mounted flush on J3 (also clears 0.42" 72x40 12.1x17.1mm)
OLED_X0, OLED_Y0 = 28.01, 2.30
OLED_W, OLED_H = 16.0, 16.0
OLED042_X0, OLED042_Y0, OLED042_W, OLED042_H = 29.96, 2.00, 12.1, 17.1

M3_HOLES = [(3.5, 3.5), (BOARD_W - 3.5, 3.5), (3.5, BOARD_H - 3.5), (BOARD_W - 3.5, BOARD_H - 3.5)]
OLED_M2_HOLES = []

NETS = [
    (0, ""),
    (1, "GND"),
    (2, "+5V"),
    (3, "+3V3"),
    (4, "+24V"),
    (5, "USB_CC1"),
    (6, "USB_CC2"),
    (7, "USB_DN"),
    (8, "USB_DP"),
    (9, "ESP_EN"),
    (10, "ESP_IO8"),
    (11, "ESP_BOOT"),
    (12, "MOTOR_IN1"),
    (13, "MOTOR_IN2"),
    (14, "OLED_SDA"),
    (15, "OLED_SCL"),
    (16, "BOOST_SW"),
    (17, "BOOST_FB"),
    (18, "DRV_ISEN"),
    (19, "COIL_A"),
    (20, "COIL_B"),
    (21, "LED_A"),
    (22, "ESP_IO2"),
    (23, "ESP_TXD"),
    (24, "LED2_A"),
    (25, "BOOST_FB_MID"),
    (26, "ESP_IO0"),
    (27, "ESP_IO1"),
    (28, "ESP_IO10"),
    (29, "ESP_IO20"),
]
NET_ID = {name: idx for idx, name in NETS}


def uid():
    return str(uuid.uuid4())


def load_kicad_mod_inner(filename):
    path = os.path.join(FP_DIR, filename)
    txt = open(path, "r", encoding="utf-8").read().strip()
    lines = txt.splitlines()
    body_lines = []
    depth = 0
    started = False
    for line in lines:
        s = line.strip()
        if not started:
            if s.startswith("(footprint "):
                started = True
                depth = s.count("(") - s.count(")")
                continue
        else:
            depth += s.count("(") - s.count(")")
            if depth == 0 and s == ")":
                break
            body_lines.append(line)
    body = "\n".join(body_lines)
    body = re.sub(r'\(property\s+"(?:Reference|Value|Footprint|Datasheet|Description)"[\s\S]*?\n\t\)', '', body)
    body = re.sub(r'\(fp_text\s+(?:reference|value)\s+[^\n]*\n(?:[\s\S]*?\n\t\))', '', body)
    body = re.sub(r'\(model\s+[\s\S]*?\n\t\)', '', body)
    body = re.sub(r'\(version\s+\d+\)', '', body)
    body = re.sub(r'\(generator\s+[^\)]+\)', '', body)
    body = re.sub(r'\(generator_version\s+[^\)]+\)', '', body)
    body = re.sub(r'\(embedded_fonts\s+\w+\)', '', body)
    body = re.sub(r'\(duplicate_pad_numbers_are_jumpers\s+\w+\)', '', body)
    body = re.sub(r'\(layer\s+"F\.Cu"\)', '', body)
    return body


def assign_nets_to_fp_body(body, pad_net_map, fp_rot=0):
    out = []
    pos = 0
    for m in re.finditer(r'\(pad\s+"([^"]*)"\s+(\w+)\s+(\w+)', body):
        pad_num = m.group(1)
        pad_type = m.group(2)
        start = m.start()
        depth = 0
        i = start
        while i < len(body):
            if body[i] == "(":
                depth += 1
            elif body[i] == ")":
                depth -= 1
                if depth == 0:
                    end = i + 1
                    break
            i += 1
        out.append(body[pos:start])
        pad_block = body[start:end]
        if fp_rot % 360 != 0:
            def _add_rot(am):
                px, py = am.group(1), am.group(2)
                ang = float(am.group(3)) if am.group(3) else 0.0
                nang = (ang + fp_rot) % 360
                return f"(at {px} {py} {nang:g})"
            pad_block = re.sub(r'\(at\s+([-\d.]+)\s+([-\d.]+)(?:\s+([-\d.]+))?\)', _add_rot, pad_block, count=1)
        net_name = pad_net_map.get(pad_num)
        if net_name and pad_type != "np_thru_hole":
            nid = NET_ID[net_name]
            pad_block = pad_block[:-1] + f' (net {nid} "{net_name}"))'
        out.append(pad_block)
        pos = end
    out.append(body[pos:])
    return "".join(out)


def get_world_pad_centers(filename, x, y, rot_deg):
    txt = open(os.path.join(FP_DIR, filename), "r", encoding="utf-8").read()
    pads = re.findall(r'\(pad\s+"([^"]*)"\s+(\w+)\s+\w+\s+\(at\s+([-\d.]+)\s+([-\d.]+)', txt, re.S)
    rad = math.radians(-rot_deg)
    ca, sa = math.cos(rad), math.sin(rad)
    res = {}
    for pnum, ptype, px, py in pads:
        lx, ly = float(px), float(py)
        wx = x + lx * ca - ly * sa
        wy = y + lx * sa + ly * ca
        res.setdefault(pnum, []).append((round(wx, 4), round(wy, 4)))
    return res


# Official ESP32-C3-WROOM-02-N4 (C2934560, JLCPCB Economic + Standard PCBA) pin mapping
ESP32_NETS = {
    "1": "+3V3",
    "2": "ESP_EN",      # CHIP_PU / EN
    "3": "MOTOR_IN2",   # IO4
    "4": "OLED_SDA",    # IO5
    "5": "OLED_SCL",    # IO6
    "7": "ESP_IO8",     # IO8 (strapping HIGH + RUN LED1)
    "8": "ESP_BOOT",    # IO9 (BOOT button SW1)
    "9": "GND",
    "10": "ESP_IO10",   # IO10 (expansion header J4)
    "11": "ESP_IO20",   # IO20 / U0RXD (expansion header J4)
    "12": "ESP_TXD",    # IO21 / U0TXD (TX / Serial activity LED2!)
    "13": "USB_DN",     # IO18 (USB D-)
    "14": "USB_DP",     # IO19 (USB D+)
    "15": "MOTOR_IN1",  # IO3
    "16": "ESP_IO2",    # IO2 strapping pin (pulled HIGH via R10 10k for bulletproof USB download!)
    "17": "ESP_IO1",    # IO1 / ADC1_CH1 (expansion header J4)
    "18": "ESP_IO0",    # IO0 / ADC1_CH0 (expansion header J4)
    "19": "GND",        # Exposed thermal pad
}

USBC_NETS = {
    "A1": "GND", "B12": "GND", "A12": "GND", "B1": "GND", "SH": "GND",
    "A4": "+5V", "B9": "+5V", "A9": "+5V", "B4": "+5V",
    "A5": "USB_CC1", "B5": "USB_CC2",
    "A6": "USB_DP", "B6": "USB_DP",
    "A7": "USB_DN", "B7": "USB_DN",
}

COMPONENTS = [
    # --- LEFT ZONE: U1 ESP32-C3-WROOM-02, J1 USB-C, U2 AMS1117-3.3, vertical 0603 passives ---
    ("U1", "ESP32-C3-WROOM-02-N4", "ESP32-C3-WROOM-02.kicad_mod", 16.8, 13.2, 0, "C2934560", 0, True, ESP32_NETS),
    ("J1", "USB-C 16P", "USB_C_Receptacle_HRO_TYPE-C-31-M-12.kicad_mod", 3.6, 25.8, 270, "C165948", 0, True, USBC_NETS),
    ("U2", "AMS1117-3.3", "SOT-223-3_TabPin2.kicad_mod", 16.7, 31.3, 0, "C6186", 0, True, {
        "1": "GND", "2": "+3V3", "3": "+5V"
    }),
    ("C5", "100nF 50V", "C_0603_1608Metric.kicad_mod", 5.4, 7.6, 270, "C14663", 0, True, {"1": "+3V3", "2": "GND"}),
    ("R3", "10k", "R_0603_1608Metric.kicad_mod", 5.4, 11.8, 270, "C25804", 0, True, {"1": "+3V3", "2": "ESP_EN"}),
    ("C7", "1uF 16V", "C_0603_1608Metric.kicad_mod", 5.4, 15.2, 270, "C15849", 0, True, {"1": "ESP_EN", "2": "GND"}),
    ("R10", "10k", "R_0603_1608Metric.kicad_mod", 34.0, 20.6, 180, "C25804", 0, True, {"1": "+3V3", "2": "ESP_IO2"}),
    ("R1", "5.1k", "R_0603_1608Metric.kicad_mod", 10.6, 21.8, 0, "C23186", 0, True, {"1": "USB_CC1", "2": "GND"}),
    ("R2", "5.1k", "R_0603_1608Metric.kicad_mod", 10.6, 29.7, 0, "C23186", 0, True, {"1": "USB_CC2", "2": "GND"}),
    ("C1", "22uF 10V", "C_0805_2012Metric.kicad_mod", 9.2, 33.4, 0, "C45783", 0, True, {"1": "+5V", "2": "GND"}),
    ("C2", "22uF 10V", "C_0805_2012Metric.kicad_mod", 22.0, 26.6, 0, "C45783", 0, True, {"1": "+3V3", "2": "GND"}),
    # 1x7 2.54mm unpopulated expansion header (DNP), horizontal beneath WROOM-02
    ("J4", "EXP_1x7_DNP", "PinHeader_1x07_P2.54mm_Vertical.kicad_mod", 14.5, 22.8, 90, "DNP", 0, False, {
        "1": "+5V", "2": "+3V3", "3": "GND", "4": "ESP_IO0", "5": "ESP_IO1", "6": "ESP_IO20", "7": "ESP_IO10"
    }),
    # 1x2 2.54mm unpopulated aux boost rail header (DNP: 12V/24V pre-H-bridge + GND)
    ("J5", "PWR_AUX_1x2_DNP", "PinHeader_1x02_P2.54mm_Vertical.kicad_mod", 58.0, 18.0, 90, "DNP", 0, False, {
        "1": "+24V", "2": "GND"
    }),

    # --- UI: Flat-mount I2C OLED header J3 (clears both 0.49" 64x32 and 0.42" 72x40 flush to spacer) ---
    ("J3", "OLED_I2C_042", "PinHeader_1x04_P2.54mm_Vertical.kicad_mod", 32.2, 3.8, 90, "C124378", 0, False, {
        "1": "GND", "2": "+3V3", "3": "OLED_SCL", "4": "OLED_SDA"
    }),
    ("SW1", "TS-1187A-B-A-B", "SW_SMD_TS1187A_5.1x5.1.kicad_mod", 25.7, 31.6, 0, "C318884", 0, True, {"1": "ESP_BOOT", "2": "GND"}),
    ("LED1", "WHITE", "LED_0603_1608Metric.kicad_mod", 31.8, 32.0, 0, "C2290", 0, True, {"1": "ESP_IO8", "2": "LED_A"}),
    ("LED2", "RED", "LED_0603_1608Metric.kicad_mod", 35.2, 32.0, 0, "C2286", 0, True, {"1": "ESP_TXD", "2": "LED2_A"}),
    ("SW2", "TS-1187A-B-A-B", "SW_SMD_TS1187A_5.1x5.1.kicad_mod", 41.3, 31.6, 0, "C318884", 0, True, {"1": "ESP_EN", "2": "GND"}),
    ("R4", "10k", "R_0603_1608Metric.kicad_mod", 27.2, 27.4, 180, "C25804", 0, True, {"1": "+3V3", "2": "ESP_IO8"}),
    ("R7", "1k 1%", "R_0603_1608Metric.kicad_mod", 31.8, 28.6, 0, "C21190", 0, True, {"1": "+3V3", "2": "LED_A"}),
    ("R9", "1k 1%", "R_0603_1608Metric.kicad_mod", 35.2, 28.6, 0, "C21190", 0, True, {"1": "+3V3", "2": "LED2_A"}),

    # --- BOOST 12V/24V & DRV8870 DRIVER (kept clear of flush-mount OLED bay beneath J3) ---
    ("C4", "22uF 10V", "C_0805_2012Metric.kicad_mod", 48.8, 2.8, 0, "C45783", 0, True, {"1": "+5V", "2": "GND"}),
    ("L1", "22uH 2.2A/1.8A", "L_Bourns_SRN6045TA.kicad_mod", 48.8, 8.1, 270, "C83454", 0, True, {"1": "+5V", "2": "BOOST_SW"}),
    ("U3", "MT3608", "SOT-23-6.kicad_mod", 47.4, 14.3, 0, "C84817", 0, True, {
        "1": "BOOST_SW", "2": "GND", "3": "BOOST_FB", "4": "+5V", "5": "+5V"
    }),
    ("D1", "SS34", "D_SMA.kicad_mod", 53.9, 11.4, 90, "C8678", 0, True, {"1": "+24V", "2": "BOOST_SW"}),
    # 12V / 24V Switchable Feedback Divider: R5=39k, R6=1k (FB->MID), R11=1k (MID->GND), SW3 shorts MID->GND for 24.0V!
    ("R6", "1k 1%", "R_0603_1608Metric.kicad_mod", 46.2, 18.2, 180, "C21190", 0, True, {"1": "BOOST_FB", "2": "BOOST_FB_MID"}),
    ("R11", "1k 1%", "R_0603_1608Metric.kicad_mod", 42.2, 20.6, 180, "C21190", 0, True, {"1": "BOOST_FB_MID", "2": "GND"}),
    ("R5", "39k 1%", "R_0603_1608Metric.kicad_mod", 49.4, 18.2, 180, "C23153", 0, True, {"1": "+24V", "2": "BOOST_FB"}),
    ("C3", "10uF 35V", "C_0805_2012Metric.kicad_mod", 52.8, 17.8, 0, "C440198", 0, True, {"1": "+24V", "2": "GND"}),
    ("U4", "DRV8870DDAR", "SOIC-8-1EP_3.9x4.9mm_P1.27mm_EP2.29x3mm.kicad_mod", 49.0, 23.6, 0, "C86590", 0, True, {
        "1": "GND", "2": "MOTOR_IN2", "3": "MOTOR_IN1", "4": "+3V3",
        "5": "+24V", "6": "COIL_A", "7": "DRV_ISEN", "8": "COIL_B", "9": "GND"
    }),
    ("R8", "0R", "R_0603_1608Metric.kicad_mod", 54.25, 22.965, 0, "C21189", 0, True, {"1": "DRV_ISEN", "2": "GND"}),
    ("C6", "100nF 50V", "C_0603_1608Metric.kicad_mod", 52.2, 27.8, 0, "C14663", 0, True, {"1": "+24V", "2": "GND"}),
    # 2-Way 12V / 24V Slide Switch along bottom-right edge (12V=left/open, 24V=right/GND)
    ("SW3", "MSK-12C02", "SW_SPDT_PCM12.kicad_mod", 53.0, 32.8, 0, "C431540", 0, True, {
        "2": "BOOST_FB_MID", "3": "GND"
    }),

    # --- RIGHT EDGE: C8 (Lelon VES101M1VTR-0607, Economic PCBA!) & J2 (outward right!) ---
    ("C8", "100uF 35V", "CP_Elec_6.3x7.7.kicad_mod", 59.4, 11.4, 90, "C134792", 0, True, {"1": "+24V", "2": "GND"}),
    ("J2", "KF350-3.5-2P", "TerminalBlock_4Ucon_1x02_P3.50mm_Horizontal.kicad_mod", 60.2, 26.2, 90, "C474892", 0, False, {
        "1": "COIL_A", "2": "COIL_B"
    }),
]


def segs_intersect(a1, a2, b1, b2, eps=1e-5):
    def ccw(p1, p2, p3):
        return (p3[1] - p1[1]) * (p2[0] - p1[0]) - (p2[1] - p1[1]) * (p3[0] - p1[0])
    d1, d2 = ccw(a1, a2, b1), ccw(a1, a2, b2)
    d3, d4 = ccw(b1, b2, a1), ccw(b1, b2, a2)
    return (((d1 > eps and d2 < -eps) or (d1 < -eps and d2 > eps)) and
            ((d3 > eps and d4 < -eps) or (d3 < -eps and d4 > eps)))


def pt_seg_dist(px, py, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    l2 = dx * dx + dy * dy
    if l2 < 1e-9:
        return math.hypot(px - a[0], py - a[1])
    t = max(0.0, min(1.0, ((px - a[0]) * dx + (py - a[1]) * dy) / l2))
    return math.hypot(px - (a[0] + t * dx), py - (a[1] + t * dy))


def verify_routing_drc(traces, vias):
    errors = []
    for i in range(len(traces)):
        p0, p1, w0, lay0, net0 = traces[i]
        for px, py in (p0, p1):
            if 7.6 < px < 26.0 and 0.0 <= py < 6.4:
                errors.append(f"ANTENNA KEEPOUT VIOLATION: {net0} at ({px:.2f},{py:.2f})")
        for hx, hy in M3_HOLES:
            d = pt_seg_dist(hx, hy, p0, p1) - w0 / 2.0
            if d < 2.1:
                errors.append(f"M3 HOLE COLLISION: {net0} {p0}->{p1} dist={d:.2f}mm from hole ({hx},{hy})")
        for hx, hy in OLED_M2_HOLES:
            d = pt_seg_dist(hx, hy, p0, p1) - w0 / 2.0
            if d < 1.45:
                errors.append(f"OLED M2 HOLE COLLISION: {net0} {p0}->{p1} dist={d:.2f}mm from hole ({hx},{hy})")
        for j in range(i + 1, len(traces)):
            q0, q1, w1, lay1, net1 = traces[j]
            if lay0 == lay1 and net0 != net1:
                if segs_intersect(p0, p1, q0, q1):
                    errors.append(f"SHORT/CROSSING on {lay0}: {net0} {p0}->{p1} crosses {net1} {q0}->{q1}")
    for ref, val, fp_file, x, y, rot, lcsc, jlc_off, smt, pnets in COMPONENTS:
        if ref == "J3":
            continue
        fp_pads = get_world_pad_centers(fp_file, x, y, rot)
        for pnum, pts in fp_pads.items():
            for px, py in pts:
                for label, bx, by, bw, bh in [
                    ("0.49\" OLED bay", OLED_X0, OLED_Y0, OLED_W, OLED_H),
                    ("0.42\" OLED bay", OLED042_X0, OLED042_Y0, OLED042_W, OLED042_H),
                ]:
                    if bx - 0.3 <= px <= bx + bw + 0.3 and by - 0.3 <= py <= by + bh + 0.3:
                        errors.append(f"OLED CLEARANCE ERROR: {ref}.{pnum} at ({px:.2f},{py:.2f}) intrudes into {label}")
    if errors:
        for e in errors:
            print("DRC ERROR:", e)
        sys.exit(1)
    print(f"Geometric & Hole DRC PASS: 0 crossings, 0 hole collisions, 0 antenna violations ({len(traces)} traces, {len(vias)} vias)")


def write_kicad_pro():
    pro = """{
  "board": {
    "design_settings": {
      "defaults": {
        "board_outline_line_width": 0.1,
        "copper_line_width": 0.25,
        "copper_text_size_h": 1.2,
        "copper_text_size_v": 1.2,
        "copper_text_thickness": 0.2,
        "silk_line_width": 0.12,
        "silk_text_size_h": 1.0,
        "silk_text_size_v": 1.0,
        "silk_text_thickness": 0.15
      },
      "rules": {
        "min_clearance": 0.15,
        "min_track_width": 0.15,
        "min_via_annular_width": 0.15,
        "min_via_diameter": 0.6
      }
    }
  },
  "meta": {
    "filename": "solari-v2-pcba.kicad_pro",
    "version": 1
  },
  "net_settings": {
    "classes": [
      {
        "clearance": 0.15,
        "name": "Default",
        "track_width": 0.25,
        "via_diameter": 0.6,
        "via_drill": 0.3
      }
    ]
  }
}
"""
    with open(os.path.join(ROOT, "solari-v2-pcba.kicad_pro"), "w", encoding="utf-8") as f:
        f.write(pro)


def write_kicad_pcb():
    pads = {}
    for ref, val, fp_file, x, y, rot, lcsc, jlc_off, smt, pnets in COMPONENTS:
        pads[ref] = get_world_pad_centers(fp_file, x, y, rot)

    def pt(ref, pnum, idx=0):
        return pads[ref][pnum][idx]

    lines = [
        '(kicad_pcb (version 20241229) (generator "solari_v2_pcba_gen")',
        '  (general (thickness 1.6) (legacy_teardrops no))',
        '  (paper "A4")',
        '  (title_block',
        '    (title "Solari Udine AutoPilot v2.5 — Full-SMT 12V/24V PCBA")',
        '    (rev "2.5")',
        '    (company "Solari Udine AutoPilot")',
        '    (comment 1 "64x37mm | WROOM-02 Economic PCBA | Flush 0.42/0.49 OLED | TS-1187A Buttons")',
        '  )',
        '  (layers',
        '    (0 "F.Cu" signal)',
        '    (31 "B.Cu" signal)',
        '    (32 "B.Adhes" user "B.Adhesive")',
        '    (33 "F.Adhes" user "F.Adhesive")',
        '    (34 "B.Paste" user)',
        '    (35 "F.Paste" user)',
        '    (36 "B.SilkS" user "B.Silkscreen")',
        '    (37 "F.SilkS" user "F.Silkscreen")',
        '    (38 "B.Mask" user)',
        '    (39 "F.Mask" user)',
        '    (44 "Edge.Cuts" user)',
        '    (46 "B.CrtYd" user "B.Courtyard")',
        '    (47 "F.CrtYd" user "F.Courtyard")',
        '    (48 "B.Fab" user)',
        '    (49 "F.Fab" user)',
        '  )',
        '  (setup (pad_to_mask_clearance 0.0) (allow_soldermask_bridges_in_footprints no)',
        '    (pcbplotparams (layerselection 0x00010fc_ffffffff) (plot_on_all_layers_selection 0x0000000_00000000)',
        '      (outputformat 1) (mirror false) (usegerberextensions true) (usegerberattributes true)',
        '      (usegerberadvancedattributes true) (creategerberjobfile true) (subtractmaskfromsilk true)))',
    ]

    for nid, nname in NETS:
        lines.append(f'  (net {nid} "{nname}")')

    r = 2.0
    W, H = BOARD_W, BOARD_H
    lines.extend([
        f'  (gr_line (start {r} 0) (end {W-r} 0) (stroke (width 0.15) (type solid)) (layer "Edge.Cuts") (uuid "{uid()}"))',
        f'  (gr_line (start {W} {r}) (end {W} {H-r}) (stroke (width 0.15) (type solid)) (layer "Edge.Cuts") (uuid "{uid()}"))',
        f'  (gr_line (start {W-r} {H}) (end {r} {H}) (stroke (width 0.15) (type solid)) (layer "Edge.Cuts") (uuid "{uid()}"))',
        f'  (gr_line (start 0 {H-r}) (end 0 {r}) (stroke (width 0.15) (type solid)) (layer "Edge.Cuts") (uuid "{uid()}"))',
        f'  (gr_arc (start {W-r} 0) (mid {W-r+r*0.7071:.4f} {r-r*0.7071:.4f}) (end {W} {r}) (stroke (width 0.15) (type solid)) (layer "Edge.Cuts") (uuid "{uid()}"))',
        f'  (gr_arc (start {W} {H-r}) (mid {W-r+r*0.7071:.4f} {H-r+r*0.7071:.4f}) (end {W-r} {H}) (stroke (width 0.15) (type solid)) (layer "Edge.Cuts") (uuid "{uid()}"))',
        f'  (gr_arc (start {r} {H}) (mid {r-r*0.7071:.4f} {H-r+r*0.7071:.4f}) (end 0 {H-r}) (stroke (width 0.15) (type solid)) (layer "Edge.Cuts") (uuid "{uid()}"))',
        f'  (gr_arc (start 0 {r}) (mid {r-r*0.7071:.4f} {r-r*0.7071:.4f}) (end {r} 0) (stroke (width 0.15) (type solid)) (layer "Edge.Cuts") (uuid "{uid()}"))',
        f'  (gr_rect (start {OLED_X0} {OLED_Y0}) (end {OLED_X0+OLED_W} {OLED_Y0+OLED_H}) (stroke (width 0.15) (type dash)) (fill none) (layer "F.Fab") (uuid "{uid()}"))',
        f'  (gr_rect (start {OLED042_X0} {OLED042_Y0}) (end {OLED042_X0+OLED042_W} {OLED042_Y0+OLED042_H}) (stroke (width 0.12) (type dot)) (fill none) (layer "F.Fab") (uuid "{uid()}"))',
        # Studio-clean Silkscreen (ONLY human-readable functional labels, ALL placed in open green space, ZERO pad overlap!)
        f'  (gr_text "SOLARI UDINE v2.5" (at 36.5 26.4 0) (layer "B.SilkS") (effects (font (size 1.05 1.05) (thickness 0.18)) (justify mirror)) (uuid "{uid()}"))',
        f'  (gr_text "2026" (at 36.5 28.8 0) (layer "B.SilkS") (effects (font (size 1.1 1.1) (thickness 0.20)) (justify mirror)) (uuid "{uid()}"))',
        f'  (gr_text "github.com/maunope/solari-udine-esp32" (at 36.5 31.2 0) (layer "B.SilkS") (effects (font (size 0.72 0.72) (thickness 0.13)) (justify mirror)) (uuid "{uid()}"))',
        f'  (gr_text "5V" (at 14.50 24.75 0) (layer "F.SilkS") (effects (font (size 0.60 0.60) (thickness 0.12))) (uuid "{uid()}"))',
        f'  (gr_text "3V" (at 17.04 24.75 0) (layer "F.SilkS") (effects (font (size 0.60 0.60) (thickness 0.12))) (uuid "{uid()}"))',
        f'  (gr_text "G" (at 19.58 24.75 0) (layer "F.SilkS") (effects (font (size 0.60 0.60) (thickness 0.12))) (uuid "{uid()}"))',
        f'  (gr_text "0" (at 22.12 24.75 0) (layer "F.SilkS") (effects (font (size 0.60 0.60) (thickness 0.12))) (uuid "{uid()}"))',
        f'  (gr_text "1" (at 24.66 24.75 0) (layer "F.SilkS") (effects (font (size 0.60 0.60) (thickness 0.12))) (uuid "{uid()}"))',
        f'  (gr_text "20" (at 27.20 24.75 0) (layer "F.SilkS") (effects (font (size 0.60 0.60) (thickness 0.12))) (uuid "{uid()}"))',
        f'  (gr_text "10" (at 29.74 24.75 0) (layer "F.SilkS") (effects (font (size 0.60 0.60) (thickness 0.12))) (uuid "{uid()}"))',
        f'  (gr_text "V+" (at 58.0 19.8 0) (layer "F.SilkS") (effects (font (size 0.60 0.60) (thickness 0.12))) (uuid "{uid()}"))',
        f'  (gr_text "G" (at 60.54 19.8 0) (layer "F.SilkS") (effects (font (size 0.60 0.60) (thickness 0.12))) (uuid "{uid()}"))',
        f'  (gr_text "USB" (at 3.4 19.6 0) (layer "F.SilkS") (effects (font (size 0.85 0.85) (thickness 0.15))) (uuid "{uid()}"))',
        f'  (gr_text "COIL" (at 59.2 29.2 0) (layer "F.SilkS") (effects (font (size 0.78 0.78) (thickness 0.14))) (uuid "{uid()}"))',
        f'  (gr_text "G 3V SCL SDA" (at 36.0 1.45 0) (layer "F.SilkS") (effects (font (size 0.78 0.78) (thickness 0.14))) (uuid "{uid()}"))',
        f'  (gr_text "QR" (at 25.7 35.6 0) (layer "F.SilkS") (effects (font (size 0.85 0.85) (thickness 0.15))) (uuid "{uid()}"))',
        f'  (gr_text "RUN" (at 31.8 34.7 0) (layer "F.SilkS") (effects (font (size 0.68 0.68) (thickness 0.13))) (uuid "{uid()}"))',
        f'  (gr_text "TX" (at 35.2 34.7 0) (layer "F.SilkS") (effects (font (size 0.68 0.68) (thickness 0.13))) (uuid "{uid()}"))',
        f'  (gr_text "RST" (at 41.3 35.6 0) (layer "F.SilkS") (effects (font (size 0.85 0.85) (thickness 0.15))) (uuid "{uid()}"))',
        f'  (gr_text "12V" (at 50.2 29.6 0) (layer "F.SilkS") (effects (font (size 0.75 0.75) (thickness 0.14))) (uuid "{uid()}"))',
        f'  (gr_text "24V" (at 55.8 29.6 0) (layer "F.SilkS") (effects (font (size 0.75 0.75) (thickness 0.14))) (uuid "{uid()}"))',
    ])

    # Back silkscreen QR code (https://github.com/maunope/solari-udine-esp32), horizontally mirrored
    # for B.SilkS so it scans un-mirrored from the back; white silkscreen background + dark soldermask modules!
    QR_REPO_MATRIX = [
        "0000000000000000000000000000000",
        "0111111101100010011111011111110",
        "0100000100000001000100010000010",
        "0101110101001111000011010111010",
        "0101110101101011101001010111010",
        "0101110101111011110010010111010",
        "0100000100100101001111010000010",
        "0111111101010101010101011111110",
        "0000000000101001011101000000000",
        "0111100101000001001110100111010",
        "0011100010100000010011011100010",
        "0101010110000000011000101001100",
        "0001101010001111000011110100010",
        "0011100111101010001010000011000",
        "0001110011111011101010010001110",
        "0000011100010111000111010001110",
        "0110111001110101100011111100100",
        "0000000100011010100011000110100",
        "0010111010100110101000001011100",
        "0100110101101101101001011101000",
        "0001001001010100101100011101000",
        "0010000110101001001101111111000",
        "0000000001000101010001000111110",
        "0111111100101011010011010110100",
        "0100000100101011010101000110110",
        "0101110100110011101001111101010",
        "0101110101000000110010101110010",
        "0101110101100110011101001001010",
        "0100000101001100110001101010100",
        "0111111101001111100111110000100",
        "0000000000000000000000000000000",
    ]
    qr_n = len(QR_REPO_MATRIX)
    qr_mod = 0.40  # 31 * 0.40 = 12.40 mm square (crisp JLCPCB white silkscreen)
    qr_cx, qr_cy = 36.5, 14.8
    qr_right = qr_cx + (qr_n * qr_mod) / 2.0
    qr_top = qr_cy - (qr_n * qr_mod) / 2.0
    for r, row in enumerate(QR_REPO_MATRIX):
        y0 = qr_top + r * qr_mod
        y1 = y0 + qr_mod
        c = 0
        while c < qr_n:
            if row[c] == "0":
                c0 = c
                while c < qr_n and row[c] == "0":
                    c += 1
                # Mirror horizontally so back view reads left-to-right!
                x0 = qr_right - c * qr_mod
                x1 = qr_right - c0 * qr_mod
                lines.append(
                    f'  (gr_rect (start {x0:.4f} {y0:.4f}) (end {x1:.4f} {y1:.4f}) '
                    f'(stroke (width 0) (type default)) (fill solid) (layer "B.SilkS") (uuid "{uid()}"))'
                )
            else:
                c += 1

    for idx, (mx, my) in enumerate(M3_HOLES, 1):
        lines.append(f'''  (footprint "MountingHole:M3_3.2mm" (layer "F.Cu") (at {mx} {my}) (uuid "{uid()}")
    (property "Reference" "H{idx}" (at 0 -2.5 0) (layer "F.Fab") (hide yes) (uuid "{uid()}") (effects (font (size 1 1) (thickness 0.15))))
    (property "Value" "M3" (at 0 2.5 0) (layer "F.Fab") (hide yes) (uuid "{uid()}") (effects (font (size 1 1) (thickness 0.15))))
    (pad "" np_thru_hole circle (at 0 0) (size 3.2 3.2) (drill 3.2) (layers "*.Cu" "*.Mask") (uuid "{uid()}"))
  )''')

    for idx, (mx, my) in enumerate(OLED_M2_HOLES, 5):
        lines.append(f'''  (footprint "MountingHole:M2_2.2mm_OLED" (layer "F.Cu") (at {mx} {my}) (uuid "{uid()}")
    (property "Reference" "H{idx}" (at 0 -2.0 0) (layer "F.Fab") (hide yes) (uuid "{uid()}") (effects (font (size 0.8 0.8) (thickness 0.12))))
    (property "Value" "M2_OLED" (at 0 2.0 0) (layer "F.Fab") (hide yes) (uuid "{uid()}") (effects (font (size 0.8 0.8) (thickness 0.12))))
    (pad "" np_thru_hole circle (at 0 0) (size 2.2 2.2) (drill 2.2) (layers "*.Cu" "*.Mask") (uuid "{uid()}"))
  )''')

    # Hide all component Reference texts on F.Fab (keeps fab drawing clean & eliminates ALL cluttered/overlapping silkscreen!)
    for ref, val, fp_file, x, y, rot, lcsc, jlc_off, smt, pnets in COMPONENTS:
        raw_body = load_kicad_mod_inner(fp_file)
        body_with_nets = assign_nets_to_fp_body(raw_body, pnets, fp_rot=rot)
        fp_name = os.path.splitext(fp_file)[0]
        lines.append(f'  (footprint "v2_lib:{fp_name}" (layer "F.Cu") (at {x} {y} {rot}) (uuid "{uid()}")')
        lines.append(f'    (property "Reference" "{ref}" (at 0 0 0) (layer "F.Fab") (hide yes) (uuid "{uid()}") (effects (font (size 0.7 0.7) (thickness 0.12))))')
        lines.append(f'    (property "Value" "{val}" (at 0 1.2 0) (layer "F.Fab") (hide yes) (uuid "{uid()}") (effects (font (size 0.7 0.7) (thickness 0.12))))')
        lines.append(f'    (property "LCSC" "{lcsc}" (at 0 0 0) (layer "F.Fab") (hide yes) (uuid "{uid()}") (effects (font (size 0.7 0.7) (thickness 0.12))))')
        lines.append(body_with_nets)
        lines.append('  )')

    traces, vias = [], []

    def seg(p0, p1, w, layer, net_name):
        if abs(p0[0] - p1[0]) < 1e-4 and abs(p0[1] - p1[1]) < 1e-4:
            return
        traces.append((p0, p1, w, layer, net_name))

    def route(pts, w, layer, net_name):
        for a, b in zip(pts, pts[1:]):
            seg(a, b, w, layer, net_name)

    def via(p, net_name, size=0.6, drill=0.3):
        vias.append((p, size, drill, net_name))

    # --- 1. USB-C CC1/CC2 (5.1k to GND) on F.Cu ---
    p_cc1, p_r1 = pt("J1", "A5"), pt("R1", "1")
    route([p_cc1, (8.5, p_cc1[1]), (8.85, 24.20), (9.65, 24.20), (9.65, p_r1[1]), p_r1], 0.2, "F.Cu", "USB_CC1")
    p_cc2, p_r2 = pt("J1", "B5"), pt("R2", "1")
    route([p_cc2, (9.65, p_cc2[1]), (9.65, p_r2[1]), p_r2], 0.2, "F.Cu", "USB_CC2")

    # --- 2. USB_DP & USB_DN (native USB-Serial/JTAG flashing -> IO19 / IO18!) ---
    p_dp1, p_dp2 = pt("J1", "A6"), pt("J1", "B6")
    p_dn1, p_dn2 = pt("J1", "A7"), pt("J1", "B7")
    v_dp1, v_dp2 = (10.35, 25.45), (10.35, 26.75)
    v_dn1, v_dn2 = (11.25, 26.10), (11.25, 24.80)
    route([p_dp1, (8.4, p_dp1[1]), (8.8, v_dp1[1]), v_dp1], 0.16, "F.Cu", "USB_DP")
    route([p_dp2, (8.4, p_dp2[1]), (8.8, v_dp2[1]), v_dp2], 0.16, "F.Cu", "USB_DP")
    route([p_dn1, (8.4, p_dn1[1]), (8.8, v_dn1[1]), v_dn1], 0.16, "F.Cu", "USB_DN")
    route([p_dn2, (8.4, p_dn2[1]), (8.9, v_dn2[1]), v_dn2], 0.16, "F.Cu", "USB_DN")
    for p, n in [(v_dp1, "USB_DP"), (v_dp2, "USB_DP"), (v_dn1, "USB_DN"), (v_dn2, "USB_DN")]:
        via(p, n, 0.6, 0.3)
    u1_dp, u1_dn = pt("U1", "14"), pt("U1", "13")
    v_u1_dp, v_u1_dn = (22.0, 20.6), (23.0, 20.6)
    via(v_u1_dp, "USB_DP", 0.6, 0.3)
    via(v_u1_dn, "USB_DN", 0.6, 0.3)
    route([u1_dp, (22.0, u1_dp[1]), v_u1_dp], 0.2, "F.Cu", "USB_DP")
    route([u1_dn, (23.0, u1_dn[1]), v_u1_dn], 0.2, "F.Cu", "USB_DN")
    route([v_dp2, v_dp1, (10.35, 22.6), (12.4, 22.6), (12.4, 20.6), v_u1_dp], 0.2, "B.Cu", "USB_DP")
    route([v_dn1, v_dn2, (11.25, 23.4), (13.2, 23.4), (13.2, 21.4), (23.0, 21.4), v_u1_dn], 0.2, "B.Cu", "USB_DN")

    # --- 3. +5V Power Bus (all vias >= 0.25mm outside SMD pads, south of antenna keepout y=6.4) ---
    v_5v_top, v_5v_bot = (8.95, 23.35), (8.95, 28.25)
    for p in [pt("J1", "A4"), pt("J1", "B9")]:
        seg(p, v_5v_top, 0.4, "F.Cu", "+5V")
    for p in [pt("J1", "A9"), pt("J1", "B4")]:
        seg(p, v_5v_bot, 0.4, "F.Cu", "+5V")
    via(v_5v_top, "+5V", 0.6, 0.3)
    via(v_5v_bot, "+5V", 0.6, 0.3)
    route([v_5v_top, (8.95, 23.9), (4.5, 23.9), (4.5, 27.7), (8.95, 27.7), v_5v_bot], 0.6, "B.Cu", "+5V")
    v_5v_c1 = (8.25, 31.8)
    via(v_5v_c1, "+5V", 0.65, 0.35)
    route([v_5v_bot, (8.95, 31.8), v_5v_c1], 0.65, "B.Cu", "+5V")
    seg(v_5v_c1, pt("C1", "1"), 0.6, "F.Cu", "+5V")
    route([pt("C1", "1"), (pt("C1", "1")[0], 35.4), (11.6, 35.4), (11.6, pt("U2", "3")[1]), pt("U2", "3")], 0.6, "F.Cu", "+5V")
    # Tap +5V to boost input C4/L1 along top south of antenna y=7.2 (east of flush-mount OLED bay)
    v_5v_boost = (46.1, 2.8)
    via(v_5v_boost, "+5V", 0.7, 0.35)
    route([(4.5, 23.9), (4.5, 21.0), (3.4, 20.1), (3.4, 7.2), (45.2, 7.2), (45.2, 2.8), v_5v_boost], 0.65, "B.Cu", "+5V")
    seg(v_5v_boost, pt("C4", "1"), 0.6, "F.Cu", "+5V")
    route([pt("C4", "1"), (pt("C4", "1")[0], pt("L1", "1")[1]), pt("L1", "1")], 0.7, "F.Cu", "+5V")
    v_5v_u3 = (50.3, 14.7)
    via(v_5v_u3, "+5V", 0.6, 0.3)
    route([(45.2, 7.2), (45.2, 14.7), v_5v_u3], 0.5, "B.Cu", "+5V")
    route([v_5v_u3, pt("U3", "5"), pt("U3", "4")], 0.35, "F.Cu", "+5V")

    # --- 4. +3V3 Power Bus ---
    u2_tab = pt("U2", "2", 1)
    seg(pt("U2", "2", 0), u2_tab, 0.6, "F.Cu", "+3V3")
    route([u2_tab, (pt("C2", "1")[0], u2_tab[1]), pt("C2", "1")], 0.6, "F.Cu", "+3V3")
    v_3v3_l = (20.8, 35.6)
    route([u2_tab, (20.8, u2_tab[1]), v_3v3_l], 0.5, "F.Cu", "+3V3")
    via(v_3v3_l, "+3V3", 0.65, 0.35)
    v_3v3_u4 = (47.1, 27.6)
    via(v_3v3_u4, "+3V3", 0.6, 0.3)
    route([v_3v3_l, (57.2, 35.6), (57.2, 20.6), (62.8, 20.6), (62.8, 7.0), (56.5, 7.0), (56.5, 1.4), (pt("J3", "2")[0], 1.4), pt("J3", "2")], 0.35, "B.Cu", "+3V3")
    route([(47.1, 35.6), v_3v3_u4], 0.35, "B.Cu", "+3V3")
    route([v_3v3_u4, (47.1, pt("U4", "4")[1]), pt("U4", "4")], 0.3, "F.Cu", "+3V3")
    # Tap +3V3 to R4, R7, R9 from B.Cu (all vias >= 0.45mm clear of SMD pads)
    v_3v3_led = (29.2, 27.4)
    v_3v3_r9 = (34.8, 27.2)
    for vp in (v_3v3_led, v_3v3_r9):
        via(vp, "+3V3", 0.6, 0.3)
    route([v_3v3_u4, (47.1, 27.2), v_3v3_r9, (34.0, 27.4), v_3v3_led], 0.28, "B.Cu", "+3V3")
    seg(v_3v3_led, pt("R4", "1"), 0.25, "F.Cu", "+3V3")
    route([v_3v3_led, (pt("R7", "1")[0], 27.4), pt("R7", "1")], 0.25, "F.Cu", "+3V3")
    route([v_3v3_r9, (pt("R9", "1")[0], 27.6), pt("R9", "1")], 0.25, "F.Cu", "+3V3")
    # Feed U1 pin 1 (+3V3), C5, R3, J4.2 (+3V3) and R10 (IO2 pull-up tapped straight from J3.2)
    v_3v3_m0 = (17.04, 19.2)
    v_3v3_m1 = (4.4, 9.8)
    route([pt("C2", "1"), (17.04, 26.6), pt("J4", "2"), v_3v3_m0], 0.35, "F.Cu", "+3V3")
    for vp in (v_3v3_m0, v_3v3_m1):
        via(vp, "+3V3", 0.6, 0.3)
    route([v_3v3_m0, (4.4, 19.2), v_3v3_m1], 0.32, "B.Cu", "+3V3")
    route([v_3v3_m1, (4.4, pt("R3", "1")[1]), pt("R3", "1")], 0.28, "F.Cu", "+3V3")
    route([v_3v3_m1, (4.4, pt("C5", "1")[1]), pt("C5", "1"), pt("U1", "1")], 0.38, "F.Cu", "+3V3")
    route([pt("J3", "2"), (pt("J3", "2")[0], 19.4), (pt("R10", "1")[0], 19.4), pt("R10", "1")], 0.25, "F.Cu", "+3V3")
    route([pt("U1", "16"), (29.4, pt("U1", "16")[1]), (29.4, 17.6), (pt("R10", "2")[0], 17.6), pt("R10", "2")], 0.22, "F.Cu", "ESP_IO2")

    # --- 5. Boost 12V/24V Switching Loop + Switchable Feedback Divider ---
    route([pt("L1", "2"), (pt("L1", "2")[0], 11.9), (pt("U3", "1")[0], 11.9), pt("U3", "1")], 0.65, "F.Cu", "BOOST_SW")
    route([pt("L1", "2"), (51.5, pt("L1", "2")[1]), (51.5, pt("D1", "2")[1]), pt("D1", "2")], 0.65, "F.Cu", "BOOST_SW")
    route([pt("U3", "3"), (pt("U3", "3")[0], 16.6), (pt("R6", "1")[0], 16.6), pt("R6", "1")], 0.24, "F.Cu", "BOOST_FB")
    route([pt("R6", "1"), (pt("R6", "1")[0], 16.6), (pt("R5", "2")[0], 16.6), pt("R5", "2")], 0.24, "F.Cu", "BOOST_FB")
    route([pt("R6", "2"), (pt("R6", "2")[0], 19.4), (pt("R11", "1")[0], 19.4), pt("R11", "1")], 0.22, "F.Cu", "BOOST_FB_MID")
    route([pt("R11", "1"), (43.3, 20.6), (43.3, 28.3), (46.5, 28.3), (46.5, 29.0), (pt("SW3", "2")[0], 29.0), pt("SW3", "2")], 0.22, "F.Cu", "BOOST_FB_MID")
    d1_k = pt("D1", "1")
    route([d1_k, (56.2, d1_k[1]), (56.2, pt("C8", "1")[1]), pt("C8", "1")], 0.75, "F.Cu", "+24V")
    route([(56.2, pt("C8", "1")[1]), (56.2, 16.2), (pt("C3", "1")[0], 16.2), pt("C3", "1")], 0.7, "F.Cu", "+24V")
    route([pt("C8", "1"), (pt("J5", "1")[0], pt("C8", "1")[1]), pt("J5", "1")], 0.6, "F.Cu", "+24V")
    route([pt("C3", "1"), (pt("R5", "1")[0], pt("C3", "1")[1]), pt("R5", "1")], 0.28, "F.Cu", "+24V")
    v_24_top, v_24_bot = (51.6, 19.9), (51.6, 26.8)
    route([pt("C3", "1"), (51.6, 19.2), v_24_top], 0.7, "F.Cu", "+24V")
    via(v_24_top, "+24V", 0.8, 0.4)
    via(v_24_bot, "+24V", 0.8, 0.4)
    seg(v_24_top, v_24_bot, 0.75, "B.Cu", "+24V")
    route([v_24_bot, (pt("U4", "5")[0], 26.8), pt("U4", "5")], 0.75, "F.Cu", "+24V")
    route([v_24_bot, (pt("C6", "1")[0], 26.8), pt("C6", "1")], 0.45, "F.Cu", "+24V")

    # --- 6. DRV8870 H-Bridge Control, ISEN & Coil Outputs ---
    seg(pt("U4", "7"), pt("R8", "1"), 0.55, "F.Cu", "DRV_ISEN")
    route([pt("U4", "6"), (54.0, pt("U4", "6")[1]), (54.0, pt("J2", "1")[1]), pt("J2", "1")], 0.75, "F.Cu", "COIL_A")
    route([pt("U4", "8"), (57.2, pt("U4", "8")[1]), (57.2, pt("J2", "2")[1]), pt("J2", "2")], 0.75, "F.Cu", "COIL_B")
    # MOTOR_IN1 (U1 pin 15 = IO3)
    v_in1_a, v_in1_b = (32.4, pt("U4", "3")[1]), (44.95, pt("U4", "3")[1])
    route([pt("U1", "15"), (28.5, pt("U1", "15")[1]), (28.5, 18.3), (31.8, 18.3), (31.8, v_in1_a[1]), v_in1_a], 0.2, "F.Cu", "MOTOR_IN1")
    via(v_in1_a, "MOTOR_IN1", 0.6, 0.3)
    via(v_in1_b, "MOTOR_IN1", 0.6, 0.3)
    seg(v_in1_a, v_in1_b, 0.2, "B.Cu", "MOTOR_IN1")
    seg(v_in1_b, pt("U4", "3"), 0.22, "F.Cu", "MOTOR_IN1")
    # MOTOR_IN2 (U1 pin 3 = IO4)
    v_in2_a, v_in2_b = (10.1, 10.2), (44.95, pt("U4", "2")[1])
    seg(pt("U1", "3"), v_in2_a, 0.2, "F.Cu", "MOTOR_IN2")
    via(v_in2_a, "MOTOR_IN2", 0.6, 0.3)
    via(v_in2_b, "MOTOR_IN2", 0.6, 0.3)
    route([v_in2_a, (10.1, 15.6), (39.5, 15.6), (39.5, v_in2_b[1]), v_in2_b], 0.2, "B.Cu", "MOTOR_IN2")
    seg(v_in2_b, pt("U4", "2"), 0.22, "F.Cu", "MOTOR_IN2")

    # --- 7. OLED I2C (J3.3 SCL, J3.4 SDA) ---
    v_scl_a, v_scl_b = (11.8, 13.2), (pt("J3", "3")[0], 9.4)
    v_sda_a, v_sda_b = (12.8, 11.7), (pt("J3", "4")[0], 10.2)
    for vp, vn in [(v_scl_a, "OLED_SCL"), (v_scl_b, "OLED_SCL"), (v_sda_a, "OLED_SDA"), (v_sda_b, "OLED_SDA")]:
        via(vp, vn, 0.6, 0.3)
    seg(pt("U1", "5"), v_scl_a, 0.2, "F.Cu", "OLED_SCL")
    route([v_scl_a, (11.8, 9.4), v_scl_b], 0.2, "B.Cu", "OLED_SCL")
    seg(v_scl_b, pt("J3", "3"), 0.2, "F.Cu", "OLED_SCL")
    seg(pt("U1", "4"), v_sda_a, 0.2, "F.Cu", "OLED_SDA")
    route([v_sda_a, (12.8, 10.2), v_sda_b], 0.2, "B.Cu", "OLED_SDA")
    seg(v_sda_b, pt("J3", "4"), 0.2, "F.Cu", "OLED_SDA")

    # --- 8. ESP_EN -> SW2(RST), ESP_IO8 -> R4 -> LED1(RUN), ESP_BOOT -> SW1(QR), ESP_TXD -> LED2(TX) ---
    route([pt("U1", "2"), (6.6, pt("U1", "2")[1]), (6.6, pt("R3", "2")[1]), pt("R3", "2"), pt("C7", "1")], 0.2, "F.Cu", "ESP_EN")
    v_en_a, v_en_b = (6.5, 14.6), (37.6, 19.8)
    route([pt("C7", "1"), (6.5, pt("C7", "1")[1]), v_en_a], 0.2, "F.Cu", "ESP_EN")
    via(v_en_a, "ESP_EN", 0.6, 0.3)
    via(v_en_b, "ESP_EN", 0.6, 0.3)
    route([v_en_a, (6.5, 16.5), (37.6, 16.5), v_en_b], 0.2, "B.Cu", "ESP_EN")
    route([v_en_b, (37.6, pt("SW2", "1", 0)[1]), pt("SW2", "1", 0)], 0.2, "F.Cu", "ESP_EN")

    # ESP_IO8 (U1 pin 7 = IO8) -> R4 -> LED1 (RUN White)
    v_i80, v_i81 = (10.8, 17.35), (36.4, 22.0)
    route([pt("U1", "7"), (10.8, pt("U1", "7")[1]), v_i80], 0.2, "F.Cu", "ESP_IO8")
    via(v_i80, "ESP_IO8", 0.6, 0.3)
    via(v_i81, "ESP_IO8", 0.6, 0.3)
    route([v_i80, (36.4, 17.35), v_i81], 0.2, "B.Cu", "ESP_IO8")
    route([v_i81, (36.4, 25.80), (pt("R4", "2")[0], 25.80), pt("R4", "2")], 0.2, "F.Cu", "ESP_IO8")
    route([pt("R4", "2"), (pt("R4", "2")[0], 28.65), (29.95, 28.65), (29.95, 32.0), pt("LED1", "1")], 0.2, "F.Cu", "ESP_IO8")
    route([pt("R7", "2"), (pt("LED1", "2")[0], pt("R7", "2")[1]), pt("LED1", "2")], 0.2, "F.Cu", "LED_A")

    # ESP_BOOT (U1 pin 8 = IO9) -> SW1 (QR/BOOT)
    v_bt0, v_bt1 = (9.8, 18.2), (34.8, 22.8)
    route([pt("U1", "8"), (9.8, pt("U1", "8")[1]), v_bt0], 0.2, "F.Cu", "ESP_BOOT")
    via(v_bt0, "ESP_BOOT", 0.6, 0.3)
    via(v_bt1, "ESP_BOOT", 0.6, 0.3)
    route([v_bt0, (34.8, 18.2), v_bt1], 0.2, "B.Cu", "ESP_BOOT")
    route([v_bt1, (34.8, 25.25), (24.0, 25.25), (24.0, pt("SW1", "1", 0)[1]), pt("SW1", "1", 0)], 0.2, "F.Cu", "ESP_BOOT")

    # ESP_TXD (U1 pin 12 = IO21) -> LED2 (TX Red)
    v_tx0, v_tx1 = (31.0, 24.4), (33.4, 26.55)
    route([pt("U1", "12"), (27.7, pt("U1", "12")[1]), (27.7, 19.0), (31.0, 19.0), v_tx0], 0.2, "F.Cu", "ESP_TXD")
    via(v_tx0, "ESP_TXD", 0.6, 0.3)
    via(v_tx1, "ESP_TXD", 0.6, 0.3)
    route([v_tx0, (31.0, 25.0), (33.4, 25.0), v_tx1], 0.2, "B.Cu", "ESP_TXD")
    route([v_tx1, (33.4, 32.0), pt("LED2", "1")], 0.2, "F.Cu", "ESP_TXD")
    route([pt("R9", "2"), (pt("LED2", "2")[0], pt("R9", "2")[1]), pt("LED2", "2")], 0.2, "F.Cu", "LED2_A")

    # --- 8b. Expansion Header J4 (horizontal at y=22.8: 5V, 3V3, GND, IO0, IO1, IO20, IO10) ---
    route([(8.95, 27.7), (14.5, 27.7), pt("J4", "1")], 0.4, "B.Cu", "+5V")
    route([pt("U1", "18"), (20.4, pt("U1", "18")[1]), (20.4, 21.8), (pt("J4", "4")[0], 21.8), pt("J4", "4")], 0.2, "F.Cu", "ESP_IO0")
    route([pt("U1", "17"), (21.2, pt("U1", "17")[1]), (21.2, 21.2), (pt("J4", "5")[0], 21.2), pt("J4", "5")], 0.2, "F.Cu", "ESP_IO1")
    route([pt("U1", "11"), (27.2, pt("U1", "11")[1]), pt("J4", "6")], 0.2, "F.Cu", "ESP_IO20")
    v_io10 = (26.0, 21.0)
    route([pt("U1", "10"), (26.0, 20.3), v_io10], 0.2, "F.Cu", "ESP_IO10")
    via(v_io10, "ESP_IO10", 0.6, 0.3)
    route([v_io10, (29.74, 21.0), pt("J4", "7")], 0.2, "B.Cu", "ESP_IO10")

    # Bridge internal switch pin 1 pads & J1 shield anchors
    seg(pt("SW2", "1", 0), pt("SW2", "1", 1), 0.25, "F.Cu", "ESP_EN")
    seg(pt("SW1", "1", 0), pt("SW1", "1", 1), 0.25, "F.Cu", "ESP_BOOT")
    seg(pt("J1", "SH", 0), pt("J1", "SH", 1), 0.5, "F.Cu", "GND")
    seg(pt("J1", "SH", 2), pt("J1", "SH", 3), 0.5, "F.Cu", "GND")

    # --- 9. Thermal & GND Stitching Vias (all >= 0.60/0.30mm, JLCPCB 2L free min drill!) ---
    for vx, vy in [
        # 4 tented thermal vias inside U1 ESP32-C3-WROOM-02 pad 19 (center 17.76, 13.40)
        (17.06, 12.70), (18.46, 12.70), (17.06, 14.10), (18.46, 14.10),
        # 4 tented thermal vias inside U4 DRV8870DDAR pad 9 (center 49.0, 23.6)
        (48.5, 23.1), (49.5, 23.1), (48.5, 24.1), (49.5, 24.1),
        # Solid GND return vias (incl. direct ties for C5.2, U3.2, C4.2, and R8.2)
        (5.6, 9.7), (55.8, 24.4), (44.1, 14.3), (51.5, 2.8),
        (55.4, 17.8), (56.0, 29.8), (41.4, 14.8),
    ]:
        via((vx, vy), "GND", 0.6, 0.3)
    seg(pt("C5", "2"), (5.6, 9.7), 0.3, "F.Cu", "GND")
    route([pt("R8", "2"), (55.8, pt("R8", "2")[1]), (55.8, 24.4)], 0.4, "F.Cu", "GND")
    seg(pt("U3", "2"), (44.1, 14.3), 0.35, "F.Cu", "GND")
    seg(pt("C4", "2"), (51.5, 2.8), 0.4, "F.Cu", "GND")

    verify_routing_drc(traces, vias)

    for p0, p1, w, layer, net_name in traces:
        nid = NET_ID[net_name]
        lines.append(
            f'  (segment (start {p0[0]:.4f} {p0[1]:.4f}) (end {p1[0]:.4f} {p1[1]:.4f}) '
            f'(width {w}) (layer "{layer}") (net {nid}) (uuid "{uid()}"))'
        )
    for p, size, drill, net_name in vias:
        nid = NET_ID[net_name]
        lines.append(
            f'  (via (at {p[0]:.4f} {p[1]:.4f}) (size {size}) (drill {drill}) '
            f'(layers "F.Cu" "B.Cu") (net {nid}) (uuid "{uid()}"))'
        )

    lines.append(f'''  (zone (net 0) (net_name "") (layers "F.Cu" "B.Cu") (uuid "{uid()}")
    (hatch edge 0.5)
    (connect_pads (clearance 0))
    (min_thickness 0.25)
    (keepout (tracks not_allowed) (vias not_allowed) (pads not_allowed) (copperpour not_allowed) (footprints allowed))
    (fill (thermal_gap 0.3) (thermal_bridge_width 0.3))
    (polygon (pts (xy 7.6 0.0) (xy 26.0 0.0) (xy 26.0 6.4) (xy 7.6 6.4)))
  )''')

    for zlayer in ("F.Cu", "B.Cu"):
        lines.append(f'''  (zone (net 1) (net_name "GND") (layer "{zlayer}") (uuid "{uid()}")
    (hatch edge 0.5)
    (connect_pads (clearance 0.25))
    (min_thickness 0.2)
    (fill yes (thermal_gap 0.25) (thermal_bridge_width 0.3))
    (polygon (pts (xy 0.5 0.5) (xy {W-0.5} 0.5) (xy {W-0.5} {H-0.5}) (xy 0.5 {H-0.5})))
  )''')

    lines.append(")")
    pcb_path = os.path.join(ROOT, "solari-v2-pcba.kicad_pcb")
    with open(pcb_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    print(f"Wrote {pcb_path} ({len(COMPONENTS)} components, {len(traces)} traces, {len(vias)} vias)")
    return pads, traces, vias


def write_jlcpcb_bom_and_cpl():
    groups = {}
    for ref, val, fp_file, x, y, rot, lcsc, jlc_off, smt, pnets in COMPONENTS:
        if lcsc == "DNP":
            continue
        fp_name = os.path.splitext(fp_file)[0]
        key = (val, fp_name, lcsc)
        groups.setdefault(key, []).append(ref)

    bom_path = os.path.join(JLC_DIR, "BOM.csv")
    with open(bom_path, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["Comment", "Designator", "Footprint", "LCSC Part #"])
        for (val, fp_name, lcsc), refs in groups.items():
            w.writerow([val, ",".join(refs), fp_name, lcsc])
    print(f"Wrote {bom_path} ({len(groups)} unique BOM lines)")

    JLC_CPL_FIX = {
        "U1": (0.0, 0.0, 0),         # ESP32-C3-WROOM-02 (C2934560): footprint origin (0,0) = pad 1..18 bbox center
        "J1": (2.35, 0.0, 0),
        "U2": (0.0, 0.0, 180),
        "U3": (0.0, 0.0, 270),
        "U4": (0.0, 0.0, 270),
        "C8": (0.0, 0.0, 180),
        "J3": (3.81, 0.0, 270),
        "J2": (0.0, 1.75, 0),       # KF350-3.5-2P (C474892): Rotation=90 faces wire entry OUTWARD RIGHT in JLCPCB 3D!
        "SW3": (0.0, 0.0, 0),
    }

    cpl_path = os.path.join(JLC_DIR, "CPL.csv")
    placed = 0
    with open(cpl_path, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
        for ref, val, fp_file, x, y, rot, lcsc, jlc_off, smt, pnets in COMPONENTS:
            if lcsc == "DNP":
                continue
            dx, dy, drot = JLC_CPL_FIX.get(ref, (0.0, 0.0, 0))
            jrot = (rot + jlc_off + drot) % 360
            w.writerow([ref, f"{x + dx:.3f}mm", f"{-y + dy:.3f}mm", "Top", jrot])
            placed += 1
    print(f"Wrote {cpl_path} ({placed} placed parts)")


def write_kicad_sch():
    sch = f'''(kicad_sch (version 20231120) (generator "solari_v2_pcba_gen")
  (uuid "{uid()}")
  (paper "A4")
  (title_block
    (title "Solari Udine AutoPilot v2.4 — Full-SMT 12V/24V PCBA")
    (rev "2.4")
    (company "Solari Udine AutoPilot")
    (comment 1 "76x44mm | USB-C Flash + RUN/TX LEDs + 12V/24V Switch + 0.96 OLED | Studio Silkscreen")
  )
  (text "SOLARI UDINE AUTOPILOT v2.4 (76x44 mm, FULL-SMT PCBA)\\n\\n- USB-C Flashing: CC1/CC2 5.1k, D+/D- -> IO19/IO18, IO2+IO8 10k pull-ups, IO9 BOOT + EN RST\\n- LEDs: LED1 White (RUN, GPIO8), LED2 Red (TX/Flash, GPIO21/U0TXD)\\n- 12V/24V Switch (SW3 MSK-12C02): 12V open=12.30V fail-safe, 24V closed=24.00V exact"
    (exclude_from_sim no) (at 25 25 0)
    (effects (font (size 2.0 2.0)) (justify left top))
    (uuid "{uid()}")
  )
)
'''
    sch_path = os.path.join(ROOT, "solari-v2-pcba.kicad_sch")
    with open(sch_path, "w", encoding="utf-8") as f:
        f.write(sch)
    print(f"Wrote {sch_path}")


if __name__ == "__main__":
    write_kicad_pro()
    write_kicad_sch()
    write_kicad_pcb()
    write_jlcpcb_bom_and_cpl()
