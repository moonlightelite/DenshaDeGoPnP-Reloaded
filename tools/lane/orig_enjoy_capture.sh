#!/bin/bash
# orig_enjoy_capture.sh TAG [LINE=0] [ROW=1] [PLAN=default] [TRACE_ON=0]
#
# Record the ORIGINAL's ENJOY MODE (RPi5, native armhf, private Xvfb :97; never the tutorial diagram 00): on the route-select page
# ("Normal Mode / Route select", inLootMenu 0x1f7cf0 / procLootMenu 0x1f9214) the KEY_S pad bit (getMenuKey bit 0x10) toggles
# loot_states+0x18 (0x60b598, 1 = Normal Mode, 0 = Enjoy Mode); confirming with 0 makes loot_play (0x1f0bc8) take SubProc 11
# item_choice (0x1f0524) instead of GameGo: a square menu (mn_inSquareMenu(0, 0, 0)) to pick the item of slot A, then SubProc 18
# item_choice2 (0x1f02f8) for slot B (mn_inSquareMenu(1, 1, 0)), then GameGo(1) with game_status+0x358 (dia_status+0x20) = 1.
# Derived from orig_submenu_capture.sh (same poll thread / video / scrot / GL trace machinery, see there); this driver walks a PLAN.
#
#   LINE = Right presses on the line list before the Down presses (0 Yamanote, 1 Chuo, 2 Osaka, 3 Tokaido)
#   ROW  = Down presses (1 = diagram 01; 0 is the tutorial and is refused)
#   PLAN = comma separated steps (the default plan below explores the item screens and the first seconds of the run):
#            <KeyName>        xdotool key (Return, Escape, Down, Up, Left, Right, s, c, ...), 0.15 s hold, then 1.5 s settle
#            w<sec>           wait <sec> seconds (scaled by ORIG_TS, default 2)
#            shot:<name>      PNG + state line
#            burst:<n>:<name> n PNGs back to back (the open animations)
#            dump:<name>      memory dump of the loot / game_status / item words (DUMP lines of poll.log)
#            until:<k>=<v>:<sec> wait until the polled word k equals v (sec scaled), logs the result
#            trace:<name>:<sec>  armed GL trace window
#            live:<sec>       wait for the run to go live (gameCondition 1 / 3) for at most sec
#          e.g. PLAN='s,shot:enjoy,Return,until:subp=11:30,burst:6:ic_open,w2,shot:ic0,Down,shot:ic1'
#
#   tools/lane/rpi5_orig.sh tools/lane/orig_enjoy_capture.sh en1 0 1 default
#   scp -r <user>@<lan-host-1>:$HOME/enjoy_runs/en1 <dest>/        (delete it on the RPi5 afterwards)
# The stock shim has no X11 key for KEY_S: SHIM_SO (default ~/enjoy_lane/shim/libdgf_shim.so) is the private copy built from
# tools/lane/dgf_shim_key_s.patch (XK_s -> KEY_S -> pad bit 0x80 -> getMenuKey bit 0x10).
# Own processes only: one Xvfb (DISP, default :97), one dgf, one ffmpeg, stopped by pid at the end.
set -u
TAG=${1:-en1}
LINE=${2:-0}
ROW=${3:-1}
PLAN=${4:-default}
MODE=enjoy
CHIP=0
TARGETS=
[ "$ROW" -ge 1 ] || { echo "error: ROW 0 is the tutorial diagram (never used)" >&2; exit 2; }
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/enjoy_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
SHIM_SO=${SHIM_SO:-$HOME/enjoy_lane/shim/libdgf_shim.so}
TRACE=${TRACE_ON:-${5:-0}}
VIDEO=${VIDEO:-1}
TRACER=${TRACER:-$HOME/menus_b/glxtrace_v.so}
OUT=$OUT_ROOT/$TAG
[ -f "$SHIM_SO" ] || { echo "error: private shim $SHIM_SO missing (build from tools/lane/dgf_shim_key_s.patch)" >&2; exit 2; }

