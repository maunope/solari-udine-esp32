#!/usr/bin/env python3
"""Parametric 100% watertight binary STL generator for Solari Udine AutoPilot v2.5 PCBA (64x37mm)
with low-soldered 0.96" 128x64 I2C OLED (27.0x27.6mm PCB) and integrated horizontal flexure plungers.

Features:
  - Reads exact PCB outline, mounting holes, and component anchors from ../kicad-v2-pcba/solari-v2-pcba.kicad_pcb
  - True CSG boolean manifold geometry (manifold3d) with automated 3D collision & watertight verification
  - Snap-fit lid closure (4 chamfered locking catches + back pry notch, zero screws)
  - 4x corner locating standoffs + 2x dedicated anti-flex support posts directly under SW1 (QR) & SW2 (RST)
  - 4x hollow-tipped corner hold-down pillars on lid underside (locks PCB down during USB-C insertion)
  - Chamfered 0.96" OLED viewing window + internal recessed light-shroud collar (hides COG IC & FPC flex)
  - Shallow ceiling pocket above J3 header pin tips (clears solder domes without raising case height)
  - 2x horizontal U-slot living-hinge spring tongues (0.8mm thick, ~40gf, support-free) with
    28-deg offset-foot plungers that clear the OLED bottom edge and press dead-center on TS-1187A actuators
  - 2x baffled round LED peepholes for LED1 (RUN) and LED2 (TX)
  - SW3 (12V/24V) sealed safely inside; only USB-C (left) and J2 COIL (right) openings
  - Both STLs exported in ready-to-print, 100% support-free orientation (lid rotated 180 deg around X)
  - Generates 1:1 PCB overlay, cross-section blueprints, and shaded 3D inspection renders

Dependencies:
  pip install manifold3d numpy pillow
"""

import math
import os
import re
import struct
import numpy as np
import manifold3d as m3d
from PIL import Image, ImageDraw

OUT_DIR = os.path.dirname(os.path.abspath(__file__))
KICAD_PCB = os.path.normpath(os.path.join(OUT_DIR, "..", "kicad-v2-pcba", "solari-v2-pcba.kicad_pcb"))

# ============================================================================
# 1. USER-TUNABLE PARAMETERS (all in mm)
# ============================================================================
# PCB & measured 0.96" OLED geometry (from caliper readings + UG-2864HSWEG01 datasheet)
BOARD_W = 64.00
BOARD_H = 37.00
BOARD_R = 2.00
PCB_T = 1.55                     # Measured v2.5 PCB thickness

OLED_GLASS_FROM_PCB_BOT = 8.85   # Bottom of v2.5 PCB to top of OLED glass
OLED_PCB_W = 27.00               # Measured 0.96" OLED PCB width
OLED_PCB_H = 27.60               # Measured 0.96" OLED PCB height
OLED_GLASS_TOP_FROM_TOP = 6.30   # Top edge of v2.5 PCB to top edge of OLED glass
OLED_PCB_BOT_FROM_FRONT = 6.98   # Front (bottom) edge of v2.5 PCB to bottom edge of OLED PCB
OLED_GLASS_W = 26.70             # UG-2864HSWEG01 bare glass width
OLED_GLASS_H = 19.26             # UG-2864HSWEG01 bare glass height
OLED_GLASS_T = 1.65              # Glass + polarizer + foam tape (~1.45 + 0.20)
OLED_PCB_T = 1.15                # Typical 0.96" OLED breakout PCB thickness
OLED_AA_W = 21.744               # Active pixel area width
OLED_AA_H = 10.864               # Active pixel area height (dual-color up to ~11.18)
OLED_AA_TOP_FROM_GLASS = 2.10    # UG-2864HSWEG01 glass top to active area top

# Enclosure walls, clearances & stack-up
PCB_CLR = 0.45                   # Radial slip-fit clearance around PCB edges (clears J1 -0.30mm)
WALL = 2.00                      # Side wall thickness
FLOOR_T = 1.60                   # Bottom plate thickness
LID_T = 1.80                     # Top lid plate thickness
STANDOFF_H = 3.50                # Clearance beneath PCB for THT solder pins
TOP_CLEAR_H = 10.40              # Clearance above PCB top (clears J2=8.80, J3 pins~9.5, C8=7.70)
R_IN = 1.60                      # Inner corner radius
R_OUT = R_IN + WALL              # 3.60mm outer corner radius (uniform 2.0mm corner wall)
EDGE_CHAMFER = 0.50              # 45-deg build-plate outer chamfer (anti elephant-foot)

# Snap-fit closure (tightened v2.5.1 lid — 100% compatible with already-printed base!)
LIP_FIT = 0.15                   # Snug gap between base inner wall and lid lip outer face
LIP_T = 1.30                     # Lid inner perimeter lip thickness
LIP_H = 3.60                     # Lid inner perimeter lip drop below lid underside
SNAP_PROTRUDE = 0.60             # Outward bump from lip face (0.45mm crisp engagement into 0.53mm groove)
SNAP_W = 8.00                    # Bump width along X (fits inside 8.40mm base groove)
SNAP_H = 1.48                    # Bump vertical height (fits inside 1.56mm base groove)
SNAP_Z_DROP = 1.90               # Bump centerline below BASE_H
BASE_GROOVE_W = 8.40             # Fixed base groove width (backward compatible with first base print)
BASE_GROOVE_D = 0.53             # Fixed base groove depth
BASE_GROOVE_H = 1.56             # Fixed base groove height

# OLED viewing window & shroud collar
OLED_WIN_W = 24.00               # Viewing window width (+1.13mm/side around A/A, inside 25.7mm polarizer)
OLED_WIN_TOP_FROM_GLASS = 0.70   # 6.30 + 0.70 = 7.00mm (1.40mm above A/A top 8.40)
OLED_WIN_H = 13.90               # 7.00 .. 20.90mm (inside 21.20mm polarizer, hides silver COG strip)
OLED_WIN_CHAMFER = 0.80          # 45-deg outer viewing bevel
OLED_COLLAR_WALL = 1.10          # Internal light-baffle collar wall thickness
OLED_COLLAR_GAP = 0.40           # Air gap between collar bottom and OLED glass top

# Buttons (TS-1187A-B-A-B, C318884: 5.1x5.1, actuator Ø2.0mm, H=1.50mm, travel=0.25mm)
SW_ACT_H = 1.50                  # Actuator top above PCB top
SW_ACT_D = 2.00                  # Actuator diameter
PLUNGER_REST_GAP = 0.30          # Rest air gap above actuator (safe margin against FDM/switch tolerance)
PLUNGER_SHAFT_CLEAR_Y = 1.18     # Clear gap in front of OLED PCB bottom edge (30.02 -> 31.20)
PLUNGER_SHAFT_T = 2.40           # Plunger shaft thickness in Y (31.20 .. 33.60)
PLUNGER_SHAFT_W = 3.00           # Plunger shaft width in X
PLUNGER_FOOT_T = 2.80            # Foot pad thickness in Y (centered on SW yk=31.60 -> 30.20..33.00)
PLUNGER_FOOT_W = 3.20            # Foot pad width in X
PLUNGER_PREOFFSET_X = 0.20       # Shift away from hinge to counter ~0.45mm cantilever arc shift
TONGUE_T = 0.80                  # Flexible arm thickness (4 layers @ 0.2mm -> ~40gf)
TONGUE_W = 3.20                  # Flexible arm width in Y
SLOT_W = 0.70                    # U-slot air gap width
TONGUE_ARM_LEN = 12.00           # Hinge root to switch center

# Derived geometry (assembly coordinates: X right, Y front->back, Z up from table)
IN_W = BOARD_W + 2 * PCB_CLR     # 64.90
IN_D = BOARD_H + 2 * PCB_CLR     # 37.90
OUT_W = IN_W + 2 * WALL          # 68.90
OUT_D = IN_D + 2 * WALL          # 41.90
OX = WALL + PCB_CLR              # 2.45
OY = WALL + PCB_CLR              # 2.45
PCB_Z_BOT = FLOOR_T + STANDOFF_H # 5.10
PCB_Z_TOP = PCB_Z_BOT + PCB_T    # 6.65
BASE_H = PCB_Z_TOP + TOP_CLEAR_H # 17.05
LID_Z_BOT = BASE_H               # 17.05
LID_Z_TOP = LID_Z_BOT + LID_T    # 18.85

OLED_GLASS_Z_FROM_PCB = OLED_GLASS_FROM_PCB_BOT - PCB_T          # 7.30
OLED_GLASS_Z_TOP = PCB_Z_TOP + OLED_GLASS_Z_FROM_PCB             # 13.95
OLED_PCB_Z_TOP = OLED_GLASS_Z_TOP - OLED_GLASS_T                 # 12.30
OLED_PCB_Z_BOT = OLED_PCB_Z_TOP - OLED_PCB_T                     # 11.15 (~4.50 above PCB)
OLED_YK_BOT = BOARD_H - OLED_PCB_BOT_FROM_FRONT                  # 30.02
OLED_YK_TOP = OLED_YK_BOT - OLED_PCB_H                           # 2.42


# ============================================================================
# 2. COORDINATE HELPERS & KICAD PCB PARSER
# ============================================================================
def k2a(xk, yk):
    """Convert KiCad PCB coordinates (Y-down) to assembly 3D coordinates (Y-up/back)."""
    return (OX + xk, OY + (BOARD_H - yk))


