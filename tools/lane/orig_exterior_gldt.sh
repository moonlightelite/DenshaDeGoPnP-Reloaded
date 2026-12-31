#!/bin/bash
# orig_exterior_gldt.sh RUNTAG [PROGRESS_M=0] [LANE_TAG=ext] [EXT_MOVE_P=0] [EXT_MOVE_S=4] [EXT_POLL_S=3]
#
# RUNS ON THE RPi5 (pipe through tools/lane/rpi5_orig.sh). Same state-driven driver and GL recorder as orig_taikou_gldt.sh
# (ring mode: the last GLDT_KEEP frames stay on disk), but at the standstill it
#   1. takes a cab-view screenshot and a view-state dump ("pre"),
#   2. presses the game's exterior-view button ONCE: the cabinet's KEY_S (evdev 31) -> ALPad bit 0x80 -> ReadControl dencon level 0x10
#      -> denkeyP[0]+0x34 bit 4 (rising edge) -> runMapFunc 0x1e940c (changeGameViewType(3) + outCameraSp()). The stock shim has no X11
#      key for KEY_S, so this script preloads the PRIVATE shim built by tools/lane/dgf_shim_key_s.patch (SHIM_SO, default
#      ~/impl_lane/LANE_TAG/shim/libdgf_shim.so; XK_s -> KEY_S). $HOME/dgf-port/port is not modified.
#   3. polls the view state for EXT_POLL_S seconds (default 3) after the key-up, then takes the exterior screenshot and a "post" dump:
#      ViewType 0x6d55dc, userViewType 0x6d55e0, OldViewType 0x6d5744, ch_wait 0x6d795c, camerasp 0x6d45e8, wideView 0x6d561c,
#      _CameraVec 0x6d55e4, CameraVec0/1 0x6e17fc/0x6e17ec, _MainViewRot 0x6d5604, _ViewCant 0x6d5614, _CameraScale 0x6d5800,
#      the outer-view block 0x6d5748 (+0xc0 macro array, +0xc4 view-macro table, +0xc8 macro id) and the table entries, _RunRoutePos/_RunDir.
# EXT_MOVE_P=<n> (optional): after the standstill capture hold notch P<n> for EXT_MOVE_S seconds (default 4) before the key press
# so the exterior frame is taken with the train moving.
# Output: ~/impl_lane/LANE_TAG/out/orig_RUNTAG/{frames.log,uploads.log,shaders/,fr_N.jsonl,geo_N.bin} and ~/inplay_runs/RUNTAG/.
set -u
RUNTAG=${1:-tk0}
PROG=${2:-0}
LANE=${3:-ext}
export EXT_MOVE_P=${4:-${EXT_MOVE_P:-0}} EXT_MOVE_S=${5:-${EXT_MOVE_S:-4}} EXT_POLL_S=${6:-${EXT_POLL_S:-3}}
BASE=$HOME/impl_lane/$LANE
OUT=$BASE/out/orig_$RUNTAG
[ -f "$BASE/gldt.so" ] || { echo "run tools/lane/gldt_deploy.sh $LANE first" >&2; exit 3; }
for i in $(seq 1 120); do pgrep -x dgf >/dev/null || break; [ $i = 1 ] && echo "waiting for another original dgf ($(pgrep -x dgf | head -1)) to exit"; sleep 10; done
rm -rf "$OUT"; mkdir -p "$OUT"
export SHIM_SO=${SHIM_SO:-$BASE/shim/libdgf_shim.so}
[ -f "$SHIM_SO" ] || { echo "private shim $SHIM_SO missing: build it from tools/lane/dgf_shim_key_s.patch" >&2; exit 3; }
export GLDT_SO=$BASE/gldt.so GLDT_OUT=$OUT GLDT_KEEP=${GLDT_KEEP:-6} GLDT_MINDRAWS=${GLDT_MINDRAWS:-100}
bash -s -- "$PROG" 0 "$RUNTAG" <<'ORIGDRIVER'
set -u
PROGRESS_M=${1:-758}
SPEED_MPS=${2:-0}
TAG=${3:-p${PROGRESS_M}}
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/inplay_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
OUT=$OUT_ROOT/$TAG

if ! python3 -c "import sys; sys.exit(0 if float(sys.argv[1]) >= 0 and float(sys.argv[2]) == 0 else 1)" "$PROGRESS_M" "$SPEED_MPS"; then
    echo "error: PROGRESS_M must be >= 0 and SPEED_MPS must be 0 (standstill only)" >&2
    exit 2