for i in $(seq 1 2400); do
    if ! pgrep -x dgf >/dev/null && [ ! -e "/tmp/.X11-unix/X${DISP#:}" ]; then break; fi
    [ $i = 1 ] && echo "waiting for a running dgf / display $DISP to go away (not touching them)" >&2
    sleep 10
done
if pgrep -x dgf >/dev/null; then echo "error: a dgf is still running (pid $(pgrep -x dgf | head -1)) - not touching it" >&2; exit 3; fi
if [ -e "/tmp/.X11-unix/X${DISP#:}" ]; then echo "error: display $DISP is in use" >&2; exit 3; fi
mkdir -p "$OUT" || exit 4
cd "$GAME_DIR" || exit 4

cleanup() {
    [ -s "$OUT/ffmpeg.pid" ] && F=$(cat "$OUT/ffmpeg.pid") && [ -d "/proc/$F" ] && kill -INT "$F" 2>/dev/null
    sleep 2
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
[ "$started" = 1 ] || { echo "error: Xvfb $DISP did not start" >&2; exit 4; }
pgrep -f "^Xvfb $DISP " | head -1 > "$OUT/xvfb.pid"

if [ "$TRACE" = 1 ] && [ -f "$TRACER" ]; then
    export LD_PRELOAD="$TRACER" GLXTRACE_OUT="$OUT/trace.txt" GLXTRACE_ARM="$OUT/arm" \
           GLXTRACE_SAMPLED=1 GLXTRACE_VERTS=1
    echo "tracer on: $TRACER (armed by $OUT/arm)"
fi
DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$SHIM_SO STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
unset LD_PRELOAD
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT LINE=$LINE ROW=$ROW MODE=$MODE PLAN="$PLAN" CHIP=$CHIP TARGETS=$TARGETS TRACE=$TRACE VIDEO=$VIDEO TAIL=${TAIL:-90} DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import os, sys, time, struct, subprocess, threading

DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; PID = int(os.environ["DGF_PID"])
LINE = int(os.environ["LINE"]); ROW = int(os.environ["ROW"]); MODE = os.environ["MODE"]; CHIP = int(os.environ["CHIP"])
TARGETS = [tuple(int(v) for v in t.split(":")) for t in os.environ.get("TARGETS", "").split(",") if t]
TRACE = os.environ["TRACE"] == "1"; VIDEO = os.environ["VIDEO"] == "1"
TS = float(os.environ.get("ORIG_TS", "2.0"))   # key-hold scale: the original runs slowly under RPi5 load
# Words read from the ELF (Ghidra + Binary Ninja):
#   loot_states 0x60b580 (+4 counter 0x60b584, +8 chip max 0x60b588, +0xc chip 0x60b58c, +0x10 confirm 0x60b590 (1 ok, 2 cancel),
#   +0x14 0x60b594 credits shown, +0x18 route-info flag 0x60b598, +0x1c 0x60b59c, +0x20 0x60b5a0, +0x24 0x60b5a4 sel, +0x28 0x60b5a8 conductor,
#   +0x2c 0x60b5ac jiggle), menuinfo 0x6dca60 / 0x6dca64 / 0x6dca6c / 0x6dca70, SubProc 0x6dcb64, MENUGID 0x616910, menuwk type 0x6f2b10
#   (+0xa sel 0x6f2b1a?) -> sel/cur as in orig_menus_capture.sh, game_status (0x6d32f8) +0x338 train / +0x33c dia / +0x340 chip / +0x358 route info flag.
ADDR = {"ls": (0x60b580, "i"), "cnt": (0x60b584, "i"), "cmax": (0x60b588, "i"), "chip": (0x60b58c, "i"), "conf": (0x60b590, "i"),
        "rinfo": (0x60b598, "i"), "jig": (0x60b5ac, "i"), "mi": (0x6dca60, "i"), "mi4": (0x6dca64, "i"), "mi6c": (0x6dca6c, "i"),
        "mi70": (0x6dca70, "i"), "subp": (0x6dcb64, "i"), "mgid": (0x616910, "I"), "cur": (0x6f2b1e, "h"), "sel": (0x6f2b12, "h"),
        "gc": (0x6d74cc, "I"), "mmm": (0x6d74d4, "i"), "proc": (0x6f0408, "i"),
        "gsTrain": (0x6d3630, "i"), "gsDia": (0x6d3634, "i"), "gsChip": (0x6d3638, "i"), "gsMode": (0x6d32f8, "i"), "gsRinfo": (0x6d3650, "i"),
        "mnkey": (0x6d5580, "I")}
# the menuwk block (the original's menu work, MMenu_Main): words 0x6f2b00 .. 0x6f2b4c as w<offset>. The decide / close counters live here
# (field_28 at menuwk + 0x1c; type, state_b, sel_index, field_22 .. field_28 in the first 0x20 bytes; state_fn at +0x40).
# the game clock (current / scheduled, 0x6d360c / 0x6d3610, seconds of the day) once the run has started: the start time of a route run
ADDR["ctime"] = (0x6d360c, "i")
ADDR["stime"] = (0x6d3610, "i")
# Enjoy-mode words (symbols from nm of the ELF, Ghidra + Binary Ninja):
#   item_choice(int)::cm 0x6dcb78, item_choice2(int)::cm 0x6dcb70 (the _choicemenu* of the two square menus), item_init_flg 0x6dcb74,
#   the _choicemenu pool 0x6ce160 / 0x6ce190 (0x30 bytes: +0 state 0 off / 2 opening / 3 active / 4 closing, +4 cursor, +8 frame, +0xc latched),
#   dia_status = game_status + 0x338 = 0x6d3630: +0x20 0x6d3650 route-info flag (1 = Enjoy), +0x24 0x6d3654 item index slot A, +0x28 0x6d3658
#   its remaining count, +0x2c 0x6d365c item index slot B, +0x30 0x6d3660 its count; useItem[2] 0x6d4268, datItem 0x6d4240.. (run state).
for _k, _a in (("icm", 0x6dcb78), ("icm2", 0x6dcb70), ("iinit", 0x6dcb74), ("p0s", 0x6ce160), ("p0i", 0x6ce164), ("p0f", 0x6ce168),
               ("p0l", 0x6ce16c), ("p1s", 0x6ce190), ("p1i", 0x6ce194), ("p1f", 0x6ce198), ("p1l", 0x6ce19c),
               ("itA", 0x6d3654), ("itAn", 0x6d3658), ("itB", 0x6d365c), ("itBn", 0x6d3660), ("use0", 0x6d4268), ("use1", 0x6d426c)):
    ADDR[_k] = (_a, "I" if _k in ("icm", "icm2") else "i")
for _off in range(0x00, 0x30, 4):
    ADDR["d%02x" % _off] = (0x6d4240 + _off, "I")
# play keys: plkey 0x6d5574, plkey_just 0x6d5578 (bit 0 = item slot A from denkeyF+0x34 bit 0x80, bit 1 = slot B from bit 0x40; setPlayKey 0x1dbb14),
# isdencon 0x6d557c (the game's controller type, set to 2 by setGameKey 0x1dbcb8), padtype 0x6d5590
for _k, _a in (("plk", 0x6d5574), ("plkj", 0x6d5578), ("isden", 0x6d557c)):
    ADDR[_k] = (_a, "I")
for _off in range(0x00, 0x50, 4):
    ADDR["w%02x" % _off] = (0x6f2b00 + _off, "I")
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "poll.log"), "a")
SLOG = open(os.path.join(OUT, "shots.log"), "a")
T0 = time.time()
LOCK = threading.Lock()
def say(msg):
    with LOCK:
        SLOG.write("%8.3f %s\n" % (time.time() - T0, msg)); SLOG.flush()
    print("%8.3f %s" % (time.time() - T0, msg)); sys.stdout.flush()
