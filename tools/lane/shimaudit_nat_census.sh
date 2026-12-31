#!/bin/bash
# orig_nat_census.sh - NATURAL-DRIVE census driver (2026-11-12, local/research/natural_drive_census_2026-11-12.md): orig_route_census.sh with
#   (a) the frame gate in `sync1 1` + `drain 1` + `timeline 1` for the WHOLE run (ALL_SYNC=1, default): one CSV row per update step in $OUT/timeline.csv from the first live frame to the end
#       = the INPUT LOG of the original (the lever words notch / brake of every tick, the clock secs / tcnt, the position, the other trains), which the port replays (src/main.cpp DGF_LEVER_REPLAY);
#       ALL_SYNC=0 keeps the census plan (sync1 / timeline only near a capture),
#   (b) every key press logged with the logic tick (_SysCount 0x6f05a8 = the `sys` column of the timeline) of its key-down / key-up in $OUT/keys.jsonl (the Returns of the departure intros and result
#       screens are replayed in the port by DGF_KEYSCRIPT at the same ticks),
#   (c) the libc rand() stream logged per call (rand_log.so -> $OUT/rand.log, the stamp is `sys`),
#   (d) DENSE windows (DENSE=a:b[,a:b...], cumulative marker metres like FREEZE): the GL recorder logs EVERY frame's draw stream while the draws are swallowed (GLDT_SKIP_LOG: no rasteriser, no
#       geometry, no shot), frames are moved out of the ring to $OUT/dense/<k>/ while the window runs - the sequence test of the natural-drive census (the dynamic differences),
#   (e) its own lane directory ~/nat_lane (tools/lane/nat_deploy.sh) instead of the shared ~/cam_lane.
# --- orig_route_census.sh's header follows ---
# orig_route_census.sh - ALONG-ROUTE draw-stream census driver (2026-11-11, local/research/route_census_2026-11-11.md): orig_cam_sync.sh with
#   (a) freezes in EVERY leg (the gate rule is leg-relative: FREEZE markers are cumulative metres from the chip's first departure, rule = marker - S_leg),
#   (b) a FRAME-GATED STANDSTILL GL ring (sync1 + drain + arm, KEEP + 3 swaps, gate rule GEF rundist stops the process at a frame boundary, ring copy, SIGCONT) at every leg start (kind legstart, RING_LEGSTART=0 = scrot only)
#       and, with RING_STOP=1, at every platform stop (gc 256, kind stop; default scrot only),
#   (d) DEADLINE=<s> (default 2100) from the script start, boot and menus included: the drive loop, the approaches and the ring waits all stop there and the script exits cleanly,
#   (c) CHIP=<n> picks the route chip, i.e. where the run starts in the diagram (Yamanote 01: chips 0 / 1 / 2 start at the stations {7, 17, 0} of kDiagramRouteBoundary).
#   tools/lane/rpi5_orig.sh <wrapper exporting ORIG_TS=3 NEAR_M=60 [CREDITS=2000000 BUY=auto DIA=n] [CHIP=n]> TARGETS TAG LINE ROW 1 1 FREEZE
# orig_cam_sync.sh - MOVING frames of the ORIGINAL with the frame and the registers of the SAME logic frame (moving-frame camera audit, 2026-11-10).
# A copy of orig_route_multi_tko.sh whose FREEZE no longer sends SIGSTOP at an arbitrary moment and reads the live memory afterwards: the original is a
# three-stage pipeline (logic thread / AL draw thread / GL thread) and on the loaded RPi5 the registers read after a free-running freeze were 8 .. 10 update steps ahead of the presented picture
# (Osaka 32 p400: HUD stop distance 437 m against the register 434.8 m, Tokaido 44 p1300 561 against 558.6, i.e. 2.2 .. 2.4 m = 8 .. 9 steps at 60 km/h; with sync1 + drain the live memory is exactly 1 step ahead (Chuo 13: 0.308 m at 66 km/h);
# the old freezes therefore paired a picture with registers 2 m further on). Here the process runs under the frame gate (tools/lane/stop_gate.c built with
# tools/lane/cam_words.h = cam_gate.so, tools/lane/cam_deploy.sh): within NEAR_M metres of a freeze the plan switches to `sync1 1` (one update step per
# frame), `drain 1` (bounded pipeline) and `timeline 1` (one CSV row of the camera / physics registers per logic frame, $OUT/timeline.csv) and arms the GL
# ring (gldt_cam.so, GLDT_KEEP frames with the back buffer and every draw's uniforms); `rule GEF rundist <m>` stops the whole process right after the
# eglSwapBuffers of the first frame whose snapshot RunDist >= the freeze metre, so the scrot, the GL ring (copied to $OUT/gl/fzN/) and $OUT/stop.cur (the
# registers of THAT frame, taken at the end of its update) all belong to the same logic frame.
#   tools/lane/cam_deploy.sh; tools/lane/rpi5_orig.sh <wrapper with ORIG_TS=4 ...> TARGETS TAG LINE ROW 0 1 FREEZE      (FREEZE = marker metres of the FIRST leg)
# Only freezes in the first leg are supported (the rule compares the leg-relative RunDist). Give TARGETS a final mid-leg stop 40 m beyond the last freeze.
# --- the text below is orig_route_multi_tko.sh's ---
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
FRZ=${FRZ_OVR:-${7:--}}   # FRZ_OVR: the freeze list from the wrapper (a queued job keeps its command line, the wrapper file can still be edited)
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
    rm -f "$OUT/gl_arm" "$OUT/gl_skip"
    [ -n "${GLDT_OUT:-}" ] && [ -d "$GLDT_OUT" ] && rm -rf "$GLDT_OUT"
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
CL=${NAT_LANE:-$HOME/nat_lane}
[ -f "$CL/nat_gate.so" ] && [ -f "$CL/gldt_nat.so" ] && [ -f "$CL/rand_log.so" ] || { echo "run tools/lane/nat_deploy.sh first" >&2; exit 3; }
# the gate FIRST (it wraps the tracer's eglSwapBuffers), then the GL tracer, then the rand logger; the ring lives in /dev/shm (the RPi5 /tmp is a small tmpfs other sessions fill).
# GLDT_KEEP is 200 (the recorder's maximum): the capture rings copy only the newest RING_KEEP frames, the dense windows move the frames out before they age out of the 200.
export GLDT_SKIP="$OUT/gl_skip" GLDT_OUT=/dev/shm/dgf_nat_$TAG GLDT_ARM="$OUT/gl_arm" GLDT_KEEP=${GLDT_KEEP:-200} GLDT_GEO=1 GLDT_SHOT=1 GLDT_MINDRAWS=${GLDT_MINDRAWS:-100} GLDT_TEXDUMP=0 GLDT_SKIP_LOG=1
export RING_KEEP=${RING_KEEP:-8} RANDLOG_OUT="$OUT/rand.log"
rm -rf "$GLDT_OUT" "$GLDT_ARM" "$GLDT_SKIP"; mkdir -p "$GLDT_OUT"
rm -f "$OUT/plan.txt" "$OUT/stop.cur" "$OUT/timeline.csv" "$OUT/stamps.log"
printf 'mode stop\nsync1 0\ndrain 0\nfinish 0\ntimeline 0\n' > "$OUT/plan.txt"
DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    RGATE_DIR="$OUT" RGATE_NOAUDIO=1 env LD_PRELOAD="$CL/nat_gate.so:$CL/gldt_nat.so:$CL/rand_log.so" setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
# the game process appears only after run-dgf.sh execs ./dgf: on the loaded RPi5 that took longer than the old fixed 3 s (cams_t44b, 2026-11-10: empty DGF_PID, python crashed)
for i in $(seq 1 90); do pgrep -x dgf > /dev/null && break; sleep 1; done
sleep 2
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"
[ -s "$OUT/dgf.pid" ] || { echo "error: dgf did not start (see $OUT/game.log)" >&2; tail -5 "$OUT/game.log" >&2; exit 4; }

