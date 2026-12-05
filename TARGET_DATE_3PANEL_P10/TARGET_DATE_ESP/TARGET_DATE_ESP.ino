#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>

// ================================================================
// ESP8266 - set the TARGET DATE for the 3-panel board
//
//   The board calculates DAYS by itself (target date - today),
//   leap years included. Only the target date is set here.
//   The target date must be AFTER today (today or past is refused).
//   When the date is set, the phone's date + time are also sent so the
//   board's DS3231 clock is always correct.
//
//   ESP8266 TX0 / GPIO1 ---> Arduino UNO RX / D0
//   GND                 ---> GND
//
// Do NOT print anything to Serial (it goes to the UNO as data).
//
// Wi-Fi : DTTIMER03   Password : 12345678
// Open  : 192.168.4.1
// ================================================================

static const char     AP_SSID[]     = "DTTIMER03";
static const char     AP_PASSWORD[] = "12345678";
static const uint32_t LINK_BAUD     = 9600UL;

ESP8266WebServer server(80);

char lastTarget[11] = "";          // YYYY-MM-DD shown in the date box

// days since 1970 for a calendar date
long dayNum(int y, int m, int d) {
  y -= (m <= 2) ? 1 : 0;
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400;
  long doy = (153L * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097L + doe - 719468L;
}

void sendUno(const String &cmd) {
  Serial.println(cmd);
  Serial.flush();
}

void redirectTo(const __FlashStringHelper *where) {
  server.sendHeader(F("Location"), where, true);
  server.send(303, F("text/plain"), "");
}

// ---------------- web page (sent in 4 parts) ----------------
const char PAGE_A[] PROGMEM = R"HTML(
<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Target Date</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#0c1320;color:#fff;font-family:Arial,Helvetica,sans-serif}
main{max-width:520px;margin:auto;padding:18px}
.card{background:#162234;border:1px solid #2b405a;border-radius:18px;padding:20px}
h1{margin:0 0 8px;font-size:26px}
.sub{color:#9dafc4;font-size:13px;margin-bottom:18px}
label{display:block;font-size:13px;color:#bdc9d7;font-weight:bold}
input{width:100%;margin-top:8px;padding:14px;border:1px solid #405976;border-radius:10px;background:#0b1523;color:#fff;text-align:center;font-size:22px;font-weight:bold}
button{width:100%;margin-top:15px;padding:14px;border:0;border-radius:10px;background:#176db0;color:#fff;font-size:16px;font-weight:bold}
.small{background:#394b60;font-size:12px;padding:10px;margin-top:22px}
.dl{margin-top:12px;text-align:center;color:#7fd1ff;font-size:17px;font-weight:bold;min-height:22px}
.warn{display:none;margin-top:12px;padding:10px;border-radius:10px;background:#5a1f26;color:#ffd3d6;font-size:14px;font-weight:bold;text-align:center}
.warn.show{display:block}
.info{margin-top:16px;text-align:center;color:#91a3b8;font-size:12px}
</style></head><body><main><div class="card">
<h1>Target Date</h1>
<div class="sub">Mfd by: Infra Digitech Pvt Ltd</div>
<form action="/set" method="get" id="sf" novalidate>
<input type="hidden" name="today"><input type="hidden" name="h"><input type="hidden" name="mi"><input type="hidden" name="s">
<label>Target Date
<input type="date" name="date" required value=")HTML";

const char PAGE_B[] PROGMEM = R"HTML(">
</label>
<div id="dl" class="dl"></div>
<div id="warn" class="warn)HTML";

const char PAGE_C[] PROGMEM = R"HTML(">Please choose a target date after today.</div>
<button type="submit">SET TARGET DATE</button>
</form>
<form action="/now" method="get" id="nf">
<input type="hidden" name="y"><input type="hidden" name="mo"><input type="hidden" name="d">
<input type="hidden" name="h"><input type="hidden" name="mi"><input type="hidden" name="s">
<button class="small" type="submit" onclick="var n=new Date(),f=document.getElementById('nf');
f.y.value=n.getFullYear();f.mo.value=n.getMonth()+1;f.d.value=n.getDate();
f.h.value=n.getHours();f.mi.value=n.getMinutes();f.s.value=n.getSeconds();">
SET TODAY'S DATE FROM PHONE (only if board's date is wrong)</button>
</form>
<div class="info">Days are calculated automatically from the target date<br>
and change by themselves at every midnight<br>
Wi-Fi: <b>DTTIMER03</b> &nbsp; Password: <b>12345678</b><br>Open <b>192.168.4.1</b></div>
</div></main>
)HTML";

// script part: normal string literals (not a raw string) so the Arduino IDE
// prototype generator does not mistake the JavaScript for C++ functions
const char PAGE_D[] PROGMEM =
  "<script>\n"
  "function iso(d){return d.getFullYear()+'-'+('0'+(d.getMonth()+1)).slice(-2)+'-'+('0'+d.getDate()).slice(-2);}\n"
  "var t=new Date(),tm=new Date(t.getFullYear(),t.getMonth(),t.getDate()+1);\n"
  "var f=document.getElementById('sf'),dt=f.date,w=document.getElementById('warn'),dl=document.getElementById('dl');\n"
  "dt.min=iso(tm);\n"
  "f.today.value=iso(t);\n"
  "function daysTo(){\n"
  "  if(!dt.value)return 0;\n"
  "  var a=dt.value.split('-');\n"
  "  var tg=Date.UTC(+a[0],+a[1]-1,+a[2]),td=Date.UTC(t.getFullYear(),t.getMonth(),t.getDate());\n"
  "  return Math.round((tg-td)/86400000);\n"
  "}\n"
  "function show(){\n"
  "  var n=daysTo();\n"
  "  dl.textContent=(n>0)?('Days to go: '+n):'';\n"
  "}\n"
  "function check(){\n"
  "  var bad=(!dt.value)||(dt.value<=iso(t));\n"
  "  w.className=bad?'warn show':'warn';\n"
  "  return !bad;\n"
  "}\n"
  "dt.addEventListener('input',function(){show();if(dt.value)check();});\n"
  "f.addEventListener('submit',function(e){if(!check()){e.preventDefault();return;}var n=new Date();f.today.value=iso(n);f.h.value=n.getHours();f.mi.value=n.getMinutes();f.s.value=n.getSeconds();});\n"
  "show();\n"
  "</script>\n"
  "</body></html>\n";


void handleRoot() {
  // build the whole page first and send it in ONE piece
  // (sending an empty chunk would cut the page short)
  String html;
  html.reserve(4200);
  html += FPSTR(PAGE_A);
  html += lastTarget;
  html += FPSTR(PAGE_B);
  if (server.hasArg("w")) html += F(" show");
  html += FPSTR(PAGE_C);
  html += FPSTR(PAGE_D);
  server.sendHeader(F("Cache-Control"), F("no-store"));
  server.send(200, F("text/html; charset=utf-8"), html);
}

void handleSet() {
  if (server.hasArg("date")) {
    String s = server.arg("date");              // YYYY-MM-DD
    String today = server.arg("today");         // phone's date, YYYY-MM-DD
    if (s.length() == 10 && s[4] == '-' && s[7] == '-') {
      int y = s.substring(0, 4).toInt();
      int m = s.substring(5, 7).toInt();
      int d = s.substring(8, 10).toInt();
      if (y >= 2000 && y <= 2099 && m >= 1 && m <= 12 && d >= 1 && d <= 31) {
        bool haveToday = (today.length() == 10 && today[4] == '-' && today[7] == '-');
        if (haveToday && s <= today) {          // today or past: refuse
          redirectTo(F("/?w=1"));
          return;
        }
        s.toCharArray(lastTarget, sizeof(lastTarget));

        long phoneDays = -1;                    // days worked out by the phone
        if (haveToday) {
          int ty = today.substring(0, 4).toInt();
          int tm = today.substring(5, 7).toInt();
          int td = today.substring(8, 10).toInt();
          phoneDays = dayNum(y, m, d) - dayNum(ty, tm, td);

          // sync the board's clock from the phone, then send the target date
          if (server.arg("h").length() && server.arg("mi").length() && server.arg("s").length()) {
            sendUno(String(F("NOW,")) + ty + "," + tm + "," + td + ","
                    + server.arg("h").toInt() + "," + server.arg("mi").toInt() + ","
                    + server.arg("s").toInt());
            delay(80);
          }
        }
        sendUno(String(F("TGT,")) + y + "," + m + "," + d + "," + phoneDays);
      }
    }
  }
  redirectTo(F("/"));
}

void handleNow() {
  if (server.hasArg("y")) {
    sendUno(String(F("NOW,")) + server.arg("y").toInt() + "," + server.arg("mo").toInt() + ","
            + server.arg("d").toInt() + "," + server.arg("h").toInt() + ","
            + server.arg("mi").toInt() + "," + server.arg("s").toInt());
  }
  redirectTo(F("/"));
}

void setup() {
  Serial.begin(LINK_BAUD);
  Serial.setDebugOutput(false);

  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  WiFi.softAP(AP_SSID, AP_PASSWORD);

  server.on("/", HTTP_GET, handleRoot);
  server.on("/set", HTTP_GET, handleSet);
  server.on("/now", HTTP_GET, handleNow);
  server.onNotFound([]() {
    server.sendHeader(F("Location"), F("/"), true);
    server.send(302, F("text/plain"), "");
  });
  server.begin();
}

void loop() {
  server.handleClient();
  yield();
}
