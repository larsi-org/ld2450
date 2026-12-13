// PulseScreen.cpp
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// See PulseScreen.h.
#include "PulseScreen.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

// Canvas values: the pulse's eight shades from dim to its front, then the blips' eight from faded
// to fresh.
enum : uint8_t { kBackground = 0, kGrid = 1, kEdge = 2, kText = 3, kLabel = 4, kWave = 16, kBlip = 32 };
const int kShades = 8;

// The field, as in CydTracker: the radar at the bottom center, 6 m = 180 px, so 30 px to the meter.
const int kApexX = 160;
const int kApexY = 234;
const int kPxPerMeter = 30;
const int kMeters = 6;
const float kRangeMm = kMeters * 1000.0f;
const float kHalfAngle = 60 * 0.0174533f;
const int kWakePx = 18;  // the fading band behind the front

uint16_t rgb565(int r, int g, int b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }

// From dark green to the bright color at level kShades - 1.
uint16_t ramp(int level, int r, int g, int b) {
  float f = (level + 1) / (float)kShades;
  f = f * f;  // the eye reads the dim end better this way
  return rgb565((int)(r * f), (int)(30 + (g - 30) * f), (int)(10 + (b - 10) * f));
}

}  // namespace

const uint16_t *PulseScreen::palette() {
  static uint16_t colors[256];
  static bool ready = false;
  if (!ready) {
    colors[kBackground] = rgb565(0, 0, 0);
    colors[kGrid] = rgb565(0, 64, 24);
    colors[kEdge] = rgb565(0, 120, 46);
    colors[kText] = rgb565(150, 255, 170);
    colors[kLabel] = rgb565(0, 160, 70);
    for (int l = 0; l < kShades; l++) {
      colors[kWave + l] = ramp(l, 120, 255, 150);
      colors[kBlip + l] = ramp(l, 220, 255, 225);
    }
    ready = true;
  }
  return colors;
}

void PulseScreen::addReport(const LD2450Target targets[LD2450Parser::kTargets], unsigned long ms) {
  reportMs_ = ms;
  for (int i = 0; i < LD2450Parser::kTargets; i++) current_[i] = targets[i];
}

float PulseScreen::frontMm(unsigned long ms) const {
  unsigned long t = ms - pulseStart_;
  if (t > kSweepMs) return -1;
  return kRangeMm * t / kSweepMs;
}

PulseScreen::Events PulseScreen::update(unsigned long ms) {
  Events e;
  if (!started_ || ms - pulseStart_ >= kPeriodMs) {
    // A new pulse; after a long stall start from now rather than catching up.
    pulseStart_ = (started_ && ms - pulseStart_ < 2 * kPeriodMs) ? pulseStart_ + kPeriodMs : ms;
    started_ = true;
    pulseCount_++;
    e.ping = true;
  }
  float front = frontMm(ms);
  if (front < 0 || ms - reportMs_ > kStaleMs) return e;
  for (int i = 0; i < LD2450Parser::kTargets; i++) {
    const LD2450Target &t = current_[i];
    if (!t.present() || caught_[i] == pulseCount_) continue;
    float d = t.distance();
    // Reached by the front, but not long behind it: a target that turns up inside the pulse
    // waits for the next one.
    if (d > front || d < front - kCatchMm) continue;
    caught_[i] = pulseCount_;
    blips_[i].x = t.x;
    blips_[i].y = t.y;
    blips_[i].ms = ms;
    blips_[i].shown = true;
    if (e.echoes == 0 || d < e.echoMm) e.echoMm = d;
    e.echoes++;
  }
  return e;
}

bool PulseScreen::toScreen(float xMm, float yMm, int &sx, int &sy) const {
  if (mirror_) xMm = -xMm;
  sx = kApexX + (int)lroundf(xMm * kPxPerMeter / 1000);
  sy = kApexY - (int)lroundf(yMm * kPxPerMeter / 1000);
  return sx >= 0 && sx < kWidth && sy >= 0 && sy < kHeight;
}

