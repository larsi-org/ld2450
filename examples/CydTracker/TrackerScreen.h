// TrackerScreen.h
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// CydTracker's picture: the radar's view from above, drawn into a 320 x 240 8-bit canvas whose
// values are indexes into palette(). The sketch pushes the canvas to the screen in one go, so the
// picture never flickers; tools/render draws the same canvas into a PNG.
//
// The radar sits at the bottom center. Its field, 120 degrees wide and 6 m deep, is a fan with
// dotted arcs every meter (labeled every 2 m) and dotted lines at 0 and +-30 degrees. Each target
// is a dot in its own color with its number, trailing its last 3 seconds of positions, which fade
// with age, and an arrow to where it will be in a second: the velocity of a straight line fitted
// through the last second of the trail (the radar itself only gives the speed toward or away from
// it). Slower than 0.2 m/s there is no arrow; a jump faster than anyone walks starts a new trail,
// so a slot taken over by someone else is not joined to the one before. The top lines give each target's distance, angle and speed, the top right the title
// and two status lines from the sketch.
#pragma once
#include <Adafruit_GFX.h>
#include <LD2450Parser.h>

class TrackerScreen {
 public:
  static const int kWidth = 320;
  static const int kHeight = 240;

  explicit TrackerScreen(GFXcanvas8 &canvas) : canvas_(canvas) {}

  // Flip left and right: true shows the radar's +x on the left.
  void setMirror(bool mirror) { mirror_ = mirror; }

  // A report from the radar at millis() ms.
  void addReport(const LD2450Target targets[LD2450Parser::kTargets], unsigned long ms);

  // Draws the whole picture as of ms; status1 and status2 go under the title (firmware, rate).
  void draw(unsigned long ms, const char *status1, const char *status2);

  // RGB565 color for each canvas value.
  static const uint16_t *palette();

 private:
  static const int kTrail = 32;  // positions kept per target, 3 s at 10 reports a second
  static const unsigned long kTrailMs = 3000;
  static const unsigned long kStaleMs = 1000;  // no report for this long: no targets shown
  static const unsigned long kArrowMs = 1000;        // the arrow points where the target is in 1 s
  static const unsigned long kArrowWindowMs = 1000;  // velocity from the trail's last second
  static const unsigned long kArrowMinSpanMs = 400;  // ... once it spans this much
  static constexpr float kArrowMinMmPerSecond = 200;  // slower: standing (radar jitter), no arrow
  static const int kArrowMinPx = 12;                 // shorter arrows are drawn this long
  static constexpr float kJumpMm = 500;              // a step longer than this and ...
  static constexpr float kJumpMmPerSecond = 3000;    // ... faster than this starts a new trail
  struct Point {
    int16_t x, y;
    unsigned long ms;
  };

  bool toScreen(float xMm, float yMm, int &sx, int &sy) const;
  bool velocity(int i, unsigned long ms, float &vx, float &vy) const;  // mm/s; false: none or too slow
  void drawArrow(int x0, int y0, int x1, int y1, uint8_t color);
  void drawField();
  void drawTargetLine(int i, int y);
  void drawDegree(int x, int y, uint8_t color);

  GFXcanvas8 &canvas_;
  bool mirror_ = false;
  LD2450Target current_[LD2450Parser::kTargets];
  unsigned long reportMs_ = 0;  // when current_ came in
  Point trail_[LD2450Parser::kTargets][kTrail] = {};
  int trailHead_[LD2450Parser::kTargets] = {};
  int trailCount_[LD2450Parser::kTargets] = {};
};
