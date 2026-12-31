#!/bin/bash
# orig_inplay_robust.sh - load-tolerant copy of tools/inplay/run_orig_inplay.sh (gl_diff, 2026-10-17).
#
# Why: under RPi5 load (several agents running at once) the original renders slowly and the fixed 0.12-0.15 s key
# holds and short sleeps of run_orig_inplay.sh are lost: the game stays on the Start Check screen with gc=0 until the
# 120 s wait expires (exit 6; seen for several agents on 2026-10-17). This copy scales every sleep and key hold by TS
# (env ORIG_TS, default 2.0), repeats the Start Check key sequence until the run reaches the departure state, and
# otherwise behaves the same (same outputs in $HOME/inplay_runs/<TAG>/).
#
# run_orig_inplay.sh - drive the ORIGINAL Densha de GO! (RPi5, native armhf) to a
# standstill at a run progress and capture a 1280x720 PNG of that in-play frame.
#
# RUNS ON THE RPi5. Pipe it over ssh (nothing is installed or built there):
#   ssh <user>@<lan-host-1> 'bash -s -- PROGRESS_M SPEED_MPS TAG' < tools/inplay/run_orig_inplay.sh
#
#   PROGRESS_M  run progress in metres from the Osaki departure (diagram 01, Yamanote
#               inner loop). The train is driven there and braked to a stop.
#   SPEED_MPS   must be 0 (standstill). Only a standstill can be matched on the
#               implementation side (see README.md).
#   TAG         output name (default p<PROGRESS_M>).
#
# Outputs on the RPi5, in $HOME/inplay_runs/<TAG>/ :
#   orig_<TAG>.png         1280x720 capture of the stopped in-play frame
#   orig_<TAG>_state.txt   state readouts before and at the capture
#   drive.log              one line per control step
# The caller copies these back with scp.
#
# Own processes only: this script starts one Xvfb (DISP, default :97) and one dgf,
# records their PIDs and stops exactly those PIDs at the end. It refuses to run if a
# dgf is already running. The desktop display :0 and the Xvfb :99 are never touched.
set -u
export TAIKOU_PROBE=${TAIKOU_PROBE:-1} PROBE_S=${PROBE_S:-90}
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
DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

VCRUISE=${4:-16.5} SNAPS=${5:-} ASERV=${6:-0.6} HOLD_S=${7:-0} STATION=${8:-0} DISP=$DISP OUT=$OUT PROGRESS_M=$PROGRESS_M TAG=$TAG DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import os, sys, time, struct, subprocess, math

TS = float(os.environ.get("ORIG_TS", "2.0"))
DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; TAG = os.environ["TAG"]
T = float(os.environ["PROGRESS_M"]); PID = int(os.environ["DGF_PID"])
ADDR = {"gc": (0x6d74cc, "I"), "menu": (0x6180c0, "I"), "speed": (0x6d2470, "f"),
        "notch": (0x6d1a44, "I"), "brake": (0x6d1a3c, "I"),
        "runDist": (0x6f0454, "f"), "distStop": (0x6ec1c4, "f"),
        "lim": (0x6d2e2c, "f"), "atc": (0x6d2e48, "f"), "limn": (0x6d2e3c, "f")}   # posted / ATC / next limit (km/h)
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

def alive():
    return os.path.isdir("/proc/%d" % PID)

def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout

def key(k, hold=0.15):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold * TS)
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

# title screen: the first Enter is accepted once the title has settled (~40 s after the window)
time.sleep((40) * TS)
say("title: Return")
key("Return"); time.sleep((6) * TS)                         # title -> Top Menu (Driver's work)
key("Return"); time.sleep((5) * TS)                         # Top Menu -> Yamanote diagram list (row 00 highlighted)
key("Down"); time.sleep((1.5) * TS)                         # cursor 00 (tutorial) -> 01 (non-tutorial)
say("diagram row 01 selected: " + fmt(state()))
key("Return"); time.sleep((5) * TS)                         # diagram 01 -> Normal Mode route select
key("Return"); time.sleep((6) * TS)                         # route select -> Start Check (controller)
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

