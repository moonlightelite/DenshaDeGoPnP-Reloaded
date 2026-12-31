#!/bin/bash
# orig_result_capture2.sh TAG [SEED] [MODE] [GL]
#
# Frame-synchronous capture of the ORIGINAL game's result ("Get Credit") screen after the GAME OVER "No" decision
# (successor of orig_result_capture.sh; the drive itself is tools/lane/orig_result_shots.py, the SIGSTOP frame gate is
# tools/lane/result_gate.c). Runs ON THE RPi5 through the serialising wrapper:
#
#   tools/lane/result_deploy.sh                                   # once, and after every edit of the lane files
#   tools/lane/rpi5_orig.sh tools/lane/orig_result_capture2.sh rsB B gate         # seed B, full shot lists, outputs in ~/result_runs/rsB
#   tools/lane/rpi5_orig.sh tools/lane/orig_result_capture2.sh rsZ Z watch        # natural run, timeline only, no stop, no preload
#   tools/lane/rpi5_orig.sh tools/lane/orig_result_capture2.sh glB B gate 1       # GL tracer ring + the GL frame list
#   scp -r <user>@<lan-host-1>:result_runs/rsB <dest>     ;   tools/lane/result_post.py <dest> ...   (manifest, contact sheet)
#
# SEED  Z (natural, default) A B C D (menu_topneeds seeds, see orig_result_shots.py)
# MODE  gate (default; LD_PRELOAD frame gate + SIGSTOP)  block (gate without SIGSTOP)  poll (no preload, driver polls + stops)
#       watch (no stops/shots, timeline only)  smoke (title screen, checks the stop/resume mechanism)
# GL    1 = also preload gldt_result.so (tools/gldraw_trace.c + tools/lane/gldt_result.patch, ring mode armed only during the
#       result lane) and copy the newest ring frame at every stop to $OUT/gl/<tag>/
# Settings (VAR=VALUE arguments after GL): ORIG_TS (default 2) scales every sleep; STRACE=1 runs the game under strace -f (the lead rs1 setup); GDB=1 runs it as a gdb inferior (watch mode);
#       OUT_ROOT (default $HOME/result_runs); S2LIST/S4LIST/POSTLIST/PRE_STEP/PRE_N/DECIDE_CNT as in orig_result_shots.py.
# Records for the "does the original die" question: $OUT/exit.txt (exit status of the dgf process via `wait`), sys.log (free/load every
# 5 s), sys_before.txt / sys_after.txt (processes, memory, dmesg), q1.txt (summary incl. dgf.pid versus pgrep -x dgf).
# Own processes only: one Xvfb (DISP, default :97) and one dgf, stopped by pid; nothing is killed by name.
set -u
TAG=${1:-rs2}
SEED=${2:-Z}
MODE=${3:-gate}
GL=${4:-0}
# further arguments are VAR=VALUE settings for the remote run (rpi5_orig.sh does not forward the local environment), e.g.
#   tools/lane/rpi5_orig.sh tools/lane/orig_result_capture2.sh w2 Z watch 0 SCROT_EVERY=1 ORIG_TS=3 STRACE=1 GDB=1 S2LIST=0,40,100
[ $# -gt 4 ] && for kv in "${@:5}"; do export "$kv"; done
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/result_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
RL=${RL:-$HOME/result_lane}
STRACE=${STRACE:-0}
OUT=$OUT_ROOT/$TAG

for f in "$RL/orig_result_shots.py" "$RL/result_gate.so"; do
    [ -f "$f" ] || { echo "error: $f missing - run tools/lane/result_deploy.sh first" >&2; exit 3; }
done
[ "$GL" = 1 ] && [ ! -f "$RL/gldt_result.so" ] && { echo "error: $RL/gldt_result.so missing" >&2; exit 3; }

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

snap() {   # snap before|after : processes, memory, load, kernel messages
    {
        echo "== $(date '+%F %T.%N')"
        cat /proc/loadavg
        free -m
        echo "-- ps dgf/Xvfb"
        ps -eo pid,ppid,etime,stat,cmd | grep -E "dgf|Xvfb" | grep -v -E "grep|ninja|c\+\+|cc1plus|dgfimpl" | cut -c1-160
        echo "-- pgrep -x dgf: $(pgrep -x dgf | tr '\n' ' ')"
        echo "-- dmesg (oom / killed process / segfault / dgf / Undervoltage count)"
        dmesg -T 2>/dev/null | grep -i -E "oom|killed process|segfault|dgf|unhandled" | tail -20
        echo "undervoltage events in dmesg: $(dmesg -T 2>/dev/null | grep -c -i undervoltage)"
    } >> "$OUT/sys_$1.txt" 2>&1
}
snap before

SAMPLER=""
( while :; do echo "$(date +%T) load=$(cut -d' ' -f1-3 /proc/loadavg) used_mb=$(free -m | awk '/Mem:/{print $3}') avail_mb=$(free -m | awk '/Mem:/{print $7}') swap_mb=$(free -m | awk '/Swap:/{print $3}') dgfs=$(pgrep -cx dgf)"; sleep 5; done ) > "$OUT/sys.log" 2>&1 < /dev/null &
SAMPLER=$!

cleanup() {
    date '+%F %T.%N' > "$OUT/cleanup.txt"
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -CONT "$P" 2>/dev/null
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill "$P" 2>/dev/null
    sleep 2
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
    [ -s "$OUT/gdb.pid" ] && Gp=$(cat "$OUT/gdb.pid") && [ -d "/proc/$Gp" ] && { sleep 1; kill "$Gp" 2>/dev/null; }
    [ -s "$OUT/xvfb.pid" ] && X=$(cat "$OUT/xvfb.pid") && [ -d "/proc/$X" ] && kill "$X" 2>/dev/null
    [ -n "$SAMPLER" ] && kill "$SAMPLER" 2>/dev/null
    rm -f "$OUT/gl_arm"
    [ -n "${GLDT_OUT:-}" ] && [ -d "$GLDT_OUT" ] && rm -rf "$GLDT_OUT"
}
trap cleanup EXIT

started=0
: > "$OUT/xvfb_attempts.log"
for attempt in 1 2 3; do
    setsid Xvfb "$DISP" -screen 0 1280x720x24 -nolisten tcp > "$OUT/xvfb.log" 2>&1 < /dev/null &
    echo $! > "$OUT/xvfb.pid.try"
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
LDP=""
case "$MODE" in poll|watch) ;; *) LDP="$RL/result_gate.so";; esac
if [ "$GL" = 1 ]; then
    GLDT_OUT=/dev/shm/dgf_result_gl_$TAG; rm -rf "$GLDT_OUT"; mkdir -p "$GLDT_OUT"
    LDP="${LDP:+$LDP:}$RL/gldt_result.so"
    export GLDT_OUT GLDT_ARM="$OUT/gl_arm" GLDT_KEEP=${GLDT_KEEP:-4} GLDT_GEO=${GLDT_GEO:-1} GLDT_SHOT=${GLDT_SHOT:-1} GLDT_MINDRAWS=1 GLDT_TEXDUMP=${GLDT_TEXDUMP:-0} \
           GLDT_STAMP=6e1378,6e137c,6e1380,6dcb2c
