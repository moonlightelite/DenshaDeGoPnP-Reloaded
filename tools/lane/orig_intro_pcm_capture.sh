#!/bin/bash
# orig_intro_pcm_capture.sh TAG [CAP_S=600] [LINE=0] [ROW=1] [CHIP=0]
#
# The DEPARTURE INTRO of a DRIVER-mode run of the ORIGINAL (RPi5, native armhf, private Xvfb :97) from the menu, UNATTENDED, on the audit shim WITHOUT the patches (SHIMA_PCM / SHIMA_NOCH unset: the shipped
# PcmCheck / setNochBrake bytes; local/research/shim_audit_2026-11-13.md), recorded tick by tick by the frame gate (words = cam + nat + evs + shimaudit + cond_words.h). Purpose (the PCM list lag decision,
# local/research/pcm_list_lag_2026-11-14.md): the Announce panel of the intro (startMapFunc StationStart 2, `CheckStartStationInt` 0x1d85e4) waits for the departure announcement's playlist
# (`_PcmPlayFileListFlag`); its exit (StationStart 3 = mapstart_DoorClose = the HUD slide-in) is then a function of the playlist's end flag and the PcmMan tick lag. The harness presses NO key between the
# Start Check and the live edge (the departure-intro Returns of orig_nat_census.sh would cut the panel short: keys.jsonl of the unpatched r1 hold shows the leg-3 exit was a driver Return), so the exit is the
# game's own. The gate's timeline starts when the Start Check has passed (gc 0x104 / 0x106 / 0x1 / 0x3 seen) and the draws are swallowed from then on (GLDT_SKIP: no rasteriser; the game's own limiter then
# keeps the logic at ~60 ticks per second when the lane is quiet: check `uptime` first, the driver logs the load average at the start and the end and the ticks per second of the intro).
#
#   tools/lane/rpi5_orig.sh <wrapper exporting NAT_LANE=$HOME/c13phys_lane PORT_DIR=$HOME/shimaudit/port> tools/lane/orig_intro_pcm_capture.sh ipc1 600 0 1
#   scp -r <user>@<lan-host-1>:$HOME/cond_runs/ipc1 <dest>/
# Own processes only: one Xvfb (DISP, default :97) and one dgf, stopped by pid at the end. The hold must stay well under 35 minutes (CAP_S counts from the script start).
set -u
TAG=${1:-ipc1}
CAP_S=${2:-600}
LINE=${3:-0}
ROW=${4:-1}
CHIP=${5:-0}
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/cond_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/shimaudit/port}
CL=${NAT_LANE:-$HOME/c13phys_lane}
OUT=$OUT_ROOT/$TAG
[ -f "$CL/nat_gate.so" ] && [ -f "$CL/gldt_nat.so" ] && [ -f "$CL/rand_log.so" ] || { echo "run tools/lane/nat_deploy.sh first" >&2; exit 3; }
[ -f "$PORT_DIR/libdgf_shim.so" ] || { echo "no audit shim at $PORT_DIR" >&2; exit 3; }

for i in $(seq 1 180); do
    if ! pgrep -x dgf >/dev/null && [ ! -e "/tmp/.X11-unix/X${DISP#:}" ]; then break; fi
    [ $i = 1 ] && echo "waiting for a running dgf / display $DISP to go away (not touching them)" >&2
    sleep 10
done
if pgrep -x dgf >/dev/null; then echo "error: a dgf is still running (pid $(pgrep -x dgf | head -1)) - not touching it" >&2; exit 3; fi
if [ -e "/tmp/.X11-unix/X${DISP#:}" ]; then echo "error: display $DISP is in use" >&2; exit 3; fi
mkdir -p "$OUT" || exit 4
# a QUIET lane (see orig_cond_capture.sh): wait at most QUIET_WAIT s (default 300, holding the lock) for the 1-minute load average to fall below QUIET_MAX (default 2.5), then start anyway
for i in $(seq 1 $(( ${QUIET_WAIT:-300} / 10 ))); do
    awk -v l="$(cut -d' ' -f1 /proc/loadavg)" -v m="${QUIET_MAX:-2.5}" 'BEGIN{exit !(l<m)}' && break
    sleep 10
done
cd "$GAME_DIR" || exit 4

