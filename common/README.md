# Common — P10 panel, RTC and GPS connection (all P10 projects)

Every P10 sketch in this repo drives the panels with **DMD2 `SPIDMD`** using its default pins. So the controller → panel wiring is the same in every project, and it is documented once here.

![P10 HUB12 connection](p10-hub12-connection.svg)

Files: [`p10-hub12-connection.svg`](p10-hub12-connection.svg) (scalable) · [`p10-hub12-connection.png`](p10-hub12-connection.png) (for printing).

## Controller → P10 input connector

| ATmega328P (Arduino pin / chip pin) | HUB12 pin | Signal |
|---|---|---|
| D9 / 15 | 1 | OE — output enable, brightness (PWM) |
| D6 / 12 | 3 | A — row select |
| D7 / 13 | 5 | B — row select |
| D13 / 19 (SPI SCK) | 9 | CLK — shift clock |
| D8 / 14 | 11 | LAT — latch (also called STB / SCLK) |
| D11 / 17 (SPI MOSI) | 13 | R — pixel data |
| GND | 2, 4, 6, 8, 10, 12, 14, 16 | GND |
| — | 7 (C), 15 (G) | not used (1/4-scan, single colour) |

- Keep **D10** free. It is the SPI SS pin and must stay an output for SPI to work as master.
- D12 (MISO) is taken by the SPI hardware but not wired to the panel.

## RTC (DS3231) connection

| DS3231 module | ATmega328P (Arduino pin / chip pin) |
|---|---|
| SCL | A5 / 28 |
| SDA | A4 / 27 |
| VCC | +5V |
| GND | GND |

The module already has 4.7k pull-ups on SDA/SCL, so no extra resistors are needed. Keep its backup battery fitted so time survives power cuts.

## GPS (SIM28ML) connection

| GPS module | ATmega328P (Arduino pin / chip pin) |
|---|---|
| TX | D0 RXD / 2, through jumper J2 |
| RX | not connected (the clock only listens) |
| VCC | +5V (check your module board: a bare SIM28ML chip runs on 3.3 V) |
| GND | GND |

- 9600 baud. The antenna needs a clear view of the sky.
- D0 is also the upload pin. **Remove J2 (or unplug GPS TX) while uploading.**

## Panel chain order (viewed from the back)

DMD2 shifts the **top** row of panels out first, so it ends up farthest from the controller. The controller cable therefore goes into the **bottom** row:

| Layout | Chain (controller → … ) |
|---|---|
| 3 × 1 (96 × 16) | P1 → P2 → P3 |
| 3 × 2 (96 × 32) | bottom row P1 → P2 → P3, then P3 OUT goes up to P4 IN, top row P4 → P5 → P6 |

If the top and bottom halves appear swapped, swap the cable between the rows (P3 OUT → P4 IN).

## Other pins used in this repo

| Pin | Used for | Projects |
|---|---|---|
| D0 (RX) | GPS TX, 9600 baud (unplug while uploading) | 6-Panel clocks, 3-Panel, 2-Panel ESP01 |
| D0 (RX) | ESP link, 9600 baud | Target Date 3-Panel |
| D2 | Buzzer | 6-Panel clocks, 3-Panel, 2-Panel ESP01 |
| D3 | 12/24 h switch to GND (internal pull-up) | 6-Panel clocks, 3-Panel, 2-Panel ESP01 |
| D4 | ESP-01 GPIO2 → SoftwareSerial RX | 3-Panel, 2-Panel ESP01 |
| A4 / A5 | DS3231 SDA / SCL | all P10 projects |

Each project folder has its own `circuit/` diagram for the full board.

## Not shown

Panel power: every P10 panel has its own 5 V screw terminals. Size the supply for the number of panels, and join panel GND with controller GND.

## Editing the diagrams

All P10 diagrams are drawn by [`tools/gen_p10_diagrams.py`](tools/gen_p10_diagrams.py):

```
python3 tools/gen_p10_diagrams.py common.svg clock.svg
rsvg-convert -w 1460 common.svg -o common.png   # optional PNG
```
