/* VERSION 6 - INFRA DIGITECH GPS clock, panel IC
   v6: degree sign = 4 dots (2 x 2), no space between it and the C.
   v5: the app's settings (12/24 h, seconds, AM/PM, font, X/Y) are always
       applied; unusable character positions (all 0) are replaced by centred
       automatic positions; the old clock area is wiped when the layout
       changes. */
/* ===========================
   SINGLE FILE: TinyGPSClock and DMDClock are included below, so this
   panel.ino compiles on its own - no other files needed in the folder.
   PANEL IC - works with the MASTER IC
   ---------------------------
   * Clock HH:MM:SS from GPS (master's DS3231 keeps it when GPS is absent)
   * Temperature / humidity line: sent by the MASTER (DHT22 on master A3)
     as TCLK,1,0,23,T:28.5&c  RH:65%  - this chip has no DHT
   * GPS signal dot: top-right pixel blinks once a second while locked to
     GPS, OFF when there is no GPS signal
   Works with the STOCK DMD2 library: '!' (blank) and '&' (degree sign)
   are drawn by this code, not taken from the font.
   =========================== */
#include <Arduino.h>
#include <SPI.h>
#include <DMD2.h>

/* ==================================================================
   TinyGPSClock.h (inlined - single-file build)
   ================================================================== */
// TinyGPSClock.h
//
// GPS-disciplined clock for the DMD panel.
//
// PROBLEM 1 - seconds jumping/stuttering:
//   The original code called setTime() on EVERY valid $..RMC sentence, which
//   re-latched TimeLib's millisecond reference to the moment that sentence
//   happened to be parsed. That moment jitters by hundreds of ms (the RMC's
//   position inside the 1 Hz NMEA burst moves as the GSV count changes, plus
//   UART overflow drops sentences), so one displayed second could last 0.6 s
//   and the next 1.3 s.
//
// PROBLEM 2 - seconds running slow, then jumping forward several seconds:
//   millis() on this board does NOT advance 1000 per real second. The DMD2
//   display-scan interrupt blocks Timer0, so millis() loses ticks. A clock
//   that assumes 1000 ms/s therefore falls steadily behind GPS and has to be
//   stepped forward every so often (52 -> 58).
//
// SOLUTION:
//   A soft RTC that ticks from millis() but MEASURES how many local
//   milliseconds a real GPS second actually takes (tickMs_), and disciplines
//   both its frequency and its phase against GPS. Phase is corrected by
//   slewing a few ms at a time, so the displayed second always advances
//   0,1,2,... exactly once per REAL second.
//
#ifndef TINY_GPS_CLOCK_H
#define TINY_GPS_CLOCK_H

#include <Arduino.h>
#include <TimeLib.h>

class TinyGPSClock {
public:
  enum State : uint8_t {
    GPS_NOT_CONNECTED = 0,
    GPS_CONNECTED     = 1
  };

  TinyGPSClock();

  void gpsInit(HardwareSerial& gpsSerial, uint32_t baud = 9600);
  void gpsAttach(Stream& gpsStream);

  // Call in loop() as often as possible. Also runs the soft RTC.
  void gpsLoop();

  // Status
  State    gpsState() const;
  bool     gpsIsConnected() const;
  bool     gpsHasFix() const;
  bool     timeWasUpdated() const;
  bool     timeIsSet() const;
  bool     isLocked() const;          // corrected by GPS within the last 10 s
  bool     gpsHasSynced() const;      // GPS has set the clock at least once

  // Time access (monotonic - never repeats or skips a second)
  time_t   nowEpoch() const;
  uint16_t millisInSecond() const;
  /* Both together from ONE millis() reading. Taking them separately can
     straddle a tick and report second N with 0 ms instead of N with 999 ms,
     which would put the RTC a whole second fast. */
  void     nowEpochAndMs(time_t& epochOut, uint16_t& msOut) const;

  // Manual set (I2C "STIM" from the master when there is no GPS)
  /* Time from the master's DS3231/DS1307, delivered over I2C as "STIM".
     Accurate to the second but with no sub-second phase information, so it is
     used to DISCIPLINE the clock, never to slam it:
       - completely ignored while GPS is locked, so it can never disturb the
         GPS behaviour
       - its long-term rate trains tickMs_, so with no GPS at all the clock
         still runs at the correct SPEED, exactly like the GPS clock
       - phase is pulled in gently; only a 3 s+ disagreement forces a step  */
  void     setEpoch(time_t epoch);

  /* Time from the master's RTC WITH sub-second phase, delivered over I2C as
     "STMS,<epoch>,<ageMs>".  `ageMs` is how many REAL milliseconds ago that
     second began, measured on the master (whose millis() is reliable because
     it has no DMD scan interrupt).

     Why this exists: setEpoch() only ever got a whole second, so it could not
     tell 12:00:05.010 from 12:00:05.990.  The RTC therefore appeared to be
     up to a second away from the GPS clock and the phase nudging could never
     remove that error, only average it.  With the boundary instant known this
     disciplines phase to a few milliseconds, so when GPS is unplugged the
     panel keeps showing exactly the time the GPS clock was showing.

     Same protections as setEpoch(): ignored while GPS is locked, slews rather
     than jumps, and only steps on a genuine 2.5 s+ error. */
  void     setEpochPhase(time_t epoch, int32_t ageMs);

  /* Unconditional set - used internally and for a deliberate correction. */
  void     setEpochForced(time_t epoch);

  // Diagnostics
  const char* latestSentence() const;
  uint32_t    lastUpdateMillis() const;
  int32_t     lastSyncErrorMs() const;
  // How many local millis() this board counts per REAL second.
  // 1000 = perfect. Less than 1000 = millis() is losing time (normal here).
  uint16_t    localMsPerSecond() const;
  bool        freqLearned() const;

  // Config
  void setConnectionTimeoutMs(uint32_t ms);  // default 2000 ms

  /* Shift the whole clock, in REAL milliseconds. Signed:
       positive -> display EARLIER (compensates NMEA transmission delay)
       negative -> display LATER  (module timestamps ahead of the second)
     +-2000 ms. The change is applied at once, not slewed in, and the RTC
     inherits it automatically because the RTC is written from this clock.
     Trim it against a phone with the "TOFF" command; no reflash needed. */
  void    setTimeOffsetMs(int16_t ms);
  int16_t timeOffsetMs() const;

  void setNmeaLatencyMs(uint16_t ms);        // kept: same thing, unsigned
  void setTimeLibSync(bool enable);          // mirror into TimeLib, default true

private:
  void processLine_(const char* line);
  void syncTo_(time_t gpsEpoch, uint32_t stampMs);
  void serviceClock_();

  bool parseRMC_(const char* line, uint8_t& hh, uint8_t& mm, uint8_t& ss,
                 uint8_t& day, uint8_t& month, uint16_t& year, bool& validFix);

  static uint8_t hexNibble_(char c);
  static bool    verifyChecksum_(const char* line);
  static bool    parseUInt2_(const char* p, uint8_t& out);
  static bool    parseDate6_(const char* p, uint8_t& day, uint8_t& month, uint16_t& year);
  static bool    parseTime6_(const char* p, uint8_t& hh, uint8_t& mm, uint8_t& ss);

private:
  // ---- discipline tuning (all in LOCAL milliseconds) ----
  static const int32_t  HARD_STEP_MS  = 2500;  // above this, step instead of slew
  static const int32_t  SLEW_SLOW_MS  = 25;    // max phase fix/sync when close
  static const int32_t  SLEW_FAST_MS  = 120;   // max phase fix/sync when far
  static const int32_t  SLEW_BOOT_MS  = 300;   // max phase fix/sync before freq known
  static const int32_t  SLEW_NEAR_MS  = 400;   // "close" threshold
  static const uint16_t TICK_MS_MIN   = 250;   // sanity clamp on measured rate
  static const uint16_t TICK_MS_MAX   = 4000;
  static const uint16_t SPAN_FIRST    = 4;     // seconds between rate estimates
  static const uint16_t SPAN_MAX      = 256;

  /* ---- discipline from the master's RTC (only used when GPS is absent) ---- */
  static const int32_t  COARSE_STEP_S  = 3;    // disagreement that forces a step
  static const int32_t  COARSE_SLEW_MS = 60;   // gentle pull per push
  static const int32_t  COARSE_SPAN_S0 = 30;   // first rate estimate span
  static const int32_t  COARSE_SPAN_S  = 600;  // and the span it grows to
  /* a GPS that has been away this long is treated as a fresh acquisition */
  static const uint32_t GPS_STALE_MS = 60000UL;

  /* used only by setEpochPhase(), where the error is known in milliseconds */
  static const int32_t  COARSE_STEP_MS  = 2500; // ms error that forces a step
  static const int32_t  COARSE_SLEW_FAST= 120;  // max phase fix/push when far
  static const int32_t  COARSE_NEAR_MS  = 400;  // "far" threshold

  Stream*   s_;
  bool      ownsHWBegin_;
  uint32_t  connTimeoutMs_;
  int16_t   offsetMs_;      // signed display trim, real ms
  bool      syncTimeLib_;

  uint32_t  lastCharMs_;
  uint32_t  lastUpdateMs_;
  uint32_t  lineStartMs_;

  bool      hasFix_;
  bool      timeUpdated_;

  // ---- soft RTC ----
  time_t    baseEpoch_;
  uint32_t  baseMs_;
  uint16_t  tickMs_;        // measured local ms per REAL second
  bool      timeSet_;
  bool      pushPending_;
  /* true once GPS has actually set the clock. Until then the time can only
     have come from the master's RTC, and GPS must be allowed to overrule it
     outright - slewing towards GPS from a wrong RTC value took minutes. */
  bool      gpsSynced_;
  int32_t   lastErrMs_;