cleanup() {
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill "$P" 2>/dev/null
    sleep 2
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
    [ -s "$OUT/xvfb.pid" ] && X=$(cat "$OUT/xvfb.pid") && [ -d "/proc/$X" ] && kill "$X" 2>/dev/null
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

# the gate FIRST (it wraps the tracer's eglSwapBuffers), then the GL tracer (only for GLDT_SKIP: the draws are swallowed once the run is set up), then the rand logger
export GLDT_SKIP="$OUT/gl_skip" GLDT_OUT=/dev/shm/dgf_ipc_$TAG GLDT_KEEP=8 GLDT_GEO=0 GLDT_SHOT=0 GLDT_MINDRAWS=100 GLDT_TEXDUMP=0
export RANDLOG_OUT="$OUT/rand.log"
rm -rf "$GLDT_OUT" "$GLDT_SKIP"; mkdir -p "$GLDT_OUT"
rm -f "$OUT/plan.txt" "$OUT/stop.cur" "$OUT/timeline.csv" "$OUT/stamps.log"
printf 'mode stop\nsync1 0\ndrain 0\nfinish 0\ntimeline 0\n' > "$OUT/plan.txt"
echo "load at start: $(cat /proc/loadavg)" > "$OUT/load.txt"
DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    RGATE_DIR="$OUT" RGATE_NOAUDIO=1 env LD_PRELOAD="$CL/nat_gate.so:$CL/gldt_nat.so:$CL/rand_log.so" setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
for i in $(seq 1 90); do pgrep -x dgf > /dev/null && break; sleep 1; done
sleep 2
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"
[ -s "$OUT/dgf.pid" ] || { echo "error: dgf did not start (see $OUT/game.log)" >&2; tail -5 "$OUT/game.log" >&2; exit 4; }
# the audit shim must report the SHIPPED bytes (no PcmCheck stub, no setNochBrake patch): the driver refuses to run on a patched game
if grep -q "SHIMA_PCM=1\|SHIMA_NOCH=1" "$OUT/game.log" 2>/dev/null; then echo "error: the game is patched (SHIMA_PCM / SHIMA_NOCH)" >&2; exit 5; fi

DISP=$DISP OUT=$OUT CAP_S=$CAP_S LINE=$LINE ROW=$ROW CHIP=$CHIP DGF_PID=$(cat "$OUT/dgf.pid") python3 - <<'PY'
import os, sys, time, struct, subprocess, json

TS = float(os.environ.get("ORIG_TS", "2.0"))
DISP = os.environ["DISP"]; OUT = os.environ["OUT"]
CAP_S = float(os.environ["CAP_S"]); LINE = int(os.environ["LINE"]); ROW = int(os.environ["ROW"]); CHIP = int(os.environ["CHIP"])
PID = int(os.environ["DGF_PID"])
LIVE_TICKS = int(os.environ.get("LIVE_TICKS", "400"))     # rows to keep after the live edge
T0 = time.time()
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "ipc.log"), "a")
KEYS = open(os.path.join(OUT, "keys.jsonl"), "a")

ADDR = {"sys": (0x6f05a8, "I"), "gc": (0x6d74cc, "I"), "mmm": (0x6d74d4, "i"), "speed": (0x6d2470, "f"), "runDist": (0x6f0454, "f"), "life": (0x6d3300, "i"),
        "gm": (0x6d32f8, "i"), "staStart": (0x6d7978, "i"), "bgmend": (0x6cdac0, "i"), "lastpcm": (0x6cdafc, "H"), "pcmflag": (0x6cdb00, "i"),
        "dispEnd": (0x6d54b0, "i"), "routeCnt": (0x6d54b4, "i"), "stMode": (0x6d5498, "i"),
        "mgid": (0x616910, "I"), "cur": (0x6f2b1e, "h"), "ls": (0x60b580, "i"), "subp": (0x6dcb64, "i")}

def say(msg):
    LOG.write("%7.1f %s\n" % (time.time() - T0, msg)); LOG.flush()
    print("%7.1f %s" % (time.time() - T0, msg)); sys.stdout.flush()

MEM = open("/proc/%d/mem" % PID, "r+b")

def rd(k):
    a, t = ADDR[k]
    try:
        MEM.seek(a)
        return struct.unpack("<" + t, MEM.read(struct.calcsize("<" + t)))[0]
    except Exception:
        return -1

def state():
    return {k: rd(k) for k in ADDR}

def fmt(s):
    return " ".join("%s=%s" % (k, ("0x%x" % v) if k in ("mgid", "gc", "ls", "subp") and isinstance(v, int) else v) for k, v in s.items())

def alive():
    return os.path.isdir("/proc/%d" % PID)

def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout

LAST_KEY_SYS = [0]

