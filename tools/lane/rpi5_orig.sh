#!/bin/bash
# rpi5_orig.sh SCRIPT [ARGS...]
#
# Run a shell script on the RPi5 for the ORIGINAL game, serialised across all agents by the local mutex
# /tmp/dgf_rpi5_orig.lock (one original run at a time; the capture scripts use the fixed private display :97
# and refuse to run next to another `dgf`).
#   (The original needs only ~150-350 MB, so it does NOT take one of the 3 shared "heavy" memory slots that
#   the implementation builds/runs use; waiting for them starved it for 20+ minutes on 2026-10-17.)
# SCRIPT is a local file that is piped to `bash -s -- ARGS...` on the RPi5, e.g.
#   tools/lane/rpi5_orig.sh tools/lane/orig_inplay_robust.sh 0 0 p0     # load-tolerant (use this one)
#   tools/lane/rpi5_orig.sh tools/inplay/run_orig_inplay.sh 0 0 p0      # the original timing; fails under load
#   scp <user>@<lan-host-1>:$HOME/inplay_runs/p0/orig_p0.png <dest>/
# Wrap EVERY run of the original in this script (or an equivalent flock + slot). Never run two at once.
set -eu
[ $# -ge 1 ] && [ -f "$1" ] || { sed -n 2,14p "$0"; exit 2; }
SCRIPT=$1; shift
RPI=${RPI:-<user>@<lan-host-1>}
ARGS=""
for a in "$@"; do ARGS="$ARGS $(printf '%q' "$a")"; done
# When the RPi5 /tmp tmpfs is full (other sessions' dumps; Xvfb then cannot write /tmp/server-N.xkm) the run goes
# through a private mount namespace whose /tmp is ~/xtmp on the SD card (no root needed, other sessions' files are
# not touched). PRIVATE_TMP=1 forces it, 0 disables it; the default is automatic (less than 64 MB free).
PRIVATE_TMP=${PRIVATE_TMP:-auto}
INNER="bash -s -- $ARGS"
WRAP="if [ '$PRIVATE_TMP' = 1 ] || { [ '$PRIVATE_TMP' = auto ] && [ \$(df -Pm /tmp | awk 'NR==2{print \$4}') -lt 64 ]; }; then mkdir -p \$HOME/xtmp; exec unshare -Urm bash -c 'mount --bind \$HOME/xtmp /tmp && mkdir -p /tmp/.X11-unix && exec $INNER'; else exec $INNER; fi"
exec flock /tmp/dgf_rpi5_orig.lock ssh -o ServerAliveInterval=30 "$RPI" "$WRAP" < "$SCRIPT"
