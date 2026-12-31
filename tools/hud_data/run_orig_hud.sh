#!/bin/bash
# run_orig_hud.sh TAG [PLAN] - hud_data capture driver for the ORIGINAL game (RPi5, native armhf).
# Run it ONLY through the lane wrapper (local mutex + heavy slot):
#   tools/lane/rpi5_orig.sh tools/hud_data/run_orig_hud.sh TAG PLAN
# Reuses the proven start sequence of tools/inplay/run_orig_inplay.sh (diagram 01 = Yamanote normal E231 inner loop,
# Osaki departure standstill), then runs a plan of snapshots / key presses / memory pokes and writes
#   $HOME/inplay_runs/hud_data_TAG/{series.log, snap_<label>.pkl, shot_<label>.png, drive.log}
# A snapshot is a pickle with the raw HUD/game-state memory ranges, the station records, the route table
# (once) and every heap block pointed to by the HUD state blocks (sprite records, sprattach, texture heads).
# Own processes only: one Xvfb :97 and one dgf, stopped by PID at the end.
set -u
TAG=${1:-run1}
PLAN=${2:-explore}
DISP=${DISP:-:97}
OUT=$HOME/inplay_runs/hud_data_$TAG
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
if pgrep -x dgf >/dev/null; then echo "error: a dgf is already running (pid $(pgrep -x dgf | head -1))" >&2; exit 3; fi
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
    setsid Xvfb "$DISP" -screen 0 1280x720x24 -nolisten tcp > "$OUT/xvfb.log" 2>&1 < /dev/null &
    for i in $(seq 1 30); do DISPLAY=$DISP xdpyinfo >/dev/null 2>&1 && break; sleep 0.5; done
    if DISPLAY=$DISP xdpyinfo >/dev/null 2>&1; then started=1; break; fi
    { echo "attempt $attempt failed:"; cat "$OUT/xvfb.log"; } >> "$OUT/xvfb_attempts.log"
    sleep 3
done
[ "$started" = 1 ] || { echo "error: Xvfb $DISP did not start" >&2; exit 4; }
pgrep -f "^Xvfb $DISP " | head -1 > "$OUT/xvfb.pid"
DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT TAG=$TAG PLAN=$PLAN DGF_PID=$(cat "$OUT/dgf.pid") python3 - <<'PY'
import os, sys, time, struct, subprocess, math, pickle, json

DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; PID = int(os.environ["DGF_PID"]); PLAN = os.environ["PLAN"]
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "drive.log"), "w")
SER = open(os.path.join(OUT, "series.log"), "w")
T0 = time.time()

def say(msg):
    LOG.write("%7.1f %s\n" % (time.time() - T0, msg)); LOG.flush()

# ---- memory access -------------------------------------------------------------------------------
WRITE_OK = True
try:
    MEM = open("/proc/%d/mem" % PID, "r+b", buffering=0)
except Exception:
    MEM = open("/proc/%d/mem" % PID, "rb", buffering=0); WRITE_OK = False
def rd(addr, n):
    try:
        MEM.seek(addr); b = MEM.read(n)
        return b if b is not None and len(b) == n else None
    except Exception:
        return None
def r32(a):
    b = rd(a, 4); return struct.unpack("<I", b)[0] if b else None
def ri32(a):
    b = rd(a, 4); return struct.unpack("<i", b)[0] if b else None
def rf(a):
    b = rd(a, 4); return struct.unpack("<f", b)[0] if b else None
def wf(a, v):
    if not WRITE_OK: return
    MEM.seek(a); MEM.write(struct.pack("<f", v))
def w32(a, v):
    if not WRITE_OK: return
    MEM.seek(a); MEM.write(struct.pack("<I", v & 0xffffffff))

def maps():
    out = []
    with open("/proc/%d/maps" % PID) as f:
        for line in f:
            p = line.split()
            a, b = p[0].split("-")
            if p[1][0] == "r":
                out.append((int(a, 16), int(b, 16)))
    return out

def valid_ptr(w, mp):
    if w < 0x759000 or w & 3: return False
    for a, b in mp:
        if a <= w < b: return True
    return False

STATIC = [(0x6d1000, 0x6800), (0x6e1700, 0x300), (0x6ec000, 0x1000), (0x6f0300, 0x400), (0x6e6c00, 0x200), (0x5bd980, 0x400),
          (0x5bc600, 0x200), (0x5bfd00, 0x120)]
