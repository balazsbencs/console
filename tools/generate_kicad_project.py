#!/usr/bin/env python3
"""
Generate a complete KiCad 8/9 project for the RetroPedal 1590XX Daisy Seed stereo pedal:
  - hardware/kicad/RetroPedal.kicad_pro
  - hardware/kicad/RetroPedal.kicad_sch   (one-sheet A3 schematic with embedded lib_symbols)
  - hardware/kicad/RetroPedal.kicad_pcb   (110x98mm 4-layer PCB with 1590XX pre-placed footprints)
  - hardware/kicad/RetroPedal-BOM.csv     (complete BOM)
  - hardware/kicad/RetroPedal-Schematic.pdf (crisp A3 landscape pure-vector one-sheet PDF)
"""

import csv
import json
import math
import os
import uuid
import zlib

OUT_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "hardware", "kicad")
NS = uuid.UUID("7f3b8b90-4a12-4c2a-9c5d-8a1e2f3c4d5e")


def uid(tag: str) -> str:
    return str(uuid.uuid5(NS, tag))


# ---------------------------------------------------------------------------
# 1. KiCad Project (.kicad_pro)
# ---------------------------------------------------------------------------
def write_kicad_pro(path: str) -> None:
    pro = {
        "board": {
            "3dviewports": [],
            "design_settings": {
                "defaults": {
                    "board_outline_line_width": 0.15,
                    "copper_line_width": 0.25,
                    "copper_text_size_h": 1.5,
                    "copper_text_size_v": 1.5,
                    "copper_text_thickness": 0.3,
                    "silk_line_width": 0.15,
                    "silk_text_size_h": 1.0,
                    "silk_text_size_v": 1.0,
                    "silk_text_thickness": 0.15,
                },
                "rules": {
                    "min_clearance": 0.15,
                    "min_copper_edge_clearance": 0.3,
                    "min_hole_clearance": 0.25,
                    "min_hole_to_hole": 0.25,
                    "min_silk_clearance": 0.15,
                    "min_through_hole_diameter": 0.3,
                    "min_track_width": 0.15,
                    "min_via_annular_width": 0.15,
                    "min_via_diameter": 0.6,
                },
            },
            "layer_presets": [],
        },
        "meta": {"filename": "RetroPedal.kicad_pro", "version": 1},
        "net_settings": {
            "classes": [
                {
                    "bus_width": 12,
                    "clearance": 0.2,
                    "diff_pair_gap": 0.25,
                    "diff_pair_via_gap": 0.25,
                    "diff_pair_width": 0.2,
                    "name": "Default",
                    "pcb_color": "rgba(0, 0, 0, 0.000)",
                    "schematic_color": "rgba(0, 0, 0, 0.000)",
                    "track_width": 0.25,
                    "via_diameter": 0.6,
                    "via_drill": 0.3,
                },
                {
                    "clearance": 0.25,
                    "name": "Power",
                    "track_width": 0.6,
                    "via_diameter": 0.8,
                    "via_drill": 0.4,
                },
                {
                    "clearance": 0.3,
                    "name": "Audio",
                    "track_width": 0.35,
                    "via_diameter": 0.6,
                    "via_drill": 0.3,
                },
            ],
            "netclass_patterns": [
                {"netclass": "Power", "pattern": "+9V*"},
                {"netclass": "Power", "pattern": "-9V*"},
                {"netclass": "Power", "pattern": "+5V*"},
                {"netclass": "Power", "pattern": "3V3*"},
                {"netclass": "Power", "pattern": "*GND"},
                {"netclass": "Audio", "pattern": "FX_*"},
                {"netclass": "Audio", "pattern": "ADC_IN_*"},
                {"netclass": "Audio", "pattern": "DAC_OUT_*"},
                {"netclass": "Audio", "pattern": "BUF_OUT_*"},
                {"netclass": "Audio", "pattern": "PAD_OUT_*"},
            ],
        },
        "schematic": {
            "drawing": {
                "default_line_thickness": 6.0,
                "default_text_size": 50.0,
                "field_names": [],
                "intersheets_ref_own_page": False,
                "intersheets_ref_prefix": "",
                "intersheets_ref_short": False,
                "intersheets_ref_show": False,
                "intersheets_ref_suffix": "",
                "junction_size_choice": 3,
                "label_size_ratio": 0.375,
                "pin_symbol_size": 25.0,
                "text_offset_ratio": 0.15,
            },
            "meta": {"version": 1},
        },
        "sheets": [[uid("root_sheet"), "Root"]],
    }
    with open(path, "w", encoding="utf-8") as f:
        json.dump(pro, f, indent=2)
        f.write("\n")


# ---------------------------------------------------------------------------
# 2. KiCad 8/9 One-Sheet Schematic (.kicad_sch)
# ---------------------------------------------------------------------------
DAISY_PINS = [
    (1, "D0", "BTN_CHAR"), (2, "D1", "BTN_MOVE"), (3, "D2", "BTN_DIFF"),
    (4, "D3", "BTN_TEXT"), (5, "D4", "BTN_ALT"), (6, "D5", "BTN_PRE"),
    (7, "D6", "FS_CAPTURE"), (8, "D7", "BYP_SENSE"), (9, "D8", "PAD_SEL"),
    (10, "D9", "SPARE_D9"), (11, "D10", "SPARE_D10"), (12, "D11/SCL", "I2C1_SCL"),
    (13, "D12/SDA", "I2C1_SDA"), (14, "D13", "SPARE_D13"), (15, "D14", "SPARE_D14"),
    (16, "AUD_IN1", "ADC_IN_L"), (17, "AUD_IN2", "ADC_IN_R"),
    (18, "AUD_OUT1", "DAC_OUT_L"), (19, "AUD_OUT2", "DAC_OUT_R"),
    (20, "AGND", "AGND"),
    # Right side (21..40, bottom-to-top or top-to-bottom on symbol)
    (21, "3V3A", "3V3A"), (22, "D15/A0", "POT_CHAR"), (23, "D16/A1", "POT_MOVE"),
    (24, "D17/A2", "POT_DIFF"), (25, "D18/A3", "POT_TEXT"), (26, "D19/A4", "POT_MIX"),
    (27, "D20/A5", "POT_TILT"), (28, "D21/A6", "POT_DRIFT"), (29, "D22/A7", "POT_SENS"),
    (30, "D23/A8", "POT_ECHO"), (31, "D24/A9", "POT_OUT"), (32, "D25/A10", "SPARE_D25"),
    (33, "D26", "SPARE_D26"), (34, "D27", "SPARE_D27"), (35, "D28/A11", "SPARE_D28"),
    (36, "D29/USBM", "SPARE_D29"), (37, "D30/USBP", "SPARE_D30"),
    (38, "3V3D", "3V3D"), (39, "VIN", "+9V_DAISY"), (40, "DGND", "DGND"),
]


def _box_symbol(name: str, ref_prefix: str, left_pins, right_pins, width=20.32):
    rows = max(len(left_pins), len(right_pins))
    pitch = 2.54
    half_h = ((rows + 1) * pitch) / 2.0
    half_w = width / 2.0
    lines = [
        f'    (symbol "RetroPedal:{name}" (in_bom yes) (on_board yes)',
        f'      (property "Reference" "{ref_prefix}" (at 0 {half_h + 2.54:.2f} 0) (effects (font (size 1.27 1.27))))',
        f'      (property "Value" "{name}" (at 0 {-half_h - 2.54:.2f} 0) (effects (font (size 1.27 1.27))))',
        f'      (property "Footprint" "" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))',
        f'      (property "Datasheet" "" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))',
        f'      (symbol "{name}_0_1"',
        f'        (rectangle (start {-half_w:.2f} {half_h:.2f}) (end {half_w:.2f} {-half_h:.2f}) (stroke (width 0.254) (type default)) (fill (type background)))',
        f'      )',
        f'      (symbol "{name}_1_1"',
    ]
    for i, (num, pname) in enumerate(left_pins):
        y = half_h - (i + 1) * pitch
        lines.append(
            f'        (pin passive line (at {-half_w - 2.54:.2f} {y:.2f} 0) (length 2.54) '
            f'(name "{pname}" (effects (font (size 1.016 1.016)))) '
            f'(number "{num}" (effects (font (size 1.016 1.016)))))'
        )
    for i, (num, pname) in enumerate(right_pins):
        y = half_h - (i + 1) * pitch
        lines.append(
            f'        (pin passive line (at {half_w + 2.54:.2f} {y:.2f} 180) (length 2.54) '
            f'(name "{pname}" (effects (font (size 1.016 1.016)))) '
            f'(number "{num}" (effects (font (size 1.016 1.016)))))'
        )
    lines.append("      )")
    lines.append("    )")
    return "\n".join(lines), half_w, half_h


