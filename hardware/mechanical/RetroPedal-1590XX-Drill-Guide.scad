// ============================================================================
// RetroPedal v1.0 — 3D Printable Snap-On Drill Guide for Musikding 1590XX
// ============================================================================
// Exact coordinates synced to hardware/kicad/RetroPedal.kicad_pcb (98 x 92 mm)
// and hardware/kicad/RetroPedal-1590XX-Drill-Template.pdf.
//
// Print settings (NO SUPPORTS REQUIRED — oriented top-face down on Z=0):
//   - Material: PLA or PETG
//   - Layer height: 0.20 mm
//   - Perimeters: 4 walls (for rigid drill bushings)
//   - Infill: 20% gyroid
//
// Usage:
//   1. Snap jig onto natural 1590XX enclosure (North wall = tall 26mm jack skirt).
//   2. Center-punch or drill 3.0 mm pilot holes through all 24 top + 5 north holes.
//   3. Remove jig and step-drill to final sizes (6.5 / 7.2 / 8.0 / 9.5 / 12.0 / 12.2 mm).
// ============================================================================

$fn = 48;

// Musikding / Hammond 1590XX outer dimensions (mm)
enc_w      = 121.2;  // X width
enc_l      = 145.2;  // Y length (North = 0, South = 145.2)
tol        = 0.40;   // Slip-fit clearance per side (accounts for die-cast draft)

// Jig geometry (mm)
plate_t    = 4.0;    // Top drill-guide plate thickness
wall_t     = 3.2;    // Perimeter skirt wall thickness
skirt_h    = 10.0;   // E/W/S alignment lip height (above inner face)
north_h    = 26.0;   // Tall North wall skirt covering 1/4" jacks + 9V DC
pilot_dia  = 3.2;    // Guide hole dia (fits 3.0 mm pilot bit or center punch)
corner_r   = 3.5;    // Matches 1590XX corner radius

// PCB origin inside 1590XX (98 x 92 mm centered horizontally, 20 mm from North wall)
pcb_x = (enc_w - 98.0) / 2.0;  // 11.6 mm
pcb_y = 20.0;

// Derived outer box dimensions
in_w  = enc_w + 2 * tol;
in_l  = enc_l + 2 * tol;
out_w = in_w + 2 * wall_t;
out_l = in_l + 2 * wall_t;

// Coordinate helper: map enclosure (x, y) [North=0] to jig coords centered in X,
// flipped in X so when printed face-down on Z=0 and flipped onto the pedal,
// Left/Right match the pedal top view!
function jx(ex) = (enc_w - ex) + tol + wall_t;
function jy(ey) = ey + tol + wall_t;

module rounded_rect(w, l, r, h) {
    linear_extrude(height = h)
        offset(r = r)
            offset(r = -r)
                square([w, l], center = false);
}

difference() {
    union() {
        // 1. Main top guide plate + E/W/S alignment skirt
        rounded_rect(out_w, out_l, corner_r + wall_t, plate_t + skirt_h);

        // 2. Extended North wall skirt (y = 0 side) for 4x 1/4" jacks + 9V DC
        translate([corner_r, 0, 0])
            cube([out_w - 2 * corner_r, wall_t, plate_t + north_h]);
    }

    // Hollow out interior pocket for the 1590XX enclosure (starts at Z = plate_t)
    translate([wall_t, wall_t, plate_t])
        rounded_rect(in_w, in_l, corner_r, north_h + 2.0);

    // ------------------------------------------------------------------------
    // TOP FACE PILOT HOLES (24 holes total, through Z = -1 .. plate_t + 1)
    // ------------------------------------------------------------------------

    // 10x Alpha 9mm Vertical Pots (final drill: 7.2 mm)
    for (row = [0:1]) {
        for (col = [0:4]) {
            ex = pcb_x + 10.0 + col * 19.5;
            ey = pcb_y + 17.0 + row * 29.0;
            translate([jx(ex), jy(ey), -1])
                cylinder(d = pilot_dia, h = plate_t + 2);
        }
    }

    // 6x 5mm RGB LED Bezels (final drill: 8.0 mm) & 6x B32-1010 Button Caps (final drill: 6.5 mm)
    for (i = [0:5]) {
        ex = pcb_x + 10.0 + i * 15.6;
        // LED hole
        translate([jx(ex), jy(pcb_y + 63.0), -1])
            cylinder(d = pilot_dia, h = plate_t + 2);
        // Button hole
        translate([jx(ex), jy(pcb_y + 75.5), -1])
            cylinder(d = pilot_dia, h = plate_t + 2);
    }

    // 2x Footswitches FS1 & FS2 (final drill: 12.2 mm)
    for (dx = [-28.0, 28.0]) {
        translate([jx(enc_w / 2.0 + dx), jy(129.0), -1])
            cylinder(d = pilot_dia, h = plate_t + 2);
    }

    // ------------------------------------------------------------------------
    // NORTH WALL PILOT HOLES (5 holes total: 4x 1/4" Jacks + 9V DC)
    // 18.0 mm down from outer top face -> Z = plate_t + 18.0
    // ------------------------------------------------------------------------
    north_xs = [18.5, 38.5, 60.6, 82.7, 102.7];
    for (ex = north_xs) {
        translate([jx(ex), -1, plate_t + 18.0])
            rotate([-90, 0, 0])
                cylinder(d = pilot_dia, h = wall_t + 3);
    }

    // Recessed orientation label on outer face (Z = 0, readable when snapped on pedal!)
    translate([out_w / 2.0, jy(10.0), -0.1])
        linear_extrude(height = 0.7)
            mirror([1, 0, 0])
                text("NORTH / JACKS", size = 5.0, halign = "center", valign = "center",
                     font = "Liberation Sans:style=Bold");

    translate([out_w / 2.0, jy(112.0), -0.1])
        linear_extrude(height = 0.7)
            mirror([1, 0, 0])
                text("RETROPEDAL 1590XX (3mm PILOT)", size = 4.5, halign = "center", valign = "center",
                     font = "Liberation Sans:style=Bold");
}
