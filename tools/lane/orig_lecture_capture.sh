#!/bin/bash
# orig_lecture_capture.sh TAG [POKE] [CAP_S]
#
# Drive the ORIGINAL game (RPi5, native armhf, private Xvfb :97) to the conductor-mode
# first-departure door-close LECTURE (the 24-record chain 0x70..0x87, the word menu +
# voices 0x835..0x84c) and record it:
#
#   The ORIG's law (decompile-pinned 2026-11-03): startMapFunc case 0 (0x1e9968) arms
#   StationStart mode 8 (0x1e9c1c) only under CheckConductorMode() (gameMode 2/3) with
#   CondLectureFlg (0x6d6544) == 0; mode 8 waits for the fade-in and calls
#   entryLecture(0x70). __sub_entrymlecture (0x1c6e90) additionally requires the lecture
#   TXM resident gate DAT_006d42dc == 2 — stamped ONLY by queueLecture (0x1c6f80), whose
#   only gameplay caller is inLootMenu's confirm branch (0x1f8f96: the conductor/secret
#   loot confirm; the driver loot does NOT queue). The gate persists for the whole
#   session (freeLecture runs only in GameEnd). The chain's entry filter passes with
#   gameMode == 1 (mask 4) or gameMode 2 with game_status+0x34c in 0..2 (records
#   0x70..0x87 carry cond_flags 7, cond_flags2 15).
#
#   So the harness runs TWO phases in one game session:
#   A) the conductor menu flow (top menu Down -> 車掌乗務 -> the conductor line list
#      mgid 15 -> the diagram row -> the loot page -> the confirm): queueLecture fires
#      and lectGate stamps 1 -> 2 (the flow's own bounce to the title afterwards is
#      expected and harmless — the prior conductor round's known behaviour);
#   B) the proven driver start sequence of orig_gameover_capture.sh (title -> Yamanote
#      row 01 -> Normal Mode -> Start Check): in the 260/262 load window, BEFORE
#      startMapFunc case 0 runs, poke gameMode (game_status+0 = 0x6d32f8) = 2 and
#      CondLectureFlg = 0. Mode 8 arms; entryLecture(0x70) now passes the gate; the
#      word-menu chain walks; the harness records it (scrot every step, dense while
#      lectman 0x6d42b4 != 0, with the readouts of the lecture block before/after
#      every scrot).
#
# POKE: 1 = poke gameMode/CondLectureFlg in phase B (default), 0 = control run (no poke,
#       still runs phase A: proves the driver intro shows no lecture with the gate armed)
# CAP_S: seconds of capture after the poke (default 260)
#
# Run it through the serialising wrapper from the repo root:
#   tools/lane/rpi5_orig.sh tools/lane/orig_lecture_capture.sh lec3 1 260
#   scp -r <user>@<lan-host-1>:$HOME/lecture_runs/lec3 <dest>/
# Own processes only: one Xvfb (DISP, default :97) and one dgf, stopped by pid at the end.
set -u
TAG=${1:-lec3}
POKE=${2:-1}
CAP_S=${3:-260}
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/lecture_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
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
    for i in $(seq 1 30); do
        DISPLAY=$DISP xdpyinfo >/dev/null 2>&1 && break
        sleep 0.5
    done
    if DISPLAY=$DISP xdpyinfo >/dev/null 2>&1; then started=1; break; fi
    { echo "attempt $attempt failed:"; cat "$OUT/xvfb.log"; } >> "$OUT/xvfb_attempts.log"
    sleep 3
done
[ "$started" = 1 ] || { echo "error: Xvfb $DISP did not start (see $OUT/xvfb_attempts.log)" >&2; exit 4; }
pgrep -f "^Xvfb $DISP " | head -1 > "$OUT/xvfb.pid"

DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT POKE=$POKE CAP_S=$CAP_S DGF_PID=$(cat "$OUT/dgf.pid") python3 - <<'PY'
import os, sys, time, struct, subprocess

