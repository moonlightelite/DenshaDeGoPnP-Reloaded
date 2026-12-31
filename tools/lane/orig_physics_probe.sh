#!/bin/bash
# orig_physics_probe.sh - drive the ORIGINAL Densha de GO! (RPi5, native armhf) through a scripted physics program from the
# Osaki standstill (Yamanote diagram 01) and log every game frame (secs*60 + timecnt) with the physics registers read from
# /proc/PID/mem: Speed (0x6d2470, km/h), RunDist, DistStop, Noch/Brake, GSensePower, AirBrakePress{,Bk}, _RunMove, Rc ...
#
# Copy of tools/lane/orig_inplay_robust.sh up to the departure (same menu navigation, same Xvfb/dgf start-up, own PIDs only),
# with the live-wait replaced by a frame-logging loop, followed by the probe program. Run it with PROGRESS_M=1 (power applied at
# the departure; the run only goes live with power on). The 9th argument selects the program:
#   mixed (default)  P5 from standstill / N coast / B3 / P3 / B6 / P2 / P4 / B1 / final stop
#   stop             stopping distances: P5 to 62 km/h then "B3" to standstill, P5 to 45 then "B5", P4 to 30 then "B2" - the scripted keys
#                    cannot hold B2-B7 (a tap from B1 lands on B8, the lever steps continuously while a key is held), so the lever
#                    flips between steps; use the logged brake column and replay it (rpi5_physics_trace.sh / stop_distances.py)
#   fixed            the two steps that do stay put: B1 (first tap from release) and B8 (next tap), each from 50 km/h to standstill
#   stopsta[:VARIANT] station-stop judgement (the first Yamanote 01 stop, Shinagawa, tier 0): P5 to 55 km/h, coast, B1 timed to stop short of the
#                    5 m window; then P1 creep into the window at 2-3 km/h and B1 to a stop just past the line; the logged frames carry
#                    GameCondition/Bk and mainMapMode (cols gcbk, mode) and the tail (summary, doors, next departure) is recorded on a wall
#                    clock because TimeCtl stops in the replay mode. VARIANT: roll (default: B1 down to 3.2 km/h ~14 m short, brake released, the train
#                    rolls through the window under the rolling resistance alone and stops there: no power is applied - a notch increase inside the
#                    50 m ReAccessNear zone cost the first creep run its whole life at once), creep (B1 stop 15 m short, then a P1 creep: dies),
#                    over (B1 timed to stop ~8 m past the line), fast (P5 to 62, B8 first so the leg is on time - the late penalty, -20 per 10 s from
#                    15 s late, killed the two slow runs - then a closed-loop switch to B1 and a release when the predicted roll-out ends 0.8 m short)
#   tools/lane/rpi5_orig.sh tools/lane/orig_physics_probe.sh 1 0 TAG 16.5 - 0.6 0 0 [mixed|stop|fixed [DIAGRAM_ROW [DIAGRAM_LINE]]]
#   ("-" for the unused SNAPS argument: rpi5_orig.sh drops an empty-string argument; DIAGRAM_ROW 1 = Yamanote 01, 2 = Yamanote 02 ...;
#   DIAGRAM_LINE = Right presses of the line keys before the Down presses: 1 = Chuo line; 12th argument CAM=1 adds the camera registers (CameraVec0/1,
#   _RunRoutePos, _ViewCant, trainsway ...) to probe.csv, see the CAM block below)
# Outputs on the RPi5 in $HOME/inplay_runs/TAG/: probe.csv (one row per game frame), drive.log (static registers + marks).
# Frame numbers are secs*60 + timecnt (TimeCtl 0x2137ec); analyse with tools/lane/physics_compare.py.
set -u
PROGRESS_M=${1:-758}
SPEED_MPS=${2:-0}
TAG=${3:-p${PROGRESS_M}}
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/inplay_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
OUT=$OUT_ROOT/$TAG

if ! python3 -c "import sys; sys.exit(0 if float(sys.argv[1]) >= 0 and float(sys.argv[2]) == 0 else 1)" "$PROGRESS_M" "$SPEED_MPS"; then
    echo "error: PROGRESS_M must be >= 0 and SPEED_MPS must be 0 (standstill only)" >&2
    exit 2
fi
if pgrep -x dgf >/dev/null; then echo "error: a dgf is already running (pid $(pgrep -x dgf | head -1)) - not touching it" >&2; exit 3; fi
if [ -e "/tmp/.X11-unix/X${DISP#:}" ]; then echo "error: display $DISP is in use" >&2; exit 3; fi
mkdir -p "$OUT" || exit 4
cd "$GAME_DIR" || exit 4

cleanup() {
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill "$P" 2>/dev/null
    sleep 2
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
    [ -s "$OUT/xvfb.pid" ] && X=$(cat "$OUT/xvfb.pid") && [ -d "/proc/$X" ] && kill "$X" 2>/dev/null
}
trap cleanup EXIT

