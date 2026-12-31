#!/bin/bash
# orig_clock_gojn.sh TAG [WALL_CAP_S=2000] [RES=480]    (orig_clock_goj2.sh, generalised: any line / row / chip, the Game Over in leg GOJ_DEPS-1, optional judged flag, more words)
#
# The original's Continue after a Game Over in a LATER leg (clock audit follow-up, 2026-11-11): endMapFunc 0x1e7adc case 2 (Ghidra and Binary Ninja agree):
#   judged flag stationStat+0x28 (0x6ec164) == 0: changeStation(0, stationStat+0x24 = 0x6ec160 = the row the current leg started from)
#   else: [stageInfoResult] copyGameStatusRetry, changeStation(0, stationStat+8 + 1)
#   then setGameStatusRetry (memcpy(game_status, retryGs, 0x36c): the snapshot of initMapFunc at the leg start, or of the judged branch), InitTimeFlg(1), InitTimeCtl(-1),
#   setStartScore(1) (retries + 1, life = the table's start life, the 0x18..0xfc score words cleared), setItem(0, -1), ... reMakeTaikouList, ... setMainMapMode(0).
# This script records which row it seats, the clock, the position (_RunRoutePos 0x6f0434 / 0x6f0438, RunDist, DistStop) and the score words (life 0x6d3300, score 0x6d3304,
# 0x6d3308, 0x6d330c, retries 0x6d3310, 0x6d3314) before and after the Yes.
#
# Environment (all optional): LINE (Right presses of the line keys: 0 Yamanote, 1 Chuo, 2 Osaka, 3 Tokaido), ROW (Down presses: 1 = Yamanote 01, Chuo 13), CHIP (Right presses on the
# route-select page), DIA + CREDITS + BUY=auto (a priced row: Chuo 13 / Tokaido 44: CREDITS=2000000 BUY=auto DIA=13), GOJ_DEPS (the number of leg starts, mainMapMode 1 entries, after which the life poke is made: 3 = the
# third leg = leg 2), GOJ_DELAY (seconds after that departure, default 8), GOJ_JUDGED=1 (also write the judged flag 0x6ec164 = 1: the judged branch), GOJ_AT_START=1 (poke in the Start intro of that leg, after mapstart_DoorClose: mmm 1 sMode 3 gc 0, as the natural Game Over of gojn_c13a; saves the live wait of a slow lane), GOJ_LIFE_ONLY_AFTER_M (default 0: poke when
# the leg's runDist is at least this many metres).
#
# (orig_clock_goj2.sh's header follows)
# orig_clock_goj2.sh TAG [WALL_CAP_S=1800] [RES=480]    (orig_clock_goj.sh without the judged flag, in the SECOND leg: Osaki -> Shinagawa is served, the game over (life 0) comes 8 s after
# the second departure, the Continue is answered Yes; where does the original re-seat the train and what is the clock - endMapFunc 0x1e7adc case 2 reads stationStat+8 + 1 (0x6ec144,
# which the poll of the clock audit shows going 0 -> 1 at the end of the first stop's walk) when the judged flag stationStat+0x28 is set, stationStat+0x24 (the map start) when it is not)
#
# (orig_clock_goj0.sh's header follows)
# orig_clock_goj0.sh TAG [WALL_CAP_S=900] [RES=480]     (orig_clock_goj.sh without the judged flag: the CONTINUE after a game over in the FIRST leg, before any stop was judged)
#
# Clock regression sweep 2026-11-10: the port restarts the diagram at its first station when the game over comes before the first judged stop (endMapFunc case 2,
# the stationStat+0x28 == 0 branch: changeStation(0, stationStat+0x24)); this variant writes only life = 0 (the judged flag stays 0) to read the original's clock
# across that branch (expected by the decompile: InitTimeCtl(1), TimeInitFlg 1: clock = row 0's time + its adjust = 52260, rewind by the dwell 20 = 52240).
#
# (the rest of this header is orig_clock_goj.sh's)
# orig_clock_goj.sh TAG [WALL_CAP_S=900] [RES=480]      (a copy of orig_clock_run.sh: the CONTINUE after a game over, clock registers per frame)
#
# The original's clock across a JUDGED Continue (endMapFunc 0x1e7adc case 2: setGameStatusRetry; InitTimeFlg(1); InitTimeCtl(-1) -> the TimeInitFlg == 1 branch of
# InitTimeCtl 0x213630: clock = the seat row's scheduled time + its adjust). Recipe of the 2026-11-03 goj capture (tools/lane/orig_gameover_capture.sh): the run
# goes live at Osaki, then stationStat+0x28 (0x6ec164, the judged flag) = 1 and life (0x6d3300) = 0 are written through /proc/PID/mem; the GAME OVER prompt is
# confirmed with q (Yes); the retry re-seats the cab at the station row stationStat+8 + 1 (= Shinagawa, row 1: time 52410, adjust 60, dwell 24). poll.log lists
# every clock-chain change (see orig_clock_run.sh); drive.log the keys and the DEPARTURE lines.
#
# (the rest of this header is orig_clock_run.sh's)
# orig_clock_run.sh TAG [DEPARTURES=4] [WALL_CAP_S=2100] [RES=720|480] [LINE=0] [ROW=1] [CHIP=0]
#
# The clock audit of the ORIGINAL (2026-11-10): drive Yamanote diagram 01 (row 1, never the tutorial) from
# Osaki through DEPARTURES station departures (Osaki, Shinagawa, Tamachi, Hamamatsucho, ...: every stop is served with the load-tolerant station
# driver of orig_inplay_robust.sh, the result screens skipped with Return) and record, at EVERY game frame, the words of the clock chain:
#   secs = gameStatus+0x314 (0x6d360c, the HUD "Now" clock), tcnt = timecnt (0x6f03e0), tmode = TimeCtlMode (0x6f03e8), sched = gameStatus+0x318
#   (0x6d3610), sSave = SaveStartNowTime (0x6d796c), sMode / sCnt / sDoor / sWait = startMapFunc's statics, srm / srf = shortReplayMapFunc mode / frame,
#   mmm / gc / gcbk = mainMapMode / GameCondition / GameConditionBk, stn = stationStat+8 (0x6ec144), and the clock widget (diatime 0x6d4890 state, 0x6d4894
#   fade, 0x6d48a0 dirty, 0x6d48a4 the Arr value, 0x6d48a8 the live-clock pointer, gameSpAnim 0x6d4ba0).
# (The in-process frame_probe.so with FP_YIELD=1 crashed the game with signal 11 in its yield hook on 2026-11-10, so the words are read from outside:)
# a poller thread of the python driver reads the words from /proc/PID/mem every ~5 ms and writes ONE LINE PER CHANGE of any clock-chain word into
# ~/clock_runs/TAG/poll.log (t = seconds on the driver's monotonic clock; secs*60+tcnt is the frame stamp while the clock runs; the game runs at
# about 15-20 frames/s on the lane, so every game frame is sampled). The same python driver (keys and station logic of orig_inplay_robust.sh) also
# takes a scrot of the HUD clock region every SHOT_EVERY seconds while a leg starts (mainMapMode 1 up to 25 s after the departure) and writes
# drive.log (the state before / after every scrot, so a picture ties to the registers).
# RES=480 starts the game with `-480` (854x480, the native HUD coordinate system, about 2.5x fewer pixels for llvmpipe); 720 = 1280x720 as the other lane scripts.
#
#   tools/lane/rpi5_orig.sh tools/lane/orig_clock_run.sh clk1 4 2100 480        (RPi5; the original lock, one holder, well under 40 minutes)
#   scp -r <user>@<lan-host-1>:$HOME/clock_runs/clk1 <dest>/            then tools/lane/clock_trace_cmp.py orig <dest>/clk1/fp.log
# Own processes only: one Xvfb (DISP, default :97) and one dgf, stopped by pid at the end; the run ends cleanly at WALL_CAP_S.
set -u
TAG=${1:-gojn}
DEPARTURES=${GOJ_DEPS:-3}
WALL_CAP_S=${2:-2000}
RES=${3:-480}
LINE=${LINE:-0}
ROW=${ROW:-1}
CHIP=${CHIP:-0}
[ "$ROW" -ge 1 ] || { echo "error: ROW 0 is the tutorial diagram (never used)" >&2; exit 2; }
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/clock_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
OUT=$OUT_ROOT/$TAG
case "$RES" in 480) GW=854; GH=480; GARG="-480";; *) GW=1280; GH=720; GARG="";; esac
T_START=$(date +%s)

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
}
trap cleanup EXIT

