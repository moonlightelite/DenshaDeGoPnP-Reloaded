#!/bin/bash
# menu_scn.sh TREE : the menu / screen scenarios of the reimplementation on the Windows PC, tree TREE (ARM or PACK): forced-screen boots (DGF_MENU_STEP) with one frame at a fixed frame
# (the scenarios of tools/lane/aar_val_win.sh: title, linesel) plus the diagram list, Start Check, options pages, Museum, TOP menu, the Get Credit result screen (swaps series), pause
# usage: menu_scn.sh TREE [scenario ...]   output: /code/pc_assets/fv_work/win_runs/menu_TREE/<scenario>.ppm (+ <scenario>_d/ for series), <scenario>.console.txt
set -u
TREE=$1; shift
FV=/code/pc_assets/fv_work
if [ "$TREE" = ARM ]; then DATA='C:\Users\<user>\densha\Data'; else DATA="C:\\Users\\<user>\\densha\\fvtrees\\$TREE\\Data"; fi
BASE="DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=100 DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_NO_AUDIO=1 DGF_PAD2BTN=1"
OUT=$FV/win_runs/menu_$TREE
mkdir -p $OUT
declare -A ENVS ARGS
add() { ENVS[$1]="$2"; ARGS[$1]="$3"; ORDER+=("$1"); }
ORDER=()
SH='DGF_SHOT_AT_FRAME=240 DGF_SHOT_AT_MENU=1 DGF_EXIT_AFTER=244'
add title "$SH" "-debugdata"
for l in 0 1 2 3; do add linesel$l "DGF_MENU_STEP=LineSelect:$l $SH" "-debugdata"; done
for ld in 0:1 1:1 2:2 3:1 1:8; do add diagram_${ld/:/_} "DGF_MENU_STEP=SubChoose:$ld $SH" "-debugdata"; done
add startcheck "DGF_MENU_STEP=StartCheck $SH" "-debugdata"
for r in 0 1 2 3 4; do add options$r "DGF_MENU_STEP=Options:$r $SH" "-debugdata"; done
for r in 0 1 2 3; do add topmenu$r "DGF_MENU_STEP=TopMenu:$r $SH" "-debugdata"; done
for p in 0 1 2; do add museum$p "DGF_MENU_STEP=Museum:$p $SH" "-debugdata"; done
add warning "DGF_MENU_STEP=Warning $SH" "-debugdata"
# the Get Credit result screen after a run (swap n = counter n)
add result_run "DGF_MENU_STEP=Result:Run:11:1234567:0:0:0 DGF_RESULT_DBG=1 DGF_RESULT_CREDITS=2500 DGF_SHOT_SWAPS=%FV_OUT%\\menu_${TREE}_result_run_d:1,24,60,110,160,200 DGF_EXIT_AFTER=210" "-debugdata"
add result_no "DGF_MENU_STEP=Result:No:5:300000 DGF_RESULT_DBG=1 DGF_SHOT_SWAPS=%FV_OUT%\\menu_${TREE}_result_no_d:1,40,120,200 DGF_EXIT_AFTER=210" "-debugdata"
# the pause menu in a run: autostart Yamanote 01, autodrive, Escape at loop 700, frames shortly after
add pause "DGF_AUTODRIVE=1 DGF_KEYSCRIPT=700:esc:3 DGF_SHOT_SWAPS=%FV_OUT%\\menu_${TREE}_pause_d:690,730,760 DGF_EXIT_AFTER=800" "-autostart=0:1 -undead -debugdata"
# the scenarios of tools/lane/aar_val_win.sh: departure standstill frames (start*), autodrive moving frames (move*) and the Osaki matched standstill
for l in 0 1 2 3; do add start$l "DGF_SHOT_AT_FRAME=150 DGF_EXIT_AFTER=152" "-autostart=$l:1 -debugdata"; done
for l in 0 1 2 3; do add move$l "DGF_SHOT_AT_FRAME=500 DGF_AUTODRIVE=1 DGF_KEYSCRIPT=200:x:30 DGF_SHOT_SWAPS=%FV_OUT%\\menu_${TREE}_move${l}_d:150,330 DGF_EXIT_AFTER=900" "-autostart=$l:1 -undead -debugdata"; done
add osaki_matched "DGF_NO_AUTODECIDE=1 DGF_KEYSCRIPT=F146:enter:6 DGF_FIXED_DT_FAST=100:124,100:200-262 DGF_START_TRACE=1 DGF_HUD_STATE=life=90 DGF_HUD_STATE_INTRO=1 DGF_EXIT_AFTER=347 DGF_SHOT_SWAPS=%FV_OUT%\\menu_${TREE}_osaki_matched_d:334 DGF_FIXED_DT_MS=16" "-autostart=0:1 -debugdata"
# the Museum movie viewer path (the reimplementation has no video decoder: moviePlay is reported, the ring goes on): boot the movie page and press Return a few times
add museum_movie "DGF_MENU_STEP=Museum:0:1 DGF_KEYSCRIPT=100:enter:3,180:enter:3,260:enter:3,340:enter:3 DGF_SHOT_AT_FRAME=400 DGF_SHOT_AT_MENU=1 DGF_EXIT_AFTER=420" "-debugdata"
WANT="$*"
for sc in "${ORDER[@]}"; do
  if [ -n "$WANT" ] && ! echo " $WANT " | grep -q " $sc "; then continue; fi
  N=menu_${TREE}_$sc
  T0=$(date +%s)
  echo "$sc: $(cd $FV && TMO=420 scripts/win_fv.sh $N dgf_fv.exe "$BASE DGF_SHOT=%FV_OUT%\\$N.ppm ${ENVS[$sc]}" "$DATA ${ARGS[$sc]}" $OUT/_w_$sc 420 2>&1 | grep -E "done:|TIMEOUT|frames" | tr '\n' ' ')  ($(( $(date +%s) - T0 )) s)"
  [ -s $OUT/_w_$sc/$N.ppm ] && mv -f $OUT/_w_$sc/$N.ppm $OUT/$sc.ppm
  [ -s $OUT/_w_$sc/$N.console.txt ] && mv -f $OUT/_w_$sc/$N.console.txt $OUT/$sc.console.txt
  [ -d $OUT/_w_$sc/${N}_d ] && [ -n "$(ls $OUT/_w_$sc/${N}_d 2>/dev/null)" ] && { rm -rf $OUT/${sc}_d; mv $OUT/_w_$sc/${N}_d $OUT/${sc}_d; }
  rm -rf $OUT/_w_$sc
done
echo "MENU DONE $TREE" >> $FV/menu_scn.log
