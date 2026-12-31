#!/bin/bash
# orig_gldt_seq.sh TAG MODE [LINE=0] [ROW=1]
#
# RUNS ON THE RPi5 (pipe it through tools/lane/rpi5_orig.sh: the original under the shared mutex; tools/lane/seq_deploy.sh installs ~/seq_lane first). Records the ORIGINAL's
# in-game SEQUENCES tick by tick: the frame gate (tools/lane/stop_gate.c, seq_gate.so: the default + pause / game-over + departure-intro / camera words, `timeline 1` = one CSV row of
# every word per logic frame) stops the whole process right after the eglSwapBuffers of every requested logic frame, the per-draw GL recorder (tools/gldraw_trace.c, gldt_seq.so, armed
# by the file $OUT/gl_arm so the menus run at full speed; GLDT_GEOMAX: only 2D-sized draws keep their vertex data) has written that frame (fr_N.jsonl + geo_N.bin + shot_N.ppm) before
# the stop, and this driver copies the newest ring frame to $OUT/snap/<tag>/ and releases the gate. Keys are pressed AT stops (xdotool keydown / keyup between two stops: exact in ticks,
# not wall-clock), so the port can replay them with DGF_KEYSCRIPT. The libc rand() stream is logged per tick (rand_log.so -> rand.log, the stamp is _SysCount).
#
#   MODE intro : title -> TOP -> diagram LINE:ROW -> Normal Mode -> Start Check -> the controller keys of the start check (natural pacing) -> the DEPARTURE INTRO tick by tick:
#                  P1 the route-map panel opening / reveal, the decide key at a fixed tick, the panel closing + HUD slide-in (inGameSp at mapstart_DoorClose, every tick), the door-close wait
#                  P2 from the door chime on: the chime, the departure (mode 4), the station-start banner, the first live frames
#                then, unless PAUSE=0: P3 the PAUSE menu open (every tick) and close (every tick) at the live standstill
#                then, unless OVER=0: P4 the GAME OVER overlay (life = 0 written while STANDING: goFuncIn waits for _RunMove == 0 for 0x78 frames), P5 the Continue prompt (Down / Up / decide
#                  Yes = key q) and the first ticks of the RETRY intro
#                MOTION=1: after the live frames P6 notch P5 in motion (key 5), every tick for the first 10 ticks, then every 10 ticks (the HUD in motion)
# Environment: ORIG_TS (key hold scale, default 4), KEEP (ring size, default 4), HOLD_CAP_S (wall-clock cap of the python part, default 1750; the 2026-11-11 hold A took 2348 s with the old 2100 default plus the post-cap waits: phases still to come are skipped), PAUSE / OVER / MOTION,
#   CREDITS / BUY / DIA (priced rows: CREDITS=2000000 BUY=auto DIA=13 for Chuo 13, DIA=44 for Tokaido 44), SEQ_LANE (~/seq_lane), GAME_DIR, PORT_DIR, DISP (:97).
#   SKIP=1 (2026-11-12): GLDT_SKIP=$OUT/gl_skip for the whole hold: the recorder swallows glDrawArrays / glDrawElements / glClear of every frame that is NOT being recorded
#   (tools/gldraw_trace.c: `g_skip` is never applied to a frame that is recorded), so the natural-pacing stretches (menus, start check, door-close wait) and the ticks BETWEEN planned stops
#   of a sync1 phase run at about real time instead of one logic frame per second under software GL; the frames of the armed windows (gate `glarm`) are drawn for real.
#   GO_RANGES / PR_RANGES ("a-b:step,..."): the stop lists of the game-over phase (go_<n>, n = overlay tick) and of the Continue-prompt phase (pr_<n>, n = ticks from the prompt's first frame);
#   P4_UNTIL=0: the game-over phase runs all its stops (no early end at the prompt).
#   PR_KEYS ("tag:down|up:key,..."): the keys pressed at the prompt's stops (default Down 4 / 10, Up 44 / 50, q 84 / 90).
# Output: ~/gldt2d_runs/TAG/{snap/<tag>/*, stops.jsonl, timeline.csv, rand.log, audio.log, shaders/, tex/, uploads.log, run.log, game.log}; fetch with
#   scp -r <user>@<lan-host-1>:gldt2d_runs/TAG <dest>   and delete it on the RPi5.
set -u
TAG=${1:-sq0}
MODE=${2:-intro}
LINE=${3:-0}
ROW=${4:-1}
[ "$ROW" -ge 1 ] || { echo "error: ROW 0 is the tutorial diagram (never used)" >&2; exit 2; }
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/gldt2d_runs}
SEQ_LANE=${SEQ_LANE:-$HOME/seq_lane}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
KEEP=${KEEP:-4}
OUT=$OUT_ROOT/$TAG
for f in seq_gate.so gldt_seq.so rand_log.so; do [ -f "$SEQ_LANE/$f" ] || { echo "error: $SEQ_LANE/$f missing (tools/lane/seq_deploy.sh)" >&2; exit 3; }; done
# never touch another agent's original: wait for it to end (max 6 min: this wait holds the original lock), then refuse
for i in $(seq 1 36); do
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
    rm -f "$OUT/go" "$OUT/gl_arm" "$OUT/gl_skip"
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

