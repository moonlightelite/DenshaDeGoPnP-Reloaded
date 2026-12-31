#!/usr/bin/env python3
"""lecture_capture.py — capture a LIVE rendered lecture (tutorial) frame.

The G11 how-to pages render during the Lecture-mode run (the tutorial's
diagram row 0). The deferred pipeline submits while the run is Playing,
so the DGF_SHOT trigger fires at the Nth swap inside the lecture. The
menu drive is verify_lines' own confirm_tutorial (row-0 navigation the
select_map refuses).

Usage: lecture_capture.py [line] [out.ppm] [--frame N]
"""
import os
import subprocess
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TAR = "$HOME/code/dgtyp3zzzz.tar"
LOG = "/tmp/dgf_lecture.log"


def main() -> int:
    line = sys.argv[1] if len(sys.argv) > 1 else "osaka"
    out = sys.argv[2] if len(sys.argv) > 2 else "/tmp/shot_lecture.ppm"
    frame = 200
    if "--frame" in sys.argv:
        frame = int(sys.argv[sys.argv.index("--frame") + 1])
    print(f"lecture-capture: line={line} out={out} frame={frame}", flush=True)
    os.environ["PATH"] = (os.path.join(REPO, "tools", "autodrive") + ":" +
                          os.environ.get("PATH", ""))
    subprocess.run(["pkill", "-9", "-x", "dgf"], check=False, capture_output=True)
    time.sleep(1)
    make = subprocess.run(["make", "-C", os.path.join(REPO, "tools", "autodrive"),
                           "xdotool"], capture_output=True)
    if make.returncode != 0:
        raise RuntimeError("xdotool shim build failed")
    if subprocess.run(["pgrep", "-x", "Xvfb"], capture_output=True).returncode != 0:
        subprocess.Popen(["Xvfb", ":0", "-screen", "0", "1280x720x24"],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1.5)

    env = {**os.environ, "DISPLAY": ":0",
           "SDL_AUDIODRIVER": "dummy", "ALSOFT_DRIVERS": "null",
           "DGF_SHOT": out, "DGF_SHOT_AT_FRAME": str(frame),
           "DGF_BG_DEBUG": "1"}
    logf = open(LOG, "w")
    subprocess.Popen(["stdbuf", "-oL", os.path.join(REPO, "build", "dgf"),
                      TAR + "/Data"], env=env, stdout=logf, stderr=subprocess.STDOUT)

    sys.path.insert(0, os.path.join(REPO, "tools", "autodrive"))
    import prototype_autodrive as pa
    import verify_lines as vl

    pid = None
    for _ in range(40):
        time.sleep(1)
        try:
            pid = pa.pid()
            break
        except RuntimeError:
            continue
    if pid is None:
        print("lecture-capture: dgf did not start", flush=True)
        return 2

    vl.confirm_tutorial(line)          # row-0 -> confirm chain -> StartCheck
    time.sleep(1)
    for _ in range(24):
        pa.press("x")                  # BLOCK_I 30-frame gate: the original
        time.sleep(1.4)                # intro cadence (verify_lines' roll loop)

    deadline = time.monotonic() + 420.0
    while time.monotonic() < deadline:
        if os.path.exists(out) and os.path.getsize(out) > 1000:
            break
        time.sleep(0.2)
    else:
        print("lecture-capture: timed out waiting for the DGF_SHOT", flush=True)
        tail = open(LOG, encoding="utf-8", errors="replace").read()[-600:]
        print(tail, flush=True)
        subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
        return 3

    subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
    print(f"lecture-capture: saved {os.path.getsize(out)} bytes", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