# the HUD state blocks that hold record pointers (speedmeter, nochbrake, gsensor, navi, dist, score, life, diatime, chain, guide ...)
CHASE = [(0x6d4400, 0xe00)]
SPECIAL_PTRS = [0x6d4b94, 0x6d4b98]   # gamespman packages (dump 0x3000 bytes behind each)

def snapshot(label, big=False, shot=False):
    t = time.time()
    mp = maps()
    snap = {"label": label, "t": t - T0, "ranges": {}, "blocks": {}, "meta": {}}
    for a, n in STATIC:
        b = rd(a, n)
        if b is not None: snap["ranges"][a] = b
    # station records and route table (big=True: once per run)
    if big:
        sp = r32(0x6ec138)
        if sp and valid_ptr(sp, mp):
            b = rd(sp, 0xa500)
            if b is not None: snap["ranges"][("stations", sp)] = b
        rt = r32(0x6f04e4)
        snap["meta"]["routeTablePtr"] = rt
        if rt and valid_ptr(rt, mp):
            for n in (0x4c * 3400, 0x4c * 3300, 0x4c * 3200, 0x4c * 3000, 0x4c * 2000):
                b = rd(rt, n)
                if b is not None:
                    snap["ranges"][("routes", rt)] = b; break
        lp = r32(0x6e6ca0 + 0x44)
        snap["meta"]["linkBitsPtr"] = lp
        if lp and valid_ptr(lp, mp):
            for n in (8 * 3400, 8 * 3000, 8 * 2000):
                b = rd(lp, n)
                if b is not None:
                    snap["ranges"][("linkbits", lp)] = b; break
    # TXM package head arrays (getTxmDatHead 0x213ffc: headArray [P+0x10] (16-byte stride) or headPtrArray [P+8] when packMode [P+0x14] == 1,
    # entryCount [P+0x18]) for gamespman (0x6d4b94) and the second package (0x6d4b98): lets a sprite's +0x50 head be mapped to its index.
    if big:
        for pa in (0x6d4b94, 0x6d4b98):
            pk = r32(pa)
            if not (pk and valid_ptr(pk, mp)): continue
            st_ = rd(pk, 0x24)
            if not st_: continue
            snap["blocks"][pk] = st_
            hp, mode_, cnt = struct.unpack_from("<III", st_, 0x10)[0], struct.unpack_from("<I", st_, 0x14)[0], struct.unpack_from("<I", st_, 0x18)[0]
            pp = struct.unpack_from("<I", st_, 0x08)[0]
            snap["meta"]["pkg_%x" % pa] = (pk, hp, mode_, cnt, pp)
            if 0 < cnt <= 4096:
                if mode_ == 1 and valid_ptr(pp, mp):
                    b = rd(pp, cnt * 4)
                    if b: snap["blocks"][pp] = b
                if valid_ptr(hp, mp):
                    b = rd(hp, cnt * 16)
                    if b: snap["blocks"][hp] = b
    # level 1: pointers inside the HUD blocks
    cand = {}
    for a, n in CHASE:
        b = rd(a, n)
        if b is None: continue
        snap["ranges"][a] = b
        for i in range(0, n, 4):
            w = struct.unpack_from("<I", b, i)[0]
            if valid_ptr(w, mp): cand[w] = 0x80
    for a in SPECIAL_PTRS:
        p = r32(a)
        if p and valid_ptr(p, mp): cand[p] = 0x3000
    # also the pointers stored in the other HUD statics 0x6d1000-0x6d7800 (game status etc.)
    base = snap["ranges"].get(0x6d1000)
    if base:
        for i in range(0, len(base), 4):
            w = struct.unpack_from("<I", base, i)[0]
            if valid_ptr(w, mp) and w not in cand: cand[w] = 0x80
    level2 = {}
    for p, n in list(cand.items()):
        b = rd(p, n)
        if b is None:
            for nn in (0x40, 0x20):
                b = rd(p, nn)
                if b is not None: break
        if b is None: continue
        snap["blocks"][p] = b
        if n == 0x80:
            for i in range(0, len(b), 4):
                w = struct.unpack_from("<I", b, i)[0]
                if valid_ptr(w, mp) and w not in cand and w not in level2: level2[w] = 0x40
    for p, n in list(level2.items())[:2500]:
        b = rd(p, n)
        if b is not None:
            snap["blocks"][p] = b
    # decoded key values
    info = {
        "gc": r32(0x6d74cc), "speed": rf(0x6d2470), "notch": r32(0x6d1a44), "brake": r32(0x6d1a3c),
        "runDist": rf(0x6f0454), "distStop": rf(0x6ec1c4), "distNext": rf(0x6ec1a0), "distStopMax": rf(0x6ec200),
        "runPos": rf(0x6ec1f0), "stopPos": rf(0x6ec1fc), "runDir": ri32(0x6f0458), "runMove": rf(0x6f0450),
        "comLim": rf(0x6d2e2c), "comAtc": rf(0x6d2e48), "comLimNext": rf(0x6d2e3c),
        "drawNotch": ri32(0x6e17b8), "drawBrake": ri32(0x6e17bc),
        "g": rf(0x6d245c), "life": ri32(0x6d3300), "score": ri32(0x6d3304), "chain": ri32(0x6d3308),
        "now": ri32(0x6d360c), "sched": ri32(0x6d3610), "ttMode": ri32(0x5bfd98), "ttEvent": ri32(0x6d2ec0),
        "ttDist": rf(0x6d2ed0), "carLight": ri32(0x5bc65c), "carLight2": ri32(0x5bc658),
        "rrid": ri32(0x6f0434), "rdist": rf(0x6f0438), "nrid": ri32(0x6ec184), "ndist": rf(0x6ec188),
        "srid": ri32(0x6ec1a8), "sdist": rf(0x6ec1ac), "distMode": ri32(0x6d4908), "gameSp": ri32(0x6d4b9c),
    }
    snap["meta"]["info"] = info
    pickle.dump(snap, open(os.path.join(OUT, "snap_%s.pkl" % label), "wb"), protocol=2)
    SER.write("%7.1f %-14s %s\n" % (snap["t"], label, json.dumps({k: (round(v, 4) if isinstance(v, float) else v) for k, v in info.items() if v is not None})))
    SER.flush()
    if shot:
        subprocess.run(["scrot", "-o", os.path.join(OUT, "shot_%s.png" % label)], env=ENV, capture_output=True, timeout=30)
    say("snap %s blocks=%d state=%s (%.2fs)" % (label, len(snap["blocks"]), json.dumps({k: info[k] for k in ("gc", "speed", "notch", "brake", "runDist", "distStop")}), time.time() - t))

