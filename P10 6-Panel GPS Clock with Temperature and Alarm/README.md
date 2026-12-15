# P10 6-Panel GPS Clock with Temperature and Alarm

**Infra DigiTech Pvt Ltd.** A big LED clock on 6 P10 panels (96 × 32 pixels). It shows:

- the **time** from GPS (kept by a DS3231 RTC when there is no GPS),
- the **temperature and humidity** from a DHT22 sensor,
- a **GPS dot** in the top-right corner that blinks when GPS is working.

It also rings a **buzzer** for alarms. Settings and alarms are changed from a phone over **Wi-Fi** (ESP-01).

**Customer manual:** [P10_GPS_Clock_Temperature_Alarm_Manual_v1.pdf](P10_GPS_Clock_Temperature_Alarm_Manual_v1.pdf)

![Display preview](images/display-preview.png)

---

## 1. What is in this folder

```
P10 6-Panel GPS Clock with Temperature and Alarm/
├── master/master.ino        → upload to the MASTER ATmega328P
├── panel/panel.ino          → upload to the PANEL ATmega328P (drives the display)
├── esp/esp.ino              → upload to the ESP-01 (Wi-Fi app)
│   └── cmdparser.h            (keep it next to esp.ino)
├── libraries/               → copy these into Documents\Arduino\libraries\
├── circuit/
│   ├── connection-diagram.pdf   ← one-page circuit diagram (print this)
│   ├── connection-diagram.png
│   ├── connection-diagram.svg
│   └── gen_connection_diagram.py  (script that draws the diagram)
├── images/display-preview.png
├── P10_GPS_Clock_Temperature_Alarm_Manual_v1.pdf   ← customer instruction manual
└── README.md
```

---

## 2. How it works (in one minute)

There are **3 small computers** on the board:

| Part | Its job |
|---|---|
| **Panel ATmega328P** | Reads the GPS, keeps the time, draws everything on the 6 P10 panels, sounds the buzzer. |
| **Master ATmega328P** | Reads the DHT22 (temperature/humidity) and the DS3231 clock chip. Sends the temperature line to the panel chip. Passes messages between the ESP-01 and the panel chip. |
| **ESP-01** | Makes a Wi-Fi network with a settings page. Checks the alarms and tells the master when to ring the buzzer. |

The two ATmega chips talk over 2 wires (I²C: SDA and SCL). The ESP-01 talks to the master over serial (TX/RX, 9600 baud).

---

## 3. Parts list

| Qty | Part |
|---|---|
| 6 | P10 single-colour LED panel (32 × 16), arranged 3 wide × 2 high |
| 2 | ATmega328P (DIP-28) with Arduino Uno bootloader, 16 MHz crystal, 2 × 22 pF, 10k reset resistor |
| 1 | SIM28ML GPS module with antenna |
| 1 | DS3231 RTC module with backup battery |
| 1 | DHT22 (AM2302) temperature/humidity sensor + 10k resistor |
| 1 | ESP-01 (ESP8266) + AMS1117-3.3 regulator + 10k pull-ups + 1k / 2k resistors |
| 1 | Buzzer with NPN transistor driver |
| 1 | 5 V power supply, big enough for 6 P10 panels |
| 1 | Jumper J2 (to disconnect the GPS while uploading) |

---

## 4. Wiring

**Full diagram:** [circuit/connection-diagram.pdf](circuit/connection-diagram.pdf) (one page, ready to print).

![Connection diagram](circuit/connection-diagram.svg)

### Master ATmega328P

| Chip pin | Arduino pin | Connects to |
|---|---|---|
| 2 | D0 (RX) | ESP-01 **TX** |
| 3 | D1 (TX) | ESP-01 **RX** through a 1k / 2k divider (5 V → 3.3 V) |
| 26 | A3 | DHT22 **DATA** (+ 10k to +5V) |
| 27 | A4 (SDA) | DS3231 SDA **and** panel chip pin 27 |
| 28 | A5 (SCL) | DS3231 SCL **and** panel chip pin 28 |

### Panel ATmega328P

| Chip pin | Arduino pin | Connects to |
|---|---|---|
| 2 | D0 (RX) | GPS **TX** (through jumper J2) |
| 4 | D2 | Buzzer driver (HIGH = buzzer on) |
| 15 | D9 | P10 **OE** (HUB12 pin 1) |
| 12 | D6 | P10 **A** (HUB12 pin 3) |
| 13 | D7 | P10 **B** (HUB12 pin 5) |
| 19 | D13 | P10 **CLK** (HUB12 pin 9) |
| 14 | D8 | P10 **LAT** (HUB12 pin 11) |
| 17 | D11 | P10 **R** (HUB12 pin 13) |
| 27 / 28 | A4 / A5 | SDA / SCL bus (master chip and DS3231) |

HUB12 even pins go to GND. Leave **D10** unconnected. The P10 connector and panel order are the same as the other P10 projects: see [P10 Common Circuit Diagram](../P10%20Common%20Circuit%20Diagram/).

### ESP-01

