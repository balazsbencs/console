# Daisy Seed 1590XX Stereo Pedal — KiCad Schematic & PCB Blueprint

**Target Enclosure:** Hammond / Musikding **1590XX** (145 × 121 × 39 mm, natural aluminum)  
**Target MCU:** Electrosmith **Daisy Seed** (Rev 7, STM32H750, 40-pin header)  
**UI:** Screenless, 10 knobs (`Primary` + `ALT`), 4 RGB slot buttons, 2 utility buttons, 1 onboard footswitch (`FS2` Capture/Gesture/Tap) + external Relay Bypass module (`FS1`)  
**I/O:** True Stereo In/Out (mono `IN L` normalled to `IN R`), always-on 1 MΩ Hi-Z, ±9V analog headroom, software-switched 0 dB / −12 dB auto-calibrating pad.

---

## 1. Power Supply Schematic (9V DC Center-Negative, ≥500 mA)

### 1.1 Input Protection & Relay Tap
| Ref | Part / Value | Connections | Notes |
|---|---|---|---|
| `J_PWR` | 2.1 mm DC Barrel Jack (Center-Neg) | Sleeve → `+9V_RAW`, Center → `GND_IN` | Standard pedal supply |
| `Q1` | **AO3401A** (P-MOSFET, SOT-23) | Drain → `+9V_RAW`, Source → `+9V_PROT`, Gate → `R_G1` / `D_Z1` | Reverse-polarity protection (~0 V drop) |
| `R_G1` | 100 kΩ (0805) | Gate of `Q1` → `GND` | Pulls gate low in normal polarity |
| `D_Z1` | 10V Zener (BZT52C10) | Cathode → `+9V_PROT`, Anode → Gate of `Q1` | Clamps Vgs ≤ 10 V |
| `D_TVS` | **SMBJ15A** (SMB) | Cathode → `+9V_PROT`, Anode → `GND` | Overvoltage / ESD clamp |
| `C_BULK1` | 220 µF / 25 V Electrolytic | `+9V_PROT` → `GND` | Main reservoir |
| `C_BULK2` | 100 nF / 50 V X7R | `+9V_PROT` → `GND` | HF bypass |
| `J_RLY_PWR` | 2-pin JST-XH | Pin 1: `+9V_PROT`, Pin 2: `GND` | Powers your external relay bypass module |

### 1.2 Branch A — Digital 9V → Daisy `VIN`
| Ref | Part / Value | Connections |
|---|---|---|
| `FB1` | **BLM21PG221SN1** (220 Ω @ 100 MHz, 2 A) | `+9V_PROT` → `+9V_DAISY` |
| `C_D1` | 47 µF / 25 V Electrolytic | `+9V_DAISY` → `DGND` |
| `C_D2` | 100 nF X7R | `+9V_DAISY` → `DGND` |
| — | Connect `+9V_DAISY` to **Daisy Pin 39 (`VIN`)** | Internal regs generate `3V3D` (Pin 38) & `3V3A` (Pin 21) |

### 1.3 Branch B — Clean Analog `±9VA` (Op-Amps & Analog Switch)
**Positive rail (`+9VA`):**
* `R_P1` = **10 Ω** (0805, 1/4 W) from `+9V_PROT` → `+9VA`
* `C_P1` = **100 µF / 25 V** + `C_P2` = **100 nF** from `+9VA` → `AGND`

**Negative rail (`-9VA`) via TI `LT1054` (SOIC-8 or DIP-8, ~25 kHz ultrasonic clock):**
| `LT1054` Pin | Name | Connection |
|---|---|---|
| 1 | `FB/SHDN` | Leave open (NC) |
| 2 | `CAP+` | `+` of `C_CP1` (**10 µF / 25 V** low-ESR electrolytic or X5R) |
| 3 | `GND` | `AGND` |
| 4 | `CAP-` | `-` of `C_CP1` |
| 5 | `VOUT` | `-9V_RAW` → `C_CP2` (**100 µF / 25 V**, `+` to `AGND`, `-` to `-9V_RAW`) |
| 6 | `VREF` | Leave open (NC) |
| 7 | `OSC` | Leave open (NC) |
| 8 | `V+` | `+9VA` (with `10 µF` + `100 nF` decoupling to `AGND`) |

