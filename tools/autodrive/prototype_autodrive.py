#!/usr/bin/env python3
"""PROTOTYPE — controller-only normal-map autodrive experiment.

Run on the Raspberry Pi:
    python3 prototype_autodrive.py --run --menu-line yamanote --menu-index 1

The prototype reads process telemetry and sends only X11 controller keys. It never
writes game memory. Ctrl-C stops it immediately.
"""
import argparse
import json
import os
import struct
import subprocess
import sys
import time
from dataclasses import asdict

from prototype_autodrive_logic import Decision, DriveState, Snapshot, action_applied, decide


DISPLAY = ":0"
PENALTY_ADDR = 0x6D3300 + 0xC0
BONUS_ADDR = 0x6D3300 + 0x04
BONUS_TYPE_ADDR = 0x6D3300 + 0x18
HORN_STATE_ADDR = 0x6D26A8
HORN_EVENT_ADDR = 0x6D26AC
MIN_CONTROL_INTERVAL = 0.72
MENU_KEY_HOLD_SECONDS = 0.50
TITLE_ACCEPT_HOLD_SECONDS = 1.00
# (2026-10-15m) 20 -> 45s: under llvmpipe the menu renders at ~6 fps and the
# boot-time asset load (the 294-page menu_mem decode + the title texture)
# eats the old window before the menu state machine reaches the line-list
# state — the capture_shot select_map flow timed out on every attempt.
FRESH_MENU_READY_SECONDS = 45.0
STALL_NUDGE_SECONDS = 15.0
STALL_FAIL_SECONDS = 120.0
CONFIRM_KEY = "KP_Enter"
MENU_WORK_PTR_ADDR = 0x219148
ADDR = {
    "speed": (0x6D2470, "f"), "brake": (0x6D1A3C, "I"), "notch": (0x6D1A44, "I"),
    "game_condition": (0x6D74CC, "I"), "station_start": (0x6D7978, "I"),
    "scene_id": (0x6DCB64, "I"),
    "distance_to_stop": (0x6EC1C4, "f"), "run_distance": (0x6F0454, "f"),
    "track_limit": (0x6D2E2C, "f"), "atc_limit": (0x6D2E48, "f"),
    "next_limit": (0x6D2E3C, "f"), "current_time": (0x6D360C, "i"),
    "scheduled_time": (0x6D3610, "i"), "life": (0x6D3300, "i"),
    # Mass divisor in ttTrainGo's traction/brake force equations (force/mass=accel) --
    # captures train formation and passenger load together.
    "train_weight": (0x6D248C, "f"),
    # GSensePower: smoothed jerk value: judgeGSensor penalizes at >=90, disqualifies the
    # smooth-stop bonus at >=70. Rc: curve resistance output of CurveGradeRegist, a
    # persistent global (traced via the &Rc pointer literally passed into that call from
    # ttTrainGo), unlike grade resistance which is only a stack-local there.
    "gsensor": (0x6D245C, "f"), "weather": (0x6D246C, "i"),
    "accele_up": (0x6D247C, "i"), "curve_resist": (0x6D2478, "f"),
    # ATS enforcement state (ack window): the binary's own words
    # (native_globals.h 0x6d2de0 family), read directly.
    "ats_tmp": (0x6D2DE0, "i"), "ats_hit": (0x6D2DE4, "i"),
    "ats_chk": (0x6D2DE8, "i"), "ats_frm": (0x6D2DF0, "i"),
    "lim_ats": (0x6D2E4C, "f"),
    # Next-restriction lookahead (harness mirror of the original's
    # spdEventTop scanner): distance to the next speed-limiting marker
    # and the km/h it posts — lets the driver brake BEFORE the zone.
    "next_restr_dist": (0x6D2E60, "f"), "next_restr_kmh": (0x6D2E64, "f"),
}
# TrnFormation_ and in_tunnel are 2-byte shorts; the loop above always reads a fixed 4
# bytes, so they are read separately rather than forced into the uniform-width ADDR dict.
TRAIN_FORMATION_ADDR = 0x6D2468
IN_TUNNEL_ADDR = 0x6D2450
# Static (never-changing) formation/car-type tables, immediately adjacent in memory:
# TrainFormation[TrnFormation_] -> {front_car_type, rear_car_type} (stride 4, i16 pair);
# ExtCapa[car_type] -> {motor_model:i16@0, weight_factor:f32@4, axle_count:i16@8, ...}
# (stride 0x1c). motor_model >= 0x16 (22) selects the AC traction/brake table family
# instead of DC (getMotorPower, getBrakePower). rear_car_type == -1 means single-car.
TRAIN_FORMATION_TABLE_ADDR = 0x58A030
EXT_CAPA_ADDR = 0x58A0A8
EXT_CAPA_STRIDE = 0x1C
AC_MOTOR_MODEL_THRESHOLD = 0x16


