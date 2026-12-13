// LD2450Parser.h
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// The HLK-LD2450's serial protocol without any Arduino code, so the same parser runs on the board
// and in the desktop test (test/ld2450_test.cpp). LD2450.h wraps it around a Stream.
//
// The radar sends two kinds of frames on one line, both little-endian:
//   report  AA FF 03 00 | 3 targets x 8 bytes | 55 CC                   (30 bytes, about 10 a second)
//   ack     FD FC FB FA | length (2) | command | 0x01 (cmd | 0x0100) | status (2, 0 = ok) | data |
//           04 03 02 01, where the length counts the bytes between it and the footer
// A command goes out in the ack's frame: FD FC FB FA | length (2) | command (2) | value | 04 03 02 01.
//
// A target is x, y, speed and the distance resolution, 2 bytes each. x, y and speed carry their
// sign in the top bit the other way round from two's complement: set means positive, clear means
// negative, and the low 15 bits are the size (0x86B1 = +1713, 0x030E = -782). An empty slot is all
// zeros. Units: x and y in mm, speed in cm/s, the resolution in mm.
//
// feed() takes one byte at a time and never blocks. A frame that breaks off (a bad header byte, an
// impossible length, a wrong footer) is dropped one byte at a time: the bytes after its first are
// read again, so a frame starting inside the broken one is still found.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct LD2450Target {
  int16_t x = 0;            // mm, sideways; which side is + is the radar's, see the README
  int16_t y = 0;            // mm, straight out from the radar's face
  int16_t speed = 0;        // cm/s along the line of sight, + moving away, - coming closer
  uint16_t resolution = 0;  // mm, the radar's distance gate

  bool present() const { return x != 0 || y != 0; }
  float distance() const;  // mm from the radar
  float angle() const;     // degrees from straight ahead, + toward +x
};

class LD2450Parser {
 public:
  static const int kTargets = 3;
  static const size_t kReportSize = 30;
  static const size_t kMaxFrame = 64;  // the longest ack, the zone query's, is 40

  enum Event : uint8_t { kNone, kReport, kAck };

  Event feed(uint8_t b);

  // The last report.
  const LD2450Target &target(int i) const { return targets_[i]; }
  int targetCount() const;

  // The last ack: the command it answers, whether the radar accepted it, and the data after the
  // status word.
  uint16_t ackCommand() const { return ackCommand_; }
  bool ackOk() const { return ackOk_; }
  const uint8_t *ackData() const { return ackData_; }
  size_t ackLength() const { return ackLength_; }

  // Writes a command frame into out and returns its size, 0 if it does not fit.
  static size_t encodeCommand(uint16_t command, const uint8_t *value, size_t valueLength, uint8_t *out,
                              size_t outSize);
  // Writes a report frame as the radar sends it (the test and the tracker's demo mode).
  static void encodeReport(const LD2450Target targets[kTargets], uint8_t out[kReportSize]);

 private:
  enum Step : uint8_t { kMore, kReject, kReportDone, kAckDone, kIgnored };
  Step step(uint8_t b);
  void decodeReport();
  bool decodeAck();

  uint8_t buf_[kMaxFrame];
  size_t n_ = 0;
  size_t total_ = 0;  // size of the frame in buf_ once known

  LD2450Target targets_[kTargets];
  uint16_t ackCommand_ = 0;
  bool ackOk_ = false;
  uint8_t ackData_[kMaxFrame];
  size_t ackLength_ = 0;
};
