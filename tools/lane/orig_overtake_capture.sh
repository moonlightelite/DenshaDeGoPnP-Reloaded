#!/bin/bash
# orig_overtake_capture.sh - the ORIGINAL's overtake scene (startMapFunc mode 10: CheckOverTakeDiaStation 0x1ca52c -> InitOverTake 0x1ca6ec -> OverTake 0x1ca71c:
# OverTake_Init 0x1ca3fc, OverTake_Train 0x1ca344, OverTake_FadeOut 0x1ca494, OverTake_End 0x1ca260, OverTake_End2 0x1ca280) on the RPi5, natively.
#
#   tools/lane/rpi5_orig.sh tools/lane/orig_overtake_capture.sh TAG [LINE [ROW [STOPS [SKIP_AT]]]]
#     TAG      output directory name under $HOME/inplay_runs/
#     LINE/ROW Right / Down presses of the diagram list (default 3 / 3 = Tokaido row 3 = diagram 46, whose first station (ID 5) is overtaketbl entry 7:
#              {diagram 46, station 5, 25 s} - the overtake plays at the very first departure; Chuo 13 / 17 only reach their entries (stations 19 / 26 / 23 / 19) deep in the run)
#     STOPS    comma list of OverTakeTime frame counts (0x6d43b4) at which the game is SIGSTOPped, scrotted (the X server keeps the last presented frame), its registers
#              logged and continued (default: 1,30,120,300,600,900,1200,1499; "-" for none). Values are matched while OverTakeFlg == 1 (OverTake_Train running).
#     SKIP_AT  OverTakeTime at which Return is pressed (OverTake_Train: getMenuKey(0) bit 0x20 -> OverTakeFlg = 2, fadeOutMap(-1)); the shots after it are taken at
#              every change of (OverTakeFlg, fadeOutMap mode) and every 20 frames of the fade; "-" (default) lets the 25 s run out (OverTakeFlg 4, OverTake_End2).
# Env: ORIG_TS (2.0 timing scale of the menu keys), SHOT_EVERY (frames between shots after the stops, default 0 = off).
# Outputs in $HOME/inplay_runs/TAG/: ot_NNN_<what>.png, overtake.jsonl (registers per shot: gc, startMapFunc mode / cnt / morimori_wait, OverTakeFlg, OverTakeTime,
# MaskCnt, OverTakeTblNo, the fade statics, _TaikouList live-train count with the rows' mode words), poll.log (every change of those words), drive.log.
# Own processes only (private Xvfb :97, one dgf); never touches :0 and :99.
set -u
TAG=${1:-ot}
LINE=${2:-3}
ROW=${3:-3}
STOPS=${4:-1,30,120,300,600,900,1200,1499}
SKIP_AT=${5:--}
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/inplay_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
OUT=$OUT_ROOT/$TAG

if pgrep -x dgf >/dev/null; then echo "error: a dgf is already running (pid $(pgrep -x dgf | head -1)) - not touching it" >&2; exit 3; fi
if [ -e "/tmp/.X11-unix/X${DISP#:}" ]; then echo "error: display $DISP is in use" >&2; exit 3; fi
mkdir -p "$OUT" || exit 4
cd "$GAME_DIR" || exit 4

cleanup() {
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -CONT "$P" 2>/dev/null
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

STOPS=$STOPS SKIP_AT=$SKIP_AT LINE=$LINE ROW=$ROW DISP=$DISP OUT=$OUT TAG=$TAG DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import os, sys, time, struct, subprocess, json, signal

TS = float(os.environ.get("ORIG_TS", "2.0"))
DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; TAG = os.environ["TAG"]
PID = int(os.environ["DGF_PID"])
LINE = int(os.environ["LINE"]); ROW = int(os.environ["ROW"])
STOPS = sorted(int(x) for x in os.environ["STOPS"].split(",") if x and x != "-")
SKIP_AT = -1 if os.environ["SKIP_AT"] == "-" else int(os.environ["SKIP_AT"])
SHOT_EVERY = int(os.environ.get("SHOT_EVERY", "0"))
# word addresses (BN / Ghidra symbols of the shipped ELF): gc 0x6d74cc, startMapFunc statics cnt 0x6d7970 / morimori_wait 0x6d7974 / mode 0x6d7978 /
# yurasi_cnt 0x6d797c / doorchan 0x6d7980, OverTakeFlg 0x6d4360, MaskCnt 0x6d4364, OverTakeTime 0x6d43b4, OverTakeTblNo 0x6d43bc, fadeOutMap statics mode / frame
# (names fadeOutMap(int)::mode / ::frame: located by symbol in the ELF, read below by name through the BN dump), mapFade statics, list_num 0x6d2e70, _TaikouList 0x6d2e74.
ADDR = {"gc": (0x6d74cc, "I"), "mode": (0x6d7978, "i"), "cnt": (0x6d7970, "i"), "morimori": (0x6d7974, "i"), "yurasi": (0x6d797c, "i"), "doorchan": (0x6d7980, "i"),
        "otFlg": (0x6d4360, "i"), "maskCnt": (0x6d4364, "i"), "otTime": (0x6d43b4, "i"), "otTbl": (0x6d43bc, "i"), "mapFadeMode": (0x6d74ec, "i"),
        "life": (0x6d3300, "i"), "secs": (0x6d360c, "i"), "speed": (0x6d2470, "f"), "listNum": (0x6d2e70, "i"), "taikouList": (0x6d2e74, "I")}
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "drive.log"), "w")
POLL = open(os.path.join(OUT, "poll.log"), "w")
JL = open(os.path.join(OUT, "overtake.jsonl"), "a")

