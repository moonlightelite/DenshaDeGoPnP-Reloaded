#!/bin/bash
# mac_vm_stage_orig_remote.sh - runs ON THE MAC: copy $DGF_LAB/orig and the Data tree into the Lima guest (instance "orig").
set -eu
. "$(dirname "$0")/mac_env.sh"
export PATH=$DGF_LAB/lima-dist/bin:$PATH
export LIMA_HOME=$DGF_LAB/lima
t0=$(date +%s)
limactl shell orig -- mkdir -p orig
limactl copy -r "$DGF_LAB/orig/dgf_orig_run/dgf" orig:orig/dgf
limactl copy -r "$DGF_LAB/orig/dgf-port/port" orig:orig/port
echo "binary + port copied after $(( $(date +%s) - t0 )) s"
limactl copy -r "$DGF_LAB/gamedata/Data" orig:orig/
echo "data copied after $(( $(date +%s) - t0 )) s"
limactl shell orig -- bash -c 'chmod +x ~/orig/dgf ~/orig/port/run-dgf.sh; du -sh ~/orig; ls ~/orig ~/orig/port'