# start the private 1280x720 display; Xvfb can fail its XKB keymap step under load, so retry
started=0
: > "$OUT/xvfb_attempts.log"
for attempt in 1 2 3; do
    setsid Xvfb "$DISP" -screen 0 1280x720x24 -nolisten tcp > "$OUT/xvfb.log" 2>&1 < /dev/null &
    for i in $(seq 1 30); do
        DISPLAY=$DISP xdpyinfo >/dev/null 2>&1 && break
        sleep 0.5
    done
    if DISPLAY=$DISP xdpyinfo >/dev/null 2>&1; then started=1; break; fi
    { echo "attempt $attempt failed:"; cat "$OUT/xvfb.log"; } >> "$OUT/xvfb_attempts.log"
    sleep 3
done
if [ "$started" != 1 ]; then
    echo "error: Xvfb $DISP did not start (see $OUT/xvfb_attempts.log)" >&2
    exit 4
fi
pgrep -f "^Xvfb $DISP " | head -1 > "$OUT/xvfb.pid"
DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

VCRUISE=${4:-16.5} SNAPS=${5:-} ASERV=${6:-0.6} HOLD_S=${7:-0} STATION=${8:-0} PROBE_PROGRAM=${9:-mixed} DIAGRAM_ROW=${10:-1} DIAGRAM_LINE=${11:-0} CAM=${12:-0} DISP=$DISP OUT=$OUT PROGRESS_M=$PROGRESS_M TAG=$TAG DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import os, sys, time, struct, subprocess, math

TS = float(os.environ.get("ORIG_TS", "2.0"))
DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; TAG = os.environ["TAG"]
T = float(os.environ["PROGRESS_M"]); PID = int(os.environ["DGF_PID"])
ADDR = {"gc": (0x6d74cc, "I"), "menu": (0x6180c0, "I"), "speed": (0x6d2470, "f"),
        "notch": (0x6d1a44, "I"), "brake": (0x6d1a3c, "I"),
        "runDist": (0x6f0454, "f"), "distStop": (0x6ec1c4, "f"),
        "lim": (0x6d2e2c, "f"), "atc": (0x6d2e48, "f"), "limn": (0x6d2e3c, "f")}   # posted / ATC / next limit (km/h)
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "drive.log"), "w")

def say(msg):
    LOG.write(msg + "\n"); LOG.flush()

def state():
    out = {}
    with open("/proc/%d/mem" % PID, "rb") as f:
        for k, (a, t) in ADDR.items():
            f.seek(a)
            out[k] = struct.unpack("<" + t, f.read(4))[0]
    return out

def fmt(s):
    return "gc=%d v=%.3f notch=%d brake=%d runDist=%.3f distStop=%.3f" % (
        s["gc"], s["speed"], s["notch"], s["brake"], s["runDist"], s["distStop"])

def alive():
    return os.path.isdir("/proc/%d" % PID)

def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout

def key(k, hold=0.15):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold * TS)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)

def wait_for(pred, timeout, step=0.5):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if pred():
            return True
        time.sleep(step)
    return False

# window: first client window on the display
WIN = None
t0 = time.time()
while WIN is None and time.time() - t0 < 60:
    ids = xdo("search", "--name", "Densha").split()
    if ids:
        WIN = ids[0]
    else:
        time.sleep(1)
if WIN is None:
    say("error: game window not found"); sys.exit(5)
geo = subprocess.run(["xwininfo", "-id", WIN], env=ENV, capture_output=True, text=True).stdout
say("window %s geometry: %s" % (WIN, " ".join(l.strip() for l in geo.splitlines() if "Width" in l or "Height" in l)))

# title screen: the first Enter is accepted once the title has settled (~40 s after the window)
time.sleep((40) * TS)
say("title: Return")
key("Return"); time.sleep((6) * TS)                         # title -> Top Menu (Driver's work)
key("Return"); time.sleep((5) * TS)                         # Top Menu -> Yamanote diagram list (row 00 highlighted)
for _ in range(int(os.environ.get("DIAGRAM_LINE", "0"))):
    key("Right"); time.sleep((1.5) * TS)                    # Right/Left are the line keys of the diagram list: Yamanote -> Chuo -> Osaka -> Tokaido
ROW = int(os.environ.get("DIAGRAM_ROW", "1"))
for _ in range(ROW):
    key("Down"); time.sleep((1.5) * TS)                     # cursor 00 (tutorial) -> 01 (non-tutorial) -> 02 ...
say("diagram row %02d selected: %s" % (ROW, fmt(state())))
key("Return"); time.sleep((5) * TS)                         # diagram 01 -> Normal Mode route select
key("Return"); time.sleep((6) * TS)                         # route select -> Start Check (controller)
ok = False
for attempt in range(6):
    key("0", 0.4); time.sleep((1.0) * TS)                   # master controller to N
    key("backslash", 0.4); time.sleep((1.0) * TS)           # brake to EB (the start check's indicated position)
    for _ in range(9):
        key("bracketleft", 0.3); time.sleep((0.3) * TS)     # release the brake back toward release
    say("start check attempt %d: %s" % (attempt, fmt(state())))
    if wait_for(lambda: state()["gc"] in (260, 262, 1, 3), 20 * TS):
        ok = True
        break
s = state(); say("after start check: " + fmt(s))
if not ok:
    subprocess.run(["scrot", "-o", os.path.join(OUT, "fail_%s.png" % TAG)], env=ENV, capture_output=True, timeout=30)
    say("error: the run did not reach the departure state"); sys.exit(6)