fi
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
# Per-draw GL recorder (tools/gldraw_trace.c): GLDT_SO + GLDT_OUT/GLDT_KEEP/GLDT_MINDRAWS from the caller (ring mode keeps the last
# frames on disk when this script ends the game after the screenshot). Empty GLDT_SO = no trace.
DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$SHIM_SO STUBS=$PORT_DIR/stubs \
    LD_PRELOAD=${GLDT_SO:-} \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT PROGRESS_M=$PROGRESS_M TAG=$TAG DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import os, sys, time, struct, subprocess, math

DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; TAG = os.environ["TAG"]
T = float(os.environ["PROGRESS_M"]); PID = int(os.environ["DGF_PID"])
ADDR = {"gc": (0x6d74cc, "I"), "menu": (0x6180c0, "I"), "tstate": (0x6dcba8, "I"), "gid": (0x616910, "I"), "speed": (0x6d2470, "f"),
        "notch": (0x6d1a44, "I"), "brake": (0x6d1a3c, "I"),
        "runDist": (0x6f0454, "f"), "distStop": (0x6ec1c4, "f")}
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "drive.log"), "w")

def say(msg):
    LOG.write(msg + "\n"); LOG.flush()

def state():
    out = {}
    with open("/proc/%d/mem" % PID, "rb") as f:
        for k, (a, t) in ADDR.items():
            f.seek(a)
            out[k] = struct.unpack("<" + t, f.read(4))[0]
    return out

def fmt(s):
    return "gc=%d v=%.3f notch=%d brake=%d runDist=%.3f distStop=%.3f" % (
        s["gc"], s["speed"], s["notch"], s["brake"], s["runDist"], s["distStop"])


def tk_dump(label):
    try:
        with open("/proc/%d/mem" % PID, "rb") as fm:
            def rd(addr, fmt_):
                fm.seek(addr); return struct.unpack("<" + fmt_, fm.read(struct.calcsize("<" + fmt_)))
            lst = rd(0x6d2e74, "I")[0]; n = rd(0x6d2e70, "I")[0]
            rp = rd(0x6f0434, "2I6f")
            say("TKDUMP %s player_route=%d dist=%.3f w=%s list=%#x num=%d rend=%d" % (label, rp[0], struct.unpack("<f", struct.pack("<I", rp[1]))[0], ["%.3f" % x for x in rp[2:]], lst, n, rd(0x6d2e7c, "I")[0]))
            keys = set()
            for i in range(min(n, 96)):
                e = lst + 0x1b0 * i
                w = rd(e, "7I")
                trig, row = w[1], w[4]
                ts = "none"
                if trig:
                    t = rd(trig, "ihhif")
                    ts = "gate%d sel%#x dir%d route%d dist%.2f" % t[:5]
                st = rd(e + 0x1a4, "3I")
                sp = rd(e + 0x114, "2I")
                if row:
                    rw = rd(row, "14I"); rf = rd(row, "14f"); key_ = struct.unpack("<h", struct.pack("<H", rw[0] & 0xffff))[0]
                    form = rw[3] & 0xffff
                    keys.add(form if form < 0x5f else form - 0x5e)
                    say("ENTRY %d riltrain=%#x trig=%s row=key%d sel=%#x aux=%#x form=%d kind=%d mode=%d speed=%d state=%d phase=%d stopInfo=%#x" % (
                        i, w[3], ts, key_, rw[1], rw[2], form, rw[8], rw[9], rw[10], st[0], st[1], sp[1]))
                else:
                    say("ENTRY %d riltrain=%#x trig=%s no row" % (i, w[3], ts))
            for k in range(3):
                say("SLOT %d %s" % (k, " ".join("%08x" % x for x in rd(0x6d1618 + 0x74 * k, "29I"))))
            for k in range(3):
                say("TSYS %d %s" % (k, " ".join("%08x" % x for x in rd(0x6d0ce8 + 0x2ac * k, "64I"))))
            for key_ in sorted(keys):
                if 1 <= key_ <= 93:
                    say("TFORM key%d %s" % (key_, " ".join("%d" % x for x in rd(0x568618 + (key_ - 1) * 0x18c, "20i"))))
    except Exception as ex:
        say("TKDUMP %s failed: %r" % (label, ex))

def alive():
    return os.path.isdir("/proc/%d" % PID)

def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout

def key(k, hold=0.15):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)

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

