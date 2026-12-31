#!/usr/bin/env python3
"""verify_lines.py — drive the REAL binary through the line-select menu and
verify each non-Yamanote line's run gate opens (Station chain: ok).

Reuses the autodrive harness primitives verbatim (imports from the
unmodified prototype_autodrive.py): Xvfb boot, xdotool shim key injection,
and /proc menu-work telemetry. Only navigation state is checked — no run
is started.

Usage: verify_lines.py
Exit 0 = all three lines reached their diagram list and their logs show the
station-count line; nonzero otherwise.
"""
import os
import re
import subprocess
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TAR = "$HOME/code/dgtyp3zzzz.tar"
LOG = "/tmp/dgf_verify_lines.log"
from prototype_autodrive import (  # noqa: E402
    CONFIRM_KEY,
    LINE_TYPES,
    MENU_KEY_HOLD_SECONDS,
    TITLE_ACCEPT_HOLD_SECONDS,
    pid,
    press,
    press_until_menu,
    read_menu_work,
    select_map,
    wait_for_menu,
)


def start_game() -> int:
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
           "PATH": os.path.join(REPO, "tools", "autodrive") + ":" + os.environ.get("PATH", ""),
           "SDL_AUDIODRIVER": "dummy", "ALSOFT_DRIVERS": "null",
           "LP_NUM_THREADS": "0", "DGF_NO_RENDER": "1", "DGF_BG_DEBUG": "1"}
    logf = open(LOG, "w")
    subprocess.Popen(["stdbuf", "-oL", os.path.join(REPO, "build", "dgf"),
                      TAR + "/Data"], env=env, stdout=logf, stderr=subprocess.STDOUT)
    for _ in range(40):
        time.sleep(1)
        try:
            return pid()
        except RuntimeError:
            continue
    raise RuntimeError("dgf did not start")


def boot_to_line_list() -> None:
    current = wait_for_menu(
        lambda m: m is not None and (m[0] == 0 or m[0] in LINE_TYPES.values()), 45.0)
    print(f"[boot] menu type={current[0]} row={current[1]}", flush=True)
    if current[0] == 0:
        wait_for_menu(lambda m: m is not None and m[0] == 0)
        press("0")
        press("backslash")
        press_until_menu(lambda m: m is not None and m[0] == 0 and m[2] == 2,
                         "Return", TITLE_ACCEPT_HOLD_SECONDS)
        top = read_menu_work(pid())
        for _ in range(top[1] if top else 0):
            press("Up", MENU_KEY_HOLD_SECONDS)
            time.sleep(0.3)
        press_until_menu(lambda m: m is not None and m[0] in LINE_TYPES.values(),
                         CONFIRM_KEY, TITLE_ACCEPT_HOLD_SECONDS)


def confirm_run_via_harness(line_name: str, row: int) -> None:
    """Proven harness path: select_map drives boot -> title -> line list ->
    diagram row -> sub-route chooser -> lock -> controller inspection with
    N+EB primed. One more confirm passes the type-2 StartCheck (autoConfirm
    is attract-only), which flips the screen to Playing the same frame the
    run-init block loads the line's assets."""
    select_map(line_name, row, 0)
    press("backslash")                       # brake-max latch (N+EB)
    time.sleep(0.5)
    press(CONFIRM_KEY, MENU_KEY_HOLD_SECONDS)  # accept StartCheck -> Playing


def confirm_tutorial(line_name: str) -> None:
    """Drive a line's tutorial (diagram row 0) directly: the unmodified
    select_map refuses row 0, so navigate the line list fresh (row 0 is
    the default on entry) through the same confirm chain, then accept the
    StartCheck. The run starts in Lecture mode (G11 intro pages)."""
    boot_to_line_list()
    ordered = list(LINE_TYPES.values())
    target = LINE_TYPES[line_name]
    cur = read_menu_work(pid())
    step = "Right" if ordered.index(target) > ordered.index(cur[0]) else "Left"
    for _ in range(len(LINE_TYPES)):
        cur = read_menu_work(pid())
        if cur[0] == target:
            break
        press(step, MENU_KEY_HOLD_SECONDS)
        wait_for_menu(lambda m: m is not None and m[0] != cur[0], 10.0)
    landed = read_menu_work(pid())
    if landed[0] != target or landed[1] != 0:
        raise RuntimeError(f"tutorial row 0 not at line type {target} "
                           f"(landed type={landed[0]} row={landed[1]})")
    press(CONFIRM_KEY, MENU_KEY_HOLD_SECONDS)   # row 0 -> SubChoose
    time.sleep(3)
    press(CONFIRM_KEY, MENU_KEY_HOLD_SECONDS)   # SubChoose -> Lock
    time.sleep(2)
    press(CONFIRM_KEY, MENU_KEY_HOLD_SECONDS)   # Lock -> StartCheck
    time.sleep(2)
    press("backslash")                          # N + EB prime
    press("0")
    time.sleep(1)
    press(CONFIRM_KEY, MENU_KEY_HOLD_SECONDS)   # accept -> Playing (Lecture)