# the gate FIRST in the preload list (it wraps the recorder's swap hook: the recorder writes the frame, then the gate stops the process); idle plan: no stops, natural pacing
printf 'mode block\nsync1 0\ndrain 0\nfinish 0\ntimeline 0\n' > "$OUT/plan.txt"
export RGATE_DIR="$OUT"
export GLDT_OUT=$OUT/ring GLDT_KEEP=$KEEP GLDT_SHOT=1 GLDT_MINDRAWS=1 GLDT_ARM=$OUT/gl_arm GLDT_GEOMAX=${GLDT_GEOMAX:-512}
export RANDLOG_OUT=$OUT/rand.log
if [ "${SKIP:-0}" = 1 ]; then : > "$OUT/gl_skip"; export GLDT_SKIP="$OUT/gl_skip"; fi
export LD_PRELOAD="$SEQ_LANE/seq_gate.so:$SEQ_LANE/gldt_seq.so:$SEQ_LANE/rand_log.so"
DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
# wait (up to 90 s) for the dgf process: a loaded Pi starts it later than the old fixed `sleep 3` (hl3c05, 2026-11-14: empty pid, ValueError, the hold died at once)
for i in $(seq 1 90); do pgrep -x dgf >/dev/null && break; sleep 1; done
sleep 1
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
unset LD_PRELOAD RGATE_DIR GLDT_ARM GLDT_SKIP
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT MODE=$MODE LINE=$LINE ROW=$ROW KEEP=$KEEP DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import glob, json, os, shutil, signal, struct, subprocess, sys, threading, time

E = os.environ
DISP = E["DISP"]; OUT = E["OUT"]; PID = int(E["DGF_PID"]); MODE = E["MODE"]
LINE = int(E["LINE"]); ROW = int(E["ROW"])
TS = float(E.get("ORIG_TS", "4.0"))
CAP = float(E.get("HOLD_CAP_S", "1750"))
SKIP = E.get("SKIP", "0") == "1"
XDO_TMO = float(E.get("XDO_TMO", "40"))      # xdotool call timeout (s): 8 / 10 s killed two holds of 2026-11-12 on the loaded Pi (EXCEPTION ... kdown ... TimeoutExpired)
def ranges_env(name, default):
    """'a-b:step,a-b:step' -> [(a, b, step)]"""
    v = E.get(name, "")
    if not v: return default
    out = []
    for part in v.split(","):
        rng, _, st = part.partition(":")
        a, _, b = rng.partition("-")
        out.append((int(a), int(b or a), int(st or 1)))
    return out
DO_PAUSE = E.get("PAUSE", "1" if MODE == "pauseover" else "0") == "1"; DO_OVER = E.get("OVER", "1" if MODE == "pauseover" else "0") == "1"; DO_MOTION = E.get("MOTION", "0") == "1"
ENVX = dict(os.environ, DISPLAY=DISP)
RING = os.path.join(OUT, "ring")
GLARM = os.path.join(OUT, "gl_arm")
LOGF = open(os.path.join(OUT, "run.log"), "a")
STOPSF = open(os.path.join(OUT, "stops.jsonl"), "a")
T0 = time.time()
LOCK = threading.Lock()

