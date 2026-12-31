#!/bin/bash
# run_orig_trace_world.sh - like run_orig_inplay.sh (PROGRESS_M=0 only: the Osaki departure
# standstill), but ALSO records, for the world colour / lighting investigation:
#   * a filtered GL command trace (glxtrace LD_PRELOAD tracer through a FIFO; only the last
#     NFRAMES complete frames plus all program/shader/texture setup lines are kept),
#   * a memory snapshot of the original's light/fog/draw-bind state (lightinfo, LightColor,
#     the draw-bind colour of ALDMapScreen, BgLightNo, ...) taken at the standstill,
#   * the usual 1280x720 PNG of the same frame.
#
# RUNS ON THE RPi5 through the original-lane wrapper (local mutex + heavy slot):
#   tools/lane/rpi5_orig.sh tools/inplay/run_orig_trace_world.sh TAG [NFRAMES]
# Outputs in $HOME/inplay_runs/<TAG>/ :
#   orig_<TAG>.png, orig_<TAG>_state.txt, drive.log, gl_filtered.txt, mem_dump.txt
# Own processes only (one Xvfb, one dgf, one filter); stops exactly those PIDs.
set -u
TAG=${1:-wl0}
NFRAMES=${2:-4}
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/inplay_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
TRACER=${TRACER:-$HOME/ab/glxtrace.so}
OUT=$OUT_ROOT/$TAG

if pgrep -x dgf >/dev/null; then echo "error: a dgf is already running (pid $(pgrep -x dgf | head -1)) - not touching it" >&2; exit 3; fi
if [ -e "/tmp/.X11-unix/X${DISP#:}" ]; then echo "error: display $DISP is in use" >&2; exit 3; fi
[ -f "$TRACER" ] || { echo "error: tracer $TRACER missing" >&2; exit 3; }
mkdir -p "$OUT" || exit 4
cd "$GAME_DIR" || exit 4

# ---- the rolling-window trace filter (reads the FIFO, writes the kept lines at EOF) ----
cat > "$OUT/glfilter.py" <<'PYF'
import sys, collections
fifo, out, nframes = sys.argv[1], sys.argv[2], int(sys.argv[3])
SETUP = {b'glCreateProgram', b'glCreateShader', b'glShaderSource', b'glCompileShader',
         b'glAttachShader', b'glLinkProgram', b'glGetUniformLocation', b'glGenTextures',
         b'glTexImage2D', b'glCompressedTexImage2D', b'glDeleteTextures'}
setup = []
window = collections.deque()
cur = []
nlines = 0
with open(fifo, 'rb', buffering=1 << 20) as f:
    for line in f:
        nlines += 1
        p = line.split(b' ', 2)
        name = p[1] if len(p) > 1 else b''
        if name in SETUP:
            setup.append(line)
        cur.append(line)
        if name == b'eglSwapBuffers':
            window.append(cur)
            cur = []
            while len(window) > nframes:
                window.popleft()
with open(out, 'wb') as o:
    o.write(b'# filtered: %d total lines; setup lines then the last %d frames\n' % (nlines, len(window)))
    o.writelines(setup)
    o.write(b'# ---- window ----\n')
    for fr in window:
        o.writelines(fr)
    o.writelines(cur)
PYF

FIFO=$OUT/gl.fifo
rm -f "$FIFO"; mkfifo "$FIFO" || exit 4
python3 "$OUT/glfilter.py" "$FIFO" "$OUT/gl_filtered.txt" "$NFRAMES" > "$OUT/glfilter.log" 2>&1 &
FILTER_PID=$!

cleanup() {
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill "$P" 2>/dev/null
    sleep 2
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
    [ -s "$OUT/xvfb.pid" ] && X=$(cat "$OUT/xvfb.pid") && [ -d "/proc/$X" ] && kill "$X" 2>/dev/null
    # let the filter see EOF and write its file
    for i in $(seq 1 60); do [ -d "/proc/$FILTER_PID" ] || break; sleep 1; done
    [ -d "/proc/$FILTER_PID" ] && kill "$FILTER_PID" 2>/dev/null
    rm -f "$FIFO"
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
if [ "$started" != 1 ]; then
    echo "error: Xvfb $DISP did not start (see $OUT/xvfb_attempts.log)" >&2
    exit 4
fi
pgrep -f "^Xvfb $DISP " | head -1 > "$OUT/xvfb.pid"
DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    LD_PRELOAD="$TRACER" GLXTRACE_OUT="$FIFO" GLXTRACE_SAMPLED=1 \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid"); filter pid $FILTER_PID"

DISP=$DISP OUT=$OUT TAG=$TAG DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import os, sys, time, struct, subprocess, math

DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; TAG = os.environ["TAG"]
PID = int(os.environ["DGF_PID"])
ADDR = {"gc": (0x6d74cc, "I"), "menu": (0x6180c0, "I"), "speed": (0x6d2470, "f"),
        "notch": (0x6d1a44, "I"), "brake": (0x6d1a3c, "I"),
        "runDist": (0x6f0454, "f"), "distStop": (0x6ec1c4, "f")}
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "drive.log"), "w")

def say(msg):
    LOG.write(msg + "\n"); LOG.flush()

def rd(a, n):
    with open("/proc/%d/mem" % PID, "rb") as f:
        f.seek(a)
        return f.read(n)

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

def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout

