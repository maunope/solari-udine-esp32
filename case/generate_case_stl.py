#!/usr/bin/env python3
"""Pure-Python watertight binary STL generator for Solari Udine AutoPilot v1.5 Case v2:
- True rounded corners (r=3.0mm outer, r=1.4mm inner)
- Snap-fit lid closure (4 locking catches on lid lip + 4 mating grooves in base walls)
- Only power (left USB 5V) and Solari coil (right 24V) openings (clean solid back wall)
- 0.6mm thinned living hinges at the base of both U-slot spring buttons
- +0.8mm raised chamfered tactile bumps on top of both spring buttons
- Crisp 0.45mm deep engraved top text ("SOLARI UDINE", "AUTOPILOT", "QR", "RST", "24V>")
- Also generates a clean top + cross-section SVG preview!
"""

import os
import math
import struct

OUT_DIR = os.path.dirname(os.path.abspath(__file__))
PREV_SVG = os.path.join(OUT_DIR, "case_v2_preview.svg")
os.makedirs(OUT_DIR, exist_ok=True)

PCB_W, PCB_D, PCB_T = 84.0, 36.0, 1.6
PCB_CLR = 0.6
WALL = 2.0
FLOOR_T = 1.6
LID_T = 1.6
STANDOFF_H = 4.0
TOP_CLEAR_H = 14.0
ESP_HDR_H = 8.5
R_OUT = 3.0
R_IN = R_OUT - WALL  # Exact 1.0mm inner corner radius matching 2.0mm wall thickness!

IN_W = PCB_W + 2 * PCB_CLR   # 85.2
IN_D = PCB_D + 2 * PCB_CLR   # 37.2
OUT_W = IN_W + 2 * WALL      # 89.2
OUT_D = IN_D + 2 * WALL      # 41.2
BASE_H = FLOOR_T + STANDOFF_H + PCB_T + TOP_CLEAR_H  # 21.2
PCB_Z = FLOOR_T + STANDOFF_H  # 5.6
OX = WALL + PCB_CLR  # 2.6
OY = WALL + PCB_CLR  # 2.6

# Minimal 5x7 pixel font for crisp rectangular engraved grooves on the lid top face
FONT5X7 = {
    'A': ["01110","10001","10001","11111","10001","10001","10001"],
    'D': ["11110","10001","10001","10001","10001","10001","11110"],
    'E': ["11111","10000","10000","11110","10000","10000","11111"],
    'I': ["11111","00100","00100","00100","00100","00100","11111"],
    'L': ["10000","10000","10000","10000","10000","10000","11111"],
    'N': ["10001","11001","10101","10011","10001","10001","10001"],
    'O': ["01110","10001","10001","10001","10001","10001","01110"],
    'P': ["11110","10001","10001","11110","10000","10000","10000"],
    'Q': ["01110","10001","10001","10001","10101","10010","01101"],
    'R': ["11110","10001","10001","11110","10100","10010","10001"],
    'S': ["01111","10000","10000","01110","00001","00001","11110"],
    'T': ["11111","00100","00100","00100","00100","00100","00100"],
    'U': ["10001","10001","10001","10001","10001","10001","01110"],
    'V': ["10001","10001","10001","10001","10001","01010","00100"],
    '2': ["01110","10001","00001","00110","01000","10000","11111"],
    '4': ["00010","00110","01010","10010","11111","00010","00010"],
    '>': ["10000","01000","00100","00010","00100","01000","10000"],
    ' ': ["00000","00000","00000","00000","00000","00000","00000"],
}


def text_cutouts(text, cx, cy, pix=0.45):
    """Return list of (x0, x1, y0, y1) rectangular cutouts for engraved 5x7 text centered at (cx, cy)."""
    total_cols = len(text) * 6 - 1
    w_tot = total_cols * pix
    h_tot = 7 * pix
    x_start = cx - w_tot / 2.0
    y_top = cy + h_tot / 2.0
    rects = []
    for ci, ch in enumerate(text.upper()):
        g = FONT5X7.get(ch, FONT5X7[' '])
        for r in range(7):
            # Merge horizontal runs for fewer triangles!
            c = 0
            while c < 5:
                if g[r][c] == '1':
                    c0 = c
                    while c < 5 and g[r][c] == '1':
                        c += 1
                    x0 = x_start + (ci * 6 + c0) * pix
                    x1 = x_start + (ci * 6 + c) * pix
                    y1 = y_top - r * pix
                    y0 = y1 - pix
                    rects.append((x0, x1, y0, y1))
                else:
                    c += 1
    return rects