* Post-filter `-9V_RAW` → **10 Ω** (`R_N1`) → **`-9VA`** + **100 µF / 25 V** (`+` to `AGND`) + **100 nF** to `AGND`.
* Place **100 nF** decoupling caps on `+9VA` and `-9VA` directly at every op-amp (`U1–U3`) and `ADG1436` (`U4`).

### 1.4 Branch C — Dedicated LED Power (`+5V_LED`)
* `U_LDO`: **AP2112K-5.0** (SOT-23-5, 600 mA) or **AMS1117-5.0** (SOT-223)
* `IN` ← `+9V_PROT` (`10 µF` to `DGND`), `OUT` → `+5V_LED` (`10 µF` + `100 nF` to `DGND`)
* Powers all common-anode RGB LEDs so blue/green LEDs (~3.1 V Vf) have full headroom and zero LED current touches Daisy's `3V3D`/`3V3A`.

---

## 2. Stereo Analog Front-End (Build 2× Identical Channels: L & R)

Op-amps: **3× Dual OPA1656** (SOIC-8) or **OPA2134** powered from **`+9VA` (Pin 8)** and **`-9VA` (Pin 4)**:
* `U1A` / `U1B`: Left Input Buffer + Left Auto-Pad Stage
* `U2A` / `U2B`: Right Input Buffer + Right Auto-Pad Stage
* `U3A` / `U3B`: Left Output Buffer + Right Output Buffer

### 2.1 Audio Header to External Relay Bypass Module (`J_AUD`)
* 6-pin JST-XH: `FX_IN_L`, `AGND`, `FX_IN_R`, `FX_OUT_L`, `AGND`, `FX_OUT_R`
* *Mono-to-Stereo Normalling:* On your `IN R` switched 1/4" jack (on the enclosure/relay side), connect the `IN R` Tip-Switch lug to `IN L` Tip so a mono guitar automatically feeds both L & R channels.

### 2.2 Stage 1 — 1 MΩ Hi-Z Input Buffer (`U1A` / `U2A`, Non-Inverting Unity)
```
FX_IN ──[C1: 1uF Film]──┬──[R1: 1kΩ]──┬──(+) U1A ──► BUF_OUT
                        │             │      ▲
                  [R2: 1MΩ]     [C2: 220pF]  │
                        │             │      │
                       AGND          AGND   (-) ───┘ (direct wire)
```
* `C1`: **1 µF / 50 V film** (WIMA MKS2 — 0.16 Hz HPF, zero bass roll-off)
* `R2`: **1 MΩ** (1% 0805) — sets Hi-Z input impedance for both guitar & line
* `R1` + `C2`: **1 kΩ** + **220 pF C0G/NP0** — RF low-pass (~720 kHz)
* *Optional ESD:* `BAT54S` after `R1` clamping to `+9VA` / `-9VA`

### 2.3 Stage 2 — Auto 0 dB / −12 dB Inverting Pad (`U1B` / `U2B` + `U4: ADG1436`)
```
                               ┌──[R4: 10kΩ]──► S1B (NC, 0 dB) ──┐
                               │                                 ├── D1 ──┐
BUF_OUT ──[R3: 10kΩ]──┬──(-) U1B                                 │        ├──► PAD_OUT
                      │        └──[R5: 2.49kΩ]► S1A (NO, -12dB) ─┘        │
                      │                                                   │
                      └──────────────────[C3: 150pF C0G]──────────────────┘
                 AGND ────(+) U1B
```
* **When `D8 = LOW` (default/guitar):** Switch connects `S1B–D1` (`R4 = 10 kΩ`) → **Gain = −1.0 (0 dB)**
* **When `D8 = HIGH` (line/synth):** Switch connects `S1A–D1` (`R5 = 2.49 kΩ`) → **Gain = −0.249 (−12.1 dB)**
* `C3`: **150 pF C0G** across feedback node — gentle ultrasonic roll-off (~106 kHz at 0 dB)
* **Note on Phase:** Stage 2 inverts polarity; flip sign (`-x`) in Daisy DSP firmware (free!) so overall polarity stays non-inverting.

