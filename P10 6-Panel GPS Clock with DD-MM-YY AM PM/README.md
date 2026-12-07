# P10 6-Panel GPS Clock with AM/PM (HH:MM:SS + Date)

**Infra DigiTech Pvt Ltd.** The same 6-panel GPS clock as the folder `P10 6-Panel GPS Clock with DD-MM-YY`, but **12-hour mode now shows AM / PM** after the seconds. 24-hour mode keeps the original spacing.

```
 12-hour (D3 to GND):
 ┌──────────────────────────────────────────────────────────┐
 │                                                        • │ ← GPS dot
 │   ██ ██ ▪ ██ ██ ▪ ██ ██                                  │
 │   ██ ██ ▪ ██ ██ ▪ ██ ██  PM    ← HH:MM:SS + AM/PM         │
 │                                                          │
 │          25 NOV 2026 WEDNESDAY                           │
 └──────────────────────────────────────────────────────────┘

 24-hour (D3 open):
 ┌──────────────────────────────────────────────────────────┐
 │    ██ ██  ▪  ██ ██  ▪  ██ ██      ← HH : MM : SS          │
 │          25 NOV 2026 WEDNESDAY                           │
 └──────────────────────────────────────────────────────────┘
```

---

## What's new in this version

| | Previous folder | **This folder** |
|---|---|---|
| 12-hour mode | `09:05:30`, no AM/PM | **`09:05:30 PM`** |
| 12-hour spacing | Same as 24-hour | **Tighter**, to make room for AM/PM |
| 24-hour mode | `21:05:30` | `21:05:30` (unchanged) |
| Fixed 12-hour option | — | **`USE_FORMAT_SWITCH 0`** forces 12-hour + AM/PM with no switch |

Everything else is the same: GPS time sync, DS3231 RTC fallback, safe RTC read, full date line, GPS status dot and blinking colons.

---

## Folder contents

```
P10 6-Panel GPS Clock with DD-MM-YY AM PM/
├── GPS_P10_CLOCK_12H_AMPM_24H/
│   └── GPS_P10_CLOCK_12H_AMPM_24H.ino   ← clock firmware (ATmega328P)
├── circuit/
│   ├── connection-diagram.svg           ← connection diagram
│   └── connection-diagram.png           ← same, for printing
└── README.md
```

This is a single ATmega328P sketch. It has no ESP-01 or Wi-Fi.

---

## Features

| Feature | How it works |
|---|---|
| **Large time with seconds** | `HH:MM:SS` with 9 × 16 px digits |
| **AM / PM** (12-hour) | Small 4 × 7 px letters after the seconds, bottom-aligned with the digits. Redrawn only when it changes. |
| **Full date line** | `25 NOV 2026 WEDNESDAY`, redrawn only when the date changes |
| **Correct time from GPS** | SIM28ML GPS (UTC) + 5:30 → IST, written to the RTC |
| **Never stops** | The display runs from the DS3231 RTC when there is no GPS |
| **Self-correcting** | RTC is set on the first fix, on GPS reconnection, and every 10 min if it is off by more than 2 s |
| **Safe RTC read** | A bad I²C read is skipped. GPS time is shown instead if GPS is locked. |
| **GPS status dot** | Top-right pixel blinks once a second while GPS is locked, and stays off without GPS |

---

## Hardware and wiring

![Connection diagram](circuit/connection-diagram.svg)

P10 connector pinout and panel chain order are shared by all P10 projects: see [P10 Common Circuit Diagram](../P10%20Common%20Circuit%20Diagram/).

| ATmega pin | Arduino pin | Connects to |
|---|---|---|
| Pin 2 (PD0) | D0 / RX | GPS **TX** (9600 baud) |
| Pin 4 (PD2) | D2 | Buzzer |
| Pin 5 (PD3) | D3 | 12/24-hour switch or jumper → GND |
| Pin 27 (PC4) | A4 / SDA | DS3231 SDA |
| Pin 28 (PC5) | A5 / SCL | DS3231 SCL |
| Pins 12, 13, 14, 15, 17, 19 | D6, D7, D8, D9, D11, D13 | P10 HUB12 IN: A, B, LAT, OE, R, CLK ([P10 Common Circuit Diagram](../P10%20Common%20Circuit%20Diagram/)) |
| GND | GND | All grounds common |

Display: 6 × P10 panels (32 × 16) in a 3 × 2 layout = 96 × 32 px.

Display chain (viewed from the back): bottom row P1 → P2 → P3, then up to the top row P4 → P5 → P6.

> ⚠️ Unplug the GPS from D0 while uploading code (remove J2 in the diagram).

---

## 12 / 24-hour selection