def state():
    out = {}
    try:
        with open("/proc/%d/mem" % PID, "rb") as f:
            for k, (a, t) in ADDR.items():
                f.seek(a)
                out[k] = struct.unpack("<" + t, f.read(struct.calcsize(t)))[0]
    except Exception as e:
        out["err"] = str(e)
    return out
def fmt(s):
    return " ".join("%s=%s" % (k, ("0x%x" % v) if k in ("mgid", "mnkey", "gc") and isinstance(v, int) else v) for k, v in s.items())
def alive():
    return os.path.isdir("/proc/%d" % PID)
# raw memory dumps (hex words) at the loot page: loot_states + 0x30 words, loot_attach_max, loot_test, name_flg, nameen_flg, arrow_flg,
# lootrain_states, the whole _T_loot_spentry image (13 x 400 bytes), the attach blocks (loot_map 0x6de9ec .. mappoint2 0x6defe0 + 0x54)
DUMPS = [("ls", 0x60b580, 0x34), ("lootmax", 0x60b5b0, 4), ("spentry", 0x60b5b8, 13 * 400), ("loot_test", 0x6df168, 0x18),
         ("name_flg", 0x6df188, 200), ("nameen_flg", 0x6df038, 208), ("arrow_flg", 0x6defd8, 8), ("lootrain", 0x6df108, 40),
         ("attach", 0x6de9ec, 0x6df034 - 0x6de9ec), ("shade", 0x6df148, 0x20), ("alpha_dis", 0x6de9e8, 4), ("srcctr", 0x6df264, 4),
         # Enjoy: game_status 0x6d32f8 .. +0x380 (the dia_status block 0x6d3630 with the flag and the item slots), the item run state,
         # both _choicemenu objects and the squmenu sprite table (0x6e14a0, 2 x 0x70) with its pointer slots
         ("gstat", 0x6d3630, 0x50), ("itemrun", 0x6d4240, 0x40), ("choicepool", 0x6ce160, 0x60), ("squmenu", 0x6e1480, 0x120),
         ("gameitem", 0x6d4a60, 0x62c)]