FREEZE=$FRZ TARGETS=$TARGETS LINE=$LINE ROW=$ROW LEGSTART=$LEGSTART DISP=$DISP OUT=$OUT TAG=$TAG DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import os, sys, time, struct, subprocess, math, json, signal, re, shutil
T_SCRIPT = time.time()
# CENSUS DEADLINE (seconds from the script start, boot and menu included): a hold of the original lock must stay well under 40 minutes (cams_c13b held it 51 minutes)
DEADLINE = float(os.environ.get("DEADLINE", "2100"))
def remaining():
    return DEADLINE - (time.time() - T_SCRIPT)

TS = float(os.environ.get("ORIG_TS", "2.0"))
KTS = TS    # the key hold scale: 1.0 once the draws are skipped (the game then runs close to real time: a 0.36 s hold is 20 game frames)
DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; TAG = os.environ["TAG"]
PID = int(os.environ["DGF_PID"])
TARGETS = sorted(float(x) for x in os.environ["TARGETS"].split(",") if x and x != "-")
LINE = int(os.environ["LINE"]); ROW = int(os.environ["ROW"]); LEGSTART = os.environ["LEGSTART"] == "1"
KEEPLIFE = os.environ.get("KEEPLIFE", "0") == "1"   # natural drive: no life pokes (the port would have to replay them)
LIFE_SET = int(os.environ.get("LIFE_SET", "0") or 0)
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
ADDR["sys"] = (0x6f05a8, "i")   # _SysCount (the motherTask logic tick): the stamp of keys.jsonl and of rand.log, the `sys` column of timeline.csv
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

KEYS = open(os.path.join(OUT, "keys.jsonl"), "a")
def sys_now():
    try:
        if _FD[0] is None:
            state()
        return struct.unpack("<i", os.pread(_FD[0], 4, 0x6f05a8))[0]
    except Exception:
        return None
def key(k, hold=0.15):
    tl_event("key " + k)
    # natural-drive census: the logic tick (_SysCount) of the key-down / key-up, the port replays the key at the same tick (DGF_KEYSCRIPT / DGF_LEVER_REPLAY)
    kr = {"t": round(time.time(), 3), "key": k, "sys_pre": sys_now()}
    try:
        _key_inner(k, hold)
    finally:
        kr["sys_post"] = sys_now()
        KEYS.write(json.dumps(kr) + "\n"); KEYS.flush()

def _key_inner(k, hold):
    # robust against a loaded lane: an xdotool call that times out is retried (the T44 run of the Tokaido / Osaka audit died on a keyup timeout at the station)
    for attempt in range(4):
        try:
            subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=20)
            time.sleep(hold * KTS)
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

# ---- menu navigation (as orig_physics_probe.sh: line keys, then the diagram row) ----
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
    try:   # a menu screenshot is not worth a run: scrot timed out at load 12 on the RPi5 (c3 hold, 2026-11-12)
        subprocess.run(["scrot", "-o", os.path.join(OUT, "nav_%s.png" % name)], env=ENV, capture_output=True, timeout=30)
    except subprocess.TimeoutExpired:
        say("nav shot %s timed out" % name)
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
# SHIM AUDIT (2026-11-13): LIFE_PRE=<n> keeps the life cell at n until the first live frame (the harness' intro keys cost life points before the run is live: hold shimaudit_c13_stop_unpatched reached its first
# live frame at life 0 = a natural game over of a STANDING train). A pre-live keeper only; after the first live frame KEEPLIFE (or nothing) rules. Default off.
LIFE_PRE = int(os.environ.get("LIFE_PRE", "0") or 0)
if LIFE_PRE:
    import threading
    def _lifepre():
        fd = os.open("/proc/%d/mem" % PID, os.O_RDWR)
        while os.path.isdir("/proc/%d" % PID) and life0 is None:
            try:
                v = struct.unpack("<i", os.pread(fd, 4, 0x6d3300))[0]
                m = struct.unpack("<i", os.pread(fd, 4, 0x6d74d4))[0]
                g = struct.unpack("<I", os.pread(fd, 4, 0x6d74cc))[0]
                if 0 < v < LIFE_PRE and m != 2 and g != 517:
                    os.pwrite(fd, struct.pack("<i", LIFE_PRE), 0x6d3300)
            except Exception:
                pass
            time.sleep(0.02)
    threading.Thread(target=_lifepre, daemon=True).start()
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

def capture(kind, s_pre, p, extra=None):
    """scrot + registers before/after; p = cumulative marker metres of the registers read before the scrot."""
    global ncap
    png = os.path.join(OUT, "cap_%03d_%s_p%.0f.png" % (ncap, kind, p))
    for _try in range(3):   # retried: scrot can time out on a loaded lane
        try:
            subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=60)
            break
        except subprocess.TimeoutExpired:
            say("scrot timed out (attempt %d)" % _try)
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
    if extra:
        rec.update(extra)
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

