# P10 6-Panel GPS Clock (HH:MM:SS + Date)

**Infra DigiTech Pvt Ltd.** A full-size LED clock on **6 P10 panels** (3 wide × 2 high, 96 × 32 px). It shows large **hours, minutes and seconds** and, below them, the **full date with the weekday**. The time is set automatically from GPS, and a DS3231 RTC keeps the clock running when the GPS signal is lost.

```
 ┌──────────────────────────────────────────────────────────┐
 │                                                        • │ ← GPS dot (blinks when GPS is locked)
 │    ██ ██  ▪  ██ ██  ▪  ██ ██                             │
 │    ██ ██  ▪  ██ ██  ▪  ██ ██      ← HH : MM : SS (16 px)  │
 │                                                          │
 │          25 NOV 2026 WEDNESDAY    ← date (7 px)           │
 └──────────────────────────────────────────────────────────┘
                 96 × 32 px  (3 × 2 P10 panels)
```

---

## What it does

| Feature | How it works |
|---|---|
| **Large time with seconds** | `HH:MM:SS` uses all 6 panels. The digits are 9 px wide and 16 px tall. |
| **Full date line** | Day, month, year and weekday, for example `25 NOV 2026 WEDNESDAY`. It is redrawn only when the date changes. |
| **Correct time from GPS** | The SIM28ML GPS gives UTC time. The clock adds +5:30 (IST) and writes it to the RTC. |
| **Never stops** | The display reads the **DS3231 RTC**, so the clock keeps running without GPS. |
| **Self-correcting** | The RTC is set from GPS on the first fix, every time GPS comes back, and every 10 minutes if it has drifted by more than 2 seconds. |
| **Safe RTC read** | Every RTC reading is checked first. A bad I²C read is skipped, and if GPS is locked, GPS time is shown instead. |
| **12 / 24-hour switch** | A switch or jumper on D3 selects the format. You can change it while the clock is running. |
| **GPS status dot** | The top-right pixel blinks once a second while GPS is locked. It stays off when the clock is running on the RTC. |
| **Blinking colons** | The colons blink every 500 ms, in step with the RTC seconds. |

---

## Folder contents

```
P10 6-Panel GPS Clock with DD-MM-YY/
├── GPS_P10_CLOCK_FINAL_12_24H_SWITCH/
│   └── GPS_P10_CLOCK_FINAL_12_24H_SWITCH.ino   ← clock firmware (ATmega328P)
└── README.md
```

This version is a **single ATmega328P sketch**. It has no ESP-01 or Wi-Fi.

---

## Hardware

### Parts

| Part | Purpose |
|---|---|
| ATmega328P (16 MHz, Arduino Uno bootloader) | Main controller |
| 6 × P10 LED panels (32 × 16), 3 × 2 layout | Display |
| SIM28ML GPS module + antenna | Time source |
| DS3231 RTC module + CR2032 battery | Keeps time without GPS |
| Switch or jumper | 12 / 24-hour selection |
| Buzzer | On D2 (driven HIGH at start-up) |

### Wiring

| ATmega pin | Arduino pin | Connects to |
|---|---|---|
| Pin 2 (PD0) | D0 / RX | GPS **TX** (9600 baud) |
| Pin 4 (PD2) | D2 | Buzzer |
| Pin 5 (PD3) | D3 | 12/24-hour switch or jumper → GND |
| Pin 27 (PC4) | A4 / SDA | DS3231 SDA |
| Pin 28 (PC5) | A5 / SCL | DS3231 SCL |
| SPI + D6/D7/D8/D9 | — | P10 panel connector (standard DMD2 wiring) |
| GND | GND | GPS, RTC and panel ground (**all grounds common**) |

> ⚠️ Unplug the GPS from D0 while uploading code. It shares the RX line.

---

## 12 / 24-hour selection (D3)

| D3 | Format | Example |
|---|---|---|
| **Open** (nothing connected) | **24-hour** (normal) | `21:05:30` |
| **Connected to GND** | **12-hour** (no AM/PM text) | `09:05:30` |