# title screen: wait for the push-start state (titleman.state == 8), then drive the menus on state changes
# (the traced game is slow to load: fixed sleeps are not reliable)
def sig():
    s = state(); return (s["tstate"], s["gid"], s["menu"])
def press(k, hold=0.4, settle=3.0, wait_change=True, tmo=120):
    before = sig()
    key(k, hold)
    if wait_change:
        wait_for(lambda: sig() != before, tmo, step=1.0)
    time.sleep(settle)
    say("press %s: %s -> %s" % (k, before, sig()))
ok_t = wait_for(lambda: state()["tstate"] == 8, 300, step=2.0)
say("title push-start wait reached=%s sig=%s" % (ok_t, sig()))
# Under load (RPi5 load average 8..11) the game polls the pad less often than a 0.4 s press lasts, and a Return pressed during a screen
# transition is lost (runs ext3/ext4 failed that way: the diagram-list Return was swallowed, the later Down moved the TOP MENU cursor and
# the run never reached the start check). So every step presses only on a settled signature, holds the key 1 s, and repeats the key until the
# expected signature shows (the signature values are the ones of the successful run ext2: title 8, Top Menu (11, 0), diagram list
# (11, 11), route select (11, 0xffffffff)).
def stable(quiet=4.0, tmo=120):
    t0 = time.time(); last = sig(); since = time.time()
    while time.time() - t0 < tmo:
        time.sleep(1.0)
        s = sig()
        if s != last:
            last = s; since = time.time()
        elif time.time() - since >= quiet:
            return True
    return False
def step(label, k, want, tries=4, hold=1.0):
    for i in range(tries):
        stable()
        if want(sig()):
            say("step %s: reached %s" % (label, sig())); return True
        before = sig()
        key(k, hold)
        wait_for(lambda: want(sig()), 45, step=1.0)
        say("step %s try %d: press %s %s -> %s" % (label, i, k, before, sig()))
    stable()
    return want(sig())
if not step("top menu", "Return", lambda g: g[0] == 11 and g[1] == 0):                       # title -> Top Menu
    say("error: the top menu was not reached"); sys.exit(6)
if not step("diagram list", "Return", lambda g: g[0] == 11 and g[1] == 11):                  # Top Menu -> Yamanote diagram list (row 00 highlighted)
    say("error: the diagram list was not reached"); sys.exit(6)
stable()
key("Down", 1.0); time.sleep(3.0)                    # cursor 00 (tutorial) -> 01 (non-tutorial); the cursor row is not in the dump, so the later checks guard it
say("diagram row 01 selected: " + fmt(state()))
if not step("route select", "Return", lambda g: g[0] == 11 and g[1] == 0xffffffff, tries=3):  # diagram 01 -> Normal Mode route select
    say("error: the route select was not reached"); sys.exit(6)
press("Return")                                      # route select -> Start Check (controller)
ok = False
for attempt in range(6):                             # load-tolerant start check (orig_inplay_robust.sh): repeat until the departure state
    key("0", 0.4); time.sleep(1.0)                   # master controller to N
    key("backslash", 0.4); time.sleep(1.0)           # brake to EB (the start check's indicated position)
    for _ in range(9):
        key("bracketleft", 0.3); time.sleep(0.3)     # release the brake back toward release
    say("start check attempt %d: %s" % (attempt, fmt(state())))
    if wait_for(lambda: state()["gc"] in (260, 262, 1, 3), 40):
        ok = True
        break
s = state(); say("after start check: " + fmt(s))
if not ok:
    say("error: the run did not reach the departure state"); sys.exit(6)
if abs(s["distStop"] - 2054.004) > 1.0:               # the non-tutorial diagram 01 stop distance of run ext2 (Osaki -> Shinagawa); anything else = the wrong map
    say("error: distStop %.3f is not the non-tutorial diagram 01's 2054.004: wrong map, stopping" % s["distStop"]); sys.exit(8)

# departure: N, EB, release, then P5; Return unlocks a GC=0 wait until the run is live (GC 1 or 3)
if s["gc"] in (260, 262):
    key("0"); time.sleep(0.5)
    key("backslash"); time.sleep(0.5)
    for _ in range(9):
        key("bracketleft", 0.12); time.sleep(0.1)
    if T > 0:
        key("5"); time.sleep(0.5)
if T > 0:
    live = wait_for(lambda: (state()["gc"] in (1, 3)) or (key("Return") or False), 150, step=1.0)
