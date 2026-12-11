# Smart Safety Device: schematic, Rev A (2026-10-10)

One A3 landscape sheet (420 x 297 mm, vector) covering both units: the Band (ESP32-S3 SuperMini)
and the Hub (DOIT ESP32 DevKit V1, 30-pin), matching firmware 1.2.0.

| File | What it is |
|---|---|
| `SmartSafetyDevice_Schematic_RevA_A3.pdf` | The drawing, plotted by KiCad 7.0.11 |
| `kicad/` | Editable KiCad 7 project. Open `SmartSafetyDevice.kicad_pro`. Custom module symbols are in `SSD.kicad_sym` (registered in the project's `sym-lib-table`); passives, switches and the diode use KiCad's standard libraries |
| `SmartSafetyDevice_BOM.csv` | Parts list with ratings, and Agreed / PROPOSED status |
| `SmartSafetyDevice_Schematic_RevA.svg` | Same sheet as SVG |
| `check/` | How the drawing was produced and verified (see below) |

## How it was checked
- `spec.py` lists every connection, written independently from the firmware pin map and the agreed wiring.
- `verify.py` exports KiCad's own netlist and compares it pin by pin: 32 of 32 nets match, 38 unused pins carry
  no-connect flags, 130 pins accounted for, no extra or missing connections (`verify_result.txt`).
- `build.py` also checks there are no dangling wire ends and every label sits on a wire.
- KiCad 7's command-line tool has no electrical rules check (ERC), so no ERC was run.
  Running ERC in the KiCad editor is a useful extra step; expect warnings about power inputs with no
  driving source, because no PWR_FLAG symbols are placed.

## Read before building
- Module pin numbers follow the most common breakout layout. Wire by the printed pin name.
- The A9 board's header positions vary, so its pin numbers are not shown. Connect it by silkscreen label.
- Everything in the dashed boxes is PROPOSED (batteries, chargers, switches, D1, boost converter). It has not been built or tested.
