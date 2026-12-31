#!/bin/bash
# orig_route_multi_tko.sh - the Tokaido / Osaka route audit copy of orig_route_multi.sh (2026-11-05 .. 2026-11-10): additionally dumps the `_riltrain` records (riltrain, tools/lane/riltrain_dump.py),
# the cab sway registers (sway, tools/lane/sway_from_caps.py), the GS view registers (gs), a timeline sampler (TLINE=1, timeline.jsonl) and a `stop` capture, retries a key on an xdotool timeout, and
# handles the purchase dialogs of priced diagram rows (CREDITS=<n> pokes the credits, BUY=1 buys, BUY=auto + DIA=<global diagram> buys when the record's availability_state is 1 or 2).
# Run it like orig_route_multi.sh, with its variables exported into the script text (rpi5_orig.sh pipes the script over ssh): see local/research/route_audit_tokaido_osaka_2026-11-05.md.
# orig_route_multi.sh - drive the ORIGINAL Densha de GO! (RPi5, native armhf) along a diagram and capture 1280x720 scrots at a LIST of
# standstill positions (route audit 2026-10-21; derived from orig_inplay_robust.sh, same menu navigation and key timing).
#
#   tools/lane/rpi5_orig.sh tools/lane/orig_route_multi.sh TARGETS TAG [LINE [ROW [LEGSTART [GLDT [FREEZE]]]]]
#     TARGETS    comma list of cumulative marker metres from the first departure (mid-leg standstills; "-" for none). The cumulative
#                metre is S_leg + runDist, where S_leg is the sum of the previous legs' marker-to-marker lengths (runDist + distStop at
#                each leg start): the original re-seats runDist = 0 at every served stop (route_reference_2026-10-19.md, leg re-seat).
#     TAG        output directory name under $HOME/inplay_runs/
#     LINE       Right presses of the diagram-list line keys (0 Yamanote, 1 Chuo, 2 Osaka, 3 Tokaido); ROW = Down presses (1 = diagram 01)
#     LEGSTART   1 (default): also capture the standstill at every leg start (the departure without power), the first one included
#     GLDT       1: preload the per-draw GL recorder (see the GLDT block below; single target recommended)
#     FREEZE     comma list of marker metres (or "-"): the MOVING game is stopped there with SIGSTOP, scrotted and continued (see FREEZES below)
# Env: VCRUISE (63.5 km/h), ASERV (4.0, the approach deceleration constant of the speed profile), ORIG_TS (2.0 timing scale),
#      KEEPLIFE (1: rewrite the life cell with its first live value whenever it drops: a long stop-and-go run is otherwise ended by the
#      late penalty, gc 517; the life icons are HUD only), STOP_AFTER_LAST (1: end the run after the last target), STN_MAX (stations to
#      serve before the run ends, default 99), SHOT_GAP (settle seconds before every scrot, default 4).
# Outputs in $HOME/inplay_runs/TAG/: cap_NNN_<kind>_p<metres>.png, captures.jsonl (one JSON line per capture with the registers
# read before and after the scrot), drive.log. Own processes only (private Xvfb :97, one dgf); never touches :0 and :99.
set -u
TARGETS=${1:--}
TAG=${2:-route}
LINE=${3:-0}
ROW=${4:-1}
LEGSTART=${5:-1}
GLDT=${6:-0}
FRZ=${7:--}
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
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill "$P" 2>/dev/null
    sleep 2
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
    [ -s "$OUT/xvfb.pid" ] && X=$(cat "$OUT/xvfb.pid") && [ -d "/proc/$X" ] && kill "$X" 2>/dev/null
}
trap cleanup EXIT

# start the private 1280x720 display; Xvfb can fail its XKB keymap step under load, so retry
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
# GLDT=1: the per-draw GL recorder (tools/gldraw_trace.c, built by tools/lane/gldt_deploy.sh rta) is preloaded into the game; ring mode keeps the last
# GLDT_KEEP frames in ~/impl_lane/rta/out/orig_TAG when the driver ends the game after the last capture (use it with a single target).
GLDT_SO=""
if [ "$GLDT" = 1 ]; then
    GLDT_SO=$HOME/impl_lane/rta/gldt.so; export GLDT_OUT=$HOME/impl_lane/rta/out/orig_$TAG GLDT_KEEP=${GLDT_KEEP:-6} GLDT_MINDRAWS=${GLDT_MINDRAWS:-100}
    rm -rf "$GLDT_OUT"; mkdir -p "$GLDT_OUT"
fi
DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    ${GLDT_SO:+env LD_PRELOAD=$GLDT_SO} setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

FREEZE=$FRZ TARGETS=$TARGETS LINE=$LINE ROW=$ROW LEGSTART=$LEGSTART DISP=$DISP OUT=$OUT TAG=$TAG DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import os, sys, time, struct, subprocess, math, json, signal