started=0
: > "$OUT/xvfb_attempts.log"
for attempt in 1 2 3; do
    setsid Xvfb "$DISP" -screen 0 ${GW}x${GH}x24 -nolisten tcp > "$OUT/xvfb.log" 2>&1 < /dev/null &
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

DGF_WIDTH=$GW DGF_HEIGHT=$GH DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" $GARG > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP ${GW}x${GH}; dgf pid $(cat "$OUT/dgf.pid")"
sleep 20
if [ ! -d "/proc/$(cat "$OUT/dgf.pid")" ]; then
    echo "error: the game died within 25 s with the probe loaded; game.log tail:" >&2
    tail -25 "$OUT/game.log" >&2
    exit 7
fi

LINE=$LINE ROW=$ROW CHIP=$CHIP DEPARTURES=$DEPARTURES WALL_CAP_S=$WALL_CAP_S GW=$GW GH=$GH T_START=$T_START DISP=$DISP OUT=$OUT DGF_PID=$(cat "$OUT/dgf.pid") python3 - <<'PY'
import os, sys, time, struct, subprocess, math, threading

TS = float(os.environ.get("ORIG_TS", "2.0"))
DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; PID = int(os.environ["DGF_PID"])
GW = int(os.environ["GW"]); GH = int(os.environ["GH"])
DEPS = int(os.environ["DEPARTURES"]); GOJ_N = DEPS; GOJ_DELAY = float(os.environ.get("GOJ_DELAY", "8")); GOJ_JUDGED = os.environ.get("GOJ_JUDGED", "0") == "1"; GOJ_MIN_RD = float(os.environ.get("GOJ_LIFE_ONLY_AFTER_M", "0")); GOJ_AT_START = os.environ.get("GOJ_AT_START", "0") == "1"; LIFE_MIN = int(os.environ.get("LIFE_MIN", "40")); LIFE_TOP = int(os.environ.get("LIFE_TOP", "90")); CAP = float(os.environ["WALL_CAP_S"]); T_START = float(os.environ["T_START"])
SHOT_EVERY = float(os.environ.get("SHOT_EVERY", "1.5"))
ADDR = {"gc": (0x6d74cc, "I"), "mmm": (0x6d74d4, "i"), "sMode": (0x6d7978, "i"), "secs": (0x6d360c, "i"), "tcnt": (0x6f03e0, "i"), "tmode": (0x6f03e8, "i"),
        "sched": (0x6d3610, "i"), "sSave": (0x6d796c, "i"), "stn": (0x6ec144, "i"), "dia": (0x6d4890, "i"), "diaFade": (0x6d4894, "i"),
        "speed": (0x6d2470, "f"), "notch": (0x6d1a44, "I"), "brake": (0x6d1a3c, "I"), "runDist": (0x6f0454, "f"), "distStop": (0x6ec1c4, "f"),
        "lim": (0x6d2e2c, "f"), "atc": (0x6d2e48, "f"), "limn": (0x6d2e3c, "f"),
        "life": (0x6d3300, "i"), "score": (0x6d3304, "i"), "w3308": (0x6d3308, "i"), "w330c": (0x6d330c, "i"), "retr": (0x6d3310, "i"), "w3314": (0x6d3314, "i"),
        "st24": (0x6ec160, "i"), "st28": (0x6ec164, "i"), "rrid": (0x6f0434, "i"), "rrd": (0x6f0438, "f"),
        "tkn": (0x6d2e70, "i"), "tk0": (0x6d1640, "i"), "tk1": (0x6d16b4, "i"), "tk2": (0x6d1728, "i")}   # _TaikouList count, the three _riltrain slots' runState (+0x28 of 0x6d1618 + 0x74 k; orig_taikou_probe.sh)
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
        for k in ADDR:
            out.setdefault(k, 0)
    return out

