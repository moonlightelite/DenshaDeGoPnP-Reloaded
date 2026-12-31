#!/bin/bash
# orig_gldt_2d.sh TAG MODE [LINE=0] [ROW=1]
#
# RUNS ON THE RPi5 (pipe it through tools/lane/rpi5_orig.sh: the original under the shared mutex). Records the ORIGINAL's 2D screens with the per-draw GL recorder
# (tools/gldraw_trace.c, built by tools/lane/gldt_deploy.sh TAG into ~/impl_lane/TAG/gldt.so; LANE=TAG here, default d2d) in ring mode and, at every state of
# interest, FREEZES the game (SIGSTOP by exact pid), copies the ring (the newest GLDT_KEEP presented frames: fr_N.jsonl + geo_N.bin + shot_N.ppm) to
# $OUT/snap/<name>/ and resumes it.  The frames of one snapshot are consecutive presented frames of the same screen (animation phases differ), so the port
# side can be paired by best match (tools/lane/draw_stream_diff_2d.py --best).  tools/lane/draw_stream_diff_2d.py reads the snapshots.
#
#   MODE menus : title (at rest) -> TOP -> line lists (Yamanote / Chuo / Osaka / Tokaido at rest) -> route-select page ("Normal Mode") ->
#                Museum list -> gallery -> photo ring -> Options list -> Options page 0.  Snapshot names: title top ls0 ls1 ls2 ls3 route museum gallery photo opt_list opt_page
#   MODE ingame: title -> TOP -> LINE:ROW diagram -> route select -> Start Check -> departure -> live standstill; snapshots: dep_a.. (departure intro), live_a/b
#                (standstill), motion_a/b (notch P5), pause_a/b/c (pause menu at rest + pages), over_a/b (game over screen), and the game-over Continue prompt.
#   MODE trans : the TITLE -> TOP transition at chosen ticks with the blocking frame gate (tools/lane/menu_gate_deploy.sh): stops at ticks TT_EVS (default
#                0,10,20,30,40,50,60,70,80,90,100,110,120,130,140,150,160,170,180,200,229) after the first tick of the title's decide state, the ring's newest frame
#                of each stop copied to snap/tt_<n>/ (the frame the stop's PNG shows)
#
# Environment: ORIG_TS (key hold scale, default 4: the recorder slows the game), KEEP (ring size, default 10), GAME_DIR, PORT_DIR, DISP (:97), LANE (d2d), TT_EVS.
# Output: ~/gldt2d_runs/TAG/{snap/NAME/*, shaders/, uploads.log, run.log, game.log}; fetch with
#   scp -r <user>@<lan-host-1>:gldt2d_runs/TAG <dest>   and delete it on the RPi5.
set -u
TAG=${1:-g2a}
MODE=${2:-menus}
LINE=${3:-0}
ROW=${4:-1}
[ "$ROW" -ge 1 ] || { echo "error: ROW 0 is the tutorial diagram (never used)" >&2; exit 2; }
DISP=${DISP:-:97}
LANE=${LANE:-d2d}
OUT_ROOT=${OUT_ROOT:-$HOME/gldt2d_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
GLDT_SO=${GLDT_SO:-$HOME/impl_lane/$LANE/gldt.so}
GATE_SO=${GATE_SO:-$HOME/menu_lane/menu_gate.so}
KEEP=${KEEP:-10}
OUT=$OUT_ROOT/$TAG
[ -f "$GLDT_SO" ] || { echo "error: $GLDT_SO missing (tools/lane/gldt_deploy.sh $LANE)" >&2; exit 3; }
# never touch another agent's original: wait for it to end (max 30 min), then refuse
for i in $(seq 1 180); do
    if ! pgrep -x dgf >/dev/null && [ ! -e "/tmp/.X11-unix/X${DISP#:}" ]; then break; fi
    [ $i = 1 ] && echo "waiting for a running dgf / display $DISP to go away (not touching them)" >&2
    sleep 10
done
if pgrep -x dgf >/dev/null; then echo "error: a dgf is still running (pid $(pgrep -x dgf | head -1)) - not touching it" >&2; exit 3; fi
if [ -e "/tmp/.X11-unix/X${DISP#:}" ]; then echo "error: display $DISP is in use" >&2; exit 3; fi
rm -rf "$OUT"; mkdir -p "$OUT/ring" "$OUT/snap" || exit 4
cd "$GAME_DIR" || exit 4

cleanup() {
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && { kill -CONT "$P" 2>/dev/null; kill "$P" 2>/dev/null; }
    sleep 2
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
    [ -s "$OUT/xvfb.pid" ] && X=$(cat "$OUT/xvfb.pid") && [ -d "/proc/$X" ] && kill "$X" 2>/dev/null
    rm -f "$OUT/go"
}
trap cleanup EXIT

started=0
for attempt in 1 2 3; do
    setsid Xvfb "$DISP" -screen 0 1280x720x24 -nolisten tcp > "$OUT/xvfb.log" 2>&1 < /dev/null &
    for i in $(seq 1 30); do DISPLAY=$DISP xdpyinfo >/dev/null 2>&1 && break; sleep 0.5; done
    if DISPLAY=$DISP xdpyinfo >/dev/null 2>&1; then started=1; break; fi
    sleep 3
done
[ "$started" = 1 ] || { echo "error: Xvfb $DISP did not start" >&2; exit 4; }
pgrep -f "^Xvfb $DISP " | head -1 > "$OUT/xvfb.pid"

export GLDT_OUT=$OUT/ring GLDT_KEEP=$KEEP GLDT_SHOT=1 GLDT_MINDRAWS=1
if [ "$MODE" = trans ]; then
    # the frame gate FIRST in the preload list (it wraps the recorder's swap hook: the recorder writes the frame, then the gate stops the process)
    printf 'mode block\nsync1 1\ndrain 1\nfinish 1\ntimeline 1\n' > "$OUT/plan.txt"
    export RGATE_DIR="$OUT"
    export LD_PRELOAD="$GATE_SO:$GLDT_SO"
else
    export LD_PRELOAD="$GLDT_SO"
fi
DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
unset LD_PRELOAD RGATE_DIR
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT MODE=$MODE LINE=$LINE ROW=$ROW KEEP=$KEEP DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import glob, os, shutil, signal, struct, subprocess, sys, threading, time

DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; PID = int(os.environ["DGF_PID"]); MODE = os.environ["MODE"]
LINE = int(os.environ["LINE"]); ROW = int(os.environ["ROW"]); KEEP = int(os.environ["KEEP"])
TS = float(os.environ.get("ORIG_TS", "4.0"))
ENV = dict(os.environ, DISPLAY=DISP)
RING = os.path.join(OUT, "ring")
LOGF = open(os.path.join(OUT, "run.log"), "a")
T0 = time.time()
LOCK = threading.Lock()

# game words (ELF addresses; see tools/lane/orig_submenu_capture.sh and tools/menus_b/orig_menus_capture.sh)
ADDR = {"tm": (0x6dcba8, "I"), "mgid": (0x616910, "I"), "cur": (0x6f2b1e, "h"), "sel": (0x6f2b12, "h"), "gc": (0x6d74cc, "I"), "mmm": (0x6d74d4, "i"),
        "speed": (0x6d2470, "f"), "notch": (0x6d1a44, "I"), "brake": (0x6d1a3c, "I"), "life": (0x6d3300, "i"), "selMenu": (0x6d7990, "i"),
        "menuNo": (0x6d7988, "i"), "sys": (0x6f05a8, "i"), "secs": (0x6d360c, "i"), "runDist": (0x6f0454, "f"), "mnkey": (0x6d5580, "I"),
        "ls": (0x60b580, "i"), "i_st": (0x6dce30, "i"), "subp": (0x6dcb64, "i")}

def say(msg):
    with LOCK:
        LOGF.write("%8.1f %s\n" % (time.time() - T0, msg)); LOGF.flush()
    print("%8.1f %s" % (time.time() - T0, msg)); sys.stdout.flush()

MEMFD = [None]
def memread(addr, n):
    if MEMFD[0] is None:
        MEMFD[0] = os.open("/proc/%d/mem" % PID, os.O_RDONLY)
    return os.pread(MEMFD[0], n, addr)
def state():
    out = {}
    try:
        for k, (a, t) in ADDR.items():
            out[k] = struct.unpack("<" + t, memread(a, struct.calcsize(t)))[0]
    except Exception as e:
        out["err"] = str(e)
    return out
def fmt(s):
    return " ".join("%s=%s" % (k, ("0x%x" % v) if k in ("mgid", "mnkey", "gc") and isinstance(v, int) else ("%.2f" % v if isinstance(v, float) else v)) for k, v in s.items() if k in
                    ("tm", "mgid", "cur", "sel", "gc", "mmm", "speed", "notch", "brake", "life", "selMenu", "secs", "runDist", "i_st", "ls", "sys"))
def alive():
    return os.path.isdir("/proc/%d" % PID)
def xdo(*a):
    return subprocess.run(["xdotool", *a], env=ENV, capture_output=True, text=True, timeout=10).stdout
WIN = None
t0 = time.time()
while WIN is None and time.time() - t0 < 90:
    ids = xdo("search", "--name", "Densha").split()
    if ids: WIN = ids[0]
    else: time.sleep(1)
if WIN is None:
    say("error: game window not found"); sys.exit(5)
say("window %s" % WIN)
def key(k, hold=0.15, after=0.0):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold * TS)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    if after: time.sleep(after)
def wait_for(pred, timeout, step=0.1):
    t = time.time()
    while time.time() - t < timeout:
        if not alive(): return False
        if pred(): return True
        time.sleep(step)
    return False
