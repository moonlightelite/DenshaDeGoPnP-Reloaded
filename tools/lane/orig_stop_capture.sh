#!/bin/bash
# orig_stop_capture.sh TAG [GL] [VAR=VAL ...]
#
# Frame-synchronous capture of the ORIGINAL game's station-stop chain (judged frame -> station result walk -> next leg), Yamanote diagram 01
# from Osaki, first stop (Shinagawa). The drive and the stop handling are tools/lane/orig_stop_shots.py, the SIGSTOP frame gate (with the timeline CSV
# and the audio hooks) is tools/lane/stop_gate.c. Runs ON THE RPi5 through the serialising wrapper (it queues behind every other original run):
#
#   tools/lane/stop_deploy.sh                                     # once, and after every edit of the lane files (needs no lock)
#   tools/lane/rpi5_orig.sh tools/lane/orig_stop_capture.sh st1 1 # GL=1: GL tracer ring tables at every stop; outputs in ~/result_runs/st1
#   rsync -a <user>@<lan-host-1>:result_runs/st1/ <dest>/      # then tools/lane/stop_post.py <dest>
#
# GL       1 = also preload gldt_result.so (tools/gldraw_trace.c + tools/lane/gldt_result.patch, ring mode armed only when the train is at rest)
# Settings (VAR=VALUE after GL): SKIP=1 (GLDT_SKIP: unrecorded frames draw nothing, near real time; see below), ORIG_TS (default 2, scales every sleep), NEAR_M (80), GL_SPEED (0.08), EV_LIST (comma list), END_WALL_S (7200), GLARM_K (4), AFTER_LEG_S (60),
#       OUT_ROOT (default $HOME/result_runs), RGATE_NOAUDIO=1 (no audio hooks), DIAGRAM_ROW (1 = Yamanote 01), DIAGRAM_LINE (0).
# Own processes only: one Xvfb (DISP, default :97) and one dgf, stopped by pid; nothing is killed by name.
set -u
TAG=${1:-st1}
GL=${2:-0}
[ $# -gt 2 ] && for kv in "${@:3}"; do export "$kv"; done
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/result_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
SL=${SL:-$HOME/stop_lane}
OUT=$OUT_ROOT/$TAG

GATE_SO=${GATE_SO:-$SL/stop_gate.so}   # GATE_SO=$SL/pause_gate.so: the gate with the pause / game-over words (tools/lane/pause_gate_deploy.sh)
for f in "$SL/orig_stop_shots.py" "$GATE_SO"; do
    [ -f "$f" ] || { echo "error: $f missing - run tools/lane/stop_deploy.sh first" >&2; exit 3; }
done
[ "$GL" = 1 ] && [ ! -f "$SL/gldt_result.so" ] && { echo "error: $SL/gldt_result.so missing" >&2; exit 3; }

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

( while :; do echo "$(date +%T) load=$(cut -d' ' -f1-3 /proc/loadavg) used_mb=$(free -m | awk '/Mem:/{print $3}') avail_mb=$(free -m | awk '/Mem:/{print $7}') swap_mb=$(free -m | awk '/Swap:/{print $3}')"; sleep 10; done ) > "$OUT/sys.log" 2>&1 < /dev/null &
SAMPLER=$!

cleanup() {
    date '+%F %T.%N' > "$OUT/cleanup.txt"
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -CONT "$P" 2>/dev/null
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill "$P" 2>/dev/null
    sleep 2
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
    [ -s "$OUT/xvfb.pid" ] && X=$(cat "$OUT/xvfb.pid") && [ -d "/proc/$X" ] && kill "$X" 2>/dev/null
    [ -n "$SAMPLER" ] && kill "$SAMPLER" 2>/dev/null
    rm -f "$OUT/gl_arm" "$OUT/gl_skip"
    [ -n "${GLDT_OUT:-}" ] && [ -d "$GLDT_OUT" ] && rm -rf "$GLDT_OUT"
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

# preload list: the frame gate FIRST (it must wrap the tracer's swap hook), then the GL tracer
LDP="$GATE_SO"
if [ "$GL" = 1 ]; then
    GLDT_OUT=/dev/shm/dgf_stop_gl_$TAG; rm -rf "$GLDT_OUT"; mkdir -p "$GLDT_OUT"
    LDP="$LDP:$SL/gldt_result.so"
    export GLDT_OUT GLDT_ARM="$OUT/gl_arm" GLDT_KEEP=${GLDT_KEEP:-4} GLDT_GEO=${GLDT_GEO:-1} GLDT_SHOT=${GLDT_SHOT:-1} GLDT_MINDRAWS=1 GLDT_TEXDUMP=${GLDT_TEXDUMP:-0} \
           GLDT_STAMP=6d74d0,6d74d4,6d7964,6d7960,6d40f8,6d40fc,6d74fc,6d7500
    # SKIP=1 (2026-11-12, as tools/lane/orig_gldt_seq.sh): the recorder swallows the draw calls of every frame that is NOT recorded, so the drive, the near phase and the free stretches run
    # near real time (60 ticks per second) instead of 1 .. 8 on the loaded lane; the frames of the armed windows (gate `glarm`, driver ring arming) are drawn for real. Needs a gldt_result.so
    # built from the current tools/gldraw_trace.c + tools/lane/gldt_result.patch (GLDT_SKIP exists since 2026-11-11): tools/lane/seq_deploy.sh builds exactly that as gldt_seq.so.
    if [ "${SKIP:-0}" = 1 ]; then : > "$OUT/gl_skip"; export GLDT_SKIP="$OUT/gl_skip"; fi
fi

# `wait` in the wrapper records how the dgf process ended: rc=128+N is death by signal N, 143 is our own SIGTERM.
WRAP='"$@" & p=$!; echo $p > "$OUT/dgf.pid"; wait $p; rc=$?; echo "rc=$rc at $(date +%T.%N)" > "$OUT/exit.txt"'
env LD_PRELOAD=$LDP RGATE_DIR="$OUT" DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR \
    SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid bash -c "$WRAP" _ "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
PID=$(cat "$OUT/dgf.pid" 2>/dev/null)
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; launcher pid $PID; gl $GL; preload=$LDP"
[ -n "$PID" ] && [ -d "/proc/$PID" ] || { echo "error: dgf did not start" >&2; tail -5 "$OUT/game.log" >&2; exit 4; }
# run-dgf.sh execs ./dgf, so the pid of the wrapper's child is the dgf pid
for i in $(seq 1 20); do
    [ "$(cat /proc/$PID/comm 2>/dev/null)" = "dgf" ] && break
    sleep 0.5
done
echo "dgf comm: $(cat /proc/$PID/comm 2>/dev/null)"

DISP=$DISP OUT=$OUT DGF_PID=$PID GL=$GL RGATE_DIR=$OUT GLDT_OUT=${GLDT_OUT:-} ORIG_TS=${ORIG_TS:-2} \
    python3 -u "$SL/orig_stop_shots.py" < /dev/null 2>&1 | tee "$OUT/run.log"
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
du -sh "$OUT" | cat
echo "done (python exit $RC); outputs in $OUT"
exit $RC
