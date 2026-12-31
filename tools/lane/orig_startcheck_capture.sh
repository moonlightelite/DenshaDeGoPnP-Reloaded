#!/bin/bash
# orig_startcheck_capture.sh TAG LINE ROW CHIP PLAN
#
# Record the ORIGINAL's Start Check (exam_play 0x1efe20 -> inExamMenu 0x1f4120 / Entry_ExamMenuSprite 0x1f3fd8 / procExamMenu 0x1f417c)
# for the controller types the original can be made to show (RPi5, native armhf, private Xvfb :97; never the tutorial diagram 00).
#
# The shipped binary has ONE controller type: setGameKey 0x1dbcb8 stores isdencon (0x6d557c) = IsDencon(0) every frame and IsDencon
# 0x1b5cdc is the two-byte stub `movs r0, #2; bx lr` (02 20 70 47). Writing the isdencon word cannot hold (it is rewritten every frame),
# so the driver writes the immediate byte of the stub through /proc/PID/mem (`type=N`: 0x1b5cdc <- N, i.e. `movs r0, #N`); the
# next setGameKey frame stores N into isdencon and every getIsDencon() caller (loot_play 0x1f0bc8, inExamMenu 0x1f4136, procExamMenu
# 0x1f44a0 ...) sees the new type. The shared dgf file on disk is never touched. Types 1, 3 and 4 exist only through this probe.
#
# Words logged (poll thread, "POLL"/"EXAM" lines of poll.log, wall-clock stamped):
#   exam block 0x6dce10 .. 0x6dce30: count (+0x00), _TP_exam_at (+0x04), _TP_exam_sp (+0x08), Maxbrake_Exam (+0x0c), ExamState (+0x10),
#   ExamState+4 frame counter (+0x14), exproc_alpha (+0x18), exam_conflg (+0x1c); exam_attach 0x6dcd80 (+8 attach group, +0xc mover,
#   +0x10 + 4 i sprite records), _Noch 0x6d1a44, _Brake 0x6d1a3c, isdencon 0x6d557c, exp_alpha_add 0x6096b4. On every change of
#   (ExamState, frame, alpha, conflg, type, notch, brake) an EXAM line carries the attach group (0x20 bytes), the mover (0x40) and every
#   sprite record (0x50 bytes) as hex. `stops=S:F,...` makes the poll thread SIGSTOP the game when (ExamState, frame) reaches S:F,
#   scrot, dump and SIGCONT (the picture can lag the counters by a frame or two: the counters before and after are logged).
# The GL tracer (glxtrace_w.so, tools/lane/startcheck_deploy.sh) is armed by `arm=NAME` .. `disarm`; every armed eglSwapBuffers is
# preceded by a `swapwords` line with the exam counters (GLXTRACE_WORDS), so a trace frame is tied to the game counters.
#
# PLAN = space separated steps (run after the route-select page of LINE ROW is idle at chip CHIP):
#   type=N              patch IsDencon to N now (N = 1..4; 0 = the keyboard, exam_play(0) path of procExamMenu state 3)
#   tag=NAME            prefix of the stop shots armed from now on (NAME_stop_S_FF.png)
#   stops=S:F[:A],...   arm SIGSTOP shots at ExamState S, frame F (and exproc_alpha A, e.g. 0x7e: a pulse extreme); each fires once       arm=NAME / disarm      GL trace window (windows.txt: NAME n0 n1)
#   confirm             press Return on the page (loot_play -> exam_play(1)) and wait for ExamState 1/2
#   wait=S[:T]          wait until ExamState == S (T seconds x ORIG_TS, default 90)    leave=S[:T]   wait until ExamState != S
#   sleep=SEC           sleep SEC x ORIG_TS                           shot=NAME            scrot NAME.png with the counters
#   key=KEYSYM[:HOLD]   key press (0 = notch N, bracketright / bracketleft = brake +-1, backslash = EB)
#   notch0 / brake=B[:N]   drive the shim until _Noch == 0 / _Brake == B (at most N taps, default 40; logged). NOTE: releasing from B9 passes through B8,
#                       which passes a type-3 check (and B9 passes type 2): order the plan so that only the last step can pass
#   mem=HEXADDR:VALUE   write one 32-bit word (e.g. mem=6dce1c:9 lowers Maxbrake_Exam)
#   memhold=HEXADDR:VALUE[:SEC]   write the word again and again until ExamState leaves 3 (a word the game rewrites every frame, e.g. _Brake 0x6d1a3c)
#   tail=SEC            keep recording SEC x ORIG_TS after the last step
# Examples (see docs/ORIGINAL_MENU_NAVIGATION_RE.md section 11 for the runs behind the evidence):
#   tools/lane/rpi5_orig.sh tools/lane/orig_startcheck_capture.sh sc2 0 1 0 'type=2 stops=2:0,2:5,2:19,3:0,6:0,6:10 arm=open confirm wait=3 sleep=2 disarm shot=steady brake=8 sleep=2 shot=b8 arm=pass notch0 brake=9 wait=8 disarm'
#   scp -r <user>@<lan-host-1>:$HOME/startcheck_lane/runs/sc2 <dest>/        (delete it on the RPi5 afterwards)
# Own processes only: one Xvfb (DISP, default :97), one dgf, stopped by pid at the end.
set -u
TAG=${1:-sc1}
LINE=${2:-0}
ROW=${3:-1}
CHIP=${4:-0}
PLAN=${5:-}
[ "$ROW" -ge 1 ] || { echo "error: ROW 0 is the tutorial diagram (never used)" >&2; exit 2; }
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/startcheck_lane/runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
TRACE=${TRACE:-1}
TRACER=${TRACER:-$HOME/startcheck_lane/glxtrace_w.so}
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
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -CONT "$P" 2>/dev/null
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
    # the exam block, the controller words, the shim-visible type and the pulse step: one stamp per armed swap
    export LD_PRELOAD="$TRACER" GLXTRACE_OUT="$OUT/trace.txt" GLXTRACE_ARM="$OUT/arm" \
           GLXTRACE_SAMPLED=1 GLXTRACE_VERTS=1 \
           GLXTRACE_WORDS="6dce10:12,6d1a38:4,6d557c,6096b4,6e1698:2,6ce548:6"
    echo "tracer on: $TRACER (armed by $OUT/arm)"
