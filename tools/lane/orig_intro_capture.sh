#!/bin/bash
# orig_intro_capture.sh TAG [HOLD_S] [SHOTS_AFTER] [HOLD_POLL]
#
# Drive the ORIGINAL game (RPi5, native armhf, private Xvfb :97) through the Start Check of Yamanote diagram 01 (Osaki; never the
# tutorial diagram 00; same start sequence as tools/lane/orig_gameover_capture.sh) and record the DEPARTURE INTRO (startMapFunc
# 0x1e9968, mainMapMode 1): one scrot per ~0.4 s from the moment the run reaches gc 260/262, for HOLD_S seconds WITHOUT any key, then
# the decide key (Return) until the run goes live, then SHOTS_AFTER more scrots. The readouts taken before and after every scrot
# are the route-map panel block (0x6d5494 StIntDispMode, 0x6d5498 stationIntMode, 0x6d549c MaxDispStation, 0x6d54a8 stIntMapCnt,
# 0x6d54ac OpenCnt, 0x6d54b0 DispEndFlg, 0x6d54b4 RouteDispCnt) and startMapFunc's statics (0x6d7970 cnt, 0x6d7974 morimori_wait,
# 0x6d7978 mode, 0x6d7980 doorchan) and fadeInMap's (0x6d74ec mode, 0x6d74f0 frame).
#
# HOLD_POLL=1 (4th argument): during the hold no scrot per 0.4 s; the readouts are polled every 10 ms instead and logged ("hold:"
# lines) whenever StIntDispMode / stationIntMode / DispEndFlg / startMapFunc's mode change or stIntMapCnt wraps, with scrots only at
# stIntMapCnt 345 and 450 of the first reveal (the 11 stops pulsing); the hold ends early when startMapFunc leaves mode 2 by itself.
# This measures the reveal end (DispEndFlg 2 and the door-close gate) at the original's frame rate without the scrot load.
#   tools/lane/rpi5_orig.sh tools/lane/orig_intro_capture.sh in3 420 4 1
#
# Run it through the serialising wrapper from the repo root:
#   tools/lane/rpi5_orig.sh tools/lane/orig_intro_capture.sh in1 25 10
#   scp -r <user>@<lan-host-1>:$HOME/intro_runs/in1 <dest>/
# Own processes only: one Xvfb (DISP, default :97) and one dgf, stopped by pid at the end.
set -u
TAG=${1:-in1}
HOLD_S=${2:-25}
SHOTS_AFTER=${3:-10}
HOLD_POLL=${4:-0}
TRACE=0
POLL=0
OUTCOME=none
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/intro_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
TRACER=${TRACER:-$HOME/menus_b/glxtrace_v.so}
OUT=$OUT_ROOT/$TAG

for i in $(seq 1 180); do
    if ! pgrep -x dgf >/dev/null && [ ! -e "/tmp/.X11-unix/X${DISP#:}" ]; then break; fi
    [ $i = 1 ] && echo "waiting for a running dgf / display $DISP to go away (not touching them)" >&2
    sleep 10
done
if pgrep -x dgf >/dev/null; then echo "error: a dgf is still running (pid $(pgrep -x dgf | head -1)) - not touching it" >&2; exit 3; fi
if [ -e "/tmp/.X11-unix/X${DISP#:}" ]; then echo "error: display $DISP is in use" >&2; exit 3; fi
mkdir -p "$OUT" || exit 4
cd "$GAME_DIR" || exit 4

cleanup() {
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill "$P" 2>/dev/null
    sleep 2
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
    [ -s "$OUT/xvfb.pid" ] && X=$(cat "$OUT/xvfb.pid") && [ -d "/proc/$X" ] && kill "$X" 2>/dev/null
    rm -f "$OUT/arm"
}
trap cleanup EXIT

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
[ "$started" = 1 ] || { echo "error: Xvfb $DISP did not start (see $OUT/xvfb_attempts.log)" >&2; exit 4; }
pgrep -f "^Xvfb $DISP " | head -1 > "$OUT/xvfb.pid"

if [ "$TRACE" = 1 ] && [ -f "$TRACER" ]; then
    export LD_PRELOAD="$TRACER" GLXTRACE_OUT="$OUT/trace.txt" GLXTRACE_ARM="$OUT/arm" \
           GLXTRACE_SAMPLED=1 GLXTRACE_VERTS=1
    echo "tracer on: $TRACER (armed by $OUT/arm)"
fi
DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
unset LD_PRELOAD
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

HOLD_S=$HOLD_S SHOTS_AFTER=$SHOTS_AFTER HOLD_POLL=$HOLD_POLL DISP=$DISP OUT=$OUT OUTCOME=$OUTCOME TRACE=$TRACE POLL=$POLL DGF_PID=$(cat "$OUT/dgf.pid") python3 - <<'PY'
import os, sys, time, struct, subprocess, threading

