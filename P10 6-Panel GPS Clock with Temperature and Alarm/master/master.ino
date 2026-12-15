/* VERSION 6 - INFRA DIGITECH GPS clock, master IC */
#include <Arduino.h>
#include <Wire.h>
#include <TimeLib.h>
#include <DHT.h>

#define DHTPIN A3     // Digital pin connected to the DHT sensor
#define DHTTYPE DHT22   // DHT 22  (AM2302), AM232
#define GAP 32-9

//#define DHTTYPE DHT21   // DHT 21 (AM2301)


/* =======================
   Serial framing macros
   ======================= */
#define START_BYTE 'Z'
#define END_BYTE   'Y'

/* =======================
   I2C forwarding target
   ======================= */
#define TARGET_I2C_ADDR 0x08

/* =======================
   I2C chunking
   ======================= */
// Keep below Wire buffer (32 bytes on UNO). 24 is safe.
#define I2C_CHUNK 24
#define I2C_STX   0x02
#define I2C_ETX   0x03

/* =======================
   Command buffer
   ======================= */
#define CMD_BUF 256
static char cmdBuffer[CMD_BUF];
static uint8_t cmdIndex = 0;
static bool receiving = false;

/* =======================
   Master sync policy
   ======================= */
static bool g_rtcOk = false;
static bool g_gpsWasSet = false;

static unsigned long g_lastGpsPollMs = 0;
static unsigned long g_lastRtcSyncMs = 0;
static unsigned long g_lastRtcPushMs = 0;

#define GPS_POLL_MS      2000UL
#define RTC_SYNC_MS     60000UL   /* GPS present -> re-align the RTC          */
#define RTC_PUSH_MS     10000UL   /* GPS absent  -> refresh the panel from RTC */

/* Writing register 0x00 of a DS1307/DS3231 also RESETS the chip's internal
   1 Hz divider, so the second we write starts at the instant of the write.
   That is what makes it possible to put the RTC exactly on the GPS second -
   and it is also why the old code was wrong: it wrote a whole-second value
   that was already part-way through, leaving the RTC up to 1 s behind. */
#define RTC_WRITE_LEAD_MS   3UL   /* the I2C write itself takes ~1 ms          */
#define I2C_TX_MS           2UL   /* a short STX..ETX frame on the wire        */
#define RTC_EDGE_TIMEOUT_MS 1200UL
#define RTC_FIRST_SYNC_MS  15000UL /* settle time after GPS lock, before the
                                      first RTC write                        */

/* Reject a nonsense RTC reading (no module fitted, dead battery, never set).
   Without this, a bad RTC would be pushed to the panel every 10 s. */
#define RTC_EPOCH_MIN  1735689600UL   /* 2025-01-01 */
#define RTC_EPOCH_MAX  4102444800UL   /* 2100-01-01 */
static bool rtcEpochSane(time_t t) {
  return ((uint32_t)t >= RTC_EPOCH_MIN && (uint32_t)t <= RTC_EPOCH_MAX);
}

DHT dht(DHTPIN, DHTTYPE);

static void handleSerial();   /* called while we wait on a second boundary */

/* ---------- Helpers ---------- */
static void serialFramePrint(const char* msg) {
  Serial.write(START_BYTE);
  Serial.print(msg);
  Serial.write(END_BYTE);
  Serial.println();
}

static void printAddrHex(uint8_t addr) {
  Serial.print("0x");
  if (addr < 16) Serial.print('0');
  Serial.print(addr, HEX);
}

/* =======================
   TIME + RTC helpers
   ======================= */
static uint8_t bcd2bin(uint8_t v) { return (v & 0x0F) + 10 * (v >> 4); }
static uint8_t bin2bcd(uint8_t v) { return ((v / 10) << 4) | (v % 10); }