def dump_mem(tag):
    try:
        with open("/proc/%d/mem" % PID, "rb") as f:
            for name, a, n in DUMPS:
                f.seek(a); b = f.read(n)
                with LOCK:
                    LOG.write("%9.3f DUMP %s %s %x %s\n" % (time.time(), tag, name, a, b.hex())); LOG.flush()
    except Exception as e:
        say("dump failed: %s" % e)
def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout
POLL_STOP = [False]
def poll_thread():
    f = open("/proc/%d/mem" % PID, "rb")
    last = None
    while not POLL_STOP[0] and alive():
        try:
            cur = []
            for k, (a, t) in ADDR.items():
                f.seek(a); cur.append(struct.unpack("<" + t, f.read(struct.calcsize(t)))[0])
            cur = tuple(cur)
        except Exception:
            time.sleep(0.01); continue
        if cur != last:
            last = cur
            with LOCK:
                LOG.write("%9.3f POLL %s\n" % (time.time(), " ".join("%s=%s" % (k, v) for k, v in zip(ADDR, cur)))); LOG.flush()
        time.sleep(0.002)
WIN = None
def key(k, hold=0.15, after=0.0):
    t = time.time()
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold * TS)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    with LOCK:
        LOG.write("%9.3f KEY %s down=%.3f up=%.3f\n" % (time.time(), k, t, time.time())); LOG.flush()
    if after:
        time.sleep(after)
def shot(name, trace_s=0.0):
    pos = ""
    if TRACE and trace_s > 0:
        tf = os.path.join(OUT, "trace.txt")
        n0 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
        open(os.path.join(OUT, "arm"), "w").close()
        time.sleep(trace_s)
        try:
            os.remove(os.path.join(OUT, "arm"))
        except OSError:
            pass
        time.sleep(0.3)
        n1 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
        with open(os.path.join(OUT, "windows.txt"), "a") as w:
            w.write("%s %d %d\n" % (name, n0, n1))
        pos = " trace=%d-%d" % (n0, n1)
    png = os.path.join(OUT, name + ".png")
    ta = time.time()
    subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=30)
    with LOCK:
        LOG.write("%9.3f SHOT %s t0=%.3f t1=%.3f\n" % (time.time(), name, ta, time.time())); LOG.flush()
    say("shot %s %s%s" % (name, fmt(state()), pos))