def write_kicad_sch(path: str) -> None:
    # Build clean embedded lib_symbols so KiCad opens with zero missing-library warnings
    daisy_left = [(str(p), nm) for p, nm, _ in DAISY_PINS[:20]]
    daisy_right = [(str(p), nm) for p, nm, _ in DAISY_PINS[20:]]
    sym_daisy, dw, dh = _box_symbol("DaisySeed_40P", "U", daisy_left, daisy_right, width=25.4)

    sym_opa, ow, oh = _box_symbol(
        "OPA1656_Dual", "U",
        [("3", "IN1+"), ("2", "IN1-"), ("5", "IN2+"), ("6", "IN2-")],
        [("1", "OUT1"), ("7", "OUT2"), ("8", "V+"), ("4", "V-")],
        width=17.78,
    )
    sym_adg, aw, ah = _box_symbol(
        "ADG1436_TSSOP16", "U",
        [("1", "IN1"), ("2", "S1A"), ("3", "D1"), ("4", "S1B"), ("5", "VSS"), ("6", "GND")],
        [("9", "IN2"), ("10", "S2A"), ("11", "D2"), ("12", "S2B"), ("13", "VDD")],
        width=20.32,
    )
    sym_lt, lw, lh = _box_symbol(
        "LT1054", "U",
        [("8", "V+"), ("2", "CAP+"), ("4", "CAP-"), ("3", "GND")],
        [("5", "VOUT"), ("1", "FB/SD"), ("6", "VREF"), ("7", "OSC")],
        width=17.78,
    )
    sym_ldo, ldow, ldoh = _box_symbol(
        "AP2112K_5V", "U",
        [("1", "VIN"), ("3", "EN"), ("2", "GND")],
        [("5", "VOUT")],
        width=15.24,
    )
    sym_lp, lpw, lph = _box_symbol(
        "LP5018_28VSSOP", "U",
        [("1", "VCC"), ("2", "EN"), ("3", "SCL"), ("4", "SDA"), ("5", "ADDR0"), ("6", "ADDR1"), ("7", "IREF"), ("8", "GND")],
        [("9", "RGB0_CHAR"), ("10", "RGB1_MOVE"), ("11", "RGB2_DIFF"), ("12", "RGB3_TEXT"), ("13", "RGB4_ALT"), ("14", "RGB5_PRE")],
        width=22.86,
    )
    sym_pot, pw, ph = _box_symbol("Pot_10kB", "RV", [("1", "CCW"), ("3", "CW")], [("2", "WIPER")], width=10.16)
    sym_sw, sww, swh = _box_symbol("Tact_SW", "SW", [("1", "A")], [("2", "B")], width=10.16)
    sym_conn6, c6w, c6h = _box_symbol(
        "JST_XH_6P", "J",
        [("1", "FX_IN_L"), ("2", "AGND1"), ("3", "FX_IN_R"), ("4", "FX_OUT_L"), ("5", "AGND2"), ("6", "FX_OUT_R")],
        [],
        width=15.24,
    )
    sym_conn2, c2w, c2h = _box_symbol("JST_XH_2P", "J", [("1", "P1"), ("2", "P2")], [], width=12.7)

    out = [
        '(kicad_sch (version 20231120) (generator "RetroPedalGenerator") (generator_version "1.0")',
        f'  (uuid "{uid("root_sheet")}")',
        '  (paper "A3")',
        '  (title_block',
        '    (title "RetroPedal — Daisy Seed 1590XX Stereo Multi-Effect")',
        '    (date "2026-12-31")',
        '    (rev "1.0")',
        '    (company "Retro Study Hardware")',
        '    (comment 1 "Screenless 10-knob, 4-slot reorderable pedal (1590XX, 4-layer PCB)")',
        '    (comment 2 "1M Hi-Z stereo OPA1656 front-end, +/-9VA LT1054, ADG1436 auto 0/-12dB pad, LP5018 RGB LEDs")',
        '  )',
        '  (lib_symbols',
        sym_daisy, sym_opa, sym_adg, sym_lt, sym_ldo, sym_lp, sym_pot, sym_sw, sym_conn6, sym_conn2,
        '  )',
    ]

    def place_sym(lib_name, ref, val, fp, x, y, left_nets, right_nets, hw, hh):
        s_uid = uid(f"sym_{ref}")
        out.append(f'  (symbol (lib_id "RetroPedal:{lib_name}") (at {x:.2f} {y:.2f} 0) (unit 1) (in_bom yes) (on_board yes) (dnp no) (uuid "{s_uid}")')
        out.append(f'    (property "Reference" "{ref}" (at {x:.2f} {y - hh - 2.0:.2f} 0) (effects (font (size 1.27 1.27))))')
        out.append(f'    (property "Value" "{val}" (at {x:.2f} {y + hh + 2.0:.2f} 0) (effects (font (size 1.27 1.27))))')
        out.append(f'    (property "Footprint" "{fp}" (at {x:.2f} {y:.2f} 0) (effects (font (size 1.27 1.27)) hide))')
        out.append(f'    (property "Datasheet" "" (at {x:.2f} {y:.2f} 0) (effects (font (size 1.27 1.27)) hide))')
        out.append(f'    (instances (project "RetroPedal" (path "/{uid("root_sheet")}" (reference "{ref}") (unit 1))))')
        out.append('  )')
        # Add short stub wires + net labels for every connected pin
        pitch = 2.54
        for i, net in enumerate(left_nets):
            if not net:
                continue
            py = y - hh + (i + 1) * pitch
            px1 = x - hw - 2.54
            px2 = px1 - 5.08
            out.append(f'  (wire (pts (xy {px1:.2f} {py:.2f}) (xy {px2:.2f} {py:.2f})) (stroke (width 0) (type default)) (uuid "{uid(f"wl_{ref}_{i}")}"))')
            out.append(f'  (label "{net}" (at {px2:.2f} {py:.2f} 180) (fields_autoplaced yes) (effects (font (size 1.016 1.016)) (justify right bottom)) (uuid "{uid(f"ll_{ref}_{i}")}"))')
        for i, net in enumerate(right_nets):
            if not net:
                continue
            py = y - hh + (i + 1) * pitch
            px1 = x + hw + 2.54
            px2 = px1 + 5.08
            out.append(f'  (wire (pts (xy {px1:.2f} {py:.2f}) (xy {px2:.2f} {py:.2f})) (stroke (width 0) (type default)) (uuid "{uid(f"wr_{ref}_{i}")}"))')
            out.append(f'  (label "{net}" (at {px2:.2f} {py:.2f} 0) (fields_autoplaced yes) (effects (font (size 1.016 1.016)) (justify left bottom)) (uuid "{uid(f"lr_{ref}_{i}")}"))')

    # Zone headers (text notes)
    zones = [
        (30, 22, "1. POWER SUPPLY (9V DC -> +9V_DAISY / +/-9VA / +5V_LED / RELAY TAP)"),
        (30, 118, "2. STEREO ANALOG FRONT-END (1M HI-Z + ADG1436 AUTO 0/-12dB PAD + OUTPUT BUFFERS)"),
        (185, 22, "3. ELECTROSMITH DAISY SEED (40-PIN HEADER)"),
        (300, 22, "4. CONTROLS (10x 10kB POTS + 6x BUTTONS + FS2) & LP5018 RGB LED DRIVER"),
    ]
    for zx, zy, zt in zones:
        out.append(f'  (text "{zt}" (at {zx:.2f} {zy:.2f} 0) (effects (font (size 2.0 2.0) bold) (justify left)) (uuid "{uid("txt_" + zt[:20])}"))')

    # Block 1: Power Supply
    place_sym("JST_XH_2P", "J_PWR", "9V_DC_IN", "Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical",
              45.72, 43.18, ["+9V_RAW", "DGND"], [], c2w, c2h)
    place_sym("JST_XH_2P", "J_RLY_PWR", "RELAY_9V_TAP", "Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical",
              45.72, 66.04, ["+9V_PROT", "DGND"], [], c2w, c2h)
    place_sym("LT1054", "U_NEG", "LT1054", "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm",
              93.98, 48.26, ["+9VA", "CP_POS", "CP_NEG", "AGND"], ["-9V_RAW", "", "", ""], lw, lh)
    place_sym("AP2112K_5V", "U_LDO", "AP2112K-5.0", "Package_TO_SOT_SMD:SOT-23-5",
              93.98, 81.28, ["+9V_PROT", "+9V_PROT", "DGND"], ["+5V_LED"], ldow, ldoh)

    # Block 2: Stereo Analog Front-End
    place_sym("JST_XH_6P", "J_AUD", "RELAY_FX_IO", "Connector_JST:JST_XH_B6B-XH-A_1x06_P2.50mm_Vertical",
              45.72, 152.40, ["FX_IN_L", "AGND", "FX_IN_R", "FX_OUT_L", "AGND", "FX_OUT_R"], [], c6w, c6h)
    place_sym("OPA1656_Dual", "U1", "OPA1656 (Left In/Pad)", "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm",
              96.52, 142.24, ["FX_IN_L_AC", "BUF_OUT_L", "AGND", "PAD_SUM_L"], ["BUF_OUT_L", "ADC_IN_L", "+9VA", "-9VA"], ow, oh)
    place_sym("OPA1656_Dual", "U2", "OPA1656 (Right In/Pad)", "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm",
              96.52, 180.34, ["FX_IN_R_AC", "BUF_OUT_R", "AGND", "PAD_SUM_R"], ["BUF_OUT_R", "ADC_IN_R", "+9VA", "-9VA"], ow, oh)
    place_sym("ADG1436_TSSOP16", "U4", "ADG1436", "Package_SO:TSSOP-16_4.4x5mm_P0.65mm",
              144.78, 160.02, ["PAD_SEL", "PAD_R5_L", "ADC_IN_L", "PAD_R4_L", "-9VA", "AGND"],
              ["PAD_SEL", "PAD_R5_R", "ADC_IN_R", "PAD_R4_R", "+9VA"], aw, ah)
    place_sym("OPA1656_Dual", "U3", "OPA1656 (Stereo Out)", "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm",
              96.52, 223.52, ["DAC_OUT_L", "FX_OUT_L", "DAC_OUT_R", "FX_OUT_R"], ["FX_OUT_L", "FX_OUT_R", "+9VA", "-9VA"], ow, oh)

    # Block 3: Daisy Seed 40-Pin Header
    place_sym("DaisySeed_40P", "U_DAISY", "Daisy_Seed_Rev7", "Connector_PinSocket_2.54mm:PinSocket_2x20_P2.54mm_Vertical",
              228.60, 104.14,
              [net for _, _, net in DAISY_PINS[:20]],
              [net for _, _, net in DAISY_PINS[20:]],
              dw, dh)

    # Block 4: 10 Pots + 6 Buttons + FS2 + LP5018 LED Driver
    pot_names = [
        ("RV1", "POT_CHAR"), ("RV2", "POT_MOVE"), ("RV3", "POT_DIFF"), ("RV4", "POT_TEXT"), ("RV5", "POT_MIX"),
        ("RV6", "POT_TILT"), ("RV7", "POT_DRIFT"), ("RV8", "POT_SENS"), ("RV9", "POT_ECHO"), ("RV10", "POT_OUT"),
    ]
    for i, (ref, net) in enumerate(pot_names):
        col = i % 2
        row = i // 2
        px = 312.42 + col * 43.18
        py = 40.64 + row * 17.78
        place_sym("Pot_10kB", ref, "10kB", "Potentiometer_THT:Potentiometer_Alpha_RD901F-40-00D_Single_Vertical",
                  px, py, ["AGND", "3V3A"], [net], pw, ph)

    btn_names = [
        ("SW1", "BTN_CHAR"), ("SW2", "BTN_MOVE"), ("SW3", "BTN_DIFF"),
        ("SW4", "BTN_TEXT"), ("SW5", "BTN_ALT"), ("SW6", "BTN_PRE"),
    ]
    for i, (ref, net) in enumerate(btn_names):
        col = i % 2
        row = i // 2
        bx = 312.42 + col * 43.18
        by = 139.70 + row * 15.24
        place_sym("Tact_SW", ref, net, "Button_Switch_THT:SW_PUSH_6mm", bx, by, ["DGND"], [net], sww, swh)

    place_sym("JST_XH_2P", "J_FS2", "FS2_CAPTURE", "Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical",
              312.42, 193.04, ["FS_CAPTURE", "DGND"], [], c2w, c2h)
    place_sym("JST_XH_2P", "J_BYP", "BYP_SENSE_OPT", "Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical",
              355.60, 193.04, ["BYP_SENSE", "DGND"], [], c2w, c2h)

    place_sym("LP5018_28VSSOP", "U5", "LP5018", "Package_SO:VSSOP-28_4.4x9.7mm_P0.65mm",
              335.28, 241.30,
              ["3V3D", "3V3D", "I2C1_SCL", "I2C1_SDA", "DGND", "DGND", "IREF_5K1", "DGND"],
              ["LED_CHAR_RGB", "LED_MOVE_RGB", "LED_DIFF_RGB", "LED_TEXT_RGB", "LED_ALT_RGB", "LED_PRE_RGB"],
              lpw, lph)

    out.append('  (sheet_instances (path "/" (page "1")))')
    out.append(")")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")