/* Read DS1307/DS3231-like RTC @0x68, returns epoch in outEpoch */
static bool rtcReadEpoch(time_t &outEpoch) {
  Wire.beginTransmission(0x68);
  Wire.write((uint8_t)0x00); // seconds register
  if (Wire.endTransmission() != 0) return false;

  uint8_t n = Wire.requestFrom((uint8_t)0x68, (uint8_t)7);
  if (n != 7) return false;

  uint8_t ss = bcd2bin(Wire.read() & 0x7F);
  uint8_t mm = bcd2bin(Wire.read() & 0x7F);
  uint8_t hh = bcd2bin(Wire.read() & 0x3F);
  Wire.read(); // DOW ignore
  uint8_t dd = bcd2bin(Wire.read() & 0x3F);
  uint8_t mo = bcd2bin(Wire.read() & 0x1F);
  uint16_t yy = 2000 + bcd2bin(Wire.read());

  tmElements_t tm;
  tm.Second = ss;
  tm.Minute = mm;
  tm.Hour   = hh;
  tm.Day    = dd;
  tm.Month  = mo;
  tm.Year   = CalendarYrToTm(yy);

  outEpoch = makeTime(tm);
  return true;
}

/* Write epoch to RTC @0x68 */
static bool rtcWriteEpoch(time_t epoch) {
  tmElements_t tm;
  breakTime(epoch, tm);

  uint16_t yyyy = tmYearToCalendar(tm.Year);
  uint8_t yy = (yyyy >= 2000) ? (uint8_t)(yyyy - 2000) : (uint8_t)(yyyy % 100);

  Wire.beginTransmission(0x68);
  Wire.write((uint8_t)0x00);
  Wire.write(bin2bcd((uint8_t)tm.Second));
  Wire.write(bin2bcd((uint8_t)tm.Minute));
  Wire.write(bin2bcd((uint8_t)tm.Hour));   // 24h mode
  Wire.write(bin2bcd((uint8_t)1));         // DOW dummy
  Wire.write(bin2bcd((uint8_t)tm.Day));
  Wire.write(bin2bcd((uint8_t)tm.Month));
  Wire.write(bin2bcd(yy));
  return (Wire.endTransmission() == 0);
}

/* Read only the seconds register - cheap enough to poll for the rollover */
static bool rtcReadSecReg(uint8_t &ss) {
  Wire.beginTransmission(0x68);
  Wire.write((uint8_t)0x00);
  if (Wire.endTransmission() != 0) return false;
  if (Wire.requestFrom((uint8_t)0x68, (uint8_t)1) != 1) return false;
  ss = bcd2bin(Wire.read() & 0x7F);
  return true;
}

/* A DS1307 with a flat backup battery comes up with CH (bit 7 of register 0)
   set - the oscillator is halted, so the seconds register never changes. A
   DS3231 reports the same condition as OSF (bit 7 of register 0x0F). Clear
   both, otherwise the chip sits frozen and every sync fails. */
static bool rtcKickOscillator() {
  bool acted = false;

  Wire.beginTransmission(0x68);
  Wire.write((uint8_t)0x00);
  if (Wire.endTransmission() != 0) return false;
  if (Wire.requestFrom((uint8_t)0x68, (uint8_t)1) != 1) return false;
  const uint8_t sec = Wire.read();
  if (sec & 0x80) {                       // DS1307 clock halt
    Wire.beginTransmission(0x68);
    Wire.write((uint8_t)0x00);
    Wire.write((uint8_t)(sec & 0x7F));
    Wire.endTransmission();
    acted = true;
  }

  Wire.beginTransmission(0x68);           // DS3231 oscillator-stop flag
  Wire.write((uint8_t)0x0F);
  if (Wire.endTransmission() == 0 && Wire.requestFrom((uint8_t)0x68, (uint8_t)1) == 1) {
    const uint8_t st = Wire.read();
    if (st & 0x80) {
      Wire.beginTransmission(0x68);
      Wire.write((uint8_t)0x0F);
      Wire.write((uint8_t)(st & 0x7F));
      Wire.endTransmission();
      acted = true;
    }
  }
  return acted;
}

/* Read the RTC ON its own second boundary.
   A plain rtcReadEpoch() is on average 500 ms stale - it returns the whole
   second without saying how far into it we are - and pushing that to the
   panel dragged the panel backwards by roughly half a second. Waiting for the
   seconds register to tick over gives the boundary instant to ~2 ms.
   Blocks for up to ~1 s, but keeps servicing the serial port while it waits. */
