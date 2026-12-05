#include <Arduino.h>
#include <Wire.h>
#include <EEPROM.h>
#include <RTClib.h>
#include <DMD2.h>

// ================================================================
// Arduino UNO + 3 x P10 (ONE ROW, 96 x 16)
//
//   rows 0-3    empty (4 pixel gap above)
//   rows 4-14   365    19-12-2027                     big thick values (11 rows)
//   row  15     empty (1 pixel gap below)
//   left / right edge: 1 empty pixel column each
//
// No headings, no outline. DAYS on the left, TARGET DATE (DD-MM-YYYY) at the
// right edge, 1 pixel gap to each edge.
//
// Only the TARGET DATE is set from the app. DAYS are calculated here from
// the target date and today's date (DS3231), leap years included:
//     days = target date - today
//   * tomorrow -> 1, at 12:00 midnight on the target day -> 0
//   * after the target day it stays 0 (no minus sign), until a new date is set
//   * a target date that is today or in the past is NOT accepted
//   * the app also sends the phone's date + time, so the DS3231 clock is
//     synced every time the target date is set
//   * if the DS3231 is not found, the days calculated by the phone at the
//     moment of setting are shown (they cannot count down at midnight)
//     and the board keeps trying to find the DS3231 every 5 seconds
//
// The days number is centred in the space left of the date, so 1, 2 or 3
// digits always sit in the middle of that space.
//
// UART (9600):  ESP8266 TX0 -> UNO RX (D0), GND -> GND
// DS3231: VCC 5V, GND, SDA -> A4, SCL -> A5
//
// Commands from ESP8266:
//   TGT,YYYY,MM,DD,DAYS            target date (saved in EEPROM); DAYS = days
//                                  worked out by the phone (used only if no DS3231)
//   SET,YYYY,MM,DD                 target date only (also old SET,DAYS,YYYY,MM,DD)
//   NOW,YYYY,MM,DD,HH,MM,SS        set RTC (today's date/time)
// ================================================================

static const bool     NARROW_ONE        = true;   // '1' uses less width in thick mode
static const bool     ALLOW_NEGATIVE    = false;  // false: stays 0 after the target day

static const uint8_t  PANELS_WIDE = 3;
static const uint8_t  PANELS_HIGH = 1;            // ONE row only
static const uint8_t  SCREEN_W    = 96;           // PANELS_WIDE * 32
static const uint32_t LINK_BAUD   = 9600UL;

SPIDMD dmd(PANELS_WIDE, PANELS_HIGH);
RTC_DS3231 rtc;
bool rtcAvailable = false;

// ---------------- layout ----------------
static const uint8_t VALUE_Y = 4;     // 4 empty rows above (rows 0..3)
                                      // values use rows 4..14, row 15 stays empty

// 5x7 font rows stretched to 11 rows (top / bottom bars 2 rows, middle bar 1 row)
static const uint8_t ROW_Y[7] = {0, 2, 3, 5, 6, 8, 9};
static const uint8_t ROW_H[7] = {2, 1, 2, 1, 2, 1, 2};

// horizontal spacing
static const uint8_t EDGE_GAP = 1;    // empty pixels at the left and right edge
static const uint8_t MIN_GAP  = 3;    // smallest gap between DAYS and DATE (thick mode)

static const uint8_t GLYPH_COUNT = 11;
static const char    GLYPH_CHARS[GLYPH_COUNT] = {'0','1','2','3','4','5','6','7','8','9','-'};
static const uint8_t GLYPHS[GLYPH_COUNT][5] PROGMEM = {
  {0x3E,0x51,0x49,0x45,0x3E}, // 0
  {0x00,0x42,0x7F,0x40,0x00}, // 1
  {0x42,0x61,0x51,0x49,0x46}, // 2
  {0x21,0x41,0x45,0x4B,0x31}, // 3
  {0x18,0x14,0x12,0x7F,0x10}, // 4
  {0x27,0x45,0x45,0x45,0x39}, // 5
  {0x3C,0x4A,0x49,0x49,0x30}, // 6
  {0x01,0x71,0x09,0x05,0x03}, // 7
  {0x36,0x49,0x49,0x49,0x36}, // 8
  {0x06,0x49,0x49,0x29,0x1E}, // 9
  {0x08,0x08,0x08,0x08,0x08}  // -  (thick mode uses only the first 4 columns)
};

// pixels from this char's left edge to the next char's left edge
uint8_t advanceOf(char ch, bool bold) {
  if (!bold) return 6;
  if (ch == '-') return 5;                    // 4 px wide + 1 gap
  if (ch == '1' && NARROW_ONE) return 5;      // 4 px wide + 1 gap
  return 7;                                   // 6 px wide + 1 gap
}

