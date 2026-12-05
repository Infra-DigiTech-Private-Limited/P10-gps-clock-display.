/*
  INFRA DIGITECH
  ATmega328P GPS + DS3231 RTC DIGITAL CLOCK  -  12 H + AM/PM  /  24 H

  DISPLAY : 3 x 2 P10 panels (96 x 32)
  GPS     : SIM28ML, hardware UART D0/D1
  RTC     : DS3231, SDA=A4, SCL=A5
  BUZZER  : D2
  FORMAT  : 12/24 hour switch / jumper on D3 (chip pin 5) to GND
            D3 open (not connected) -> 24 hour  HH:MM:SS        (old layout)
            D3 connected to GND     -> 12 hour  HH:MM:SS AM/PM  (tight layout)
            Can be changed while running (debounced 50 ms)

  DISPLAY LAYOUT:
    Resolution  : 96 x 32
    Frame margin: 2 px
    Time        : Arial Black 16, digit 9 px, colon dot 3 px
      24 hour   : 5 | 9 2 9 | 5 3 5 | 9 2 9 | 5 3 5 | 9 2 9 | 5            = 96
      12 hour   : 4 | 9 1 9 | 3 3 3 | 9 1 9 | 3 3 3 | 9 1 9 | 3 | AM 10 | 4 = 96
                  AM/PM 10 px (4x7 letters), bottom-aligned with the digits
    Date        : 7 px high, rows 23..29 (4 blank rows above it)
    Format      : HH:MM:SS  (12 h: 01..12, 24 h: 00..23)
                  25 NOV 2026 WEDNESDAY   (day first, no comma)

  GPS:
    GPS UTC converted to IST (+05:30)
    GPS active fix required
    GPS date/time validation
    First fix synchronizes RTC
    GPS reconnection synchronizes RTC
    Periodic correction every 10 minutes
    Correction threshold: 2 seconds

  RTC:
    DS3231 battery-backed timekeeping
    RTC operates independently of GPS
    RTC fallback to compilation time if lost power
    Gregorian leap-year calendar
    Every RTC read is checked before display (bad I2C read is skipped,
    GPS time is shown instead if a valid fix is present)

  DISPLAY:
    Differential pixel updating
    Unchanged digits are not redrawn
    Colon blinks every 500 ms
    Date updates only when date changes
    Compact 4x7 date font (M and W are 5 px wide)
    GPS status dot: top-right corner pixel (x=95, y=0)
      blinks ONCE EVERY 1 SECOND while a valid GPS fix is present
      (ON for GPS_DOT_ON_MS, then OFF for the rest of the second)
      stays OFF when there is no GPS signal (clock runs on RTC)
*/

// ==================================================
// LIBRARIES
// ==================================================

#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <TinyGPSPlus.h>
#include <RTClib.h>
#include <DMD2.h>
#include <string.h>

#include <fonts/SystemFont5x7.h>

// ==================================================
// HARDWARE
// ==================================================

#define PANELS_WIDE 3
#define PANELS_HIGH 2

#define BUZZER_PIN 2

// 12 / 24 HOUR
// USE_FORMAT_SWITCH 1 : D3 switch, open = 24 h (old layout),
//                       GND = 12 h + AM/PM (tight layout)   <- default
// USE_FORMAT_SWITCH 0 : always 12 hour + AM/PM
#define USE_FORMAT_SWITCH 1
#define FORMAT_PIN 3
const uint16_t FORMAT_DEBOUNCE_MS = 50;

bool use24h = false;
#define GPS_BAUD 9600
#define DISPLAY_WIDTH 96

SPIDMD dmd(PANELS_WIDE, PANELS_HIGH);

// ==================================================
// FRAME MARGIN
// ==================================================

const uint8_t MARGIN = 2;

const uint8_t AREA_LEFT = MARGIN;
const uint8_t AREA_RIGHT = DISPLAY_WIDTH - 1 - MARGIN;
const uint8_t AREA_WIDTH = AREA_RIGHT - AREA_LEFT + 1;

// ==================================================
// GPS
// ==================================================

TinyGPSPlus gps;

bool gpsWasValid = false;
bool gpsSynced = false;

const uint32_t IST_OFFSET = 19800UL;
const uint32_t GPS_SYNC_INTERVAL = 600000UL;

const uint8_t GPS_SECOND_CORRECTION = 0;

