// ============================================================================
// Solari Udine AutoPilot v2.5 / v2.6 PCBA (64.0 x 37.0 mm) - Parametric Enclosure
// Matches generate_v25_case.py (exact coordinates from solari-v2-pcba.kicad_pcb)
// For low-soldered 0.96" 128x64 I2C OLED (27.0 x 27.6 mm PCB)
//
// Print settings: 0.20 mm layer height, 0.40 mm nozzle, 3-4 walls, 0 supports.
// ============================================================================

part = "both"; // "base", "lid", "both", "assembled"

// --- PCB & measured OLED geometry (mm) ---
board_w = 64.00;
board_h = 37.00;
pcb_t   = 1.55;

oled_glass_from_pcb_bot = 8.85; // Bottom of v2.5 PCB to top of OLED glass
oled_pcb_w              = 27.00;
oled_pcb_h              = 27.60;
oled_glass_top_from_top = 6.30; // Top edge of v2.5 PCB to top edge of OLED glass
oled_pcb_bot_from_front = 6.98; // Front edge of v2.5 PCB to bottom edge of OLED PCB

// --- Enclosure parameters ---
pcb_clr      = 0.45;
wall         = 2.00;
floor_t      = 1.60;
lid_t        = 1.80;
standoff_h   = 3.50;
top_clear_h  = 10.40;
r_in         = 1.60;
r_out        = r_in + wall; // 3.60
edge_chamfer = 0.50;

// --- Snap-fit (tightened lid, backward compatible with base groove) ---
lip_fit       = 0.15;
lip_t         = 1.30;
lip_h         = 3.60;
snap_protrude = 0.60;
snap_w        = 8.00;
snap_h        = 1.48;
snap_z_drop   = 1.90;
base_groove_w = 8.40;
base_groove_d = 0.53;
base_groove_h = 1.56;

// --- OLED window & collar ---
oled_win_w              = 24.00;
oled_win_top_from_glass = 0.70;
oled_win_h              = 13.90;
oled_win_chamfer        = 0.80;
oled_collar_wall        = 1.10;
oled_collar_gap         = 0.40;

// --- Plungers (TS-1187A-B-A-B: actuator D=2.0, H=1.50, travel=0.25) ---
sw_act_h              = 1.50;
plunger_rest_gap      = 0.30; // Adjust +-0.10mm for printer tolerance
plunger_shaft_clear_y = 1.18;
plunger_shaft_t       = 2.40;
plunger_shaft_w       = 3.00;
plunger_foot_t        = 2.80;
plunger_foot_w        = 3.20;
plunger_preoffset_x   = 0.20;
tongue_t              = 0.80;
tongue_w              = 3.20;
slot_w                = 0.70;
tongue_arm_len        = 12.00;

// --- Derived ---
in_w  = board_w + 2 * pcb_clr;
in_d  = board_h + 2 * pcb_clr;
out_w = in_w + 2 * wall;
out_d = in_d + 2 * wall;
ox    = wall + pcb_clr;
oy    = wall + pcb_clr;

pcb_z_bot = floor_t + standoff_h;
pcb_z_top = pcb_z_bot + pcb_t;
base_h    = pcb_z_top + top_clear_h;
lid_z_bot = base_h;
lid_z_top = lid_z_bot + lid_t;

oled_glass_z_top = pcb_z_top + (oled_glass_from_pcb_bot - pcb_t);
oled_yk_bot      = board_h - oled_pcb_bot_from_front;

// --- KiCad PCB anchors (xk, yk) ---
holes_k = [[3.5, 3.5], [60.5, 3.5], [3.5, 33.5], [60.5, 33.5]];
sw1_k   = [25.7, 31.6];
sw2_k   = [41.3, 31.6];
led1_k  = [31.8, 32.0];
led2_k  = [35.2, 32.0];
j1_yk   = 25.80;
j2_yk   = 25.00;
j3_xk   = 36.01;
snap_xs = [16.50, out_w - 16.50];

$fn = 40;

function ky(yk) = oy + (board_h - yk);

