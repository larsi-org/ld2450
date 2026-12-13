// TrackerScreen.cpp
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// See TrackerScreen.h.
#include "TrackerScreen.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

// Canvas values. Each target t has four shades, kTargetShades + 4 t + 0..3, the last its full color,
// the others its trail by age.
enum : uint8_t { kBackground = 0, kGrid = 1, kEdge = 2, kText = 3, kLabel = 4, kTargetShades = 16 };

const uint8_t kTargetRgb[LD2450Parser::kTargets][3] = {{255, 150, 40}, {60, 200, 255}, {240, 90, 220}};

// The field: the radar at the bottom center, 6 m = 180 px, so 30 px to the meter.
const int kApexX = 160;
const int kApexY = 234;
const int kPxPerMeter = 30;
const int kMeters = 6;
const float kHalfAngle = 60 * 0.0174533f;
const int kRowHeight = 12;  // target lines at the top

uint16_t rgb565(int r, int g, int b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }

uint8_t shade(int target, int level) { return kTargetShades + 4 * target + level; }

}  // namespace

const uint16_t *TrackerScreen::palette() {
  static uint16_t colors[256];
  static bool ready = false;
  if (!ready) {
    colors[kBackground] = rgb565(0, 0, 0);
    colors[kGrid] = rgb565(56, 60, 64);
    colors[kEdge] = rgb565(110, 116, 122);
    colors[kText] = rgb565(255, 255, 255);
    colors[kLabel] = rgb565(140, 146, 152);
    static const float kLevels[4] = {0.18f, 0.32f, 0.5f, 1.0f};
    for (int t = 0; t < LD2450Parser::kTargets; t++)
      for (int l = 0; l < 4; l++)
        colors[shade(t, l)] =
            rgb565(kTargetRgb[t][0] * kLevels[l], kTargetRgb[t][1] * kLevels[l], kTargetRgb[t][2] * kLevels[l]);
    ready = true;
  }
  return colors;
}

void TrackerScreen::addReport(const LD2450Target targets[LD2450Parser::kTargets], unsigned long ms) {
  reportMs_ = ms;
  for (int i = 0; i < LD2450Parser::kTargets; i++) {
    current_[i] = targets[i];
    if (!targets[i].present()) continue;
    if (trailCount_[i] > 0) {
      // A jump faster than anyone walks is a new person in this slot (or the radar swapping
      // slots): start a new trail, so neither the trail nor the arrow joins the two.
      const Point &last = trail_[i][(trailHead_[i] - 1 + kTrail) % kTrail];
      float dx = targets[i].x - last.x, dy = targets[i].y - last.y;
      float jump = sqrtf(dx * dx + dy * dy);
      float seconds = (ms - last.ms) / 1000.0f;
      if (seconds < 0.1f) seconds = 0.1f;
      if (jump > kJumpMm && jump > kJumpMmPerSecond * seconds) trailCount_[i] = 0;
    }
    trail_[i][trailHead_[i]] = {targets[i].x, targets[i].y, ms};
    trailHead_[i] = (trailHead_[i] + 1) % kTrail;
    if (trailCount_[i] < kTrail) trailCount_[i]++;
  }
}

bool TrackerScreen::velocity(int i, unsigned long ms, float &vx, float &vy) const {
  // A straight line fitted through the trail's points of the last second (least squares, x and y
  // against time): the slope is the velocity, steadier than the step between two reports.
  float ts[kTrail], xs[kTrail], ys[kTrail];
  int n = 0;
  for (int k = 1; k <= trailCount_[i]; k++) {
    const Point &p = trail_[i][(trailHead_[i] - k + kTrail) % kTrail];
    unsigned long age = ms - p.ms;
    if (age > kArrowWindowMs) break;  // newest first, so the rest are older
    ts[n] = -(float)age / 1000;
    xs[n] = p.x;
    ys[n] = p.y;
    n++;
  }
  if (n < 3 || ts[0] - ts[n - 1] < kArrowMinSpanMs / 1000.0f) return false;
  float tm = 0, xm = 0, ym = 0;
  for (int k = 0; k < n; k++) {
    tm += ts[k];
    xm += xs[k];
    ym += ys[k];
  }
  tm /= n;
  xm /= n;
  ym /= n;
  float stt = 0, stx = 0, sty = 0;
  for (int k = 0; k < n; k++) {
    stt += (ts[k] - tm) * (ts[k] - tm);
    stx += (ts[k] - tm) * (xs[k] - xm);
    sty += (ts[k] - tm) * (ys[k] - ym);
  }
  vx = stx / stt;
  vy = sty / stt;
  return sqrtf(vx * vx + vy * vy) >= kArrowMinMmPerSecond;
}