# departure: N, EB, release, then P5; Return unlocks a GC=0 wait until the run is live (GC 1 or 3)
if s["gc"] in (260, 262):
    key("0"); time.sleep((0.5) * TS)
    key("backslash"); time.sleep((0.5) * TS)
    for _ in range(9):
        key("bracketleft", 0.12); time.sleep((0.1) * TS)
    if T > 0:
        key("5"); time.sleep((0.5) * TS)
if T > 0:
    # gc 3 is the PAUSE MENU (a Return pressed at gc 1 pauses; "resume" is highlighted, Return resumes): only gc 1 is live
    live = wait_for(lambda: (state()["gc"] == 1) or (key("Return") or False), 150, step=1.0)
else:
    # PROGRESS_M = 0: release the departure WITHOUT power (no P5) and stand at the platform
    for _ in range(15):
        if state()["gc"] in (1, 3):
            break
        key("Return"); time.sleep((1.5) * TS)
    time.sleep((3) * TS)
s = state(); say("departure: " + fmt(s))
# ---- taikou probe (orig_taikou_probe.sh): dump _TaikouList and poll the 3 _riltrain slots; read-only /proc/PID/mem ----
if os.environ.get("TAIKOU_PROBE") == "1":
    PROBE_S = float(os.environ.get("PROBE_S", "60"))
    def rd(addr, fmt_, n=4):
        with open("/proc/%d/mem" % PID, "rb") as f:
            f.seek(addr); return struct.unpack("<" + fmt_, f.read(struct.calcsize("<" + fmt_)))
    lst = rd(0x6d2e74, "I")[0]; n = rd(0x6d2e70, "I")[0]; rend = rd(0x6d2e7c, "I")[0]
    say("PROBE list=%#x list_num=%d taikouRendFlg=%d" % (lst, n, rend))
    say("PROBE stationStat(0x6ec13c)=%s" % (rd(0x6ec13c, "12i"),))
    say("PROBE taikouAllTrigAddr(0x6d2e60?)=%s" % (rd(0x6d2e60, "8I"),))
    for i in range(min(n, 96)):
        e = lst + 0x1b0 * i
        w = rd(e, "7I")            # unk00 trig1 trig2 unk0c(riltrain) stationDataPtr ...
        trig, row = w[1], w[4]
        t = rd(trig, "ihhif") if trig else None      # RAIL_TRIG +0 gate,+4 sel,+6 linedir,+8 route,+0xc dist
        ts = ("gate%d sel%#x dir%d route%d dist%.2f" % t[:5]) if t else "none"
        if t:
            rtb = rd(0x6f04e4, "I")[0]
            rv = rd(rtb + 0x4c * t[3], "19i") if 0 <= t[3] < 4000 else None
            if rv: ts += " [rt tag %d..%d pc %d rail %d..%d]" % (rv[13], rv[14], struct.unpack("<hh", struct.pack("<i", rv[12]))[0], rv[10], rv[11])
        if not row:
            say("ENTRY %d trig=%s no row riltrain=%#x" % (i, ts, w[3])); continue
        rw = rd(row, "14I"); rf = rd(row, "14f"); key_ = struct.unpack("<h", struct.pack("<H", rw[0] & 0xffff))[0]
        say("ENTRY %d riltrain=%#x trig=%s row=key%d sel=%#x aux=%#x form=%d +10=%d +14=%d pp=%d +20=%d +24=%d +28=%d +2c=%.2f +30=%.5f +34=%.2f" % (
            i, w[3], ts, key_, rw[1], rw[2], rw[3] & 0xffff, rw[4], rw[5], rw[6], rw[8], rw[9], rw[10], rf[11], rf[12], rf[13]))
    t0 = time.time(); nshot = 0; last = -9
    while time.time() - t0 < PROBE_S and alive():
        tt = time.time() - t0
        st = state()
        lst = rd(0x6d2e74, "I")[0]
        rp = rd(0x6f0434, "6I")
        line = "P t=%.1f gc=%d rd=%.2f rrp=%d/%.2f " % (tt, st["gc"], st["runDist"], rp[0], struct.unpack("<f", struct.pack("<I", rp[1]))[0])
        for k in range(3):
            b = 0x6d1618 + 0x74 * k
            v = rd(b, "IiiIfffffIiiIfff")      # +0..+0x3c
            if v[10] != 0:                       # runState (+0x28)
                rt = rd(b + 0x58, "IfIfIf")
                line += "| R%d st=%d spd=%.4f pB=%.4f acc=%.2f cum=%.1f fr=(%.1f,%.1f,%.1f) r0=%d/%.1f neg=%d ty=%d " % (
                    k, v[10], v[4], v[6], v[9] if False else struct.unpack("<f", struct.pack("<I", rd(b + 0x24, "I")[0]))[0], v[7], v[13], v[14], v[15], rt[0], rt[1], v[2], 0)
        say(line)
        if tt - last >= 2.0:
            last = tt
            subprocess.run(["scrot", "-o", os.path.join(OUT, "tk_%03d.png" % int(tt))], env=ENV, capture_output=True, timeout=30)
        time.sleep(0.25)
    LOG.close(); sys.exit(0)
