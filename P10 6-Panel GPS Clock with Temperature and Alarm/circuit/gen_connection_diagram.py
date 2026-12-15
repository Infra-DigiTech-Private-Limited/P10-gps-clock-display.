#!/usr/bin/env python3
"""Draw the one-page connection diagram for
"P10 6-Panel GPS Clock with Temperature and Alarm" (master + panel ATmega328P + ESP-01).

Usage:  python3 gen_connection_diagram.py connection-diagram.svg
Then:   rsvg-convert -o connection-diagram.png connection-diagram.svg
        rsvg-convert -f pdf -o connection-diagram.pdf connection-diagram.svg

Re-uses the drawing helpers of ../../P10 Common Circuit Diagram/tools/gen_p10_diagrams.py
so it looks like the other diagrams in this repo.
"""
import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
COMMON = os.path.join(HERE, "..", "..", "P10 Common Circuit Diagram", "tools", "gen_p10_diagrams.py")
spec = importlib.util.spec_from_file_location("p10common", COMMON)
g = importlib.util.module_from_spec(spec)
spec.loader.exec_module(g)

Svg, chain = g.Svg, g.chain
C_PWR, C_GND, C_SPI, C_I2C, C_SIG, C_GPS, C_BOX, C_DIM = (
    g.C_PWR, g.C_GND, g.C_SPI, g.C_I2C, g.C_SIG, g.C_GPS, g.C_BOX, g.C_DIM)
C_DHT = "#00838f"
C_33 = "#ad1457"          # 3.3 V rail
C_NC = "#90a4ae"

W, H = 1700, 1130
s = Svg(W, H)

s.text(W/2, 36, "P10 6-Panel GPS Clock with Temperature and Alarm — connection diagram", 24,
       "middle", "bold")
s.text(W/2, 60, "Master ATmega328P (DHT22, DS3231, ESP-01)  +  Panel ATmega328P (GPS, 6 × P10, buzzer)"
       "  ·  sketches: master.ino · panel.ino · esp.ino  ·  Infra DigiTech", 13, "middle", c=C_DIM)

ROW = 46           # pin row pitch
Y0 = 190           # first pin row


def chip(x1, x2, top, left, right, title, sub):
    """ATmega328P block showing only the pins that are used.
    left / right: lists of (pin, name) from top to bottom."""
    rows = max(len(left), len(right))
    bottom = Y0 + (rows - 1) * ROW + 34
    s.box(x1, top, x2, bottom, title, "#e3f2fd", sub)
    for k, (pin, name) in enumerate(left):
        y = Y0 + k * ROW
        s.line(x1 - 24, y, x1, y, "#455a64")
        s.text(x1 + 10, y + 5, str(pin), 12, "start", "bold", "#1565c0")
        s.text(x1 + 36, y + 5, name, 13)
    for k, (pin, name) in enumerate(right):
        y = Y0 + k * ROW
        s.line(x2, y, x2 + 24, y, "#455a64")
        s.text(x2 - 10, y + 5, str(pin), 12, "end", "bold", "#1565c0")
        s.text(x2 - 36, y + 5, name, 13, "end")
    return bottom


ry = lambda k: Y0 + k * ROW      # y of pin row k


def crystal(xpin, y1, y2):
    """16 MHz crystal + 2 x 22 pF between rows y1 (XTAL1) and y2 (XTAL2), drawn left of xpin."""
    xc = xpin - 70
    s.line(xpin - 24, y1, xc - 40, y1, "#455a64")
    s.line(xpin - 24, y2, xc - 40, y2, "#455a64")
    s.a(f'<rect x="{xc-7}" y="{(y1+y2)/2-11}" width="14" height="22" fill="#fff" stroke="#455a64" stroke-width="2"/>')
    s.line(xc, y1, xc, (y1+y2)/2 - 11, "#455a64"); s.line(xc, (y1+y2)/2 + 11, xc, y2, "#455a64")
    s.dot(xc, y1, "#455a64"); s.dot(xc, y2, "#455a64")
    s.text(xc + 12, (y1+y2)/2 + 4, "16 MHz", 11)
    for yy in (y1, y2):
        s.cap_h(xc - 46, yy, "22pF", "#455a64")
        s.line(xc - 46, yy, xc - 60, yy, "#455a64")
        s.gnd(xc - 60, yy)