int textWidth(const char *t, bool bold) {
  int w = 0;
  while (*t) { w += advanceOf(*t, bold); ++t; }
  return w ? (w - 1) : 0;
}

// tallDash = true : '-' is 2 rows thick (minus sign of DAYS)
// tallDash = false: '-' is 1 row thick  (hyphen in the DATE)
void drawGlyph(int x, char ch, bool bold, bool tallDash) {
  if (bold && NARROW_ONE && ch == '1') x -= 1;   // its first column is empty

  for (uint8_t g = 0; g < GLYPH_COUNT; g++) {
    if (GLYPH_CHARS[g] != ch) continue;

    bool    thick = (bold && ch != '-');          // digits get 2 px strokes
    uint8_t cols  = (bold && ch == '-') ? 4 : 5;  // minus: 4 px in thick mode

    for (uint8_t c = 0; c < cols; c++) {
      uint8_t bits = pgm_read_byte(&GLYPHS[g][c]);
      for (uint8_t r = 0; r < 7; r++) {
        if (!(bits & (1 << r))) continue;
        for (uint8_t k = 0; k < ROW_H[r]; k++) {
          uint8_t y = VALUE_Y + ROW_Y[r] + k;
          dmd.setPixel(x + c, y, GRAPHICS_ON);
          if (ch == '-' && tallDash) dmd.setPixel(x + c, y - 1, GRAPHICS_ON);
          if (thick) dmd.setPixel(x + c + 1, y, GRAPHICS_ON);
        }
      }
    }
    return;
  }
}

void drawText(const char *t, int x, bool bold, bool tallDash) {
  while (*t) {
    drawGlyph(x, *t, bold, tallDash);
    x += advanceOf(*t, bold);
    ++t;
  }
}

// ---------------- stored data ----------------
static const uint32_t EEPROM_MAGIC = 0x54474432UL;   // "TGD2"
struct StoredData {
  uint32_t magic;
  int32_t  baseDays;                 // days worked out by the phone (only used if no DS3231), -1 = unknown
  uint16_t tYear;  uint8_t tMonth;  uint8_t tDay;    // target date
  uint16_t sYear;  uint8_t sMonth;  uint8_t sDay;    // RTC date when it was set
};
StoredData data;
bool dataValid = false;

long lastDays = 0x7FFFFFFFL;

void saveData() {
  data.magic = EEPROM_MAGIC;
  EEPROM.put(0, data);
}

void loadData() {
  EEPROM.get(0, data);
  dataValid = (data.magic == EEPROM_MAGIC &&
               data.tYear >= 2000 && data.tYear <= 2099 &&
               data.tMonth >= 1 && data.tMonth <= 12 &&
               data.tDay >= 1 && data.tDay <= 31 &&
               data.baseDays >= -9999 && data.baseDays <= 32000);
}

// ---------------- days shown ----------------
// days since 1970 for a calendar date (midnight)
long dayNumber(uint16_t y, uint8_t m, uint8_t d) {
  return (long)(DateTime(y, m, d).unixtime() / 86400UL);
}

static const long NO_CLOCK = -32000L;     // "no DS3231 and no phone days" marker

// find the DS3231 (called at start-up, every 5 s while it is missing, and before a command)
void ensureRTC() {
  if (rtcAvailable) return;
  if (!rtc.begin()) return;
  rtcAvailable = true;
  if (rtc.lostPower())
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  lastDays = 0x7FFFFFFFL;                 // redraw with the clock days
}

long currentDays() {
  if (!dataValid) return 0;
  if (!rtcAvailable)                       // no clock: show the days the phone worked out
    return (data.baseDays >= 0) ? data.baseDays : NO_CLOCK;

  DateTime now = rtc.now();
  long today  = dayNumber(now.year(), now.month(), now.day());
  long target = dayNumber(data.tYear, data.tMonth, data.tDay);
  long days   = target - today;           // 0 on the target day
  if (days < 0 && !ALLOW_NEGATIVE) days = 0;
  return days;
}

