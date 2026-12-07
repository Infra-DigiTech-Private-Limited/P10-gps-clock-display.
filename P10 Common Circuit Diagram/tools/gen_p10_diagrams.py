#!/usr/bin/env python3
"""Draw the P10 repo wiring diagrams as SVG.

Usage:  python3 gen_p10_diagrams.py <p10_common_out.svg> <clock6_ampm_out.svg>

1. P10 common circuit: ATmega328P (DMD2 SPIDMD default pins) -> P10 HUB12
   input connector, RTC, GPS, ESP-01 link, and the 3x1 / 3x2 panel chain order.
2. 6-panel GPS clock with AM/PM (GPS_P10_CLOCK_12H_AMPM_24H).
"""
import sys

C_PWR = "#c62828"; C_GND = "#212121"; C_SPI = "#1565c0"; C_I2C = "#2e7d32"
C_SIG = "#ef6c00"; C_GPS = "#6a1b9a"; C_BOX = "#37474f"; C_DIM = "#546e7a"


class Svg:
    def __init__(self, w, h):
        self.w, self.h, self.o = w, h, []
        self.a(f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" '
               f'viewBox="0 0 {w} {h}" font-family="Arial, Helvetica, sans-serif">')
        self.a(f'<rect width="{w}" height="{h}" fill="#ffffff"/>')

    def a(self, s): self.o.append(s)
    def done(self): return "\n".join(self.o + ["</svg>"])

    def line(self, x1, y1, x2, y2, c, w=2.2):
        self.a(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{c}" stroke-width="{w}"/>')

    def poly(self, pts, c, w=2.2, fill="none"):
        p = " ".join(f"{x},{y}" for x, y in pts)
        self.a(f'<polyline points="{p}" fill="{fill}" stroke="{c}" stroke-width="{w}"/>')

    def text(self, x, y, s, size=14, anchor="start", weight="normal", c="#212121", italic=False):
        st = ' font-style="italic"' if italic else ""
        s = s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
        self.a(f'<text x="{x}" y="{y}" font-size="{size}" text-anchor="{anchor}" '
               f'font-weight="{weight}" fill="{c}"{st}>{s}</text>')

    def box(self, x1, y1, x2, y2, title=None, fill="#eceff1", sub=None):
        self.a(f'<rect x="{x1}" y="{y1}" width="{x2-x1}" height="{y2-y1}" rx="8" fill="{fill}" '
               f'stroke="{C_BOX}" stroke-width="2"/>')
        if title: self.text((x1+x2)/2, y1-10, title, 15, "middle", "bold")
        if sub: self.text((x1+x2)/2, y2+18, sub, 12, "middle", c=C_DIM, italic=True)

    def dot(self, x, y, c): self.a(f'<circle cx="{x}" cy="{y}" r="4" fill="{c}"/>')

    def gnd(self, x, y):
        self.line(x, y, x, y+10, C_GND)
        self.line(x-10, y+10, x+10, y+10, C_GND); self.line(x-6, y+15, x+6, y+15, C_GND)
        self.line(x-2, y+20, x+2, y+20, C_GND)

    def vplus(self, x, y, label="+5V"):
        self.line(x, y, x, y-10, C_PWR); self.line(x-9, y-10, x+9, y-10, C_PWR)
        self.text(x, y-15, label, 12, "middle", "bold", C_PWR)

    def tag(self, x, y, s, c, anchor="start"):
        w = 7.2*len(s) + 14
        if anchor == "start":
            pts = f"{x},{y} {x+8},{y-11} {x+w},{y-11} {x+w},{y+11} {x+8},{y+11}"
            tx, ta = x+10, "start"
        else:
            pts = f"{x},{y} {x-8},{y-11} {x-w},{y-11} {x-w},{y+11} {x-8},{y+11}"
            tx, ta = x-10, "end"
        self.a(f'<polygon points="{pts}" fill="#fff" stroke="{c}" stroke-width="1.6"/>')
        self.text(tx, y+5, s, 12, ta, "bold", c)

    def res_v(self, x, y, label, c):
        self.a(f'<rect x="{x-7}" y="{y}" width="14" height="40" fill="#fff" stroke="{c}" stroke-width="2"/>')
        self.text(x+12, y+24, label, 11)

    def cap_h(self, x, y, label, c):
        self.line(x, y-10, x, y+10, c, 2.6); self.line(x+8, y-10, x+8, y+10, c, 2.6)
        self.text(x+4, y-15, label, 11, "middle")

    def jumper(self, x, y, c, label=None):
        """2-pin jumper, pins at x and x+24."""
        for px in (x, x+24):
            self.a(f'<circle cx="{px}" cy="{y}" r="5" fill="#fff" stroke="{c}" stroke-width="2"/>')
        if label: self.text(x+12, y-12, label, 11, "middle", "bold")

    def legend(self, x, y, items):
        for n, c in items:
            self.line(x, y, x+22, y, c, 3); self.text(x+27, y+4, n, 11)
            x += 27 + 6.6*len(n) + 22


# --------------------------------------------------------------------------
# ATmega328P DIP-28 block
# --------------------------------------------------------------------------
LEFT_NAMES = {1: "RESET", 2: "PD0 · D0 RXD", 3: "PD1 · D1 TXD", 4: "PD2 · D2", 5: "PD3 · D3",
              6: "PD4 · D4", 7: "VCC", 8: "GND", 9: "XTAL1", 10: "XTAL2", 11: "PD5 · D5",
              12: "PD6 · D6", 13: "PD7 · D7", 14: "PB0 · D8"}
RIGHT_NAMES = {28: "A5 · SCL", 27: "A4 · SDA", 26: "A3", 25: "A2", 24: "A1", 23: "A0", 22: "GND",
               21: "AREF", 20: "AVCC", 19: "D13 · SCK", 18: "D12 · MISO", 17: "D11 · MOSI",
               16: "D10 · SS", 15: "D9 · PB1"}


def mcu(s, x1, x2, top, pitch, nc, title="ATmega328P (DIP-28)", sub="16 MHz · Arduino Uno bootloader"):
    py = lambda i: top + 40 + (i-1)*pitch
    pyr = lambda p: top + 40 + (28-p)*pitch
    s.box(x1, top, x2, py(14)+32, title, "#e3f2fd", sub)
    for i, n in LEFT_NAMES.items():
        y = py(i)
        if i in nc: s.text(x1-12, y+5, "n.c.", 11, "end", c="#90a4ae")
        else: s.line(x1-30, y, x1, y, "#455a64")
        s.text(x1+10, y+5, str(i), 12, "start", "bold", "#1565c0"); s.text(x1+34, y+5, n, 13)
    for p, n in RIGHT_NAMES.items():
        y = pyr(p)
        if p in nc: s.text(x2+12, y+5, "n.c.", 11, "start", c="#90a4ae")
        else: s.line(x2, y, x2+30, y, "#455a64")
        s.text(x2-10, y+5, str(p), 12, "end", "bold", "#1565c0"); s.text(x2-34, y+5, n, 13, "end")
    return py, pyr


# --------------------------------------------------------------------------
# P10 HUB12 connector and panel chain
# --------------------------------------------------------------------------
HUB12 = [(1, "OE"), (2, "GND"), (3, "A"), (4, "GND"), (5, "B"), (6, "GND"), (7, "C"), (8, "GND"),
         (9, "CLK"), (10, "GND"), (11, "LAT"), (12, "GND"), (13, "R"), (14, "GND"), (15, "G"), (16, "GND")]


def hub12(s, x, y, pitch=40, title="P10 input connector (HUB12, 2×8)"):
    """Draw the 16-pin header with odd pins on the left column. Returns {name: (x, y)} of odd-pin stubs."""
    w = 300
    s.box(x, y, x+w, y+8*pitch+20, title, "#fff8e1", "pin 1 = arrow / square pad on the panel PCB")
    stubs = {}
    for k in range(8):
        yy = y + 30 + k*pitch
        odd_n, odd = HUB12[2*k]
        even_n, _ = HUB12[2*k+1]
        # left (odd) pin
        s.a(f'<rect x="{x+90}" y="{yy-11}" width="22" height="22" fill="#fff" stroke="{C_BOX}" stroke-width="1.6"/>')
        s.text(x+101, yy+5, str(odd_n), 11, "middle", "bold")
        s.text(x+80, yy+5, odd, 13, "end", "bold", C_SPI if odd not in ("C", "G") else "#90a4ae")
        # right (even) pin = GND
        s.a(f'<rect x="{x+130}" y="{yy-11}" width="22" height="22" fill="#fff" stroke="{C_BOX}" stroke-width="1.6"/>')
        s.text(x+141, yy+5, str(even_n), 11, "middle", "bold")
        s.line(x+152, yy, x+190, yy, C_GND)
        stubs[odd] = (x, yy)
        s.line(x, yy, x+20, yy, C_SPI if odd not in ("C", "G") else "#b0bec5")
    # GND bus for even pins
    y_first, y_last = y+30, y+30+7*pitch
    s.line(x+190, y_first, x+190, y_last, C_GND)
    for k in range(8): s.dot(x+190, y+30+k*pitch, C_GND)
    s.line(x+190, y_last, x+190, y_last+10, C_GND)
    s.text(x+200, y_first+5, "all even", 11, c=C_DIM); s.text(x+200, y_first+19, "pins = GND", 11, c=C_DIM)
    s.gnd(x+190, y_last+10)
    return stubs


def panel(s, x, y, w, h, num, label=None):
    s.a(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="4" fill="#fbe9e7" stroke="#bf360c" stroke-width="2"/>')
    s.text(x+w/2, y+h/2+2, f"P{num}", 18, "middle", "bold", "#bf360c")
    s.text(x+w/2, y+h/2+18, label or "32×16", 10, "middle", c=C_DIM)
    # IN on left, OUT on right (viewed from the back)
    s.text(x+6, y+14, "IN", 10, "start", "bold", C_SPI); s.text(x+w-6, y+14, "OUT", 10, "end", "bold", C_SPI)


def arrow(s, pts, c=C_SPI):
    s.poly(pts, c, 2.4)
    (x1, y1), (x2, y2) = pts[-2], pts[-1]
    if x2 > x1: tri = f"{x2},{y2} {x2-9},{y2-5} {x2-9},{y2+5}"
    elif x2 < x1: tri = f"{x2},{y2} {x2+9},{y2-5} {x2+9},{y2+5}"
    elif y2 < y1: tri = f"{x2},{y2} {x2-5},{y2+9} {x2+5},{y2+9}"
    else: tri = f"{x2},{y2} {x2-5},{y2-9} {x2+5},{y2-9}"
    s.a(f'<polygon points="{tri}" fill="{c}"/>')


def chain(s, x, y, wide, high, title, pw=110, ph=58, gx=24, gy=34):
    """Panel chain, viewed from the BACK. DMD2 shifts the top row first, so the
    controller cable enters the BOTTOM row; row data runs left->right (back view)."""
    s.text(x, y-14, title, 14, "start", "bold")
    pos = {}
    n = 1
    for row in range(high-1, -1, -1):          # bottom row first
        for col in range(wide):
            px = x + 70 + col*(pw+gx); py_ = y + row*(ph+gy)
            panel(s, px, py_, pw, ph, n)
            pos[n] = (px, py_)
            n += 1
    # controller arrow into P1
    p1x, p1y = pos[1]
    s.a(f'<rect x="{x}" y="{p1y+ph/2-14}" width="52" height="28" rx="4" fill="#e3f2fd" stroke="{C_BOX}" stroke-width="1.6"/>')
    s.text(x+26, p1y+ph/2+5, "MCU", 11, "middle", "bold")
    arrow(s, [(x+52, p1y+ph/2), (p1x, p1y+ph/2)])
    total = wide*high
    for k in range(1, total):
        ax, ay = pos[k]; bx, by = pos[k+1]
        if ay == by:
            arrow(s, [(ax+pw, ay+ph/2), (bx, by+ph/2)])
        else:  # jump from end of lower row to start of row above
            mid = ay - gy/2
            arrow(s, [(ax+pw, ay+ph/2), (ax+pw+14, ay+ph/2), (ax+pw+14, mid), (bx-14, mid), (bx-14, by+ph/2), (bx, by+ph/2)])
    return pos


# --------------------------------------------------------------------------
# 1. COMMON P10 CONNECTION
# --------------------------------------------------------------------------
def common_diagram():
    s = Svg(1460, 1470)
    s.text(730, 40, "P10 Common Circuit Diagram — all Infra DigiTech P10 projects (DMD2 SPIDMD)", 22, "middle", "bold")
    s.text(730, 64, "ATmega328P / Arduino Uno → HUB12 input of the first panel · RTC · GPS · ESP-01 · panel chain order", 13, "middle", c=C_DIM)

    # MCU (only the pins that matter here)
    x1, x2, top = 110, 370, 120
    s.box(x1, top, x2, top+380, "ATmega328P / Uno", "#e3f2fd", "pins used by DMD2 SPIDMD")
    rows = [("D9 · pin 15", "OE"), ("D6 · pin 12", "A"), ("D7 · pin 13", "B"), ("D13 · pin 19 (SCK)", "CLK"),
            ("D8 · pin 14", "LAT"), ("D11 · pin 17 (MOSI)", "R"), ("GND · pin 8 / 22", "GND")]
    ys = {}
    for k, (pin, net) in enumerate(rows):
        y = top + 40 + k*48
        s.text(x1+14, y+5, pin, 13, "start", "bold")
        s.line(x2, y, x2+30, y, C_GND if net == "GND" else C_SPI)
        ys[net] = y
    s.text(x1+14, top+372, "D10 (SS) must stay free (SPI master).", 11, c="#b71c1c", italic=True)

    # HUB12 connector
    hx, hy = 760, 140
    stubs = hub12(s, hx, hy)
    # wires MCU -> connector with right-angle routing in separate lanes
    lanes = {"OE": 470, "A": 500, "B": 530, "CLK": 560, "LAT": 590, "R": 620}
    for net, lane in lanes.items():
        y1 = ys[net]; cx, cy = stubs[net]
        s.poly([(x2+30, y1), (lane, y1), (lane, cy), (cx, cy)], C_SPI)
        s.text(lane+8 if net != "R" else lane+8, cy-6, net, 11, "start", "bold", C_SPI)
    s.line(x2+30, ys["GND"], 420, ys["GND"], C_GND); s.gnd(420, ys["GND"])

    # signal meaning table
    tx, ty = 1090, 140
    s.box(tx, ty, 1350, ty+340, "Signal meaning", "#fafafa")
    info = [("OE", "Output enable / brightness"), ("A, B", "Row select (4 scan groups)"),
            ("CLK", "Shift clock (SPI SCK)"), ("LAT", "Latch / STB / SCLK"),
            ("R", "Red pixel data (SPI MOSI)"), ("C", "Not used by P10 1/4 scan"),
            ("G", "Green data, not used"), ("GND", "All even pins, join to MCU GND")]
    for k, (a_, b_) in enumerate(info):
        s.text(tx+16, ty+32+k*38, a_, 13, "start", "bold", C_SPI)
        s.text(tx+70, ty+32+k*38, b_, 12)

    # ---- RTC + GPS section
    s.text(110, 572, "RTC and GPS — same wiring in every P10 project", 16, "start", "bold")
    s.line(110, 582, 1350, 582, "#cfd8dc", 1.5)
    mx1, mx2 = 560, 820
    s.box(mx1, 615, mx2, 760, "ATmega328P / Uno", "#e3f2fd", "join all GND: MCU pin 8 / 22")
    s.text(mx1+14, 655, "pin 2 · D0 RXD", 13, "start", "bold"); s.line(mx1-30, 650, mx1, 650, C_GPS)
    s.text(mx2-14, 655, "SCL · A5 · pin 28", 13, "end", "bold"); s.line(mx2, 650, mx2+30, 650, C_I2C)
    s.text(mx2-14, 705, "SDA · A4 · pin 27", 13, "end", "bold"); s.line(mx2, 700, mx2+30, 700, C_I2C)
    s.text(mx1+14, 745, "VCC pin 7 · +5V", 12, c=C_DIM)
    # GPS module (left)
    s.box(110, 625, 330, 765, "GPS module (SIM28ML)", "#f3e5f5", "9600 baud · antenna needs sky view")
    for lbl, y, c in (("TX", 650, "#212121"), ("RX  n.c.", 680, "#90a4ae"), ("VCC", 710, "#212121"), ("GND", 740, "#212121")):
        s.text(120, y+5, lbl, 13, "start", "bold", c)
    s.line(330, 650, 420, 650, C_GPS); s.jumper(420, 650, C_GPS, "J2")
    s.line(449, 650, mx1-30, 650, C_GPS); s.text(432, 672, "remove to upload", 10, "middle", c="#b71c1c")
    s.line(330, 710, 360, 710, C_PWR); s.tag(360, 710, "+5V", C_PWR, "start")
    s.line(330, 740, 380, 740, C_GND); s.gnd(380, 740)
    # DS3231 (right)
    s.box(1090, 625, 1330, 775, "DS3231 RTC module", "#e8f5e9", "CR2032 backup battery fitted")
    for lbl, y in (("SCL", 650), ("SDA", 700), ("VCC", 728), ("GND", 756)):
        s.text(1100, y+5, lbl, 13, "start", "bold")
    s.line(mx2+30, 650, 1090, 650, C_I2C); s.line(mx2+30, 700, 1090, 700, C_I2C)
    s.text(960, 643, "I²C clock", 11, "middle", c=C_I2C); s.text(960, 693, "I²C data", 11, "middle", c=C_I2C)
    s.line(1040, 728, 1090, 728, C_PWR); s.tag(1040, 728, "+5V", C_PWR, "end")
    s.line(1050, 756, 1090, 756, C_GND); s.gnd(1050, 756)
    s.text(960, 677, "module has 4.7k pull-ups", 11, "middle", c=C_DIM, italic=True)

    # ---- ESP-01 section
    s.text(110, 822, "ESP-01 Wi-Fi link — P10 projects with ESP (3-Panel, 2-Panel ESP01)", 16, "start", "bold")
    s.line(110, 832, 1350, 832, "#cfd8dc", 1.5)
    ex1, ex2 = 560, 820
    s.box(ex1, 865, ex2, 975, "ATmega328P / Uno", "#e3f2fd", "SoftwareSerial RX, 1200 baud")
    s.text(ex1+14, 895, "pin 6 · D4  (ESP RX)", 13, "start", "bold"); s.line(ex1-30, 890, ex1, 890, C_SIG)
    s.text(ex1+14, 925, "pin 11 · D5  (n.c., unused TX)", 12, c="#90a4ae")
    s.text(ex1+14, 958, "GND pin 8 / 22", 12, c=C_DIM)
    s.box(110, 865, 330, 1000, "ESP-01 (ESP8266)", "#f3e5f5", "TX, RX, GPIO0, RST: not connected")
    for lbl, y in (("GPIO2", 890), ("VCC", 918), ("CH_PD / EN", 946), ("GND", 974)):
        s.text(120, y+5, lbl, 13, "start", "bold")
    s.line(330, 890, ex1-30, 890, C_SIG)
    s.text(445, 882, "FMT,12 / FMT,24  →", 11, "middle", c=C_SIG)
    s.line(330, 918, 370, 918, C_PWR); s.line(330, 946, 370, 946, C_PWR); s.line(370, 918, 370, 946, C_PWR)
    s.dot(370, 932, C_PWR); s.line(370, 932, 390, 932, C_PWR); s.tag(390, 932, "+3.3V only", C_PWR, "start")
    s.line(330, 974, 380, 974, C_GND); s.gnd(380, 974)
    s.box(1090, 865, 1350, 1000, "ESP link rules", "#fafafa")
    rules = ["One wire, ESP → ATmega only.", "GPIO2 is used, not TX: the ESP prints", "boot messages on TX at power-up.",
             "No pull-down on the GPIO2 wire", "(GPIO2 must be HIGH at boot).", "ESP_BAUD 1200 in both sketches."]
    for k, t in enumerate(rules): s.text(1104, 888 + k*19, t, 12)

    # chains
    chain(s, 110, 1100, 3, 1, "3 × 1 chain (96 × 16) — viewed from the BACK")
    chain(s, 760, 1100, 3, 2, "3 × 2 chain (96 × 32) — viewed from the BACK")

    # notes
    s.box(110, 1310, 1350, 1440, "Notes", "#fafafa")
    notes = [
        "Pins come from DMD2's SPIDMD defaults (nOE = D9, A = D6, B = D7, LAT = D8) plus hardware SPI (D11 data, D13 clock). Same in every P10 sketch in this repo.",
        "Chain order follows how DMD2 shifts the data: the controller cable goes into the BOTTOM row, then the bottom row's last OUT goes up to the top row's first IN.",
        "Use short, good-quality ribbon cables. If the top and bottom halves look swapped, swap the cable between the rows (P3 OUT → P4 IN).",
        "GPS TX → D0 through J2 (remove J2 while uploading). RTC on A4/A5. Panel power is not shown. Join all GND together.",
    ]
    for k, t in enumerate(notes): s.text(130, 1340 + k*22, t, 12)
    s.legend(130, 1428, [("P10 signals", C_SPI), ("GND", C_GND), ("Power", C_PWR), ("I²C (RTC)", C_I2C), ("GPS", C_GPS), ("ESP link", C_SIG)])
    return s.done()


# --------------------------------------------------------------------------
# 2. 6-PANEL GPS CLOCK WITH AM/PM
# --------------------------------------------------------------------------
def clock6_ampm_diagram():
    s = Svg(1460, 1180)
    s.text(730, 40, "P10 6-Panel GPS Clock (12 h AM/PM · 24 h) — connection diagram", 22, "middle", "bold")
    s.text(730, 64, "Sketch: GPS_P10_CLOCK_12H_AMPM_24H.ino  ·  ATmega328P + SIM28ML GPS + DS3231 RTC + 6 × P10 (3 × 2)  ·  Infra DigiTech", 13, "middle", c=C_DIM)

    MX1, MX2, TOP = 600, 860, 150
    py, pyr = mcu(s, MX1, MX2, TOP, 46, nc={6, 11, 23, 24, 25, 26, 16, 18})
    L, R = MX1-30, MX2+30

    # ---- GPS -> J2 -> D0, FTDI by net labels
    s.box(110, 205, 250, 300, "SIM28ML GPS", "#f3e5f5", "RX not used · 9600 baud")
    s.text(120, py(2)+5, "TX", 13, "start", "bold")
    s.text(120, 263, "VCC", 13, "start", "bold"); s.line(250, 258, 268, 258, C_PWR); s.tag(268, 258, "+5V", C_PWR, "start")
    s.text(120, 289, "GND", 13, "start", "bold"); s.line(250, 284, 275, 284, C_GND); s.gnd(275, 284)
    s.line(250, py(2), 330, py(2), C_GPS); s.jumper(330, py(2), C_GPS, "J2")
    s.line(359, py(2), L, py(2), C_GPS); s.dot(420, py(2), C_GPS)
    s.line(420, py(2), 420, py(2)+20, C_SIG); s.tag(420, py(2)+20, "FTDI TXO", C_SIG, "start")
    s.text(342, py(2)+22, "remove J2", 10, "middle", c="#b71c1c"); s.text(342, py(2)+34, "to upload", 10, "middle", c="#b71c1c")
    # D1 -> FTDI RXI
    s.line(530, py(3), L, py(3), C_SIG); s.tag(530, py(3), "FTDI RXI", C_SIG, "end")
    # RESET: 100nF from DTR, 10k pull-up
    s.line(388, py(1), L, py(1), C_SIG); s.cap_h(380, py(1), "100nF", C_SIG); s.line(380, py(1), 360, py(1), C_SIG)
    s.tag(360, py(1), "FTDI DTR", C_SIG, "end")
    s.dot(480, py(1), C_SIG); s.line(480, py(1), 480, 150, C_PWR); s.res_v(480, 110, "10k", C_PWR)
    s.line(480, 110, 480, 100, C_PWR); s.vplus(480, 100)
    # FTDI header box (bottom-left)
    s.box(110, 830, 260, 920, "FTDI / USB-serial", "#f3e5f5", "programming only · 5V, GND to board")
    for k, lbl in enumerate(("DTR", "TXO", "RXI")):
        y = 852 + k*26
        s.text(250, y+5, lbl, 13, "end", "bold"); s.line(260, y, 290, y, C_SIG); s.tag(290, y, "FTDI " + lbl, C_SIG, "start")

    # ---- D2 buzzer
    y = py(4)
    s.line(410, y, L, y, C_SIG)
    s.a(f'<rect x="330" y="{y-16}" width="80" height="32" rx="4" fill="#fff" stroke="{C_SIG}" stroke-width="2"/>')
    s.text(370, y+5, "BUZZER", 12, "middle", "bold", C_SIG)
    s.text(320, y+5, "IN", 11, "end", c=C_DIM)

    # ---- D3 12/24 jumper
    y = py(5)
    s.line(440, y, L, y, C_SIG); s.jumper(410, y, C_SIG, "J1 12/24 h")
    s.line(405, y, 380, y, C_GND); s.gnd(380, y)
    s.text(250, y+20, "open = 24 h · to GND = 12 h + AM/PM", 11, "middle", c=C_DIM)

    # ---- VCC / GND / crystal
    s.line(500, py(7), L, py(7), C_PWR); s.vplus(500, py(7)); s.text(430, py(7)+5, "+100nF", 11, "middle", c=C_DIM)
    s.line(500, py(8), L, py(8), C_GND); s.gnd(500, py(8))
    for y in (py(9), py(10)):
        s.line(400, y, L, y, "#455a64"); s.dot(470, y, "#455a64")
    s.a(f'<rect x="461" y="{py(9)+12}" width="18" height="22" fill="#fff" stroke="#455a64" stroke-width="2"/>')
    s.line(470, py(9), 470, py(9)+12, "#455a64"); s.line(470, py(9)+34, 470, py(10), "#455a64")
    s.text(500, py(9)+28, "16 MHz", 11)
    for y in (py(9), py(10)):
        s.cap_h(392, y, "22pF", "#455a64"); s.line(392, y, 360, y, C_GND); s.gnd(360, y)

    # ---- D6/D7/D8 -> P10 tags
    for pin, net in ((12, "P10 A"), (13, "P10 B"), (14, "P10 LAT")):
        s.line(470, py(pin), L, py(pin), C_SPI); s.tag(470, py(pin), net, C_SPI, "end")

    # ---- RIGHT: DS3231
    s.box(1150, 160, 1330, 320, "DS3231 RTC module", "#e8f5e9", "battery-backed")
    for lbl, y in (("SCL", pyr(28)), ("SDA", pyr(27)), ("VCC", 272), ("GND", 302)):
        s.text(1160, y+5, lbl, 13, "start", "bold")
    s.line(R, pyr(28), 1150, pyr(28), C_I2C); s.line(R, pyr(27), 1150, pyr(27), C_I2C)
    s.line(1100, 272, 1150, 272, C_PWR); s.vplus(1100, 272)
    s.line(1060, 302, 1150, 302, C_GND); s.gnd(1060, 302)
    s.text(975, pyr(27)+22, "module has 4.7k pull-ups", 11, "middle", c=C_DIM, italic=True)

    s.line(R, pyr(22), 930, pyr(22), C_GND); s.gnd(930, pyr(22))
    s.line(R, pyr(21), 930, pyr(21), "#455a64"); s.text(940, pyr(21)+5, "100nF → GND (optional)", 11, c=C_DIM)
    s.line(R, pyr(20), 930, pyr(20), C_PWR); s.vplus(930, pyr(20)); s.text(944, pyr(20)+5, "+100nF", 11, c=C_DIM)

    # ---- D9 / D11 / D13 -> P10 tags
    for pin, net in ((19, "P10 CLK"), (17, "P10 R"), (15, "P10 OE")):
        s.line(R, pyr(pin), 990, pyr(pin), C_SPI); s.tag(990, pyr(pin), net, C_SPI, "start")
    s.text(R+44, pyr(16)+5, "(keep free: SPI SS)", 11, c="#90a4ae")

    # ---- P10 connector (net-labelled)
    cx, cy = 1150, 560
    s.box(cx, cy, cx+180, cy+340, "P10 HUB12 IN (panel P1)", "#fff8e1", "see P10 Common Circuit Diagram")
    rows = [("1  OE", "P10 OE"), ("3  A", "P10 A"), ("5  B", "P10 B"), ("9  CLK", "P10 CLK"),
            ("11 LAT", "P10 LAT"), ("13 R", "P10 R")]
    for k, (pin, net) in enumerate(rows):
        y = cy + 30 + k*44
        s.text(cx+14, y+5, pin, 13, "start", "bold")
        s.line(cx-30, y, cx, y, C_SPI); s.tag(cx-30, y, net, C_SPI, "end")
    y = cy + 30 + 6*44
    s.text(cx+14, y+5, "even pins  GND", 13, "start", "bold"); s.line(cx-30, y, cx, y, C_GND); s.gnd(cx-30, y)
    s.text(cx+14, y+30, "7 C, 15 G: n.c.", 12, c="#90a4ae")

    # ---- panel chain
    chain(s, 110, 990, 3, 2, "Panel chain 3 × 2 (96 × 32) — viewed from the BACK", pw=96, ph=50, gx=22, gy=30)

    # ---- notes
    s.box(760, 975, 1350, 1150, "Notes", "#fafafa")
    notes = [
        "GPS TX → D0 through J2. Remove J2 (or unplug GPS) while uploading.",
        "D3 uses the internal pull-up: no resistor needed. Change any time.",
        "Buzzer on D2: the sketch drives D2 HIGH at start-up.",
        "P10 pins are the DMD2 SPIDMD defaults, same as every P10 project.",
        "Panel power and the 5 V supply are not shown.",
        "Join GND of panels, GPS, RTC and ATmega.",
    ]
    for k, t in enumerate(notes): s.text(780, 1005 + k*20, t, 12)
    s.legend(780, 1135, [("Power", C_PWR), ("GND", C_GND), ("P10", C_SPI), ("I²C", C_I2C),
                         ("Control", C_SIG), ("GPS", C_GPS)])
    return s.done()


if __name__ == "__main__":
    open(sys.argv[1], "w").write(common_diagram())
    open(sys.argv[2], "w").write(clock6_ampm_diagram())