  // ---- frequency measurement ----
  time_t    refEpoch_;
  uint32_t  refMs_;
  uint16_t  refSpan_;
  bool      haveRef_;
  bool      haveFreq_;

  // ---- rate measurement from the RTC (GPS absent) ----
  time_t    crefEpoch_;
  uint32_t  crefMs_;
  int32_t   crefSpan_;
  bool      cref_;

  static const uint8_t LINE_MAX = 96;
  char      line_[LINE_MAX];
  uint8_t   lineLen_;
};

#endif

#include <TimeLib.h>
#include <Wire.h>
#include <EEPROM.h>

/* ==================================================================
   DMDClock.h (inlined - single-file build)
   ================================================================== */
/* ===========================
   lib: DMDClock.h
   =========================== */
#pragma once
#include <Arduino.h>
#include <DMD2.h>
#include <TimeLib.h>
#include <fonts/SystemFont5x7.h>

/*
  Select ONE big font inside this library by setting DMD_CLOCK_BIG_FONT_ID
  before including DMDClock.h in your sketch:

    #define DMD_CLOCK_BIG_FONT_ID 4
    #include <DMDClock.h>

  Mapping:
    1 -> Arial14
    2 -> Arial_Black_16
    3 -> Droid_Sans_12
    4 -> Droid_Sans_16
    5 -> Droid_Sans_24
    6 -> Droid_Sans_36
*/
#ifndef DMD_CLOCK_BIG_FONT_ID
#define DMD_CLOCK_BIG_FONT_ID 2
#endif

#if   (DMD_CLOCK_BIG_FONT_ID == 1) 
  #include <fonts/Arial14.h>
  #define DMD_CLOCK_BIG_FONT_OBJ Arial14
#elif (DMD_CLOCK_BIG_FONT_ID == 2)
  #include <fonts/Arial_Black_16.h>
  #define DMD_CLOCK_BIG_FONT_OBJ Arial_Black_16
#elif (DMD_CLOCK_BIG_FONT_ID == 3)
  #include <fonts/Droid_Sans_12.h>
  #define DMD_CLOCK_BIG_FONT_OBJ Droid_Sans_12
#elif (DMD_CLOCK_BIG_FONT_ID == 4)
  #include <fonts/Droid_Sans_16.h>
  #define DMD_CLOCK_BIG_FONT_OBJ Droid_Sans_16
#elif (DMD_CLOCK_BIG_FONT_ID == 5)
  #include <fonts/Droid_Sans_24.h>
  #define DMD_CLOCK_BIG_FONT_OBJ Droid_Sans_24
#elif (DMD_CLOCK_BIG_FONT_ID == 6)
  #include <fonts/Droid_Sans_36.h>
  #define DMD_CLOCK_BIG_FONT_OBJ Droid_Sans_36
#else
  #error "Invalid DMD_CLOCK_BIG_FONT_ID. Use 1..6."
#endif

#ifndef CLOCK_COLON_BLINK_MS
#define CLOCK_COLON_BLINK_MS 500
#endif

class DMDClock {
public:
  DMDClock();

  void setTimezone(int8_t tzHours, int8_t tzMinutes);
  void reset();

  void applyFont(SoftDMD& dmd, bool bigFont);

  void showMessage(SoftDMD& dmd, uint16_t x, uint16_t y, const char* msg, bool bigFont);

  // Existing clock draw (unchanged signature)
  void showClock(SoftDMD& dmd,
                 uint16_t x0, uint16_t y0,
                 const uint8_t* xPos,
                 bool showSeconds,
                 bool showAmPm,
                 bool mode24,
                 bool bigFont,
                 bool rewrite);

  /* ===== NEW: per-clock title state + drawing =====
     - title max 5 chars, always small font
     - setTitle config is stored in the lib (per DMDClock instance)
  */
  void setTitle(const char* title5, bool show, uint16_t x, uint16_t y);
  void drawTitle(SoftDMD& dmd, bool rewrite);

  // 12 h mode: true = "04:20:11", false = " 4:20:11"
  void setLeadingZero12(bool on) { leadZero12_ = on; }
  bool leadingZero12() const     { return leadZero12_; }

private:
  char digit_(uint8_t d) { return (char)('0' + (d % 10)); }

  void drawCharClearFirst_(SoftDMD& dmd, uint16_t x, uint16_t y, char c);
  // Draws '!' as a blank 3-px column and '&' as a degree sign, so the clock
  // looks right with the STOCK DMD2 library too (no modified fonts needed).
  void drawGlyph_(SoftDMD& dmd, uint16_t x, uint16_t y, char c);
  uint16_t drawText_(SoftDMD& dmd, uint16_t x, uint16_t y, const char* s);
  uint8_t curFontH_ = 7;
  bool    leadZero12_ = false;

  void getLocalHMS_(uint8_t& hh, uint8_t& mm, uint8_t& ss, bool& pmOut, bool mode24);

private:
  uint8_t prevLen_;
  char prev_[16];
  bool lastBigFont_;
  int16_t tzOffsetMin_;
  static const uint8_t TITLE_MAX = 20;  // max visible chars

  // NEW title fields (per clock instance)
  bool titleShow_;
  uint16_t titleX_;
  uint16_t titleY_;
  char title_[TITLE_MAX+1];       // 5 + NUL

  // For clean redraw/clear of previous title
  bool titlePrevShow_;
  uint16_t titlePrevX_;
  uint16_t titlePrevY_;
  char titlePrev_[TITLE_MAX+1];
};


/* ===== 12-hour leading zero =====
   12 h mode:  0 ->  " 4:20:11"  (hour tens blank, as before)
               1 ->  "04:20:11"  (leading zero shown)
   This is the default used until the option is changed by command:
     send to the master's serial:  ZLZRO,1Y  (zero on)   ZLZRO,0Y  (off)
   The choice is saved in the panel's EEPROM and survives power cuts.
   24 h mode always shows two digits (00..23).                          */
#define LEADING_ZERO_12H_DEFAULT  0

/* ===== GPS signal dot ===== */
#define GPS_DOT_X     95            // top-right pixel of a 96 x 32 panel
#define GPS_DOT_Y     0
#define GPS_DOT_ON_MS 500           // ON for the first half of every second

#define SLAVE_ADDR 0x08
#define I2C_STX 0x02
#define I2C_ETX 0x03

/* 96 is plenty: the longest command (CLK with 10 positions) is ~60 chars.
   192 here, plus a 192-byte copy on the stack in loop(), let the stack run
   into the display memory (stray pixels on the bottom row, or a crash). */
#define CMD_BUF 96
static char cmdBuffer[CMD_BUF];
static volatile uint8_t cmdLen = 0;
static volatile bool cmdReady = false;
static volatile bool inMsg = false;
/* millis() at the instant the command finished arriving. Used so a time push
   can be corrected for however long it waited for loop() to pick it up. */
static volatile uint32_t cmdRxMs = 0;

static void i2cFastAnswer();

#define XPOS_MAX 16
uint8_t XPOS_HHMMSS_FULL[XPOS_MAX] = {0};

SoftDMD dmd(3, 2);

TinyGPSClock gps;
DMDClock clockUi;

/* ===== Defaults, shown from power-on until the app sends a CLK =====
   Before this change nothing was drawn until a CLK command arrived. The ESP
   only sends CLK about 2 minutes after it boots (and never, if no ESP /
   master is connected), so the panel stayed blank.
   Default: HH:MM:SS, 12 h, big font, on a 96 x 32 (3 x 2) panel.
   Character x positions:  H  H  :  M  M  :  S  S                        */
static const uint8_t DEFAULT_XPOS[8] = { 5, 16, 30, 38, 49, 63, 71, 82 };

static uint16_t g_x0 = 0;
static uint16_t g_y0 = 4;
static bool g_showSeconds = true;
static bool g_showAmPm = false;
static bool g_mode24 = false;
static bool g_bigFont = true;

/* ===== Options persistence flags ===== */
static bool g_haveXpos = true;        // always draw (defaults or saved CLK)
static int16_t g_lastTitleY = -1;     // row of the title line currently shown

/* =======================
   Slave response + GPS state + Alarm
   ======================= */
static char g_i2cResp[32] = "ZOKY";   // what master reads on requestFrom()
static volatile bool g_gpsSet = false;

#define ALARM_PIN 2
static bool g_alarmActive = false;
static unsigned long g_alarmOffAtMs = 0;

/* =======================
   Display trim, kept in EEPROM so it survives a power cycle
   -----------------------
   Signed milliseconds. Positive shows the time EARLIER, negative LATER.
   Set it live with  ZTOFF,<ms>Y  - no reflash, and the RTC picks the same
   correction up automatically because the RTC is written from this clock.
   ======================= */
#define TRIM_EE_ADDR  0
#define TRIM_EE_MAGIC 0x5A

static void trimSave(int16_t ms) {
  EEPROM.update(TRIM_EE_ADDR, (uint8_t)TRIM_EE_MAGIC);
  EEPROM.update(TRIM_EE_ADDR + 1, (uint8_t)((uint16_t)ms & 0xFF));
  EEPROM.update(TRIM_EE_ADDR + 2, (uint8_t)(((uint16_t)ms >> 8) & 0xFF));
}

static int16_t trimLoad() {
  if (EEPROM.read(TRIM_EE_ADDR) != (uint8_t)TRIM_EE_MAGIC) return 0;
  uint16_t v = (uint16_t)EEPROM.read(TRIM_EE_ADDR + 1);
  v |= ((uint16_t)EEPROM.read(TRIM_EE_ADDR + 2)) << 8;
  return (int16_t)v;
}

