#!/usr/bin/env python3
"""capture_shot.py — capture a LIVE rendered frame from the real binary.

Drives the menu to a diagram run start (the harness's unmodified
select_map + StartCheck prime), waits for the FIRST Playing-frame swap,
and reports the DGF_SHOT one-shot capture. The deferred render pipeline
only submits frames while Playing (menu screens never submit), so the
capture is the run's opening scene — departure station, track, sky, HUD
— rendered through the fixes of the V23 pass.

Usage: capture_shot.py <line> <index> [out.ppm]
  line: yamanote | chuo | osaka | tokaido
Exit 0 = capture saved and non-blank (unique colors > 1000);
2 = game failed to render; 3 = timeout.
"""
import os
import subprocess
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# Overridable so the same script drives the dev box and the RPi test machine
# (there the binary is ~/code/dsg_cr/dgf_cr and the data lives beside it).
BIN = os.environ.get("DGF_BIN", os.path.join(REPO, "build", "dgf"))
TAR = os.environ.get("DGF_DATA", "$HOME/code/dgtyp3zzzz.tar/Data")
LOG = os.environ.get("DGF_CAPTURE_LOG", "/tmp/dgf_capture.log")


def window_for_pid(pid: int) -> str | None:
    """Return an X window id owned by `pid`.

    Process-NAME matching (`pkill -x dgf`) is what broke every prior capture
    attempt on the test machine: the clean-room binary is `dgf_cr`, so the
    name match found the ORIGINAL `dgf` still running and the harness drove
    (and screenshotted) the wrong, stale window. Target by PID instead.
    """
    # MUST bypass the PATH-prepended shim (tools/autodrive/xdotool): that shim
    # implements ONLY `keydown`/`keyup`, so `search --pid` returned empty for
    # every caller and this function always reported "no X window for pid" —
    # even though the real xdotool resolves the window fine and the window
    # carries a correct _NET_WM_PID. Resolve the real binary explicitly.
    exe = next((p for p in (
                    "/usr/bin/xdotool", "/bin/xdotool",
                    "/code/densha_test_harness/vendor/bin/xdotool",
                ) if os.path.exists(p)), "xdotool")
    out = subprocess.run([exe, "search", "--pid", str(pid)],
                         capture_output=True, text=True,
                         env={**os.environ, "DISPLAY": os.environ.get("DISPLAY", ":0")})
    wins = [w for w in out.stdout.split() if w.strip()]
    return wins[-1] if wins else None


