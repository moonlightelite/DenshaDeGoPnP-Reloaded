#!/usr/bin/env python3
"""Key-driven (xdotool) driver for the IMPLEMENTATION on the RPi5 lane; no teleport, no attract autopilot.

Runs next to the game inside rpi5_perf.sh (DRIVER=tools/lane/impl_drive.py). The game is started with
`-autostart=0:1 -undead -debugdata` and DGF_DEBUG_PERIOD=6; this script follows the -debugdata overlay lines in the
console log ("[frame] speed= .. km/h, notch=, brake=, runDist= .. m, distStop=, ...") and presses the controller keys
the way the original's driver (orig_inplay_robust.sh) does: P5 / N / ] / [ / backslash, Return at standstill.

  impl_drive.py DISPLAY CONSOLE_LOG OUT_DIR [STOPS]

Controller (speeds in m/s from the km/h overlay): cruise at VCRUISE, stop at every scheduled stop mark (distStop, metres
to the next stop; runDist is cumulative here) with the original driver's planned-speed profile va = sqrt(2 a rem).
STOPS = number of station stops to serve before the driver idles (default 2: Shinagawa, Tamachi).
The key hold is 0.5 s: the game samples the keyboard once per loop iteration (about 4 per second on llvmpipe).
"""
import math
import os
import re
import subprocess
import sys
import time

DISP, CONSOLE, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
STOPS = int(sys.argv[4]) if len(sys.argv) > 4 else 2
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "drive.log"), "w")
V_CRUISE = float(os.environ.get("VCRUISE", "16.5"))   # m/s (59.4 km/h)
A_SERV = float(os.environ.get("ASERV", "0.6"))
BMAX = int(os.environ.get("BMAX", "3"))
END_AFTER = float(os.environ.get("END_AFTER", "700"))   # metres after the last served stop, then the driver ends the run
END_RD = float(os.environ.get("END_RD", "0"))   # cumulative runDist at which the driver ends the run (0 = off)
HOLD = float(os.environ.get("KEYHOLD", "0.5"))
RE = re.compile(r"\[(\d+)\] speed=\s*([-\d.]+) km/h, notch=(-?\d+), brake=(-?\d+), runDist=\s*([-\d.]+) m, distStop=\s*([-\d.]+), "
                r"life=(-?\d+)/100.*?station=(-?\d+).*?mode=(-?\d+) staStart=(-?\d+)")


def say(msg):
    LOG.write("%.1f %s\n" % (time.time() - T0, msg))
    LOG.flush()


SHOT_EVERY = float(os.environ.get("SHOT_EVERY", "0"))   # seconds between scrot captures of the private display (0 = off)
_last_shot = [0.0]
_shot_n = [0]


def maybe_shot(s):
    """Screenshot the private display every SHOT_EVERY seconds; the file name carries the run state (frame, runDist, phase)."""
    if SHOT_EVERY <= 0 or time.time() - _last_shot[0] < SHOT_EVERY:
        return
    _last_shot[0] = time.time()
    _shot_n[0] += 1
    name = "shot_%03d_f%d_rd%d_m%d_s%d.png" % (_shot_n[0], s["frame"], int(s["rd"]), s["mode"], s["sta"])
    subprocess.run(["scrot", "-o", os.path.join(OUT, name)], env=ENV, capture_output=True, timeout=20)


def xdo(*a):
    return subprocess.run(["xdotool", *a], env=ENV, capture_output=True, text=True, timeout=10).stdout


def key(k, hold=HOLD):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)


_pos = 0


def latest():
    """The newest overlay sample (dict) in the console log, or None."""
    global _pos
    last = None
    try:
        with open(CONSOLE, "rb") as f:
            f.seek(_pos)
            data = f.read()
            _pos = f.tell() if not data else _pos + len(data)
    except OSError:
        return None
    for line in data.decode("latin-1").splitlines():
        m = RE.search(line)
        if m:
            fr, v, n, b, rd, ds, life, st, mode, sta = m.groups()
            last = dict(frame=int(fr), v=float(v) / 3.6, kmh=float(v), n=int(n), b=int(b), rd=float(rd), ds=float(ds),
                        life=int(life), station=int(st), mode=int(mode), sta=int(sta))
    return last