/* =======================
   Last CLK layout, kept in EEPROM so the panel shows the app's layout
   immediately after a power cut instead of waiting for the next CLK.
   EEPROM.update() only writes when a byte changes, so the CLK the ESP
   repeats every 60 s costs no EEPROM wear.
   ======================= */
#define LAYOUT_EE_ADDR  8
#define LAYOUT_EE_MAGIC 0xC5

static void layoutSave() {
  int a = LAYOUT_EE_ADDR;
  EEPROM.update(a++, (uint8_t)LAYOUT_EE_MAGIC);
  EEPROM.update(a++, (uint8_t)(g_x0 & 0xFF));
  EEPROM.update(a++, (uint8_t)(g_x0 >> 8));
  EEPROM.update(a++, (uint8_t)(g_y0 & 0xFF));
  EEPROM.update(a++, (uint8_t)(g_y0 >> 8));
  EEPROM.update(a++, (uint8_t)((g_showSeconds ? 1 : 0) | (g_showAmPm ? 2 : 0) |
                               (g_mode24 ? 4 : 0) | (g_bigFont ? 8 : 0)));
  for (uint8_t i = 0; i < XPOS_MAX; i++) EEPROM.update(a++, XPOS_HHMMSS_FULL[i]);
}

static void layoutLoadRaw();

/* A usable layout has its character positions strictly increasing.
   An ESP app that was never set up sends all zeros, which stacks every
   character at x = 0 - a small tangle in the top-left corner and no clock. */
static bool layoutValid(const uint8_t* xp, uint8_t n) {
  if (n < 5) return false;                   // HH:MM at least
  for (uint8_t i = 1; i < n; i++) {
    if (xp[i] <= xp[i - 1]) return false;
  }
  return xp[n - 1] < 96;                     // inside the 96 px panel
}

static uint8_t layoutCharCount(bool showSeconds, bool showAmPm) {
  uint8_t n = 5;                             // H H : M M
  if (showSeconds) n += 3;                   // : S S
  if (showAmPm)    n += 2;                   // A M
  return n;
}

/* Centred default positions for any format, used when the app's positions
   are unusable (all zeros when never set). Big font = Arial Black 16
   (digits 8-9 px, colon 3 px); AM/PM is drawn in the 5x7 font.
   Small font = 5x7, 6 px per character.                                  */
static void layoutAutoPositions(uint8_t n, bool big, uint8_t* out) {
  memset(out, 0, XPOS_MAX);
  if (!big) {                                   // 5x7: 6 px per char, centred
    const uint8_t w = (uint8_t)(n * 6 - 1);
    const uint8_t x0 = (w < 96) ? (uint8_t)((96 - w) / 2) : 0;
    for (uint8_t i = 0; i < n && i < XPOS_MAX; i++) out[i] = (uint8_t)(x0 + i * 6);
    return;
  }
  static const uint8_t P5[5]   PROGMEM = { 21, 32, 46, 54, 65 };                 // HH:MM
  static const uint8_t P7[7]   PROGMEM = { 13, 24, 38, 46, 57, 70, 76 };         // HH:MM AM
  static const uint8_t P8[8]   PROGMEM = {  5, 16, 30, 38, 49, 63, 71, 82 };     // HH:MM:SS
  static const uint8_t P10[10] PROGMEM = {  3, 13, 25, 31, 41, 53, 59, 69, 81, 87 }; // HH:MM:SS AM
  const uint8_t* src = (n == 5) ? P5 : (n == 7) ? P7 : (n == 10) ? P10 : P8;
  memcpy_P(out, src, n);
}

static void layoutDefaults() {
  g_x0 = 0; g_y0 = 4;
  g_showSeconds = true; g_showAmPm = false; g_mode24 = false; g_bigFont = true;
  memset(XPOS_HHMMSS_FULL, 0, sizeof(XPOS_HHMMSS_FULL));
  memcpy(XPOS_HHMMSS_FULL, DEFAULT_XPOS, sizeof(DEFAULT_XPOS));
}

static void layoutLoad() {
  layoutLoadRaw();
  /* bad positions saved by an earlier firmware -> keep the saved format,
     calculate positions for it */
  const uint8_t need = layoutCharCount(g_showSeconds, g_showAmPm);
  if (!layoutValid(XPOS_HHMMSS_FULL, need))
    layoutAutoPositions(need, g_bigFont, XPOS_HHMMSS_FULL);
}

static void layoutLoadRaw() {
  int a = LAYOUT_EE_ADDR;
  if (EEPROM.read(a++) != (uint8_t)LAYOUT_EE_MAGIC) {
    layoutDefaults();
    return;                                  // nothing saved: use defaults
  }
  g_x0  = EEPROM.read(a++);
  g_x0 |= (uint16_t)EEPROM.read(a++) << 8;
  g_y0  = EEPROM.read(a++);
  g_y0 |= (uint16_t)EEPROM.read(a++) << 8;
  const uint8_t f = EEPROM.read(a++);
  g_showSeconds = f & 1;
  g_showAmPm    = f & 2;
  g_mode24      = f & 4;
  g_bigFont     = f & 8;
  for (uint8_t i = 0; i < XPOS_MAX; i++) XPOS_HHMMSS_FULL[i] = EEPROM.read(a++);
}

/* 12 h leading-zero option, EEPROM address 30 (trim uses 0..2, layout 8..29) */
#define LZ_EE_ADDR   30
#define LZ_EE_MAGIC  0xA0          // stored as MAGIC | value (0 or 1)

static bool lzLoad() {
  const uint8_t v = EEPROM.read(LZ_EE_ADDR);
  if ((v & 0xFE) != LZ_EE_MAGIC) return LEADING_ZERO_12H_DEFAULT != 0;
  return (v & 1) != 0;
}

static void lzSave(bool on) {
  EEPROM.update(LZ_EE_ADDR, (uint8_t)(LZ_EE_MAGIC | (on ? 1 : 0)));
}

static void setResp(const char* s) {
  // keep within 31 bytes + null
  strncpy(g_i2cResp, s, sizeof(g_i2cResp) - 1);
  g_i2cResp[sizeof(g_i2cResp) - 1] = '\0';
}

static void alarmStartSeconds(uint8_t sec) {
  if (sec == 0) {
    digitalWrite(ALARM_PIN, LOW);
    g_alarmActive = false;
    g_alarmOffAtMs = 0;
    return;
  }
  digitalWrite(ALARM_PIN, HIGH);
  g_alarmActive = true;
  g_alarmOffAtMs = millis() + (unsigned long)sec * 1000UL;
}

static inline void i2cResetRx() {
  cmdLen = 0;
  inMsg = false;
  cmdReady = false;
}

/* =======================
   I2C receive (STX..ETX)
   ======================= */
void receiveEvent(int) {
  while (Wire.available()) {
    uint8_t b = (uint8_t)Wire.read();

    if (b == I2C_STX) {
      cmdLen = 0;
      inMsg = true;
      cmdReady = false;
      continue;
    }

    if (b == I2C_ETX) {
      if (inMsg) {
        if (cmdLen < CMD_BUF) cmdBuffer[cmdLen] = '\0';
        cmdRxMs = millis();
        /* Reply NOW, not in loop(). The master writes the command and reads
           the reply ~5 ms later; loop() can take longer than that (DMD
           redraw), so a reply built in loop() was regularly read one query
           too late - the master then wrote a 10 s old time into the RTC. */
        i2cFastAnswer();
        cmdReady = true;
        inMsg = false;
      }
      continue;
    }

    if (!inMsg) continue;

    if (cmdLen < (CMD_BUF - 1)) {
      cmdBuffer[cmdLen++] = (char)b;
    } else {
      i2cResetRx();
    }
  }
}

void requestEvent() {
  // master reads this via Wire.requestFrom()
  Wire.write((const uint8_t*)g_i2cResp, (uint8_t)strlen(g_i2cResp));
}

/* =======================
   Fast replies, built inside the I2C receive interrupt
   -----------------------
   GTMS -> ZTMS,<epoch>,<msIntoSecond>Y   <-- lets the master align the RTC
   GTIM -> ZTIME,<epoch>Y
   GGPS -> ZGPS,<0|1>Y
   set commands are ACKed immediately; loop() does the actual work.
   ======================= */
static void appendULong(char*& p, unsigned long v) {
  ultoa(v, p, 10);
  p += strlen(p);
}