TS = float(os.environ.get("ORIG_TS", "2.0"))
DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; OUTCOME = os.environ["OUTCOME"]
TRACE = os.environ["TRACE"] == "1"; PID = int(os.environ["DGF_PID"])
# addresses: gc/speed/notch/brake/runDist/life as in orig_inplay_robust.sh; mmm = mainMapMode (0x6d74d4);
# the game-over block is the struct at 0x6d7400 (gmOverInit 0x1e6bbc): titleSt +0x24 (ttlFunc index), curSt +0x2c
# (curFunc index), sel +0x30, contMde +0x4c, toneMode +0x50, mainSt +0x5c (goFuncMain index), goFuncIn mde/frm
# +0x68/+0x6c, goFuncContinue mde/frm +0x60/+0x64, title_in frm +0x40, title_flush frm +0x00, toneFrm +0xbc,
# contFrmCounter +0xc0; _RunMove 0x6f0450
ADDR = {"gc": (0x6d74cc, "I"), "mmm": (0x6d74d4, "i"), "speed": (0x6d2470, "f"), "notch": (0x6d1a44, "I"),
        "brake": (0x6d1a3c, "I"), "runDist": (0x6f0454, "f"), "life": (0x6d3300, "i"), "runMove": (0x6f0450, "f"),
        # route-map panel (station_int_map.h field map)
        "stInt": (0x6d5494, "i"), "stIntMode": (0x6d5498, "i"), "maxDisp": (0x6d549c, "i"), "mapCnt": (0x6d54a8, "i"),
        "openCnt": (0x6d54ac, "i"), "dispEnd": (0x6d54b0, "i"), "routeCnt": (0x6d54b4, "i"),
        # InitStatonInt2's range and the stop ordinals: startStation / endStation (schedule indices), nowStation, nextStation,
        # DispLineNo, DispDiaNo; diaStatus+8 (0x6d3638, -1 = the whole diagram, else a route of it), 0x6d3630 = diaStatus
        "startSt": (0x6d54a0, "i"), "endSt": (0x6d54a4, "i"), "nowSt": (0x6d54b8, "i"), "nextSt": (0x6d54bc, "i"),
        "dispLine": (0x6d54c0, "i"), "dispDia": (0x6d54c4, "i"), "dia00": (0x6d3630, "i"), "dia04": (0x6d3634, "i"),
        "dia08": (0x6d3638, "i"), "dia0c": (0x6d363c, "i"),
        # startMapFunc statics and fadeInMap statics
        "sCnt": (0x6d7970, "i"), "sWait": (0x6d7974, "i"), "sMode": (0x6d7978, "i"), "sDoor": (0x6d7980, "i"),
        "fadeMode": (0x6d74ec, "i"), "fadeFrm": (0x6d74f0, "i"),
        "st08": (0x6ec144, "i")}
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "shots.log"), "a")
T0 = time.time()

def say(msg):
    LOG.write("%7.1f %s\n" % (time.time() - T0, msg)); LOG.flush()
    print("%7.1f %s" % (time.time() - T0, msg)); sys.stdout.flush()

def state():
    out = {}
    try:
        with open("/proc/%d/mem" % PID, "rb") as f:
            for k, (a, t) in ADDR.items():
                f.seek(a)
                out[k] = struct.unpack("<" + t, f.read(4))[0]
    except Exception as e:
        out["err"] = str(e)
    return out

def fmt(s):
    return " ".join("%s=%s" % (k, ("%.3f" % v) if isinstance(v, float) else v) for k, v in s.items())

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
        if not alive():
            return False
        if pred():
            return True
        time.sleep(step)
    return False

def trace_window(name, seconds):
    if not TRACE:
        return
    tf = os.path.join(OUT, "trace.txt")
    n0 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
    open(os.path.join(OUT, "arm"), "w").close()
    time.sleep(seconds)
    try:
        os.remove(os.path.join(OUT, "arm"))
    except OSError:
        pass
    time.sleep(0.3)
    n1 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
    with open(os.path.join(OUT, "windows.txt"), "a") as w:
        w.write("%s %d %d %s\n" % (name, n0, n1, fmt(state())))

# POLL=1: a thread logs every change of the overlay counters and of the speedmeter widget (procSpeedMeter 0x1d30a8:
# state 0x6d4bf0, fade 0x6d4bf8, attach group 0x6d4c04 base x/y, move entry 0x6d4c08 curX/curY/tgt/done) to poll.log
# with a wall-clock stamp, and every scrot is bracketed there ("SHOT name t0 t1"): the picture of a scrot is the state
# between the two stamps.
POLL = os.environ.get("POLL", "0") == "1"
POLL_LOG = open(os.path.join(OUT, "poll.log"), "a")
POLL_STOP = [False]