// ---------------- render ----------------
void renderDisplay(bool force) {
  long days = currentDays();
  if (!force && days == lastDays) return;
  lastDays = days;

  char dbuf[12];
  char tbuf[16];
  if (days == NO_CLOCK) snprintf(dbuf, sizeof(dbuf), "--");
  else                  snprintf(dbuf, sizeof(dbuf), "%ld", days);
  if (dataValid)
    snprintf(tbuf, sizeof(tbuf), "%02u-%02u-%04u",
             (unsigned)data.tDay, (unsigned)data.tMonth, (unsigned)data.tYear);
  else
    snprintf(tbuf, sizeof(tbuf), "--------");

  // thick values if both fit with the edge gaps and the minimum middle gap
  bool bold = (textWidth(dbuf, true) + textWidth(tbuf, true) + MIN_GAP + 2 * EDGE_GAP <= SCREEN_W);

  int dw = textWidth(dbuf, bold);
  int tw = textWidth(tbuf, bold);

  int dateX  = SCREEN_W - EDGE_GAP - tw;         // DATE: 1 px from the right edge
  int fieldW = dateX - MIN_GAP - EDGE_GAP;       // space for DAYS (left edge .. date)
  if (fieldW < dw) fieldW = dw;
  int daysX  = EDGE_GAP + (fieldW - dw) / 2;     // DAYS centred in that space
  if (dateX < daysX + dw) dateX = daysX + dw;    // never overlap

  dmd.clearScreen();
  drawText(dbuf, daysX, bold, true);     // minus sign: 2 rows
  drawText(tbuf, dateX, bold, false);   // date hyphens: 1 row
}

// ---------------- UART ----------------
char rxLine[56];
uint8_t rxLen = 0;

uint8_t parseNums(const char *p, long *out, uint8_t maxN) {
  uint8_t n = 0;
  while (*p && n < maxN) {
    char *e;
    out[n++] = strtol(p, &e, 10);
    if (e == p) return 0;
    p = e;
    if (*p == ',') ++p;
  }
  return n;
}

// store a new target date (only if it is after today) and redraw
void applyTarget(long y, long m, long d, long phoneDays) {
  if (y < 2000 || y > 2099 || m < 1 || m > 12 || d < 1 || d > 31) return;

  ensureRTC();
  if (rtcAvailable) {                                    // target must be after today
    DateTime now = rtc.now();
    if (dayNumber(y, m, d) <= dayNumber(now.year(), now.month(), now.day())) return;
  }

  if (phoneDays < -1 || phoneDays > 32000L) phoneDays = -1;
  data.baseDays = phoneDays;
  data.tYear  = (uint16_t)y;
  data.tMonth = (uint8_t)m;
  data.tDay   = (uint8_t)d;
  if (rtcAvailable) {
    DateTime now = rtc.now();
    data.sYear = now.year(); data.sMonth = now.month(); data.sDay = now.day();
  } else {
    data.sYear = 2000; data.sMonth = 1; data.sDay = 1;
  }
  dataValid = true;
  saveData();
  lastDays = 0x7FFFFFFFL;
  renderDisplay(true);
}

void processCommand(char *line) {
  long v[6];

  if (strncmp(line, "TGT,", 4) == 0) {                   // TGT,YYYY,MM,DD,DAYS
    if (parseNums(line + 4, v, 4) == 4) applyTarget(v[0], v[1], v[2], v[3]);
    return;
  }

  if (strncmp(line, "SET,", 4) == 0) {
    uint8_t n = parseNums(line + 4, v, 4);
    if (n == 3)      applyTarget(v[0], v[1], v[2], -1);        // SET,YYYY,MM,DD
    else if (n == 4) applyTarget(v[1], v[2], v[3], v[0]);      // old: SET,DAYS,YYYY,MM,DD
    return;
  }

  if (strncmp(line, "NOW,", 4) == 0) {
    ensureRTC();
    if (rtcAvailable && parseNums(line + 4, v, 6) == 6 &&
        v[0] >= 2000 && v[0] <= 2099 &&
        v[1] >= 1 && v[1] <= 12 &&
        v[2] >= 1 && v[2] <= 31 &&
        v[3] >= 0 && v[3] <= 23 &&
        v[4] >= 0 && v[4] <= 59 &&
        v[5] >= 0 && v[5] <= 59) {
      rtc.adjust(DateTime(v[0], v[1], v[2], v[3], v[4], v[5]));
      lastDays = 0x7FFFFFFFL;
      renderDisplay(true);
    }
    return;
  }
}

void serviceSerial() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      rxLine[rxLen] = '\0';
      if (rxLen) processCommand(rxLine);
      rxLen = 0;
      continue;
    }
    if (rxLen < sizeof(rxLine) - 1U) rxLine[rxLen++] = c;
    else rxLen = 0;
  }
}

// ---------------- RTC ----------------
void setupRTC() {
  Wire.begin();
  ensureRTC();
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(LINK_BAUD);
  setupRTC();
  loadData();

  dmd.begin();
  dmd.setBrightness(40);
  dmd.clearScreen();

  renderDisplay(true);
}

uint32_t lastCheckMs = 0;
uint8_t  secCount = 0;

void loop() {
  serviceSerial();

  if ((uint32_t)(millis() - lastCheckMs) >= 1000UL) {   // catches midnight rollover
    lastCheckMs = millis();
    if (!rtcAvailable && ++secCount >= 5) { secCount = 0; ensureRTC(); }   // look for the DS3231 again
    renderDisplay(false);
  }
}
