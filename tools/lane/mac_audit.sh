#!/bin/bash
# mac_audit.sh [clean-crash-reports] - list what the Mac effort left OUTSIDE $HOME/dgf_lab and the size of the lab folder.
# See mac_audit_remote.sh. To remove everything the effort installed:  ssh -p 8822 chunkila@127.0.0.1 'rm -rf $HOME/dgf_lab'
# (stop the VM first: tools/lane/mac_vm_orig.sh stop). Environment: MAC, MAC_PORT.
set -eu
MAC=${MAC:-chunkila@127.0.0.1}
MAC_PORT=${MAC_PORT:-8822}
HERE=$(cd "$(dirname "$0")" && pwd)
SSHMAC="ssh -p $MAC_PORT -o BatchMode=yes -o ConnectTimeout=20"
$SSHMAC "$MAC" 'mkdir -p dgf_lab/bin'
scp -q -P "$MAC_PORT" -o BatchMode=yes "$HERE/mac_audit_remote.sh" "$MAC:dgf_lab/bin/"
exec $SSHMAC "$MAC" "/bin/bash dgf_lab/bin/mac_audit_remote.sh ${1:-}"
