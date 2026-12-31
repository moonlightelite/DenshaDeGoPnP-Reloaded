#!/bin/bash
# orig_pause_capture.sh TAG [PHASES]   (a copy of orig_menus_capture.sh with the phase `pause2`)
#
# pause2 = the pause menu's GL-trace windows frame by frame (the fade-in after Return, the cursor move, the save page's yes / no page, the save
#          itself, the resume fade-out), for local/research/pause_menu_port_2026-11-05.md. Needs the menus phase before it:
#   ORIG_TS=3 tools/lane/rpi5_orig.sh tools/menus_b/orig_pause_capture.sh pz1 menus,pause2
#
# (the text below is the original header of orig_menus_capture.sh)
#
# Drive the ORIGINAL game (RPi5, native armhf, private Xvfb :97) through the menu screens of
# "menus part B" and take a scrot at every step together with the game state readouts and, when
# TRACE=1 (default), a GL command-stream trace armed only around the screens of interest.
#
# Run it through the serialising wrapper (local mutex + heavy slot), from the repo root:
#   tools/lane/rpi5_orig.sh tools/menus_b/orig_menus_capture.sh TAG menus,pause
#   scp -r <user>@<lan-host-1>:$HOME/menus_b/runs/TAG <dest>/
#
# PHASES (comma separated): menus  = title -> top menu -> line list -> normal mode -> start check
#                                    -> departure
#                           pause  = in-game pause menu (needs the menus phase), its sub pages
#                           over   = game over (life -> 0 at the departure standstill)
#                           result = pause "yes" (short replay / end map mode) and what follows
# Outputs on the RPi5 in ~/menus_b/runs/TAG/: <name>.png, shots.log, trace.txt (+ dump/, windows.txt)
#
# Own processes only: one Xvfb and one dgf, stopped by pid at the end.
set -u
TAG=${1:-mb1}
PHASES=${2:-menus,pause}
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/menus_b/runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
TRACE=${TRACE:-1}
TRACER=${TRACER:-$HOME/menus_b/glxtrace_v.so}
OUT=$OUT_ROOT/$TAG

# another agent's original may still be running (they should hold the same mutex, but be tolerant):
# wait for it to end instead of failing; never touch it.
for i in $(seq 1 180); do
    if ! pgrep -x dgf >/dev/null && [ ! -e "/tmp/.X11-unix/X${DISP#:}" ]; then break; fi
    [ $i = 1 ] && echo "waiting for a running dgf / display $DISP to go away (not touching them)" >&2
    sleep 10
done
if pgrep -x dgf >/dev/null; then echo "error: a dgf is still running (pid $(pgrep -x dgf | head -1)) - not touching it" >&2; exit 3; fi
if [ -e "/tmp/.X11-unix/X${DISP#:}" ]; then echo "error: display $DISP is in use" >&2; exit 3; fi
mkdir -p "$OUT" "$OUT/dump" || exit 4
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
[ "$started" = 1 ] || { echo "error: Xvfb $DISP did not start" >&2; exit 4; }
pgrep -f "^Xvfb $DISP " | head -1 > "$OUT/xvfb.pid"

if [ "$TRACE" = 1 ] && [ -f "$TRACER" ]; then
    export LD_PRELOAD="$TRACER" GLXTRACE_OUT="$OUT/trace.txt" GLXTRACE_ARM="$OUT/arm" \
           GLXTRACE_SAMPLED=1 GLXTRACE_VERTS=1
    echo "tracer on: $TRACER (armed by $OUT/arm)"
fi
DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
unset LD_PRELOAD
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT PHASES=$PHASES DGF_PID=$(cat "$OUT/dgf.pid") TRACE=$TRACE \
    python3 - <<'PY'
import os, sys, time, struct, subprocess

DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; PHASES = os.environ["PHASES"].split(",")
PID = int(os.environ["DGF_PID"]); TRACE = os.environ["TRACE"] == "1"
ADDR = {"gc": (0x6d74cc, "I"), "tm": (0x6dcba8, "I"), "mgid": (0x616910, "I"),
        "sel": (0x6f2b12, "h"), "cur": (0x6f2b1e, "h"), "speed": (0x6d2470, "f"), "notch": (0x6d1a44, "I"),
        "brake": (0x6d1a3c, "I"), "runDist": (0x6f0454, "f"), "distStop": (0x6ec1c4, "f"),
        "life": (0x6d3300, "i"), "menuNo": (0x6d7988, "i"), "pFunc": (0x6d798c, "i"),
        "selMenu": (0x6d7990, "i"), "fadeW": (0x6d7998, "i"), "fadeM": (0x6d799c, "i"),
        "mmm": (0x6d74d4, "i"), "goFunc": (0x6d7424, "i"), "goSel": (0x6d7430, "i"),
        "fadeWCnt": (0x6d7ab0, "i"), "fadeMCnt": (0x6d79ac, "i"), "toneMode": (0x6d7a98, "i"), "toneFrm": (0x6d7b00, "i"),
        "curFrm": (0x6d79a4, "i"), "curReg": (0x6d79a8, "i"), "selBk": (0x6d7aa8, "i"), "opt20": (0x6e182c, "i"), "dpat0": (0x6d7a80, "i")}