**Into Daisy Seed `Audio In 1/2` (Pins 16 & 17):**
```
PAD_OUT ──[R6: 100Ω]──┬──► Daisy Audio In 1 (L) / Audio In 2 (R)
                      │
                   [D_CLAMP: BAT54S]  (Pin 1 → AGND, Pin 2 → 3V3A, Pin 3 → signal)
```
* `BAT54S` clamps accidental +18 dBu spikes safely to `3V3A`/`AGND` if a hot synth hits 0 dB mode. (Daisy Seed already has AC-coupling caps on `Audio In 1/2`.)

**`U4: ADG1436` (16-Lead TSSOP) Pinout:**
| Pin | Name | Connection | Pin | Name | Connection |
|---|---|---|---|---|---|
| 1 | `IN1` | Daisy **`D8`** (`PAD_SEL`) + 10 kΩ to `DGND` | 9 | `IN2` | Daisy **`D8`** (`PAD_SEL`) |
| 2 | `S1A` | Left `R5` (2.49 kΩ, −12 dB) | 10 | `S2A` | Right `R5` (2.49 kΩ, −12 dB) |
| 3 | `D1` | Left `U1B` Output (`PAD_OUT_L`) | 11 | `D2` | Right `U2B` Output (`PAD_OUT_R`) |
| 4 | `S1B` | Left `R4` (10 kΩ, 0 dB) | 12 | `S2B` | Right `R4` (10 kΩ, 0 dB) |
| 5 | `VSS` | **`-9VA`** (+ 100 nF to `AGND`) | 13 | `VDD` | **`+9VA`** (+ 100 nF to `AGND`) |
| 6 | `GND` | **`AGND`** | 14–16 | `NC` | Leave open |
| 7–8 | `NC` | Leave open | | | |

### 2.4 Stage 3 — Stereo Output Buffer (`U3A` / `U3B`, Unity Non-Inverting)
```
Daisy Audio Out ──[C4: 10uF NP]──┬──(+) U3A ──[R8: 100Ω]──┬──► FX_OUT
                                 │      ▲                 │
                           [R7: 100kΩ]  │           [R9: 100kΩ]
                                 │      │                 │
                                AGND   (-) ──┘           AGND
```
* `C4`: **10 µF / 25 V** non-polar electrolytic (Nichicon MUSE ES) or film
* `R7`, `R9`: **100 kΩ** pull-downs (prevent relay switching pops)
* `R8`: **100 Ω** short-circuit / cable-capacitance isolation resistor

---

## 3. Complete Daisy Seed 40-Pin Header Netlist

Wire the Daisy Seed 2×20-pin female headers in KiCad 1:1 to this table:

