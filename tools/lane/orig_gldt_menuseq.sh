#!/bin/bash
# orig_gldt_menuseq.sh TAG SCEN_FILE
#
# RUNS ON THE RPi5 (pipe it through tools/lane/rpi5_orig.sh: the original under the shared mutex; tools/lane/mseq_deploy.sh installs ~/mseq_lane first, the scenario file is copied to the
# RPi5 by the caller: tools/lane/mseq_run.sh does both). Records the ORIGINAL's MENU transitions tick by tick: the frame gate (tools/lane/stop_gate.c with the menu words, `timeline 1` =
# one CSV row of every word per logic frame) stops the whole process right after the eglSwapBuffers of every planned logic frame, the per-draw GL recorder (tools/gldraw_trace.c, armed
# around the planned stops by the gate: `glarm`) has written that frame (fr_N.jsonl + geo_N.bin + shot_N.ppm) before the stop, and this driver copies the newest ring frame to
# $OUT/snap/<tag>/ and releases the gate. KEYS ARE PRESSED AT STOPS (xdotool keydown / keyup while the process is stopped: exact in ticks, the port replays them with DGF_KEYSCRIPT
# swap = B0 + ev); the libc rand() stream is logged per tick (rand_log.so -> rand.log).
#
# ONE EPOCH: the scenario names the arming edge (`arm tmgr 0x8` = the title manager reaches state 8: ev 0 = the first title idle tick; `arm now`), every stop / key / poke is an ev number
# (logic frames since the edge), the gate runs with sync1 + drain + finish from the edge on (one update step per frame, deterministic in ticks), natural pacing before it.
#
# Scenario file (one directive per line, `#` comments):
#   arm tmgr 0x8 | arm now          the arming edge (the first directive; default `arm tmgr 0x8`)
#   stops PREFIX FROM TO STEP [SHOT]  snapshot stops at ev FROM, FROM+STEP, .. TO: tag PREFIX_<ev>, the ring's newest frame copied; SHOT = copy the shot_N.ppm of every SHOT-th stop (default 5)
#   key EV KEY HOLD                 xdotool key KEY down at the stop of ev EV, up at EV+HOLD (a stop is added at both evs; Return Escape Up Down Left Right Tab s ..)
#   poke EV HEXADDR VALUE           write the int32 VALUE at HEXADDR (the game's /proc/PID/mem) at the stop of ev EV
#   guard EV WORD VALUE             log the gate word at ev EV and whether it equals VALUE (a mismatch is reported in run.log: the flow derailed)
#   peek EV HEXADDR N               log the N bytes at HEXADDR (the game's memory, hex) at the stop of ev EV; peekptr EV HEXPTRADDR OFF N: the bytes at *(u32 *)PTRADDR + OFF (inkeyP 0x6d18c8 + 0x7e: the pad's analog bytes)
# Environment: ORIG_TS (xdotool timing scale, default 4), KEEP (ring size, default 6), HOLD_CAP_S (wall-clock cap of the epoch, default 1700), SKIP (default 1: the recorder swallows the draws
#   of the frames that are not being recorded), SKIP_LOG (default 2: the recorded frames are logged without rasterising, no shots; 0 + SHOTS=1: pictures), XDO_TMO, MSEQ_LANE (~/mseq_lane),
#   GAME_DIR, PORT_DIR, DISP (:97), SHOT_ALL=1 (copy every stop's shot instead of every 5th), TEX_ALL=1 (keep every uploaded texture payload, not only the ones the snapshots bind).
# Output: ~/gldt2d_runs/TAG/{snap/<tag>/*, stops.jsonl, keys.jsonl, timeline.csv, rand.log, audio.log, shaders/, tex/, uploads.log, run.log, game.log}; fetch with
#   scp -r <user>@<lan-host-1>:gldt2d_runs/TAG <dest>   and delete it on the RPi5.
set -u
TAG=${1:-ms0}
SCEN=${2:-}
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/gldt2d_runs}
MSEQ_LANE=${MSEQ_LANE:-$HOME/mseq_lane}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
KEEP=${KEEP:-6}
OUT=$OUT_ROOT/$TAG
[ -f "$SCEN" ] || { echo "error: scenario file '$SCEN' missing (copy it to the RPi5 first)" >&2; exit 2; }
for f in seq_gate.so gldt_seq.so rand_log.so; do [ -f "$MSEQ_LANE/$f" ] || { echo "error: $MSEQ_LANE/$f missing (tools/lane/mseq_deploy.sh)" >&2; exit 3; }; done
# never touch another agent's original: wait for it to end (max 6 min: this wait holds the original lock), then refuse
for i in $(seq 1 36); do
    if ! pgrep -x dgf >/dev/null && [ ! -e "/tmp/.X11-unix/X${DISP#:}" ]; then break; fi
    [ $i = 1 ] && echo "waiting for a running dgf / display $DISP to go away (not touching them)" >&2
    sleep 10