def reset_pullup(xpin, y):
    """10k from RESET to +5V, drawn horizontally to the left of the pin."""
    s.line(xpin - 24, y, xpin - 40, y, C_PWR)
    s.a(f'<rect x="{xpin-80}" y="{y-7}" width="40" height="14" fill="#fff" stroke="{C_PWR}" stroke-width="2"/>')
    s.text(xpin - 60, y - 12, "10k", 11, "middle")
    s.line(xpin - 80, y, xpin - 92, y, C_PWR)
    s.tag(xpin - 92, y, "+5V", C_PWR, "end")


def power_pins(xpin, yv, yg, side):
    """+5V tag on VCC/AVCC row and GND symbol on GND row."""
    d = -1 if side == "left" else 1
    s.line(xpin + d * 24, yv, xpin + d * 60, yv, C_PWR)
    s.tag(xpin + d * 60, yv, "+5V", C_PWR, "end" if side == "left" else "start")
    s.line(xpin + d * 24, yg, xpin + d * 60, yg, C_GND)
    s.gnd(xpin + d * 60, yg)


# ======================================================================
# MASTER ATmega328P
# ======================================================================
MX1, MX2 = 450, 670
m_left = [(1, "RESET"), (2, "PD0 · D0 RXD"), (3, "PD1 · D1 TXD"), (7, "VCC"), (8, "GND"),
          (9, "XTAL1"), (10, "XTAL2")]
m_right = [(26, "A3 · DHT"), (27, "A4 · SDA"), (28, "A5 · SCL"), (20, "AVCC"), (22, "GND")]
chip(MX1, MX2, 150, m_left, m_right, "MASTER ATmega328P  (master.ino)",
     "16 MHz · Arduino Uno bootloader")

reset_pullup(MX1, ry(0))
power_pins(MX1, ry(3), ry(4), "left")
crystal(MX1, ry(5), ry(6))
power_pins(MX2, ry(3), ry(4), "right")

# ======================================================================
# ESP-01 (left of master) + 3.3 V regulator
# ======================================================================
EX1, EX2 = 70, 250
s.box(EX1, 200, EX2, 430, "ESP-01 (ESP8266)  (esp.ino)", "#fce4ec")
s.text(EX1 + 48, 452, "Wi-Fi: ESP8266-Clock", 11, "start", c=C_DIM, italic=True)
esp_pins = [("TX", ry(1)), ("RX", ry(2))]
for n, y in esp_pins:
    s.text(EX1 + 14, y + 5, n, 13, "start", "bold")
s.text(EX1 + 14, 330, "VCC, CH_PD (EN)", 12, "start", "bold", C_33)
s.text(EX1 + 14, 348, "RST, GPIO0, GPIO2", 12, "start", "bold", C_33)
s.text(EX1 + 14, 366, "→ +3.3 V (via 10k)", 12, "start", c=C_33)
s.text(EX1 + 14, 394, "GND → GND", 12, "start", "bold")
s.text(EX1 + 14, 416, "3.3 V only — never 5 V", 11, "start", c=C_PWR, italic=True)

# ESP TX -> master D0 (straight)
s.line(EX2, ry(1), MX1 - 24, ry(1), C_SIG)
s.text((EX2 + MX1) / 2 - 20, ry(1) - 8, "9600 baud", 11, "middle", c=C_DIM, italic=True)
# master D1 -> 1k -> node -> ESP RX, node -> 2k -> GND  (5 V -> 3.3 V divider)
yd = ry(2)
s.line(MX1 - 24, yd, 400, yd, C_SIG)
s.a(f'<rect x="{360}" y="{yd-7}" width="40" height="14" fill="#fff" stroke="{C_SIG}" stroke-width="2"/>')
s.text(380, yd - 12, "1k", 11, "middle")
s.line(360, yd, EX2, yd, C_SIG)
s.dot(300, yd, C_SIG)
s.line(300, yd, 300, yd + 12, C_SIG)
s.res_v(300, yd + 12, "2k", C_GND)
s.line(300, yd + 52, 300, yd + 58, C_GND)
s.gnd(300, yd + 58)
s.text(EX1 + 48, 476, "1k / 2k divider:", 11, "start", c=C_DIM, italic=True)
s.text(EX1 + 48, 490, "5 V TX → 3.3 V ESP RX", 11, "start", c=C_DIM, italic=True)

