#!/bin/bash
# mac_scn.sh TAG NAME "ENV words" "GAME ARGS" [LOOPS]
#
# Scripted scenario on the Mac lane (x86_64 under Rosetta = a 64-bit process): the lane build's dgf runs with the gate env
# (1280x720, DGF_FIXED_DT_MS=100, hidden window), DGF_EXIT_AFTER=LOOPS (default 300) and the MAC_SEGV crash-backtrace preload;
# console log + PPMs land in $OUTROOT/NAME (default ./scn_mac). Put the scenario in the ENV words: DGF_KEYSCRIPT (key events at
# fixed main-loop iterations), DGF_MENU_STEP, DGF_AUTODRIVE, DGF_SHOT_SWAPS=<dir>:<swap>,<swap>,... (the dir is on the MAC, use
# /Users/<mac user>/dgf_lab/out/x64scn_NAME so the script can copy it back).
#
#   tools/lane/mac_scn.sh mylane pause "DGF_KEYSCRIPT=500:enter,560:down DGF_AUTODRIVE=1 DGF_SHOT_SWAPS=/Users/chunkila/dgf_lab/out/x64scn_pause:480,530,590" "-autostart=0:1 -debugdata" 900
#
# Compare the PPM sets of two hosts with tools/lane/frame_dir_cmp.py DIR_A DIR_B (and tools/lane/contact_sheet.py to look at them).
# Link the build with MAC_LDX=-Wl,-segaddr,__TEXT,0x200000000 (tools/lane/mac_build.sh) to put the statics above 4 GB like Windows.
set -u
[ $# -ge 4 ] || { sed -n 2,16p "$0"; exit 2; }
TAG=$1; NAME=$2; ENVW=$3; GARGS=$4; LOOPS=${5:-300}
HERE=$(cd "$(dirname "$0")" && pwd)
MAC=${MAC:-chunkila@127.0.0.1}; MAC_PORT=${MAC_PORT:-8822}
OUTROOT=${OUTROOT:-$PWD/scn_mac}
mkdir -p "$OUTROOT/$NAME"
TMP=$(mktemp)
cat > "$TMP" <<EOF
DATA=\$DGF_LAB/gamedata/Data
OUT=\$DGF_LAB/out/x64scn_$NAME
rm -rf "\$OUT"; mkdir -p "\$OUT"
export DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_PAD2BTN=1
export SDL_AUDIODRIVER=dummy ALSOFT_DRIVERS=null DGF_NO_AUDIO=1 DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=100
export SDL_MAC_BACKGROUND_APP=1 DGF_HIDDEN_WINDOW=1
cd "\$OUT"
# the preload applies to the game only (the arm64 timeout/ls cannot load an x86_64 dylib)
env $ENVW DGF_EXIT_AFTER=$LOOPS timeout 900 env DYLD_INSERT_LIBRARIES=\$DGF_LAB/bin/libmacsegv_x86_64.dylib "\$DGF_LAB/impl_lane/$TAG/build-x86_64/dgf" "\$DATA" $GARGS > "\$OUT/console.log" 2>&1 < /dev/null
echo "rc=\$?"
EOF
"$HERE/mac_exec.sh" "$TAG" "$TMP" 2>&1 | tail -5
rm -f "$TMP"
scp -q -r -P "$MAC_PORT" -o BatchMode=yes "$MAC:dgf_lab/out/x64scn_$NAME/." "$OUTROOT/$NAME/" 2>/dev/null
ls "$OUTROOT/$NAME" | head -40