def parse_kicad_anchors(path):
    """Parse footprint anchors & pads directly from the KiCad PCB file."""
    txt = open(path, "r", encoding="utf-8").read()
    anchors = {}
    tht_pads = {}
    pat = re.compile(
        r'\(footprint "([^"]+)"(.*?)(?=\n  \(footprint |\n\t\(footprint |\n  \(segment |\n\t\(segment |\n  \(gr_|\Z)',
        re.S,
    )
    for m in pat.finditer(txt):
        body = m.group(2)
        ref_m = re.search(r'(?:property "Reference"|fp_text reference) "([^"]+)"', body)
        at_m = re.search(r'\(at ([-0-9.]+) ([-0-9.]+)(?: ([-0-9.]+))?\)', body)
        if not ref_m or not at_m:
            continue
        ref = ref_m.group(1)
        cx, cy = float(at_m.group(1)), float(at_m.group(2))
        rot = float(at_m.group(3) or 0.0)
        anchors[ref] = (cx, cy, rot)
        r = math.radians(rot)
        pads = []
        for pm in re.finditer(r'\(pad "([^"]*)" (?:thru_hole|np_thru_hole) \S+\s+\(at ([-0-9.]+) ([-0-9.]+)', body):
            px, py = float(pm.group(2)), float(pm.group(3))
            wx = cx + px * math.cos(r) + py * math.sin(r)
            wy = cy - px * math.sin(r) + py * math.cos(r)
            pads.append((pm.group(1), wx, wy))
        if pads:
            tht_pads[ref] = pads

    # Sanity-check critical anchors against v2.5 / v2.6 revision
    expected = {
        "H1": (3.5, 3.5), "H2": (60.5, 3.5), "H3": (3.5, 33.5), "H4": (60.5, 33.5),
        "SW1": (25.7, 31.6), "SW2": (41.3, 31.6), "SW3": (53.0, 32.8),
        "LED1": (31.8, 32.0), "LED2": (35.2, 32.0),
        "J1": (3.6, 25.8), "J3": (32.2, 3.8),
    }
    for k, (ex, ey) in expected.items():
        assert k in anchors, f"Missing {k} in {path}"
        ax, ay, _ = anchors[k]
        assert abs(ax - ex) < 0.02 and abs(ay - ey) < 0.02, f"{k} mismatch: {(ax,ay)} vs {(ex,ey)}"
    assert "J2" in anchors, f"Missing J2 in {path}"
    j2x, j2y, _ = anchors["J2"]
    assert (abs(j2x - 60.3) < 0.05 and abs(j2y - 27.5) < 0.05) or (abs(j2x - 60.2) < 0.05 and abs(j2y - 26.2) < 0.05), f"Unexpected J2 anchor: {(j2x, j2y)}"
    return anchors, tht_pads


# ============================================================================
# 3. MANIFOLD3D PRIMITIVES & FONT
# ============================================================================
def box(x0, y0, z0, x1, y1, z1):
    dx, dy, dz = x1 - x0, y1 - y0, z1 - z0
    if dx <= 1e-6 or dy <= 1e-6 or dz <= 1e-6:
        return m3d.Manifold()
    return m3d.Manifold.cube([dx, dy, dz], center=False).translate([x0, y0, z0])


def box_k(xk0, yk0, z0, xk1, yk1, z1):
    """Axis-aligned box given KiCad XY bounds (yk0 < yk1) and assembly Z."""
    ax0, ay0 = k2a(xk0, yk1)
    ax1, ay1 = k2a(xk1, yk0)
    return box(ax0, ay0, z0, ax1, ay1, z1)


def cyl(cx, cy, z0, z1, r_bot, r_top=None, segs=40):
    if r_top is None:
        r_top = r_bot
    return m3d.Manifold.cylinder(z1 - z0, r_bot, r_top, segs).translate([cx, cy, z0])


def rrect_pts(x0, y0, x1, y1, r, segs=12):
    r = max(0.0, min(r, 0.5 * (x1 - x0) - 1e-5, 0.5 * (y1 - y0) - 1e-5))
    if r <= 1e-4:
        return np.array([[x0, y0], [x1, y0], [x1, y1], [x0, y1]], dtype=np.float64)
    corners = [
        (x1 - r, y0 + r, -math.pi / 2, 0.0),
        (x1 - r, y1 - r, 0.0, math.pi / 2),
        (x0 + r, y1 - r, math.pi / 2, math.pi),
        (x0 + r, y0 + r, math.pi, 1.5 * math.pi),
    ]
    pts = []
    for cx, cy, a0, a1 in corners:
        for k in range(segs + 1):
            a = a0 + (a1 - a0) * k / segs
            pts.append([cx + r * math.cos(a), cy + r * math.sin(a)])
    return np.array(pts, dtype=np.float64)


def rbox(x0, y0, x1, y1, z0, z1, r, segs=12):
    cs = m3d.CrossSection([rrect_pts(x0, y0, x1, y1, r, segs)])
    return cs.extrude(z1 - z0).translate([0.0, 0.0, z0])


def rbox_chamfer(x0, y0, x1, y1, z0, z1, r, ch_bot=0.0, ch_top=0.0, segs=12):
    """Rounded box with optional 45-deg bottom and/or top chamfers via exact hull of thin slabs."""
    eps = 0.01
    slices = []
    if ch_bot > 0:
        slices.append(rbox(x0 + ch_bot, y0 + ch_bot, x1 - ch_bot, y1 - ch_bot, z0, z0 + eps, max(0.4, r - ch_bot), segs))
        slices.append(rbox(x0, y0, x1, y1, z0 + ch_bot, z0 + ch_bot + eps, r, segs))
    else:
        slices.append(rbox(x0, y0, x1, y1, z0, z0 + eps, r, segs))
    if ch_top > 0:
        slices.append(rbox(x0, y0, x1, y1, z1 - ch_top - eps, z1 - ch_top, r, segs))
        slices.append(rbox(x0 + ch_top, y0 + ch_top, x1 - ch_top, y1 - ch_top, z1 - eps, z1, max(0.4, r - ch_top), segs))
    else:
        slices.append(rbox(x0, y0, x1, y1, z1 - eps, z1, r, segs))
    return m3d.Manifold.batch_hull(slices)


def rslot_x(x0, x1, cy, cz, w, h, r, segs=10):
    """Rounded-rectangle tunnel running along X axis, centered at (cy, cz)."""
    cs = m3d.CrossSection([rrect_pts(-w / 2, -h / 2, w / 2, h / 2, r, segs)])
    # Extrude along +Z, then rotate +90 around Y (local Z -> +X, local X -> -Z), rotate +90 around X
    m = cs.extrude(x1 - x0).rotate([90, 0, 90]).translate([x0, cy, cz])
    return m


def hull_boxes(b0, b1):
    return m3d.Manifold.batch_hull([b0, b1])


def union_all(items):
    items = [it for it in items if not it.is_empty()]
    if not items:
        return m3d.Manifold()
    return m3d.Manifold.batch_boolean(items, m3d.OpType.Add)


FONT5X7 = {
    'A': ["01110","10001","10001","11111","10001","10001","10001"],
    'B': ["11110","10001","10001","11110","10001","10001","11110"],
    'C': ["01110","10001","10000","10000","10000","10001","01110"],
    'I': ["11111","00100","00100","00100","00100","00100","11111"],
    'L': ["10000","10000","10000","10000","10000","10000","11111"],
    'O': ["01110","10001","10001","10001","10001","10001","01110"],
    'P': ["11110","10001","10001","11110","10000","10000","10000"],
    'Q': ["01110","10001","10001","10001","10101","10010","01101"],
    'R': ["11110","10001","10001","11110","10100","10010","10001"],
    'S': ["01111","10000","10000","01110","00001","00001","11110"],
    'T': ["11111","00100","00100","00100","00100","00100","00100"],
    'U': ["10001","10001","10001","10001","10001","10001","01110"],
    'V': ["10001","10001","10001","10001","01010","01010","00100"],
    '2': ["01110","10001","00001","00110","01000","10000","11111"],
    '5': ["11111","10000","11110","00001","00001","10001","01110"],
    '6': ["01110","10000","11110","10001","10001","10001","01110"],
    '.': ["00000","00000","00000","00000","00000","01100","01100"],
    '<': ["00010","00100","01000","10000","01000","00100","00010"],
    '>': ["01000","00100","00010","00001","00010","00100","01000"],
    ' ': ["00000","00000","00000","00000","00000","00000","00000"],
}


def text_rects_kicad(text, cxk, cyk, pix=0.45):
    """Return list of (xk0, yk0, xk1, yk1) rectangles centered at (cxk, cyk) in KiCad coords (readable top-down)."""
    total_cols = len(text) * 6 - 1
    w_tot = total_cols * pix
    h_tot = 7 * pix
    x0_s = cxk - w_tot / 2.0
    y0_s = cyk - h_tot / 2.0
    rects = []
    for ci, ch in enumerate(text.upper()):
        g = FONT5X7.get(ch, FONT5X7[' '])
        for r in range(7):
            c = 0
            while c < 5:
                if g[r][c] == '1':
                    c0 = c
                    while c < 5 and g[r][c] == '1':
                        c += 1
                    rects.append((
                        x0_s + (ci * 6 + c0) * pix,
                        y0_s + r * pix,
                        x0_s + (ci * 6 + c) * pix,
                        y0_s + (r + 1) * pix,
                    ))
                else:
                    c += 1
    return rects


def snap_prism_x(cx, y_base, z_mid, width, depth, height, direction):
    """Horizontal trapezoidal snap-fit ramp along X (direction=+1 protrudes toward +Y, -1 toward -Y)."""
    # 45-deg top and bottom ramps
    ramp = min(depth, 0.35 * height)
    h2 = height / 2.0
    prof = np.array([
        [0.0, -h2],
        [direction * depth, -h2 + ramp],
        [direction * depth, h2 - ramp],
        [0.0, h2],
    ], dtype=np.float64)
    if direction < 0:
        prof = prof[::-1].copy()
    cs = m3d.CrossSection([prof])
    # Embed 0.15mm into the parent face for clean boolean overlap
    back = np.array([
        [-direction * 0.15, -h2],
        [0.0, -h2],
        [0.0, h2],
        [-direction * 0.15, h2],
    ], dtype=np.float64)
    if direction < 0:
        back = back[::-1].copy()
    cs = cs + m3d.CrossSection([back])
    # Rotate local (X->Y, Y->Z, Z->X)
    return cs.extrude(width).rotate([90, 0, 90]).translate([cx - width / 2.0, y_base, z_mid])


