#!/usr/bin/env python3
"""Key-driven station-stop program for the IMPLEMENTATION on the RPi5 lane: the counterpart of `orig_physics_probe.sh ... stopsta[:VARIANT]`.

Runs next to the game inside rpi5_perf.sh (DRIVER=tools/lane/impl_stop_probe.py). Start the game with
`-autostart=0:1 -undead -debugdata` (Yamanote 01 from Osaki), DGF_DEBUG_PERIOD=1 (one overlay line per sim frame) and DGF_ARRIVE_DBG=1 (the
`[arrive]` line of the judged frame: speed in km/h, runMove, distStop, gc/bk, mode). The program is the original's:
P5 to 55 km/h, coast, B1 timed (the original's measured B1 stopping table). VARIANT roll (default): B1 down to 3.2 km/h ~14 m short, brake
released, the train rolls through the window under the rolling resistance alone and stops there (no power inside the 50 m ReAccessNear zone);
creep: B1 stop 12 m short, standstill 5 s, release, P1 creep into the window at 1.5-2.6 km/h and B1 at DistStop 0.5 m; over: B1 timed to stop 8 m past.
After the stop the driver only watches the mode / cond words of the overlay (the station-result walk, the departure) and logs every change.

  impl_stop_probe.py DISPLAY CONSOLE_LOG OUT_DIR [unused]      (PROBE_PROGRAM=stopsta:over selects the variant, an env word of rpi5_perf.sh)

drive.log lines: `<wall s> <event>`; the per-frame record is the console log (impl_console_to_csv.py).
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
VARIANT = (os.environ.get("PROBE_PROGRAM", "stopsta").partition(":")[2] or "roll")
RE = re.compile(r"\[(\d+)\] speed=\s*([-\d.]+) km/h, notch=(-?\d+), brake=(-?\d+), runDist=\s*([-\d.]+) m, distStop=\s*([-\d.]+), "
                r"life=(-?\d+)/100, gsensor=\s*([-\d.]+).*?mode=(-?\d+) staStart=(-?\d+) cond=0x([0-9a-f]+).*?move=\s*([-\d.]+)")
T0 = time.time()

# B1 steady stopping distance (m) from a speed (km/h): the original's own B1 run (tools/lane/orig_physics_probe.sh `fixed`, phys7).
B1_TBL = [(0.0, 0.0), (0.5, 0.03), (1.0, 0.13), (1.5, 0.32), (2.0, 0.57), (2.5, 0.92), (3.0, 1.32), (4.0, 2.43), (5.0, 3.80),
          (6.0, 5.60), (8.0, 9.89), (10.0, 15.70), (15.0, 35.41), (20.0, 63.01), (25.0, 98.20), (30.0, 140.81), (35.0, 191.16),
          (40.0, 248.77), (45.0, 313.28), (49.76, 383.5), (55.0, 468.5), (60.0, 559.5)]
B1_LAG_S = 0.65


def b1_dist(v):
    for (v0, d0), (v1, d1) in zip(B1_TBL, B1_TBL[1:]):
        if v <= v1:
            return d0 + (d1 - d0) * (v - v0) / (v1 - v0) + v / 3.6 * B1_LAG_S
    return B1_TBL[-1][1] + v / 3.6 * B1_LAG_S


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
            fr, v, n, b, rd, ds, life, g, mode, sta, cond, mv = m.groups()
            cur = dict(frame=int(fr), v=float(v), n=int(n), b=int(b), rd=float(rd), ds=float(ds), life=int(life), g=float(g),
                       mode=int(mode), sta=int(sta), cond=int(cond, 16), mv=float(mv))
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
        time.sleep(0.02)
        s = refresh() or s
        if pred(s):
            return s
    say("TIMEOUT %s: %s" % (label, s))
    return s


def set_brake(n):
    """Brake lever to exactly step n with single taps (the implementation steps the lever once per key edge)."""
    for _ in range(40):
        s = refresh()
        if s and s["b"] == n:
            return s
        b0 = s["b"] if s else 0
        k = "bracketright" if (s is None or b0 < n) else "bracketleft"
        subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
        t0 = time.time()
        while time.time() - t0 < 4.0:
            time.sleep(0.02)
            s = refresh() or s
            if s["b"] != b0:
                break
        subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
        time.sleep(0.2)
    return refresh()


def set_notch(n):
    for _ in range(6):
        s = refresh()
        if s and s["n"] == n:
            return s
        key(str(n))
        time.sleep(0.2)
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

say("program stopsta:%s: P5 to 55, coast, B1 timed for a stop ~%s" % (VARIANT, "8 m past the line" if VARIANT == "over" else ("14 m short (roll)" if VARIANT == "roll" else "12 m short")))
set_notch(5)
s = until(lambda s: s["v"] >= 55.0 or s["mode"] != 2, 9000, "P5 to 55")
set_notch(0)
aim = -8.0 if VARIANT == "over" else (9.5 if VARIANT == "roll" else 12.0)
s = until(lambda s: s["ds"] <= aim + b1_dist(s["v"]) or s["mode"] != 2, 40000, "coast to the B1 point")
say("B1 from %.3f km/h distStop %.1f (aim %.1f)" % (s["v"], s["ds"], aim))
set_brake(1)
if VARIANT == "roll":
    s = until(lambda s: s["v"] <= 3.2 or s["mode"] != 2, 12000, "B1 down to 3.2 km/h")
    say("release B1 at %.3f km/h distStop %.1f mode %d" % (s["v"], s["ds"], s["mode"]))
    set_brake(0)
    s = until(lambda s: (s["cond"] & 0x100) != 0 or s["mode"] != 2, 40000, "roll to the judged stop")
    say("rolled: v %.4f distStop %.1f mode %d cond %#x" % (s["v"], s["ds"], s["mode"], s["cond"]))
else:
    s = until(lambda s: s["mv"] == 0.0 or s["mode"] != 2, 12000, "B1 to standstill")
    say("B1 standstill distStop %.1f mode %d cond %#x" % (s["ds"], s["mode"], s["cond"]))
if VARIANT == "creep" and s["mode"] == 2 and s["ds"] > 5.5:
    until(lambda s: False, 300, "standstill 5 s")
    s = refresh()
    say("standstill 5 s done: mode %d cond %#x distStop %.1f" % (s["mode"], s["cond"], s["ds"]))
    if s["mode"] == 2 and s["ds"] > 5.5:
        set_brake(0)
        until(lambda s: False, 60, "release")
        say("creep start distStop %.1f" % refresh()["ds"])
        set_notch(1)
        t0 = time.time()
        while time.time() - t0 < 1800:
            s = refresh()
            if s["mode"] != 2 or s["ds"] <= 0.5:
                break
            if s["v"] >= 2.6 and s["n"] != 0:
                set_notch(0)
            elif s["v"] < 1.5 and s["n"] == 0:
                set_notch(1)
            time.sleep(0.02)
        s = refresh()
        say("B1 at %.3f km/h distStop %.2f mode %d" % (s["v"], s["ds"], s["mode"]))
        set_notch(0)
        set_brake(1)

# tail: log every mode / cond change for TAIL seconds of wall time (the departure waits for a key: tap Return like the original's probe)
TAIL = float(os.environ.get("STOP_TAIL_WALL", "600"))
t0 = time.time()
last = None
judged_t = None
last_ret = 0.0
while time.time() - t0 < TAIL:
    s = refresh()
    if s is not None and (s["mode"], s["cond"]) != last:
        say("frame %d mode %d cond %#x v %.4f distStop %.2f sta %d" % (s["frame"], s["mode"], s["cond"], s["v"], s["ds"], s["sta"]))
        last = (s["mode"], s["cond"])
        if judged_t is None and (s["cond"] & 0x100):
            judged_t = time.time()
    if judged_t is not None and s["mode"] != 2 and time.time() - judged_t > 45 and time.time() - last_ret > 8:
        last_ret = time.time()
        say("Return tap in mode %d" % s["mode"])
        key("Return", 0.15)
    if judged_t is not None and s["mode"] == 2 and (s["cond"] & 1) and time.time() - judged_t > 20:
        break
    time.sleep(0.02)
say("end: %s" % refresh())
sys.exit(0)