static bool rtcReadAtEdge(time_t &epochOut, uint32_t &edgeMs) {
  uint8_t s0 = 0, s1 = 0;
  if (!rtcReadSecReg(s0)) return false;

  const uint32_t t0 = millis();
  while ((uint32_t)(millis() - t0) < RTC_EDGE_TIMEOUT_MS) {
    handleSerial();
    if (!rtcReadSecReg(s1)) return false;
    if (s1 != s0) {
      edgeMs = millis();
      return rtcReadEpoch(epochOut);
    }
    delay(2);
  }
  return false;
}

/* Read the RTC, preferring the exact boundary but NEVER failing just because
   the chip is not ticking. `phaseKnown` says which we got:
     true  -> epochOut began at edgeMs, good to a couple of ms
     false -> whole second only, i.e. exactly the old v6 behaviour
   A stopped oscillator is kicked so the next attempt can do better. */
static bool rtcReadBest(time_t &epochOut, uint32_t &edgeMs, bool &phaseKnown) {
  if (rtcReadAtEdge(epochOut, edgeMs)) { phaseKnown = true;  return true; }

  phaseKnown = false;
  edgeMs = millis();
  if (rtcKickOscillator()) serialFramePrint("RTC:OSC_KICKED");
  else                     serialFramePrint("RTC:NO_TICK");
  return rtcReadEpoch(epochOut);
}

// Build and send: TCLK,0,0,25,TEMP:xx.x RH:yy.y%
// NOTE: TCLK format on slave: TCLK,showTitle,titleX,titleY,title


/* ---------- I2C scan ---------- */
static void doScan() {
  Serial.write(START_BYTE);
  Serial.print("SCAN:");
  bool first = true;

  uint8_t found = 0;
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    uint8_t err = Wire.endTransmission();
    if (err == 0) {
      if (!first) Serial.print(',');
      printAddrHex(addr);
      first = false;
      found++;
    }
    delay(2);
  }

  if (found == 0) Serial.print("NONE");
  Serial.write(END_BYTE);
  Serial.println();
}

/* ---------- Low-level: send one I2C chunk ---------- */
static uint8_t i2cSendBytes(const uint8_t* data, uint8_t n) {
  Wire.beginTransmission(TARGET_I2C_ADDR);
  Wire.write(data, n);
  return Wire.endTransmission(); // 0=OK, 1=too long, 2/3 NACK, 4 other
}

/* ---------- Forward command to I2C with chunking ---------- */
static void forwardToI2C_Chunked(const char* cmd) {
  if (!cmd || !*cmd) {
    serialFramePrint("FWD:ERR:EMPTY");
    return;
  }

  // 1) Send STX
  {
    uint8_t b = I2C_STX;
    uint8_t err = i2cSendBytes(&b, 1);
    if (err != 0) {
      char out[24];
      snprintf(out, sizeof(out), "FWD:ERR:%u", (unsigned)err);
      serialFramePrint(out);
      return;
    }
  }

  // 2) Send payload in chunks
  const size_t L = strlen(cmd);
  size_t i = 0;
  while (i < L) {
    uint8_t chunk[I2C_CHUNK];
    uint8_t n = 0;

    while (i < L && n < I2C_CHUNK) {
      chunk[n++] = (uint8_t)cmd[i++];
    }

    uint8_t err = i2cSendBytes(chunk, n);
    if (err != 0) {
      char out[24];
      snprintf(out, sizeof(out), "FWD:ERR:%u", (unsigned)err);
      serialFramePrint(out);
      return;
    }
    delay(2);
  }

  // 3) Send ETX
  {
    uint8_t b = I2C_ETX;
    uint8_t err = i2cSendBytes(&b, 1);
    if (err != 0) {
      char out[24];
      snprintf(out, sizeof(out), "FWD:ERR:%u", (unsigned)err);
      serialFramePrint(out);
      return;
    }
  }

  serialFramePrint("FWD:OK");
}

/* =======================
   I2C query (write cmd, then read response)
   Response is expected to be a short ASCII frame: Z....Y
   ======================= */
/* Send one short command as a SINGLE I2C transaction (STX, payload and ETX
   together). The slave's receive interrupt then fires once, at a known
   instant, and it builds its reply there - so the reply is ready before we
   start reading and can no longer be one query out of date.
   tDoneMs = the millis() at which the slave saw the command. */
