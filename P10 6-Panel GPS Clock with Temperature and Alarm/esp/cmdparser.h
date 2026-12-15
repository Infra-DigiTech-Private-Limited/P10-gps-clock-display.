/*
  Tiny framed command parser (Arduino/C++)
  - Parses commands framed by START_BYTE and END_BYTE (macros)
  - Payload is ASCII like: ZTIME,1771049903   (no trailing 'Y' needed; END_BYTE frames it)
  - Supports easy registration: addCommand("ZTIME", handler)
  - Tokenizes by ',' into argv[] without extra allocations
  - Minimal RAM, no heap, no String

  Usage:
    - Feed bytes via parser.feed(Serial.read()) in loop
    - Or feed a whole buffer with parser.feedBytes(buf, len)
*/

#pragma once
#include <Arduino.h>

#ifndef START_BYTE
#define START_BYTE 'Z'
#endif

#ifndef END_BYTE
#define END_BYTE 'Y'
#endif

#ifndef CMD_BUF_SIZE
#define CMD_BUF_SIZE 96
#endif

#ifndef MAX_TOKENS
#define MAX_TOKENS 10
#endif

#ifndef MAX_COMMANDS
#define MAX_COMMANDS 12
#endif

class CmdParser {
public:
  typedef void (*Handler)(int argc, char** argv);

  CmdParser() { reset(); }

  void init(Stream* ioStream = nullptr) {
    io = ioStream;
    cmdCount = 0;
    reset();
  }

  void sendCommand(String command){
    Serial.print(START_BYTE);
    Serial.print(command);
    Serial.println(END_BYTE);
  }

  void sendCommand(const char* command){
    Serial.print(START_BYTE);
    Serial.print(command);
    Serial.println(END_BYTE);
  }

  void sendCommand(char* command){
    Serial.print(START_BYTE);
    Serial.print(command);
    Serial.println(END_BYTE);
  }

  // Register command keyword (e.g., "ZTIME") with a handler.
  // `name` pointer must remain valid (string literal is ideal).
  bool addCommand(const char* name, Handler fn) {
    if (!name || !fn) return false;
    if (cmdCount >= MAX_COMMANDS) return false;
    commands[cmdCount].name = name;
    commands[cmdCount].fn = fn;
    cmdCount++;
    return true;
  }

  // Feed one byte at a time (Serial/I2C/etc.)
  void feed(uint8_t b) {
    if (!inFrame) {
      if (b == START_BYTE) {
        inFrame = true;
        idx = 0;
      }
      return;
    }

    // in frame
    if (b == END_BYTE) {
      // terminate and dispatch
      buf[idx] = '\0';
      inFrame = false;

      dispatch(buf);
      idx = 0;
      return;
    }

    // store byte if room
    if (idx < (CMD_BUF_SIZE - 1)) {
      buf[idx++] = (char)b;
    } else {
      // overflow: drop frame safely
      reset();
    }
  }

  // Feed a whole byte array
  void feedBytes(const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; i++) feed(data[i]);
  }

  // Optional: set a default handler for unknown commands
  void setUnknownHandler(Handler fn) { unknownFn = fn; }

  // Optional: simple ACK/ERR helpers
  void replyOK()  { if (io) io->print(F("OK")); }
  void replyERR() { if (io) io->print(F("ERR")); }

private:
  struct CmdEntry { const char* name; Handler fn; };

  Stream* io = nullptr;

  CmdEntry commands[MAX_COMMANDS];
  uint8_t  cmdCount = 0;

  Handler unknownFn = nullptr;

  char buf[CMD_BUF_SIZE];
  uint8_t idx = 0;
  bool inFrame = false;

  void reset() {
    inFrame = false;
    idx = 0;
    buf[0] = '\0';
  }

  static inline bool streq(const char* a, const char* b) {
    while (*a && *b) {
      if (*a != *b) return false;
      a++; b++;
    }
    return (*a == '\0' && *b == '\0');
  }

  // Tokenize in-place by ',' into argv[]
  static int tokenize(char* s, char** argv, int argvMax) {
    int argc = 0;
    char* p = s;

    // trim leading spaces
    while (*p == ' ' || *p == '\t') p++;

    if (*p == '\0') return 0;

    argv[argc++] = p;

    while (*p && argc < argvMax) {
      if (*p == ',') {
        *p = '\0';
        p++;
        // skip spaces after comma
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;
        argv[argc++] = p;
        continue;
      }
      p++;
    }
    return argc;
  }

  void dispatch(char* line) {
    // tokenize
    char* argv[MAX_TOKENS];
    int argc = tokenize(line, argv, MAX_TOKENS);
    if (argc <= 0) return;

    // find command handler
    for (uint8_t i = 0; i < cmdCount; i++) {
      if (streq(argv[0], commands[i].name)) {
        commands[i].fn(argc, argv);
        return;
      }
    }

    // unknown
    if (unknownFn) unknownFn(argc, argv);
  }
};

/* ---------------- Example integration ----------------

#include <TimeLib.h>
#include "CmdParser.h"

CmdParser parser;

void cmdZTIME(int argc, char** argv) {
  // Expected: ZTIME,<epoch>
  if (argc < 2) { Serial.println(F("ERR,BADARGS")); return; }

  unsigned long epoch = strtoul(argv[1], nullptr, 10);
  setTime((time_t)epoch);

  Serial.print(F("OK,ZTIME,"));
  Serial.println((unsigned long)now());
}

void cmdPING(int argc, char** argv) {
  (void)argc; (void)argv;
  Serial.println(F("OK,PONG"));
}

void cmdUnknown(int argc, char** argv) {
  Serial.print(F("ERR,UNKNOWN,"));
  Serial.println(argv[0]);
}

void setup() {
  Serial.begin(115200);

  parser.init(&Serial);
  parser.addCommand("ZTIME", cmdZTIME);
  parser.addCommand("PING",  cmdPING);
  parser.setUnknownHandler(cmdUnknown);

  // Example: send framed bytes from serial monitor won't include raw 0x02/0x03 easily.
  // In real app, master/slave will frame.
}

void loop() {
  while (Serial.available()) {
    parser.feed((uint8_t)Serial.read());
  }
}

Framing on the wire:
  [START_BYTE] ZTIME,1771049903 [END_BYTE]
  [START_BYTE] PING [END_BYTE]

------------------------------------------------------- */