if T > 0 and s["gc"] != 1:
    say("error: the run did not go live (gc=%d)" % s["gc"]); sys.exit(7)

# drive to the target and brake to a standstill near it
STATION = os.environ.get("STATION", "0") == "1"   # station-stop precision mode: stop within ~0.7 m of T (T = the stop mark)
AUTOSTOP = os.environ.get("AUTOSTOP", "1") == "1"   # stop precisely at every scheduled station between here and T
SNAPS = sorted(float(x) for x in os.environ.get("SNAPS", "").split(",") if x and x != "-")   # extra mid-drive captures (moving, scene only)
BMAX = int(os.environ.get("BMAX", "3"))   # never reach brake 8/9: that is the emergency brake (gc 517, the train then restarts)
A_SERV = float(os.environ.get("ASERV", "0.6")); V_CRUISE = float(os.environ.get("VCRUISE", "16.5"))   # km/h units of the speed cell
served_mark = -1e9; base = 0.0; last_rd_leg = 0.0
t_drive = time.time(); stop_count = 0; done = (T == 0)
while (not done) and time.time() - t_drive < float(os.environ.get("ORIG_DRIVE_TMO", "9000")):
    s = state()
    if s["gc"] == 517:
        subprocess.run(["scrot", "-o", os.path.join(OUT, "gameover_%s.png" % TAG)], env=ENV, capture_output=True, timeout=30)
        say("error: gc=517 = Game Over (life exhausted) at runDist %.1f - aborting for a retry" % s["runDist"]); sys.exit(9)
    if s["gc"] == 3:
        key("Return"); say("gc=3 (pause menu) -> Return (resume)"); time.sleep((1.0) * TS); continue
    if s["gc"] == 0:
        key("Return"); say("gc=0 -> Return"); time.sleep((1.0) * TS); continue
    if s["gc"] in (260, 262):
        say("drive: departure state gc=%d - departure sequence" % s["gc"])
        key("0"); time.sleep((0.5) * TS); key("backslash"); time.sleep((0.5) * TS)
        for _ in range(9):
            key("bracketleft", 0.12); time.sleep((0.1) * TS)
        key("5"); time.sleep((0.5) * TS)
        for _ in range(15):
            if state()["gc"] == 1:
                break
            key("Return"); time.sleep((1.5) * TS)
        say("departure sequence done: " + fmt(state())); continue
    if s["gc"] != 1 and s["speed"] < 0.05:
        # station stop result screens (gc 256, 1280, ...): Return skips them; the next leg then starts by itself
        key("Return"); say("gc=%d at standstill -> Return" % s["gc"]); time.sleep((2.0) * TS); continue
    v, n, b, rd_leg = s["speed"], s["notch"], s["brake"], s["runDist"]
    # runDist restarts at 0 at every station departure: rd = cumulative progress along the route (previous legs + this leg)
    if rd_leg < last_rd_leg - 100.0:
        base += last_rd_leg
        say("new leg: runDist reset (previous leg ended at %.3f); cumulative base now %.3f; distStop to next stop %.3f" % (last_rd_leg, base, s["distStop"]))
    last_rd_leg = rd_leg
    rd = base + rd_leg
    while SNAPS and rd >= SNAPS[0]:
        sp = SNAPS.pop(0)
        sp_png = os.path.join(OUT, "orig_%s_at%d.png" % (TAG, int(sp)))
        subprocess.run(["scrot", "-o", sp_png], env=ENV, capture_output=True, timeout=30)
        s2 = state()
        say("SNAP %s: runDist %.3f before, %.3f after; %s" % (sp_png, rd, s2["runDist"], fmt(s2)))
    # a scheduled stop (distStop > 0 = metres to the next stop mark) before the target: stop there precisely
    mark = rd + s["distStop"]            # run progress of the next scheduled stop mark
    stn = STATION or (AUTOSTOP and s["distStop"] > -1.5 and mark < T - 40.0 and abs(mark - served_mark) > 20.0)
    Te = (mark - 0.2) if (stn and not STATION) else T
    MARGIN = 0.3 if stn else 2.0; STOPTOL = 0.7 if stn else 3.0; VMIN = 3.0 if stn else 0.0
    rem = Te - rd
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
        # passenger comfort: a hard brake at speed drains life and ends the run (Game Over, gc 517); B8 only when crawling
        key("bracketright", 0.12); act = "B+"; time.sleep((1.5) * TS)
    elif v < va * 0.85 and b > 0:
        key("bracketleft", 0.12); act = "B-"
    say("t=%.1f %s rem=%.2f va=%.2f lim=%.0f/%.0f/%.0f act=%s" % (time.time() - t_drive, fmt(s), rem, va, s["lim"], s["atc"], s["limn"], act))
    if os.environ.get("TAIKOU_LEGPROBE") == "1":
        with open("/proc/%d/mem" % PID, "rb") as fm:
            def r4(a, f="I"):
                fm.seek(a); return struct.unpack("<" + f, fm.read(4))[0]
            say("LEG list=%#x list_num=%d stationStat+8=%d slots=%s" % (r4(0x6d2e74), r4(0x6d2e70), r4(0x6ec144, "i"),
                [r4(0x6d1618 + 0x74 * k + 0x28, "i") for k in range(3)]))
    if v < 0.05 and rem < (1.5 if stn else 6.0):
        stop_count += 1
        if stop_count > 8 and not (stn and not STATION):
            done = True; break
        if stop_count > 8:
            served_mark = mark
            say("station stop reached at runDist %.3f (distStop %.3f); waiting for the result screens" % (rd, s["distStop"]))
            time.sleep((10) * TS)
    else:
        stop_count = 0
    time.sleep((0.25) * TS)