def dump_event_lists(tag):
    """The runtime event lists of the loaded map (event-system study 2026-11-12): the game / sound / effect / taikou group lists (_EventGameList 0x6d30d0 .. _EventTaikouList 0x6d30dc) and the main
    list (_EventList 0x6d30e0), each _Event*Max + 1 records of 0x24 bytes (+0 / +2 shorts, +4 section_index_or_use, +8 type, +0xc aux, +0x10 dispatch class, +0x14 dispatch id, +0x18 pos, +0x1c distance to
    the section end, +0x20 source RAIL_TRIG*), written to evlists_<tag>.json (hex), with the five cursor sets of the moment (0x6d310c .. 0x6d3144), _NowSection 0x6ec174 and _RunDir 0x6f0458."""
    try:
        def u32(a): return struct.unpack("<I", os.pread(_FD[0], 4, a))[0]
        def i32(a): return struct.unpack("<i", os.pread(_FD[0], 4, a))[0]
        blob = {"tag": tag, "nowSection": i32(0x6ec174), "runDir": i32(0x6f0458), "lists": {}}
        names = ["game", "sound", "effect", "taikou", "main"]
        for k, nm in enumerate(names):
            base = u32(0x6d30d0 + 4 * k)
            nmax = i32(0x6d30f8 + 4 * k)
            ent = {"base": base, "max": nmax}
            if base > 0x10000 and 0 < nmax <= 4000:
                ent["hex"] = os.pread(_FD[0], (nmax + 1) * 0x24, base).hex()
            blob["lists"][nm] = ent
        blob["cursors"] = {nm: [u32(a + 4 * k) for k in range(5)] for nm, a in (("point", 0x6d310c), ("point1000", 0x6d3120), ("back", 0x6d3134))}
        with open(os.path.join(OUT, "evlists_%s.json" % tag), "w") as f:
            json.dump(blob, f)
        say("event lists dumped (%s): max %s nowSection %d" % (tag, [blob["lists"][nm]["max"] for nm in names], blob["nowSection"]))
    except Exception as e:
        say("event lists dump failed: %r" % (e,))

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
    if C3_N > 0:
        c3_capture()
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
        if LIFE_SET and s1["life"] < LIFE_SET:
            # LIFE_SET=<n>: the late-departure penalties of a slow departure intro (-20 per 300 ticks while the Returns wait on the loaded lane: hold swf_o33_s2 reached its first live frame at life 20 and
            # ended in Game Over at 1 222 m) are undone before the first live frame; the timeline rows carry the restored life from this frame on (the port pins life per row, DGF_LIFE_PIN)
            write_i32(ADDR["life"][0], LIFE_SET)
            s1 = state()
        life0 = s1["life"]
        say("life at the first live frame: %d" % life0)
    say("leg %d start: S_leg=%.3f leg_len=%.3f %s" % (leg_no, S_leg, cur_len, fmt(s1)))
    if LEGSTART:
        if os.environ.get("RING_LEGSTART", "1") != "1" or not standstill_ring("legstart", "ls%d" % leg_no):
            capture("legstart", s1, S_leg + s1["runDist"])
    if leg_no == 1:
        dump_stations()
    dump_event_lists("leg%d" % leg_no)
    key("5"); time.sleep((0.5) * TS)
    for fr in FRACS:
        if leg_no < FRAC_LEG0:
            continue   # FRAC_LEG0=2: the fractional freezes start with leg 2 (leg 1 has explicit FRZ_OVR metres)
        fm = round(S_leg + fr * cur_len, 1)
        if fm not in FREEZES:
            FREEZES.append(fm)
    install_pre_rules()

def tline_sampler():
    """TLINE=1: every ~0.2 s the clock words, the game state and the other-train slots 1..3 (riltrain 0x6d1618, 0x74 bytes each) into timeline.jsonl."""
    import threading
    def run():
        while alive():
            try:
                st = state()
                raw = os.pread(_FD[0], 0x74 * 4, 0x6d1618)
                slots = []
                for k in range(1, 4):
                    w = raw[k * 0x74:(k + 1) * 0x74]
                    idx, neg, mode = struct.unpack_from("<iii", w, 0)
                    speed, pa, pb, cum = struct.unpack_from("<ffff", w, 0x10)
                    accel = struct.unpack_from("<f", w, 0x24)[0]
                    rs = struct.unpack_from("<i", w, 0x28)[0]
                    rid, rd = struct.unpack_from("<if", w, 0x58)
                    tt = struct.unpack_from("<i", w, 0x70)[0]
                    slots.append([k, idx, neg, mode, rs, round(speed, 5), round(pb, 5), round(cum, 3), round(accel, 3), rid, round(rd, 3), tt])
                TLF.write(json.dumps({"t": round(time.time(), 3), "gc": st["gc"], "mode": st["mode"], "secs": st["secs"], "tcnt": st["tcnt"],
                                      "runDist": round(st["runDist"], 3), "speed": round(st["speed"], 3), "slots": slots}) + "\n"); TLF.flush()
            except Exception as ex:
                TLF.write(json.dumps({"t": round(time.time(), 3), "err": str(ex)}) + "\n"); TLF.flush()
            time.sleep(0.2)
    th = threading.Thread(target=run, daemon=True)
    th.start()

# ---- the frame gate (tools/lane/stop_gate.c + cam_words.h): plan file, stop handling, GL ring copy ----
GDIR = OUT
GLDT_OUT = os.environ.get("GLDT_OUT", "")
GL_ARM = os.path.join(OUT, "gl_arm")
GL_SKIP = os.path.join(OUT, "gl_skip")
# CENSUS SKIP MODE (GLDT_SKIP, tools/gldraw_trace.c): while $OUT/gl_skip exists the recorder swallows every glDrawArrays / glDrawElements, so the original runs near real time
# instead of ~1 logic frame per second under software GL; it is removed (frames drawn for real) around every capture. SKIP=0 disables the mode.
SKIP_MODE = os.environ.get("SKIP", "1") == "1"
# FRAC=0.5[,0.8]: every leg gets a freeze at that fraction of its marker-to-marker length (known at the leg start), so a chip session needs no hand-picked metres; MAX_LEGS ends the
# session after that many legs (the end of a chip's route would otherwise leave the driver pressing Return in the menus until the deadline)
FRACS = [float(x) for x in os.environ.get("FRAC", "").split(",") if x.strip()]
MAX_LEGS = int(os.environ.get("MAX_LEGS", "999"))
FRAC_LEG0 = int(os.environ.get("FRAC_LEG0", "1"))
# station stops in the skip mode (the game runs at about real time, the key presses are coarse): a stop up to STN_OVER m past the mark still counts as the stop (the first Chuo hold stopped 7 m short, crept on, overshot by 3.5 m, lost the station and ran 25 km), the brake is applied from STN_TOL m before the mark
STN_OVER = float(os.environ.get("STN_OVER", "7.0")); STN_TOL = float(os.environ.get("STN_TOL", "1.5"))
PREM = float(os.environ.get("PREM", "6"))   # metres before a freeze at which the gate stops the game once so that the driver can switch the real drawing + sync1 on
def skip_on():
    global KTS
    if SKIP_MODE:
        open(GL_SKIP, "w").close()
        KTS = 1.0
        SKIP_T[0] = time.time()
SKIP_T = [0.0]
def skip_off():
    global KTS
    KTS = TS
    try:
        os.unlink(GL_SKIP)
    except OSError:
        pass
