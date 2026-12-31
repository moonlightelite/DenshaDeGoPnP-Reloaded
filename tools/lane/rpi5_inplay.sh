#!/bin/bash
# rpi5_inplay.sh TAG OUTTAG DEST [VAR=VALUE ...]
#
# Run the dgf built by rpi5_build.sh for TAG natively on the RPi5 (private Xvfb, llvmpipe,
# 1280x720), capture one frame, copy it to DEST (a local directory), convert it to PNG and
# print A/B metrics against the original reference frame.
#
# Default scenario = the matched Osaki standstill frame: `-autostart=0:1 -debugdata`, capture
# at swap 150, reference local/research/captures/2026-10-17_inplay/orig_p0.png.
# Environment knobs (give them as VAR=VALUE words after DEST, or in the environment):
#   FRAME=150          swap at which DGF_SHOT latches (DGF_SHOT_AT_FRAME)
#   GAME_ARGS="-autostart=0:1 -debugdata"   command line after the data dir
#   REF=<png>|none     reference image for the metrics (default orig_p0.png)
#   TIMEOUT_S=900      give up after this long
# Any other VAR=VALUE word is exported to the game (DGF_* tuning/probe variables, ...).
# At most 2 runs at once and 2 heavy jobs in total with builds (flock slots; private display :120-:122 per heavy slot). Never touches
# the desktop :0, Xvfb :97 (original capture) or :99 (another session).
set -eu
[ $# -ge 3 ] || { sed -n 2,20p "$0"; exit 2; }
TAG=$1; OUTTAG=$2; DEST=$3; shift 3
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
FRAME=${FRAME:-150}; GAME_ARGS=${GAME_ARGS:--autostart=0:1 -debugdata}
REF=${REF:-$HOME/code/densha_de_go_reimplementation/local/research/captures/2026-10-17_inplay/orig_p0.png}
TIMEOUT_S=${TIMEOUT_S:-900}
EXTRA=""
for kv in "$@"; do
    case "$kv" in
        FRAME=*) FRAME=${kv#FRAME=};;
        GAME_ARGS=*) GAME_ARGS=${kv#GAME_ARGS=};;
        REF=*) REF=${kv#REF=};;
        TIMEOUT_S=*) TIMEOUT_S=${kv#TIMEOUT_S=};;
        *=*) EXTRA="$EXTRA $(printf '%q' "$kv")";;
        *) echo "bad argument '$kv'" >&2; exit 2;;
    esac
done
case "$TAG$OUTTAG" in *[!A-Za-z0-9_.-]*) echo "bad TAG/OUTTAG" >&2; exit 2;; esac
mkdir -p "$DEST"

# Full RPi5 /tmp (other sessions' dumps): Xvfb cannot write /tmp/server-N.xkm. With less than 64 MB free (or PRIVATE_TMP=1)
# the remote script runs in a private mount namespace whose /tmp is ~/xtmp_impl on the SD card (no root, nothing deleted).
PRIVATE_TMP=${PRIVATE_TMP:-auto}
WRAP="bash -s"
if [ "$PRIVATE_TMP" = 1 ] || { [ "$PRIVATE_TMP" = auto ] && [ "$(ssh "$RPI" "df -Pm /tmp | awk 'NR==2{print \$4}'")" -lt 64 ]; }; then
    WRAP="mkdir -p \$HOME/xtmp_impl; exec unshare -Urm bash -c 'mount --bind \$HOME/xtmp_impl /tmp && mkdir -p /tmp/.X11-unix && exec bash -s'"
    WRAP="bash -c \"$WRAP\""
fi
ssh -o ServerAliveInterval=30 "$RPI" "TAG='$TAG' OUTTAG='$OUTTAG' FRAME='$FRAME' TIMEOUT_S='$TIMEOUT_S' GAME_ARGS='$GAME_ARGS' EXTRA=$(printf '%q' "$EXTRA") $WRAP" <<'REMOTE'
set -u
LANE=$HOME/impl_lane/$TAG
OUT=$HOME/impl_lane/out/$OUTTAG
DATA=${DATA:-$HOME/dgf_orig_run/Data}
[ -x "$LANE/build/dgf" ] || { echo "no built dgf for lane $TAG (run rpi5_build.sh first)" >&2; exit 3; }
run_game() {
    DISP=":$((120 + LANE_SLOT))"
    mkdir -p "$OUT"; rm -f "$OUT"/impl_"$OUTTAG".ppm "$OUT"/console.log "$OUT"/*.pid
    BIN=$LANE/build/dgfimpl_$OUTTAG       # distinct process name: the original is called dgf
    cp "$LANE/build/dgf" "$BIN"
    cleanup() {
        [ -s "$OUT/game.pid" ] && P=$(cat "$OUT/game.pid") && [ -d "/proc/$P" ] && kill "$P" 2>/dev/null
        sleep 2
        [ -s "$OUT/game.pid" ] && P=$(cat "$OUT/game.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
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
    export DGF_SHOT="$OUT/impl_$OUTTAG.ppm" DGF_SHOT_AT_FRAME=$FRAME
    eval "for kv in $EXTRA; do export \"\$kv\"; done"
    cd "$LANE/build"
    # shellcheck disable=SC2086
    script -qfc "$BIN $DATA $GAME_ARGS" "$OUT/console.log" > /dev/null 2>&1 < /dev/null &
    sleep 4
    pgrep -n -x "$(basename "$BIN" | cut -c1-15)" > "$OUT/game.pid"
    echo "slot $LANE_SLOT display $DISP game pid $(cat "$OUT/game.pid") frame $FRAME args: $GAME_ARGS"
    t0=$(date +%s)
    while [ ! -s "$OUT/impl_$OUTTAG.ppm" ]; do
        [ -d "/proc/$(cat "$OUT/game.pid")" ] || { echo "game exited before the capture (see console.log)" >&2; tail -5 "$OUT/console.log" | cut -c1-200; exit 5; }
        [ $(( $(date +%s) - t0 )) -gt "$TIMEOUT_S" ] && { echo "timeout waiting for the capture" >&2; exit 6; }
        sleep 3
    done
    sleep 3
    S1=$(stat -c %s "$OUT/impl_$OUTTAG.ppm"); sleep 2; S2=$(stat -c %s "$OUT/impl_$OUTTAG.ppm")
    [ "$S1" = "$S2" ] || echo "warning: PPM still growing"
    echo "capture ready after $(( $(date +%s) - t0 )) s"
}
export -f run_game; export LANE OUT OUTTAG DATA FRAME TIMEOUT_S GAME_ARGS EXTRA
"$HOME/impl_lane/bin/slot.sh" run 2 "$HOME/impl_lane/bin/slot.sh" heavy 2 bash -c run_game
REMOTE

scp -q "$RPI:impl_lane/out/$OUTTAG/impl_$OUTTAG.ppm" "$RPI:impl_lane/out/$OUTTAG/console.log" "$DEST/" 
mv -f "$DEST/console.log" "$DEST/impl_${OUTTAG}_console.log"
python3 -I - "$DEST/impl_$OUTTAG.ppm" "$DEST/impl_$OUTTAG.png" <<'PY'
import sys
from PIL import Image
Image.open(sys.argv[1]).save(sys.argv[2])
print("wrote", sys.argv[2])
PY
if [ "$REF" != none ] && [ -f "$REF" ]; then
    python3 -I "$REPO/tools/ab_frame_metrics.py" "$REF" "$DEST/impl_$OUTTAG.png" "$DEST/ab_$OUTTAG" | tail -12
fi
