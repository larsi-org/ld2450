// LD2450Parser.cpp
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// See LD2450Parser.h for the frames.
#include "LD2450Parser.h"

#include <math.h>
#include <string.h>

namespace {

const uint8_t kReportHeader[4] = {0xAA, 0xFF, 0x03, 0x00};
const uint8_t kReportFooter[2] = {0x55, 0xCC};
const uint8_t kCommandHeader[4] = {0xFD, 0xFC, 0xFB, 0xFA};
const uint8_t kCommandFooter[4] = {0x04, 0x03, 0x02, 0x01};

int16_t decodeSigned(const uint8_t *p) {
  int16_t size = (int16_t)(((p[1] & 0x7F) << 8) | p[0]);
  return (p[1] & 0x80) ? size : (int16_t)-size;
}

void encodeSigned(int16_t v, uint8_t *p) {
  uint16_t size = (uint16_t)(v < 0 ? -v : v) & 0x7FFF;
  if (v > 0) size |= 0x8000;
  p[0] = size & 0xFF;
  p[1] = size >> 8;
}

uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

}  // namespace

float LD2450Target::distance() const { return sqrtf((float)x * x + (float)y * y); }

float LD2450Target::angle() const { return atan2f((float)x, (float)y) * 57.29578f; }

int LD2450Parser::targetCount() const {
  int n = 0;
  for (int i = 0; i < kTargets; i++)
    if (targets_[i].present()) n++;
  return n;
}

LD2450Parser::Event LD2450Parser::feed(uint8_t b) {
  // Bytes still to be read: the new one, plus whatever a rejected frame hands back. Never more
  // than a frame plus one, since buf_ only ever holds the start of one frame.
  uint8_t queue[kMaxFrame + 1];
  size_t qn = 0, qi = 0;
  queue[qn++] = b;
  Event event = kNone;
  while (qi < qn) {
    Step s = step(queue[qi++]);
    if (s == kReportDone) {
      event = kReport;
    } else if (s == kAckDone) {
      event = kAck;
    } else if (s == kReject) {
      uint8_t rest[kMaxFrame + 1];
      size_t m = 0;
      for (size_t i = 1; i < n_; i++) rest[m++] = buf_[i];
      while (qi < qn) rest[m++] = queue[qi++];
      memcpy(queue, rest, m);
      qn = m;
      qi = 0;
      n_ = 0;
    }
  }
  return event;
}

LD2450Parser::Step LD2450Parser::step(uint8_t b) {
  if (n_ == 0) {
    if (b == kReportHeader[0] || b == kCommandHeader[0]) buf_[n_++] = b;
    return kMore;
  }
  buf_[n_++] = b;
  bool report = buf_[0] == kReportHeader[0];
  if (n_ <= 4) {
    const uint8_t *header = report ? kReportHeader : kCommandHeader;
    return b == header[n_ - 1] ? kMore : kReject;
  }
  if (report) {
    if (n_ < kReportSize) return kMore;
    if (memcmp(buf_ + kReportSize - 2, kReportFooter, 2) != 0) return kReject;
    n_ = 0;
    decodeReport();
    return kReportDone;
  }
  if (n_ == 6) {
    size_t length = le16(buf_ + 4);
    total_ = 4 + 2 + length + 4;
    if (length < 2 || total_ > kMaxFrame) return kReject;
  }
  if (n_ < 6 || n_ < total_) return kMore;
  if (memcmp(buf_ + total_ - 4, kCommandFooter, 4) != 0) return kReject;
  n_ = 0;
  return decodeAck() ? kAckDone : kIgnored;
}

void LD2450Parser::decodeReport() {
  for (int i = 0; i < kTargets; i++) {
    const uint8_t *p = buf_ + 4 + 8 * i;
    targets_[i].x = decodeSigned(p);
    targets_[i].y = decodeSigned(p + 2);
    targets_[i].speed = decodeSigned(p + 4);
    targets_[i].resolution = le16(p + 6);
  }
}

bool LD2450Parser::decodeAck() {
  size_t length = le16(buf_ + 4);
  if (length < 4) return false;  // a command word but no status: not an ack
  uint16_t word = le16(buf_ + 6);
  if (!(word & 0x0100)) return false;  // our own command echoed back
  ackCommand_ = word & ~0x0100;
  ackOk_ = le16(buf_ + 8) == 0;
  ackLength_ = length - 4;
  memcpy(ackData_, buf_ + 10, ackLength_);
  return true;
}

size_t LD2450Parser::encodeCommand(uint16_t command, const uint8_t *value, size_t valueLength, uint8_t *out,
                                   size_t outSize) {
  size_t total = 4 + 2 + 2 + valueLength + 4;
  if (total > outSize) return 0;
  size_t length = 2 + valueLength;
  memcpy(out, kCommandHeader, 4);
  out[4] = length & 0xFF;
  out[5] = length >> 8;
  out[6] = command & 0xFF;
  out[7] = command >> 8;
  if (valueLength) memcpy(out + 8, value, valueLength);
  memcpy(out + 8 + valueLength, kCommandFooter, 4);
  return total;
}

void LD2450Parser::encodeReport(const LD2450Target targets[kTargets], uint8_t out[kReportSize]) {
  memcpy(out, kReportHeader, 4);
  for (int i = 0; i < kTargets; i++) {
    uint8_t *p = out + 4 + 8 * i;
    const LD2450Target &t = targets[i];
    if (!t.present()) {
      memset(p, 0, 8);
      continue;
    }
    encodeSigned(t.x, p);
    encodeSigned(t.y, p + 2);
    encodeSigned(t.speed, p + 4);
    p[6] = t.resolution & 0xFF;
    p[7] = t.resolution >> 8;
  }
  memcpy(out + kReportSize - 2, kReportFooter, 2);
}