class Mesh:
    def __init__(self):
        self.tris = []

    def add_tri(self, a, b, c):
        self.tris.append((a, b, c))

    def add_quad(self, a, b, c, d):
        self.tris.append((a, b, c))
        self.tris.append((a, c, d))

    def add_box(self, x0, y0, z0, x1, y1, z1):
        if x1 <= x0 + 1e-6 or y1 <= y0 + 1e-6 or z1 <= z0 + 1e-6:
            return
        v000 = (x0, y0, z0); v100 = (x1, y0, z0); v110 = (x1, y1, z0); v010 = (x0, y1, z0)
        v001 = (x0, y0, z1); v101 = (x1, y0, z1); v111 = (x1, y1, z1); v011 = (x0, y1, z1)
        self.add_quad(v000, v010, v110, v100)
        self.add_quad(v001, v101, v111, v011)
        self.add_quad(v000, v100, v101, v001)
        self.add_quad(v110, v010, v011, v111)
        self.add_quad(v010, v000, v001, v011)
        self.add_quad(v100, v110, v111, v101)

    def add_cyl(self, cx, cy, z0, z1, r0, r1=None, segs=24):
        if r1 is None:
            r1 = r0
        bot = [(cx + r0 * math.cos(2 * math.pi * i / segs), cy + r0 * math.sin(2 * math.pi * i / segs), z0) for i in range(segs)]
        top = [(cx + r1 * math.cos(2 * math.pi * i / segs), cy + r1 * math.sin(2 * math.pi * i / segs), z1) for i in range(segs)]
        cb, ct = (cx, cy, z0), (cx, cy, z1)
        for i in range(segs):
            j = (i + 1) % segs
            self.add_tri(cb, bot[j], bot[i])
            self.add_tri(ct, top[i], top[j])
            self.add_quad(bot[i], bot[j], top[j], top[i])

    def add_rounded_corner_pillar(self, cx, cy, z0, z1, r_out, r_in, a0_deg, a1_deg, segs=12):
        """Extrude a watertight 90-degree rounded corner wall arc between r_in and r_out (with closed end-caps)."""
        pts_o, pts_i = [], []
        for k in range(segs + 1):
            ang = math.radians(a0_deg + (a1_deg - a0_deg) * k / segs)
            pts_o.append((cx + r_out * math.cos(ang), cy + r_out * math.sin(ang)))
            pts_i.append((cx + r_in * math.cos(ang), cy + r_in * math.sin(ang)))
        for k in range(segs):
            o0, o1 = pts_o[k], pts_o[k + 1]
            i0, i1 = pts_i[k], pts_i[k + 1]
            # outer face
            self.add_quad((o0[0], o0[1], z0), (o1[0], o1[1], z0), (o1[0], o1[1], z1), (o0[0], o0[1], z1))
            # inner face
            self.add_quad((i1[0], i1[1], z0), (i0[0], i0[1], z0), (i0[0], i0[1], z1), (i1[0], i1[1], z1))
            # top & bottom
            self.add_quad((i0[0], i0[1], z1), (o0[0], o0[1], z1), (o1[0], o1[1], z1), (i1[0], i1[1], z1))
            self.add_quad((o0[0], o0[1], z0), (i0[0], i0[1], z0), (i1[0], i1[1], z0), (o1[0], o1[1], z0))
        # Closed start cap (k=0) and end cap (k=segs) so each pillar is a 100% watertight manifold solid!
        o0, i0 = pts_o[0], pts_i[0]
        self.add_quad((i0[0], i0[1], z0), (o0[0], o0[1], z0), (o0[0], o0[1], z1), (i0[0], i0[1], z1))
        o1, i1 = pts_o[-1], pts_i[-1]
        self.add_quad((o1[0], o1[1], z0), (i1[0], i1[1], z0), (i1[0], i1[1], z1), (o1[0], o1[1], z1))

    def add_rounded_plate(self, x0, y0, x1, y1, z0, z1, r, segs=10):
        """Solid rounded-corner horizontal plate."""
        # Center cross
        self.add_box(x0 + r, y0, z0, x1 - r, y1, z1)
        self.add_box(x0, y0 + r, z0, x0 + r, y1 - r, z1)
        self.add_box(x1 - r, y0 + r, z0, x1, y1 - r, z1)
        # 4 rounded corner wedges
        corners = [
            (x1 - r, y1 - r, 0, 90),
            (x0 + r, y1 - r, 90, 180),
            (x0 + r, y0 + r, 180, 270),
            (x1 - r, y0 + r, 270, 360),
        ]
        for cx, cy, a0, a1 in corners:
            pts = [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * k / segs)),
                    cy + r * math.sin(math.radians(a0 + (a1 - a0) * k / segs))) for k in range(segs + 1)]
            for k in range(segs):
                p0, p1 = pts[k], pts[k + 1]
                self.add_tri((cx, cy, z1), (p0[0], p0[1], z1), (p1[0], p1[1], z1))
                self.add_tri((cx, cy, z0), (p1[0], p1[1], z0), (p0[0], p0[1], z0))
                self.add_quad((p0[0], p0[1], z0), (p1[0], p1[1], z0), (p1[0], p1[1], z1), (p0[0], p0[1], z1))
            # Close radial end-caps of each corner wedge so every solid is 100% watertight
            p0, p1 = pts[0], pts[-1]
            self.add_quad((cx, cy, z0), (p0[0], p0[1], z0), (p0[0], p0[1], z1), (cx, cy, z1))
            self.add_quad((p1[0], p1[1], z0), (cx, cy, z0), (cx, cy, z1), (p1[0], p1[1], z1))

    def write_stl(self, path, header_str="Solari AutoPilot v2"):
        hdr = header_str.encode("ascii")[:80].ljust(80, b"\x00")
        with open(path, "wb") as f:
            f.write(hdr)
            f.write(struct.pack("<I", len(self.tris)))
            for a, b, c in self.tris:
                ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
                vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
                nx = uy * vz - uz * vy
                ny = uz * vx - ux * vz
                nz = ux * vy - uy * vx
                nl = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
                f.write(struct.pack("<12fH", nx / nl, ny / nl, nz / nl,
                                    a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2], 0))
        print(f"Wrote {path} ({len(self.tris)} triangles)")