# regulator
s.box(EX1, 520, EX2, 580, "AMS1117-3.3 regulator", "#fce4ec")
s.text((EX1 + EX2) / 2, 546, "IN +5V  →  OUT +3.3V", 12, "middle", "bold", C_33)
s.text((EX1 + EX2) / 2, 566, "10 µF on IN and OUT", 11, "middle", c=C_DIM)
s.line(EX1 + 30, 498, EX1 + 30, 430, C_33, 2.6)

# ======================================================================
# PANEL ATmega328P
# ======================================================================
PX1, PX2 = 1090, 1310
p_left = [(2, "PD0 · D0 RXD"), (27, "A4 · SDA"), (28, "A5 · SCL"), (7, "VCC"), (8, "GND"),
          (9, "XTAL1"), (10, "XTAL2"), (1, "RESET")]
p_right = [(4, "PD2 · D2"), (15, "D9 · OE"), (12, "D6 · A"), (13, "D7 · B"), (19, "D13 · CLK"),
           (14, "D8 · LAT"), (17, "D11 · R"), (20, "AVCC"), (22, "GND")]
pbot = chip(PX1, PX2, 150, p_left, p_right, "PANEL ATmega328P  (panel.ino)",
            "16 MHz · Arduino Uno bootloader · drives the display")

power_pins(PX1, ry(3), ry(4), "left")
crystal(PX1, ry(5), ry(6))
# panel RESET (row 7) pull-up drawn downward-left
reset_pullup(PX1, ry(7))
power_pins(PX2, ry(7), ry(8), "right")

# ======================================================================
# I2C bus between the chips + DS3231
# ======================================================================
for k, n in ((1, "SDA"), (2, "SCL")):
    y = ry(k)
    s.line(MX2 + 24, y, PX1 - 24, y, C_I2C, 2.6)
    s.text(MX2 + 34, y - 7, n, 11, "start", "bold", C_I2C)
s.text(PX1 - 34, ry(2) + 20, "I²C bus: both chips + DS3231", 11, "end", c=C_DIM, italic=True)

DX1, DX2 = 770, 950
s.box(DX1, 420, DX2, 530, None, "#e8f5e9")
s.text((DX1 + DX2) / 2, 498, "DS3231 RTC module", 14, "middle", "bold")
s.text((DX1 + DX2) / 2, 518, "battery-backed · 4.7k pull-ups", 10, "middle", c=C_DIM, italic=True)
for xx, n, y in ((800, "SDA", ry(1)), (845, "SCL", ry(2))):
    s.dot(xx, y, C_I2C)
    s.line(xx, y, xx, 420, C_I2C, 2.4)
    s.text(xx, 442, n, 12, "middle", "bold")
s.text(915, 442, "VCC", 12, "middle", "bold")
s.line(915, 420, 915, 404, C_PWR); s.vplus(915, 404)
s.text(DX1 + 12, 470, "GND → GND", 12, "start", "bold")

# DHT22 (master A3)
s.box(740, 120, 880, 212, "DHT22 sensor", "#e0f7fa")
s.text(752, 146, "VCC → +5V", 11, "start")
s.text(752, 164, "GND → GND", 11, "start")
s.text(752, ry(0) + 5, "DATA", 12, "start", "bold")
s.line(MX2 + 24, ry(0), 740, ry(0), C_DHT, 2.4)
s.dot(700, ry(0), C_DHT)
s.line(700, ry(0), 700, ry(0) - 14, C_PWR)
s.res_v(700, ry(0) - 54, "10k", C_PWR)
s.vplus(700, ry(0) - 54)

# GPS (panel D0)
s.box(920, 120, 1030, 212, "SIM28ML GPS", "#f3e5f5", None)
s.text(932, 146, "VCC → +5V", 11, "start")
s.text(932, 164, "GND → GND", 11, "start")
s.text(1020, ry(0) + 5, "TX", 12, "end", "bold")
s.text(975, 230, "RX not used · 9600", 10, "middle", c=C_DIM, italic=True)
s.line(1030, ry(0), 1042, ry(0), C_GPS)
s.jumper(1042, ry(0), C_GPS, "J2")
s.line(1066, ry(0), PX1 - 24, ry(0), C_GPS)
s.text(1054, ry(0) + 22, "remove J2", 10, "middle", c=C_DIM)
s.text(1054, ry(0) + 34, "to upload", 10, "middle", c=C_DIM)

