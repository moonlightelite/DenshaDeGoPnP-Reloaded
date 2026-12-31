#!/bin/bash
# win_enjoy_photos.sh OUTBASE : the port's Enjoy item screen (idle) with each of the four menu photographs (DGF_MENU_BGPHOTO 0..3), on the Windows PC with my
# own exe enjw_dgf.exe (tools/lane/win_enjoy_scn.sh), to find the photograph an original capture shows behind the panel.
set -u
OUT=${1:-/tmp/enjw_photos}
HERE=$(cd "$(dirname "$0")" && pwd)
for p in 0 1 2 3; do
    "$HERE/win_enjoy_scn.sh" "ph$p" enjw_dgf.exe "DGF_SKIP_WARNING=1 DGF_MENU_STEP=LineSelect:0 DGF_MENU_BGPHOTO=$p DGF_ITEM_DENCON=2 DGF_KEYSCRIPT=40:down,70:enter,200:s,240:enter DGF_SHOT_SWAPS=%ENJW_OUT%\\ph${p}_d:310 DGF_EXIT_AFTER=320" '-debugdata' "$OUT/ph$p" 300 > /dev/null 2>&1
done
ls "$OUT"/ph*/ph*_d/