TS = float(os.environ.get("ORIG_TS", "2.0"))
DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; TAG = os.environ["TAG"]
PID = int(os.environ["DGF_PID"])
TARGETS = sorted(float(x) for x in os.environ["TARGETS"].split(",") if x and x != "-")
LINE = int(os.environ["LINE"]); ROW = int(os.environ["ROW"]); LEGSTART = os.environ["LEGSTART"] == "1"
KEEPLIFE = os.environ.get("KEEPLIFE", "1") == "1"
STOP_AFTER_LAST = os.environ.get("STOP_AFTER_LAST", "1") == "1"
STN_MAX = int(os.environ.get("STN_MAX", "99"))
# FREEZE: comma list of cumulative marker metres at which the MOVING game is stopped with SIGSTOP, scrotted (the X server keeps the last presented
# frame while the game is frozen) and continued: a frame at an exact position without a standstill (slope / guide icons that retire after 180 frames,
# sign faces, catenary at speed). Give TARGETS a final mid-leg stop 40 m beyond the last freeze so that the run ends.
FREEZES = sorted(float(x) for x in os.environ.get("FREEZE", "").split(",") if x and x != "-")
done_freeze = set()
SHOT_GAP = float(os.environ.get("SHOT_GAP", "4"))
ADDR = {"gc": (0x6d74cc, "I"), "mode": (0x6d74d4, "I"), "menu": (0x6180c0, "I"), "speed": (0x6d2470, "f"),
        "notch": (0x6d1a44, "I"), "brake": (0x6d1a3c, "I"),
        "runDist": (0x6f0454, "f"), "distStop": (0x6ec1c4, "f"),
        "lim": (0x6d2e2c, "f"), "atc": (0x6d2e48, "f"), "limn": (0x6d2e3c, "f"),   # posted / ATC / next limit (km/h)
        "secs": (0x6d360c, "i"), "tcnt": (0x6f03e0, "i"), "life": (0x6d3300, "i"), "bonus": (0x6d3304, "i"),
        "sched": (0x6d3610, "i"),
        "runRoute": (0x6f0434, "i"), "runRouteDist": (0x6f0438, "f"), "startRoute": (0x6f0428, "i"),   # _RunRoutePos {route, dist}, _StartRoute
        "stopRoute": (0x6ec1a8, "i"), "stopRouteDist": (0x6ec1ac, "f"),                                # _StopRoutePos {route, dist}
        "trainMax": (0x60f218, "i"), "stTrainMax": (0x6ec16c, "i"),   # trainMax (setStationTrainMax 0x20ec2c: the car count of the train form), _StationList.train_max
        "roty": (0x6cd6b4, "f"),   # BgRend()::roty (0x1a53b4): the cloud phase of the sky model, -0.00015707963 rad per BgRend call
        "lightR": (0x6c8c3c, "f"), "lightG": (0x6c8c40, "f"), "lightB": (0x6c8c44, "f"),   # LightColor (DALScreenExecCommand 0x199b34 case 4), the world multiplier
        "bgLight": (0x6cd6b0, "i"), "tz": (0x6d364c, "i"),   # BgLightNo (BgReadData 0x1a5220), game_status+0x354 (the timezone class)
        "hornDat": (0x6d26a8, "i"), "hornEv": (0x6d26ac, "I"), "hornTop": (0x6d26b0, "I")}   # controlHorn 0x1bb80c: hornDat, DAT_006d26ac, hornEventTop
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "drive.log"), "w")
CAPS = open(os.path.join(OUT, "captures.jsonl"), "a")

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

def ev_info(ptr):
    """EVENT_TAG at ptr: pos (+0x18 float), section (+0x04), source_rail_trig (+0x20) -> selector (+4 int16), route (+8), dist (+0xc)."""
    if ptr < 0x10000 or ptr > 0xf0000000:
        return None
    try:
        pos = struct.unpack("<f", os.pread(_FD[0], 4, ptr + 0x18))[0]
        trig = struct.unpack("<I", os.pread(_FD[0], 4, ptr + 0x20))[0]
        sel = struct.unpack("<h", os.pread(_FD[0], 2, trig + 4))[0]
        route, dist = struct.unpack("<if", os.pread(_FD[0], 8, trig + 8))
        return {"pos": pos, "selector": sel, "route": route, "dist": dist}
    except Exception:
        return None

def write_i32(addr, v):
    os.pwrite(_FD[0], struct.pack("<i", v), addr)

def fmt(s):
    return "gc=%d v=%.3f notch=%d brake=%d runDist=%.3f distStop=%.3f life=%d" % (
        s["gc"], s["speed"], s["notch"], s["brake"], s["runDist"], s["distStop"], s["life"])

def alive():
    return os.path.isdir("/proc/%d" % PID)

def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout

TLINE = os.environ.get("TLINE", "0") == "1"
TLF = open(os.path.join(OUT, "timeline.jsonl"), "a") if TLINE else None
def tl_event(what):
    if TLF is not None:
        TLF.write(json.dumps({"t": round(time.time(), 3), "event": what}) + "\n"); TLF.flush()

def key(k, hold=0.15):
    tl_event("key " + k)
    # robust against a loaded lane: an xdotool call that times out is retried (the T44 run of the Tokaido / Osaka audit died on a keyup timeout at the station)
    for attempt in range(4):
        try:
            subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=20)
            time.sleep(hold * TS)
            subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=20)
            return
        except subprocess.TimeoutExpired:
            say("xdotool timeout on key %s (attempt %d)" % (k, attempt))
            try:
                subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=20)
            except subprocess.TimeoutExpired:
                pass
            time.sleep(1.0)

def wait_for(pred, timeout, step=0.5):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if pred():
            return True
        time.sleep(step)
    return False

# window: first client window on the display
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
geo = subprocess.run(["xwininfo", "-id", WIN], env=ENV, capture_output=True, text=True).stdout
say("window %s geometry: %s" % (WIN, " ".join(l.strip() for l in geo.splitlines() if "Width" in l or "Height" in l)))

