/* VERSION 6 - INFRA DIGITECH GPS clock, ESP-01 app (rewritten from the old app)

  Wi-Fi access point : "ESP8266-Clock"   password "12345678"
  Open               : http://192.168.4.1/        (all settings)
                       http://192.168.4.1/user    (alarms only)
                       http://192.168.4.1/status  (plain-text diagnostics)

  Talks to the MASTER chip on the serial port, 9600 baud, frames Z....Y
    sends    ZCLK,x,y,sec,ampm,24h,big,n,p1..pnY   display layout -> panel
             ZLZRO,<0|1>Y                          12 h leading zero -> panel
             ZALRM,<seconds>Y                      buzzer on the panel
             ZGTIMY / ZGGPSY                       ask time / GPS state
    receives ZTIME,<utc epoch>Y   ZGPS,<0|1>Y

  What is different from the old app
    - the time is asked for every 30 s even when GPS has no fix (the master
      answers from GPS or its DS3231). The old app only asked after a GPS
      fix, so without GPS no alarm ever fired.
    - alarms have an ON/OFF switch. Old: every empty slot was 00:00 Sun-Sun
      and rang at midnight on Sundays.
    - alarm duration is a real setting (default 10 s). Old: 0 until the test
      button was pressed, i.e. silent alarms.
    - character positions: 0 = automatic (the panel centres the clock).
      Old: all zeros piled every character on top of each other.
    - 12 h leading zero option (04:20:11 or 4:20:11).
    - the layout is sent 8 s after power-on (old: after 2 minutes) and
      straight away when you press Save.
    - the page shows the clock's time, date and GPS state.
    - first start (or old settings found) -> sensible defaults:
      HH:MM:SS, 12 h, big font, y = 4, positions automatic.

  Needs only cmdparser.h in the same folder (tinycron.h / debug.h are no
  longer used - they can stay in the folder, they are simply not included).
  Board: Generic ESP8266 Module, Flash 1MB. Library: Time (Paul Stoffregen).
*/

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <EEPROM.h>
#include <TimeLib.h>

#include "cmdparser.h"

// ==================================================
// SETTINGS
// ==================================================

#define AP_SSID            "ESP8266-Clock"
#define AP_PASS            "12345678"

#define TZ_OFFSET_SEC      19800UL       // IST = UTC + 5:30

#define TIME_POLL_MS       30000UL       // ask the master for the time
#define TIME_POLL_FAST_MS  5000UL        // ... until the first good answer
#define GPS_POLL_MS        30000UL
#define CLK_REPEAT_MS      60000UL       // re-send the layout (panel reboots)
#define CLK_FIRST_MS       8000UL        // first layout after power-on
                                         // (the master waits 5 s at boot)

#define ALARM_SLOTS        10
#define POS_MAX            10

// ==================================================
// SAVED SETTINGS (EEPROM)
// ==================================================

static const uint32_t CFG_MAGIC = 0xC10C0A5B;   // new layout -> old settings reset

struct AlarmSlot {
  uint8_t enabled;    // 0/1
  uint8_t hour;       // 0..23
  uint8_t minute;     // 0..59
  uint8_t startDOW;   // 0..6  Sun..Sat
  uint8_t endDOW;     // 0..6
};

struct Config {
  uint32_t magic;
  uint8_t  showSeconds;
  uint8_t  mode24h;
  uint8_t  showAmPm;
  uint8_t  bigFont;
  uint8_t  leadZero12;        // 12 h: 04:20 instead of  4:20
  uint8_t  alarmSeconds;      // buzzer time, 1..255
  uint8_t  pos[POS_MAX];      // character x positions, all 0 = automatic
  uint8_t  x;                 // clock offset on the panel
  uint8_t  y;
  AlarmSlot alarms[ALARM_SLOTS];
};

static Config cfg;

static void cfgDefaults() {
  memset(&cfg, 0, sizeof(cfg));
  cfg.magic        = CFG_MAGIC;
  cfg.showSeconds  = 1;
  cfg.mode24h      = 0;
  cfg.showAmPm     = 0;
  cfg.bigFont      = 1;
  cfg.leadZero12   = 0;
  cfg.alarmSeconds = 10;
  cfg.x            = 0;
  cfg.y            = 4;
  for (uint8_t i = 0; i < ALARM_SLOTS; i++) {
    cfg.alarms[i].enabled  = 0;
    cfg.alarms[i].hour     = 7;
    cfg.alarms[i].minute   = 0;
    cfg.alarms[i].startDOW = 1;   // Mon
    cfg.alarms[i].endDOW   = 5;   // Fri
  }
}