static void i2cFastAnswer() {
  const char* c = (const char*)cmdBuffer;
  if (*c == 'Z') c++;

  if (strncmp(c, "GTMS", 4) == 0) {
    const bool set = gps.timeIsSet();
    time_t   te = 0;
    uint16_t tm = 0;
    if (set) gps.nowEpochAndMs(te, tm);          // one millis() reading
    else     te = now();
    const unsigned long t  = (unsigned long)te;
    const unsigned long ms = (unsigned long)tm;
    char buf[32];
    char* p = buf;
    *p++ = 'Z'; *p++ = 'T'; *p++ = 'M'; *p++ = 'S'; *p++ = ',';
    appendULong(p, t);
    *p++ = ',';
    appendULong(p, ms);
    *p++ = 'Y'; *p = '\0';
    setResp(buf);
    return;
  }

  if (strncmp(c, "GTIM", 4) == 0) {
    const unsigned long t = (unsigned long)(gps.timeIsSet() ? gps.nowEpoch() : now());
    char buf[32];
    char* p = buf;
    *p++ = 'Z'; *p++ = 'T'; *p++ = 'I'; *p++ = 'M'; *p++ = 'E'; *p++ = ',';
    appendULong(p, t);
    *p++ = 'Y'; *p = '\0';
    setResp(buf);
    return;
  }

  /* GDIA - is the GPS actually talking to us, and does it have a fix?
     ZDIA,<nmeaSeen>,<fix>,<timeSet>,<lockedToGps>,<tickMs>Y
     nmeaSeen=0 -> nothing on the UART: wiring, baud or a dead module
     nmeaSeen=1 fix=0 -> the module is fine and still hunting satellites;
                         nothing in the firmware can speed that up */
  if (strncmp(c, "GDIA", 4) == 0) {
    char buf[32];
    char* p = buf;
    *p++ = 'Z'; *p++ = 'D'; *p++ = 'I'; *p++ = 'A'; *p++ = ',';
    *p++ = gps.gpsIsConnected() ? '1' : '0'; *p++ = ',';
    *p++ = gps.gpsHasFix()      ? '1' : '0'; *p++ = ',';
    *p++ = gps.timeIsSet()      ? '1' : '0'; *p++ = ',';
    *p++ = gps.isLocked()       ? '1' : '0'; *p++ = ',';
    appendULong(p, (unsigned long)gps.localMsPerSecond());
    *p++ = 'Y'; *p = '\0';
    setResp(buf);
    return;
  }

  if (strncmp(c, "GOFF", 4) == 0) {
    char buf[24];
    char* p = buf;
    *p++ = 'Z'; *p++ = 'O'; *p++ = 'F'; *p++ = 'F'; *p++ = ',';
    const int16_t v = gps.timeOffsetMs();
    if (v < 0) { *p++ = '-'; appendULong(p, (unsigned long)(-(int32_t)v)); }
    else       {             appendULong(p, (unsigned long)v); }
    *p++ = 'Y'; *p = '\0';
    setResp(buf);
    return;
  }

  if (strncmp(c, "GGPS", 4) == 0) {
    setResp(g_gpsSet ? "ZGPS,1Y" : "ZGPS,0Y");
    return;
  }

  if (strncmp(c, "STIM,", 5) == 0 ||
      strncmp(c, "STMS,", 5) == 0 ||
      strncmp(c, "TOFF,", 5) == 0 ||
      strncmp(c, "LZRO,", 5) == 0 ||
      strncmp(c, "ALRM,", 5) == 0) {
    setResp("ZOKY");
    return;
  }
}

/* =======================
   Helpers
   ======================= */
/* Only removes the leading 'Z'. The trailing 'Y' is removed ONCE in loop()
   before the handlers run. Previously every handler removed a trailing 'Y'
   from the same buffer, so a TCLK title ending in Y ("TODAY") lost letters. */
static void stripZY(char*& s) {
  if (!s) return;
  if (s[0] == 'Z') s++;
}

static uint8_t tokenizeCsv(char* s, char** tok, uint8_t maxTok) {
  uint8_t nTok = 0;
  char* p = s;
  while (p && *p && nTok < maxTok) {
    tok[nTok++] = p;
    char* comma = strchr(p, ',');
    if (!comma) break;
    *comma = '\0';
    p = comma + 1;
  }
  return nTok;
}

static bool parseU16(const char* s, uint16_t& out) {
  if (!s || !*s) return false;
  char* end = nullptr;
  long v = strtol(s, &end, 10);
  if (end == s || *end != '\0') return false;
  if (v < 0 || v > 65535) return false;
  out = (uint16_t)v;
  return true;
}

static bool parseU8(const char* s, uint8_t& out) {
  if (!s || !*s) return false;
  char* end = nullptr;
  long v = strtol(s, &end, 10);
  if (end == s || *end != '\0') return false;
  if (v < 0 || v > 255) return false;
  out = (uint8_t)v;
  return true;
}

static bool parseBool01(const char* s, bool& out) {
  if (!s) return false;
  if (s[0] == '0' && s[1] == '\0') { out = false; return true; }
  if (s[0] == '1' && s[1] == '\0') { out = true;  return true; }
  return false;
}

/* =======================
   New slave commands:
   GTIM         -> respond ZTIME,<epoch>Y
   GGPS         -> respond ZGPS,<0|1>Y
   STIM,<epoch> -> set TimeLib time, respond ZOKY
   ALRM,<sec>   -> start non-blocking alarm, respond ZOKY
   ======================= */

static bool handleGTIM(char* payload) {
  stripZY(payload);
  if (strcmp(payload, "GTIM") != 0) return false;

  time_t t = gps.timeIsSet() ? gps.nowEpoch() : now();
  char out[32];
  snprintf(out, sizeof(out), "ZTIME,%luY", (unsigned long)t);
  setResp(out);
  return true;
}

static bool handleGGPS(char* payload) {
  stripZY(payload);
  if (strcmp(payload, "GGPS") != 0) return false;

  char out[16];
  snprintf(out, sizeof(out), "ZGPS,%uY", g_gpsSet ? 1 : 0);
  setResp(out);
  return true;
}

static bool handleSTIM(char* payload) {
  stripZY(payload);
  if (strncmp(payload, "STIM,", 5) != 0) return false;

  unsigned long v = strtoul(payload + 5, nullptr, 10);
  gps.setEpoch((time_t)v);   // drives the soft RTC (which mirrors into TimeLib)
  setResp("ZOKY");
  return true;
}

/* STMS,<epoch>,<ageMs> - RTC time with the sub-second phase attached.
   `ageMs` is REAL milliseconds since that second began, measured on the
   master. We add however long the command then waited for loop(), converted
   from our (possibly slow) millis() into real milliseconds. */
static bool handleSTMS(char* payload, uint32_t rxMs) {
  stripZY(payload);
  if (strncmp(payload, "STMS,", 5) != 0) return false;

  char* p = payload + 5;
  char* end = nullptr;
  unsigned long e = strtoul(p, &end, 10);
  if (end == p || *end != ',') return false;

  p = end + 1;
  unsigned long age = strtoul(p, &end, 10);
  if (end == p) return false;

  uint16_t tick = gps.localMsPerSecond();
  if (tick == 0) tick = 1000;
  age += ((unsigned long)(millis() - rxMs) * 1000UL) / (unsigned long)tick;
  if (age > 5000UL) age = 5000UL;

  gps.setEpochPhase((time_t)e, (int32_t)age);
  setResp("ZOKY");
  return true;
}

/* TOFF,<signed ms> - shift the displayed time. Takes effect immediately and
   is remembered in EEPROM. */
static bool handleTOFF(char* payload) {
  stripZY(payload);
  if (strncmp(payload, "TOFF,", 5) != 0) return false;

  char* p = payload + 5;
  char* end = nullptr;
  long v = strtol(p, &end, 10);
  if (end == p) return false;
  if (v >  2000) v =  2000;
  if (v < -2000) v = -2000;

  gps.setTimeOffsetMs((int16_t)v);
  trimSave((int16_t)v);
  setResp("ZOKY");
  return true;
}

/* LZRO,<0|1> - 12 h leading zero off / on. Saved in EEPROM, redraws at once. */
static bool handleLZRO(char* payload) {
  stripZY(payload);
  if (strncmp(payload, "LZRO,", 5) != 0) return false;

  const bool on = (payload[5] == '1');
  clockUi.setLeadingZero12(on);
  lzSave(on);
  clockUi.showClock(dmd, g_x0, g_y0, XPOS_HHMMSS_FULL,
                    g_showSeconds, g_showAmPm, g_mode24, g_bigFont,
                    true);
  setResp("ZOKY");
  return true;
}

static bool handleALRM(char* payload) {
  stripZY(payload);
  if (strncmp(payload, "ALRM,", 5) != 0) return false;

  unsigned long v = strtoul(payload + 5, nullptr, 10);
  if (v > 255) v = 255;
  alarmStartSeconds((uint8_t)v);
  setResp("ZOKY");
  return true;
}

/* =======================
   CLK command (unchanged)
   Format:
   CLK,x0,y0,showSeconds,showAmPm,mode24,bigFont,xPosCount,xPos0..xPosN-1
   ======================= */
bool handleCLKCommand(char* payload) {
  if (!payload) return false;
  stripZY(payload);

  if (strncmp(payload, "CLK,", 4) != 0 && strcmp(payload, "CLK") != 0) return false;

  const uint8_t MAX_TOK = (uint8_t)(8 + XPOS_MAX);
  char* tok[MAX_TOK];

  uint8_t nTok = tokenizeCsv(payload, tok, MAX_TOK);
  if (nTok < 8) return false;
  if (strcmp(tok[0], "CLK") != 0) return false;

  uint16_t x0 = 0, y0 = 0;
  bool showSeconds = false, showAmPm = false, mode24 = false, bigFont = false;
  uint8_t xPosCount = 0;

  if (!parseU16(tok[1], x0)) return false;
  if (!parseU16(tok[2], y0)) return false;

  if (!parseBool01(tok[3], showSeconds)) return false;
  if (!parseBool01(tok[4], showAmPm))    return false;
  if (!parseBool01(tok[5], mode24))      return false;
  if (!parseBool01(tok[6], bigFont))     return false;

  if (!parseU8(tok[7], xPosCount)) return false;
  if (xPosCount == 0 || xPosCount > XPOS_MAX) return false;
  if (nTok < (uint8_t)(8 + xPosCount)) return false;

  uint8_t newPos[XPOS_MAX] = {0};
  for (uint8_t i = 0; i < xPosCount; i++) {
    uint8_t v = 0;
    if (!parseU8(tok[8 + i], v)) return false;
    newPos[i] = v;
  }

  /* The format settings (12/24 h, seconds, AM/PM, font, X/Y) are ALWAYS
     applied. Only the character positions are replaced when they are
     unusable - e.g. all zeros from an app whose positions were never set -
     by centred positions calculated for this format. */
  const uint8_t need = layoutCharCount(showSeconds, showAmPm);
  if (xPosCount != need || !layoutValid(newPos, need))
    layoutAutoPositions(need, bigFont, newPos);

  /* layout changing: wipe the old clock area first, otherwise characters
     drawn at the OLD positions stay on the panel */
  {
    const bool changed =
      memcmp(XPOS_HHMMSS_FULL, newPos, sizeof(newPos)) != 0 ||
      x0 != g_x0 || y0 != g_y0 || showSeconds != g_showSeconds ||
      showAmPm != g_showAmPm || bigFont != g_bigFont;
    if (changed) {
      const int16_t top = (int16_t)g_y0, bot = (int16_t)g_y0 + 16;
      dmd.drawFilledBox(0, top < 0 ? 0 : top, dmd.width - 1,
                        bot > 31 ? 31 : bot, GRAPHICS_OFF);
    }
  }
  memcpy(XPOS_HHMMSS_FULL, newPos, sizeof(newPos));

  g_x0 = x0;
  g_y0 = y0;
  g_showSeconds = showSeconds;
  g_showAmPm = showAmPm;
  g_mode24 = mode24;
  g_bigFont = bigFont;
  g_haveXpos = true;

  // positions beyond the ones sent keep no stale values
  for (uint8_t i = xPosCount; i < XPOS_MAX; i++) XPOS_HHMMSS_FULL[i] = 0;

  layoutSave();          // shown again straight after the next power-on

  clockUi.showClock(dmd, g_x0, g_y0, XPOS_HHMMSS_FULL,
                    g_showSeconds, g_showAmPm, g_mode24, g_bigFont,
                    true);
  return true;
}