TS = float(os.environ.get("ORIG_TS", "2.5"))   # load/trace tolerance: scales every key hold and sleep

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

def dump_mem(path):
    ranges = [
        ("lightinfo", 0x6d66c8, 0x98), ("lightbkup", 0x6d6750, 0x98),
        ("LightColor", 0x6c8c3c, 0x10), ("BaseColor", 0x6c839c, 0x10),
        # game_status = 0x6d32f8 (BN symbol); getGameStatus() 0x1c3d50 returns &game_status, so the
        # timezone word game_status+0x354 is 0x6d364c (the old 0x6d3640 label read game_status+0x348).
        ("ConvTextureUse16", 0x735954, 4), ("gameStatus_354", 0x6d364c, 0x10),
        ("BgLightNo", 0x6cd6b0, 4), ("bgunity_ptr", 0x6cd670, 4), ("bg_unitenv", 0x567398, 600),
        ("trFogColor", 0x6c3bf0, 0x20), ("trLightColor", 0x6c3c24, 0x40),
        ("ttLightColorMatrix", 0x6cc090, 0x40), ("ALDMapScreen_ptr", 0x6d8afc, 4),
    ]
    lines = []
    ptrs = {}
    for name, a, n in ranges:
        try:
            b = rd(a, n)
            ptrs[name] = b
            lines.append("%s 0x%x %s" % (name, a, b.hex()))
        except Exception as e:
            lines.append("%s 0x%x ERROR %s" % (name, a, e))
    try:
        scr = struct.unpack("<I", ptrs["ALDMapScreen_ptr"])[0]
        if scr:
            lines.append("ALDMapScreen_obj 0x%x %s" % (scr + 0x180, rd(scr + 0x180, 0x90).hex()))
            lines.append("ALDMapScreen_bindcolor 0x%x %s" % (scr + 0x200, rd(scr + 0x200, 0x10).hex()))
    except Exception as e:
        lines.append("ALDMapScreen_obj ERROR %s" % e)
    try:
        bgp = struct.unpack("<I", ptrs["bgunity_ptr"])[0]
        if bgp:
            ent = rd(bgp, 40)
            lines.append("bgunity_entry 0x%x %s" % (bgp, ent.hex()))
            lp = struct.unpack("<I", ent[:4])[0]
            if lp:
                lines.append("bgunity_lightdat 0x%x %s" % (lp, rd(lp, 0x84).hex()))
    except Exception as e:
        lines.append("bgunity ERROR %s" % e)
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")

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

# title screen; the traced run is slower than the plain one, TS scales every wait (see orig_inplay_robust.sh)
time.sleep(40 * TS)
say("title: Return")
key("Return"); time.sleep(6 * TS)
key("Return"); time.sleep(5 * TS)
key("Down"); time.sleep(1.5 * TS)
say("diagram row 01 selected: " + fmt(state()))
key("Return"); time.sleep(5 * TS)
key("Return"); time.sleep(6 * TS)
ok = False
for attempt in range(6):
    key("0", 0.4); time.sleep(1.0 * TS)
    key("backslash", 0.4); time.sleep(1.0 * TS)
    for _ in range(9):
        key("bracketleft", 0.3); time.sleep(0.3 * TS)
    say("start check attempt %d: %s" % (attempt, fmt(state())))
    if wait_for(lambda: state()["gc"] in (260, 262, 1, 3), 20 * TS):
        ok = True
        break
s = state(); say("after start check: " + fmt(s))
if not ok:
    subprocess.run(["scrot", "-o", os.path.join(OUT, "fail_%s.png" % TAG)], env=ENV, capture_output=True, timeout=30)
    say("error: the run did not reach the departure state"); sys.exit(6)
if s["gc"] in (260, 262):
    key("0"); time.sleep(0.5 * TS)
    key("backslash"); time.sleep(0.5 * TS)
    for _ in range(9):
        key("bracketleft", 0.12); time.sleep(0.1 * TS)
# PROGRESS_M = 0: release the departure WITHOUT power and stand at the platform (gc stays 0 = the
# in-game scene before the run goes live, exactly the orig_p0.png state); Return until gc 1/3 or 15 tries
for _ in range(15):
    if state()["gc"] in (1, 3):
        break
    key("Return"); time.sleep(1.5 * TS)
time.sleep(3 * TS)
s = state(); say("departure: " + fmt(s))

time.sleep(8 * TS)
s = state()
say("standstill: " + fmt(s))
dump_mem(os.path.join(OUT, "mem_dump.txt"))
png = os.path.join(OUT, "orig_%s.png" % TAG)
subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=30)
say("captured %s" % png)
# keep running a few frames after the capture so the window holds only standstill frames
time.sleep(10)
dump_mem(os.path.join(OUT, "mem_dump_after.txt"))
with open(os.path.join(OUT, "orig_%s_state.txt" % TAG), "w") as f:
    f.write("side: original (RPi5, native armhf, Xvfb %s 1280x720x24), glxtrace via FIFO\n" % DISP)
    f.write("diagram: Yamanote Line diagram 01 (E231 inner loop, Osaki), standstill at the departure platform\n")
    f.write("speed_mps: %.4f\ngc: %d\ndistStop_m: %.4f\nrunDist: %.4f\n" % (s["speed"], s["gc"], s["distStop"], s["runDist"]))
LOG.close()
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT (gl_filtered.txt is written when the game exits)"
exit $RC
