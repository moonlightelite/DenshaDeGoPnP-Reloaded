#!/bin/bash
# rpi5_ab.sh TAG DEST FRAME BIN NAME1 "ENV1" NAME2 "ENV2" [NAME3 "ENV3" ...]
#
# A/B (or ABAB) timing and pixel-identity runs inside ONE slot hold: the configurations run back to back, one game at a
# time, on the same display, so the comparison is not spread over minutes of changing RPi5 load. For each configuration
# the game build/BIN is started with its ENV words (e.g. "DGF_PERF_LEGACY=1" or "" for the defaults), the capture at swap
# FRAME is taken, and wall time, process CPU time (user+sys over all threads: the load-independent number) and
# VmRSS/VmHWM at the capture are recorded. Afterwards every capture is compared with the first configuration's.
#
#   tools/lane/rpi5_ab.sh perf /tmp/ab 60 dgf legacy "DGF_PERF_LEGACY=1" fast "" legacy2 "DGF_PERF_LEGACY=1" fast2 ""
#
# A configuration word may start with "@binname" to run another binary of the same lane build tree (one build per
# commit under ~/impl_lane/TAG/build/binname); the rest of the word list are the environment words of that run.
# Environment: GAME_ARGS (default "-autostart=0:1 -debugdata"), TIMEOUT_S (900 per configuration), STALL_MAX (samples without CPU progress before a run is called HUNG, default 40; a
# loaded RPi5 can stall a game's asset load for 25 s), PROF=1 (preload the
# sigprof.c sampling profiler into every configuration and keep NAME.prof.txt + syms.txt; see rpi5_perf.sh).
# A configuration word UNSET_SKIP_WARNING=1 starts on the boot Warning screen; DGF_SHOT_AT_MENU=1 captures a menu frame.
# DATA_DIR=/path/on/the/RPi5 runs on another Data tree (default ~/dgf_orig_run/Data, the ARM build's files), e.g. a PC-rebuilt tree.
set -eu
[ $# -ge 6 ] || { sed -n 2,16p "$0"; exit 2; }
TAG=$1; DEST=$2; FRAME=$3; BINNAME=$4; shift 4
RPI=${RPI:-<user>@<lan-host-1>}
GAME_ARGS=${GAME_ARGS:--autostart=0:1 -debugdata}
TIMEOUT_S=${TIMEOUT_S:-900}
NAMES=(); ENVS=()
while [ $# -ge 2 ]; do NAMES+=("$1"); ENVS+=("$2"); shift 2; done
case "$TAG$BINNAME" in *[!A-Za-z0-9_.-]*) echo "bad TAG/BIN" >&2; exit 2;; esac
for n in "${NAMES[@]}"; do case "$n" in *[!A-Za-z0-9_.-]*) echo "bad config name '$n'" >&2; exit 2;; esac; done
mkdir -p "$DEST"
PROF=${PROF:-}
if [ -n "$PROF" ]; then
    HERE=$(cd "$(dirname "$0")" && pwd)
    scp -q "$HERE/sigprof.c" "$RPI:impl_lane/bin/sigprof.c"
    ssh "$RPI" 'gcc -shared -fPIC -O2 -o ~/impl_lane/bin/libsigprof.so ~/impl_lane/bin/sigprof.c -ldl -lpthread' || { echo "sigprof build failed" >&2; exit 7; }
fi
OUTTAG=ab_$$
CFG=""
for i in "${!NAMES[@]}"; do CFG="$CFG$(printf '%q' "${NAMES[$i]}") $(printf '%q' "${ENVS[$i]}") "; done