# ============================================================================
# 4. BUILD BASE, LID & COLLISION CHECK MODELS (all in assembly coords)
# ============================================================================
def build_all(anchors, tht_pads):
    # Critical parsed positions
    holes_k = [anchors[f"H{i}"][:2] for i in (1, 2, 3, 4)]
    sw1_k = anchors["SW1"][:2]     # (25.7, 31.6)
    sw2_k = anchors["SW2"][:2]     # (41.3, 31.6)
    led1_k = anchors["LED1"][:2]   # (31.8, 32.0)
    led2_k = anchors["LED2"][:2]   # (35.2, 32.0)
    j1_k = anchors["J1"][:2]       # (3.6, 25.8) -> receptacle center yk=25.8
    j2_pads = tht_pads["J2"]
    j2_yk = 0.5 * (j2_pads[0][2] + j2_pads[1][2])  # 24.45
    j3_pads = tht_pads["J3"]
    j3_xk = 0.5 * (min(p[1] for p in j3_pads) + max(p[1] for p in j3_pads))  # 36.01
    j3_yk = j3_pads[0][2]          # 3.80

    snap_xs = [16.50, OUT_W - 16.50]

    # ----- BASE -----
    outer = rbox_chamfer(0, 0, OUT_W, OUT_D, 0, BASE_H, R_OUT, ch_bot=EDGE_CHAMFER, ch_top=0.0, segs=16)
    cavity = rbox(WALL, WALL, OUT_W - WALL, OUT_D - WALL, FLOOR_T, BASE_H + 1.0, R_IN, segs=14)
    base_cuts = [cavity]

    # Left wall cutout: USB-C plug overmold (13.2 x 7.4 mm pill centered on J1 receptacle)
    _, y_usb = k2a(0.0, j1_k[1])
    z_usb = PCB_Z_TOP + 1.63  # HRO TYPE-C-31-M-12 height 3.26mm -> center 1.63mm
    base_cuts.append(rslot_x(-1.0, WALL + 1.0, y_usb, z_usb, 13.4, 7.4, 2.6, segs=12))

    # Right wall cutout: J2 coil wire entry (11.6 x 9.05 mm rounded rect — fits both v2.6 KF301-5.0-2P & v2.5 KF350-3.5-2P)
    _, y_j2 = k2a(BOARD_W, j2_yk)
    z_j2_bot = PCB_Z_TOP + 0.15
    z_j2_top = PCB_Z_TOP + 9.20
    base_cuts.append(rslot_x(OUT_W - WALL - 1.0, OUT_W + 1.0, y_j2, 0.5 * (z_j2_bot + z_j2_top), 11.6, z_j2_top - z_j2_bot, 1.8, segs=10))

    # 4x internal snap-fit catch grooves on front (Y=WALL) & back (Y=OUT_D-WALL) inner walls
    gz = BASE_H - SNAP_Z_DROP
    gw = BASE_GROOVE_W
    gd = BASE_GROOVE_D  # 0.53mm into wall (leaves 1.47mm solid outside)
    gh = BASE_GROOVE_H
    for sx in snap_xs:
        base_cuts.append(snap_prism_x(sx, WALL, gz, gw, gd, gh, direction=-1))
        base_cuts.append(snap_prism_x(sx, OUT_D - WALL, gz, gw, gd, gh, direction=+1))

    base = outer - union_all(base_cuts)

    # 4x corner PCB standoffs + tapered locating pins (Ø2.65 -> Ø2.35 into Ø3.2 M3 holes)
    base_adds = []
    for idx, (hx, hy) in enumerate(holes_k, 1):
        ax, ay = k2a(hx, hy)
        r_post = 2.30 if idx == 3 else 2.50  # Slightly slimmer on H3 to clear J1 shield pad (2.55, 30.12)
        base_adds.append(cyl(ax, ay, FLOOR_T - 0.1, PCB_Z_BOT, r_post, r_post, segs=36))
        base_adds.append(cyl(ax, ay, PCB_Z_BOT - 0.1, PCB_Z_BOT + 2.30, 1.325, 1.15, segs=32))

    # 2x flat-top anti-flex support posts directly under SW1 and SW2 (zero THT pads nearby!)
    for sxk, syk in (sw1_k, sw2_k):
        ax, ay = k2a(sxk, syk)
        base_adds.append(cyl(ax, ay, FLOOR_T - 0.1, PCB_Z_BOT, 2.10, 2.10, segs=32))

    base = union_all([base] + base_adds)

    # ----- LID (modeled right-side-up in assembly coordinates!) -----
    lid_plate = rbox_chamfer(0, 0, OUT_W, OUT_D, LID_Z_BOT, LID_Z_TOP, R_OUT, ch_bot=0.0, ch_top=EDGE_CHAMFER, segs=16)

    # Inner perimeter snap-fit lip (notched cleanly on right side across C8 & J2!)
    lx0, ly0 = WALL + LIP_FIT, WALL + LIP_FIT
    lx1, ly1 = OUT_W - WALL - LIP_FIT, OUT_D - WALL - LIP_FIT
    lip_r_out = max(0.8, R_IN - LIP_FIT)
    lip_r_in = max(0.4, lip_r_out - LIP_T)
    lip_outer = rbox(lx0, ly0, lx1, ly1, LID_Z_BOT - LIP_H, LID_Z_BOT + 0.2, lip_r_out, segs=14)
    lip_inner = rbox(lx0 + LIP_T, ly0 + LIP_T, lx1 - LIP_T, ly1 - LIP_T, LID_Z_BOT - LIP_H - 0.5, LID_Z_BOT + 0.5, lip_r_in, segs=12)
    lip = lip_outer - lip_inner
    # Interrupt right-wall lip across yk ∈ [6.8, 30.8] to clear C8 (yk=8..15.8) and J2 (v2.6 KF301 yk=19.3..30.0 & v2.5 KF350)
    lip = lip - box_k(61.5, 6.8, LID_Z_BOT - LIP_H - 0.5, 65.5, 30.8, LID_Z_BOT + 0.1)

    lid_adds = [lid_plate, lip]

    # 4x chamfered snap-fit locking nubs on front & back of lid lip
    for sx in snap_xs:
        lid_adds.append(snap_prism_x(sx, ly0, gz, SNAP_W, SNAP_PROTRUDE, SNAP_H, direction=-1))
        lid_adds.append(snap_prism_x(sx, ly1, gz, SNAP_W, SNAP_PROTRUDE, SNAP_H, direction=+1))

    # 4x hollow-tipped corner hold-down pillars (sleeve over base locating pins, clamp PCB down)
    lid_cuts = []
    for idx, (hx, hy) in enumerate(holes_k, 1):
        ax, ay = k2a(hx, hy)
        r_pil = 2.40
        z_pil_bot = PCB_Z_TOP + 0.12  # 0.12mm nominal kiss-fit above PCB top
        lid_adds.append(cyl(ax, ay, z_pil_bot, LID_Z_BOT + 0.2, r_pil, r_pil, segs=36))
        # Blind bore for base locating pin tip (Ø2.65 max -> Ø3.25 bore, 2.2mm deep)
        lid_cuts.append(cyl(ax, ay, z_pil_bot - 0.2, z_pil_bot + 2.2, 1.62, 1.62, segs=32))

    # OLED viewing window + internal recessed light-shroud collar + outer 45-deg bevel
    win_xk0 = j3_xk - OLED_WIN_W / 2.0
    win_xk1 = j3_xk + OLED_WIN_W / 2.0
    win_yk0 = OLED_GLASS_TOP_FROM_TOP + OLED_WIN_TOP_FROM_GLASS
    win_yk1 = win_yk0 + OLED_WIN_H
    z_col_bot = OLED_GLASS_Z_TOP + OLED_COLLAR_GAP  # 14.35 (0.40mm above glass)
    collar = (
        box_k(win_xk0 - OLED_COLLAR_WALL, win_yk0 - OLED_COLLAR_WALL, z_col_bot,
              win_xk1 + OLED_COLLAR_WALL, win_yk1 + OLED_COLLAR_WALL, LID_Z_BOT + 0.2)
        - box_k(win_xk0, win_yk0, z_col_bot - 0.5, win_xk1, win_yk1, LID_Z_BOT + 0.5)
    )
    lid_adds.append(collar)

    # Through window cut
    lid_cuts.append(box_k(win_xk0, win_yk0, LID_Z_BOT - 1.0, win_xk1, win_yk1, LID_Z_TOP + 1.0))
    # Outer 45-deg viewing chamfer (printed smoothly on build plate)
    ch = OLED_WIN_CHAMFER
    b_in = box_k(win_xk0, win_yk0, LID_Z_TOP - ch - 0.02, win_xk1, win_yk1, LID_Z_TOP - ch)
    b_out = box_k(win_xk0 - ch, win_yk0 - ch, LID_Z_TOP - 0.01, win_xk1 + ch, win_yk1 + ch, LID_Z_TOP + 0.30)
    lid_cuts.append(hull_boxes(b_in, b_out))

    # Shallow ceiling relief pocket over J3 header pin tips (clears up to 11.10mm above PCB top)
    j3_pkt_z = LID_Z_BOT + 0.70  # leaves 1.10mm solid roof
    j3_pkt = (29.80, 1.80, 42.20, 5.30)
    lid_cuts.append(box_k(j3_pkt[0], j3_pkt[1], LID_Z_BOT - 0.2, j3_pkt[2], j3_pkt[3], j3_pkt_z))

    # Shallow ceiling relief pocket over J2 KF301-5.0-2P (10.0mm tall -> clears up to 10.95mm incl. backed-out screws)
    j2_pkt_z = LID_Z_BOT + 0.55  # leaves 1.25mm solid roof (0.85mm under COIL engraving)
    lid_cuts.append(box_k(55.80, 19.00, LID_Z_BOT - 0.2, 64.00, 30.40, j2_pkt_z))

    # LED1 & LED2 round peepholes (Ø1.8mm) with internal light-baffle tubes (Ø2.8mm OD, 4.0mm drop)
    for lxk, lyk in (led1_k, led2_k):
        ax, ay = k2a(lxk, lyk)
        lid_adds.append(cyl(ax, ay, LID_Z_BOT - 4.0, LID_Z_BOT + 0.2, 1.40, 1.40, segs=28))
        lid_cuts.append(cyl(ax, ay, LID_Z_BOT - 4.5, LID_Z_TOP + 0.5, 0.90, 0.90, segs=28))

    # 2x Horizontal U-slot flexure tongues + offset-foot plungers (SW1 left-hinged, SW2 right-hinged)
    shaft_yk0 = OLED_YK_BOT + PLUNGER_SHAFT_CLEAR_Y  # 31.20 (1.18mm clear of OLED PCB!)
    shaft_yk1 = shaft_yk0 + PLUNGER_SHAFT_T          # 33.40
    tongue_yc = 0.5 * (shaft_yk0 + shaft_yk1)        # 32.30
    tongue_yk0 = tongue_yc - TONGUE_W / 2.0          # 30.70
    tongue_yk1 = tongue_yc + TONGUE_W / 2.0          # 33.90
    slot_yk0 = tongue_yk0 - SLOT_W                   # 30.00
    slot_yk1 = tongue_yk1 + SLOT_W                   # 34.60

    z_foot_bot = PCB_Z_TOP + SW_ACT_H + PLUNGER_REST_GAP  # 8.40 (0.25mm above actuator 8.15)
    z_foot_top = z_foot_bot + 0.60                        # 9.00
    z_slope_top = z_foot_top + 1.50                       # 10.50 (0.65mm below OLED PCB bot 11.15!)

    plunger_meta = []
    for name, (swx, swy), hinge_dir in [("QR", sw1_k, -1), ("RST", sw2_k, +1)]:
        # hinge_dir = -1 means hinge is to the LEFT (-X), free tip to the RIGHT (+X)
        x_hinge = swx + hinge_dir * TONGUE_ARM_LEN
        x_tip = swx - hinge_dir * 2.10
        x_boss_edge = swx + hinge_dir * 2.00  # Full 1.8mm thickness on [x_boss_edge..x_tip]

        # Longitudinal U-slot sides
        sx0, sx1 = min(x_hinge, x_tip), max(x_hinge, x_tip)
        lid_cuts.append(box_k(sx0, slot_yk0, LID_Z_BOT - 0.5, sx1, tongue_yk0, LID_Z_TOP + 0.5))
        lid_cuts.append(box_k(sx0, tongue_yk1, LID_Z_BOT - 0.5, sx1, slot_yk1, LID_Z_TOP + 0.5))
        # End slot past free tip (full span slot_yk0..slot_yk1)
        if hinge_dir == -1:
            lid_cuts.append(box_k(x_tip, slot_yk0, LID_Z_BOT - 0.5, x_tip + SLOT_W, slot_yk1, LID_Z_TOP + 0.5))
        else:
            lid_cuts.append(box_k(x_tip - SLOT_W, slot_yk0, LID_Z_BOT - 0.5, x_tip, slot_yk1, LID_Z_TOP + 0.5))
        # Small rounded stress-relief holes at hinge slot roots
        for ryk in (0.5 * (slot_yk0 + tongue_yk0), 0.5 * (tongue_yk1 + slot_yk1)):
            rax, ray = k2a(x_hinge, ryk)
            lid_cuts.append(cyl(rax, ray, LID_Z_BOT - 0.5, LID_Z_TOP + 0.5, SLOT_W / 2.0, SLOT_W / 2.0, segs=16))

        # Underside relief thinning the flexible arm to TONGUE_T (0.80mm), leaving outer top face flush
        ax0, ax1 = min(x_hinge, x_boss_edge), max(x_hinge, x_boss_edge)
        lid_cuts.append(box_k(ax0, tongue_yk0 - 0.1, LID_Z_BOT - 0.2, ax1, tongue_yk1 + 0.1, LID_Z_TOP - TONGUE_T))

        # Plunger post (pre-offset slightly away from hinge to counter tiny arc shift when depressed)
        px = swx - hinge_dir * PLUNGER_PREOFFSET_X
        foot_yk0 = swy - PLUNGER_FOOT_T / 2.0  # 30.40
        foot_yk1 = swy + PLUNGER_FOOT_T / 2.0  # 32.80

        shaft = box_k(px - PLUNGER_SHAFT_W / 2.0, shaft_yk0, z_slope_top,
                      px + PLUNGER_SHAFT_W / 2.0, shaft_yk1, LID_Z_BOT + 0.2)
        slope = hull_boxes(
            box_k(px - PLUNGER_FOOT_W / 2.0, foot_yk0, z_foot_top,
                  px + PLUNGER_FOOT_W / 2.0, foot_yk1, z_foot_top + 0.02),
            box_k(px - PLUNGER_SHAFT_W / 2.0, shaft_yk0, z_slope_top - 0.02,
                  px + PLUNGER_SHAFT_W / 2.0, shaft_yk1, z_slope_top + 0.02),
        )
        foot = box_k(px - PLUNGER_FOOT_W / 2.0, foot_yk0, z_foot_bot,
                     px + PLUNGER_FOOT_W / 2.0, foot_yk1, z_foot_top + 0.02)
        lid_adds.extend([shaft, slope, foot])

        # Subtle tactile square dimple on top of press target (0.40mm deep, stays inside thick boss)
        lid_cuts.append(box_k(swx - 0.70, tongue_yc - 0.70, LID_Z_TOP - 0.40,
                              swx + 0.70, tongue_yc + 0.70, LID_Z_TOP + 0.20))

        plunger_meta.append({
            "name": name, "sw": (swx, swy), "hinge_x": x_hinge, "tip_x": x_tip,
            "boss_edge_x": x_boss_edge, "hinge_dir": hinge_dir, "px": px,
            "shaft_yk": (shaft_yk0, shaft_yk1), "foot_yk": (foot_yk0, foot_yk1),
            "tongue_yk": (tongue_yk0, tongue_yk1), "slot_yk": (slot_yk0, slot_yk1),
        })

    # Subtle fingernail pry notch on back outer seam (X centered, Y = OUT_D)
    lid_cuts.append(snap_prism_x(OUT_W / 2.0, OUT_D, LID_Z_BOT, 7.0, 0.90, 1.40, direction=-1))

    # Crisp 0.40mm deep engraved top labels (build-plate face, >=0.45mm stroke for 0.4mm nozzle)
    engr_rects = []
    engr_rects.extend(text_rects_kicad("SOLARI", 13.0, 11.8, pix=0.45))
    engr_rects.extend(text_rects_kicad("V2.6", 13.0, 16.8, pix=0.45))
    engr_rects.extend(text_rects_kicad("USB", 10.6, j1_k[1], pix=0.45))
    engr_rects.extend(text_rects_kicad("COIL", 56.8, j2_yk, pix=0.45))
    engr_rects.extend(text_rects_kicad("QR", sw1_k[0], 25.8, pix=0.46))
    engr_rects.extend(text_rects_kicad("RST", sw2_k[0], 25.8, pix=0.46))
    pad = 0.025  # Slightly overlap diagonal pixel corners so slicers see zero pinch/non-manifold edges
    for rx0, ry0, rx1, ry1 in engr_rects:
        lid_cuts.append(box_k(rx0 - pad, ry0 - pad, LID_Z_TOP - 0.40, rx1 + pad, ry1 + pad, LID_Z_TOP + 0.20))

    lid = union_all(lid_adds) - union_all(lid_cuts)

    # ----- 3D PCB & COMPONENT COLLISION ENVELOPES -----
    pcb_solid = rbox(OX, OY, OX + BOARD_W, OY + BOARD_H, PCB_Z_BOT, PCB_Z_TOP, BOARD_R, segs=12)
    for hx, hy in holes_k:
        ax, ay = k2a(hx, hy)
        pcb_solid = pcb_solid - cyl(ax, ay, PCB_Z_BOT - 0.5, PCB_Z_TOP + 0.5, 1.60, 1.60, segs=32)

    comps = {
        "U1_WROOM02": box_k(7.80, 0.10, PCB_Z_TOP, 25.80, 20.10, PCB_Z_TOP + 3.20),
        "J1_USBC":    box_k(-0.30, 21.10, PCB_Z_TOP, 7.25, 30.50, PCB_Z_TOP + 3.26),
        "J1_PLUG":    rslot_x(-8.0, 0.0, y_usb, z_usb, 12.6, 6.8, 2.2, segs=10),
        "J2_KF301":   box_k(56.20, 19.29, PCB_Z_TOP, 64.00, 30.00, PCB_Z_TOP + 10.00),
        "J2_KF350":   box_k(56.68, 20.48, PCB_Z_TOP, 63.92, 28.42, PCB_Z_TOP + 8.80),
        "J3_PINS":    box_k(30.90, 2.50, PCB_Z_TOP, 41.10, 5.10, PCB_Z_TOP + 9.60),  # 8.54mm pin + ~1mm solder
        "OLED_PCB":   box_k(j3_xk - OLED_PCB_W / 2, OLED_YK_TOP, OLED_PCB_Z_BOT,
                            j3_xk + OLED_PCB_W / 2, OLED_YK_BOT, OLED_PCB_Z_TOP),
        "OLED_GLASS": box_k(j3_xk - OLED_GLASS_W / 2, OLED_GLASS_TOP_FROM_TOP, OLED_PCB_Z_TOP,
                            j3_xk + OLED_GLASS_W / 2, OLED_GLASS_TOP_FROM_TOP + OLED_GLASS_H, OLED_GLASS_Z_TOP),
        "L1_6045":    box_k(45.70, 5.00, PCB_Z_TOP, 51.90, 11.20, PCB_Z_TOP + 4.50),
        "C8_100uF":   box_k(55.99, 7.99, PCB_Z_TOP, 62.81, 15.84, PCB_Z_TOP + 7.70),
        "SW1_BODY":   box_k(sw1_k[0] - 2.55, sw1_k[1] - 2.55, PCB_Z_TOP, sw1_k[0] + 2.55, sw1_k[1] + 2.55, PCB_Z_TOP + 1.15),
        "SW1_ACT":    cyl(*k2a(*sw1_k), PCB_Z_TOP, PCB_Z_TOP + SW_ACT_H, SW_ACT_D / 2, SW_ACT_D / 2, segs=24),
        "SW2_BODY":   box_k(sw2_k[0] - 2.55, sw2_k[1] - 2.55, PCB_Z_TOP, sw2_k[0] + 2.55, sw2_k[1] + 2.55, PCB_Z_TOP + 1.15),
        "SW2_ACT":    cyl(*k2a(*sw2_k), PCB_Z_TOP, PCB_Z_TOP + SW_ACT_H, SW_ACT_D / 2, SW_ACT_D / 2, segs=24),
        "SW3_12_24":  box_k(49.55, 31.68, PCB_Z_TOP, 56.45, 36.03, PCB_Z_TOP + 1.40),
        "U2_LDO":     box_k(13.20, 27.60, PCB_Z_TOP, 20.20, 35.00, PCB_Z_TOP + 1.80),
        "U4_DRV":     box_k(46.00, 20.60, PCB_Z_TOP, 52.00, 26.60, PCB_Z_TOP + 1.75),
    }

    meta = {
        "holes_k": holes_k, "sw1_k": sw1_k, "sw2_k": sw2_k,
        "led1_k": led1_k, "led2_k": led2_k, "j1_k": j1_k, "j2_yk": j2_yk,
        "j3_xk": j3_xk, "j3_yk": j3_yk, "j3_pkt": j3_pkt, "snap_xs": snap_xs,
        "win_k": (win_xk0, win_yk0, win_xk1, win_yk1), "z_col_bot": z_col_bot,
        "z_foot_bot": z_foot_bot, "z_foot_top": z_foot_top, "z_slope_top": z_slope_top,
        "plungers": plunger_meta, "engr_rects": engr_rects,
        "y_usb": y_usb, "z_usb": z_usb, "y_j2": y_j2, "z_j2": (z_j2_bot, z_j2_top),
        "tht_pads": tht_pads,
    }
    return base, lid, pcb_solid, comps, meta