TS = float(os.environ.get("ORIG_TS", "3.0"))   # key-hold scale: the original runs slowly under RPi5 load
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
                out[k] = struct.unpack("<" + t, f.read(struct.calcsize(t)))[0]
    except Exception as e:
        out["err"] = str(e)
    return out

def fmt(s):
    keys = ("tm", "mgid", "sel", "cur", "gc", "mmm", "speed", "notch", "brake", "runDist", "life", "pFunc", "menuNo", "selMenu", "goFunc", "goSel",
            "fadeW", "fadeM", "fadeWCnt", "fadeMCnt", "toneMode", "toneFrm", "curFrm", "curReg", "selBk", "opt20")
    parts = []
    for k in keys:
        if k in s:
            v = s[k]
            parts.append("%s=%s" % (k, ("0x%x" % v) if k in ("mgid",) else ("%.2f" % v if isinstance(v, float) else v)))
    return " ".join(parts)

def alive():
    return os.path.isdir("/proc/%d" % PID)

def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout

def key(k, hold=0.15, after=0.0):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold * TS)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    if after:
        time.sleep(after)

def shot(name, trace_s=0.0, pre=None):
    """scrot after an optional armed trace window (trace_s seconds). pre() runs just before the scrot."""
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
    if pre is not None:
        pre()
    subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=30)
    say("shot %s %s%s" % (name, fmt(state()), pos))

def wait_for(pred, timeout, step=0.5):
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

def settle_title():
    ok = wait_for(lambda: state().get("tm") == 8, 200)
    say("title wait: tm==8 %s" % ok)
    time.sleep(3)