fi
DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
unset LD_PRELOAD
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT LINE=$LINE ROW=$ROW CHIP=$CHIP PLAN=$PLAN TRACE=$TRACE DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import os, sys, time, struct, subprocess, threading, signal

DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; PID = int(os.environ["DGF_PID"])
LINE = int(os.environ["LINE"]); ROW = int(os.environ["ROW"]); CHIP = int(os.environ["CHIP"]); PLAN = os.environ["PLAN"].split()
TRACE = os.environ["TRACE"] == "1"
TS = float(os.environ.get("ORIG_TS", "2.0"))   # key-hold / wait scale: the original runs slowly under RPi5 load
ISDENCON_STUB = 0x1b5cdc                        # IsDencon(int): `movs r0, #2` (02 20), then `bx lr` (70 47)
# single words polled (change log, as in orig_submenu_capture.sh): navigation + the exam words
ADDR = {"ls": (0x60b580, "i"), "cnt": (0x60b584, "i"), "cmax": (0x60b588, "i"), "chip": (0x60b58c, "i"), "conf": (0x60b590, "i"),
        "mi": (0x6dca60, "i"), "mi4": (0x6dca64, "i"), "mi6c": (0x6dca6c, "i"), "mi70": (0x6dca70, "i"), "subp": (0x6dcb64, "i"),
        "mgid": (0x616910, "I"), "cur": (0x6f2b1e, "h"), "gc": (0x6d74cc, "I"), "proc": (0x6f0408, "i"),
        "es": (0x6dce20, "i"), "fr": (0x6dce24, "i"), "al": (0x6dce28, "i"), "cf": (0x6dce2c, "i"), "cnt6": (0x6dce10, "i"),
        "tpat": (0x6dce14, "I"), "tpsp": (0x6dce18, "I"), "maxb": (0x6dce1c, "i"), "dn": (0x6d557c, "i"), "noch": (0x6d1a44, "i"),
        "brake": (0x6d1a3c, "i"), "ea": (0x6096b4, "i"),
        # the title put (procTitPut: titput 0x6e1698, counter 0x6e169c) and the explain-message ticker (explmsg 0x6ce548 .. 0x6ce55c) of the exam screen
        "tput": (0x6e1698, "i"), "tcnt": (0x6e169c, "i"), "xm": (0x6ce548, "i"), "xm4c": (0x6ce54c, "i"), "xm50": (0x6ce550, "i"),
        "xm54": (0x6ce554, "i"), "xm58": (0x6ce558, "i"), "xm5c": (0x6ce55c, "i")}
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "poll.log"), "a")
SLOG = open(os.path.join(OUT, "shots.log"), "a")
T0 = time.time()
LOCK = threading.Lock()
MEM = os.open("/proc/%d/mem" % PID, os.O_RDWR)