# ============================================================================
# 5. EXPORT STL & STRICT MANIFOLD / COLLISION VERIFICATION
# ============================================================================
def write_binary_stl(manifold, path, header="Solari AutoPilot v2.5 Case"):
    mesh = manifold.to_mesh()
    verts = np.asarray(mesh.vert_properties[:, :3], dtype=np.float32)
    tris = np.asarray(mesh.tri_verts, dtype=np.int32)
    v0, v1, v2 = verts[tris[:, 0]], verts[tris[:, 1]], verts[tris[:, 2]]
    normals = np.cross(v1 - v0, v2 - v0)
    lens = np.linalg.norm(normals, axis=1, keepdims=True)
    lens[lens == 0] = 1.0
    normals = (normals / lens).astype(np.float32)

    rec = np.zeros(len(tris), dtype=[
        ("n", "<3f4"), ("v0", "<3f4"), ("v1", "<3f4"), ("v2", "<3f4"), ("attr", "<u2")
    ])
    rec["n"] = normals
    rec["v0"] = v0
    rec["v1"] = v1
    rec["v2"] = v2

    with open(path, "wb") as f:
        f.write(header.encode("ascii")[:80].ljust(80, b"\x00"))
        f.write(struct.pack("<I", len(tris)))
        f.write(rec.tobytes())
    return len(tris), len(verts)


