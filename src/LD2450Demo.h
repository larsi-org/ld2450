// LD2450Demo.h
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// Three made-up people for trying a sketch without a radar (the examples' kDemo) and for the
// desktop render tool: one walking side to side, one walking toward the radar and back, one
// circling further out who comes and goes. Positions in mm as the radar gives them; the speed is
// the change of distance, in cm/s, like the radar's.
#pragma once
#include <math.h>

#include "LD2450Parser.h"

namespace LD2450Demo {

inline void position(int i, float t, float &x, float &y, bool &present) {
  present = true;
  if (i == 0) {
    x = 1800 * sinf(t * 0.5f);
    y = 2000 + 300 * sinf(t * 0.9f);
  } else if (i == 1) {
    x = -900 + 200 * sinf(t * 0.7f);
    y = 3300 + 2300 * sinf(t * 0.3f);
  } else {
    x = 1300 + 900 * cosf(t * 0.4f);
    y = 4600 + 900 * sinf(t * 0.4f);
    present = sinf(t * 0.15f) > -0.4f;
  }
}

// The three targets at t seconds.
inline void targets(float t, LD2450Target out[LD2450Parser::kTargets]) {
  for (int i = 0; i < LD2450Parser::kTargets; i++) {
    float x, y, x2, y2;
    bool present, present2;
    position(i, t, x, y, present);
    position(i, t + 0.1f, x2, y2, present2);
    out[i] = LD2450Target();
    if (!present) continue;
    out[i].x = (int16_t)lroundf(x);
    out[i].y = (int16_t)lroundf(y);
    out[i].speed = (int16_t)lroundf((sqrtf(x2 * x2 + y2 * y2) - sqrtf(x * x + y * y)) / 0.1f / 10);
    out[i].resolution = 320;
  }
}

}  // namespace LD2450Demo