uint32_t lastGpsSyncMs = 0;

// ==================================================
// RTC
// ==================================================

RTC_DS3231 rtc;

bool rtcAvailable = false;

// ==================================================
// GREGORIAN CALENDAR VALIDATION
// ==================================================

bool isLeapYear(uint16_t year) {

  return ((year % 4 == 0) &&
          ((year % 100 != 0) || (year % 400 == 0)));
}

uint8_t daysInMonth(uint16_t year, uint8_t month) {

  const uint8_t days[] = {
    31, 28, 31, 30, 31, 30,
    31, 31, 30, 31, 30, 31
  };

  if (month < 1 || month > 12) return 0;

  if (month == 2 && isLeapYear(year)) {
    return 29;
  }

  return days[month - 1];
}

// ==================================================
// BIG DIGIT GEOMETRY
// ==================================================

const uint8_t DIGIT_W = 9;          // 9 px reserved for every digit

#define STRETCH_TO_16 1

const uint8_t FONT_TOP_ROW = 1;
const uint8_t FONT_VISIBLE_H = 12;

#if STRETCH_TO_16

const uint8_t DIGIT_H = 16;
const uint8_t TIME_Y = 2;     // time rows 2..17, 4 blank rows before the date

const uint8_t COLON_Y1 = 4;
const uint8_t COLON_Y2 = 10;

#else

const uint8_t DIGIT_H = 12;
const uint8_t TIME_Y = 4;

const uint8_t COLON_Y1 = 3;
const uint8_t COLON_Y2 = 9;

#endif

// Horizontal reservation (total 96 px)
//   24 hour : 5 | 9 2 9 | 5 3 5 | 9 2 9 | 5 3 5 | 9 2 9 | 5             = 96
//   12 hour : 4 | 9 1 9 | 3 3 3 | 9 1 9 | 3 3 3 | 9 1 9 | 3 | AM 10 | 4  = 96
const uint8_t DOT_W        = 3;    // colon dot width (both modes)

const uint8_t EDGE_24      = 5;    // 24 h: blank at left / right
const uint8_t PAIR_GAP_24  = 2;    // 24 h: space between the 2 digits of a pair
const uint8_t DOT_GAP_24   = 5;    // 24 h: space between digit and colon dot

const uint8_t EDGE_12      = 4;    // 12 h: blank at left / right
const uint8_t PAIR_GAP_12  = 1;    // 12 h: space between the 2 digits of a pair
const uint8_t DOT_GAP_12   = 3;    // 12 h: space between digit and colon dot

// AM / PM after the seconds (12 hour only)
const uint8_t AMPM_GAP   = 3;      // space between seconds and AM/PM
const uint8_t AMPM_W     = 10;     // A/P (4) + 1 + M (5)
const uint8_t AMPM_H     = 7;

const uint8_t TIME_BOTTOM = TIME_Y + DIGIT_H - 1;

// ==================================================
// DATE GEOMETRY
// ==================================================

const uint8_t DATE_H = 8;
const uint8_t DATE_Y = 22;
const uint8_t DATE_BOTTOM = 29;

// ==================================================
// TIME GEOMETRY
// ==================================================


// Positions set by applyLayout()
// 24 hour : digits x = 5, 16, 38, 49, 71, 82   dots x = 30, 63
// 12 hour : digits x = 4, 14, 32, 42, 60, 70   dots x = 26, 54
//           AM/PM  x = 82..91, rows 11..17 (bottom-aligned with the digits)
uint8_t DIGIT_X[6];
uint8_t X_COLON1;      // x of the first column of the colon dot
uint8_t X_COLON2;
uint8_t X_AMPM;
const uint8_t AMPM_Y = TIME_Y + DIGIT_H - AMPM_H;

void applyLayout() {

  // 24 hour = old spacing, 12 hour = tight spacing with room for AM/PM
  uint8_t edge    = use24h ? EDGE_24     : EDGE_12;
  uint8_t pairGap = use24h ? PAIR_GAP_24 : PAIR_GAP_12;
  uint8_t dotGap  = use24h ? DOT_GAP_24  : DOT_GAP_12;

  DIGIT_X[0] = edge;
  DIGIT_X[1] = DIGIT_X[0] + DIGIT_W + pairGap;
  X_COLON1   = DIGIT_X[1] + DIGIT_W + dotGap;
  DIGIT_X[2] = X_COLON1 + DOT_W + dotGap;
  DIGIT_X[3] = DIGIT_X[2] + DIGIT_W + pairGap;
  X_COLON2   = DIGIT_X[3] + DIGIT_W + dotGap;
  DIGIT_X[4] = X_COLON2 + DOT_W + dotGap;
  DIGIT_X[5] = DIGIT_X[4] + DIGIT_W + pairGap;
  X_AMPM     = DIGIT_X[5] + DIGIT_W + AMPM_GAP;   // used in 12 hour only
}