# live words (ELF addresses): the same words the gate's timeline carries; the driver reads the live memory only to decide WHEN to write the next plan
ADDR = {"tm": (0x6dcba8, "I"), "mgid": (0x616910, "I"), "cur": (0x6f2b1e, "h"), "gc": (0x6d74cc, "I"), "mmm": (0x6d74d4, "i"),
        "speed": (0x6d2470, "f"), "notch": (0x6d1a44, "I"), "brake": (0x6d1a3c, "I"), "life": (0x6d3300, "i"), "sys": (0x6f05a8, "i"),
        "secs": (0x6d360c, "i"), "runDist": (0x6f0454, "f"), "runMove": (0x6f0450, "f"), "mnkey": (0x6d5580, "I"), "ls": (0x60b580, "i"),
        "sCnt": (0x6d7970, "i"), "sWait": (0x6d7974, "i"), "sMode": (0x6d7978, "i"), "sDoor": (0x6d7980, "i"),
        "mainSt": (0x6d745c, "i"), "contMde": (0x6d744c, "i"), "curSt": (0x6d742c, "i"), "sel": (0x6d7430, "i"),
        "menuNo": (0x6d7988, "i"), "pFunc": (0x6d798c, "i"), "selMenu": (0x6d7990, "i"), "subp": (0x6dcb64, "i")}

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
def fmt(s, keys=("tm", "mgid", "gc", "mmm", "speed", "notch", "brake", "life", "sys", "secs", "sMode", "sCnt", "sDoor", "mainSt", "contMde", "sel")):
    return " ".join("%s=%s" % (k, ("0x%x" % s[k]) if k == "gc" else ("%.2f" % s[k] if isinstance(s[k], float) else s[k])) for k in keys if k in s)
def alive():
    return os.path.isdir("/proc/%d" % PID)
def over_cap():
    return time.time() - T0 > CAP
def xdo(*a):
    return subprocess.run(["xdotool", *a], env=ENVX, capture_output=True, text=True, timeout=XDO_TMO).stdout
WIN = None
t0 = time.time()
while WIN is None and time.time() - t0 < 90:
    ids = xdo("search", "--name", "Densha").split()
    if ids: WIN = ids[0]
    else: time.sleep(1)
if WIN is None:
    say("error: game window not found"); sys.exit(5)
say("window %s" % WIN)
def kdown(k):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENVX, capture_output=True, timeout=XDO_TMO)
def kup(k):
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENVX, capture_output=True, timeout=XDO_TMO)
def key(k, hold=0.15, after=0.0):
    kdown(k); time.sleep(hold * TS); kup(k)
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
def write_i32(addr, v):
    with open("/proc/%d/mem" % PID, "r+b") as f:
        f.seek(addr); f.write(struct.pack("<i", v))

# ------------------------------------------------------------------ the gate: plans, stops
PL = {"tok": 700, "seq": 0}
ACT = {}                      # tag -> [("down"|"up", key)]: keys pressed while the process is stopped at that tag
STOPS = {"n": 0, "last": time.time(), "lastev": -1}
def gplan(rules, arm=None, sync=1, gl=False, edgesync=False):
    """plan.txt: gate flags, the arming request and one `rule EV n tag` per stop. gl: `glarm 1` + a trailing `gl` on every rule = the gate arms the GL ring only around the planned stops
    (frames ev in [n-1, n+2]) instead of the driver keeping it on; edgesync: natural pacing until the arming edge, sync1 + drain + finish from the edge on"""
    PL["tok"] += 1
    f1 = 1 if (sync and not edgesync) else 0
    lines = ["mode block", "sync1 %d" % f1, "drain %d" % f1, "finish %d" % f1, "timeline 1"]
    if edgesync: lines.append("edgesync 1")
    lines.append("glarm 1" if gl else "glarm 0")
    if arm:
        if arm[0] == "now": lines.append("arm now 0 %d" % PL["tok"])
        else: lines.append("arm %s 0x%x %d" % (arm[0], arm[1], PL["tok"]))
    lines += ["rule EV %d %s%s" % (ev, tag, " gl" if gl else "") for ev, tag in rules]
    tmp = os.path.join(OUT, "plan.tmp")
    with open(tmp, "w") as f: f.write("\n".join(lines) + "\n")
    os.replace(tmp, os.path.join(OUT, "plan.txt"))
def evrules(prefix, ranges):
    out = {}
    for a, b, st in ranges:
        for n in range(a, b + 1, st): out[n] = "%s_%d" % (prefix, n)
    return sorted(out.items())
def read_stop():
    try: line = open(os.path.join(OUT, "stop.cur")).read().strip()
    except Exception: return None
    d = {}
    for kv in line.split():
        if "=" in kv:
            k, v = kv.split("=", 1); d[k] = v
    return d if "seq" in d else None