fi
STRACE_CMD=""
[ "$STRACE" = 1 ] && STRACE_CMD="strace -f -tt -o $OUT/strace.txt -e trace=openat,open,access,stat,exit_group,kill,tgkill,tkill"

# `wait` in the wrapper records how the dgf process ended: rc=128+N is death by signal N, 143 is our own SIGTERM.
WRAP='"$@" & p=$!; echo $p > "$OUT/dgf.pid"; wait $p; rc=$?; echo "rc=$rc at $(date +%T.%N)" > "$OUT/exit.txt"'
# CORE=1: allow a core dump (file core.<pid> in the game directory, analysed with gdb after the run and then deleted)
[ "${CORE:-0}" = 1 ] && WRAP="ulimit -c unlimited; $WRAP"
LAUNCH=("$PORT_DIR/run-dgf.sh")
if [ "${GDB:-0}" = 1 ]; then
    # GDB=1: the game runs as gdb's inferior (near native speed, unlike strace -f); a fatal signal ends in a backtrace at the end of $OUT/game.tail.
    # Use it with MODE=watch (no frame gate: a ptrace tracer would swallow the gate's SIGSTOP). dgf.pid then holds the inferior pid.
    cat > "$OUT/gdb.cmds" <<GDBEOF
set pagination off
set confirm off
set startup-with-shell off
set environment LD_LIBRARY_PATH $PORT_DIR/stubs
set environment LD_PRELOAD ${LDP:+$LDP:}$PORT_DIR/libdgf_shim.so
file $GAME_DIR/dgf
handle SIGPIPE nostop noprint pass
handle SIG32 SIG33 SIG34 SIG35 SIG36 nostop noprint pass
run
echo \\n=== inferior stopped or exited ===\\n
info program
bt full
info registers
x/12i \$pc-12
info threads
thread apply all bt 12
info proc mappings
GDBEOF
    LAUNCH=(gdb -q -batch -x "$OUT/gdb.cmds")
