# P10 3-Panel GPS Clock (HH:MM:SS)

**Infra DigiTech Pvt Ltd.** A one-row LED clock on **3 P10 panels** (96 × 16 px). It shows large **hours, minutes and seconds** using the full panel height. The time is set automatically from GPS, and a DS3231 RTC keeps the clock running without GPS. You can choose **12-hour or 24-hour** time from a phone (ESP-01 Wi-Fi) or with a switch.

```
 ┌──────────────────────────────────────────────────────────┐
 │    ██ ██  ▪  ██ ██  ▪  ██ ██                           • │ ← GPS dot
 │    ██ ██  ▪  ██ ██  ▪  ██ ██      HH : MM : SS (16 px)    │
 └──────────────────────────────────────────────────────────┘
                96 × 16 px  (3 × 1 P10 panels)
```

---

## What it does

| Feature | How it works |
|---|---|
| **Large time with seconds** | `HH:MM:SS` with 9 × 16 px digits, the full height of the panels |
| **Correct time from GPS** | SIM28ML GPS (UTC) + 5:30 → IST, written to the RTC |
| **Never stops** | The display runs from the DS3231 RTC when there is no GPS |
| **Self-correcting** | The RTC is set on the first fix, on GPS reconnection, and every 10 min if it is off by more than 2 s |
| **Safe RTC read** | A bad I²C read is skipped. GPS time is shown instead if GPS is locked. |
| **12 / 24-hour** | From the phone (ESP-01) **or** the D3 switch. The last action wins. |
| **GPS status dot** | The top-right pixel blinks once a second while GPS is locked, and stays off without GPS |
| **Blinking colons** | Both colons blink every 500 ms, in step with the RTC seconds |

**Display examples**

- 24-hour: `21:05:38`
- 12-hour: `09:05:38` (no AM/PM text)

---

## Folder contents

```
P10 3-Panel GPS Clock/
├── P10_3Panel_GPS_Clock/
│   └── P10_3Panel_GPS_Clock.ino   ← clock firmware (ATmega328P)
└── README.md
```

**ESP-01 code:** this clock understands the same Wi-Fi commands as the 2-panel clock (`FMT,12` / `FMT,24`, 1200 baud, sent on GPIO2). You can use `ESP01_Format_Controller.ino` from the folder **`P10_2Panel_GPS_Clock_ESP01_AMPM Controller`**. The ESP-01 is optional. Without it, use the D3 switch.

---

## Hardware

### Parts

| Part | Purpose |
|---|---|
| ATmega328P (16 MHz, Arduino Uno bootloader) | Main controller |
| 3 × P10 LED panels (32 × 16) in one row | Display |
| SIM28ML GPS module + antenna | Time source |
| DS3231 RTC module + CR2032 battery | Keeps time without GPS |
| ESP-01 (optional) | Wi-Fi 12/24-hour control |
| Switch or jumper | Manual 12/24-hour selection |
| Buzzer | On D2 (driven HIGH at start-up) |

### Wiring — ATmega328P

| ATmega pin | Arduino pin | Connects to |
|---|---|---|
| Pin 2 (PD0) | D0 / RX | GPS **TX** (9600 baud) |
| Pin 4 (PD2) | D2 | Buzzer |
| Pin 5 (PD3) | D3 | 12/24-hour switch → GND |
| Pin 6 (PD4) | D4 | ESP-01 **GPIO2** (optional) |
| Pin 27 (PC4) | A4 / SDA | DS3231 SDA |
| Pin 28 (PC5) | A5 / SCL | DS3231 SCL |
| SPI + D6/D7/D8/D9 | — | P10 panel connector (standard DMD2 wiring) |
| GND | GND | GPS, RTC, ESP-01 and panel ground (**all grounds common**) |

### Wiring — ESP-01 (optional)

| ESP-01 pin | Connects to |
|---|---|
| GPIO2 | ATmega pin 6 (D4) |
| GND | ATmega GND |
| VCC, CH_PD (EN) | **3.3 V** (not 5 V) |

> ⚠️ Unplug the GPS from D0 while uploading code. It shares the RX line.

---

## 12 / 24-hour selection

Two ways, and **the last action wins**.

### 1. Manual switch (D3)