def main() -> int:
    line = sys.argv[1] if len(sys.argv) > 1 else "tokaido"
    index = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    out = sys.argv[3] if len(sys.argv) > 3 else "/tmp/shot_drive.ppm"
    frame = 24
    if "--frame" in sys.argv:
        frame = int(sys.argv[sys.argv.index("--frame") + 1])
    # (2026-10-15u) --menu-frame N: fire the one-shot dump on the Nth
    # PRESENTED frame (DGF_SHOT_MENU=1 relaxes the Playing-only gate in the
    # renderer) — used to bank the route-select panel itself before the
    # lock confirms start the run. When set, DGF_SHOT_AT_FRAME carries the
    # menu frame and the flow completes normally (the dump lands early).
    menu_frame = None
    if "--menu-frame" in sys.argv:
        menu_frame = int(sys.argv[sys.argv.index("--menu-frame") + 1])
    print(f"capture: line={line} index={index} out={out} frame={frame}"
          f"{' menu=' + str(menu_frame) if menu_frame is not None else ''}",
          flush=True)
    # (2026-10-14) The PATH shim (xdotool.c) is XSendEvent-based and drops
    # events intermittently — the menu arrow presses stall the run start.
    # The vendored REAL xdotool (XTEST) is reliable; prefer it, keep the shim
    # as the fallback for seats without the vendor tree.
    real_xdo = "/code/densha_test_harness/vendor/bin/xdotool"
    os.environ["PATH"] = (os.path.join(REPO, "tools", "autodrive") + ":" +
                          os.environ.get("PATH", ""))
    if os.path.exists(real_xdo):
        os.environ["PATH"] = os.path.dirname(real_xdo) + ":" + os.environ["PATH"]
    subprocess.run(["pkill", "-9", "-x", os.path.basename(BIN)],
                   check=False, capture_output=True)
    time.sleep(1)
    make = subprocess.run(["make", "-C", os.path.join(REPO, "tools", "autodrive"),
                           "xdotool"], capture_output=True)
    if make.returncode != 0:
        raise RuntimeError("xdotool shim build failed")
    # A display may already be up for one of two reasons: a previous run left
    # an Xvfb, or — on the RPi test machine — the REAL Xorg seat is running on
    # :0 and is the whole point (V3D, not llvmpipe). Only fall back to Xvfb
    # when neither is there, and never crash when Xvfb isn't installed (the
    # RPi has no Xvfb at all; a bare `Popen` raised FileNotFoundError and
    # killed the capture before the game ever launched).
    display = os.environ.get("DISPLAY", ":0")
    have_display = os.path.exists("/tmp/.X11-unix/X" + display.lstrip(":").split(".")[0])
    if not have_display and \
            subprocess.run(["pgrep", "-x", "Xvfb"], capture_output=True).returncode != 0:
        try:
            subprocess.Popen(["Xvfb", display, "-screen", "0", "1280x720x24"],
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            time.sleep(1.5)
        except FileNotFoundError:
            print(f"capture: no display {display} and no Xvfb available",
                  flush=True)
            return 2

    # Render mode (no DGF_NO_RENDER): GL window + deferred pipeline; Mesa's
    # llvmpipe threads stay on so the first Playing frame renders in seconds,
    env = {**os.environ, "DISPLAY": ":0",
           "SDL_AUDIODRIVER": "dummy", "ALSOFT_DRIVERS": "null",
           "DGF_SHOT": out, "DGF_SHOT_AT_FRAME": str(frame),
           "DGF_BG_DEBUG": "1"}
    if menu_frame is not None:
        env["DGF_SHOT_MENU"] = "1"
        env["DGF_SHOT_AT_FRAME"] = str(menu_frame)
    logf = open(LOG, "w")
    # DGF_UNDEAD=1 forwards the binary's -undead debug flag (2026-08-12i), so a
    # distance-triggered capture cannot be pre-empted by a game over before it
    # reaches DGF_SHOT_AT_METERS. diag_drive.py already did this; capture_shot
    # did not, which is why metre-triggered shots had to go through the other
    # script.
    argv = ["stdbuf", "-oL", BIN, TAR]
    if os.environ.get("DGF_UNDEAD"):
        argv.append("-undead")
    game = subprocess.Popen(argv,
                            env=env, stdout=logf, stderr=subprocess.STDOUT)

    sys.path.insert(0, os.path.join(REPO, "tools", "autodrive"))
    import prototype_autodrive as pa  # noqa: E402

    pid = game.pid          # authoritative: our own child, not a name match
    win = None
    for _ in range(40):
        time.sleep(1)
        if game.poll() is not None:
            print(f"capture: {BIN} exited early ({game.returncode})", flush=True)
            return 2
        win = window_for_pid(pid)
        if win:
            break
    if not win:
        print(f"capture: no X window for pid {pid}", flush=True)
        return 2
    print(f"capture: pid={pid} window={win}", flush=True)
    # Pin the harness's two NAME-based lookups to this child: pa.pid()'s
    # `pgrep -x dgf` (used by every menu helper) and the xdotool shim's
    # "first Densha* window" tree walk.  Resolving `pid`/`win` here was never
    # enough — neither value reached the code that actually drives.
    os.environ["DGF_PID"] = str(pid)
    if win:
        os.environ["DGF_XDO_WINDOW"] = win
    # No WM on the test displays, so focus must be set explicitly or the
    # xdotool key injection lands nowhere (or on a stale window).
    subprocess.run([next((p for p in ("/usr/bin/xdotool", "/bin/xdotool")
                          if os.path.exists(p)), "xdotool"),
                    "windowfocus", win], check=False,
                   env={**os.environ, "DISPLAY": os.environ.get("DISPLAY", ":0")})

    # Wait for the telemetry arena to be mapped before driving the menu.
    # Previously this was covered ACCIDENTALLY: window_for_pid always failed
    # (the PATH shim swallowed `search --pid`), so the loop above burned its
    # full 40 s and the game was always booted by the time select_map ran.
    # With the window resolving in ~1 s, select_map reached /proc/<pid>/mem
    # before the arena existed and died with EIO. Wait on the real condition.
    for _ in range(90):
        try:
            pa.read_menu_work(pid)
            break
        except Exception:
            if game.poll() is not None:
                print(f"capture: {BIN} exited during boot", flush=True)
                return 2
            time.sleep(1)
    else:
        print("capture: telemetry arena never became readable", flush=True)
        return 2

    pa.select_map(line, index, 0)   # title -> line -> diagram, N+EB primed
    pa.press("backslash")           # StartCheck latch
    time.sleep(1)
    pa.press("1")                   # power notch: departure motion
    pa.press("0")                   # neutral — the first frame needs no input

    # Drive the run with the live budget ladder (imported from
    # verify_fullrun) so the train keeps serving stops instead of sitting
    # into the LongStop — the undriven capture died at ~2900 frames every
    # time, making mid-loop shots impossible. The DGF_SHOT_AT_FRAME trigger
    # still fires at the target frame regardless of the driving.
    import verify_fullrun as vfl                    # noqa: E402
    last_ctrl = 0.0
    deadline = time.monotonic() + 1500.0   # llvmpipe rate decays with the scenery: 6000 ~ 950-1000 s
    while time.monotonic() < deadline:
        now = time.monotonic()
        if now - last_ctrl >= 0.12:
            try:
                snap = pa.read_snapshot(pid)
                act = vfl.simple_action(snap, None)
                if act:
                    pa.press(act)
            except RuntimeError:
                pass
            last_ctrl = now
        if os.path.exists(out) and os.path.getsize(out) > 1000:
            break
        time.sleep(0.05)
    else:
        print("capture: timed out waiting for the DGF_SHOT file", flush=True)
        tail = open(LOG, encoding="utf-8", errors="replace").read()[-800:]
        print(tail, flush=True)
        game.kill()
        return 3

    game.kill()
    # Non-blank proof: the rendering scenes are mostly flat dark colors, so
    # unique-color counts are too strict — measure the fraction of pixels that
    # differ from the corner (clear) color instead. A real frame (HUD +
    # signals + ribbon) lands ~15-20%; a pure clear/backdrop frame is ~0%.
    try:
        raw = open(out, "rb").read()
        body = raw.split(b"\n", 3)[3].lstrip(b"\n")
        corner = body[:3]
        n = len(body) // 3
        diff = sum(1 for i in range(0, n * 3, 3)
                   if max(abs(body[i] - corner[0]),
                          abs(body[i + 1] - corner[1]),
                          abs(body[i + 2] - corner[2])) > 30)
        frac = diff / n
        print(f"capture: saved {os.path.getsize(out)} bytes, "
              f"content {frac * 100:.1f}%", flush=True)
        return 0 if frac > 0.02 else 2
    except Exception as exc:  # noqa: BLE001
        print(f"capture: unreadable output ({exc})", flush=True)
        return 2


if __name__ == "__main__":
    sys.exit(main())