# ---------------------------------------------------------------------------
# 3. KiCad 8/9 4-Layer PCB (.kicad_pcb) — 98 x 92 mm (<=100x100 JLCPCB tier) for 1590XX
# ---------------------------------------------------------------------------
def write_kicad_pcb(path: str) -> None:
    # Board origin at (50, 50) mm -> spans X: 50..148 (98 mm), Y: 50..142 (92 mm)
    bx0, by0, bw, bh = 50.0, 50.0, 98.0, 92.0
    lines = [
        '(kicad_pcb (version 20240108) (generator "RetroPedalGenerator") (generator_version "1.0")',
        '  (general (thickness 1.6) (legacy_teardrops no))',
        '  (paper "A4")',
        '  (layers',
        '    (0 "F.Cu" signal)',
        '    (1 "In1.Cu" power "GND")',
        '    (2 "In2.Cu" power "PWR")',
        '    (31 "B.Cu" signal)',
        '    (36 "B.SilkS" user "B.Silkscreen")',
        '    (37 "F.SilkS" user "F.Silkscreen")',
        '    (38 "B.Mask" user)',
        '    (39 "F.Mask" user)',
        '    (44 "Edge.Cuts" user)',
        '    (48 "B.Fab" user)',
        '    (49 "F.Fab" user)',
        '  )',
        '  (setup (pad_to_mask_clearance 0.05) (pcbplotparams (layerselection 0x00010fc_ffffffff) (plot_on_all_layers_selection 0x0000000_00000000)))',
        '  (net 0 "")',
        '  (net 1 "AGND")',
        '  (net 2 "DGND")',
        '  (net 3 "+9V_PROT")',
        '  (net 4 "+9VA")',
        '  (net 5 "-9VA")',
        '  (net 6 "+5V_LED")',
        '  (net 7 "3V3D")',
        '  (net 8 "3V3A")',
        # Board outline (98 x 92 mm)
        f'  (gr_rect (start {bx0:.2f} {by0:.2f}) (end {bx0 + bw:.2f} {by0 + bh:.2f}) (stroke (width 0.15) (type solid)) (fill none) (layer "Edge.Cuts") (uuid "{uid("edge_rect")}"))',
        # Analog / Digital partition guide on F.Fab
        f'  (gr_line (start {bx0 + 38.0:.2f} {by0 + 2.0:.2f}) (end {bx0 + 38.0:.2f} {by0 + bh - 2.0:.2f}) (stroke (width 0.2) (type dash)) (layer "F.Fab") (uuid "{uid("zone_div")}"))',
        f'  (gr_text "ANALOG (+/-9VA)" (at {bx0 + 19.0:.2f} {by0 + 3.5:.2f} 0) (layer "F.Fab") (uuid "{uid("z_ana")}") (effects (font (size 1.4 1.4) (thickness 0.22))))',
        f'  (gr_text "DIGITAL (DAISY + LP5018)" (at {bx0 + 68.0:.2f} {by0 + 3.5:.2f} 0) (layer "F.Fab") (uuid "{uid("z_dig")}") (effects (font (size 1.4 1.4) (thickness 0.22))))',
        f'  (gr_text "RetroPedal v1.0 (98x92mm)" (at {bx0 + 49.0:.2f} {by0 + bh - 3.5:.2f} 0) (layer "B.SilkS") (uuid "{uid("title_b")}") (effects (font (size 1.6 1.6) (thickness 0.28)) (justify mirror)))',
    ]

    def add_fp(fp_name, ref, val, x, y, layer, pads, rot=0):
        lines.append(f'  (footprint "{fp_name}" (layer "{layer}") (uuid "{uid("fp_" + ref)}") (at {x:.2f} {y:.2f} {rot})')
        lines.append(f'    (property "Reference" "{ref}" (at 0 -4 0) (layer "{"F.SilkS" if layer == "F.Cu" else "B.SilkS"}") (uuid "{uid("fpr_" + ref)}") (effects (font (size 1 1) (thickness 0.15))))')
        lines.append(f'    (property "Value" "{val}" (at 0 4 0) (layer "{"F.Fab" if layer == "F.Cu" else "B.Fab"}") (uuid "{uid("fpv_" + ref)}") (effects (font (size 1 1) (thickness 0.15))))')
        for pnum, ptype, shape, px, py, sx, sy, drill in pads:
            if ptype == "thru_hole":
                lines.append(f'    (pad "{pnum}" thru_hole {shape} (at {px:.2f} {py:.2f}) (size {sx:.2f} {sy:.2f}) (drill {drill:.2f}) (layers "*.Cu" "*.Mask") (uuid "{uid(f"pad_{ref}_{pnum}")}"))')
            else:
                mlayer = "F.Cu F.Paste F.Mask" if layer == "F.Cu" else "B.Cu B.Paste B.Mask"
                lines.append(f'    (pad "{pnum}" smd {shape} (at {px:.2f} {py:.2f}) (size {sx:.2f} {sy:.2f}) (layers {mlayer}) (uuid "{uid(f"pad_{ref}_{pnum}")}"))')
        lines.append('  )')

    # 4x M3 Mounting Holes (4.0 mm inset from corners)
    for idx, (mx, my) in enumerate([
        (bx0 + 4.0, by0 + 4.0), (bx0 + bw - 4.0, by0 + 4.0),
        (bx0 + 4.0, by0 + bh - 4.0), (bx0 + bw - 4.0, by0 + bh - 4.0),
    ], start=1):
        add_fp("MountingHole:MountingHole_3.2mm_M3", f"H{idx}", "M3", mx, my, "F.Cu",
               [("1", "thru_hole", "circle", 0, 0, 5.2, 5.2, 3.2)])

    # 10x Alpha 9mm Vertical Pots (Top Side — 2 rows x 5 cols, 19.5 mm X pitch, 24.0 mm Y pitch)
    pot_labels = ["CHAR", "MOVE", "DIFF", "TEXT", "MIX", "TILT", "DRIFT", "SENS", "ECHO", "OUT"]
    pot_pads = [
        ("1", "thru_hole", "circle", -2.5, 0, 1.7, 1.7, 1.0),
        ("2", "thru_hole", "circle", 0.0, 0, 1.7, 1.7, 1.0),
        ("3", "thru_hole", "circle", 2.5, 0, 1.7, 1.7, 1.0),
    ]
    for i, lbl in enumerate(pot_labels):
        col = i % 5
        row = i // 5
        px = bx0 + 10.0 + col * 19.5
        py = by0 + 20.0 + row * 24.0
        add_fp("Potentiometer_THT:Potentiometer_Alpha_RD901F-40-00D_Single_Vertical",
               f"RV{i + 1}", lbl, px, py, "F.Cu", pot_pads)

    # Row 3: 6x Omron B3F-1052 + 6x Common-Anode RGB LEDs (15.6 mm X pitch, 12.5 mm LED-to-SW)
    btn_labels = ["CHAR", "MOVE", "DIFF", "TEXT", "ALT", "PRE"]
    sw_pads = [
        ("1", "thru_hole", "circle", -3.25, -2.25, 1.8, 1.8, 1.0),
        ("2", "thru_hole", "circle", 3.25, -2.25, 1.8, 1.8, 1.0),
        ("3", "thru_hole", "circle", -3.25, 2.25, 1.8, 1.8, 1.0),
        ("4", "thru_hole", "circle", 3.25, 2.25, 1.8, 1.8, 1.0),
    ]
    rgb_pads = [
        ("1", "thru_hole", "rect", -1.905, 0, 0.95, 1.6, 0.65),
        ("2", "thru_hole", "oval", -0.635, 0, 0.95, 1.6, 0.65),
        ("3", "thru_hole", "oval", 0.635, 0, 0.95, 1.6, 0.65),
        ("4", "thru_hole", "oval", 1.905, 0, 0.95, 1.6, 0.65),
    ]
    for i, lbl in enumerate(btn_labels):
        sx = bx0 + 10.0 + i * 15.6
        sy = by0 + 74.5
        add_fp("Button_Switch_THT:SW_PUSH_6mm", f"SW{i + 1}", lbl, sx, sy, "F.Cu", sw_pads)
        add_fp("LED_THT:LED_D5.0mm-4_RGB", f"D{i + 1}", f"RGB_{lbl}", sx, sy - 12.5, "F.Cu", rgb_pads)

    # Bottom Side: Daisy Seed 2x20-pin 2.54 mm headers — centered in the clear corridor between Row 1 (Y=20) & Row 2 (Y=44)!
    daisy_pads = []
    for p in range(20):
        px = -24.13 + p * 2.54
        daisy_pads.append((str(p + 1), "thru_hole", "circle", px, -7.62, 1.7, 1.7, 1.0))
        daisy_pads.append((str(40 - p), "thru_hole", "circle", px, 7.62, 1.7, 1.7, 1.0))
    add_fp("Connector_PinSocket_2.54mm:PinSocket_2x20_P2.54mm_Vertical",
           "U_DAISY", "Daisy_Seed_Rev7", bx0 + 66.0, by0 + 32.0, "B.Cu", daisy_pads)

    # Bottom Side: Analog ICs & LED Driver — placed strictly in clear open corridors (ZERO THT/SMD overlap)
    soic8 = [
        (str(i + 1), "smd", "roundrect", -2.7, -1.905 + i * 1.27, 1.5, 0.6, 0) for i in range(4)
    ] + [
        (str(8 - i), "smd", "roundrect", 2.7, -1.905 + i * 1.27, 1.5, 0.6, 0) for i in range(4)
    ]
    tssop16 = [
        (str(i + 1), "smd", "roundrect", -2.9, -2.275 + i * 0.65, 1.4, 0.4, 0) for i in range(8)
    ] + [
        (str(16 - i), "smd", "roundrect", 2.9, -2.275 + i * 0.65, 1.4, 0.4, 0) for i in range(8)
    ]
    add_fp("Package_SO:SOIC-8_3.9x4.9mm_P1.27mm", "U1", "OPA1656_L", bx0 + 18.0, by0 + 32.0, "B.Cu", soic8)
    add_fp("Package_SO:TSSOP-16_4.4x5mm_P0.65mm", "U4", "ADG1436", bx0 + 31.0, by0 + 32.0, "B.Cu", tssop16)
    add_fp("Package_SO:SOIC-8_3.9x4.9mm_P1.27mm", "U2", "OPA1656_R", bx0 + 18.0, by0 + 53.0, "B.Cu", soic8)
    add_fp("Package_SO:SOIC-8_3.9x4.9mm_P1.27mm", "U3", "OPA1656_OUT", bx0 + 31.0, by0 + 53.0, "B.Cu", soic8)
    add_fp("Package_SO:SOIC-8_3.9x4.9mm_P1.27mm", "U_NEG", "LT1054", bx0 + 39.0, by0 + 10.5, "B.Cu", soic8)
    add_fp("Package_SO:TSSOP-16_4.4x5mm_P0.65mm", "U5", "LP5018", bx0 + 64.0, by0 + 53.0, "B.Cu", tssop16)

    # Bottom Side: JST-XH Headers (Top edge for Audio & Power, Bottom edge for FS2 & BYP)
    def jst_pads(n):
        return [(str(i + 1), "thru_hole", "rect" if i == 0 else "circle",
                 -((n - 1) * 1.25) + i * 2.5, 0, 1.7, 1.7, 0.9) for i in range(n)]

    add_fp("Connector_JST:JST_XH_B6B-XH-A_1x06_P2.50mm_Vertical", "J_AUD", "FX_IO", bx0 + 21.0, by0 + 9.0, "B.Cu", jst_pads(6))
    add_fp("Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical", "J_PWR", "9V_IN", bx0 + 56.0, by0 + 9.0, "B.Cu", jst_pads(2))
    add_fp("Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical", "J_RLY_PWR", "RLY_9V", bx0 + 68.0, by0 + 9.0, "B.Cu", jst_pads(2))
    add_fp("Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical", "J_BYP", "BYP_SENSE", bx0 + 25.6, by0 + 85.0, "B.Cu", jst_pads(2))
    add_fp("Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical", "J_FS2", "FS2", bx0 + 72.4, by0 + 85.0, "B.Cu", jst_pads(2))

    lines.append(")")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")