def poll_thread():
    f = open("/proc/%d/mem" % PID, "rb")
    def rd(a, fmt):
        f.seek(a)
        return struct.unpack("<" + fmt, f.read(4))[0]
    last = None
    while not POLL_STOP[0] and alive():
        try:
            mv = rd(0x6d4c08, "I"); gp = rd(0x6d4c04, "I")
            cur = (rd(0x6d7468, "i"), rd(0x6d746c, "i"), rd(0x6d7424, "i"), rd(0x6d7440, "i"), rd(0x6d7400, "i"),
                   rd(0x6d74bc, "i"), rd(0x6d7450, "i"), rd(0x6d4bf0, "i"), rd(0x6d4bf8, "i"),
                   rd(gp, "i") if gp else -1, rd(gp + 4, "i") if gp else -1,
                   rd(mv, "f") if mv else -1.0, rd(mv + 4, "f") if mv else -1.0,
                   rd(mv + 0x24, "i") if mv else -1, rd(mv + 0x28, "i") if mv else -1, rd(mv + 0x34, "i") if mv else -1)
        except Exception as e:
            time.sleep(0.01); continue
        if cur != last:
            last = cur
            POLL_LOG.write("%.3f inMde=%d inFrm=%d titleSt=%d ttlInFrm=%d ttlFlFrm=%d toneFrm=%d toneMode=%d "
                           "smState=%d smFade=%d baseX=%d baseY=%d mvX=%.2f mvY=%.2f tgtX=%d tgtY=%d done=%d\n" %
                           ((time.time() - T0,) + cur))
        time.sleep(0.001)

def shot(name):
    s0 = state()
    png = os.path.join(OUT, name + ".png")
    t_a = time.time() - T0
    subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=30)
    t_b = time.time() - T0
    if POLL:
        POLL_LOG.write("SHOT %s %.3f %.3f\n" % (name, t_a, t_b)); POLL_LOG.flush()
    s1 = state()
    say("shot %s before: %s" % (name, fmt(s0)))
    say("shot %s after:  %s" % (name, fmt(s1)))
    return s1

WIN = None
t0 = time.time()
while WIN is None and time.time() - t0 < 90:
    ids = xdo("search", "--name", "Densha").split()
    if ids:
        WIN = ids[0]
    else:
        time.sleep(1)
if WIN is None:
    say("error: game window not found"); sys.exit(5)
say("window %s" % WIN)

# title -> top menu -> Yamanote list row 01 (the first non-tutorial diagram) -> Normal Mode -> Start Check
time.sleep(40 * TS)
key("Return"); time.sleep(6 * TS)
key("Return"); time.sleep(5 * TS)
key("Down"); time.sleep(1.5 * TS)
key("Return"); time.sleep(5 * TS)
key("Return"); time.sleep(6 * TS)
ok = False
for attempt in range(6):
    key("0", 0.4); time.sleep(1.0 * TS)
    key("backslash", 0.4); time.sleep(1.0 * TS)
    for _ in range(9):
        key("bracketleft", 0.3); time.sleep(0.3 * TS)
    say("start check attempt %d: %s" % (attempt, fmt(state())))
    if wait_for(lambda: state().get("gc") in (260, 262, 1, 3), 20 * TS):
        ok = True
        break
s = state()
if not ok:
    subprocess.run(["scrot", "-o", os.path.join(OUT, "fail.png")], env=ENV, capture_output=True, timeout=30)
    say("error: the run did not reach the departure state"); sys.exit(6)
say("intro reached: " + fmt(s))
# no key: the intro waits (the panel opens, the stations appear one after the other)
t_in = time.time()
n = 0
if os.environ.get("HOLD_POLL", "0") == "1":
    shot("intro_%03d" % n)
    n += 1
    last = None
    prev_map = None
    marks = [345, 450]
    while time.time() - t_in < float(os.environ["HOLD_S"]) and alive():
        s = state()
        k4 = (s.get("stInt"), s.get("stIntMode"), s.get("dispEnd"), s.get("sMode"))
        mp = s.get("mapCnt")
        if k4 != last or (prev_map is not None and mp is not None and mp < prev_map):
            say("hold: " + fmt(s))
            last = k4
        prev_map = mp
        if marks and mp is not None and s.get("dispEnd") == 0 and mp >= marks[0]:
            marks.pop(0)
            shot("intro_%03d" % n)
            n += 1
        if s.get("sMode") not in (1, 2):
            say("hold: startMapFunc left mode 2 without a key")
            break
        time.sleep(0.01)
else:
    while time.time() - t_in < float(os.environ["HOLD_S"]) and alive():
        shot("intro_%03d" % n)
        n += 1
        time.sleep(0.15)
say("hold over after %d shots: %s" % (n, fmt(state())))
# the start check's own keys (power 0, EB, release) as in orig_gameover_capture.sh, then Return = the decide key
key("0"); time.sleep(0.5 * TS)
key("backslash"); time.sleep(0.5 * TS)
for _ in range(9):
    key("bracketleft", 0.12); time.sleep(0.1 * TS)
m = 0
t_live = time.time()
key("Return")
while time.time() - t_live < 200 and alive():
    s = shot("dec_%03d" % m)
    m += 1
    if s["gc"] == 1 and s["mmm"] == 2:
        break
    if m % 6 == 0:
        key("Return")
    time.sleep(0.1)
for i in range(int(os.environ["SHOTS_AFTER"])):
    shot("live_%03d" % i)
    time.sleep(0.3)
say("done")
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
