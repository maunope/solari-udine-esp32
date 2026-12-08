// ============================================================================
// Solari Udine AutoPilot v1.5 - 3D-Printable Enclosure v2 (84x36mm PCB)
// Features:
//  - Rounded corners (r=3.0mm), snap-fit lid with 4 locking catches
//  - Only power (left USB 5V) and Solari coil (right 24V) cable openings
//  - OLED window close to lid top (assumes 8.5mm female header on ESP32-C3)
//  - 2x U-slot spring buttons with 0.6mm thinned living hinges & +0.8mm tactile bumps
//  - Engraved labels: "SOLARI UDINE / AUTOPILOT", "QR", "RST", "5V", "24V"
// ============================================================================

part = "both"; // "base", "lid", "both"

pcb_w = 84.0;
pcb_d = 36.0;
pcb_t = 1.6;
pcb_clr = 0.6;

wall = 2.0;
floor_t = 1.6;
lid_t = 1.6;
standoff_h = 4.0;
top_clear_h = 14.0;
esp_header_h = 8.5;
corner_r = 3.0;

in_w = pcb_w + 2 * pcb_clr;   // 85.2
in_d = pcb_d + 2 * pcb_clr;   // 37.2
out_w = in_w + 2 * wall;      // 89.2
out_d = in_d + 2 * wall;      // 41.2
base_h = floor_t + standoff_h + pcb_t + top_clear_h; // 21.2
ox = wall + pcb_clr;
oy = wall + pcb_clr;

holes = [[3.5, 3.5], [80.5, 3.5], [3.5, 32.5], [80.5, 32.5]];

oled_x = 45.4;
oled_y = pcb_d - 16.5;   // 19.5
btn_boot_x = 39.5;
btn_rst_x  = 51.3;
btn_y      = pcb_d - 26.8; // 9.2
usb_mt_y   = pcb_d - 16.5;
coil_j1_y  = pcb_d - 17.8;

$fn = 40;

module rbox(w, d, h, r=3.0) {
    hull() {
        for (x = [r, w - r], y = [r, d - r])
            translate([x, y, 0]) cylinder(r=r, h=h);
    }
}

module case_base() {
    pcb_z = floor_t + standoff_h;

    difference() {
        rbox(out_w, out_d, base_h, r=corner_r);

        translate([wall, wall, floor_t])
            rbox(in_w, in_d, base_h, r=max(1.0, corner_r - wall + 0.4));

        // Left short wall: MT3608 5V USB power opening
        translate([-1, oy + usb_mt_y - 6.5, pcb_z + pcb_t + 1.5])
            cube([wall + 2, 13.0, 9.5]);

        // Right short wall: Solari 24V Coil J1 opening
        translate([out_w - wall - 1, oy + coil_j1_y - 6.0, pcb_z + pcb_t + 1.0])
            cube([wall + 2, 12.0, 10.0]);

        // 4x internal snap-fit catch grooves on front & back inner walls
        for (sx = [22.0, out_w - 22.0]) {
            translate([sx - 4.5, wall - 0.65, base_h - 2.3])
                cube([9.0, 1.0, 1.2]);
            translate([sx - 4.5, out_d - wall - 0.35, base_h - 2.3])
                cube([9.0, 1.0, 1.2]);
        }
    }

    // 4x corner PCB standoffs + tapered Ø2.8mm locating pins
    for (p = holes) {
        translate([ox + p[0], oy + p[1], floor_t]) {
            cylinder(d=6.0, h=standoff_h);
            translate([0, 0, standoff_h])
                cylinder(d1=2.8, d2=2.5, h=2.4);
        }
    }
}

module case_lid() {
    lip_h = 2.8;
    lip_t = 1.3;
    fit = 0.25;
    plunger_len = max(0.8, top_clear_h - (esp_header_h + 3.4) - 0.25);

