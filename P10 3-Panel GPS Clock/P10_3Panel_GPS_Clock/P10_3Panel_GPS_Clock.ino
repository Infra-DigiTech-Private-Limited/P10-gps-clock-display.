/*
  INFRA DIGITECH
  ATmega328P GPS + DS3231 RTC DIGITAL CLOCK  (V4 - 3 PANELS, HH:MM:SS)

  DISPLAY : 3 x 1 P10 panels in one row (96 x 16)
  GPS     : SIM28ML, hardware UART D0/D1
  RTC     : DS3231, SDA=A4, SCL=A5
  BUZZER  : D2

  V4 CHANGES
    - Digit layout taken from the 6-panel clock:
        5 | 9 2 9 | 5 3 5 | 9 2 9 | 5 3 5 | 9 2 9 | 5  = 96 px
        digit 9 px, 2 px between the 2 digits of a pair,
        colon dot 3 px with 5 px space on each side
        digits : x = 5, 16, 38, 49, 71, 82
        dots   : x = 30, 63
      Digits stretched to the full 16 rows (Arial Black 16 style).
    - GPS status dot: top-right pixel (x=95, y=0)
        blinks once every second while a valid GPS fix is present
        OFF when there is no GPS (clock runs on RTC)
    - Safe RTC read: a bad I2C read is skipped (GPS time is shown
      instead if a valid fix is present)

  12 / 24 HOUR FORMAT - two ways, the LAST action wins:
    1) Wi-Fi : ESP-01 GPIO2 -> ATmega D4 (chip pin 6), GND -> GND
               Commands "FMT,12" / "FMT,24", 1200 baud
               (use INFRA_DIGITECH_ESP01_V3.ino on the ESP-01)
    2) Manual: switch between D3 (chip pin 5) and GND
               D3 OPEN (normal)    -> 24 hour
               D3 grounded         -> 12 hour
               At power-up the switch decides the format.
               After that, moving the switch or an app command
               changes it (the last action wins).

  TIME SOURCE:
    GPS valid    -> RTC is set from GPS (first fix, reconnection,
                    and every 10 min if off by more than 2 s)
    GPS missing  -> clock keeps running from the DS3231 RTC

  12 hour : HH:MM:SS  (09:05:38)   no AM/PM
  24 hour : HH:MM:SS  (21:05:38)
  Both colons blink every 500 ms.
*/

#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <TinyGPSPlus.h>
#include <RTClib.h>
#include <DMD2.h>
#include <SoftwareSerial.h>
#include <fonts/SystemFont5x7.h>

// ================= HARDWARE =================

#define PANELS_WIDE 3
#define PANELS_HIGH 1

#define BUZZER_PIN 2
#define GPS_BAUD 9600

#define DISPLAY_BRIGHTNESS 60
#define DISPLAY_WIDTH 96
#define DISPLAY_HEIGHT 16

SPIDMD dmd(PANELS_WIDE, PANELS_HIGH);

// ================= ESP8266 LINK =================
// D4 receives from ESP-01 GPIO2. D5 = unused SoftwareSerial TX.
// 1200 baud: the P10 refresh interrupt garbles bytes at 9600 baud.
// MUST match ESP_BAUD in the ESP-01 code.

#define ESP_RX_PIN 4
#define ESP_TX_PIN 5
#define ESP_BAUD 1200

SoftwareSerial espSerial(ESP_RX_PIN, ESP_TX_PIN);

// ================= MANUAL FORMAT SWITCH =================
// D3 to GND, internal pull-up. Open = 24 hour (normal), grounded = 12 hour.

#define FORMAT_SWITCH_PIN 3

const uint16_t SWITCH_DEBOUNCE_MS = 50;

bool use24h = true;

bool switchStable = false;     // true = D3 grounded (LOW)
bool switchLastRead = false;
uint32_t switchChangedMs = 0;

char espLine[20];
uint8_t espLen = 0;