// ==================================================
// ARIAL BLACK 16 DIGITS
// ==================================================

const uint8_t DIGIT_GLYPH_W[10] PROGMEM = {
  8, 6, 8, 8, 9, 8, 8, 8, 8, 8
};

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

// ==================================================
// DATE TEXT
// ==================================================

const char *months[] = {

  "JAN", "FEB", "MAR", "APR",
  "MAY", "JUN", "JUL", "AUG",
  "SEP", "OCT", "NOV", "DEC"

};

// Full weekday names (longest: WEDNESDAY)

const char *weekdays[] = {

  "SUNDAY", "MONDAY", "TUESDAY", "WEDNESDAY",
  "THURSDAY", "FRIDAY", "SATURDAY"

};

char dateText[32];

// ==================================================
// DISPLAY STATE
// ==================================================

uint8_t shownDigit[6] = {
  255, 255, 255, 255, 255, 255
};

uint8_t shownColon = 255;

uint8_t shownGpsDot = 255;

uint8_t shownAmPm = 255;     // 0 = AM, 1 = PM, 2 = blank (24 h), 255 = redraw

uint32_t lastDateKey = 0xFFFFFFFFUL;

// ==================================================
// COLON BLINK
// ==================================================

bool colonVisible = true;

uint32_t lastBlinkMs = 0;

const uint16_t BLINK_INTERVAL = 500;

uint8_t lastSecond = 255;

// ==================================================
// DIGIT PIXEL FUNCTION
// ==================================================

bool digitPixel(uint8_t d, uint8_t px, uint8_t py) {

  uint8_t w =
    pgm_read_byte(&DIGIT_GLYPH_W[d]);

  uint8_t off =
    (DIGIT_W - w) / 2;

  if (px < off || px >= off + w) {
    return false;
  }

  uint16_t col =
    pgm_read_word(&DIGIT_GLYPH[d][px - off]);

  uint8_t srcRow =
    FONT_TOP_ROW +
    (uint8_t)(((uint16_t)py * FONT_VISIBLE_H) / DIGIT_H);

  return (col & ((uint16_t)1 << srcRow)) != 0;
}

// ==================================================
// UPDATE ONE DIGIT
// ==================================================

void updateDigit(uint8_t index, uint8_t value) {

  uint8_t old = shownDigit[index];

  if (old == value) return;

  uint8_t x = DIGIT_X[index];

  for (uint8_t py = 0; py < DIGIT_H; py++) {

    for (uint8_t px = 0; px < DIGIT_W; px++) {

      bool now = digitPixel(value, px, py);

      if (old > 9) {

        dmd.setPixel(
          x + px,
          TIME_Y + py,
          now ? GRAPHICS_ON : GRAPHICS_OFF
        );

      }

      else if (now != digitPixel(old, px, py)) {

        dmd.setPixel(
          x + px,
          TIME_Y + py,
          now ? GRAPHICS_ON : GRAPHICS_OFF
        );

      }
    }
  }

  shownDigit[index] = value;
}

// ==================================================
// COLON DRAWING
// ==================================================

void drawOneColon(uint8_t dotX, DMDGraphicsMode mode) {

  dmd.drawFilledBox(
    dotX,
    TIME_Y + COLON_Y1,
    dotX + DOT_W - 1,
    TIME_Y + COLON_Y1 + 2,
    mode
  );

  dmd.drawFilledBox(
    dotX,
    TIME_Y + COLON_Y2,
    dotX + DOT_W - 1,
    TIME_Y + COLON_Y2 + 2,
    mode
  );
}

void drawColons() {

  uint8_t state = colonVisible ? 1 : 0;

  if (state == shownColon) return;

  DMDGraphicsMode mode =
    colonVisible ? GRAPHICS_ON : GRAPHICS_OFF;

  drawOneColon(X_COLON1, mode);
  drawOneColon(X_COLON2, mode);

  shownColon = state;
}