/* =======================
   NEW: TCLK command (separate title setter)
   Format:
   TCLK,showTitle,titleX,titleY,title
   - title max 5 chars, always small font
   ======================= */
bool handleTCLKCommand(char* payload) {
  if (!payload) return false;
  stripZY(payload);

  if (strncmp(payload, "TCLK,", 5) != 0 && strcmp(payload, "TCLK") != 0) return false;

  /* TCLK,show,x,y,title -> 5 tokens; anything after the 4th comma stays in
     the title. (Was 50 pointers = 100 bytes of stack for no reason.) */
  const uint8_t MAX_TOK = 5;
  char* tok[MAX_TOK];

  uint8_t nTok = tokenizeCsv(payload, tok, MAX_TOK);
  if (nTok < 5) return false;
  if (strcmp(tok[0], "TCLK") != 0) return false;

  bool showTitle = false;
  uint16_t tx = 0, ty = 0;

  if (!parseBool01(tok[1], showTitle)) return false;
  if (!parseU16(tok[2], tx)) return false;
  if (!parseU16(tok[3], ty)) return false;

  /* Clear only the title line (old and new position), not the whole screen.
     clearScreen() here made the entire display blink every time the master
     sent the temperature. */
  const uint8_t TITLE_H = 8;                       // SystemFont5x7 + 1 row
  if (g_lastTitleY >= 0)
    dmd.drawFilledBox(0, g_lastTitleY, dmd.width - 1, g_lastTitleY + TITLE_H - 1, GRAPHICS_OFF);
  dmd.drawFilledBox(0, ty, dmd.width - 1, ty + TITLE_H - 1, GRAPHICS_OFF);

  // did the cleared band cut into the big clock digits?
  const int16_t clkTop = (int16_t)g_y0, clkBot = (int16_t)g_y0 + 15;
  bool hitClock = ((int16_t)ty <= clkBot && (int16_t)ty + TITLE_H - 1 >= clkTop) ||
                  (g_lastTitleY >= 0 && g_lastTitleY <= clkBot &&
                   g_lastTitleY + TITLE_H - 1 >= clkTop);
  g_lastTitleY = (int16_t)ty;

  clockUi.setTitle(tok[4], showTitle, tx, ty);

  if (g_haveXpos) {
    // full rewrite only if the clock digits were touched; otherwise just the title
    clockUi.showClock(dmd, g_x0, g_y0, XPOS_HHMMSS_FULL,
                      g_showSeconds, g_showAmPm, g_mode24, g_bigFont,
                      hitClock);         // also draws the new title
  } else {
    clockUi.drawTitle(dmd, true);
  }

  return true;
}

/* GPS signal dot: blinks in step with the seconds while GPS is locked. */
static void serviceGpsDot() {
  static int8_t shown = -1;
  const int8_t on = (gps.isLocked() && gps.millisInSecond() < GPS_DOT_ON_MS) ? 1 : 0;
  if (on == shown) return;
  dmd.setPixel(GPS_DOT_X, GPS_DOT_Y, on ? GRAPHICS_ON : GRAPHICS_OFF);
  shown = on;
}

void setup() {
  // NOTE: the ATmega328 has ONE hardware UART and the GPS module owns it.
  // Do not Serial.begin()/Serial.print() here - anything printed is sent
  // straight into the GPS module and corrupts NMEA reception.
  gps.gpsInit(Serial, 9600);
  gps.setConnectionTimeoutMs(3000);
  /* Display trim, remembered from the last ZTOFF,<ms>Y command.
     If the seconds sit a fraction late against a phone, send a positive
     value; if they run ahead, send a negative one. */
  gps.setTimeOffsetMs(trimLoad());

  dmd.setBrightness(30);
  dmd.begin();
  dmd.clearScreen();

  clockUi.setTimezone(+5, +30);
  clockUi.applyFont(dmd, false);

  Wire.begin(SLAVE_ADDR);
  Wire.onReceive(receiveEvent);

  Wire.onRequest(requestEvent);


  i2cResetRx();
  pinMode(ALARM_PIN, OUTPUT);
  digitalWrite(ALARM_PIN, LOW);

  // 12 h leading zero: saved choice, else LEADING_ZERO_12H_DEFAULT
  clockUi.setLeadingZero12(lzLoad());

  // Show the clock straight away: last CLK from EEPROM, else the defaults.
  layoutLoad();
  clockUi.showClock(dmd, g_x0, g_y0, XPOS_HHMMSS_FULL,
                    g_showSeconds, g_showAmPm, g_mode24, g_bigFont,
                    true);
}
long tRefresh;
void loop() {
  gps.gpsLoop();
  // ---- GPS-set state ----
  // gpsLoop() runs the soft RTC and mirrors it into TimeLib once per second,
  // so hour()/minute()/second() used by DMDClock tick evenly - no jumping.
  g_gpsSet = gps.gpsIsConnected() && gps.timeIsSet();

  // ---- Non-blocking alarm ----
  if (g_alarmActive && (long)(millis() - g_alarmOffAtMs) >= 0) {
    digitalWrite(ALARM_PIN, LOW);
    g_alarmActive = false;
  }

  // ---- Clock UI ----
  if (g_haveXpos) {
    clockUi.showClock(dmd, g_x0, g_y0, XPOS_HHMMSS_FULL,
                      g_showSeconds, g_showAmPm, g_mode24, g_bigFont,
                      false);
  }

  // ---- GPS signal dot ----
  serviceGpsDot();

  // ---- Command execution ----
  if (cmdReady) {
    noInterrupts();
    cmdReady = false;

    char local[CMD_BUF];
    strncpy(local, (const char*)cmdBuffer, CMD_BUF);
    local[CMD_BUF - 1] = '\0';
    uint32_t rxMs = cmdRxMs;
    interrupts();

    // remove the frame's trailing 'Y' exactly once (see stripZY)
    {
      size_t L = strlen(local);
      if (L && local[L - 1] == 'Y') local[L - 1] = '\0';
    }

    // For display-only commands you used to clear screen; keep it for CLK/TCLK only.
    // dmd.clearScreen();

    // GTIM / GGPS / GTMS were already answered inside receiveEvent(),
    // while the master was still waiting - nothing left to do here.
    const char* q = (local[0] == 'Z') ? (local + 1) : local;
    bool handled = (strncmp(q, "GTIM", 4) == 0 ||
                    strncmp(q, "GGPS", 4) == 0 ||
                    strncmp(q, "GDIA", 4) == 0 ||
                    strncmp(q, "GOFF", 4) == 0 ||
                    strncmp(q, "GTMS", 4) == 0);

    // time/alarm set commands (no screen clear)
    if (!handled) {
      handled |= handleSTMS(local, rxMs);
      handled |= handleSTIM(local);
      handled |= handleTOFF(local);
      handled |= handleALRM(local);
      handled |= handleLZRO(local);
    }

    // existing display commands (clear screen like before)
    if (!handled) {
      
      if (!handleCLKCommand(local)) {
        handled = handleTCLKCommand(local);
      }
      if (!handled) setResp("ZERRY");
      else setResp("ZOKY");
    }
  }
}

/* ==================================================================
   TinyGPSClock implementation
   ================================================================== */
// TinyGPSClock.cpp

TinyGPSClock::TinyGPSClock()
: s_(nullptr),
  ownsHWBegin_(false),
  connTimeoutMs_(2000),
  offsetMs_(0),
  syncTimeLib_(true),
  lastCharMs_(0),
  lastUpdateMs_(0),
  lineStartMs_(0),
  hasFix_(false),
  timeUpdated_(false),
  baseEpoch_(0),
  baseMs_(0),
  tickMs_(1000),
  timeSet_(false),
  pushPending_(false),
  gpsSynced_(false),
  lastErrMs_(0),
  refEpoch_(0),
  refMs_(0),
  refSpan_(SPAN_FIRST),
  haveRef_(false),
  haveFreq_(false),
  crefEpoch_(0),
  crefMs_(0),
  crefSpan_(COARSE_SPAN_S0),
  cref_(false),
  lineLen_(0)
{
  line_[0] = '\0';
}