else:
    # PROGRESS_M = 0: release the departure WITHOUT power (no P5) and stand at the platform
    for _ in range(80):
        if state()["gc"] in (1, 3):
            break
        key("Return", 0.4); time.sleep(2.0)
    time.sleep(3)
s = state(); say("departure: " + fmt(s))
if T > 0 and s["gc"] not in (1, 3):
    say("error: the run did not go live (gc=%d)" % s["gc"]); sys.exit(7)

# drive to the target and brake to a standstill near it
A_SERV = 0.6; V_CRUISE = 16.5
t_drive = time.time(); stop_count = 0; done = (T == 0)
while (not done) and time.time() - t_drive < 1800:
    s = state()
    if s["gc"] == 0:
        key("Return"); say("gc=0 -> Return"); time.sleep(1.0); continue
    if s["gc"] in (260, 262):
        say("drive: departure state gc=%d - stopping the driver" % s["gc"]); break
    v, n, b, rd = s["speed"], s["notch"], s["brake"], s["runDist"]
    rem = T - rd
    va = min(V_CRUISE, math.sqrt(2 * A_SERV * max(rem - 2.0, 0.0)))
    act = ""
    if rem <= 3.0 and v > 0.2:
        key("backslash"); act = "EB"
    elif v < va - 1.0 and n < 5:
        key("5", 0.12); act = "P5"
    elif v > va + 0.6 and n > 0:
        key("0", 0.12); act = "N"
    elif v > va + 0.6:
        key("bracketright", 0.12); act = "B+"
    elif v < va * 0.85 and b > 0:
        key("bracketleft", 0.12); act = "B-"
    say("t=%.1f %s rem=%.2f va=%.2f act=%s" % (time.time() - t_drive, fmt(s), rem, va, act))
    if v < 0.05 and rem < 6.0:
        stop_count += 1
        if stop_count > 8:
            done = True; break
    else:
        stop_count = 0
    time.sleep(0.25)
if not done and T > 0:
    say("error: did not reach a standstill near %.1f m" % T); sys.exit(8)

# settle, then capture the stopped cab frame ("pre"), press the exterior-view key once and capture the exterior frame ("post")
VIEW = {"viewtype": (0x6d55dc, "I"), "userview": (0x6d55e0, "I"), "oldview": (0x6d5744, "I"), "chwait": (0x6d795c, "i"),
        "camerasp": (0x6d45e8, "I"), "wide": (0x6d561c, "I"), "edge": (0x6d1b5c, "I"), "cockpit": (0x6d5618, "I"),
        "cscale": (0x6d5800, "f"), "viewcant": (0x6d5614, "f"), "rundir": (0x6f0458, "i"), "runmove": (0x6f0454, "f")}