def tline_sampler():
    """TLINE=1 (otr copy 2026-11-10): a FAST sampler (no sleep floor, ~100-300 Hz) of everything the other-train system (TaikouControl 0x1bf5d4 / procRilTrain 0x1b588c) reads or writes:
    the frame counters (debugProc framecnt 0x6ce580, secs 0x6d360c, tcnt 0x6f03e0), GameCondition / mainMapMode, _RunRoutePos, runDist, speed, taikouRendFlg 0x6d2e7c, stationStatus (0x6ec138, 0x48 bytes),
    the three _riltrain records (0x6d1618, 0x74 each) and the three _trainsys words (0x6d0ce8 + k * 0x2ac: flags +0, car count +8, ready flag +0x294), and once per second / on every change the whole
    _TaikouList (pointer 0x6d2e74, list_num 0x6d2e70, 0x1b0 bytes per entry: +4 trigPtr1, +8 trigPtr2, +0xc unk0c, +0x1a4 state, +0x1a8 phase, +0x1ac phaseD2). One line is written whenever any of it changed."""
    import threading
    def run():
        last = None; last_list = None; last_list_t = 0.0; n = 0; first_dump = [False]
        while alive():
            try:
                fd = _FD[0]
                def r(a, nbytes): return os.pread(fd, nbytes, a)
                gc, mode, secs, tcnt, fcnt, rr, rrd, rdist, spd, rend, nlist, lptr = struct.unpack("<iiiiiifffiii", r(0x6d74cc, 4) + r(0x6d74d4, 4) + r(0x6d360c, 4) + r(0x6f03e0, 4) + r(0x6ce580, 4) + r(0x6f0434, 4) + r(0x6f0438, 4) + r(0x6f0454, 4) + r(0x6d2470, 4) + r(0x6d2e7c, 4) + r(0x6d2e70, 4) + r(0x6d2e74, 4))
                rt = r(0x6d1618, 0x74 * 4)
                ts = r(0x6d0ce8, 0x2ac * 4)
                stat = r(0x6ec138, 0x48)
                slots = []
                for k in range(1, 4):
                    w = rt[k * 0x74:(k + 1) * 0x74]
                    idx, neg, mv = struct.unpack_from("<iii", w, 0)
                    sp, pa, pb, cum = struct.unpack_from("<ffff", w, 0x10)
                    acc = struct.unpack_from("<f", w, 0x24)[0]
                    rs = struct.unpack_from("<i", w, 0x28)[0]
                    rid, rd = struct.unpack_from("<if", w, 0x58)
                    tt = struct.unpack_from("<i", w, 0x70)[0]
                    t = ts[k * 0x2ac:(k + 1) * 0x2ac]
                    fl, _i1, ncar = struct.unpack_from("<iii", t, 0)
                    rdy = struct.unpack_from("<i", t, 0x294)[0]
                    slots.append([k, idx, neg, mv, rs, sp, pb, cum, acc, rid, rd, tt, ncar, rdy, fl])
                key = (gc, mode, secs, tcnt, fcnt, rr, rrd, rdist, spd, rend, nlist, lptr, stat, tuple(tuple(x) for x in slots))
                now = time.time()
                if key != last:
                    TLF.write(json.dumps({"t": round(now, 3), "fc": fcnt, "gc": gc, "mode": mode, "secs": secs, "tcnt": tcnt, "rr": [rr, round(rrd, 4)], "runDist": round(rdist, 4), "speed": round(spd, 4),
                                          "rend": rend, "nlist": nlist, "st": stat.hex(), "slots": [[round(x, 5) if isinstance(x, float) else x for x in sl] for sl in slots]}) + "\n")
                    last = key
                    n += 1
                    if n % 50 == 0: TLF.flush()
                if 0 < nlist <= 0x60 and lptr > 0x10000 and not first_dump[0]:
                    first_dump[0] = True
                    list_dump("first")
                if 0 < nlist <= 0x60 and lptr > 0x10000 and (now - last_list_t > 1.0):
                    last_list_t = now
                    raw = r(lptr, nlist * 0x1b0)
                    ents = []
                    for i in range(nlist):
                        w = raw[i * 0x1b0:(i + 1) * 0x1b0]
                        t1, t2, u0 = struct.unpack_from("<III", w, 4)
                        st, ph = struct.unpack_from("<ii", w, 0x1a4)
                        pd2 = struct.unpack_from("<f", w, 0x1ac)[0]
                        ents.append([t1, t2, u0, st, ph, round(pd2, 1)])
                    if ents != last_list:
                        TLF.write(json.dumps({"t": round(now, 3), "fc": fcnt, "secs": secs, "tcnt": tcnt, "rr": [rr, round(rrd, 4)], "runDist": round(rdist, 4), "list": ents}) + "\n")
                        last_list = ents
                        if last_list_t == now and not hasattr(run, "full"):
                            pass
            except Exception as ex:
                TLF.write(json.dumps({"t": round(time.time(), 3), "err": str(ex)}) + "\n"); TLF.flush()
                time.sleep(0.05)
            time.sleep(0.003)
        try: TLF.flush()
        except Exception: pass
    th = threading.Thread(target=run, daemon=True)
    th.start()

def list_dump(tag):
    """The full _TaikouList (0x1b0 bytes per entry, hex) at a named moment: list_full_<tag>.json, plus per entry the trigger record (trigPtr2: RAIL_TRIG selector +4, line_direction +6, route +8, dist +0xc),
    the row (stationDataPtr +0x10: the 0x38-byte taikou row, hex) and the stop marker EVENT_TAG the entry carries (stopInfo +0x114: pos +0x18 = the marker's distance along the train's path, its source trigger's route / dist)."""
    try:
        nl, lp = struct.unpack("<ii", os.pread(_FD[0], 4, 0x6d2e70) + os.pread(_FD[0], 4, 0x6d2e74))
        raw = os.pread(_FD[0], nl * 0x1b0, lp) if 0 < nl <= 0x60 and lp > 0x10000 else b""
        info = []
        for i in range(nl if raw else 0):
            w = raw[i * 0x1b0:(i + 1) * 0x1b0]
            t2 = struct.unpack_from("<I", w, 8)[0]
            rowp = struct.unpack_from("<I", w, 0x10)[0]
            stp = struct.unpack_from("<I", w, 0x114)[0]
            e = {"i": i, "trig": None, "row": None, "stop": None}
            try:
                if 0x10000 < t2 < 0xf0000000:
                    sel, ldir = struct.unpack("<hh", os.pread(_FD[0], 4, t2 + 4)); rid, rd = struct.unpack("<if", os.pread(_FD[0], 8, t2 + 8))
                    e["trig"] = [sel, ldir, rid, round(rd, 3)]
                if 0x10000 < rowp < 0xf0000000:
                    e["row"] = os.pread(_FD[0], 0x38, rowp).hex()
                if stp:
                    e["stop"] = ev_info(stp)
            except Exception as ex2:
                e["err"] = str(ex2)
            info.append(e)
        with open(os.path.join(OUT, "list_full_%s.json" % tag), "w") as f:
            json.dump({"n": nl, "ptr": lp, "raw": raw.hex(), "info": info}, f)
        say("list dump %s: %d entries" % (tag, nl))
    except Exception as ex:
        say("list dump failed: %r" % (ex,))