void TinyGPSClock::gpsInit(HardwareSerial& gpsSerial, uint32_t baud) {
  gpsSerial.begin(baud);
  s_ = &gpsSerial;
  ownsHWBegin_ = true;
  lineLen_ = 0;
}

void TinyGPSClock::gpsAttach(Stream& gpsStream) {
  s_ = &gpsStream;
  ownsHWBegin_ = false;
  lineLen_ = 0;
}

void TinyGPSClock::setConnectionTimeoutMs(uint32_t ms) { connTimeoutMs_ = ms; }

int16_t TinyGPSClock::timeOffsetMs() const { return offsetMs_; }

/* Applied immediately. Slewing a 1000 ms trim in at 25 ms/s would take 40 s
   and look like nothing had happened. */
void TinyGPSClock::setTimeOffsetMs(int16_t ms) {
  if (ms >  2000) ms =  2000;
  if (ms < -2000) ms = -2000;

  const int32_t delta = (int32_t)ms - (int32_t)offsetMs_;   // real ms
  offsetMs_ = ms;
  if (!timeSet_ || delta == 0) return;

  /* real ms -> local ms, then move the base. Earlier base = clock advances. */
  const int32_t deltaLocal = (delta * (int32_t)tickMs_) / 1000L;
  baseMs_ -= (uint32_t)deltaLocal;

  /* Moving the clock BACK pushes baseMs_ past millis(), and nowEpoch() clamps
     a negative age to zero - the display would sit on the same second until
     real time caught up. Borrow whole ticks instead, so the time really does
     step back and keeps ticking evenly. */
  uint8_t guard = 8;
  while ((int32_t)(millis() - baseMs_) < 0 && guard--) {
    baseMs_    -= tickMs_;
    baseEpoch_ -= 1;
  }

  pushPending_ = true;
  serviceClock_();
}

void TinyGPSClock::setNmeaLatencyMs(uint16_t ms) { setTimeOffsetMs((int16_t)ms); }
void TinyGPSClock::setTimeLibSync(bool enable)         { syncTimeLib_ = enable; }

TinyGPSClock::State TinyGPSClock::gpsState() const {
  if (!s_) return GPS_NOT_CONNECTED;
  if ((uint32_t)(millis() - lastCharMs_) <= connTimeoutMs_) return GPS_CONNECTED;
  return GPS_NOT_CONNECTED;
}

bool TinyGPSClock::gpsIsConnected() const { return gpsState() == GPS_CONNECTED; }
bool TinyGPSClock::gpsHasFix() const      { return hasFix_; }
bool TinyGPSClock::timeWasUpdated() const { return timeUpdated_; }
bool TinyGPSClock::timeIsSet() const      { return timeSet_; }

bool TinyGPSClock::gpsHasSynced() const { return gpsSynced_; }

bool TinyGPSClock::isLocked() const {
  return timeSet_ && lastUpdateMs_ != 0 &&
         (uint32_t)(millis() - lastUpdateMs_) < 10000UL;
}

const char* TinyGPSClock::latestSentence() const { return line_; }
uint32_t    TinyGPSClock::lastUpdateMillis() const { return lastUpdateMs_; }
int32_t     TinyGPSClock::lastSyncErrorMs() const  { return lastErrMs_; }
uint16_t    TinyGPSClock::localMsPerSecond() const { return tickMs_; }
bool        TinyGPSClock::freqLearned() const      { return haveFreq_; }

/* =========================================================
   Soft RTC
   ========================================================= */

// One tick = tickMs_ LOCAL milliseconds = one REAL second.
void TinyGPSClock::serviceClock_() {
  if (!timeSet_) return;

  bool rolled = false;
  while ((int32_t)(millis() - baseMs_) >= (int32_t)tickMs_) {
    baseMs_    += tickMs_;
    baseEpoch_ += 1;
    rolled = true;
  }

  if (syncTimeLib_ && (rolled || pushPending_)) {
    setTime(baseEpoch_);     // one call per second, driven by OUR tick
  }
  pushPending_ = false;
}

time_t TinyGPSClock::nowEpoch() const {
  if (!timeSet_) return 0;
  int32_t d = (int32_t)(millis() - baseMs_);
  if (d < 0) d = 0;
  return baseEpoch_ + (time_t)(d / (int32_t)tickMs_);
}

void TinyGPSClock::nowEpochAndMs(time_t& epochOut, uint16_t& msOut) const {
  if (!timeSet_) { epochOut = 0; msOut = 0; return; }
  int32_t d = (int32_t)(millis() - baseMs_);      // ONE reading, both answers
  if (d < 0) d = 0;
  epochOut = baseEpoch_ + (time_t)(d / (int32_t)tickMs_);
  msOut    = (uint16_t)(((d % (int32_t)tickMs_) * 1000L) / (int32_t)tickMs_);
}

uint16_t TinyGPSClock::millisInSecond() const {
  if (!timeSet_) return 0;
  int32_t d = (int32_t)(millis() - baseMs_);
  if (d < 0) d = 0;
  d %= (int32_t)tickMs_;
  return (uint16_t)((d * 1000L) / (int32_t)tickMs_);
}

void TinyGPSClock::setEpochForced(time_t epoch) {
  baseEpoch_   = epoch;
  baseMs_      = millis();
  timeSet_     = true;
  pushPending_ = true;
  lastErrMs_   = 0;
  serviceClock_();
}

/* Coarse time from the master's RTC. See the note in the header.
   NOTE: every path below is skipped while GPS is locked, so with a GPS
   connected this function does nothing at all. */
void TinyGPSClock::setEpoch(time_t epoch) {
  serviceClock_();

  /* Never touch a clock that GPS is currently running. */
  if (timeSet_ && gpsSynced_ && isLocked()) return;

  if (!timeSet_) {                 // nothing yet - take it as our start point
    crefEpoch_ = epoch;
    crefMs_    = millis();
    crefSpan_  = COARSE_SPAN_S0;
    cref_      = true;
    setEpochForced(epoch);
    return;
  }

  if (isLocked()) return;          // GPS has us covered - ignore the RTC

  const uint32_t nowMs = millis();

  /* ---- learn this board's tick rate from the RTC, over a long span, so the
          clock keeps the correct SPEED even if GPS is never connected ---- */
  if (!cref_) {
    crefEpoch_ = epoch;
    crefMs_    = nowMs;
    cref_      = true;
  } else {
    const int32_t dsec = (int32_t)(epoch - crefEpoch_);
    if (dsec >= crefSpan_) {
      const int32_t dms  = (int32_t)(nowMs - crefMs_);
      const int32_t meas = dms / dsec;
      if (meas >= (int32_t)TICK_MS_MIN && meas <= (int32_t)TICK_MS_MAX) {
        if (!haveFreq_) { tickMs_ = (uint16_t)meas; haveFreq_ = true; }
        else            { tickMs_ = (uint16_t)((3L * (int32_t)tickMs_ + meas) / 4L); }
      }
      crefEpoch_ = epoch;
      crefMs_    = nowMs;
      if (crefSpan_ < COARSE_SPAN_S) crefSpan_ *= 4;
      if (crefSpan_ > COARSE_SPAN_S) crefSpan_ = COARSE_SPAN_S;
    } else if (dsec < 0) {         // RTC went backwards - re-arm
      crefEpoch_ = epoch;
      crefMs_    = nowMs;
    }
  }

  /* ---- phase: nudge, do not jump ---- */
  const int32_t diff = (int32_t)(epoch - nowEpoch());
  if (diff >= COARSE_STEP_S || diff <= -COARSE_STEP_S) {
    setEpochForced(epoch);         // genuinely wrong - correct it
  } else if (diff > 0) {
    baseMs_ -= (uint32_t)COARSE_SLEW_MS;   // behind - move forward
    serviceClock_();
  } else if (diff < 0) {
    baseMs_ += (uint32_t)COARSE_SLEW_MS;   // ahead - hold back
  }
}

/* Coarse time from the master's RTC, WITH the sub-second phase.
   `ageMs` = how many REAL milliseconds ago this second began, as measured on
   the master.  See the long note in the header for why this is needed.

   Everything here is skipped while GPS is locked, so with a GPS connected the
   function does nothing at all. */