### With the switch (default: `#define USE_FORMAT_SWITCH 1`)

| D3 | Format | Example |
|---|---|---|
| **Open** | 24-hour | `21:05:30` |
| **Connected to GND** | 12-hour + AM/PM | `09:05:30 PM` |

- The internal pull-up is used, so no resistor is needed.
- It can be changed while running (50 ms debounce). Only the time row is redrawn, and the date stays on screen.
- 12-hour: midnight = `12:00:00 AM`, noon = `12:00:00 PM`, leading zero shown (`01`).

### Without a switch (`#define USE_FORMAT_SWITCH 0`)

The clock is always 12-hour + AM/PM, and D3 is ignored.

---

## Display layout (pixel map)

**24-hour** (original spacing, 86 px time, centred):

```
 5 | 9 2 9 | 5 3 5 | 9 2 9 | 5 3 5 | 9 2 9 | 5            = 96 px
   |  H H  |   :   |  M M  |   :   |  S S  |
 digits x = 5, 16, 38, 49, 71, 82     colon dots x = 30, 63
```

**12-hour** (tight spacing + AM/PM):

```
 4 | 9 1 9 | 3 3 3 | 9 1 9 | 3 3 3 | 9 1 9 | 3 | AM 10 | 4 = 96 px
   |  H H  |   :   |  M M  |   :   |  S S  |   |  P M  |
 digits x = 4, 14, 32, 42, 60, 70     colon dots x = 26, 54
 AM/PM  x = 82..91, rows 11..17 (bottom-aligned with the digits)
```

- **Time row:** rows 2 to 17 (16 px tall)
- **Date row:** rows 23 to 29, small 4 × 7 font, centred. Every date from 2026 to 2099 fits (the longest is 94 px).
- **GPS dot:** x = 95, y = 0, clear of the AM/PM letters

---

## How the code works (short version)

```
loop():
  serviceFormatPin()       ← debounced D3 switch (skipped if USE_FORMAT_SWITCH 0)
  serviceGPS()             ← feed GPS bytes to TinyGPSPlus
  synchronizeRTCFromGPS()  ← correct the RTC when GPS is valid
  every 100 ms → showClockNow()   (safe RTC read → time, AM/PM, date)
  every 500 ms → blink the colons
  updateGpsDot()
```

- `applyLayout()` works out the digit and colon positions for the selected mode.
- `drawAmPm()` clears the AM/PM box and draws `AM` or `PM` only when it changes.
- Only changed pixels are redrawn, so there is no flicker. Fonts are stored in flash (PROGMEM).

---

## Settings you may want to change

| Setting | Default | Meaning |
|---|---|---|
| `USE_FORMAT_SWITCH` | `1` | `1` = D3 switch, `0` = always 12-hour + AM/PM |
| `dmd.setBrightness(250)` in `setup()` | `250` | Panel brightness (0–255) |
| `IST_OFFSET` | `19800` | Time-zone offset in seconds (+5:30) |
| `GPS_SYNC_INTERVAL` | `600000` | GPS vs RTC check interval (ms) |
| `GPS_DOT_ON_MS` | `500` | GPS dot on-time in each second |
| `STRETCH_TO_16` | `1` | `1` = 16 px digits, `0` = 12 px digits |

---

## Building and uploading

**Libraries** (Arduino IDE → Library Manager): **TinyGPSPlus** (Mikal Hart), **RTClib** (Adafruit) + Adafruit BusIO, **DMD2** (Freetronics). Wire and SPI are built in.

**Board:** Arduino Uno (ATmega328P, 16 MHz). Open `GPS_P10_CLOCK_12H_AMPM_24H/GPS_P10_CLOCK_12H_AMPM_24H.ino` and upload.

**Verified build:** compiles with no warnings, with both `USE_FORMAT_SWITCH 1` and `0`. It uses about **22.5 KB flash (69 %)** and **1,059 bytes RAM (52 %)**, plus about 384 bytes that DMD2 allocates at run time for the frame buffer.

---

## Troubleshooting

| Symptom | Check |
|---|---|
| `RTC ERROR` on panel | DS3231 wiring on A4/A5, module power |
| GPS dot never blinks | Antenna needs a clear sky view. GPS TX → D0. 9600 baud |
| No AM/PM shown | D3 must be connected to GND (or set `USE_FORMAT_SWITCH 0`) |
| Wrong format | D3 open = 24-hour, D3 to GND = 12-hour + AM/PM |
| Upload fails | Disconnect the GPS from D0 during upload |

---

**Manufactured by:** Infra DigiTech Pvt Ltd — [infra-digitech.com](https://infra-digitech.com)
