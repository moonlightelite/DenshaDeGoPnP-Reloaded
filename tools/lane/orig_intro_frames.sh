#!/bin/bash
# orig_intro_frames.sh TAG [MAX_WALL_S] [HOLD_AFTER_RUN_S] [LINE=0] [ROW=1] [CHIP=0]
#   LINE = Right presses on the line list (0 Yamanote 1 Chuo 2 Osaka 3 Tokaido 4 Conductor), ROW = Down presses (never 0 = the tutorial), CHIP = Right
#   presses on the route-select page (the chip of the run; the defaults are Yamanote diagram 01 from Osaki)
#
# Frame-synchronous timeline of the ORIGINAL's start of run (RPi5, native armhf, private Xvfb :97): from the Start Check of
# Yamanote diagram 01 (Osaki; never the tutorial diagram 00; same menu keys as orig_intro_capture.sh) through the whole
# departure intro (startMapFunc 0x1e9968: taikou-read wait, 59 hold frames, fadeInMap, route-map panel, mapstart_DoorClose,
# door-close wait) up to the departure (mainMapMode 2). NO key is pressed after the start check: the intro runs on its own
# gate (CheckStartStationInt 0x1d85e4).
#
# The game is run with tools/lane/frame_probe.c in LD_PRELOAD (ahead of the dgf-port shim): inside the process it logs, at every
# eglSwapBuffers (event S) and at every game frame yield (ALYield_, event Y), the game words listed in FP_ADDRS, and writes a
# box-downscaled picture of every swap from the first frame of mainMapMode 1 on. Everything lands in ~/intro_runs/TAG/:
#   fp.log (one line per event), shots/f######.ppm (FP_SHOT_DIV-downscaled), game.log, drive.log
# FP_SHOT_MIN (default -1) also writes the pictures of the loading display (mainMapMode -1 / 0 after the Start Check) and of the pre-departure demo.
# Analysis: tools/lane/intro_timeline.py (per-frame table from fp.log).
#
# Copy the probe source to the RPi5 first (the script compiles it there):
#   scp tools/lane/frame_probe.c <user>@<lan-host-1>:~/fp/
#   tools/lane/rpi5_orig.sh tools/lane/orig_intro_frames.sh fr1 900
#   scp -r <user>@<lan-host-1>:$HOME/intro_runs/fr1/fp.log <dest>/   (pictures: copy the shots dir, then delete it on the RPi5)
# Own processes only: one Xvfb (DISP, default :97) and one dgf, stopped by pid at the end.
set -u
TAG=${1:-fr1}
MAX_WALL_S=${2:-900}
AFTER_S=${3:-4}
LINE=${4:-0}
ROW=${5:-1}
CHIP=${6:-0}
[ "$ROW" -ge 1 ] || { echo "error: ROW 0 is the tutorial diagram (never used)" >&2; exit 2; }
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/intro_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
FP_DIR=${FP_DIR:-$HOME/fp}
OUT=$OUT_ROOT/$TAG
FP_SHOT_DIV=${FP_SHOT_DIV:-8}
FP_SHOT_MAX_N=${FP_SHOT_MAX_N:-1400}
FP_SHOT_SLOW_AFTER=${FP_SHOT_SLOW_AFTER:-1000}     # after 700 pictures only every 10th swap (the door-close wait is long)
FP_SHOT_SLOW_EVERY=${FP_SHOT_SLOW_EVERY:-10}
MOVE_S=${MOVE_S:-12}                               # after the run goes live: P1 for the first moving frames (the station-start title card), then this many seconds
FP_SHOT_FULL=${FP_SHOT_FULL:-}

for i in $(seq 1 180); do
    if ! pgrep -x dgf >/dev/null && [ ! -e "/tmp/.X11-unix/X${DISP#:}" ]; then break; fi
    [ $i = 1 ] && echo "waiting for a running dgf / display $DISP to go away (not touching them)" >&2
    sleep 10