static void cfgSave() {
  cfg.magic = CFG_MAGIC;
  EEPROM.put(0, cfg);
  EEPROM.commit();
}

static void cfgLoad() {
  EEPROM.begin(sizeof(Config));
  EEPROM.get(0, cfg);
  if (cfg.magic != CFG_MAGIC) {
    cfgDefaults();
    cfgSave();
  }
  if (cfg.alarmSeconds == 0) cfg.alarmSeconds = 10;
}

// ==================================================
// STATE
// ==================================================

ESP8266WebServer server(80);
CmdParser parser;

static bool     timeValid    = false;   // a good TIME reply has arrived
static bool     gpsFix       = false;
static uint32_t timeReplies  = 0;
static uint32_t lastTimeRxMs = 0;
static uint32_t alarmsFired  = 0;

static uint8_t posCount() {
  uint8_t n = 5;                         // H H : M M
  if (cfg.showSeconds) n += 3;           // : S S
  if (cfg.showAmPm)    n += 2;           // A M
  return n;
}

// ==================================================
// MESSAGES TO THE MASTER
// ==================================================

static void sendClock() {
  char buf[96];
  const uint8_t n = posCount();
  int len = snprintf(buf, sizeof(buf), "CLK,%u,%u,%u,%u,%u,%u,%u",
                     (unsigned)cfg.x, (unsigned)cfg.y,
                     (unsigned)cfg.showSeconds, (unsigned)cfg.showAmPm,
                     (unsigned)cfg.mode24h, (unsigned)cfg.bigFont,
                     (unsigned)n);
  for (uint8_t i = 0; i < n && len > 0 && len < (int)sizeof(buf) - 5; i++) {
    len += snprintf(buf + len, sizeof(buf) - len, ",%u", (unsigned)cfg.pos[i]);
  }
  parser.sendCommand(buf);
  delay(150);                            // let the master forward it

  snprintf(buf, sizeof(buf), "LZRO,%u", (unsigned)(cfg.leadZero12 ? 1 : 0));
  parser.sendCommand(buf);
  delay(50);
}

static void sendAlarm(uint8_t seconds) {
  if (seconds == 0) seconds = 10;
  char buf[16];
  snprintf(buf, sizeof(buf), "ALRM,%u", (unsigned)seconds);
  parser.sendCommand(buf);
}

// ==================================================
// REPLIES FROM THE MASTER
// ==================================================

void cmdTIME(int argc, char** argv) {             // TIME,<utc epoch>
  if (argc < 2) return;
  unsigned long utc = strtoul(argv[1], nullptr, 10);
  if (utc < 1704067200UL) return;                 // before 2024: not set yet
  setTime((time_t)(utc + TZ_OFFSET_SEC));
  timeValid = true;
  timeReplies++;
  lastTimeRxMs = millis();
}

void cmdGPS(int argc, char** argv) {              // GPS,<0|1>
  if (argc < 2) return;
  gpsFix = (argv[1][0] == '1');
}

// ==================================================
// ALARMS (checked once a minute, each slot fires once per day)
// ==================================================

static uint32_t lastFiredDay[ALARM_SLOTS] = { 0 };
static int16_t  lastCheckedMinute = -1;

static bool dowInRange(uint8_t d, uint8_t a, uint8_t b) {
  if (a > 6 || b > 6) return false;
  return (a <= b) ? (d >= a && d <= b) : (d >= a || d <= b);   // wrap Fri..Mon
}

static void serviceAlarms() {
  if (!timeValid || year() < 2024) return;

  const int16_t m = (int16_t)(hour() * 60 + minute());
  if (m == lastCheckedMinute) return;
  lastCheckedMinute = m;

  const uint8_t  dow0  = (uint8_t)(weekday() - 1);             // 0..6 Sun..Sat
  const uint32_t today = (uint32_t)year() * 10000UL + month() * 100UL + day();

  for (uint8_t i = 0; i < ALARM_SLOTS; i++) {
    const AlarmSlot& a = cfg.alarms[i];
    if (!a.enabled) continue;
    if (a.hour != hour() || a.minute != minute()) continue;
    if (!dowInRange(dow0, a.startDOW, a.endDOW)) continue;
    if (lastFiredDay[i] == today) continue;
    lastFiredDay[i] = today;
    sendAlarm(cfg.alarmSeconds);
    alarmsFired++;
  }
}

// ==================================================
// WEB PAGES
// ==================================================

