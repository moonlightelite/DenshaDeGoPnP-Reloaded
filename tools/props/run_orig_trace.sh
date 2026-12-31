#!/bin/bash
# run_orig_trace.sh (props area) = orig_inplay_robust.sh + the props_gltrace.so draw recorder (armed just before
# the screenshot; the recorder dumps the draw state and vertex/index bytes of 2 world frames).
# orig_inplay_robust.sh - load-tolerant copy of tools/inplay/run_orig_inplay.sh (gl_diff, 2026-10-17).
#
# Why: under RPi5 load (several agents running at once) the original renders slowly and the fixed 0.12-0.15 s key
# holds and short sleeps of run_orig_inplay.sh are lost: the game stays on the Start Check screen with gc=0 until the
# 120 s wait expires (exit 6; seen for several agents on 2026-10-17). This copy scales every sleep and key hold by TS
# (env ORIG_TS, default 2.0), repeats the Start Check key sequence until the run reaches the departure state, and
# otherwise behaves the same (same outputs in $HOME/inplay_runs/<TAG>/).
#
# run_orig_inplay.sh - drive the ORIGINAL Densha de GO! (RPi5, native armhf) to a
# standstill at a run progress and capture a 1280x720 PNG of that in-play frame.
#
# RUNS ON THE RPi5. Pipe it over ssh (nothing is installed or built there):
#   ssh <user>@<lan-host-1> 'bash -s -- PROGRESS_M SPEED_MPS TAG' < tools/inplay/run_orig_inplay.sh
#
#   PROGRESS_M  run progress in metres from the Osaki departure (diagram 01, Yamanote
#               inner loop). The train is driven there and braked to a stop.
#   SPEED_MPS   must be 0 (standstill). Only a standstill can be matched on the
#               implementation side (see README.md).
#   TAG         output name (default p<PROGRESS_M>).
#
# Outputs on the RPi5, in $HOME/inplay_runs/<TAG>/ :
#   orig_<TAG>.png         1280x720 capture of the stopped in-play frame
#   orig_<TAG>_state.txt   state readouts before and at the capture
#   drive.log              one line per control step
# The caller copies these back with scp.
#
# Own processes only: this script starts one Xvfb (DISP, default :97) and one dgf,
# records their PIDs and stops exactly those PIDs at the end. It refuses to run if a
# dgf is already running. The desktop display :0 and the Xvfb :99 are never touched.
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
# wait (up to 40 min) for somebody else's original run to finish instead of failing: the local mutex does not always
# serialise runs started by older wrappers
for _w in $(seq 1 240); do
    if ! pgrep -x dgf >/dev/null && [ ! -e "/tmp/.X11-unix/X${DISP#:}" ]; then break; fi
    sleep 10
done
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
PGL_SO=${PGL_SO:-$HOME/impl_lane/props/pgl/props_gltrace.so}
mkdir -p "$OUT/pgl"; rm -f "$OUT/pgl/done" "$OUT/pgl/trigger"
DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    LD_PRELOAD="$PGL_SO" PGL_OUT="$OUT/pgl" PGL_TRIGGER="$OUT/pgl/trigger" PGL_FRAMES=${PGL_FRAMES:-2} \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT PROGRESS_M=$PROGRESS_M TAG=$TAG DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import os, sys, time, struct, subprocess, math

TS = float(os.environ.get("ORIG_TS", "3.0"))
DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; TAG = os.environ["TAG"]
T = float(os.environ["PROGRESS_M"]); PID = int(os.environ["DGF_PID"])
ADDR = {"gc": (0x6d74cc, "I"), "menu": (0x6180c0, "I"), "speed": (0x6d2470, "f"),
        "notch": (0x6d1a44, "I"), "brake": (0x6d1a3c, "I"),
        "runDist": (0x6f0454, "f"), "distStop": (0x6ec1c4, "f")}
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
key("Down"); time.sleep((1.5) * TS)                         # cursor 00 (tutorial) -> 01 (non-tutorial)
say("diagram row 01 selected: " + fmt(state()))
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
if T > 0:
    live = wait_for(lambda: (state()["gc"] in (1, 3)) or (key("Return") or False), 150, step=1.0)
