#!/bin/bash
# mseq_port.sh TAG DEST NAME SCEN [--b0 30] [--key-delta 4] [--lo -3] [--hi 2] [-- EXTRA ENV WORDS...]
#
# The PORT side of a menu-sequence hold (tools/lane/orig_gldt_menuseq.sh, scenarios tools/lane/mseq_scen.py): the same scenario replayed on the RPi5 lane (TAG = rpi5_build.sh lane tree whose
# gldt.so was built from tools/gldraw_trace.c) with DGF_KEYSCRIPT (key at swap B0 + ev + key-delta) and the recorder windows GLDT_RANGES (the frames B0 + ev + [lo, hi] of every snapshot
# stop; GLDT_SKIP_LOG=2: the draws of every frame are swallowed, the records and the vertex data are logged). B0 = the swap of the arming edge (the port's first tm=8 `[ttsw]` line: 30),
# key-delta 4 = the original's key latency (a key goes down at the stop of ev K, the title manager sees it at ev K + 3; the port's `loop` of a key is one more than the tick that reads it).
# TEX=1: also GLDT_TEXDUMP=1 and the tex/ payloads are fetched (tools/lane/dsd_tex.py compares them with the original's). Output: DEST/NAME/ (frames), DEST/NAME.console.log.
set -eu
[ $# -ge 4 ] || { sed -n 2,9p "$0"; exit 2; }
TAG=$1; DEST=$2; NAME=$3; SCEN=$4; shift 4
B0=30; KD=4; LO=-3; HI=2; EXTRA=""
while [ $# -gt 0 ]; do
    case "$1" in
        --b0) B0=$2; shift 2;;
        --key-delta) KD=$2; shift 2;;
        --lo) LO=$2; shift 2;;
        --hi) HI=$2; shift 2;;
        --) shift; EXTRA="$*"; break;;
        *) echo "bad argument $1" >&2; exit 2;;
    esac
done
HERE=$(cd "$(dirname "$0")" && pwd)
WORDS=$(python3 "$HERE/mseq_scen.py" port "$SCEN" --b0 "$B0" --key-delta "$KD" --lo "$LO" --hi "$HI")
KS=$(echo "$WORDS" | sed -n 1p)
RG=$(echo "$WORDS" | sed -n 2p)
CR=$(echo "$WORDS" | sed -n 3p)      # DGF_CREDITS_AT=loop:credits (the scenario's `poke` of the credits word), empty when the scenario has none
LAST=$(python3 -c "import sys; sys.path.insert(0, '$HERE'); import mseq_scen as M; print(max(M.SCENS['$SCEN']().snapshot_evs()))")
TO=${MSEQ_TO:-$((B0 + LAST + 120))}      # MSEQ_TO: stop the run at this swap (a hold of which only the early windows matter)
# The game's save directory is $XDG_DATA_HOME/.local/share/densha_de_go (asset_pipeline.h resolveSavePath), by default /home/<user>/.local/share/densha_de_go = ONE directory for every run of every agent on the RPi5: the options
# (Display page values, volumes) and the card (credits, unlocked diagrams) of an earlier run were loaded by the next (a b2 run after a w run showed the Display page's chip at another value: 2026-11-14). Every run gets its own
# fresh directory (the original's captures start from a fresh card: defaults); MSEQ_KEEP_SAVE=1 uses the shared one.
SAVEW="XDG_DATA_HOME=$HOME/impl_lane/$TAG/xdg_$NAME"
[ "${MSEQ_KEEP_SAVE:-0}" = 1 ] && SAVEW=""
ENVW="$SAVEW DGF_TITLE_SWAP_DBG=1 DGF_MENU_TRACE=1 DGF_FIXED_DT_MS=16 $KS $RG $CR GLDT_SKIP=$HOME/mseq_lane/gl_skip_flag GLDT_SKIP_LOG=2"
# the original's Enjoy item screens (holds cr / en) were captured with the lane's controller (getIsDencon() 2: the circled A / B pictures, glyph 24x18); the port's keyboard shows the L2 / R2 pictures (40x18): 292 + 292 records of ei_ / ek_ / el_ / em_
case "$SCEN" in cr|en) ENVW="$ENVW DGF_ITEM_DENCON=2";; esac
[ "${TEX:-0}" = 1 ] && ENVW="$ENVW GLDT_TEXDUMP=1"
export STALL_MAX=${STALL_MAX:-600}
export TIMEOUT_S=${TIMEOUT_S:-2400}
exec "$HERE/impl_gldt_menu.sh" "$TAG" "$DEST" "$NAME" 0 "$TO" "$ENVW $EXTRA" "${MSEQ_GAME_ARGS:--debugdata}"     # MSEQ_GAME_ARGS="-debugdata -unlockall" for the priced rows (scenario en)