| Pin | Daisy Name | Net Name | Connects To |
|---|---|---|---|
| **1** | `D0` | `BTN_CHAR` | Tactile SW1 (to `DGND`) + 100 nF cap |
| **2** | `D1` | `BTN_MOVE` | Tactile SW2 (to `DGND`) + 100 nF cap |
| **3** | `D2` | `BTN_DIFF` | Tactile SW3 (to `DGND`) + 100 nF cap |
| **4** | `D3` | `BTN_TEXT` | Tactile SW4 (to `DGND`) + 100 nF cap |
| **5** | `D4` | `BTN_ALT` | Tactile SW5 (to `DGND`) + 100 nF cap |
| **6** | `D5` | `BTN_PRE` | Tactile SW6 (to `DGND`) + 100 nF cap |
| **7** | `D6` | `FS_CAPTURE` | 2-pin JST-XH to Footswitch 2 (to `DGND`) + 100 nF cap |
| **8** | `D7` | `BYP_SENSE` | Optional 10 kΩ → 2-pin header to Relay Bypass status |
| **9** | `D8` | `PAD_SEL` | `U4 (ADG1436)` Pins 1 & 9 + 10 kΩ pull-down to `DGND` |
| **10** | `D9` | `SPARE_D9` | Expansion header |
| **11** | `D10` | `SPARE_D10` | Expansion header |
| **12** | `D11` | `I2C1_SCL` | LED Driver `SCL` + **4.7 kΩ** pull-up to `3V3D` |
| **13** | `D12` | `I2C1_SDA` | LED Driver `SDA` + **4.7 kΩ** pull-up to `3V3D` |
| **14** | `D13` | `SPARE_D13` | Expansion header |
| **15** | `D14` | `SPARE_D14` | Expansion header |
| **16** | `Audio In 1` | `ADC_IN_L` | Left Stage 2 (`PAD_OUT_L` via `R6` + `BAT54S`) |
| **17** | `Audio In 2` | `ADC_IN_R` | Right Stage 2 (`PAD_OUT_R` via `R6` + `BAT54S`) |
| **18** | `Audio Out 1` | `DAC_OUT_L` | Left Stage 3 (`U3A` via `C4`) |
| **19** | `Audio Out 2` | `DAC_OUT_R` | Right Stage 3 (`U3B` via `C4`) |
| **20** | `AGND` | `AGND` | Analog ground star point (tied to `DGND` via net-tie here) |
| **21** | **`3V3A`** | **`3V3A`** | All 10 pot Pin 3s + `BAT54S` ADC clamp high side |
| **22** | `D15 / A0` | `POT_CHAR` | Pot 1 wiper + 100 nF to `AGND` |
| **23** | `D16 / A1` | `POT_MOVE` | Pot 2 wiper + 100 nF to `AGND` |
| **24** | `D17 / A2` | `POT_DIFF` | Pot 3 wiper + 100 nF to `AGND` *(3.3V max!)* |
| **25** | `D18 / A3` | `POT_TEXT` | Pot 4 wiper + 100 nF to `AGND` *(3.3V max!)* |
| **26** | `D19 / A4` | `POT_MIX` | Pot 5 wiper + 100 nF to `AGND` |
| **27** | `D20 / A5` | `POT_TILT` | Pot 6 wiper + 100 nF to `AGND` |
| **28** | `D21 / A6` | `POT_DRIFT` | Pot 7 wiper + 100 nF to `AGND` *(3.3V max!)* |
| **29** | `D22 / A7` | `POT_SENS` | Pot 8 wiper + 100 nF to `AGND` *(3.3V max!)* |
| **30** | `D23 / A8` | `POT_ECHO` | Pot 9 wiper + 100 nF to `AGND` *(3.3V max!)* |
| **31** | `D24 / A9` | `POT_OUT` | Pot 10 wiper + 100 nF to `AGND` |
| **32–37** | `D25–D30` | `SPARE_*` | Expansion header (`D29`/`D30` = external USB D−/D+ if desired) |
| **38** | **`3V3D`** | **`3V3D`** | LED Driver `VCC` + I2C pull-ups (`4.7 kΩ`) |
| **39** | **`VIN`** | **`+9V_DAISY`** | Filtered 9V from `FB1` |
| **40** | `DGND` | `DGND` | Digital ground (tied to `AGND` via net-tie at Pins 20/40) |

---

## 4. LED Driver Wiring (`U5`: TI `LP5018` 28-VSSOP or 32-VQFN)

* `VCC` ← **`3V3D`** (`100 nF` to `DGND`)
* `EN` ← **`3V3D`** (via 10 kΩ pull-up)
* `ADDR0`, `ADDR1` → **`DGND`** (sets 7-bit I2C address `0x28`, **never leave floating**)
* `SCL` / `SDA` → `I2C1_SCL` (`D11`) / `I2C1_SDA` (`D12`)
* `IREF` → **5.1 kΩ** resistor to `DGND` (~15 mA max per LED channel; plenty bright for diffused RGB LEDs, keeps total LED draw <150 mA)
* `OUT0–OUT17` → Cathodes of **6× Common-Anode RGB LEDs** (`CHAR`, `MOVE`, `DIFF`, `TEXT`, `ALT`, `PRE`); all 6 common anodes connect to **`+5V_LED`**.
* *(Hand-solder alternative: swap `LP5018` for **TLC59116** TSSOP-28 — 16 channels = 4× RGB slot LEDs + 4× single-color status LEDs, `REXT = 1.2 kΩ` for ~15 mA/ch.)*