    // Drawn right-side-up (Z=0 is underside of top plate, Z=lid_t is outer top surface)
    union() {
        difference() {
            union() {
                // Main rounded lid plate
                rbox(out_w, out_d, lid_t, r=corner_r);

                // Inner snap-fit perimeter lip going downward (-Z)
                translate([wall + fit, wall + fit, -lip_h])
                    difference() {
                        rbox(in_w - 2*fit, in_d - 2*fit, lip_h, r=max(0.8, corner_r - wall));
                        translate([lip_t, lip_t, -0.5])
                            rbox(in_w - 2*fit - 2*lip_t, in_d - 2*fit - 2*lip_t, lip_h + 1, r=0.5);
                    }

                // 4x snap-fit locking bumps on outer face of lid lip
                for (sx = [22.0, out_w - 22.0]) {
                    translate([sx - 4.0, wall + fit - 0.45, -2.2])
                        cube([8.0, 0.5, 0.9]);
                    translate([sx - 4.0, out_d - wall - fit - 0.05, -2.2])
                        cube([8.0, 0.5, 0.9]);
                }

                // Raised tactile button bumps (+0.8mm chamfered) on top surface
                for (bx = [btn_boot_x, btn_rst_x]) {
                    translate([ox + bx, oy + btn_y, lid_t])
                        cylinder(d1=4.8, d2=3.6, h=0.8);
                }
            }

            // OLED window (12.5 x 9.5 mm)
            translate([ox + oled_x - 6.25, oy + oled_y - 4.75, -0.5])
                cube([12.5, 9.5, lid_t + 1.0]);

            // U-shaped spring flexure slots + 0.6mm thinned living hinge at base of each tongue
            for (bx = [btn_boot_x, btn_rst_x]) {
                slot_w = 0.85;
                btn_w = 6.2;
                btn_len = 8.0;
                // 3-sided U-slot
                translate([ox + bx - btn_w/2 - slot_w, oy + btn_y - 5.0, -0.5])
                    cube([slot_w, btn_len, lid_t + 1.0]);
                translate([ox + bx + btn_w/2, oy + btn_y - 5.0, -0.5])
                    cube([slot_w, btn_len, lid_t + 1.0]);
                translate([ox + bx - btn_w/2 - slot_w, oy + btn_y + 3.0 - slot_w, -0.5])
                    cube([btn_w + 2*slot_w, slot_w, lid_t + 1.0]);
                // Living hinge thinning: cut 1.0mm from underside -> leaves 0.6mm supple hinge!
                translate([ox + bx - btn_w/2 - 0.2, oy + btn_y - 5.8, -0.1])
                    cube([btn_w + 0.4, 2.2, lid_t - 0.6 + 0.1]);
            }

            // Engraved top text (0.45mm deep)
            translate([21.5, 24.0, lid_t - 0.45])
                linear_extrude(0.6)
                    text("SOLARI UDINE", size=3.6, halign="center", valign="center", font="Liberation Sans:style=Bold");
            translate([21.5, 16.5, lid_t - 0.45])
                linear_extrude(0.6)
                    text("AUTOPILOT", size=3.2, halign="center", valign="center", font="Liberation Sans:style=Bold");
            translate([ox + btn_boot_x, 3.6, lid_t - 0.45])
                linear_extrude(0.6)
                    text("QR", size=2.8, halign="center", valign="center", font="Liberation Sans:style=Bold");
            translate([ox + btn_rst_x, 3.6, lid_t - 0.45])
                linear_extrude(0.6)
                    text("RST", size=2.8, halign="center", valign="center", font="Liberation Sans:style=Bold");
            translate([74.0, 20.5, lid_t - 0.45])
                linear_extrude(0.6)
                    text("24V>", size=3.0, halign="center", valign="center", font="Liberation Sans:style=Bold");
        }

        // Plunger nubs on underside of each spring button
        for (bx = [btn_boot_x, btn_rst_x]) {
            translate([ox + bx, oy + btn_y, -plunger_len])
                cylinder(d1=3.0, d2=3.8, h=plunger_len);
        }
    }
}

if (part == "base") {
    case_base();
} else if (part == "lid") {
    translate([0, 0, 2.8]) case_lid();
} else {
    case_base();
    translate([0, out_d + 8, 2.8]) case_lid();
}