def wait_ticks(n, tmax=120.0):
    s0 = state().get("sys", 0); t = time.time()
    while alive() and time.time() - t < tmax and state().get("sys", 0) - s0 < n:
        time.sleep(0.01)
def settle_title():
    t = time.time()
    while time.time() - t < 240 and alive():
        if state().get("tm") == 8: break
        time.sleep(0.5)
    say("title wait: tm==%s" % state().get("tm"))
    wait_ticks(60, 60)

def freeze():
    """SIGSTOP the game (own pid) and wait until every thread reports state T (the signal reaches a thread only when it is scheduled: under load the first 0.4 s were not enough)"""
    os.kill(PID, signal.SIGSTOP)
    t = time.time()
    while time.time() - t < 20:
        states = []
        for tk in glob.glob("/proc/%d/task/*/stat" % PID):
            try: states.append(open(tk).read().rsplit(")", 1)[1].split()[0])
            except Exception: pass
        if states and all(x in ("T", "t", "Z") for x in states): return True
        time.sleep(0.05)
    return False

def snap(name, note=""):
    """freeze the game, copy the ring (complete frames only: fr_N.jsonl is written after geo_N.bin is closed), resume"""
    dst = os.path.join(OUT, "snap", name)
    os.makedirs(dst, exist_ok=True)
    n = 0
    st = ""
    try:
        okf = freeze()
        frs = sorted(glob.glob(os.path.join(RING, "fr_*.jsonl")), key=lambda p: int(os.path.basename(p)[3:-6]))
        for f in frs:
            i = os.path.basename(f)[3:-6]
            got = 0
            for pat in ("fr_%s.jsonl", "geo_%s.bin", "shot_%s.ppm"):
                p = os.path.join(RING, pat % i)
                try:
                    shutil.copy(p, dst); got += 1
                except Exception:
                    pass
            if got >= 2: n += 1
        st = fmt(state())
    finally:
        os.kill(PID, signal.SIGCONT)
    say("snap %s: %d frames %s %s" % (name, n, st, note))
    return n

