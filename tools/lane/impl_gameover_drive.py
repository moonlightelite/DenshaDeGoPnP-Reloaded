#!/usr/bin/env python3
"""Key driver for the game-over overlay of the IMPLEMENTATION on the RPi5 lane (next to rpi5_perf.sh DRIVER=...).

  impl_gameover_drive.py DISPLAY CONSOLE_LOG OUT_DIR [ignored]

The game runs `-autostart=0:1 -debugdata` with DGF_FORCE_LIFE0=0 (life -> 0 at the first live frame), DGF_GAMEOVER_DBG=1
(one `[gmover]` line per overlay frame: main / title / cursor state and the counters) and DGF_FIXED_DT_MS=17 (one sim
frame per loop). The driver presses Return through the departure intro until the run is live (mode 2, staStart 4), then
follows the `[gmover]` lines: when the prompt rests (main state 2, yes/no faded in, cursor still) it presses Down, Up and
then, for OUTCOME=yes|no, decides (Return; "no" after a Down). OUTCOME=none stops after the toggles.
It scrots the private display every SHOT_EVERY seconds with the overlay counters in the file name.
"""
import os
import re
import subprocess
import sys
import time

DISP, CONSOLE, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
OUTCOME = os.environ.get("OUTCOME", "none")
SHOT_EVERY = float(os.environ.get("SHOT_EVERY", "0"))
HOLD = float(os.environ.get("KEYHOLD", "0.6"))
MAXWAIT = float(os.environ.get("MAXWAIT", "900"))
TOGGLE_WAIT = float(os.environ.get("TOGGLE_WAIT", "12"))   # seconds between the key presses: the cursor animation (10 sim frames) must have settled
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "drive.log"), "w")
T0 = time.time()
RE_FRAME = re.compile(r"\[(\d+)\] speed=\s*([-\d.]+) km/h.*?mode=(-?\d+) staStart=(-?\d+)")
RE_GM = re.compile(r"\[gmover\] loop=(\d+) main=(\d+) title=(\d+) cur=(\d+) sel=(\d+) contMde=(\d+) contFrm=(\d+) tone=(\d+) toneFrm=(\d+)")


def say(msg):
    LOG.write("%.1f %s\n" % (time.time() - T0, msg))
    LOG.flush()


def xdo(*a):
    return subprocess.run(["xdotool", *a], env=ENV, capture_output=True, text=True, timeout=10).stdout


def key(k, hold=HOLD):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)


_pos = [0]
cur = {"mode": -1, "sta": -1, "gm": None}


def refresh():
    try:
        with open(CONSOLE, "rb") as f:
            f.seek(_pos[0])
            data = f.read()
            _pos[0] += len(data)
    except OSError:
        return
    for line in data.decode("latin-1").splitlines():
        m = RE_FRAME.search(line)
        if m:
            cur["mode"], cur["sta"] = int(m.group(3)), int(m.group(4))
        g = RE_GM.search(line)
        if g:
            cur["gm"] = tuple(int(x) for x in g.groups())


def snap(name):
    """A scrot of the private display named after the overlay counters (the idle states of the prompt)."""
    gm = cur["gm"] or (0,) * 9
    subprocess.run(["scrot", "-o", os.path.join(OUT, "%s_l%d_s%d.png" % (name, gm[0], gm[4]))], env=ENV,
                   capture_output=True, timeout=20)


_last_shot = [0.0]
_shot_n = [0]


def maybe_shot():
    if SHOT_EVERY <= 0 or time.time() - _last_shot[0] < SHOT_EVERY:
        return
    _last_shot[0] = time.time()
    _shot_n[0] += 1
    gm = cur["gm"] or (0,) * 9
    name = "shot_%03d_l%d_m%d_t%d_c%d_s%d.png" % (_shot_n[0], gm[0], gm[1], gm[2], gm[3], gm[4])
    subprocess.run(["scrot", "-o", os.path.join(OUT, name)], env=ENV, capture_output=True, timeout=20)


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

# the departure intro: Return until the run is live (mode 2, staStart 4); the overlay starts by itself (DGF_FORCE_LIFE0)
t_ret = 0.0
while time.time() - T0 < MAXWAIT:
    refresh()
    maybe_shot()
    if cur["gm"] is not None:
        break
    if cur["mode"] == 1 and time.time() - t_ret > 4.0:
        key("Return")
        t_ret = time.time()
        say("Return (mode %d staStart %d)" % (cur["mode"], cur["sta"]))
    time.sleep(0.25)
say("overlay started: %s" % (cur["gm"],))

# wait for the resting prompt
phase = "wait"
t_phase = time.time()
decided = False
while time.time() - T0 < MAXWAIT:
    refresh()
    maybe_shot()
    gm = cur["gm"]
    if gm is None:
        time.sleep(0.25)
        continue
    loop, main, title, cur_m, sel, cont_mde = gm[0], gm[1], gm[2], gm[3], gm[4], gm[5]
    if phase == "wait" and main == 2 and cont_mde == 0 and cur_m == 0:
        phase = "toggle1"
        say("prompt rests (loop %d): Down" % loop)
        snap("idle_yes")
        key("Down")
        phase = "toggle1b"
        t_phase = time.time()
    elif phase == "toggle1b" and time.time() - t_phase > TOGGLE_WAIT:
        say("sel=%d (loop %d): Up" % (sel, loop))
        snap("idle_no")
        key("Up")
        phase = "toggle2"
        t_phase = time.time()
    elif phase == "toggle2" and time.time() - t_phase > TOGGLE_WAIT:
        say("sel=%d (loop %d)" % (sel, loop))
        snap("idle_yes2")
        if OUTCOME == "none":
            say("done (no decision)")
            break
        if OUTCOME == "no":
            key("Down")
            time.sleep(4.0)
        say("decide %s: sel=%d" % (OUTCOME, (cur["gm"] or gm)[4]))
        key("Return")
        decided = True
        phase = "after"
        t_phase = time.time()
    elif phase == "after" and time.time() - t_phase > float(os.environ.get("AFTER_S", "120")):
        say("done after the decision")
        break
    time.sleep(0.25)
say("exit: %s" % (cur,))