NEAR_M = float(os.environ.get("NEAR_M", "30"))        # sync1 / drain / timeline and the GL ring are switched on this many metres before a freeze
NEAR_TMO = float(os.environ.get("NEAR_TMO", "900"))   # wall seconds the approach to one freeze may take (the original renders a few frames per second)
LAST_SEQ = [0]
PLAN_BASE = ["mode stop"]
# C3_N=<n> (Chuo 13 start-frame investigation, default off): a GATED standstill frame (scrot + GL ring + registers) at the n-th logic frame after the startMapFunc StationStart 4 edge (the
# departure, `arm sMode 4`; N = 0 is the first row with sMode 4, the port's sMode-4 start): the plan carries `arm sMode 4 <tok>`, `glarm 14`, `rule EV <n-14> c3pre gl` (the driver switches the
# rasteriser on and resumes) and `rule EV <n> c3a gl` (the stop that gate_stop_handler captures, kind legstart). Use it with LEGSTART=0. ALL_SYNC=1 gives the timeline rows of the whole intro.
C3_N = int(os.environ.get("C3_N", "0"))
# C3_KEYS=<n>:<key>[:<hold s>],... (with C3_N): the driver presses <key> (xdotool, held <hold> s, default 0.15) at the stop of the gate rule `EV <n>` (n logic frames after the departure edge): a SCRIPTED harness
# (the Chuo 13 c13_c1 frame came from a Return that landed in the first live frames: pause menu, horn, HUD timers running under the frozen clock).
C3_KEYS = []
for _x in os.environ.get("C3_KEYS", "").split(","):
    if _x.strip():
        _p = _x.split(":")
        C3_KEYS.append((int(_p[0]), _p[1], float(_p[2]) if len(_p) > 2 else 0.15))
if C3_N > 0:
    PLAN_BASE += ["arm sMode 4 61", "glarm 14", "rule EV %d c3pre gl" % (C3_N - 14), "rule EV %d c3a gl" % C3_N]
    PLAN_BASE += ["rule EV %d c3k%d" % (kn, ki) for ki, (kn, kk, kh) in enumerate(C3_KEYS)]

def c3_capture():
    """C3_N: handle the two stops of the plan (c3pre: rasteriser on + resume; c3a: the capture). True when the capture was taken."""
    t0 = time.time()
    pre = False
    while time.time() - t0 < min(900.0, max(remaining(), 1.0)):
        if proc_state() in ("T", "t"):
            cur = read_stop()
            mk = re.match(r"c3k(\d+)$", str(cur.get("tag", ""))) if cur else None
            if mk and cur.get("seq") != LAST_SEQ[0]:
                LAST_SEQ[0] = cur.get("seq")
                kn, kk, kh = C3_KEYS[int(mk.group(1))]
                all_threads_stopped()
                os.kill(PID, signal.SIGCONT)
                key(kk, kh)
                s_k = state()
                say("c3k%s: key %s after logic frame %s (stop at EV %d): %s" % (mk.group(1), kk, cur.get("frame"), kn, fmt(s_k)))
                continue
        if not pre and proc_state() in ("T", "t"):
            cur = read_stop()
            if cur and cur.get("seq") != LAST_SEQ[0] and cur.get("tag") == "c3pre":
                LAST_SEQ[0] = cur.get("seq")
                all_threads_stopped()
                skip_off()
                os.kill(PID, signal.SIGCONT)
                pre = True
                say("c3pre stop at logic frame %s (sMode %s): rasteriser on, resumed" % (cur.get("frame"), cur.get("w_sMode")))
                continue
        if gate_stop_handler("c3a", "legstart", 0.0):
            skip_on()
            say("c3a captured")
            return True
        if not alive():
            break
        time.sleep(0.01)
    say("c3a NOT captured")
    return False
# STOPWIN=<ev>,<ev>,... (stop-window census, 2026-11-12, local/research/stop_weather_fade_census_2026-11-12.md): at every platform stop of the hold (STOPWIN_LEGS=1,2 restricts it) a frame-gated GL ring
# at each listed logic frame EV counted from the judged frame (GameCondition bit 0x100 rises: ev 0 = the last Run frame; the station-stop chain of local/research/station_stop_chain_2026-10-27.md: 1..178 standstill
# with the HUD, 179..289 wide view and fade, 290.. the replay clip of the stop (ViewType 4, exterior camera) with the grade panel, ..1390 exit, then the next leg's departure intro). The plan carries
# `arm gc 0x100 <token>`, `glarm K` and per ring two gate rules (swp<leg>_<i>: K frames before = the rasteriser on, resume; swa<leg>_<i>: the stop that gate_stop_handler captures, kind stopwin).
# No Return is pressed during the window until the last ring is taken (the walk runs by itself: a 300-frame wait ends the grade panel); use RING_STOP=0 with it and MAX_LEGS = stops + 1.
SW_EVS = sorted(int(_x) for _x in os.environ.get("STOPWIN", "").split(",") if _x.strip())
SW_PRE = int(os.environ.get("STOPWIN_PRE", "14"))
SW_LEGS = set(int(_x) for _x in os.environ.get("STOPWIN_LEGS", "").split(",") if _x.strip())
SW_DONE = {}
SW_T0 = {}
SW_GOT = {}
SW_EXIT = [False]
SW_EXIT_LEG = int(os.environ.get("STOPWIN_EXIT_LEG", "0") or 0)   # the hold ends cleanly once the rings of this leg's stop window are taken (the last stop of a chip: the run ends there, a driver that kept pressing Return in the menus would hold the lock to the deadline)
def sw_active(leg):
    return bool(SW_EVS) and (not SW_LEGS or leg in SW_LEGS)
def sw_plan_lines():
    if not SW_EVS:
        return []
    L = max(leg_no, 1)
    if not sw_active(L):
        return []
    out = ["arm gc 0x100 %d" % (300 + L)]
    for i, n in enumerate(SW_EVS):          # no `gl` flags / glarm: the driver owns the GL arm file (the gate would unlink it between the rings and at the re-arm)
        out.append("rule EV %d swp%d_%d" % (max(n - SW_PRE, 1), L, i))
        out.append("rule EV %d swa%d_%d" % (n, L, i))
    return out
def sw_hold(leg):
    """True while the stop window of this leg still has rings to take (no Return may skip the walk) and has not been running for more than SW_TMO wall seconds."""
    if not sw_active(leg) or SW_DONE.get(leg):
        return False
    t0 = SW_T0.setdefault(leg, time.time())
    if not SW_GOT.get(leg) and time.time() - t0 > float(os.environ.get("STOPWIN_ARM_TMO", "45")):
        return False   # no ring rule has fired 45 s into the standstill: the arming failed, the walk is skipped by Returns as before
    return time.time() - t0 < float(os.environ.get("STOPWIN_TMO", str(200 + 45 * len(SW_EVS))))
def handle_stopwin():
    """A gate stop tagged swp<leg>_<i> (rasteriser on, resume) or swa<leg>_<i> (the ring capture, then the rasteriser off again). True when handled."""
    if proc_state() not in ("T", "t"):
        return False
    cur = read_stop()
    if not cur or cur.get("seq") == LAST_SEQ[0]:
        return False
    m = re.match(r"sw([pa])(\d+)_(\d+)$", str(cur.get("tag", "")))
    if not m:
        return False
    kind, L, i = m.group(1), int(m.group(2)), int(m.group(3))
    SW_GOT[L] = True
    if kind == "p":
        LAST_SEQ[0] = cur.get("seq")
        all_threads_stopped()
        skip_off()
        open(GL_ARM, "w").close()
        os.kill(PID, signal.SIGCONT)
        say("stopwin %d.%d pre-stop at logic frame %s (ev %s, gc %s): rasteriser on, ring armed, resumed" % (L, i, cur.get("frame"), cur.get("ev"), cur.get("w_gc")))
        return True
    ok = gate_stop_handler("swa%d_%d" % (L, i), "stopwin", 0.0)
    if ok:
        try:
            os.unlink(GL_ARM)
        except OSError:
            pass
        skip_on()
        if i == len(SW_EVS) - 1:
            SW_DONE[L] = True
            if SW_EXIT_LEG and L >= SW_EXIT_LEG:
                SW_EXIT[0] = True
        say("stopwin %d.%d captured (ev %d)" % (L, i, SW_EVS[i]))
    return ok