def say(msg):
    LOG.write("%s %s\n" % (time.strftime("%H:%M:%S"), msg)); LOG.flush()

_FD = [None]
def state():
    if _FD[0] is None:
        _FD[0] = os.open("/proc/%d/mem" % PID, os.O_RDWR)
    out = {}
    for k, (a, t) in ADDR.items():
        out[k] = struct.unpack("<" + t, os.pread(_FD[0], 4, a))[0]
    return out

def taikou_live(st):
    """_TaikouList entries (0x1b0 bytes: +0x0c = train, +0x10 = row ptr whose +0x24 is the mode word): how many hold a train."""
    try:
        base, n = st["taikouList"], st["listNum"]
        if base < 0x10000 or not (0 <= n <= 0x60):
            return None
        live, modes = 0, []
        for i in range(n):
            e = os.pread(_FD[0], 0x14, base + i * 0x1b0)
            tr, row = struct.unpack_from("<II", e, 0xc)
            if tr:
                live += 1
                try:
                    modes.append(struct.unpack("<i", os.pread(_FD[0], 4, row + 0x24))[0])
                except Exception:
                    modes.append(None)
        return {"n": n, "live": live, "modes": modes}
    except Exception as ex:
        return {"err": repr(ex)}

def fmt(s):
    return "gc=%d mode=%d cnt=%d morimori=%d otFlg=%d otTime=%d maskCnt=%d mapFadeMode=%d life=%d secs=%d v=%.2f" % (
        s["gc"], s["mode"], s["cnt"], s["morimori"], s["otFlg"], s["otTime"], s["maskCnt"], s["mapFadeMode"], s["life"], s["secs"], s["speed"])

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
state()
say("window %s" % WIN)

# ---- menu navigation (as orig_route_multi.sh) ----
time.sleep((40) * TS)
say("title: Return")
key("Return"); time.sleep((6) * TS)
key("Return"); time.sleep((5) * TS)
for _ in range(LINE):
    key("Right"); time.sleep((1.5) * TS)
for _ in range(ROW):
    key("Down"); time.sleep((1.5) * TS)
say("line %d diagram row %02d selected: %s" % (LINE, ROW, fmt(state())))

def nav_shot(name):
    subprocess.run(["scrot", "-o", os.path.join(OUT, "nav_%s.png" % name)], env=ENV, capture_output=True, timeout=30)
def write_i32(addr, v):
    os.pwrite(_FD[0], struct.pack("<i", v), addr)
nav_shot("row")
# A diagram the fresh save keeps locked shows its price: the confirm opens 「選択しているダイヤを購入しますか？」 (tools/lane/orig_route_multi.sh BUY=1: the first Return opens the dialog,
# the second buys with the credits of the player data, the third closes OK and opens the route select). DIA = the diagram id of the row (Tokaido row 3 = 46): its
# NOTE (2026-11-10, run ymcot4): Tokaido row 3 (diagram 46) reads availability_state 2 on a fresh save and is STILL a price row (63000): BUY=auto does not buy it, export BUY=1 (the wrapper
# `{ echo "export ORIG_TS=6"; echo "export BUY=1"; cat this_script; }` through rpi5_orig.sh; ORIG_TS 6 under a loaded RPi5, a dropped key press lands on the wrong line).
# DGF_PlayerDiagramRecord (0x6e3d88 + 4 + 76 * id, +0x44 availability_state) is read first; a state other than 0 / 2 / 3... is logged, and credits are poked in any case so that a price row can be bought.
DIA = int(os.environ.get("DIA", "46"))
av = struct.unpack("<i", os.pread(_FD[0], 4, 0x6e3d88 + 4 + 76 * DIA + 0x44))[0]
credits = struct.unpack("<i", os.pread(_FD[0], 4, 0x6e3d88))[0]
say("diagram %d availability_state %d, credits %d" % (DIA, av, credits))
if os.environ.get("BUY", "auto") == "1" or (os.environ.get("BUY", "auto") == "auto" and av == 1):
    write_i32(0x6e3d88, 2000000)
    for i in range(3):
        key("Return"); time.sleep((2.5) * TS); nav_shot("buy%d" % i)
    time.sleep((2.5) * TS)