void TrackerScreen::drawArrow(int x0, int y0, int x1, int y1, uint8_t color) {
  float dx = x1 - x0, dy = y1 - y0;
  float len = sqrtf(dx * dx + dy * dy);
  if (len < 1) return;
  float ux = dx / len, uy = dy / len;
  if (len < kArrowMinPx) {
    x1 = x0 + (int)lroundf(ux * kArrowMinPx);
    y1 = y0 + (int)lroundf(uy * kArrowMinPx);
  }
  canvas_.drawLine(x0, y0, x1, y1, color);
  // The head: a filled triangle 6 px long and 6 px wide at the tip.
  float bx = x1 - ux * 6, by = y1 - uy * 6;
  canvas_.fillTriangle(x1, y1, (int)lroundf(bx - uy * 3), (int)lroundf(by + ux * 3), (int)lroundf(bx + uy * 3),
                       (int)lroundf(by - ux * 3), color);
}

bool TrackerScreen::toScreen(float xMm, float yMm, int &sx, int &sy) const {
  if (mirror_) xMm = -xMm;
  sx = kApexX + (int)lroundf(xMm * kPxPerMeter / 1000);
  sy = kApexY - (int)lroundf(yMm * kPxPerMeter / 1000);
  return sx >= 0 && sx < kWidth && sy >= 0 && sy < kHeight;
}

void TrackerScreen::drawField() {
  // Arcs every meter, dotted every 4 px; the outer one solid.
  for (int m = 1; m <= kMeters; m++) {
    int r = m * kPxPerMeter;
    bool outer = m == kMeters;
    int steps = (int)(2 * kHalfAngle * r / (outer ? 1 : 4));
    for (int k = 0; k <= steps; k++) {
      float a = -kHalfAngle + 2 * kHalfAngle * k / steps;
      canvas_.drawPixel(kApexX + (int)lroundf(r * sinf(a)), kApexY - (int)lroundf(r * cosf(a)), outer ? kEdge : kGrid);
    }
    if (m % 2 == 0) {
      char label[8];
      snprintf(label, sizeof label, "%d m", m);
      canvas_.setTextColor(kLabel);
      canvas_.setCursor(kApexX + 4, kApexY - r + 3);
      canvas_.print(label);
    }
  }
  // Lines at 0 and +-30 degrees dotted, the field's edges at +-60 solid.
  const int kLines[5] = {-60, -30, 0, 30, 60};
  int r = kMeters * kPxPerMeter;
  for (int deg : kLines) {
    bool edge = deg == 60 || deg == -60;
    float a = deg * 0.0174533f;
    for (int d = 0; d <= r; d += edge ? 1 : 4)
      canvas_.drawPixel(kApexX + (int)lroundf(d * sinf(a)), kApexY - (int)lroundf(d * cosf(a)), edge ? kEdge : kGrid);
  }
  // The radar.
  canvas_.fillRect(kApexX - 6, kApexY, 13, 4, kEdge);
}

void TrackerScreen::drawDegree(int x, int y, uint8_t color) {
  // A small ring instead of the font's degree sign, which depends on the installed font.
  canvas_.drawPixel(x + 1, y, color);
  canvas_.drawPixel(x, y + 1, color);
  canvas_.drawPixel(x + 2, y + 1, color);
  canvas_.drawPixel(x + 1, y + 2, color);
}