def xdo_key(action, k, tries=6):
    # xdotool timed out after 5 s on the loaded lane (cond8 died with TimeoutExpired at its 8th skip press): wait up to 30 s per try and retry
    for attempt in range(tries):
        try:
            subprocess.run(["xdotool", action, "--window", WIN, k], env=ENV, capture_output=True, timeout=30)
            return True
        except subprocess.TimeoutExpired:
            say("xdotool %s %s timed out (attempt %d)" % (action, k, attempt + 1))
            time.sleep(1.0)
    return False

def key(k, hold=0.15, log=True):
    # the game must have processed the previous key before the next one goes in (wait for 30 more ticks since the last key, at most 90 s)
    tw = time.time()
    while time.time() - tw < 90 and alive() and rd("sys") != -1 and rd("sys") - LAST_KEY_SYS[0] < 30 and rd("sys") >= LAST_KEY_SYS[0]:
        time.sleep(0.2)
    t0 = rd("sys")
    xdo_key("keydown", k)
    t1 = rd("sys")
    time.sleep(hold * TS)
    xdo_key("keyup", k, tries=12)   # a key left down would repeat / stick: always try to release
    t2 = rd("sys")
    LAST_KEY_SYS[0] = t2
    if log:
        KEYS.write(json.dumps({"key": k, "wall": round(time.time() - T0, 2), "sys_pre": t0, "sys_down": t1, "sys_up": t2}) + "\n"); KEYS.flush()

def wait_for(pred, timeout, step=0.3):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if not alive():
            return False
        if pred():
            return True
        time.sleep(step)
    return False

def wait_log(pred, timeout, every=10.0, what="wait"):
    t0 = time.time(); last = 0.0
    while time.time() - t0 < timeout:
        if not alive():
            return False
        if pred():
            return True
        if time.time() - last > every:
            last = time.time()
            say("%s: sys=%s mgid=%s gm=%s mmm=%s gc=%s" % (what, rd("sys"), rd("mgid"), rd("gm"), rd("mmm"), rd("gc")))
        time.sleep(0.3)
    return False

def set_plan(timeline):
    with open(os.path.join(OUT, "plan.txt.new"), "w") as f:
        f.write("mode stop\nsync1 0\ndrain 0\nfinish 0\ntimeline %d\n" % (1 if timeline else 0))
    os.replace(os.path.join(OUT, "plan.txt.new"), os.path.join(OUT, "plan.txt"))

def loadavg():
    return open("/proc/loadavg").read().strip()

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
say("window %s, load %s" % (WIN, loadavg()))

# ── the honest menu flow of the Driver mode (orig_nat_census.sh): title -> Top Menu -> diagram list (Right = line, Down = row) -> route select -> Start Check ──
time.sleep(float(os.environ.get("BOOT_WAIT", "60")))
key("Return", 0.15)
# a Return pressed before the title is interactive is lost (cond7: 280 s with the title unmoved, a manual Return then worked): press again after 150 s, never earlier (a late-delivered first Return
# plus a second one would select the first top-menu row)
for retry in range(3):
    if wait_log(lambda: rd("mgid") == 0, 150, what="title -> top menu"):
        break
    say("the title did not take the Return: pressing it again")
    key("Return", 0.15)
else:
    say("error: top menu not reached: " + fmt(state())); sys.exit(6)
say("top menu: " + fmt(state()))
time.sleep(4 * TS)
key("Return", 0.15)                                          # Top Menu (Driver's work) -> the Yamanote diagram list
if not wait_log(lambda: rd("mgid") == 0xb, 120, what="top menu -> diagram list"):
    say("error: the diagram list (mgid 0xb) was not reached: " + fmt(state())); sys.exit(6)
time.sleep(5 * TS)
# NEVER the tutorial: row 0 of a line's list is the tutorial diagram (gameMode 1, Get_CopyGameStates 0x1f0790: menu id 0xb..0xe with sel_index 0 forces mode 1). A key sent into a menu that is not
# interactive yet is lost on a loaded lane (the first attempt of this driver confirmed row 0 that way and was stopped at the Start Check page, gm 1): every Right / Down is verified against the menu words
# (mgid = 0xb + line, menuwk.sel_index `cur` 0x6f2b1e) and retried, and the confirm refuses to go on unless the cursor stands on a row > 0.
for ln in range(LINE):
    for attempt in range(6):
        key("Right"); time.sleep(1.5 * TS)
        if wait_for(lambda: rd("mgid") == 0xb + ln + 1, 12 * TS):
            break
    else:
        say("error: line %d not reached: %s" % (ln + 1, fmt(state()))); sys.exit(6)
