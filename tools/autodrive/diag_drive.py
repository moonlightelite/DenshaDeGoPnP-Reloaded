#!/usr/bin/env python3
"""diag_drive.py — instrumented driven run: does the driver's input reach the game?

Launches the binary exactly like capture_shot.py (same select_map prime, same
verify_fullrun.simple_action policy) but instead of capturing a frame it logs a
CSV row every control tick:

    t, run_distance, speed, notch, brake, life, game_condition, action, penalties

That single run separates the three hypotheses for the "game over within ~100 m"
blocker that has held up on-screen verification since 2026-08-12f:

  * notch/brake never change            -> input plumbing (the xdotool shim)
  * notch/brake vary but life drains    -> a real life/scoring bug; the
                                           penalties columns say which penalty
  * neither                             -> something else

Telemetry comes from read_snapshot(), which reads /proc/<pid>/mem at the
binary's own global addresses — that path is PID-correct and stays trustworthy
even when the key injection is going to the wrong window.

Usage: diag_drive.py <line> <index> [seconds] [out.csv]
"""
import os
import subprocess
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BIN = os.environ.get("DGF_BIN", os.path.join(REPO, "build", "dgf"))
TAR = os.environ.get("DGF_DATA", "$HOME/code/dgtyp3zzzz.tar/Data")
LOG = os.environ.get("DGF_DIAG_LOG", "/tmp/dgf_diag.log")


