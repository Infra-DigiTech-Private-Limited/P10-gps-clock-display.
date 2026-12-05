/*
  INFRA DIGITECH
  ATmega328P GPS + DS3231 RTC DIGITAL CLOCK  (V2)

  DISPLAY : 3 x 2 P10 panels (96 x 32), clock on 2 panels (64 x 16)
  GPS     : SIM28ML, hardware UART D0/D1
  RTC     : DS3231, SDA=A4, SCL=A5
  BUZZER  : D2

  12 / 24 HOUR FORMAT - two ways, the LAST action wins:
    1) Wi-Fi : ESP-01 GPIO2     -> ATmega D4 (chip pin 6), GND -> GND
               Commands "FMT,12" / "FMT,24", 1200 baud
    2) Manual: switch between D3 (chip pin 5) and GND
               moved to OPEN   -> 12 hour
               moved to CLOSED -> 24 hour
               (only acts when the switch is MOVED, so the app can
                still change the format afterwards)
  The selected format is saved in EEPROM and restored at power-up.

  TIME SOURCE:
    GPS valid    -> RTC is set from GPS (first fix, reconnection,
                    and every 10 min if off by more than 2 s)
    GPS missing  -> clock keeps running from the DS3231 RTC
    The display always shows the RTC, so it never stops.

  12 hour : HH:MM + AM/PM (01:23 AM)
  24 hour : HH:MM centred, no AM/PM
*/

#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <TinyGPSPlus.h>
#include <RTClib.h>
#include <DMD2.h>
#include <SoftwareSerial.h>
#include <EEPROM.h>
#include <fonts/SystemFont5x7.h>

// ================= HARDWARE =================

#define PANELS_WIDE 3
#define PANELS_HIGH 2

#define BUZZER_PIN 2
#define GPS_BAUD 9600

#define DISPLAY_BRIGHTNESS 100
#define DISPLAY_WIDTH 96

#define CLOCK_AREA_W 64
#define CLOCK_AREA_H 16

// Which two panels: CLOCK_LEFT 0 or 32, CLOCK_TOP 0 or 16
#define CLOCK_LEFT 0
#define CLOCK_TOP 0

SPIDMD dmd(PANELS_WIDE, PANELS_HIGH);

// ================= ESP8266 LINK =================
// D4 receives from ESP-01 GPIO2 (Serial1 TX). D5 = unused SoftwareSerial TX.
// 1200 baud: the P10 refresh interrupt garbles bytes at 9600 baud.
// MUST match ESP_BAUD in the ESP-01 code.

#define ESP_RX_PIN 4
#define ESP_TX_PIN 5
#define ESP_BAUD 1200

SoftwareSerial espSerial(ESP_RX_PIN, ESP_TX_PIN);

// ================= MANUAL FORMAT SWITCH =================
// D3 to GND, internal pull-up. Open = 12 hour, closed = 24 hour.

#define FORMAT_SWITCH_PIN 3

const uint16_t SWITCH_DEBOUNCE_MS = 50;

const int EEPROM_FORMAT_ADDR = 0;   // 12 or 24

bool use24h = false;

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

// ================= GEOMETRY =================

const uint8_t DIGIT_W = 10;
const uint8_t DIGIT_H = 14;

const uint8_t FONT_TOP_ROW = 1;
const uint8_t FONT_VISIBLE_H = 12;

const uint8_t TIME_Y = CLOCK_TOP + (CLOCK_AREA_H - DIGIT_H) / 2;

const uint8_t COLON_W = 7;
const uint8_t COLON_SIZE = 3;
const uint8_t COLON_Y1 = 3;
const uint8_t COLON_Y2 = 10;

const uint8_t TIME_W = 4 * DIGIT_W + COLON_W;   // 47 px

const uint8_t AMPM_W = 10;
const uint8_t AMPM_SCALE_Y = 1;
const uint8_t AMPM_H = 7 * AMPM_SCALE_Y;
const uint8_t AMPM_GAP = 3;

const uint8_t X_START_12 =
  CLOCK_LEFT + (CLOCK_AREA_W - (TIME_W + AMPM_GAP + AMPM_W)) / 2;

const uint8_t X_START_24 =
  CLOCK_LEFT + (CLOCK_AREA_W - TIME_W) / 2;

const uint8_t AMPM_X = X_START_12 + TIME_W + AMPM_GAP;
const uint8_t AMPM_Y = TIME_Y + DIGIT_H - AMPM_H;

uint8_t DIGIT_X[4];
uint8_t X_COLON;

void applyLayout() {
  uint8_t x = use24h ? X_START_24 : X_START_12;
  DIGIT_X[0] = x;
  DIGIT_X[1] = x + DIGIT_W;
  X_COLON    = x + 2 * DIGIT_W;
  DIGIT_X[2] = X_COLON + COLON_W;
  DIGIT_X[3] = DIGIT_X[2] + DIGIT_W;
}

// ================= DIGIT FONT =================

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

const uint8_t LETTER_A[7] PROGMEM = {6, 9, 9, 15, 9, 9, 9};
const uint8_t LETTER_P[7] PROGMEM = {14, 9, 9, 14, 8, 8, 8};
const uint8_t LETTER_M[7] PROGMEM = {
  0b10001, 0b11011, 0b10101, 0b10101, 0b10001, 0b10001, 0b10001
};