def say(msg):
    with LOCK:
        SLOG.write("%8.3f %s\n" % (time.time() - T0, msg)); SLOG.flush()
    print("%8.3f %s" % (time.time() - T0, msg)); sys.stdout.flush()
def rd(a, f="i"):
    return struct.unpack("<" + f, os.pread(MEM, struct.calcsize(f), a))[0]
def wr32(a, v):
    os.pwrite(MEM, struct.pack("<i", v), a)
def state():
    out = {}
    try:
        for k, (a, t) in ADDR.items():
            out[k] = rd(a, t)
    except Exception as e:
        out["err"] = str(e)
    return out
def fmt(s):
    return " ".join("%s=%s" % (k, ("0x%x" % v) if k in ("mgid", "gc", "tpat", "tpsp") and isinstance(v, int) else v) for k, v in s.items())
def alive():
    return os.path.isdir("/proc/%d" % PID)
def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout

# ---- the poll thread: change log + the EXAM lines (attach group, mover, sprite records) + SIGSTOP shots
POLL_STOP = [False]
STOPS = []          # [state, frame, fired, prefix, exproc_alpha or None]
TAGP = [""]         # prefix of the stop shots armed from now on (plan step tag=NAME)
STOPLOCK = threading.Lock()
def scrot(png):
    subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=30)