def snap_last(tag):
    """copy the newest complete ring frame (the frame this stop presented) to snap/<tag>/"""
    dst = os.path.join(OUT, "snap", tag)
    os.makedirs(dst, exist_ok=True)
    frs = sorted(glob.glob(os.path.join(RING, "fr_*.jsonl")), key=lambda p: int(os.path.basename(p)[3:-6]))
    if not frs: return -1
    i = os.path.basename(frs[-1])[3:-6]
    for pat in ("fr_%s.jsonl", "geo_%s.bin", "shot_%s.ppm"):
        p = os.path.join(RING, pat % i)
        if os.path.exists(p): shutil.copy(p, dst)
    return int(i)
def stop_server():
    while alive():
        cur = read_stop()
        if cur and int(cur["seq"]) != PL["seq"]:
            PL["seq"] = int(cur["seq"])
            tag = cur.get("tag", "stop%s" % cur["seq"])
            fr = snap_last(tag)
            rec = {"tag": tag, "seq": int(cur["seq"]), "frame": cur.get("frame"), "ev_n": cur.get("ev_n"), "swapno": cur.get("swapno"), "ring": fr, "wall": round(time.time() - T0, 2)}
            for k, v in cur.items():
                if k.startswith("w_"): rec[k] = v
            STOPSF.write(json.dumps(rec) + "\n"); STOPSF.flush()
            for op, k in ACT.get(tag, []):
                if op == "poke": poke_clock()
                else: (kdown if op == "down" else kup)(k)
            open(os.path.join(OUT, "go"), "w").close()
            try: STOPS["lastev"] = int(cur.get("ev_n", "-1"))
            except ValueError: pass
            STOPS["n"] += 1; STOPS["last"] = time.time()
        else:
            time.sleep(0.002)
def poke_clock():
    """shorten the door-close wait (SaveStartNowTime - 17 s of game clock = ~1000 ticks at the loaded Pi's 1 .. 4 ticks per second): set the game clock (0x6d360c) to SaveStartNowTime (startMapFunc
    static 0x6d796c) - 4 s and timecnt (0x6f03e0) to 58, so that the next ticks roll the clock to Save - 3 at timecnt 0 exactly like the unpoked flow (a second starts at timecnt 0: timeline.csv:
    secs 52240 -> 52241 at tcnt 59 -> 0); the chime (clock == Save - ceil(w / 60) with timecnt == w % 60, w = 180 for Yamanote 01) and the departure (clock >= Save) then follow the original's own rules"""
    sv = struct.unpack("<i", memread(0x6d796c, 4))[0]
    cur = struct.unpack("<i", memread(0x6d360c, 4))[0]
    q = (CHIME_W + 59) // 60            # the chime lead in whole seconds (kDiagramDoorChimeFrames of the diagram: 180 Yamanote 01, 270 Chuo 13): poke to one second before the chime second
    if sv - cur > q + 3:
        write_i32(0x6d360c, sv - q - 1)
        write_i32(0x6f03e0, 58)
        say("clock poked %d -> %d, timecnt 58 (SaveStartNowTime %d, chime lead %d frames)" % (cur, sv - q - 1, sv, CHIME_W))
def glarm(on):
    if on:
        open(GLARM, "w").close()
    else:
        try: os.unlink(GLARM)
        except OSError: pass
def phase(name, rules, arm, trigger=None, act=None, stall_s=60.0, sync=1, until=None, gl=True, edgesync=False):
    """write a plan (rules = [(ev, tag)]), optionally run a trigger (a key press) once the plan is in, wait until every rule has been served (or `until()` holds, the run stalls, the wall cap hits).
    gl=True: the gate arms the recorder around the planned stops only (the driver does not touch gl_arm); gl=False: the driver keeps the recorder on for the whole phase"""
    base = STOPS["n"]
    ACT.update(act or {})
    if not gl: glarm(True)
    STOPS["lastev"] = -1
    gplan(rules, arm, sync, gl=gl, edgesync=edgesync)
    say("phase %s: %d rules, arm=%s gl=%s edgesync=%s: %s" % (name, len(rules), arm, gl, edgesync, fmt(state())))
    time.sleep(0.4)
    if trigger: trigger()
    STOPS["last"] = time.time()
    last_ev = rules[-1][0] if rules else 0
    while alive() and STOPS["n"] < base + len(rules) and STOPS["lastev"] < last_ev and time.time() - STOPS["last"] < stall_s and not over_cap() and not (until and until()):
        time.sleep(0.05)
    say("phase %s: %d of %d stops%s: %s" % (name, STOPS["n"] - base, len(rules), " (CAP)" if over_cap() else "", fmt(state())))
    return STOPS["n"] - base
def idle():
    """natural pacing, no stops, recorder off"""
    gplan([], None, sync=0); glarm(False)

