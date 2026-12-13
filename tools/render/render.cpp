// render.cpp
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// Draws CydTracker's screen on the desktop with the sketch's own TrackerScreen, fed with the demo
// targets (DemoTargets.h) every 100 ms as the radar would, so the picture is pixel for pixel what
// the CYD shows in demo mode. Built and run by render.py:
//   render <seconds> <mirror 0|1> <out.ppm>
// draws the screen at that time of the demo; a negative time draws it with the reports stopped
// (the screen a missing radar gives).
#include <cstdio>
#include <cstdlib>

#include "DemoTargets.h"
#include "TrackerScreen.h"

int main(int argc, char **argv) {
  if (argc != 4) return 2;
  float seconds = atof(argv[1]);
  bool stopped = seconds < 0;
  if (stopped) seconds = -seconds;
  GFXcanvas8 canvas(TrackerScreen::kWidth, TrackerScreen::kHeight);
  TrackerScreen screen(canvas);
  screen.setMirror(atoi(argv[2]) != 0);
  unsigned long end = (unsigned long)(seconds * 1000);
  LD2450Target targets[LD2450Parser::kTargets];
  for (unsigned long ms = 100; ms <= end; ms += 100) {
    demoTargets(ms / 1000.0f, targets);
    screen.addReport(targets, ms);
  }
  unsigned long drawMs = stopped ? end + 3000 : end;
  screen.draw(drawMs, stopped ? "no answer" : "demo", stopped ? "no data" : "10.0 reports/s");

  FILE *f = fopen(argv[3], "wb");
  if (!f) return 1;
  fprintf(f, "P6\n%d %d\n255\n", TrackerScreen::kWidth, TrackerScreen::kHeight);
  const uint16_t *palette = TrackerScreen::palette();
  const uint8_t *pixels = canvas.getBuffer();
  for (int i = 0; i < TrackerScreen::kWidth * TrackerScreen::kHeight; i++) {
    uint16_t c = palette[pixels[i]];
    uint8_t rgb[3] = {(uint8_t)((c >> 11) * 255 / 31), (uint8_t)(((c >> 5) & 0x3F) * 255 / 63),
                      (uint8_t)((c & 0x1F) * 255 / 31)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
  return 0;
}