# ======================================================================
# P10 HUB12 input + buzzer (right of panel chip)
# ======================================================================
HX1, HX2 = 1450, 1640
s.box(HX1, ry(1) - 26, HX2, ry(7) + 26, "P10 HUB12 IN (panel P1)", "#fff8e1",
      "see P10 Common Circuit Diagram")
hub = [(1, "1 OE"), (2, "3 A"), (3, "5 B"), (4, "9 CLK"), (5, "11 LAT"), (6, "13 R")]
for k, n in hub:
    y = ry(k)
    s.line(PX2 + 24, y, HX1, y, C_SPI, 2.4)
    s.text(HX1 + 14, y + 5, n, 13, "start", "bold")
s.text(HX1 + 14, ry(7) + 5, "even pins → GND", 12, "start", "bold")
s.text(HX1 + 14, ry(7) + 20, "7 C, 15 G: n.c.", 10, "start", c=C_NC)

# buzzer: D2 HIGH = ON, through NPN driver
s.box(HX1, ry(0) - 28, HX2, ry(0) + 18, None, "#fff3e0")
s.text(HX1 + 12, ry(0) - 6, "BUZZER (via NPN driver)", 12, "start", "bold", C_SIG)
s.text(HX1 + 12, ry(0) + 10, "D2 HIGH = ON, LOW = off", 11, "start", c=C_DIM)
s.line(PX2 + 24, ry(0), HX1, ry(0), C_SIG, 2.4)

# ======================================================================
# Power
# ======================================================================
s.box(70, 660, 650, 810, "Power", "#ffebee")
s.text(90, 690, "5 V supply  ──►  6 × P10 panels (thick wires to each panel's power terminals)", 13,
       "start", "bold", C_PWR)
s.text(90, 714, "5 V  ──►  both ATmega328P, DS3231, DHT22, GPS, buzzer, AMS1117 regulator", 13,
       "start", c=C_PWR)
s.text(90, 738, "3.3 V (AMS1117)  ──►  ESP-01 only", 13, "start", c=C_33)
s.text(90, 766, "Join ALL grounds: panels, both chips, ESP-01, RTC, DHT22, GPS.", 13, "start", "bold")
s.text(90, 790, "Use a supply big enough for 6 panels — a weak supply = blank / flickering display.",
       12, "start", c=C_DIM, italic=True)

# ======================================================================
# Panel chain + notes + legend
# ======================================================================
chain(s, 720, 680, 3, 2, "Panel chain 3 × 2 (96 × 32) — viewed from the BACK")

s.box(70, 880, 1640, 1100, "Notes", "#fafafa")
notes = [
    "1.  The MASTER chip owns the DS3231 RTC and the DHT22, talks to the ESP-01 on its serial port (D0/D1, 9600 baud) and sends commands to the PANEL chip over I²C (panel address 0x08).",
    "2.  The PANEL chip reads the GPS on D0 (9600 baud), draws the clock and the temperature line on the 6 panels, and drives the buzzer on D2.",
    "3.  P10 pins are the DMD2 default pins (OE D9, A D6, B D7, CLK D13, LAT D8, R D11) — the same as every P10 project in this repo. Keep D10 unconnected.",
    "4.  Uploading: remove J2 (GPS) before uploading panel.ino, and unplug the ESP-01 before uploading master.ino — both use D0/D1, the upload pins.",
    "5.  ESP-01: 3.3 V only. CH_PD, RST, GPIO0, GPIO2 pulled up to 3.3 V with 10k. To flash the ESP-01, hold GPIO0 to GND while powering it up.",
    "6.  DHT22 needs a 10k pull-up from DATA to +5V (many DHT22 modules already have it). DS3231 modules already have 4.7k pull-ups on SDA/SCL.",
]
for i, n in enumerate(notes):
    s.text(92, 910 + i * 28, n, 13)
s.legend(92, 1082, [("Power 5 V", C_PWR), ("3.3 V", C_33), ("GND", C_GND), ("P10", C_SPI),
                    ("I²C", C_I2C), ("Serial / control", C_SIG), ("GPS", C_GPS), ("DHT22", C_DHT)])

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "connection-diagram.svg")
with open(out, "w") as f:
    f.write(s.done())
print("wrote", out)