void TrackerScreen::drawTargetLine(int i, int y) {
  const LD2450Target &t = current_[i];
  uint8_t color = t.present() ? shade(i, 3) : (uint8_t)kLabel;
  canvas_.setTextColor(color);
  canvas_.setCursor(4, y);
  canvas_.print(i + 1);
  if (!t.present()) {
    canvas_.setCursor(16, y);
    canvas_.print("-");
    return;
  }
  char text[16];
  snprintf(text, sizeof text, "%4.2f m", t.distance() / 1000);
  canvas_.setCursor(16, y);
  canvas_.print(text);
  int deg = (int)lroundf(mirror_ ? -t.angle() : t.angle());
  snprintf(text, sizeof text, "%+4d", deg);
  canvas_.setCursor(64, y);
  canvas_.print(text);
  drawDegree(89, y, color);
  snprintf(text, sizeof text, "%+5.2f m/s", t.speed / 100.0f);
  canvas_.setCursor(100, y);
  canvas_.print(text);
}

void TrackerScreen::draw(unsigned long ms, const char *status1, const char *status2) {
  canvas_.fillScreen(kBackground);
  canvas_.setTextSize(1);
  canvas_.setTextWrap(false);
  drawField();
  if (ms - reportMs_ > kStaleMs)
    for (LD2450Target &t : current_) t = LD2450Target();

  // Trails, oldest first, fading with age.
  for (int i = 0; i < LD2450Parser::kTargets; i++) {
    for (int k = trailCount_[i]; k >= 1; k--) {
      const Point &p = trail_[i][(trailHead_[i] - k + kTrail) % kTrail];
      unsigned long age = ms - p.ms;
      if (age >= kTrailMs) continue;
      int sx, sy;
      if (!toScreen(p.x, p.y, sx, sy)) continue;
      canvas_.fillCircle(sx, sy, 1, shade(i, 2 - (int)(age * 3 / kTrailMs)));  // 2 in the last second, then 1, 0
    }
  }
  // The targets themselves: a dot, an arrow to where they will be in a second at their current
  // velocity, and their number on the side away from the arrow.
  for (int i = 0; i < LD2450Parser::kTargets; i++) {
    const LD2450Target &t = current_[i];
    int sx, sy;
    if (!t.present() || !toScreen(t.x, t.y, sx, sy)) continue;
    float vx, vy;
    int labelX = sx + 7 + 6 > kWidth ? sx - 12 : sx + 7, labelY = sy - 3;
    if (velocity(i, ms, vx, vy)) {
      int ax, ay;
      toScreen(t.x + vx * kArrowMs / 1000, t.y + vy * kArrowMs / 1000, ax, ay);
      drawArrow(sx, sy, ax, ay, shade(i, 3));
      float dx = ax - sx, dy = ay - sy, len = sqrtf(dx * dx + dy * dy);
      if (len >= 1) {  // the number's 6 x 8 box centered 10 px behind the dot
        labelX = sx - (int)lroundf(dx / len * 10) - 2;
        labelY = sy - (int)lroundf(dy / len * 10) - 3;
      }
    }
    canvas_.fillCircle(sx, sy, 4, shade(i, 3));
    canvas_.setTextColor(shade(i, 3));
    canvas_.setCursor(labelX, labelY);
    canvas_.print(i + 1);
  }

  for (int i = 0; i < LD2450Parser::kTargets; i++) drawTargetLine(i, 4 + i * kRowHeight);

  const char *title = "LD2450";
  canvas_.setTextSize(2);
  canvas_.setTextColor(kText);
  canvas_.setCursor(kWidth - 4 - 12 * (int)strlen(title), 2);
  canvas_.print(title);
  canvas_.setTextSize(1);
  canvas_.setTextColor(kLabel);
  canvas_.setCursor(kWidth - 4 - 6 * (int)strlen(status1), 22);
  canvas_.print(status1);
  canvas_.setCursor(kWidth - 4 - 6 * (int)strlen(status2), 32);
  canvas_.print(status2);
}
