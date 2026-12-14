// render.cpp
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// Draws an example's screen on the desktop with the sketch's own screen code (CydTracker's
// TrackerScreen, PulseTracker's PulseScreen), fed with the demo targets (LD2450Demo.h) every
// 100 ms as the radar would, so a frame is pixel for pixel what the CYD shows in demo mode. Built
// and run by render.py:
//   render tracker|pulse <start s> <end s> <fps> <mirror 0|1> <out prefix>
// writes <out prefix>-0000.ppm and on, one frame every 1/fps s from start to end (one frame when
// they are equal). A negative start draws a single frame of that time with the reports stopped
// 3 s before (the screen a missing radar gives). For pulse it also writes <out prefix>.tones,
// one line "<ms from start> <start Hz> <end Hz> <ms long> <fade 0|1> <count> <every ms>" for every
// ping and echo the sketch would play.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <LD2450Demo.h>

#include "PulseScreen.h"
#include "TrackerScreen.h"

static void writePpm(const GFXcanvas8 &canvas, const uint16_t *palette, int w, int h, const std::string &path) {
  FILE *f = fopen(path.c_str(), "wb");
  if (!f) exit(1);
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  const uint8_t *pixels = canvas.getBuffer();
  for (int i = 0; i < w * h; i++) {
    uint16_t c = palette[pixels[i]];
    uint8_t rgb[3] = {(uint8_t)((c >> 11) * 255 / 31), (uint8_t)(((c >> 5) & 0x3F) * 255 / 63),
                      (uint8_t)((c & 0x1F) * 255 / 31)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

int main(int argc, char **argv) {
  if (argc != 7) return 2;
  bool pulse = strcmp(argv[1], "pulse") == 0;
  float start = atof(argv[2]), end = atof(argv[3]);
  int fps = atoi(argv[4]);
  bool mirror = atoi(argv[5]) != 0;
  std::string prefix = argv[6];
  bool stopped = start < 0;
  if (stopped) start = end = -start;
  if (fps < 1) fps = 1;

  GFXcanvas8 canvas(320, 240);
  TrackerScreen tracker(canvas);
  PulseScreen pulser(canvas);
  tracker.setMirror(mirror);
  pulser.setMirror(mirror);
  FILE *tones = pulse ? fopen((prefix + ".tones").c_str(), "w") : nullptr;

  // 10 ms ticks: a report every 100 ms (until 3 s before the end when stopped), the pulse moved
  // every tick, a frame at every 1/fps s from start on.
  unsigned long startMs = (unsigned long)(start * 1000), endMs = (unsigned long)(end * 1000);
  unsigned long stopMs = stopped ? endMs - 3000 : endMs;
  double frameStep = 1000.0 / fps;
  int frame = 0;
  LD2450Target targets[LD2450Parser::kTargets];
  for (unsigned long ms = 10; ms <= endMs; ms += 10) {
    if (ms % 100 == 0 && ms <= stopMs) {
      LD2450Demo::targets(ms / 1000.0f, targets);
      tracker.addReport(targets, ms);
      pulser.addReport(targets, ms);
    }
    if (pulse) {
      PulseScreen::Events e = pulser.update(ms);
      if (tones && ms >= startMs) {
        if (e.ping)
          fprintf(tones, "%lu %u %u %lu 1 %u %lu\n", ms - startMs, PulseScreen::kPingStartHz,
                  PulseScreen::kPingEndHz, PulseScreen::kPingMs, PulseScreen::kPingKnocks, PulseScreen::kPingEveryMs);
        if (e.echoes) {
          unsigned hz = PulseScreen::echoHz(e.echoMm);
          fprintf(tones, "%lu %u %u %lu 1 1 0\n", ms - startMs, hz, hz, PulseScreen::kEchoMs);
        }
      }
    }
    double next = startMs + frame * frameStep;
    if (ms + 5 < next || ms > endMs) continue;
    const char *s1 = stopped ? "no answer" : "demo";
    const char *s2 = stopped ? "no data" : "10.0 reports/s";
    if (pulse) pulser.draw(ms, s1, s2);
    else tracker.draw(ms, s1, s2);
    char name[16];
    snprintf(name, sizeof name, "-%04d.ppm", frame);
    writePpm(canvas, pulse ? PulseScreen::palette() : TrackerScreen::palette(), 320, 240, prefix + name);
    frame++;
  }
  if (tones) fclose(tones);
  return 0;
}
