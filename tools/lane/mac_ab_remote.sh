#!/bin/bash
# mac_ab_remote.sh TAG OUTTAG FRAME BINNAME - runs ON THE MAC (bash 3.2), started by tools/lane/mac_ab.sh.
# Env: GAME_ARGS, TIMEOUT_S, CFG (quoted NAME ENVWORDS pairs), DATA, MAC_HIDDEN (1 = hidden window), MAC_SEGV (1 = crash backtrace preload), DGF_ARCH.
# For each configuration: start the built game BINNAME with its env words, wait for the DGF_SHOT capture at swap FRAME,
# record wall time, process CPU time and RSS, kill only our own PID. One run at a time (slot "run").
set -u
. "$(dirname "$0")/mac_env.sh"
TAG=$1; OUTTAG=$2; FRAME=$3; BINNAME=$4
BUILD=$DGF_LAB/impl_lane/$TAG/build-$DGF_ARCH
OUT=$DGF_LAB/out/$OUTTAG
DATA=${DATA:-$DGF_LAB/gamedata/Data}
GAME_ARGS=${GAME_ARGS:--autostart=0:1 -debugdata}
TIMEOUT_S=${TIMEOUT_S:-900}
[ -x "$BUILD/$BINNAME" ] || { echo "no built $BINNAME for lane $TAG ($DGF_ARCH)" >&2; exit 3; }
[ -d "$DATA" ] || { echo "no game data at $DATA (run tools/lane/mac_data_sync.sh)" >&2; exit 3; }
run_all() {
    mkdir -p "$OUT"
    BIN=$BUILD/dgfimpl_$OUTTAG
    cp "$BUILD/$BINNAME" "$BIN"
    GAMEPID=""
    cleanup() {
        if [ -n "$GAMEPID" ] && kill -0 "$GAMEPID" 2>/dev/null; then kill "$GAMEPID" 2>/dev/null; sleep 2; kill -9 "$GAMEPID" 2>/dev/null; fi
        rm -f "$BIN"
    }
    trap cleanup EXIT
    # the same environment as the RPi5 capture (rpi5_ab.sh), minus the Mesa/llvmpipe words
    export DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_PAD2BTN=1
    export SDL_AUDIODRIVER=dummy ALSOFT_DRIVERS=null DGF_NO_AUDIO=1 DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=100
    export SDL_MAC_BACKGROUND_APP=1   # no Dock icon / no activation of the console user's desktop
    [ "${MAC_HIDDEN:-1}" = 1 ] && export DGF_HIDDEN_WINDOW=1
    SEGVENV=""
    if [ "${MAC_SEGV:-0}" = 1 ]; then   # crash backtrace preload (tools/lane/mac_segv.c), for the game process only
        SEGV=$DGF_LAB/bin/libmacsegv_$DGF_ARCH.dylib
        [ -f "$SEGV" ] || "$CXX" -arch "$DGF_ARCH" -dynamiclib -isysroot "$SDKROOT" -mmacosx-version-min=13.0 -o "$SEGV" "$DGF_LAB/bin/mac_segv.c" || exit 5
        SEGVENV="DYLD_INSERT_LIBRARIES=$SEGV"
    fi
    cd "$OUT"
    eval "set -- $CFG"
    while [ $# -ge 2 ]; do
        NAME=$1; ENVW=$2; shift 2
        rm -f "$OUT/$NAME.ppm" "$OUT/$NAME.console.log"
        T0=$(date +%s.%N)
        case " $ENVW " in *" UNSET_SKIP_WARNING=1 "*) UNSETW="-u DGF_SKIP_WARNING";; *) UNSETW="";; esac
        # shellcheck disable=SC2086
        env $UNSETW $SEGVENV DGF_SHOT="$OUT/$NAME.ppm" DGF_SHOT_AT_FRAME=$FRAME DGF_PERF=1 $ENVW "$BIN" "$DATA" $GAME_ARGS \
            > "$OUT/$NAME.console.log" 2>&1 < /dev/null &
        GAMEPID=$!
        t0=$(date +%s); lastcpu=""; stalled=0; status=ok
        while ! grep -q "DGF_SHOT saved" "$OUT/$NAME.console.log" 2>/dev/null; do
            kill -0 "$GAMEPID" 2>/dev/null || { status=exited; break; }
            [ $(( $(date +%s) - t0 )) -gt "$TIMEOUT_S" ] && { status=timeout; break; }
            cpu=$(ps -o cputime= -p "$GAMEPID" 2>/dev/null | tr -d ' ')
            if [ "$cpu" = "$lastcpu" ]; then stalled=$((stalled + 1)); else stalled=0; lastcpu=$cpu; fi
            [ $stalled -ge 120 ] && { status=HUNG; break; }
            sleep 0.5
        done
        T1=$(date +%s.%N)
        WALL=$(awk "BEGIN{printf \"%.2f\", $T1 - $T0}")
        if [ "$status" = ok ]; then
            sleep 1
            cpu=$(ps -o cputime= -p "$GAMEPID" 2>/dev/null | tr -d ' ')
            rss=$(ps -o rss= -p "$GAMEPID" 2>/dev/null | awk '{print int($1/1024)}')
            echo "RESULT $NAME status=ok wall=$WALL cpu=$cpu rss_mb=$rss load=\"$(uptime | sed 's/.*load averages*: //')\""
        else
            echo "RESULT $NAME status=$status wall=$WALL"
        fi
        if kill -0 "$GAMEPID" 2>/dev/null; then kill "$GAMEPID" 2>/dev/null; sleep 2; kill -9 "$GAMEPID" 2>/dev/null; fi
        GAMEPID=""
        sleep 1
    done
}
export -f run_all
export BUILD OUT DATA FRAME TIMEOUT_S GAME_ARGS CFG BINNAME OUTTAG MAC_HIDDEN MAC_SEGV
exec "$DGF_ENV/bin/python" "$DGF_LAB/bin/mac_slot.py" run 1 bash -c run_all