module box_k(xk0, yk0, z0, xk1, yk1, z1) {
    translate([ox + xk0, ky(yk1), z0])
        cube([xk1 - xk0, yk1 - yk0, z1 - z0]);
}

module rbox(x0, y0, x1, y1, z0, z1, r) {
    hull() for (x = [x0 + r, x1 - r], y = [y0 + r, y1 - r])
        translate([x, y, z0]) cylinder(r=r, h=z1 - z0);
}

module rbox_chamfer(w, d, z0, z1, r, ch_bot=0, ch_top=0) {
    e = 0.01;
    hull() {
        if (ch_bot > 0) {
            rbox(ch_bot, ch_bot, w - ch_bot, d - ch_bot, z0, z0 + e, max(0.4, r - ch_bot));
            rbox(0, 0, w, d, z0 + ch_bot, z0 + ch_bot + e, r);
        } else {
            rbox(0, 0, w, d, z0, z0 + e, r);
        }
        if (ch_top > 0) {
            rbox(0, 0, w, d, z1 - ch_top - e, z1 - ch_top, r);
            rbox(ch_top, ch_top, w - ch_top, d - ch_top, z1 - e, z1, max(0.4, r - ch_top));
        } else {
            rbox(0, 0, w, d, z1 - e, z1, r);
        }
    }
}

module rslot_x(x0, x1, cy, cz, w, h, r) {
    translate([x0, cy, cz]) rotate([0, 90, 0])
        hull() for (sy = [-w/2 + r, w/2 - r], sz = [-h/2 + r, h/2 - r])
            translate([-sz, sy, 0]) cylinder(r=r, h=x1 - x0);
}

module snap_prism_x(cx, y_base, z_mid, width, depth, height, dir) {
    ramp = min(depth, 0.35 * height);
    h2 = height / 2;
    translate([cx - width/2, y_base, z_mid])
        rotate([90, 0, 90])
            linear_extrude(width)
                polygon([
                    [-dir * 0.15, -h2],
                    [dir * depth, -h2 + ramp],
                    [dir * depth,  h2 - ramp],
                    [-dir * 0.15,  h2]
                ]);
}

module case_base() {
    gz = base_h - snap_z_drop;
    union() {
        difference() {
            rbox_chamfer(out_w, out_d, 0, base_h, r_out, ch_bot=edge_chamfer);
            rbox(wall, wall, out_w - wall, out_d - wall, floor_t, base_h + 1, r_in);
            // Left: USB-C plug opening
            rslot_x(-1, wall + 1, ky(j1_yk), pcb_z_top + 1.63, 13.4, 7.4, 2.6);
            // Right: J2 coil wire entry (fits v2.6 KF301-5.0-2P & v2.5 KF350-3.5-2P)
            rslot_x(out_w - wall - 1, out_w + 1, ky(j2_yk), pcb_z_top + 4.675, 11.6, 9.05, 1.8);
            // 4x snap-fit catch grooves
            for (sx = snap_xs) {
                snap_prism_x(sx, wall, gz, base_groove_w, base_groove_d, base_groove_h, -1);
                snap_prism_x(sx, out_d - wall, gz, base_groove_w, base_groove_d, base_groove_h, +1);
            }
        }
        // 4x corner standoffs + tapered locating pins
        for (i = [0:3]) {
            p = holes_k[i];
            rp = (i == 2) ? 2.30 : 2.50;
            translate([ox + p[0], ky(p[1]), floor_t - 0.1]) {
                cylinder(r=rp, h=standoff_h + 0.1);
                translate([0, 0, standoff_h]) cylinder(d1=2.65, d2=2.30, h=2.30);
            }
        }
        // 2x anti-flex posts under SW1 & SW2
        for (p = [sw1_k, sw2_k]) {
            translate([ox + p[0], ky(p[1]), floor_t - 0.1])
                cylinder(r=2.10, h=standoff_h + 0.1);
        }
    }
}

module case_lid() {
    lx0 = wall + lip_fit; ly0 = wall + lip_fit;
    lx1 = out_w - wall - lip_fit; ly1 = out_d - wall - lip_fit;
    lr_o = max(0.8, r_in - lip_fit);
    lr_i = max(0.4, lr_o - lip_t);
    gz = base_h - snap_z_drop;