# ---------------------------------------------------------------------------
# 4. Complete BOM CSV
# ---------------------------------------------------------------------------
def write_bom(path: str) -> None:
    rows = [
        ["Designator", "Qty", "Value", "Footprint", "MPN / Part", "Notes"],
        ["U_DAISY", 1, "Daisy Seed Rev7", "2x20 2.54mm Socket", "Electrosmith Daisy Seed", "Mount on low-profile female headers"],
        ["U1,U2,U3", 3, "OPA1656", "SOIC-8", "OPA1656IDR", "Low-noise FET-input dual op-amp (+/-9VA)"],
        ["U4", 1, "ADG1436", "TSSOP-16", "ADG1436BRUZ", "Dual SPDT +/-9V analog switch (0/-12dB pad)"],
        ["U_NEG", 1, "LT1054", "SOIC-8", "LT1054IS8", "25 kHz charge pump for -9VA rail"],
        ["U_LDO", 1, "AP2112K-5.0", "SOT-23-5", "AP2112K-5.0TRG1", "Dedicated 5V/600mA LDO for RGB LED anodes"],
        ["U5", 1, "LP5018", "VSSOP-28", "LP5018RSMR / LP5018DGS", "18-ch 29kHz PWM RGB LED driver (alt: TLC59116)"],
        ["Q1", 1, "AO3401A", "SOT-23", "AO3401A", "P-MOSFET reverse polarity protection"],
        ["D_Z1", 1, "BZT52C10", "SOD-123", "BZT52C10", "10V Zener for Q1 Vgs clamp"],
        ["D_TVS", 1, "SMBJ15A", "SMB", "SMBJ15A", "Input ESD / overvoltage protection"],
        ["D_CLAMP1,D_CLAMP2", 2, "BAT54S", "SOT-23", "BAT54S", "Dual Schottky ADC protection clamp to 3V3A/AGND"],
        ["FB1", 1, "220R @ 100MHz", "0805", "BLM21PG221SN1D", "2A ferrite bead isolating Daisy VIN"],
        ["RV1-RV10", 10, "10kB Linear", "Alpha 9mm Vertical", "RD901F-40-15F-B10K", "10 panel potentiometers (D15-D24)"],
        ["SW1-SW6", 6, "Tactile 6x6mm Tall", "THT 6x6mm", "Omron B3F-1052", "7.3mm tall projected-stem tact for B32 cap (D0-D5)"],
        ["CAP1-CAP6", 6, "6mm Round Cap", "Snap-on 6mm", "Omron B32-1010", "Snap-on round cap (~13mm total height -> ~4.5mm above 1590XX lid; 6.5mm drill)"],
        ["D1-D6", 6, "RGB Common Anode", "5mm 4-pin THT", "5mm Diffused CA RGB", "Anodes to +5V_LED, cathodes to LP5018 OUT0-17; solder at ~8.5mm height into 5mm bezels"],
        ["BZ1-BZ6", 6, "5mm LED Bezel", "Panel 8mm", "Musikding 5mm Chrome/Black Bezel", "Panel mount bezels for D1-D6 (8.0mm drill, 8.5mm above SW1-SW6)"],
        ["C_IN_L,C_IN_R", 2, "1uF / 50V Film", "5mm Pitch Film", "WIMA MKS2 1uF", "Input DC blocking (0.16 Hz HPF with 1M)"],
        ["C_OUT_L,C_OUT_R", 2, "10uF / 25V NP", "Radial 5mm", "Nichicon UES1E100MEM", "Output DC blocking (non-polar)"],
        ["C_BULK1", 1, "220uF / 25V", "Radial 8mm", "Panasonic FR 220uF", "Main 9V bulk reservoir"],
        ["C_P1,C_CP2,C_N1", 3, "100uF / 25V", "Radial 6.3mm", "Panasonic FR 100uF", "+/-9VA RC filter & charge pump reservoir"],
        ["C_D1", 1, "47uF / 25V", "Radial 5mm", "Panasonic FR 47uF", "Daisy VIN decoupling"],
        ["C_CP1,C_LDO1,C_LDO2", 3, "10uF / 25V", "0805 X5R", "10uF 25V", "LT1054 flying cap & 5V LDO caps"],
        ["C_DECOUP", 26, "100nF / 50V", "0805 X7R", "100nF X7R", "IC decoupling, 10x pot filters, 7x button debounce"],
        ["C_RF_L,C_RF_R", 2, "220pF C0G", "0805", "220pF NP0/C0G", "Input RF low-pass filter"],
        ["C_FB_L,C_FB_R", 2, "150pF C0G", "0805", "150pF NP0/C0G", "Pad stage ultrasonic roll-off"],
        ["R_IN_L,R_IN_R", 2, "1M 1%", "0805", "1M 1%", "Always-on Hi-Z input impedance"],
        ["R_G1,R_O1-R_O4", 5, "100k 1%", "0805", "100k 1%", "MOSFET gate + output bias/anti-pop pull-downs"],
        ["R_P3-R_P6,R_PAD_PD,R_EN", 6, "10k 1%", "0805", "10k 1%", "Pad stage 0dB resistors, D8 pull-down, LP5018 EN"],
        ["R_I2C1,R_I2C2", 2, "4.7k 1%", "0805", "4.7k 1%", "I2C1 SCL/SDA pull-ups to 3V3D"],
        ["R_IREF", 1, "5.1k 1%", "0805", "5.1k 1%", "LP5018 constant-current ref (~15 mA/ch)"],
        ["R_PAD_L,R_PAD_R", 2, "2.49k 1%", "0805", "2.49k 1%", "Pad stage -12.1 dB feedback resistors"],
        ["R_RF_L,R_RF_R", 2, "1k 1%", "0805", "1k 1%", "Input series protection / RF filter"],
        ["R_ADC_L,R_ADC_R,R_OUT_L,R_OUT_R", 4, "100R 1%", "0805", "100R 1%", "ADC clamp series & output isolation"],
        ["R_P1,R_N1", 2, "10R 1/4W", "0805/1206", "10R 1%", "+/-9VA RC filter series resistors"],
        ["J_AUD", 1, "JST-XH 6-pin", "2.5mm THT", "B6B-XH-A", "FX_IN L/R & FX_OUT L/R to Relay Bypass board"],
        ["J_PWR,J_RLY_PWR,J_FS2,J_BYP", 4, "JST-XH 2-pin", "2.5mm THT", "B2B-XH-A", "9V in, Relay 9V tap, FS2, optional Bypass sense"],
        ["ENC", 1, "1590XX Natural", "145x121x39mm", "Musikding 1590XX", "Standard natural aluminum enclosure"],
    ]
    with open(path, "w", newline="", encoding="utf-8") as f:
        csv.writer(f).writerows(rows)