# DENSE=a:N[,a:N...] (natural-drive census): from the cumulative marker metre a the recorder logs N consecutive frames (ticks) with the draws swallowed (GLDT_SKIP_LOG); a window must not
# overlap a FREEZE / ring capture (those switch the drawing on). Frames are moved to $OUT/dense/w<k>/ by a mover thread while the window runs and gzipped afterwards.
DENSE = []
for _x in os.environ.get("DENSE", "").split(","):
    if ":" in _x:
        _a, _n = _x.split(":", 1)
        DENSE.append((float(_a), int(float(_n))))
dense_started = set()
dense_done = set()
dense_state = {"active": None}

def pre_rules():
    """The `pre<n>` gate rules of every undone freeze of the CURRENT leg (leg-relative rundist = marker - S_leg - PREM). ALL of them are installed at the leg start: the gate stops the
    game exactly PREM metres before each freeze whatever the driver is doing, so a driver that stalls for seconds in an xdotool call (the first skip-mode hold lost freezes 600 and 1200 that
    way: the train covers 17 m per second of wall time) can no longer miss one; the game stays stopped until the driver handles the stop."""
    out = []
    for wi, (wa, wn) in enumerate(DENSE):
        if wi not in dense_started and cur_len is not None and S_leg <= wa < S_leg + cur_len - 2.0:
            out.append("rule GEF rundist %.3f dn%d" % (wa - S_leg, wi))
    for fi, f in enumerate(FREEZES):
        if f in done_freeze:
            continue
        if SKIP_MODE and cur_len is not None and S_leg < f < S_leg + cur_len - 2.0:
            out.append("rule GEF rundist %.3f pre%d" % (f - S_leg - PREM, fi))
    return out

def install_pre_rules():
    if SKIP_MODE:
        write_plan(False, pre_rules())
        skip_on()

def handle_pre_stop():
    """A gate stop tagged pre<n>: real drawing + ring arming + sync1 on, rule fz<n>, resume, then run into the freeze (the last frames of the ring are drawn for real). True when handled."""
    if proc_state() not in ("T", "t"):
        return False
    cur = read_stop()
    if not cur or cur.get("seq") == LAST_SEQ[0]:
        return False
    md = re.match(r"dn(\d+)$", str(cur.get("tag", "")))
    if md:
        return dense_start(int(md.group(1)), cur)
    m = re.match(r"pre(\d+)$", str(cur.get("tag", "")))
    if not m:
        return False
    fi = int(m.group(1))
    f = FREEZES[fi]
    LAST_SEQ[0] = cur.get("seq")
    all_threads_stopped()
    skip_off()
    open(GL_ARM, "w").close()
    write_plan(True, ["rule GEF rundist %.3f fz%d" % (f - S_leg, fi)])
    os.kill(PID, signal.SIGCONT)
    say("pre-stop pre%d at snapshot rundist %s: real drawing + sync1 on" % (fi, cur.get("w_rundist")))
    t0 = time.time()
    handled = False
    t_key = 0.0
    while time.time() - t0 < min(NEAR_TMO, max(remaining(), 1.0)):
        if freeze_stop_handler(fi, f):
            handled = True
            break
        sn = state()
        if not alive() or sn["gc"] != 1:
            break
        if time.time() - t_key > 6.0 * TS / 3.0 and sn["speed"] < V_CRUISE - 4.0:   # the same minimal governor as the old approach
            if sn["brake"] > 0:
                key("bracketleft", 0.12); t_key = time.time(); say("near: released the brake (%s)" % fmt(sn))
            elif sn["notch"] < 5:
                key("5", 0.12); t_key = time.time(); say("near: power (%s)" % fmt(sn))
        time.sleep(0.01)
    try:
        os.unlink(GL_ARM)
    except OSError:
        pass
    done_freeze.add(f)
    say("freeze %d (%.1f m) %s after %.0f s" % (fi, f, "captured" if handled else "NOT captured", time.time() - t0))
    install_pre_rules()
    return True

ALL_SYNC = os.environ.get("ALL_SYNC", "1") == "1"
def dense_start(wi, cur):
    """The gate stopped the process at the start rule dn<wi> of a dense window: arm the recorder (the skip file stays: GLDT_SKIP_LOG logs the draw stream and swallows the draws), start the
    mover thread that takes the frames out of the ring and counts them, SIGCONT."""
    import threading
    LAST_SEQ[0] = cur.get("seq")
    all_threads_stopped()
    wa, wn = DENSE[wi]
    ddir = os.path.join(OUT, "dense", "w%d" % wi)
    os.makedirs(ddir, exist_ok=True)
    with open(os.path.join(ddir, "start_stop.json"), "w") as f:
        json.dump(cur, f)
    dense_started.add(wi)
    open(GL_ARM, "w").close()
    dense_state["active"] = wi
    def mover():
        try:
            mover_body()
        except Exception as ex:
            import traceback
            say("dense mover crashed: %r %s" % (ex, traceback.format_exc().replace("\n", " | ")))
            try:
                os.unlink(GL_ARM)
            except OSError:
                pass
            dense_state["active"] = None
    stage = GLDT_OUT.rstrip("/") + "_stage_w%d" % wi
    os.makedirs(stage, exist_ok=True)
    def mover_body():
        # Two stages: (1) frames leave the recorder's ring by RENAME inside /dev/shm into a staging directory (instant: the first version copied to the SD card, fell behind the recorder's
        # 200-frame ring and lost frames, the second raised FileNotFoundError when the ring evicted a file between exists() and move()), (2) a compressor thread gzips every staged frame
        # (gzip -1) onto the SD card and removes it.
        moved = 0
        first = None
        stop_c = [False]
        def compressor():
            while True:
                try:
                    names = sorted(os.listdir(stage))
                except Exception:
                    names = []
                done_any = False
                for nm in names:
                    if nm.endswith(".gz") or nm.endswith(".tmp"):
                        continue
                    src = os.path.join(stage, nm)
                    try:
                        subprocess.run(["nice", "-n", "10", "gzip", "-1", "-f", src], check=True, timeout=120)
                        shutil.move(src + ".gz", os.path.join(ddir, nm + ".gz"))
                        done_any = True
                    except Exception as ex:
                        say("dense compressor: %r on %s" % (ex, nm))
                if stop_c[0] and not done_any:
                    return
                if not done_any:
                    time.sleep(0.3)
        ct = threading.Thread(target=compressor, daemon=True)
        ct.start()
        while alive() and moved < wn:
            time.sleep(0.2)
            try:
                nums = sorted(int(m.group(1)) for m in (re.match(r"fr_(\d+)\.jsonl$", x) for x in os.listdir(GLDT_OUT)) if m)
            except Exception:
                continue
            for k in nums[:-3]:
                if moved >= wn:
                    break
                ok = False
                for pre in ("fr_%d.jsonl", "geo_%d.bin", "shot_%d.ppm"):
                    fn = os.path.join(GLDT_OUT, pre % k)
                    try:
                        os.replace(fn, os.path.join(stage, pre % k))
                        ok = ok or pre.startswith("fr_")
                    except FileNotFoundError:
                        pass
                if not ok:
                    continue   # evicted from the ring before we got to it (counted as a lost frame: the index records first_frame and moved)
                if first is None:
                    first = k
                moved += 1
                if moved >= wn:
                    # the window is complete: stop recording
                    try:
                        os.unlink(GL_ARM)
                    except OSError:
                        pass
        stop_c[0] = True
        ct.join(timeout=600)
        with open(os.path.join(ddir, "index.json"), "w") as f:
            json.dump({"wi": wi, "a": wa, "n": wn, "moved": moved, "first_frame": first}, f)
        dense_done.add(wi)
        dense_state["active"] = None
        say("dense window %d: %d frames moved, first recorder frame %s" % (wi, moved, first))
    threading.Thread(target=mover, daemon=True).start()
    os.kill(PID, signal.SIGCONT)
    say("dense window %d start at marker %.1f (%d frames) at snapshot rundist %s" % (wi, wa, wn, cur.get("w_rundist")))
    install_pre_rules()
    return True