---

## 5. 1590XX PCB Mechanical & Layout Checklist

* **PCB Dimensions:** `98 mm × 92 mm` (`≤ 100 × 100 mm` JLCPCB $2 4-layer tier), 1.6 mm FR-4, **4-layer** (`Sig / GND / PWR / Sig`).
* **Knob Grid (Top Side):**
  * 2 rows × 5 columns of **Alpha 9 mm vertical 10kB pots**
  * Horizontal pitch: **19.5 mm** (spans 78 mm centered on 98 mm PCB — fits 15–16 mm knobs comfortably)
  * Vertical pitch between Row 1 (`Y = 20 mm`) and Row 2 (`Y = 44 mm`): **24 mm** (leaves a clean corridor for the bottom-side Daisy Seed 2×20 socket at `Y = 32 mm` with 4.38 mm clearance on both sides!)
* **Row 3 (Buttons + RGB LEDs, `15.6 mm` pitch):**
  * **Switches (`SW1–SW6` at `Y = 74.5 mm`):** **Omron `B3F-1052`** (6×6 mm THT projected-stem) + **Omron `B32-1010`** 6 mm round snap-on cap → **13.0 mm** total height above PCB (pokes ~4.5 mm cleanly above the 1590XX lid; drill **6.5 mm** holes).
  * **RGB LEDs (`D1–D6` at `Y = 62.0 mm`):** 5 mm diffused common-anode RGB LEDs centered **12.5 mm** above each button (5.25 mm solid aluminum bridge between 8.0 mm bezel hole and 6.5 mm cap hole), soldered at ~8.5 mm standoff into 5 mm panel bezels (**8.0 mm** drill).
* **Clearances inside 1590XX (145 × 121 mm external, ~139 × 115 mm internal):**
  * Top margin: ~18–20 mm for 4× 1/4" jacks + 9V DC jack
  * Bottom margin: ~26–28 mm for `FS1` (Relay Bypass), `FS2` (`CAPTURE`), and your separate relay bypass module
* **Ground Partitioning:**
  * Keep **Zone A (Top-Left)**: `J_AUD`, `U1–U4`, `LT1054` (keep `LT1054` slightly separated from `U1A/U2A` 1 MΩ input nodes!)
  * Keep **Zone B (Bottom-Right)**: Daisy Seed headers, `U5` LED driver, buttons, `+5V_LED`
  * Single uninterrupted Layer 2 ground plane (use a KiCad `NetTie` only if separating `AGND`/`DGND` nets, placed right at Daisy Pins 20/40).

---

## 6. Next Step: Shared Pedal DSP Core + macOS Apple Silicon CLAP Plugin

To verify the exact sound and ergonomics before ordering PCBs, we can structure the software as **one shared C11 pedal engine** (`src/dsp/pedal_engine.c/.h`) with two thin wrappers:
1. **macOS Apple Silicon CLAP Plugin (`RetroPedal.clap`):**
   * Exposes the exact **10 knobs + `ALT` layer + 4 slot algorithm selectors + `patchbay` order + `Capture`/`Gesture` triggers + `0/-12 dB` pad simulation**.
   * Runs at 48 kHz / 64-sample blocks (matching Daisy Seed's exact DMA block size) so you hear the *identical* DSP you'll flash to hardware.
2. **Daisy Seed Firmware (`firmware/`):**
   * Calls the exact same `pedal_engine_process()` inside `libDaisy`'s audio callback, feeding it the 10 ADC values + button states + driving `LP5018` LEDs over I2C.