def verify_manifold_and_collisions(base, lid, pcb, comps, lid_print):
    print("=== MANIFOLD & TOPOLOGY CHECK ===")
    for name, obj in [("base", base), ("lid", lid), ("lid_print", lid_print)]:
        st = obj.status()
        bb = obj.bounding_box()
        dims = (bb[3] - bb[0], bb[4] - bb[1], bb[5] - bb[2])
        print(f"  {name:10s}: status={st}  vol={obj.volume():8.2f} mm3  genus={obj.genus():2d}  "
              f"dims={dims[0]:.2f}x{dims[1]:.2f}x{dims[2]:.2f}  bbox_min=({bb[0]:.3f},{bb[1]:.3f},{bb[2]:.3f})")
        assert st == m3d.Error.NoError, f"{name} is not manifold: {st}"
        assert len(obj.decompose()) == 1, f"{name} has floating parts: {len(obj.decompose())}"
    assert abs(lid.volume() - lid_print.volume()) < 0.05, "lid_print volume mismatch!"
    assert abs(lid_print.bounding_box()[2]) < 1e-3, "lid_print not seated at Z=0!"

    print("\n=== 3D INTERFERENCE / COLLISION CHECK (must all be 0.000 mm3) ===")
    checks = [
        ("base ^ lid (seated)", base ^ lid),
        ("base ^ PCB", base ^ pcb),
        ("lid  ^ PCB", lid ^ pcb),
    ]
    for cname, cobj in comps.items():
        checks.append((f"base ^ {cname}", base ^ cobj))
        checks.append((f"lid  ^ {cname}", lid ^ cobj))
    bad = []
    for label, inter in checks:
        vol = inter.volume()
        if vol > 0.001:
            print(f"  COLLISION! {label:24s}: {vol:.4f} mm3")
            bad.append((label, vol))
    if not bad:
        print(f"  ALL {len(checks)} INTERFERENCE CHECKS PASSED (0.000 mm3 overlap!)")
    else:
        raise AssertionError(f"Found {len(bad)} collisions: {bad}")


