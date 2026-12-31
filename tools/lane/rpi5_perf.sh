#!/bin/bash
# rpi5_perf.sh TAG OUTTAG DEST [VAR=VALUE ...]
#
# Like rpi5_inplay.sh (same scenario, same slots, same defaults) but instrumented for the perf lane:
#   * the console log is timestamped (seconds since the game start) so the boot phases can be read off,
#   * VmRSS / VmHWM / threads of the game are sampled every second into DEST/impl_OUTTAG_rss.log,
#   * /proc/PID/smaps_rollup and the 25 largest mappings at the moment of the capture go to DEST/impl_OUTTAG_smaps.txt,
#   * the exact wall-clock time to the capture file is printed ("capture at X.X s"),
#   * BIN=name runs build/<name> instead of build/dgf (keep a copy of an earlier build for A/B: cp build/dgf build/dgf_base),
#   * PROF=1 preloads tools/lane/sigprof.c (per-thread CPU-time sampling profiler, PROF_HZ=200) and writes
#     DEST/impl_OUTTAG_prof.txt (threads, modules, hottest PCs) plus the binary's symbol table impl_OUTTAG_syms.txt;
#     resolve with tools/lane/symbolize_prof.py.
# Environment knobs are the ones of rpi5_inplay.sh (FRAME, GAME_ARGS, REF, TIMEOUT_S, other VAR=VALUE words are
# exported to the game). DGF_PERF=1 / DGF_UPLOAD_STATS=1 / DGF_FRAMETIME=1 are the probes of src/render/perf_probe.h.
set -eu
[ $# -ge 3 ] || { sed -n 2,14p "$0"; exit 2; }
TAG=$1; OUTTAG=$2; DEST=$3; shift 3
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
FRAME=${FRAME:-150}; GAME_ARGS=${GAME_ARGS:--autostart=0:1 -debugdata}
REF=${REF:-$HOME/code/densha_de_go_reimplementation/local/research/captures/2026-10-17_inplay/lead_impl_basecam.png}
TIMEOUT_S=${TIMEOUT_S:-900}
BINNAME=dgf
PROF=""
DRIVER=""        # DRIVER=tools/lane/impl_drive.py: a key-driven run (xdotool on the private display); the run ends when the driver exits
DRIVER_STOPS=2
PROF_HZ=200
EXTRA=""
for kv in "$@"; do
    case "$kv" in
        FRAME=*) FRAME=${kv#FRAME=};;
        GAME_ARGS=*) GAME_ARGS=${kv#GAME_ARGS=};;
        REF=*) REF=${kv#REF=};;
        TIMEOUT_S=*) TIMEOUT_S=${kv#TIMEOUT_S=};;
        BIN=*) BINNAME=${kv#BIN=};;
        PROF=*) PROF=${kv#PROF=};;
        PROF_HZ=*) PROF_HZ=${kv#PROF_HZ=};;
        DRIVER=*) DRIVER=${kv#DRIVER=};;
        DRIVER_STOPS=*) DRIVER_STOPS=${kv#DRIVER_STOPS=};;
        *=*) EXTRA="$EXTRA $(printf '%q' "$kv")";;
        *) echo "bad argument '$kv'" >&2; exit 2;;
    esac
done
case "$TAG$OUTTAG$BINNAME" in *[!A-Za-z0-9_.-]*) echo "bad TAG/OUTTAG/BIN" >&2; exit 2;; esac
mkdir -p "$DEST"
if [ -n "$DRIVER" ]; then
    scp -q "$DRIVER" "$RPI:impl_lane/bin/impl_drive_$OUTTAG.py"
fi
if [ -n "$PROF" ]; then
    scp -q "$HERE/sigprof.c" "$RPI:impl_lane/bin/sigprof.c"
    ssh "$RPI" 'mkdir -p ~/xtmp_build; TMPDIR=$HOME/xtmp_build gcc -shared -fPIC -O2 -o ~/impl_lane/bin/libsigprof.so ~/impl_lane/bin/sigprof.c -ldl -lpthread' || { echo "sigprof build failed" >&2; exit 7; }
