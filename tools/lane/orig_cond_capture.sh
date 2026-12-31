#!/bin/bash
# orig_cond_capture.sh TAG [CAP_S=1500] [ROW=1] [DOORS=none,L,R,L]
#
# The CONDUCTOR run of the ORIGINAL (RPi5, native armhf, private Xvfb :97) from the menu, honestly, on the audit shim WITHOUT the PcmCheck stub (SHIMA_PCM unset: the shipped code, the real
# end-of-voice wait; local/research/shim_audit_2026-11-13.md), recorded tick by tick by the frame gate (tools/lane/stop_gate.c, words = cam + nat + evs + shimaudit + cond_words.h):
#   title -> top menu (Return) -> Down -> Return (the conductor line list, menu id 15) -> Down x ROW -> Return (the diagram page) -> Return (the confirm: queueLecture stamps the lecture TXM
#   gate, the purchase passes, the run starts with the REAL gameMode 2) -> the load -> the departure with the door-close lecture chain 0x70..0x87 (24 voices) -> the live conductor run.
# The ONLY poke is the credits (playerdata +0, 0x6e3d88 = 2000000: the conductor diagrams are purchase rows, 1 000 000 cr on the unmodified save; a save with the credits would behave the same);
# the block is snapshotted and restored in memory at the end, no file of the game directory is written (no autosave flush). No gameMode / CondLectureFlg / lecture-gate poke: the run
# arms mode 8 and the lecture by itself (prim_path_2026-10-29.md Pair 7, lec5).
# The gate's timeline (one row per logic frame: every word incl. gmode, staStart, lectst / lectman / lectb4 / lectpcm / lectpfrm, bgmend / lastpcm / pcmflag, the door statics) starts at the
# run setup (gameMode 2 seen) and the draws are swallowed from then on (GLDT_SKIP: no rasteriser, the game's own limiter then keeps the logic at ~60 ticks per second = the cabinet's rate,
# SYNC1=1 removes the limiter instead: one update step per drawn frame, 100+ ticks/s; a voice wait then lasts (ticks/s) x (file length) ticks).
# Door switches at the conductor stops (ConductDoorFunc 0x1e5f5c mode 0 / CheckDoorClose 0x1e619c mode 0: the menu-key bits 0x80 -> 4 and 0x20 -> 8) are pressed by the driver when the window's frame
# counter passes DOOR_AT (default 100) with the pattern DOORS (one entry per window: none / L (key c = the pad's AUX button, menu bit 0x80 -> door bit 4) / R (key space = decide, bit 0x20 -> door bit 8)); each press is logged with the logic tick (_SysCount 0x6f05a8) in keys.jsonl.
#
# The station-name QUIZ of a stop (MakeAnnouceQuestion 0x1e5b58, answered through procDispConductor's select state, __select 0x1c24c8: the arrows move the cursor, the decide bit 0x20 answers) is
# answered by the driver QUIZ_AT ticks (default 120) after the select state (dispcond 3 / 0xa) appeared, with the key list of the next QUIZ entry (env QUIZ, comma list, the keys of one entry joined
# by '+', default `Return`; `none` = no answer: the countdown CondDist expires). Every press is logged with its tick in keys.jsonl; the words of cond2_words.h log the quiz.
#   tools/lane/nat_deploy.sh c13phys_lane  (with EXTRA_WORDS=tools/lane/evs_extra_words.h,tools/lane/shimaudit_words.h,tools/lane/cond_words.h[,tools/lane/cond2_words.h])
#   tools/lane/rpi5_orig.sh <wrapper exporting NAT_LANE=$HOME/c13phys_lane PORT_DIR=$HOME/shimaudit/port> tools/lane/orig_cond_capture.sh cond1 1500 1
#   scp -r <user>@<lan-host-1>:$HOME/cond_runs/cond1 <dest>/
# Own processes only: one Xvfb (DISP, default :97) and one dgf, stopped by pid at the end. The hold must stay well under 35 minutes (CAP_S counts from the script start).
set -u
TAG=${1:-cond1}
CAP_S=${2:-1500}
ROW=${3:-1}
DOORS=${4:-none,L,R,L}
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
# a QUIET lane: the voice windows are wall-clock events, a run at 60 ticks per second needs a Pi that is not saturated by other sessions' builds. Wait (at most QUIET_WAIT s, default 300, holding the
# lock) for the 1-minute load average to fall below QUIET_MAX (default 2.5), then start anyway; the load before / after is written to load.txt and the capture's own ticks-per-second figure is in cond.log.
for i in $(seq 1 $(( ${QUIET_WAIT:-300} / 10 ))); do
    awk -v l="$(cut -d' ' -f1 /proc/loadavg)" -v m="${QUIET_MAX:-2.5}" 'BEGIN{exit !(l<m)}' && break
    sleep 10