# ============================================================================
# 6. INSPECTION DRAWINGS (1:1 OVERLAY, CROSS-SECTIONS, SHADED 3D RENDERS)
# ============================================================================
def render_top_overlay(path, meta):
    S = 20.0  # 20 px/mm
    PAD = 120
    W = int(OUT_W * S + 2 * PAD)
    H = int(OUT_D * S + 2 * PAD)
    img = Image.new("RGB", (W, H), (18, 22, 28))
    d = ImageDraw.Draw(img, "RGBA")

    def pk(xk, yk):
        return (PAD + (OX + xk) * S, PAD + (OY + yk) * S)

    def pa(ax, ay):
        return (PAD + ax * S, PAD + (OUT_D - ay) * S)

    def rect_k(xk0, yk0, xk1, yk1, fill=None, outline=None, width=2):
        x0, y0 = pk(xk0, yk0)
        x1, y1 = pk(xk1, yk1)
        d.rectangle([min(x0, x1), min(y0, y1), max(x0, x1), max(y0, y1)], fill=fill, outline=outline, width=width)

    # Outer & inner case walls
    d.rounded_rectangle([PAD, PAD, PAD + OUT_W * S, PAD + OUT_D * S], radius=R_OUT * S,
                        fill=(36, 42, 52, 255), outline=(210, 220, 235, 255), width=3)
    d.rounded_rectangle([PAD + WALL * S, PAD + WALL * S, PAD + (OUT_W - WALL) * S, PAD + (OUT_D - WALL) * S],
                        radius=R_IN * S, fill=(24, 29, 36, 255), outline=(110, 125, 145, 255), width=2)

    # Lid lip footprint (dashed-look translucent)
    lx0, lx1 = -PCB_CLR + LIP_FIT, BOARD_W + PCB_CLR - LIP_FIT
    ly0, ly1 = -PCB_CLR + LIP_FIT, BOARD_H + PCB_CLR - LIP_FIT
    rect_k(lx0, ly0, lx1, ly0 + LIP_T, fill=(90, 210, 230, 65), outline=(90, 210, 230, 180), width=1)
    rect_k(lx0, ly1 - LIP_T, lx1, ly1, fill=(90, 210, 230, 65), outline=(90, 210, 230, 180), width=1)
    rect_k(lx0, ly0, lx0 + LIP_T, ly1, fill=(90, 210, 230, 65), outline=(90, 210, 230, 180), width=1)
    rect_k(lx1 - LIP_T, ly0, lx1, 6.8, fill=(90, 210, 230, 65), outline=(90, 210, 230, 180), width=1)
    rect_k(lx1 - LIP_T, 30.8, lx1, ly1, fill=(90, 210, 230, 65), outline=(90, 210, 230, 180), width=1)

    # PCB outline
    p0, p1 = pk(0, 0), pk(BOARD_W, BOARD_H)
    d.rounded_rectangle([p0[0], p0[1], p1[0], p1[1]], radius=BOARD_R * S,
                        fill=(120, 28, 32, 160), outline=(245, 110, 110, 255), width=2)

    # Major PCB components
    rect_k(7.80, 0.10, 25.80, 20.10, fill=(130, 138, 150, 110), outline=(190, 200, 215, 200))
    rect_k(-0.30, 21.10, 7.25, 30.50, fill=(180, 190, 205, 140), outline=(240, 245, 255, 230))
    rect_k(56.20, 19.29, 64.00, 30.00, fill=(45, 110, 195, 160), outline=(120, 190, 255, 240))
    rect_k(45.70, 5.00, 51.90, 11.20, fill=(95, 95, 105, 170), outline=(190, 190, 205, 220))
    rect_k(55.99, 7.99, 62.81, 15.84, fill=(160, 165, 175, 150), outline=(225, 230, 240, 230))
    rect_k(49.55, 31.68, 56.45, 36.03, fill=(150, 120, 60, 150), outline=(235, 195, 110, 230))

    # USB-C & J2 wall openings
    j1y = meta["j1_k"][1]
    rect_k(-OX, j1y - 6.7, -PCB_CLR, j1y + 6.7, fill=(255, 190, 60, 110), outline=(255, 210, 90, 255), width=2)
    j2y = meta["j2_yk"]
    rect_k(BOARD_W + PCB_CLR, j2y - 5.8, BOARD_W + OX, j2y + 5.8, fill=(90, 240, 130, 110), outline=(120, 255, 160, 255), width=2)

    # OLED PCB, glass, polarizer, active area
    j3x = meta["j3_xk"]
    rect_k(j3x - OLED_PCB_W / 2, OLED_YK_TOP, j3x + OLED_PCB_W / 2, OLED_YK_BOT,
           fill=(25, 70, 165, 110), outline=(95, 165, 255, 255), width=2)
    rect_k(j3x - OLED_GLASS_W / 2, OLED_GLASS_TOP_FROM_TOP, j3x + OLED_GLASS_W / 2,
           OLED_GLASS_TOP_FROM_TOP + OLED_GLASS_H, fill=(15, 18, 24, 150), outline=(160, 190, 230, 200), width=1)
    aa_y0 = OLED_GLASS_TOP_FROM_TOP + OLED_AA_TOP_FROM_GLASS
    rect_k(j3x - OLED_AA_W / 2, aa_y0, j3x + OLED_AA_W / 2, aa_y0 + 16/64 * OLED_AA_H,
           fill=(255, 215, 50, 165), outline=(255, 230, 100, 255), width=1)
    rect_k(j3x - OLED_AA_W / 2, aa_y0 + 16/64 * OLED_AA_H, j3x + OLED_AA_W / 2, aa_y0 + OLED_AA_H,
           fill=(60, 195, 255, 165), outline=(120, 225, 255, 255), width=1)

    # Lid OLED window + chamfer + collar
    wx0, wy0, wx1, wy1 = meta["win_k"]
    rect_k(wx0 - OLED_COLLAR_WALL, wy0 - OLED_COLLAR_WALL, wx1 + OLED_COLLAR_WALL, wy1 + OLED_COLLAR_WALL,
           outline=(255, 140, 220, 220), width=2)
    rect_k(wx0, wy0, wx1, wy1, outline=(255, 255, 255, 255), width=3)
    rect_k(wx0 - OLED_WIN_CHAMFER, wy0 - OLED_WIN_CHAMFER, wx1 + OLED_WIN_CHAMFER, wy1 + OLED_WIN_CHAMFER,
           outline=(220, 220, 220, 150), width=1)

    # J3 pin tips & relief pocket
    jp = meta["j3_pkt"]
    rect_k(jp[0], jp[1], jp[2], jp[3], fill=(255, 180, 70, 55), outline=(255, 190, 90, 220), width=2)
    for _, px, py in meta["tht_pads"]["J3"]:
        cx, cy = pk(px, py)
        d.ellipse([cx - 0.7 * S, cy - 0.7 * S, cx + 0.7 * S, cy + 0.7 * S], fill=(255, 220, 110, 255))

    # M3 holes & lid hold-down pillars
    for hx, hy in meta["holes_k"]:
        cx, cy = pk(hx, hy)
        d.ellipse([cx - 2.4 * S, cy - 2.4 * S, cx + 2.4 * S, cy + 2.4 * S], outline=(90, 210, 230, 230), width=2)
        d.ellipse([cx - 1.6 * S, cy - 1.6 * S, cx + 1.6 * S, cy + 1.6 * S], fill=(20, 24, 30, 255), outline=(255, 255, 255, 220), width=2)

    # Switches, tongues, shafts, offset feet
    for pm in meta["plungers"]:
        swx, swy = pm["sw"]
        rect_k(swx - 2.55, swy - 2.55, swx + 2.55, swy + 2.55, fill=(210, 210, 215, 150), outline=(255, 255, 255, 230), width=2)
        cx, cy = pk(swx, swy)
        d.ellipse([cx - 1.0 * S, cy - 1.0 * S, cx + 1.0 * S, cy + 1.0 * S], fill=(255, 65, 65, 230), outline=(255, 255, 255, 255), width=2)
        # Tongue
        tx0, tx1 = min(pm["hinge_x"], pm["tip_x"]), max(pm["hinge_x"], pm["tip_x"])
        ty0, ty1 = pm["tongue_yk"]
        rect_k(tx0, ty0, tx1, ty1, fill=(255, 230, 90, 70), outline=(255, 235, 110, 240), width=2)
        # Thin arm
        bx0, bx1 = min(pm["hinge_x"], pm["boss_edge_x"]), max(pm["hinge_x"], pm["boss_edge_x"])
        rect_k(bx0, ty0, bx1, ty1, fill=(255, 145, 50, 75))
        # Plunger shaft (cyan) & offset foot (lime)
        px = pm["px"]
        sy0, sy1 = pm["shaft_yk"]
        fy0, fy1 = pm["foot_yk"]
        rect_k(px - PLUNGER_SHAFT_W / 2, sy0, px + PLUNGER_SHAFT_W / 2, sy1, outline=(80, 235, 255, 255), width=2)
        rect_k(px - PLUNGER_FOOT_W / 2, fy0, px + PLUNGER_FOOT_W / 2, fy1, outline=(110, 255, 120, 255), width=2)

    # LEDs & peepholes
    for lxk, lyk in (meta["led1_k"], meta["led2_k"]):
        cx, cy = pk(lxk, lyk)
        d.ellipse([cx - 1.4 * S, cy - 1.4 * S, cx + 1.4 * S, cy + 1.4 * S], outline=(255, 140, 220, 230), width=2)
        d.ellipse([cx - 0.9 * S, cy - 0.9 * S, cx + 0.9 * S, cy + 0.9 * S], fill=(255, 255, 255, 230))

    # Engraved labels
    for rx0, ry0, rx1, ry1 in meta["engr_rects"]:
        rect_k(rx0, ry0, rx1, ry1, fill=(245, 245, 255, 220))

    # Snap-fit catch markers
    for sx in meta["snap_xs"]:
        for ay in (WALL, OUT_D - WALL):
            px0, py0 = pa(sx - SNAP_W / 2, ay)
            d.rectangle([px0, py0 - 5, px0 + SNAP_W * S, py0 + 5], fill=(90, 255, 220, 220))

    # Title & legend (ASCII-safe for PIL default bitmap font)
    d.text((PAD, 24), f"Solari AutoPilot v2.6 Case - Top-Down 1:1 Overlay ({OUT_W:.1f} x {OUT_D:.1f} x {LID_Z_TOP:.2f} mm)", fill=(245, 248, 255))
    d.text((PAD, 48), "WHITE: OLED window (24.0x13.9) | BLUE: OLED PCB (27.0x27.6, yk=2.42..30.02) | YELLOW/CYAN: Active Area (21.74x10.86)", fill=(185, 205, 230))
    d.text((PAD, 70), "RED DOT: SW1/SW2 D=2.0mm actuator | CYAN BOX: Plunger shaft (yk=31.2..33.6, +1.18mm clear) | LIME BOX: Offset foot (yk=30.2..33.0)", fill=(185, 230, 195))
    d.text((PAD, 92), "ORANGE: 0.8mm flexure arm (L=12mm) | TEAL: Snap-fit lip (notched right over C8/J2) | PINK: OLED collar & LED baffles", fill=(235, 200, 175))
    d.text((PAD, H - 70), "LEFT: USB-C pill (13.4x7.4mm) | RIGHT: J2 COIL (11.6x9.05mm, fits v2.6 KF301 & v2.5 KF350) | SW3 sealed inside | ZERO 3D collisions", fill=(205, 215, 225))
    img.save(path)