def view_dump(label):
    try:
        with open("/proc/%d/mem" % PID, "rb") as fm:
            def rd(addr, fmt_):
                fm.seek(addr); return struct.unpack("<" + fmt_, fm.read(struct.calcsize("<" + fmt_)))
            say("VIEW %s " % label + " ".join("%s=%s" % (k, ("%.4f" % rd(a, t)[0]) if t == "f" else ("%d" % rd(a, t)[0])) for k, (a, t) in VIEW.items()))
            say("VIEW %s _CameraVec(0x6d55e4) %s" % (label, " ".join("%.4f" % x for x in rd(0x6d55e4, "8f"))))
            say("VIEW %s CameraVec0(0x6e17fc) %s CameraVec1(0x6e17ec) %s" % (label, " ".join("%.4f" % x for x in rd(0x6e17fc, "4f")), " ".join("%.4f" % x for x in rd(0x6e17ec, "4f"))))
            say("VIEW %s _MainViewRot(0x6d5604) %s" % (label, " ".join("%.5f" % x for x in rd(0x6d5604, "4f"))))
            say("VIEW %s _BaseLW(0x6f0464) %s" % (label, " ".join("%.5f" % x for x in rd(0x6f0464, "16f"))))
            say("VIEW %s RunRoutePos(0x6f0434) %s" % (label, " ".join("%#x" % x for x in rd(0x6f0434, "8I"))))
            blk = rd(0x6d5748, "52I")
            say("VIEW %s outer(0x6d5748) %s" % (label, " ".join("%08x" % x for x in blk)))
            say("VIEW %s outer floats %s" % (label, " ".join("%.4f" % x for x in struct.unpack("<52f", struct.pack("<52I", *blk)))))
            macros, table, mid = blk[0xc0 // 4], blk[0xc4 // 4], blk[0xc8 // 4]
            say("VIEW %s macroarray=%#x table=%#x macroID=%d" % (label, macros, table, mid))
            if table > 0x10000:
                for i in range(24):
                    w = rd(table + 0x30 * i, "12I")
                    say("VMENT %s %d %s | %s" % (label, i, " ".join("%08x" % x for x in w), " ".join("%.4f" % x for x in struct.unpack("<12f", struct.pack("<12I", *w)))))
            if macros > 0x10000:
                for i in range(8):
                    w = rd(macros + 0x60 * i, "24I")
                    say("VMAC %s %d %s | %s" % (label, i, " ".join("%08x" % x for x in w), " ".join("%.4f" % x for x in struct.unpack("<24f", struct.pack("<24I", *w)))))
    except Exception as ex:
        say("VIEW %s failed: %r" % (label, ex))

time.sleep(2)
tk_dump('pre')
view_dump('pre')
time.sleep(2)
s = state()
if s["speed"] != 0.0:
    say("warning: speed %.4f at capture" % s["speed"])
cab_png = os.path.join(OUT, "orig_%s_cab.png" % TAG)
subprocess.run(["scrot", "-o", cab_png], env=ENV, capture_output=True, timeout=30)
say("captured cab frame %s: %s" % (cab_png, fmt(s)))

move_p = int(os.environ.get("EXT_MOVE_P", "0")); move_s = float(os.environ.get("EXT_MOVE_S", "4"))
if move_p > 0:
    key(str(min(move_p, 5)), 0.15); time.sleep(move_s)
    s = state(); say("moving: " + fmt(s))

def view_poll(tag, seconds):
    t0 = time.time()
    with open("/proc/%d/mem" % PID, "rb") as fm:
        while time.time() - t0 < seconds:
            row = []
            for k in ("viewtype", "userview", "chwait", "camerasp", "edge"):
                a, t = VIEW[k]; fm.seek(a); row.append("%s=%d" % (k, struct.unpack("<" + t, fm.read(4))[0]))
            say("POLL %s t=%.2f %s" % (tag, time.time() - t0, " ".join(row)))
            time.sleep(0.1)

view_poll("before", 0.5)
# KEY_S through the private shim: the exterior-view toggle. The game polls the pad once per frame; under load (traced, llvmpipe, load average
# 8..11) a 0.3 s press can fall between two polls (run ext5: viewtype stayed 0 for 3 s), so the key is held 1 s and repeated only while the
# view type is still 0 with no pending edge / debounce (a registered press shows viewtype 3 within a few frames).
def view_type():
    with open("/proc/%d/mem" % PID, "rb") as fm:
        a, t = VIEW["viewtype"]; fm.seek(a); return struct.unpack("<" + t, fm.read(4))[0]
for attempt in range(4):
    key("s", 1.0)
    t_w = time.time()
    while time.time() - t_w < 6.0 and view_type() != 3:
        time.sleep(0.2)
    say("exterior key attempt %d: viewtype=%d" % (attempt, view_type()))
    if view_type() == 3:
        break
view_poll("after", float(os.environ.get("EXT_POLL_S", "3")))
s = state()
png = os.path.join(OUT, "orig_%s.png" % TAG)
subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=30)
with open(os.path.join(OUT, "orig_%s_state.txt" % TAG), "w") as f:
    f.write("side: original (RPi5, native armhf, Xvfb %s 1280x720x24), exterior view via KEY_S\n" % DISP)
    f.write("diagram: Yamanote Line diagram 01 (E231 inner loop, Osaki - Osaki), row 1 selected from the diagram list\n")
    f.write("requested_progress_m: %s\n" % os.environ["PROGRESS_M"])
    f.write("stop_progress_m: %.4f\n" % s["runDist"])
    f.write("speed_mps: %.4f\n" % s["speed"])
    f.write("notch: %d\nbrake: %d\n" % (s["notch"], s["brake"]))
    f.write("gc: %d\n" % s["gc"])
    f.write("capture: %s\n" % png)
say("captured exterior frame %s: %s" % (png, fmt(s)))
view_dump("post")
tk_dump("post")
time.sleep(0.4)
LOG.close()
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
ORIGDRIVER
RC=$?
echo "gldt output: $OUT (rc=$RC)"
ls -la "$OUT" | head -40
tail -4 "$OUT/frames.log" 2>/dev/null
exit $RC
