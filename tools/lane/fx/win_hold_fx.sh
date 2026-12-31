#!/bin/bash
# win_hold_fx.sh NAME RUNDIR AUTOSTART TREE EXITAFTER MARKS [EXTRA ENV WORDS]
# One natural-drive replay (the original's lever log, DGF_LEVER_REPLAY) of a hold on the Windows PC, rendered (GPU on, no render skipping), exe dgf_fx.exe in $WIN_ROOT,
# tree TREE ($WIN_ROOT\Data for TREE=ARM, else $WIN_ROOT\fx\trees\TREE\Data).  RUNDIR holds plan/lever.txt and plan/env.txt of the hold.
# MARKS = comma list of swap counts for DGF_SHOT_SWAPS or "-".  Output: $OUTBASE/NAME/NAME.console.txt and NAME_d/sw_<swap>.ppm  (OUTBASE default $FX/win_runs).
# Environment: see win_fx.sh; TMO = timeout in seconds (default 3000); NOAUDIO_WORD to override DGF_NO_AUDIO=1.
set -u
NAME=$1; RUN=$2; AUTO=$3; TREE=$4; EXITA=$5; MARKS=$6; EXTRA=${7:-}
H=${WIN_H:?}; R=${WIN_ROOT:?}; FXW=${FX:?}
HERE=$(cd "$(dirname "$0")" && pwd)
ENVTXT=$(cat "$RUN/plan/env.txt" | tr ' ' '\n' | grep -v -E "^DGF_(RENDER_SKIP_UNARMED|RENDER_EDGE_F|GLARM_J|GLRASTER_J|EXIT_AFTER)=" | tr '\n' ' ')
LV=lever_$(basename "$RUN").txt
$H cmd "mkdir $R\\fx" > /dev/null 2>&1
$H push "$RUN/plan/lever.txt" fx/$LV
if [ "$TREE" = ARM ]; then DATA="$R\\Data"; else DATA="$R\\fx\\trees\\$TREE\\Data"; fi
SH=""
[ "$MARKS" != "-" ] && SH="DGF_SHOT_SWAPS=%FX_OUT%\\${NAME}_d:$MARKS"
OUT=${OUTBASE:-$FXW/win_runs}/$NAME
mkdir -p "$OUT"
"$HERE/win_fx.sh" "$NAME" dgf_fx.exe "DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=16 DGF_WIDTH=1280 DGF_HEIGHT=720 ${NOAUDIO_WORD-DGF_NO_AUDIO=1} DGF_PAD2BTN=1 DGF_NAT_TRACE=1 DGF_START_TRACE=1 DGF_LEVER_REPLAY=$R\\fx\\$LV $ENVTXT DGF_EXIT_AFTER=$EXITA $SH $EXTRA" "$DATA $AUTO -debugdata" "$OUT" "${TMO:-3000}"
