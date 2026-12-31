# RetroPedal — KiCad 8/9 Hardware Project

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