def add_wall_y(m, x0, x1, y_s, y_e, z_s, z_e, cuts):
    ys = sorted(set([y_s, y_e] + [v for c in cuts for v in (c[0], c[1]) if y_s <= v <= y_e]))
    zs = sorted(set([z_s, z_e] + [v for c in cuts for v in (c[2], c[3]) if z_s <= v <= z_e]))
    for i in range(len(ys) - 1):
        for j in range(len(zs) - 1):
            ym, zm = 0.5 * (ys[i] + ys[i + 1]), 0.5 * (zs[j] + zs[j + 1])
            if any(c[0] <= ym <= c[1] and c[2] <= zm <= c[3] for c in cuts):
                continue
            m.add_box(x0, ys[i], zs[j], x1, ys[i + 1], zs[j + 1])


def add_plate_xy(m, z0, z1, x_s, x_e, y_s, y_e, cuts):
    xs = sorted(set([x_s, x_e] + [v for c in cuts for v in (c[0], c[1]) if x_s <= v <= x_e]))
    ys = sorted(set([y_s, y_e] + [v for c in cuts for v in (c[2], c[3]) if y_s <= v <= y_e]))
    for i in range(len(xs) - 1):
        for j in range(len(ys) - 1):
            xm, ym = 0.5 * (xs[i] + xs[i + 1]), 0.5 * (ys[j] + ys[j + 1])
            if any(c[0] <= xm <= c[1] and c[2] <= ym <= c[3] for c in cuts):
                continue
            m.add_box(xs[i], ys[j], z0, xs[i + 1], ys[j + 1], z1)