| D3 | Format |
|---|---|
| **Open** (normal) | 24-hour |
| **Connected to GND** | 12-hour |

- **At power-up, the switch decides the format.**
- After that, moving the switch changes the format (50 ms debounce).

### 2. Phone (ESP-01 Wi-Fi)

1. Connect to Wi-Fi **`INFRA-CLOCK`**, password **`12345678`**.
2. Open **http://192.168.4.1**.
3. Tap **12 HOUR** or **24 HOUR**.

The app can change the format at any time, even if the switch is left in one position. After a power cut, the clock goes back to what the switch says.

---

## Display layout (pixel map)

```
 5 | 9 2 9 | 5 3 5 | 9 2 9 | 5 3 5 | 9 2 9 | 5   = 96 px
   |  H H  |   :   |  M M  |   :   |  S S  |
```

- Digits start at x = 5, 16, 38, 49, 71 and 82, and fill rows 0 to 15
- Colon dots are 3 × 3 px at x = 30 and x = 63 (rows 4–6 and 10–12)
- GPS dot: x = 95, y = 0 (top-right corner, clear of the digits)

This is the same digit layout as the 6-panel clock, on one row of panels.

---

## How the code works (short version)

```
loop():
  serviceESP()             ← read "FMT,12" / "FMT,24" from the ESP-01 on D4
  serviceFormatSwitch()    ← debounced switch on D3
  serviceGPS()             ← feed GPS bytes to TinyGPSPlus
  synchronizeRTCFromGPS()  ← correct the RTC when GPS is valid
  every 100 ms → showClockNow()   (safe RTC read → draw time)
  every 500 ms → blink the colons
  updateGpsDot()
```

- Only changed pixels are redrawn, so there is no flicker. Digits are stored in flash (PROGMEM).
- The ESP link runs at 1200 baud because the P10 refresh interrupt garbles SoftwareSerial at 9600 baud.
- If the RTC lost power, it is set to the compile time until GPS takes over. If no RTC is found, the panel shows `RTC ERROR`.

---

## Settings you may want to change

| Setting | Default | Meaning |
|---|---|---|
| `DISPLAY_BRIGHTNESS` | `60` | Panel brightness (0–255) |
| `IST_OFFSET` | `19800` | Time-zone offset in seconds (+5:30) |
| `GPS_SYNC_INTERVAL` | `600000` | GPS vs RTC check interval (ms) |
| `GPS_DOT_ON_MS` | `500` | GPS dot on-time in each second |
| `ESP_BAUD` | `1200` | ESP link speed. **Must match the ESP-01 code** |

---

## Building and uploading

**Libraries** (Arduino IDE → Library Manager): **TinyGPSPlus** (Mikal Hart), **RTClib** (Adafruit) + Adafruit BusIO, **DMD2** (Freetronics). Wire, SPI and SoftwareSerial are built in.

**Board:** Arduino Uno (ATmega328P, 16 MHz). Open `P10_3Panel_GPS_Clock/P10_3Panel_GPS_Clock.ino` and upload.

**Verified build:** compiles with no warnings. It uses **20,840 bytes flash (63.6 %)** and **906 bytes RAM (44.2 %)**, plus about 192 bytes that DMD2 allocates at run time for the 96 × 16 frame buffer.

---

## Troubleshooting

| Symptom | Check |
|---|---|
| `RTC ERROR` on panel | DS3231 wiring on A4/A5, module power |
| GPS dot never blinks | Antenna needs a clear sky view. GPS TX → D0. 9600 baud |
| Phone button does nothing | ESP GPIO2 → D4, common GND, `ESP_BAUD` the same on both. Try **Send again to clock** |
| Format changes back after a power cut | At power-up the D3 switch decides: open = 24-hour, GND = 12-hour |
| Upload fails | Disconnect the GPS from D0 during upload |

---

## Known limitations

- While the ESP-01 is sending a command (about 0.2 s), the display may flicker briefly and a few GPS bytes may be dropped. This is harmless, because the GPS sends a new time every second.
- If the RTC is missing, changing the format clears the `RTC ERROR` message from the panel.

---

**Manufactured by:** Infra DigiTech Pvt Ltd — [infra-digitech.com](https://infra-digitech.com)