def render_sections(path, meta):
    W, H = 1600, 980
    img = Image.new("RGB", (W, H), (18, 22, 28))
    d = ImageDraw.Draw(img, "RGBA")

    # ---- Panel 1 (top-left): Y-Z section through SW1 (xk = 25.70) ----
    ox1, oy1, S1 = 100, 440, 22.0
    def p1(yk, z):
        # KiCad yk left->right (0 = back/top near J3, 37 = front near SW1)
        return (ox1 + (OY + yk) * S1, oy1 - z * S1)
    def r1(yk0, z0, yk1, z1, fill=None, outline=None, w=2):
        a, b = p1(yk0, z1), p1(yk1, z0)
        d.rectangle([a[0], a[1], b[0], b[1]], fill=fill, outline=outline, width=w)

    # Base outline in Y-Z
    r1(-OY, 0, BOARD_H + OY, FLOOR_T, fill=(75, 86, 102, 255), outline=(190, 205, 225, 255))
    r1(-OY, 0, -PCB_CLR, BASE_H, fill=(75, 86, 102, 255), outline=(190, 205, 225, 255))
    r1(BOARD_H + PCB_CLR, 0, BOARD_H + OY, BASE_H, fill=(75, 86, 102, 255), outline=(190, 205, 225, 255))
    # Anti-flex post under SW1
    r1(25.7 * 0 + 31.6 - 2.1, FLOOR_T, 31.6 + 2.1, PCB_Z_BOT, fill=(105, 120, 140, 255), outline=(210, 220, 235, 255))
    # PCB
    r1(0, PCB_Z_BOT, BOARD_W * 0 + BOARD_H, PCB_Z_TOP, fill=(155, 42, 46, 255), outline=(255, 130, 130, 255))
    # U1 & L1 (L1 shown dashed-reference for height 4.5mm)
    r1(0.1, PCB_Z_TOP, 20.1, PCB_Z_TOP + 3.2, fill=(130, 138, 150, 200), outline=(210, 215, 225, 255))
    r1(5.0, PCB_Z_TOP, 11.2, PCB_Z_TOP + 4.5, fill=(110, 110, 120, 80), outline=(200, 200, 215, 180))
    # J3 pin reference
    r1(2.5, PCB_Z_TOP, 5.1, PCB_Z_TOP + 9.6, fill=(240, 195, 70, 120), outline=(255, 220, 110, 220))
    # OLED PCB & glass
    r1(OLED_YK_TOP, OLED_PCB_Z_BOT, OLED_YK_BOT, OLED_PCB_Z_TOP, fill=(35, 88, 195, 255), outline=(120, 180, 255, 255))
    r1(OLED_GLASS_TOP_FROM_TOP, OLED_PCB_Z_TOP, OLED_GLASS_TOP_FROM_TOP + OLED_GLASS_H, OLED_GLASS_Z_TOP,
       fill=(20, 24, 30, 255), outline=(170, 205, 240, 255))
    aa_y0 = OLED_GLASS_TOP_FROM_TOP + OLED_AA_TOP_FROM_GLASS
    r1(aa_y0, OLED_GLASS_Z_TOP - 0.35, aa_y0 + OLED_AA_H, OLED_GLASS_Z_TOP, fill=(75, 215, 255, 255))
    # SW1 body & actuator
    r1(31.6 - 2.55, PCB_Z_TOP, 31.6 + 2.55, PCB_Z_TOP + 1.15, fill=(205, 205, 215, 255), outline=(255, 255, 255, 255))
    r1(31.6 - 1.0, PCB_Z_TOP + 1.15, 31.6 + 1.0, PCB_Z_TOP + SW_ACT_H, fill=(255, 65, 65, 255), outline=(255, 255, 255, 255))
    # Lid top (with OLED window opening, bevel, collar, J3 pocket, U-slots)
    _, wy0, _, wy1 = meta["win_k"]
    r1(-OY, LID_Z_BOT, wy0 - OLED_WIN_CHAMFER, LID_Z_TOP, fill=(55, 130, 165, 255), outline=(150, 225, 255, 255))
    d.polygon([p1(wy0 - OLED_WIN_CHAMFER, LID_Z_TOP), p1(wy0, LID_Z_TOP - OLED_WIN_CHAMFER),
               p1(wy0, LID_Z_BOT), p1(wy0 - OLED_WIN_CHAMFER, LID_Z_BOT)], fill=(55, 130, 165, 255), outline=(150, 225, 255, 255))
    r1(wy1 + OLED_WIN_CHAMFER, LID_Z_BOT, 30.0, LID_Z_TOP, fill=(55, 130, 165, 255), outline=(150, 225, 255, 255))
    d.polygon([p1(wy1 + OLED_WIN_CHAMFER, LID_Z_TOP), p1(wy1, LID_Z_TOP - OLED_WIN_CHAMFER),
               p1(wy1, LID_Z_BOT), p1(wy1 + OLED_WIN_CHAMFER, LID_Z_BOT)], fill=(55, 130, 165, 255), outline=(150, 225, 255, 255))
    # J3 pocket overlay
    r1(1.8, LID_Z_BOT, 5.3, LID_Z_BOT + 0.70, fill=(18, 22, 28, 210), outline=(255, 200, 90, 255))
    # Front rim of lid + lip
    r1(34.7, LID_Z_BOT, BOARD_H + OY, LID_Z_TOP, fill=(55, 130, 165, 255), outline=(150, 225, 255, 255))
    r1(BOARD_H + PCB_CLR - LIP_FIT - LIP_T, LID_Z_BOT - LIP_H, BOARD_H + PCB_CLR - LIP_FIT, LID_Z_BOT,
       fill=(55, 130, 165, 255), outline=(150, 225, 255, 255))
    r1(-PCB_CLR + LIP_FIT, LID_Z_BOT - LIP_H, -PCB_CLR + LIP_FIT + LIP_T, LID_Z_BOT,
       fill=(55, 130, 165, 255), outline=(150, 225, 255, 255))
    # OLED collar
    r1(wy0 - OLED_COLLAR_WALL, meta["z_col_bot"], wy0, LID_Z_BOT, fill=(175, 85, 150, 255), outline=(255, 175, 230, 255))
    r1(wy1, meta["z_col_bot"], wy1 + OLED_COLLAR_WALL, LID_Z_BOT, fill=(175, 85, 150, 255), outline=(255, 175, 230, 255))
    # Tongue boss & offset-foot plunger
    pm0 = meta["plungers"][0]
    ty0, ty1 = pm0["tongue_yk"]
    sy0, sy1 = pm0["shaft_yk"]
    fy0, fy1 = pm0["foot_yk"]
    r1(ty0, LID_Z_BOT, ty1, LID_Z_TOP, fill=(95, 210, 125, 255), outline=(190, 255, 205, 255))
    d.polygon([
        p1(sy0, LID_Z_BOT), p1(sy1, LID_Z_BOT),
        p1(sy1, meta["z_slope_top"]), p1(fy1, meta["z_foot_top"]), p1(fy1, meta["z_foot_bot"]),
        p1(fy0, meta["z_foot_bot"]), p1(fy0, meta["z_foot_top"]), p1(sy0, meta["z_slope_top"]),
    ], fill=(95, 210, 125, 255), outline=(200, 255, 210, 255))

    d.text((ox1, 14), "SECTION A-A: Side Y-Z through SW1 (xk = 25.70 mm)  [Back / J3 on LEFT, Front / SW1 on RIGHT]", fill=(245, 248, 255))
    d.text((ox1, 452), f"OLED PCB ends yk=30.02 | Shaft yk={sy0:.2f}..{sy1:.2f} (+1.18mm clear) | Ramp -> foot yk={fy0:.2f}..{fy1:.2f} | {PLUNGER_REST_GAP:.2f}mm gap above SW1 (1.50mm)", fill=(185, 235, 195))

    # ---- Panel 1b (top-right): ZOOM 3.5x on SW1 plunger + OLED overhang ----
    oxz, oyz, SZ = 1090, 440, 38.0
    def pz(yk, z):
        return (oxz + (yk - 25.5) * SZ, oyz - (z - 4.0) * SZ)
    def rz(yk0, z0, yk1, z1, fill=None, outline=None, w=2):
        a, b = pz(yk0, z1), pz(yk1, z0)
        d.rectangle([a[0], a[1], b[0], b[1]], fill=fill, outline=outline, width=w)
    rz(25.5, PCB_Z_BOT, 37.0, PCB_Z_TOP, fill=(155, 42, 46, 255), outline=(255, 130, 130, 255))
    rz(29.5, 4.0, 33.7, PCB_Z_BOT, fill=(105, 120, 140, 255), outline=(210, 220, 235, 255))
    rz(25.5, OLED_PCB_Z_BOT, OLED_YK_BOT, OLED_PCB_Z_TOP, fill=(35, 88, 195, 255), outline=(120, 180, 255, 255))
    rz(25.5, OLED_PCB_Z_TOP, 25.8, OLED_GLASS_Z_TOP, fill=(25, 30, 38, 255), outline=(170, 205, 240, 255))
    rz(29.05, PCB_Z_TOP, 34.15, PCB_Z_TOP + 1.15, fill=(205, 205, 215, 255), outline=(255, 255, 255, 255))
    rz(30.6, PCB_Z_TOP + 1.15, 32.6, PCB_Z_TOP + SW_ACT_H, fill=(255, 65, 65, 255), outline=(255, 255, 255, 255))
    d.polygon([
        pz(sy0, 14.5), pz(sy1, 14.5),
        pz(sy1, meta["z_slope_top"]), pz(fy1, meta["z_foot_top"]), pz(fy1, meta["z_foot_bot"]),
        pz(fy0, meta["z_foot_bot"]), pz(fy0, meta["z_foot_top"]), pz(sy0, meta["z_slope_top"]),
    ], fill=(95, 210, 125, 235), outline=(200, 255, 210, 255))
    d.text((oxz, 14), "ZOOM: Plunger foot vs OLED & SW1", fill=(245, 248, 255))
    d.text((oxz + 8, 210), "OLED PCB\nZ=4.5..5.65\nyk<=30.02", fill=(160, 205, 255))
    d.text((oxz + 255, 140), "Shaft\n+1.18mm\nclearance", fill=(190, 255, 205))
    d.text((oxz + 280, 285), f"{PLUNGER_REST_GAP:.2f}mm gap\nSW1 act D=2", fill=(255, 160, 160))

    # ---- Panel 2 (bottom): X-Z section through SW1/SW2/LEDs (yk = 31.60) ----
    ox2, oy2, S2 = 100, 910, 20.0
    def p2(xk, z):
        return (ox2 + (OX + xk) * S2, oy2 - z * S2)
    def r2(xk0, z0, xk1, z1, fill=None, outline=None, w=2):
        a, b = p2(xk0, z1), p2(xk1, z0)
        d.rectangle([a[0], a[1], b[0], b[1]], fill=fill, outline=outline, width=w)

    r2(-OX, 0, BOARD_W + OX, FLOOR_T, fill=(75, 86, 102, 255), outline=(190, 205, 225, 255))
    r2(-OX, 0, -PCB_CLR, BASE_H, fill=(75, 86, 102, 255), outline=(190, 205, 225, 255))
    r2(BOARD_W + PCB_CLR, 0, BOARD_W + OX, BASE_H, fill=(75, 86, 102, 255), outline=(190, 205, 225, 255))
    # USB-C (left) & J2 (right) projected references
    r2(-OX, meta["z_usb"] - 3.7, -PCB_CLR, meta["z_usb"] + 3.7, fill=(255, 195, 70, 90), outline=(255, 210, 95, 230))
    r2(BOARD_W + PCB_CLR, meta["z_j2"][0], BOARD_W + OX, meta["z_j2"][1], fill=(95, 240, 130, 90), outline=(120, 255, 155, 230))
    r2(56.68, PCB_Z_TOP, 63.92, PCB_Z_TOP + 8.80, fill=(45, 145, 75, 90), outline=(120, 235, 150, 180))
    r2(-0.30, PCB_Z_TOP, 7.25, PCB_Z_TOP + 3.26, fill=(180, 190, 205, 120), outline=(240, 245, 255, 200))
    # PCB
    r2(0, PCB_Z_BOT, BOARD_W, PCB_Z_TOP, fill=(155, 42, 46, 255), outline=(255, 130, 130, 255))
    # Corner standoffs & hold-down pillars (H3/H4 projected)
    for hx in (3.5, 60.5):
        r2(hx - 2.4, FLOOR_T, hx + 2.4, PCB_Z_BOT, fill=(105, 120, 140, 180), outline=(210, 220, 235, 220))
        r2(hx - 1.25, PCB_Z_BOT, hx + 1.25, PCB_Z_BOT + 2.3, fill=(125, 140, 160, 220))
        r2(hx - 2.4, PCB_Z_TOP + 0.12, hx + 2.4, LID_Z_BOT, fill=(55, 130, 165, 160), outline=(150, 225, 255, 220))
    # Solid lid sections
    r2(-OX, LID_Z_BOT, 13.7, LID_Z_TOP, fill=(55, 130, 165, 255), outline=(150, 225, 255, 255))
    r2(28.4, LID_Z_BOT, 38.6, LID_Z_TOP, fill=(55, 130, 165, 255), outline=(150, 225, 255, 255))
    r2(53.3, LID_Z_BOT, BOARD_W + OX, LID_Z_TOP, fill=(55, 130, 165, 255), outline=(150, 225, 255, 255))
    # LED baffle tubes
    for lxk, _ in (meta["led1_k"], meta["led2_k"]):
        r2(lxk - 1.4, LID_Z_BOT - 4.0, lxk + 1.4, LID_Z_BOT, fill=(175, 85, 150, 255), outline=(255, 175, 230, 255))
        r2(lxk - 0.9, LID_Z_BOT - 4.0, lxk + 0.9, LID_Z_TOP, fill=(255, 255, 200, 180))
    # Flexure tongues & plungers & anti-flex posts
    for pm in meta["plungers"]:
        swx = pm["sw"][0]
        ax0, ax1 = min(pm["hinge_x"], pm["boss_edge_x"]), max(pm["hinge_x"], pm["boss_edge_x"])
        bx0, bx1 = min(pm["boss_edge_x"], pm["tip_x"]), max(pm["boss_edge_x"], pm["tip_x"])
        r2(ax0, LID_Z_TOP - TONGUE_T, ax1, LID_Z_TOP, fill=(255, 165, 65, 255), outline=(255, 220, 140, 255))
        r2(bx0, LID_Z_BOT, bx1, LID_Z_TOP, fill=(95, 210, 125, 255), outline=(190, 255, 205, 255))
        px = pm["px"]
        r2(px - PLUNGER_SHAFT_W / 2, meta["z_slope_top"], px + PLUNGER_SHAFT_W / 2, LID_Z_BOT,
           fill=(95, 210, 125, 255), outline=(190, 255, 205, 255))
        r2(px - PLUNGER_FOOT_W / 2, meta["z_foot_bot"], px + PLUNGER_FOOT_W / 2, meta["z_slope_top"],
           fill=(95, 210, 125, 255), outline=(190, 255, 205, 255))
        r2(swx - 2.55, PCB_Z_TOP, swx + 2.55, PCB_Z_TOP + 1.15, fill=(205, 205, 215, 255))
        r2(swx - 1.0, PCB_Z_TOP + 1.15, swx + 1.0, PCB_Z_TOP + SW_ACT_H, fill=(255, 65, 65, 255))
        r2(swx - 2.1, FLOOR_T, swx + 2.1, PCB_Z_BOT, fill=(105, 120, 140, 255), outline=(210, 220, 235, 255))

    d.text((ox2, 495), "SECTION B-B: Front X-Z through SW1 (QR) & SW2 (RST) (yk = 31.60 mm)  [with projected USB-C, J2, LED baffles & H3/H4 pillars]", fill=(245, 248, 255))
    d.text((ox2, 930), "ORANGE: 0.80mm x 10.0mm flexure arms (~40gf) | GREEN: Thick boss + plunger (pre-offset 0.20mm) | GREY POSTS: Anti-flex supports under SW1 & SW2", fill=(235, 215, 175))
    img.save(path)