def read_train_axles_and_motor(mem, formation: int) -> tuple[int, bool]:
    """Derive total axle count and DC/AC motor family for the active train formation."""
    mem.seek(TRAIN_FORMATION_TABLE_ADDR + formation * 4)
    front_car, rear_car = struct.unpack("<hh", mem.read(4))
    total_axles = 0
    is_ac = False
    for car_type in (front_car, rear_car):
        if car_type == -1:
            continue
        mem.seek(EXT_CAPA_ADDR + car_type * EXT_CAPA_STRIDE)
        motor_model = struct.unpack("<h", mem.read(2))[0]
        mem.seek(EXT_CAPA_ADDR + car_type * EXT_CAPA_STRIDE + 8)
        total_axles += struct.unpack("<h", mem.read(2))[0]
        is_ac = is_ac or motor_model >= AC_MOTOR_MODEL_THRESHOLD
    return total_axles, is_ac


def pid() -> int:
    """Return the live game PID, ignoring unreaped exited children.

    `DGF_PID` overrides the name match.  The `pgrep -x dgf` fallback is a
    NAME match, and every menu-driving helper here (`read_menu_work`,
    `wait_for_menu`, `press_until_menu`, `select_map`) goes through it — so
    when a second binary named `dgf` is on the box, or when the binary under
    test is named `dgf_cr`, the harness reads the WRONG process's memory (or
    raises) even though the caller knows the right PID.  Callers that spawn
    the game themselves should set `DGF_PID` to their own child.
    """
    override = os.environ.get("DGF_PID")
    if override:
        return int(override)
    candidates = subprocess.check_output(("pgrep", "-x", "dgf"), text=True).splitlines()
    for candidate in candidates:
        with open(f"/proc/{candidate}/stat", encoding="utf-8") as stat:
            if stat.read().split()[2] != "Z":
                return int(candidate)
    raise RuntimeError("no live dgf process")


def read_snapshot(game_pid: int) -> Snapshot:
    values = {}
    with open(f"/proc/{game_pid}/mem", "rb", buffering=0) as mem:
        for name, (address, fmt) in ADDR.items():
            mem.seek(address)
            values[name] = struct.unpack("<" + fmt, mem.read(4))[0]
    # The word at 0x6D2470 is the Speed register in km/h, in the original (ttTrainGo 0x1b9960: _RunMove = Speed * (1/216),
    # DenDigitalSpeed((int)Speed)) and, since 2026-10-20, in the implementation's arena too (it used to export the clean room's
    # m/s and this reader multiplied by 3.6).  The drivers reason in km/h, so no conversion.
    with open(f"/proc/{game_pid}/mem", "rb", buffering=0) as mem2:
        mem = mem2
        mem.seek(PENALTY_ADDR)
        values["penalties"] = struct.unpack("<15i", mem.read(15 * 4))
        mem.seek(BONUS_ADDR)
        values["total_bonus"] = struct.unpack("<i", mem.read(4))[0]
        mem.seek(BONUS_TYPE_ADDR)
        values["bonus_types"] = struct.unpack("<42i", mem.read(42 * 4))
        mem.seek(HORN_STATE_ADDR)
        values["horn_state"] = struct.unpack("<i", mem.read(4))[0]
        mem.seek(TRAIN_FORMATION_ADDR)
        values["train_formation"] = struct.unpack("<h", mem.read(2))[0]
        mem.seek(IN_TUNNEL_ADDR)
        values["in_tunnel"] = struct.unpack("<h", mem.read(2))[0]
        mem.seek(HORN_EVENT_ADDR)
        values["horn_event_pointer"] = struct.unpack("<I", mem.read(4))[0]
        values["train_axles"], values["train_motor_ac"] = read_train_axles_and_motor(
            mem, values["train_formation"])
    return Snapshot(**values)