// ==================================================
// GPS STATUS DOT  (top-right pixel)
// GPS fix valid : blinks once every second
// No GPS        : off
// ==================================================

// top-right corner pixel
const uint8_t GPS_DOT_X = DISPLAY_WIDTH - 1;   // x = 95
const uint8_t GPS_DOT_Y = 0;                   // y = 0

const uint16_t GPS_DOT_PERIOD_MS = 1000;   // one blink every 1 second
const uint16_t GPS_DOT_ON_MS     = 500;    // ON time of each blink

uint32_t gpsDotStartMs = 0;

void updateGpsDot() {

  uint8_t on = 0;

  if (gpsWasValid) {

    uint32_t t = (millis() - gpsDotStartMs) % GPS_DOT_PERIOD_MS;

    on = (t < GPS_DOT_ON_MS) ? 1 : 0;
  }

  if (on == shownGpsDot) return;

  dmd.setPixel(
    GPS_DOT_X,
    GPS_DOT_Y,
    on ? GRAPHICS_ON : GRAPHICS_OFF
  );

  shownGpsDot = on;
}

// ==================================================
// DATE FONT  (4 px wide x 7 px high, 1 px gap)
// Date line is drawn at DATE_Y + 1 (rows 23..29).
// M and W are 5 px wide; word space = 2 px blank on Wednesday, 3 px on other days.
// Format: DD MON YYYY WEEKDAY, no comma.
// Longest dates (25 MAR 2026 WEDNESDAY, 25 MAY ...) = 94 px, fits in 96 px.
// ==================================================

const uint8_t FONT4[32][7] PROGMEM = {
  {6,9,9,9,15,9,9},   // A
  {14,9,9,14,9,9,14},   // B
  {6,9,8,8,8,9,6},   // C
  {14,9,9,9,9,9,14},   // D
  {15,8,8,14,8,8,15},   // E
  {15,8,8,14,8,8,8},   // F
  {6,9,8,11,9,9,7},   // G
  {9,9,9,15,9,9,9},   // H
  {15,6,6,6,6,6,15},   // I
  {1,1,1,1,1,9,6},   // J
  {8,8,8,8,8,8,15},   // L
  {9,15,15,9,9,9,9},   // M
  {9,13,13,11,11,9,9},   // N
  {6,9,9,9,9,9,6},   // O
  {14,9,9,14,8,8,8},   // P
  {14,9,9,14,10,9,9},   // R
  {7,8,8,6,1,1,14},   // S
  {15,6,6,6,6,6,6},   // T
  {9,9,9,9,9,9,6},   // U
  {9,9,9,9,9,6,6},   // V
  {9,9,9,9,15,15,9},   // W
  {9,9,9,6,6,6,6},   // Y
  {6,9,11,13,9,9,6},   // 0
  {2,6,2,2,2,2,7},   // 1
  {6,9,1,2,4,8,15},   // 2
  {14,1,1,6,1,1,14},   // 3
  {2,6,10,10,15,2,2},   // 4
  {15,8,14,1,1,9,6},   // 5
  {6,8,14,9,9,9,6},   // 6
  {15,1,1,2,2,4,4},   // 7
  {6,9,9,6,9,9,6},   // 8
  {6,9,9,7,1,1,6},   // 9
};

const char FONT4_MAP[] = "ABCDEFGHIJLMNOPRSTUVWY0123456789";

// M and W are 5 px wide x 7 px high (all other glyphs are 4 px wide)
const uint8_t FONT_M5[7] PROGMEM = {
  0b10001,
  0b11011,
  0b10101,
  0b10101,
  0b10001,
  0b10001,
  0b10001
};

const uint8_t FONT_W5[7] PROGMEM = {
  0b10001,
  0b10001,
  0b10001,
  0b10101,
  0b10101,
  0b11011,
  0b10001
};

// Word space advance: 1 on Wednesday (longest name, needs every pixel),
// 2 on all other days (1 px more space between the words).
uint8_t wordSpace = 1;

uint8_t smallAdvance(char c) {

  if (c == ' ') return wordSpace;
  if (c == ',') return 2;
  if (c == 'M' || c == 'W') return 6;

  return 5;
}