    win_xk0 = j3_xk - oled_win_w / 2;
    win_xk1 = j3_xk + oled_win_w / 2;
    win_yk0 = oled_glass_top_from_top + oled_win_top_from_glass;
    win_yk1 = win_yk0 + oled_win_h;
    z_col_bot = oled_glass_z_top + oled_collar_gap;

    shaft_yk0 = oled_yk_bot + plunger_shaft_clear_y;
    shaft_yk1 = shaft_yk0 + plunger_shaft_t;
    tongue_yc = 0.5 * (shaft_yk0 + shaft_yk1);
    tongue_yk0 = tongue_yc - tongue_w / 2;
    tongue_yk1 = tongue_yc + tongue_w / 2;
    slot_yk0 = tongue_yk0 - slot_w;
    slot_yk1 = tongue_yk1 + slot_w;

    z_foot_bot = pcb_z_top + sw_act_h + plunger_rest_gap;
    z_foot_top = z_foot_bot + 0.60;
    z_slope_top = z_foot_top + 1.50;

    difference() {
        union() {
            rbox_chamfer(out_w, out_d, lid_z_bot, lid_z_top, r_out, ch_top=edge_chamfer);
            // Snap-fit lip (notched right over C8 & J2)
            difference() {
                rbox(lx0, ly0, lx1, ly1, lid_z_bot - lip_h, lid_z_bot + 0.2, lr_o);
                rbox(lx0 + lip_t, ly0 + lip_t, lx1 - lip_t, ly1 - lip_t, lid_z_bot - lip_h - 0.5, lid_z_bot + 0.5, lr_i);
                box_k(61.5, 6.8, lid_z_bot - lip_h - 0.5, 65.5, 30.8, lid_z_bot + 0.1);
            }
            for (sx = snap_xs) {
                snap_prism_x(sx, ly0, gz, snap_w, snap_protrude, snap_h, -1);
                snap_prism_x(sx, ly1, gz, snap_w, snap_protrude, snap_h, +1);
            }
            // 4x corner hold-down pillars
            for (p = holes_k) {
                translate([ox + p[0], ky(p[1]), pcb_z_top + 0.12])
                    cylinder(r=2.40, h=lid_z_bot - (pcb_z_top + 0.12) + 0.2);
            }
            // OLED internal light-shroud collar
            difference() {
                box_k(win_xk0 - oled_collar_wall, win_yk0 - oled_collar_wall, z_col_bot,
                      win_xk1 + oled_collar_wall, win_yk1 + oled_collar_wall, lid_z_bot + 0.2);
                box_k(win_xk0, win_yk0, z_col_bot - 0.5, win_xk1, win_yk1, lid_z_bot + 0.5);
            }
            // LED baffle tubes
            for (p = [led1_k, led2_k]) {
                translate([ox + p[0], ky(p[1]), lid_z_bot - 4.0])
                    cylinder(r=1.40, h=4.2);
            }
            // Offset-foot plungers
            for (item = [[sw1_k, -1], [sw2_k, +1]]) {
                sw = item[0]; hd = item[1];
                px = sw[0] - hd * plunger_preoffset_x;
                fy0 = sw[1] - plunger_foot_t / 2;
                fy1 = sw[1] + plunger_foot_t / 2;
                box_k(px - plunger_shaft_w/2, shaft_yk0, z_slope_top, px + plunger_shaft_w/2, shaft_yk1, lid_z_bot + 0.2);
                hull() {
                    box_k(px - plunger_foot_w/2, fy0, z_foot_top, px + plunger_foot_w/2, fy1, z_foot_top + 0.02);
                    box_k(px - plunger_shaft_w/2, shaft_yk0, z_slope_top - 0.02, px + plunger_shaft_w/2, shaft_yk1, z_slope_top + 0.02);
                }
                box_k(px - plunger_foot_w/2, fy0, z_foot_bot, px + plunger_foot_w/2, fy1, z_foot_top + 0.02);
            }
        }
        // Pillar blind bores
        for (p = holes_k) {
            translate([ox + p[0], ky(p[1]), pcb_z_top - 0.08])
                cylinder(r=1.62, h=2.40);
        }
        // OLED window + outer 45-deg chamfer
        box_k(win_xk0, win_yk0, lid_z_bot - 1, win_xk1, win_yk1, lid_z_top + 1);
        hull() {
            box_k(win_xk0, win_yk0, lid_z_top - oled_win_chamfer - 0.02, win_xk1, win_yk1, lid_z_top - oled_win_chamfer);
            box_k(win_xk0 - oled_win_chamfer, win_yk0 - oled_win_chamfer, lid_z_top - 0.01,
                  win_xk1 + oled_win_chamfer, win_yk1 + oled_win_chamfer, lid_z_top + 0.30);
        }
        // J3 pin tip relief pocket
        box_k(29.8, 1.8, lid_z_bot - 0.2, 42.2, 5.3, lid_z_bot + 0.70);
        // J2 KF301-5.0-2P ceiling relief pocket
        box_k(55.8, 19.0, lid_z_bot - 0.2, 64.0, 30.4, lid_z_bot + 0.55);
        // LED peepholes
        for (p = [led1_k, led2_k]) {
            translate([ox + p[0], ky(p[1]), lid_z_bot - 4.5])
                cylinder(r=0.90, h=4.5 + lid_t + 0.5);
        }
        // Horizontal U-slots & underside flexure arm relief
        for (item = [[sw1_k, -1], [sw2_k, +1]]) {
            sw = item[0]; hd = item[1];
            xh = sw[0] + hd * tongue_arm_len;
            xt = sw[0] - hd * 2.10;
            xb = sw[0] + hd * 2.00;
            sx0 = min(xh, xt); sx1 = max(xh, xt);
            box_k(sx0, slot_yk0, lid_z_bot - 0.5, sx1, tongue_yk0, lid_z_top + 0.5);
            box_k(sx0, tongue_yk1, lid_z_bot - 0.5, sx1, slot_yk1, lid_z_top + 0.5);
            if (hd == -1) box_k(xt, slot_yk0, lid_z_bot - 0.5, xt + slot_w, slot_yk1, lid_z_top + 0.5);
            else          box_k(xt - slot_w, slot_yk0, lid_z_bot - 0.5, xt, slot_yk1, lid_z_top + 0.5);
            for (ryk = [0.5*(slot_yk0 + tongue_yk0), 0.5*(tongue_yk1 + slot_yk1)])
                translate([ox + xh, ky(ryk), lid_z_bot - 0.5]) cylinder(r=slot_w/2, h=lid_t + 1);
            box_k(min(xh, xb), tongue_yk0 - 0.1, lid_z_bot - 0.2, max(xh, xb), tongue_yk1 + 0.1, lid_z_top - tongue_t);
            box_k(sw[0] - 0.70, tongue_yc - 0.70, lid_z_top - 0.40, sw[0] + 0.70, tongue_yc + 0.70, lid_z_top + 0.20);
        }
        // Back seam pry notch
        snap_prism_x(out_w / 2, out_d, lid_z_bot, 7.0, 0.90, 1.40, -1);
        // Engraved labels
        for (lbl = [["SOLARI", 13.0, 11.8, 3.0], ["V2.6", 13.0, 16.8, 2.8],
                    ["USB", 10.6, j1_yk, 2.8], ["COIL", 56.8, j2_yk, 2.8],
                    ["QR", sw1_k[0], 25.8, 2.9], ["RST", sw2_k[0], 25.8, 2.9]]) {
            translate([ox + lbl[1], ky(lbl[2]), lid_z_top - 0.40])
                linear_extrude(0.60)
                    text(lbl[0], size=lbl[3], halign="center", valign="center", font="Liberation Sans:style=Bold");
        }
    }
}

module case_lid_print() {
    translate([0, out_d, lid_z_top]) rotate([180, 0, 0]) case_lid();
}

if (part == "base")           case_base();
else if (part == "lid")       case_lid_print();
else if (part == "assembled") { case_base(); %case_lid(); }
else { case_base(); translate([0, out_d + 8, 0]) case_lid_print(); }