def safe(fn, *a):
    try:
        return fn(*a)
    except Exception:
        import traceback
        say("EXCEPTION in %s: %s" % (fn.__name__, traceback.format_exc()))
        return None

# ------------------------------------------------------------------ menus and start check (natural pacing, recorder idle)
def settle_title():
    t = time.time()
    while time.time() - t < 240 and alive():
        if state().get("tm") == 8: break
        time.sleep(0.5)
    say("title wait: tm==%s" % state().get("tm"))
    wait_ticks(60, 60)
def go_line(line):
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
CHIME_W = int(E.get("CHIME_W", "180") or 180)      # kDiagramDoorChimeFrames[diagram]
CREDITS = int(E.get("CREDITS", "0") or 0)
BUY = E.get("BUY", "0")
def buy_row():
    """priced rows (Chuo 13, Tokaido 44): the list shows 'Price .. Cr', the first Return opens the purchase dialog (yes is the default), the second buys, the third closes OK and opens
    the Normal Mode route select (orig_route_multi_tko.sh, 2026-11-04 / 2026-11-10: a bought row needs no further Return for the route select)"""
    for i in range(3):
        key("Return", 0.15); time.sleep(2.5 * TS)
        say("buy return %d: %s" % (i + 1, fmt(state())))
    time.sleep(2.5 * TS)
def selfcheck():
    """the machinery check at the title screen (a few seconds): three stops with the recorder armed must leave snap/sc_*/fr_*.jsonl, then the idle plan again"""
    n = phase("SELF", evrules("sc", [(0, 2, 1)]), ("now",), stall_s=40, gl=False)
    got = sorted(glob.glob(os.path.join(OUT, "snap", "sc_*", "fr_*.jsonl")))
    ok = n >= 2 and bool(got)
    say("SELFCHECK %s: %d stops, %d frames, timeline %s, rand.log %s" % ("ok" if ok else "FAILED", n, len(got), os.path.exists(os.path.join(OUT, "timeline.csv")),
                                                                         os.path.exists(os.path.join(OUT, "rand.log"))))
    idle()
    return ok