done
echo "load at start: $(cat /proc/loadavg)" > "$OUT/load.txt"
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
export GLDT_SKIP="$OUT/gl_skip" GLDT_OUT=/dev/shm/dgf_cond_$TAG GLDT_KEEP=8 GLDT_GEO=0 GLDT_SHOT=0 GLDT_MINDRAWS=100 GLDT_TEXDUMP=0
export RANDLOG_OUT="$OUT/rand.log"
rm -rf "$GLDT_OUT" "$GLDT_SKIP"; mkdir -p "$GLDT_OUT"
rm -f "$OUT/plan.txt" "$OUT/stop.cur" "$OUT/timeline.csv" "$OUT/stamps.log"
printf 'mode stop\nsync1 0\ndrain 0\nfinish 0\ntimeline 0\n' > "$OUT/plan.txt"
DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    RGATE_DIR="$OUT" RGATE_NOAUDIO=1 env LD_PRELOAD="$CL/nat_gate.so:$CL/gldt_nat.so:$CL/rand_log.so" setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
for i in $(seq 1 90); do pgrep -x dgf > /dev/null && break; sleep 1; done
sleep 2
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"
[ -s "$OUT/dgf.pid" ] || { echo "error: dgf did not start (see $OUT/game.log)" >&2; tail -5 "$OUT/game.log" >&2; exit 4; }
# the audit shim must report the SHIPPED PcmCheck bytes (no stub): the driver refuses to run on a stubbed game
if grep -q "SHIMA_PCM=1" "$OUT/game.log" 2>/dev/null; then echo "error: PcmCheck is stubbed (SHIMA_PCM=1)" >&2; exit 5; fi

DISP=$DISP OUT=$OUT CAP_S=$CAP_S ROW=$ROW DOORS=$DOORS SYNC1=${SYNC1:-0} DOOR_AT=${DOOR_AT:-100} QUIZ=${QUIZ:-Return} QUIZ_AT=${QUIZ_AT:-120} DGF_PID=$(cat "$OUT/dgf.pid") python3 - <<'PY'
import os, sys, time, struct, subprocess, json

TS = float(os.environ.get("ORIG_TS", "3.0"))
DISP = os.environ["DISP"]; OUT = os.environ["OUT"]
CAP_S = float(os.environ["CAP_S"]); ROW = int(os.environ["ROW"])
DOORS = os.environ["DOORS"].split(","); SYNC1 = os.environ["SYNC1"] == "1"; DOOR_AT = int(os.environ["DOOR_AT"])
QUIZ = os.environ["QUIZ"].split(","); QUIZ_AT = int(os.environ["QUIZ_AT"])
PID = int(os.environ["DGF_PID"])
T0 = time.time()
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "cond.log"), "a")
KEYS = open(os.path.join(OUT, "keys.jsonl"), "a")

ADDR = {"sys": (0x6f05a8, "I"), "gc": (0x6d74cc, "I"), "mmm": (0x6d74d4, "i"), "speed": (0x6d2470, "f"), "runDist": (0x6f0454, "f"), "life": (0x6d3300, "i"),
        "gm": (0x6d32f8, "i"), "lectb4": (0x6d42b4, "I"), "lectman": (0x6d42d8, "I"), "lectGate": (0x6d42dc, "i"), "lectDisp": (0x6d42e8, "i"), "condLect": (0x6d6544, "i"),
        "staStart": (0x6d7978, "i"), "bgmend": (0x6cdac0, "i"), "lastpcm": (0x6cdafc, "H"),
        "cdmode": (0x6d73e4, "i"), "cdframe": (0x6d73e8, "i"), "doorchk": (0x6d73ec, "i"), "cdcmode": (0x6d73f0, "i"), "cdcframe": (0x6d73f8, "i"),
        "mgid": (0x616910, "I"), "cur": (0x6f2b1e, "h"), "ls": (0x60b580, "i"), "subp": (0x6dcb64, "i"),
        "mkq": (0x6d739c, "i"), "dispq": (0x6d73c8, "i"), "dispcond": (0x6d3158, "i"), "selcur": (0x6d3164, "i"), "selcnt": (0x6d3160, "i"), "autoflg": (0x6d73f4, "i"),
        "conddist": (0x6d73c4, "f"), "lectcnt": (0x6d42c0, "i")}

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
    return " ".join("%s=%s" % (k, ("0x%x" % v) if k in ("mgid", "gc", "lectman", "lectb4", "ls", "subp") and isinstance(v, int) else v) for k, v in s.items())

