#!/usr/bin/env python3
"""Key-driven physics program for the IMPLEMENTATION on the RPi5 lane (the counterpart of tools/lane/orig_physics_probe.sh).

Runs next to the game inside rpi5_perf.sh (DRIVER=tools/lane/impl_physics_probe.py). The game is started with
`-autostart=0:1 -undead -debugdata` and DGF_DEBUG_PERIOD=1 (one overlay line per sim frame); the driver follows the overlay lines in the
console log ("[frame] speed= .. km/h, notch=, brake=, runDist= .. m, distStop=, ..., gsensor=") and presses the same keys as the
original's probe: P5 from the departure, N coast, B3, release, P3, N, B6, release, P1, P5, N, B1, then a light final stop.
PROBE_PROGRAM=fixed (an environment word of rpi5_perf.sh) runs the B1 / B8 stops from 50 km/h instead.

  impl_physics_probe.py DISPLAY CONSOLE_LOG OUT_DIR [unused]

The per-frame record is the console log itself: tools/lane/impl_console_to_csv.py turns it into the probe.csv column layout
(frame, notch, brake, speed, runDist, ...) that dgf_physics_trace and physics_compare.py read.
"""
import os
import re
import subprocess
import sys
import time

DISP, CONSOLE, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "drive.log"), "w")
HOLD = float(os.environ.get("KEYHOLD", "0.6"))
RE = re.compile(r"\[(\d+)\] speed=\s*([-\d.]+) km/h, notch=(-?\d+), brake=(-?\d+), runDist=\s*([-\d.]+) m, distStop=\s*([-\d.]+), "
                r"life=(-?\d+)/100, gsensor=\s*([-\d.]+).*?mode=(-?\d+) staStart=(-?\d+)")
T0 = time.time()


def say(msg):
    LOG.write("%.1f %s\n" % (time.time() - T0, msg))
    LOG.flush()


def xdo(*a):
    return subprocess.run(["xdotool", *a], env=ENV, capture_output=True, text=True, timeout=10).stdout


_pos = 0
cur = None


def refresh():
    """Newest overlay sample in the console log."""
    global _pos, cur
    try:
        with open(CONSOLE, "rb") as f:
            f.seek(_pos)
            data = f.read()
            _pos += len(data)
    except OSError:
        return cur
    for line in data.decode("latin-1").splitlines():
        m = RE.search(line)
        if m:
            fr, v, n, b, rd, ds, life, g, mode, sta = m.groups()
            cur = dict(frame=int(fr), v=float(v), n=int(n), b=int(b), rd=float(rd), ds=float(ds), life=int(life), g=float(g),
                       mode=int(mode), sta=int(sta))
    return cur


WIN = None
while WIN is None and time.time() - T0 < 120:
    ids = xdo("search", "--name", "Densha").split()
    if ids:
        WIN = ids[0]
    else:
        time.sleep(1)
if WIN is None:
    say("error: window not found")
    sys.exit(5)
say("window %s" % WIN)


def key(k, hold=HOLD):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)


def until(pred, frames, label):
    """Wait for pred(sample) for at most `frames` sim frames."""
    s = refresh()
    while s is None:
        time.sleep(0.2); s = refresh()
    f0 = s["frame"]
    t0 = time.time()
    while s["frame"] - f0 < frames and time.time() - t0 < 3000:
        time.sleep(0.1)
        s = refresh() or s
        if pred(s):
            return s
    say("TIMEOUT %s: %s" % (label, s))
    return s


def set_brake(n):
    """Brake lever to exactly step n with single taps: the implementation steps the lever once per key edge, so tap, wait for the overlay
    to show the change, release, repeat (the original steps continuously while a bracket key is held)."""
    for _ in range(40):
        s = refresh()
        if s and s["b"] == n:
            return s
        b0 = s["b"] if s else 0
        k = "bracketright" if (s is None or b0 < n) else "bracketleft"
        subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
        t0 = time.time()
        while time.time() - t0 < 4.0:
            time.sleep(0.05)
            s = refresh() or s
            if s["b"] != b0:
                break
        subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
        time.sleep(0.4)
    return refresh()


