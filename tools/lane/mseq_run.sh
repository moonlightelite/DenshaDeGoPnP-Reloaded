#!/bin/bash
# mseq_run.sh TAG SCEN_FILE [ENV=VALUE ...]
#
# Run one menu-sequence hold of the ORIGINAL (tools/lane/orig_gldt_menuseq.sh) through the shared original lock (tools/lane/rpi5_orig.sh): copies the scenario file to the RPi5 first,
# optional ENV=VALUE words (ORIG_TS, HOLD_CAP_S, SKIP, SHOT_ALL, KEEP ..) are exported in front of the driver. Output on the RPi5: ~/gldt2d_runs/TAG (fetch with tools/lane/mseq_fetch.sh).
#   tools/lane/mseq_deploy.sh && python3 tools/lane/mseq_scen.py gen a > scen_a.txt && tools/lane/mseq_run.sh msa scen_a.txt
set -eu
[ $# -ge 2 ] || { sed -n 2,8p "$0"; exit 2; }
TAG=$1; SCEN=$2; shift 2
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
case "$TAG" in *[!A-Za-z0-9_.-]*|"") echo "bad TAG '$TAG'" >&2; exit 2;; esac
ssh "$RPI" "mkdir -p ~/mseq_lane/scen"
scp -q "$SCEN" "$RPI:mseq_lane/scen/$TAG.txt"
WRAP=$(mktemp)
trap 'rm -f "$WRAP"' EXIT
{
    for kv in "$@"; do echo "export $kv"; done
    cat "$HERE/orig_gldt_menuseq.sh"
} > "$WRAP"
"$HERE/rpi5_orig.sh" "$WRAP" "$TAG" "$HOME/mseq_lane/scen/$TAG.txt"
