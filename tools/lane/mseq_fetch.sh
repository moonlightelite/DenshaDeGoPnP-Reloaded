#!/bin/bash
# mseq_fetch.sh TAG DEST [--keep]
#
# Fetch the output of a menu-sequence hold (~/gldt2d_runs/TAG on the RPi5) to DEST/TAG and delete it on the RPi5 (unless --keep; the RPi5's disk is shared).
set -eu
[ $# -ge 2 ] || { sed -n 2,5p "$0"; exit 2; }
TAG=$1; DEST=$2; KEEP=${3:-}
RPI=${RPI:-<user>@<lan-host-1>}
case "$TAG" in *[!A-Za-z0-9_.-]*|"") echo "bad TAG '$TAG'" >&2; exit 2;; esac
mkdir -p "$DEST"
ssh "$RPI" "cd ~/gldt2d_runs && tar cf - $TAG" | tar xf - -C "$DEST"
if [ "$KEEP" != "--keep" ]; then ssh "$RPI" "rm -rf ~/gldt2d_runs/$TAG"; fi
du -sh "$DEST/$TAG" | cat
