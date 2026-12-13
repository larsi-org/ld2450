#!/usr/bin/env python3
# render.py
# MIT License
# https://opensource.org/licenses/MIT
# Copyright (c) 2026, Lars Schumann
#
# Renders CydTracker's screen as 320 x 240 PNGs with the sketch's own drawing code compiled for the
# desktop (render.cpp), fed with the demo targets:
#   tools/render/render.py <out dir> [seconds ...] [--mirror]
# writes <out dir>/tracker-<seconds>.png for each time into the demo (default 12 and 40), plus
# tracker-stopped.png, the screen after the reports stopped.
#
# Needs g++, Pillow, and what the Arduino build uses: the esp32 board package (its core's String
# and Print are compiled in; ESP32_CORE overrides where it is found) and Adafruit GFX Library next
# to this library. Builds into tools/render/build/.
import glob
import os
import shutil
import subprocess
import sys

from PIL import Image

here = os.path.dirname(os.path.abspath(__file__))
repo = os.path.dirname(os.path.dirname(here))
libs = os.path.dirname(repo)
sketch = os.path.join(repo, 'examples', 'CydTracker')
build = os.path.join(here, 'build')


def find_core():
    if os.environ.get('ESP32_CORE'):
        return os.environ['ESP32_CORE']
    cores = glob.glob(os.path.expanduser('~/.arduino15/packages/esp32/hardware/esp32/*/cores/esp32'))
    if not cores:
        sys.exit('no esp32 core found; set ESP32_CORE')
    return sorted(cores, key=lambda p: [int(n) for n in p.split('/')[-3].split('.')])[-1]


def run(cmd):
    subprocess.run(cmd, check=True)


def main():
    args = [a for a in sys.argv[1:] if a != '--mirror']
    mirror = '--mirror' in sys.argv[1:]
    if not args:
        sys.exit('usage: render.py <out dir> [seconds ...] [--mirror]')
    out = args[0]
    times = args[1:] or ['12', '40']
    os.makedirs(out, exist_ok=True)

    # The core's String and Print as they are (not copied into this repo: LGPL).
    core = find_core()
    core_copy = os.path.join(build, 'core')
    obj = os.path.join(build, 'obj')
    os.makedirs(core_copy, exist_ok=True)
    os.makedirs(obj, exist_ok=True)
    for f in ['WString.h', 'WString.cpp', 'Print.h', 'Print.cpp', 'Printable.h', 'stdlib_noniso.h',
              'stdlib_noniso.c', 'pgmspace.h']:
        shutil.copy(os.path.join(core, f), core_copy)
    gfx = os.path.join(libs, 'Adafruit_GFX_Library')
    flags = ['-std=gnu++17', '-w', '-DARDUINO=10607', '-DESP32', '-I' + os.path.join(here, 'shim'),
             '-I' + core_copy, '-I' + os.path.join(repo, 'src'), '-I' + gfx, '-I' + sketch]
    objects = []
    for src in [os.path.join(core_copy, 'WString.cpp'), os.path.join(core_copy, 'Print.cpp'),
                os.path.join(gfx, 'Adafruit_GFX.cpp'), os.path.join(repo, 'src', 'LD2450Parser.cpp'),
                os.path.join(sketch, 'TrackerScreen.cpp')]:
        o = os.path.join(obj, os.path.basename(src) + '.o')
        run(['g++'] + flags + ['-c', src, '-o', o])
        objects.append(o)
    for src in [os.path.join(core_copy, 'stdlib_noniso.c'), os.path.join(here, 'shim', 'itoa.c')]:
        o = os.path.join(obj, os.path.basename(src) + '.o')
        run(['gcc', '-w', '-I' + os.path.join(here, 'shim'), '-I' + core_copy, '-c', src, '-o', o])
        objects.append(o)
    exe = os.path.join(build, 'render')
    run(['g++'] + flags + [os.path.join(here, 'render.cpp')] + objects + ['-o', exe])

    for name, seconds in [(t, t) for t in times] + [('stopped', '-' + times[-1])]:
        ppm = os.path.join(build, 'tracker.ppm')
        run([exe, seconds, '1' if mirror else '0', ppm])
        png = os.path.join(out, 'tracker-%s.png' % name)
        Image.open(ppm).save(png, optimize=True)
        os.remove(ppm)
        print(png)


if __name__ == '__main__':
    main()
