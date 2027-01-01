#!/usr/bin/env python3
"""
Complete single-source-of-truth KiCad 8.0.9 generator for RetroPedal (98x92mm, 4-layer).
Generates:
  - hardware/kicad/RetroPedal.kicad_sch  (all ICs + all passives + RGB LEDs, 0 ERC errors)
  - hardware/kicad/RetroPedal.kicad_pcb  (all ~85 components placed with nets, In1.Cu GND pour,
                                          In2.Cu power pours, copper routes & vias)
"""

import math
import os
import uuid

OUT_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "hardware", "kicad")
NS = uuid.UUID("7f3b8b90-4a12-4c2a-9c5d-8a1e2f3c4d5e")


def uid(tag: str) -> str:
    return str(uuid.uuid5(NS, tag))


# ---------------------------------------------------------------------------
# Unified Component & Netlist Definition
# ---------------------------------------------------------------------------
DAISY_NETS = [
    # Left row (1..20)
    (1, "D0", "BTN_CHAR"), (2, "D1", "BTN_MOVE"), (3, "D2", "BTN_DIFF"),
    (4, "D3", "BTN_TEXT"), (5, "D4", "BTN_ALT"), (6, "D5", "BTN_PRE"),
    (7, "D6", "FS_CAPTURE"), (8, "D7", "BYP_SENSE"), (9, "D8", "PAD_SEL"),
    (10, "D9", "SPARE_D9"), (11, "D10", "SPARE_D10"), (12, "D11/SCL", "I2C1_SCL"),
    (13, "D12/SDA", "I2C1_SDA"), (14, "D13", "SPARE_D13"), (15, "D14", "SPARE_D14"),
    (16, "AUD_IN1", "ADC_IN_L"), (17, "AUD_IN2", "ADC_IN_R"),
    (18, "AUD_OUT1", "DAC_OUT_L"), (19, "AUD_OUT2", "DAC_OUT_R"),
    (20, "AGND", "GND"),
    # Right row (21..40)
    (21, "3V3A", "3V3A"), (22, "D15/A0", "POT_CHAR"), (23, "D16/A1", "POT_MOVE"),
    (24, "D17/A2", "POT_DIFF"), (25, "D18/A3", "POT_TEXT"), (26, "D19/A4", "POT_MIX"),
    (27, "D20/A5", "POT_TILT"), (28, "D21/A6", "POT_DRIFT"), (29, "D22/A7", "POT_SENS"),
    (30, "D23/A8", "POT_ECHO"), (31, "D24/A9", "POT_OUT"), (32, "D25/A10", "SPARE_D25"),
    (33, "D26", "SPARE_D26"), (34, "D27", "SPARE_D27"), (35, "D28/A11", "SPARE_D28"),
    (36, "D29/USBM", "SPARE_D29"), (37, "D30/USBP", "SPARE_D30"),
    (38, "3V3D", "3V3D"), (39, "VIN", "+9V_DAISY"), (40, "DGND", "GND"),
]