void TinyGPSClock::setEpochPhase(time_t epoch, int32_t ageMs) {
  serviceClock_();

  /* Never touch a clock that GPS is currently running. */
  if (timeSet_ && gpsSynced_ && isLocked()) return;

  if (ageMs < 0)    ageMs = 0;
  if (ageMs > 5000) ageMs = 5000;

  /* The master measures in REAL milliseconds; our millis() may only advance
     ~550 per real second, so convert before subtracting. */
  const int32_t ageLocal = (int32_t)(((int32_t)ageMs * (int32_t)tickMs_) / 1000L);

  /* T = the value of OUR millis() at the instant this second began. */
  const uint32_t T = millis() - (uint32_t)ageLocal;

  if (!timeSet_) {                 // nothing yet - take it as our start point
    crefEpoch_   = epoch;
    crefMs_      = T;
    crefSpan_    = COARSE_SPAN_S0;
    cref_        = true;
    baseEpoch_   = epoch;
    baseMs_      = T;
    timeSet_     = true;
    pushPending_ = true;
    lastErrMs_   = 0;
    serviceClock_();
    return;
  }

  if (isLocked()) return;          // GPS has us covered - ignore the RTC

  /* ---- learn this board's tick rate from the RTC, over a long span, so the
          clock keeps the correct SPEED even if GPS is never connected ---- */
  if (!cref_) {
    crefEpoch_ = epoch;
    crefMs_    = T;
    cref_      = true;
  } else {
    const int32_t dsec = (int32_t)(epoch - crefEpoch_);
    if (dsec >= crefSpan_) {
      const int32_t dms  = (int32_t)(T - crefMs_);
      const int32_t meas = dms / dsec;
      if (meas >= (int32_t)TICK_MS_MIN && meas <= (int32_t)TICK_MS_MAX) {
        if (!haveFreq_) { tickMs_ = (uint16_t)meas; haveFreq_ = true; }
        else            { tickMs_ = (uint16_t)((3L * (int32_t)tickMs_ + meas) / 4L); }
      }
      crefEpoch_ = epoch;
      crefMs_    = T;
      if (crefSpan_ < COARSE_SPAN_S) crefSpan_ *= 4;
      if (crefSpan_ > COARSE_SPAN_S) crefSpan_ = COARSE_SPAN_S;
    } else if (dsec < 0) {         // RTC went backwards - re-arm
      crefEpoch_ = epoch;
      crefMs_    = T;
    }
  }

  /* ---- phase, now with millisecond resolution (this is the actual fix) ---- */
  const int32_t secErr = (int32_t)(epoch - baseEpoch_);

  if (secErr > 60L || secErr < -60L) {        // way off - step
    baseEpoch_   = epoch;
    baseMs_      = T;
    pushPending_ = true;
    lastErrMs_   = 0;
    serviceClock_();
    return;
  }

  const int32_t phase = (int32_t)(T - baseMs_);          // local ms into our second
  int32_t errMs = secErr * (int32_t)tickMs_ - phase;     // + = we are behind
  lastErrMs_ = errMs;

  if (errMs > COARSE_STEP_MS || errMs < -COARSE_STEP_MS) {
    baseEpoch_   = epoch;                     // genuinely wrong - correct it
    baseMs_      = T;
    pushPending_ = true;
  } else {
    const int32_t cap = (errMs > COARSE_NEAR_MS || errMs < -COARSE_NEAR_MS)
                        ? COARSE_SLEW_FAST : COARSE_SLEW_MS;
    int32_t step = errMs;
    if (step >  cap) step =  cap;
    if (step < -cap) step = -cap;
    baseMs_ -= (uint32_t)step;      // earlier base = clock moves forward
  }

  serviceClock_();
}

void TinyGPSClock::syncTo_(time_t gpsEpoch, uint32_t stampMs) {
  serviceClock_();

  const uint32_t T = (uint32_t)((int32_t)stampMs - (int32_t)offsetMs_);

  /* ---- 1. frequency: how many LOCAL ms does a REAL second take here? ----
     Measured over a growing span so the NMEA arrival jitter averages out.
     This is what makes the clock immune to millis() losing time to the
     DMD scan interrupt. */
  if (!haveRef_) {
    refEpoch_ = gpsEpoch;
    refMs_    = T;
    refSpan_  = SPAN_FIRST;
    haveRef_  = true;
  } else {
    const int32_t dsec = (int32_t)(gpsEpoch - refEpoch_);
    if (dsec >= (int32_t)refSpan_ && dsec > 0) {
      const int32_t dms  = (int32_t)(T - refMs_);
      const int32_t meas = dms / dsec;
      if (meas >= (int32_t)TICK_MS_MIN && meas <= (int32_t)TICK_MS_MAX) {
        if (!haveFreq_) { tickMs_ = (uint16_t)meas; haveFreq_ = true; }
        else            { tickMs_ = (uint16_t)((3L * (int32_t)tickMs_ + meas) / 4L); }
      }
      refEpoch_ = gpsEpoch;
      refMs_    = T;
      if (refSpan_ < SPAN_MAX) refSpan_ = (uint16_t)(refSpan_ * 4);
    }
  }

  /* ---- 2. phase ---- */

  /* GPS IS AUTHORITATIVE ON ACQUISITION.
     If the clock has never been set by GPS - so its time can only have come
     from the master's RTC - or if GPS has been gone long enough that our
     free-run may have drifted, set it outright. Slewing towards GPS from a
     wrong RTC value is capped at a few hundred ms per second and took
     minutes to converge; the display looked like the GPS was not being read
     at all. One clean set on the first good sentence instead. */
  if (!timeSet_ ||
      !gpsSynced_ ||
      (uint32_t)(millis() - lastUpdateMs_) > GPS_STALE_MS) {
    baseEpoch_   = gpsEpoch;
    baseMs_      = T;
    timeSet_     = true;
    gpsSynced_   = true;
    pushPending_ = true;
    lastErrMs_   = 0;
    cref_        = false;      // RTC phase reference is meaningless now
    serviceClock_();
    return;
  }

  const int32_t secErr = (int32_t)(gpsEpoch - baseEpoch_);

  if (secErr > 60L || secErr < -60L) {          // way off - step
    baseEpoch_   = gpsEpoch;
    baseMs_      = T;
    pushPending_ = true;
    lastErrMs_   = 0;
    serviceClock_();
    return;
  }

  const int32_t phase = (int32_t)(T - baseMs_);            // local ms into our second
  int32_t errMs = secErr * (int32_t)tickMs_ - phase;       // + = we are behind
  lastErrMs_ = errMs;

  if (errMs > HARD_STEP_MS || errMs < -HARD_STEP_MS) {
    baseEpoch_   = gpsEpoch;
    baseMs_      = T;
    pushPending_ = true;
  } else {
    int32_t cap;
    if (!haveFreq_)                                   cap = SLEW_BOOT_MS;
    else if (errMs > SLEW_NEAR_MS || errMs < -SLEW_NEAR_MS) cap = SLEW_FAST_MS;
    else                                              cap = SLEW_SLOW_MS;

    int32_t step = errMs;
    if (step >  cap) step =  cap;
    if (step < -cap) step = -cap;
    baseMs_ -= (uint32_t)step;      // earlier base = clock moves forward
  }

  serviceClock_();
}

/* =========================================================
   Serial / NMEA
   ========================================================= */

void TinyGPSClock::gpsLoop() {
  timeUpdated_ = false;

  serviceClock_();
  if (!s_) return;

  while (s_->available() > 0) {
    char c = (char)s_->read();
    lastCharMs_ = millis();

    if (c == '$') {                 // latch arrival for phase alignment
      lineStartMs_ = lastCharMs_;
      lineLen_ = 0;
      line_[lineLen_++] = c;
      line_[lineLen_]   = '\0';
      continue;
    }

    if (c == '\n') {
      if (lineLen_ < LINE_MAX) line_[lineLen_] = '\0';
      else                     line_[LINE_MAX - 1] = '\0';
      if (lineLen_ > 0) processLine_(line_);
      lineLen_ = 0;
      line_[0] = '\0';
      continue;
    }

    if (c == '\r') continue;

    if (lineLen_ < (LINE_MAX - 1)) {
      line_[lineLen_++] = c;
      line_[lineLen_] = '\0';
    } else {
      lineLen_ = 0;
      line_[0] = '\0';
    }
  }

  serviceClock_();
}

void TinyGPSClock::processLine_(const char* line) {
  if (!verifyChecksum_(line)) return;

  const char* p = line;
  if (*p != '$') return;
  if (strlen(p) < 6) return;

  const char* type = p + 3;
  if (!(type[0] == 'R' && type[1] == 'M' && type[2] == 'C')) return;

  uint8_t hh = 0, mm = 0, ss = 0, day = 0, month = 0;
  uint16_t year = 0;
  bool validFix = false;

  if (!parseRMC_(line, hh, mm, ss, day, month, year, validFix)) return;

  hasFix_ = validFix;

  if (validFix && year >= 2000 && month >= 1 && month <= 12 && day >= 1 && day <= 31) {
    tmElements_t tm;
    tm.Second = ss;
    tm.Minute = mm;
    tm.Hour   = hh;
    tm.Day    = day;
    tm.Month  = month;
    tm.Year   = (uint8_t)(year - 1970);
    tm.Wday   = 0;

    syncTo_(makeTime(tm), lineStartMs_);

    lastUpdateMs_ = millis();
    timeUpdated_  = true;
  }
}

bool TinyGPSClock::parseRMC_(const char* line,
                             uint8_t& hh, uint8_t& mm, uint8_t& ss,
                             uint8_t& day, uint8_t& month, uint16_t& year,
                             bool& validFix)
{
  validFix = false;

  const char* p = strchr(line, ',');
  if (!p) return false;

  p++;
  if (!parseTime6_(p, hh, mm, ss)) return false;

  p = strchr(p, ',');
  if (!p) return false;

  p++;
  validFix = (*p == 'A');

  for (uint8_t i = 0; i < 7; i++) {
    p = strchr(p, ',');
    if (!p) return false;
    p++;
  }

  if (!parseDate6_(p, day, month, year)) return false;
  return true;
}

bool TinyGPSClock::verifyChecksum_(const char* line) {
  const char* dollar = strchr(line, '$');
  if (!dollar) return false;
  const char* star = strchr(line, '*');
  if (!star) return false;
  if (star < dollar) return false;

  uint8_t cs = 0;
  for (const char* p = dollar + 1; p < star; p++) cs ^= (uint8_t)(*p);

  if (!star[1] || !star[2]) return false;

  uint8_t hi = hexNibble_(star[1]);
  uint8_t lo = hexNibble_(star[2]);
  if (hi > 0x0F || lo > 0x0F) return false;

  return cs == (uint8_t)((hi << 4) | lo);
}

uint8_t TinyGPSClock::hexNibble_(char c) {
  if (c >= '0' && c <= '9') return (uint8_t)(c - '0');
  if (c >= 'A' && c <= 'F') return (uint8_t)(10 + (c - 'A'));
  if (c >= 'a' && c <= 'f') return (uint8_t)(10 + (c - 'a'));
  return 0xFF;
}