# ---------------------------------------------------------------------------
# 5. Pure-Vector A3 Landscape One-Sheet Schematic PDF
# ---------------------------------------------------------------------------
class VectorPDF:
    """Minimal lossless PDF 1.4 vector writer (A3 landscape: 1190.55 x 841.89 pt)."""

    def __init__(self, width=1190.55, height=841.89):
        self.w = width
        self.h = height
        self.cmds = []

    def _y(self, y_top: float) -> float:
        return self.h - y_top

    @staticmethod
    def _esc(s: str) -> str:
        return s.replace("\\", "\\\\").replace("(", "\\(").replace(")", "\\)")

    def color_stroke(self, r, g, b):
        self.cmds.append(f"{r:.3f} {g:.3f} {b:.3f} RG")

    def color_fill(self, r, g, b):
        self.cmds.append(f"{r:.3f} {g:.3f} {b:.3f} rg")

    def line_width(self, w):
        self.cmds.append(f"{w:.2f} w")

    def line(self, x1, y1, x2, y2):
        self.cmds.append(f"{x1:.2f} {self._y(y1):.2f} m {x2:.2f} {self._y(y2):.2f} l S")

    def rect(self, x, y, w, h, fill=False, stroke=True):
        op = "B" if (fill and stroke) else ("f" if fill else "S")
        self.cmds.append(f"{x:.2f} {self._y(y + h):.2f} {w:.2f} {h:.2f} re {op}")

    def text(self, x, y, s, size=8.0, font="F1", align="left"):
        # Approximate string width for right/center alignment
        est_w = len(s) * size * (0.56 if font == "F3" else 0.50)
        if align == "right":
            x -= est_w
        elif align == "center":
            x -= est_w * 0.5
        self.cmds.append(f"BT /{font} {size:.1f} Tf 1 0 0 1 {x:.2f} {self._y(y):.2f} Tm ({self._esc(s)}) Tj ET")

    def save(self, path: str):
        stream = ("\n".join(self.cmds) + "\n").encode("latin-1", errors="replace")
        comp = zlib.compress(stream, 9)
        objs = [
            b"1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n",
            b"2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n",
            (f"3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {self.w:.2f} {self.h:.2f}] "
             f"/Resources << /Font << /F1 4 0 R /F2 5 0 R /F3 6 0 R >> >> /Contents 7 0 R >>\nendobj\n").encode(),
            b"4 0 obj\n<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>\nendobj\n",
            b"5 0 obj\n<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold >>\nendobj\n",
            b"6 0 obj\n<< /Type /Font /Subtype /Type1 /BaseFont /Courier >>\nendobj\n",
            b"7 0 obj\n<< /Length " + str(len(comp)).encode() + b" /Filter /FlateDecode >>\nstream\n" + comp + b"\nendstream\nendobj\n",
        ]
        out = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")
        offsets = [0]
        for o in objs:
            offsets.append(len(out))
            out.extend(o)
        xref_pos = len(out)
        out.extend(f"xref\n0 {len(objs) + 1}\n0000000000 65535 f \n".encode())
        for off in offsets[1:]:
            out.extend(f"{off:010d} 00000 n \n".encode())
        out.extend(
            f"trailer\n<< /Size {len(objs) + 1} /Root 1 0 R >>\nstartxref\n{xref_pos}\n%%EOF\n".encode()
        )
        with open(path, "wb") as f:
            f.write(out)