def snap_last(name):
    """(gate stops) copy only the newest complete ring frame"""
    dst = os.path.join(OUT, "snap", name)
    os.makedirs(dst, exist_ok=True)
    frs = sorted(glob.glob(os.path.join(RING, "fr_*.jsonl")), key=lambda p: int(os.path.basename(p)[3:-6]))
    if not frs: return 0
    i = os.path.basename(frs[-1])[3:-6]
    for pat in ("fr_%s.jsonl", "geo_%s.bin", "shot_%s.ppm"):
        p = os.path.join(RING, pat % i)
        if os.path.exists(p): shutil.copy(p, dst)
    return int(i)

def top_to(row):
    for _ in range(20):
        cr = state().get("cur", 0)
        if cr == row: break
        key("Down" if cr < row else "Up"); time.sleep(1.6 * TS)
    time.sleep(1.5 * TS)
def go_line(line):
    """line list: Left / Right until mgid == 11 + line"""
    for _ in range(12):
        cl = state().get("mgid", 0) - 11
        if cl == line: break
        key("Right" if cl < line else "Left"); time.sleep(2.0 * TS)
    wait_for(lambda: state().get("mgid") == 11 + line, 20 * TS)
    wait_ticks(240, 120)
def go_row(row):
    for _ in range(20):
        cr = state().get("cur", 0)
        if cr == row: break
        key("Down" if cr < row else "Up"); time.sleep(1.5 * TS)
    wait_ticks(120, 60)