def poke(addr, val):
    MEM.seek(addr); MEM.write(struct.pack("<i", val)); MEM.flush()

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
    # the game must have processed the previous key before the next one goes in: on the loaded lane the menu logic ran at 1 - 40 ticks per second and a key sent into a stalled frame loop was lost or
    # consumed one step late (cond5: the route-select page stood where the loot confirm was expected). Wait for 30 more ticks since the last key (at most 90 s).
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
            say("%s: sys=%s mgid=%s gm=%s mmm=%s" % (what, rd("sys"), rd("mgid"), rd("gm"), rd("mmm")))
        time.sleep(0.3)
    return False

def set_plan(timeline, sync1=None):
    sync1 = SYNC1 if sync1 is None else sync1
    with open(os.path.join(OUT, "plan.txt.new"), "w") as f:
        f.write("mode stop\nsync1 %d\ndrain %d\nfinish 0\ntimeline %d\n" % (1 if sync1 else 0, 1 if sync1 else 0, 1 if timeline else 0))
    os.replace(os.path.join(OUT, "plan.txt.new"), os.path.join(OUT, "plan.txt"))

def settle_title():
    t0 = time.time()
    tm = -1
    while time.time() - t0 < 200 and alive():
        try:
            MEM.seek(0x6dcba8); tm = struct.unpack("<I", MEM.read(4))[0]
        except Exception:
            tm = -1
        if tm == 8:
            break
        time.sleep(0.5)
    say("title wait: tm==%d" % tm)
    time.sleep(3)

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

# ── the honest menu flow to the conductor diagram ──
# the boot of the original on the loaded lane takes 100 - 200 s and the title's own state word (0x6dcba8) never read 8 in the earlier captures (lec5: tm==0 after 240 s, the Return worked all the same): a fixed wait
time.sleep(float(os.environ.get("BOOT_WAIT", "150")))
# ONE Return and a long wait: on the loaded lane (load average 10) the title becomes interactive at about 240 s into the process and a Return pressed before is delivered late; a second Return
# (the earlier retry) then selected the first top-menu row. The menu id word 0x616910 reads 0 in the top menu.
key("Return", 0.15)
# a Return pressed before the title is interactive is lost (cond7: 280 s at 60 ticks/s with the title unmoved, a manual Return then worked): press again after 150 s, never earlier (a late-delivered first Return
# plus a second one would select the first top-menu row)
for retry in range(3):
    if wait_log(lambda: rd("mgid") == 0, 150, what="title -> top menu"):
        break
    say("the title did not take the Return: pressing it again")
    key("Return", 0.15)
else:
    say("error: top menu not reached: " + fmt(state())); sys.exit(6)
say("top menu: " + fmt(state()))
time.sleep(6)
key("Down"); time.sleep(2.5 * TS)           # top menu: 車掌乗務
key("Return", 0.15)
if not wait_log(lambda: rd("mgid") == 15, 120, what="top menu -> conductor list"):
    say("error: conductor list not reached: " + fmt(state())); sys.exit(6)
say("conductor list (mgid 15): " + fmt(state()))
for i in range(ROW):
    # a key sent into a menu that is not interactive yet is lost on a loaded lane: verify the cursor (menuwk.sel_index `cur` 0x6f2b1e) and retry
    for attempt in range(8):
        key("Down"); time.sleep(1.5 * TS)
        if wait_for(lambda: rd("cur") == i + 1, 12 * TS):
            break
    else:
        say("error: conductor list row %d not reached: %s" % (i + 1, fmt(state()))); sys.exit(6)