def press(key: str, hold_seconds: float = 0.15) -> None:
    # (2026-10-15n) xdotool is no longer installed on this host (the package
    # vanished from the image); inject the key with python-xlib's XTest
    # extension instead. The keysym mapping covers the keys the menu driver
    # uses (the digits, the letters, Return/BackSpace, the arrows).
    # (2026-10-15o) FOCUS FIRST: XTest input lands on the FOCUSED window —
    # the fresh dgf window may not have the focus (the driver's own shell
    # does), so the keys were being swallowed and the menu never advanced.
    # Find the dgf window by name and SetInputFocus on it before injecting.
    from Xlib import display, XK
    from Xlib.ext import xtest
    from Xlib import X as XX

    # (2026-10-15r) pass ":0" EXPLICITLY: the Xlib Display() reads DISPLAY
    # from the process env, which is unset when the driver runs from a
    # non-X shell (the press() then raised DisplayNameError and every key
    # was silently dropped — the xdotool version passed env= explicitly for
    # the same reason).
    disp = display.Display(DISPLAY)
    root = disp.screen().root

    def find_dgf_window(w):
        name = None
        try:
            name = w.get_wm_name()
        except Exception:
            name = None
        if name and ("densha" in str(name).lower()
                     or "go!" in str(name).lower()):
            return w
        for child in w.query_tree().children:
            found = find_dgf_window(child)
            if found is not None:
                return found
        return None

    win = find_dgf_window(root)
    if win is not None:
        try:
            win.set_input_focus(XX.InputFocus, XX.CurrentTime)
            disp.sync()
        except Exception:
            pass
    keyname = key
    keysym = XK.string_to_keysym(keyname)
    if keysym == 0:
        alt = keyname.capitalize()
        keysym = XK.string_to_keysym(alt)
    if keysym == 0:
        disp.close()
        raise RuntimeError(f"no keysym for key {key!r}")
    kc = disp.keysym_to_keycode(keysym)
    if kc == 0:
        disp.close()
        raise RuntimeError(f"no keycode for key {key!r}")
    xtest.fake_input(disp, XX.KeyPress, kc)
    disp.sync()
    time.sleep(hold_seconds)
    xtest.fake_input(disp, XX.KeyRelease, kc)
    disp.sync()
    disp.close()


def read_menu_work(game_pid: int) -> tuple[int, int, int] | None:
    """Read the active menu type, selected row, and process state without mutation."""
    # (2026-10-14) The boot window: the game maps the menu-work region well
    # after launch, so an early /proc/pid/mem read raises EIO. Retry with a
    # short sleep (the caller's own loop still bounds the total wait).
    for attempt in range(20):
        try:
            with open(f"/proc/{game_pid}/mem", "rb", buffering=0) as mem:
                mem.seek(MENU_WORK_PTR_ADDR)
                work = struct.unpack("<I", mem.read(4))[0]
                if not work:
                    return None
                mem.seek(work)
                menu_type = struct.unpack("<H", mem.read(2))[0]
                # The selected item is the halfword at +0x0a.  +0x10 is a separate
                # animation/work field and can remain zero while row 1 is visibly active.
                mem.seek(work + 0x0A)
                selection = struct.unpack("<H", mem.read(2))[0]
                mem.seek(work + 0x18)
                state = struct.unpack("<H", mem.read(2))[0]
            return menu_type, selection, state
        except OSError:
            if attempt == 19:
                raise
            time.sleep(2.0)


def wait_for_menu(predicate, timeout_seconds: float = 90.0) -> tuple[int, int, int]:
    """Wait for a specific menu state, using read-only process telemetry.
    (2026-10-15m) the default raised 25->90s: under llvmpipe the menu renders
    at ~6 fps and the boot-time asset load (the 294-page menu_mem decode)
    easily eats the old window before the menu state machine reaches the
    line-list state — the capture_shot select_map flow timed out on every
    attempt at the old ceiling."""
    deadline = time.monotonic() + timeout_seconds
    while time.monotonic() < deadline:
        menu = read_menu_work(pid())
        if menu is not None and predicate(menu):
            return menu
        time.sleep(0.15)
    raise RuntimeError("timed out waiting for requested menu state")


