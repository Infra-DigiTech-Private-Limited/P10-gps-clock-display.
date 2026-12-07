# P10 Common Circuit Diagram (all P10 projects)

This page covers the wiring shared by the P10 projects: P10 panels, DS3231 RTC, SIM28ML GPS and the ESP-01 Wi-Fi link.

Every P10 sketch in this repo drives the panels with **DMD2 `SPIDMD`** using its default pins. So the controller → panel wiring is the same in every project, and it is documented once here.

![P10 common circuit diagram](p10-common-circuit-diagram.svg)

Files: [`p10-common-circuit-diagram.svg`](p10-common-circuit-diagram.svg) (scalable) · [`p10-common-circuit-diagram.png`](p10-common-circuit-diagram.png) (for printing).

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

## ESP-01 Wi-Fi link (3-Panel GPS Clock, 2-Panel GPS Clock ESP01)

| ESP-01 pin | Connects to |
|---|---|
| GPIO2 | ATmega328P **D4 / chip pin 6** (SoftwareSerial RX) |
| VCC, CH_PD (EN) | **+3.3 V only** (never 5 V) |
| GND | ATmega GND |
| TX, RX, GPIO0, RST | not connected |

- One wire, ESP-01 → ATmega only. The ESP sends `FMT,12` / `FMT,24` at **1200 baud** (`ESP_BAUD` must match in both sketches). 1200 is used because the P10 refresh interrupt garbles SoftwareSerial at 9600.
- GPIO2 is used instead of TX because the ESP8266 prints boot messages on TX at power-up.
- **Do not add a pull-down** on the GPIO2 wire: GPIO2 must be HIGH when the ESP-01 boots. The link idles HIGH, so it works as is.
- The Target Date 3-Panel project is different: its ESP talks to the Uno on D0 at 9600 baud.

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
python3 tools/gen_p10_diagrams.py p10-common-circuit-diagram.svg clock.svg
rsvg-convert -w 1460 p10-common-circuit-diagram.svg -o p10-common-circuit-diagram.png   # optional PNG
```
