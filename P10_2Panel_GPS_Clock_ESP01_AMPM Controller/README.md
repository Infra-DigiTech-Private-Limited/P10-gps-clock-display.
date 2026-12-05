# P10 GPS Digital Clock (ATmega328P + ESP-01)

**Infra DigiTech Pvt Ltd** — a large LED wall clock that sets itself from GPS, keeps running from a DS3231 RTC when GPS is lost, and lets you choose **12-hour or 24-hour** time from a phone (over Wi-Fi) or from a switch on the board.

```
   ┌──────────────────────────────────────────────┐
   │   ██ ██ : ██ ██  PM        (12-hour mode)     │
   │      ██ ██ : ██ ██         (24-hour mode)     │
   └──────────────────────────────────────────────┘
          P10 LED panels, 3 wide × 2 high (96 × 32 px)
          The clock uses 2 of them (64 × 16 px)
```

---

## What it does

| Feature | How it works |
|---|---|
| **Always correct time** | The GPS module (SIM28ML) gives UTC time. The clock adds +5:30 (IST) and writes it to the RTC. |
| **Never stops** | The display always reads the **DS3231 RTC**. If the GPS signal is lost (indoors, antenna unplugged), the clock keeps running. |
| **Self-correcting** | The RTC is set from GPS on the first fix, every time GPS comes back, and every 10 minutes if it has drifted by more than 2 seconds. |
| **12 / 24-hour format** | Change it from a phone over Wi-Fi **or** with a switch on the board. Whichever was used **last** wins. |
| **Remembers settings** | The chosen format is saved in EEPROM, so it survives a power cut. |
| **Blinking colon** | The colon blinks once per second, in step with the RTC seconds. |

**Display examples**

- 12-hour: `01:23 AM` (AM/PM in small letters to the right)
- 24-hour: `13:23` (centred, no AM/PM)

---

## Repository layout

```
P10_2Panel_GPS_Clock_ESP01_AMPM Controller/
├── ATmega328P_Clock/
│   └── ATmega328P_Clock.ino          ← main clock (GPS + RTC + P10 display)
├── ESP01_Format_Controller/
│   └── ESP01_Format_Controller.ino   ← Wi-Fi page for 12/24-hour control
└── README.md
```

Each sketch is in a folder with the same name, which the Arduino IDE needs in order to open it.

---

## Hardware

### Parts

| Part | Purpose |
|---|---|
| ATmega328P (16 MHz, Arduino Uno bootloader) | Main controller |
| 6 × P10 LED panels (32 × 16) in a 3 × 2 layout | Display |
| SIM28ML GPS module + antenna | Time source |
| DS3231 RTC module + CR2032 battery | Keeps time without GPS |
| ESP-01 (ESP8266) | Wi-Fi control page |
| Toggle switch | Manual 12/24-hour selection |
| Buzzer | On D2 (driven HIGH at start-up) |

### Wiring — ATmega328P

| ATmega pin | Arduino pin | Connects to |
|---|---|---|
| Pin 2 (PD0) | D0 / RX | GPS **TX** (9600 baud) |
| Pin 4 (PD2) | D2 | Buzzer |
| Pin 5 (PD3) | D3 | Format switch → GND |
| Pin 6 (PD4) | D4 | ESP-01 **GPIO2** |
| Pin 27 (PC4) | A4 / SDA | DS3231 SDA |
| Pin 28 (PC5) | A5 / SCL | DS3231 SCL |
| SPI + D6/D7/D8/D9 | — | P10 panel connector (standard DMD2 wiring) |
| GND | GND | GPS, RTC, ESP-01 and panel ground (**all grounds common**) |

> ⚠️ Unplug the GPS from D0 while uploading code over USB/serial. It shares the RX line.

### Wiring — ESP-01

| ESP-01 pin | Connects to |
|---|---|
| GPIO2 | ATmega pin 6 (D4) |
| GND | ATmega GND |
| VCC, CH_PD (EN) | **3.3 V** (not 5 V) |

Only one wire is needed for data, because the ESP-01 only sends to the clock.
GPIO2 is used, not TX (GPIO1), because the ESP8266 prints boot messages on TX at power-up, and those would reach the clock as junk.

> GPIO2 must be HIGH when the ESP-01 boots. The serial line idles HIGH and D4 is an input, so this works, but **do not add a pull-down resistor** to this wire.

---

## Using the clock

### Option 1 — From a phone (Wi-Fi)

1. Connect to the Wi-Fi network **`INFRA-CLOCK`**, password **`12345678`**.
2. Open **http://192.168.4.1** in a browser.
3. Tap **12 HOUR** or **24 HOUR**. The clock changes within a second.
4. If the clock didn't change, tap **Send again to clock**.

The page shows the format last chosen in the app. Each command is sent 3 times, so one garbled message doesn't matter.

### Option 2 — Manual switch (D3)

| Switch moved to | Format |
|---|---|
| **OPEN** | 12-hour |
| **CLOSED** (to GND) | 24-hour |