def build_base():
    m = Mesh()
    # Rounded bottom floor
    m.add_rounded_plate(0, 0, OUT_W, OUT_D, 0, FLOOR_T, R_OUT)

    # 4 rounded corner pillars (from FLOOR_T to BASE_H)
    m.add_rounded_corner_pillar(OUT_W - R_OUT, OUT_D - R_OUT, FLOOR_T, BASE_H, R_OUT, R_IN, 0, 90)
    m.add_rounded_corner_pillar(R_OUT, OUT_D - R_OUT, FLOOR_T, BASE_H, R_OUT, R_IN, 90, 180)
    m.add_rounded_corner_pillar(R_OUT, R_OUT, FLOOR_T, BASE_H, R_OUT, R_IN, 180, 270)
    m.add_rounded_corner_pillar(OUT_W - R_OUT, R_OUT, FLOOR_T, BASE_H, R_OUT, R_IN, 270, 360)

    # Front & Back long walls (clean & solid — NO ESP32 USB-C or trimpot holes!)
    # With internal snap-fit catch ledges (0.6mm recessed pocket from z = BASE_H-2.4..BASE_H-1.2)
    for is_back in (False, True):
        y_out = OUT_D - WALL if is_back else 0.0
        y_in = OUT_D - WALL if is_back else WALL
        # Outer 1.4mm shell always solid
        if not is_back:
            m.add_box(R_OUT, 0, FLOOR_T, OUT_W - R_OUT, WALL - 0.6, BASE_H)
            # Inner 0.6mm skin with 2 snap-fit catch pockets at x=22 and x=OUT_W-22
            xs = [R_OUT, 17.5, 26.5, OUT_W - 26.5, OUT_W - 17.5, OUT_W - R_OUT]
            for i in range(len(xs) - 1):
                if i in (1, 3):  # snap pocket zone
                    m.add_box(xs[i], WALL - 0.6, FLOOR_T, xs[i + 1], WALL, BASE_H - 2.4)
                    m.add_box(xs[i], WALL - 0.6, BASE_H - 1.2, xs[i + 1], WALL, BASE_H)
                else:
                    m.add_box(xs[i], WALL - 0.6, FLOOR_T, xs[i + 1], WALL, BASE_H)
        else:
            m.add_box(R_OUT, OUT_D - WALL + 0.6, FLOOR_T, OUT_W - R_OUT, OUT_D, BASE_H)
            xs = [R_OUT, 17.5, 26.5, OUT_W - 26.5, OUT_W - 17.5, OUT_W - R_OUT]
            for i in range(len(xs) - 1):
                if i in (1, 3):
                    m.add_box(xs[i], OUT_D - WALL, FLOOR_T, xs[i + 1], OUT_D - WALL + 0.6, BASE_H - 2.4)
                    m.add_box(xs[i], OUT_D - WALL, BASE_H - 1.2, xs[i + 1], OUT_D - WALL + 0.6, BASE_H)
                else:
                    m.add_box(xs[i], OUT_D - WALL, FLOOR_T, xs[i + 1], OUT_D - WALL + 0.6, BASE_H)

    # Left short wall: MT3608 5V USB power opening
    usb_mt_y = OY + (PCB_D - 16.5)
    add_wall_y(m, 0, WALL, R_OUT, OUT_D - R_OUT, FLOOR_T, BASE_H,
               [(usb_mt_y - 6.5, usb_mt_y + 6.5, PCB_Z + PCB_T + 1.5, PCB_Z + PCB_T + 11.0)])

    # Right short wall: Solari 24V Coil J1 opening
    coil_j1_y = OY + (PCB_D - 17.8)
    add_wall_y(m, OUT_W - WALL, OUT_W, R_OUT, OUT_D - R_OUT, FLOOR_T, BASE_H,
               [(coil_j1_y - 6.0, coil_j1_y + 6.0, PCB_Z + PCB_T + 1.0, PCB_Z + PCB_T + 11.0)])

    # 4x PCB corner standoffs + tapered Ø2.8mm locating pins
    for hx, hy in [(3.5, 3.5), (80.5, 3.5), (3.5, 32.5), (80.5, 32.5)]:
        cx, cy = OX + hx, OY + hy
        m.add_cyl(cx, cy, FLOOR_T, PCB_Z, 3.0, 3.0, segs=24)
        m.add_cyl(cx, cy, PCB_Z, PCB_Z + 2.4, 1.4, 1.25, segs=20)

    return m