// ================= GPS =================

TinyGPSPlus gps;

bool gpsWasValid = false;
bool gpsSynced = false;

const uint32_t IST_OFFSET = 19800UL;
const uint32_t GPS_SYNC_INTERVAL = 600000UL;
const uint8_t GPS_SECOND_CORRECTION = 0;

uint32_t lastGpsSyncMs = 0;

// ================= RTC =================

RTC_DS3231 rtc;
bool rtcAvailable = false;

// ================= CALENDAR =================

bool isLeapYear(uint16_t year) {
  return ((year % 4 == 0) && ((year % 100 != 0) || (year % 400 == 0)));
}

uint8_t daysInMonth(uint16_t year, uint8_t month) {
  const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12) return 0;
  if (month == 2 && isLeapYear(year)) return 29;
  return days[month - 1];
}

// ================= GEOMETRY (same as 6-panel clock) =================

const uint8_t DIGIT_W = 9;          // 9 px reserved for every digit
const uint8_t DIGIT_H = 16;         // stretched to the full 16 rows
const uint8_t TIME_Y  = 0;          // rows 0..15

const uint8_t FONT_TOP_ROW   = 1;
const uint8_t FONT_VISIBLE_H = 12;

const uint8_t COLON_Y1 = 4;         // dot 1: rows 4..6
const uint8_t COLON_Y2 = 10;        // dot 2: rows 10..12

// Horizontal reservation (total 96 px):
//   5 | 9 2 9 | 5 3 5 | 9 2 9 | 5 3 5 | 9 2 9 | 5  = 96
const uint8_t EDGE_BLANK = 5;
const uint8_t PAIR_GAP   = 2;
const uint8_t DOT_W      = 3;
const uint8_t DOT_GAP    = 5;

const uint8_t X_START = EDGE_BLANK;

// H H : M M : S S
//   digits : x = 5, 16, 38, 49, 71, 82
//   dots   : x = 30, 63
uint8_t DIGIT_X[6];
uint8_t X_COLON1;
uint8_t X_COLON2;

void applyLayout() {
  DIGIT_X[0] = X_START;
  DIGIT_X[1] = DIGIT_X[0] + DIGIT_W + PAIR_GAP;
  X_COLON1   = DIGIT_X[1] + DIGIT_W + DOT_GAP;
  DIGIT_X[2] = X_COLON1 + DOT_W + DOT_GAP;
  DIGIT_X[3] = DIGIT_X[2] + DIGIT_W + PAIR_GAP;
  X_COLON2   = DIGIT_X[3] + DIGIT_W + DOT_GAP;
  DIGIT_X[4] = X_COLON2 + DOT_W + DOT_GAP;
  DIGIT_X[5] = DIGIT_X[4] + DIGIT_W + PAIR_GAP;
}

// ================= DIGIT FONT (Arial Black 16) =================

const uint8_t DIGIT_GLYPH_W[10] PROGMEM = {8, 6, 8, 8, 9, 8, 8, 8, 8, 8};

const uint16_t DIGIT_GLYPH[10][9] PROGMEM = {
  {0x07F8,0x0FFC,0x1FFE,0x1806,0x1806,0x1FFE,0x0FFC,0x07F8,0x0000},
  {0x0060,0x0070,0x0038,0x1FFE,0x1FFE,0x1FFE,0x0000,0x0000,0x0000},
  {0x1818,0x1C1C,0x1E1E,0x1F06,0x1B86,0x19FE,0x18FC,0x1878,0x0000},
  {0x0608,0x0E1C,0x1E1E,0x18C6,0x18C6,0x1FFE,0x0FFC,0x0738,0x0000},
  {0x0380,0x03C0,0x03F0,0x0338,0x031C,0x1FFE,0x1FFE,0x1FFE,0x0300},
  {0x06F0,0x0EFE,0x1EFE,0x1866,0x1866,0x1FE6,0x0FC6,0x0786,0x0000},
  {0x03F0,0x0FFC,0x1FFE,0x1846,0x1866,0x1FEE,0x0FCE,0x078C,0x0000},
  {0x0006,0x0006,0x1C06,0x1F86,0x1FE6,0x01F6,0x001E,0x0006,0x0000},
  {0x0738,0x0FFC,0x1FFE,0x18C6,0x18C6,0x1FFE,0x0FFC,0x0738,0x0000},
  {0x0478,0x0CFC,0x1DFE,0x1986,0x1886,0x1FFE,0x0FFC,0x03F0,0x0000}
};