# Full RPi5 /tmp (other sessions' dumps): Xvfb cannot write /tmp/server-N.xkm. With less than 64 MB free (or PRIVATE_TMP=1)
# the remote script runs in a private mount namespace whose /tmp is ~/xtmp_impl on the SD card (no root, nothing deleted).
PRIVATE_TMP=${PRIVATE_TMP:-auto}
WRAP="bash -s"
if [ "$PRIVATE_TMP" = 1 ] || { [ "$PRIVATE_TMP" = auto ] && [ "$(ssh "$RPI" "df -Pm /tmp | awk 'NR==2{print \$4}'")" -lt 64 ]; }; then
    WRAP="mkdir -p \$HOME/xtmp_impl; exec unshare -Urm bash -c 'mount --bind \$HOME/xtmp_impl /tmp && mkdir -p /tmp/.X11-unix && exec bash -s'"
    WRAP="bash -c \"$WRAP\""
fi
ssh -o ServerAliveInterval=30 "$RPI" "DATA='${DATA_DIR:-}' TAG='$TAG' OUTTAG='$OUTTAG' FRAME='$FRAME' BINNAME='$BINNAME' TIMEOUT_S='$TIMEOUT_S' STALL_MAX='${STALL_MAX:-40}' PROF='$PROF' GAME_ARGS='$GAME_ARGS' CFG=$(printf '%q' "$CFG") $WRAP" <<'REMOTE'
set -u
LANE=$HOME/impl_lane/$TAG
OUT=$HOME/impl_lane/out/$OUTTAG
DATA=${DATA:-$HOME/dgf_orig_run/Data}
[ -x "$LANE/build/$BINNAME" ] || { echo "no built $BINNAME for lane $TAG" >&2; exit 3; }
run_all() {
    DISP=":$((120 + LANE_SLOT))"
    mkdir -p "$OUT"
    BIN=$LANE/build/dgfimpl_$OUTTAG
    cp "$LANE/build/$BINNAME" "$BIN"
    GAMEPID=""
    cleanup() {
        [ -n "$GAMEPID" ] && [ -d "/proc/$GAMEPID" ] && { kill "$GAMEPID" 2>/dev/null; sleep 2; kill -9 "$GAMEPID" 2>/dev/null; }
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
    cd "$LANE/build"
    eval "set -- $CFG"
    while [ $# -ge 2 ]; do
        NAME=$1; ENVW=$2; shift 2
        # a configuration may name its own binary: "@binname ENV=VALUE ..." (default: BINNAME)
        CBIN=$BINNAME
        case "$ENVW" in
            @*) first=${ENVW%% *}; CBIN=${first#@}
                if [ "$first" = "$ENVW" ]; then ENVW=""; else ENVW=${ENVW#* }; fi;;
        esac
        [ -x "$LANE/build/$CBIN" ] || { echo "RESULT $NAME status=nobin"; continue; }
        cp "$LANE/build/$CBIN" "$BIN"
        rm -f "$OUT/$NAME.ppm" "$OUT/$NAME.console.log"
        T0=$(date +%s.%N)
        # shellcheck disable=SC2086
        # the word UNSET_SKIP_WARNING=1 starts the game on the boot Warning screen (DGF_SKIP_WARNING is a presence test)
        ( case " $ENVW " in *" UNSET_SKIP_WARNING=1 "*) unset DGF_SKIP_WARNING;; esac
          if [ -n "$PROF" ]; then export LD_PRELOAD=$HOME/impl_lane/bin/libsigprof.so SIGPROF_OUT=$OUT/$NAME.prof.txt SIGPROF_HZ=200; fi
          env DGF_SHOT="$OUT/$NAME.ppm" DGF_SHOT_AT_FRAME=$FRAME DGF_PERF=1 $ENVW \
            script -qfc "$BIN $DATA $GAME_ARGS" /dev/null 2>&1 < /dev/null \
            | perl -MTime::HiRes=time -ne 'BEGIN{$|=1;$t0=time} printf("%7.2f %s",time-$t0,$_)' > "$OUT/$NAME.console.log" ) &
        sleep 3
        GAMEPID=$(pgrep -n -x "$(basename "$BIN" | cut -c1-15)")
        t0=$(date +%s); lastcpu=""; stalled=0; status=ok
        while [ ! -s "$OUT/$NAME.ppm" ]; do
            [ -d "/proc/$GAMEPID" ] || { status=exited; break; }
            [ $(( $(date +%s) - t0 )) -gt "$TIMEOUT_S" ] && { status=timeout; break; }
            cpu=$(awk '{print $14+$15}' /proc/$GAMEPID/stat 2>/dev/null)
            if [ "$cpu" = "$lastcpu" ]; then stalled=$((stalled + 1)); else stalled=0; lastcpu=$cpu; fi
            [ $stalled -ge "${STALL_MAX:-40}" ] && { status=HUNG; break; }
            sleep 0.5
        done
        T1=$(date +%s.%N)
        if [ "$status" = ok ]; then
            ticks=$(awk '{print $14, $15}' /proc/$GAMEPID/stat)
            rss=$(awk '/^VmRSS/{print int($2/1024)}' /proc/$GAMEPID/status); hwm=$(awk '/^VmHWM/{print int($2/1024)}' /proc/$GAMEPID/status)
            { cat /proc/$GAMEPID/smaps_rollup 2>/dev/null
              echo "== 20 largest mappings (kB rss, range, name)"
              awk '/^[0-9a-f]+-[0-9a-f]+ /{name=$6; range=$1} /^Rss:/{print $2, range, name}' /proc/$GAMEPID/smaps 2>/dev/null | sort -rn | head -20
              echo "== threads (comm utime stime in 10 ms ticks)"
              for t in /proc/$GAMEPID/task/*; do awk '{print $2, $14, $15}' "$t/stat" 2>/dev/null; done
            } > "$OUT/$NAME.smaps.txt"
            echo "RESULT $NAME status=ok wall=$(echo "$T1 - $T0" | bc) ticks_user_sys=\"$ticks\" rss_mb=$rss hwm_mb=$hwm load=\"$(cut -d' ' -f1-3 /proc/loadavg)\""
        else
            echo "RESULT $NAME status=$status wall=$(echo "$T1 - $T0" | bc)"
        fi
        if [ -n "$PROF" ] && [ "$status" = ok ]; then kill -USR2 "$GAMEPID"; sleep 4; fi
        sleep 2
        [ -d "/proc/$GAMEPID" ] && { kill "$GAMEPID" 2>/dev/null; sleep 2; kill -9 "$GAMEPID" 2>/dev/null; }
        GAMEPID=""
        sleep 1
    done
}
export -f run_all; export LANE OUT OUTTAG DATA FRAME TIMEOUT_S GAME_ARGS CFG BINNAME PROF
"$HOME/impl_lane/bin/slot.sh" run 2 "$HOME/impl_lane/bin/slot.sh" heavy 2 bash -c run_all
REMOTE

if [ -n "$PROF" ]; then ssh "$RPI" "nm -C -n --defined-only ~/impl_lane/$TAG/build/$BINNAME > ~/impl_lane/out/$OUTTAG/syms.txt"; fi
scp -q "$RPI:impl_lane/out/$OUTTAG/*.ppm" "$RPI:impl_lane/out/$OUTTAG/*.console.log" "$RPI:impl_lane/out/$OUTTAG/*.smaps.txt" "$DEST/" 2>/dev/null || true
if [ -n "$PROF" ]; then scp -q "$RPI:impl_lane/out/$OUTTAG/*.prof.txt" "$RPI:impl_lane/out/$OUTTAG/syms.txt" "$DEST/" 2>/dev/null || true; fi
python3 -I - "$DEST" "${NAMES[@]}" <<'PY'
import sys
import numpy as np
from PIL import Image
dest, names = sys.argv[1], sys.argv[2:]


def load(n):
    try:
        return np.asarray(Image.open("%s/%s.ppm" % (dest, n)).convert("RGB")).astype(int)
    except Exception:
        return None


ref = load(names[0])
for n in names:
    im = load(n)
    if im is None or ref is None or im.shape != ref.shape:
        print("%-12s no capture to compare" % n)
        continue
    d = np.abs(im - ref)
    print("%-12s differing pixels vs %s: %d  (MAE %.4f)" % (n, names[0], int((d.sum(axis=2) > 0).sum()), d.mean()))
PY