def menus():
    settle_title()
    snap("title")
    key("Return", 0.15)
    say("top menu: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    wait_ticks(300, 120)
    snap("top")
    key("Return", 0.15)
    say("line list: %s" % wait_for(lambda: state().get("mgid") == 11, 60))
    wait_ticks(300, 120)
    snap("ls0")
    for ln in (1, 2, 3):
        go_line(ln)
        snap("ls%d" % ln)
    go_line(LINE)
    go_row(ROW)
    key("Return", 0.15)                                   # diagram -> Normal Mode (route select)
    wait_for(lambda: state().get("ls", -1) != 0 or state().get("subp", 0) == 5, 40 * TS)
    wait_ticks(300, 120)
    snap("route")
    key("Escape", 0.15)                                   # back to the list
    wait_for(lambda: state().get("mgid") == 11 + LINE, 40 * TS)
    wait_ticks(200, 120)
    key("Escape", 0.15)                                   # list -> TOP
    say("top again: %s" % wait_for(lambda: state().get("mgid") == 0, 60 * TS))
    wait_ticks(300, 120)
    top_to(2)                                             # Museum
    key("Return", 0.15)
    say("museum list: %s" % wait_for(lambda: state().get("mgid") == 1, 60))
    wait_ticks(300, 120)
    snap("museum")
    key("Return", 0.15)                                   # Train introduction -> gallery
    wait_ticks(400, 160)
    snap("gallery")
    key("Return", 0.15)                                   # decide -> photo ring
    wait_ticks(400, 160)
    snap("photo")
    key("Escape", 0.15); wait_ticks(300, 120)
    key("Escape", 0.15); wait_ticks(300, 120)
    say("museum back: " + fmt(state()))
    key("Escape", 0.15)                                   # Museum list -> TOP
    say("top again: %s" % wait_for(lambda: state().get("mgid") == 0, 60 * TS))
    wait_ticks(300, 120)
    top_to(3)                                             # Options
    key("Return", 0.15)
    say("options list: %s" % wait_for(lambda: state().get("mgid") == 2, 60))
    wait_ticks(300, 120)
    snap("opt_list")
    key("Return", 0.15)                                   # row 0 page
    wait_ticks(300, 120)
    snap("opt_page")
    key("Escape", 0.15); wait_ticks(200, 120)

def to_start_check():
    settle_title()
    key("Return", 0.15)
    say("top menu: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    wait_ticks(240, 120)
    key("Return", 0.15)
    say("line list: %s" % wait_for(lambda: state().get("mgid") == 11, 60))
    wait_ticks(240, 120)
    go_line(LINE); go_row(ROW)
    key("Return", 0.15); wait_ticks(300, 120)             # diagram -> Normal Mode
    key("Return", 0.15); wait_ticks(420, 160)             # route select -> Start Check
    ok = False
    for attempt in range(6):
        key("0", 0.4); time.sleep(1.0 * TS)
        key("backslash", 0.4); time.sleep(1.0 * TS)
        for _ in range(9):
            key("bracketleft", 0.3); time.sleep(0.3 * TS)
        say("start check attempt %d: %s" % (attempt, fmt(state())))
        if wait_for(lambda: state().get("gc") in (260, 262, 1, 3), 20 * TS):
            ok = True; break
    say("departure state reached: %s" % ok)
    return ok

def ingame():
    ok = to_start_check()
    if not ok: return
    snap("dep_a")
    s = state()
    if s.get("gc") in (260, 262):
        key("0", 0.3); time.sleep(0.5 * TS)
        key("backslash", 0.3); time.sleep(0.5 * TS)
        for _ in range(9):
            key("bracketleft", 0.12); time.sleep(0.1 * TS)
    for i in range(80):
        if state().get("gc") in (1, 3): break
        if i in (3, 8, 14): snap("dep_%d" % i)
        key("Return", 0.15); time.sleep(1.5 * TS)
    wait_ticks(300, 120)
    say("live: %s" % fmt(state()))
    snap("live_a")
    wait_ticks(600, 160)
    snap("live_b")
    # motion: release the brake and power P5 (tools/lane/orig_physics_probe.sh keys)
    key("5", 0.5); time.sleep(4 * TS)
    snap("motion_a")
    time.sleep(8 * TS)
    snap("motion_b")
    key("0", 0.3); time.sleep(2 * TS)
    # pause menu (Return = menu key bit 11)
    key("Return", 0.15); wait_ticks(240, 120)
    snap("pause_a")
    key("Down", 0.15); wait_ticks(120, 60)
    snap("pause_b")
    key("Up", 0.15); wait_ticks(120, 60)
    key("Return", 0.15); wait_ticks(200, 120)             # resume
    snap("resumed")
    # game over: life -> 0 (gmOverCheck sets GAME_OVER + EB), as tools/menus_b/orig_menus_capture.sh do_over
    try:
        with open("/proc/%d/mem" % PID, "r+b") as f:
            f.seek(0x6d3300); f.write(struct.pack("<i", 0))
        say("life written 0: " + fmt(state()))
    except Exception as e:
        say("life write failed: %s" % e)
    for i in range(6):
        time.sleep(2.5 * TS)
        snap("over_%d" % i)
        if not alive(): return
    key("Down", 0.15); time.sleep(1.5 * TS); snap("over_down")
    key("Up", 0.15); time.sleep(1.5 * TS); snap("over_up")

# ------------------------------------------------------------------ transition ticks with the gate
GSTATE = {"seq": 0, "tok": 300}
def gplan(rules, arm=None):
    lines = ["mode block", "sync1 1", "drain 1", "finish 1", "timeline 1"]
    if arm:
        GSTATE["tok"] += 1
        lines.append("arm %s 0x%x %d" % (arm[0], arm[1], GSTATE["tok"]))
    lines += ["rule " + r for r in rules]
    tmp = os.path.join(OUT, "plan.tmp")
    with open(tmp, "w") as f: f.write("\n".join(lines) + "\n")
    os.replace(tmp, os.path.join(OUT, "plan.txt"))
def read_stop():
    try: line = open(os.path.join(OUT, "stop.cur")).read().strip()
    except Exception: return None
    d = {}
    for kv in line.split():
        if "=" in kv:
            k, v = kv.split("=", 1); d[k] = v
    return d if "seq" in d else None
STOPS = {"n": 0}
def stop_server():
    while alive():
        cur = read_stop()
        if cur and int(cur["seq"]) != GSTATE["seq"]:
            GSTATE["seq"] = int(cur["seq"])
            tag = cur.get("tag", "stop%s" % cur["seq"])
            fr = snap_last(tag)
            with LOCK:
                LOGF.write("%8.1f VSTOP %s seq=%s frame=%s ev_n=%s swapno=%s ringframe=%s\n" % (time.time() - T0, tag, cur["seq"], cur.get("frame"), cur.get("ev_n"), cur.get("swapno"), fr)); LOGF.flush()
            open(os.path.join(OUT, "go"), "w").close()
            STOPS["n"] += 1
        else:
            time.sleep(0.002)
def trans():
    threading.Thread(target=stop_server, daemon=True).start()
    evs = [int(x) for x in os.environ.get("TT_EVS", "0,10,20,30,40,50,60,70,80,90,100,110,120,130,140,150,160,170,180,200,229").split(",")]
    settle_title()
    base = STOPS["n"]
    gplan(["EV %d tt_%d" % (e, e) for e in evs], arm=("tmgr", 1))        # arm: rising edge of bit 0 of the title state 0x6dcba8 (8 -> 9)
    time.sleep(0.3)
    key("Return", 0.15)
    t = time.time()
    while STOPS["n"] < base + len(evs) and alive() and time.time() - t < 1500: time.sleep(0.05)
    say("trans: %d of %d stops" % (STOPS["n"] - base, len(evs)))

try:
    if MODE == "menus": menus()
    elif MODE == "ingame": ingame()
    elif MODE == "trans": trans()
    else: say("unknown MODE %s" % MODE)
except Exception:
    import traceback
    say("EXCEPTION %s" % traceback.format_exc())
for d in ("shaders",):
    p = os.path.join(RING, d)
    if os.path.isdir(p): shutil.copytree(p, os.path.join(OUT, d), dirs_exist_ok=True)
# the recorder dumps every uploaded texture payload (tex/<token>.bin, the original's process name is dgf): keep the ones the snapshot frames bind (tools/lane/dsd_tex.py)
try:
    import re as _re
    toks = set()
    for fr in glob.glob(os.path.join(OUT, "snap", "*", "fr_*.jsonl")):
        for ln in open(fr):
            if ln.startswith('{"k":"tex"'):
                m = _re.search(r'"tok":"([0-9a-f]+)"', ln)
                if m: toks.add(m.group(1))
    os.makedirs(os.path.join(OUT, "tex"), exist_ok=True)
    n = 0
    for t in toks:
        src = os.path.join(RING, "tex", t + ".bin")
        if os.path.exists(src) and os.path.getsize(src) <= 8 * 1024 * 1024:
            shutil.copy(src, os.path.join(OUT, "tex")); n += 1
    say("tex dumps kept: %d of %d referenced tokens" % (n, len(toks)))
except Exception as e:
    say("tex copy failed: %s" % e)
for f in ("uploads.log", "frames.log"):
    p = os.path.join(RING, f)
    if os.path.exists(p): shutil.copy(p, OUT)
say("done")
PY
RC=$?
rm -rf "$OUT/ring"
echo "done (python exit $RC); outputs in $OUT"
du -sh "$OUT" | cat
exit $RC
