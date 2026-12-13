// Arduino.h
// Desktop stand-in for the ESP32 Arduino core: just what Adafruit GFX and CydTracker's drawing use.
#pragma once
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include "pgmspace.h"
#include "stdlib_noniso.h"
#include "WString.h"
#include "Print.h"
using std::min;
using std::max;
typedef bool boolean;
typedef uint8_t byte;
#define _swap_int16_t(a, b) { int16_t t = a; a = b; b = t; }
#define DEG_TO_RAD 0.017453292519943295769236907684886
#define radians(deg) ((deg) * DEG_TO_RAD)
