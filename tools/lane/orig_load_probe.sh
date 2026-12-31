#!/bin/bash
# orig_load_probe.sh TAG [HOLD_S]
#
# Time the ORIGINAL's map load at the start of a run (RPi5, native armhf, private Xvfb :97; Yamanote diagram 01, never the tutorial
# diagram 00; same menu path as tools/lane/orig_intro_capture.sh). GameTask 0x1e718c: CdSyncRead, MapInit, initMapMainBefore, MapRead
# 0x1ed714 (Map_Read 0x1edf9c queues the async CD reads of the map data, startDemo(0) = play2DDemo0 0x1e4148 shows the introduction banner
# (inIntroduction 0x1cff4c) and loops one frame at a time, ttDelayTask(1), until CdCheckFileRead() reports the queue drained), then
# chgMapTrain, MapSet, initMapMainAfter and startDemo(2) = playDemo 0x1e41a0.
# A poll thread logs every change of gc / mainMapMode / getCurProc (0x6f0408) / _FileQueueNumber (0x6ce5c4) / _ReadingMapFlag (0x6d8b50) /
# the introduction state (0x6d4a44) with a 2 ms wall-clock stamp to $OUT/load.log ("POLL" lines); scrot runs back to back from the start
# check on ("SHOT name t0 t1" lines: the picture is the state between the two stamps).
#
#   tools/lane/rpi5_orig.sh tools/lane/orig_load_probe.sh ld1 8
#   scp -r <user>@<lan-host-1>:$HOME/intro_runs/ld1 <dest>/      (delete it on the RPi5 afterwards)
# Own processes only: one Xvfb (DISP, default :97) and one dgf, stopped by pid at the end.
set -u
TAG=${1:-ld1}
HOLD_S=${2:-8}
SHOTS_AFTER=0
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

HOLD_S=$HOLD_S SHOTS_AFTER=$SHOTS_AFTER DISP=$DISP OUT=$OUT DGF_PID=$(cat "$OUT/dgf.pid") python3 - <<'PY'
import os, sys, time, struct, subprocess, threading

TS = float(os.environ.get("ORIG_TS", "2.0"))
DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; PID = int(os.environ["DGF_PID"])
# Addresses (all read from the ELF's disassembly / pseudo-C in Ghidra and Binary Ninja):
#   gc 0x6d74cc, mmm (mainMapMode) 0x6d74d4 (as in orig_intro_capture.sh); curProc = getCurProc() 0x213a38 reads 0x6f0408;
#   _FileQueueNumber = [0x6ce5c0 + 4] (CdSyncRead 0x1ad198 loops ttDelayTask(1) while it is > 0); _ReadingMapFlag = [0x6d8b48 + 8]
#   (GameLoadDataMap 0x1ee6bc); introsp 0x6d4a44 = DAT_006d4a44 (inIntroduction 0x1cff4c sets it to 0 / -0x2d on entry).
ADDR = {"gc": (0x6d74cc, "I"), "mmm": (0x6d74d4, "i"), "proc": (0x6f0408, "i"), "fq": (0x6ce5c4, "i"),
        "rdMap": (0x6d8b50, "i"), "intro44": (0x6d4a44, "i"), "demoMode": (0x6d3634, "i")}
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "load.log"), "a")
T0 = time.time()
def say(msg):
    LOG.write("%8.3f %s\n" % (time.time() - T0, msg)); LOG.flush()
    print("%8.3f %s" % (time.time() - T0, msg)); sys.stdout.flush()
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
    return " ".join("%s=%s" % (k, v) for k, v in s.items())
def alive():
    return os.path.isdir("/proc/%d" % PID)
def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout
def key(k, hold=0.15):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold * TS)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
POLL_STOP = [False]
def cpu_ticks():
    """utime + stime (clock ticks, 100/s) summed over all threads of the game: /proc/PID/stat fields 14 and 15."""
    try:
        f = open("/proc/%d/stat" % PID).read()
        r = f[f.rindex(")") + 2:].split()
        return int(r[11]) + int(r[12])
    except Exception:
        return -1
def poll_thread():
    f = open("/proc/%d/mem" % PID, "rb")
    last = None
    while not POLL_STOP[0] and alive():
        try:
            cur = []
            for k, (a, t) in ADDR.items():
                f.seek(a); cur.append(struct.unpack("<" + t, f.read(4))[0])
            cur = tuple(cur)
        except Exception:
            time.sleep(0.01); continue
        if cur != last:
            last = cur
            LOG.write("%8.3f POLL %s cpu=%s load=%s\n" % (time.time() - T0, " ".join("%s=%s" % (k, v) for k, v in zip(ADDR, cur)), cpu_ticks(),
                                                        open("/proc/loadavg").read().split()[0])); LOG.flush()
        time.sleep(0.002)
SHOT_N = [0]
def shot(tag=""):
    SHOT_N[0] += 1
    name = "ld_%03d%s" % (SHOT_N[0], tag)
    ta = time.time() - T0
    subprocess.run(["scrot", "-o", os.path.join(OUT, name + ".png")], env=ENV, capture_output=True, timeout=30)
    tb = time.time() - T0
    LOG.write("%8.3f SHOT %s t0=%.3f t1=%.3f\n" % (tb, name, ta, tb)); LOG.flush()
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
threading.Thread(target=poll_thread, daemon=True).start()
# title -> top menu -> Yamanote list row 01 (never the tutorial diagram 00) -> Normal Mode -> Start Check (same as orig_intro_capture.sh)
time.sleep(40 * TS)
key("Return"); time.sleep(6 * TS)
key("Return"); time.sleep(5 * TS)
key("Down"); time.sleep(1.5 * TS)
key("Return"); time.sleep(5 * TS)
key("Return"); time.sleep(6 * TS)
say("start check screen: " + fmt(state()))
ok = False
stop = threading.Event()
def shooter():
    # a few timed shots once the game proc starts (proc 3 = menu, 2 = game): the picture shown during the load (no back-to-back scrot loop:
    # on the loaded RPi5 each scrot takes 1-3 s of CPU and would distort the load time)
    while not stop.is_set() and alive():
        if state().get("proc") == 2:
            t_base = time.time()
            for d in (0.3, 1.0, 2.0, 3.0, 4.5, 6.0):
                time.sleep(max(0.0, t_base + d - time.time()))
                shot()
            return
        time.sleep(0.01)
threading.Thread(target=shooter, daemon=True).start()
for attempt in range(6):
    key("0", 0.4); time.sleep(1.0 * TS)
    key("backslash", 0.4); time.sleep(1.0 * TS)
    say("keys: P0+EB latched, releasing the brake")
    for _ in range(9):
        key("bracketleft", 0.3); time.sleep(0.3 * TS)
    say("start check attempt %d: %s" % (attempt, fmt(state())))
    t_w = time.time()
    while time.time() - t_w < 20 * TS and alive():
        if state().get("gc") in (260, 262, 1, 3):
            ok = True
            break
        time.sleep(0.05)
    if ok:
        break
say("intro reached ok=%s: %s" % (ok, fmt(state())))
time.sleep(float(os.environ["HOLD_S"]))
stop.set(); POLL_STOP[0] = True
say("done")
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