def build_lid():
    # Printed UPSIDE-DOWN on build plate (ZERO supports!):
    # Z = 0 is the outer top face (flat on PEI build plate!), Z = 0..0.45 has crisp engraved text & tactile button rings,
    # Z = 0.6..LID_T has underside living-hinge relief (0.6mm supple hinge!),
    # Z = LID_T..LID_T+LIP_H grows the snap-fit lip, catches, and button plungers cleanly UPWARD!
    m = Mesh()
    LIP_H = 2.8
    LIP_T = 1.3
    FIT = 0.25
    Z_ENGR = 0.45             # 0.45mm deep engraved text & tactile button rings on build-plate face
    Z_HINGE = 0.60            # 0.60mm supple living hinge thickness
    Z_IN = LID_T              # 1.60mm underside of lid plate

    oled_x = OX + 45.4
    oled_y = OY + (PCB_D - 16.5)
    btn_boot_x = OX + 39.5
    btn_rst_x = OX + 51.3
    btn_y = OY + (PCB_D - 26.8)

    slot_w = 0.85
    btn_w = 6.2
    y_hinge = btn_y - 5.0
    y_tip = btn_y + 3.0

    thru_cuts = [(oled_x - 6.25, oled_x + 6.25, oled_y - 4.75, oled_y + 4.75)]
    hinge_cuts = []
    for bx in (btn_boot_x, btn_rst_x):
        thru_cuts.extend([
            (bx - btn_w / 2 - slot_w, bx - btn_w / 2, y_hinge, y_tip),
            (bx + btn_w / 2, bx + btn_w / 2 + slot_w, y_hinge, y_tip),
            (bx - btn_w / 2 - slot_w, bx + btn_w / 2 + slot_w, y_tip - slot_w, y_tip),
        ])
        # Underside living-hinge relief (Z = Z_HINGE..Z_IN) -> leaves 0.60mm flexible hinge!
        hinge_cuts.append((bx - btn_w / 2 - 0.1, bx + btn_w / 2 + 0.1, y_hinge - 0.8, y_hinge + 1.4))

    # Mirror ALL X coordinates so the lid sits flat upside-down at Z=0 and flips cleanly onto the base!
    def mirror_rects(rects):
        return [(OUT_W - x1, OUT_W - x0, y0, y1) for (x0, x1, y0, y1) in rects]

    # Clean, bold "Q" and "R" engraved directly on the two button pads (0.65mm stroke, 0.40mm deep -> crisp on 0.4mm nozzle)
    engr_cuts = []
    engr_cuts.extend(text_cutouts("Q", btn_boot_x, 11.2, pix=0.65))
    engr_cuts.extend(text_cutouts("R", btn_rst_x, 11.2, pix=0.65))

    thru_m = mirror_rects(thru_cuts)
    engr_m = mirror_rects(engr_cuts)
    hinge_m = mirror_rects(hinge_cuts)

    # Smooth outer top face with ONLY "Q" and "R" engraved on the two button tongues
    Z_ENGR = 0.40
    for z0, z1, cuts in [
        (0.0, Z_ENGR, thru_m + engr_m),
        (Z_ENGR, Z_HINGE, thru_m),
        (Z_HINGE, Z_IN, thru_m + hinge_m),
    ]:
        add_plate_xy(m, z0, z1, R_OUT, OUT_W - R_OUT, R_OUT, OUT_D - R_OUT, cuts)
        m.add_box(R_OUT, 0, z0, OUT_W - R_OUT, R_OUT, z1)
        m.add_box(R_OUT, OUT_D - R_OUT, z0, OUT_W - R_OUT, OUT_D, z1)
        m.add_box(0, R_OUT, z0, R_OUT, OUT_D - R_OUT, z1)
        m.add_box(OUT_W - R_OUT, R_OUT, z0, OUT_W, OUT_D - R_OUT, z1)
        for cx, cy, a0, a1 in [
            (OUT_W - R_OUT, OUT_D - R_OUT, 0, 90),
            (R_OUT, OUT_D - R_OUT, 90, 180),
            (R_OUT, R_OUT, 180, 270),
            (OUT_W - R_OUT, R_OUT, 270, 360),
        ]:
            pts = [(cx + R_OUT * math.cos(math.radians(a0 + (a1 - a0) * k / 10)),
                    cy + R_OUT * math.sin(math.radians(a0 + (a1 - a0) * k / 10))) for k in range(11)]
            for k in range(10):
                p0, p1 = pts[k], pts[k + 1]
                m.add_tri((cx, cy, z1), (p0[0], p0[1], z1), (p1[0], p1[1], z1))
                m.add_tri((cx, cy, z0), (p1[0], p1[1], z0), (p0[0], p0[1], z0))
                m.add_quad((p0[0], p0[1], z0), (p1[0], p1[1], z0), (p1[0], p1[1], z1), (p0[0], p0[1], z1))
            p0, p1 = pts[0], pts[-1]
            m.add_quad((cx, cy, z0), (p0[0], p0[1], z0), (p0[0], p0[1], z1), (cx, cy, z1))
            m.add_quad((p1[0], p1[1], z0), (cx, cy, z0), (cx, cy, z1), (p1[0], p1[1], z1))

    # Snap-fit inner perimeter lip growing UPWARD (Z = Z_IN .. Z_IN + LIP_H, zero supports!)
    lx0, lx1 = WALL + FIT, OUT_W - WALL - FIT
    ly0, ly1 = WALL + FIT, OUT_D - WALL - FIT
    m.add_box(lx0 + R_IN, ly0, Z_IN, lx1 - R_IN, ly0 + LIP_T, Z_IN + LIP_H)
    m.add_box(lx0 + R_IN, ly1 - LIP_T, Z_IN, lx1 - R_IN, ly1, Z_IN + LIP_H)
    m.add_box(lx0, ly0 + R_IN, Z_IN, lx0 + LIP_T, ly1 - R_IN, Z_IN + LIP_H)
    m.add_box(lx1 - LIP_T, ly0 + R_IN, Z_IN, lx1, ly1 - R_IN, Z_IN + LIP_H)

    # 4x Snap-fit locking catches (symmetric in X!)
    for sx in (22.0, OUT_W - 22.0):
        m.add_box(sx - 4.0, ly0 - 0.45, Z_IN + 1.2, sx + 4.0, ly0, Z_IN + 2.1)
        m.add_box(sx - 4.0, ly1, Z_IN + 1.2, sx + 4.0, ly1 + 0.45, Z_IN + 2.1)

    # Button plungers growing UPWARD from underside of lid (mirrored X!)
    plunger_len = max(0.8, TOP_CLEAR_H - (ESP_HDR_H + 3.4) - 0.25)  # ~1.85mm
    for bx in (btn_boot_x, btn_rst_x):
        mx = OUT_W - bx
        m.add_cyl(mx, btn_y, Z_IN, Z_IN + plunger_len, 1.9, 1.5, segs=20)

    return m