bool TinyGPSClock::parseUInt2_(const char* p, uint8_t& out) {
  if (!p[0] || !p[1]) return false;
  if (p[0] < '0' || p[0] > '9') return false;
  if (p[1] < '0' || p[1] > '9') return false;
  out = (uint8_t)((p[0] - '0') * 10 + (p[1] - '0'));
  return true;
}

bool TinyGPSClock::parseTime6_(const char* p, uint8_t& hh, uint8_t& mm, uint8_t& ss) {
  if (!parseUInt2_(p, hh))     return false;
  if (!parseUInt2_(p + 2, mm)) return false;
  if (!parseUInt2_(p + 4, ss)) return false;
  if (hh > 23 || mm > 59 || ss > 59) return false;
  return true;
}

bool TinyGPSClock::parseDate6_(const char* p, uint8_t& day, uint8_t& month, uint16_t& year) {
  uint8_t yy = 0;
  if (!parseUInt2_(p, day))       return false;
  if (!parseUInt2_(p + 2, month)) return false;
  if (!parseUInt2_(p + 4, yy))    return false;
  year = (uint16_t)(2000 + yy);
  return true;
}

/* ==================================================================
   DMDClock implementation
   ================================================================== */
/* ===========================
   lib: DMDClock.cpp
   =========================== */
#include <string.h>

static inline int16_t _wrapMod1440(int16_t m) {
  while (m < 0) m += 1440;
  while (m >= 1440) m -= 1440;
  return m;
}

DMDClock::DMDClock()
: prevLen_(0),
  lastBigFont_(false),
  tzOffsetMin_(0),
  titleShow_(false),
  titleX_(0),
  titleY_(0),
  titlePrevShow_(false),
  titlePrevX_(0),
  titlePrevY_(0)
{
  memset(prev_, 0, sizeof(prev_));
  memset(title_, 0, sizeof(title_));
  memset(titlePrev_, 0, sizeof(titlePrev_));
}

void DMDClock::setTimezone(int8_t tzHours, int8_t tzMinutes) {
  tzOffsetMin_ = (int16_t)tzHours * 60 + (int16_t)tzMinutes;
}

void DMDClock::reset() {
  prevLen_ = 0;
  memset(prev_, 0, sizeof(prev_));
}

void DMDClock::drawCharClearFirst_(SoftDMD& dmd, uint16_t x, uint16_t y, char c) {
  char s[2] = { ' ', 0 };
  dmd.drawString(x, y, s);
  drawGlyph_(dmd, x, y, c);
}

void DMDClock::drawGlyph_(SoftDMD& dmd, uint16_t x, uint16_t y, char c) {
  if (c == '!') {                         // blank, same as the modified font
    dmd.drawFilledBox(x, y, x + 2, y + curFontH_ - 1, GRAPHICS_OFF);
    return;
  }
  if (c == '&') {                         // degree sign: 4 dots (2 x 2) at the top
    dmd.drawFilledBox(x, y, x + 1, y + curFontH_ - 1, GRAPHICS_OFF);
    dmd.setPixel(x,     y,     GRAPHICS_ON);
    dmd.setPixel(x + 1, y,     GRAPHICS_ON);
    dmd.setPixel(x,     y + 1, GRAPHICS_ON);
    dmd.setPixel(x + 1, y + 1, GRAPHICS_ON);
    return;
  }
  dmd.drawChar(x, y, c);
}

// Draws a string with drawGlyph_, returns the x after the last character.
uint16_t DMDClock::drawText_(SoftDMD& dmd, uint16_t x, uint16_t y, const char* s) {
  for (; *s; ++s) {
    const char c = *s;
    drawGlyph_(dmd, x, y, c);
    if (c == '&') { x += 2; continue; }   // degree: 2 px, NO gap -> "9°C" touching
    uint8_t w;
    if (c == '!') w = 3;
    else          w = (uint8_t)dmd.charWidth(c);
    x += w + 1;
    if (x >= dmd.width) break;
  }
  return x;
}

void DMDClock::applyFont(SoftDMD& dmd, bool bigFont) {
  if (bigFont) { dmd.selectFont(DMD_CLOCK_BIG_FONT_OBJ); curFontH_ = 16; }
  else         { dmd.selectFont(SystemFont5x7);          curFontH_ = 7;  }
}

void DMDClock::showMessage(SoftDMD& dmd, uint16_t x, uint16_t y, const char* msg, bool bigFont) {
  if (bigFont != lastBigFont_) {
    lastBigFont_ = bigFont;
    reset();
    applyFont(dmd, bigFont);
  } else {
    applyFont(dmd, bigFont);
  }
  dmd.drawString(x, y, msg);
}

void DMDClock::getLocalHMS_(uint8_t& hh, uint8_t& mm, uint8_t& ss, bool& pmOut, bool mode24) {
  /* ONE reading. hour(), minute() and second() each call now() separately,
     so a tick landing between them could render 11:59:00 for one frame. */
  const time_t t = now();
  uint8_t uh = (uint8_t)hour(t);
  uint8_t um = (uint8_t)minute(t);
  uint8_t us = (uint8_t)second(t);

  int16_t total = (int16_t)uh * 60 + (int16_t)um;
  total = _wrapMod1440((int16_t)(total + tzOffsetMin_));

  hh = (uint8_t)(total / 60);
  mm = (uint8_t)(total % 60);
  ss = us;

  pmOut = false;
  if (!mode24) {
    pmOut = (hh >= 12);
    uint8_t h12 = hh % 12;
    if (h12 == 0) h12 = 12;
    hh = h12;
  }
}

/* ===== NEW ===== */
void DMDClock::setTitle(const char* title20, bool show, uint16_t x, uint16_t y) {
  titleShow_ = show;
  titleX_ = x;
  titleY_ = y;

  if (!title20) title20 = "";
  strncpy(title_, title20, TITLE_MAX);
  title_[TITLE_MAX] = '\0';
}

void DMDClock::drawTitle(SoftDMD& dmd, bool rewrite) {
  // Clear old title if needed
  bool needClear = false;

  if (rewrite) {
    if (titlePrevShow_) needClear = true;
  } else {
    if (titlePrevShow_ && (
        !titleShow_ ||
        titlePrevX_ != titleX_ ||
        titlePrevY_ != titleY_ ||
        strncmp(titlePrev_, title_, TITLE_MAX) != 0)) {
      needClear = true;
    }
  }

  dmd.selectFont(SystemFont5x7);
  curFontH_ = 7;

  if (needClear) {
    dmd.drawString(titlePrevX_, titlePrevY_, "     "); // 5 spaces
  }

  if (titleShow_) {
    drawText_(dmd, titleX_, titleY_, title_);         // '&' -> degree sign
  }

  // update previous snapshot
  titlePrevShow_ = titleShow_;
  titlePrevX_ = titleX_;
  titlePrevY_ = titleY_;
  strncpy(titlePrev_, title_, TITLE_MAX);
  titlePrev_[TITLE_MAX] = '\0';
}

/* Existing clock draw (unchanged; only adds title drawing call) */
void DMDClock::showClock(SoftDMD& dmd,
                         uint16_t x0, uint16_t y0,
                         const uint8_t* xPos,
                         bool showSeconds,
                         bool showAmPm,
                         bool mode24,
                         bool bigFont,
                         bool rewrite)
{
  // NEW: draw title first (always small font)
  drawTitle(dmd, rewrite);

  if (bigFont != lastBigFont_) {
    lastBigFont_ = bigFont;
    reset();
  }

  char cur[12];
  uint8_t len = 0;

  uint8_t hh = 0, mm = 0, ss = 0;
  bool pm = false;
  getLocalHMS_(hh, mm, ss, pm, mode24);
  if(digit_(hh / 10)=='0' && !mode24 && !leadZero12_){
    cur[len++] = '!';
  }
  else{
    cur[len++] = digit_(hh / 10);
  }
  cur[len++] = digit_(hh % 10);

  const uint8_t blinkIndex = len;
  const bool blinkOn = ((millis() / CLOCK_COLON_BLINK_MS) & 1) == 0;
  cur[len++] = blinkOn ? ':' : '!';

  cur[len++] = digit_(mm / 10);
  cur[len++] = digit_(mm % 10);

  /* the minutes:seconds colon blinks in step with the hours:minutes one */
  uint8_t blinkIndex2 = 255;
  if (showSeconds) {
    blinkIndex2 = len;
    cur[len++] = blinkOn ? ':' : '!';
    cur[len++] = digit_(ss / 10);
    cur[len++] = digit_(ss % 10);
  }

  uint8_t ampmStart = 255;
  if (showAmPm && !mode24) {
    ampmStart = len;
    cur[len++] = pm ? 'P' : 'A';
    cur[len++] = 'M';
  }

  cur[len] = '\0';

  if (prevLen_ != len || rewrite) {
    applyFont(dmd, bigFont);
    for (uint8_t i = 0; i < prevLen_; i++) {
      drawCharClearFirst_(dmd, x0 + xPos[i], y0, ' ');
    }
    prevLen_ = len;
    memset(prev_, 0, sizeof(prev_));
  }

  for (uint8_t i = 0; i < len; i++) {
    if (prev_[i] == cur[i]) continue;

    if (ampmStart != 255 && i >= ampmStart) {
      dmd.selectFont(SystemFont5x7);
      curFontH_ = 7;
    } else {
      applyFont(dmd, bigFont);
    }

    if (i == blinkIndex || i == blinkIndex2) {
      drawGlyph_(dmd, x0 + xPos[i], y0, cur[i]);
    } else {
      drawCharClearFirst_(dmd, x0 + xPos[i], y0, cur[i]);
    }

    prev_[i] = cur[i];
  }
}