# ---- menu navigation (as orig_physics_probe.sh: line keys, then the diagram row) ----
if TLINE:
    state()
    tline_sampler()
time.sleep((40) * TS)
# UNLOCK_DIAS=33,34,...: diagrams the fresh save keeps locked (the list shows their price instead of the star: Osaka 03 / 04 cost 32000 / 75000) are
# opened by writing availability_state = 2 (DGF_PlayerDiagramRecord +0x44, 1 = locked, 2 = available) into the run's own player data: getPlayerData
# 0x205b50 = 0x6e3d88, the 78 records of 76 bytes start at +4. Nothing is written to /var/lib/save.
UNLOCK = [int(x) for x in os.environ.get("UNLOCK_DIAS", "").split(",") if x.strip()]
# CREDITS=2000000: the price rows (the list shows 32000 / 75000 instead of the star, and 「ダイヤ購入のクレジットが足りません」 on the confirm) are bought with
# the credits of the player data (playerdata +0x00, the 0x6e3d88 word; tools/lane/orig_lecture_capture.sh pokes it the same way): with enough credits
# the confirm passes the credit check. The availability_state poke alone does not change the list (2026-11-04: the price stayed, the run never started).
CREDITS = int(os.environ.get("CREDITS", "0") or 0)
def nav_shot(name):
    subprocess.run(["scrot", "-o", os.path.join(OUT, "nav_%s.png" % name)], env=ENV, capture_output=True, timeout=30)
def unlock_dias():
    if UNLOCK or CREDITS:
        state()   # opens the memory handle
    for d in UNLOCK:
        write_i32(0x6e3d88 + 4 + 76 * d + 0x44, 2)
    if CREDITS:
        write_i32(0x6e3d88, CREDITS)
    if UNLOCK or CREDITS:
        say("unlocked diagrams %s (availability_state = 2), credits %d" % (UNLOCK, CREDITS))
unlock_dias()
say("title: Return")
key("Return"); time.sleep((6) * TS)                         # title -> Top Menu (Driver's work)
key("Return"); time.sleep((5) * TS)                         # Top Menu -> Yamanote diagram list (row 00 highlighted)
for _ in range(LINE):
    key("Right"); time.sleep((1.5) * TS)                    # Right/Left are the line keys of the diagram list
for _ in range(ROW):
    key("Down"); time.sleep((1.5) * TS)                     # cursor 00 (tutorial) -> 01 (non-tutorial) -> 02 ...
unlock_dias()
say("line %d diagram row %02d selected: %s" % (LINE, ROW, fmt(state())))
nav_shot("row")
# BUY=1: a price row opens 「選択しているダイヤを購入しますか？ Price 32000 Cr」 (はい is the default), then 「ダイヤを購入しました。 OK」 (2026-11-04, the Osaka 03 row with
# CREDITS poked): the first Return opens the dialog, the second buys, the third closes OK and opens the Normal Mode route select (nav_buy2.png: the chips
# 京橋 - 大阪 / 大阪 - 天王寺 / 京橋 - 天王寺 of Osaka 33), so a bought row needs no further Return for the route select. The purchase stays in the process (the
# shared /var/lib/save is not written; the batch wrapper restores it anyway).
BUY = os.environ.get("BUY", "0") == "1"
if os.environ.get("BUY", "0") == "auto":
    # BUY=auto + DIA=<global diagram>: buy only when the row is locked (DGF_PlayerDiagramRecord availability_state +0x44 of record DIA: 2 = available)
    state()
    avail = struct.unpack("<i", os.pread(_FD[0], 4, 0x6e3d88 + 4 + 76 * int(os.environ["DIA"]) + 0x44))[0]
    # 2026-11-10: the list shows a price for the rows of state 1 and 2 (a price dialog opens on Return, 5000 Cr ... 128000 Cr: nav_after_return1.png of tko_sw_L3R14) and a "?" row (not
    # selectable, no dialog) for state 3; a bought row needs the three Returns, so every priced row takes BUY. The earlier "avail != 2" left the state 2 rows unbought and the driver's
    # later Returns bought them by accident (the "ダイヤを購入しました" dialog stayed on screen: tko_sw_* 2026-11-05 all failed but Osaka 35).
    BUY = avail in (1, 2)
    say("diagram %s availability_state %d -> BUY=%s" % (os.environ["DIA"], avail, BUY))
if BUY:
    for i in range(3):
        key("Return"); time.sleep((2.5) * TS); nav_shot("buy%d" % i)
    time.sleep((2.5) * TS)
else:
    key("Return"); time.sleep((5) * TS)                     # diagram -> Normal Mode route select
nav_shot("after_return1")
# CHIP=N: N Right presses on the route-select page move the cursor to the chip N (diagram_leg.h: one chip per route section, the last chip = the whole
# route; Osaka 33: chip 0 = rows 0..3, chip 1 = rows 3..12, chip 2 = the whole route). The default (0) is the FIRST chip: a run of it ends at the chip's
# last row (the original's default Osaka 33 run stops at the seam row, then the driver's Returns restart the same run).
for _ in range(int(os.environ.get("CHIP", "0") or 0)):
    key("Right"); time.sleep((1.5) * TS)
nav_shot("chip")
key("Return"); time.sleep((6) * TS)                         # route select -> Start Check (controller)
nav_shot("after_return2")
ok = False
for attempt in range(6):
    key("0", 0.4); time.sleep((1.0) * TS)                   # master controller to N
    key("backslash", 0.4); time.sleep((1.0) * TS)           # brake to EB (the start check's indicated position)
    for _ in range(9):
        key("bracketleft", 0.3); time.sleep((0.3) * TS)     # release the brake back toward release
    say("start check attempt %d: %s" % (attempt, fmt(state())))
    if wait_for(lambda: state()["gc"] in (260, 262, 1, 3), 20 * TS):
        ok = True
        break
s = state(); say("after start check: " + fmt(s))
if not ok:
    subprocess.run(["scrot", "-o", os.path.join(OUT, "fail_%s.png" % TAG)], env=ENV, capture_output=True, timeout=30)
    say("error: the run did not reach the departure state"); sys.exit(6)

