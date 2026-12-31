#!/bin/bash
# mac_setup.sh - one-time (idempotent) user-space toolchain setup of the M3 MacBook test host.
#
#   tools/lane/mac_setup.sh
#
# The Mac (macOS 26, Apple M3 Pro, ssh -p 8822 chunkila@127.0.0.1) has no developer tools and no sudo. This installs, inside
# the ONE folder $HOME/dgf_lab on the Mac, a micromamba + conda-forge toolchain (clang, cmake, ninja, git, python, SDL2,
# OpenAL-soft, Vorbis, rsync, coreutils) and a MacOSX11.3 SDK tarball. Nothing else on the Mac is touched: no dotfile is
# edited, no launch agent is left behind, and every tool is pointed at the folder by environment variables that
# mac_env.sh exports (HOME, MAMBA_ROOT_PREFIX, CONDA_PKGS_DIRS, XDG_*, TMPDIR, PIP_CACHE_DIR, LIMA_HOME, SDKROOT, ...).
# The Xcode-CLT shims in /usr/bin (clang, git, python3, make, xcrun, ...) pop an install dialog on the console user's
# screen: $HOME/dgf_lab/shim holds stubs that shadow them, and PATH puts the env first. To remove everything:
#   ssh -p 8822 chunkila@127.0.0.1 'rm -rf $HOME/dgf_lab'
#
# Environment: MAC (default chunkila@127.0.0.1), MAC_PORT (default 8822).
set -eu
MAC=${MAC:-chunkila@127.0.0.1}
MAC_PORT=${MAC_PORT:-8822}
HERE=$(cd "$(dirname "$0")" && pwd)
SSH="ssh -p $MAC_PORT -o BatchMode=yes -o ConnectTimeout=20 -o ServerAliveInterval=30"
SCP="scp -q -P $MAC_PORT -o BatchMode=yes"

$SSH "$MAC" 'mkdir -p dgf_lab/bin'
$SCP "$HERE/mac_env.sh" "$HERE/mac_setup_remote.sh" "$HERE/mac_hello.cpp" "$MAC:dgf_lab/bin/"
exec $SSH "$MAC" '/bin/bash dgf_lab/bin/mac_setup_remote.sh'