# departure: N, EB, release, then P5; Return unlocks a GC=0 wait until the run is live (GC 1 or 3)
if s["gc"] in (260, 262):
    key("0"); time.sleep((0.5) * TS)
    key("backslash"); time.sleep((0.5) * TS)
    for _ in range(9):
        key("bracketleft", 0.12); time.sleep((0.1) * TS)
    if T > 0:
        key("5"); time.sleep((0.5) * TS)

# ===========================================================================================================
# PHYSICS PROBE body (appended to the navigation above). Scripted constant-notch / constant-brake segments from
# the Osaki standstill; every new game frame (secs*60 + timecnt) is logged with the physics registers.
# ===========================================================================================================
import csv
PROGRAM = os.environ.get("PROBE_PROGRAM", "mixed")

ADDR.update({
    "secs": (0x6d360c, "i"),      # game_status+0x314: in-game seconds (TimeCtl 0x2137ec); +timecnt = frame counter
    "tcnt": (0x6f03e0, "i"),      # timecnt: frames within the second (0..59)
    "gsense": (0x6d245c, "f"),    # GSensePower (setGsensor 0x1b9620)
    "weight": (0x6d248c, "f"),    # TrnAllWeight (ttTrainInit)
    "josy": (0x6d2480, "f"),      # Josyaritsu_
    "form": (0x6d2468, "H"),      # TrnFormation_
    "limcr": (0x6d2476, "h"),     # LimCr_
    "dencon": (0x6d557c, "I"),    # isdencon (getIsDencon 0x1dbc94)
    "airbp": (0x6d2448, "f"),     # AirBrakePress
    "airbpbk": (0x6d244c, "f"),   # AirBrakePressBk
    "bpbk": (0x6d2444, "f"),      # BrakePowerBk
    "runmove": (0x6f0450, "f"),   # _RunMove (m/frame)
    "rc": (0x6d2478, "f"),        # Rc (curve resistance)
    "prerun": (0x6d2464, "f"),    # PreRunMove
})


_MEM = [None]
# (name, address, struct format); blocks are read with one pread each
_BLOCKS = [
    (0x6d2440, 0x60, [("bpbk", 0x6d2444, "f"), ("airbp", 0x6d2448, "f"), ("airbpbk", 0x6d244c, "f"), ("gsense", 0x6d245c, "f"),
                      ("prerun", 0x6d2464, "f"), ("form", 0x6d2468, "H"), ("speed", 0x6d2470, "f"), ("rc", 0x6d2478, "f"),
                      ("limcr", 0x6d2476, "h"), ("josy", 0x6d2480, "f"), ("weight", 0x6d248c, "f")]),
    (0x6d1a3c, 0x0c, [("brake", 0x6d1a3c, "I"), ("notch", 0x6d1a44, "I")]),
    (0x6f0450, 0x08, [("runmove", 0x6f0450, "f"), ("runDist", 0x6f0454, "f")]),
    (0x6d360c, 0x04, [("secs", 0x6d360c, "i")]),
    (0x6f03e0, 0x04, [("tcnt", 0x6f03e0, "i")]),
    (0x6d74cc, 0x10, [("gc", 0x6d74cc, "I"), ("gcbk", 0x6d74d0, "I"), ("mode", 0x6d74d4, "I"), ("modebk", 0x6d74d8, "I")]),
                                              # GameCondition / GameConditionBk / mainMapMode / mainMapModeBk (setMainMapMode 0x1e7974)
    (0x6ec1c4, 0x04, [("distStop", 0x6ec1c4, "f")]),
    (0x6d2e2c, 0x04, [("lim", 0x6d2e2c, "f")]),
    (0x6d2e48, 0x04, [("atc", 0x6d2e48, "f")]),
    (0x6d2e3c, 0x04, [("limn", 0x6d2e3c, "f")]),
    (0x6d557c, 0x04, [("dencon", 0x6d557c, "I")]),
    (0x6180c0, 0x04, [("menu", 0x6180c0, "I")]),
    (0x6d3300, 0x08, [("life", 0x6d3300, "i"), ("bonus", 0x6d3304, "i")]),          # score_status life / total bonus
    (0x6d33e8, 0x04, [("reacc", 0x6d33e8, "i")]),                                    # score_status+0xe8: the cat-10 (ReAccessNear) penalty accumulator
    (0x6d7960, 0x08, [("srframe", 0x6d7960, "i"), ("srmode", 0x6d7964, "i")]),      # shortReplayMapFunc statics frame / mode (0x1e9520)
    (0x6d7970, 0x10, [("stcnt", 0x6d7970, "i"), ("stwait", 0x6d7974, "i"), ("stmode", 0x6d7978, "i")]),   # startMapFunc statics cnt / morimori_wait / mode (0x1e9968)
    (0x6f03e8, 0x04, [("tcmode", 0x6f03e8, "i")]),                                   # TimeCtlMode (StopTimeCtl 0x213940 writes 1, MoveTimeCtl 0x213950 writes 0)
]
# CAM=1 (camera probe, 2026-10-21; default off, the default CSV is unchanged): the cab camera registers GameViewProc 0x1dc358 produces, so the
# ORIGINAL's camera can be compared with the implementation's DGF_CAMLOG per game frame: _RunRoutePos (routeID, dist), _RunDir, ViewType, CameraVec0/1
# (eye / look in base space: look - eye gives the view yaw), _ViewCant, _MainViewRot, the trainsway oscillator block (0x6d55a8: amp1 out1 phase1 amp2
# out2 phase2 amp3 out3 phase3) and gamese_lowerneeds+0x1c (the branch-point flag _addviewcant reads).
CAM = os.environ.get("CAM", "") == "1"
if CAM:
    _BLOCKS += [
        (0x6f0434, 0x08, [("rid", 0x6f0434, "i"), ("rdist", 0x6f0438, "f")]),
        (0x6f0458, 0x04, [("rundir", 0x6f0458, "i")]),
        # one read for the whole view block 0x6d55a0..0x6d55dc: _addviewcant's statics (ril_point, cant_comprange, cnt, cycle, addviewcant, comp_addviewcant),
        # the trainsway oscillators and ViewType (a single pread keeps the fields of one frame together far better than seven)
        (0x6d55a0, 0x40, [("ril", 0x6d55a0, "i"), ("crange", 0x6d55a4, "f")] +
                         [("sw%d" % k, 0x6d55a8 + 4 * k, "f" if k % 3 != 2 else "i") for k in range(9)] +
                         [("acnt", 0x6d55cc, "i"), ("acyc", 0x6d55d0, "i"), ("aval", 0x6d55d4, "f"), ("acomp", 0x6d55d8, "f"), ("vt", 0x6d55dc, "i")]),
        (0x6d5604, 0x14, [("mrx", 0x6d5604, "f"), ("mry", 0x6d5608, "f"), ("mrh1", 0x6d560c, "f"), ("mrh2", 0x6d5610, "f"), ("vcant", 0x6d5614, "f")]),
        (0x6e17ec, 0x20, [("cv1x", 0x6e17ec, "f"), ("cv1y", 0x6e17f0, "f"), ("cv1z", 0x6e17f4, "f"),
                          ("cv0x", 0x6e17fc, "f"), ("cv0y", 0x6e1800, "f"), ("cv0z", 0x6e1804, "f")]),
        (0x6d6174, 0x04, [("g1c", 0x6d6174, "i")]),
    ]
    CAM_COLS = ["rid", "rdist", "rundir", "vt", "cv0x", "cv0y", "cv0z", "cv1x", "cv1y", "cv1z", "vcant", "mrx", "mry", "mrh1", "mrh2", "g1c"] + \
               ["sw%d" % k for k in range(9)] + ["ril", "crange", "acnt", "acyc", "aval", "acomp"]
