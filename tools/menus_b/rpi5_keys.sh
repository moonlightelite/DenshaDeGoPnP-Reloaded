#!/bin/bash
# rpi5_keys.sh BUILDTAG OUTTAG DEST [FRAME=240] [GAME_ARGS="..."] [KEYS="..."] [VAR=VALUE ...]
#
# menus_b variant of tools/lane/rpi5_inplay.sh: runs the impl build of lane BUILDTAG (its build/dgf) on the RPi5
# under the same slot/Xvfb discipline, waits for the DGF_SHOT frame (the in-play standstill with the default
# -autostart=0:1 -debugdata), then injects KEYS into the game window and takes a scrot per shot step.
#   KEYS = comma separated steps: key:<keysym> | wait:<seconds> | shot:<name>   (shot -> <name>.png)
# Outputs: DEST/<name>.png for every shot, DEST/<OUTTAG>_console.log.
set -eu
[ $# -ge 3 ] || { sed -n 2,11p "$0"; exit 2; }
BUILDTAG=$1; OUTTAG=$2; DEST=$3; shift 3
RPI=${RPI:-<user>@<lan-host-1>}
FRAME=240; GAME_ARGS="-autostart=0:1 -debugdata"; KEYS=""; TIMEOUT_S=900; EXTRA=""
for kv in "$@"; do
    case "$kv" in
        FRAME=*) FRAME=${kv#FRAME=};;
        GAME_ARGS=*) GAME_ARGS=${kv#GAME_ARGS=};;
        KEYS=*) KEYS=${kv#KEYS=};;
        TIMEOUT_S=*) TIMEOUT_S=${kv#TIMEOUT_S=};;
        *=*) EXTRA="$EXTRA $(printf '%q' "$kv")";;
        *) echo "bad argument '$kv'" >&2; exit 2;;
    esac
done
case "$BUILDTAG$OUTTAG" in *[!A-Za-z0-9_.-]*) echo "bad BUILDTAG/OUTTAG" >&2; exit 2;; esac
mkdir -p "$DEST"

ssh -o ServerAliveInterval=30 "$RPI" "BUILDTAG='$BUILDTAG' OUTTAG='$OUTTAG' FRAME='$FRAME' TIMEOUT_S='$TIMEOUT_S' GAME_ARGS='$GAME_ARGS' KEYS='$KEYS' EXTRA=$(printf '%q' "$EXTRA") bash -s" <<'REMOTE'
set -u
LANE=$HOME/impl_lane/$BUILDTAG
OUT=$HOME/impl_lane/out/$OUTTAG
DATA=${DATA:-$HOME/dgf_orig_run/Data}
[ -x "$LANE/build/dgf" ] || { echo "no built dgf in $LANE" >&2; exit 3; }
run_game() {
    DISP=":$((120 + LANE_SLOT))"
    mkdir -p "$OUT"; rm -f "$OUT"/impl_"$OUTTAG".ppm "$OUT"/console.log "$OUT"/*.pid "$OUT"/*.png
    BIN=$LANE/build/dgfimpl_$OUTTAG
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
    script -qfc "$BIN $DATA $GAME_ARGS" "$OUT/console.log" > /dev/null 2>&1 < /dev/null &
    sleep 4
    pgrep -n -x "$(basename "$BIN" | cut -c1-15)" > "$OUT/game.pid"
    echo "slot $LANE_SLOT display $DISP game pid $(cat "$OUT/game.pid") frame $FRAME args: $GAME_ARGS keys: $KEYS"
    t0=$(date +%s)
    while [ ! -s "$OUT/impl_$OUTTAG.ppm" ]; do
        [ -d "/proc/$(cat "$OUT/game.pid")" ] || { echo "game exited before the ready frame" >&2; tail -5 "$OUT/console.log" | cut -c1-200; exit 5; }
        [ $(( $(date +%s) - t0 )) -gt "$TIMEOUT_S" ] && { echo "timeout waiting for the ready frame" >&2; exit 6; }
        sleep 3
    done
    echo "ready after $(( $(date +%s) - t0 )) s"
    sleep 3
    WIN=""
    for i in $(seq 1 30); do
        WIN=$(DISPLAY=$DISP xdotool search --name "Densha de Go" 2>/dev/null | head -1)
        [ -n "$WIN" ] && break
        sleep 1
    done
    echo "window ${WIN:-none}"
    # SDL reads the keyboard state of the focused window: use XTEST key events after focusing (no WM here).
    # X autorepeat would turn a long hold into repeated presses (Return toggles the pause): switch it off here
    DISPLAY=$DISP xset r off >/dev/null 2>&1 || true
    # no WM: put the pointer over the game (focus follows the pointer) and ask for focus too
    DISPLAY=$DISP xdotool mousemove --window "$WIN" 600 400 >/dev/null 2>&1 || true
    DISPLAY=$DISP xdotool windowfocus --sync "$WIN" >/dev/null 2>&1 || true
    sleep 1
    IFS=',' read -ra STEPS <<< "$KEYS"
    for st in "${STEPS[@]}"; do
        case "$st" in
            key:*) spec=${st#key:}; k=${spec%%:*}; hold=1.0; if [[ "$spec" == *:* ]]; then hold=${spec#*:}; fi
                   DISPLAY=$DISP xdotool keydown "$k"; sleep "$hold"; DISPLAY=$DISP xdotool keyup "$k" ;;
            wait:*) sleep "${st#wait:}" ;;
            shot:*) DISPLAY=$DISP scrot -o "$OUT/${st#shot:}.png" ;;
        esac
    done
    echo "keys done"
}
export -f run_game; export LANE OUT OUTTAG DATA FRAME TIMEOUT_S GAME_ARGS EXTRA KEYS
"$HOME/impl_lane/bin/slot.sh" run 2 "$HOME/impl_lane/bin/slot.sh" heavy 2 bash -c run_game
echo "remote done"
REMOTE

scp -q "$RPI:impl_lane/out/$OUTTAG/*.png" "$DEST/" || true
scp -q "$RPI:impl_lane/out/$OUTTAG/console.log" "$DEST/${OUTTAG}_console.log" || true
echo "fetched into $DEST"