def poll_thread():
    last = None
    last_exam = None
    while not POLL_STOP[0] and alive():
        try:
            cur = []
            for k, (a, t) in ADDR.items():
                cur.append(rd(a, t))
            cur = tuple(cur)
            s = dict(zip(ADDR, cur))
            now = time.time()
            if cur != last:
                last = cur
                with LOCK:
                    LOG.write("%9.3f POLL %s\n" % (now, " ".join("%s=%s" % (k, v) for k, v in s.items()))); LOG.flush()
            key = (s["es"], s["fr"], s["al"], s["cf"], s["dn"], s["noch"], s["brake"], s["cnt6"])
            if s["es"] != 0 and key != last_exam:
                last_exam = key
                blk = os.pread(MEM, 0x34, 0x6dcd80 + 0x00)       # attach slot pointers 0x6dcd80 .. 0x6dcdb4
                words = struct.unpack("<13I", blk)
                att, mov, sprs = words[2], words[3], words[4:10]
                parts = []
                if att:
                    parts.append("AT " + os.pread(MEM, 0x20, att).hex())
                if mov:
                    parts.append("MV " + os.pread(MEM, 0x40, mov).hex())
                for i, p in enumerate(sprs):
                    if p and i < max(0, s["cnt6"]):
                        parts.append("S%d %08x %s" % (i, p, os.pread(MEM, 0x78, p).hex()))
                with LOCK:
                    LOG.write("%9.3f EXAM es=%d fr=%d al=%d cf=%d dn=%d noch=%d brake=%d cnt=%d ea=%d | %s\n" % (
                        now, s["es"], s["fr"], s["al"], s["cf"], s["dn"], s["noch"], s["brake"], s["cnt6"], s["ea"], " | ".join(parts)))
                    LOG.flush()
                with STOPLOCK:
                    hit = [st for st in STOPS if not st[2] and st[0] == s["es"] and st[1] == s["fr"] and (st[4] is None or st[4] == s["al"])]
                    for st in hit:
                        st[2] = True
                if hit:
                    name = "%sstop_%d_%02d%s" % (hit[0][3], s["es"], s["fr"], ("_a%02x" % s["al"]) if hit[0][4] is not None else "")
                    os.kill(PID, signal.SIGSTOP)
                    time.sleep(0.15)
                    before = state()
                    scrot(os.path.join(OUT, name + ".png"))
                    after = state()
                    os.kill(PID, signal.SIGCONT)
                    with LOCK:
                        LOG.write("%9.3f STOP %s before: %s | after: %s\n" % (time.time(), name, fmt(before), fmt(after))); LOG.flush()
                    say("stop %s es=%s fr=%s al=%s" % (name, after.get("es"), after.get("fr"), after.get("al")))
                    # the stopped process is resumed: do not re-trigger on the same key
        except Exception as e:
            time.sleep(0.01); continue
        time.sleep(0.001)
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
def shot(name):
    png = os.path.join(OUT, name + ".png")
    ta = time.time()
    scrot(png)
    with LOCK:
        LOG.write("%9.3f SHOT %s t0=%.3f t1=%.3f\n" % (time.time(), name, ta, time.time())); LOG.flush()
    say("shot %s %s" % (name, fmt(state())))
def wait_for(pred, timeout, step=0.05):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if not alive():
            return False
        if pred():
            return True
        time.sleep(step)
    return False
ARMED = [None]
def arm(name):
    tf = os.path.join(OUT, "trace.txt")
    n0 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
    ARMED[0] = (name, n0)
    open(os.path.join(OUT, "arm"), "w").close()
    say("trace %s armed at line %d" % (name, n0))
def disarm():
    if ARMED[0] is None:
        return
    try:
        os.remove(os.path.join(OUT, "arm"))
    except OSError:
        pass
    time.sleep(0.3)
    tf = os.path.join(OUT, "trace.txt")
    n1 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
    name, n0 = ARMED[0]
    with open(os.path.join(OUT, "windows.txt"), "a") as w:
        w.write("%s %d %d\n" % (name, n0, n1))
    say("trace %s %d-%d" % (name, n0, n1))
    ARMED[0] = None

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

def settle_title():
    t = time.time()
    tm = -1
    while time.time() - t < 200:
        tm = rd(0x6dcba8, "I")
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
    key("Return", 0.15)
    say("line list open: %s" % wait_for(lambda: state().get("mgid") == 11, 60))
    time.sleep(6 * TS)
def go_to(line, row):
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
def open_loot():
    key("Return", 0.15)
    ok = wait_for(lambda: state().get("ls") in (2, 3), 30 * TS, 0.02)
    say("loot opened: %s" % ok)
    ok = wait_for(lambda: state().get("ls") == 3, 60 * TS, 0.02)
    say("loot idle: %s" % ok)
    time.sleep(1.0 * TS)

def patch_type(n):
    before = os.pread(MEM, 4, ISDENCON_STUB)
    if before[1:] != b"\x20\x70\x47":
        say("WARNING: IsDencon stub bytes %s (expected NN 20 70 47)" % before.hex())
    os.pwrite(MEM, bytes([n]), ISDENCON_STUB)
    say("type=%d: IsDencon stub %s -> %s" % (n, before.hex(), os.pread(MEM, 4, ISDENCON_STUB).hex()))
    ok = wait_for(lambda: rd(0x6d557c) == n, 20 * TS, 0.02)
    say("isdencon word now %d (%s)" % (rd(0x6d557c), "ok" if ok else "NOT following"))
