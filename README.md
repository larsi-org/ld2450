# ld2450

An Arduino library for the Hi-Link **HLK-LD2450**, a 24 GHz radar that tracks up to three
people at once, each with a position and a speed, about ten times a second. Two examples show
them on a [Cheap Yellow Display](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display)
(`ESP32-2432S028R`): **CydTracker** as a map seen from above with trails and direction arrows,
**PulseTracker** as a motion tracker with a sweeping pulse, blips and sound.

![CydTracker in demo mode](https://raw.githubusercontent.com/larsi-org/ld2450/main/extras/tracker.png)
![PulseTracker in demo mode](https://raw.githubusercontent.com/larsi-org/ld2450/main/extras/pulse.gif)

Not yet tested with a radar: the parser is tested on the desktop against the frames in the
radar's manual (`test/`), and both examples' demo modes run made-up targets through the same
screen code.

**Full write-up:** https://larsi.org/make/scanners/ld2450/

## The radar

- 5 V supply, serial lines at 3.3 V, 256000 baud 8N1 by default.
- Field: about 120 degrees wide (+-60) and 6 m deep.
- Each target: `x` sideways and `y` straight out, in mm; `speed` in cm/s along the line of sight
  (+ moving away, - coming closer); the distance resolution in mm. An empty slot reads as
  `present() == false`. `distance()` and `angle()` (degrees from straight ahead, + toward +x) are
  worked out from x and y.
- Which side is +x, seen from behind the radar, is still to be checked on the bench.
- The slots are the radar's own tracking: whether a person keeps their slot when people cross or
  come close is still to be seen on the bench.
- Bluetooth is on out of the box, for Hi-Link's HLKRadarTool app.

## Using the library

```cpp
#include <LD2450.h>

LD2450 radar;

void setup() {
  Serial2.setRxBufferSize(512);
  Serial2.begin(256000, SERIAL_8N1, 27, 22);  // RX from the radar's TX, TX to its RX
  radar.begin(Serial2);
}

void loop() {
  if (radar.update()) {
    for (int i = 0; i < LD2450::kTargets; i++) {
      const LD2450Target &t = radar.target(i);
      if (t.present()) Serial.printf("%d: %d mm, %d mm, %d cm/s\n", i + 1, t.x, t.y, t.speed);
    }
  }
}
```

`update()` never blocks: it reads what is waiting and returns true when a new report came in.
`lastReportMillis()` tells when the last one came.

Settings, each sent between the radar's "enable configuration" and "end configuration" and
waiting up to 500 ms per command for its answer:

| Call | Does |
|---|---|
| `setMultiTarget(bool)`, `readMultiTarget(bool &)` | multi-target (the default) or single-target tracking |
| `setBluetooth(bool)` | Bluetooth on or off, after `restart()` |
| `restart()` | restarts the radar (about 2.3 s without reports) |
| `factoryReset()` | factory settings, after `restart()` |
| `readFirmwareVersion(char *, size_t)` | e.g. `2.04.23101915`, as the app shows it |

Any other command (zones, baud rate): `beginConfig()`, `sendCommand(code, value, length)`,
`endConfig()`; the answer's data is in `lastAck().ackData()`.

`LD2450Parser` (`src/LD2450Parser.h`) is the protocol alone, without Arduino code: `feed()` one
byte at a time, then read the targets or the last answer. Its header describes the frames.

`LD2450Demo::targets(seconds, out)` (`src/LD2450Demo.h`) gives three made-up people for trying a
sketch without a radar.

## CydTracker

`examples/CydTracker`: board **ESP32 Dev Module** (`esp32:esp32:esp32`); needs Adafruit GFX
Library and Adafruit ILI9341.

| LD2450 | CYD |
|---|---|
| TX | GPIO27 (CN1) |
| RX | GPIO22 (CN1) |
| 5V | VIN (P1, the USB's 5 V) |
| GND | GND (CN1 or P1) |

GPIO35 (P3) can take the radar's TX instead of GPIO27; it is input only, which is all it needs.

The screen (320 x 240, landscape): the radar at the bottom center, its field as a fan with arcs
every meter, each target a dot in its own color with a 3-second fading trail and an arrow to where
it will be in a second. The radar gives only the speed toward or away from it, so the arrow comes
from the trail: a straight line fitted through its last second of positions, which evens out the
radar's jitter; below 0.2 m/s there is none. A jump faster than anyone walks starts a new trail,
so a slot that changes hands is not drawn as one path. The top lines give
each target's distance, angle and speed; the top right the firmware version (or `no answer`) and
the reports per second (or `no data`). Targets disappear when no report has come for a second.
The picture is drawn into an 8-bit canvas (75 KB) and sent to the screen whole, so it does not
flicker.

Settings at the top of the sketch: `kDemo` (made-up targets, no radar needed), `kMirror` (swap
left and right), `kLogSerial` (one line per report on Serial at 115200), `kRotation`.

## PulseTracker

`examples/PulseTracker`: the same board, libraries and wiring as CydTracker, plus a small 8 ohm
speaker on the CYD's speaker connector (GPIO26 drives the board's amplifier) for the sound.

A motion tracker in green on black. Every second a pulse leaves the radar and sweeps out to the
6 m edge in 0.7 seconds, a bright front with a fading wake. A person is not shown all the time:
when the front reaches them, a blip lights up where they are at that moment and fades until the
next pulse finds them again. As a pulse leaves, the speaker gives a ping that sounds like a drum,
a double knock (two 20 ms knocks 55 ms apart, each falling from 180 to 110 Hz as it fades), and
it echoes for every person the front reaches, a short ping like sonar that fades over 30 ms,
higher the nearer they are (2000 Hz at the radar down to 800 Hz at 6 m), so the time from ping to
echo is the distance too. The sound runs in its own task on the other core, so sending a frame
does not hold it up. Large digits give the nearest blip's distance, with the number of contacts
under them. The radar still reports ten times a second; the pulse only decides when a position is
shown. About 30 frames a second: a whole frame takes about 31 ms to send at the display's 40 MHz.

Settings: `kDemo`, `kMirror`, `kRotation` as in CydTracker, `kSound` and `kVolume` (the PWM duty
out of 1023; 512 is the loudest).

## Tests and tools

- `test/ld2450_test.cpp`: the parser on the desktop, against the manual's frames, broken and
  mixed streams and the command encoder:
  `g++ -std=c++17 -Wall -Isrc test/ld2450_test.cpp src/LD2450Parser.cpp -o /tmp/ld2450_test && /tmp/ld2450_test`
- `tools/render/render.py tracker|pulse <out dir> [seconds ...] [--mirror] [--video START-END]`:
  an example's screen as PNGs, drawn by the sketch's own code compiled for the desktop with the
  demo targets; `--video` adds a GIF and an MP4 of that stretch, PulseTracker's with its pings
  and echoes as the speaker plays them. Needs g++, Pillow, the esp32 board package and Adafruit
  GFX Library, and ffmpeg for the MP4.

## License

MIT, see `LICENSE`.
