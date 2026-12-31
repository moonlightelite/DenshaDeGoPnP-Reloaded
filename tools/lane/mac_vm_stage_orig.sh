#!/bin/bash
# mac_vm_stage_orig.sh - stage the ORIGINAL game (32-bit armhf ELF) into the Lima guest on the Mac (experiment: the original
# cannot run natively on macOS/Apple silicon; the only route is qemu-user inside a Linux arm64 VM, see the report).
# Copies from the RPi5 (reference host) through this host to $HOME/dgf_lab/orig on the Mac, then into the guest's ~/orig:
#   dgf, port/libdgf_shim.so, port/stubs, port/run-dgf.sh, and the Data tree (from the lab's gamedata copy).
# Needs: tools/lane/mac_setup.sh, the Lima instance "orig" running (limactl in $HOME/dgf_lab/lima-dist), mac_data_sync.sh.
set -eu
MAC=${MAC:-chunkila@127.0.0.1}
MAC_PORT=${MAC_PORT:-8822}
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
SSHMAC="ssh -p $MAC_PORT -o BatchMode=yes -o ConnectTimeout=20 -o ServerAliveInterval=30"
SSHRPI="ssh -o BatchMode=yes -o ConnectTimeout=20 -o ServerAliveInterval=30"
$SSHMAC "$MAC" 'rm -rf dgf_lab/orig; mkdir -p dgf_lab/orig dgf_lab/bin'
$SSHRPI "$RPI" 'cd $HOME && tar -chf - dgf_orig_run/dgf dgf-port/port/libdgf_shim.so dgf-port/port/stubs dgf-port/port/run-dgf.sh' \
    | $SSHMAC "$MAC" 'tar -C dgf_lab/orig -xf -'
scp -q -P "$MAC_PORT" -o BatchMode=yes "$HERE/mac_env.sh" "$HERE/mac_vm_stage_orig_remote.sh" "$MAC:dgf_lab/bin/"
exec $SSHMAC "$MAC" '/bin/bash dgf_lab/bin/mac_vm_stage_orig_remote.sh'