def station_count_in_log() -> int:
    with open(LOG, encoding="utf-8", errors="replace") as f:
        text = f.read()
    m = re.findall(r"Station chain: ok \((\d+) stations\)", text)
    return int(m[-1]) if m else 0


def line_count_logged(target_type: int, want: int, deadline: float = 25.0) -> bool:
    """Wait for the LAST station-count line to reach the per-line total
    (the boot always prints Yamanote 29 first)."""
    start = time.monotonic()
    while time.monotonic() - start < deadline:
        n = station_count_in_log()
        if n == want:
            return True
        time.sleep(0.5)
    print(f"[check] line type {target_type}: last log count={station_count_in_log()} "
          f"(want {want})", flush=True)
    return False

def main() -> int:
    # 1. Line gates: every non-Yamanote line's run starts with its count.
    expected = [("chuo", 12, 32), ("osaka", 13, 19), ("tokaido", 14, 28)]
    results = []
    for line_name, target, want in expected:
        print(f"=== line {line_name} (type {target}, want {want} stations) ===",
              flush=True)
        try:
            start_game()
            confirm_run_via_harness(line_name, 1)
            ok = line_count_logged(target, want)
        except RuntimeError as exc:
            print(f"[check] line {line_name}: FAILED ({exc})", flush=True)
            ok = False
        results.append((line_name, want, ok))
        subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
        time.sleep(1)
        if not ok:
            break
    if not all(ok for _, _, ok in results) or not results:
        print(f"RESULT FAIL (gates): {results}")
        return 1

    # 2. Osaka tutorial (diagram row 0 = C00, keys 3..2): the run starts in
    # Lecture mode — the G11 intro freezes the sim until the pages advance
    # (X/Z key), then the departure sequence moves the train.
    print("=== osaka tutorial (row 0, lecture) ===", flush=True)
    try:
        start_game()
        confirm_tutorial("osaka")
        time.sleep(4)
        with open(LOG, encoding="utf-8", errors="replace") as f:
            text = f.read()
        # G18 (2026-08-13b) moved every line to the GLOBAL diagram id space:
        # Osaka C00 is 30, not the old dense-ladder 26. The run-start regex
        # must match what the game actually logs now.
        m = re.search(r"Run started: line 2 diagram 30(, \d+ stops)?", text)
        ok_t = m is not None
        snap = pa_read_snapshot()
        frozen = snap["run_distance"] < 1.0
        print(f"[tutorial] run-started={ok_t} run_distance={snap['run_distance']:.1f} "
              f"(frozen={frozen})", flush=True)
        # G11 intro pages advance with X/Z (30-frame gate before the first);
        # press X repeatedly until the sim unfreezes, then notch power.
        rolled = False
        presses = 0
        rolled_dist = 0.0
        for _ in range(24):            # the intro walks ALL decoded pages
            press("x")
            presses += 1
            time.sleep(1.4)
            snap2 = pa_read_snapshot()
            if snap2["run_distance"] > 1.0:
                rolled = True
                rolled_dist = snap2["run_distance"]
                break
        if not rolled:
            for _ in range(9):
                press("bracketleft")              # release the EB detent
                time.sleep(0.4)
            press("1")                            # power notch
            time.sleep(8)
            rolled = pa_read_snapshot()["run_distance"] > 1.0
        print(f"[tutorial] X-presses={presses} rolled={rolled} "
              f"dist={rolled_dist:.1f}", flush=True)
        ok_t = ok_t and frozen and rolled
    except RuntimeError as exc:
        print(f"[tutorial] FAILED ({exc})", flush=True)
        ok_t = False
    subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
    print(f"[tutorial]{'' if ok_t else ' FAIL'}")
    return 0 if ok_t else 1
def pa_read_snapshot():  # noqa: E306

    """Snapshot dict with the telemetry fields we need (run_distance)."""
    import prototype_autodrive as _pa
    return {name: getattr(_pa.read_snapshot(_pa.pid()), name)
            for name in ("run_distance", "speed", "game_condition")}


if __name__ == "__main__":
    sys.exit(main())