// ================= DISPLAY STATE =================

uint8_t shownDigit[6] = {255, 255, 255, 255, 255, 255};
uint8_t shownColon = 255;
uint8_t shownGpsDot = 255;

bool colonVisible = true;
uint32_t lastBlinkMs = 0;
const uint16_t BLINK_INTERVAL = 500;
uint8_t lastSecond = 255;

// ================= DRAWING =================

bool digitPixel(uint8_t d, uint8_t px, uint8_t py) {
  if (d > 9) return false;
  uint8_t w = pgm_read_byte(&DIGIT_GLYPH_W[d]);
  uint8_t off = (DIGIT_W - w) / 2;
  if (px < off || px >= off + w) return false;
  uint16_t col = pgm_read_word(&DIGIT_GLYPH[d][px - off]);
  uint8_t srcRow = FONT_TOP_ROW +
    (uint8_t)(((uint16_t)py * FONT_VISIBLE_H) / DIGIT_H);
  return (col & ((uint16_t)1 << srcRow)) != 0;
}

void updateDigit(uint8_t index, uint8_t value) {
  uint8_t old = shownDigit[index];
  if (old == value) return;
  uint8_t x = DIGIT_X[index];
  for (uint8_t py = 0; py < DIGIT_H; py++) {
    for (uint8_t px = 0; px < DIGIT_W; px++) {
      bool now = digitPixel(value, px, py);
      if (old > 9 || now != digitPixel(old, px, py)) {
        dmd.setPixel(x + px, TIME_Y + py, now ? GRAPHICS_ON : GRAPHICS_OFF);
      }
    }
  }
  shownDigit[index] = value;
}

void drawOneColon(uint8_t dotX, DMDGraphicsMode mode) {
  dmd.drawFilledBox(dotX, TIME_Y + COLON_Y1,
                    dotX + DOT_W - 1, TIME_Y + COLON_Y1 + 2, mode);
  dmd.drawFilledBox(dotX, TIME_Y + COLON_Y2,
                    dotX + DOT_W - 1, TIME_Y + COLON_Y2 + 2, mode);
}

void drawColons() {
  uint8_t state = colonVisible ? 1 : 0;
  if (state == shownColon) return;
  DMDGraphicsMode mode = colonVisible ? GRAPHICS_ON : GRAPHICS_OFF;
  drawOneColon(X_COLON1, mode);
  drawOneColon(X_COLON2, mode);
  shownColon = state;
}

// ================= GPS STATUS DOT (top-right pixel) =================
// GPS fix valid : blinks once every second (ON 500 ms, OFF 500 ms)
// No GPS        : off

const uint8_t GPS_DOT_X = DISPLAY_WIDTH - 1;   // x = 95
const uint8_t GPS_DOT_Y = 0;                   // y = 0

const uint16_t GPS_DOT_PERIOD_MS = 1000;
const uint16_t GPS_DOT_ON_MS     = 500;

uint32_t gpsDotStartMs = 0;

void updateGpsDot() {
  uint8_t on = 0;
  if (gpsWasValid) {
    uint32_t t = (millis() - gpsDotStartMs) % GPS_DOT_PERIOD_MS;
    on = (t < GPS_DOT_ON_MS) ? 1 : 0;
  }
  if (on == shownGpsDot) return;
  dmd.setPixel(GPS_DOT_X, GPS_DOT_Y, on ? GRAPHICS_ON : GRAPHICS_OFF);
  shownGpsDot = on;
}