TS = float(os.environ.get("ORIG_TS", "2.0"))
DISP = os.environ["DISP"]; OUT = os.environ["OUT"]
POKE = os.environ["POKE"] == "1"; CAP_S = float(os.environ["CAP_S"])
PID = int(os.environ["DGF_PID"])
# gc/mmm/speed/runDist/life as in orig_gameover_capture.sh; gm = gameMode (game_status+0 =
# 0x6d32f8; 2 = conductor, CheckConductorMode 0x1e62fc); lectman 0x6d42b4 (0x70..0x87 = the
# door chain); lectGate = DAT_006d42dc (queueLecture stamps 1 = queued, the 0x1c6e71 load
# callback stamps 2 = resident; entryLecture requires 2); LectDispFlg 0x6d42e8;
# CondLectureFlg 0x6d6544 (the once-per-session conductor lecture arm); staStart 0x6d7978
# (startMapFunc::StationStart); mgid 0x616910 / cur 0x6f2b1e / ls 0x6dcb64-adjacent menu
# words (as in orig_submenu_capture.sh) for the phase-A navigation.
ADDR = {"gc": (0x6d74cc, "I"), "mmm": (0x6d74d4, "i"), "speed": (0x6d2470, "f"),
        "runDist": (0x6f0454, "f"), "life": (0x6d3300, "i"), "gm": (0x6d32f8, "i"),
        "lectman": (0x6d42b4, "I"), "lectGate": (0x6d42dc, "i"), "lectDisp": (0x6d42e8, "i"),
        "condLect": (0x6d6544, "i"), "staStart": (0x6d7978, "i"),
        "mgid": (0x616910, "I"), "cur": (0x6f2b1e, "h"), "ls": (0x60b580, "i"),
        "subp": (0x6dcb64, "i")}

ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "lecture.log"), "a")
T0 = time.time()

def say(msg):
    LOG.write("%7.1f %s\n" % (time.time() - T0, msg)); LOG.flush()
    print("%7.1f %s" % (time.time() - T0, msg)); sys.stdout.flush()

MEM = open("/proc/%d/mem" % PID, "r+b")

def state():
    out = {}
    for k, (a, t) in ADDR.items():
        try:
            MEM.seek(a)
            out[k] = struct.unpack("<" + t, MEM.read(struct.calcsize("<" + t)))[0]
        except Exception as e:
            out[k] = -1
            out["err_" + k] = str(e)
    return out

def poke(addr, val):
    MEM.seek(addr)
    MEM.write(struct.pack("<i", val))
    MEM.flush()

def fmt(s):
    return " ".join("%s=%s" % (k, ("0x%x" % v) if k in ("mgid", "gc", "lectman", "ls", "subp") and isinstance(v, int) else v) for k, v in s.items())

def alive():
    return os.path.isdir("/proc/%d" % PID)

def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout

def key(k, hold=0.15):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold * TS)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)

def wait_for(pred, timeout, step=0.4):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if not alive():
            return False
        if pred():
            return True
        time.sleep(step)
    return False

def shot(name):
    s0 = state()
    png = os.path.join(OUT, name + ".png")
    subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=30)
    s1 = state()
    say("shot %s before: %s" % (name, fmt(s0)))
    say("shot %s after:  %s" % (name, fmt(s1)))
    return s1

def settle_title():
    """wait for the title's tm word (0x6dcba8) == 8 like orig_submenu_capture.sh"""
    t0 = time.time()
    while time.time() - t0 < 240 and alive():
        try:
            MEM.seek(0x6dcba8)
            tm = struct.unpack("<I", MEM.read(4))[0]
        except Exception:
            tm = -1
        if tm == 8:
            break
        time.sleep(0.5)
    say("title wait: tm==%d" % tm)
    time.sleep(3)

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

