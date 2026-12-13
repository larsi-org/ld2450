// CydTracker.ino
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// An HLK-LD2450 radar on a Cheap Yellow Display (ESP32-2432S028R): a map of the up to three people
// it tracks, seen from above, with their distance, angle and speed (TrackerScreen.h has the
// picture). Board: ESP32 Dev Module (esp32:esp32:esp32). Needs Adafruit GFX Library and Adafruit
// ILI9341.
//
// Wiring (the README has a table):
//   radar TX  -> GPIO27 (CN1)      radar RX -> GPIO22 (CN1)
//   radar 5V  -> VIN (P1, the USB's 5 V)  radar GND -> GND
// The radar's serial lines are 3.3 V, so no level shifter. GPIO35 (P3) can stand in for GPIO27:
// it is input only, which is all the radar's TX needs.
//
// kDemo draws made-up targets (LD2450Demo.h) without a radar. Serial (115200) prints every
// report as one line.
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <LD2450.h>
#include <LD2450Demo.h>
#include <SPI.h>

#include "TrackerScreen.h"

// --- Settings --------------------------------------------------------------------------------
const int kRadarRx = 27;      // to the radar's TX
const int kRadarTx = 22;      // to the radar's RX
const bool kDemo = false;     // made-up targets instead of the radar
const bool kMirror = false;   // true shows the radar's +x side on the left
const bool kLogSerial = true;  // one line per report on Serial
const int kRotation = 1;      // landscape; 3 if the board is upside down

// --- The CYD's display (as in cyd-station) ------------------------------------------------------
const int TFT_SCLK = 14;
const int TFT_MISO = 12;
const int TFT_MOSI = 13;
const int TFT_CS = 15;
const int TFT_DC = 2;
const int TFT_RST = -1;  // tied to EN
const int TFT_BL = 21;   // backlight
const int LED_R = 4;     // onboard RGB LED, active low: driven off, else it glows dim
const int LED_G = 16;
const int LED_B = 17;

SPIClass hspi(HSPI);
Adafruit_ILI9341 tft(&hspi, TFT_DC, TFT_CS, TFT_RST);
GFXcanvas8 *canvas = nullptr;  // 75 KB, allocated in setup()
TrackerScreen *screen = nullptr;

LD2450 radar;
char firmware[32] = "";
unsigned long lastDraw = 0;
unsigned long rateStart = 0;
int rateCount = 0;
float rate = 0;  // reports a second over the last whole second

// Copies the canvas to the screen row by row through the palette.
void pushCanvas() {
  static uint16_t row[TrackerScreen::kWidth];
  const uint16_t *palette = TrackerScreen::palette();
  const uint8_t *pixels = canvas->getBuffer();
  tft.startWrite();
  tft.setAddrWindow(0, 0, TrackerScreen::kWidth, TrackerScreen::kHeight);
  for (int y = 0; y < TrackerScreen::kHeight; y++) {
    const uint8_t *src = pixels + y * TrackerScreen::kWidth;
    for (int x = 0; x < TrackerScreen::kWidth; x++) row[x] = palette[src[x]];
    tft.writePixels(row, TrackerScreen::kWidth);
  }
  tft.endWrite();
}

void logReport(const LD2450Target *t) {
  Serial.printf("%lu", millis());
  for (int i = 0; i < LD2450::kTargets; i++) {
    if (t[i].present())
      Serial.printf("  %d: x %5d y %5d v %4d r %3u", i + 1, t[i].x, t[i].y, t[i].speed, t[i].resolution);
    else
      Serial.printf("  %d: -", i + 1);
  }
  Serial.println();
}

void setup() {
  Serial.begin(115200);
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);
  for (int pin : {LED_R, LED_G, LED_B}) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, HIGH);
  }
  hspi.begin(TFT_SCLK, TFT_MISO, TFT_MOSI, TFT_CS);
  tft.begin();
  tft.setRotation(kRotation);
  tft.fillScreen(ILI9341_BLACK);

  canvas = new GFXcanvas8(TrackerScreen::kWidth, TrackerScreen::kHeight);
  if (!canvas->getBuffer()) {
    tft.setTextColor(ILI9341_WHITE);
    tft.setCursor(4, 4);
    tft.print("Not enough memory for the canvas");
    Serial.println("Not enough memory for the canvas");
    while (true) delay(1000);
  }
  screen = new TrackerScreen(*canvas);
  screen->setMirror(kMirror);

  if (kDemo) {
    strcpy(firmware, "demo");
  } else {
    Serial2.setRxBufferSize(512);
    Serial2.begin(256000, SERIAL_8N1, kRadarRx, kRadarTx);
    radar.begin(Serial2);
    // The radar may still be starting up: ask a few times.
    for (int tries = 0; tries < 4 && !firmware[0]; tries++) {
      char version[24];
      if (radar.readFirmwareVersion(version, sizeof version)) snprintf(firmware, sizeof firmware, "fw %s", version);
      else delay(500);
    }
    if (!firmware[0]) strcpy(firmware, "no answer");
    Serial.printf("LD2450 %s\n", firmware);
  }
  rateStart = millis();
}

void loop() {
  unsigned long now = millis();
  bool fresh = false;
  static unsigned long lastDemo = 0;
  LD2450Target targets[LD2450::kTargets];
  if (kDemo) {
    if (now - lastDemo >= 100) {
      lastDemo = now;
      LD2450Demo::targets(now / 1000.0f, targets);
      fresh = true;
    }
  } else if (radar.update()) {
    for (int i = 0; i < LD2450::kTargets; i++) targets[i] = radar.target(i);
    fresh = true;
  }
  if (fresh) {
    screen->addReport(targets, now);
    rateCount++;
    if (kLogSerial) logReport(targets);
  }
  if (now - rateStart >= 1000) {
    rate = rateCount * 1000.0f / (now - rateStart);
    rateCount = 0;
    rateStart = now;
  }

  // Draw with every report, and every quarter second without (the trails keep fading).
  if (fresh || now - lastDraw >= 250) {
    lastDraw = now;
    char status[24];
    if (rate > 0) snprintf(status, sizeof status, "%.1f reports/s", rate);
    else strcpy(status, "no data");
    screen->draw(now, firmware, status);
    pushCanvas();
  }
}
