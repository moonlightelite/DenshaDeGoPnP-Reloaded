#!/bin/bash
# aar_val_win.sh EXE TREE DEST [SCENARIO ...]
#
# The Windows PC counterpart of aar_val_impl.sh: the reimplementation on one Data tree (win_val_trees.sh builds them under
# WIN_ROOT\aarval\<TREE>\Data), scenarios as in aar_val_impl.sh (move0..move3 = autodrive + exterior view, frames at
# swaps 150 / 330 / 500; start0..start3; osaki_matched; title; linesel).  EXE = a build of dgf.exe already pushed to
# WIN_ROOT (own copy, never another agent's exe).  DEST/<scenario>.ppm, DEST/<scenario>_sN.ppm, DEST/<scenario>.console.txt.
# The frames of this lane are comparable with each other (tree against tree), NOT with the RPi5 md5s.
# Environment (required): WIN_HOST, WIN_SSH_KEY, WIN_H, WIN_ROOT (backslash form, e.g. C:\Users\NAME\densha), see win_aarval.sh.
set -u
[ $# -ge 3 ] || { sed -n 2,9p "$0"; exit 2; }
EXE=$1; TREE=$2; DEST=$3; shift 3
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$DEST"
SCEN=("$@"); [ ${#SCEN[@]} -gt 0 ] || SCEN=(osaki_matched title linesel start0 start1 start2 start3 move0 move1 move2 move3)
WIN_ROOT=${WIN_ROOT:?set WIN_ROOT (see the header)}
DATA="$WIN_ROOT\\aarval\\$TREE\\Data"
[ "$TREE" = ARM ] && DATA="$WIN_ROOT\\Data"      # the lane's ARM Data (the original files)
BASE="DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=100 DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_NO_AUDIO=1 DGF_PAD2BTN=1"
for sc in "${SCEN[@]}"; do
    N=${TREE}_$sc
    D='%AARV_OUT%'"\\${N}_d"
    case "$sc" in
        osaki_matched)
            GA="$DATA -autostart=0:1 -debugdata"
            ENVW="$BASE DGF_SHOT=%AARV_OUT%\\$N.ppm DGF_NO_AUTODECIDE=1 DGF_KEYSCRIPT=F146:enter:6 DGF_FIXED_DT_MS=16 DGF_FIXED_DT_FAST=100:124,100:200-262 DGF_START_TRACE=1 DGF_HUD_STATE=life=90 DGF_HUD_STATE_INTRO=1 DGF_EXIT_AFTER=347 DGF_SHOT_SWAPS=$D:334"; TMO=900;;
        title)    GA="$DATA -debugdata"; ENVW="$BASE DGF_SHOT=%AARV_OUT%\\$N.ppm DGF_SHOT_AT_FRAME=240 DGF_SHOT_AT_MENU=1 DGF_EXIT_AFTER=244"; TMO=600;;
        linesel)  GA="$DATA -debugdata"; ENVW="$BASE DGF_SHOT=%AARV_OUT%\\$N.ppm DGF_SHOT_AT_FRAME=240 DGF_MENU_STEP=LineSelect DGF_SHOT_AT_MENU=1 DGF_EXIT_AFTER=244"; TMO=600;;
        start[0-3]) L=${sc#start}; GA="$DATA -autostart=$L:1 -debugdata"; ENVW="$BASE DGF_SHOT=%AARV_OUT%\\$N.ppm DGF_SHOT_AT_FRAME=150 DGF_EXIT_AFTER=152"; TMO=600;;
        move[0-3])  L=${sc#move}; GA="$DATA -autostart=$L:1 -undead -debugdata"
            ENVW="$BASE DGF_SHOT=%AARV_OUT%\\$N.ppm DGF_SHOT_AT_FRAME=500 DGF_AUTODRIVE=1 DGF_KEYSCRIPT=200:x:30 DGF_SHOT_SWAPS=$D:150,330 DGF_EXIT_AFTER=900"; TMO=1200;;
        *) echo "unknown scenario $sc" >&2; continue;;
    esac
    echo "== $sc ($EXE on $TREE)"
    "$HERE/win_aarval.sh" "$N" "$EXE" "$ENVW" "$GA" "$DEST/_w_$sc" "$TMO" 2>&1 | grep -E "done:|TIMEOUT|shot" | sed 's/^/   /'
    [ -s "$DEST/_w_$sc/$N.ppm" ] && mv -f "$DEST/_w_$sc/$N.ppm" "$DEST/$sc.ppm"
    [ -s "$DEST/_w_$sc/$N.console.txt" ] && mv -f "$DEST/_w_$sc/$N.console.txt" "$DEST/$sc.console.txt"
    for s in 150 330 334; do
        f=$(ls "$DEST/_w_$sc/${N}_d/"*"$(printf '%05d' $s)"*.ppm 2>/dev/null | head -1)
        [ -n "$f" ] && mv -f "$f" "$DEST/${sc}_s$s.ppm"
    done
    [ "$sc" = osaki_matched ] && [ -s "$DEST/osaki_matched_s334.ppm" ] && mv -f "$DEST/osaki_matched_s334.ppm" "$DEST/osaki_matched.ppm"
    rm -rf "$DEST/_w_$sc"
    if [ -s "$DEST/$sc.ppm" ]; then echo "   frame $(md5sum "$DEST/$sc.ppm" | cut -c1-32)"; else echo "   NO FRAME (see $DEST/$sc.console.txt)"; fi
done