void PulseScreen::drawArc(int r, uint8_t color, float stepPx) {
  if (r <= 0) return;
  int steps = (int)(2 * kHalfAngle * r / stepPx);
  if (steps < 1) steps = 1;
  for (int k = 0; k <= steps; k++) {
    float a = -kHalfAngle + 2 * kHalfAngle * k / steps;
    canvas_.drawPixel(kApexX + (int)lroundf(r * sinf(a)), kApexY - (int)lroundf(r * cosf(a)), color);
  }
}

void PulseScreen::drawField() {
  for (int m = 1; m <= kMeters; m++) {
    int r = m * kPxPerMeter;
    drawArc(r, m == kMeters ? kEdge : kGrid, m == kMeters ? 0.7f : 4);
    if (m % 2 == 0) {
      char label[8];
      snprintf(label, sizeof label, "%d m", m);
      canvas_.setTextColor(kLabel);
      canvas_.setCursor(kApexX + 4, kApexY - r + 3);
      canvas_.print(label);
    }
  }
  const int kLines[5] = {-60, -30, 0, 30, 60};
  int r = kMeters * kPxPerMeter;
  for (int deg : kLines) {
    bool edge = deg == 60 || deg == -60;
    float a = deg * 0.0174533f;
    for (int d = 0; d <= r; d += edge ? 1 : 4)
      canvas_.drawPixel(kApexX + (int)lroundf(d * sinf(a)), kApexY - (int)lroundf(d * cosf(a)), edge ? kEdge : kGrid);
  }
  canvas_.fillRect(kApexX - 6, kApexY, 13, 4, kEdge);
}

void PulseScreen::draw(unsigned long ms, const char *status1, const char *status2) {
  canvas_.fillScreen(kBackground);
  canvas_.setTextSize(1);
  canvas_.setTextWrap(false);
  drawField();

  // The pulse: its wake from the inside out, so the bright front is drawn last.
  float front = frontMm(ms);
  if (front >= 0) {
    int rFront = (int)lroundf(front * kPxPerMeter / 1000);
    for (int k = kWakePx; k >= 0; k--) {
      int level = k <= 1 ? kShades - 1 : (kShades - 2) * (kWakePx - k) / (kWakePx - 1);
      drawArc(rFront - k, kWave + level, 0.5f);
    }
  }

  // The blips, fading from the moment the front found them.
  int contacts = 0;
  float nearest = 0;
  for (int i = 0; i < LD2450Parser::kTargets; i++) {
    const Blip &b = blips_[i];
    unsigned long age = ms - b.ms;
    if (!b.shown || age >= kBlipMs) continue;
    int sx, sy;
    if (!toScreen(b.x, b.y, sx, sy)) continue;
    int level = kShades - 1 - (int)(age * kShades / kBlipMs);
    if (age < 250) canvas_.drawCircle(sx, sy, 7, kBlip + kShades / 2);  // a ring while it is fresh
    canvas_.fillCircle(sx, sy, 4, kBlip + level);
    float d = sqrtf((float)b.x * b.x + (float)b.y * b.y);
    if (contacts == 0 || d < nearest) nearest = d;
    contacts++;
  }

  // The nearest blip's distance in large digits, the count under it.
  char text[16];
  if (contacts) snprintf(text, sizeof text, "%.1f", nearest / 1000);
  else strcpy(text, "-.-");
  canvas_.setTextColor(kText);
  canvas_.setTextSize(4);
  canvas_.setCursor(6, 6);
  canvas_.print(text);
  canvas_.setTextSize(2);
  canvas_.setCursor(6 + 24 * (int)strlen(text) + 4, 20);
  canvas_.print("m");
  canvas_.setTextSize(1);
  canvas_.setTextColor(kLabel);
  canvas_.setCursor(6, 42);
  snprintf(text, sizeof text, contacts == 1 ? "%d contact" : "%d contacts", contacts);
  canvas_.print(text);

  canvas_.setCursor(kWidth - 4 - 6 * (int)strlen(status1), 6);
  canvas_.print(status1);
  canvas_.setCursor(kWidth - 4 - 6 * (int)strlen(status2), 18);
  canvas_.print(status2);
}