int smallTextWidth(const char *text) {

  int w = 0;

  while (*text) {
    w += smallAdvance(*text++);
  }

  return w - 1;
}

void drawSmallChar(uint8_t x, uint8_t y, char c) {

  // Comma: 2 px wide, tail inside the 7 rows
  if (c == ',') {

    dmd.setPixel(x + 1, y + 4, GRAPHICS_ON);
    dmd.setPixel(x + 1, y + 5, GRAPHICS_ON);
    dmd.setPixel(x,     y + 6, GRAPHICS_ON);

    return;
  }

  // M and W: 5 px wide
  if (c == 'M' || c == 'W') {

    const uint8_t *g5 = (c == 'M') ? FONT_M5 : FONT_W5;

    for (uint8_t row = 0; row < 7; row++) {

      uint8_t bits = pgm_read_byte(&g5[row]);

      for (uint8_t col = 0; col < 5; col++) {

        if (bits & (16 >> col)) {
          dmd.setPixel(x + col, y + row, GRAPHICS_ON);
        }
      }
    }

    return;
  }

  const char *p = (c == ' ') ? NULL : strchr(FONT4_MAP, c);

  if (p == NULL) return;

  uint8_t idx = p - FONT4_MAP;

  for (uint8_t row = 0; row < 7; row++) {

    uint8_t bits = pgm_read_byte(&FONT4[idx][row]);

    for (uint8_t col = 0; col < 4; col++) {

      if (bits & (8 >> col)) {
        dmd.setPixel(x + col, y + row, GRAPHICS_ON);
      }
    }
  }
}

void drawSmallText(
  const char *text,
  uint8_t x,
  uint8_t y
) {

  while (*text) {

    drawSmallChar(x, y, *text);

    x += smallAdvance(*text);

    text++;
  }
}

// ==================================================
// DRAW AM / PM  (after the seconds, redrawn only when it changes)
// state: 0 = AM, 1 = PM, 2 = blank (24 hour mode)
// ==================================================

void drawAmPm(uint8_t state) {

  if (state == shownAmPm) return;

  dmd.drawFilledBox(
    X_AMPM,
    AMPM_Y,
    X_AMPM + AMPM_W - 1,
    AMPM_Y + AMPM_H - 1,
    GRAPHICS_OFF
  );

  if (state < 2) {
    drawSmallText(state ? "PM" : "AM", X_AMPM, AMPM_Y);
  }

  shownAmPm = state;
}

// ==================================================
// DRAW DATE  (e.g. 25 NOV 2026 WEDNESDAY)
// ==================================================

void drawDate(DateTime now) {

  snprintf(
    dateText,
    sizeof(dateText),
    "%02u %s %04u %s",
    (unsigned int)now.day(),
    months[now.month() - 1],
    (unsigned int)now.year(),
    weekdays[now.dayOfTheWeek()]
  );

  dmd.drawFilledBox(
    0,
    DATE_Y,
    DISPLAY_WIDTH - 1,
    DATE_BOTTOM,
    GRAPHICS_OFF
  );

  // Wednesday (3) keeps the tight spacing, every other day gets +1 px
  wordSpace = (now.dayOfTheWeek() == 3) ? 1 : 2;

  int width = smallTextWidth(dateText);

  int x = (DISPLAY_WIDTH - width) / 2;

  if (x < 0) x = 0;

  drawSmallText(dateText, x, DATE_Y + 1);
}

// ==================================================
// RENDER CLOCK
// ==================================================

void renderClock(DateTime now) {

  uint8_t hour24 = now.hour();
  uint8_t mins = now.minute();
  uint8_t secs = now.second();

  if (use24h) {

    // 24 hour: 00..23 with leading zero, no AM/PM

    updateDigit(0, hour24 / 10);
    updateDigit(1, hour24 % 10);

  } else {

    // 24 h -> 12 h: 0 -> 12 AM, 12 -> 12 PM, 13 -> 01 PM

    uint8_t hour12 = hour24 % 12;

    if (hour12 == 0) hour12 = 12;

    updateDigit(0, hour12 / 10);   // leading zero shown: 01:23:45 PM
    updateDigit(1, hour12 % 10);
  }

  // AM / PM after the seconds (12 hour only; in 24 hour that area is
  // used by the seconds digit, and setFormat() already cleared it)
  if (!use24h) {
    drawAmPm(hour24 >= 12 ? 1 : 0);
  }

  updateDigit(2, mins / 10);
  updateDigit(3, mins % 10);

  updateDigit(4, secs / 10);
  updateDigit(5, secs % 10);

  // Restart colon cycle when a new second arrives

  if (secs != lastSecond) {

    lastSecond = secs;

    colonVisible = true;

    lastBlinkMs = millis();

    gpsDotStartMs = millis();      // GPS dot blink starts with each new second
  }

  drawColons();

  // Date key

  uint32_t dateKey =
    (uint32_t)now.year() * 10000UL +
    (uint32_t)now.month() * 100UL +
    now.day();

  if (dateKey != lastDateKey) {

    drawDate(now);

    lastDateKey = dateKey;
  }
}

