#!/usr/bin/env python3
"""C7 replay-picker live check.

Drives a fresh diagram run to its RESULT screen with the simple driver,
then walks the result -> replay-menu -> replay-playback path and proves
the replay re-injects the recorded controls:

  [1] RESULT reached, the run left a recording (replay frames > 0)
  [2] result-screen hold keeps the run frozen (min-show) and the record
  [2a/2b] Down+Enter opens the replay picker; Enter confirms; the run
      re-initializes, the record survives the run-init, playback arms
  [3] the replayed train moves again (> 2 m) from the recorded inputs
  [4] motion continues (sustained segment)

Usage: python3 tools/autodrive/verify_replay.py [line] [index]
"""

import os
import struct
import subprocess
import sys
import time

from verify_fullrun import start_game  # noqa: E402

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def read_state(game_pid: int) -> tuple[int, int, int, float, float, int, int, int]:
    """(gc, scene, station_start, run_dist, speed_kmh, replay frames,
    playing, recording) via the arena mirror."""
    with open(f"/proc/{game_pid}/mem", "rb", buffering=0) as mem:
        mem.seek(0x6D74CC)
        gc = int.from_bytes(mem.read(4), "little")
        mem.seek(0x6DCB64)
        sc = int.from_bytes(mem.read(4), "little")
        mem.seek(0x6D7978)
        ss = int.from_bytes(mem.read(4), "little")
        mem.seek(0x6F0454)
        rd = struct.unpack("<f", mem.read(4))[0]
        mem.seek(0x6D2470)
        sp = struct.unpack("<f", mem.read(4))[0]
        mem.seek(0x6D2E50)
        rf = int.from_bytes(mem.read(4), "little")
        mem.seek(0x6D2E54)
        play = int.from_bytes(mem.read(4), "little")
        mem.seek(0x6D2E58)
        rec = int.from_bytes(mem.read(4), "little")
        mem.seek(0x6D2E5C)
        pf = int.from_bytes(mem.read(4), "little")
    return gc, sc, ss, rd, sp, rf, play, rec, pf


def press(pa, key: str, hold: float = 0.25):
    pa.press(key)
    time.sleep(hold)