done
if pgrep -x dgf >/dev/null; then echo "error: a dgf is still running (pid $(pgrep -x dgf | head -1)) - not touching it" >&2; exit 3; fi
if [ -e "/tmp/.X11-unix/X${DISP#:}" ]; then echo "error: display $DISP is in use" >&2; exit 3; fi
mkdir -p "$OUT" || exit 4
if [ ! -f "$FP_DIR/frame_probe.so" ] || [ "$FP_DIR/frame_probe.c" -nt "$FP_DIR/frame_probe.so" ]; then
    mkdir -p "$FP_DIR/tmp"; TMPDIR="$FP_DIR/tmp" gcc -shared -fPIC -O1 -o "$FP_DIR/frame_probe.so" "$FP_DIR/frame_probe.c" -ldl -lpthread || { echo "error: probe build failed" >&2; exit 4; }
fi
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

# the words logged per event (name:ADDR[:type]; types i int, u unsigned, f float, x hex). Addresses: Ghidra/BN symbols of the ELF.
#  mmm/gc: mainMapMode / GameCondition; s*: startMapFunc statics (cnt 0x6d7970, morimori_wait 0x6d7974, mode 0x6d7978,
#  doorchan 0x6d7980, SaveStartNowTime 0x6d796c); fade*: fadeInMap statics (mode 0x6d74ec), mapFade statics (mode/len/rot
#  0x6d74e0/e4/e8), dispfade 0x6d221c (state) / 0x6d2220 (counter) / 0x6d2224 (param); panel block 0x6d5494..0x6d54b4;
#  clock: gameStatus+0x314 0x6d360c, timecnt 0x6f03e0, TimeCtlMode 0x6f03e8; pcm*: _PcmPlayFileList / Flag 0x6cdaf8 / 0x6cdb00;
#  tk*: taikou list ptr/count, the three _riltrain slots' runState (0x6d1618 + 0x74*k + 0x28); mnkey[0] 0x6d5580; carlight 0x5bc65c.
FP_ADDRS="mmm:6d74d4,gc:6d74cc:x,sCnt:6d7970,sWait:6d7974,sMode:6d7978,sDoor:6d7980,sSave:6d796c,fMode:6d74ec,mfMode:6d74e0,mfLen:6d74e4,mfRot:6d74e8"
FP_ADDRS="$FP_ADDRS,dFade:6d221c,dCnt:6d2220,dPar:6d2224,stInt:6d5494,stMode:6d5498,maxDisp:6d549c,mapCnt:6d54a8,openCnt:6d54ac"
FP_ADDRS="$FP_ADDRS,dispEnd:6d54b0,routeCnt:6d54b4,secs:6d360c,tcnt:6f03e0,tmode:6f03e8,pcmFlag:6cdb00,pcmList:6cdaf8"
FP_ADDRS="$FP_ADDRS,tkread:tkread,tkN:6d2e70,rt0:6d1640,rt1:6d16b4,rt2:6d1728,key:6d5580:x,car:5bc65c,speed:6d2470:f,runDist:6f0454:f"
FP_ADDRS="$FP_ADDRS,notch:6d1a44,brake:6d1a3c,sm:6d4bf0,lamp:6d4c04:x"
# the loading display and the pre-departure demo (play2DDemo0 / playDemo / inIntroduction): waitMax 0x6d67e4, playDemo mode / cnt 0x6d67e8 / 0x6d67ec, introsp 0x6d4a40, its alpha counter 0x6d4a44, gameSpAnim 0x6d4ba0
FP_ADDRS="$FP_ADDRS,rrpId:6f0434,rrpD:6f0438:f,dstop:6ec1c4:f,stn:6ec144,sched:6d3610"
# the run start position (_RunRoutePos 0x6f0434 / 0x6f0438, DistStop 0x6ec1c4, stationStat index 0x6ec144, the scheduled next stop 0x6d3610)
FP_ADDRS="$FP_ADDRS,dwait:6d67e4,pdMode:6d67e8,pdCnt:6d67ec,introsp:6d4a40,iAlpha:6d4a44,spAnim:6d4ba0"
rm -f "$OUT/arm" "$OUT/fp.log"; rm -rf "$OUT/shots"
export LD_PRELOAD="$FP_DIR/frame_probe.so" FP_OUT="$OUT/fp.log" FP_ADDRS FP_ARM_FILE="$OUT/arm" ${FP_YIELD:+FP_YIELD=$FP_YIELD} \
       FP_SHOT_DIR="$OUT/shots" FP_SHOT_ADDR=6d74d4 FP_SHOT_MIN="${FP_SHOT_MIN:--1}" FP_SHOT_MAX_N="$FP_SHOT_MAX_N" FP_SHOT_DIV="$FP_SHOT_DIV" FP_SHOT_FULL="$FP_SHOT_FULL" FP_SHOT_SLOW_AFTER="$FP_SHOT_SLOW_AFTER" FP_SHOT_SLOW_EVERY="$FP_SHOT_SLOW_EVERY"
DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
unset LD_PRELOAD
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"
# the probe must not take the game down: a crash within the first seconds (game.log then holds frame_probe's signal backtrace) ends the run at once
sleep 20
if [ ! -d "/proc/$(cat "$OUT/dgf.pid")" ]; then
    echo "error: the game died within 25 s with the probe loaded; game.log tail:" >&2
    tail -25 "$OUT/game.log" >&2
    exit 7
fi

LINE=$LINE ROW=$ROW CHIP=$CHIP MAX_WALL_S=$MAX_WALL_S AFTER_S=$AFTER_S MOVE_S=$MOVE_S DISP=$DISP OUT=$OUT DGF_PID=$(cat "$OUT/dgf.pid") python3 - <<'PY'
import os, sys, time, struct, subprocess

TS = float(os.environ.get("ORIG_TS", "2.0"))
DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; PID = int(os.environ["DGF_PID"])
ADDR = {"gc": (0x6d74cc, "I"), "mmm": (0x6d74d4, "i"), "sMode": (0x6d7978, "i")}
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "drive.log"), "a")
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

def alive():
    return os.path.isdir("/proc/%d" % PID)

def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout

def key(k, hold=0.15):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold * TS)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)

def wait_for(pred, timeout, step=0.25):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if not alive():
            return False
        if pred():
            return True
        time.sleep(step)
    return False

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
for _ in range(int(os.environ.get("LINE", "0"))):
    key("Right"); time.sleep(2.0 * TS)
for _ in range(int(os.environ.get("ROW", "1"))):
    key("Down"); time.sleep(1.5 * TS)
key("Return"); time.sleep(10 * TS)                 # the decide / close animation (51 steps), then the page opens (20 steps)
for _ in range(int(os.environ.get("CHIP", "0"))):
    key("Right"); time.sleep(2.0 * TS)
key("Return"); time.sleep(6 * TS)
open(os.path.join(OUT, "arm"), "w").close()      # the probe starts logging here (the Start Check screen)
say("probe armed")
ok = False
for attempt in range(6):
    key("0", 0.4); time.sleep(1.0 * TS)
    key("backslash", 0.4); time.sleep(1.0 * TS)
    for _ in range(9):
        key("bracketleft", 0.3); time.sleep(0.3 * TS)
    say("start check attempt %d: %s" % (attempt, state()))
    # the Start Check screen itself reports mainMapMode 0; the run starts when startMapFunc (mode 1) is entered (gc 260/262)
    if wait_for(lambda: state().get("mmm") in (1, 2) or state().get("gc") in (260, 262, 1, 3), 20 * TS):
        ok = True
        break
if not ok:
    say("error: the run did not reach the departure state"); sys.exit(6)
say("run reached: %s" % state())
# NO key from here on: the intro closes on its own gate (CheckStartStationInt) and the door-close wait runs out.
maxw = float(os.environ["MAX_WALL_S"])
t_in = time.time()
live = wait_for(lambda: state().get("mmm") == 2 and state().get("gc") in (1,), maxw, step=1.0)
say("live=%s state=%s" % (live, state()))
time.sleep(float(os.environ["AFTER_S"]))
# the first moving frames (EntryDispStartStation 0x1d91ac: the station-start title card and its jingle start when the speed is non-zero):
# the start check's own keys (power 0, EB, release as in orig_intro_capture.sh) and P1, then MOVE_S more seconds of logging
if live and float(os.environ.get("MOVE_S", "0")) > 0:
    key("0"); time.sleep(0.5 * TS)
    key("backslash"); time.sleep(0.5 * TS)
    for _ in range(9):
        key("bracketleft", 0.12); time.sleep(0.1 * TS)
    key("1", 0.3)
    say("P1 pressed: %s" % state())
    time.sleep(float(os.environ["MOVE_S"]))
say("done")
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