def write_schematic_pdf(path: str) -> None:
    pdf = VectorPDF()

    # Outer border & title block (A3 landscape: 1190.55 x 841.89 pt)
    pdf.color_fill(1, 1, 1)
    pdf.rect(0, 0, pdf.w, pdf.h, fill=True, stroke=False)
    pdf.color_stroke(0.15, 0.18, 0.24)
    pdf.line_width(1.4)
    pdf.rect(20, 20, pdf.w - 40, pdf.h - 40)
    pdf.line_width(0.6)
    pdf.rect(24, 24, pdf.w - 48, pdf.h - 48)

    # Title block (bottom right)
    tx, ty, tw, th = pdf.w - 374, pdf.h - 92, 350, 68
    pdf.color_fill(0.96, 0.97, 0.99)
    pdf.rect(tx, ty, tw, th, fill=True, stroke=True)
    pdf.color_fill(0.10, 0.14, 0.22)
    pdf.text(tx + 10, ty + 18, "RETROPEDAL - DAISY SEED 1590XX STEREO MULTI-EFFECT", size=10.5, font="F2")
    pdf.text(tx + 10, ty + 32, "Sheet 1 of 1 | Rev 1.0 | 4-Layer PCB (110 x 98 mm) | Musikding 1590XX", size=8.0, font="F1")
    pdf.text(tx + 10, ty + 45, "1M Hi-Z Stereo OPA1656 | +/-9VA LT1054 | ADG1436 Auto 0/-12dB Pad", size=7.8, font="F1")
    pdf.text(tx + 10, ty + 58, "10x Alpha 9mm 10kB Pots | 6x Tact + FS2 | TI LP5018 29kHz RGB Driver", size=7.8, font="F1")

    def zone_box(x, y, w, h, title, bg=(0.985, 0.99, 1.0)):
        pdf.color_fill(*bg)
        pdf.color_stroke(0.65, 0.72, 0.82)
        pdf.line_width(0.8)
        pdf.rect(x, y, w, h, fill=True, stroke=True)
        pdf.color_fill(0.12, 0.22, 0.38)
        pdf.rect(x, y, w, 18, fill=True, stroke=False)
        pdf.color_fill(1, 1, 1)
        pdf.text(x + 8, y + 12.5, title, size=8.5, font="F2")

    def ic_box(x, y, w, h, ref, val, left_pins, right_pins, body_fill=(1.0, 0.98, 0.90)):
        pdf.color_fill(*body_fill)
        pdf.color_stroke(0.55, 0.15, 0.15)
        pdf.line_width(1.0)
        pdf.rect(x, y, w, h, fill=True, stroke=True)
        pdf.color_fill(0.45, 0.08, 0.08)
        pdf.text(x + 4, y - 4, f"{ref}  {val}", size=8.0, font="F2")
        # Pins
        pdf.line_width(0.75)
        if left_pins:
            step = h / (len(left_pins) + 1)
            for i, (num, pname, net) in enumerate(left_pins):
                py = y + (i + 1) * step
                pdf.color_stroke(0.05, 0.45, 0.18)
                pdf.line(x - 16, py, x, py)
                pdf.color_fill(0.25, 0.25, 0.25)
                pdf.text(x + 3, py + 2.5, f"{num}:{pname}", size=6.6, font="F3")
                if net:
                    pdf.color_fill(0.02, 0.35, 0.15)
                    pdf.text(x - 19, py + 2.5, net, size=6.8, font="F3", align="right")
        if right_pins:
            step = h / (len(right_pins) + 1)
            for i, (num, pname, net) in enumerate(right_pins):
                py = y + (i + 1) * step
                pdf.color_stroke(0.05, 0.45, 0.18)
                pdf.line(x + w, py, x + w + 16, py)
                pdf.color_fill(0.25, 0.25, 0.25)
                pdf.text(x + w - 3, py + 2.5, f"{pname}:{num}", size=6.6, font="F3", align="right")
                if net:
                    pdf.color_fill(0.02, 0.35, 0.15)
                    pdf.text(x + w + 19, py + 2.5, net, size=6.8, font="F3", align="left")

    # -----------------------------------------------------------------------
    # ZONE 1: POWER SUPPLY (Top Left)
    # -----------------------------------------------------------------------
    zone_box(34, 34, 435, 250, "1. POWER SUPPLY  (9V DC Center-Neg >=500mA -> +9V_DAISY / +/-9VA / +5V_LED)", (0.99, 0.985, 0.98))
    ic_box(84, 66, 76, 48, "J_PWR", "9V DC",
           [("1", "+", "+9V_RAW"), ("2", "-", "DGND")],
           [("Q1", "AO3401A", "+9V_PROT")], body_fill=(0.95, 0.97, 1.0))

    ic_box(276, 66, 92, 72, "U_NEG", "LT1054 (-9VA)",
           [("8", "V+", "+9VA"), ("2", "CAP+", "10uF+"), ("4", "CAP-", "10uF-"), ("3", "GND", "AGND")],
           [("5", "VOUT", "-9V_RAW"), ("1", "FB", "NC"), ("6", "VREF", "NC"), ("7", "OSC", "NC")])

    pdf.color_fill(0.2, 0.2, 0.25)
    pdf.text(44, 152, "Protection: Q1 AO3401A + D_Z1 (10V) + R_G1 (100k) + SMBJ15A TVS | Bulk: 220uF + 100nF", size=6.7)
    pdf.text(44, 163, "Relay Tap (J_RLY_PWR): +9V_PROT & DGND | Digital: FB1 (BLM21PG221) -> +9V_DAISY (47uF/100nF)", size=6.7)
    pdf.text(44, 174, "Analog +9VA: R_P1 (10R) + 100uF/100nF | Analog -9VA: -9V_RAW (100uF) -> R_N1 (10R) + 100uF/100nF", size=6.7)

    ic_box(92, 198, 92, 62, "U_LDO", "AP2112K-5.0",
           [("1", "VIN", "+9V_PROT"), ("3", "EN", "+9V_PROT"), ("2", "GND", "DGND")],
           [("5", "VOUT", "+5V_LED")])
    pdf.color_fill(0.2, 0.2, 0.25)
    pdf.text(244, 215, "Dedicated 5V/600mA LDO for 6x RGB LED anodes", size=7.1, font="F2")
    pdf.text(244, 227, "Decoupling: 10uF in, 10uF + 100nF out to DGND", size=6.8)
    pdf.text(244, 239, "Keeps ~150mA LED current off Daisy 3V3A/3V3D", size=6.8)
    pdf.text(244, 255, "Star GND: AGND & DGND joined at Daisy Pins 20/40", size=7.0, font="F2")

    # -----------------------------------------------------------------------
    # ZONE 2: STEREO ANALOG FRONT-END (Bottom Left)
    # -----------------------------------------------------------------------
    zone_box(34, 294, 435, 514, "2. STEREO ANALOG FRONT-END  (1M Hi-Z + ADG1436 Auto 0/-12dB Pad + Out Buffers)", (0.985, 0.995, 0.985))
    ic_box(92, 330, 82, 102, "J_AUD", "FX I/O (6P)",
           [("1", "IN_L", "FX_IN_L"), ("2", "GND", "AGND"), ("3", "IN_R", "FX_IN_R"),
            ("4", "OUT_L", "FX_OUT_L"), ("5", "GND", "AGND"), ("6", "OUT_R", "FX_OUT_R")],
           [], body_fill=(0.94, 0.97, 1.0))

    ic_box(306, 330, 96, 98, "U1", "OPA1656 (LEFT)",
           [("3", "IN1+", "FX_IN_L (1uF)"), ("2", "IN1-", "BUF_OUT_L"),
            ("5", "IN2+", "AGND"), ("6", "IN2-", "PAD_SUM_L")],
           [("1", "OUT1", "BUF_OUT_L"), ("7", "OUT2", "PAD_OUT_L"),
            ("8", "V+", "+9VA"), ("4", "V-", "-9VA")])

    ic_box(306, 456, 96, 98, "U2", "OPA1656 (RIGHT)",
           [("3", "IN1+", "FX_IN_R (1uF)"), ("2", "IN1-", "BUF_OUT_R"),
            ("5", "IN2+", "AGND"), ("6", "IN2-", "PAD_SUM_R")],
           [("1", "OUT1", "BUF_OUT_R"), ("7", "OUT2", "PAD_OUT_R"),
            ("8", "V+", "+9VA"), ("4", "V-", "-9VA")])

    ic_box(84, 466, 86, 118, "U4", "ADG1436 (TSSOP16)",
           [("1", "IN1", "PAD_SEL"), ("2", "S1A", "2.49k L"), ("3", "D1", "PAD_OUT_L"),
            ("4", "S1B", "10k L"), ("5", "VSS", "-9VA"), ("6", "GND", "AGND")],
           [("9", "IN2", "PAD_SEL"), ("10", "S2A", "2.49k R"), ("11", "D2", "PAD_OUT_R"),
            ("12", "S2B", "10k R"), ("13", "VDD", "+9VA")])

    ic_box(306, 600, 96, 96, "U3", "OPA1656 (OUT L/R)",
           [("3", "IN1+", "DAC_OUT_L"), ("2", "IN1-", "FX_OUT_L"),
            ("5", "IN2+", "DAC_OUT_R"), ("6", "IN2-", "FX_OUT_R")],
           [("1", "OUT1", "FX_OUT_L"), ("7", "OUT2", "FX_OUT_R"),
            ("8", "V+", "+9VA"), ("4", "V-", "-9VA")])

    pdf.color_fill(0.18, 0.22, 0.18)
    pdf.text(44, 720, "Stage 1 (Hi-Z): 1uF WIMA film -> 1k + 220pF RF LPF + 1M to AGND -> Unity buffer (+/-7.5V headroom).", size=6.9)
    pdf.text(44, 732, "Stage 2 (Auto Pad): Inverting 10k in; ADG1436 switches 10k (0dB, D8=LOW) vs 2.49k (-12.1dB, D8=HIGH) || 150pF.", size=6.9)
    pdf.text(44, 744, "ADC Clamp: PAD_OUT_L/R -> 100R -> BAT54S clamp (3V3A/AGND) -> Daisy Audio In 1/2 (firmware flips polarity).", size=6.9)
    pdf.text(44, 756, "Stage 3 (Out): Daisy Audio Out 1/2 -> 10uF NP + 100k to AGND -> Unity buffer -> 100R + 100k pull-down -> Relay board.", size=6.9)
    pdf.text(44, 768, "Mono->Stereo: Normal IN R switched jack lug to IN L tip on enclosure/relay board.", size=6.9, font="F2")
    pdf.text(44, 782, "All op-amp rails decoupled with 100nF X7R to AGND right at pins 4 & 8.", size=6.8)

    # -----------------------------------------------------------------------
    # ZONE 3: DAISY SEED 40-PIN HEADER (Center)
    # -----------------------------------------------------------------------
    zone_box(482, 34, 300, 690, "3. ELECTROSMITH DAISY SEED (40-PIN HEADER)", (0.985, 0.99, 1.0))
    daisy_l = [(str(p), nm, net) for p, nm, net in DAISY_PINS[:20]]
    daisy_r = [(str(p), nm, net) for p, nm, net in DAISY_PINS[20:]]
    ic_box(556, 76, 152, 575, "U_DAISY", "Daisy Seed Rev7 (STM32H750)", daisy_l, daisy_r, body_fill=(0.94, 0.96, 1.0))
    pdf.color_fill(0.55, 0.12, 0.12)
    pdf.text(492, 672, "WARNING: D17, D18, D21, D22, D23 are 3.3V-tolerant ONLY!", size=7.2, font="F2")
    pdf.color_fill(0.2, 0.2, 0.25)
    pdf.text(492, 685, "Power pots strictly from Pin 21 (3V3A) & Pin 20 (AGND).", size=7.0)
    pdf.text(492, 697, "Pin 38 (3V3D) supplies LP5018 VCC & 4.7k I2C1 pull-ups only.", size=7.0)
    pdf.text(492, 709, "D9-D10, D13-D14, D25-D30 broken out to spare expansion header.", size=7.0)

    # -----------------------------------------------------------------------
    # ZONE 4: CONTROLS & LP5018 RGB LED DRIVER (Right)
    # -----------------------------------------------------------------------
    zone_box(795, 34, 362, 690, "4. CONTROLS (10x 10kB POTS, 6x BTNS, FS2) & LP5018 LEDs", (0.995, 0.99, 0.975))

    # 10 Potentiometers compact table/diagram
    pdf.color_fill(0.15, 0.18, 0.25)
    pdf.text(808, 68, "10x Alpha 9mm 10kB Linear Pots (Pin 1=AGND, Pin 3=3V3A, Wiper+100nF -> ADC)", size=7.2, font="F2")
    pots_info = [
        ("RV1", "CHAR", "D15/A0"), ("RV2", "MOVE", "D16/A1"), ("RV3", "DIFF", "D17/A2"),
        ("RV4", "TEXT", "D18/A3"), ("RV5", "MIX", "D19/A4"),
        ("RV6", "TILT", "D20/A5"), ("RV7", "DRIFT", "D21/A6"), ("RV8", "SENS", "D22/A7"),
        ("RV9", "ECHO", "D23/A8"), ("RV10", "OUT", "D24/A9"),
    ]
    for i, (ref, name, pin) in enumerate(pots_info):
        col = i % 2
        row = i // 2
        px = 808 + col * 172
        py = 80 + row * 24
        pdf.color_fill(1.0, 0.99, 0.94)
        pdf.color_stroke(0.6, 0.45, 0.2)
        pdf.line_width(0.7)
        pdf.rect(px, py, 160, 19, fill=True, stroke=True)
        pdf.color_fill(0.2, 0.15, 0.05)
        pdf.text(px + 5, py + 12.5, f"{ref:<4} {name:<6} -> {pin} (+100nF)", size=7.0, font="F3")

    # 6 Tactile Switches + FS2 + BYP_SENSE
    pdf.color_fill(0.15, 0.18, 0.25)
    pdf.text(808, 218, "6x Tactile Buttons + FS2 + Optional Bypass Sense (Active-Low to DGND + 100nF)", size=7.2, font="F2")
    sw_info = [
        ("SW1", "BTN_CHAR", "D0"), ("SW2", "BTN_MOVE", "D1"), ("SW3", "BTN_DIFF", "D2"),
        ("SW4", "BTN_TEXT", "D3"), ("SW5", "BTN_ALT", "D4"), ("SW6", "BTN_PRE", "D5"),
        ("J_FS2", "FS_CAPTURE", "D6"), ("J_BYP", "BYP_SENSE", "D7 (10k)"),
    ]
    for i, (ref, net, pin) in enumerate(sw_info):
        col = i % 2
        row = i // 2
        bx = 808 + col * 172
        by = 228 + row * 22
        pdf.color_fill(0.95, 0.97, 1.0)
        pdf.color_stroke(0.3, 0.45, 0.65)
        pdf.line_width(0.7)
        pdf.rect(bx, by, 160, 18, fill=True, stroke=True)
        pdf.color_fill(0.1, 0.18, 0.3)
        pdf.text(bx + 5, by + 12, f"{ref:<5} {net:<10} -> {pin}", size=6.9, font="F3")

    # LP5018 RGB LED Driver
    ic_box(878, 355, 134, 178, "U5", "TI LP5018 (I2C 0x28)",
           [("VCC", "3V3D", "3V3D (100nF)"), ("EN", "10k", "3V3D"),
            ("SCL", "I2C1", "I2C1_SCL (4.7k)"), ("SDA", "I2C1", "I2C1_SDA (4.7k)"),
            ("ADDR0", "GND", "DGND"), ("ADDR1", "GND", "DGND"),
            ("IREF", "5.1k", "DGND (~15mA)"), ("GND", "PAD", "DGND")],
           [("0-2", "LED0", "D1 RGB_CHAR"), ("3-5", "LED1", "D2 RGB_MOVE"),
            ("6-8", "LED2", "D3 RGB_DIFF"), ("9-11", "LED3", "D4 RGB_TEXT"),
            ("12-14", "LED4", "D5 RGB_ALT"), ("15-17", "LED5", "D6 RGB_PRE")])

    pdf.color_fill(0.2, 0.2, 0.25)
    pdf.text(808, 554, "All 6 Common-Anode RGB LEDs (D1-D6): Common Anodes -> +5V_LED.", size=7.0, font="F2")
    pdf.text(808, 566, "29 kHz ultrasonic PWM = zero whine in high-gain guitar signal path.", size=6.9)
    pdf.text(808, 578, "Hand-solder alt: TLC59116 (TSSOP-28, 97 kHz, REXT=1.2k) for 4x RGB + 4x mono.", size=6.9)

    # 1590XX PCB Mechanical Summary Box (bottom of Zone 4)
    pdf.color_fill(0.96, 0.98, 0.96)
    pdf.color_stroke(0.35, 0.55, 0.4)
    pdf.line_width(0.8)
    pdf.rect(808, 594, 336, 118, fill=True, stroke=True)
    pdf.color_fill(0.1, 0.28, 0.15)
    pdf.text(816, 610, "1590XX PCB MECHANICAL & STACKUP PLAN (110 x 98 mm, 4-Layer)", size=7.6, font="F2")
    pdf.color_fill(0.15, 0.2, 0.15)
    pdf.text(816, 624, "- Stackup: L1 Sig/Controls | L2 Solid GND | L3 Power | L4 Sig/ICs/Daisy", size=6.9)
    pdf.text(816, 636, "- Pot Grid: 2x5 Alpha 9mm, 21.5mm X pitch, 26mm Y pitch (centered)", size=6.9)
    pdf.text(816, 648, "- Row 3: 6x Omron B3F-1052 + B32-1010 cap (13mm H, 6.5mm drill) + 5mm RGB LEDs", size=6.9)
    pdf.text(816, 660, "- Stack Height: 10mm pot + 1.6mm PCB + 14.5mm Daisy = ~26mm (<34mm ID)", size=6.9)
    pdf.text(816, 672, "- Top Clearance: ~19mm for 4x 1/4\" jacks + DC | Bottom: ~27mm FS1/FS2/Relay", size=6.9)
    pdf.text(816, 684, "- Partition: Analog Top-Left (U1-U4, LT1054) | Digital Bottom-Right (Daisy, U5)", size=6.9)
    pdf.text(816, 696, "- Mounting: 4x M3 holes inset 4.5mm from PCB corners", size=6.9)

    pdf.save(path)


