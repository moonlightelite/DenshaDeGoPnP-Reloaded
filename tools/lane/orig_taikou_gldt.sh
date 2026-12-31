#!/bin/bash
# orig_taikou_gldt.sh RUNTAG [PROGRESS_M=0] [LANE_TAG=trains] [SEQ_SHOTS=0] [SEQ_STEP=1.0] [PRE_STEP=0]
#
# RUNS ON THE RPi5 (pipe through tools/lane/rpi5_orig.sh). The state-driven original driver (orig_inplay_state.sh) with
# (a) the per-draw GL recorder preloaded (ring mode: the last GLDT_KEEP frames stay on disk) and
# (b) a read-only /proc/PID/mem dump of the other-train (taikou) state right before and right after the screenshot, so the trace's
#     last frames and the taikou list / _riltrain slots / trainsys slots / player route position are from the same moment:
#       TKDUMP lines in drive.log: label, player route (_RunRoutePos 0x6f0434, 8 words), list ptr/num (0x6d2e74/0x6d2e70),
#       one ENTRY line per list entry (stride 0x1b0), one SLOT line per _riltrain (0x6d1618 + k*0x74) and one TSYS line per trainsys
#       (0x6d0ce8 + k*0x2ac, 0x40 words), plus TFORM lines for the trainform rows of the keys the list uses (0x568618 + (key-1)*0x18c).
# SEQ_SHOTS=N > 0: the time-series mode, no GL recorder: right after the departure standstill is reached it takes N scrot screenshots SEQ_STEP
#     seconds apart (seq_000.png ...) in ~/inplay_runs/RUNTAG/, so the in-game clock of the HUD (game time) can be matched against another
#     capture (the other trains' positions are a function of the game time), then the usual end capture.
# PRE_STEP=S > 0: from the moment the Start Check is entered until the departure standstill is reached, a background loop takes a scrot
#     screenshot every S seconds (pre_000.png ...): the 3D scene (and the HUD clock, which already runs) behind the start-check window, so the
#     other trains can be followed from the first game frames (the standstill itself is only reached at clock 14:31:00 in the runs so far).
# Output: ~/impl_lane/LANE_TAG/out/orig_RUNTAG/{frames.log,uploads.log,shaders/,fr_N.jsonl,geo_N.bin} and ~/inplay_runs/RUNTAG/.
set -u
RUNTAG=${1:-tk0}
PROG=${2:-0}
LANE=${3:-trains}
SEQ=${4:-0}
STEP=${5:-1.0}
PRE=${6:-0}
BASE=$HOME/impl_lane/$LANE
OUT=$BASE/out/orig_$RUNTAG
[ -f "$BASE/gldt.so" ] || { echo "run tools/lane/gldt_deploy.sh $LANE first" >&2; exit 3; }
for i in $(seq 1 120); do pgrep -x dgf >/dev/null || break; [ $i = 1 ] && echo "waiting for another original dgf ($(pgrep -x dgf | head -1)) to exit"; sleep 10; done
rm -rf "$OUT"; mkdir -p "$OUT"
export GLDT_SHOT=${GLDT_SHOT:-1}
export GLDT_SO=$BASE/gldt.so GLDT_OUT=$OUT GLDT_KEEP=${GLDT_KEEP:-6} GLDT_MINDRAWS=${GLDT_MINDRAWS:-100}
[ "$SEQ" -gt 0 ] && export GLDT_SO=""     # the time-series mode runs untraced
bash -s -- "$PROG" 0 "$RUNTAG" "$SEQ" "$STEP" "$PRE" <<'ORIGDRIVER'
set -u
PROGRESS_M=${1:-758}
SPEED_MPS=${2:-0}
TAG=${3:-p${PROGRESS_M}}
SEQ=${4:-0}
STEP=${5:-1.0}
PRE=${6:-0}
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
# Per-draw GL recorder (tools/gldraw_trace.c): GLDT_SO + GLDT_OUT/GLDT_KEEP/GLDT_MINDRAWS from the caller (ring mode keeps the last
# frames on disk when this script ends the game after the screenshot). Empty GLDT_SO = no trace.
DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    LD_PRELOAD=${GLDT_SO:-} \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT PROGRESS_M=$PROGRESS_M TAG=$TAG SEQ_SHOTS=$SEQ SEQ_STEP=$STEP PRE_STEP=$PRE DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import os, sys, time, struct, subprocess, math

DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; TAG = os.environ["TAG"]
T = float(os.environ["PROGRESS_M"]); PID = int(os.environ["DGF_PID"])
ADDR = {"gc": (0x6d74cc, "I"), "menu": (0x6180c0, "I"), "tstate": (0x6dcba8, "I"), "gid": (0x616910, "I"), "speed": (0x6d2470, "f"),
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


def tk_dump(label):
    try:
        with open("/proc/%d/mem" % PID, "rb") as fm:
            def rd(addr, fmt_):
                fm.seek(addr); return struct.unpack("<" + fmt_, fm.read(struct.calcsize("<" + fmt_)))
            lst = rd(0x6d2e74, "I")[0]; n = rd(0x6d2e70, "I")[0]
            rp = rd(0x6f0434, "2I6f")
            say("TKDUMP %s player_route=%d dist=%.3f w=%s list=%#x num=%d rend=%d" % (label, rp[0], struct.unpack("<f", struct.pack("<I", rp[1]))[0], ["%.3f" % x for x in rp[2:]], lst, n, rd(0x6d2e7c, "I")[0]))
            keys = set()
            for i in range(min(n, 96)):
                e = lst + 0x1b0 * i
                w = rd(e, "7I")
                trig, row = w[1], w[4]
                ts = "none"
                if trig:
                    t = rd(trig, "ihhif")
                    ts = "gate%d sel%#x dir%d route%d dist%.2f" % t[:5]
                st = rd(e + 0x1a4, "3I")
                sp = rd(e + 0x114, "2I")
                if row:
                    rw = rd(row, "14I"); rf = rd(row, "14f"); key_ = struct.unpack("<h", struct.pack("<H", rw[0] & 0xffff))[0]
                    form = rw[3] & 0xffff
                    keys.add(form if form < 0x5f else form - 0x5e)
                    say("ENTRY %d riltrain=%#x trig=%s row=key%d sel=%#x aux=%#x form=%d kind=%d mode=%d speed=%d state=%d phase=%d stopInfo=%#x" % (
                        i, w[3], ts, key_, rw[1], rw[2], form, rw[8], rw[9], rw[10], st[0], st[1], sp[1]))
                else:
                    say("ENTRY %d riltrain=%#x trig=%s no row" % (i, w[3], ts))
            for k in range(3):
                say("SLOT %d %s" % (k, " ".join("%08x" % x for x in rd(0x6d1618 + 0x74 * k, "29I"))))
            for k in range(3):
                say("TSYS %d %s" % (k, " ".join("%08x" % x for x in rd(0x6d0ce8 + 0x2ac * k, "64I"))))
            for key_ in sorted(keys):
                if 1 <= key_ <= 93:
                    say("TFORM key%d %s" % (key_, " ".join("%d" % x for x in rd(0x568618 + (key_ - 1) * 0x18c, "20i"))))
    except Exception as ex:
        say("TKDUMP %s failed: %r" % (label, ex))

def alive():
    return os.path.isdir("/proc/%d" % PID)

def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout

def key(k, hold=0.15):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold)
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

# title screen: wait for the push-start state (titleman.state == 8), then drive the menus on state changes
# (the traced game is slow to load: fixed sleeps are not reliable)
def sig():
    s = state(); return (s["tstate"], s["gid"], s["menu"])
def press(k, hold=0.6, settle=8.0, wait_change=True, tmo=120):    # settle: the menus accept the next key only once their transition ran (slow under load)
    before = sig()
    key(k, hold)
    if wait_change:
        wait_for(lambda: sig() != before, tmo, step=1.0)
    time.sleep(settle)
    say("press %s: %s -> %s" % (k, before, sig()))