for r in range(ROW):
    for attempt in range(8):
        key("Down"); time.sleep(1.5 * TS)
        if wait_for(lambda: rd("cur") == r + 1, 12 * TS):
            break
    else:
        say("error: row %d not reached: %s" % (r + 1, fmt(state()))); sys.exit(6)
say("line %d diagram row %02d selected: %s" % (LINE, ROW, fmt(state())))
if ROW < 1 or rd("cur") != ROW or rd("mgid") != 0xb + LINE:
    say("error: refusing to confirm (the cursor is not on row %d of line %d, tutorial guard): %s" % (ROW, LINE, fmt(state()))); sys.exit(6)
key("Return", 0.15); time.sleep(5 * TS)                      # diagram -> Normal Mode route select
for _ in range(CHIP):
    key("Right"); time.sleep(1.5 * TS)
if rd("gm") == 1:
    say("error: gameMode 1 = the tutorial diagram was selected, aborting: " + fmt(state())); sys.exit(7)
key("Return", 0.15); time.sleep(6 * TS)                      # route select -> Start Check (controller)
say("start check page: " + fmt(state()))
if rd("gm") == 1:
    say("error: gameMode 1 = the tutorial diagram was selected, aborting: " + fmt(state())); sys.exit(7)
ok = False
for attempt in range(6):
    key("0", 0.4); time.sleep(1.0 * TS)                      # master controller to N
    key("backslash", 0.4); time.sleep(1.0 * TS)              # brake to EB (the start check's indicated position)
    for _ in range(9):
        key("bracketleft", 0.3); time.sleep(0.3 * TS)        # release the brake back toward release
    say("start check attempt %d: %s" % (attempt, fmt(state())))
    # the map load after a passed Start Check takes 100 - 400 s on a loaded lane: wait long before the keys are pressed again
    if wait_log(lambda: rd("gc") in (260, 262, 1, 3), 420 if attempt == 0 else 120, what="start check -> departure state"):
        ok = True
        break
if not ok:
    subprocess.run(["scrot", "-o", os.path.join(OUT, "fail.png")], env=ENV, capture_output=True, timeout=30)
    say("error: the run did not reach the departure state: " + fmt(state())); sys.exit(6)
s0 = state()
say("START CHECK PASSED (the intro runs unattended from here; no key is pressed): " + fmt(s0))
set_plan(True)
open(os.path.join(OUT, "gl_skip"), "w").close()       # the draws are swallowed from here: the logic runs at the limiter's 60 Hz when the lane is quiet
say("timeline on (sync1 0), draws swallowed, load %s" % loadavg())

# ── unattended: log the state words on change until the live edge (gc & 1 with staStart 4) + LIVE_TICKS, or CAP_S ──
last = {}
last_log = 0.0
live_sys = None
sys_first = None
t_first = None
while time.time() - T0 < CAP_S and alive():
    st = state()
    now = time.time() - T0
    if sys_first is None and st["sys"] not in (-1, 0):
        sys_first = st["sys"]; t_first = time.time()
    ch = {k: v for k, v in st.items() if k not in ("sys", "runDist", "speed", "routeCnt", "dispEnd", "life") and last.get(k) != v}
    if ch:
        say("sys=%s chg %s | dispEnd=%s routeCnt=%s life=%s" % (st["sys"], " ".join("%s=%s" % (k, v) for k, v in ch.items()), st["dispEnd"], st["routeCnt"], st["life"]))
        last.update(ch)
    elif now - last_log > 10.0:
        last_log = now
        rate = (st["sys"] - sys_first) / (time.time() - t_first) if sys_first is not None and time.time() > t_first else 0
        say("poll (%.1f ticks/s): %s" % (rate, fmt(st)))
    if live_sys is None and st["staStart"] == 4 and (st["gc"] & 1):
        live_sys = st["sys"]
        say("live edge at sys %s" % live_sys)
    if live_sys is not None and st["sys"] - live_sys >= LIVE_TICKS:
        break
    time.sleep(0.01)
st = state()
rate = (st["sys"] - sys_first) / (time.time() - t_first) if sys_first is not None and time.time() > t_first else 0
say("capture end (%.1f ticks/s over the capture, load %s): %s" % (rate, loadavg(), fmt(st)))
set_plan(False)
PY
RC=$?
echo "load at end: $(cat /proc/loadavg)" >> "$OUT/load.txt"
echo "done (python exit $RC); outputs in $OUT"
exit $RC