def write_drill_template_pdf(path: str) -> None:
    """True 1:1 scale A4 portrait drill template PDF for Musikding 1590XX (121 x 145 mm)."""
    MM = 72.0 / 25.4  # exact PDF points per millimeter
    pdf = VectorPDF(width=210.0 * MM, height=297.0 * MM)

    def circle(cx_pt, cy_pt, r_pt):
        # 4-segment cubic Bezier circle approximation
        k = 0.55228475 * r_pt
        x, y = cx_pt, pdf._y(cy_pt)
        pdf.cmds.append(
            f"{x + r_pt:.2f} {y:.2f} m "
            f"{x + r_pt:.2f} {y + k:.2f} {x + k:.2f} {y + r_pt:.2f} {x:.2f} {y + r_pt:.2f} c "
            f"{x - k:.2f} {y + r_pt:.2f} {x - r_pt:.2f} {y + k:.2f} {x - r_pt:.2f} {y:.2f} c "
            f"{x - r_pt:.2f} {y - k:.2f} {x - k:.2f} {y - r_pt:.2f} {x:.2f} {y - r_pt:.2f} c "
            f"{x + k:.2f} {y - r_pt:.2f} {x + r_pt:.2f} {y - k:.2f} {x + r_pt:.2f} {y:.2f} c S"
        )

    def hole(origin_x_mm, origin_y_mm, x_mm, y_mm, dia_mm, label, label_above=False):
        cx = (origin_x_mm + x_mm) * MM
        cy = (origin_y_mm + y_mm) * MM
        r = (dia_mm * 0.5) * MM
        pdf.color_stroke(0.1, 0.1, 0.1)
        pdf.line_width(0.8)
        circle(cx, cy, r)
        # Center-punch crosshair
        pdf.color_stroke(0.8, 0.1, 0.1)
        pdf.line_width(0.5)
        cr = r + 2.2 * MM
        pdf.line(cx - cr, cy, cx + cr, cy)
        pdf.line(cx, cy - cr, cx, cy + cr)
        pdf.color_fill(0.1, 0.1, 0.15)
        ly = cy - r - 2.2 * MM if label_above else cy + r + 3.2 * MM
        pdf.text(cx, ly, label, size=6.2, font="F2", align="center")

    # White page
    pdf.color_fill(1, 1, 1)
    pdf.rect(0, 0, pdf.w, pdf.h, fill=True, stroke=False)

    # Header
    pdf.color_fill(0.1, 0.14, 0.22)
    pdf.text(15 * MM, 14 * MM, "RETROPEDAL - MUSIKDING 1590XX TRUE 1:1 DRILL TEMPLATE (PRINT AT 100% / NO SCALING)", size=10.0, font="F2")
    pdf.text(15 * MM, 20 * MM, "Enclosure: 121 x 145 x 39 mm | PCB: 98 x 92 mm (<=100x100 JLCPCB tier) centered horizontally, top edge 20.0 mm from north wall", size=7.6, font="F1")

    # 50 mm Print Scale Calibration Ruler
    rx, ry = 145 * MM, 25 * MM
    pdf.color_stroke(0.0, 0.0, 0.0)
    pdf.line_width(1.0)
    pdf.line(rx, ry, rx + 50 * MM, ry)
    for tick_mm in range(0, 51, 10):
        tx = rx + tick_mm * MM
        pdf.line(tx, ry - 2.5 * MM, tx, ry + 2.5 * MM)
    pdf.color_fill(0.0, 0.0, 0.0)
    pdf.text(rx + 25 * MM, ry + 5.8 * MM, "VERIFY SCALE: EXACTLY 50.0 mm", size=7.0, font="F2", align="center")

    # --- TOP FACE (121 x 145 mm) centered horizontally on A4 (210 mm) ---
    ox, oy = (210.0 - 121.0) / 2.0, 36.0
    pdf.color_stroke(0.0, 0.0, 0.0)
    pdf.line_width(1.2)
    pdf.rect(ox * MM, oy * MM, 121.0 * MM, 145.0 * MM)
    # Dashed PCB outline (98 x 92 mm, centered X -> +11.5 mm, Y -> +20.0 mm from top)
    pcb_x, pcb_y = ox + 11.5, oy + 20.0
    pdf.color_stroke(0.45, 0.55, 0.65)
    pdf.line_width(0.5)
    pdf.rect(pcb_x * MM, pcb_y * MM, 98.0 * MM, 92.0 * MM)
    pdf.color_fill(0.35, 0.45, 0.55)
    pdf.text((pcb_x + 2) * MM, (pcb_y + 4) * MM, "PCB OUTLINE (98 x 92 mm)", size=6.0, font="F1")

    # 10x Alpha 9mm Pots (7.2 mm drill) — exact KiCad coords relative to PCB origin
    pot_labels = ["CHAR", "MOVE", "DIFF", "TEXT", "MIX", "TILT", "DRIFT", "SENS", "ECHO", "OUT"]
    for i, lbl in enumerate(pot_labels):
        col, row = i % 5, i // 5
        hole(pcb_x, pcb_y, 10.0 + col * 19.5, 20.0 + row * 24.0, 7.2, f"{lbl} (7.2)")

    # 6x Omron B32-1010 Button Caps (6.5 mm drill) + 6x 5mm LED Bezels (8.0 mm drill, 12.5 mm above SW)
    btn_labels = ["CHAR", "MOVE", "DIFF", "TEXT", "ALT", "PRE"]
    for i, lbl in enumerate(btn_labels):
        sx = 10.0 + i * 15.6
        hole(pcb_x, pcb_y, sx, 74.5, 6.5, f"SW:{lbl} (6.5)")
        hole(pcb_x, pcb_y, sx, 62.0, 8.0, "LED (8.0)", label_above=True)

    # 2x Footswitches (12.2 mm drill) centered in bottom 27.5 mm clearance
    hole(ox, oy, 121.0 / 2.0 - 28.0, 129.0, 12.2, "FS1 BYPASS (12.2)")
    hole(ox, oy, 121.0 / 2.0 + 28.0, 129.0, 12.2, "FS2 CAPTURE (12.2)")

    # --- NORTH / TOP WALL (121 x 35 mm) for 4x 1/4" Jacks + 9V DC ---
    nx, ny = ox, 198.0
    pdf.color_fill(0.1, 0.14, 0.22)
    pdf.text(nx * MM, (ny - 3.5) * MM, "NORTH WALL (TOP EDGE - 121 x 35 mm): 4x 1/4\" JACKS + 9V DC", size=8.0, font="F2")
    pdf.color_stroke(0.0, 0.0, 0.0)
    pdf.line_width(1.2)
    pdf.rect(nx * MM, ny * MM, 121.0 * MM, 35.0 * MM)
    for jx, jlbl in [(18.5, "IN L (9.5)"), (38.5, "IN R (9.5)"), (82.5, "OUT L (9.5)"), (102.5, "OUT R (9.5)")]:
        hole(nx, ny, jx, 18.0, 9.5, jlbl)
    hole(nx, ny, 60.5, 18.0, 12.0, "9V DC (12.0)")

    # Drill Bit Legend
    ly = 248.0
    pdf.color_fill(0.1, 0.14, 0.22)
    pdf.text(15 * MM, ly * MM, "DRILL BIT SUMMARY (MM):", size=8.0, font="F2")
    pdf.text(15 * MM, (ly + 5.5) * MM, "- 6.5 mm (6x): Omron B32-1010 6mm button caps (SW1-SW6)        - 9.5 mm (4x): 1/4\" stereo audio jacks (top wall)", size=7.2, font="F1")
    pdf.text(15 * MM, (ly + 10.5) * MM, "- 7.2 mm (10x): Alpha 9mm vertical pots (RV1-RV10)             - 12.0 mm (1x): 9V DC barrel jack (top wall)", size=7.2, font="F1")
    pdf.text(15 * MM, (ly + 15.5) * MM, "- 8.0 mm (6x): 5mm panel LED bezels (D1-D6, 13.0mm above SW)   - 12.2 mm (2x): Footswitches FS1 & FS2", size=7.2, font="F1")
    pdf.text(15 * MM, (ly + 22.0) * MM, "Tip: Drill a 2.5 mm pilot hole at every red crosshair first, then step-drill to final diameter.", size=7.2, font="F2")

    pdf.save(path)