// ==================================================
// FORCE DISPLAY REFRESH
// ==================================================

void forceDisplayRefresh() {

  for (uint8_t i = 0; i < 6; i++) {
    shownDigit[i] = 255;
  }

  shownColon = 255;

  shownGpsDot = 255;

  shownAmPm = 255;

  lastDateKey = 0xFFFFFFFFUL;
}

// ==================================================
// 12 / 24 HOUR FORMAT
// ==================================================

void showClockNow();

void loadFormat() {

  pinMode(FORMAT_PIN, INPUT_PULLUP);

  delay(5);

#if USE_FORMAT_SWITCH
  use24h = (digitalRead(FORMAT_PIN) == HIGH);   // open = 24 h, GND = 12 h
#else
  use24h = false;                                // always 12 hour + AM/PM
#endif

  applyLayout();
}

void setFormat(bool want24h) {

  if (want24h == use24h) return;

  use24h = want24h;

  // Clear the time rows (date line is kept) and redraw in the new layout

  dmd.drawFilledBox(
    0,
    TIME_Y,
    DISPLAY_WIDTH - 1,
    TIME_BOTTOM,
    GRAPHICS_OFF
  );

  applyLayout();

  for (uint8_t i = 0; i < 6; i++) {
    shownDigit[i] = 255;
  }

  shownColon = 255;

  shownAmPm = 255;

  colonVisible = true;

  lastBlinkMs = millis();

  showClockNow();
}

// ==================================================
// FORMAT PIN SERVICE (debounced)
// ==================================================

void serviceFormatPin() {

#if !USE_FORMAT_SWITCH
  return;                      // fixed 12 hour mode
#endif

  static bool lastRead = false;
  static uint32_t changedMs = 0;

  bool want24h = (digitalRead(FORMAT_PIN) == HIGH);   // open = 24 h, GND = 12 h

  if (want24h != lastRead) {

    lastRead = want24h;

    changedMs = millis();
  }

  if (
    want24h != use24h &&
    millis() - changedMs >= FORMAT_DEBOUNCE_MS
  ) {

    setFormat(want24h);
  }
}

// ==================================================
// GPS DATA SERVICE
// ==================================================

void serviceGPS() {

  while (Serial.available() > 0) {

    gps.encode(Serial.read());

  }
}

// ==================================================
// GPS VALIDATION
// ==================================================

bool checkGPS() {

  if (!gps.date.isValid()) return false;

  if (!gps.time.isValid()) return false;

  if (gps.date.age() > 3000UL) return false;

  if (gps.time.age() > 2000UL) return false;

  // Require active and recent GPS position fix

  if (!gps.location.isValid()) return false;

  if (gps.location.age() > 3000UL) return false;

  uint16_t year = gps.date.year();

  uint8_t month = gps.date.month();

  uint8_t day = gps.date.day();

  if (year < 2020 || year > 2099) return false;

  if (month < 1 || month > 12) return false;

  // Gregorian calendar validation

  if (day < 1 || day > daysInMonth(year, month)) {
    return false;
  }

  if (gps.time.hour() > 23) return false;

  if (gps.time.minute() > 59) return false;

  if (gps.time.second() > 59) return false;

  return true;
}

// ==================================================
// GPS UTC TO IST
// ==================================================

DateTime getGPS_IST() {

  DateTime utc(

    gps.date.year(),

    gps.date.month(),

    gps.date.day(),

    gps.time.hour(),

    gps.time.minute(),

    gps.time.second()

  );

  uint32_t correctedTime =
    utc.unixtime() +
    IST_OFFSET -
    GPS_SECOND_CORRECTION;

  return DateTime(correctedTime);
}