# ---- bookkeeping ----
S_leg = 0.0            # sum of the marker-to-marker lengths of the completed legs
cur_len = None         # this leg's marker-to-marker length (runDist + distStop at its first live frame)
leg_no = 0
life0 = None
served = 0
ncap = 0
done_targets = set()
t_run = time.time()

def flare_dump():
    """The sun flare state at the capture (InitSunFlare 0x210cd4 / DispSunFlare 0x211110): FlareTrig / FlareFlg / FlareAlpha / FlareAlphaTrace / FlarDispFlg
    (0x6ec24c..0x6ec25c), FlareMax (0x6ec224), flareObjMax (0x6ec23c), SunPos_X/Y/Z (0x6ec240..48), _MainRailTagID (0x6f045c), the flare objects SunFlareObj[0..2]
    (0x6ec230..38): screen coordinates +0xb0 / +0xb4 / +0xb8 / +0xbc (objCalcCoord 0x200ff0) and world translation +0x8c / +0x9c / +0xac, the SunPoly slot (0x6ec228,
    0x7c-byte poly record) and the flare sprite records (SunFlareTbl 0x6ec220 -> entries of 0x30 bytes: sprite handles at +0x20..+0x2c; 0x50 bytes of every record)."""
    out = {}
    try:
        def u32(a): return struct.unpack("<I", os.pread(_FD[0], 4, a))[0]
        def i32(a): return struct.unpack("<i", os.pread(_FD[0], 4, a))[0]
        def f32(a): return struct.unpack("<f", os.pread(_FD[0], 4, a))[0]
        def ok(p): return 0x10000 < p < 0xf0000000
        for name, a in (("trig", 0x6ec24c), ("flg", 0x6ec250), ("alpha", 0x6ec254), ("alphaTrace", 0x6ec258), ("dispFlg", 0x6ec25c), ("flareMax", 0x6ec224),
                        ("objMax", 0x6ec23c), ("mainRailTag", 0x6f045c), ("saveViewType", 0x6ec260)):
            out[name] = i32(a)
        out["sunPos"] = [f32(0x6ec240), f32(0x6ec244), f32(0x6ec248)]
        out["flareDataOff"] = [("%08x" % x) for x in struct.unpack("<12I", os.pread(_FD[0], 48, 0x6ec218))]
        objs = []
        for k in range(3):
            p = u32(0x6ec230 + 4 * k)
            if ok(p):
                objs.append({"ptr": "%08x" % p, "flags": "%08x" % u32(p), "coord": list(struct.unpack("<4i", os.pread(_FD[0], 16, p + 0xb0))),
                             "trans": [f32(p + 0x8c), f32(p + 0x9c), f32(p + 0xac)], "alpha": [f32(p + 0xe8), f32(p + 0xec), f32(p + 0xf0), f32(p + 0xf4)],
                             "attr": "%08x" % u32(p + 0xc4), "words": ["%08x" % w for w in struct.unpack("<12I", os.pread(_FD[0], 48, p + 0x00))]})
        out["objs"] = objs
        sp = u32(0x6ec228)
        if ok(sp):
            out["poly"] = ["%08x" % w for w in struct.unpack("<31I", os.pread(_FD[0], 124, sp))]
        tbl = u32(0x6ec220)
        sprites = []
        if ok(tbl):
            for e in range(min(out["flareMax"], 40)):
                ent = struct.unpack("<12I", os.pread(_FD[0], 48, tbl + 0x30 * e))
                recs = []
                for h in ent[8:12]:
                    if ok(h):
                        recs.append(["%08x" % w for w in struct.unpack("<24I", os.pread(_FD[0], 96, h))])
                sprites.append({"entry": ["%08x" % w for w in ent[:8]], "recs": recs})
        out["sprites"] = sprites
    except Exception as ex:
        out["error"] = str(ex)
    return out

