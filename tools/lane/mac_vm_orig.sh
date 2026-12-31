#!/bin/bash
# mac_vm_orig.sh setup | stage | fps [SECS] | status | stop | delete
#
# EXPERIMENT (see the report): the ORIGINAL game is a 32-bit armhf Linux ELF. It cannot run natively on macOS (Linux ELF, not
# Mach-O) and Apple silicon has no AArch32 (Rosetta only translates x86_64), so the only route is a Linux arm64 VM (Lima,
# vmType=vz = Virtualization.framework) running the ELF under qemu-arm-static with Xvfb + Mesa llvmpipe.
#   tools/lane/mac_vm_orig.sh setup     download Lima into $HOME/dgf_lab/lima-dist, create+start the Debian VM "orig" (8 cpus, 8 GB,
#                                       30 GB sparse disk, no mounts, no port forwards), install qemu-user/Xvfb/armhf libs (~2 min)
#   tools/lane/mac_vm_orig.sh stage     copy the original (dgf, desktop-port shim, stubs, Data) from the RPi5 into the guest
#   tools/lane/mac_vm_orig.sh fps 90    run the original for 90 s on a private Xvfb inside the guest, print the frame rate
#                                       (tools/lane/orig_fps_run.sh; the same script on the RPi5 gives the native number)
#   tools/lane/mac_vm_orig.sh stop      stop the VM (frees 8 cores / 8 GB; the disk stays, ~4 GB)
#   tools/lane/mac_vm_orig.sh delete    delete the instance and the image cache
# Environment: MAC, MAC_PORT.
set -eu
[ $# -ge 1 ] || { sed -n 2,18p "$0"; exit 2; }
MAC=${MAC:-chunkila@127.0.0.1}
MAC_PORT=${MAC_PORT:-8822}
HERE=$(cd "$(dirname "$0")" && pwd)
if [ "$1" = stage ]; then exec "$HERE/mac_vm_stage_orig.sh"; fi
SSHMAC="ssh -p $MAC_PORT -o BatchMode=yes -o ConnectTimeout=20 -o ServerAliveInterval=30"
$SSHMAC "$MAC" 'mkdir -p dgf_lab/bin'
scp -q -P "$MAC_PORT" -o BatchMode=yes "$HERE/mac_env.sh" "$HERE/mac_vm_orig_remote.sh" "$HERE/orig_fps_run.sh" "$MAC:dgf_lab/bin/"
exec $SSHMAC "$MAC" "/bin/bash dgf_lab/bin/mac_vm_orig_remote.sh $*"
