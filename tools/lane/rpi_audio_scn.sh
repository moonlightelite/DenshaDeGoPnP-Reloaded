#!/bin/bash
# rpi_audio_scn.sh TAG NAME "ENV words" "GAME ARGS" [OUTDIR] [TIMEOUT_S]
#
# One scripted AUDIO scenario on the RPi5 (native armhf, the system OpenAL Soft): the lane build ~/impl_lane/TAG/build/dgf (tools/lane/rpi5_build.sh TAG . dgf)
# runs under the slot locks (tools/lane/slot.sh, at most 2 heavy jobs) on its own Xvfb display with the OpenAL Soft LOOPBACK device
# (DGF_AUDIO_RENDER): the mix of the whole run is rendered into NAME.wav, no sound device is used, and the audio clock is the simulation clock,
# so the WAV and the event log line up with the Windows / Mac runs of the same scenario (tools/lane/win_audio_scn.sh, same ENV words):
#
#   tools/lane/rpi_audio_scn.sh aud depart "DGF_AUDIO_LOG=2 DGF_AUTODRIVE=1 DGF_KEYSCRIPT=700:x:30 DGF_EXIT_AFTER=6000" "-autostart=0:1 -debugdata -undead" ./scn_rpi_audio 1500
#   python3 tools/lane/audio_timeline.py scn_rpi_audio/depart.console.txt scn_rpi_audio/depart.wav
#
# The game's sim step is fixed (DGF_FIXED_DT_MS, default 20 here) so the rendered time does not depend on how fast the loaded RPi5 runs it. Only the
# unique copy of the binary started here is ever stopped (by its pid); other agents' dgf processes are never touched.
set -u
[ $# -ge 4 ] || { sed -n 2,14p "$0"; exit 2; }
TAG=$1; NAME=$2; ENVW=$3; GARGS=$4; OUTDIR=${5:-$PWD/scn_rpi_audio}; TMO=${6:-1500}
RPI=${RPI:-<user>@<lan-host-1>}
case "$TAG$NAME" in *[!A-Za-z0-9_.-]*) echo "bad TAG/NAME" >&2; exit 2;; esac
mkdir -p "$OUTDIR"
ssh -o ServerAliveInterval=30 "$RPI" "TAG='$TAG' NAME='$NAME' TMO='$TMO' ENVW=$(printf '%q' "$ENVW") GARGS=$(printf '%q' "$GARGS") bash -s" <<'REMOTE'
set -u
LANE=$HOME/impl_lane/$TAG
OUT=$HOME/impl_lane/out/aud_$NAME
DATA=${DATA:-$HOME/dgf_orig_run/Data}
[ -x "$LANE/build/dgf" ] || { echo "no built dgf for lane $TAG" >&2; exit 3; }
run_all() {
    DISP=":$((140 + LANE_SLOT))"
    rm -rf "$OUT"; mkdir -p "$OUT"
    BIN=$LANE/build/dgfaud_$$
    cp "$LANE/build/dgf" "$BIN"
    cleanup() {
        [ -n "${GAMEPID:-}" ] && [ -d "/proc/$GAMEPID" ] && { kill "$GAMEPID" 2>/dev/null; sleep 2; kill -9 "$GAMEPID" 2>/dev/null; }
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
    export DISPLAY=$DISP DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_PAD2BTN=1 DGF_SKIP_WARNING=1
    export SDL_AUDIODRIVER=dummy ALSOFT_DRIVERS=null LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe
    export DGF_FIXED_DT_MS=${DGF_FIXED_DT_MS:-20} DGF_PERF=1
    cd "$LANE/build"
    # shellcheck disable=SC2086
    ( env DGF_AUDIO_RENDER="$OUT/$NAME.wav" $ENVW script -qfc "$BIN $DATA $GARGS" /dev/null > "$OUT/$NAME.console.txt" 2>&1 < /dev/null ) &
    sleep 3
    GAMEPID=$(pgrep -n -x "$(basename "$BIN" | cut -c1-15)")
    t0=$(date +%s); status=ok
    while [ -d "/proc/$GAMEPID" ]; do
        [ $(( $(date +%s) - t0 )) -gt "$TMO" ] && { status=timeout; break; }
        sleep 2
    done
    echo "RESULT $NAME status=$status wall=$(( $(date +%s) - t0 )) load=\"$(cut -d' ' -f1-3 /proc/loadavg)\""
}
export -f run_all; export LANE OUT DATA GARGS ENVW TMO NAME
"$HOME/impl_lane/bin/slot.sh" run 2 "$HOME/impl_lane/bin/slot.sh" heavy 2 bash -c run_all
REMOTE
scp -q "$RPI:impl_lane/out/aud_$NAME/$NAME.console.txt" "$RPI:impl_lane/out/aud_$NAME/$NAME.wav" "$OUTDIR/" 2>/dev/null
ls -la "$OUTDIR" | grep "$NAME"