| ESP-01 pin | Connects to |
|---|---|
| VCC, CH_PD (EN) | **+3.3 V** from the AMS1117 regulator (**never 5 V**) |
| RST, GPIO0, GPIO2 | +3.3 V through 10k |
| TX | master pin 2 (D0) |
| RX | master pin 3 (D1) through the 1k / 2k divider |
| GND | GND |

### Power

- 5 V supply → all 6 panels (thick wires), both ATmega chips, DS3231, DHT22, GPS, buzzer.
- AMS1117 → 3.3 V for the ESP-01 only.
- **Connect all the grounds together.**
- A weak supply gives a blank or flickering display.

---

## 5. Install the libraries (once)

1. Close the Arduino IDE.
2. Copy the 4 folders inside `libraries/` into `Documents\Arduino\libraries\`.
   If a `DMD2` folder is already there, replace it.

   | Library | Used by |
   |---|---|
   | DHT_sensor_library | master |
   | Adafruit_Unified_Sensor | master |
   | Time | master, panel, ESP-01 |
   | DMD2 | panel |

3. For the ESP-01, add the ESP8266 boards:
   **File → Preferences → Additional boards manager URLs:**
   `http://arduino.esp8266.com/stable/package_esp8266com_index.json`
   then **Tools → Board → Boards Manager → install "esp8266"**.
4. Open the Arduino IDE again.

---

## 6. Upload the code

Open each `.ino` file **from its own folder** (`master\master.ino`, `panel\panel.ino`, `esp\esp.ino`).

| Step | File | Chip | Board setting | Before uploading |
|---|---|---|---|---|
| 1 | `panel/panel.ino` | Panel ATmega328P | **Arduino Uno** | Remove jumper **J2** (GPS uses the upload pin) |
| 2 | `master/master.ino` | Master ATmega328P | **Arduino Uno** | Unplug the **ESP-01** (it uses the upload pins) |
| 3 | `esp/esp.ino` | ESP-01 | **Generic ESP8266 Module**, Flash size **1MB** | Hold **GPIO0 to GND** while powering the ESP-01 up |

After uploading, put J2 back, plug the ESP-01 back in, and power the whole board.

---

## 7. Using it

### At power-on

- The clock appears straight away (`HH:MM:SS`, 12-hour).
- The temperature line (`T:28.9°c  RH:42%`) appears about 10 seconds after power-on and updates every 2 minutes.
- The top-right dot starts blinking once the GPS has a fix (outdoors usually within a minute). Without GPS the time comes from the DS3231.

### Wi-Fi settings page

1. On your phone, connect to Wi-Fi **`ESP8266-Clock`**, password **`12345678`**.
2. Open **http://192.168.4.1/**

| Section | What you can set |
|---|---|
| Top | Shows the clock's time, date and whether GPS has a fix |
| **Display** | Seconds on/off · 24 hour · AM/PM · Big font · Leading zero in 12 h (`04:20` instead of `4:20`) · X / Y position · Character positions (leave all at **0** = automatic, centred) |
| **Alarms** | 10 alarms, each with **ON/OFF**, time, and days (from … to). Buzzer time in seconds. **Test buzzer** button. |

Press **Save display** or **Save alarms**. The display changes straight away.

Other pages: **http://192.168.4.1/user** (alarms only) · **http://192.168.4.1/status** (for checking problems).

---

## 8. Problems and fixes

| Problem | Fix |
|---|---|
| Display is blank or flickers | Power supply too weak, or loose panel power wires. Check the 5 V at the panels. |
| `!` marks on the display | Old version. Upload this `panel.ino` (it works with any DMD2). |
| Temperature line missing | Check the DHT22 on the **master's** pin 26 and its 10k pull-up. |
| Time is wrong | GPS has no fix yet. Put the antenna near a window. The DS3231 keeps time until then. |
| GPS dot never blinks | No GPS fix, or J2 not fitted, or GPS TX not on panel pin 2. |
| Wi-Fi network does not appear | ESP-01 power: it needs its own 3.3 V (at least 300 mA). Check CH_PD to 3.3 V. |
| Settings page does not change the display | Check ESP TX/RX ↔ master pins 2/3. On **/status**, `timeValid=1` means the link works. |
| Alarm does not ring | The alarm must be switched **ON**, the day must be in its range, and `timeValid=1` on **/status**. Try **Test buzzer**. |
| Upload fails | Remove J2 (panel) or unplug the ESP-01 (master) while uploading. |

---

## 9. Extra commands (optional)

These are sent to the **master's** serial port (9600 baud). The Wi-Fi app already sends the normal ones for you.

| Command | What it does |
|---|---|
| `ZALRM,10Y` | Buzzer on for 10 seconds |
| `ZLZRO,1Y` / `ZLZRO,0Y` | 12 h leading zero on / off (`04:20` / `4:20`) |
| `ZTOFF,<ms>Y` | Move the seconds earlier (+) or later (−), e.g. `ZTOFF,200Y`. Saved in memory. |
| `ZGTIMY` | Replies with the current time (UTC) |
| `ZGDIAY` | GPS check: reply `DIA,<data seen>,<fix>,<time set>,<locked>,<tick>` |

---

**Version 6** (December 2026): first release of this 2-chip + ESP-01 version.
