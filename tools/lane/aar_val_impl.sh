#!/bin/bash
# aar_val_impl.sh LANETAG TREEDIR DEST [SCENARIO ...]
#
# The reimplementation on the RPi5 lane (tools/lane/rpi5_ab.sh) on ONE Data tree, for the progressive aar integration tests:
#   LANETAG  tree built by rpi5_build.sh      TREEDIR  directory ON THE RPi5 (a Data tree, e.g. ~/aarval/T1/Data, or ~/dgf_orig_run/Data = ARM)
#   DEST     local directory: DEST/<scenario>.ppm and DEST/<scenario>.console.log (the console log names the tree and any decode error)
# Scenarios (default: all):
#   osaki_matched  the landing-gate matched-phase Osaki frame (swap 334; ARM data: md5 fbb3925e4dafe8a7c0d039abd434c06e)
#   title          the title menu (349942afbb81025e7495ea6ff81ec496)      linesel  the LineSelect menu (2bfbcbe6b05195454b204c1015b63397)
#   start0 start1 start2 start3   the start frame (swap 150) of Yamanote 01 / Chuo 13 / Osaka 32 / Tokaido 44 (-autostart=L:1)
#   move0 .. move3                the autodriven run of the same diagrams: DGF_KEYSCRIPT x = exterior view at loop 200, frames at swaps 150 (start), 330 and 500
#                                 (move<L>.ppm = swap 500, move<L>_s150.ppm, move<L>_s330.ppm)
# Environment: RPI=user@host of the lane (required), TIMEOUT_S.  Never runs the implementation on this machine.
set -u
[ $# -ge 3 ] || { sed -n 2,16p "$0"; exit 2; }
TAG=$1; TREE=$2; DEST=$3; shift 3
HERE=$(cd "$(dirname "$0")" && pwd)
RPI=${RPI:?set RPI=user@host of the RPi5 lane}
export RPI
RH=$(ssh -o BatchMode=yes "$RPI" 'echo $HOME')
mkdir -p "$DEST"
SCEN=("$@"); [ ${#SCEN[@]} -gt 0 ] || SCEN=(osaki_matched title linesel start0 start1 start2 start3 move0 move1 move2 move3)
NAMETAG=$(echo "$TREE" | tr -c 'A-Za-z0-9_.\n' '_' | sed 's/^_*//')
for sc in "${SCEN[@]}"; do
    OUTR=$RH/impl_lane/out/aarval_${TAG}_${NAMETAG}_$sc
    case "$sc" in
        osaki_matched)
            GA="-autostart=0:1 -debugdata"; FR=346
            ENVW="DGF_NO_AUTODECIDE=1 DGF_KEYSCRIPT=F146:enter:6 DGF_FIXED_DT_MS=16 DGF_FIXED_DT_FAST=100:124,100:200-262 DGF_START_TRACE=1 DGF_HUD_STATE=life=90 DGF_HUD_STATE_INTRO=1 DGF_EXIT_AFTER=347 DGF_SHOT_SWAPS=$OUTR:334"; SW="334";;
        title)    GA="-debugdata"; FR=240; ENVW="DGF_SKIP_WARNING=1 DGF_SHOT_AT_MENU=1"; SW="";;
        linesel)  GA="-debugdata"; FR=240; ENVW="DGF_MENU_STEP=LineSelect DGF_SHOT_AT_MENU=1"; SW="";;
        start[0-3]) L=${sc#start}; GA="-autostart=$L:1 -debugdata"; FR=150; ENVW=""; SW="";;
        move[0-3])  L=${sc#move}; GA="-autostart=$L:1 -undead -debugdata"; FR=500
            ENVW="DGF_AUTODRIVE=1 DGF_KEYSCRIPT=200:x:30 DGF_SHOT_SWAPS=$OUTR:150,330 DGF_EXIT_AFTER=900"; SW="150 330";;
        *) echo "unknown scenario $sc" >&2; continue;;
    esac
    echo "== $sc ($TAG on $TREE)"
    ssh -o BatchMode=yes "$RPI" "rm -rf $OUTR; mkdir -p $OUTR"
    GAME_ARGS="$GA" DATA_DIR="$TREE" TIMEOUT_S=${TIMEOUT_S:-1500} "$HERE/rpi5_ab.sh" "$TAG" "$DEST/_ab_$sc" "$FR" dgf "$sc" "$ENVW" 2>&1 | grep -E "RESULT|Xvfb|nobin|error|differing" | sed 's/^/   /'
    # the main capture and the console log
    for f in "$DEST/_ab_$sc/$sc.ppm"; do [ -s "$f" ] && mv -f "$f" "$DEST/$sc.ppm"; done
    [ -s "$DEST/_ab_$sc/$sc.console.log" ] && mv -f "$DEST/_ab_$sc/$sc.console.log" "$DEST/$sc.console.log"
    for s in $SW; do
        scp -q "$RPI:impl_lane/out/aarval_${TAG}_${NAMETAG}_$sc/sw_*$(printf '%05d' "$s").ppm" "$DEST/${sc}_s$s.ppm" 2>/dev/null
    done
    # osaki_matched's frame is the swap-334 shot, not the final capture
    [ "$sc" = osaki_matched ] && [ -s "$DEST/osaki_matched_s334.ppm" ] && mv -f "$DEST/osaki_matched_s334.ppm" "$DEST/osaki_matched.ppm"
    rm -rf "$DEST/_ab_$sc"
    ssh -o BatchMode=yes "$RPI" "rm -rf $OUTR" 2>/dev/null
    if [ -s "$DEST/$sc.ppm" ]; then echo "   frame $(md5sum "$DEST/$sc.ppm" | cut -c1-32)"; else echo "   NO FRAME (see $DEST/$sc.console.log)"; fi
done