- The pin uses the internal pull-up, so no resistor is needed.
- It can be changed while the clock is running (50 ms debounce). Only the time row is redrawn, and the date stays on screen.
- In 12-hour mode, midnight and noon show as `12`, and hours below 10 show a leading zero (`01`).

---

## Display layout (pixel map)

**Time row** (rows 2 to 17, 86 px wide, centred):

```
 5 | 9 2 9 | 5 3 5 | 9 2 9 | 5 3 5 | 9 2 9 | 5   = 96 px
   |  H H  |   :   |  M M  |   :   |  S S  |
```

- Digits start at x = 5, 16, 38, 49, 71 and 82
- Colon dots are 3 × 3 px at x = 30 and x = 63

**Date row** (rows 23 to 29):

- A small 4 × 7 px font. **M** and **W** are 5 px wide.
- Format: `DD MON YYYY WEEKDAY`, with no comma
- Centred automatically. On Wednesday (the longest weekday name) the spaces between words are 1 px narrower so the line fits.
- Every date from 2026 to 2099 was checked. The longest line is **94 px**, which fits in 96 px.

**GPS dot:** the pixel at x = 95, y = 0 (top-right corner).

---

## How the code works (short version)

```
loop():
  serviceFormatPin()       ← debounced 12/24-hour switch on D3
  serviceGPS()             ← feed GPS bytes to TinyGPSPlus
  synchronizeRTCFromGPS()  ← correct the RTC when GPS is valid
  every 100 ms → showClockNow()   (safe RTC read → draw time and date)
  every 500 ms → blink the colons
  updateGpsDot()           ← GPS status pixel
```

- **Flicker-free drawing:** only the pixels that changed are redrawn.
- **Fonts in flash:** the large digits and the small date font are stored in PROGMEM to save RAM.
- **GPS validity check:** date, time and location must all be fresh (under 2–3 s old) and inside sensible ranges (year 2020–2099, real calendar dates).
- **RTC fallback:** if the RTC lost power, it is set to the compile time until GPS takes over. If no RTC is found, the panel shows `RTC ERROR`.

---

## Settings you may want to change

| Setting | Default | Meaning |
|---|---|---|
| `dmd.setBrightness(250)` in `setup()` | `250` | Panel brightness (0–255) |
| `IST_OFFSET` | `19800` | Time-zone offset in seconds (+5:30) |
| `GPS_SYNC_INTERVAL` | `600000` | How often GPS is compared with the RTC (ms) |
| `GPS_DOT_ON_MS` | `500` | How long the GPS dot stays on in each second |
| `BLINK_INTERVAL` | `500` | Colon blink time (ms) |
| `STRETCH_TO_16` | `1` | `1` = 16 px tall digits, `0` = 12 px tall digits |

---

## Building and uploading

**Libraries** (Arduino IDE → Library Manager):

| Library | Notes |
|---|---|
| **TinyGPSPlus** (Mikal Hart) | GPS decoding |
| **RTClib** (Adafruit), plus Adafruit BusIO | DS3231 |
| **DMD2** (Freetronics) | P10 panels |
| Wire, SPI | Built in |

**Board:** Arduino Uno (ATmega328P, 16 MHz). Open `GPS_P10_CLOCK_FINAL_12_24H_SWITCH/GPS_P10_CLOCK_FINAL_12_24H_SWITCH.ino` and upload.

**Verified build:** compiles with no warnings. It uses about **22.3 KB flash (68 %)** and **1,050 bytes RAM (51 %)**. DMD2 also allocates about 384 bytes at run time for the 96 × 32 frame buffer.

---

## Troubleshooting

| Symptom | Check |
|---|---|
| Panel shows `RTC ERROR` | DS3231 wiring on A4/A5, module power |
| GPS dot never blinks | Antenna needs a clear sky view. GPS TX → D0. Baud 9600 |
| Time correct but slowly drifts | Normal without GPS. The DS3231 drifts only a few seconds a month |
| Wrong 12/24-hour format | D3 open = 24-hour, D3 to GND = 12-hour |
| Upload fails | Disconnect the GPS from D0 during upload |

---

**Manufactured by:** Infra DigiTech Pvt Ltd — [infra-digitech.com](https://infra-digitech.com)