static bool i2cSendFrame(const char* cmd, uint32_t &tDoneMs) {
  uint8_t buf[32];
  uint8_t n = 0;
  buf[n++] = I2C_STX;
  for (const char* p = cmd; *p && n < 31; ++p) buf[n++] = (uint8_t)*p;
  buf[n++] = I2C_ETX;

  Wire.beginTransmission(TARGET_I2C_ADDR);
  Wire.write(buf, n);
  const uint8_t err = Wire.endTransmission();
  tDoneMs = millis();
  return (err == 0);
}

static bool i2cReadResp(char* out, size_t outMax) {
  if (!out || outMax < 2) return false;
  out[0] = '\0';

  size_t idx = 0;
  Wire.requestFrom((uint8_t)TARGET_I2C_ADDR, (uint8_t)31);
  while (Wire.available() && idx < outMax - 1) {
    char c = (char)Wire.read();
    out[idx++] = c;
    if (c == 'Y') break; // end of framed response
  }
  out[idx] = '\0';
  return (idx > 0);
}

/* The 2 ms matters. On an AVR slave, TWINT stays set from the STOP condition
   until receiveEvent() has finished running, and while it is set the slave
   will NOT acknowledge its own address - so a read issued immediately after
   the write gets a NACK and comes back empty. Waiting lets the slave's
   interrupt finish. It does not affect the phase measurement: GTMS is
   timestamped when the slave saw the command, not when we read the answer. */
#define I2C_REPLY_WAIT_MS 2

static bool i2cQuery(const char* cmd, char* out, size_t outMax, uint16_t readDelayMs = I2C_REPLY_WAIT_MS) {
  uint32_t tDone;
  if (!i2cSendFrame(cmd, tDone)) return false;
  if (readDelayMs) delay(readDelayMs);
  return i2cReadResp(out, outMax);
}

/* ---- Slave time / GPS state commands ---- */
static bool slaveGetTime(time_t &epochOut) {
  char resp[40];
  if (!i2cQuery("GTIM", resp, sizeof(resp))) return false;

  // Expect: ZTIME,<epoch>Y
  if (resp[0] == 'Z') {
    char* p = resp + 1;
    char* y = strrchr(p, 'Y');
    if (y) *y = '\0';

    if (strncmp(p, "TIME,", 5) != 0) return false;
    char* num = p + 5;
    char* end = nullptr;
    unsigned long v = strtoul(num, &end, 10);
    if (end == num || *end != '\0') return false;
    epochOut = (time_t)v;
    return true;
  }
  return false;
}

static bool slaveGetGpsSet1(bool &gpsSetOut) {
  char resp[32];
  if (!i2cQuery("GGPS", resp, sizeof(resp))) return false;

  // Expect: ZGPS,0Y or ZGPS,1Y
  if (resp[0] == 'Z') {
    char* p = resp + 1;
    char* y = strrchr(p, 'Y');
    if (y) *y = '\0';

    if (strncmp(p, "GPS,", 4) != 0) return false;
    gpsSetOut = (p[4] == '1');
    return true;
  }
  return false;
}

/* One dropped reply must not look like "GPS is gone" - that would start the
   RTC pushing over a perfectly good GPS clock. Ask twice before believing it. */
static bool slaveGetGpsSet(bool &gpsSetOut) {
  if (slaveGetGpsSet1(gpsSetOut)) return true;
  delay(3);
  return slaveGetGpsSet1(gpsSetOut);
}

static bool slaveSetTime(time_t epoch) {
  char cmd[40];
  snprintf(cmd, sizeof(cmd), "STIM,%lu", (unsigned long)epoch);

  char resp[24];
  if (!i2cQuery(cmd, resp, sizeof(resp))) return false;
  return (strncmp(resp, "ZOK", 3) == 0);
}

static bool slaveAlarm(uint8_t sec) {
  char cmd[24];
  snprintf(cmd, sizeof(cmd), "ALRM,%u", (unsigned)sec);

  char resp[24];
  if (!i2cQuery(cmd, resp, sizeof(resp))) return false;
  return (strncmp(resp, "ZOK", 3) == 0);
}

/* Panel time WITH sub-second phase: reply is ZTMS,<epoch>,<msIntoSecond>Y.
   refMs = the master millis() that the reading refers to. */