// ================= RENDER =================

void renderClock(DateTime now) {
  uint8_t hour24 = now.hour();
  uint8_t mins = now.minute();
  uint8_t secs = now.second();

  if (use24h) {
    updateDigit(0, hour24 / 10);
    updateDigit(1, hour24 % 10);
  } else {
    // 12 hour: 0 -> 12, 13 -> 01 (no AM/PM shown)
    uint8_t hour12 = hour24 % 12;
    if (hour12 == 0) hour12 = 12;
    updateDigit(0, hour12 / 10);
    updateDigit(1, hour12 % 10);
  }

  updateDigit(2, mins / 10);
  updateDigit(3, mins % 10);

  updateDigit(4, secs / 10);
  updateDigit(5, secs % 10);

  if (secs != lastSecond) {
    lastSecond = secs;
    colonVisible = true;
    lastBlinkMs = millis();
    gpsDotStartMs = millis();   // GPS dot blink starts with each new second
  }
  drawColons();
}

void forceDisplayRefresh() {
  for (uint8_t i = 0; i < 6; i++) shownDigit[i] = 255;
  shownColon = 255;
  shownGpsDot = 255;
}

// ================= SAFE RTC READ =================
// A failed I2C read returns 165 for every field. Reject anything not valid.

DateTime getGPS_IST();   // forward declarations
bool checkGPS();

bool readClock(DateTime &out) {
  DateTime t = rtc.now();
  bool ok =
    t.year() >= 2020 && t.year() <= 2099 &&
    t.month() >= 1 && t.month() <= 12 &&
    t.day() >= 1 && t.day() <= daysInMonth(t.year(), t.month()) &&
    t.hour() <= 23 && t.minute() <= 59 && t.second() <= 59;

  if (ok) { out = t; return true; }

  if (checkGPS()) { out = getGPS_IST(); return true; }

  return false;
}

void showClockNow() {
  DateTime t;
  if (readClock(t)) renderClock(t);
}

// ================= 12 / 24 HOUR FORMAT =================

// Call after initFormatSwitch(): D3 open = 24 h, D3 grounded = 12 h
void loadFormat() {
  use24h = !switchStable;
  applyLayout();
}

void setFormat(bool want24h) {
  if (want24h == use24h) return;
  use24h = want24h;

  dmd.clearScreen();
  applyLayout();
  forceDisplayRefresh();
  colonVisible = true;
  lastBlinkMs = millis();
  if (rtcAvailable) showClockNow();
}

// ================= MANUAL SWITCH (D3) =================
// Acts only when the switch position CHANGES (debounced).

void initFormatSwitch() {
  pinMode(FORMAT_SWITCH_PIN, INPUT_PULLUP);
  delay(5);
  switchStable = (digitalRead(FORMAT_SWITCH_PIN) == LOW);
  switchLastRead = switchStable;
}

void serviceFormatSwitch() {
  bool closed = (digitalRead(FORMAT_SWITCH_PIN) == LOW);

  if (closed != switchLastRead) {
    switchLastRead = closed;
    switchChangedMs = millis();
  }

  if (closed != switchStable &&
      millis() - switchChangedMs >= SWITCH_DEBOUNCE_MS) {
    switchStable = closed;
    setFormat(!closed);         // grounded = 12 hour, open = 24 hour
  }
}

// ================= ESP8266 COMMANDS (D4) =================

void handleEspLine(const char *line) {
  // strstr: accept the command even if a stray byte is in front of it
  if (strstr(line, "FMT,12") != NULL) setFormat(false);
  else if (strstr(line, "FMT,24") != NULL) setFormat(true);
}