def capture(kind, s_pre, p):
    """scrot + registers before/after; p = cumulative marker metres of the registers read before the scrot."""
    global ncap
    png = os.path.join(OUT, "cap_%03d_%s_p%.0f.png" % (ncap, kind, p))
    subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=30)
    s_post = state()
    flare = flare_dump()
    horn = {"ev": ev_info(s_post["hornEv"]), "top": ev_info(s_post["hornTop"])}
    # raw words of the BG statics (_BGTexture 0x6cd68c, _FarBGTexture 0x6cd690, chgMode 0x6cd69c, _FarBGNo 0x6cd6a4, _PrevFarBGNo 0x6cd6a8, roty 0x6cd6b4 ...)
    bgraw = struct.unpack("<16I", os.pread(_FD[0], 64, 0x6cd680))
    rec = {"horn": horn, "flare": flare, "bgraw": ["%08x" % w for w in bgraw], "idx": ncap, "kind": kind, "file": os.path.basename(png), "p_marker": round(p, 3), "S_leg": round(S_leg, 3), "leg": leg_no,
           "leg_len": cur_len, "wall": round(time.time() - t_run, 1), "pre": s_pre, "post": s_post}
    if os.environ.get("HUDREGS", "1") == "1":   # on by default (rpi5_orig.sh pipes the script, so an env switch does not reach it); HUDREGS=0 skips
        # HUD / ATS start-state words (route audit 2026-10-27): the ATS signal block (sigChk 0x6d26d8, atsTop 0x6d26dc, atsSig[64] of 0x1c bytes at 0x6d26e0,
        # atsTmp 0x6d2de0, atsCTm 0x6d2dec, SigEventTop 0x6d2df4), the speed-limit block (setCommonSpeedLim lim[3] 0x6d2e20, comLim 0x6d2e2c, lim_n[3] 0x6d2e30,
        # comLimNext 0x6d2e3c, speedLimit 0x6d2e40, b_Frm 0x6d2e44, comAtc 0x6d2e48) and the guide icon queue (Guide 0x6d4988).
        rec["hud"] = {"ats": os.pread(_FD[0], 0x728, 0x6d26d8).hex(), "lim": os.pread(_FD[0], 0x80, 0x6d2e00).hex(), "guide": os.pread(_FD[0], 0xb8, 0x6d4988).hex()}
    try:
        # the other-train table (entryRilTrain 0x1b5774: riltrain at 0x6d1618, stride 0x74: +0 index, +4 negTrainId, +8 pad?, +0x28 posParamA/B, +0x20 moveMode,
        # +0x24 moveFunc, +0x28.., runState +0x28 (0x6d1640), speed (0x6d1628 -> +0x10), cumDist, route[3] at +0x58.. (0x6d1670)): raw, 16 entries
        rec["riltrain"] = os.pread(_FD[0], 0x74 * 16, 0x6d1618).hex()
    except Exception as ex:
        rec["riltrain_err"] = str(ex)
    try:
        # the game window's GS-space projection (WinUpdateView 0x196420, objCalcCoord 0x200ff0): SCREEN_WIDTH / SCREEN_HEIGHT (0x6c7c78 / 0x6c7c74), the sun object's
        # wingroup -> winArray[0] = Win0 (H_WIN: unk1c +0x1c, unk1e +0x1e, screenWidth +0x20, screenHeight +0x22, viewPtr +0x14, screenPtr +0x18), screenPtr 0x40 bytes
        # (scrz, ax, ay, ...), the view block viewPtr +0x70 (the ViewScreen x Camera matrix objCalcCoord multiplies by the object matrix) and +0x30 (camera), the
        # object's world matrix (+0x80, 0x30 bytes) and its coordinates (+0xb0..0xbc), ttViewScreenMatrix 0x6cc960 (64 bytes)
        def _u32(a): return struct.unpack("<I", os.pread(_FD[0], 4, a))[0]
        gs = {"screen": [_u32(0x6c7c78), _u32(0x6c7c74)], "ttVS": os.pread(_FD[0], 64, 0x6cc960).hex()}
        objs = rec.get("flare", {}).get("objs", [])
        if objs:
            p = int(objs[0]["ptr"], 16)
            wg = _u32(p + 4); arr = _u32(wg + 8); win0 = _u32(arr)
            gs["objptr"] = p; gs["wingroup"] = wg; gs["win0"] = win0
            gs["winhdr"] = os.pread(_FD[0], 0x40, win0).hex()
            vp = _u32(win0 + 0x14); sp = _u32(win0 + 0x18)
            gs["screenPtr"] = os.pread(_FD[0], 0x100, sp).hex()
            gs["view70"] = os.pread(_FD[0], 64, vp + 0x70).hex()
            gs["view30"] = os.pread(_FD[0], 64, vp + 0x30).hex()
            gs["objmat"] = os.pread(_FD[0], 0x30, p + 0x80).hex()
            gs["objcoord"] = list(struct.unpack("<4i", os.pread(_FD[0], 16, p + 0xb0)))
        rec["gs"] = gs
        # GameViewProc's sway state (trainsway 0x6d55a8..0x6d55c8: osc1 amp/out/phase, osc3, osc2; _addviewcant statics 0x6d55a0..0x6d55d4): 0x40 bytes from 0x6d5598
        rec["sway"] = os.pread(_FD[0], 0x4c, 0x6d5598).hex()
    except Exception as ex:
        rec["gs_err"] = str(ex)
    CAPS.write(json.dumps(rec) + "\n"); CAPS.flush()
    if os.environ.get("SIGDUMP", "1") == "1":
        dump_signals(ncap)
    say("CAPTURE %d %s p=%.3f (leg %d S=%.3f): pre %s | post %s" % (ncap, kind, p, leg_no, S_leg, fmt(s_pre), fmt(s_post)))
    ncap += 1

def dump_signals(n):
    """The runtime signal state at a capture (route audit 2026-10-27, signal lamps): the ATS signal records of setSigEventPointTop 0x1bc740 (atsSig 0x6d26e0,
    64 records of 0x1c bytes: +0 slot, +4 kind, +8 f2, +0xc f5, +0x10 f4, +0x14 chain, +0x18 EVENT_TAG*), sigChk 0x6d26d8, atsTop 0x6d26dc, SigEventTop 0x6d2df4,
    the siganim bridge of InitSigAnimData 0x213b68 (0x6f26b4: 64 x {trigger*, animNo}), the sigtrig records the slots point at (0x1c bytes: type, route, dist,
    model, x, y, z) and the events' selector / route / dist. Written to sig_NNN.json."""
    try:
        def u32(a): return struct.unpack("<I", os.pread(_FD[0], 4, a))[0]
        def i32(a): return struct.unpack("<i", os.pread(_FD[0], 4, a))[0]
        blob = {"sigChk": i32(0x6d26d8), "atsTop": i32(0x6d26dc), "SigEventTop": u32(0x6d2df4), "atsTmp": i32(0x6d2de0), "atsHit": i32(0x6d2de4),
                "atsChk": i32(0x6d2de8), "atsCTm": i32(0x6d2dec), "atsFrm": i32(0x6d2df0), "throughJsig": i32(0x6d2df8)}
        blob["SigEventTopInfo"] = ev_info(blob["SigEventTop"])
        # the group-0 event window around SigEventTop (the scan of setSigEventPointTop walks it by _RunDir * 0x24): the six events behind and the 24 ahead
        try:
            rd = struct.unpack("<i", os.pread(_FD[0], 4, 0x6f0458))[0]
            blob["runDir"] = rd
            win = []
            for k in range(-6, 24):
                ptr = (blob["SigEventTop"] + rd * 0x24 * k) & 0xffffffff
                raw = os.pread(_FD[0], 0x24, ptr)
                info = ev_info(ptr)
                win.append({"k": k, "ptr": ptr, "raw": raw.hex(), "info": info})
            blob["window"] = win
        except Exception as e:
            blob["windowErr"] = repr(e)
        recs = []
        raw = os.pread(_FD[0], 64 * 0x1c, 0x6d26e0)
        for i in range(64):
            w = struct.unpack_from("<7i", raw, i * 0x1c)
            rec ={"i": i, "slot": w[0], "kind": w[1], "f2": w[2], "f5": w[3], "f4": w[4], "chain": w[5], "ev": w[6] & 0xffffffff}
            if w[5] != 0:
                rec["evInfo"] = ev_info(w[6] & 0xffffffff)
                try:
                    rec["evRaw"] = os.pread(_FD[0], 0x24, w[6] & 0xffffffff).hex()   # the EVENT_TAG words: +0/+2 section shorts, +4 section index, +8 type
                except Exception:
                    pass
            recs.append(rec)
            if w[5] == 0:
                break
        blob["atsSig"] = recs
        sl = []
        sraw = os.pread(_FD[0], 64 * 8, 0x6f26b4)
        for i in range(64):
            tp, an = struct.unpack_from("<Ii", sraw, i * 8)
            if tp == 0 and an == 0:
                continue
            ent = {"slot": i, "trig": tp, "animNo": an}
            if tp > 0x10000:
                tw = struct.unpack("<iifi3f", os.pread(_FD[0], 28, tp))
                ent["rec"] = {"type": tw[0], "route": tw[1], "dist": tw[2], "model": tw[3], "xyz": list(tw[4:7])}
            sl.append(ent)
        blob["siganim"] = sl
        with open(os.path.join(OUT, "sig_%03d.json" % n), "w") as f:
            json.dump(blob, f)
        say("signals dumped (%d): sigChk %d atsTop %d, %d records, %d bridge slots" % (n, blob["sigChk"], blob["atsTop"], len(recs), len(sl)))
    except Exception as e:
        say("signal dump failed: %r" % (e,))