def wait_for(pred, timeout, step=0.1):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if not alive():
            return False
        if pred():
            return True
        time.sleep(step)
    return False
def arm_for(name, secs):
    """a GL trace window without a scrot (the call returns after the window)"""
    if not TRACE:
        time.sleep(secs); return
    tf = os.path.join(OUT, "trace.txt")
    n0 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
    open(os.path.join(OUT, "arm"), "w").close()
    time.sleep(secs)
    try:
        os.remove(os.path.join(OUT, "arm"))
    except OSError:
        pass
    time.sleep(0.3)
    n1 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
    with open(os.path.join(OUT, "windows.txt"), "a") as w:
        w.write("%s %d %d\n" % (name, n0, n1))
    say("trace %s %d-%d" % (name, n0, n1))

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

FF = [None]
def video_start():
    if not VIDEO:
        return
    ts = time.time()
    FF[0] = subprocess.Popen(["nice", "-n", "5", "ffmpeg", "-y", "-loglevel", "error", "-f", "x11grab", "-framerate", "10", "-video_size", "1280x720",
                              "-i", DISP, "-c:v", "libx264", "-preset", "ultrafast", "-crf", "30", "-pix_fmt", "yuv420p",
                              os.path.join(OUT, "vid.mp4")], env=ENV, stdin=subprocess.DEVNULL)
    open(os.path.join(OUT, "ffmpeg.pid"), "w").write(str(FF[0].pid))
    with LOCK:
        LOG.write("%9.3f VIDEO start (launch)\n" % ts); LOG.flush()
def video_stop():
    if FF[0] is not None:
        FF[0].send_signal(2)
        try:
            FF[0].wait(timeout=20)
        except Exception:
            FF[0].kill()
        FF[0] = None
        with LOCK:
            LOG.write("%9.3f VIDEO stop\n" % time.time()); LOG.flush()

def settle_title():
    # the title manager state (0x6dcba8) is not in ADDR: read it directly (tm == 8: the push-start wait of the attract cycle)
    t = time.time()
    while time.time() - t < 200:
        with open("/proc/%d/mem" % PID, "rb") as f:
            f.seek(0x6dcba8)
            tm = struct.unpack("<I", f.read(4))[0]
        if tm == 8:
            break
        time.sleep(0.5)
    say("title wait: tm==%d" % tm)
    time.sleep(3)