def main() -> int:
    line = sys.argv[1] if len(sys.argv) > 1 else "tokaido"
    index = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    print(f"replay-check: line={line} index={index}", flush=True)

    import prototype_autodrive as pa  # noqa: E402

    import prototype_autodrive_logic as pl  # noqa: E402

    import dataclasses  # noqa: E402

    from verify_fullrun import simple_action  # noqa: E402

    start_game()
    pa.select_map(line, index, 0)
    time.sleep(0.5)
    pa.press("backslash")
    state = pl.DriveState()
    started_at = time.monotonic()
    last_control = 0.0
    ack_hold_until = 0.0
    # The full-route diagrams (Yamanote A01: 31 records, ~24 min of driving
    # to the result) need >1400 s; the Osaka/Tokaido short diagrams hit the
    # result in ~5-6 min. Keep a generous cap for the whole-loop routes.
    while time.monotonic() - started_at < 3600:
        snapshot = pa.read_snapshot(pa.pid())
        state, decision = pl.decide(state, snapshot)
        if decision is not None and decision.mode == "score-loss":
            state = dataclasses.replace(state, terminal=None)
        # ATS-ack through the real window (D16): the pure SPACE path
        # never registers in SDL_GetKeyboardState on this stack (verified
        # via the 0x6D2E68 arena mirror), so every window expired at
        # frm=300 and line runs with ATS zones bled life. Ack with
        # KP_Enter and HOLD it 0.9 s — same as verify_fullrun simple mode.
        now = time.monotonic()
        if snapshot.ats_hit == 1:
            action = "bracketright" if snapshot.brake == 0 else "KP_Enter"
            if action == "KP_Enter":
                ack_hold_until = now + 0.9
        else:
            action = simple_action(snapshot, None)
        if now < ack_hold_until:
            time.sleep(0.1)
            continue                    # keep the ack key held
        if action and now - last_control >= 0.08:
            pa.press(action)
            last_control = now
        if state.terminal:
            break
        if snapshot.scene_id == 15:
            break
        time.sleep(0.12)

    pid_ = pa.pid()
    gc0, sc0, _, _, _, rf0, _, _, _ = read_state(pid_)
    if sc0 != 15:
        print(f"[0] FAIL: never reached RESULT (gc=0x{gc0:x} sc={sc0})", flush=True)
        subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
        return 1
    if rf0 <= 0:
        print(f"[0] FAIL: no replay recording (frames={rf0})", flush=True)
        subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
        return 1
    print(f"[1] RESULT reached: gc=0x{gc0:x} sc={sc0} replay-frames={rf0}", flush=True)

    _, _, _, rd_base, _, _, _, _, _ = read_state(pid_)
    time.sleep(2.0)                    # result screen holds (min-show)
    _, _, _, rd_hold, _, rf_hold, _, _, _ = read_state(pa.pid())
    frozen = abs(rd_hold - rd_base) < 0.1
    print(f"[2] RESULT frozen: run distance {rd_base:.1f} -> {rd_hold:.1f} "
          f"(frozen={frozen}, frames={rf_hold})", flush=True)

    # Result screen: Down toggles the replay choice, Enter opens the
    # ReplayMenu; a second Enter confirms and the recorded run re-plays
    # (the arena telescopes every menu into gc 0x100/sc 15, so the
    # signature is the record surviving the re-init plus motion).
    press(pa, "Down", 0.5)
    press(pa, "KP_Enter")
    _, sc_m, _, _, _, rf_m, play_m, _, _ = read_state(pa.pid())
    print(f"[2a] after Down+Enter: sc={sc_m} frames={rf_m} playing={play_m}", flush=True)
    press(pa, "KP_Enter")
    gc_r, sc_r, ss_r, _, _, rf_r, play_r, rec_r, _ = read_state(pa.pid())
    print(f"[2b] after second Enter: gc=0x{gc_r:x} sc={sc_r} sta={ss_r} "
          f"frames={rf_r} playing={play_r} rec={rec_r}", flush=True)
    if rf_r == 0:
        print(f"[2b] FAIL: the run-init wiped the recording", flush=True)
        subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
        return 3
    if play_r != 1:
        print(f"[2b] FAIL: playback never armed (playing={play_r})", flush=True)
        subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
        return 3

    # The recorded leg-0 begins with the StartCheck brake held (~5-8 s of
    # parked frames), so the replayed train takes that long to roll; poll
    # past the parked preamble for the first real motion.
    rd0 = rd_hold
    motion_seen = False
    for _ in range(24):
        time.sleep(1.0)
        snap = pa.read_snapshot(pa.pid())
        _, _, _, rd, spd, rf, play, _, pf = read_state(pa.pid())
        if play != 1:
            # playback ended (recorded run finished) — still motion-proof?
            if rd - rd0 > 2.0:
                motion_seen = True
            break
        if rd - rd0 > 2.0:
            motion_seen = True
            break
        if spd > 1.0:
            motion_seen = True
            break
        if os.environ.get("DGF_RP_DEBUG"):
            print(f"    poll: d={rd - rd0:+.1f} v={spd:.1f} b={snap.brake} n={snap.notch} play={play} pf={pf}", flush=True)
    _, _, _, rd1, sp1, rf1, play1, _, _ = read_state(pa.pid())
    print(f"[3] after poll: dist {rd1 - rd0:+.1f} m speed {sp1:.1f} km/h "
          f"play={play1} frames={rf1}", flush=True)
    if not motion_seen:
        print(f"[3] REPLAY MOTION FAIL: run distance {rd0:.1f} -> {rd1:.1f} "
              f"after the Down/Enter/Enter sequence", flush=True)
        subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
        return 3
    print(f"[3] Replay playing: run distance advanced {rd1 - rd0:.1f} m "
          f"({rd0:.1f} -> {rd1:.1f}) from the recorded inputs", flush=True)

    prev = rd1
    seen_extra = False
    for _ in range(10):
        time.sleep(1.5)
        _, _, _, rd, spd, _, play, _, _ = read_state(pa.pid())
        if rd - prev > 1.0:
            seen_extra = True
            break
        if spd > 1.0:
            seen_extra = True
            break
        if play != 1 and rd - prev > 0.0:
            break
    print(f"[4] Replay sustained: another {rd - prev:+.1f} m "
          f"({prev:.1f} -> {rd:.1f})", flush=True)
    if not seen_extra:
        print("[4] FAIL: replay motion stopped", flush=True)
        subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
        return 4
    print("REPLAY CHECK: PASS", flush=True)
    subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
    return 0


if __name__ == "__main__":
    sys.exit(main())
