# Hardware Engineering Package

All schematics, PCB files, wiring diagrams, perfboard guides, and the Bill of Materials (BOM) for the Smart Safety Device.

## Folder Contents

| Path | Description |
|---|---|
| [`schematics/kicad-revA/`](schematics/kicad-revA/) | **Verified KiCad 7 Schematic (Rev A)** — A3 vector PDF, SVG, editable `.kicad_pro`/`.kicad_sch`, custom symbol library (`SSD.kicad_sym`), and automated netlist verification scripts (`32/32 nets verified`, `130/130 pins accounted for`) |
| [`schematics/kicad-pcb-workspace/`](schematics/kicad-pcb-workspace/) | Editable KiCad PCB layout & schematic project (`Smart Safety Device.kicad_pcb`, `.kicad_sch`, `.kicad_pro`) |
| [`schematics/proteus-style-revA/`](schematics/proteus-style-revA/) | Proteus-style schematic drawing (PDF, SVG, high-res PNG) + automated geometry verification scripts |
| [`schematics/wiring-diagrams/`](schematics/wiring-diagrams/) | Cirkit Designer full-system, wearable, and secondary-unit wiring diagrams + **A9 RX 10k/20k Voltage Divider Perfboard Guide** |
| [`bom/SmartSafetyDevice_BOM.csv`](bom/SmartSafetyDevice_BOM.csv) | Complete Bill of Materials with ratings and build status |

## Key Visual Diagrams

### Full-System Wiring (Cirkit Designer)
![Full System Wiring](schematics/wiring-diagrams/Full_System_Cirkit_Wiring.png)

### Wearable Band Wiring
![Wearable Band Wiring](schematics/wiring-diagrams/Wearable_Band_Cirkit_Wiring.png)

### Secondary Unit Wiring
![Secondary Unit Wiring](schematics/wiring-diagrams/Secondary_Unit_Cirkit_Wiring.png)

### A9 GSM RX Voltage Divider on Perfboard (3.3 V → 2.2 V)
![A9 RX Voltage Divider Perfboard](schematics/wiring-diagrams/A9_RX_Voltage_Divider_Perfboard.png)

> **Important Revision Note:** Schematic Rev A (`2026-10-10`) matches the Oct 10 pinout (A9 on GPIO 26/27, optional buzzer on GPIO 25). Production firmware `v1.0.0-A9` through **`v1.2.0` (Nov 24, 2026)** assigns A9 to **GPIO 18 (RX) / GPIO 19 (TX via 10k/20k divider)** and INMP441 to **GPIO 5 / 12 / 6** as illustrated in the perfboard guide above and documented in the root [`README.md`](../README.md#5-hardware--wiring-reference).