def fmt(s):
    return "gc=%x mmm=%d sMode=%d clk=%d tcnt=%d tmode=%d sched=%d sSave=%d stn=%d dia=%d fade=%d v=%.3f runDist=%.3f distStop=%.3f" % (
        s["gc"], s["mmm"], s["sMode"], s["secs"], s["tcnt"], s["tmode"], s["sched"], s["sSave"], s["stn"], s["dia"], s["diaFade"], s["speed"], s["runDist"], s["distStop"]) + " life=%d score=%d w08=%d w0c=%d retr=%d w14=%d st24=%d st28=%d rr=%d/%.3f tk=%d/%d,%d,%d" % (
        s["life"], s["score"], s["w3308"], s["w330c"], s["retr"], s["w3314"], s["st24"], s["st28"], s["rrid"], s["rrd"], s["tkn"], s["tk0"], s["tk1"], s["tk2"])

def alive():
    return os.path.isdir("/proc/%d" % PID)

def run_tool(args, timeout):
    """xdotool / scrot under load: a timeout is retried once, then ignored (the caller's next step re-reads the state)."""
    for _ in range(2):
        try:
            return subprocess.run(args, env=ENV, capture_output=True, text=True, timeout=timeout).stdout
        except subprocess.TimeoutExpired:
            if not os.path.isdir("/proc/%d" % PID):
                return ""
    return ""