def write_plan(near, rules):
    if ALL_SYNC:
        near = True   # natural-drive census: every tick of the run is a timeline row (the input log), one update step per frame
    lines = PLAN_BASE + sw_plan_lines() + (["sync1 1", "drain 1", "finish 0", "timeline 1"] if near else ["sync1 0", "drain 0", "finish 0", "timeline 0"]) + rules
    tmp = os.path.join(GDIR, "plan.tmp")
    with open(tmp, "w") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(tmp, os.path.join(GDIR, "plan.txt"))
    say("plan: near=%d rules=%s" % (near, rules))

def proc_state():
    try:
        with open("/proc/%d/stat" % PID) as f:
            return f.read().rsplit(")", 1)[1].split()[0]
    except Exception:
        return None

def read_stop():
    try:
        with open(os.path.join(GDIR, "stop.cur")) as f:
            line = f.read().strip()
    except Exception:
        return None
    d = {}
    for kv in line.split():
        if "=" in kv:
            k, v = kv.split("=", 1)
            d[k] = v
    for k in list(d):
        if k != "tag":
            try:
                d[k] = int(d[k])
            except ValueError:
                try:
                    d[k] = float(d[k])
                except ValueError:
                    pass
    return d

def gl_copy_ring(tag):
    """Copy the GL tracer ring (the last GLDT_KEEP recorded frames: fr_N.jsonl, geo_N.bin, shot_N.ppm) of the stopped process to $OUT/gl/<tag>/ (gzip -1)."""
    dst = os.path.join(OUT, "gl", tag)
    os.makedirs(dst, exist_ok=True)
    res = {"dir": dst}
    try:
        with open(os.path.join(GLDT_OUT, "frames.log")) as f:
            lines = f.readlines()
        open(os.path.join(dst, "frames_tail.txt"), "w").write("".join(lines[-24:]))
        res["frames_tail"] = [ln.strip() for ln in lines[-10:]]
    except Exception as ex:
        res["frames_err"] = str(ex)
    n = 0
    ring_keep = int(os.environ.get("RING_KEEP", "8"))
    nums = sorted(int(m.group(1)) for m in (re.match(r"fr_(\d+)\.jsonl$", f) for f in os.listdir(GLDT_OUT)) if m)
    keep_nums = set(nums[-ring_keep:])
    for nm in sorted(os.listdir(GLDT_OUT)):
        m = re.match(r"(?:fr|geo|shot)_(\d+)\.", nm)
        if m and int(m.group(1)) in keep_nums:
            subprocess.run(["cp", os.path.join(GLDT_OUT, nm), dst], check=False)
            n += 1
    subprocess.run("gzip -1 -f %s/fr_*.jsonl %s/geo_*.bin %s/shot_*.ppm 2>/dev/null" % (dst, dst, dst), shell=True, check=False)
    res["files"] = n
    return res

def gate_stop_handler(tag, kind, f, idx=0):
    """If the gate stopped the process at the freeze rule fz<idx>: scrot, registers, GL ring copy, SIGCONT. True when handled."""
    if proc_state() not in ("T", "t"):
        return False
    cur = read_stop()
    if not cur or cur.get("seq") == LAST_SEQ[0] or cur.get("tag") != tag:
        return False
    LAST_SEQ[0] = cur.get("seq")
    t0 = time.time()
    for _ in range(300):                      # every thread must be in the stopped state before the grab
        ok = True
        for t in os.listdir("/proc/%d/task" % PID):
            try:
                with open("/proc/%d/task/%s/stat" % (PID, t)) as fh:
                    if fh.read().rsplit(")", 1)[1].split()[0] not in ("T", "t", "Z"):
                        ok = False
                        break
            except Exception:
                pass
        if ok:
            break
        time.sleep(0.005)
    time.sleep(0.1)                           # the X server finishes the swap's PutImage
    snap = {k[2:]: v for k, v in cur.items() if k.startswith("w_")}
    s_pre = state()
    extra = {"gate": {"seq": cur.get("seq"), "swapno": cur.get("swapno"), "frame": cur.get("frame"), "lag": cur.get("lag"), "tag": cur.get("tag"),
                      "snapshot": snap, "live": {k: s_pre.get(k) for k in ("runDist", "speed", "secs", "tcnt", "runRoute", "runRouteDist", "distStop")}}}
    extra["gl"] = gl_copy_ring(tag)
    capture(kind, s_pre, S_leg + s_pre["runDist"], extra)
    say("GATE STOP %s (%s) at %.1f m: swap %s logic frame %s lag %s: snapshot rundist %s speed %s | live runDist %.3f | stopped for %.1f s" % (
        tag, kind, f, cur.get("swapno"), cur.get("frame"), cur.get("lag"), snap.get("rundist"), snap.get("speed"), s_pre["runDist"], time.time() - t0))
    os.kill(PID, signal.SIGCONT)
    t1 = time.time()
    while time.time() - t1 < 3 and proc_state() in ("T", "t"):
        time.sleep(0.002)
    return True


def freeze_stop_handler(idx, f):
    return gate_stop_handler("fz%d" % idx, "freeze", f, idx)