def to_start_check():
    settle_title()
    if not safe(selfcheck):      # the machinery does not work: do not spend the hold on the flow
        say("ABORT: self-check failed")
        return False
    if CREDITS:
        write_i32(0x6e3d88, CREDITS)
        say("credits poked: %d" % CREDITS)
    key("Return", 0.15)
    say("top menu: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    wait_ticks(240, 120)
    key("Return", 0.15)
    say("line list: %s" % wait_for(lambda: state().get("mgid") == 11, 60))
    wait_ticks(240, 120)
    go_line(LINE); go_row(ROW)
    if CREDITS:
        write_i32(0x6e3d88, CREDITS)
    buy = BUY == "1"
    if BUY == "auto":       # BUY=auto + DIA=<global diagram>: DGF_PlayerDiagramRecord availability_state (+0x44 of record DIA, records of 76 bytes from playerdata + 4): 1 / 2 = priced row
        avail = struct.unpack("<i", memread(0x6e3d88 + 4 + 76 * int(E["DIA"]) + 0x44, 4))[0]
        buy = avail in (1, 2)
        say("diagram %s availability_state %d -> BUY=%s" % (E["DIA"], avail, buy))
    if BUY == "auto2":      # BUY=auto2 + DIA=<global diagram> (2026-11-12): purchasable (state 2, src/gamelogic/progression.h) = buy flow; secret (3) = unlocked by writing state 1 first; 0 / 1 = playable, no buy
        aaddr = 0x6e3d88 + 4 + 76 * int(E["DIA"]) + 0x44
        avail = struct.unpack("<i", memread(aaddr, 4))[0]
        if avail == 3:
            write_i32(aaddr, 1); time.sleep(1.0)
        buy = avail == 2
        say("diagram %s availability_state %d -> BUY=%s%s" % (E["DIA"], avail, buy, " (secret row unlocked: state 1)" if avail == 3 else ""))
    if buy:
        buy_row()                                           # three Returns: dialog, buy, OK -> the Normal Mode route select
    else:
        key("Return", 0.15); wait_ticks(300, 120)           # diagram -> Normal Mode (route select)
    key("Return", 0.15); wait_ticks(420, 160)               # route select -> Start Check
    ok = False
    for attempt in range(6):
        key("0", 0.4); time.sleep(1.0 * TS)
        key("backslash", 0.4); time.sleep(1.0 * TS)
        for _ in range(9):
            key("bracketleft", 0.3); time.sleep(0.3 * TS)
        say("start check attempt %d: %s" % (attempt, fmt(state())))
        if wait_for(lambda: state().get("gc") in (260, 262, 1, 3), (45 if SKIP else 60 * TS)):
            ok = True; break
    say("departure state reached: %s" % ok)
    # EXPECT_SECS=<n> (hl3, 2026-11-14): the diagram's clock at the departure state (Yamanote 01 52260, 16380 = Yamanote 02): a menu step lost under load selected another row in hold hl3rt
    # (Yamanote 02 instead of 01, the clock poke / chime lead of the wrong diagram, then a game over in the door-close wait): stop at once instead of spending the hold
    exp = int(E.get("EXPECT_SECS", "0") or 0)
    if ok and exp and state().get("secs") != exp:
        say("ABORT: wrong diagram: secs=%s, expected %d" % (state().get("secs"), exp)); return False
    return ok

# ------------------------------------------------------------------ the sequences
DECIDE_EV = 62             # P1: the decide key goes down at this tick of the panel phase (ev 0 = the first frame of startMapFunc mode 2; the key is read from cnt 61 on = ev 60)
def chime_or_live():
    s = state()      # doorchan is 0 in .bss before mode 3 sets it to -1: the chime is mode 3 with doorchan 0
    return (s.get("sMode") == 3 and s.get("sDoor") == 0) or (s.get("gc") == 1 and s.get("mmm") == 2)
def p1_intro():
    """from the departure state (gc 0x104) on, NATURAL pacing (the black hold and the fade-in cost ticks at the loaded Pi's 1 .. 4 ticks per second) until the route-map panel phase (startMapFunc mode 2)
    starts: the gate then switches sync1 + drain + finish on (`edgesync`) and stops at every tick of the panel opening, the decide key (down at ev 62, up at ev 68: pressed AT stops),
    the panel closing and the HUD slide-in (inGameSp at mapstart_DoorClose, every tick for 70 ticks, then every 2nd)."""
    s = state()
    say("departure state: %s brake=%s notch=%s" % (fmt(s), s.get("brake"), s.get("notch")))
    arm = ("now",) if s.get("sMode", 0) >= 2 else ("sMode", 2)
    ranges = [(0, 54, 3), (56, 110, 1), (112, 140, 2)]
    rules = evrules("p1", ranges)
    act = {"p1_%d" % DECIDE_EV: [("down", "Return")], "p1_%d" % (DECIDE_EV + 6): [("up", "Return")], "p1_%d" % rules[-1][0]: [("poke", None)]}
    n = phase("P1", rules, arm, act=act, stall_s=420, edgesync=(arm[0] != "now"))
    idle()
    return n
def p2_depart():
    """from the door chime (doorchan 0) on, sync1: the chime, the departure (mode 4), the station-start banner, the first live frames"""
    ok = wait_for(chime_or_live, 900, 0.05)
    say("chime / live seen: %s: %s" % (ok, fmt(state())))
    W = CHIME_W      # the departure is W ticks after the chime: dense around it
    rules = evrules("p2", [(0, W - 40, 10), (W - 38, W + 60, 2), (W + 66, W + 120, 6)])
    n = phase("P2", rules, ("now",))
    idle()
    return n
def natural_to_live():
    """no stops: Return once the panel can take it (sMode 2, sCnt pinned at 61), then the door-close wait and the departure at natural pacing"""
    idle()
    t = time.time()
    while alive() and time.time() - t < 1500 and not over_cap():
        s = state()
        if s.get("gc") == 1 and s.get("mmm") == 2: return True
        if s.get("sMode") == 2 and s.get("sCnt", 0) >= 61:      # cnt is pinned at 0x3d = 61 while the panel waits for the key (the key is read there)
            key("Return", 1.0)
            wait_ticks(40, 60)
        elif s.get("sMode") == 3 and s.get("sCnt", 0) >= 130 and s.get("sDoor") == -1:
            poke_clock()                       # after the panel closed and the HUD slid in: shorten the clock wait
            time.sleep(1.0)
        else:
            time.sleep(0.5)
    return False
def to_live():
    return wait_for(lambda: state().get("gc") == 1 and state().get("mmm") == 2, 300)
def p3_pause():
    wait_ticks(90, 60)
    def press(): key("Return", 1.0)       # a key held for TS seconds: at the loaded Pi's 1 tick per second a 0.6 s press can fall between two frames (the pad word is sampled once per frame)
    rin = evrules("pi", [(0, 44, 1), (45, 120, 3)])
    n1 = phase("P3in", rin, ("mnkey", 0x800), trigger=press)
    wait_ticks(30, 60)
    rout = evrules("po", [(0, 44, 1)])
    n2 = phase("P3out", rout, ("mnkey", 0x800), trigger=press)
    return n1 + n2
def p4_over():
    wait_ticks(60, 60)
    def lifezero():
        write_i32(0x6d3300, 0); say("life written 0: %s" % fmt(state()))
    rules = evrules("go", ranges_env("GO_RANGES", [(0, 40, 4), (45, 240, 5), (250, 600, 10)]))
    # P4_UNTIL=0: run EVERY planned stop (the prompt's first ticks come 440 .. 500 ticks after the life poke, mainSt 1 at overlay tick 439, 2 at 490: the 2026-11-12 timeline of hold nrc1),
    # the poll of the `until` below saw the prompt 170 ticks late at the free-running SKIP pace
    until = None if E.get("P4_UNTIL", "1") == "0" else (lambda: state().get("mainSt") == 2 and state().get("contMde") == 0 and state().get("curSt") == 0)
    n = phase("P4", rules, ("gc", 0x200), trigger=lifezero, stall_s=90, until=until)
    ok = wait_for(lambda: state().get("mainSt") == 2 and state().get("contMde") == 0 and state().get("curSt") == 0, 120, 0.05)
    say("prompt up: %s: %s" % (ok, fmt(state())))
    return ok
def p5_prompt():
    ranges = ranges_env("PR_RANGES", [(0, 3, 1), (4, 10, 1), (12, 40, 2), (44, 50, 1), (51, 80, 3), (84, 90, 1), (91, 130, 1), (136, 600, 8)])
    rules = evrules("pr", ranges)
    act = {"pr_4": [("down", "Down")], "pr_10": [("up", "Down")], "pr_44": [("down", "Up")], "pr_50": [("up", "Up")],
           "pr_84": [("down", "q")], "pr_90": [("up", "q")]}
    if E.get("PR_KEYS"):
        act = {}
        for it in E["PR_KEYS"].split(","):
            tag, op, k = it.split(":")
            act.setdefault(tag, []).append((op, k))
    return phase("P5", rules, ("now",), act=act, stall_s=90)
def p7_retry_panel():
    """RETRY_PANEL=1 (hl3, 2026-11-14; hl4, 2026-11-14: gated keys): after the Continue's retry intro stops of P5: the route-map panel (sMode 2) waits for the decide key at sCnt >= 61 (the first intro's
    Return). The decide key is pressed AT a stop (down at rt_2, up at rt_6: exact in ticks, like the pause-back phase; the first version pressed it from the driver under an `arm sMode 3` plan and the
    gate had not armed when the key took effect: hold hl3rt2 served 0 of 36 stops), the plan is armed NOW and the stops rt_<n> (n = ticks from the plan) run through the panel's closing and the
    HUD slide-in at mapstart_DoorClose (sMode 3): the guide plates' slide-in of a RETRY (the nrc2 capture ended at retry tick 61)"""
    if not wait_for(lambda: state().get("sMode") == 2 and state().get("sCnt", 0) >= 61, 900, 0.2):
        say("retry panel not reached: %s" % fmt(state())); return 0
    say("retry panel waiting for the key: %s" % fmt(state()))
    rules = evrules("rt", ranges_env("RT_RANGES", [(0, 10, 1), (11, 50, 3), (51, 150, 1), (152, 260, 4)]))
    return phase("P7", rules, ("now",), act={"rt_2": [("down", "Return")], "rt_6": [("up", "Return")]}, stall_s=120)
def p3b_back():
    """MODE pauseback (hl3, 2026-11-14): the pause menu's "back to the start station" (menuNo 2, endmode 1: endMapFunc case 1, the same changeStation call as the Continue's): at the live standstill open
    the pause (Return, natural pacing, as p3_pause), Down to the row 2 and decide (q) by GATED key presses (keys at stops: exact ticks, a held key under natural pacing could repeat), wait for the
    yes / no page, then the recorded stretch pb_<n>, n = ticks from the plan: the decide key of the yes page at pb_2 / pb_5, the pages' fade-out, the 60-frame hold + fade-out map, the End frames and
    the restarted intro's first ticks"""
    def tap(name, k):
        return phase(name, evrules(name, [(0, 8, 2)]), ("now",), act={name + "_2": [("down", k)], name + "_6": [("up", k)]}, stall_s=120)
    wait_ticks(90, 60)
    key("Return", 1.0); wait_ticks(150, 120)
    say("pause open: %s menuNo=%s selMenu=%s pFunc=%s" % (fmt(state()), state().get("menuNo"), state().get("selMenu"), state().get("pFunc")))
    for i in range(4):
        if state().get("selMenu") == 2: break
        tap("pbd%d" % i, "Down"); wait_ticks(40, 60)
        say("cursor: selMenu=%s" % state().get("selMenu"))
    tap("pbq", "q"); wait_ticks(150, 120)
    say("yes/no page: menuNo=%s selMenu=%s pFunc=%s" % (state().get("menuNo"), state().get("selMenu"), state().get("pFunc")))
    if state().get("menuNo") != 2:
        say("not on the back-to-start page: %s" % fmt(state())); return 0
    if state().get("selMenu") != 2:
        tap("pby", "Up" if state().get("selMenu") == 3 else "Down"); wait_ticks(40, 60)
        say("yes row: selMenu=%s" % state().get("selMenu"))
    ranges = ranges_env("PB_RANGES", [(0, 10, 2), (12, 147, 3), (148, 200, 1), (204, 330, 6)])
    act = {"pb_2": [("down", "q")], "pb_6": [("up", "q")]}
    return phase("PB", evrules("pb", ranges), ("now",), act=act, stall_s=120)
def p6_motion():
    ranges = [(0, 10, 1), (12, 120, 6), (130, 150, 1), (160, 700, 12)]
    rules = evrules("mo", ranges)
    act = {"mo_2": [("down", "5")], "mo_8": [("up", "5")]}
    return phase("P6", rules, ("now",), act=act)

threading.Thread(target=stop_server, daemon=True).start()
try:
    if MODE == "intro":                                # the departure intro of the diagram: P1 + P2 (+ the optional extras when time remains)
        if to_start_check():
            safe(p1_intro)
            safe(p2_depart)
            if (DO_MOTION or DO_PAUSE or DO_OVER) and to_live():
                say("live: %s" % fmt(state()))
                if DO_MOTION and not over_cap(): safe(p6_motion)
                if DO_PAUSE and not over_cap(): safe(p3_pause)
                if DO_OVER and not over_cap():
                    if safe(p4_over) and not over_cap(): safe(p5_prompt)
    elif MODE == "pauseback":                          # natural intro to the live standstill, then the pause menu's "back to the start station"
        if to_start_check() and natural_to_live():
            say("live: %s" % fmt(state()))
            safe(p3b_back)
        else:
            say("not live: %s" % fmt(state()))
    elif MODE in ("pauseover", "motion"):              # natural intro to the live standstill, then the pause fades / game over / motion
        if to_start_check() and natural_to_live():
            say("live: %s" % fmt(state()))
            if MODE == "motion":
                safe(p6_motion)
            else:
                if DO_PAUSE and not over_cap(): safe(p3_pause)
                if DO_OVER and not over_cap():
                    if safe(p4_over) and not over_cap():
                        safe(p5_prompt)
                        if E.get("RETRY_PANEL", "0") == "1" and not over_cap(): safe(p7_retry_panel)
        else:
            say("not live: %s" % fmt(state()))
    elif MODE == "smoke":                               # the machinery check: the title screen, a handful of stops with the recorder armed
        settle_title()
        phase("S", evrules("sm", [(0, 3, 1), (10, 10, 1), (30, 30, 1)]), ("now",))
        key("Return", 0.15); wait_ticks(120, 60)
        phase("S2", evrules("sn", [(0, 2, 1)]), ("now",))
    else:
        say("unknown MODE %s" % MODE)
except Exception:
    import traceback
    say("EXCEPTION %s" % traceback.format_exc())
glarm(False)
# post: the recorder dumps every uploaded texture payload (tex/<token>.bin): keep the ones the snapshot frames bind (tools/lane/dsd_tex.py)
try:
    shutil.copytree(os.path.join(RING, "shaders"), os.path.join(OUT, "shaders"), dirs_exist_ok=True)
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
    say("post copy failed: %s" % e)
for f in ("uploads.log", "frames.log"):
    p = os.path.join(RING, f)
    if os.path.exists(p): shutil.copy(p, OUT)
say("done, wall %.0f s, stops %d" % (time.time() - T0, STOPS["n"]))
PY
RC=$?
rm -rf "$OUT/ring"
echo "done (python exit $RC); outputs in $OUT"
du -sh "$OUT" | cat
exit $RC