static const char* DOW_NAMES[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

static String two(int v) {
  String s;
  if (v < 10) s += '0';
  s += v;
  return s;
}

static void pageHead(String& p, const char* title) {
  p += F("<!doctype html><html><head><meta charset='utf-8'/>"
         "<meta name='viewport' content='width=device-width,initial-scale=1'/>"
         "<title>");
  p += title;
  p += F("</title><style>"
         "body{font-family:system-ui,Arial,sans-serif;margin:16px;max-width:820px;color:#111}"
         ".card{border:1px solid #ddd;border-radius:12px;padding:14px;margin:12px 0}"
         ".row{display:flex;gap:12px;flex-wrap:wrap;align-items:center}"
         "label{display:flex;gap:6px;align-items:center}"
         "input[type=number],input[type=time],select{padding:7px;border:1px solid #ccc;border-radius:8px}"
         "input[type=number]{width:70px}"
         "button{padding:9px 14px;border:0;border-radius:10px;cursor:pointer;background:#111;color:#fff}"
         "button.g{background:#e8e8e8;color:#111}"
         ".hint{color:#666;font-size:13px}"
         ".big{font-size:28px;font-weight:600;letter-spacing:1px}"
         ".ok{color:#0a7a2f}.bad{color:#b00020}"
         ".slot{border-top:1px dashed #ddd;padding:10px 0}"
         "a{color:#1a5fd0}"
         "</style></head><body>");
}

static void statusCard(String& p) {
  p += F("<div class='card'><div class='row' style='justify-content:space-between'><div>");
  if (timeValid) {
    p += F("<div class='big'>");
    p += two(hour()); p += ':'; p += two(minute()); p += ':'; p += two(second());
    p += F("</div><div class='hint'>");
    p += DOW_NAMES[weekday() - 1]; p += ' ';
    p += two(day()); p += '-'; p += two(month()); p += '-'; p += year();
    p += F("</div>");
  } else {
    p += F("<div class='big bad'>--:--:--</div>"
           "<div class='hint'>No time from the clock yet (check the ESP - master wiring)</div>");
  }
  p += F("</div><div>GPS: ");
  p += gpsFix ? F("<b class='ok'>fix</b>") : F("<b class='bad'>no fix</b> (time from RTC)");
  p += F("</div></div></div>");
}

static void alarmCard(String& p, const char* backTo) {
  p += F("<form class='card' method='POST' action='/save_alarms'>"
         "<h3 style='margin:0 0 8px 0'>Alarms</h3>"
         "<div class='row'><label>Buzzer time <input type='number' name='dur' min='1' max='255' value='");
  p += cfg.alarmSeconds;
  p += F("'> s</label>"
         "<button class='g' type='button' onclick=\"fetch('/test').then(r=>r.text()).then(t=>alert(t))\">Test buzzer</button>"
         "</div>");

  for (uint8_t i = 0; i < ALARM_SLOTS; i++) {
    const AlarmSlot& a = cfg.alarms[i];
    p += F("<div class='slot row'><b style='width:58px'>Alarm ");
    p += (i + 1);
    p += F("</b><label><input type='checkbox' name='en");
    p += i;
    p += '\'';
    if (a.enabled) p += F(" checked");
    p += F("> ON</label><input type='time' name='t");
    p += i;
    p += F("' value='");
    p += two(a.hour); p += ':'; p += two(a.minute);
    p += F("'><span class='hint'>from</span><select name='s");
    p += i;
    p += F("'>");
    for (uint8_t d = 0; d < 7; d++) {
      p += F("<option value='"); p += d; p += '\'';
      if (d == a.startDOW) p += F(" selected");
      p += '>'; p += DOW_NAMES[d]; p += F("</option>");
    }
    p += F("</select><span class='hint'>to</span><select name='e");
    p += i;
    p += F("'>");
    for (uint8_t d = 0; d < 7; d++) {
      p += F("<option value='"); p += d; p += '\'';
      if (d == a.endDOW) p += F(" selected");
      p += '>'; p += DOW_NAMES[d]; p += F("</option>");
    }
    p += F("</select></div>");
  }
  p += F("<input type='hidden' name='back' value='");
  p += backTo;
  p += F("'><div style='height:8px'></div><button type='submit'>Save alarms</button></form>");
}

static void handleRoot() {
  String p;
  p.reserve(9000);
  pageHead(p, "Clock settings");
  p += F("<h2>Clock settings</h2>");
  statusCard(p);

  // ---- display ----
  p += F("<form class='card' method='POST' action='/save_display'>"
         "<h3 style='margin:0 0 8px 0'>Display</h3><div class='row'>");
  p += F("<label><input type='checkbox' name='sec' onchange='rp()'");
  if (cfg.showSeconds) p += F(" checked");
  p += F("> Seconds</label><label><input type='checkbox' name='h24'");
  if (cfg.mode24h) p += F(" checked");
  p += F("> 24 hour</label><label><input type='checkbox' name='ampm' onchange='rp()'");
  if (cfg.showAmPm) p += F(" checked");
  p += F("> AM/PM</label><label><input type='checkbox' name='big'");
  if (cfg.bigFont) p += F(" checked");
  p += F("> Big font</label><label><input type='checkbox' name='lz'");
  if (cfg.leadZero12) p += F(" checked");
  p += F("> Leading zero in 12 h (04:20)</label></div>");

  p += F("<div class='row' style='margin-top:10px'>"
         "<label>X <input type='number' name='x' min='0' max='95' value='");
  p += cfg.x;
  p += F("'></label><label>Y <input type='number' name='y' min='0' max='31' value='");
  p += cfg.y;
  p += F("'></label><span class='hint'>Y 4 = clock on the top half, temperature below</span></div>");

  p += F("<h4 style='margin:14px 0 6px 0'>Character positions</h4>"
         "<div class='hint'>Leave all at 0 for automatic (centred). Own positions must increase "
         "left to right, e.g. HH:MM:SS = 5 16 30 38 49 63 71 82</div>"
         "<div class='row' id='pos' style='margin-top:8px'></div>"
         "<div style='height:10px'></div>"
         "<button type='submit'>Save display</button> "
         "<button class='g' type='button' onclick='auto0()'>Automatic positions</button>"
         "</form>");

  alarmCard(p, "/");

  p += F("<div class='hint'><a href='/user'>Alarms only page</a> &middot; "
         "<a href='/status'>Status</a></div>");

  // ---- script: show the right number of position boxes ----
  p += F("<script>const P=[");
  for (uint8_t i = 0; i < POS_MAX; i++) { if (i) p += ','; p += cfg.pos[i]; }
  p += F("];"
         "const L=['H','H',':','M','M',':','S','S','A','M'];"
         "function rp(){const f=document.forms[0];let idx=[0,1,2,3,4];"
         "if(f.sec.checked)idx.push(5,6,7);if(f.ampm.checked)idx.push(8,9);"
         "let h='';idx.forEach((k,i)=>{h+=`<label>${i+1} (${L[k]}) <input type='number' name='p${i}' min='0' max='95' value='${P[i]||0}'></label>`});"
         "document.getElementById('pos').innerHTML=h;}"
         "function auto0(){document.querySelectorAll('#pos input').forEach(e=>e.value=0);}"
         "rp();</script></body></html>");

  server.send(200, "text/html; charset=utf-8", p);
}

static void handleUser() {
  String p;
  p.reserve(6000);
  pageHead(p, "Alarms");
  p += F("<h2>Alarms</h2>");
  statusCard(p);
  alarmCard(p, "/user");
  p += F("<div class='hint'><a href='/'>All settings</a></div></body></html>");
  server.send(200, "text/html; charset=utf-8", p);
}

static int argInt(const String& name, int lo, int hi, int dflt) {
  if (!server.hasArg(name)) return dflt;
  long v = server.arg(name).toInt();
  if (v < lo) v = lo;
  if (v > hi) v = hi;
  return (int)v;
}

static void redirect(const String& to) {
  server.sendHeader("Location", to, true);
  server.send(303, "text/plain", "Saved");
}

static void handleSaveDisplay() {
  cfg.showSeconds = server.hasArg("sec")  ? 1 : 0;
  cfg.mode24h     = server.hasArg("h24")  ? 1 : 0;
  cfg.showAmPm    = server.hasArg("ampm") ? 1 : 0;
  cfg.bigFont     = server.hasArg("big")  ? 1 : 0;
  cfg.leadZero12  = server.hasArg("lz")   ? 1 : 0;
  cfg.x = (uint8_t)argInt("x", 0, 95, cfg.x);
  cfg.y = (uint8_t)argInt("y", 0, 31, cfg.y);

  memset(cfg.pos, 0, sizeof(cfg.pos));
  const uint8_t n = posCount();
  for (uint8_t i = 0; i < n; i++) {
    cfg.pos[i] = (uint8_t)argInt(String("p") + i, 0, 95, 0);
  }

  cfgSave();
  sendClock();                           // panel updates straight away
  redirect("/");
}

static void handleSaveAlarms() {
  cfg.alarmSeconds = (uint8_t)argInt("dur", 1, 255, cfg.alarmSeconds);

  for (uint8_t i = 0; i < ALARM_SLOTS; i++) {
    AlarmSlot& a = cfg.alarms[i];
    a.enabled = server.hasArg(String("en") + i) ? 1 : 0;

    const String t = server.arg(String("t") + i);        // "HH:MM"
    if (t.length() >= 5) {
      int hh = t.substring(0, 2).toInt();
      int mm = t.substring(3, 5).toInt();
      if (hh >= 0 && hh <= 23) a.hour   = (uint8_t)hh;
      if (mm >= 0 && mm <= 59) a.minute = (uint8_t)mm;
    }
    a.startDOW = (uint8_t)argInt(String("s") + i, 0, 6, a.startDOW);
    a.endDOW   = (uint8_t)argInt(String("e") + i, 0, 6, a.endDOW);
  }

  memset(lastFiredDay, 0, sizeof(lastFiredDay));   // a changed slot may ring today
  lastCheckedMinute = -1;
  cfgSave();

  String back = server.hasArg("back") ? server.arg("back") : String("/");
  if (back != "/user") back = "/";
  redirect(back);
}

static void handleTest() {
  sendAlarm(cfg.alarmSeconds);
  String msg = F("Buzzer on for ");
  msg += cfg.alarmSeconds;
  msg += F(" s");
  server.send(200, "text/plain; charset=utf-8", msg);
}

static void handleStatus() {
  String o;
  o.reserve(400);
  o += F("version=5\n");
  o += F("timeValid=");   o += timeValid ? 1 : 0;   o += '\n';
  o += F("gpsFix=");      o += gpsFix ? 1 : 0;      o += '\n';
  o += F("time=");        o += two(hour()); o += ':'; o += two(minute()); o += ':'; o += two(second()); o += '\n';
  o += F("date=");        o += year(); o += '-'; o += two(month()); o += '-'; o += two(day()); o += '\n';
  o += F("dow0_6=");      o += (weekday() - 1);     o += '\n';
  o += F("timeReplies="); o += timeReplies;         o += '\n';
  o += F("secondsSinceTime=");
  o += timeValid ? (long)((millis() - lastTimeRxMs) / 1000UL) : -1L;
  o += '\n';
  o += F("alarmSeconds="); o += cfg.alarmSeconds;   o += '\n';
  o += F("alarmsFired=");  o += alarmsFired;        o += '\n';
  o += F("layout=x");      o += cfg.x; o += F(" y"); o += cfg.y;
  o += F(" sec");  o += cfg.showSeconds; o += F(" 24h"); o += cfg.mode24h;
  o += F(" ampm"); o += cfg.showAmPm;    o += F(" big"); o += cfg.bigFont;
  o += F(" lz");   o += cfg.leadZero12;  o += '\n';
  o += F("freeHeap=");     o += ESP.getFreeHeap();    o += '\n';
  server.send(200, "text/plain; charset=utf-8", o);
}

// ==================================================
// SETUP / LOOP
// ==================================================

void setup() {
  Serial.begin(9600);
  cfgLoad();

  parser.init(&Serial);
  parser.addCommand("TIME", cmdTIME);
  parser.addCommand("GPS",  cmdGPS);

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);

  server.on("/",             HTTP_GET,  handleRoot);
  server.on("/user",         HTTP_GET,  handleUser);
  server.on("/status",       HTTP_GET,  handleStatus);
  server.on("/test",         HTTP_GET,  handleTest);
  server.on("/save_display", HTTP_POST, handleSaveDisplay);
  server.on("/save_alarms",  HTTP_POST, handleSaveAlarms);
  server.begin();
}

void loop() {
  static uint32_t lastTimeReq = 0;
  static uint32_t lastGpsReq  = 0;
  static uint32_t lastClk     = 0;
  static bool     clkSent     = false;

  const uint32_t nowMs = millis();

  while (Serial.available()) parser.feed((uint8_t)Serial.read());

  server.handleClient();

  // time: every 5 s until the first answer, then every 30 s - GPS or not
  const uint32_t tInt = timeValid ? TIME_POLL_MS : TIME_POLL_FAST_MS;
  if (nowMs - lastTimeReq >= tInt) {
    lastTimeReq = nowMs;
    parser.sendCommand("GTIM");
  }

  // GPS state, half a period after the time request (status only)
  if (nowMs - lastGpsReq >= GPS_POLL_MS && nowMs - lastTimeReq >= 2000UL) {
    lastGpsReq = nowMs;
    parser.sendCommand("GGPS");
  }

  // layout: 8 s after power-on, then every 60 s (covers a panel restart)
  if ((!clkSent && nowMs >= CLK_FIRST_MS) || (clkSent && nowMs - lastClk >= CLK_REPEAT_MS)) {
    clkSent = true;
    lastClk = nowMs;
    sendClock();
  }

  serviceAlarms();
}
