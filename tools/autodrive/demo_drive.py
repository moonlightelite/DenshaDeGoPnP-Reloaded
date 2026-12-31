#!/usr/bin/env python3
"""Drive the clean-room demo from the title into the conductor run.

The stable, probed sequence (cycles 58-79's hard-won lessons baked in):
- The title needs TWO confirms (state 0 -> 2 -> the line list).
- The line list navigates with RIGHT (11 -> 15 = the conductor course).
- The N+EB start-check accept needs brake 9; the keyboard brackets cap
  at 8, so the 9 MUST come from the EB detent (BACKSLASH / Delete).
- After the run starts, the conductor's door windows need the Q door
  key on a cadence (the door keys are event-latched since cycle 72).

Usage: demo_drive.py [pid]   — uses the pid's DMABUF-less /proc/mem
probe of the menu-work to step the flow; polls the arena mirrors
(mode/cond/autoRun, 0x6D32F8/0x6D32F4/0x6D32F0) for the verdict.
"""
import os
import struct
import subprocess
import sys
import time

PID = int(sys.argv[1]) if len(sys.argv) > 1 else 0
DISPLAY = ":0"
MENU_PTR = 0x219148


def probe_meta():
    """Return (menu_type, mode, cond, autorun) or None when the pid is gone."""
    try:
        with open(f"/proc/{PID}/mem", "rb", buffering=0) as m:
            m.seek(MENU_PTR)
            wp = struct.unpack("<I", m.read(4))[0]
            menu = -99
            if wp:
                m.seek(wp)
                menu = struct.unpack("<H", m.read(2))[0]
            mode = struct.unpack("<I", m.read(0))[0] if False else 0
            for addr in (0x6D32F8, 0x6D32F4, 0x6D32F0):
                m.seek(addr)
                mode = struct.unpack("<I", m.read(4))[0]
                break
            return menu, mode
    except OSError:
        return None


def key(k, wait=2.0):
    env = dict(os.environ, DISPLAY=DISPLAY)
    subprocess.run(["xdotool", "key", k], env=env, check=True)
    time.sleep(wait)


def step(label, k, wait=2.0):
    key(k, wait)
    meta = probe_meta()
    print(f"{label}: menu={meta[0] if meta else 'gone'}")
    return meta


def main():
    global PID
    if not PID:
        out = subprocess.run(["pgrep", "-x", "dgf_cr.new"],
                             capture_output=True, text=True).stdout.split()
        PID = int(out[0]) if out else 0
    if not PID:
        print("no dgf_cr.new process")
        return 1
    subprocess.run(["xdotool", "windowfocus", "8388616"],
                   env=dict(os.environ, DISPLAY=DISPLAY))
    meta = probe_meta()
    print(f"start: menu={meta[0] if meta else 'gone'}")
    # Current flow (2026-08-14, corrected): the LineSelect confirm goes
    # DIRECTLY to StartCheck — there is no SubChoose/Lock layer any more,
    # so the Right navigation must happen BEFORE the accept Return. The old
    # walk (R1, R2, Right×4, Return, Return, backslash, Return) swallowed
    # the Rights inside StartCheck and parked a DRIVER-mode run at the
    # terminal (arena mode=0, rd frozen). Correct order:
    step("title-confirm", "Return", 2.5)       # 0 -> LineSelect (11)
    for i in range(4):
        step(f"right-{i + 1}", "Right", 1.2)   # 11 -> 15 (conductor)
    step("course-select", "Return", 1.5)        # -> StartCheck
    key("backslash")                            # EB detent = brake 9
    time.sleep(0.6)
    step("accept", "Return", 10)                # N + EB -> Playing
    for _ in range(9):
        key("bracketleft", 0.9)                 # release the brake
    time.sleep(12)
    meta = probe_meta()
    print(f"final: menu={meta[0] if meta else 'gone'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