else:
    CAM_COLS = []


def state():
    if _MEM[0] is None:
        _MEM[0] = os.open("/proc/%d/mem" % PID, os.O_RDONLY)
    fd = _MEM[0]
    out = {}
    for base, size, fields in _BLOCKS:
        buf = os.pread(fd, size, base)
        for name, addr, fmt in fields:
            out[name] = struct.unpack_from("<" + fmt, buf, addr - base)[0]
    return out


COLS = ["wall", "frame", "speed", "runDist", "distStop", "notch", "brake", "gc", "gsense", "airbp", "airbpbk", "bpbk",
        "runmove", "rc", "lim", "event", "gcbk", "mode", "srmode", "srframe", "stmode", "stcnt", "tcmode", "life", "reacc"] + CAM_COLS
def camvals(s):
    return [("%d" % s[c]) if isinstance(s[c], int) else ("%.7g" % s[c]) for c in CAM_COLS]


CSV = open(os.path.join(OUT, "probe.csv"), "w", newline="")
W = csv.writer(CSV)
W.writerow(COLS)
_last = [None]
_event = [""]
WALL_ROWS = [False]
_last_cond = [None]
_last_wall = [0.0]
T0 = time.time()


def rec():
    s = state()
    k = (s["secs"], s["tcnt"])
    if k != _last[0]:
        _last[0] = k
        W.writerow(["%.3f" % (time.time() - T0), s["secs"] * 60 + s["tcnt"], "%.6f" % s["speed"], "%.4f" % s["runDist"],
                    "%.3f" % s["distStop"], s["notch"], s["brake"], s["gc"], "%.4f" % s["gsense"], "%.2f" % s["airbp"],
                    "%.2f" % s["airbpbk"], "%.2f" % s["bpbk"], "%.6f" % s["runmove"], "%.4f" % s["rc"], "%.1f" % s["lim"],
                    _event[0], s["gcbk"], s["mode"], s["srmode"], s["srframe"], s["stmode"], s["stcnt"], s["tcmode"], s["life"], s["reacc"]] + camvals(s))
        _event[0] = ""
        CSV.flush()
    elif WALL_ROWS[0] and (s["gc"], s["gcbk"], s["mode"], s["srmode"], s["stmode"], s["tcmode"]) != _last_cond[0] or WALL_ROWS[0] and time.time() - _last_wall[0] > 0.25:
        # tail mode (stopsta): TimeCtl stops in the replay/summary modes, so the frame stamp stops advancing; keep logging on a
        # wall clock and on every condition/mode change (the frame column repeats the last stamp)
        W.writerow(["%.3f" % (time.time() - T0), s["secs"] * 60 + s["tcnt"], "%.6f" % s["speed"], "%.4f" % s["runDist"],
                    "%.3f" % s["distStop"], s["notch"], s["brake"], s["gc"], "%.4f" % s["gsense"], "%.2f" % s["airbp"],
                    "%.2f" % s["airbpbk"], "%.2f" % s["bpbk"], "%.6f" % s["runmove"], "%.4f" % s["rc"], "%.1f" % s["lim"],
                    "wall|" + _event[0], s["gcbk"], s["mode"], s["srmode"], s["srframe"], s["stmode"], s["stcnt"], s["tcmode"], s["life"], s["reacc"]] + camvals(s))
        _event[0] = ""
        CSV.flush()
        _last_wall[0] = time.time()
    _last_cond[0] = (s["gc"], s["gcbk"], s["mode"], s["srmode"], s["stmode"], s["tcmode"])
    return s