T0 = time.time()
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

s = None
cur = None


def refresh():
    global cur
    n = latest()
    if n:
        cur = n
    return cur


# wait for the run to reach Run mode (mode 2, staStart 4)
while True:
    refresh()
    if cur and cur["mode"] == 2 and cur["sta"] == 4:
        break
    time.sleep(1)
say("run live: %s" % cur)
key("0")
key("backslash")
for _ in range(9):
    key("bracketleft", 0.4)
    time.sleep(0.2)
say("brake released: %s" % refresh())

served = 0
since_serve = 0.0       # metres driven since the last station sequence ended
prev_rd = None
last_stop_mark = None
leg_base = 0.0
idle_at = None
phase = "drive"
t_phase = time.time()
while True:
    time.sleep(0.25)
    s = refresh()
    if not s:
        continue
    v, n, b, rd, ds = s["v"], s["n"], s["b"], s["rd"], s["ds"]
    maybe_shot(s)
    if prev_rd is not None and 0.0 <= rd - prev_rd < 50.0:
        since_serve += rd - prev_rd
    prev_rd = rd
    if END_RD > 0 and rd >= END_RD:
        say("done: rd %.0f >= END_RD %.0f: %s" % (rd, END_RD, s))
        sys.exit(0)
    if served >= STOPS and since_serve > END_AFTER:
        say("done: %d stops served, %.0f m driven since the last one: %s" % (served, since_serve, s))
        sys.exit(0)
    if not os.path.isdir("/proc/%d" % os.getppid()) and False:
        break
    # station sequence at standstill: anything but the live Run state
    if v < 0.05 and (s["mode"] != 2 or s["sta"] != 4):
        if phase != "station":
            phase = "station"
            t_phase = time.time()
            say("station sequence: %s" % s)
        if time.time() - t_phase > 3 and int(time.time() - t_phase) % 4 == 0:
            key("Return")
            say("Return: %s" % s)
        continue
    if phase == "station":
        phase = "drive"
        served += 1
        since_serve = 0.0
        say("back in Run (served %d): %s" % (served, s))
        key("0")
        key("backslash")
        for _ in range(9):
            key("bracketleft", 0.4)
            time.sleep(0.2)
        say("released: %s" % refresh())
        continue
    if served >= STOPS:
        # no more stops to serve: coast on at cruise, no braking (the harness captures by distance)
        rem = 1e9
    else:
        rem = ds - 0.3
    # a stop mark behind us (negative distance at speed) means the next mark is the next ds: keep cruising
    caps = [V_CRUISE]
    margin = 0.3
    va = min(V_CRUISE, math.sqrt(2 * A_SERV * max(rem - margin, 0.0))) if rem < 1e8 else V_CRUISE
    if rem > 1.0:
        va = max(va, 1.0 if rem > 4.0 else 0.0)
    act = ""
    if rem <= 0.7 and v > 0.2 and v <= 2.2:
        key("bracketright"); act = "B+"
    elif rem <= 0.7 and v > 2.2:
        key("backslash"); act = "EB"
    elif b > 0 and v < va * 0.95 and rem > 6.0:
        key("bracketleft"); act = "B-"
    elif v < va - 0.3 and n < 5 and b == 0:
        key("5"); act = "P5"
    elif v > va + 0.17 and n > 0:
        key("0"); act = "N"
    elif v > va + 0.17 and b < (BMAX if v > 2.2 else 8):
        key("bracketright"); act = "B+"
    elif v < va * 0.85 and b > 0:
        key("bracketleft"); act = "B-"
    say("f=%d v=%.2f n=%d b=%d rd=%.1f ds=%.1f rem=%.1f va=%.2f life=%d act=%s" % (s["frame"], v, n, b, rd, ds, rem, va, s["life"], act))