static bool slaveGetTimeMs(time_t &epochOut, uint16_t &msOut, uint32_t &refMs) {
  uint32_t tDone;
  if (!i2cSendFrame("GTMS", tDone)) return false;
  delay(I2C_REPLY_WAIT_MS);

  char resp[40];
  if (!i2cReadResp(resp, sizeof(resp))) return false;

  char* p = resp;
  if (*p == 'Z') p++;
  char* y = strrchr(p, 'Y');
  if (y) *y = '\0';
  if (strncmp(p, "TMS,", 4) != 0) return false;

  char* q = p + 4;
  char* end = nullptr;
  unsigned long e = strtoul(q, &end, 10);
  if (end == q || *end != ',') return false;

  q = end + 1;
  unsigned long ms = strtoul(q, &end, 10);
  if (end == q || *end != '\0') return false;
  if (ms > 999UL) ms = 999UL;

  epochOut = (time_t)e;
  msOut    = (uint16_t)ms;
  refMs    = tDone;
  return true;
}

/* Push RTC time to the panel WITH the phase, so the panel can line its second
   boundary up with the RTC instead of guessing. */
static bool slaveSetTimePhase(time_t epoch, uint32_t edgeMs) {
  unsigned long age = (unsigned long)(millis() - edgeMs) + I2C_TX_MS;
  if (age > 5000UL) age = 5000UL;

  char cmd[32];
  snprintf(cmd, sizeof(cmd), "STMS,%lu,%lu", (unsigned long)epoch, age);

  char resp[24];
  if (!i2cQuery(cmd, resp, sizeof(resp))) return false;
  return (strncmp(resp, "ZOK", 3) == 0);
}

/* Set the RTC from the panel clock, ON the panel's own second boundary.

   THE FIX. The old version read the panel's whole-second epoch and wrote it
   straight away: the value was already 0..999 ms old, and writing it restarts
   the RTC's second at that moment, so the RTC ended up on average half a
   second - sometimes a full second - behind the GPS clock. Now we ask for the
   time AND the millisecond within it, wait for the boundary, and write the
   next second exactly as it starts. */
static bool rtcSetFromSlave() {
  time_t   e   = 0;
  uint16_t ms  = 0;
  uint32_t ref = 0;
  if (!slaveGetTimeMs(e, ms, ref)) return false;
  if (!rtcEpochSane(e)) return false;

  int32_t wait = (int32_t)(1000UL - (uint32_t)ms) - (int32_t)RTC_WRITE_LEAD_MS;
  if (wait < 0) wait = 0;
  while ((int32_t)(millis() - ref) < wait) handleSerial();

  return rtcWriteEpoch(e + 1);   /* the second that begins right now */
}

/* "RTCD" - how far the RTC is from the panel clock, in milliseconds.
   Positive = the panel is ahead of the RTC. Should read within a few ms. */
static void rtcDiag() {
  time_t   e = 0;   uint16_t ms = 0;   uint32_t ref = 0;
  if (!slaveGetTimeMs(e, ms, ref)) { serialFramePrint("RTCD:SLAVE_ERR"); return; }

  time_t   r = 0;   uint32_t edge = 0;
  if (!rtcReadAtEdge(r, edge))     { serialFramePrint("RTCD:RTC_NOT_TICKING"); return; }

  const long d = (long)(int32_t)(e - r) * 1000L + (long)ms + (long)(edge - ref);
  char out[48];
  snprintf(out, sizeof(out), "RTCD,%ld", d);
  serialFramePrint(out);
}

