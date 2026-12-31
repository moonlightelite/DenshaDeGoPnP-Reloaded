#!/bin/bash
# mac_data_sync.sh - copy the user's own game data (the RPi5's ~/dgf_orig_run/Data, ~1.1 GB) to $HOME/dgf_lab/gamedata/Data
# on the Mac (the tree holds a self-referencing Data/Data symlink, which is left out), streamed through this host (there is no direct RPi5 -> Mac route). Idempotent: skips when the sizes match.
# Environment: MAC, MAC_PORT, RPI.
set -eu
MAC=${MAC:-chunkila@127.0.0.1}
MAC_PORT=${MAC_PORT:-8822}
RPI=${RPI:-<user>@<lan-host-1>}
SSHMAC="ssh -p $MAC_PORT -o BatchMode=yes -o ConnectTimeout=20 -o ServerAliveInterval=30"
SSHRPI="ssh -o BatchMode=yes -o ConnectTimeout=20 -o ServerAliveInterval=30"
want=$($SSHRPI "$RPI" 'du -sbL --exclude=Data/Data $HOME/dgf_orig_run/Data | cut -f1')
have=$($SSHMAC "$MAC" 'du -sk dgf_lab/gamedata/Data 2>/dev/null | cut -f1' || true)
echo "[data] RPi5 Data = $want bytes; Mac has ${have:-0} KB"
if [ -n "${have:-}" ] && [ "$have" -gt $(( want / 1024 - 4096 )) ]; then echo "[data] already complete"; exit 0; fi
$SSHMAC "$MAC" 'rm -rf dgf_lab/gamedata/Data; mkdir -p dgf_lab/gamedata'
$SSHRPI "$RPI" 'cd $HOME/dgf_orig_run && tar -chf - --hard-dereference --exclude=Data/Data Data' | $SSHMAC "$MAC" 'tar -C dgf_lab/gamedata -xf -'
$SSHMAC "$MAC" 'du -sh dgf_lab/gamedata/Data; ls dgf_lab/gamedata/Data | head'