done
if pgrep -x dgf >/dev/null; then echo "error: a dgf is still running (pid $(pgrep -x dgf | head -1)) - not touching it" >&2; exit 3; fi
if [ -e "/tmp/.X11-unix/X${DISP#:}" ]; then echo "error: display $DISP is in use" >&2; exit 3; fi
rm -rf "$OUT"; mkdir -p "$OUT/ring" "$OUT/snap" || exit 4
cp "$SCEN" "$OUT/scenario.txt"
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
# SKIP_LOG=2 (default): the recorded frames' draws are logged and their vertex data kept but the draws are NOT rasterised (GLDT_SKIP_LOG=2: the record stream is exact, a frame costs a fraction, but there is no picture: no shot; 1 = no vertex data either);
# SKIP_LOG=0 SHOTS=1: the rasteriser runs for the recorded frames and shot_N.ppm is written (image MAE of the series; about 2 s a frame on a loaded RPi5)
SKIP_LOG=${SKIP_LOG:-2}
SHOTS=${SHOTS:-0}
[ "$SKIP_LOG" != 0 ] && SHOTS=0
export GLDT_OUT=$OUT/ring GLDT_KEEP=$KEEP GLDT_SHOT=$SHOTS GLDT_SKIP_LOG=$SKIP_LOG GLDT_MINDRAWS=1 GLDT_ARM=$OUT/gl_arm GLDT_GEOMAX=${GLDT_GEOMAX:-512}
export RANDLOG_OUT=$OUT/rand.log
if [ "${SKIP:-1}" = 1 ]; then : > "$OUT/gl_skip"; export GLDT_SKIP="$OUT/gl_skip"; fi
export LD_PRELOAD="$MSEQ_LANE/seq_gate.so:$MSEQ_LANE/gldt_seq.so:$MSEQ_LANE/rand_log.so"
DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
unset LD_PRELOAD RGATE_DIR GLDT_ARM GLDT_SKIP
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT SCEN=$SCEN KEEP=$KEEP DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import glob, json, os, shutil, struct, subprocess, sys, threading, time

E = os.environ
DISP = E["DISP"]; OUT = E["OUT"]; PID = int(E["DGF_PID"]); SCEN = E["SCEN"]
TS = float(E.get("ORIG_TS", "4.0"))
CAP = float(E.get("HOLD_CAP_S", "1700"))
XDO_TMO = float(E.get("XDO_TMO", "40"))
SHOT_ALL = E.get("SHOT_ALL", "0") == "1"
ENVX = dict(os.environ, DISPLAY=DISP)
RING = os.path.join(OUT, "ring")
LOGF = open(os.path.join(OUT, "run.log"), "a")
STOPSF = open(os.path.join(OUT, "stops.jsonl"), "a")
KEYSF = open(os.path.join(OUT, "keys.jsonl"), "a")
T0 = time.time()
LOCK = threading.Lock()
# the live words the driver itself reads (ELF addresses; the gate's timeline carries the same words per tick)
ADDR = {"tm": (0x6dcba8, "I"), "mgid": (0x616910, "I"), "sys": (0x6f05a8, "i")}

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
def write_i32(addr, v):
    with open("/proc/%d/mem" % PID, "r+b") as f:
        f.seek(addr); f.write(struct.pack("<i", v))

# ------------------------------------------------------------------ the scenario
ARM = ("tmgr", 0x8)
STOP = {}            # ev -> [tag, shot, snap]
ACT = {}             # ev -> [("down"|"up", key) | ("poke", addr, val) | ("guard", word, val)]
def add_stop(ev, tag, shot, snap):
    cur = STOP.get(ev)
    if cur is None or (snap and not cur[2]): STOP[ev] = [tag, shot, snap]
    elif snap and cur[2]: cur[1] = cur[1] or shot