def drive(name, target, tries=40):
    """tap the shim until the polled word reaches the target (notch: key 0; brake: bracketright / bracketleft / backslash)"""
    a = ADDR[name][0]
    for i in range(tries):
        v = rd(a)
        if v == target:
            say("%s == %d" % (name, target)); return True
        if name == "noch":
            key("0", 0.4)
        elif target == 9:
            key("backslash", 0.4)
        elif v < target:
            key("bracketright", 0.25)
        else:
            key("bracketleft", 0.25)
        time.sleep(0.6 * TS)
    say("%s did not reach %d (now %d)" % (name, target, rd(a)))
    return False

def run_plan():
    for tok in PLAN:
        name, _, arg = tok.partition("=")
        say("plan: " + tok)
        if name == "type":
            patch_type(int(arg))
        elif name == "stops":
            with STOPLOCK:
                for p in arg.split(","):
                    q = p.split(":")
                    STOPS.append([int(q[0]), int(q[1]), False, TAGP[0] + "_" if TAGP[0] else "", int(q[2], 0) if len(q) > 2 else None])
        elif name == "tag":
            TAGP[0] = arg
        elif name == "arm":
            arm(arg)
        elif name == "disarm":
            disarm()
        elif name == "confirm":
            key("Return", 0.15)
            ok = wait_for(lambda: state().get("es") in (1, 2), 120 * TS, 0.02)
            say("exam opened: %s %s" % (ok, fmt(state())))
        elif name == "wait":
            s_, _, t_ = arg.partition(":")
            ok = wait_for(lambda: state().get("es") == int(s_), (float(t_) if t_ else 90.0) * TS, 0.02)
            say("wait es==%s: %s %s" % (s_, ok, fmt(state())))
        elif name == "leave":
            s_, _, t_ = arg.partition(":")
            ok = wait_for(lambda: state().get("es") != int(s_), (float(t_) if t_ else 60.0) * TS, 0.02)
            say("leave es==%s: %s %s" % (s_, ok, fmt(state())))
        elif name == "sleep":
            time.sleep(float(arg) * TS)
        elif name == "shot":
            shot(arg)
        elif name == "key":
            k_, _, h_ = arg.partition(":")
            key(k_, float(h_) if h_ else 0.15)
        elif name == "notch0":
            drive("noch", 0)
        elif name == "brake":
            b_, _, t_ = arg.partition(":")
            drive("brake", int(b_), int(t_) if t_ else 40)
        elif name == "mem":
            a_, v_ = arg.split(":")
            wr32(int(a_, 16), int(v_, 0))
            say("mem %s <- %s: now %d" % (a_, v_, rd(int(a_, 16))))
        elif name == "memhold":
            # write the word again and again until ExamState leaves 3 (or SEC x ORIG_TS runs out): for a word the game rewrites every frame
            # (a one-off write lands between the game's writer and procExamMenu's read only by chance)
            q_ = arg.split(":")
            a_, v_, t_ = int(q_[0], 16), int(q_[1], 0), (float(q_[2]) if len(q_) > 2 else 5.0)
            t_end, n_ = time.time() + t_ * TS, 0
            while time.time() < t_end and state().get("es") == 3:
                wr32(a_, v_); n_ += 1
                time.sleep(0.0005)
            say("memhold %x <- %d: %d writes, now %d, ExamState %s" % (a_, v_, n_, rd(a_), state().get("es")))
        elif name == "tail":
            time.sleep(float(arg) * TS)
        else:
            say("unknown plan step %s" % tok)
    disarm()

try:
    list_open()
    go_to(LINE, ROW)
    shot("list_%d_%02d" % (LINE, ROW))
    open_loot()
    for i in range(CHIP):
        key("Right"); time.sleep(1.5 * TS)
    shot("loot_idle")
    run_plan()
    time.sleep(2)
except SystemExit:
    pass
except Exception:
    import traceback
    say("EXCEPTION %s" % traceback.format_exc())
finally:
    disarm()
    POLL_STOP[0] = True
say("done: " + fmt(state()) if alive() else "done (game gone)")
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
