# mac_env.sh - sourced ON THE MAC (bash 3.2 compatible) by mac_setup_remote.sh, mac_build_remote.sh and friends.
#
# Pins every tool's state into ONE folder, $HOME/dgf_lab (the user's rule: delete that single folder and the whole
# Mac effort is gone). Nothing here edits a dotfile; the variables only exist inside the processes the lane starts.
#
# The Mac has NO developer tools: /usr/bin/{clang,git,python3,make,xcrun,...} are Xcode-CLT shims that pop an
# install dialog on the logged-in user's screen. Therefore:
#   * PATH is  env/bin : shim : /usr/bin:/bin...  - the env wins; $DGF_LAB/shim holds stubs for every CLT shim name
#     (they fail loudly instead of opening a dialog); the system dirs come last and are used only for curl/tar/ssh.
#   * HOME is redirected into the lab so tools that write ~/.cache, ~/.conda, ~/.config land inside it.
#   * SDKROOT / CONDA_BUILD_SYSROOT point at a MacOSX SDK tarball unpacked under the lab (no Xcode needed).
_mac_env_here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
export DGF_LAB=$(cd "$_mac_env_here/.." && pwd)
export DGF_REAL_HOME=${DGF_REAL_HOME:-$HOME}
export HOME=$DGF_LAB/home
export DGF_ENV=$DGF_LAB/env
export MAMBA_ROOT_PREFIX=$DGF_LAB/mamba
export MAMBA_EXE=$DGF_LAB/bin/micromamba
export CONDA_PKGS_DIRS=$DGF_LAB/mamba/pkgs
export CONDARC=$DGF_LAB/home/.condarc
export XDG_CACHE_HOME=$DGF_LAB/home/.cache
export XDG_CONFIG_HOME=$DGF_LAB/home/.config
export XDG_DATA_HOME=$DGF_LAB/home/.local/share
export XDG_STATE_HOME=$DGF_LAB/home/.local/state
export TMPDIR=$DGF_LAB/tmp
export PIP_CACHE_DIR=$DGF_LAB/home/.cache/pip
export PYTHONPYCACHEPREFIX=$DGF_LAB/home/.cache/pycache
export PYTHONNOUSERSITE=1
export LIMA_HOME=$DGF_LAB/lima
export CURL_HOME=$DGF_LAB/home
export GIT_CONFIG_NOSYSTEM=1
export GIT_CONFIG_GLOBAL=$DGF_LAB/home/.gitconfig
export CMAKE_GENERATOR=Ninja
export SDKROOT=$DGF_LAB/sdk/MacOSX11.3.sdk
export CONDA_BUILD_SYSROOT=$SDKROOT
export MACOSX_DEPLOYMENT_TARGET=13.0
export DGF_TRIPLE=arm64-apple-darwin20.0.0
# Target architecture of the game build. The implementation keeps 32-bit "pointers" in u32 fields and therefore needs
# memory below 4 GB: macOS arm64 reserves 0-4 GB (__PAGEZERO, and a binary with a smaller pagezero is killed by the
# kernel), but an x86_64 binary under Rosetta 2 linked with -pagezero_size gets MAP_32BIT and low MAP_FIXED. So the
# default is x86_64 (cross-compiled by the native arm64 clang, libraries from the osx-64 env, run under Rosetta);
# DGF_ARCH=arm64 builds native code that cannot run the low-pointer parts (compile/link parity only).
export DGF_ARCH=${DGF_ARCH:-x86_64}
case "$DGF_ARCH" in
    x86_64) export DGF_LIBS=$DGF_LAB/env_x64;;
    arm64) export DGF_LIBS=$DGF_ENV;;
    *) echo "mac_env: bad DGF_ARCH '$DGF_ARCH'" >&2; return 2 2>/dev/null || exit 2;;
esac
export CC=$DGF_ENV/bin/clang
export CXX=$DGF_ENV/bin/clang++
export PATH=$DGF_ENV/bin:$DGF_LAB/shim:/usr/bin:/bin:/usr/sbin:/sbin
mkdir -p "$TMPDIR" "$HOME" "$XDG_CACHE_HOME" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_STATE_HOME" "$MAMBA_ROOT_PREFIX" \
    "$CONDA_PKGS_DIRS" "$DGF_LAB/bin" "$DGF_LAB/shim" "$DGF_LAB/dl" "$DGF_LAB/sdk"