// ================= DISPLAY STATE =================

uint8_t shownDigit[4] = {255, 255, 255, 255};
uint8_t shownColon = 255;
uint8_t shownPM = 255;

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
      if (old == 255 || now != digitPixel(old, px, py)) {
        dmd.setPixel(x + px, TIME_Y + py, now ? GRAPHICS_ON : GRAPHICS_OFF);
      }
    }
  }
  shownDigit[index] = value;
}

void drawOneColon(uint8_t zoneX, DMDGraphicsMode mode) {
  uint8_t x0 = zoneX + (COLON_W - COLON_SIZE) / 2;
  dmd.drawFilledBox(x0, TIME_Y + COLON_Y1,
                    x0 + COLON_SIZE - 1, TIME_Y + COLON_Y1 + COLON_SIZE - 1, mode);
  dmd.drawFilledBox(x0, TIME_Y + COLON_Y2,
                    x0 + COLON_SIZE - 1, TIME_Y + COLON_Y2 + COLON_SIZE - 1, mode);
}

void drawColons() {
  uint8_t state = colonVisible ? 1 : 0;
  if (state == shownColon) return;
  drawOneColon(X_COLON, colonVisible ? GRAPHICS_ON : GRAPHICS_OFF);
  shownColon = state;
}

void drawLetter(uint8_t x, const uint8_t *glyph, uint8_t width) {
  for (uint8_t row = 0; row < 7; row++) {
    uint8_t bits = pgm_read_byte(&glyph[row]);
    for (uint8_t col = 0; col < width; col++) {
      if (bits & ((1 << (width - 1)) >> col)) {
        dmd.drawFilledBox(x + col, AMPM_Y + row * AMPM_SCALE_Y,
                          x + col, AMPM_Y + row * AMPM_SCALE_Y + AMPM_SCALE_Y - 1,
                          GRAPHICS_ON);
      }
    }
  }
}

void drawAmPm(uint8_t isPM) {
  if (isPM == shownPM) return;
  dmd.drawFilledBox(AMPM_X, AMPM_Y, AMPM_X + AMPM_W - 1, AMPM_Y + AMPM_H - 1,
                    GRAPHICS_OFF);
  drawLetter(AMPM_X, isPM ? LETTER_P : LETTER_A, 4);
  drawLetter(AMPM_X + 5, LETTER_M, 5);
  shownPM = isPM;
}

void renderClock(DateTime now) {
  uint8_t hour24 = now.hour();
  uint8_t mins = now.minute();
  uint8_t secs = now.second();

  if (use24h) {
    updateDigit(0, hour24 / 10);
    updateDigit(1, hour24 % 10);
  } else {
    uint8_t isPM = (hour24 >= 12) ? 1 : 0;
    uint8_t hour12 = hour24 % 12;
    if (hour12 == 0) hour12 = 12;
    updateDigit(0, hour12 / 10);
    updateDigit(1, hour12 % 10);
    drawAmPm(isPM);
  }

  updateDigit(2, mins / 10);
  updateDigit(3, mins % 10);

  if (secs != lastSecond) {
    lastSecond = secs;
    colonVisible = true;
    lastBlinkMs = millis();
  }
  drawColons();
}

void forceDisplayRefresh() {
  for (uint8_t i = 0; i < 4; i++) shownDigit[i] = 255;
  shownColon = 255;
  shownPM = 255;
}

// ================= 12 / 24 HOUR FORMAT =================

void loadFormat() {
  use24h = (EEPROM.read(EEPROM_FORMAT_ADDR) == 24);
  applyLayout();
}

void setFormat(bool want24h) {
  if (want24h == use24h) return;
  use24h = want24h;
  EEPROM.update(EEPROM_FORMAT_ADDR, use24h ? 24 : 12);

  dmd.drawFilledBox(CLOCK_LEFT, CLOCK_TOP,
                    CLOCK_LEFT + CLOCK_AREA_W - 1, CLOCK_TOP + CLOCK_AREA_H - 1,
                    GRAPHICS_OFF);
  applyLayout();
  forceDisplayRefresh();
  colonVisible = true;
  lastBlinkMs = millis();
  if (rtcAvailable) renderClock(rtc.now());
}

// ================= MANUAL SWITCH (D3) =================
// Acts only when the switch position CHANGES (debounced).

bool switchStable = false;     // true = closed (LOW)
bool switchLastRead = false;
uint32_t switchChangedMs = 0;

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
    setFormat(closed);          // closed = 24 hour, open = 12 hour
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
  loadFormat();                // last format from EEPROM

  Wire.begin();

  dmd.begin();
  dmd.setBrightness(DISPLAY_BRIGHTNESS);
  dmd.clearScreen();

  initializeRTC();

  if (!rtcAvailable) {
    dmd.selectFont(SystemFont5x7);
    dmd.drawString(CLOCK_LEFT + 5, CLOCK_TOP + 4, "RTC ERROR");
    return;
  }

  colonVisible = true;
  lastBlinkMs = millis();
  forceDisplayRefresh();
  renderClock(rtc.now());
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
    renderClock(rtc.now());
  }

  if (millis() - lastBlinkMs >= BLINK_INTERVAL) {
    lastBlinkMs = millis();
    colonVisible = !colonVisible;
    drawColons();
  }
}