def xdo(*args):
    return run_tool(["xdotool", *args], 20)

def key(k, hold=0.15):
    run_tool(["xdotool", "keydown", "--window", WIN, k], 15)
    time.sleep(hold * TS)
    run_tool(["xdotool", "keyup", "--window", WIN, k], 15)

def over_cap():
    return time.time() - T_START > CAP

def wait_for(pred, timeout, step=0.25):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if not alive() or over_cap():
            return False
        if pred():
            return True
        time.sleep(step)
    return False

# The HUD clock region (the diatime widget slides in to (463, 86) of the 854x480 coordinate system, two rows of 24 px, about 190 px wide): the shot is
# that region plus a margin, in screen pixels. A shot costs about 0.3 s; the state before and after it is logged so the picture ties to the registers.
sc = GW / 854.0
RX, RY, RW, RH = int(560 * sc), int(95 * sc), int(294 * sc), int(80 * sc)   # the widget: x 587..854, y 100..173 of the 854x480 frame (measured on the 1280x720 port frame: 880..1280, 150..260)
nshot = [0]
last_shot = [0.0]
def shot(tag):
    nshot[0] += 1
    s1 = state()
    png = os.path.join(OUT, "hud_%04d_%s.png" % (nshot[0], tag))
    run_tool(["scrot", "-o", "-a", "%d,%d,%d,%d" % (RX, RY, RW, RH), png], 30)
    s2 = state()
    say("SHOT %s | before: %s | after: clk=%d tcnt=%d sMode=%d tmode=%d dia=%d fade=%d" % (os.path.basename(png), fmt(s1), s2["secs"], s2["tcnt"], s2["sMode"], s2["tmode"], s2["dia"], s2["diaFade"]))
    last_shot[0] = time.time()
def shot_full(tag):
    png = os.path.join(OUT, "full_%s.png" % tag)
    run_tool(["scrot", "-o", png], 30)
    say("FULLSHOT %s %s" % (os.path.basename(png), fmt(state())))


