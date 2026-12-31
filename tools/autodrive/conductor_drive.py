#!/usr/bin/env python3
"""conductor_drive.py — start a CONDUCTOR course live and verify the run.

Own boot/title/ready path (mirrors the harness's select_map prelude),
then steps the line list to the CONDUCTOR selector (menu type 15, the
original's type-15 conductor chooser), picks course row `index`
(0 = YAM A09, 1 = CHU B02, 2 = OSA C04, 3 = TOK COND), and pushes the
locking confirms + the StartCheck primes. The DGF_SHOT fires at the Nth
swap inside the run (conductor auto-run between the door windows).
"""
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import prototype_autodrive as pa
from prototype_autodrive import read_menu_work, wait_for_menu, press, press_until_menu
from prototype_autodrive import CONFIRM_KEY, MENU_KEY_HOLD_SECONDS, pid

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BIN = os.environ.get("DGF_BIN", os.path.join(REPO, "build", "dgf"))
DATA = os.environ.get("DGF_DATA", "$HOME/code/dgtyp3zzzz.tar/Data")
LOG = os.environ.get("DGF_COND_LOG", "/tmp/dgf_cond.log")


def main() -> int:
    index = int(sys.argv[1]) if len(sys.argv) > 1 else 0   # course row 0..3
    out = sys.argv[2] if len(sys.argv) > 2 else "/tmp/shot_cond.ppm"
    frame = int(sys.argv[3]) if len(sys.argv) > 3 else 1400
    print(f"conductor-drive: course row={index} frame={frame}", flush=True)
    os.environ["PATH"] = (os.path.join(REPO, "tools", "autodrive") + ":" +
                          os.environ.get("PATH", ""))
    # Exact-name kills only: `pkill -9 -f dgf` matched the caller's own
    # shell command line (it contains the DGF_BIN path, e.g. ~/.../dgf_cr)
    # and killed the launcher mid-boot -> "could not load" + a dead game.
    # Cover both names the project has used (dev-box `dgf`, RPi `dgf_cr`).
    subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
    subprocess.run(["pkill", "-9", "-x", "dgf_cr"], check=False)
    if not os.path.exists("/tmp/.X11-unix/X0") and \
            subprocess.run(["pgrep", "-x", "Xvfb"], capture_output=True).returncode != 0:
        subprocess.Popen(["Xvfb", ":0", "-screen", "0", "1280x720x24"],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1.5)
    env = {**os.environ, "DISPLAY": ":0",
           "SDL_AUDIODRIVER": "dummy", "ALSOFT_DRIVERS": "null",
           "DGF_SHOT": out, "DGF_SHOT_AT_FRAME": str(frame),
           "DGF_BG_DEBUG": "1",
           "DGF_MENU_STEP": "TitleReady",
           "DGF_DATA": os.environ.get("DGF_DATA", ""),
           "DGF_ATTRACT_LINE": "4", "DGF_ATTRACT_DIAGRAM": "0"}
    logf = open(LOG, "w")
    proc = subprocess.Popen(["stdbuf", "-oL", BIN, DATA],
                            env=env, stdout=logf, stderr=subprocess.STDOUT)
    # The harness's pid() honors DGF_PID; without it pgrep -x resolves by
    # the binary NAME, so remote builds (dgf_cr on the RPi) would miss.
    os.environ["DGF_PID"] = str(proc.pid)

    for _ in range(40):
        time.sleep(1)
        try:
            pid()
            break
        except RuntimeError:
            continue

    # The telemetry arena is mmap'd during boot; reading /proc/PID/mem a
    # moment too early raises EIO. Retry the first menu probe until it reads.
    import errno
    def robust_read():
        for _ in range(20):
            try:
                return read_menu_work(pid())
            except OSError as exc:
                if exc.errno == errno.EIO:
                    time.sleep(1.0)
                    continue
                raise
        return None

    # Boot -> title -> ready top menu -> the Yamanote line list (type 11).
    cur = None
    t0 = time.monotonic()
    while time.monotonic() - t0 < 90.0:
        m = robust_read()
        if m and (m[0] == 0 or m[0] >= 11):
            cur = m
            break
        time.sleep(1.0)
    if cur is None:
        cur = robust_read()
    print(f"[cond] boot menu type={cur[0]} row={cur[1]}", flush=True)
    if cur[0] == 0:
        press("0")
        press("backslash")
        press_until_menu(lambda m: m[0] == 0 and m[2] == 2,
                         "Return", 1.2)
        top_row = read_menu_work(pid())[1]
        for _ in range(top_row):
            press("Up", MENU_KEY_HOLD_SECONDS)
            time.sleep(0.3)
        press_until_menu(lambda m: m[0] >= 11, CONFIRM_KEY, 1.2)
    cur = read_menu_work(pid())
    print(f"[cond] line list type={cur and cur[0]}", flush=True)
    if not cur or cur[0] < 11 or cur[0] > 14:
        print(f"conductor-drive: expected the line list (11..14), got {cur and cur[0]}", flush=True)
        return 1
    # Step Right (no wrap) until the CONDUCTOR selector (type 15).
    for _ in range(8):
        cur = read_menu_work(pid())
        if cur and cur[0] == 15:
            break
        press("Right", MENU_KEY_HOLD_SECONDS)
        time.sleep(1.2)
    else:
        print("conductor-drive: never reached the conductor selector", flush=True)
        return 2
    cond = read_menu_work(pid())
    print(f"[cond] conductor selector type={cond and cond[0]} row={cond and cond[1]} "
          f"state={cond and cond[2]}", flush=True)
    if not cond or cond[0] != 15:
        return 2
    # Pick the course row by delta (retry once per press, select_map style).
    cur_row = cond[1]
    step_key = "Down" if index >= cur_row else "Up"
    for _ in range(abs(index - cur_row)):
        before = read_menu_work(pid())
        press(step_key, MENU_KEY_HOLD_SECONDS)
        try:
            wait_for_menu(lambda m: m[0] == 15 and m[1] != before[1], 3.0)
        except RuntimeError:
            press(step_key, MENU_KEY_HOLD_SECONDS)
            try:
                wait_for_menu(lambda m: m[0] == 15 and m[1] != before[1], 3.0)
            except RuntimeError as exc:
                print(f"conductor-drive: course row {index} unavailable: {exc}", flush=True)
                return 3
    landed = read_menu_work(pid())
    print(f"[cond] pre-lock type={landed and landed[0]} row={landed and landed[1]}", flush=True)
    if not landed or landed[0] != 15 or landed[1] != index:
        return 4
    # Sub-route chooser (single row): confirm once, then the route-lock
    # confirm, then the N+EB inspection positions + the accept confirm.
    # 2026-08-13 hard-won: the keyboard brake brackets cap at brake 8
    # and the N+EB accept requires 9 — the 9 IS the EB detent
    # (BACKSLASH/Delete), so the "backslash" press below is not optional
    # (the RPi walks that dropped it left the run parked at the departure
    # for cycles 72-79; with it the accept fires and the course drives).
    press(CONFIRM_KEY, MENU_KEY_HOLD_SECONDS)
    time.sleep(5)
    press(CONFIRM_KEY, MENU_KEY_HOLD_SECONDS)
    time.sleep(6)
    press("0")
    press("backslash")
    press(CONFIRM_KEY, MENU_KEY_HOLD_SECONDS)
    time.sleep(4)
    print("[cond] route-lock confirms sent", flush=True)
    # Demo mode (DGF_DEMO=1): the conductor's door-close minigame opens at
    # every stop; the left door switch (Q, the platform side for doorSide=1)
    # closes the window immediately and the B6 autopilot drives on. Without
    # it the train waits out the full 300-frame window per stop (and the
    # metaphor never leaves the first station). Press Q on a steady cadence
    # so each stop's window is closed promptly.
    demo = os.environ.get("DGF_DEMO") == "1"
    if demo:
        import threading
        stop_demo = threading.Event()
        def door_loop():
            while not stop_demo.is_set():
                try:
                    press("q", 0.12)
                except Exception:
                    pass
                stop_demo.wait(2.5)
        threading.Thread(target=door_loop, daemon=True).start()
        print("[cond] demo door-close driver started (Q every 2.5 s)", flush=True)
    deadline = time.monotonic() + 2400.0
    while time.monotonic() < deadline:
        if os.path.exists(out):
            got = os.path.getsize(out)
            if got > 1000:
                break
        time.sleep(0.2)
    else:
        tail = open(LOG, encoding="utf-8", errors="replace").read()[-900:]
        print("conductor-drive: no DGF_SHOT; log tail:\n" + tail, flush=True)
        subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
        subprocess.run(["pkill", "-9", "-x", "dgf_cr"], check=False)
        return 5
    if demo and os.environ.get("DGF_KEEP") == "1":
        print(f"conductor-drive: DEMO+KEEP — game (pid {proc.pid}) left driving "
              f"the line on screen; door driver active", flush=True)
        try:
            while True:
                time.sleep(10)
        except KeyboardInterrupt:
            pass
        return 0
    if demo:
        stop_demo.set()
    if os.environ.get("DGF_KEEP") == "1":
        print(f"conductor-drive: KEEP mode — game left running (pid {proc.pid}) "
              f"for the on-screen demo", flush=True)
    subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
    subprocess.run(["pkill", "-9", "-x", "dgf_cr"], check=False)
    print(f"conductor-drive: saved {os.path.getsize(out)} bytes", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