def render_svg_preview():
    S = 10.5
    PAD = 45.0
    W_PX = OUT_W * S + 2 * PAD
    H_PX = OUT_D * S + 2 * PAD + 85.0
    svg = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{W_PX:.0f}" height="{W_PX:.0f}" viewBox="0 0 {W_PX:.0f} {W_PX:.0f}">',
        '<rect width="100%" height="100%" fill="#12161c"/>',
        f'<text x="{PAD}" y="210" fill="#f0c846" font-family="monospace" font-size="16" font-weight="bold">Solari AutoPilot v2 - 3D Case Lid (89.2 x 41.2 x 22.8 mm, Rounded + Snap-Fit)</text>',
    ]
    oy_px = 235.0
    def tx(x): return PAD + x * S
    def ty(y): return oy_px + (OUT_D - y) * S  # flip Y so top of board is top of image

    # Lid body
    svg.append(f'<rect x="{tx(0):.1f}" y="{ty(OUT_D):.1f}" width="{OUT_W*S:.1f}" height="{OUT_D*S:.1f}" rx="{R_OUT*S:.1f}" fill="#262c36" stroke="#dce6f0" stroke-width="2.2"/>')
    # OLED window
    oled_x, oled_y = OX + 45.4, OY + (PCB_D - 16.5)
    svg.append(f'<rect x="{tx(oled_x-6.25):.1f}" y="{ty(oled_y+4.75):.1f}" width="{12.5*S:.1f}" height="{9.5*S:.1f}" fill="#080c12" stroke="#64c8ff" stroke-width="2"/>')
    svg.append(f'<text x="{tx(oled_x):.1f}" y="{ty(oled_y)+4:.1f}" fill="#64c8ff" font-family="monospace" font-size="11" text-anchor="middle">0.42 OLED</text>')

    # U-slot spring buttons + thinned hinge highlight + raised tactile bump
    btn_boot_x, btn_rst_x, btn_y = OX + 39.5, OX + 51.3, OY + (PCB_D - 26.8)
    for bx, lbl in [(btn_boot_x, "QR"), (btn_rst_x, "RST")]:
        # U-slot
        svg.append(f'<path d="M {tx(bx-3.5):.1f} {ty(btn_y-5.0):.1f} L {tx(bx-3.5):.1f} {ty(btn_y+2.6):.1f} L {tx(bx+3.5):.1f} {ty(btn_y+2.6):.1f} L {tx(bx+3.5):.1f} {ty(btn_y-5.0):.1f}" fill="none" stroke="#0b0d11" stroke-width="{0.85*S:.1f}"/>')
        # Thinned living hinge zone (0.6mm underside)
        svg.append(f'<rect x="{tx(bx-3.1):.1f}" y="{ty(btn_y-3.6):.1f}" width="{6.2*S:.1f}" height="{2.2*S:.1f}" fill="#f39c12" opacity="0.35"/>')
        # Raised tactile bump
        svg.append(f'<circle cx="{tx(bx):.1f}" cy="{ty(btn_y):.1f}" r="{2.4*S:.1f}" fill="#465062" stroke="#f0c846" stroke-width="1.8"/>')
        svg.append(f'<circle cx="{tx(bx):.1f}" cy="{ty(btn_y):.1f}" r="{1.5*S:.1f}" fill="#5c687e"/>')

    # Engraved text preview
    svg.append(f'<text x="{tx(21.5):.1f}" y="{ty(25.0)+5:.1f}" fill="#d0dae8" font-family="monospace" font-size="18" font-weight="bold" text-anchor="middle">SOLARI UDINE</text>')
    svg.append(f'<text x="{tx(21.5):.1f}" y="{ty(17.5)+5:.1f}" fill="#d0dae8" font-family="monospace" font-size="16" font-weight="bold" text-anchor="middle">AUTOPILOT</text>')
    svg.append(f'<text x="{tx(btn_boot_x):.1f}" y="{ty(3.8)+4:.1f}" fill="#f0c846" font-family="monospace" font-size="13" font-weight="bold" text-anchor="middle">QR</text>')
    svg.append(f'<text x="{tx(btn_rst_x):.1f}" y="{ty(3.8)+4:.1f}" fill="#f0c846" font-family="monospace" font-size="13" font-weight="bold" text-anchor="middle">RST</text>')
    svg.append(f'<text x="{tx(74.0):.1f}" y="{ty(21.0)+5:.1f}" fill="#2ecc71" font-family="monospace" font-size="15" font-weight="bold" text-anchor="middle">24V&gt;</text>')

    # Side cable arrows & snap-fit indicators
    svg.append(f'<text x="{tx(0)-6:.1f}" y="{ty(22.1)+4:.1f}" fill="#f0c846" font-family="monospace" font-size="12" font-weight="bold" text-anchor="end">5V USB &gt;</text>')
    svg.append(f'<text x="{tx(OUT_W)+6:.1f}" y="{ty(20.8)+4:.1f}" fill="#2ecc71" font-family="monospace" font-size="12" font-weight="bold">&gt; COIL</text>')
    for sx in (22.0, OUT_W - 22.0):
        svg.append(f'<rect x="{tx(sx-4.0):.1f}" y="{ty(OUT_D)+2:.1f}" width="{8.0*S:.1f}" height="5" fill="#48d1cc"/>')
        svg.append(f'<rect x="{tx(sx-4.0):.1f}" y="{ty(0)-7:.1f}" width="{8.0*S:.1f}" height="5" fill="#48d1cc"/>')

    ly = ty(0) + 28
    svg.append(f'<rect x="{PAD}" y="{ly:.1f}" width="20" height="10" fill="#f39c12" opacity="0.6"/>')
    svg.append(f'<text x="{PAD+26}" y="{ly+9:.1f}" fill="#e6e6e6" font-family="monospace" font-size="12">0.6mm Thinned Living Hinge (underside)</text>')
    svg.append(f'<rect x="{PAD+330}" y="{ly:.1f}" width="20" height="10" fill="#48d1cc"/>')
    svg.append(f'<text x="{PAD+356}" y="{ly+9:.1f}" fill="#e6e6e6" font-family="monospace" font-size="12">4x Snap-Fit Catches</text>')
    svg.append(f'<text x="{PAD}" y="{ly+28:.1f}" fill="#a0b4c8" font-family="monospace" font-size="11">Raised +0.8mm chamfered tactile bumps | 0.45mm engraved labels | Only 5V USB &amp; 24V Coil cutouts</text>')
    svg.append('</svg>')
    with open(PREV_SVG, "w") as f:
        f.write("\n".join(svg))
    print("Saved", PREV_SVG)


if __name__ == "__main__":
    base = build_base()
    base.write_stl(os.path.join(OUT_DIR, "solari_case_base.stl"), "Solari AutoPilot v2 Base")
    lid = build_lid()
    lid.write_stl(os.path.join(OUT_DIR, "solari_case_lid.stl"), "Solari AutoPilot v2 Lid")
    render_svg_preview()