def list_open():
    settle_title()
    key("Return", 0.15)
    say("top menu open: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    time.sleep(4 * TS)
    key("Return", 0.15)                               # Driver's work -> Yamanote line list (row 00)
    say("line list open: %s" % wait_for(lambda: state().get("mgid") == 11, 60))
    time.sleep(6 * TS)

def go_to(line, row):
    """line list navigation by state-checked key presses (Left/Right = the line, Up/Down = the row)"""
    for attempt in range(40):
        st = state()
        cl = st.get("mgid", 0) - 11
        cr = st.get("cur", 0)
        if cl == line and cr == row:
            break
        if cl != line:
            key("Right" if cl < line else "Left"); time.sleep(2.0 * TS)
        elif cr != row:
            key("Down" if cr < row else "Up"); time.sleep(1.5 * TS)
    ok = wait_for(lambda: state().get("mgid") == 11 + line and state().get("cur") == row, 30 * TS)
    say("go_to %d:%d -> %s" % (line, row, fmt(state())))
    assert ok, "navigation to %d:%d failed" % (line, row)
    time.sleep(2.5 * TS)

def main_path():
    list_open()
    go_to(LINE, ROW)
    shot("list_%d_%02d" % (LINE, ROW))

def open_loot(tag):
    """Return on the diagram row and record the loot page opening (state 2 -> 3)"""
    key("Return", 0.15)
    ok = wait_for(lambda: state().get("ls") in (2, 3), 30 * TS, 0.02)
    say("%s loot opened: %s" % (tag, ok))
    return ok

def loot_idle(tag):
    ok = wait_for(lambda: state().get("ls") == 3, 60 * TS, 0.02)
    say("%s loot idle: %s" % (tag, ok))
    time.sleep(1.0 * TS)
    return ok

def survey_target(line, row):
    go_to(line, row)
    tag = "t%d_%02d" % (line, row)
    shot("list_" + tag)
    if not open_loot(tag):
        say("%s: the page did not open (a dialog or a locked row?): %s" % (tag, fmt(state())))
        key("Escape"); time.sleep(3 * TS)
        return
    arm_for(tag + "_open", 2.0 * TS)
    loot_idle(tag)
    dump_mem(tag + "_c0")
    shot(tag + "_c0")
    cmax = state().get("cmax", 0)
    say("%s: chip max %s rinfo %s" % (tag, cmax, state().get("rinfo")))
    for i in range(cmax):
        key("Right"); time.sleep(1.5 * TS)
        wait_for(lambda: state().get("cnt") != 0, 10 * TS)
        time.sleep(1.5 * TS)
        dump_mem("%s_c%d" % (tag, i + 1))
        shot("%s_c%d" % (tag, i + 1))
        say("%s: chip now %s" % (tag, state().get("chip")))
    for i in range(cmax):
        key("Left"); time.sleep(1.2 * TS)
    key("Escape"); time.sleep(0.5)
    ok = wait_for(lambda: state().get("mgid") == 11 + line and state().get("ls") in (0, 5), 40 * TS)
    say("%s: back at the list: %s %s" % (tag, ok, fmt(state())))
    time.sleep(4 * TS)

def run_confirm_path():
    cmax = state().get("cmax", 0)
    for i in range(CHIP):
        key("Right"); time.sleep(1.5 * TS)
    say("confirming chip %s: %s" % (state().get("chip"), fmt(state())))
    key("Return", 0.15)
    arm_for("confirm", 2.5 * TS)
    shot("after_confirm_a")
    ok = wait_for(lambda: state().get("subp") == 13, 60 * TS, 0.05)
    say("start check (SubProc 13): %s: %s" % (ok, fmt(state())))
    time.sleep(4 * TS)
    shot("startcheck", trace_s=1.6)
    for attempt in range(6):
        key("0", 0.4); time.sleep(1.0 * TS)
        key("backslash", 0.4); time.sleep(1.0 * TS)
        shot("sc_eb_%d" % attempt)
        for _ in range(9):
            key("bracketleft", 0.3); time.sleep(0.3 * TS)
        say("start check attempt %d: %s" % (attempt, fmt(state())))
        t = time.time()
        got = False
        while time.time() - t < 20 * TS and alive():
            st = state()
            if st.get("gc") in (260, 262, 1, 3) or st.get("proc") == 2:
                got = True; break
            time.sleep(0.05)
        if got:
            break
    say("departure reached: " + fmt(state()))
    t_base = time.time()
    for d in (0.3, 1.0, 2.0, 3.5, 5.0, 8.0, 12.0):
        time.sleep(max(0.0, t_base + d - time.time()))
        shot("after_start_%04.1f" % d)
    time.sleep(float(os.environ.get("TAIL", "15")))

# -- the Enjoy plan runner ------------------------------------------------------------------------------------------------------
# default plan: toggle the page (s x3: Enjoy, Normal, Enjoy), confirm into item_choice (SubProc 11) with a burst of the open animation,
# walk the five items (Down x4, Up x4), Escape back to the page and confirm again, choose item 2 for slot A, confirm (SubProc 18
# item_choice2), choose item 3 for slot B, confirm (GameGo), then the loading / intro / first live seconds with the item keys c (slot A)
# and Escape (slot B).  Every state change is in poll.log; every step is stamped there as a KEY / SHOT / DUMP line.
DEFAULT_PLAN = ",".join([
    "dump:p0", "s", "shot:rinfo_enjoy", "dump:p1", "s", "shot:rinfo_normal", "s", "shot:rinfo_enjoy2",
    "Return", "until:subp=11:30", "burst:6:ic_open", "w1.5", "shot:ic_idle0", "dump:ic0",
    "Down", "shot:ic_dn1", "Down", "shot:ic_dn2", "Down", "shot:ic_dn3", "Down", "shot:ic_dn4", "Down", "shot:ic_dn5_wrap",
    "Up", "shot:ic_up1", "Up", "shot:ic_up2",
    "Left", "shot:ic_left", "Right", "shot:ic_right",
    "Escape", "until:subp=5:30", "w2", "shot:back_on_page", "dump:back",
    "Return", "until:subp=11:30", "w2", "shot:ic_again",
    "Down", "Down", "shot:ic_sel2", "dump:ic_sel2",
    "Return", "until:subp=18:30", "burst:6:ic2_open", "w1.5", "shot:ic2_idle0", "dump:ic2_0",
    "Down", "Down", "Down", "shot:ic2_sel3", "dump:ic2_sel3",
    "Escape", "until:subp=11:30", "w2", "shot:ic2_back_to_ic", "dump:ic2_back",
    "Return", "until:subp=18:30", "w2", "shot:ic2_again",
    "Return", "w1", "shot:after_ic2_confirm", "dump:after_ic2",
    "start", "dump:live0", "shot:live0", "w2", "shot:live1",
    "use:A", "shot:useA_1", "w4", "shot:useA_2", "dump:useA", "use:B", "shot:useB_1", "w4", "shot:useB_2", "dump:useB",
    "w30", "shot:late_30", "dump:end"])

def start_run():
    """after the last confirm: the Start Check (exam_play, SubProc 13) when the Pi presents a master controller (N + EB), the departure
    state (gc 260 / 262: N, EB, release), then Return until the run is live (gc 1; gc 3 is the pause menu)"""
    ok = wait_for(lambda: state().get("subp") == 13, 60 * TS, 0.05)
    say("start check (SubProc 13): %s: %s" % (ok, fmt(state())))
    if ok:
        time.sleep(4 * TS)
        for attempt in range(6):
            key("0", 0.4); time.sleep(1.0 * TS)
            key("backslash", 0.4); time.sleep(1.0 * TS)
            for _ in range(9):
                key("bracketleft", 0.3); time.sleep(0.3 * TS)
            say("start check attempt %d: %s" % (attempt, fmt(state())))
            if wait_for(lambda: state().get("gc") in (260, 262, 1, 3) or state().get("proc") == 2, 20 * TS, 0.05):
                break
    wait_for(lambda: state().get("gc") in (260, 262, 1, 3) or state().get("proc") == 2, 120 * TS, 0.1)
    say("departure state: " + fmt(state()))
    if state().get("gc") in (260, 262):
        key("0"); time.sleep(0.5 * TS)
        key("backslash"); time.sleep(0.5 * TS)
        for _ in range(9):
            key("bracketleft", 0.12); time.sleep(0.1 * TS)
    t = time.time()
    while time.time() - t < 150 * TS and alive():
        st = state()
        if st.get("gc") == 1:
            break
        key("Return"); time.sleep(1.5 * TS)
    say("live: " + fmt(state()))

def use_item(slot):
    """press the item key of slot A (c: ALPad 0x40 -> game 0x80 -> play key bit 0) or slot B (Escape: ALPad 0x20 -> game 0x40 -> bit 1) and
    log whether useItem[slot] / the remaining count moved (state-checked: a press that did nothing is reported, not assumed)"""
    k = "c" if slot == "A" else "Escape"
    idx = 0 if slot == "A" else 1
    before = state()
    key(k, 0.3)
    ok = wait_for(lambda: state().get("use%d" % idx) == 1 or state().get("it%sn" % slot) != before.get("it%sn" % slot), 4 * TS, 0.02)
    say("use %s (%s): moved=%s before use=%s n=%s after %s" % (slot, k, ok, before.get("use%d" % idx), before.get("it%sn" % slot), fmt(state())))

def run_plan(plan):
    steps = [p for p in plan.split(",") if p]
    for st in steps:
        if not alive():
            say("game gone before step %s" % st); return
        if st.startswith("w") and st[1:].replace(".", "", 1).isdigit():
            time.sleep(float(st[1:]) * TS); continue
        if st.startswith("shot:"):
            shot(st[5:]); continue
        if st.startswith("burst:"):
            _, n, name = st.split(":")
            for i in range(int(n)):
                shot("%s_%d" % (name, i))
            continue
        if st.startswith("dump:"):
            dump_mem(st[5:]); say("dump %s: %s" % (st[5:], fmt(state()))); continue
        if st.startswith("until:"):
            _, kv, sec = st.split(":")
            k, v = kv.split("=")
            ok = wait_for(lambda: str(state().get(k)) == v, float(sec) * TS, 0.02)
            say("until %s: %s %s" % (kv, ok, fmt(state()))); continue
        if st.startswith("trace:"):
            _, name, sec = st.split(":")
            arm_for(name, float(sec) * TS); continue
        if st == "start":
            start_run(); continue
        if st.startswith("use:"):
            use_item(st[4:]); continue
        if st.startswith("live:"):
            sec = float(st[5:])
            ok = wait_for(lambda: state().get("mmm") == 2, sec * TS, 0.1)    # mainMapMode 2 = runMapFunc (the run is live)
            say("live: %s %s" % (ok, fmt(state()))); continue
        key(st); time.sleep(1.5 * TS)
        say("key %s -> %s" % (st, fmt(state())))

try:
    if MODE == "enjoy":
        video_start()
        main_path()
        time.sleep(1.0)
        shot("pre_confirm")
        open_loot("c1")
        loot_idle("c1")
        dump_mem("c1_idle")
        shot("loot_idle")
        plan = os.environ.get("PLAN", "default")
        run_plan(DEFAULT_PLAN if plan == "default" else plan)
        time.sleep(2)
        raise SystemExit(0)
    if MODE.startswith("survey"):
        list_open()
        for (l, r) in TARGETS:
            assert r >= 1, "never the tutorial row"
            survey_target(l, r)
        if MODE == "survey+go":
            go_to(LINE, ROW)
            open_loot("go"); loot_idle("go")
            shot("go_idle")
            run_confirm_path()
        time.sleep(2)
        raise SystemExit(0)
    video_start()           # before the navigation: ffmpeg needs seconds to start on a loaded RPi5 and the decide / close frames come first
    main_path()
    time.sleep(1.0)
    shot("pre_confirm")
    open_loot("c1")
    arm_for("open", 2.0 * TS)
    loot_idle("c1")
    dump_mem("c1_idle")
    shot("loot_idle", trace_s=1.6)
    if MODE == "cancel":
        key("Escape"); time.sleep(0.5)
        say("escape: " + fmt(state()))
        wait_for(lambda: state().get("mgid") == 11 + LINE and state().get("ls") in (0, 5), 40 * TS)
        time.sleep(3 * TS)
        shot("back_to_list", trace_s=1.6)
        open_loot("c2"); loot_idle("c2"); shot("loot_idle2")
        key("Escape"); time.sleep(3 * TS); shot("back_to_list2")
    elif MODE in ("full", "keys"):
        if MODE == "keys":
            for k in ("Down", "Up", "q", "c", "space"):
                key(k); time.sleep(1.5 * TS); shot("probe_" + k); say("after %s: %s" % (k, fmt(state())))
        cmax = state().get("cmax", 0)
        say("chip max %s" % cmax)
        for i in range(cmax):
            key("Right"); time.sleep(0.4)
            arm_for("move_r%d" % (i + 1), 1.0 * TS)
            time.sleep(0.8 * TS)
            dump_mem("c1_chip%d" % (i + 1))
            shot("chip_%d" % (i + 1))
            say("chip now %s" % state().get("chip"))
        key("Right"); time.sleep(1.0 * TS); say("extra Right at the end: chip=%s" % state().get("chip"))
        for i in range(cmax + 1):
            key("Left"); time.sleep(1.2 * TS)
        say("back at chip %s" % state().get("chip"))
        shot("chip_back")
        if MODE == "keys":
            key("Escape"); time.sleep(3 * TS); shot("probe_escape")
        else:
            run_confirm_path()
    time.sleep(2)
except SystemExit:
    pass
except Exception as e:
    import traceback
    say("EXCEPTION %s" % traceback.format_exc())
finally:
    video_stop()
    POLL_STOP[0] = True
say("done")
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