void serviceESP() {
  while (espSerial.available() > 0) {
    char c = espSerial.read();
    if (c == '\n' || c == '\r') {
      if (espLen > 0) {
        espLine[espLen] = '\0';
        handleEspLine(espLine);
        espLen = 0;
      }
    } else if (espLen < sizeof(espLine) - 1) {
      espLine[espLen++] = c;
    } else {
      espLen = 0;
    }
  }
}

// ================= GPS =================

void serviceGPS() {
  while (Serial.available() > 0) gps.encode(Serial.read());
}

bool checkGPS() {
  if (!gps.date.isValid() || !gps.time.isValid()) return false;
  if (gps.date.age() > 3000UL || gps.time.age() > 2000UL) return false;
  if (!gps.location.isValid() || gps.location.age() > 3000UL) return false;

  uint16_t year = gps.date.year();
  uint8_t month = gps.date.month();
  uint8_t day = gps.date.day();

  if (year < 2020 || year > 2099) return false;
  if (month < 1 || month > 12) return false;
  if (day < 1 || day > daysInMonth(year, month)) return false;
  if (gps.time.hour() > 23 || gps.time.minute() > 59 || gps.time.second() > 59) return false;
  return true;
}

DateTime getGPS_IST() {
  DateTime utc(gps.date.year(), gps.date.month(), gps.date.day(),
               gps.time.hour(), gps.time.minute(), gps.time.second());
  return DateTime(utc.unixtime() + IST_OFFSET - GPS_SECOND_CORRECTION);
}

// GPS present  -> keeps the RTC correct
// GPS missing  -> returns at once, the clock runs on the RTC
void synchronizeRTCFromGPS() {
  if (!checkGPS()) {
    gpsWasValid = false;
    return;
  }

  DateTime gpsIST = getGPS_IST();

  if (!gpsSynced || !gpsWasValid) {
    rtc.adjust(gpsIST);
    gpsSynced = true;
    gpsWasValid = true;
    lastGpsSyncMs = millis();
    return;
  }

  gpsWasValid = true;

  if (millis() - lastGpsSyncMs >= GPS_SYNC_INTERVAL) {
    long difference = (long)gpsIST.unixtime() - (long)rtc.now().unixtime();
    if (difference > 2 || difference < -2) rtc.adjust(gpsIST);
    lastGpsSyncMs = millis();
  }
}

// ================= RTC =================

void initializeRTC() {
  if (!rtc.begin()) {
    rtcAvailable = false;
    return;
  }
  rtcAvailable = true;
  DateTime now = rtc.now();
  if (rtc.lostPower() || now.year() < 2020 || now.year() > 2099) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }
}

// ================= SETUP / LOOP =================

void setup() {
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, HIGH);

  Serial.begin(GPS_BAUD);      // GPS on D0
  espSerial.begin(ESP_BAUD);   // ESP-01 on D4
  initFormatSwitch();          // manual switch on D3
  loadFormat();                // D3 open = 24 h, grounded = 12 h

  Wire.begin();

  dmd.begin();
  dmd.setBrightness(DISPLAY_BRIGHTNESS);
  dmd.clearScreen();

  initializeRTC();

  if (!rtcAvailable) {
    dmd.selectFont(SystemFont5x7);
    dmd.drawString(20, 4, "RTC ERROR");
    return;
  }

  colonVisible = true;
  lastBlinkMs = millis();
  forceDisplayRefresh();
  showClockNow();
}

void loop() {
  serviceESP();
  serviceFormatSwitch();

  if (!rtcAvailable) return;

  serviceGPS();
  synchronizeRTCFromGPS();

  static uint32_t lastRtcPollMs = 0;
  if (millis() - lastRtcPollMs >= 100) {
    lastRtcPollMs = millis();
    showClockNow();
  }

  if (millis() - lastBlinkMs >= BLINK_INTERVAL) {
    lastBlinkMs = millis();
    colonVisible = !colonVisible;
    drawColons();
  }

  // GPS status dot (top-right): blinks with valid fix, off without
  updateGpsDot();
}
