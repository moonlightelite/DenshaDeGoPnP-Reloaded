#!/bin/bash
# orig_randlog.sh TAG [FLOW=menus]
#
# Run the ORIGINAL on the RPi5 (private Xvfb :97, through tools/lane/rpi5_orig.sh) with the rand() logger preloaded (tools/lane/rand_log.c via
# randlog_deploy.sh) and walk the title -> TOP -> Museum -> Options -> line list -> title -> TOP flow with state-checked key presses (no blocking gate, no
# video, no GL trace: the game runs free). $OUT/rand.log has one line per libc rand() call (draw index, value, _SysCount, title / menu words, call site),
# $OUT/flow.log the driver's steps with the _SysCount of every key edge. The draws' call sites say who consumes the stream (the menu photograph
# procAutoBgPic 0x1a9290, procBgWord 0x1aa928, initTitle 0x1f1660, _putmenuopen0 0x21ed78, Allmenu_Arrow_Inmove 0x21ea90 ...).
#
#   tools/lane/randlog_deploy.sh && tools/lane/rpi5_orig.sh tools/lane/orig_randlog.sh rl1
#   scp -r <user>@<lan-host-1>:$HOME/submenu_runs/rl1 <dest>/        (delete it on the RPi5 afterwards)
# Own processes only: one Xvfb (DISP, default :97), one dgf, stopped by pid at the end.
set -u
TAG=${1:-rl1}
FLOW=${2:-menus}
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/submenu_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
RL=${RL:-$HOME/randlog_lane/rand_log.so}
OUT=$OUT_ROOT/$TAG
[ -f "$RL" ] || { echo "error: $RL missing - run tools/lane/randlog_deploy.sh first" >&2; exit 3; }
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
for attempt in 1 2 3; do
    setsid Xvfb "$DISP" -screen 0 1280x720x24 -nolisten tcp > "$OUT/xvfb.log" 2>&1 < /dev/null &
    for i in $(seq 1 30); do
        DISPLAY=$DISP xdpyinfo >/dev/null 2>&1 && break
        sleep 0.5
    done
    if DISPLAY=$DISP xdpyinfo >/dev/null 2>&1; then started=1; break; fi
    sleep 3
done
[ "$started" = 1 ] || { echo "error: Xvfb $DISP did not start" >&2; exit 4; }
pgrep -f "^Xvfb $DISP " | head -1 > "$OUT/xvfb.pid"

: > "$OUT/rand.log"
LD_PRELOAD="$RL" RANDLOG_OUT="$OUT/rand.log" DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT FLOW=$FLOW DGF_PID=$(cat "$OUT/dgf.pid") ORIG_TS=${ORIG_TS:-2.0} python3 - <<'PY'
import os, sys, struct, time, subprocess

DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; PID = int(os.environ["DGF_PID"]); FLOW = os.environ["FLOW"]
TS = float(os.environ.get("ORIG_TS", "2.0"))
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "flow.log"), "a")
T0 = time.time()
def say(msg):
    LOG.write("%8.3f %s\n" % (time.time() - T0, msg)); LOG.flush()
    print("%8.3f %s" % (time.time() - T0, msg)); sys.stdout.flush()
def alive():
    return os.path.isdir("/proc/%d" % PID)
MEMFD = os.open("/proc/%d/mem" % PID, os.O_RDONLY)
def rd(addr, fmt="<i"):
    return struct.unpack(fmt, os.pread(MEMFD, struct.calcsize(fmt), addr))[0]
def sysw(): return rd(0x6f05a8)
def tm_now(): return rd(0x6dcba8, "<I")
def mgid(): return rd(0x616910, "<I")
def cur(): return rd(0x6f2b1e, "<h")
def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout
WIN = None
t0 = time.time()
while WIN is None and time.time() - t0 < 90:
    ids = xdo("search", "--name", "Densha").split()
    if ids: WIN = ids[0]
    else: time.sleep(1)
if WIN is None:
    say("error: game window not found"); sys.exit(5)
say("window %s" % WIN)
def wait_ticks(n, tmax=120.0):
    s0 = sysw(); t = time.time()
    while alive() and time.time() - t < tmax and sysw() - s0 < n:
        time.sleep(0.005)
    return sysw() - s0
def wait_for(pred, timeout, step=0.05):
    t = time.time()
    while time.time() - t < timeout:
        if not alive(): return False
        if pred(): return True
        time.sleep(step)
    return False
def key(k, hold=0.15):
    s = sysw()
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold * TS)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    say("KEY %s sys=%d..%d tm=%d mgid=0x%x cur=%d" % (k, s, sysw(), tm_now(), mgid(), cur()))
def title_ready():
    t = time.time()
    while alive() and time.time() - t < 240:
        if tm_now() == 8:
            wait_ticks(12, 20)
            if tm_now() == 8:
                say("title ready (state 8) sys=%d" % sysw()); return True
        time.sleep(0.02)
    say("title wait: timeout (tm %d)" % tm_now()); return False
def top_to(row):
    for attempt in range(20):
        c = cur()
        if c == row: break
        key("Down" if c < row else "Up"); time.sleep(1.6 * TS)
    time.sleep(1.0 * TS)
def at_top():
    return mgid() == 0