time.sleep(2 * TS)
if rd("cur") != ROW:
    say("error: refusing to confirm, the cursor is not on row %d: %s" % (ROW, fmt(state()))); sys.exit(6)
SAVE0 = None
MEM.seek(0x6e3d88); SAVE0 = MEM.read(0x178c)
MEM.seek(0x6e3d88); MEM.write(struct.pack("<i", 2000000)); MEM.flush()
say("credits poked 2000000 (playerdata snapshot %d bytes; restored in memory at the end)" % len(SAVE0))
loot_open = False
for k in ("Return", "q", "space", "c", "x", "z", "0", "Return"):
    key(k, 0.2); time.sleep(2.5 * TS)
    st = state()
    say("list confirm try %r: %s" % (k, fmt(st)))
    if st["ls"] in (2, 3) or (st["mgid"] not in (15, 0) and st["mgid"] != 0xffffffff):
        loot_open = True
        break
    if st["mgid"] == 0:
        key("Down"); time.sleep(1.5 * TS)
        key("Return", 0.15)
        wait_for(lambda: rd("mgid") == 15, 20 * TS)
        for i in range(ROW):
            key("Down"); time.sleep(1.5 * TS)
say("diagram page open: %s" % loot_open)
if loot_open:
    time.sleep(2 * TS)
    for k in ("Return", "q", "space", "c", "x", "z", "0", "Return"):
        key(k, 0.2); time.sleep(2.5 * TS)
        st = state()
        say("loot confirm try %r: %s" % (k, fmt(st)))
        if st["gm"] in (2, 3):
            break
        if st["mgid"] == 0:
            say("confirm consumed (bounced to the top menu)")
            break
if not wait_for(lambda: rd("gm") in (2, 3), 60):
    say("error: the conductor run did not start: " + fmt(state())); sys.exit(7)
say("RUN SETUP (gameMode %d): %s" % (rd("gm"), fmt(state())))
SYNC_AT_DOOR = os.environ.get("SYNC_AT_DOOR", "0") == "1"
SKIP = os.environ.get("SKIP", "0") == "1"
set_plan(True, False if SYNC_AT_DOOR else None)
open(os.path.join(OUT, "gl_skip"), "w").close()       # the draws are swallowed from here: the logic runs at the limiter's 60 Hz
say("timeline on (sync1 %d), draws swallowed" % (0 if SYNC_AT_DOOR else (1 if SYNC1 else 0)))