# ---- the poller: one line per change of a clock-chain word, ~200 polls/s, own file handle, own thread ----
POLL = open(os.path.join(OUT, "poll.log"), "a")
BLOCKS = [("A", 0x6d360c, 2), ("J", 0x6ec160, 2), ("T", 0x6f03d8, 6), ("C", 0x6d74cc, 14), ("S", 0x6d7960, 10), ("D", 0x6d4890, 9), ("G", 0x6d4ba0, 1), ("N", 0x6ec144, 1), ("V", 0x6d2470, 1), ("R", 0x6f0454, 1), ("K", 0x6d3300, 6), ("P", 0x6f0434, 2), ("Q0", 0x6d1640, 1), ("Q1", 0x6d16b4, 1), ("Q2", 0x6d1728, 1)]
def poller():
    try:
        mem = open("/proc/%d/mem" % PID, "rb", buffering=0)
    except Exception as e:
        POLL.write("# poller cannot open mem: %s\n" % e); POLL.flush(); return
    last = None; n = 0
    while os.path.isdir("/proc/%d" % PID):
        w = {}
        try:
            for name, addr, cnt in BLOCKS:
                mem.seek(addr)
                raw = mem.read(4 * cnt)
                w[name] = struct.unpack("<%di" % cnt, raw)
        except Exception as e:
            time.sleep(0.05); continue
        A, Tt, C, S, D = w["A"], w["T"], w["C"], w["S"], w["D"]
        key_t = (A[0], A[1], Tt[1], Tt[2], Tt[4], C[0], C[1], C[2], S[1], S[3], S[4], S[6], S[8], w["N"][0], D[0], D[4], D[5], D[6], C[8], w["G"][0] // 16, D[1] // 8, w["K"], w["P"][0], w["Q0"], w["Q1"], w["Q2"])
        if key_t != last:
            POLL.write("%.3f secs=%d tcnt=%d tmode=%d sched=%d sSave=%d sMode=%d sCnt=%d sDoor=%d sWait=%d mmm=%d gc=%x gcbk=%x srm=%d srf=%d stn=%d "
                       "dia=%d fade=%d dirty=%d arr=%d ptr=%x spAnim=%d fMode=%d timeInit=%d v=%.3f rd=%.2f st24=%d st28=%d life=%d score=%d w08=%d w0c=%d retr=%d w14=%d rrid=%d rrd=%.3f tk=%d,%d,%d\n" % (
                time.time() - T0, A[0], Tt[2], Tt[4], A[1], S[3], S[6], S[4], S[8], S[5], C[2], C[0] & 0xffffffff, C[1] & 0xffffffff, S[1], S[0], w["N"][0],
                D[0], D[1], D[4], D[5], D[6] & 0xffffffff, w["G"][0], C[8], Tt[1], struct.unpack("<f", struct.pack("<i", w["V"][0]))[0],
                struct.unpack("<f", struct.pack("<i", w["R"][0]))[0], w["J"][0], w["J"][1], w["K"][0], w["K"][1], w["K"][2], w["K"][3], w["K"][4], w["K"][5],
                w["P"][0], struct.unpack("<f", struct.pack("<i", w["P"][1]))[0], w["Q0"][0], w["Q1"][0], w["Q2"][0]))
            n += 1
            if n % 20 == 0: POLL.flush()
            last = key_t
        time.sleep(0.004)
    POLL.flush()
threading.Thread(target=poller, daemon=True).start()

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
CREDITS = int(os.environ.get("CREDITS", "0") or 0)
def write_i32(addr, v):
    with open("/proc/%d/mem" % PID, "r+b") as f:
        f.seek(addr); f.write(struct.pack("<i", v))
def set_credits():
    if CREDITS:
        write_i32(0x6e3d88, CREDITS)      # playerdata +0x00 (tools/lane/orig_route_multi.sh): the priced rows pass the credit check; nothing is written to /var/lib/save
        say("credits %d" % CREDITS)
set_credits()
key("Return"); time.sleep(6 * TS)
key("Return"); time.sleep(5 * TS)
for _ in range(int(os.environ.get("LINE", "0"))):
    key("Right"); time.sleep(2.0 * TS)
for _ in range(int(os.environ.get("ROW", "1"))):
    key("Down"); time.sleep(1.5 * TS)
set_credits()
BUY = os.environ.get("BUY", "0") == "1"
if os.environ.get("BUY", "0") == "auto":
    with open("/proc/%d/mem" % PID, "rb") as f:
        f.seek(0x6e3d88 + 4 + 76 * int(os.environ["DIA"]) + 0x44); avail = struct.unpack("<i", f.read(4))[0]   # DGF_PlayerDiagramRecord availability_state (orig_cam_sync.sh)
    BUY = avail in (1, 2)
    say("diagram %s availability_state %d -> BUY=%s" % (os.environ["DIA"], avail, BUY))
if BUY:
    for i in range(3):
        key("Return"); time.sleep(2.5 * TS)           # buy dialog, bought, OK (opens the route select)
    time.sleep(2.5 * TS)
else:
    key("Return"); time.sleep(10 * TS)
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
    say("start check attempt %d: %s" % (attempt, fmt(state())))
    if wait_for(lambda: state().get("mmm") in (1, 2) or state().get("gc") in (260, 262, 1, 3), 20 * TS):
        ok = True
        break
if not ok:
    shot_full("fail"); say("error: the run did not reach the departure state"); sys.exit(6)
say("run reached: %s" % fmt(state()))

# ---- the drive (the station logic of orig_inplay_robust.sh), counting departures (a departure = mainMapMode 2 entered from mainMapMode 1) ----
V_CRUISE = float(os.environ.get("VCRUISE", "60")); A_SERV = float(os.environ.get("ASERV", "6")); BMAX = int(os.environ.get("BMAX", "3"))
T = 1e9    # every scheduled stop is served (AUTOSTOP): the target is never reached
served_mark = -1e9; base = 0.0; last_rd_leg = 0.0
stop_count = 0
deps = 0; starts = 0; prev_mmm = -9; pre_pause = -9; run_done = False
leg_window_until = 0.0     # shots every SHOT_EVERY s while a leg start (mainMapMode 1) and its first 25 s are on
t_end_after = None
def watch(s):
    """Departure counter + shot scheduler, called at every control step."""
    global deps, starts, prev_mmm, pre_pause, leg_window_until
    now = time.time()
    if s["mmm"] != prev_mmm:
        say("mmm %d -> %d: %s" % (prev_mmm, s["mmm"], fmt(s)))
        if s["mmm"] == 1:
            leg_window_until = now + 1e9      # shots until the leg runs
            starts += 1                       # a Start entry (mainMapMode 1): the leg starts, the Continue's re-seat included
        if s["mmm"] == 7 and prev_mmm != 7:
            pre_pause = prev_mmm              # the driver's Return keys race the departure: the leg's first live frames can be a pause (1 -> 7 -> 2, gojn_c13a / c13b)
        if s["mmm"] == 2 and (prev_mmm == 1 or (prev_mmm == 7 and pre_pause == 1)):
            deps += 1
            leg_window_until = now + 25.0
            say("DEPARTURE %d: %s" % (deps, fmt(s)))
            pass
        prev_mmm = s["mmm"]
    if now < leg_window_until and now - last_shot[0] >= SHOT_EVERY:
        shot("m%d_s%d" % (s["mmm"], s["sMode"]))


GOJ_DONE = [False]
t_dep = [None]
def do_goj():
    """Judged-continue poke (the 2026-11-03 goj recipe), then Yes, then the retry's intro keys until the resumed run is live."""
    with open("/proc/%d/mem" % PID, "r+b") as f:
        # (goj0: the judged flag stationStat+0x28 (0x6ec164) is NOT written: the game over comes before any judged stop)
        if GOJ_JUDGED:
            f.seek(0x6ec164); f.write(struct.pack("<i", 1))    # the judged flag (the 2026-11-03 goj recipe)
        f.seek(0x6d3300); f.write(struct.pack("<i", 0))        # life 0 -> gmOverCheck: GameConditionBk |= 0x204
    say("GOJN: life 0 written at the departure %d, judged flag %s: %s" % (GOJ_N, "written" if GOJ_JUDGED else "untouched", fmt(state())))
    t0g = time.time(); seen = False
    while time.time() - t0g < 150 and alive():
        with open("/proc/%d/mem" % PID, "rb") as f:
            vals = []
            for a in (0x6d745c, 0x6d744c, 0x6d742c):            # mainSt, contMde, curSt (the game-over block, orig_gameover_capture.sh)
                f.seek(a); vals.append(struct.unpack("<i", f.read(4))[0])
        if vals[0] == 2 and vals[1] == 0 and vals[2] == 0:
            seen = True
            break
        time.sleep(0.4)
    say("GOJ: prompt seen=%s: %s" % (seen, fmt(state())))
    shot_full("goj_prompt")
    key("q", 0.15)                                              # q = pure CONFIRM on Yes (menu bit 5)
    say("GOJ: Yes decided: %s" % fmt(state()))
    t1 = time.time(); resumed = False
    while time.time() - t1 < 400 and alive() and not over_cap():
        s = state(); watch(s)
        if s["gc"] in (260, 262):
            key("0"); time.sleep(0.5 * TS); key("backslash"); time.sleep(0.5 * TS)
            for _ in range(9):
                key("bracketleft", 0.12); time.sleep(0.1 * TS)
            key("5"); time.sleep(0.5 * TS)
            for _ in range(60):
                ss = state(); watch(ss)
                if ss["gc"] == 1 or not alive() or over_cap():
                    break
                key("Return"); time.sleep(0.8 * TS)
            say("GOJ: departure sequence done: %s" % fmt(state()))
        elif s["gc"] == 1 and s["mmm"] == 2 and starts >= GOJ_N + 1:
            resumed = True
            break
        else:
            time.sleep(0.25)
    say("GOJ: resumed=%s: %s" % (resumed, fmt(state())))
    GOJ_DONE[0] = True

t_drive = time.time()
while alive() and not over_cap():
    s = state()
    watch(s)
    if starts >= GOJ_N and t_dep[0] is None:
        t_dep[0] = time.time()
    if starts >= GOJ_N and not GOJ_DONE[0] and time.time() - t_dep[0] > GOJ_DELAY and ((s["gc"] == 1 and s["mmm"] == 2 and s["runDist"] >= GOJ_MIN_RD) or (GOJ_AT_START and s["mmm"] == 1 and s["sMode"] == 3 and s["gc"] == 0)):
        do_goj(); t_end_after = time.time() + 15.0
        continue
    if t_end_after is not None and time.time() > t_end_after:
        say("the requested %d departures are recorded" % deps); break
    if 0 < s["life"] < LIFE_MIN and s["mmm"] in (1, 2) and not GOJ_DONE[0]:
        # the driver's stop overruns / late penalties would end the run before the leg of the poke (a natural Game Over at the Kanda stop of Chuo 13, 2026-11-11 gojn_c13a):
        # the life cell (0x6d3300) is topped up like orig_route_multi.sh's KEEPLIFE; the one Game Over of the run is the poke below
        write_i32(0x6d3300, LIFE_TOP); say("life %d topped up to %d" % (s["life"], LIFE_TOP))
    if s["gc"] == 517:
        shot_full("gameover"); say("error: gc=517 = Game Over (life exhausted) at runDist %.1f - aborting" % s["runDist"]); sys.exit(9)
    if s["gc"] == 3:
        key("Return"); say("gc=3 (pause menu) -> Return (resume)"); time.sleep(1.0 * TS); continue
    if s["mmm"] != 2 and s["gc"] == 0:
        key("Return"); time.sleep(0.5 * TS); continue
    if s["gc"] in (260, 262):
        # the leg-start intro: the departure keys, then Return (the route-map panel's decide edge) until the run is live
        say("drive: departure state gc=%x - departure sequence: %s" % (s["gc"], fmt(s)))
        key("0"); time.sleep(0.5 * TS); key("backslash"); time.sleep(0.5 * TS)
        for _ in range(9):
            key("bracketleft", 0.12); time.sleep(0.1 * TS)
            watch(state())
        key("5"); time.sleep(0.5 * TS)
        for _ in range(60):
            ss = state(); watch(ss)
            if ss["gc"] == 1 or not alive() or over_cap():
                break
            key("Return"); time.sleep(0.8 * TS)
        say("departure sequence done: %s" % fmt(state())); continue
    if s["gc"] != 1 and s["speed"] < 0.05:
        key("Return"); say("gc=%x at standstill -> Return: %s" % (s["gc"], fmt(s))); time.sleep(1.0 * TS); continue
    v, n, b, rd_leg = s["speed"], s["notch"], s["brake"], s["runDist"]
    if rd_leg < last_rd_leg - 100.0:
        base += last_rd_leg
        say("new leg: runDist reset (previous leg ended at %.3f); cumulative base now %.3f; distStop to next stop %.3f" % (last_rd_leg, base, s["distStop"]))
    last_rd_leg = rd_leg
    rd = base + rd_leg
    mark = rd + s["distStop"]
    stn = s["distStop"] > -1.5 and mark < T - 40.0 and abs(mark - served_mark) > 20.0
    Te = (mark - 0.2) if stn else T
    MARGIN = 0.3 if stn else 2.0; STOPTOL = 0.7 if stn else 3.0; VMIN = 3.0 if stn else 0.0
    rem = Te - rd
    caps = [x for x in (s["lim"], s["atc"], s["limn"]) if 20.0 <= x <= 140.0]
    cap = (min(caps) - 1.5) if caps else V_CRUISE
    va = min(V_CRUISE, cap, math.sqrt(2 * A_SERV * max(rem - MARGIN, 0.0)))
    if rem > STOPTOL + 0.2: va = max(va, VMIN)
    act = ""
    if rem <= STOPTOL and v > 0.2 and v <= 8.0:
        key("bracketright", 0.12); act = "B+"
    elif rem <= STOPTOL and v > 8.0:
        key("backslash"); act = "EB"
    elif b > 0 and v < va * 0.95 and rem > 6.0:
        key("bracketleft", 0.12); act = "B-"
    elif v < va - 1.0 and n < 5:
        key("5", 0.12); act = "P5"
    elif v > va + 0.6 and n > 0:
        key("0", 0.12); act = "N"
    elif v > va + 0.6 and b < (BMAX if v > 8.0 else 8):
        key("bracketright", 0.12); act = "B+"; time.sleep(1.5 * TS)
    elif v < va * 0.85 and b > 0:
        key("bracketleft", 0.12); act = "B-"
    if act:
        LOG.write("%7.1f drive %s rem=%.2f va=%.2f act=%s\n" % (time.time() - T0, fmt(s), rem, va, act)); LOG.flush()
    if v < 0.05 and rem < 1.5:
        stop_count += 1
        if stop_count > 8:
            served_mark = mark
            say("station stop reached at runDist %.3f (distStop %.3f); waiting for the result screens: %s" % (rd, s["distStop"], fmt(s)))
            shot_full("stop_%d" % int(rd))
            time.sleep(6 * TS)
            stop_count = 0
    else:
        stop_count = 0
    time.sleep(0.25 * TS)
say("end: alive=%s over_cap=%s departures=%d state=%s" % (alive(), over_cap(), deps, fmt(state())))
shot_full("end")
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