else:
    key("Return"); time.sleep((5) * TS)                     # diagram -> Normal Mode route select
nav_shot("after_return1")
key("Return"); time.sleep((6) * TS)                         # route select -> Start Check (controller)
nav_shot("after_return2")
ok = False
for attempt in range(6):
    key("0", 0.4); time.sleep((1.0) * TS)
    key("backslash", 0.4); time.sleep((1.0) * TS)
    for _ in range(9):
        key("bracketleft", 0.3); time.sleep((0.3) * TS)
    say("start check attempt %d: %s" % (attempt, fmt(state())))
    if wait_for(lambda: state()["gc"] in (260, 262, 1, 3), 20 * TS):
        ok = True
        break
s = state(); say("after start check: " + fmt(s))
if not ok:
    say("error: the run did not reach the departure state"); sys.exit(6)
# the controller to N / brake released once; NO Return from here on (a Return is the decide key: it would skip the route-map panel and the overtake scene)
key("0"); time.sleep((0.5) * TS)
key("backslash"); time.sleep((0.5) * TS)
for _ in range(9):
    key("bracketleft", 0.12); time.sleep((0.1) * TS)

ncap = 0
def shot(what, st_pre=None):
    global ncap
    png = os.path.join(OUT, "ot_%03d_%s.png" % (ncap, what))
    pre = st_pre or state()
    subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=30)
    post = state()
    rec = {"idx": ncap, "what": what, "file": os.path.basename(png), "pre": pre, "post": post, "taikou": taikou_live(post), "wall": round(time.time() - T0, 2)}
    JL.write(json.dumps(rec) + "\n"); JL.flush()
    say("SHOT %d %s: pre [%s] post [%s] taikou %s" % (ncap, what, fmt(pre), fmt(post), rec["taikou"]))
    ncap += 1

T0 = time.time()
last = None
pending = list(STOPS)
skipped = False
seen_flg = set()
last_fade = None
ot_done = False
TMO = float(os.environ.get("ORIG_OT_TMO", "900"))
while time.time() - T0 < TMO:
    if not alive():
        say("error: the game exited"); sys.exit(10)
    st = state()
    key_ = (st["gc"], st["mode"], st["otFlg"], st["mapFadeMode"])
    if key_ != last:
        POLL.write("%.3f %s\n" % (time.time() - T0, fmt(st))); POLL.flush()
        last = key_
    if st["otFlg"] in (1, 2, 3, 4):
        # first frame of every OverTakeFlg value
        if st["otFlg"] not in seen_flg:
            seen_flg.add(st["otFlg"])
            os.kill(PID, signal.SIGSTOP); time.sleep(0.3)
            shot("flg%d_first" % st["otFlg"])
            os.kill(PID, signal.SIGCONT)
            continue
    if st["otFlg"] == 1:
        if pending and st["otTime"] >= pending[0]:
            v = pending.pop(0)
            os.kill(PID, signal.SIGSTOP); time.sleep(0.3)
            shot("t%d" % v)
            os.kill(PID, signal.SIGCONT)
            continue
        if SKIP_AT >= 0 and not skipped and st["otTime"] >= SKIP_AT:
            say("pressing Return at otTime %d (the decide key)" % st["otTime"])
            key("Return", 0.25); skipped = True
            continue
    if SKIP_AT >= 0 and skipped and st["otFlg"] in (2, 3):
        fk = (st["otFlg"], st["mapFadeMode"])
        if fk != last_fade:
            last_fade = fk
            os.kill(PID, signal.SIGSTOP); time.sleep(0.3)
            shot("fade_flg%d_mode%d" % fk)
            os.kill(PID, signal.SIGCONT)
            continue
    if st["otFlg"] == 4 and st["maskCnt"] >= 0 and SHOT_EVERY > 0 and st["maskCnt"] % 2 == 0 and ("m%d" % st["maskCnt"]) not in seen_flg:
        seen_flg.add("m%d" % st["maskCnt"])
        os.kill(PID, signal.SIGSTOP); time.sleep(0.3)
        shot("end2_mask%d" % st["maskCnt"])
        os.kill(PID, signal.SIGCONT)
        continue
    if st["otFlg"] == -1 and seen_flg and not ot_done:
        ot_done = True
        os.kill(PID, signal.SIGSTOP); time.sleep(0.3)
        shot("after_end")
        os.kill(PID, signal.SIGCONT)
        say("overtake finished: " + fmt(state()))
    time.sleep(0.004)
    if ot_done and st["mode"] != 10:
        time.sleep(3 * TS / 2)
        shot("after_mode10")
        break
say("end: shots %d, seen flags %s, wall %.0f s" % (ncap, sorted(str(x) for x in seen_flg), time.time() - T0))
JL.close(); LOG.close(); POLL.close()
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