for ln in open(SCEN):
    ln = ln.split("#")[0].split()
    if not ln: continue
    if ln[0] == "arm":
        ARM = ("now",) if ln[1] == "now" else (ln[1], int(ln[2], 0))
    elif ln[0] == "stops":
        pre, a, b, st = ln[1], int(ln[2]), int(ln[3]), max(1, int(ln[4]))
        every = int(ln[5]) if len(ln) > 5 else 5
        for i, ev in enumerate(range(a, b + 1, st)):
            add_stop(ev, "%s_%d" % (pre, ev), SHOT_ALL or (i % every == 0), True)
    elif ln[0] == "key":
        ev, key, hold = int(ln[1]), ln[2], int(ln[3])
        ACT.setdefault(ev, []).append(("down", key)); ACT.setdefault(ev + hold, []).append(("up", key))
        add_stop(ev, "k_%d" % ev, False, False); add_stop(ev + hold, "k_%d" % (ev + hold), False, False)
    elif ln[0] == "poke":
        ev = int(ln[1]); ACT.setdefault(ev, []).append(("poke", int(ln[2], 16), int(ln[3], 0)))
        add_stop(ev, "k_%d" % ev, False, False)
    elif ln[0] == "peek":          # peek EV HEXADDR N: the N bytes at HEXADDR (hex) in run.log; peekptr EV HEXPTRADDR OFF N: the bytes at *(u32 *)PTRADDR + OFF
        ev = int(ln[1]); ACT.setdefault(ev, []).append(("peek", int(ln[2], 16), int(ln[3], 0)))
        add_stop(ev, "k_%d" % ev, False, False)
    elif ln[0] == "peekptr":
        ev = int(ln[1]); ACT.setdefault(ev, []).append(("peekptr", int(ln[2], 16), int(ln[3], 0), int(ln[4], 0)))
        add_stop(ev, "k_%d" % ev, False, False)
    elif ln[0] == "guard":
        ev = int(ln[1]); ACT.setdefault(ev, []).append(("guard", ln[2], int(ln[3], 0)))
        add_stop(ev, "k_%d" % ev, False, False)
add_stop(0, "k_0", False, False)       # ev 0 (the arming edge) is always a stop: the driver sees the epoch start
EVS = sorted(STOP)
say("scenario %s: arm %s, %d stops (%d snapshots), ev %d .. %d" % (SCEN, ARM, len(EVS), sum(1 for e in EVS if STOP[e][2]), EVS[0] if EVS else -1, EVS[-1] if EVS else -1))

# ------------------------------------------------------------------ the gate: plans, stops
PL = {"tok": 900, "seq": 0, "armed": False}
SERVED = {"n": 0, "last": time.time(), "lastev": -1}
WINDOW = 300
def gplan(first=False):
    """plan.txt: the gate flags, the arming request (the SAME token in every plan: a new token would re-arm and restart the ev counter) and the next WINDOW unserved stops as rules.
    Before the arming edge: natural pacing + `edgesync 1` (sync1 / drain / finish are switched on by the gate at the edge); once a stop was served the plan carries the post-edge flags
    itself (a plan rewrite resets them)."""
    nxt = [e for e in EVS if e > SERVED["lastev"]][:WINDOW]
    if first:
        PL["tok"] += 1
    started = SERVED["n"] > 0 or ARM[0] == "now"
    lines = ["mode block", "sync1 %d" % (1 if started else 0), "drain %d" % (1 if started else 0), "finish %d" % (1 if started else 0), "timeline 1"]
    if not started: lines.append("edgesync 1")
    lines.append("glarm 1")
    lines.append("arm now 0 %d" % PL["tok"] if ARM[0] == "now" else "arm %s 0x%x %d" % (ARM[0], ARM[1], PL["tok"]))
    for ev in nxt:
        tag, shot, snap = STOP[ev]
        lines.append("rule EV %d %s%s" % (ev, tag, " gl" if snap else ""))
    tmp = os.path.join(OUT, "plan.tmp")
    with open(tmp, "w") as f: f.write("\n".join(lines) + "\n")
    os.replace(tmp, os.path.join(OUT, "plan.txt"))
    return nxt
def read_stop():
    try: line = open(os.path.join(OUT, "stop.cur")).read().strip()
    except Exception: return None
    d = {}
    for kv in line.split():
        if "=" in kv:
            k, v = kv.split("=", 1); d[k] = v
    return d if "seq" in d else None
def snap_last(tag, shot):
    dst = os.path.join(OUT, "snap", tag)
    os.makedirs(dst, exist_ok=True)
    frs = sorted(glob.glob(os.path.join(RING, "fr_*.jsonl")), key=lambda p: int(os.path.basename(p)[3:-6]))
    if not frs: return -1
    i = os.path.basename(frs[-1])[3:-6]
    for pat in ("fr_%s.jsonl", "geo_%s.bin") + (("shot_%s.ppm",) if shot else ()):
        p = os.path.join(RING, pat % i)
        if os.path.exists(p): shutil.copy(p, dst)
    return int(i)