/* ---------- Execute command ---------- */
static void executeCommand(const char* cmd) {
  if (strcmp(cmd, "SCAN") == 0) {
    doScan();
    return;
  }

  // ---- NEW: master-handled commands (not forwarded blindly) ----
  if (strcmp(cmd, "GTIM") == 0) {
    time_t t;
    if (slaveGetTime(t)) {
      char out[48];
      snprintf(out, sizeof(out), "TIME,%lu", (unsigned long)t);
      serialFramePrint(out);
    } else {
      serialFramePrint("TIME:ERR");
    }
    return;
  }

  if (strcmp(cmd, "GGPS") == 0) {
    bool gpsSet = false;
    if (slaveGetGpsSet(gpsSet)) {
      char out[24];
      snprintf(out, sizeof(out), "GPS,%u", gpsSet ? 1 : 0);
      serialFramePrint(out);
    } else {
      serialFramePrint("GPS:ERR");
    }
    return;
  }

  if (strncmp(cmd, "STIM,", 5) == 0) {
    // ZSTIM,<epoch>Y already stripped by serial parser into cmdBuffer
    unsigned long v = strtoul(cmd + 5, nullptr, 10);
    if (slaveSetTime((time_t)v)) serialFramePrint("OK");
    else serialFramePrint("ERR");
    return;
  }

  /* TOFF,<signed ms> - shift the panel clock (and therefore the RTC).
     Positive = show earlier, negative = show later. Kept in the panel's
     EEPROM. The RTC is re-aligned to the new value a few seconds later. */
  if (strncmp(cmd, "TOFF,", 5) == 0) {
    char resp[24];
    if (i2cQuery(cmd, resp, sizeof(resp)) && strncmp(resp, "ZOK", 3) == 0) {
      /* the RTC now holds the OLD phase - rewrite it shortly */
      g_lastRtcSyncMs = millis() - RTC_SYNC_MS + 5000UL;
      serialFramePrint("OK");
    } else {
      serialFramePrint("ERR");
    }
    return;
  }

  if (strcmp(cmd, "GOFF") == 0) {
    char resp[24];
    if (i2cQuery("GOFF", resp, sizeof(resp))) {
      char* q = resp; if (*q == 'Z') q++;
      char* y = strrchr(q, 'Y'); if (y) *y = '\0';
      serialFramePrint(q);
    } else {
      serialFramePrint("OFF:ERR");
    }
    return;
  }

  if (strcmp(cmd, "GDIA") == 0) {
    char resp[40];
    if (i2cQuery("GDIA", resp, sizeof(resp))) {
      char* q = resp; if (*q == 'Z') q++;
      char* y = strrchr(q, 'Y'); if (y) *y = '\0';
      serialFramePrint(q);
    } else {
      serialFramePrint("DIA:ERR");
    }
    return;
  }

  if (strcmp(cmd, "RTCD") == 0) {
    rtcDiag();
    return;
  }

  if (strcmp(cmd, "SRTC") == 0) {
    if (rtcSetFromSlave()) serialFramePrint("OK");
    else serialFramePrint("ERR");
    return;
  }

  if (strncmp(cmd, "ALRM,", 5) == 0) {
    unsigned long v = strtoul(cmd + 5, nullptr, 10);
    if (v > 255) v = 255;
    if (slaveAlarm((uint8_t)v)) serialFramePrint("OK");
    else serialFramePrint("ERR");
    return;
  }

  // Default: forward everything else to slave
  forwardToI2C_Chunked(cmd);
}


/* ---------- Serial framed parser ---------- */
static void handleSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();

    if (c == START_BYTE) {
      receiving = true;
      cmdIndex = 0;
      // no memset needed every time; but OK if you want:
      // memset(cmdBuffer, 0, CMD_BUF);
      continue;
    }

    if (c == END_BYTE && receiving) {
      receiving = false;
      cmdBuffer[cmdIndex] = '\0';
      if (cmdIndex > 0) executeCommand(cmdBuffer);
      cmdIndex = 0;
      continue;
    }

    if (receiving) {
      if (cmdIndex < (CMD_BUF - 1)) {
        cmdBuffer[cmdIndex++] = c;
      }
    }
  }
}

void setup() {
  Serial.begin(9600);
  Wire.begin();
  dht.begin();
  delay(5000);
  serialFramePrint("MASTER:READY");
    // Boot: read RTC on its own second boundary and hand the panel the time
    // together with the phase, so it starts out aligned instead of up to a
    // second late. (GPS may take a while to come up.)
  time_t   rtcT   = 0;
  uint32_t edgeMs = 0;
  bool     phase  = false;
  if (rtcReadBest(rtcT, edgeMs, phase) && rtcEpochSane(rtcT)) {
    g_rtcOk = true;
    if (phase) slaveSetTimePhase(rtcT, edgeMs);
    else       slaveSetTime(rtcT);
    serialFramePrint("BOOT:SLAVE_TIME_FROM_RTC");
  } else {
    serialFramePrint("BOOT:RTC_READ_FAIL");
  }

}