def set_notch(n):
    for _ in range(6):
        s = refresh()
        if s and s["n"] == n:
            return s
        key(str(n))
        time.sleep(0.3)
    return refresh()


# wait for the live Run state (mode 2, staStart 4)
s = None
while True:
    s = refresh()
    if s and s["mode"] == 2 and s["sta"] == 4:
        break
    time.sleep(1)
say("run live: %s" % s)
set_notch(0)
key("backslash")
time.sleep(0.5)
set_brake(0)
say("brake released: %s" % refresh())


def guard(s):
    return s["mode"] != 2 or s["ds"] < 250.0


def finish_stop(why):
    say("final stop (%s)" % why)
    set_notch(0)
    set_brake(3)
    until(lambda s: s["v"] < 6.0, 3600, "final stop B3")
    set_brake(2)
    until(lambda s: s["v"] < 1.5, 2400, "final stop B2")
    set_brake(5)
    until(lambda s: s["v"] < 0.05, 1200, "final stop standstill")
    say("end: %s" % refresh())
    sys.exit(0)


if os.environ.get("PROBE_PROGRAM", "mixed") == "fixed":
    # The counterpart of `orig_physics_probe.sh ... fixed`: P5 to 50 km/h, N for 3 s, then ONE brake step (B1, B8) held to standstill.
    say("program fixed: B1 and B8 from 50 km/h to standstill")
    for step in (1, 8):
        set_notch(5)
        s = until(lambda s: s["v"] >= 50.0 or guard(s), 7200, "P5 to 50")
        if guard(s): finish_stop("guard fixed")
        set_notch(0)
        until(lambda s: False, 180, "coast 3 s")
        s = refresh()
        say("B%d from %.3f km/h, runDist %.2f" % (step, s["v"], s["rd"]))
        set_brake(step)
        s = until(lambda s: s["v"] <= 0.0005 or guard(s), 7200, "B%d to standstill" % step)
        say("B%d standstill runDist %.2f" % (step, s["rd"]))
        set_brake(0)
        until(lambda s: False, 180, "settle")
    finish_stop("end of program")

say("segment A: P5 from standstill")
set_notch(5)
s = until(lambda s: s["v"] >= 58.0 or guard(s), 7200, "P5 to 58")
if guard(s): finish_stop("guard A")
say("N coast from %.1f" % s["v"])
set_notch(0)
s = until(lambda s: s["v"] <= 52.0 or guard(s), 1200, "coast 58->52")
if guard(s): finish_stop("guard A2")
say("B3 from %.1f" % s["v"])
set_brake(3)
s = until(lambda s: s["v"] <= 20.0 or guard(s), 3600, "B3 down to 20")
if guard(s): finish_stop("guard A3")
set_brake(0)
until(lambda s: False, 120, "settle")

say("segment B: P3")
set_notch(3)
s = until(lambda s: s["v"] >= 42.0 or guard(s), 5400, "P3 to 42")
if guard(s): finish_stop("guard B")
set_notch(0)
until(lambda s: False, 360, "coast 6 s")
say("B6 from %.1f" % refresh()["v"])
set_brake(6)
s = until(lambda s: s["v"] <= 12.0 or guard(s), 2400, "B6 down to 12")
if guard(s): finish_stop("guard B2")
set_brake(0)
until(lambda s: False, 60, "settle")

say("segment C: P1")
set_notch(1)
s = until(lambda s: s["v"] >= 30.0 or guard(s), 5400, "P1 to 30")
if guard(s): finish_stop("guard C")
say("P5 from %.1f" % s["v"])
set_notch(5)
s = until(lambda s: s["v"] >= 45.0 or guard(s), 3600, "P5 to 45")
if guard(s): finish_stop("guard C2")
set_notch(0)
until(lambda s: False, 60, "settle")
say("B1 from %.1f" % refresh()["v"])
set_brake(1)
s = until(lambda s: s["v"] <= 30.0 or guard(s), 3600, "B1 down to 30")
set_brake(0)
finish_stop("end of program")