def all_threads_stopped(timeout=30.0):
    t0 = time.time()
    while time.time() - t0 < timeout:
        ok = True
        for t in os.listdir("/proc/%d/task" % PID):
            try:
                with open("/proc/%d/task/%s/stat" % (PID, t)) as fh:
                    if fh.read().rsplit(")", 1)[1].split()[0] not in ("T", "t", "Z"):
                        ok = False
                        break
            except Exception:
                pass
        if ok:
            return True
        time.sleep(0.005)
    return False

def standstill_ring(kind, tag):
    """CENSUS (2026-11-11): a STANDSTILL frame with its GL ring, FRAME-GATED like the freezes (a bare SIGSTOP pairs the picture with registers several steps apart,
    and at a platform the other trains, the passengers, the sky phase and the clock keep moving): the plan switches to sync1 / drain / timeline, the ring is armed,
    KEEP + 3 swaps present, then `rule GEF rundist <live runDist - 0.5> <tag>` stops the whole process at the next frame boundary (the RunDist of a standing cab
    is constant, so the rule fires at once); the stop is handled like a freeze (scrot, snapshot, ring copy, SIGCONT) and carries gate.snapshot. Returns True when captured."""
    keep = int(os.environ.get("RING_KEEP", "8"))
    def nswaps():
        try:
            with open(os.path.join(GLDT_OUT, "frames.log")) as fh:
                return sum(1 for _ in fh)
        except Exception:
            return 0
    write_plan(True, [])
    skip_off()
    open(GL_ARM, "w").close()
    n0 = nswaps()
    t0 = time.time()
    while nswaps() < n0 + keep + 3 and time.time() - t0 < min(120 * TS, max(remaining(), 1.0)):
        time.sleep(0.3)
    rd = state()["runDist"]
    write_plan(True, ["rule GEF rundist %.3f %s" % (rd - 0.5, tag)])
    handled = False
    while time.time() - t0 < min(240 * TS, max(remaining(), 1.0)):
        if gate_stop_handler(tag, kind, S_leg + rd):
            handled = True
            break
        if not alive():
            break
        time.sleep(0.01)
    try:
        os.unlink(GL_ARM)
    except OSError:
        pass
    write_plan(False, [])
    skip_on()
    say("standstill ring %s (%s): %s after %.1f s" % (kind, tag, "captured" if handled else "NOT captured", time.time() - t0))
    return handled

# the first departure
if TLINE:
    state()
    tline_sampler()
write_plan(False, [])   # ALL_SYNC: the timeline starts here (the start check is over)
skip_on()               # the departure intro / door-close wait run without the rasteriser too (the ring of the leg start switches it off for its frames)
if s["gc"] in (260, 262, 1, 3):
    depart_and_capture()
else:
    say("error: unexpected state after the start check: " + fmt(s)); sys.exit(7)
if not wait_for(lambda: state()["gc"] == 1, 60 * TS):
    say("warning: the run is not live after P5: " + fmt(state()))
skip_on()

# ---- drive: stop at every target; serve every scheduled station on the way ----
BMAX = int(os.environ.get("BMAX", "3"))   # never reach brake 8/9 above 8 km/h: that is the emergency brake (gc 517)
A_SERV = float(os.environ.get("ASERV", "4.0")); V_CRUISE = float(os.environ.get("VCRUISE", "63.5"))
NOBRAKE_M = float(os.environ.get("NOBRAKE_M", "0"))
# SHIM AUDIT (2026-11-13): LIFE0_AT_M=<cumulative marker metres> writes life = 0 once the live train passes that position (a MOVING game over); the game then runs LIFE0_HOLD seconds
# (the gate logs every tick) before the hold ends cleanly. Use with KEEPLIFE=0. Default off.
LIFE0_AT_M = float(os.environ.get("LIFE0_AT_M", "0"))
LIFE0_HOLD = float(os.environ.get("LIFE0_HOLD", "40"))
LIFE0_DONE = [False]; LIFE0_T = [None]
if KEEPLIFE:
    import threading
    def _lifekeeper():
        # tools/lane/orig_nat_census.sh (coverage census): a dedicated thread, the drive loop below can sit seconds in a slow xdotool call while the late penalties (-20 each) end the run
        while alive():
            try:
                v = struct.unpack("<i", os.pread(_FD[0], 4, ADDR["life"][0]))[0]
                g = struct.unpack("<I", os.pread(_FD[0], 4, ADDR["gc"][0]))[0]
                if life0 is not None and 0 < v < life0 and g != 517:
                    write_i32(ADDR["life"][0], life0)
            except Exception:
                pass
            time.sleep(0.02)
    threading.Thread(target=_lifekeeper, daemon=True).start()