# ── the run: log the state words on change, press the door switches ──
last = {}
last_log = 0.0
win_seen = 0
armed = {"cdoor": True, "cdclose": True}
skipping = skip_done = synced = False
tick_prev = -1
quiz_t0 = None; quiz_done = False; quiz_idx = 0
SKIPN = os.environ.get("SKIPN", "0") == "1"; skipn_id = -1; skipn_done = False; skipn_t = 0
while time.time() - T0 < CAP_S and alive():
    st = state()
    now = time.time() - T0
    ch = {k: v for k, v in st.items() if k not in ("sys", "runDist", "speed", "cdframe", "cdcframe", "conddist") and last.get(k) != v}
    if ch:
        say("sys=%s chg %s | speed=%.2f dist=%.1f cdf=%s cdcf=%s" % (st["sys"], " ".join("%s=%s" % (k, v) for k, v in ch.items()), st["speed"], st["runDist"], st["cdframe"], st["cdcframe"]))
        last.update(ch)
    elif now - last_log > 5.0:
        last_log = now
        say("poll: " + fmt(st))
    # SKIP=1: the player's page skip (procLecture state 2: a freeze-type record accepts the decide / cancel level after 30 display ticks, mask 0x60 of the game pad word): the decide key (space) is held for the whole chain
    if SKIP and not skipping and st["staStart"] == 8 and st["lectb4"] not in (0, -1):
        skipping = True
        t_d = rd("sys")
        subprocess.run(["xdotool", "keydown", "--window", WIN, "space"], env=ENV, capture_output=True, timeout=5)
        KEYS.write(json.dumps({"key": "space", "what": "skip hold down", "sys_down": t_d, "sys_after": rd("sys")}) + "\n"); KEYS.flush()
    if SKIP and skipping and not skip_done and st["staStart"] != 8:
        skip_done = True
        t_u = rd("sys")
        subprocess.run(["xdotool", "keyup", "--window", WIN, "space"], env=ENV, capture_output=True, timeout=5)
        KEYS.write(json.dumps({"key": "space", "what": "skip hold up", "sys_up": t_u, "sys_after": rd("sys")}) + "\n"); KEYS.flush()
    # SKIPN=1: the page skip of the lecture engine done right (local/research/pcm_list_lag_2026-11-14.md section 5): the word procLecture reads (denkeyF+0x34 & 0x60) is df_just, a ONE-TICK RISING EDGE of
    # the pad's X / Z (the shim: space / Return = KEY_X + KEY_ENTER), so ONE fresh press per page, after the page's 30-tick gate (lectDispCnt 0x6d42c0 > 0x1d), advances it; a key held from the first record
    # (SKIP=1) never skips (cond6). The chain then runs at the pace of the keys instead of the voices' wall time (the chain's own natural timeline is cond4 / cond6); the last record still waits for its voice.
    if SKIPN and st["staStart"] == 8 and st["lectb4"] not in (0, -1):
        if st["lectb4"] != skipn_id:
            skipn_id = st["lectb4"]; skipn_done = False
        elif skipn_done and st["sys"] - skipn_t > 60 and st["lectcnt"] >= 0x26:
            skipn_done = False   # the press fell between two pad polls (a slow lane): the page did not move, press again
        if not skipn_done and st["lectcnt"] >= 0x26:
            skipn_done = True
            skipn_t = rd("sys")
            key("space", 0.5)
            say("skip press for lecture record 0x%x at lectcnt %d (sys %s)" % (st["lectb4"], st["lectcnt"], rd("sys")))
    if SYNC_AT_DOOR and not synced and st["staStart"] in (9, 3) and st["lectb4"] not in (0, -1):
        synced = True
        set_plan(True, SYNC1)
        say("plan: sync1 %d from the door-close wait on (sys %s)" % (1 if SYNC1 else 0, st["sys"]))
    # the door windows: ConductDoorFunc mode 0 (cdframe counts up) / CheckDoorClose mode 0 (cdcframe counts up from the voice end); one press (or none) per window, when its frame counter passes DOOR_AT
    for nm, fr, md in (("cdoor", "cdframe", "cdmode"), ("cdclose", "cdcframe", "cdcmode")):
        if st[md] != 0 or st[fr] < DOOR_AT // 2:
            armed[nm] = True
        elif armed[nm] and st[fr] >= DOOR_AT and st["doorchk"] == 0:
            armed[nm] = False
            pat = DOORS[win_seen % len(DOORS)]
            say("%s window frame %d: pattern %s (window #%d)" % (nm, st[fr], pat, win_seen))
            win_seen += 1
            if pat in ("L", "R"):
                key("c" if pat == "L" else "space", 0.25)
                say("pressed %s: %s" % (pat, fmt(state())))
    # the station-name quiz: the select state of procDispConductor (dispcond 3 / 0xa with options while MakeQuestion is up): one QUIZ entry per appearance, pressed QUIZ_AT ticks after it appeared
    if st["dispcond"] in (3, 0xa) and st["selcnt"] > 0 and st["mkq"] == 1:
        if quiz_t0 is None:
            quiz_t0 = st["sys"]; quiz_done = False
            say("quiz select state appeared at sys %s: cursor %s options %s conddist %.1f" % (quiz_t0, st["selcur"], st["selcnt"], st["conddist"]))
        elif not quiz_done and st["sys"] - quiz_t0 >= QUIZ_AT:
            quiz_done = True
            entry = QUIZ[min(quiz_idx, len(QUIZ) - 1)]
            quiz_idx += 1
            say("quiz entry #%d: %s" % (quiz_idx, entry))
            if entry != "none":
                for kk in entry.split("+"):
                    key(kk, 0.25)
                    say("quiz pressed %s: cursor %s dispcond %s" % (kk, rd("selcur"), rd("dispcond")))
    else:
        quiz_t0 = None
    time.sleep(0.01)
say("capture end: %s" % fmt(state()))
set_plan(False)
try:
    MEM.seek(0x6e3d88); MEM.write(SAVE0); MEM.flush()
    say("playerdata restored in memory (credits / purchase reverted)")
except Exception as e:
    say("playerdata restore failed: %s" % e)
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
