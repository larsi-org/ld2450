#!/usr/bin/env python3
# render.py
# MIT License
# https://opensource.org/licenses/MIT
# Copyright (c) 2026, Lars Schumann
#
# Renders an example's screen with the sketch's own drawing code compiled for the desktop
# (render.cpp), fed with the demo targets:
#   tools/render/render.py tracker|pulse <out dir> [seconds ...] [--mirror] [--video START-END]
# writes <out dir>/<screen>-<seconds>.png for each time into the demo (default 12 and 40), plus
# <screen>-stopped.png, the screen after the reports stopped. --video START-END (seconds) also
# writes <screen>.gif and <screen>.mp4 of that stretch at 25 frames a second, the MP4 at twice the
# size and, for pulse, with the knocks and echoes the sketch plays (square waves like the CYD's PWM).
#
# Needs g++, Pillow, ffmpeg for the MP4, and what the Arduino build uses: the esp32 board package
# (its core's String and Print are compiled in; ESP32_CORE overrides where it is found) and Adafruit
# GFX Library next to this library. Builds into tools/render/build/.
import glob
import math
import os
import shutil
import struct
import subprocess
import sys
import wave

from PIL import Image

here = os.path.dirname(os.path.abspath(__file__))
repo = os.path.dirname(os.path.dirname(here))
libs = os.path.dirname(repo)
sketches = [os.path.join(repo, 'examples', name) for name in ('CydTracker', 'PulseTracker')]
build = os.path.join(here, 'build')
FPS = 25
RATE = 22050


def find_core():
    if os.environ.get('ESP32_CORE'):
        return os.environ['ESP32_CORE']
    cores = glob.glob(os.path.expanduser('~/.arduino15/packages/esp32/hardware/esp32/*/cores/esp32'))
    if not cores:
        sys.exit('no esp32 core found; set ESP32_CORE')
    return sorted(cores, key=lambda p: [int(n) for n in p.split('/')[-3].split('.')])[-1]


def run(cmd):
    subprocess.run(cmd, check=True)


def compile_renderer():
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
             '-I' + core_copy, '-I' + os.path.join(repo, 'src'), '-I' + gfx] + ['-I' + s for s in sketches]
    for f in glob.glob(os.path.join(obj, '*.o')):
        os.remove(f)
    objects = []
    sources = [os.path.join(core_copy, 'WString.cpp'), os.path.join(core_copy, 'Print.cpp'),
               os.path.join(gfx, 'Adafruit_GFX.cpp'), os.path.join(repo, 'src', 'LD2450Parser.cpp'),
               os.path.join(sketches[0], 'TrackerScreen.cpp'), os.path.join(sketches[1], 'PulseScreen.cpp')]
    for src in sources:
        o = os.path.join(obj, os.path.basename(src) + '.o')
        run(['g++'] + flags + ['-c', src, '-o', o])
        objects.append(o)
    for src in [os.path.join(core_copy, 'stdlib_noniso.c'), os.path.join(here, 'shim', 'itoa.c')]:
        o = os.path.join(obj, os.path.basename(src) + '.o')
        run(['gcc', '-w', '-I' + os.path.join(here, 'shim'), '-I' + core_copy, '-c', src, '-o', o])
        objects.append(o)
    exe = os.path.join(build, 'render')
    run(['g++'] + flags + [os.path.join(here, 'render.cpp')] + objects + ['-o', exe])
    return exe


def frames(exe, screen, start, end, mirror, prefix):
    for f in glob.glob(prefix + '-*.ppm'):
        os.remove(f)
    run([exe, screen, str(start), str(end), str(FPS), '1' if mirror else '0', prefix])
    return sorted(glob.glob(prefix + '-*.ppm'))


def write_tones(tones_path, seconds, wav_path):
    # Each tone plays count times, every ms apart, and stops when the next one starts, as on the
    # CYD, where a new tone replaces the one playing. A sweep steps its pitch once a cycle (start
    # Hz times (end/start) to the fraction of its length gone) and a fading tone falls to silence.
    events = []
    with open(tones_path) as f:
        for line in f:
            events.append(tuple(int(v) for v in line.split()))
    samples = [0.0] * int(seconds * RATE)
    edge_len = int(0.003 * RATE)
    for k, (ms, hz0, hz1, length, fade, count, every) in enumerate(events):
        cut = events[k + 1][0] if k + 1 < len(events) else seconds * 1000
        for r in range(count):
            begin = ms + r * every
            stop = min(begin + length, cut)
            if stop <= begin:
                break
            a, b = int(begin * RATE / 1000), min(len(samples), int(stop * RATE / 1000))
            n = a
            while n < b:
                f = (n - a) / (length * RATE / 1000)
                hz = hz0 * (hz1 / hz0) ** f
                level = 1.0 - f if fade else 1.0
                period = max(1, round(RATE / hz))
                for m in range(n, min(b, n + period)):
                    square = 1.0 if m - n < period / 2 else -1.0
                    edge = min(1.0, (m - a) / edge_len, (b - m) / edge_len)
                    samples[m] = 0.25 * level * square * edge
                n += period
    with wave.open(wav_path, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b''.join(struct.pack('<h', int(s * 32767)) for s in samples))


def main():
    argv = sys.argv[1:]
    mirror = '--mirror' in argv
    argv = [a for a in argv if a != '--mirror']
    video = None
    if '--video' in argv:
        i = argv.index('--video')
        video = [float(v) for v in argv[i + 1].split('-')]
        del argv[i:i + 2]
    if len(argv) < 2 or argv[0] not in ('tracker', 'pulse'):
        sys.exit('usage: render.py tracker|pulse <out dir> [seconds ...] [--mirror] [--video START-END]')
    screen, out = argv[0], argv[1]
    times = argv[2:] or ['12', '40']
    os.makedirs(out, exist_ok=True)
    exe = compile_renderer()
    prefix = os.path.join(build, screen)

    for name, start in [(t, t) for t in times] + [('stopped', '-' + times[-1])]:
        ppm = frames(exe, screen, start, start.lstrip('-'), mirror, prefix)[0]
        png = os.path.join(out, '%s-%s.png' % (screen, name))
        Image.open(ppm).save(png, optimize=True)
        os.remove(ppm)
        print(png)

    if video:
        start, end = video
        ppms = frames(exe, screen, start, end, mirror, prefix)
        images = [Image.open(p).convert('P', palette=Image.ADAPTIVE, colors=64) for p in ppms]
        gif = os.path.join(out, screen + '.gif')
        images[0].save(gif, save_all=True, append_images=images[1:], duration=1000 // FPS, loop=0, optimize=True)
        print(gif)
        mp4 = os.path.join(out, screen + '.mp4')
        cmd = ['ffmpeg', '-y', '-loglevel', 'error', '-framerate', str(FPS), '-i', prefix + '-%04d.ppm']
        if screen == 'pulse':
            wav = prefix + '.wav'
            write_tones(prefix + '.tones', len(ppms) / FPS, wav)
            cmd += ['-i', wav, '-c:a', 'aac', '-b:a', '96k']
        cmd += ['-vf', 'scale=640:480:flags=neighbor', '-c:v', 'libx264', '-pix_fmt', 'yuv420p', '-crf', '20',
                '-movflags', '+faststart', mp4]
        run(cmd)
        print(mp4)
        for p in ppms:
            os.remove(p)


if __name__ == '__main__':
    main()