def dump_stations():
    """The runtime station table of the loaded map (trStInitMainStationTable 0x20ed5c output): _StationList.station_id (0x6ec138) -> _StationMax (0x6ec180)
    records of 0x500 bytes, the DGF_StationStatus block, and getStNameNo's chain (stAllData 0x6cbe38 / stationMax 0x6cbe3c: entry +0xc -> +0x14 -> row i * 0x28,
    int16 key). Written once per run to stations.json (hex) for the port of the station list."""
    try:
        def u32(a): return struct.unpack("<I", os.pread(_FD[0], 4, a))[0]
        def i32(a): return struct.unpack("<i", os.pread(_FD[0], 4, a))[0]
        tbl, nmax, stall, smax = u32(0x6ec138), i32(0x6ec180), u32(0x6cbe38), i32(0x6cbe3c)
        blob = {"tbl": tbl, "nmax": nmax, "stAll": stall, "smax": smax, "status": os.pread(_FD[0], 0x48, 0x6ec138).hex()}
        if 0 < nmax <= 40 and tbl > 0x10000:
            blob["stations"] = os.pread(_FD[0], nmax * 0x500, tbl).hex()
        if stall > 0x10000 and 0 < smax <= 64:
            ents = os.pread(_FD[0], smax * 0x10, stall)
            blob["stAllData"] = ents.hex()
            keys = []
            for i in range(smax):
                p1 = struct.unpack_from("<I", ents, i * 0x10 + 0xc)[0]
                p2 = u32(p1 + 0x14) if p1 > 0x10000 else 0
                keys.append(struct.unpack("<h", os.pread(_FD[0], 2, p2 + i * 0x28))[0] if p2 > 0x10000 else None)
            blob["keys"] = keys
        with open(os.path.join(OUT, "stations.json"), "w") as f:
            json.dump(blob, f)
        say("stations dumped: _StationMax %d, stationMax %d, keys %s" % (nmax, smax, blob.get("keys")))
    except Exception as e:
        say("stations dump failed: %r" % (e,))

def depart_and_capture():
    """The departure sequence at a leg start: N, EB, release, Return until the run is live (gc 1), capture the standstill, then P5."""
    global S_leg, cur_len, leg_no, life0
    key("0"); time.sleep((0.5) * TS)
    key("backslash"); time.sleep((0.5) * TS)
    for _ in range(9):
        key("bracketleft", 0.12); time.sleep((0.1) * TS)
    for _ in range(40):
        st = state()
        if st["gc"] == 1:
            break
        key("Return"); time.sleep((1.5) * TS)
    time.sleep((SHOT_GAP) * TS)
    s1 = state()
    if s1["gc"] == 3:                      # a Return after the run went live pauses; the pause menu resumes with Return
        key("Return"); time.sleep((2.0) * TS); s1 = state()
    new_len = s1["runDist"] + s1["distStop"]
    if cur_len is not None:
        S_leg += cur_len
    cur_len = new_len
    leg_no += 1
    if life0 is None:
        life0 = s1["life"]
        say("life at the first live frame: %d" % life0)
    say("leg %d start: S_leg=%.3f leg_len=%.3f %s" % (leg_no, S_leg, cur_len, fmt(s1)))
    list_dump("leg%d" % leg_no)
    if LEGSTART:
        capture("legstart", s1, S_leg + s1["runDist"])
    if leg_no == 1:
        dump_stations()
    key("5"); time.sleep((0.5) * TS)

# the first departure
if s["gc"] in (260, 262, 1, 3):
    depart_and_capture()
else:
    say("error: unexpected state after the start check: " + fmt(s)); sys.exit(7)
if not wait_for(lambda: state()["gc"] == 1, 60 * TS):
    say("warning: the run is not live after P5: " + fmt(state()))