def mark(msg):
    _event[0] = (_event[0] + "|" if _event[0] else "") + msg
    say("MARK " + msg)


def gframe(s):
    return s["secs"] * 60 + s["tcnt"]


def until(pred, timeout, label):
    """Wait for pred(state); `timeout` is GAME seconds (the RPi5 often runs the original at a few fps, wall time is useless)."""
    s = rec()
    f0 = gframe(s)
    t0 = time.time()
    while gframe(s) - f0 < timeout * 60 and time.time() - t0 < 1500:
        s = rec()
        if pred(s):
            return s
        time.sleep(0.002)
    say("TIMEOUT %s" % label)
    return rec()


def press(k, hold=0.12, minhold=0.5):
    """Key down/up with the recorder running during the hold (so no frames are lost). The hold is at least `minhold` s: the game
    samples the keyboard once per loop iteration and runs at a few fps on the loaded RPi5. (Return must NOT be held that long: a
    held Return toggles the pause menu, gc 3, several times.)"""
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    t0 = time.time()
    while time.time() - t0 < max(hold * TS, minhold):
        rec(); time.sleep(0.002)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)


def settle(sec):
    """Record for `sec` GAME seconds."""
    s = rec()
    f0 = gframe(s)
    t0 = time.time()
    while gframe(s) - f0 < sec * 60 and time.time() - t0 < 600:
        s = rec(); time.sleep(0.002)


def set_brake(n):
    """Brake lever to exactly step n (0 = release, 9 = EB) with single taps. A HELD ] / [ keeps stepping and accelerates (B1 jumps to B8
    within a few frames), so every tap is released as soon as the register shows a change; then the next tap follows."""
    for _ in range(40):
        s = rec()
        b = s["brake"]
        if b == n:
            return s
        k = "bracketright" if b < n else "bracketleft"
        subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
        t0 = time.time()
        while time.time() - t0 < 3.0:
            s = rec()
            if s["brake"] != b:
                break
        subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
        settle(0.3)
    return rec()


def set_notch(n):
    for _ in range(6):
        s = rec()
        if s["notch"] == n:
            return s
        press(str(n), 0.12); settle(0.15)
    return rec()



# probe: the departure sequence above left P5 notched; press Return until the run is live, logging every frame from the start
last_ret = 0.0
t0w = time.time()
while time.time() - t0w < 900:   # Yamanote row 02 (Ikebukuro) had not gone live after 150 s of Returns; row 01 needs seconds
    s = rec()
    if s["gc"] == 1:
        break
    if time.time() - last_ret > 1.5 * TS:
        last_ret = time.time()
        press("Return", 0.15, minhold=0.0)      # gc 0: starts the run; gc 3 (pause menu, "resume" highlighted): resumes it
    time.sleep(0.002)
s = state(); say("departure: " + fmt(s))
s = rec()
say("PROBE static: weight=%.4f josyaritsu=%.1f formation=%d limCr=%d isdencon=%d lim=%.1f atc=%.1f speed=%.3f program=%s" % (
    s["weight"], s["josy"], s["form"], s["limcr"], s["dencon"], s["lim"], s["atc"], s["speed"], PROGRAM))
if s["gc"] != 1:
    say("error: not live (gc=%d)" % s["gc"]); sys.exit(7)
mark("live")


def guard(s):
    return s["gc"] != 1 or s["distStop"] < 250.0


def finish_stop(why):
    """Stop the train (B1, then B8 - the only steps the keys can hold, see the `fixed` program; a set_brake(3) loop flips B1 <-> B8
    for ever and kept the run alive for an hour) so the run ends cleanly."""
    mark("final stop (%s)" % why)
    set_notch(0)
    set_brake(1)
    until(lambda s: s["speed"] < 25.0, 90, "final stop B1")
    set_brake(8)
    until(lambda s: s["speed"] < 0.02, 60, "final stop standstill")
    settle(3)
    sys.exit(0)


def accel_to(notch, vmax, label, timeout=120):
    mark("%s from %.1f" % (label, rec()["speed"]))
    set_notch(notch)
    s = until(lambda s: s["speed"] >= vmax or guard(s), timeout, "%s to %.0f" % (label, vmax))
    if guard(s): finish_stop("guard " + label)
    return s


