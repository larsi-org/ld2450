// PulseScreen.h
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// PulseTracker's picture and timing: a motion tracker in green on black. Every second a pulse
// leaves the radar at the bottom center and sweeps out to the 6 m edge of the field in 0.7 seconds,
// a bright front with a fading wake. A target is not shown all the time: when the front reaches
// its distance, a blip lights up where it is at that moment and fades until the next pulse finds
// it again. The radar reports ten times a second all along; the pulse only decides when a
// position is shown. Large digits at the top give the nearest blip's distance.
//
// update() moves the pulse and says what to play: a ping when a pulse leaves, an echo when the
// front reaches a target, so the time from ping to echo is the target's distance. draw() paints
// the whole picture into a 320 x 240 8-bit canvas whose values index palette(), like CydTracker's
// TrackerScreen; tools/render draws the same canvas into PNGs and the animated GIF.
#pragma once
#include <Adafruit_GFX.h>
#include <LD2450Parser.h>

class PulseScreen {
 public:
  static const int kWidth = 320;
  static const int kHeight = 240;

  struct Events {
    bool ping = false;    // a pulse left the radar
    int echoes = 0;       // targets the front reached
    float echoMm = 0;     // the nearest of them, mm from the radar
  };

  explicit PulseScreen(GFXcanvas8 &canvas) : canvas_(canvas) {}

  // Flip left and right: true shows the radar's +x on the left.
  void setMirror(bool mirror) { mirror_ = mirror; }

  // A report from the radar at millis() ms.
  void addReport(const LD2450Target targets[LD2450Parser::kTargets], unsigned long ms);

  // Moves the pulse to ms (call it every frame, before draw()).
  Events update(unsigned long ms);

  // Draws the whole picture as of ms; status1 and status2 go in the top right corner.
  void draw(unsigned long ms, const char *status1, const char *status2);

  // RGB565 color for each canvas value.
  static const uint16_t *palette();

  static const unsigned long kPeriodMs = 1000;  // a pulse every second
  static const unsigned long kSweepMs = 700;    // ... crossing the 6 m field in 0.7 s

  // The sounds: a ping as a pulse leaves, a double knock like a drum (two 20 ms knocks 55 ms
  // apart, each falling from 180 to 110 Hz while it fades), and an echo per target found, a short
  // ping like sonar that fades over 30 ms, higher the nearer the target is (2000 Hz at the radar
  // down to 800 Hz at 6 m).
  static const unsigned kPingStartHz = 180;
  static const unsigned kPingEndHz = 110;
  static const unsigned long kPingMs = 20;       // one knock
  static const unsigned kPingKnocks = 2;
  static const unsigned long kPingEveryMs = 55;  // from the start of one knock to the next
  static const unsigned long kEchoMs = 30;
  static unsigned echoHz(float mm) {
    float hz = 2000 - mm * 0.2f;
    return (unsigned)(hz < 800 ? 800 : hz);
  }

 private:
  static const unsigned long kStaleMs = 1000;  // no report for this long: nothing for the pulse to find
  static const unsigned long kBlipMs = 1200;   // a blip fades out over a little more than a period
  static constexpr float kCatchMm = 800;       // the front finds a target within this much behind it

  struct Blip {
    int16_t x = 0, y = 0;
    unsigned long ms = 0;
    bool shown = false;
  };

  float frontMm(unsigned long ms) const;  // the pulse's distance from the radar, -1 between sweeps
  bool toScreen(float xMm, float yMm, int &sx, int &sy) const;
  void drawArc(int r, uint8_t color, float stepPx);
  void drawField();

  GFXcanvas8 &canvas_;
  bool mirror_ = false;
  LD2450Target current_[LD2450Parser::kTargets];
  unsigned long reportMs_ = 0;
  bool started_ = false;
  unsigned long pulseStart_ = 0;
  unsigned long pulseCount_ = 0;
  unsigned long caught_[LD2450Parser::kTargets] = {};  // the pulse that last found each slot, +1
  Blip blips_[LD2450Parser::kTargets];
};