def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout

def key(k, hold=0.15):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)

def wait_for(pred, timeout, step=0.5):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if pred(): return True
        time.sleep(step)
    return False

def st():
    return {"gc": r32(0x6d74cc), "v": rf(0x6d2470), "n": r32(0x6d1a44), "b": r32(0x6d1a3c), "rd": rf(0x6f0454), "ds": rf(0x6ec1c4)}

WIN = None
t0 = time.time()
while WIN is None and time.time() - t0 < 60:
    ids = xdo("search", "--name", "Densha").split()
    if ids: WIN = ids[0]
    else: time.sleep(1)
if WIN is None:
    say("error: game window not found"); sys.exit(5)
say("window %s write_ok=%s" % (WIN, WRITE_OK))

time.sleep(40)
key("Return"); time.sleep(6)
key("Return"); time.sleep(5)
key("Down"); time.sleep(1.5)
say("diagram row 01 selected: %s" % st())
key("Return"); time.sleep(5)
key("Return"); time.sleep(6)
key("0"); time.sleep(1.0)
key("backslash"); time.sleep(1.0)
for _ in range(9):
    key("bracketleft", 0.12); time.sleep(0.1)
say("start check: %s" % st())
time.sleep(10)
ok = wait_for(lambda: st()["gc"] in (260, 262, 1, 3), 120)
s = st(); say("after start check: %s" % s)
if not ok:
    say("error: the run did not reach the departure state"); sys.exit(6)
if s["gc"] in (260, 262):
    key("0"); time.sleep(0.5)
    key("backslash"); time.sleep(0.5)
    for _ in range(9):
        key("bracketleft", 0.12); time.sleep(0.1)
CLEAN = PLAN in ("combo", "clean")
if CLEAN:
    # CLEAN reference: Return is the horn in-game (5 presses = judgeNoiseHorn -10 life), so press it at most 4 times, only while the
    # departure state (gc 260/262) has not yet advanced to gc 0, and wait up to 6 s for the state to change after each press.
    presses = 0
    say("clean departure, gc=%s" % st()["gc"])
    while st()["gc"] in (260, 262) and presses < 4:
        key("Return"); presses += 1
        wait_for(lambda: st()["gc"] not in (260, 262), 6.0, step=0.3)
        say("Return #%d -> %s" % (presses, st()))
    say("clean departure done: %d Return presses, %s" % (presses, st()))
else:
    for _ in range(15):
        if st()["gc"] in (1, 3): break
        key("Return"); time.sleep(1.5)