ok_t = wait_for(lambda: state()["tstate"] == 8, 300, step=2.0)
say("title push-start wait reached=%s sig=%s" % (ok_t, sig()))
time.sleep(8)
press("Return")                                      # title -> Top Menu (Driver's work)
press("Return")                                      # Top Menu -> Yamanote diagram list (row 00 highlighted)
key("Down", 0.6); time.sleep(4.0)                    # cursor 00 (tutorial) -> 01 (non-tutorial)
say("diagram row 01 selected: " + fmt(state()))
press("Return")                                      # diagram 01 -> Normal Mode route select
press("Return")                                      # route select -> Start Check (controller)
PRE = float(os.environ.get("PRE_STEP", "0"))
pre_proc = None
if PRE > 0:
    pre_proc = subprocess.Popen(["bash", "-c", 'i=0; while true; do scrot -o "$1/pre_$(printf %03d $i).png"; i=$((i+1)); sleep "$2"; done', "pre", OUT, str(PRE)], env=ENV)
ok = False
for attempt in range(6):                             # long key holds, retried (orig_inplay_robust.sh): short holds are lost at a low frame rate
    key("0", 0.4); time.sleep(1.0)                   # master controller to N
    key("backslash", 0.4); time.sleep(1.0)           # brake to EB (the start check's indicated position)
    for _ in range(9):
        key("bracketleft", 0.3); time.sleep(0.3)     # release the brake back toward release
    say("start check attempt %d: %s" % (attempt, fmt(state())))
    if wait_for(lambda: state()["gc"] in (260, 262, 1, 3), 20):
        ok = True
        break
s = state(); say("after start check: " + fmt(s))
if not ok:
    if pre_proc is not None:
        pre_proc.terminate()
    say("error: the run did not reach the departure state"); sys.exit(6)

# departure: N, EB, release, then P5; Return unlocks a GC=0 wait until the run is live (GC 1 or 3)
if s["gc"] in (260, 262):
    key("0"); time.sleep(0.5)
    key("backslash"); time.sleep(0.5)
    for _ in range(9):
        key("bracketleft", 0.12); time.sleep(0.1)
    if T > 0:
        key("5"); time.sleep(0.5)
if T > 0:
    live = wait_for(lambda: (state()["gc"] in (1, 3)) or (key("Return") or False), 150, step=1.0)
else:
    # PROGRESS_M = 0: release the departure WITHOUT power (no P5) and stand at the platform
    for _ in range(80):
        if state()["gc"] in (1, 3):
            break
        key("Return", 0.4); time.sleep(2.0)
    time.sleep(3)
s = state(); say("departure: " + fmt(s))
if pre_proc is not None:
    pre_proc.terminate()                              # the PRE_STEP series runs through the start check up to the departure standstill
SEQ = int(os.environ.get("SEQ_SHOTS", "0")); STEP = float(os.environ.get("SEQ_STEP", "1.0"))
for i in range(SEQ):
    subprocess.run(["scrot", "-o", os.path.join(OUT, "seq_%03d.png" % i)], env=ENV, capture_output=True, timeout=30)
    say("seq %d at %.1f s" % (i, time.time()))
    time.sleep(STEP)
if T > 0 and s["gc"] not in (1, 3):
    say("error: the run did not go live (gc=%d)" % s["gc"]); sys.exit(7)

# drive to the target and brake to a standstill near it
A_SERV = 0.6; V_CRUISE = 16.5
t_drive = time.time(); stop_count = 0; done = (T == 0)
while (not done) and time.time() - t_drive < 1800:
    s = state()
    if s["gc"] == 0:
        key("Return"); say("gc=0 -> Return"); time.sleep(1.0); continue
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
    time.sleep(0.25)
if not done and T > 0:
    say("error: did not reach a standstill near %.1f m" % T); sys.exit(8)

# settle, then capture the stopped in-play frame
time.sleep(2)
tk_dump('pre')
time.sleep(2)
s = state()
if s["speed"] != 0.0:
    say("warning: speed %.4f at capture" % s["speed"])
png = os.path.join(OUT, "orig_%s.png" % TAG)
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
tk_dump("post")
time.sleep(0.4)
tk_dump("end")
LOG.close()
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
ORIGDRIVER
RC=$?
echo "gldt output: $OUT (rc=$RC)"
ls -la "$OUT" | head -40
tail -4 "$OUT/frames.log" 2>/dev/null
exit $RC
