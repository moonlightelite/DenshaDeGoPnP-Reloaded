#!/bin/bash
# win_hold.sh NAME RUNDIR AUTOSTART TREE EXITAFTER MARKS [EXTRA ENV WORDS] : one natural-drive replay (the original's lever log, DGF_LEVER_REPLAY) of a hold on the Windows PC,
# rendered (GPU on, no render skipping), my exe dgf_fv.exe, tree TREE (ARM = C:\Users\<user>\densha\Data, else C:\Users\<user>\densha\fvtrees\TREE\Data).
# MARKS = comma list of swap counts for DGF_SHOT_SWAPS or "-" ; output: OUT/NAME.console.txt, OUT/NAME_d/sw_<n>.ppm   (OUT = /code/pc_assets/fv_work/win_runs/NAME)
set -u
NAME=$1; RUN=$2; AUTO=$3; TREE=$4; EXITA=$5; MARKS=$6; EXTRA=${7:-}
H=$HOME/agent_data/win_build/h.sh
ENVTXT=$(cat $RUN/plan/env.txt | tr ' ' '\n' | grep -v -E "^DGF_(RENDER_SKIP_UNARMED|RENDER_EDGE_F|GLARM_J|GLRASTER_J|EXIT_AFTER)=" | tr '\n' ' ')
LV=lever_$(basename $RUN).txt
$H cmd 'mkdir C:\Users\<user>\densha\fv' > /dev/null 2>&1
$H push $RUN/plan/lever.txt fv/$LV
if [ "$TREE" = ARM ]; then DATA='C:\Users\<user>\densha\Data'; else DATA="C:\\Users\\<user>\\densha\\fvtrees\\$TREE\\Data"; fi
SH=""
[ "$MARKS" != "-" ] && SH="DGF_SHOT_SWAPS=%FV_OUT%\\${NAME}_d:$MARKS"
OUT=/code/pc_assets/fv_work/win_runs/$NAME
mkdir -p $OUT
/code/pc_assets/fv_work/scripts/win_fv.sh $NAME dgf_fv.exe "DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=16 DGF_WIDTH=1280 DGF_HEIGHT=720 ${NOAUDIO_WORD-DGF_NO_AUDIO=1} DGF_PAD2BTN=1 DGF_NAT_TRACE=1 DGF_START_TRACE=1 DGF_LEVER_REPLAY=C:\\Users\\<user>\\densha\\fv\\$LV $ENVTXT DGF_EXIT_AFTER=$EXITA $SH $EXTRA" "$DATA $AUTO -debugdata" $OUT ${TMO:-3000}
