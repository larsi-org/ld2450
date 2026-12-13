// ld2450_test.cpp
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// Desktop test of LD2450Parser: the frames from the radar's manual, broken and interleaved
// streams, and the command encoder. Build and run from the repository root:
//   g++ -std=c++17 -Wall -Isrc test/ld2450_test.cpp src/LD2450Parser.cpp -o /tmp/ld2450_test && /tmp/ld2450_test
#include <cstdio>
#include <vector>

#include "LD2450Parser.h"

static int failures = 0;

#define CHECK(cond)                                              \
  do {                                                           \
    if (!(cond)) {                                               \
      printf("FAIL line %d: %s\n", __LINE__, #cond);             \
      failures++;                                                \
    }                                                            \
  } while (0)

typedef std::vector<uint8_t> Bytes;

// The manual's example report: one target at x -782 mm, y 1713 mm, -16 cm/s, resolution 320 mm.
static const Bytes kManualReport = {0xAA, 0xFF, 0x03, 0x00, 0x0E, 0x03, 0xB1, 0x86, 0x10, 0x00, 0x40, 0x01,
                                    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                    0x00, 0x00, 0x00, 0x00, 0x55, 0xCC};

// The manual's answer to "enable configuration": ok, protocol version 1, buffer size 0x40.
static const Bytes kEnableAck = {0xFD, 0xFC, 0xFB, 0xFA, 0x08, 0x00, 0xFF, 0x01, 0x00,
                                 0x00, 0x01, 0x00, 0x40, 0x00, 0x04, 0x03, 0x02, 0x01};

struct Count {
  int reports = 0, acks = 0;
};

static Count feedAll(LD2450Parser &p, const Bytes &bytes) {
  Count c;
  for (uint8_t b : bytes) {
    LD2450Parser::Event e = p.feed(b);
    if (e == LD2450Parser::kReport) c.reports++;
    if (e == LD2450Parser::kAck) c.acks++;
  }
  return c;
}

static Bytes cat(std::initializer_list<Bytes> parts) {
  Bytes out;
  for (const Bytes &p : parts) out.insert(out.end(), p.begin(), p.end());
  return out;
}

static void checkManualTarget(const LD2450Parser &p) {
  CHECK(p.target(0).x == -782);
  CHECK(p.target(0).y == 1713);
  CHECK(p.target(0).speed == -16);
  CHECK(p.target(0).resolution == 320);
  CHECK(!p.target(1).present());
  CHECK(!p.target(2).present());
  CHECK(p.targetCount() == 1);
}

int main() {
  {  // the manual's report
    LD2450Parser p;
    Count c = feedAll(p, kManualReport);
    CHECK(c.reports == 1 && c.acks == 0);
    checkManualTarget(p);
    float d = p.target(0).distance(), a = p.target(0).angle();
    CHECK(d > 1883 && d < 1884);  // sqrt(782^2 + 1713^2) = 1883.1
    CHECK(a > -24.6f && a < -24.5f);
  }
  {  // noise before it, two in a row, noise between
    LD2450Parser p;
    Count c = feedAll(p, cat({{0x00, 0x55, 0xCC, 0xAA, 0x12}, kManualReport, kManualReport, {0xAA, 0xFF},
                              kManualReport}));
    CHECK(c.reports == 3);
    checkManualTarget(p);
  }
  {  // a report cut off after 12 bytes, then a whole one: the whole one is found inside the bytes
     // the broken one had swallowed
    LD2450Parser p;
    Bytes cut(kManualReport.begin(), kManualReport.begin() + 12);
    Count c = feedAll(p, cat({cut, kManualReport}));
    CHECK(c.reports == 1);
    checkManualTarget(p);
  }
  {  // a wrong footer is dropped
    LD2450Parser p;
    Bytes bad = kManualReport;
    bad[29] = 0xCD;
    Count c = feedAll(p, bad);
    CHECK(c.reports == 0);
    CHECK(p.targetCount() == 0);
  }
  {  // a report that starts right after the first byte of a header ("AA AA FF 03 00 ...")
    LD2450Parser p;
    Count c = feedAll(p, cat({{0xAA}, kManualReport}));
    CHECK(c.reports == 1);
  }
  {  // the manual's ack
    LD2450Parser p;
    Count c = feedAll(p, kEnableAck);
    CHECK(c.acks == 1 && c.reports == 0);
    CHECK(p.ackCommand() == 0x00FF);
    CHECK(p.ackOk());
    CHECK(p.ackLength() == 4);
    CHECK(p.ackData()[0] == 0x01 && p.ackData()[2] == 0x40);
  }
  {  // a failed command: status 1
    LD2450Parser p;
    Bytes failed = kEnableAck;
    failed[8] = 0x01;
    Count c = feedAll(p, failed);
    CHECK(c.acks == 1);
    CHECK(!p.ackOk());
  }
  {  // acks and reports mixed, an impossible length in between
    LD2450Parser p;
    Count c = feedAll(p, cat({kManualReport, {0xFD, 0xFC, 0xFB, 0xFA, 0xFF, 0x7F}, kEnableAck, kManualReport}));
    CHECK(c.reports == 2 && c.acks == 1);
  }
  {  // our own command read back (no 0x0100 bit) is no ack
    LD2450Parser p;
    uint8_t out[32];
    const uint8_t on[2] = {0x01, 0x00};
    size_t n = LD2450Parser::encodeCommand(0x00FF, on, 2, out, sizeof out);
    Count c = feedAll(p, Bytes(out, out + n));
    CHECK(c.acks == 0);
  }
  {  // the encoder writes the manual's "enable configuration" and "single target" commands
    uint8_t out[32];
    const uint8_t on[2] = {0x01, 0x00};
    size_t n = LD2450Parser::encodeCommand(0x00FF, on, 2, out, sizeof out);
    CHECK(Bytes(out, out + n) ==
          Bytes({0xFD, 0xFC, 0xFB, 0xFA, 0x04, 0x00, 0xFF, 0x00, 0x01, 0x00, 0x04, 0x03, 0x02, 0x01}));
    n = LD2450Parser::encodeCommand(0x0080, nullptr, 0, out, sizeof out);
    CHECK(Bytes(out, out + n) == Bytes({0xFD, 0xFC, 0xFB, 0xFA, 0x02, 0x00, 0x80, 0x00, 0x04, 0x03, 0x02, 0x01}));
    CHECK(LD2450Parser::encodeCommand(0x0080, nullptr, 0, out, 11) == 0);
  }
  {  // encodeReport gives back the manual's frame, and round-trips other values
    LD2450Target t[3];
    t[0].x = -782;
    t[0].y = 1713;
    t[0].speed = -16;
    t[0].resolution = 320;
    uint8_t out[LD2450Parser::kReportSize];
    LD2450Parser::encodeReport(t, out);
    CHECK(Bytes(out, out + sizeof out) == kManualReport);
    t[1].x = 2500;
    t[1].y = 4000;
    t[1].speed = 75;
    t[1].resolution = 360;
    t[2].x = 0;
    t[2].y = 600;
    LD2450Parser::encodeReport(t, out);
    LD2450Parser p;
    feedAll(p, Bytes(out, out + sizeof out));
    CHECK(p.target(1).x == 2500 && p.target(1).y == 4000 && p.target(1).speed == 75);
    CHECK(p.target(2).present() && p.target(2).x == 0 && p.target(2).y == 600);
    CHECK(p.targetCount() == 3);
  }
  if (failures) {
    printf("%d failed\n", failures);
    return 1;
  }
  printf("all passed\n");
  return 0;
}