def press_until_menu(predicate, key: str, hold_seconds: float,
                     timeout_seconds: float = 90.0) -> tuple[int, int, int]:
    """Retry a menu edge input until read-only telemetry confirms its effect."""
    deadline = time.monotonic() + timeout_seconds
    while time.monotonic() < deadline:
        menu = read_menu_work(pid())
        if menu is not None and predicate(menu):
            return menu
        press(key, hold_seconds)
        time.sleep(2)
    raise RuntimeError(f"menu did not accept {key}")


LINE_TYPES = {"yamanote": 11, "chuo": 12, "osaka": 13, "tokaido": 14}


def select_map(line: str, index: int, sub_index: int = 0) -> None:
    """Use native menu input and verify that the requested non-tutorial row exists.

    Resumes correctly whether the game just booted (menu type 0) or is already
    sitting at a line's diagram list after a previous route's result screen
    returned there -- the two are indistinguishable to the caller and both are
    observed in back-to-back route runs.
    """
    target_type = LINE_TYPES[line]
    print(f"[select_map] requested line={line} (type {target_type}) index={index} "
          f"sub_index={sub_index}", flush=True)
    # A freshly launched process shows zeroed menu work before its title animation
    # can consume controller input.  The measured boot path takes about 20 seconds.
    # If the game is already past the title (e.g. returned here from a previous
    # route's result screen), menu_work is non-null immediately and this call
    # returns well before the timeout.
    # (2026-10-15s) THE WARNING SKIP: the boot lands on the Warning screen
    # (any confirm/cancel advances to the title) and its menu-work slot
    # reads 0 while it is up — the initial wait below times out on it
    # forever under the headless (no-input) boot. Press Return once BEFORE
    # the initial wait so the game is on the Title screen (menu-work = the
    # struct) when the state machine starts polling.
    press("Return", TITLE_ACCEPT_HOLD_SECONDS)
    try:
        current = wait_for_menu(lambda menu: menu[0] == 0 or menu[0] in LINE_TYPES.values(),
                                timeout_seconds=FRESH_MENU_READY_SECONDS + 10.0)
    except RuntimeError:
        time.sleep(FRESH_MENU_READY_SECONDS)
        current = wait_for_menu(lambda menu: menu[0] == 0 or menu[0] in LINE_TYPES.values())
    print(f"[select_map] initial menu state: type={current[0]} row={current[1]} "
          f"state={current[2]}", flush=True)
    if current[0] == 0:
        # The top menu starts at type 0. N + EB is the type-2 inspection position
        # and must remain selected until the game accepts the later route
        # inspection.
        wait_for_menu(lambda menu: menu[0] == 0)
        # (2026-10-15q) NAV-ONLY FLOW: the impl's menu input model latches
        # exactly six edges (Up/Down/Left/Right/Return|KP_ENTER/Escape) —
        # the digit keys are consumed elsewhere as the train's throttle
        # detents (the kDigitScancodes notch table, main.cpp:8160), so the
        # ORIG's front-panel press-0/backslash convention routed to the
        # notch and the title-acceptance state never reached 2. The impl's
        # title screen confirms straight with Return (the Push Start
        # Button), which lands in the ready top menu (state 2) directly.
        press("Return", TITLE_ACCEPT_HOLD_SECONDS)
        press_until_menu(lambda menu: menu[0] == 0 and menu[2] == 2,
                         "Return", TITLE_ACCEPT_HOLD_SECONDS)
        # The top menu's row selection is whatever was last left there -- e.g.
        # "Option" (row 3) after a manual detour into Options -- not
        # necessarily "Driver's work" (row 0). Confirming blindly here
        # previously drilled into whatever row was left selected (observed:
        # it walked into Options -> Display option instead of Driver's work,
        # requiring a manual recovery). Navigate to row 0 explicitly first.
        top_menu_selection = read_menu_work(pid())[1]
        for _ in range(top_menu_selection):
            press("Up", MENU_KEY_HOLD_SECONDS)
            time.sleep(0.3)
        press_until_menu(lambda menu: menu[0] in LINE_TYPES.values(),
                         CONFIRM_KEY, TITLE_ACCEPT_HOLD_SECONDS)
    # Right does not wrap from Tokaido back to Yamanote -- confirmed live:
    # navigating from Tokaido to Osaka with a fixed "always press Right"
    # loop failed outright ("could not select osaka route menu") because
    # the actual shortest path was one Left press, not three Right presses
    # assuming wraparound that doesn't exist. Choose direction from the
    # ordered line list instead of assuming Right always works.
    ordered_types = list(LINE_TYPES.values())
    current_type = read_menu_work(pid())[0]
    if current_type in ordered_types and target_type in ordered_types:
        step_key = "Right" if ordered_types.index(target_type) > ordered_types.index(current_type) else "Left"
    else:
        step_key = "Right"
    for _ in range(len(LINE_TYPES)):
        current_type = read_menu_work(pid())[0]
        if current_type == target_type:
            break
        press(step_key, MENU_KEY_HOLD_SECONDS)
        wait_for_menu(lambda menu: menu[0] != current_type)
    else:
        raise RuntimeError(f"could not select {line} route menu")
    print(f"[select_map] line list reached: type={read_menu_work(pid())[0]}", flush=True)
    # The line list retains whatever row was last selected (including from an
    # earlier route on this same line), so navigate by the *delta* to the
    # requested index rather than assuming the list starts at row 0.
    current_index = read_menu_work(pid())[1]
    step_key = "Down" if index >= current_index else "Up"
    print(f"[select_map] diagram row: current={current_index} target={index} "
          f"key={step_key} presses={abs(index - current_index)}", flush=True)
    for _ in range(abs(index - current_index)):
        before = read_menu_work(pid())
        # The first Down/Up right after returning from a result screen has been
        # observed to occasionally miss (menu animation/input-consumption not
        # yet settled) even though the row genuinely exists -- a manual retry
        # immediately succeeded. This has recurred more than once in a row on
        # the same transition on separate occasions, so retry the press up to
        # 3 times before concluding the row is actually unavailable, rather
        # than failing the whole route.
        for attempt in range(3):
            press(step_key, MENU_KEY_HOLD_SECONDS)
            try:
                wait_for_menu(lambda menu: menu[0] == target_type and menu[1] != before[1], 3.0)
                break
            except RuntimeError as exc:
                if attempt == 2:
                    raise RuntimeError(
                        f"requested {line} diagram index {index} is unavailable") from exc
    # Verify the navigation actually landed where requested before committing to
    # start the route. A silent mis-navigation here (observed live: ended up in
    # a different line's tutorial diagram entirely, with no error at any prior
    # step) is far worse than a loud crash, since once the route-lock Confirm
    # below fires the game leaves the menu system and this can no longer be
    # checked or undone without playing/aborting an unintended tutorial.
    landed = read_menu_work(pid())
    print(f"[select_map] pre-lock check: landed type={landed[0]} row={landed[1]} "
          f"state={landed[2]} (want type={target_type} row={index})", flush=True)
    if landed[0] != target_type or landed[1] != index:
        raise RuntimeError(
            f"navigation drifted before route lock: requested {line}#{index}, "
            f"landed at type={landed[0]} row={landed[1]}")
    if index == 0:
        raise RuntimeError(
            f"refusing to enter {line} diagram 0 (tutorial) via select_map")
    # First confirm opens the horizontal sub-route/direction chooser.  Choose it
    # before the second confirm locks the choice and enters controller inspection.
    press(CONFIRM_KEY, MENU_KEY_HOLD_SECONDS)
    time.sleep(5)
    after_first_confirm = read_menu_work(pid())
    print(f"[select_map] after first confirm (sub-route chooser open?): "
          f"type={after_first_confirm[0] if after_first_confirm else None} "
          f"row={after_first_confirm[1] if after_first_confirm else None}", flush=True)
    # The sub-route chooser retains whatever row was last selected there too --
    # confirmed live: a fresh select_map('chuo', 2, 2) that pressed Right twice
    # unconditionally overshot on the very first press (chooser wasn't at row 0
    # this time), drifting to Osaka's line list, even though the exact same
    # target had been reached cleanly moments earlier starting from row 1.
    # Mirror the diagram row's delta-based stepping above instead of a blind
    # fixed count.
    current_sub_index = after_first_confirm[1] if after_first_confirm else 0
    sub_step_key = "Right" if sub_index >= current_sub_index else "Left"
    step_count = abs(sub_index - current_sub_index)
    print(f"[select_map] sub-route row: current={current_sub_index} target={sub_index} "
          f"key={sub_step_key} presses={step_count}", flush=True)
    for step in range(step_count):
        press(sub_step_key, MENU_KEY_HOLD_SECONDS)
        time.sleep(2)
        # Confirmed live: an overshoot past the chooser's last valid item falls
        # through to the outer line-selection handler (Right/Left are also the
        # outer line-selection keys) instead of stopping or wrapping within the
        # chooser. Check after every single press so the exact drifting step is
        # pinpointed rather than only detected in aggregate afterward.
        after_step = read_menu_work(pid())
        print(f"[select_map] sub-route {sub_step_key} press {step + 1}/{step_count}: "
              f"type={after_step[0] if after_step else None} "
              f"row={after_step[1] if after_step else None}", flush=True)
        if after_step is None or after_step[0] != target_type:
            raise RuntimeError(
                f"sub-route chooser drifted on {sub_step_key} press {step + 1}/{step_count}: "
                f"expected type={target_type}, got type={after_step[0] if after_step else None} "
                f"row={after_step[1] if after_step else None}")
    landed_sub = read_menu_work(pid())
    landed_sub_index = landed_sub[1] if landed_sub else None
    print(f"[select_map] sub-route pre-lock check: landed row={landed_sub_index} "
          f"(want row={sub_index})", flush=True)
    if landed_sub_index != sub_index:
        raise RuntimeError(
            f"sub-route chooser landed at row={landed_sub_index}, wanted {sub_index}")
    before_lock = read_menu_work(pid())
    print(f"[select_map] before locking confirms: "
          f"type={before_lock[0] if before_lock else None} "
          f"row={before_lock[1] if before_lock else None}", flush=True)
    press(CONFIRM_KEY, MENU_KEY_HOLD_SECONDS)
    time.sleep(6)
    mid_lock = read_menu_work(pid())
    print(f"[select_map] between locking confirms: "
          f"type={mid_lock[0] if mid_lock else None} "
          f"row={mid_lock[1] if mid_lock else None}", flush=True)
    press(CONFIRM_KEY, MENU_KEY_HOLD_SECONDS)
    time.sleep(6)
    after_lock = read_menu_work(pid())
    print(f"[select_map] after locking confirms: "
          f"type={after_lock[0] if after_lock else None} "
          f"row={after_lock[1] if after_lock else None}", flush=True)
    # The type-2 "Start Check" screen accepts N+EB purely by physical position --
    # no confirm needed -- but that position must actually be *set*, not merely
    # inherited from an earlier route.  The controller is a persistent physical
    # detent, not a per-screen menu state: a prior route can end at any brake/
    # notch position (e.g. B2/N0 after a normal stop), and skipping this on a
    # resumed (non-fresh-boot) select_map left the Start Check screen sitting
    # indefinitely on "move handle to shown position" with no telemetry signal
    # the driving loop's decide() was watching for -- it silently did nothing
    # for the observed run's whole 6-minute wall-clock budget. Always (re-)prime
    # N+EB here regardless of which path reached this point.
    press("0")
    press("backslash")
    time.sleep(1)