def main() -> int:
    line = sys.argv[1] if len(sys.argv) > 1 else "yamanote"
    index = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    seconds = float(sys.argv[3]) if len(sys.argv) > 3 else 600.0
    out = sys.argv[4] if len(sys.argv) > 4 else "/tmp/dgf_diag.csv"

    os.environ["PATH"] = (os.path.join(REPO, "tools", "autodrive") + ":" +
                          os.environ.get("PATH", ""))
    # Refuse to run on a dirty seat: a second Densha-titled window makes the
    # xdotool shim's name DFS a coin flip, which is exactly the failure this
    # script exists to rule in or out.
    stale = subprocess.run(["pgrep", "-af", os.path.basename(BIN)],
                           capture_output=True, text=True)
    lines = [l for l in stale.stdout.splitlines()
             if "diag_drive" not in l and "pgrep" not in l]
    if lines:
        print("diag: STALE dgf processes on the seat — refusing to start:")
        for l in lines:
            print("   ", l)
        return 4

    subprocess.run(["make", "-C", os.path.join(REPO, "tools", "autodrive"),
                    "xdotool"], capture_output=True)

    env = {**os.environ, "DISPLAY": os.environ.get("DISPLAY", ":0"),
           "SDL_AUDIODRIVER": "dummy", "ALSOFT_DRIVERS": "null",
           # (2026-10-14) The title fast-forward: without it the freshly
           # booted game never allocates the menu-work region within the
           # select_map wait window (the read_menu_work pointer stays 0
           # through the whole 70s trace) and the menu-state wait times out.
           # The conductor_drive flow has used this knob all along.
           "DGF_MENU_STEP": "TitleReady",
           **{k: v for k, v in os.environ.items() if k.startswith("DGF_")}}
    argv = [BIN]
    if os.environ.get("DGF_UNDEAD"):
        argv.append("-undead")
    # Extra binary flags (e.g. DGF_EXTRA_ARGS="-debugdata"): the arena's
    # game_condition is SYNTHESIZED (telemetry_arena.cpp synthesize()), so it
    # cannot tell mainMapMode/staStart apart — only the -debugdata overlay can.
    for extra in os.environ.get("DGF_EXTRA_ARGS", "").split():
        argv.append(extra)
    argv.append(TAR)
    logf = open(LOG, "w")
    game = subprocess.Popen(["stdbuf", "-oL"] + argv, env=env,
                            stdout=logf, stderr=subprocess.STDOUT)

    sys.path.insert(0, os.path.join(REPO, "tools", "autodrive"))
    import prototype_autodrive as pa  # noqa: E402
    import verify_fullrun as vfl      # noqa: E402

    pid = game.pid
    # Pin BOTH name-based lookups in the harness to this child: pa.pid()'s
    # `pgrep -x dgf` and the xdotool shim's "first Densha* window" DFS.
    os.environ["DGF_PID"] = str(pid)
    time.sleep(8)
    if game.poll() is not None:
        print(f"diag: {BIN} exited early ({game.returncode})")
        return 2
    # (2026-10-14) The hosts without the real xdotool: the absolute path
    # raises FileNotFoundError — fall through to the shim's name DFS by
    # leaving DGF_XDO_WINDOW unset (the shim's documented fallback).
    try:
        win = subprocess.run(["/usr/bin/xdotool", "search", "--pid", str(pid)],
                             capture_output=True, text=True, env=env)
        wins = [w for w in win.stdout.split() if w.strip()]
    except FileNotFoundError:
        wins = []
    if wins:
        os.environ["DGF_XDO_WINDOW"] = wins[-1]
        print(f"diag: pid={pid} window={wins[-1]}")
    else:
        print(f"diag: no X window for pid {pid} — shim falls back to name DFS")

    pa.select_map(line, index, 0)
    pa.press("backslash")
    time.sleep(1)
    pa.press("1")
    pa.press("0")

    csv = open(out, "w")
    csv.write("t,run_distance,speed,notch,brake,life,game_condition,"
              "distance_to_stop,gsensor,track_limit,atc_limit,lim_ats,"
              "action,penalties\n")
    t0 = time.monotonic()
    last = 0.0
    seen_notch, seen_brake = set(), set()
    zero_reported = False
    rows = 0
    while time.monotonic() - t0 < seconds:
        now = time.monotonic()
        if now - last >= 0.12:
            last = now
            if game.poll() is not None:
                print(f"diag: game exited ({game.returncode})")
                break
            try:
                s = pa.read_snapshot(pid)
            except (RuntimeError, OSError) as exc:
                print(f"diag: snapshot failed ({exc})")
                break
            act = vfl.simple_action(s, None)
            if act:
                pa.press(act)
            seen_notch.add(s.notch)
            seen_brake.add(s.brake)
            csv.write(f"{now - t0:.2f},{s.run_distance:.1f},{s.speed:.2f},"
                      f"{s.notch},{s.brake},{s.life},{s.game_condition},"
                      f"{s.distance_to_stop:.1f},{s.gsensor:.2f},"
                      f"{s.track_limit:.1f},{s.atc_limit:.1f},{s.lim_ats:.1f},"
                      f"{act or ''},"
                      f"{'|'.join(str(p) for p in s.penalties)}\n")
            rows += 1
            if rows % 50 == 0:
                csv.flush()
                print(f"diag: t={now - t0:6.1f}s d={s.run_distance:7.1f}m "
                      f"v={s.speed:5.1f} n={s.notch} b={s.brake} "
                      f"life={s.life} cond={s.game_condition:#x}", flush=True)
            if s.life <= 0 and not zero_reported:
                zero_reported = True
                print(f"diag: LIFE REACHED ZERO at t={now - t0:.1f}s "
                      f"d={s.run_distance:.1f}m  penalties={s.penalties}",
                      flush=True)
            # Under -undead the game does not fail, so a life-zero reading is
            # not the end of the run: keep driving so deep capture marks
            # (DGF_SHOT_AT_METERS past ~2.5 km) can still fire. Without
            # -undead life zero is terminal and the loop stops as before.
            if s.life <= 0 and not os.environ.get("DGF_UNDEAD"):
                break
        time.sleep(0.03)
    csv.close()
    game.kill()
    game.wait()
    print(f"diag: wrote {out} ({rows} rows)")
    print(f"diag: distinct notch values seen: {sorted(seen_notch)}")
    print(f"diag: distinct brake values seen: {sorted(seen_brake)}")
    if len(seen_notch) <= 1 and len(seen_brake) <= 1:
        print("diag: VERDICT input plumbing — the controls never moved")
    else:
        print("diag: VERDICT the controls DID move — input reaches the game")
    return 0


if __name__ == "__main__":
    sys.exit(main())