stop_cap_leg = None
served_mark = -1e9; last_rd_leg = state()["runDist"]
stop_count = 0
t_drive = time.time()
while time.time() - t_drive < float(os.environ.get("ORIG_DRIVE_TMO", "20000")) and remaining() > 0:
    s = state()
    if not alive():
        say("error: the game exited"); sys.exit(10)
    if KEEPLIFE and life0 is not None and 0 < s["life"] < life0 and s["gc"] != 517:
        write_i32(ADDR["life"][0], life0)
    if LIFE0_AT_M > 0 and not LIFE0_DONE[0] and s["gc"] == 1 and S_leg + s["runDist"] > LIFE0_AT_M:
        write_i32(ADDR["life"][0], 0); LIFE0_DONE[0] = True
        say("LIFE0: life written 0 at p=%.1f: %s" % (S_leg + s["runDist"], fmt(s)))
    if s["gc"] == 517 and LIFE0_AT_M > 0:
        if LIFE0_T[0] is None:
            LIFE0_T[0] = time.time(); say("LIFE0: game over reached: %s" % fmt(s))
        if time.time() - LIFE0_T[0] > LIFE0_HOLD:
            subprocess.run(["scrot", "-o", os.path.join(OUT, "gameover_%s.png" % TAG)], env=ENV, capture_output=True, timeout=30)
            say("LIFE0: %.0f s of game-over rows logged, ending the hold: %s" % (LIFE0_HOLD, fmt(s))); break
        time.sleep(0.2); continue
    if s["gc"] == 517:
        subprocess.run(["scrot", "-o", os.path.join(OUT, "gameover_%s.png" % TAG)], env=ENV, capture_output=True, timeout=30)
        say("error: gc=517 = Game Over (life exhausted) at runDist %.1f - aborting" % s["runDist"]); sys.exit(9)
    if SW_EVS and proc_state() in ("T", "t") and handle_stopwin():
        if SW_EXIT[0]:
            say("STOPWIN_EXIT_LEG %d: the last stop window is captured, ending the hold" % SW_EXIT_LEG)
            break
        continue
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
        if os.environ.get("RING_STOP", "1") == "1":
            if not standstill_ring("stop", "st%d" % leg_no):
                capture("stop", s_stop, S_leg + s_stop["runDist"])
    if s["gc"] != 1 and s["speed"] < 0.05 and SW_EVS and sw_hold(leg_no):
        time.sleep(0.2)
        continue
    if s["gc"] != 1 and s["speed"] < 0.05:
        # station stop result screens (gc 256, 1280, 516, 512 ...): Return skips them; the next leg then starts by itself
        key("Return"); say("gc=%d at standstill -> Return" % s["gc"]); time.sleep(2.0 * (1.2 if SKIP_MODE else TS)); continue   # the skip mode runs the game at about real time: 1.2 s per Return
    v, n, b, rd_leg = s["speed"], s["notch"], s["brake"], s["runDist"]
    last_rd_leg = rd_leg
    p = S_leg + rd_leg
    # NOBRAKE_M=<cumulative marker metres> (default 0 = off; the event-system study of 2026-11-12, a deliberate stop-line overrun): from there on the drive loop presses NO brake key, only power
    # (B- while a brake is applied, 5 while the notch is below 5), so the train runs past the stop marker, the ATS stop answers at DistStop < -50 m and the runaway after it is logged by the gate
    if NOBRAKE_M > 0 and p > NOBRAKE_M and s["gc"] != 256:
        if b > 0:
            key("bracketleft", 0.12); act = "B-"
        elif n < 5:
            key("5", 0.12); act = "P5"
        else:
            act = ""
        say("t=%.1f p=%.2f %s NOBRAKE act=%s" % (time.time() - t_drive, p, fmt(s), act))
        time.sleep(float(os.environ.get("DPOLL", "0.15")) * (1.0 if SKIP_MODE else TS))
        continue
    fz = [f for f in FREEZES if f not in done_freeze and f > p - 0.3]
    if SKIP_MODE and proc_state() in ("T", "t") and handle_pre_stop():
        continue
    if leg_no >= MAX_LEGS and not fz:
        say("MAX_LEGS %d reached and every freeze of the last leg done" % MAX_LEGS)
        break
    if (not SKIP_MODE) and fz and v > 1.0 and (fz[0] - p) < NEAR_M:
        # the approach: no key presses (the notch stays), one update step per frame, the GL ring armed; the gate stops the process at the frame whose
        # snapshot RunDist >= the freeze metre of THIS leg (the rule value is leg-relative: f - S_leg; census 2026-11-11: any leg)
        f = fz[0]
        fi = FREEZES.index(f)
        pre_tag = "pre%d" % fi
        t0 = time.time()
        handled = False
        t_key = 0.0
        if SKIP_MODE:
            # draws are skipped on the way: the gate stops the game once PREM metres before the freeze (rule GEF pre<n>), the driver then switches the real drawing, the
            # ring arming and sync1 + drain on and lets the game run into the freeze rule (the last frames of the ring are drawn for real, one update step per frame)
            write_plan(False, ["rule GEF rundist %.3f %s" % (f - S_leg - PREM, pre_tag)])
            pre_done = False
            while time.time() - t0 < min(NEAR_TMO, max(remaining(), 1.0)) and not pre_done:
                if proc_state() in ("T", "t"):
                    cur = read_stop()
                    if cur and cur.get("tag") == pre_tag and cur.get("seq") != LAST_SEQ[0]:
                        LAST_SEQ[0] = cur.get("seq")
                        all_threads_stopped()
                        skip_off()
                        open(GL_ARM, "w").close()
                        write_plan(True, ["rule GEF rundist %.3f fz%d" % (f - S_leg, fi)])
                        os.kill(PID, signal.SIGCONT)
                        say("pre-stop %s at snapshot rundist %s: real drawing + sync1 on" % (pre_tag, cur.get("w_rundist")))
                        pre_done = True
                        break
                sn = state()
                if not alive() or sn["gc"] != 1:
                    break
                if time.time() - t_key > 6.0 * TS / 3.0 and sn["speed"] < V_CRUISE - 4.0:   # the same minimal governor as below
                    if sn["brake"] > 0:
                        key("bracketleft", 0.12); t_key = time.time(); say("near: released the brake (%s)" % fmt(sn))
                    elif sn["notch"] < 5:
                        key("5", 0.12); t_key = time.time(); say("near: power (%s)" % fmt(sn))
                time.sleep(0.01)
            if not pre_done:
                skip_off()
        else:
            open(GL_ARM, "w").close()
            write_plan(True, ["rule GEF rundist %.3f fz%d" % (f - S_leg, fi)])
        while time.time() - t0 < min(NEAR_TMO, max(remaining(), 1.0)):
            if freeze_stop_handler(fi, f):
                handled = True
                break
            sn = state()
            if not alive() or sn["gc"] != 1:
                break
            # a minimal governor: the approach presses no keys of the speed profile, but a brake the profile left applied (B8, the lever jumps there) would stop the train
            # before the freeze metre (Chuo 13 run cams_c13b: B8 held from 790 m, the train stood at 818.7 m for ever): release it and re-apply power, at most once per 6 s wall
            if time.time() - t_key > 6.0 * TS / 3.0 and sn["speed"] < V_CRUISE - 4.0:
                if sn["brake"] > 0:
                    key("bracketleft", 0.12); t_key = time.time(); say("near: released the brake (%s)" % fmt(sn))
                elif sn["notch"] < 5:
                    key("5", 0.12); t_key = time.time(); say("near: power (%s)" % fmt(sn))
            time.sleep(0.01)
        try:
            os.unlink(GL_ARM)
        except OSError:
            pass
        write_plan(False, [])   # census: back to the free-running (catch-up) plan until the next approach
        skip_on()
        say("freeze %d (%.1f m) %s after %.0f s" % (fi, f, "captured" if handled else "NOT captured", time.time() - t0))
        done_freeze.add(f)
        continue
    pending = [t for t in TARGETS if t not in done_targets and t > p - 1.0]
    if not pending and not fz and STOP_AFTER_LAST and STN_MAX >= 99:
        say("all targets captured"); break
    T = pending[0] if pending else p + 1e6
    mark = p + s["distStop"]            # cumulative marker of the next scheduled stop
    stn = s["distStop"] > -STN_OVER and T > mark - 3.0 and abs(mark - served_mark) > 20.0
    if stn and served >= STN_MAX:
        say("station budget reached (%d)" % served); break
    Te = (mark - 0.2) if stn else T
    MARGIN = 0.3 if stn else 2.0; STOPTOL = STN_TOL if stn else 3.0; VMIN = 3.0 if stn else 0.0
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
    time.sleep(float(os.environ.get("DPOLL", "0.15")) * (1.0 if SKIP_MODE else TS))
if TLINE:
    time.sleep(float(os.environ.get("TLINE_TAIL", "0")))
for _ in range(600):   # a dense window still being compressed onto the SD card (its mover thread clears dense_state when done)
    if dense_state["active"] is None:
        break
    time.sleep(1.0)
say("end: captures %d, stations served %d, wall %.0f s%s" % (ncap, served, time.time() - t_run, " (DEADLINE reached)" if remaining() <= 0 else ""))
CAPS.close(); LOG.close()
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