else:
    # PROGRESS_M = 0: release the departure WITHOUT power (no P5) and stand at the platform
    for _ in range(15):
        if state()["gc"] in (1, 3):
            break
        key("Return"); time.sleep((1.5) * TS)
    time.sleep((3) * TS)
s = state(); say("departure: " + fmt(s))
if T > 0 and s["gc"] not in (1, 3):
    say("error: the run did not go live (gc=%d)" % s["gc"]); sys.exit(7)

# drive to the target and brake to a standstill near it
A_SERV = 0.6; V_CRUISE = 16.5
t_drive = time.time(); stop_count = 0; done = (T == 0)
while (not done) and time.time() - t_drive < 1800:
    s = state()
    if s["gc"] == 0:
        key("Return"); say("gc=0 -> Return"); time.sleep((1.0) * TS); continue
    if s["gc"] in (260, 262):
        say("drive: departure state gc=%d - stopping the driver" % s["gc"]); break
    v, n, b, rd = s["speed"], s["notch"], s["brake"], s["runDist"]
    rem = T - rd
    va = min(V_CRUISE, math.sqrt(2 * A_SERV * max(rem - 2.0, 0.0)))
    act = ""
    if rem <= 3.0 and v > 0.2:
        key("backslash"); act = "EB"
    elif v < va - 1.0 and n < 5:
        key("5", 0.12); act = "P5"
    elif v > va + 0.6 and n > 0:
        key("0", 0.12); act = "N"
    elif v > va + 0.6:
        key("bracketright", 0.12); act = "B+"
    elif v < va * 0.85 and b > 0:
        key("bracketleft", 0.12); act = "B-"
    say("t=%.1f %s rem=%.2f va=%.2f act=%s" % (time.time() - t_drive, fmt(s), rem, va, act))
    if v < 0.05 and rem < 6.0:
        stop_count += 1
        if stop_count > 8:
            done = True; break
    else:
        stop_count = 0
    time.sleep((0.25) * TS)
if not done and T > 0:
    say("error: did not reach a standstill near %.1f m" % T); sys.exit(8)

# settle, then capture the stopped in-play frame
time.sleep((4) * TS)
s = state()
if s["speed"] != 0.0:
    say("warning: speed %.4f at capture" % s["speed"])
png = os.path.join(OUT, "orig_%s.png" % TAG)
open(os.path.join(OUT, "pgl", "trigger"), "w").close()      # arm the draw recorder
say("armed draw recorder")
t_arm = time.time()
while not os.path.exists(os.path.join(OUT, "pgl", "done")) and time.time() - t_arm < 400:
    time.sleep(1.0)
say("draw recorder done=%s after %.1fs" % (os.path.exists(os.path.join(OUT, "pgl", "done")), time.time() - t_arm))
subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=30)
with open(os.path.join(OUT, "orig_%s_state.txt" % TAG), "w") as f:
    f.write("side: original (RPi5, native armhf, Xvfb %s 1280x720x24)\n" % DISP)
    f.write("diagram: Yamanote Line diagram 01 (E231 inner loop, Osaki - Osaki), row 1 selected from the diagram list\n")
    f.write("requested_progress_m: %s\n" % os.environ["PROGRESS_M"])
    f.write("stop_progress_m: %.4f\n" % s["runDist"])
    f.write("speed_mps: %.4f\n" % s["speed"])
    f.write("notch: %d\nbrake: %d\n" % (s["notch"], s["brake"]))
    f.write("gc: %d\n" % s["gc"])
    f.write("distStop_m: %.4f\n" % s["distStop"])
    f.write("capture: %s\n" % png)
say("captured %s: %s" % (png, fmt(s)))
LOG.close()
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