# ── PHASE A: the conductor flow to its loot confirm (queues the lecture TXM, gate -> 2) ──
settle_title()
key("Return", 0.15)
say("phase A top menu: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
time.sleep(4 * TS)
key("Down"); time.sleep(1.5 * TS)          # top menu: 車掌乗務 (the conductor entry)
key("Return", 0.15)
okA = wait_for(lambda: state().get("mgid") == 15, 30 * TS)
say("phase A conductor list (mgid 15): %s %s" % (okA, fmt(state())))
shot("phaseA_list")
if okA:
    key("Down"); time.sleep(1.5 * TS)      # row 1 = the Osaka loop inner (d63)
    time.sleep(2 * TS)
    # the conductor diagram = a PURCHASE row (the Diagram Select shows 「ダイヤ購入の
    # クレジットが足りません。」 Price 1000000cr on the unmodified save): poke the
    # playerdata credits (0x6e3d88, playerdata+0x00) to 2000000 so the loot confirm
    # branch passes the credit check — queueLecture (0x1f8f96) fires and, if the run
    # starts naturally, the whole conductor departure (mode 8 + the lecture) runs with
    # the REAL gameMode 2 (no poke needed at all). The 0x178c-byte playerdata block is
    # snapshotted and restored in memory right after phase A.
    SAVE0 = None
    try:
        MEM.seek(0x6e3d88)
        SAVE0 = MEM.read(0x178c)
        MEM.seek(0x6e3d88)
        MEM.write(struct.pack("<i", 2000000))
        MEM.flush()
        say("credits poked 2000000 (playerdata snapshot %d bytes)" % len(SAVE0))
    except Exception as e:
        say("credits poke failed: %s" % e)
    # the line-list confirm: the prior round found the X11 Return does NOT advance this
    # list (the menu MK_DECIDE keyinfo 0x0840 = bits 5+11); try the candidate keys,
    # state-checked, until the loot/diagram page opens (ls 2/3) or mgid changes.
    loot_open = False
    for k in ("Return", "q", "space", "c", "x", "z", "0", "Return"):
        key(k, 0.2); time.sleep(2.5 * TS)
        st = state()
        say("phase A list confirm try %r: %s" % (k, fmt(st)))
        if st.get("ls") in (2, 3) or (st.get("mgid") not in (15, 0) and st.get("mgid") not in (0xffffffff,)):
            loot_open = True
            break
        if st.get("mgid") == 0:            # bounced back to the top menu: reopen the list
            key("Down"); time.sleep(1.5 * TS)
            key("Return", 0.15)
            wait_for(lambda: state().get("mgid") == 15, 20 * TS)
            key("Down"); time.sleep(1.5 * TS)
    say("phase A diagram page open: %s" % loot_open)
    shot("phaseA_diagram")
    run_started = False
    if loot_open:
        time.sleep(2 * TS)
        # the loot CONFIRM branch calls queueLecture (0x1f8f96) — watch lectGate; with
        # the credits OK the confirm can also purchase and go straight to the run
        # (SubProc 13 = the start check, or gc 260/262 = the departure hold)
        for k in ("Return", "q", "space", "c", "x", "z", "0", "Return"):
            key(k, 0.2); time.sleep(2.5 * TS)
            st = state()
            say("phase A loot confirm try %r: %s" % (k, fmt(st)))
            if st.get("lectGate") != 0:
                say("phase A queueLecture FIRED (gate=%s)" % st.get("lectGate"))
                break
            if st.get("subp") == 13 or st.get("gc") in (260, 262, 1, 3):
                run_started = True
                say("phase A run starting (subp=%s gc=%s gate=%s)" % (st.get("subp"), st.get("gc"), st.get("lectGate")))
                break
            if st.get("mgid") == 0:
                say("phase A confirm consumed (bounced to the top menu; gate=%s)" % st.get("lectGate"))
                break
        for i in range(20):
            st = state()
            if st.get("lectGate") == 2 or st.get("gc") in (260, 262, 1, 3):
                break
            time.sleep(1.0)
        st = state()
        say("phase A gate after wait: %s" % fmt(st))
    else:
        run_started = False
    # NOTE: the playerdata restore moved AFTER the lecture capture (the end of this
    # script) — restoring before the map init risks unsettling the purchase path, and
    # lec4 proved the run reads the diagram fine either way; the block is restored in
    # memory once the captures are done.
else:
    run_started = False
    # fallback: probe the top menu rows for the conductor entry
    for i in range(4):
        key("Down"); time.sleep(1.2 * TS)
        key("Return", 0.15); time.sleep(2.5 * TS)
        st = state()
        say("phase A probe row %d: %s" % (i + 1, fmt(st)))
        if st.get("mgid") == 15:
            break
        key("Escape"); time.sleep(2 * TS)

gateA = state().get("lectGate", 0)
say("phase A done: lectGate=%s" % gateA)
if gateA == 0:
    say("WARNING: the lecture TXM never queued (gate 0); phase B pokes the gate as a last resort")

if gateA != 2:
    # ── PHASE B (fallback only): the proven driver start sequence + the conductor poke ──
    # back to the title: escape up to 6 times, wait for tm == 8
    for i in range(6):
        MEM.seek(0x6dcba8)
        tm = struct.unpack("<I", MEM.read(4))[0]
        st = state()
        if tm == 8 and st.get("mgid") in (0, 0xffffffff):
            break
        key("Escape"); time.sleep(3 * TS)
    settle_title()

    key("Return"); time.sleep(6 * TS)
    key("Return"); time.sleep(5 * TS)
    key("Down"); time.sleep(1.5 * TS)
    key("Return"); time.sleep(5 * TS)
    key("Return"); time.sleep(6 * TS)
    ok = False
    for attempt in range(6):
        key("0", 0.4); time.sleep(1.0 * TS)
        key("backslash", 0.4); time.sleep(1.0 * TS)
        for _ in range(9):
            key("bracketleft", 0.3); time.sleep(0.3 * TS)
        say("start check attempt %d: %s" % (attempt, fmt(state())))
        if wait_for(lambda: state().get("gc") in (260, 262, 1, 3), 20 * TS):
            ok = True
            break
    s = state()
    if not ok:
        subprocess.run(["scrot", "-o", os.path.join(OUT, "fail.png")], env=ENV, capture_output=True, timeout=30)
        say("error: the run did not reach the departure state"); sys.exit(6)
    say("start check passed (gate=%s): %s" % (s.get("lectGate"), fmt(s)))

    # THE POKE: in the 260/262 load window (before startMapFunc case 0's conductor gate
    # runs) force gameMode = 2 (conductor) and CondLectureFlg = 0 so the case-0 gate
    # arms mode 8; if the TXM never queued in phase A, also poke the resident gate.
    if s["gm"] != 2 and POKE:
        poke(0x6d6544, 0)
        poke(0x6d32f8, 2)
        if s.get("lectGate", 0) != 2:
            poke(0x6d42dc, 2)
            say("gate poked 2 (unloaded TXM fallback)")
        time.sleep(0.2)
        s = state()
        say("POKED gm=2 condLect=0 -> " + fmt(s))
    elif not POKE:
        say("control run: no poke " + fmt(s))
    else:
        say("gm already 2?: " + fmt(s))

    if s["gc"] in (260, 262):
        key("0"); time.sleep(0.5 * TS)
        key("backslash"); time.sleep(0.5 * TS)
        for _ in range(9):
            key("bracketleft", 0.12); time.sleep(0.1 * TS)
        s = state()
        say("post-load keys: " + fmt(s))

# ── record the load / intro / lecture: the NATURAL conductor flow auto-advances (no
# keys pressed here — lec4 showed the purchase confirm runs the whole departure by
# itself); poll; dense scrots while lectman != 0; the display ends when the mode-8
# exit (staStart leaves 8 / mmm -> the door-close 10) leaves lectman parked at 0x87. ──
n = 0
t_cap = time.time()
lect_seen = False
last_log = 0.0
end_streak = 0
while time.time() - t_cap < CAP_S and alive():
    st = state()
    now = time.time() - T0
    if st.get("lectman") and st.get("lectman") != 0:
        if lect_seen is False:
            say("LECTURE ACTIVE (lectman=%s) after %d shots" % (st.get("lectman"), n))
        lect_seen = True
        shot("lec_%03d" % n)
        n += 1
        time.sleep(0.3)
        # the chain's terminal state: lectman parked at 0x87 with mode 8 exited
        if (st.get("lectman") == 0x87 and st.get("staStart") != 8
                and st.get("mmm") in (2, 10)):
            end_streak += 1
            if end_streak > 40:
                say("LECTURE ENDED (terminal 0x87, staStart=%s mmm=%s) at shot %d"
                    % (st.get("staStart"), st.get("mmm"), n))
                for i in range(8):
                    shot("live_%02d" % i)
                    time.sleep(0.5)
                break
        else:
            end_streak = 0
    else:
        if lect_seen is True:
            say("LECTURE ENDED (lectman=0) at shot %d" % n)
            lect_seen = "ended"
            for i in range(8):
                shot("live_%02d" % i)
                time.sleep(0.5)
            break
        if now - last_log > 2.0:
            last_log = now
            say("poll: " + fmt(st))
        shot("pre_%03d" % n)
        n += 1
        time.sleep(1.2)
say("done; lecture seen: %s; shots: %d" % (lect_seen, n))
if SAVE0 is not None:
    try:
        MEM.seek(0x6e3d88)
        MEM.write(SAVE0)
        MEM.flush()
        say("playerdata restored in memory (credits/diagram purchase reverted)")
    except Exception as e:
        say("playerdata restore failed: %s" % e)
PY
RC=$?
echo "done (python exit $RC); outputs in $OUT"
exit $RC