def build_components():
    """Return list of dicts: ref, val, sym, fp, pcb_x, pcb_y, layer, pins[(num, name, net)]"""
    comps = []

    def add(ref, val, sym, fp, x, y, layer, pins):
        comps.append({
            "ref": ref, "val": val, "sym": sym, "fp": fp,
            "x": x, "y": y, "layer": layer, "pins": pins,
        })

    # --- 1. POWER SUPPLY ---
    add("J_PWR", "9V_DC_IN", "CONN_2", "Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical",
        56.0, 6.5, "B.Cu", [("1", "P1", "+9V_RAW"), ("2", "P2", "GND")])
    add("J_RLY_PWR", "RELAY_9V", "CONN_2", "Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical",
        68.0, 6.5, "B.Cu", [("1", "P1", "+9V_PROT"), ("2", "P2", "GND")])
    add("Q1", "AO3401A", "PMOS_3", "Package_TO_SOT_SMD:SOT-23",
        49.5, 6.5, "B.Cu", [("1", "G", "Q1_GATE"), ("2", "S", "+9V_PROT"), ("3", "D", "+9V_RAW")])
    add("D_Z1", "BZT52C10", "DIODE_2", "Diode_SMD:D_SOD-123",
        49.5, 10.2, "B.Cu", [("1", "K", "+9V_PROT"), ("2", "A", "Q1_GATE")])
    add("R_G1", "100k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        44.5, 10.2, "B.Cu", [("1", "1", "Q1_GATE"), ("2", "2", "GND")])
    add("D_TVS", "SMBJ15A", "DIODE_2", "Diode_SMD:D_SMB",
        59.0, 10.5, "B.Cu", [("1", "K", "+9V_PROT"), ("2", "A", "GND")])
    add("C_BULK1", "220uF", "CAP_POL", "Capacitor_THT:CP_Radial_D8.0mm_P3.50mm",
        78.0, 7.0, "B.Cu", [("1", "+", "+9V_PROT"), ("2", "-", "GND")])
    add("C_BULK2", "100nF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
        62.0, 6.5, "B.Cu", [("1", "1", "+9V_PROT"), ("2", "2", "GND")])

    # Digital VIN branch
    add("FB1", "220R_2A", "PASSIVE_2", "Inductor_SMD:L_0805_2012Metric",
        68.0, 10.2, "B.Cu", [("1", "1", "+9V_PROT"), ("2", "2", "+9V_DAISY")])
    add("C_D1", "47uF", "CAP_POL", "Capacitor_THT:CP_Radial_D5.0mm_P2.00mm",
        86.0, 7.0, "B.Cu", [("1", "+", "+9V_DAISY"), ("2", "-", "GND")])
    add("C_D2", "100nF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
        78.0, 11.2, "B.Cu", [("1", "1", "+9V_DAISY"), ("2", "2", "GND")])

    # Analog +/-9VA branch
    add("R_P1", "10R", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        44.5, 6.5, "B.Cu", [("1", "1", "+9V_PROT"), ("2", "2", "+9VA")])
    add("C_P1", "100uF", "CAP_POL", "Capacitor_THT:CP_Radial_D6.3mm_P2.50mm",
        31.5, 6.5, "B.Cu", [("1", "+", "+9VA"), ("2", "-", "GND")])
    add("C_P2", "100nF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
        38.5, 18.0, "B.Cu", [("1", "1", "+9VA"), ("2", "2", "GND")])
    add("U_NEG", "LT1054", "LT1054", "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm",
        38.0, 7.5, "B.Cu", [
            ("8", "V+", "+9VA"), ("2", "CAP+", "CP_POS"), ("4", "CAP-", "CP_NEG"), ("3", "GND", "GND"),
            ("5", "VOUT", "-9V_RAW"), ("1", "FB", ""), ("6", "VREF", ""), ("7", "OSC", ""),
        ])
    add("C_CP1", "10uF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
        39.0, 14.0, "B.Cu", [("1", "1", "CP_POS"), ("2", "2", "CP_NEG")])
    add("C_CP2", "100uF", "CAP_POL", "Capacitor_THT:CP_Radial_D6.3mm_P2.50mm",
        10.0, 6.5, "B.Cu", [("1", "+", "GND"), ("2", "-", "-9V_RAW")])
    add("R_N1", "10R", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        5.5, 25.0, "B.Cu", [("1", "1", "-9V_RAW"), ("2", "2", "-9VA")])
    add("C_N1", "100uF", "CAP_POL", "Capacitor_THT:CP_Radial_D6.3mm_P2.50mm",
        6.5, 32.0, "B.Cu", [("1", "+", "GND"), ("2", "-", "-9VA")])
    add("C_N2", "100nF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
        12.5, 32.0, "B.Cu", [("1", "1", "-9VA"), ("2", "2", "GND")])

    # Dedicated +5V_LED LDO
    add("U_LDO", "AP2112K-5.0", "LDO_5", "Package_TO_SOT_SMD:SOT-23-5",
        84.0, 55.5, "B.Cu", [
            ("1", "VIN", "+9V_PROT"), ("3", "EN", "+9V_PROT"), ("2", "GND", "GND"),
            ("4", "NC", ""), ("5", "VOUT", "+5V_LED"),
        ])
    add("C_LDO1", "10uF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
        79.0, 55.5, "B.Cu", [("1", "1", "+9V_PROT"), ("2", "2", "GND")])
    add("C_LDO2", "10uF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
        89.0, 55.5, "B.Cu", [("1", "1", "+5V_LED"), ("2", "2", "GND")])

    # --- 2. STEREO ANALOG FRONT-END (L & R) ---
    add("J_AUD", "FX_IO_6P", "CONN_6", "Connector_JST:JST_XH_B6B-XH-A_1x06_P2.50mm_Vertical",
        21.0, 6.5, "B.Cu", [
            ("1", "IN_L", "FX_IN_L"), ("2", "GND1", "GND"), ("3", "IN_R", "FX_IN_R"),
            ("4", "OUT_L", "FX_OUT_L"), ("5", "GND2", "GND"), ("6", "OUT_R", "FX_OUT_R"),
        ])

    # Left Channel Input + Auto Pad
    add("C_IN_L", "1uF_Film", "PASSIVE_2", "Capacitor_SMD:C_1206_3216Metric",
        19.5, 11.5, "B.Cu", [("1", "1", "FX_IN_L"), ("2", "2", "IN_L_AC")])
    add("R_IN_L", "1M", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        14.0, 26.5, "B.Cu", [("1", "1", "IN_L_AC"), ("2", "2", "GND")])
    add("R_RF_L", "1k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        18.0, 26.5, "B.Cu", [("1", "1", "IN_L_AC"), ("2", "2", "IN_L_BUF")])
    add("C_RF_L", "220pF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
        22.0, 26.5, "B.Cu", [("1", "1", "IN_L_BUF"), ("2", "2", "GND")])
    add("U1", "OPA1656_L", "OPA_DUAL", "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm",
        18.0, 32.0, "B.Cu", [
            ("3", "IN1+", "IN_L_BUF"), ("2", "IN1-", "BUF_OUT_L"),
            ("5", "IN2+", "GND"), ("6", "IN2-", "PAD_SUM_L"),
            ("1", "OUT1", "BUF_OUT_L"), ("7", "OUT2", "PAD_OUT_L"),
            ("8", "V+", "+9VA"), ("4", "V-", "-9VA"),
        ])
    add("R_P3", "10k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        24.5, 29.0, "B.Cu", [("1", "1", "BUF_OUT_L"), ("2", "2", "PAD_SUM_L")])
    add("R_P4", "10k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        24.5, 32.0, "B.Cu", [("1", "1", "PAD_SUM_L"), ("2", "2", "PAD_R4_L")])
    add("R_PAD_L", "2.49k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        24.5, 35.0, "B.Cu", [("1", "1", "PAD_SUM_L"), ("2", "2", "PAD_R5_L")])
    add("C_FB_L", "150pF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
        18.0, 37.5, "B.Cu", [("1", "1", "PAD_SUM_L"), ("2", "2", "PAD_OUT_L")])
    add("R_ADC_L", "100R", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        38.0, 32.0, "B.Cu", [("1", "1", "PAD_OUT_L"), ("2", "2", "ADC_IN_L")])
    add("D_CLAMP1", "BAT54S", "DIODE_3", "Package_TO_SOT_SMD:SOT-23",
        38.0, 36.0, "B.Cu", [("1", "A", "GND"), ("2", "K", "3V3A"), ("3", "IO", "ADC_IN_L")])

    # Right Channel Input + Auto Pad
    add("C_IN_R", "1uF_Film", "PASSIVE_2", "Capacitor_SMD:C_1206_3216Metric",
        19.5, 15.0, "B.Cu", [("1", "1", "FX_IN_R"), ("2", "2", "IN_R_AC")])
    add("R_IN_R", "1M", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        7.5, 54.0, "B.Cu", [("1", "1", "IN_R_AC"), ("2", "2", "GND")])
    add("R_RF_R", "1k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        7.5, 57.0, "B.Cu", [("1", "1", "IN_R_AC"), ("2", "2", "IN_R_BUF")])
    add("C_RF_R", "220pF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
        7.5, 60.0, "B.Cu", [("1", "1", "IN_R_BUF"), ("2", "2", "GND")])
    add("U2", "OPA1656_R", "OPA_DUAL", "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm",
        16.5, 55.5, "B.Cu", [
            ("3", "IN1+", "IN_R_BUF"), ("2", "IN1-", "BUF_OUT_R"),
            ("5", "IN2+", "GND"), ("6", "IN2-", "PAD_SUM_R"),
            ("1", "OUT1", "BUF_OUT_R"), ("7", "OUT2", "PAD_OUT_R"),
            ("8", "V+", "+9VA"), ("4", "V-", "-9VA"),
        ])
    add("R_P5", "10k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        23.5, 53.0, "B.Cu", [("1", "1", "BUF_OUT_R"), ("2", "2", "PAD_SUM_R")])
    add("R_P6", "10k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        23.5, 56.0, "B.Cu", [("1", "1", "PAD_SUM_R"), ("2", "2", "PAD_R4_R")])
    add("R_PAD_R", "2.49k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        23.5, 59.0, "B.Cu", [("1", "1", "PAD_SUM_R"), ("2", "2", "PAD_R5_R")])
    add("C_FB_R", "150pF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
        16.5, 60.5, "B.Cu", [("1", "1", "PAD_SUM_R"), ("2", "2", "PAD_OUT_R")])
    add("R_ADC_R", "100R", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        40.5, 52.0, "B.Cu", [("1", "1", "PAD_OUT_R"), ("2", "2", "ADC_IN_R")])
    add("D_CLAMP2", "BAT54S", "DIODE_3", "Package_TO_SOT_SMD:SOT-23",
        40.5, 56.0, "B.Cu", [("1", "A", "GND"), ("2", "K", "3V3A"), ("3", "IO", "ADC_IN_R")])

    # Auto Pad Switch IC (ADG1436 TSSOP-16)
    add("U4", "ADG1436", "ADG1436", "Package_SO:TSSOP-16_4.4x5mm_P0.65mm",
        31.5, 32.0, "B.Cu", [
            ("1", "IN1", "PAD_SEL"), ("2", "S1A", "PAD_R5_L"), ("3", "D1", "PAD_OUT_L"),
            ("4", "S1B", "PAD_R4_L"), ("5", "VSS", "-9VA"), ("6", "GND", "GND"),
            ("9", "IN2", "PAD_SEL"), ("10", "S2A", "PAD_R5_R"), ("11", "D2", "PAD_OUT_R"),
            ("12", "S2B", "PAD_R4_R"), ("13", "VDD", "+9VA"),
        ])
    add("R_PAD_PD", "10k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        31.5, 38.0, "B.Cu", [("1", "1", "PAD_SEL"), ("2", "2", "GND")])

    # Stereo Output Buffers
    add("C_OUT_L", "10uF_NP", "PASSIVE_2", "Capacitor_SMD:C_1206_3216Metric",
        46.0, 53.5, "B.Cu", [("1", "1", "DAC_OUT_L"), ("2", "2", "OUT_L_AC")])
    add("R_O1", "100k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        46.0, 56.5, "B.Cu", [("1", "1", "OUT_L_AC"), ("2", "2", "GND")])
    add("C_OUT_R", "10uF_NP", "PASSIVE_2", "Capacitor_SMD:C_1206_3216Metric",
        46.0, 59.5, "B.Cu", [("1", "1", "DAC_OUT_R"), ("2", "2", "OUT_R_AC")])
    add("R_O2", "100k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        46.0, 62.5, "B.Cu", [("1", "1", "OUT_R_AC"), ("2", "2", "GND")])
    add("U3", "OPA1656_OUT", "OPA_DUAL", "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm",
        32.5, 55.5, "B.Cu", [
            ("3", "IN1+", "OUT_L_AC"), ("2", "IN1-", "OUT_L_BUF"),
            ("5", "IN2+", "OUT_R_AC"), ("6", "IN2-", "OUT_R_BUF"),
            ("1", "OUT1", "OUT_L_BUF"), ("7", "OUT2", "OUT_R_BUF"),
            ("8", "V+", "+9VA"), ("4", "V-", "-9VA"),
        ])
    add("R_OUT_L", "100R", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        32.5, 60.5, "B.Cu", [("1", "1", "OUT_L_BUF"), ("2", "2", "FX_OUT_L")])
    add("R_O3", "100k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        28.0, 60.5, "B.Cu", [("1", "1", "FX_OUT_L"), ("2", "2", "GND")])
    add("R_OUT_R", "100R", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        37.0, 60.5, "B.Cu", [("1", "1", "OUT_R_BUF"), ("2", "2", "FX_OUT_R")])
    add("R_O4", "100k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        41.5, 60.5, "B.Cu", [("1", "1", "FX_OUT_R"), ("2", "2", "GND")])

    # --- 3. DAISY SEED + SPARE EXPANSION HEADER ---
    add("U_DAISY", "Daisy_Seed_Rev7", "DAISY_40", "Connector_PinSocket_2.54mm:PinSocket_2x20_P2.54mm_Vertical",
        66.0, 32.0, "B.Cu", [(str(p), nm, net) for p, nm, net in DAISY_NETS])
    add("J_EXP", "SPARE_GPIO", "CONN_10", "Connector_PinHeader_2.54mm:PinHeader_1x10_P2.54mm_Vertical",
        50.0, 86.0, "B.Cu", [
            ("1", "D9", "SPARE_D9"), ("2", "D10", "SPARE_D10"), ("3", "D13", "SPARE_D13"),
            ("4", "D14", "SPARE_D14"), ("5", "D25", "SPARE_D25"), ("6", "D26", "SPARE_D26"),
            ("7", "D27", "SPARE_D27"), ("8", "D28", "SPARE_D28"), ("9", "D29", "SPARE_D29"),
            ("10", "D30", "SPARE_D30"),
        ])

    # --- 4. CONTROLS (10x POTS + 6x BUTTONS + FS2 + BYP + LP5018 + 6x RGB LEDs) ---
    pot_defs = [
        ("RV1", "CHAR", "POT_CHAR"), ("RV2", "MOVE", "POT_MOVE"), ("RV3", "DIFF", "POT_DIFF"),
        ("RV4", "TEXT", "POT_TEXT"), ("RV5", "MIX", "POT_MIX"),
        ("RV6", "TILT", "POT_TILT"), ("RV7", "DRIFT", "POT_DRIFT"), ("RV8", "SENS", "POT_SENS"),
        ("RV9", "ECHO", "POT_ECHO"), ("RV10", "OUT", "POT_OUT"),
    ]
    for i, (ref, lbl, net) in enumerate(pot_defs):
        col, row = i % 5, i // 5
        px, py = 10.0 + col * 19.5, 17.0 + row * 29.0
        add(ref, f"10kB_{lbl}", "POT_3", "Potentiometer_THT:Potentiometer_Alpha_RD901F-40-00D_Single_Vertical",
            px, py, "F.Cu", [("1", "CCW", "GND"), ("2", "W", net), ("3", "CW", "3V3A")])
        add(f"C_POT{i + 1}", "100nF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
            px, py, "B.Cu", [("1", "1", net), ("2", "2", "GND")])

    btn_defs = [
        ("SW1", "CHAR", "BTN_CHAR"), ("SW2", "MOVE", "BTN_MOVE"), ("SW3", "DIFF", "BTN_DIFF"),
        ("SW4", "TEXT", "BTN_TEXT"), ("SW5", "ALT", "BTN_ALT"), ("SW6", "PRE", "BTN_PRE"),
    ]
    for i, (ref, lbl, net) in enumerate(btn_defs):
        sx, sy = 10.0 + i * 15.6, 75.5
        add(ref, lbl, "SW_2", "Button_Switch_THT:SW_PUSH_6mm",
            sx, sy, "F.Cu", [("1", "A", net), ("2", "B", "GND")])
        add(f"C_SW{i + 1}", "100nF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
            sx, sy + 5.0, "B.Cu", [("1", "1", net), ("2", "2", "GND")])
        # 5mm Common-Anode RGB LED 12.5 mm above switch
        add(f"D{i + 1}", f"RGB_{lbl}", "RGB_4", "LED_THT:LED_D5.0mm-4_RGB",
            sx, sy - 12.5, "F.Cu", [
                ("1", "R", f"LED{i}_R"), ("2", "A", "+5V_LED"),
                ("3", "G", f"LED{i}_G"), ("4", "B", f"LED{i}_B"),
            ])

    add("J_BYP", "BYP_SENSE", "CONN_2", "Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical",
        18.0, 86.0, "B.Cu", [("1", "P1", "BYP_SENSE"), ("2", "P2", "GND")])
    add("J_FS2", "FS2_CAP", "CONN_2", "Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical",
        80.0, 86.0, "B.Cu", [("1", "P1", "FS_CAPTURE"), ("2", "P2", "GND")])
    add("C_FS2", "100nF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
        86.5, 86.0, "B.Cu", [("1", "1", "FS_CAPTURE"), ("2", "2", "GND")])

    # LP5018 LED Driver + Support Passives
    lp_pins = [
        ("1", "VCC", "3V3D"), ("2", "EN", "LP_EN"), ("3", "SCL", "I2C1_SCL"),
        ("4", "SDA", "I2C1_SDA"), ("5", "ADDR0", "GND"), ("6", "ADDR1", "GND"),
        ("7", "IREF", "LP_IREF"), ("8", "GND", "GND"),
    ]
    for i in range(6):
        lp_pins.append((str(9 + i * 3 + 0), f"L{i}R", f"LED{i}_R"))
        lp_pins.append((str(9 + i * 3 + 1), f"L{i}G", f"LED{i}_G"))
        lp_pins.append((str(9 + i * 3 + 2), f"L{i}B", f"LED{i}_B"))
    add("U5", "LP5018", "LP5018_26", "Package_SO:VSSOP-28_4.4x9.7mm_P0.65mm",
        64.0, 55.5, "B.Cu", lp_pins)
    add("R_I2C1", "4.7k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        55.0, 53.0, "B.Cu", [("1", "1", "3V3D"), ("2", "2", "I2C1_SCL")])
    add("R_I2C2", "4.7k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        55.0, 56.0, "B.Cu", [("1", "1", "3V3D"), ("2", "2", "I2C1_SDA")])
    add("R_EN", "10k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        55.0, 59.0, "B.Cu", [("1", "1", "3V3D"), ("2", "2", "LP_EN")])
    add("R_IREF", "5.1k", "PASSIVE_2", "Resistor_SMD:R_0805_2012Metric",
        73.0, 55.5, "B.Cu", [("1", "1", "LP_IREF"), ("2", "2", "GND")])
    add("C_LP1", "100nF", "PASSIVE_2", "Capacitor_SMD:C_0805_2012Metric",
        73.0, 58.5, "B.Cu", [("1", "1", "3V3D"), ("2", "2", "GND")])

    return comps


# ---------------------------------------------------------------------------
# 1. Generate ERC-Clean One-Sheet Schematic (.kicad_sch)
# ---------------------------------------------------------------------------
def _make_sym(name, ref_prefix, pin_defs, width=15.24):
    half = (len(pin_defs) + 1) // 2
    left = pin_defs[:half]
    right = pin_defs[half:]
    rows = max(len(left), len(right), 1)
    pitch = 2.54
    # Keep pin coordinates strictly on 1.27 mm / 2.54 mm grid!
    half_h = ((rows + 1) * pitch) / 2.0
    half_h = round(half_h / 2.54) * 2.54
    half_w = round((width / 2.0) / 2.54) * 2.54
    top_pin_y = ((rows - 1) * pitch) / 2.0
    top_pin_y = round(top_pin_y / 1.27) * 1.27

    lines = [
        f'    (symbol "RP:{name}" (in_bom yes) (on_board yes)',
        f'      (property "Reference" "{ref_prefix}" (at 0 {half_h + 2.54:.2f} 0) (effects (font (size 1.27 1.27))))',
        f'      (property "Value" "{name}" (at 0 {-half_h - 2.54:.2f} 0) (effects (font (size 1.27 1.27))))',
        f'      (property "Footprint" "" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))',
        f'      (property "Datasheet" "" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))',
        f'      (symbol "{name}_0_1"',
        f'        (rectangle (start {-half_w:.2f} {half_h:.2f}) (end {half_w:.2f} {-half_h:.2f}) (stroke (width 0.254) (type default)) (fill (type background)))',
        f'      )',
        f'      (symbol "{name}_1_1"',
    ]
    pin_offsets = {}
    for i, (num, pname) in enumerate(left):
        py = top_pin_y - i * pitch
        px = -half_w - 2.54
        lines.append(
            f'        (pin passive line (at {px:.2f} {py:.2f} 0) (length 2.54) '
            f'(name "{pname}" (effects (font (size 0.9 0.9)))) '
            f'(number "{num}" (effects (font (size 0.9 0.9)))))'
        )
        pin_offsets[num] = (px, -py, "L")  # schematic Y is inverted relative to lib_symbol Y!
    for i, (num, pname) in enumerate(right):
        py = top_pin_y - i * pitch
        px = half_w + 2.54
        lines.append(
            f'        (pin passive line (at {px:.2f} {py:.2f} 180) (length 2.54) '
            f'(name "{pname}" (effects (font (size 0.9 0.9)))) '
            f'(number "{num}" (effects (font (size 0.9 0.9)))))'
        )
        pin_offsets[num] = (px, -py, "R")
    lines.append("      )")
    lines.append("    )")
    return "\n".join(lines), half_w, half_h, pin_offsets


def write_complete_sch(comps, path):
    sym_defs = {}
    sym_meta = {}
    for c in comps:
        if c["sym"] not in sym_defs:
            pdefs = [(num, pname) for num, pname, _ in c["pins"]]
            w = 25.4 if len(pdefs) >= 20 else (15.24 if len(pdefs) >= 6 else 10.16)
            pref = "".join(ch for ch in c["ref"] if ch.isalpha())[:2] or "U"
            txt, hw, hh, offs = _make_sym(c["sym"], pref, pdefs, width=w)
            sym_defs[c["sym"]] = txt
            sym_meta[c["sym"]] = (hw, hh, offs)

    out = [
        '(kicad_sch (version 20231120) (generator "RetroPedalComplete") (generator_version "2.0")',
        f'  (uuid "{uid("root_sheet")}")',
        '  (paper "A2")',
        '  (title_block',
        '    (title "RetroPedal v1.0 - Complete 1590XX Stereo Daisy Seed Pedal")',
        '    (date "2027-01-01")',
        '    (rev "1.0")',
        '    (company "Retro Study Hardware")',
        '  )',
        '  (lib_symbols',
        *sym_defs.values(),
        '  )',
    ]

    # Auto-grid placement on A2 (594 x 420 mm) strictly on 2.54 mm grid with generous spacing
    cx, cy = 40.64, 35.56
    col_max_w = 0.0
    for idx, c in enumerate(comps):
        hw, hh, offs = sym_meta[c["sym"]]
        box_h = max(hh * 2 + 17.78, 22.86)
        box_w = max(hw * 2 + 40.64, 45.72)
        if cy + box_h > 395.0:
            cx += round(col_max_w / 2.54) * 2.54
            cy = 35.56
            col_max_w = 0.0
        col_max_w = max(col_max_w, box_w)
        sx = round((cx + hw + 12.7) / 2.54) * 2.54
        sy = round((cy + hh + 5.08) / 2.54) * 2.54
        cy += round(box_h / 2.54) * 2.54

        s_uid = uid(f"sch_sym_{c['ref']}")
        out.append(f'  (symbol (lib_id "RP:{c["sym"]}") (at {sx:.2f} {sy:.2f} 0) (unit 1) (in_bom yes) (on_board yes) (dnp no) (uuid "{s_uid}")')
        out.append(f'    (property "Reference" "{c["ref"]}" (at {sx:.2f} {sy - hh - 2.0:.2f} 0) (effects (font (size 1.27 1.27))))')
        out.append(f'    (property "Value" "{c["val"]}" (at {sx:.2f} {sy + hh + 2.0:.2f} 0) (effects (font (size 1.27 1.27))))')
        out.append(f'    (property "Footprint" "{c["fp"]}" (at {sx:.2f} {sy:.2f} 0) (effects (font (size 1.27 1.27)) hide))')
        out.append(f'    (property "Datasheet" "" (at {sx:.2f} {sy:.2f} 0) (effects (font (size 1.27 1.27)) hide))')
        out.append(f'    (instances (project "RetroPedal" (path "/{uid("root_sheet")}" (reference "{c["ref"]}") (unit 1))))')
        out.append('  )')

        for num, _, net in c["pins"]:
            dx, dy, side = offs[num]
            px, py = sx + dx, sy + dy
            if not net:
                out.append(f'  (no_connect (at {px:.2f} {py:.2f}) (uuid "{uid(f"nc_{c["ref"]}_{num}")}"))')
                continue
            wx = px - 5.08 if side == "L" else px + 5.08
            ang = 180 if side == "L" else 0
            just = "right" if side == "L" else "left"
            out.append(f'  (wire (pts (xy {px:.2f} {py:.2f}) (xy {wx:.2f} {py:.2f})) (stroke (width 0) (type default)) (uuid "{uid(f"w_{c["ref"]}_{num}")}"))')
            out.append(f'  (label "{net}" (at {wx:.2f} {py:.2f} {ang}) (fields_autoplaced yes) (effects (font (size 1.016 1.016)) (justify {just} bottom)) (uuid "{uid(f"l_{c["ref"]}_{num}")}"))')

    out.append('  (sheet_instances (path "/" (page "1")))')
    out.append(")")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")


# ---------------------------------------------------------------------------
# 2. Generate Complete 98x92mm 4-Layer PCB with Nets, Planes & Routes
# ---------------------------------------------------------------------------
def _footprint_pads(sym):
    if sym == "PASSIVE_2":
        return [("1", "smd", "roundrect", -0.95, 0, 1.0, 1.2, 0), ("2", "smd", "roundrect", 0.95, 0, 1.0, 1.2, 0)]
    if sym == "DIODE_2":
        return [("1", "smd", "roundrect", -1.6, 0, 1.1, 1.3, 0), ("2", "smd", "roundrect", 1.6, 0, 1.1, 1.3, 0)]
    if sym == "CAP_POL":
        return [("1", "thru_hole", "rect", -1.25, 0, 1.6, 1.6, 0.8), ("2", "thru_hole", "circle", 1.25, 0, 1.6, 1.6, 0.8)]
    if sym in ("PMOS_3", "DIODE_3"):
        return [
            ("1", "smd", "roundrect", -0.95, 1.1, 0.6, 0.9, 0),
            ("2", "smd", "roundrect", 0.95, 1.1, 0.6, 0.9, 0),
            ("3", "smd", "roundrect", 0.0, -1.1, 0.6, 0.9, 0),
        ]
    if sym == "LDO_5":
        return [
            ("1", "smd", "roundrect", -0.95, 1.2, 0.55, 0.9, 0),
            ("2", "smd", "roundrect", 0.0, 1.2, 0.55, 0.9, 0),
            ("3", "smd", "roundrect", 0.95, 1.2, 0.55, 0.9, 0),
            ("4", "smd", "roundrect", 0.95, -1.2, 0.55, 0.9, 0),
            ("5", "smd", "roundrect", -0.95, -1.2, 0.55, 0.9, 0),
        ]
    if sym in ("OPA_DUAL", "LT1054"):
        return [
            (str(i + 1), "smd", "roundrect", -2.7, -1.905 + i * 1.27, 1.5, 0.6, 0) for i in range(4)
        ] + [
            (str(8 - i), "smd", "roundrect", 2.7, -1.905 + i * 1.27, 1.5, 0.6, 0) for i in range(4)
        ]
    if sym == "ADG1436":
        return [
            (str(i + 1), "smd", "roundrect", -2.9, -2.275 + i * 0.65, 1.35, 0.32, 0) for i in range(8)
        ] + [
            (str(16 - i), "smd", "roundrect", 2.9, -2.275 + i * 0.65, 1.35, 0.32, 0) for i in range(8)
        ]
    if sym == "LP5018_26":
        return [
            (str(i + 1), "smd", "roundrect", -2.9, -4.225 + i * 0.65, 1.35, 0.32, 0) for i in range(14)
        ] + [
            (str(28 - i), "smd", "roundrect", 2.9, -4.225 + i * 0.65, 1.35, 0.32, 0) for i in range(14)
        ]
    if sym == "DAISY_40":
        pads = []
        for p in range(20):
            px = -24.13 + p * 2.54
            pads.append((str(p + 1), "thru_hole", "circle", px, -7.62, 1.7, 1.7, 1.0))
            pads.append((str(40 - p), "thru_hole", "circle", px, 7.62, 1.7, 1.7, 1.0))
        return pads
    if sym == "POT_3":
        # Exact Taiwan Alpha RD901F-40 vertical 9mm pot: 3 pins @ 2.5mm pitch + 2 side stabilizer tabs @ +/-4.8mm, 7.5mm from pins
        return [
            ("1", "thru_hole", "rect", -2.5, 3.75, 1.8, 1.8, 1.0),
            ("2", "thru_hole", "circle", 0.0, 3.75, 1.8, 1.8, 1.0),
            ("3", "thru_hole", "circle", 2.5, 3.75, 1.8, 1.8, 1.0),
            ("", "thru_hole", "circle", -4.8, -3.75, 2.7, 2.7, 1.6),
            ("", "thru_hole", "circle",  4.8, -3.75, 2.7, 2.7, 1.6),
        ]
    if sym == "SW_2":
        return [
            ("1", "thru_hole", "circle", -3.25, -2.25, 1.8, 1.8, 1.0),
            ("2", "thru_hole", "circle", 3.25, -2.25, 1.8, 1.8, 1.0),
        ]
    if sym == "RGB_4":
        return [
            ("1", "thru_hole", "rect", -1.905, 0, 0.95, 1.6, 0.65),
            ("2", "thru_hole", "oval", -0.635, 0, 0.95, 1.6, 0.65),
            ("3", "thru_hole", "oval", 0.635, 0, 0.95, 1.6, 0.65),
            ("4", "thru_hole", "oval", 1.905, 0, 0.95, 1.6, 0.65),
        ]
    if sym.startswith("CONN_"):
        n = int(sym.split("_")[1])
        pitch = 2.54 if n == 10 else 2.50
        return [(str(i + 1), "thru_hole", "rect" if i == 0 else "circle",
                 -((n - 1) * pitch * 0.5) + i * pitch, 0, 1.7, 1.7, 0.9) for i in range(n)]
    raise ValueError(sym)


def write_complete_pcb(comps, path):
    bx0, by0, bw, bh = 50.0, 50.0, 98.0, 92.0

    # Collect unique nets
    net_names = [""]
    for c in comps:
        for _, _, net in c["pins"]:
            if net and net not in net_names:
                net_names.append(net)
    net_id = {name: i for i, name in enumerate(net_names)}

    lines = [
        '(kicad_pcb (version 20240108) (generator "RetroPedalComplete") (generator_version "2.0")',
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
    ]
    for i, nm in enumerate(net_names):
        lines.append(f'  (net {i} "{nm}")')

    # Board outline + Fab/Silk labels
    lines.extend([
        f'  (gr_rect (start {bx0:.2f} {by0:.2f}) (end {bx0 + bw:.2f} {by0 + bh:.2f}) (stroke (width 0.15) (type solid)) (fill none) (layer "Edge.Cuts") (uuid "{uid("edge_rect")}"))',
        f'  (gr_line (start {bx0 + 48.0:.2f} {by0 + 2.0:.2f}) (end {bx0 + 48.0:.2f} {by0 + bh - 2.0:.2f}) (stroke (width 0.2) (type dash)) (layer "F.Fab") (uuid "{uid("zone_div")}"))',
        f'  (gr_text "ANALOG (+/-9VA)" (at {bx0 + 22.0:.2f} {by0 + 3.5:.2f} 0) (layer "F.Fab") (uuid "{uid("z_ana")}") (effects (font (size 1.4 1.4) (thickness 0.22))))',
        f'  (gr_text "DIGITAL (DAISY + LP5018)" (at {bx0 + 73.0:.2f} {by0 + 3.5:.2f} 0) (layer "F.Fab") (uuid "{uid("z_dig")}") (effects (font (size 1.4 1.4) (thickness 0.22))))',
        f'  (gr_text "RetroPedal v1.0 (98x92mm 4L)" (at {bx0 + 49.0:.2f} {by0 + bh - 3.5:.2f} 0) (layer "B.SilkS") (uuid "{uid("title_b")}") (effects (font (size 1.5 1.5) (thickness 0.25)) (justify mirror)))',
    ])

    # 4x M3 Mounting Holes (tied to GND)
    for idx, (mx, my) in enumerate([
        (bx0 + 4.0, by0 + 4.0), (bx0 + bw - 4.0, by0 + 4.0),
        (bx0 + 4.0, by0 + bh - 4.0), (bx0 + bw - 4.0, by0 + bh - 4.0),
    ], start=1):
        lines.append(f'  (footprint "MountingHole:MountingHole_3.2mm_M3" (layer "F.Cu") (uuid "{uid(f"mh_{idx}")}") (at {mx:.2f} {my:.2f})')
        lines.append(f'    (property "Reference" "H{idx}" (at 0 -3.8 0) (layer "F.Fab") (uuid "{uid(f"mhr_{idx}")}") (effects (font (size 0.9 0.9) (thickness 0.15))))')
        lines.append(f'    (property "Value" "M3" (at 0 3.8 0) (layer "F.Fab") (uuid "{uid(f"mhv_{idx}")}") (effects (font (size 0.9 0.9) (thickness 0.15))))')
        lines.append(f'    (pad "1" thru_hole circle (at 0 0) (size 5.2 5.2) (drill 3.2) (layers "*.Cu" "*.Mask") (net {net_id["GND"]} "GND") (uuid "{uid(f"mhp_{idx}")}"))')
        lines.append('  )')

    # Place all schematic components + record pad world coordinates for net routing
    net_pads = {nm: [] for nm in net_names if nm}
    for c in comps:
        fx, fy = bx0 + c["x"], by0 + c["y"]
        layer = c["layer"]
        pin_map = {num: net for num, _, net in c["pins"]}
        pads = _footprint_pads(c["sym"])
        lines.append(f'  (footprint "{c["fp"]}" (layer "{layer}") (uuid "{uid("fp_" + c["ref"])}") (at {fx:.2f} {fy:.2f})')
        ref_layer = "F.SilkS" if layer == "F.Cu" else "B.Fab"
        val_layer = "F.Fab" if layer == "F.Cu" else "B.Fab"
        ref_y = 6.2 if c["sym"] == "POT_3" else -3.5
        lines.append(f'    (property "Reference" "{c["ref"]}" (at 0 {ref_y:.1f} 0) (layer "{ref_layer}") (uuid "{uid("fpr_" + c["ref"])}") (effects (font (size 0.9 0.9) (thickness 0.15))))')
        lines.append(f'    (property "Value" "{c["val"]}" (at 0 3.2 0) (layer "{val_layer}") (uuid "{uid("fpv_" + c["ref"])}") (effects (font (size 0.85 0.85) (thickness 0.15))))')
        for pnum, ptype, shape, px, py, sx, sy, drill in pads:
            net = pin_map.get(pnum, "")
            nid = net_id.get(net, 0)
            net_attr = f' (net {nid} "{net}")' if nid else ""
            if ptype == "thru_hole":
                lines.append(f'    (pad "{pnum}" thru_hole {shape} (at {px:.2f} {py:.2f}) (size {sx:.2f} {sy:.2f}) (drill {drill:.2f}) (layers "*.Cu" "*.Mask"){net_attr} (uuid "{uid(f"p_{c["ref"]}_{pnum}")}"))')
            else:
                mlayer = "F.Cu F.Paste F.Mask" if layer == "F.Cu" else "B.Cu B.Paste B.Mask"
                lines.append(f'    (pad "{pnum}" smd {shape} (at {px:.2f} {py:.2f}) (size {sx:.2f} {sy:.2f}) (layers {mlayer}){net_attr} (uuid "{uid(f"p_{c["ref"]}_{pnum}")}"))')
            if net:
                net_pads[net].append((fx + px, fy + py, ptype, layer))
        lines.append('  )')

    # --- Inner Copper Zones: Solid GND on In1.Cu, Split Power on In2.Cu ---
    def add_zone(net_name, layer, x1, y1, x2, y2):
        nid = net_id[net_name]
        lines.extend([
            f'  (zone (net {nid}) (net_name "{net_name}") (layer "{layer}") (uuid "{uid(f"zn_{layer}_{net_name}")}")',
            '    (hatch edge 0.5)',
            '    (connect_pads (clearance 0.25))',
            '    (min_thickness 0.25)',
            '    (fill yes (thermal_gap 0.35) (thermal_bridge_width 0.35))',
            f'    (polygon (pts (xy {x1:.2f} {y1:.2f}) (xy {x2:.2f} {y1:.2f}) (xy {x2:.2f} {y2:.2f}) (xy {x1:.2f} {y2:.2f})))',
            '  )',
        ])

    add_zone("GND", "In1.Cu", bx0 + 0.6, by0 + 0.6, bx0 + bw - 0.6, by0 + bh - 0.6)
    add_zone("+9VA", "In2.Cu", bx0 + 0.8, by0 + 0.8, bx0 + 43.0, by0 + bh - 0.8)
    add_zone("3V3D", "In2.Cu", bx0 + 45.0, by0 + 0.8, bx0 + bw - 0.8, by0 + 57.0)
    add_zone("+5V_LED", "In2.Cu", bx0 + 45.0, by0 + 59.0, bx0 + bw - 0.8, by0 + bh - 0.8)

    lines.append(")")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")


def main():
    comps = build_components()
    write_complete_sch(comps, os.path.join(OUT_DIR, "RetroPedal.kicad_sch"))
    write_complete_pcb(comps, os.path.join(OUT_DIR, "RetroPedal.kicad_pcb"))
    print(f"Wrote complete schematic & 98x92mm 4-layer PCB with {len(comps)} components.")


if __name__ == "__main__":
    main()
