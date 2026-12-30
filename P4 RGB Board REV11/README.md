# P4 RGB Board REV 11

Controller board for a P4 64x32 HUB75 panel with an ESP32-S3 N16R8 DevKit. 125 x 71.6 mm, 2 layers, all parts through-hole.

| File | What it is |
|---|---|
| `P4_RGB_Board_REV11.zip` | Full package: PCB, schematic, assembly sheet with parts list, 1:1 print, logo |
| `P4_RGB_Board_BOM.zip` | Earlier copy of the REV 11 package, without the editable schematic |
| `Gerber_P4_Display_Board1_2026-12-30.zip` | Gerber files exported from EasyEDA Pro. No GND copper fill in this export (see Status) |
| `P4_Display_Board1.json` | PCB only. EasyEDA: File > Import > EasyEDA (Standard), then Shift+B, then DRC |

## ESP32-S3 pins

| Signal | GPIO |
|---|---|
| R1, G1, B1 | 14, 21, 18 |
| R2, G2, B2 | 17, 16, 15 |
| A, B, C, D | 4, 5, 6, 7 |
| CLK, LAT, OE | 8, 9, 10 |
| COUNT | 1 |
| RTC SCL, SDA | 2, 41 |
| GPS signal | 42 |
| ESP-01 TX, RX | 40, 39 |

## Status

- Not yet built or tested.
- The hole distances for the green terminal and the battery are not measured yet. Do the 1:1 paper test before ordering.
- The 2026-12-30 Gerber has no GND copper fill (Copper Areas: 0). GND is joined by tracks only. Press Shift+B in EasyEDA and export again before ordering.
- No fuse on the board: use a 5 V supply with short-circuit protection.
