#!/usr/bin/env python3
"""leg_brake_watch.py RUN_DIR - RUNS ON THE RPi5 next to a running tools/lane/orig_leg_capture.sh (own display :97 / own dgf, nothing else is touched).

The first version of orig_leg_end.py never released the brake lever at the start of a later leg (the lever stays at B1 after a stop; only the first leg's
start check releases it), so with P5 and B1 set the train stood still while the late penalties ran. This watcher presses the brake-release key
(bracketleft, held until Brake == 0) when the game is live (gc 1, mainMapMode 2), the train stands (< 0.2 km/h) and both a power notch and a brake step are set
(never at a stop: there the notch is 0). orig_leg_end.py now releases the brake itself (set_brake(0) at the start of every leg), this is only for a run that
was started with the old driver.
"""
import os
import struct
import subprocess
import sys
import time

run = sys.argv[1]
pid = int(open(os.path.join(run, "dgf.pid")).read().strip())
env = dict(os.environ, DISPLAY=":97")
fd = os.open("/proc/%d/mem" % pid, os.O_RDONLY)


def rd(addr, fmt):
    return struct.unpack("<" + fmt, os.pread(fd, 4, addr))[0]


def win():
    out = subprocess.run(["xdotool", "search", "--name", "Densha"], env=env, capture_output=True, text=True).stdout.split()
    return out[0] if out else None


def log(msg):
    print(time.strftime("%H:%M:%S"), msg, flush=True)


stuck_since = None
while os.path.isdir("/proc/%d" % pid):
    try:
        gc, mode, brake, notch, speed = rd(0x6d74cc, "I"), rd(0x6d74d4, "I"), rd(0x6d1a3c, "I"), rd(0x6d1a44, "I"), rd(0x6d2470, "f")
    except OSError:
        time.sleep(2)
        continue
    stuck = gc == 1 and mode == 2 and speed < 0.2 and brake != 0 and notch != 0
    if stuck:
        stuck_since = stuck_since or time.time()
        if time.time() - stuck_since > 4:      # the driver gets 4 s of its own chance first
            w = win()
            log("release the brake: brake %d notch %d speed %.3f" % (brake, notch, speed))
            if w:
                subprocess.run(["xdotool", "keydown", "--window", w, "bracketleft"], env=env, capture_output=True, timeout=5)
                t0 = time.time()
                while time.time() - t0 < 6 and rd(0x6d1a3c, "I") != 0:
                    time.sleep(0.05)
                subprocess.run(["xdotool", "keyup", "--window", w, "bracketleft"], env=env, capture_output=True, timeout=5)
                log("brake now %d" % rd(0x6d1a3c, "I"))
            stuck_since = None
            time.sleep(10)
    else:
        stuck_since = None
    time.sleep(1)
log("dgf gone")
