#!/bin/bash
# orig_leg_capture.sh TAG [VAR=VAL ...]
#
# The END OF A LEG in the ORIGINAL game: the title -> a chip slice of a diagram (route-select page, DIAGRAM_CHIP) -> every stop of the slice -> the last stop's
# station-result walk -> endMapFunc 0x1e7adc -> EndingTask 0x1b7e78 (staff roll, end score) -> MenuTask -> the "Get Credit" result screen -> the line menu.
# The drive and the recording are tools/lane/orig_leg_end.py (documented there), the frame gate is tools/lane/stop_gate.c built with -DLEG_GATE
# (tools/lane/leg_words.h adds the words of the ending). Runs ON THE RPi5 through the serialising wrapper (it queues behind every other original run):
#
#   tools/lane/leg_deploy.sh                                                 # once, and after every edit of the lane files (own dir ~/leg_lane, needs no lock)
#   tools/lane/rpi5_orig.sh tools/lane/orig_leg_capture.sh lg1 DIAGRAM_LINE=2 DIAGRAM_ROW=3 DIAGRAM_CHIP=0 EXPECT_DIA=33 EXPECT_CHIP=0
#   rsync -a <user>@<lan-host-1>:leg_runs/lg1/ <dest>/                    # then delete it on the RPi5
#
# Settings (VAR=VALUE after TAG): DIAGRAM_LINE (Right presses on the line list: 0 Yamanote 1 Chuo 2 Osaka 3 Tokaido), DIAGRAM_ROW (Down presses; never 0 = the tutorial),
#       DIAGRAM_CHIP (Right presses on the route-select page), STOPS (judged stops of the slice; default = from the end-row word), EXPECT_DIA / EXPECT_CHIP (fail fast),
#       ORIG_TS (default 2, scales every key hold / sleep), NEAR_M (80), END_WALL_S (14400), BRAKE_MARGIN_M, LIFE_TOP / LIFE_MIN / NOLIFE, TIMED_S (45),
#       OUT_ROOT (default $HOME/leg_runs), SL (default ~/leg_lane), RGATE_NOAUDIO=1 (no audio hooks).
# Own processes only: one Xvfb (DISP, default :97) and one dgf, stopped by pid; nothing is killed by name.
set -u
TAG=${1:-lg1}
[ $# -gt 1 ] && for kv in "${@:2}"; do export "$kv"; done
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/leg_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
SL=${SL:-$HOME/leg_lane}
OUT=$OUT_ROOT/$TAG

for f in "$SL/orig_leg_end.py" "$SL/leg_gate.so"; do
    [ -f "$f" ] || { echo "error: $f missing - run tools/lane/leg_deploy.sh first" >&2; exit 3; }
done

for i in $(seq 1 180); do
    if ! pgrep -x dgf >/dev/null && [ ! -e "/tmp/.X11-unix/X${DISP#:}" ]; then break; fi
    [ $i = 1 ] && echo "waiting for a running dgf / display $DISP to go away (not touching them)" >&2
    sleep 10
done
if pgrep -x dgf >/dev/null; then echo "error: a dgf is still running (pid $(pgrep -x dgf | head -1)) - not touching it" >&2; exit 3; fi
if [ -e "/tmp/.X11-unix/X${DISP#:}" ]; then echo "error: display $DISP is in use" >&2; exit 3; fi
rm -rf "$OUT"; mkdir -p "$OUT" || exit 4
cd "$GAME_DIR" || exit 4
export OUT

snap() {   # snap before|after : processes, memory, load
    {
        echo "== $(date '+%F %T.%N')"
        cat /proc/loadavg
        free -m
        echo "-- pgrep -x dgf: $(pgrep -x dgf | tr '\n' ' ')"
        echo "-- dmesg (oom / killed process / segfault / dgf)"
        dmesg -T 2>/dev/null | grep -i -E "oom|killed process|segfault|dgf|unhandled" | tail -20
    } >> "$OUT/sys_$1.txt" 2>&1
}
snap before

( while :; do echo "$(date +%T) load=$(cut -d' ' -f1-3 /proc/loadavg) used_mb=$(free -m | awk '/Mem:/{print $3}') avail_mb=$(free -m | awk '/Mem:/{print $7}') swap_mb=$(free -m | awk '/Swap:/{print $3}')"; sleep 30; done ) > "$OUT/sys.log" 2>&1 < /dev/null &
SAMPLER=$!

cleanup() {
    date '+%F %T.%N' > "$OUT/cleanup.txt"
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -CONT "$P" 2>/dev/null
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill "$P" 2>/dev/null
    sleep 2
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
    [ -s "$OUT/xvfb.pid" ] && X=$(cat "$OUT/xvfb.pid") && [ -d "/proc/$X" ] && kill "$X" 2>/dev/null
    [ -n "$SAMPLER" ] && kill "$SAMPLER" 2>/dev/null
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

# the leg gate (preload) wraps the swap hook; `wait` in the wrapper records how the dgf process ended: rc=128+N is death by signal N, 143 is our own SIGTERM.
LDP="$SL/leg_gate.so"
WRAP='"$@" & p=$!; echo $p > "$OUT/dgf.pid"; wait $p; rc=$?; echo "rc=$rc at $(date +%T.%N)" > "$OUT/exit.txt"'
env LD_PRELOAD=$LDP RGATE_DIR="$OUT" DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR \
    SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid bash -c "$WRAP" _ "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
PID=$(cat "$OUT/dgf.pid" 2>/dev/null)
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; launcher pid $PID; preload=$LDP"
[ -n "$PID" ] && [ -d "/proc/$PID" ] || { echo "error: dgf did not start" >&2; tail -5 "$OUT/game.log" >&2; exit 4; }
# run-dgf.sh execs ./dgf, so the pid of the wrapper's child is the dgf pid
for i in $(seq 1 20); do
    [ "$(cat /proc/$PID/comm 2>/dev/null)" = "dgf" ] && break
    sleep 0.5
done
echo "dgf comm: $(cat /proc/$PID/comm 2>/dev/null)"

DISP=$DISP OUT=$OUT DGF_PID=$PID RGATE_DIR=$OUT ORIG_TS=${ORIG_TS:-2} \
    python3 -u "$SL/orig_leg_end.py" < /dev/null 2>&1 | tee "$OUT/run.log"
RC=${PIPESTATUS[0]}

{
    echo "python exit $RC at $(date '+%F %T')"
    echo "dgf.pid file: $PID ; /proc/$PID exists: $([ -d /proc/$PID ] && echo yes || echo no)"
    [ -f "$OUT/exit.txt" ] && echo "exit.txt: $(cat "$OUT/exit.txt")" || echo "exit.txt: not present (dgf still running when this check ran)"
} > "$OUT/q1.txt" 2>&1
snap after
cat "$OUT/q1.txt"
cleanup
trap - EXIT
sleep 1
{ echo "after cleanup: exit.txt = $(cat "$OUT/exit.txt" 2>/dev/null)"; } >> "$OUT/q1.txt"
tail -n 600 "$OUT/game.log" > "$OUT/game.tail" && rm -f "$OUT/game.log"
gzip -f "$OUT/timeline.csv" 2>/dev/null
du -sh "$OUT" | cat
echo "done (python exit $RC); outputs in $OUT"
exit $RC
