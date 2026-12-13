// LD2450.cpp
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// Command codes from the radar's serial protocol manual; the same codes are in ESPHome's ld2450
// component.
#include "LD2450.h"

#include <stdio.h>

namespace {

const uint16_t kEnableConfig = 0x00FF;
const uint16_t kEndConfig = 0x00FE;
const uint16_t kSingleTarget = 0x0080;
const uint16_t kMultiTarget = 0x0090;
const uint16_t kReadTrackingMode = 0x0091;
const uint16_t kReadFirmware = 0x00A0;
const uint16_t kFactoryReset = 0x00A2;
const uint16_t kRestart = 0x00A3;
const uint16_t kBluetooth = 0x00A4;

const unsigned long kAckTimeoutMs = 500;

}  // namespace

bool LD2450::readByte() {
  if (!serial_ || serial_->available() <= 0) return false;
  int b = serial_->read();
  if (b < 0) return false;
  LD2450Parser::Event e = parser_.feed((uint8_t)b);
  if (e == LD2450Parser::kReport) {
    lastReport_ = millis();
    if (lastReport_ == 0) lastReport_ = 1;
    reportSeen_ = true;
  } else if (e == LD2450Parser::kAck) {
    ackSeen_ = true;
  }
  return true;
}

bool LD2450::update() {
  while (readByte()) {
  }
  bool fresh = reportSeen_;
  reportSeen_ = false;
  return fresh;
}

bool LD2450::sendCommand(uint16_t command, const uint8_t *value, size_t length) {
  if (!serial_) return false;
  uint8_t frame[LD2450Parser::kMaxFrame];
  size_t n = LD2450Parser::encodeCommand(command, value, length, frame, sizeof frame);
  if (!n) return false;
  ackSeen_ = false;
  serial_->write(frame, n);
  unsigned long start = millis();
  while (millis() - start < kAckTimeoutMs) {
    if (!readByte()) {
      delay(1);
      continue;
    }
    if (ackSeen_) {
      ackSeen_ = false;
      if (parser_.ackCommand() == command) return parser_.ackOk();
    }
  }
  return false;
}

bool LD2450::beginConfig() {
  const uint8_t on[2] = {0x01, 0x00};
  return sendCommand(kEnableConfig, on, 2);
}

bool LD2450::endConfig() { return sendCommand(kEndConfig); }

bool LD2450::configured(uint16_t command, const uint8_t *value, size_t length) {
  if (!beginConfig()) return false;
  bool ok = sendCommand(command, value, length);
  return endConfig() && ok;
}

bool LD2450::setMultiTarget(bool multi) { return configured(multi ? kMultiTarget : kSingleTarget); }

bool LD2450::readMultiTarget(bool &multi) {
  if (!beginConfig()) return false;
  // Read the answer before endConfig(), whose own answer replaces it.
  bool ok = sendCommand(kReadTrackingMode) && parser_.ackLength() >= 2;
  if (ok) multi = parser_.ackData()[0] == 0x02;
  endConfig();
  return ok;
}

bool LD2450::setBluetooth(bool on) {
  const uint8_t value[2] = {(uint8_t)(on ? 0x01 : 0x00), 0x00};
  return configured(kBluetooth, value, 2);
}

bool LD2450::restart() {
  if (!beginConfig()) return false;
  return sendCommand(kRestart);  // the radar restarts; no end of configuration needed
}

bool LD2450::factoryReset() { return configured(kFactoryReset); }

bool LD2450::readFirmwareVersion(char *out, size_t size) {
  if (!beginConfig()) return false;
  // Data: firmware type (2), then major and minor bytes, then a 4-byte build number.
  bool ok = sendCommand(kReadFirmware) && parser_.ackLength() >= 8;
  if (ok) {
    const uint8_t *d = parser_.ackData();
    snprintf(out, size, "%u.%02X.%02X%02X%02X%02X", d[3], d[2], d[7], d[6], d[5], d[4]);
  }
  endConfig();
  return ok;
}