def hold_brake_to_stop(step, label):
    """Hold ONE brake step from the current speed all the way to standstill (fixed-step stopping distance)."""
    set_notch(0)
    s = rec()
    mark("%s from %.2f km/h, runDist %.2f" % (label, s["speed"], s["runDist"]))
    set_brake(step)
    s = until(lambda s: s["speed"] < 0.0005 or guard(s), 120, "%s to standstill" % label)
    mark("%s standstill runDist %.2f" % (label, rec()["runDist"]))
    if s["gc"] != 1: finish_stop("guard after " + label)
    set_brake(0)
    settle(3)


if PROGRAM == "stop":
    # Fixed-step stopping distances: P5 up to 62 km/h (the posted limit is 65), coast 4 s, hold one brake step to standstill.
    say("program stop: B3 from 62, then B5 from 45, then B2 from 30")
    accel_to(5, 62.0, "P5")
    settle(0)
    set_notch(0)
    settle(4)
    hold_brake_to_stop(3, "B3")
    accel_to(5, 45.0, "P5")
    hold_brake_to_stop(5, "B5")
    accel_to(4, 30.0, "P4")
    hold_brake_to_stop(2, "B2")
    finish_stop("end of program")
elif PROGRAM == "fixed":
    # Constant brake steps the scripted keys can actually hold on the original: the first tap from release lands on B1 and the next tap
    # from B1 jumps to B8 (the lever steps continuously while a bracket key is held, so B2-B7 cannot be held); both stay put afterwards.
    say("program fixed: B1 and B8 held from 50 km/h to standstill")
    accel_to(5, 50.0, "P5")
    settle(0)
    set_notch(0)
    settle(3)
    hold_brake_to_stop(1, "B1")
    accel_to(5, 50.0, "P5")
    set_notch(0)
    settle(3)
    hold_brake_to_stop(8, "B8")
    finish_stop("end of program")