// ==================================================
// GPS TO RTC SYNCHRONIZATION
// ==================================================

void synchronizeRTCFromGPS() {

  bool gpsValid = checkGPS();

  if (!gpsValid) {

    gpsWasValid = false;

    return;
  }

  DateTime gpsIST = getGPS_IST();

  // First valid GPS fix or reconnection

  if (!gpsSynced || !gpsWasValid) {

    rtc.adjust(gpsIST);

    gpsSynced = true;

    gpsWasValid = true;

    lastGpsSyncMs = millis();

    return;
  }

  gpsWasValid = true;

  // Periodic GPS correction every 10 minutes

  if (
    millis() - lastGpsSyncMs >= GPS_SYNC_INTERVAL
  ) {

    DateTime rtcTime = rtc.now();

    long difference =
      (long)gpsIST.unixtime() -
      (long)rtcTime.unixtime();

    // Correct only when difference exceeds 2 seconds

    if (difference > 2 || difference < -2) {

      rtc.adjust(gpsIST);

    }

    lastGpsSyncMs = millis();
  }
}

// ==================================================
// SAFE RTC READ
// A failed I2C read returns 165 for every field; such a value would
// index past the digit and month tables. Reject anything not valid.
// ==================================================

bool readClock(DateTime &out) {

  DateTime t = rtc.now();

  bool ok =
    t.year() >= 2020 && t.year() <= 2099 &&
    t.month() >= 1 && t.month() <= 12 &&
    t.day() >= 1 && t.day() <= daysInMonth(t.year(), t.month()) &&
    t.hour() <= 23 && t.minute() <= 59 && t.second() <= 59;

  if (ok) {
    out = t;
    return true;
  }

  // RTC read failed: fall back to live GPS time if the fix is good

  if (checkGPS()) {
    out = getGPS_IST();
    return true;
  }

  return false;
}

void showClockNow() {

  DateTime t;

  if (readClock(t)) {
    renderClock(t);
  }
}

// ==================================================
// RTC INITIALIZATION
// ==================================================

void initializeRTC() {

  if (!rtc.begin()) {

    rtcAvailable = false;

    return;
  }

  rtcAvailable = true;

  DateTime now = rtc.now();

  // Recover if RTC lost power or contains invalid year

  if (
    rtc.lostPower() ||
    now.year() < 2020 ||
    now.year() > 2099
  ) {

    rtc.adjust(
      DateTime(F(__DATE__), F(__TIME__))
    );

  }
}

// ==================================================
// SETUP
// ==================================================

void setup() {

  pinMode(BUZZER_PIN, OUTPUT);

  digitalWrite(BUZZER_PIN, HIGH);

  // 12/24 hour select pin (D3): open = 24 h, GND = 12 h

  loadFormat();

  // GPS UART

  Serial.begin(GPS_BAUD);

  // RTC I2C

  Wire.begin();

  // P10 initialization

  dmd.begin();

  dmd.setBrightness(250);

  dmd.clearScreen();

  // Initialize RTC

  initializeRTC();

  if (!rtcAvailable) {

    dmd.selectFont(SystemFont5x7);

    dmd.drawString(
      AREA_LEFT + 14,
      12,
      "RTC ERROR"
    );

    return;
  }

  colonVisible = true;

  lastBlinkMs = millis();

  forceDisplayRefresh();

  // Display RTC time immediately

  showClockNow();
}

// ==================================================
// MAIN LOOP
// ==================================================

void loop() {

  if (!rtcAvailable) return;

  // 12/24 hour switch on D3

  serviceFormatPin();

  // Process GPS continuously

  serviceGPS();

  // Synchronize RTC whenever GPS becomes valid

  synchronizeRTCFromGPS();

  // RTC polling every 100 milliseconds

  static uint32_t lastRtcPollMs = 0;

  if (
    millis() - lastRtcPollMs >= 100
  ) {

    lastRtcPollMs = millis();

    showClockNow();
  }

  // Colon blink: 500 ms ON / 500 ms OFF

  if (
    millis() - lastBlinkMs >= BLINK_INTERVAL
  ) {

    lastBlinkMs = millis();

    colonVisible = !colonVisible;

    drawColons();
  }

  // GPS status dot (top-right): blinks with valid fix, off without

  updateGpsDot();
}