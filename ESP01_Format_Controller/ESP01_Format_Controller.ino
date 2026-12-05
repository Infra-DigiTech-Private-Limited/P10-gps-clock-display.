/*
  INFRA DIGITECH
  ESP-01 WI-FI CLOCK FORMAT CONTROLLER  (V2)

  GPIO2       -> ATmega328P pin 6 (PD4 / D4)    <- data now sent on GPIO2
  ESP-01 GND  -> ATmega328P GND

  On the ESP8266, Serial1 is a transmit-only UART on GPIO2, so the
  commands are sent with Serial1 (GPIO1 / TX is no longer used).

  Baud rate: 1200 (must match ESP_BAUD in the ATmega328P code)

  Wi-Fi: INFRA-CLOCK / 12345678
  Open : 192.168.4.1

  Commands (each sent 3 times): FMT,12  FMT,24
  The page shows the format last chosen in the app (saved in ESP flash).
  If the manual switch on the clock is moved, the clock follows the
  switch; tap a button again to change it from the app.
*/

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <EEPROM.h>

const char* AP_SSID = "INFRA-CLOCK";
const char* AP_PASSWORD = "12345678";

#define ESP_BAUD 1200

// Commands go out on GPIO2 (ESP8266 Serial1 = TX only on GPIO2)
#define CLOCK_LINK Serial1

ESP8266WebServer server(80);

uint8_t appFormat = 12;          // last format chosen in the app
String lastStatus = "Ready";

// ---------------- page design ----------------

// Page top (style tags are added in sendPage)
const char PAGE_TOP[] PROGMEM = R"HTML(<!DOCTYPE html>
<html><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>INFRA DIGITECH CLOCK</title>
)HTML";

// Page colours and layout (CSS)
const char PAGE_CSS[] PROGMEM = R"CSS(
*{box-sizing:border-box}
body{margin:0;background:#0c1320;color:#fff;font-family:Arial,Helvetica,sans-serif}
main{max-width:460px;margin:auto;padding:18px}
.card{background:#162234;border:1px solid #2b405a;border-radius:18px;padding:22px}
.brand{font-size:13px;letter-spacing:2px;color:#7cc4ff;font-weight:bold}
h1{margin:6px 0 4px;font-size:26px}
.sub{color:#9dafc4;font-size:13px;margin-bottom:18px}
.now{background:#0b1523;border:1px solid #2b405a;border-radius:14px;padding:16px;text-align:center;margin-bottom:16px}
.now span{display:block;color:#9dafc4;font-size:13px}
.now b{display:block;font-size:34px;margin-top:6px;color:#ff4a3a;letter-spacing:2px}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:10px}
.btn{display:block;text-decoration:none;text-align:center;padding:20px 8px;border-radius:14px;color:#fff;font-weight:bold;font-size:18px;background:#394b60;border:2px solid transparent}
.btn small{display:block;font-weight:normal;font-size:12px;color:#d6e2ee;margin-top:6px}
.btn.on{background:#176db0;border-color:#7cc4ff}
.resend{display:block;margin-top:12px;text-align:center;padding:12px;border-radius:10px;background:#1f2f44;color:#bdc9d7;text-decoration:none;font-size:13px}
.status{margin-top:14px;text-align:center;color:#5fd68f;font-weight:bold;font-size:14px}
.info{margin-top:18px;text-align:center;color:#91a3b8;font-size:12px;line-height:1.6}
)CSS";

const char PAGE_BODY[] PROGMEM = R"HTML(
</head><body><main><div class="card">
<div class="brand">INFRA DIGITECH</div>
<h1>GPS Digital Clock</h1>
<div class="sub">Display format control</div>
)HTML";

const char PAGE_FOOT[] PROGMEM = R"HTML(
<div class="info">Mfd by: Infra Digitech Pvt Ltd<br>infra-digitech.com</div>
</div></main></body></html>
)HTML";

// ---------------- helpers ----------------

void saveFormat() {
  EEPROM.write(0, appFormat);
  EEPROM.commit();
}

void loadFormat() {
  appFormat = (EEPROM.read(0) == 24) ? 24 : 12;
}

void sendToClock() {
  // Send 3 times: if one line is garbled, the next one still works.
  // The leading "\n" ends any half-received line on the clock side.
  for (uint8_t i = 0; i < 3; i++) {
    CLOCK_LINK.print("\nFMT,");
    CLOCK_LINK.println(appFormat);
    CLOCK_LINK.flush();
    delay(30);
  }
}

void sendPage() {
  bool is24 = (appFormat == 24);

  String s;
  s.reserve(2800);
  s += FPSTR(PAGE_TOP);
  s += F("<" "style>");
  s += FPSTR(PAGE_CSS);
  s += F("</" "style>");
  s += FPSTR(PAGE_BODY);

  s += F("<div class='now'><span>Current format</span><b>");
  s += is24 ? F("24 HOUR") : F("12 HOUR");
  s += F("</b></div><div class='grid'>");

  s += F("<a class='btn");
  if (!is24) s += F(" on");
  s += F("' href='/set?mode=12'>12 HOUR<small>09:05 PM</small></a>");

  s += F("<a class='btn");
  if (is24) s += F(" on");
  s += F("' href='/set?mode=24'>24 HOUR<small>21:05</small></a></div>");

  s += F("<a class='resend' href='/resend'>Send again to clock</a>");
  s += F("<div class='status'>");
  s += lastStatus;
  s += F("</div>");

  s += FPSTR(PAGE_FOOT);
  server.send(200, "text/html", s);
}

// ---------------- web handlers ----------------

void handleRoot() {
  sendPage();
}

void handleSet() {
  String mode = server.arg("mode");

  if (mode == "12" || mode == "24") {
    appFormat = (uint8_t)mode.toInt();
    saveFormat();
    sendToClock();
    lastStatus = String(appFormat) + "-hour format sent to clock";
  } else {
    lastStatus = "Invalid format";
  }

  // Redirect so a page refresh does not resend
  server.sendHeader("Location", "/", true);
  server.send(303, "text/plain", "");
}

void handleResend() {
  sendToClock();
  lastStatus = String(appFormat) + "-hour format sent again";
  server.sendHeader("Location", "/", true);
  server.send(303, "text/plain", "");
}

void handleNotFound() {
  server.sendHeader("Location", "/", true);
  server.send(302, "text/plain", "");
}

// ---------------- setup / loop ----------------

void setup() {
  CLOCK_LINK.begin(ESP_BAUD);      // GPIO2 -> ATmega pin 6 (D4)
  CLOCK_LINK.setDebugOutput(false);

  EEPROM.begin(16);
  loadFormat();

  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASSWORD);

  server.on("/", HTTP_GET, handleRoot);
  server.on("/set", HTTP_GET, handleSet);
  server.on("/resend", HTTP_GET, handleResend);
  server.onNotFound(handleNotFound);
  server.begin();
}

void loop() {
  server.handleClient();
}