def do_menus():
    # The proven path of tools/lane/orig_inplay_robust.sh (title -> Top Menu -> Yamanote list -> row 01 -> Normal
    # Mode -> Start Check -> controller start check -> departure), with a screenshot (+ armed GL trace) per screen.
    settle_title()
    shot("title")
    key("Return", 0.15)
    say("top menu open: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    time.sleep(4 * TS)
    shot("top_a")
    key("Return", 0.15)                               # Driver's work -> Yamanote line list (row 00)
    say("line list open: %s" % wait_for(lambda: state().get("mgid") == 11, 60))
    for i in range(8):                               # open animation, arrows, photo
        time.sleep(0.6 * TS if i < 4 else 1.2 * TS)
        shot("ls00_%02d" % i, trace_s=(1.6 if i == 6 else 0.0))
    key("Down", 0.15)                                 # cursor 00 -> 01
    say("cursor on row 1: %s" % wait_for(lambda: state().get("cur") == 1, 30))
    time.sleep(2.5 * TS)
    shot("ls01_a")
    shot("ls01_b", trace_s=1.6)
    key("Return", 0.15)                               # diagram 01 -> Normal Mode (route select)
    for i, w in enumerate((1.0, 2.0, 3.0)):
        time.sleep(w * TS)
        shot("nm_%02d" % i, trace_s=(1.6 if i == 2 else 0.0))
    key("Return", 0.15)                               # route select -> Start Check
    time.sleep(6 * TS)
    shot("sc_a", trace_s=1.6)
    ok = False
    for attempt in range(6):
        key("0", 0.4); time.sleep(1.0 * TS)
        shot("sc_n_%d" % attempt)
        key("backslash", 0.4); time.sleep(1.0 * TS)
        shot("sc_eb_%d" % attempt, trace_s=(1.6 if attempt == 0 else 0.0))
        for _ in range(9):
            key("bracketleft", 0.3); time.sleep(0.3 * TS)
        say("start check attempt %d: %s" % (attempt, fmt(state())))
        if wait_for(lambda: state().get("gc") in (260, 262, 1, 3), 20 * TS):
            ok = True
            break
    say("departure state reached: %s" % ok)
    shot("dep_a")

def to_live():
    s = state()
    if s.get("gc") in (260, 262):
        key("0", 0.3); time.sleep(0.5 * TS)
        key("backslash", 0.3); time.sleep(0.5 * TS)
        for _ in range(9):
            key("bracketleft", 0.12); time.sleep(0.1 * TS)
    for _ in range(80):
        if state().get("gc") in (1, 3):
            break
        key("Return", 0.15); time.sleep(1.5 * TS)
    time.sleep(3 * TS)
    shot("live_a")
    say("live: %s" % (state().get("gc") in (1, 3)))

def goto_sel(target, tries=9):
    for _ in range(tries):
        cur = state().get("selMenu", 0)
        if cur == target:
            return True
        key("Down" if cur < target else "Up", 0.15); time.sleep(0.9 * TS)
    return state().get("selMenu", 0) == target

def do_pause():
    key("Return", 0.15); time.sleep(2.5 * TS)         # runMap + menu key bit 11 -> pause
    shot("pause_00", trace_s=1.6)
    for i in range(1, 6):
        key("Down", 0.15); time.sleep(1.3 * TS)
        shot("pause_%02d" % i, trace_s=(1.0 if i in (1, 5) else 0.0))
    goto_sel(3)                                       # sound page
    key("q", 0.15); time.sleep(2.0 * TS)
    shot("pause_sound", trace_s=1.6)
    key("Right", 0.15); time.sleep(1.0 * TS)
    shot("pause_sound_r")
    key("Escape", 0.15); time.sleep(2.0 * TS)
    shot("pause_back_a")
    goto_sel(4)                                       # display pattern page
    key("q", 0.15); time.sleep(2.0 * TS)
    shot("pause_disp", trace_s=1.6)
    key("Down", 0.15); time.sleep(1.0 * TS)
    shot("pause_disp_d")
    key("Escape", 0.15); time.sleep(2.0 * TS)
    shot("pause_back_b")
    goto_sel(2)                                       # yes/no page of item 2 (retry)
    key("q", 0.15); time.sleep(2.0 * TS)
    shot("pause_yn2", trace_s=1.6)
    key("Up", 0.15); time.sleep(1.0 * TS)
    shot("pause_yn2_yes")
    key("Escape", 0.15); time.sleep(2.0 * TS)
    shot("pause_back_c")
    key("Return", 0.15); time.sleep(4.0 * TS)          # bit 11 = resume
    shot("pause_resumed")

def window(name, secs, action=None, lead=0.3):
    """arm the GL trace, run `action` (a key press), keep the trace armed for `secs` seconds, disarm; log the trace line range."""
    tf = os.path.join(OUT, "trace.txt")
    n0 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
    open(os.path.join(OUT, "arm"), "w").close()
    time.sleep(lead)
    if action:
        action()
    time.sleep(secs)
    try:
        os.remove(os.path.join(OUT, "arm"))
    except OSError:
        pass
    time.sleep(0.5)
    n1 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
    with open(os.path.join(OUT, "windows.txt"), "a") as w:
        w.write("%s %d %d\n" % (name, n0, n1))
    say("window %s trace=%d-%d %s" % (name, n0, n1, fmt(state())))

def wait_pfunc(p, timeout=40):
    return wait_for(lambda: state().get("pFunc") == p, timeout * TS)

def do_pause2():
    # fade-in: the trace is armed before the pause key, so the first frames of the menu are in the window
    window("pz_in", 5.0 * TS / 2, action=lambda: key("Return", 0.15))
    say("main page live: %s" % wait_pfunc(2))
    time.sleep(1.0 * TS)
    shot("pz_main")
    window("pz_row1", 2.5 * TS / 2, action=lambda: key("Down", 0.15))     # the cursor moves from row 0 to row 1: the highlight restarts
    shot("pz_row1_after")
    goto_sel(5)                                                           # the save row
    time.sleep(1.5 * TS)
    shot("pz_row5", trace_s=1.0)
    window("pz_save_yn_in", 6.0 * TS / 2, action=lambda: key("q", 0.15))  # the rows fade out, the save question fades in
    say("save yes/no live: %s" % wait_pfunc(3))
    time.sleep(1.0 * TS)
    shot("pz_save_yn", trace_s=1.0)
    key("Up", 0.15); time.sleep(1.0 * TS)
    shot("pz_save_yn_yes", trace_s=1.0)
    # yes: the memory-card save UI (mcardFunctionMain) - the frames of the first seconds with the trace, then one shot per ~1.5 s
    window("pz_save_go", 4.0 * TS / 2, action=lambda: key("q", 0.15))
    for i in range(14):
        shot("pz_sv_%02d" % i, trace_s=(1.0 if i in (3, 8) else 0.0))
        if state().get("pFunc") == 2:
            break
        if i in (5, 9):
            key("q", 0.15); say("pressed q (an OK prompt of the save UI?)")
        time.sleep(1.2 * TS)
    say("back on the main page: %s" % wait_pfunc(2, 60))
    time.sleep(1.5 * TS)
    shot("pz_after_save")
    # resume: the fade-out of the rows, the banner and the box
    window("pz_out", 6.0 * TS / 2, action=lambda: key("Return", 0.15))
    time.sleep(2 * TS)
    shot("pz_resumed")

def do_result():
    key("Return", 0.15); time.sleep(2.5 * TS)          # pause again
    goto_sel(1)                                       # item 1 (menuNo 1: end map mode 4 = normal completion)
    key("q", 0.15); time.sleep(2.0 * TS)
    shot("pause_yn1", trace_s=1.6)
    key("Up", 0.15); time.sleep(1.0 * TS)              # Yes (the page opens on No)
    shot("pause_yn1_yes")
    key("q", 0.15); time.sleep(1.0 * TS)
    for i in range(45):
        time.sleep(2.0 * TS)
        shot("res_%02d" % i, trace_s=(1.2 if i in (2, 5, 8, 11, 14, 18, 22, 28, 34) else 0.0))
        if not alive():
            break
        if i % 3 == 2:
            key("Return", 0.15)                        # advance the result screens

def do_over():
    # game over: life -> 0 at the live standstill (gmOverCheck sets GAME_OVER + EB)
    try:
        with open("/proc/%d/mem" % PID, "r+b") as f:
            f.seek(0x6d3300); f.write(struct.pack("<i", 0))
        say("life written 0: %s" % fmt(state()))
    except Exception as e:
        say("life write failed: %s" % e)
    for i in range(16):
        time.sleep(1.5 * TS)
        shot("over_%02d" % i, trace_s=(1.2 if i in (3, 6, 10) else 0.0))
        if not alive():
            return
    key("Down", 0.15); time.sleep(1.5 * TS)
    shot("over_down", trace_s=1.2)
    key("Up", 0.15); time.sleep(1.5 * TS)
    shot("over_up")
    key("q", 0.15); time.sleep(1.0 * TS)               # Continue: retry the diagram
    for i in range(10):
        time.sleep(2.5 * TS)
        shot("cont_%02d" % i)

def gdb_title():
    # Read-only: the title manager (titleman at 0x6dcba8; the state counter is titleman+0xc = 0x6dcbb4;
    # titlemanS = +0x8, titlemanS3 = +0x10, the done flag = +0x14). gdb only examines memory, then detaches.
    try:
        out = subprocess.run(["gdb", "-p", str(PID), "-batch",
                              "-ex", "x/1wx 0x6dcba8", "-ex", "x/1wx 0x6dcbb0", "-ex", "x/1wx 0x6dcbb4",
                              "-ex", "x/1wx 0x6dcbb8", "-ex", "x/1wx 0x6dcbbc",
                              # the prompt sprite (titleman+0x30 = 0x6dcbd8) and its colour word +0x30: the alpha
                              # byte is the top byte (__tm_pushstart_wait 0x1f0f90 writes it from the counter)
                              "-ex", "x/1wx 0x6dcbd8", "-ex", "x/1wx (*(unsigned int *)0x6dcbd8)+0x30", "-ex", "detach"],
                             capture_output=True, text=True, timeout=120)
        return " | ".join(line.strip() for line in out.stdout.splitlines() if line.startswith("0x")) + " rc=%d" % out.returncode
    except Exception as e:
        return "gdb failed: %s" % e

def do_title():
    # Stage 0 of the title port: the title at tm==8 plus 3 s (the same reference as mb3/title.png), with a GL
    # trace window armed around the shot and the titleman state read by gdb just before the scrot.
    settle_title()
    shot("title", trace_s=float(os.environ.get("TITLE_TRACE_S", "1.6")),
         pre=lambda: say("title gdb at capture: %s" % gdb_title()))

try:
    if "title" in PHASES:
        do_title()
    if "menus" in PHASES:
        do_menus()
    if "pause" in PHASES or "pause2" in PHASES or "result" in PHASES or "over" in PHASES:
        to_live()
    if "pause2" in PHASES:
        do_pause2()
    if "pause" in PHASES:
        do_pause()
    if "over" in PHASES:
        do_over()
    elif "result" in PHASES:
        do_result()
except Exception as e:
    import traceback
    say("EXCEPTION %s" % traceback.format_exc())
say("done")
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