def rasterize_manifold(manifold, w=680, h=460, az_deg=-38, el_deg=32, base_col=(72, 148, 188)):
    """Fast pure-NumPy z-buffered flat-shaded 3D orthographic render of a Manifold."""
    mesh = manifold.to_mesh()
    V = np.asarray(mesh.vert_properties[:, :3], dtype=np.float64)
    F = np.asarray(mesh.tri_verts, dtype=np.int32)
    ctr = 0.5 * (V.min(axis=0) + V.max(axis=0))
    V = V - ctr

    az, el = math.radians(az_deg), math.radians(el_deg)
    Rz = np.array([[math.cos(az), -math.sin(az), 0], [math.sin(az), math.cos(az), 0], [0, 0, 1]])
    Rx = np.array([[1, 0, 0], [0, math.sin(el), math.cos(el)], [0, -math.cos(el), math.sin(el)]])
    # Better standard look-from-(az, el) camera matrix
    cam = np.array([math.cos(el) * math.cos(az), math.cos(el) * math.sin(az), math.sin(el)])
    up = np.array([0.0, 0.0, 1.0])
    right = np.cross(up, cam); right /= np.linalg.norm(right)
    true_up = np.cross(cam, right)
    R = np.vstack([right, true_up, cam])  # +Z toward camera
    Vr = V @ R.T

    span = max(float(np.ptp(Vr[:, 0])) / (w * 0.86), float(np.ptp(Vr[:, 1])) / (h * 0.84))
    sx = w * 0.5 + Vr[:, 0] / span
    sy = h * 0.5 - Vr[:, 1] / span
    sz = Vr[:, 2]

    t0, t1, t2 = F[:, 0], F[:, 1], F[:, 2]
    p0, p1, p2 = Vr[t0], Vr[t1], Vr[t2]
    n = np.cross(p1 - p0, p2 - p0)
    # Backface cull in camera space (n_z > 0)
    keep = n[:, 2] > 1e-9
    t0, t1, t2, n = t0[keep], t1[keep], t2[keep], n[keep]
    n = n / np.linalg.norm(n, axis=1, keepdims=True)

    # Two-light studio shading
    l1 = np.array([0.45, 0.55, 0.70]); l1 /= np.linalg.norm(l1)
    l2 = np.array([-0.60, -0.25, 0.45]); l2 /= np.linalg.norm(l2)
    lum = 0.24 + 0.62 * np.clip(n @ l1, 0, 1) + 0.18 * np.clip(n @ l2, 0, 1)

    img = np.full((h, w, 3), [22, 26, 33], dtype=np.uint8)
    zbuf = np.full((h, w), -1e9, dtype=np.float64)

    x0, y0, z0 = sx[t0], sy[t0], sz[t0]
    x1, y1, z1 = sx[t1], sy[t1], sz[t1]
    x2, y2, z2 = sx[t2], sy[t2], sz[t2]
    denom = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2)
    bc = np.array(base_col, dtype=np.float64)

    for i in range(len(t0)):
        den = denom[i]
        if abs(den) < 1e-6:
            continue
        minx = max(0, int(math.floor(min(x0[i], x1[i], x2[i]))))
        maxx = min(w - 1, int(math.ceil(max(x0[i], x1[i], x2[i]))))
        miny = max(0, int(math.floor(min(y0[i], y1[i], y2[i]))))
        maxy = min(h - 1, int(math.ceil(max(y0[i], y1[i], y2[i]))))
        if minx > maxx or miny > maxy:
            continue
        xs = np.arange(minx, maxx + 1, dtype=np.float64)[None, :] + 0.5
        ys = np.arange(miny, maxy + 1, dtype=np.float64)[:, None] + 0.5
        w0 = ((y1[i] - y2[i]) * (xs - x2[i]) + (x2[i] - x1[i]) * (ys - y2[i])) / den
        w1 = ((y2[i] - y0[i]) * (xs - x2[i]) + (x0[i] - x2[i]) * (ys - y2[i])) / den
        w2 = 1.0 - w0 - w1
        mask = (w0 >= -1e-4) & (w1 >= -1e-4) & (w2 >= -1e-4)
        if not mask.any():
            continue
        zz = w0 * z0[i] + w1 * z1[i] + w2 * z2[i]
        sub_z = zbuf[miny:maxy + 1, minx:maxx + 1]
        upd = mask & (zz > sub_z)
        if upd.any():
            sub_z[upd] = zz[upd]
            col = np.clip(bc * lum[i], 0, 255).astype(np.uint8)
            img[miny:maxy + 1, minx:maxx + 1][upd] = col
    return Image.fromarray(img)


def render_3d_sheet(path, base, lid, lid_print):
    # 2x2 grid: base (steep front-left), base (steep front-right), lid (top face), lid_print (underside / plungers)
    p_bl = rasterize_manifold(base, 680, 440, az_deg=-132, el_deg=54, base_col=(110, 128, 148))
    p_br = rasterize_manifold(base, 680, 440, az_deg=-46, el_deg=54, base_col=(110, 128, 148))
    p_lt = rasterize_manifold(lid, 680, 440, az_deg=-68, el_deg=52, base_col=(68, 152, 192))
    p_lu = rasterize_manifold(lid_print, 680, 440, az_deg=-42, el_deg=40, base_col=(86, 178, 132))

    sheet = Image.new("RGB", (1380, 920), (14, 17, 22))
    sheet.paste(p_bl, (10, 30))
    sheet.paste(p_br, (690, 30))
    sheet.paste(p_lt, (10, 470))
    sheet.paste(p_lu, (690, 470))
    d = ImageDraw.Draw(sheet)
    d.text((22, 8), "BASE - USB-C side (print orientation, 4 corner pins + 2 anti-flex posts)", fill=(235, 240, 248))
    d.text((702, 8), "BASE - J2 COIL side (0 supports, snap-fit grooves inside)", fill=(235, 240, 248))
    d.text((22, 448), "LID - Outer top face (chamfered OLED window, flexure tongues, 0.45mm labels)", fill=(235, 240, 248))
    d.text((702, 448), "LID - Upside-down PRINT orientation (offset plungers, collar, notched lip)", fill=(235, 240, 248))
    sheet.save(path)


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    anchors, tht_pads = parse_kicad_anchors(KICAD_PCB)
    print(f"Loaded exact PCB anchors from {os.path.relpath(KICAD_PCB, OUT_DIR)}")
    print(f"Outer envelope: {OUT_W:.2f} x {OUT_D:.2f} x {LID_Z_TOP:.2f} mm")
    print(f"OLED PCB: X=[{36.01 - OLED_PCB_W/2:.2f}, {36.01 + OLED_PCB_W/2:.2f}] Yk=[{OLED_YK_TOP:.2f}, {OLED_YK_BOT:.2f}]")
    print(f"OLED glass top above PCB top: {OLED_GLASS_Z_FROM_PCB:.2f} mm (Z={OLED_GLASS_Z_TOP:.2f} mm)")

    base, lid, pcb, comps, meta = build_all(anchors, tht_pads)

    # Rotate lid 180 deg around X axis (rigid rotation, det=+1, NO mirror!) so flat top face sits at Z=0
    lid_print = lid.rotate([180.0, 0.0, 0.0]).translate([0.0, OUT_D, LID_Z_TOP])

    verify_manifold_and_collisions(base, lid, pcb, comps, lid_print)

    base_stl = os.path.join(OUT_DIR, "solari_v25_base.stl")
    lid_stl = os.path.join(OUT_DIR, "solari_v25_lid.stl")
    tb, vb = write_binary_stl(base, base_stl, "Solari AutoPilot v2.5 Case - Base (68.9x41.9x17.05mm)")
    tl, vl = write_binary_stl(lid_print, lid_stl, "Solari AutoPilot v2.5 Case - Lid Print Orientation")
    print(f"\nWrote {os.path.basename(base_stl)}: {tb} tris, {vb} verts")
    print(f"Wrote {os.path.basename(lid_stl)}:  {tl} tris, {vl} verts")

    # Render inspection images
    ov_png = os.path.join(OUT_DIR, "preview_overlay_top.png")
    sec_png = os.path.join(OUT_DIR, "preview_sections.png")
    r3d_png = os.path.join(OUT_DIR, "preview_3d.png")
    render_top_overlay(ov_png, meta)
    render_sections(sec_png, meta)
    render_3d_sheet(r3d_png, base, lid, lid_print)
    print(f"Wrote previews: {os.path.basename(ov_png)}, {os.path.basename(sec_png)}, {os.path.basename(r3d_png)}")


if __name__ == "__main__":
    main()
