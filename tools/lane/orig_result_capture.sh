#!/bin/bash
# orig_result_capture.sh TAG [OUTCOME] [TRACE] [POLL] [STRACE]
#
# Copy of orig_gameover_capture.sh for the result / credit screen work (getcredit_play 0x1f05dc): the same drive to the
# game-over "No" outcome, plus STRACE (fifth argument, 1) (the game runs under strace -f, the exit status / killing signal lands in
# $OUT/strace.txt) and OUT_ROOT defaulting to $HOME/result_runs.
#
# Drive the ORIGINAL game (RPi5, native armhf, private Xvfb :97) to the live Osaki standstill of Yamanote
# diagram 01 (never the tutorial diagram 00; same start sequence as tools/lane/orig_inplay_robust.sh with
# PROGRESS_M=0), force life = 0 and record the GAME OVER overlay: one scrot per ~second with the readouts of
# the game-over state block (0x6d7400, gmOverInit 0x1e6bbc / gmOverFuncMain 0x1e6f14) taken before and after
# every scrot, optionally with GL trace windows armed around chosen frames.
#
# OUTCOME: none  = stop after the prompt has been shown (cursor toggled Down/Up once)
#          yes   = then decide Yes (the prompt opens on Yes, sel 0) and keep recording the retry
#          no    = then Down + decide No and keep recording what follows
# TRACE: 1 arms a GL trace window (glxtrace_v.so) around the first frames of each phase (default 0)
# POLL:  1 logs every change of the overlay counters and the speedmeter widget with a wall-clock stamp (poll.log)
#
# Run it through the serialising wrapper from the repo root:
#   tools/lane/rpi5_orig.sh tools/lane/orig_gameover_capture.sh go1 yes 1
#   scp -r <user>@<lan-host-1>:$HOME/gameover_runs/go1 <dest>/
# Own processes only: one Xvfb (DISP, default :97) and one dgf, stopped by pid at the end.
set -u
TAG=${1:-go1}
OUTCOME=${2:-none}
TRACE=${3:-0}
POLL=${4:-0}
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/result_runs}
STRACE=${5:-0}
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
STRACE_CMD=""
[ "$STRACE" = 1 ] && STRACE_CMD="strace -f -tt -o $OUT/strace.txt -e trace=openat,open,access,stat,exit_group,kill,tgkill,tkill"
DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid ${STRACE_CMD:+$STRACE_CMD} "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
unset LD_PRELOAD
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT OUTCOME=$OUTCOME TRACE=$TRACE POLL=$POLL DGF_PID=$(cat "$OUT/dgf.pid") python3 - <<'PY'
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
        "titleSt": (0x6d7424, "i"), "curSt": (0x6d742c, "i"), "sel": (0x6d7430, "i"), "contMde": (0x6d744c, "i"),
        "toneMode": (0x6d7450, "i"), "mainSt": (0x6d745c, "i"), "inMde": (0x6d7468, "i"), "inFrm": (0x6d746c, "i"),
        "contSt": (0x6d7460, "i"), "contFrm": (0x6d7464, "i"), "ttlInFrm": (0x6d7440, "i"), "ttlFlFrm": (0x6d7400, "i"),
        "toneFrm": (0x6d74bc, "i"), "contCnt": (0x6d74c0, "i"), "stInt": (0x6d5494, "i"),
        # stationStat (getStationStatus() = 0x6ec13c): +8 current station index, +0xc retry index, +0x10 end max,
        # +0x14, +0x18 leg start, +0x1c next, +0x20 stop, +0x24, +0x28 (read by goFuncIn 0x1e6a7c / endMapFunc 0x1e7adc)
        "st08": (0x6ec144, "i"), "st0c": (0x6ec148, "i"), "st10": (0x6ec14c, "i"), "st14": (0x6ec150, "i"),
        "st18": (0x6ec154, "i"), "st1c": (0x6ec158, "i"), "st20": (0x6ec15c, "i"), "st24": (0x6ec160, "i"),
        "st28": (0x6ec164, "i"), "st2c": (0x6ec168, "i")}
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
if s["gc"] in (260, 262):
    key("0"); time.sleep(0.5 * TS)
    key("backslash"); time.sleep(0.5 * TS)
    for _ in range(9):
        key("bracketleft", 0.12); time.sleep(0.1 * TS)
# Return advances the departure intro (gc 0, mode 1) until the run goes live (gc 1, mode 2); at gc 3 (pause menu) it resumes.
t_live = time.time()
while time.time() - t_live < 200 and alive():
    s = state()
    if s["gc"] == 1 and s["mmm"] == 2:
        break
    key("Return"); time.sleep(1.5 * TS)
time.sleep(3 * TS)
s = state()
say("live: " + fmt(s))
if s["gc"] == 3:
    key("Return"); time.sleep(2 * TS)             # pause menu (gc 3) -> resume
    s = state()
if s["gc"] != 1 or s["mmm"] != 2:
    say("error: not live (gc=%d mmm=%d)" % (s["gc"], s["mmm"]))
    subprocess.run(["scrot", "-o", os.path.join(OUT, "fail_notlive.png")], env=ENV, capture_output=True, timeout=30)
    sys.exit(7)
shot("live")

# game over: life -> 0 at the live standstill (gmOverCheck 0x1e6b88 sets GameConditionBk |= 0x204)
if POLL:
    threading.Thread(target=poll_thread, daemon=True).start()
    time.sleep(0.3)
with open("/proc/%d/mem" % PID, "r+b") as f:
    f.seek(0x6d3300); f.write(struct.pack("<i", 0))
say("life written 0: " + fmt(state()))
n = 0
prompt_seen = False
t_over = time.time()
while time.time() - t_over < 150:
    if not alive():
        say("process gone"); break
    s = shot("over_%03d" % n)
    if n in (0, 4, 10, 20, 30):
        trace_window("over_%03d" % n, 1.2)
    n += 1
    # the prompt is up when goFuncContSelect (mainSt 2) is running and the fade-in has finished (contMde 0)
    if s.get("mainSt") == 2 and s.get("contMde") == 0 and s.get("curSt") == 0:
        prompt_seen = True
        break
    time.sleep(0.4)
say("prompt seen: %s after %d shots" % (prompt_seen, n))
if prompt_seen:
    for i in range(3):
        shot("prompt_%d" % i); time.sleep(0.5)
    trace_window("prompt", 1.2)
    key("Down"); time.sleep(0.15 * TS)
    for i in range(14):
        shot("down_%02d" % i)
        if i == 2:
            trace_window("down", 1.0)
        time.sleep(0.2)
    key("Up"); time.sleep(0.15 * TS)
    for i in range(14):
        shot("up_%02d" % i)
        time.sleep(0.2)
    if OUTCOME in ("yes", "no"):
        if OUTCOME == "no":
            key("Down"); time.sleep(1.5 * TS)
        say("decide (%s): %s" % (OUTCOME, fmt(state())))
        key("q", 0.15)                                  # q = pure CONFIRM (menu bit 5, goFuncContSelect)
        m = 0
        t_dec = time.time()
        while time.time() - t_dec < 120 and alive():
            shot("after_%03d" % m)
            if m in (0, 6, 14, 30):
                trace_window("after_%03d" % m, 1.0)
            m += 1
            time.sleep(0.3)
say("done")
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