time.sleep(3)
say("standstill reached: %s" % st())

# ---- plan ------------------------------------------------------------------------------------------
if CLEAN:
    # same recipe as orig_p0 (tools/inplay/run_orig_inplay.sh): settle 3 s (above) + 4 s, then a full-screen capture
    time.sleep(4)
    p0 = os.path.join(OUT, "orig_p0_clean.png")
    subprocess.run(["scrot", "-o", p0], env=ENV, capture_output=True, timeout=30)
    s = st()
    with open(os.path.join(OUT, "orig_p0_clean_state.txt"), "w") as f:
        f.write("side: original (RPi5, native armhf, Xvfb %s 1280x720x24), CLEAN reference (no horn presses beyond %d Return)\n" % (DISP, presses))
        f.write("diagram: Yamanote Line diagram 01 (E231 inner loop, Osaki - Osaki), row 1 selected from the diagram list\n")
        f.write("speed_kmh: %.4f\nnotch: %s\nbrake: %s\ngc: %s\nrunDist: %.4f\ndistStop_m: %.4f\n" % (s["v"], s["n"], s["b"], s["gc"], s["rd"], s["ds"]))
        f.write("life: %s score: %s chain: %s now: %s sched: %s comLim/Next/Atc: %s/%s/%s\n" % (ri32(0x6d3300), ri32(0x6d3304), ri32(0x6d3308), ri32(0x6d360c), ri32(0x6d3610), rf(0x6d2e2c), rf(0x6d2e3c), rf(0x6d2e48)))
        f.write("capture: %s\n" % p0)
    say("clean p0 captured: life=%s now=%s %s" % (ri32(0x6d3300), ri32(0x6d360c), s))
    snapshot("clean0", big=True, shot=True)
    time.sleep(8.0); snapshot("clean1", shot=True)
else:
    snapshot("S0a", big=True, shot=True)
    time.sleep(2.0); snapshot("S0b")

if PLAN in ("explore", "controls"):
    # controller sweep at the standstill (does the display follow the keys at gc 0?)
    for lab, ks in [("P5", ["5"]), ("P3", ["3"]), ("P1", ["1"]), ("N", ["0"]),
                    ("B1", ["bracketright"]), ("B2", ["bracketright"]), ("B4", ["bracketright", "bracketright"]),
                    ("B8", ["bracketright"] * 4), ("EB", ["backslash"])]:
        for k in ks: key(k, 0.12); time.sleep(0.15)
        time.sleep(1.6)
        snapshot("ctl_" + lab, shot=(lab in ("B4", "EB")))
    for _ in range(10): key("bracketleft", 0.12); time.sleep(0.12)
    time.sleep(1.0); snapshot("ctl_rel")

if PLAN in ("explore", "drive"):
    key("5", 0.15); time.sleep(0.5)
    live = wait_for(lambda: (st()["gc"] in (1, 3)) or (key("Return") or False), 150, step=1.0)
    say("live=%s %s" % (live, st())); snapshot("live0", shot=True)
    marks = [1.0, 2.8, 5.6, 8.3, 11.1]
    done = set(); t_drive = time.time()
    while time.time() - t_drive < 240 and len(done) < len(marks):
        v = st()["v"] or 0.0
        for m in marks:
            if m not in done and v >= m:
                done.add(m); snapshot("v%02d" % int(m * 3.6 + 0.5), shot=(m == 8.3))
        if (st()["gc"] or 0) == 0: key("Return")
        time.sleep(0.4)
    say("drive phase done %s" % st())
    key("0", 0.15); time.sleep(1.0)   # coast, then poke speed bands (the original keeps a written speed)
    for kmh in (0, 10, 30, 50, 62, 64, 65, 66, 69, 100, 139):
        wf(0x6d2470, kmh / 3.6); time.sleep(0.7)
        snapshot("sp%03d" % kmh, shot=(kmh in (30, 65, 100)))
    # limit pokes (do they hold?)
    for lab, (a, b, c) in {"lim45": (45.0, 45.0, 45.0), "lim25": (25.0, 65.0, 25.0), "limN": (65.0, 25.0, 65.0)}.items():
        wf(0x6d2e2c, a); wf(0x6d2e48, b); wf(0x6d2e3c, c); time.sleep(0.5)
        snapshot("pk_" + lab, shot=True)