unsigned long previousRefresh;
bool firstSensorRead;
static void sendSensorTCLK(float tempC, float rh) {
  const uint16_t titleX = 2;      // 2 px gap on the left of the temperature line
  const uint16_t titleY = GAP;

  char tbuf[12];
  char hbuf[12];

  // dtostrf(value, width, precision, out)
  // width can be 0 or a small number; use 0 to avoid leading spaces
  dtostrf(tempC, 0, 1, tbuf);  // "30.5"
  dtostrf(rh,    0, 0, hbuf);  // "39"

  // dtostrf can produce leading spaces depending on width; strip them
  while (*tbuf == ' ') memmove(tbuf, tbuf + 1, strlen(tbuf));
  while (*hbuf == ' ') memmove(hbuf, hbuf + 1, strlen(hbuf));

  char cmd[80];
  snprintf(cmd, sizeof(cmd), "TCLK,1,%u,%u,T:%s&c  RH:%s%%",
           (unsigned)titleX, (unsigned)titleY, tbuf, hbuf);

  Serial.println(cmd);
  forwardToI2C_Chunked(cmd);
}

void loop() {
  handleSerial();

  // Background: poll GPS state; once GPS is set, periodically sync RTC from slave time
  unsigned long nowMs = millis();

  if (nowMs - g_lastGpsPollMs >= GPS_POLL_MS) {
    g_lastGpsPollMs = nowMs;

    bool gpsSet = false;
    if (slaveGetGpsSet(gpsSet)) {
      if (gpsSet && !g_gpsWasSet) {
        g_gpsWasSet = true;
        serialFramePrint("GPS:SET");
        /* Do NOT write the RTC yet. The panel has only just locked and still
           has to measure this board's tick rate before millisInSecond() means
           anything; writing now would put a wrong phase into the RTC.
           Give it RTC_FIRST_SYNC_MS to settle. */
        g_lastRtcSyncMs = nowMs - RTC_SYNC_MS + RTC_FIRST_SYNC_MS;
      } else if (!gpsSet) {
        if (g_gpsWasSet) {
          /* GPS just went away - hand the panel the RTC straight away
             instead of waiting out the 10 s push interval. */
          g_lastRtcPushMs = nowMs - RTC_PUSH_MS;
          serialFramePrint("GPS:LOST");
        }
        g_gpsWasSet = false;
      }
    }
  }

  if (g_gpsWasSet && (nowMs - g_lastRtcSyncMs >= RTC_SYNC_MS)) {
    g_lastRtcSyncMs = nowMs;
    if (!rtcSetFromSlave()) {
      serialFramePrint("RTC_SYNC:ERR");
    }
  }

  /* No GPS: keep the panel running from the RTC.
     setup() pushes the RTC once at boot and that push is lost if the panel
     was not ready; this retries for as long as GPS is absent. The panel
     ignores these while GPS is locked, and only lets them nudge it, so they
     cannot disturb the GPS behaviour. */
  if (!g_gpsWasSet && (nowMs - g_lastRtcPushMs >= RTC_PUSH_MS)) {
    time_t   rtcNow = 0;
    uint32_t edgeMs = 0;
    bool     phase  = false;
    if (rtcReadBest(rtcNow, edgeMs, phase) && rtcEpochSane(rtcNow)) {
      g_rtcOk = true;
      if (phase) slaveSetTimePhase(rtcNow, edgeMs);
      else       slaveSetTime(rtcNow);
    } else {
      g_rtcOk = false;
      serialFramePrint("RTC_READ:ERR");
    }
    /* re-armed AFTER the boundary wait, so the wait is not counted twice */
    g_lastRtcPushMs = millis();
  }

  if(millis()-previousRefresh>120000 || (!firstSensorRead && millis()-previousRefresh>5000)){
    previousRefresh = millis();
    // Reading temperature or humidity takes about 250 milliseconds!
    // Sensor readings may also be up to 2 seconds 'old' (its a very slow sensor)
    float h = dht.readHumidity();
    // Read temperature as Celsius (the default)
    float t = dht.readTemperature();

    // Check if any reads failed and exit early (to try again).
    if (isnan(h) || isnan(t) ) {
      Serial.println(F("Failed to read from DHT sensor!"));
    }
    else{
      firstSensorRead = true;
      Serial.print(F("Humidity: "));
      Serial.print(h);
      Serial.print(F("%  Temperature: "));
      Serial.print(t);
      Serial.println(F("°C "));
      sendSensorTCLK(t,h);
    }
  }
}