def next_action(snapshot: Snapshot, decision: Decision) -> str | None:
    """One controller mutation at a time; ATS acknowledgement keeps brake before Space."""
    if decision.mode == "horn":
        return "x"
    if decision.mode == "atc-ack" and snapshot.brake == 0:
        return "bracketright"
    if decision.mode == "atc-ack" and decision.press_space:
        return "space"
    # Brake has controller precedence over power in the game.  In a protective
    # mode, apply the first brake detent before neutralising power so deceleration
    # begins one control interval earlier.
    if decision.mode in ("limit-brake", "station-brake", "stop-final") and (
            decision.brake is not None and snapshot.brake < decision.brake):
        return "bracketright"
    if decision.mode == "initial-inspection" and snapshot.brake < 9:
        return "backslash"
    if decision.press_enter:
        return CONFIRM_KEY
    # Never select power while a higher brake setting is still being released.
    # The game gives braking physical precedence, but scores simultaneous power
    # and brake as improper controller handling (penalty category 3).  Reach the
    # requested brake position first, then apply the requested power notch.
    if (decision.brake is not None and snapshot.brake > decision.brake and
            decision.notch is not None and decision.notch > 0):
        return "bracketleft"
    if decision.notch is not None and decision.notch != snapshot.notch:
        return str(decision.notch)
    if decision.brake is not None:
        if snapshot.brake < decision.brake:
            return "bracketright"
        if snapshot.brake > decision.brake:
            return "bracketleft"
    return None