fi

# Full RPi5 /tmp (other sessions' dumps): Xvfb cannot write /tmp/server-N.xkm. With less than 64 MB free (or PRIVATE_TMP=1)
# the remote script runs in a private mount namespace whose /tmp is ~/xtmp_impl on the SD card (as rpi5_inplay.sh).
PRIVATE_TMP=${PRIVATE_TMP:-auto}
WRAP="bash -s"
if [ "$PRIVATE_TMP" = 1 ] || { [ "$PRIVATE_TMP" = auto ] && [ "$(ssh "$RPI" "df -Pm /tmp | awk 'NR==2{print \$4}'")" -lt 64 ]; }; then
    WRAP="mkdir -p \$HOME/xtmp_impl; exec unshare -Urm bash -c 'mount --bind \$HOME/xtmp_impl /tmp && mkdir -p /tmp/.X11-unix && exec bash -s'"
    WRAP="bash -c \"$WRAP\""
fi
ssh -o ServerAliveInterval=30 "$RPI" "TAG='$TAG' OUTTAG='$OUTTAG' FRAME='$FRAME' TIMEOUT_S='$TIMEOUT_S' BINNAME='$BINNAME' PROF='$PROF' PROF_HZ='$PROF_HZ' DRIVER='$DRIVER' DRIVER_STOPS='$DRIVER_STOPS' GAME_ARGS='$GAME_ARGS' EXTRA=$(printf '%q' "$EXTRA") $WRAP" <<'REMOTE'
set -u
LANE=$HOME/impl_lane/$TAG
OUT=$HOME/impl_lane/out/$OUTTAG
DATA=${DATA:-$HOME/dgf_orig_run/Data}
[ -x "$LANE/build/$BINNAME" ] || { echo "no built $BINNAME for lane $TAG (run rpi5_build.sh first)" >&2; exit 3; }
run_game() {
    DISP=":$((120 + LANE_SLOT))"
    mkdir -p "$OUT"; rm -f "$OUT"/impl_"$OUTTAG".ppm "$OUT"/console.log "$OUT"/*.pid "$OUT"/rss.log "$OUT"/smaps.txt
    BIN=$LANE/build/dgfimpl_$OUTTAG       # distinct process name: the original is called dgf
    cp "$LANE/build/$BINNAME" "$BIN"
    cleanup() {
        [ -s "$OUT/game.pid" ] && P=$(cat "$OUT/game.pid") && [ -d "/proc/$P" ] && kill "$P" 2>/dev/null
        sleep 2
        [ -s "$OUT/game.pid" ] && P=$(cat "$OUT/game.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
        [ -s "$OUT/driver.pid" ] && D=$(cat "$OUT/driver.pid") && { pkill -P "$D" 2>/dev/null; kill "$D" 2>/dev/null; }
        [ -s "$OUT/xvfb.pid" ] && X=$(cat "$OUT/xvfb.pid") && [ -d "/proc/$X" ] && kill "$X" 2>/dev/null
        rm -f "$BIN"
    }
    trap cleanup EXIT
    started=0
    for attempt in 1 2 3; do
        rm -f "/tmp/.X${DISP#:}-lock" "/tmp/.X11-unix/X${DISP#:}" 2>/dev/null
        setsid Xvfb "$DISP" -screen 0 1280x720x24 -nolisten tcp > "$OUT/xvfb.log" 2>&1 < /dev/null &
        echo $! > "$OUT/xvfb.pid"
        for i in $(seq 1 30); do DISPLAY=$DISP xdpyinfo >/dev/null 2>&1 && break; sleep 0.5; done
        if DISPLAY=$DISP xdpyinfo >/dev/null 2>&1; then started=1; break; fi
        kill "$(cat "$OUT/xvfb.pid")" 2>/dev/null; sleep 3
    done
    [ $started = 1 ] || { echo "Xvfb $DISP failed" >&2; exit 4; }
    export DISPLAY=$DISP DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_PAD2BTN=1
    export SDL_AUDIODRIVER=dummy ALSOFT_DRIVERS=null DGF_NO_AUDIO=1 DGF_SKIP_WARNING=1
    export LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe
    # a fixed simulation step per loop iteration: a capture at swap N must not depend on how fast the frames are
    # (the sim otherwise advances by the wall-clock time, clamped to 100 ms); config word DGF_FIXED_DT_MS=0 = real time
    export DGF_FIXED_DT_MS=100
    export DGF_SHOT="$OUT/impl_$OUTTAG.ppm" DGF_SHOT_AT_FRAME=$FRAME
    eval "for kv in $EXTRA; do export \"\$kv\"; done"
    if [ -n "$PROF" ]; then
        export LD_PRELOAD=$HOME/impl_lane/bin/libsigprof.so SIGPROF_OUT=$OUT/prof.txt SIGPROF_HZ=$PROF_HZ
    fi
    cd "$LANE/build"
    T0=$(date +%s.%N)
    # shellcheck disable=SC2086
    ( script -qfc "$BIN $DATA $GAME_ARGS" /dev/null 2>&1 < /dev/null \
        | perl -MTime::HiRes=time -ne 'BEGIN{$|=1;$t0=time} printf("%7.2f %s",time-$t0,$_)' > "$OUT/console.log" ) &
    sleep 3
    pgrep -n -x "$(basename "$BIN" | cut -c1-15)" > "$OUT/game.pid"
    P=$(cat "$OUT/game.pid")
    echo "slot $LANE_SLOT display $DISP game pid $P frame $FRAME bin $BINNAME args: $GAME_ARGS"
    # 1 Hz sampler of the game's memory state and CPU time (utime stime in clock ticks of 10 ms, all threads).
    ( while [ -d "/proc/$P" ]; do
        echo "$(date +%s.%N) $(grep -E '^(VmRSS|VmHWM|Threads)' /proc/$P/status 2>/dev/null | tr -s ' \t\n' ' ') cpu_ticks: $(awk '{print $14, $15}' /proc/$P/stat 2>/dev/null)" >> "$OUT/rss.log"
        sleep 1
      done ) &
    if [ -n "$DRIVER" ]; then
        rm -f "$OUT/driver.done"
        ( python3 "$HOME/impl_lane/bin/impl_drive_$OUTTAG.py" "$DISP" "$OUT/console.log" "$OUT" "$DRIVER_STOPS" > "$OUT/driver.out" 2>&1; touch "$OUT/driver.done" ) &
        echo $! > "$OUT/driver.pid"
    fi
    t0=$(date +%s)
    lastcpu=""; stalled=0
    while [ ! -s "$OUT/impl_$OUTTAG.ppm" ] && [ ! -e "$OUT/driver.done" ]; do
        [ -d "/proc/$P" ] || { echo "game exited before the capture (see console.log)" >&2; tail -5 "$OUT/console.log" | cut -c1-200; exit 5; }
        [ $(( $(date +%s) - t0 )) -gt "$TIMEOUT_S" ] && { echo "timeout waiting for the capture" >&2; exit 6; }
        # a hung game (every thread parked in a futex) burns no CPU: give up after 20 s instead of the full timeout
        cpu=$(awk '{print $14+$15}' /proc/$P/stat 2>/dev/null)
        if [ "$cpu" = "$lastcpu" ]; then stalled=$((stalled + 1)); else stalled=0; lastcpu=$cpu; fi
        [ $stalled -ge 40 ] && { echo "game stalled: no CPU time for 20 s (hang) - last log lines:" >&2; tail -3 "$OUT/console.log" | cut -c1-200 >&2; exit 8; }
        sleep 0.5
    done
    [ -s "$OUT/impl_$OUTTAG.ppm" ] || cp /dev/null "$OUT/impl_$OUTTAG.ppm"   # driver-ended run: no final shot
    T1=$(date +%s.%N)
    echo "capture at $(echo "$T1 - $T0" | bc) s after the game start"
    { echo "== smaps_rollup"; cat /proc/$P/smaps_rollup 2>/dev/null
      echo "== 25 largest mappings (kB rss, size, name)"
      awk '/^[0-9a-f]+-[0-9a-f]+ /{name=$6; range=$1} /^Rss:/{print $2, range, name}' /proc/$P/smaps 2>/dev/null | sort -rn | head -25
      echo "== threads (comm utime stime in 10 ms ticks)"
      for t in /proc/$P/task/*; do awk '{print $2, $14, $15}' "$t/stat" 2>/dev/null; done
      echo "== process cpu (utime stime ticks), load average at capture: $(cat /proc/loadavg)"
      awk '{print $14, $15}' /proc/$P/stat
    } > "$OUT/smaps.txt"
    if [ -n "$PROF" ]; then
        kill -USR2 "$P"; sleep 4
        nm -C -n --defined-only "$LANE/build/$BINNAME" > "$OUT/syms.txt" 2>/dev/null
    fi
    sleep 3
    S1=$(stat -c %s "$OUT/impl_$OUTTAG.ppm"); sleep 2; S2=$(stat -c %s "$OUT/impl_$OUTTAG.ppm")
    [ "$S1" = "$S2" ] || echo "warning: PPM still growing"
}
export -f run_game; export LANE OUT OUTTAG DATA FRAME TIMEOUT_S GAME_ARGS EXTRA BINNAME PROF PROF_HZ DRIVER DRIVER_STOPS
"$HOME/impl_lane/bin/slot.sh" run 2 "$HOME/impl_lane/bin/slot.sh" heavy 2 bash -c run_game
REMOTE

scp -q "$RPI:impl_lane/out/$OUTTAG/impl_$OUTTAG.ppm" "$RPI:impl_lane/out/$OUTTAG/console.log" \
    "$RPI:impl_lane/out/$OUTTAG/rss.log" "$RPI:impl_lane/out/$OUTTAG/smaps.txt" "$DEST/" || true
[ -z "$DRIVER" ] || scp -q "$RPI:impl_lane/out/$OUTTAG/drive.log" "$RPI:impl_lane/out/$OUTTAG/driver.out" "$DEST/" || true
[ -z "$DRIVER" ] || scp -q "$RPI:impl_lane/out/$OUTTAG/shot_*.png" "$DEST/" 2>/dev/null || true   # SHOT_EVERY=N screenshots of impl_drive.py
mv -f "$DEST/console.log" "$DEST/impl_${OUTTAG}_console.log"
mv -f "$DEST/rss.log" "$DEST/impl_${OUTTAG}_rss.log"
mv -f "$DEST/smaps.txt" "$DEST/impl_${OUTTAG}_smaps.txt"
if [ -n "$PROF" ]; then
    scp -q "$RPI:impl_lane/out/$OUTTAG/prof.txt" "$DEST/impl_${OUTTAG}_prof.txt" || true
    scp -q "$RPI:impl_lane/out/$OUTTAG/syms.txt" "$DEST/impl_${OUTTAG}_syms.txt" || true
fi
python3 -I - "$DEST/impl_$OUTTAG.ppm" "$DEST/impl_$OUTTAG.png" <<'PY'
import sys
from PIL import Image
Image.open(sys.argv[1]).save(sys.argv[2])
print("wrote", sys.argv[2])
PY
if [ "$REF" != none ] && [ -f "$REF" ]; then
    python3 -I - "$REF" "$DEST/impl_$OUTTAG.png" <<'PY'
import sys
import numpy as np
from PIL import Image
a = np.asarray(Image.open(sys.argv[1]).convert("RGB")).astype(int)
b = np.asarray(Image.open(sys.argv[2]).convert("RGB")).astype(int)
if a.shape != b.shape:
    print("shape mismatch", a.shape, b.shape)
else:
    d = np.abs(a - b)
    print("differing pixels vs REF: %d of %d, MAE %.4f" % ((d.sum(axis=2) > 0).sum(), a.shape[0] * a.shape[1], d.mean()))
PY
fi