if PLAN in ("state2", "combo"):
    # run 2: teitsu arming/point/out, stop-strip modes, G-sensor under EB, overspeed/ATC. Speed cell 0x6d2470 is in km/h.
    def phase(name, fn):
        try:
            fn()
        except Exception as e:                       # keep whatever was captured
            say("phase %s failed: %r" % (name, e))
    def go_live():
        key("5", 0.15); time.sleep(0.5)
        t0 = time.time(); lastret = t0
        while time.time() - t0 < 150 and st()["gc"] not in (1, 3):
            # combo: the departure happens by itself at the scheduled time; Return (horn) only if it has not started after 40 s
            gap = 1.0 if PLAN == "state2" else 10.0
            if (PLAN == "state2" or time.time() - t0 > 40) and time.time() - lastret > gap:
                key("Return", 0.15); lastret = time.time()
            time.sleep(0.5)
        say("live %s" % st()); snapshot("live0", shot=True)
    def drive_to_teitsu():
        if PLAN == "combo":
            # natural acceleration (no pokes): clean HUD frames at 10/20/30 km/h and the first teitsu arming at ~34 m
            marks = [("d010", 10.0, "v"), ("d020", 20.0, "v"), ("d030", 30.0, "v"), ("r020", 20.0, "rd"), ("r030", 30.0, "rd"),
                     ("r035", 35.0, "rd"), ("r040", 40.0, "rd"), ("r060", 60.0, "rd"), ("r100", 100.0, "rd")]
            done = set(); t_drive = time.time()
            while time.time() - t_drive < 240 and len(done) < len(marks):
                s = st()
                if (s["v"] or 0.0) > 50.0: key("0", 0.12)
                for lab, thr, kind in marks:
                    val = (s["v"] if kind == "v" else s["rd"]) or 0.0
                    if lab not in done and val >= thr:
                        done.add(lab); snapshot(lab, shot=(lab in ("d010", "d020", "d030", "r035", "r060")))
                time.sleep(0.25)
            return
        # wait for the departure to roll, then poke 30 km/h to cover the first ~70 m quickly, hold P5 and coast above 50 km/h
        wait_for(lambda: (st()["v"] or 0.0) > 3.0, 120, step=0.4)
        wf(0x6d2470, 30.0)
        marks = [10, 25, 33, 36, 40, 50, 70]
        done = set(); t_drive = time.time()
        while time.time() - t_drive < 200 and len(done) < len(marks):
            s = st(); rd_ = s["rd"] or 0.0
            if (s["v"] or 0.0) > 50.0: key("0", 0.12)
            for m in marks:
                if m not in done and rd_ >= m:
                    done.add(m); snapshot("d%03d" % m, shot=(m in (10, 40)))
            time.sleep(0.3)
    def teitsu_point():
        # jump the run route position to 30 m before the first teitsu point (534 m after the Osaki marker = route 48 d216.04)
        key("0", 0.12)
        MEM.seek(0x6f0434); MEM.write(struct.pack("<If", 48, 186.04))
        for i in range(14):
            time.sleep(1.4); snapshot("tp%02d" % i, shot=(i in (1, 5, 11)))
    def strip_modes():
        key("0", 0.12); wf(0x6d2470, 0.0); time.sleep(1.0)
        for x in (150.0, 60.0, 20.0, 8.0, 5.5, 4.9, 1.0, 0.005, -0.5, -4.0, -6.0):
            rid = ri32(0x6f0434); dist = rf(0x6f0438)
            if rid is None or dist is None: continue
            MEM.seek(0x6ec184); MEM.write(struct.pack("<If", rid, dist + x))
            MEM.seek(0x6ec1a8); MEM.write(struct.pack("<If", rid, dist + x))
            time.sleep(1.4); snapshot("st%+04d" % int(round(x * 10)), shot=(x in (20.0, 4.9, -0.5, -6.0)))
    def gsensor_eb():
        wf(0x6d2470, 40.0); time.sleep(0.4)
        key("backslash", 0.15)
        for i in range(8):
            time.sleep(0.5); snapshot("eb%02d" % i, shot=(i in (1, 3)))
        for _ in range(10): key("bracketleft", 0.12); time.sleep(0.1)
    def overspeed():
        key("0", 0.12)
        for kmh in (60.0, 63.0, 66.0, 70.0):
            wf(0x6d2470, kmh); time.sleep(0.8); snapshot("os%03d" % int(kmh), shot=(kmh in (66.0, 70.0)))
            time.sleep(0.6); snapshot("os%03db" % int(kmh))
    phase("live", go_live)
    phase("drive", drive_to_teitsu)
    phase("teitsu", teitsu_point)
    phase("strip", strip_modes)
    phase("gsensor", gsensor_eb)
    phase("overspeed", overspeed)

say("plan done")
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
