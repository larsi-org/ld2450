// PulseTracker.ino
// MIT License
// https://opensource.org/licenses/MIT
// Copyright (c) 2026, Lars Schumann
//
// An HLK-LD2450 radar on a Cheap Yellow Display (ESP32-2432S028R) as a motion tracker: a pulse
// sweeps out from the radar every 2 seconds, each person lights up as a blip when it reaches them,
// and the speaker knocks twice like a drum as a pulse leaves and echoes for every person found, higher
// the closer they are (PulseScreen.h has the picture and the timing). Board: ESP32 Dev Module
// (esp32:esp32:esp32). Needs Adafruit GFX Library and Adafruit ILI9341.
//
// Wiring as for CydTracker (the README has a table):
//   radar TX  -> GPIO27 (CN1)      radar RX -> GPIO22 (CN1)
//   radar 5V  -> VIN (P1)          radar GND -> GND
// The sound needs a small speaker (8 ohm) on the CYD's SPEAK connector; GPIO26 drives the
// board's amplifier.
//
// kDemo runs on made-up targets (LD2450Demo.h) without a radar.
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <LD2450.h>
#include <LD2450Demo.h>
#include <SPI.h>

#include "PulseScreen.h"

// --- Settings --------------------------------------------------------------------------------
const int kRadarRx = 27;     // to the radar's TX
const int kRadarTx = 22;     // to the radar's RX
const bool kDemo = false;    // made-up targets instead of the radar
const bool kMirror = false;  // true shows the radar's +x side on the left
const bool kSound = true;
const uint16_t kVolume = 160;  // PWM duty out of 1023 (ledcWriteTone's 10 bits); 512 is the loudest
const int kRotation = 1;     // landscape; 3 if the board is upside down
const unsigned long kFrameMs = 33;  // about 30 frames a second; a frame takes about 31 ms to send

// --- The CYD (as in cyd-station) -----------------------------------------------------------------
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
const int SPEAKER = 26;  // the speaker amplifier's input

SPIClass hspi(HSPI);
Adafruit_ILI9341 tft(&hspi, TFT_DC, TFT_CS, TFT_RST);
GFXcanvas8 *canvas = nullptr;  // 75 KB, allocated in setup()
PulseScreen *screen = nullptr;

LD2450 radar;
char firmware[32] = "";
unsigned long lastFrame = 0;
unsigned long rateStart = 0;
int rateCount = 0;
float rate = 0;  // reports a second over the last whole second

// The sound runs in its own task on the other core, because sending a frame holds up loop() for
// about 31 ms and a sweep steps its pitch every cycle. A tone is a square wave whose pitch goes
// from startHz to endHz (falling evenly in octaves) over ms, fading to silence if fade is set,
// played count times, everyMs apart; a new tone replaces the one playing.
struct Tone {
  unsigned startHz, endHz;
  unsigned long ms;
  bool fade;
  unsigned count;
  unsigned long everyMs;
};
QueueHandle_t tones = nullptr;

void soundTask(void *) {
  Tone tone;
  bool next = false;  // a tone came in while another was playing
  while (true) {
    if (!next) xQueueReceive(tones, &tone, portMAX_DELAY);
    next = false;
    unsigned long start = millis();
    while (!next) {
      unsigned long t = millis() - start;
      if (t >= tone.ms) {
        // Silence until the next repeat, or done.
        ledcWriteTone(SPEAKER, 0);
        if (--tone.count == 0) break;
        start += tone.everyMs;
        long wait = (long)(start - millis());
        next = xQueueReceive(tones, &tone, wait > 0 ? pdMS_TO_TICKS(wait) : 0) == pdTRUE;
        continue;
      }
      float f = (float)t / tone.ms;
      unsigned hz = (unsigned)(tone.startHz * powf((float)tone.endHz / tone.startHz, f) + 0.5f);
      // Each step restarts the PWM timer, so it waits one whole cycle before the next.
      ledcWriteTone(SPEAKER, hz);
      ledcWrite(SPEAKER, tone.fade ? (uint32_t)(kVolume * (1 - f)) : kVolume);
      TickType_t cycle = pdMS_TO_TICKS((1000 + hz - 1) / hz);
      next = xQueueReceive(tones, &tone, cycle ? cycle : 1) == pdTRUE;
    }
  }
}

void playTone(unsigned startHz, unsigned endHz, unsigned long ms, bool fade, unsigned count = 1,
              unsigned long everyMs = 0) {
  if (!tones) return;
  Tone tone = {startHz, endHz, ms, fade, count, everyMs};
  xQueueOverwrite(tones, &tone);
}

// Copies the canvas to the screen row by row through the palette (as in CydTracker).
void pushCanvas() {
  static uint16_t row[PulseScreen::kWidth];
  const uint16_t *palette = PulseScreen::palette();
  const uint8_t *pixels = canvas->getBuffer();
  tft.startWrite();
  tft.setAddrWindow(0, 0, PulseScreen::kWidth, PulseScreen::kHeight);
  for (int y = 0; y < PulseScreen::kHeight; y++) {
    const uint8_t *src = pixels + y * PulseScreen::kWidth;
    for (int x = 0; x < PulseScreen::kWidth; x++) row[x] = palette[src[x]];
    tft.writePixels(row, PulseScreen::kWidth);
  }
  tft.endWrite();
}

void setup() {
  Serial.begin(115200);
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);
  for (int pin : {LED_R, LED_G, LED_B}) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, HIGH);
  }
  if (kSound) {
    ledcAttach(SPEAKER, 1000, 8);
    tones = xQueueCreate(1, sizeof(Tone));
    if (!tones || xTaskCreatePinnedToCore(soundTask, "sound", 3072, nullptr, 2, nullptr, 0) != pdPASS) {
      Serial.println("No sound: could not start the sound task");
      tones = nullptr;
    }
  }
  hspi.begin(TFT_SCLK, TFT_MISO, TFT_MOSI, TFT_CS);
  tft.begin();
  tft.setRotation(kRotation);
  tft.fillScreen(ILI9341_BLACK);

  canvas = new GFXcanvas8(PulseScreen::kWidth, PulseScreen::kHeight);
  if (!canvas->getBuffer()) {
    tft.setTextColor(ILI9341_WHITE);
    tft.setCursor(4, 4);
    tft.print("Not enough memory for the canvas");
    Serial.println("Not enough memory for the canvas");
    while (true) delay(1000);
  }
  screen = new PulseScreen(*canvas);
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
  static unsigned long lastDemo = 0;
  LD2450Target targets[LD2450::kTargets];
  bool fresh = false;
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
  }
  if (now - rateStart >= 1000) {
    rate = rateCount * 1000.0f / (now - rateStart);
    rateCount = 0;
    rateStart = now;
  }

  // The pulse moves every pass, so no echo waits for a frame.
  PulseScreen::Events e = screen->update(now);
  if (e.ping)
    playTone(PulseScreen::kPingStartHz, PulseScreen::kPingEndHz, PulseScreen::kPingMs, true, PulseScreen::kPingKnocks,
             PulseScreen::kPingEveryMs);
  if (e.echoes) {
    unsigned hz = PulseScreen::echoHz(e.echoMm);
    playTone(hz, hz, PulseScreen::kEchoMs, false);
  }

  if (now - lastFrame >= kFrameMs) {
    lastFrame = now;
    char status[24];
    if (rate > 0) snprintf(status, sizeof status, "%.1f reports/s", rate);
    else strcpy(status, "no data");
    screen->draw(now, firmware, status);
    pushCanvas();
  }
}