fi
env ${LDP:+LD_PRELOAD=$LDP} RGATE_DIR="$OUT" DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP DGF_DIR=$GAME_DIR \
    SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid bash -c "$WRAP" _ ${STRACE_CMD:+$STRACE_CMD} "${LAUNCH[@]}" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
PID=$(cat "$OUT/dgf.pid" 2>/dev/null)
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; launcher pid $PID; mode $MODE seed $SEED gl $GL; preload=${LDP:-none}"
[ -n "$PID" ] && [ -d "/proc/$PID" ] || { echo "error: dgf did not start" >&2; tail -5 "$OUT/game.log" >&2; exit 4; }
if [ "$STRACE" = 1 ]; then   # the pid file holds the strace pid; use its child dgf
    PID=$(pgrep -x dgf | head -1); echo "$PID" > "$OUT/dgf.pid"
fi
if [ "${GDB:-0}" = 1 ]; then   # the pid file holds gdb's pid; use the inferior
    cp "$OUT/dgf.pid" "$OUT/gdb.pid"
    for i in $(seq 1 20); do PID=$(pgrep -P "$(cat "$OUT/gdb.pid")" -x dgf | head -1); [ -n "$PID" ] && break; sleep 0.5; done
    echo "$PID" > "$OUT/dgf.pid"; echo "gdb pid $(cat "$OUT/gdb.pid"), inferior dgf pid $PID"
fi

DISP=$DISP OUT=$OUT DGF_PID=$PID SEED=$SEED MODE=$MODE GL=$GL RGATE_DIR=$OUT GLDT_OUT=${GLDT_OUT:-} ORIG_TS=${ORIG_TS:-2} \
    python3 -u "$RL/orig_result_shots.py" < /dev/null 2>&1 | tee "$OUT/run.log"
RC=${PIPESTATUS[0]}

# --- the "does it die" evidence, taken before cleanup kills anything
{
    echo "python exit $RC at $(date '+%F %T')"
    echo "dgf.pid file: $PID ; /proc/$PID exists: $([ -d /proc/$PID ] && echo yes || echo no)"
    [ -d "/proc/$PID" ] && echo "cmdline: $(tr '\0' ' ' < /proc/$PID/cmdline)  state: $(awk '{print $3}' /proc/$PID/stat)  exe: $(readlink /proc/$PID/exe)"
    echo "pgrep -x dgf: $(pgrep -x dgf | tr '\n' ' ')"
    [ -f "$OUT/exit.txt" ] && echo "exit.txt (written when the dgf process ended): $(cat "$OUT/exit.txt")" || echo "exit.txt: not present (dgf still running when this check ran)"
} > "$OUT/q1.txt" 2>&1
snap after
if [ "${CORE:-0}" = 1 ]; then
    CF=$(ls -t "$GAME_DIR"/core* 2>/dev/null | head -1)
    if [ -n "$CF" ] && [ "$CF" -nt "$OUT/xvfb.pid" ]; then
        ls -la "$CF" >> "$OUT/q1.txt"
        gdb -q -batch -ex "set pagination off" -ex "set print frame-arguments all" -ex "info threads" -ex "thread apply all bt 14" -ex "thread 1" -ex "bt full 8" \
            -ex "info registers" -ex 'x/16i $pc-24' -ex "info sharedlibrary" -ex "info proc mappings" "$GAME_DIR/dgf" "$CF" > "$OUT/core.bt.txt" 2>&1
        echo "core analysed: $OUT/core.bt.txt ($(wc -l < "$OUT/core.bt.txt") lines)" >> "$OUT/q1.txt"
        rm -f "$CF"
    else
        echo "CORE=1 but no new core file in $GAME_DIR" >> "$OUT/q1.txt"
    fi
fi
cat "$OUT/q1.txt"
cleanup
trap - EXIT
sleep 1
{ echo "after cleanup: exit.txt = $(cat "$OUT/exit.txt" 2>/dev/null)"; echo "cleanup began $(cat "$OUT/cleanup.txt" 2>/dev/null)"; } >> "$OUT/q1.txt"
tail -n 3 "$OUT/q1.txt"
# the shim logs every getMenuKey call: keep only the tail of game.log
tail -n 600 "$OUT/game.log" > "$OUT/game.tail" && rm -f "$OUT/game.log"
du -sh "$OUT" | cat
echo "done (python exit $RC); outputs in $OUT"
exit $RC