# ---- drive: stop at every target; serve every scheduled station on the way ----
BMAX = int(os.environ.get("BMAX", "3"))   # never reach brake 8/9 above 8 km/h: that is the emergency brake (gc 517)
A_SERV = float(os.environ.get("ASERV", "4.0")); V_CRUISE = float(os.environ.get("VCRUISE", "63.5"))
stop_cap_leg = None
served_mark = -1e9; last_rd_leg = state()["runDist"]
stop_count = 0
t_drive = time.time()
while time.time() - t_drive < float(os.environ.get("ORIG_DRIVE_TMO", "20000")):
    s = state()
    if not alive():
        say("error: the game exited"); sys.exit(10)
    if KEEPLIFE and life0 is not None and 0 < s["life"] < life0 and s["gc"] != 517:
        write_i32(ADDR["life"][0], life0)
    if s["gc"] == 517:
        subprocess.run(["scrot", "-o", os.path.join(OUT, "gameover_%s.png" % TAG)], env=ENV, capture_output=True, timeout=30)
        say("error: gc=517 = Game Over (life exhausted) at runDist %.1f - aborting" % s["runDist"]); sys.exit(9)
    if s["gc"] == 3:
        key("Return"); say("gc=3 (pause menu) -> Return (resume)"); time.sleep((1.0) * TS); continue
    if s["gc"] == 0:
        key("Return"); say("gc=0 -> Return"); time.sleep((1.0) * TS); continue
    if s["gc"] in (260, 262):
        say("drive: departure state gc=%d - departure sequence" % s["gc"])
        depart_and_capture()
        for _ in range(15):
            if state()["gc"] == 1:
                break
            key("Return"); time.sleep((1.5) * TS)
        say("departure sequence done: " + fmt(state()))
        last_rd_leg = state()["runDist"]
        stop_count = 0
        continue
    if s["gc"] == 256 and s["speed"] < 0.05 and stop_cap_leg != leg_no:
        # the platform stop frame (gc 256 = the stop sequence, HUD-free camera as in the Yamanote 2054.78 capture): one scrot per leg before the Returns skip it
        stop_cap_leg = leg_no
        time.sleep((2.0) * TS)
        s_stop = state()
        capture("stop", s_stop, S_leg + s_stop["runDist"])
    if s["gc"] != 1 and s["speed"] < 0.05:
        # station stop result screens (gc 256, 1280, 516, 512 ...): Return skips them; the next leg then starts by itself
        key("Return"); say("gc=%d at standstill -> Return" % s["gc"]); time.sleep((2.0) * TS); continue
    v, n, b, rd_leg = s["speed"], s["notch"], s["brake"], s["runDist"]
    last_rd_leg = rd_leg
    p = S_leg + rd_leg
    fz = [f for f in FREEZES if f not in done_freeze and f > p - 0.3]
    if fz and v > 1.0 and (fz[0] - p) < 4.5:
        f = fz[0]; t0 = time.time(); pp = p
        while time.time() - t0 < 8.0:
            s2 = state(); pp = S_leg + s2["runDist"]
            if pp >= f or s2["gc"] != 1:
                break
            time.sleep(0.002)
        os.kill(PID, signal.SIGSTOP)
        time.sleep(0.4)                       # the last presented frame stays on the X screen
        s_pre = state()
        capture("freeze", s_pre, S_leg + s_pre["runDist"])
        os.kill(PID, signal.SIGCONT)
        done_freeze.add(f)
        continue
    pending = [t for t in TARGETS if t not in done_targets and t > p - 1.0]
    if not pending and not fz and STOP_AFTER_LAST and STN_MAX >= 99:
        say("all targets captured"); break
    T = pending[0] if pending else p + 1e6
    mark = p + s["distStop"]            # cumulative marker of the next scheduled stop
    stn = s["distStop"] > -1.5 and T > mark - 3.0 and abs(mark - served_mark) > 20.0
    if stn and served >= STN_MAX:
        say("station budget reached (%d)" % served); break
    Te = (mark - 0.2) if stn else T
    MARGIN = 0.3 if stn else 2.0; STOPTOL = 0.7 if stn else 3.0; VMIN = 3.0 if stn else 0.0
    rem = Te - p
    caps = [x for x in (s["lim"], s["atc"], s["limn"]) if 20.0 <= x <= 140.0]
    cap = (min(caps) - 1.5) if caps else V_CRUISE      # stay under the posted/ATC/announced limit (an ATC brake drains life)
    va = min(V_CRUISE, cap, math.sqrt(2 * A_SERV * max(rem - MARGIN, 0.0)))
    if rem > STOPTOL + 0.2: va = max(va, VMIN)
    act = ""
    if rem <= STOPTOL and v > 0.2 and v <= 8.0:
        key("bracketright", 0.12); act = "B+"
    elif rem <= STOPTOL and v > 8.0:
        key("backslash"); act = "EB"
    elif b > 0 and v < va * 0.95 and rem > 6.0:
        key("bracketleft", 0.12); act = "B-"      # power is locked out while a brake is applied: release first
    elif v < va - 1.0 and n < 5:
        key("5", 0.12); act = "P5"
    elif v > va + 0.6 and n > 0:
        key("0", 0.12); act = "N"
    elif v > va + 0.6 and b < (BMAX if v > 8.0 else 8):
        key("bracketright", 0.12); act = "B+"; time.sleep((1.5) * TS)
    elif v < va * 0.85 and b > 0:
        key("bracketleft", 0.12); act = "B-"
    say("t=%.1f p=%.2f %s T=%.1f stn=%d rem=%.2f va=%.2f lim=%.0f/%.0f/%.0f act=%s" % (
        time.time() - t_drive, p, fmt(s), T, stn, rem, va, s["lim"], s["atc"], s["limn"], act))
    if v < 0.05 and rem < (1.5 if stn else 6.0) and rem > -6.0:
        stop_count += 1
        if stop_count > 8 and not stn:
            time.sleep((SHOT_GAP) * TS)
            s1 = state()
            if s1["gc"] == 1 and s1["speed"] == 0.0:
                capture("mid", s1, S_leg + s1["runDist"])
                done_targets.add(T)
            stop_count = 0
        elif stop_count > 8:
            served_mark = mark; served += 1
            say("station stop reached at p=%.3f (distStop %.3f); waiting for the result screens" % (p, s["distStop"]))
            time.sleep((10) * TS)
            stop_count = 0
    else:
        stop_count = 0
    time.sleep((0.25) * TS)
if TLINE:
    time.sleep(float(os.environ.get("TLINE_TAIL", "0")))
say("end: captures %d, stations served %d, wall %.0f s" % (ncap, served, time.time() - t_run))
CAPS.close(); LOG.close()
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