if not done and T > 0:
    say("error: did not reach a standstill near %.1f m" % T); sys.exit(8)

# settle, then capture the stopped in-play frame
time.sleep((4) * TS)
s = state()
if s["speed"] != 0.0:
    say("warning: speed %.4f at capture" % s["speed"])
png = os.path.join(OUT, "orig_%s.png" % TAG)
subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=30)
with open(os.path.join(OUT, "orig_%s_state.txt" % TAG), "w") as f:
    f.write("side: original (RPi5, native armhf, Xvfb %s 1280x720x24)\n" % DISP)
    f.write("diagram: Yamanote Line diagram 01 (E231 inner loop, Osaki - Osaki), row 1 selected from the diagram list\n")
    f.write("requested_progress_m: %s\n" % os.environ["PROGRESS_M"])
    f.write("stop_progress_m: %.4f\n" % (base + s["runDist"]))
    f.write("leg_runDist_m: %.4f\ncumulative_base_m: %.4f\n" % (s["runDist"], base))
    f.write("speed_mps: %.4f\n" % s["speed"])
    f.write("notch: %d\nbrake: %d\n" % (s["notch"], s["brake"]))
    f.write("gc: %d\n" % s["gc"])
    f.write("distStop_m: %.4f\n" % s["distStop"])
    f.write("capture: %s\n" % png)
say("captured %s: %s" % (png, fmt(s)))
# HOLD_S: keep the game alive after the capture and log the state / screenshots (station-stop flow probing)
t_hold = time.time(); nshot = 0
HOLD_S = float(os.environ.get("HOLD_S", "0"))
while time.time() - t_hold < HOLD_S:
    time.sleep(5)
    if not alive():
        break
    say("hold t=%.0f %s" % (time.time() - t_hold, fmt(state())))
    if int(time.time() - t_hold) // 30 > nshot:
        nshot += 1
        subprocess.run(["scrot", "-o", os.path.join(OUT, "orig_%s_hold%d.png" % (TAG, nshot))], env=ENV, capture_output=True, timeout=30)
LOG.close()
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