elif PROGRAM.startswith("stopsta"):
    # Station-stop judgement (eventStopLine 0x1be6cc: _RunMove == 0.0 && RUNNING && judgeStopLine(DistStop) == 1). The first stop of
    # Yamanote 01 (Osaki -> Shinagawa, DistStop 2054 at the start, difficulty tier 0: outer window 5.0 m + 0.01).
    VARIANT = PROGRAM.partition(":")[2] or "roll"
    # B1 steady stopping distance (m) from a speed (km/h): the original's own B1 run of phys7 (49.757 km/h at the first B1 frame ->
    # standstill after 383.5 m / 3340 frames; probe.csv rows, runDist differences)
    B1_TBL = [(0.0, 0.0), (0.5, 0.03), (1.0, 0.13), (1.5, 0.32), (2.0, 0.57), (2.5, 0.92), (3.0, 1.32), (4.0, 2.43), (5.0, 3.80),
              (6.0, 5.60), (8.0, 9.89), (10.0, 15.70), (15.0, 35.41), (20.0, 63.01), (25.0, 98.20), (30.0, 140.81), (35.0, 191.16),
              (40.0, 248.77), (45.0, 313.28), (49.76, 383.5), (55.0, 468.5), (60.0, 559.5)]   # >49.76: 0.1549 v^2 extrapolation
    B1_LAG_S = 0.65     # air-brake pressure build before the deceleration (V27): the speed is unchanged for ~0.65 s

    def b1_dist(v):
        for (v0, d0), (v1, d1) in zip(B1_TBL, B1_TBL[1:]):
            if v <= v1:
                return d0 + (d1 - d0) * (v - v0) / (v1 - v0) + v / 3.6 * B1_LAG_S
        return B1_TBL[-1][1] + v / 3.6 * B1_LAG_S

    def settle_wall(sec):
        t0w = time.time()
        while time.time() - t0w < sec:
            rec(); time.sleep(0.002)

    def roll_dist(v):
        """Distance (m) a released train rolls from v km/h to a standstill under the rolling resistance alone, from the original's own roll
        (stopsta2: 3.166 -> 2.872 km/h in 0.00105 km/h per frame at 3 km/h): a(v) = K * (5.32 - 1.127 v) km/h per frame (RunRegist 1.32 + 0.0164 v
        + StartRegist 1.1428 (3.5 - v), K = 0.00054042), x = 1/216 * integral of v dv / a(v). Only meaningful below the 3.5 km/h StartRegist range."""
        if v > 3.5:
            return 999.0
        n = 200
        acc = 0.0
        for k in range(n):
            vm = (k + 0.5) * v / n
            acc += vm * (v / n) / (0.00054042 * (5.32 - 1.127 * vm))
        return acc / 216.0

    if VARIANT == "fast":
        # B8 first (so the leg is run on time: the late penalty (-20 per 10 s from 15 s late) killed the first two slow runs), then B1 and a release when
        # the predicted roll-out ends 0.8 m short. Calibrated on stopsta3 (the original): B8 from 50.76 km/h took 70 m down to 14.8 km/h (model 64 m), and the
        # lever's B8 -> B1 descent (taps through B7 ... B2) made the B1 tail from 14.8 to 3.5 km/h only 14.8 m (the B1 table says 31 m).
        V_REL, SWITCH_V, TAIL_M = 3.5, 14.8, 14.8
        R_STAR = 0.8 + roll_dist(V_REL)                       # DistStop at the release
        say("program %s: P5 to 62, coast, B8, B1 below %.1f km/h, release at <= %.1f km/h when the predicted roll-out ends 0.8 m short" % (PROGRAM, SWITCH_V, V_REL))
        accel_to(5, 62.0, "P5")
        set_notch(0)
        def t8(sp):
            v0 = sp / 3.6
            return 1.1 * ((v0 * v0 - (SWITCH_V / 3.6) ** 2) / (2 * 1.65) + v0 * 0.65) + TAIL_M + R_STAR
        s = until(lambda s: s["distStop"] <= t8(s["speed"]) or s["gc"] != 1, 400, "coast to the B8 point")
        mark("B8 from %.2f km/h, distStop %.3f life %d" % (s["speed"], s["distStop"], s["life"]))
        set_brake(8)
        s = until(lambda s: s["speed"] <= SWITCH_V or s["gc"] != 1, 100, "B8 to the switch speed")
        mark("B8 -> B1 at %.2f km/h distStop %.3f life %d" % (s["speed"], s["distStop"], s["life"]))
        set_brake(1)
        s = until(lambda s: (s["speed"] <= V_REL and s["distStop"] - roll_dist(s["speed"]) >= 0.8) or s["speed"] == 0.0 or s["gc"] != 1, 150, "B1 to the release")
        mark("release B1 at %.3f km/h distStop %.3f (predicted stop %.2f) gc %d life %d" % (s["speed"], s["distStop"], s["distStop"] - roll_dist(min(s["speed"], V_REL)), s["gc"], s["life"]))
        if s["speed"] != 0.0:
            set_brake(0)
        WALL_ROWS[0] = True
        s = until(lambda s: s["speed"] == 0.0 or s["gc"] != 1 or (s["gcbk"] & 0x100) != 0, 400, "roll to standstill")
        mark("rolled to standstill: distStop %.3f gc %d gcbk %d mode %d life %d" % (s["distStop"], s["gc"], s["gcbk"], s["mode"], s["life"]))
    else:
        say("program %s: P5 to 55, coast, B1 timed for a stop ~%s" % (PROGRAM, "8 m past the line" if VARIANT == "over" else "12 m short"))
    if VARIANT != "fast":
        accel_to(5, 62.0 if VARIANT == "roll" else 55.0, "P5")     # roll: 62 km/h, the leg must be on time (late penalty from 15 s late)
        set_notch(0)
        s = rec()
        # DistStop (+ = short) the B1 stop should end at; the B1 table underestimates the stop by ~3.7 m at 44 km/h (aim 12 -> 15.7, aim 9.5 -> 13.2),
        # so roll aims at 3.5 for a nominal standstill near +8 m and releases by the predicted roll-out (below): any B1 stop between -5 and +14 m ends in the window
        aim = -8.0 if VARIANT == "over" else (3.5 if VARIANT == "roll" else 12.0)
        s = until(lambda s: s["distStop"] <= aim + b1_dist(s["speed"]) or s["gc"] != 1, 400, "coast to the B1 point")
        mark("B1 from %.2f km/h, distStop %.3f (aim %.1f)" % (s["speed"], s["distStop"], aim))
        set_brake(1)
        if VARIANT == "roll":
            # B1 down to 3.2 km/h, release, roll: the rolling resistance (RunRegist + StartRegist, ~0.1 km/h per s at 2-3 km/h) carries the train
            # ~14 m and floors Speed to exactly 0 there (the no-brake branch of the speed step), inside the 5 m window.
            # release when the predicted roll-out (roll_dist, the original's own rolling decel) ends 0.8 m short of the line, or at a standstill
            s = until(lambda s: (s["speed"] <= 3.5 and s["distStop"] - roll_dist(s["speed"]) >= 0.8) or s["speed"] == 0.0 or s["gc"] != 1, 400, "B1 to the release point")
            mark("release B1 at %.3f km/h distStop %.3f (predicted stop %.2f) gc %d life %d" % (s["speed"], s["distStop"], s["distStop"] - roll_dist(min(s["speed"], 3.5)), s["gc"], s["life"]))
            if s["speed"] != 0.0:
                set_brake(0)
            WALL_ROWS[0] = True
            s = until(lambda s: s["speed"] == 0.0 or s["gc"] != 1 or (s["gcbk"] & 0x100) != 0, 400, "roll to standstill")
            mark("rolled to standstill: distStop %.3f gc %d gcbk %d mode %d life %d" % (s["distStop"], s["gc"], s["gcbk"], s["mode"], s["life"]))
        else:
            s = until(lambda s: s["speed"] == 0.0 or s["gc"] != 1, 150, "B1 to standstill")
            mark("B1 standstill distStop %.3f gc %d mode %d" % (s["distStop"], s["gc"], s["mode"]))
            WALL_ROWS[0] = True          # from here on log on a wall clock too (the summary stops TimeCtl)
        if VARIANT == "creep":
            # Hold the standstill 5 s (game time) OUTSIDE the window: nothing may be judged.
            settle(5)
            s = rec()
            mark("standstill 5 s done: gc %d gcbk %d mode %d distStop %.3f" % (s["gc"], s["gcbk"], s["mode"], s["distStop"]))
            if s["gc"] == 1 and s["distStop"] > 5.5:
                set_brake(0)
                settle(1)
                # creep: P1 to ~2.5 km/h, then coast; P1 again below 1.5 km/h; B1 at DistStop 0.5 (stops ~1.4-1.9 m later)
                mark("creep start distStop %.3f" % rec()["distStop"])
                set_notch(1)
                t0w = time.time()
                while time.time() - t0w < 900:
                    s = rec()
                    if s["gc"] != 1 or s["distStop"] <= 0.5:
                        break
                    if s["speed"] >= 2.6 and s["notch"] != 0:
                        set_notch(0)
                    elif s["speed"] < 1.5 and s["notch"] == 0:
                        set_notch(1)
                s = rec()
                mark("B1 at %.3f km/h distStop %.3f gc %d" % (s["speed"], s["distStop"], s["gc"]))
                set_notch(0)
                set_brake(1)
    # tail: wait for the judgement (RUNNING clear), then record the summary / doors / next departure on a wall clock, with scrot shots
    t0w = time.time()
    judged_at = None
    shots = [(0.0, "j0"), (1.0, "j1"), (3.0, "j3"), (6.0, "j6"), (10.0, "j10"), (20.0, "j20"), (40.0, "j40"), (80.0, "j80")]
    last_mode = None
    last_ret_t = 0.0
    TAIL = float(os.environ.get("STOP_TAIL_WALL", "1500"))
    while time.time() - t0w < TAIL:
        s = rec()
        if s["mode"] != last_mode:
            mark("mode %s -> %d gc %d gcbk %d speed %.4f distStop %.3f" % (last_mode, s["mode"], s["gc"], s["gcbk"], s["speed"], s["distStop"]))
            last_mode = s["mode"]
        if judged_at is None and ((s["gcbk"] & 0x100) != 0 or s["mode"] == 3):   # eventStopLine: (Bk & ~1) | 0x100
            judged_at = time.time()
            mark("JUDGED speed %.6f runmove %.6f distStop %.3f gc %d gcbk %d" % (s["speed"], s["runmove"], s["distStop"], s["gc"], s["gcbk"]))
        if judged_at is not None and shots and time.time() - judged_at >= shots[0][0] * TS:
            subprocess.Popen(["scrot", "-o", os.path.join(OUT, "shot_%s.png" % shots[0][1])], env=ENV,
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            mark("shot " + shots[0][1])
            shots.pop(0)
        if judged_at is not None and s["mode"] == 2 and s["gcbk"] & 1 and time.time() - judged_at > 30 * TS:
            break                   # back in a running leg
        # the summary may wait for a key: after 90*TS s of wall time since the judgement, tap Return every 10*TS s (a short tap)
        if judged_at is not None and s["mode"] != 2 and time.time() - judged_at > 90 * TS and time.time() - last_ret_t > 10 * TS:
            last_ret_t = time.time()
            mark("Return tap in mode %d" % s["mode"])
            press("Return", 0.15, minhold=0.0)
        time.sleep(0.002)
    mark("end of stopsta tail")
    sys.exit(0)
else:
    say("program mixed: P5 / coast / B3 / P3 / B6 / P2 / P4 / B1")
    say("segment A: P5 from standstill (notched by the departure sequence)")
    s = until(lambda s: s["speed"] >= 58.0 or guard(s), 120, "P5 to 58")
    if guard(s): finish_stop("guard A")
    mark("N coast from %.1f" % s["speed"])
    set_notch(0)
    settle(12)
    if guard(rec()): finish_stop("guard A2")
    mark("B3 from %.1f" % rec()["speed"])
    set_brake(3)
    s = until(lambda s: s["speed"] <= 20.0 or guard(s), 90, "B3 down to 20")
    if guard(s): finish_stop("guard A3")
    mark("release brake")
    set_brake(0)
    settle(3)

    say("segment B: P3")
    mark("P3")
    set_notch(3)
    s = until(lambda s: s["speed"] >= 42.0 or guard(s), 90, "P3 to 42")
    if guard(s): finish_stop("guard B")
    mark("N coast")
    set_notch(0)
    settle(6)
    s = rec()
    mark("B6 from %.1f" % s["speed"])
    set_brake(6)
    s = until(lambda s: s["speed"] <= 12.0 or guard(s), 60, "B6 down to 12")
    if guard(s): finish_stop("guard B2")
    mark("release brake")
    set_brake(0)
    settle(2)

    say("segment C: P2, P4, B1")
    mark("P2")
    set_notch(2)
    s = until(lambda s: s["speed"] >= 30.0 or guard(s), 90, "P2 to 30")
    if guard(s): finish_stop("guard C")
    mark("P4 from %.1f" % s["speed"])
    set_notch(4)
    s = until(lambda s: s["speed"] >= 45.0 or guard(s), 90, "P4 to 45")
    if guard(s): finish_stop("guard C2")
    mark("N")
    set_notch(0)
    settle(1)
    mark("B1 from %.1f" % rec()["speed"])
    set_brake(1)
    s = until(lambda s: s["speed"] <= 30.0 or guard(s), 90, "B1 down to 30")
    mark("release brake")
    set_brake(0)
    finish_stop("end of program")

PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