The switch only acts when it is **moved**. Its position at power-up is ignored and the saved format is used instead. This way the app can still change the format afterwards, even if the switch is left in one position.

---

## How the code works (short version)

### `ATmega328P_Clock.ino`

```
loop():
  serviceESP()            ← read "FMT,12" / "FMT,24" from the ESP-01 on D4
  serviceFormatSwitch()   ← debounced check of the switch on D3
  serviceGPS()            ← feed GPS bytes to TinyGPSPlus
  synchronizeRTCFromGPS() ← fix the RTC when GPS is valid
  every 100 ms → renderClock(rtc.now())
  every 500 ms → blink the colon
```

- **Flicker-free drawing:** only the pixels that changed are redrawn (`updateDigit` compares old and new digits).
- **Custom large digits:** 10 × 14 px digits stored in flash (PROGMEM) to save RAM.
- **GPS validity check:** date, time and location must all be fresh (under 2–3 s old) and inside sensible ranges (year 2020–2099, real calendar dates).
- **RTC fallback:** if the RTC lost power, it is set to the compile time until GPS takes over. If no RTC is found, the panel shows `RTC ERROR`.
- **ESP link at 1200 baud:** the P10 refresh interrupt garbles SoftwareSerial at 9600 baud, so a slow, reliable speed is used.

### `ESP01_Format_Controller.ino`

- Starts a Wi-Fi access point (`INFRA-CLOCK`) and a small web server on port 80.
- `/set?mode=12` or `/set?mode=24` saves the choice in flash and sends `FMT,12` / `FMT,24` to the clock 3 times.
- `/resend` sends the current choice again.
- After a button press the page redirects to `/`, so refreshing the browser doesn't resend the command.

---

## Settings you may want to change

| File | Setting | Default | Meaning |
|---|---|---|---|
| ATmega | `CLOCK_LEFT`, `CLOCK_TOP` | `0`, `0` | Which 2 panels show the clock (`0`/`32`, `0`/`16`) |
| ATmega | `DISPLAY_BRIGHTNESS` | `100` | Panel brightness (0–255) |
| ATmega | `IST_OFFSET` | `19800` | Time-zone offset in seconds (+5:30) |
| ATmega | `GPS_SYNC_INTERVAL` | `600000` | How often to re-check GPS vs RTC (ms) |
| Both | `ESP_BAUD` | `1200` | Link speed. **Must be the same in both files** |
| ESP-01 | `AP_SSID`, `AP_PASSWORD` | `INFRA-CLOCK`, `12345678` | Wi-Fi name and password. **Change the password before installing on site** |

---

## Building and uploading

### Libraries (install with Arduino IDE → Library Manager)

| Library | Used by |
|---|---|
| **TinyGPSPlus** (Mikal Hart) | ATmega |
| **RTClib** (Adafruit), plus Adafruit BusIO | ATmega |
| **DMD2** (Freetronics) | ATmega |
| Wire, SPI, SoftwareSerial, EEPROM | ATmega (built in) |
| ESP8266WiFi, ESP8266WebServer, EEPROM | ESP-01 (part of the ESP8266 board package) |

### ATmega328P

- Board: **Arduino Uno** (or "ATmega328P, 16 MHz")
- Open `ATmega328P_Clock/ATmega328P_Clock.ino` → Upload
- Verified build: **20,908 bytes flash (63.8 %)**, **898 bytes RAM (43.8 %)**, plus about 384 bytes that DMD2 allocates at run time for the 96 × 32 frame buffer.

### ESP-01

- Install the **ESP8266** board package
- Board: **Generic ESP8266 Module**, Flash size **1 MB**
- Open `ESP01_Format_Controller/ESP01_Format_Controller.ino` → Upload (GPIO0 to GND while powering up, to enter flash mode)

---

## Troubleshooting

| Symptom | Check |
|---|---|
| Panel shows `RTC ERROR` | DS3231 wiring on A4/A5, module power |
| Time is wrong and never corrects | GPS antenna needs a clear sky view. GPS TX → D0. Baud 9600 |
| Time correct but slowly drifts | Normal without GPS. The DS3231 drifts only a few seconds a month |
| Phone button does nothing | ESP GPIO2 → D4 wire, common GND, `ESP_BAUD` the same in both files. Try **Send again to clock** |
| Clock goes back to the other format | Someone moved the manual switch. The last action always wins |
| Upload to ATmega fails | Disconnect the GPS from D0 during upload |

---

## Known limitations

- While the ESP-01 is sending a command (about 0.2 s), SoftwareSerial briefly blocks interrupts. The display may flicker for a moment, and a few GPS bytes may be dropped. This is harmless, because the GPS sends a new time every second.
- If the RTC is missing, moving the format switch clears the `RTC ERROR` message from the panel.
- The ESP-01 page shows the format last chosen **in the app**. If the switch was moved afterwards, the page can show a different format from the clock.

---

**Manufactured by:** Infra DigiTech Pvt Ltd — [infra-digitech.com](https://infra-digitech.com)