def do_act(ev, cur):
    for a in ACT.get(ev, []):
        if a[0] == "down":
            kdown(a[1]); KEYSF.write(json.dumps({"ev": ev, "op": "down", "key": a[1], "frame": cur.get("frame"), "swapno": cur.get("swapno")}) + "\n")
        elif a[0] == "up":
            kup(a[1]); KEYSF.write(json.dumps({"ev": ev, "op": "up", "key": a[1], "frame": cur.get("frame"), "swapno": cur.get("swapno")}) + "\n")
        elif a[0] == "poke":
            write_i32(a[1], a[2]); say("poke ev %d: 0x%x = %d" % (ev, a[1], a[2]))
        elif a[0] == "peek":
            try: say("peek ev %d: 0x%x = %s" % (ev, a[1], memread(a[1], a[2]).hex()))
            except Exception as e: say("peek failed: %s" % e)
        elif a[0] == "peekptr":
            try:
                ptr = struct.unpack("<I", memread(a[1], 4))[0]
                say("peekptr ev %d: *0x%x = 0x%x, +0x%x = %s" % (ev, a[1], ptr, a[2], memread(ptr + a[2], a[3]).hex()))
            except Exception as e: say("peekptr failed: %s" % e)
        elif a[0] == "guard":
            v = cur.get("w_" + a[1]); ok = v is not None and int(float(v)) == a[2]
            say("guard ev %d: %s = %s (want %d) %s" % (ev, a[1], v, a[2], "ok" if ok else "MISMATCH: the flow derailed"))
    KEYSF.flush()
def stop_server():
    last_plan_n = [0]
    while alive():
        cur = read_stop()
        if cur and int(cur["seq"]) != PL["seq"]:
            PL["seq"] = int(cur["seq"])
            tag = cur.get("tag", "stop%s" % cur["seq"])
            try: ev = int(cur.get("ev_n", "-1"))
            except ValueError: ev = -1
            st = STOP.get(ev)
            fr = -1
            if st and st[2]:
                fr = snap_last(tag, st[1])
            rec = {"tag": tag, "seq": int(cur["seq"]), "frame": cur.get("frame"), "ev_n": cur.get("ev_n"), "swapno": cur.get("swapno"), "ring": fr, "wall": round(time.time() - T0, 2)}
            for k, v in cur.items():
                if k.startswith("w_"): rec[k] = v
            STOPSF.write(json.dumps(rec) + "\n"); STOPSF.flush()
            do_act(ev, cur)
            SERVED["lastev"] = ev; SERVED["n"] += 1; SERVED["last"] = time.time()
            if SERVED["n"] - last_plan_n[0] >= WINDOW // 2:       # roll the plan window forward before the gate runs out of rules
                gplan(); last_plan_n[0] = SERVED["n"]
            open(os.path.join(OUT, "go"), "w").close()
        else:
            time.sleep(0.002)

def settle():
    """wait for the title (tm == 8): the arming edge of `arm tmgr 0x8` fires on it"""
    t = time.time()
    while time.time() - t < 300 and alive():
        if state().get("tm") == 8: break
        time.sleep(0.5)
    say("title wait: tm==%s" % state().get("tm"))

threading.Thread(target=stop_server, daemon=True).start()
try:
    gplan(first=True)
    say("plan written: %d rules; waiting for the arming edge" % min(WINDOW, len(EVS)))
    t_stall = 240.0
    last = EVS[-1] if EVS else 0
    while alive() and SERVED["lastev"] < last and not over_cap():
        time.sleep(0.5)
        if time.time() - SERVED["last"] > (t_stall if SERVED["n"] == 0 else 150.0):
            say("STALL: no stop for %.0f s (served %d, last ev %d): %s" % (time.time() - SERVED["last"], SERVED["n"], SERVED["lastev"], state()))
            break
    say("epoch end: served %d of %d stops, last ev %d%s" % (SERVED["n"], len(EVS), SERVED["lastev"], " (CAP)" if over_cap() else ""))
except Exception:
    import traceback
    say("EXCEPTION %s" % traceback.format_exc())
try: os.unlink(os.path.join(OUT, "gl_arm"))
except OSError: pass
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
    if E.get("TEX_ALL", "0") == "1":      # every upload payload of the hold (<= 8 MB each): the texture-class decode check of the port (tools/lane/mseq_texcmp.py)
        toks = set(os.path.basename(p)[:-4] for p in glob.glob(os.path.join(RING, "tex", "*.bin")))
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
say("done, wall %.0f s, stops %d" % (time.time() - T0, SERVED["n"]))
PY
RC=$?
rm -rf "$OUT/ring"
echo "done (python exit $RC); outputs in $OUT"
du -sh "$OUT" | cat
exit $RC
