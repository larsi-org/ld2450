// LD2450.h
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// Hi-Link HLK-LD2450 24 GHz radar on an Arduino Stream: up to three people, each with a position
// and speed, about ten times a second. The sketch opens the serial port itself (the radar's
// default is 256000 baud, 8N1) and hands it to begin():
//
//   Serial2.setRxBufferSize(512);
//   Serial2.begin(256000, SERIAL_8N1, rxPin, txPin);
//   radar.begin(Serial2);
//   ...
//   if (radar.update()) { for (int i = 0; i < 3; i++) if (radar.target(i).present()) ... }
//
// update() never blocks. The settings calls below do: each sends its command between "enable
// configuration" and "end configuration" and waits up to 500 ms per command for the radar's
// answer, keeping any report that comes in meanwhile. Bluetooth takes effect after restart(); a
// restart takes the radar about 2.3 s, and no reports come until then.
#pragma once
#include <Arduino.h>

#include "LD2450Parser.h"

class LD2450 {
 public:
  void begin(Stream &serial) { serial_ = &serial; }

  // Reads what is waiting; true if a new report came in.
  bool update();

  const LD2450Target &target(int i) const { return parser_.target(i); }
  int targetCount() const { return parser_.targetCount(); }
  static const int kTargets = LD2450Parser::kTargets;

  // millis() of the last report, 0 before the first.
  unsigned long lastReportMillis() const { return lastReport_; }

  // Settings.
  bool setMultiTarget(bool multi);  // the radar's default is multi-target
  bool readMultiTarget(bool &multi);
  bool setBluetooth(bool on);  // on by default (the HLKRadarTool app); takes effect after restart()
  bool restart();
  bool factoryReset();  // takes effect after restart()
  // The firmware version as the HLKRadarTool app shows it, e.g. "2.04.23101915".
  bool readFirmwareVersion(char *out, size_t size);

  // Any other command (zones, baud rate, ...): send it between beginConfig() and endConfig(); its
  // answer's data is in lastAck() afterwards.
  bool beginConfig();
  bool endConfig();
  bool sendCommand(uint16_t command, const uint8_t *value = nullptr, size_t length = 0);
  const LD2450Parser &lastAck() const { return parser_; }

 private:
  bool configured(uint16_t command, const uint8_t *value = nullptr, size_t length = 0);
  bool readByte();  // feeds one waiting byte to the parser; false if none was waiting

  Stream *serial_ = nullptr;
  LD2450Parser parser_;
  unsigned long lastReport_ = 0;
  bool reportSeen_ = false;  // a report arrived while a command waited for its answer
  bool ackSeen_ = false;
};
