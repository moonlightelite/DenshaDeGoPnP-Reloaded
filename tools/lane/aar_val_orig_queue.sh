#!/bin/bash
# aar_val_orig_queue.sh DEST TREE [TREE ...]
#
# Runs aar_val_orig.sh (the ORIGINAL dgf on a PC-rebuilt Data tree, in a private mount namespace) for one tree per mutex hold, and
# retries a tree whose scripted start flow was lost (key presses under RPi5 load are sometimes consumed late: the run then stays in
# the menus; that is the harness, not the data).  Each attempt goes through rpi5_orig.sh = one hold of /tmp/dgf_rpi5_orig.lock, shorter
# than ~14 minutes, released between attempts so other agents' runs can go in.  On success the frames and logs are copied to
# DEST/<TREE>/ (orig_<TREE>*.png, drive.log, summary.txt, strace.txt.gz).  Environment: RPI (required), RETRIES (default 3), and the
# variables of aar_val_orig.sh (PROGRESS, SNAPS, ORIG_TS, START_ATTEMPTS, LIVE_TMO).
set -u
[ $# -ge 2 ] || { sed -n 2,11p "$0"; exit 2; }
DEST=$1; shift
RPI=${RPI:?set RPI=user@host of the RPi5 lane}; export RPI
HERE=$(cd "$(dirname "$0")" && pwd)
RETRIES=${RETRIES:-3}
ROOT=${OUT_ROOT:-aarval/orig_runs}
mkdir -p "$DEST"
scp -q "$HERE/orig_inplay_robust.sh" "$RPI:aarval/bin/orig_inplay_robust.sh"
for T in "$@"; do
    ok=0
    for n in $(seq 1 "$RETRIES"); do
        LOG=$DEST/${T}_attempt$n.log
        echo "== $T attempt $n $(date +%T)"
        "$HERE/rpi5_orig.sh" "$HERE/aar_val_orig.sh" "$T" > "$LOG" 2>&1
        if grep -q "^RESULT $T rc=0" "$LOG"; then ok=1; break; fi
        echo "   $(grep -E '^RESULT|error:' "$LOG" | tail -2 | tr '\n' ' ')"
    done
    # copy back whatever the last attempt left (also on failure: the strace and the drive log are the evidence)
    mkdir -p "$DEST/$T"
    scp -q "$RPI:$ROOT/$T/*.png" "$RPI:$ROOT/$T/drive.log" "$RPI:$ROOT/$T/summary.txt" "$RPI:$ROOT/$T/verify_ns.txt" "$DEST/$T/" 2>/dev/null
    ssh -o BatchMode=yes "$RPI" "gzip -c $ROOT/$T/strace.txt" > "$DEST/$T/strace.txt.gz" 2>/dev/null
    [ "$ok" = 1 ] && echo "   $T: OK ($(ls "$DEST/$T"/*.png 2>/dev/null | wc -l) png)" || echo "   $T: FAILED after $RETRIES attempts"
done