def full_flow():
    """FLOW=full: the title, the Museum (list, gallery, a card's photo ring, the aux key's model ring, the Movie show), the Options pages, a line list and its
    route-select page, the way back to the title and the second TOP: the rand() draws of every one of those screens are in rand.log with their ticks"""
    title_ready()
    wait_ticks(300, 60)
    key("Return")
    say("top: %s sys=%d" % (wait_for(at_top, 60), sysw()))
    wait_ticks(150, 60)
    top_to(2); key("Return")
    say("museum list: %s sys=%d" % (wait_for(lambda: mgid() == 1, 60), sysw()))
    wait_ticks(120, 60)
    key("Return")
    say("gallery tab 0: sys=%d i_st=%d subp=%d" % (sysw(), rd(0x6dce30), rd(0x6dcb64)))
    wait_ticks(200, 60)
    key("Right"); wait_ticks(60, 30)
    key("Return")
    say("photo ring: sys=%d subp=%d" % (sysw(), rd(0x6dcb64)))
    wait_ticks(300, 90)
    key("Escape")
    say("back in the gallery: sys=%d i_st=%d subp=%d" % (sysw(), rd(0x6dce30), rd(0x6dcb64)))
    wait_ticks(200, 60)
    key("c")
    say("model ring: sys=%d subp=%d" % (sysw(), rd(0x6dcb64)))
    wait_ticks(400, 120)
    key("Escape")
    say("back in the gallery: sys=%d i_st=%d subp=%d" % (sysw(), rd(0x6dce30), rd(0x6dcb64)))
    wait_ticks(200, 60)
    key("Escape")
    say("museum list again: %s sys=%d" % (wait_for(lambda: mgid() == 1, 60), sysw()))
    wait_ticks(120, 60)
    key("Down"); wait_ticks(60, 30)
    key("Return")
    say("movie show: sys=%d i_st=%d subp=%d" % (sysw(), rd(0x6dce30), rd(0x6dcb64)))
    wait_ticks(250, 60)
    key("Escape")
    say("museum list again: %s sys=%d" % (wait_for(lambda: mgid() == 1, 60), sysw()))
    wait_ticks(120, 60)
    key("Escape")
    say("top again: %s sys=%d" % (wait_for(at_top, 60), sysw()))
    wait_ticks(90, 60)
    top_to(3); key("Return")
    say("options list: %s sys=%d" % (wait_for(lambda: mgid() == 2, 60), sysw()))
    wait_ticks(120, 60)
    for r in range(3):
        key("Return")
        say("options page %d: sys=%d mgid=0x%x subp=%d" % (r, sysw(), mgid(), rd(0x6dcb64)))
        wait_ticks(200, 60)
        key("Escape")
        say("options list: %s sys=%d" % (wait_for(lambda: mgid() == 2, 60), sysw()))
        wait_ticks(120, 60)
        key("Down"); wait_ticks(60, 30)
    key("Escape")
    say("top again: %s sys=%d" % (wait_for(at_top, 60), sysw()))
    wait_ticks(90, 60)
    top_to(0); key("Return")
    say("line list: %s sys=%d" % (wait_for(lambda: mgid() == 11, 60), sysw()))
    wait_ticks(120, 60)
    key("Down"); wait_ticks(60, 30)
    key("Return")
    say("route select: sys=%d subp=%d" % (sysw(), rd(0x6dcb64)))
    wait_ticks(300, 90)
    key("Escape")
    say("line list again: %s sys=%d" % (wait_for(lambda: mgid() == 11, 60), sysw()))
    wait_ticks(150, 60)
    key("Escape")
    say("top again: %s sys=%d" % (wait_for(at_top, 60), sysw()))
    wait_ticks(90, 60)
    key("Escape")
    say("title again: %s sys=%d" % (wait_for(lambda: tm_now() == 8, 90), sysw()))
    wait_ticks(150, 60)
    key("Return")
    say("top (2nd): %s sys=%d" % (wait_for(at_top, 60), sysw()))
    wait_ticks(150, 60)

try:
    if FLOW == "full":
        full_flow()
        say("done")
        raise SystemExit(0)
    title_ready()
    wait_ticks(300, 60)                          # a longer dwell on the title: the draws of the attract wait (if any) are visible in the log
    key("Return")
    say("top: %s sys=%d" % (wait_for(at_top, 60), sysw()))
    wait_ticks(150, 60)
    top_to(2); key("Return")
    say("museum list: %s sys=%d" % (wait_for(lambda: mgid() == 1, 60), sysw()))
    wait_ticks(120, 60)
    key("Escape")
    say("top again: %s sys=%d" % (wait_for(at_top, 60), sysw()))
    wait_ticks(90, 60)
    top_to(3); key("Return")
    say("options list: %s sys=%d" % (wait_for(lambda: mgid() == 2, 60), sysw()))
    wait_ticks(120, 60)
    key("Escape")
    say("top again: %s sys=%d" % (wait_for(at_top, 60), sysw()))
    wait_ticks(90, 60)
    top_to(0); key("Return")
    say("line list: %s sys=%d" % (wait_for(lambda: mgid() == 11, 60), sysw()))
    wait_ticks(120, 60)
    key("Escape")
    say("top again: %s sys=%d" % (wait_for(at_top, 60), sysw()))
    wait_ticks(90, 60)
    key("Escape")                                 # TOP -> title (totitle_fadeout)
    say("title again: %s sys=%d" % (wait_for(lambda: tm_now() == 8, 90), sysw()))
    wait_ticks(150, 60)
    key("Return")                                 # the second photograph
    say("top (2nd): %s sys=%d" % (wait_for(at_top, 60), sysw()))
    wait_ticks(150, 60)
except Exception as e:
    import traceback
    say("EXCEPTION %s" % traceback.format_exc())
say("done")
PY
RC=$?
cleanup; trap - EXIT
echo "done (python exit $RC); outputs in $OUT"
exit $RC