def render(snapshot: Snapshot, state: DriveState, decision: Decision, action: str | None,
           enabled: bool) -> None:
    print("\033[2J\033[H", end="")
    print("\033[1mPROTOTYPE AUTODRIVE\033[0m  " + ("LIVE CONTROLLER" if enabled else "DRY RUN"))
    print(f"mode: {decision.mode:18} reason: {decision.reason}")
    print(f"life: {snapshot.life:3}  penalties: {list(snapshot.penalties)}")
    print(f"bonus: {snapshot.total_bonus:6}  observed award: {state.last_bonus_event or '-'}")
    print(f"horn event: state={snapshot.horn_state} pointer=0x{snapshot.horn_event_pointer:x}")
    print(f"time: {snapshot.current_time}/{snapshot.scheduled_time}  delta: {snapshot.current_time - snapshot.scheduled_time:+d}")
    print(f"speed: {snapshot.speed:5.1f}  limits: {snapshot.track_limit:.0f}/{snapshot.atc_limit:.0f}/{snapshot.next_limit:.0f}  distance: {snapshot.distance_to_stop:7.1f}m")
    print(f"controller: B{snapshot.brake} P{snapshot.notch}  target: B{decision.brake if decision.brake is not None else '-'} P{decision.notch if decision.notch is not None else '-'}")
    print(f"game: GC=0x{snapshot.game_condition:x} scene={snapshot.scene_id} station={snapshot.station_start} run={snapshot.run_distance:.1f}m action: {action or '-'}")
    print(f"state: started={state.started} departure={state.awaiting_departure} atc-ack={state.atc_ack_sent} terminal={state.terminal or '-'}")
    print(f"greedy: curve_k={state.station_curve_k} gsensor_tripped={state.gsensor_tripped} "
          f"active_limit_seen={state.active_limit_seen}")
    print(f"train: weight={snapshot.train_weight:.1f} formation={snapshot.train_formation} "
          f"axles={snapshot.train_axles} ac={snapshot.train_motor_ac} accele_up={snapshot.accele_up}")
    print(f"env: gsensor={snapshot.gsensor:5.1f} (bonus<70 penalty>=90) tunnel={snapshot.in_tunnel} "
          f"weather={snapshot.weather} curve_resist={snapshot.curve_resist:.3f}")
    print("\n\033[2mCtrl-C stops. One notch/brake action every 0.72 s; dry-run sends no keys.\033[0m")
    sys.stdout.flush()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", action="store_true", help="allow controller keystrokes")
    parser.add_argument("--menu-line", choices=("yamanote", "chuo", "osaka", "tokaido"))
    parser.add_argument("--menu-index", type=int, default=1,
                        help="timetable index (zero when the live route is a scored map)")
    parser.add_argument("--menu-sub-index", type=int, default=0,
                        help="horizontal sub-route/direction index")
    parser.add_argument("--tick", type=float, default=0.12)
    parser.add_argument("--max-seconds", type=float, default=1800)
    parser.add_argument("--record", help="append telemetry, decision, and action JSONL")
    args = parser.parse_args()
    if args.menu_line and not args.run:
        parser.error("--menu-line requires --run")
    if args.menu_index < 0:
        parser.error("menu index must be non-negative")
    if args.menu_sub_index < 0:
        parser.error("menu sub-index must be non-negative")
    if args.menu_line:
        select_map(args.menu_line, args.menu_index, args.menu_sub_index)

    state = DriveState()
    started_at = time.monotonic()
    last_control = 0.0
    # Pre-play stall watchdog: any screen before the driving loop's "running"
    # state is reached (menu confirmations, the N+EB Start Check, boarding,
    # door interlocks) is normally advanced by decide()'s telemetry-driven
    # modes.  An unrecognised or mis-primed screen -- e.g. the Start Check
    # sitting on a stale "move handle to shown position" prompt after a
    # resumed select_map skipped priming the physical controller -- produces
    # no telemetry change at all and previously hung silently for the full
    # --max-seconds budget.  Nudge with alternating N+EB / Confirm presses
    # once telemetry has been static too long, and fail loudly rather than
    # burn the whole timeout if nudging never unsticks it.
    stall_signature = None
    stall_since = started_at
    stall_nudges = 0
    last_nudge_at = started_at
    record = open(args.record, "a", encoding="utf-8") if args.record else None
    try:
        while time.monotonic() - started_at < args.max_seconds:
            snapshot = read_snapshot(pid())
            # Defense in depth against silent mis-navigation into the actual
            # tutorial diagram (index 0): its penalty tracking pins slot 1 to
            # the sentinel -999 (confirmed live: station 桜ノ宮, distance
            # 1600m, schedule delta +1287s -- all clearly anomalous). This is
            # NOT the same thing as station_start==7, which decide() already
            # treats as a normal, legitimately-scored running state alongside
            # station_start==4 (confirmed live on this same diagram 01 run:
            # station_start reached 7 with ordinary-looking penalty deltas
            # like -20/-60, real point loss from standing too long, not the
            # -999 sentinel) -- an earlier version of this guard wrongly
            # aborted on station_start==7 itself and crashed a legitimate run.
            if snapshot.penalties[1] == -999:
                raise RuntimeError(
                    f"unexpected tutorial-diagram penalty sentinel (slot 1 == -999) at "
                    f"game_condition=0x{snapshot.game_condition:x} station_start={snapshot.station_start} "
                    f"distance_to_stop={snapshot.distance_to_stop:.1f}m -- "
                    f"aborting rather than silently driving an unrequested tutorial")
            state, decision = decide(state, snapshot)
            action = next_action(snapshot, decision)
            now = time.monotonic()

            if not state.started:
                signature = (snapshot.game_condition, snapshot.station_start,
                            snapshot.brake, snapshot.notch, snapshot.scene_id)
                if signature != stall_signature:
                    stall_signature = signature
                    stall_since = now
                    stall_nudges = 0
                elif now - stall_since >= STALL_FAIL_SECONDS:
                    # stall_since intentionally is NOT reset by nudges below --
                    # it marks the true start of this stall, so this threshold
                    # is reached regardless of how many nudges were tried. A
                    # previous version reset stall_since on every nudge, which
                    # restarted the clock each time and could never reach this
                    # branch: confirmed live, a run sat at identical telemetry
                    # (GC=0x0, scene=5, life=0) for the entire 3600s budget,
                    # nudging every 15s (240 times) without ever failing loudly.
                    raise RuntimeError(
                        f"pre-play stall: telemetry unchanged for {now - stall_since:.0f}s "
                        f"at game_condition=0x{snapshot.game_condition:x} "
                        f"station_start={snapshot.station_start} scene_id={snapshot.scene_id} "
                        f"after {stall_nudges} recovery nudges")
                elif (args.run and now - stall_since >= STALL_NUDGE_SECONDS and
                      now - last_nudge_at >= STALL_NUDGE_SECONDS):
                    # Alternate the two known-good "unstick" inputs: re-prime
                    # N+EB (covers the Start Check case above), then Confirm
                    # (covers an unconsumed menu edge).
                    if stall_nudges % 2 == 0:
                        press("0")
                        press("backslash")
                    else:
                        press(CONFIRM_KEY)
                    stall_nudges += 1
                    last_nudge_at = now

            # One controller mutation at a time preserves the game's own edge and
            # repeat logic. ATS acknowledgement remains time-critical.
            urgent = decision.mode in ("atc-ack", "boarding", "transition",
                                       "section-ready", "door-depart-ready", "horn")
            sent = False
            if action and args.run and (urgent or now - last_control >= MIN_CONTROL_INTERVAL):
                press(action)
                last_control = now
                sent = True
            elif action and not args.run:
                action = "dry:" + action
            elif action:
                action = "held:" + action
            if sent:
                state = action_applied(state, decision, action)
            render(snapshot, state, decision, action, args.run)
            if record:
                record.write(json.dumps({"snapshot": asdict(snapshot), "state": asdict(state),
                                         "decision": asdict(decision), "action": action}) + "\n")
                record.flush()
            if state.terminal:
                return 0 if state.terminal == "complete" else 2
            time.sleep(args.tick)
    except KeyboardInterrupt:
        return 130
    finally:
        if record:
            record.close()
    return 124


if __name__ == "__main__":
    raise SystemExit(main())