def write_readme(path: str) -> None:
    text = """# RetroPedal — KiCad 8/9 Hardware Project

Pre-configured **4-layer PCB** (`110 × 98 mm`) and **one-sheet A3 schematic** for a screenless 10-knob Daisy Seed stereo pedal in a **Musikding / Hammond 1590XX** enclosure (`145 × 121 × 39 mm`).

## Files
* `RetroPedal.kicad_pro` — KiCad 8/9 project with JLCPCB 4-layer DRC rules and `Default` / `Power` / `Audio` netclasses.
* `RetroPedal.kicad_sch` — Complete one-sheet A3 schematic with embedded `lib_symbols` (opens cleanly with zero missing libraries).
* `RetroPedal.kicad_pcb` — `110 × 98 mm` 4-layer PCB with Edge.Cuts, 4× M3 mounting holes, pre-placed 2×5 Alpha 9 mm pot grid, Row 3 tactile switches + RGB LEDs, Daisy Seed 2×20 sockets, and partitioned Analog/Digital zones.
* `RetroPedal-Schematic.pdf` — Crisp A3 landscape pure-vector one-sheet schematic PDF for review and bench reference.
* `RetroPedal-BOM.csv` — Complete component BOM with MPNs and values.

## Opening & Finishing in KiCad 8/9
1. Open `RetroPedal.kicad_pro` in KiCad 8 or 9.
2. In **Schematic Editor** (`RetroPedal.kicad_sch`): add the discrete passives from [docs/hardware/daisy-pedal-schematic.md](../../docs/hardware/daisy-pedal-schematic.md) (or replace embedded box symbols with KiCad standard library symbols if you prefer), run **ERC**, and click **Update PCB from Schematic (F8)**.
3. In **PCB Editor** (`RetroPedal.kicad_pcb`):
   * Keep the pre-placed mechanical coordinates for `RV1–RV10`, `SW1–SW6`, `D1–D6`, and `H1–H4` locked so the 1590XX drill template stays exact.
   * Pour a solid uninterrupted ground plane on `In1.Cu` (`GND`) and power pours on `In2.Cu` (`+9VA`, `-9VA`, `+5V_LED`, `3V3D`).
   * Route audio traces (`Audio` netclass, 0.35 mm) in the Top-Left zone without crossing I2C (`D11`/`D12`) or `LT1054` switching nodes.
"""
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    write_kicad_pro(os.path.join(OUT_DIR, "RetroPedal.kicad_pro"))
    write_kicad_sch(os.path.join(OUT_DIR, "RetroPedal.kicad_sch"))
    write_kicad_pcb(os.path.join(OUT_DIR, "RetroPedal.kicad_pcb"))
    write_bom(os.path.join(OUT_DIR, "RetroPedal-BOM.csv"))
    write_schematic_pdf(os.path.join(OUT_DIR, "RetroPedal-Schematic.pdf"))
    write_drill_template_pdf(os.path.join(OUT_DIR, "RetroPedal-1590XX-Drill-Template.pdf"))
    write_readme(os.path.join(OUT_DIR, "README.md"))
    print("Generated KiCad project and schematic PDF in:", OUT_DIR)


if __name__ == "__main__":
    main()
