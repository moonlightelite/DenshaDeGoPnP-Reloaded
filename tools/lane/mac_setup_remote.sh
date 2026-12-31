#!/bin/bash
# mac_setup_remote.sh - runs ON THE MAC (bash 3.2), started by tools/lane/mac_setup.sh. Idempotent.
#
# Builds a user-space toolchain inside $HOME/dgf_lab (and nowhere else): micromamba, a conda-forge env (clang, cmake,
# ninja, git, python, SDL2, OpenAL-soft, Vorbis, rsync, coreutils) and a MacOSX11.3 SDK tarball. No Xcode, no sudo, no
# brew, no dotfile edits. Delete $HOME/dgf_lab to remove everything.
set -eu
. "$(dirname "$0")/mac_env.sh"
say() { echo "[mac_setup] $*"; }

MM_URL=https://micro.mamba.pm/api/micromamba/osx-arm64/latest
SDK_URL=https://github.com/phracker/MacOSX-SDKs/releases/download/11.3/MacOSX11.3.sdk.tar.xz
PKGS="clangxx_osx-arm64 clang clangxx lld cmake ninja git python=3.12 sdl2 openal-soft libvorbis libogg rsync coreutils pkg-config"

# 1. CLT shim guards: stubs for every name that /usr/bin resolves to an Xcode-CLT shim (they pop an install dialog).
if [ ! -f "$DGF_LAB/shim/.done" ]; then
    for n in xcode-select cc c++ gcc g++ clang clang++ cpp make gmake ld ar ranlib libtool install_name_tool otool nm strip \
             lipo dsymutil as git python python3 pip pip3 svn swift swiftc lldb gdb bison flex m4 yacc lex gm4 \
             size strings codesign_allocate ld64 segedit ctags unifdef; do
        printf '#!/bin/bash\necho "mac lane guard: /usr/bin/%s is an Xcode-CLT shim that would pop an install dialog; use the conda env tool" >&2\nexit 127\n' "$n" > "$DGF_LAB/shim/$n"
        chmod +x "$DGF_LAB/shim/$n"
    done
    cat > "$DGF_LAB/shim/xcrun" <<'XCRUN'
#!/bin/bash
# lane guard for xcrun: answers the SDK queries from $SDKROOT, finds tools in the conda env, never reaches the CLT shim
want=""
for a in "$@"; do
    case "$a" in
        --show-sdk-path|-show-sdk-path) echo "$SDKROOT"; exit 0;;
        --show-sdk-version|-show-sdk-version|--show-sdk-platform-version) echo "11.3"; exit 0;;
        --show-sdk-platform-path|-show-sdk-platform-path) echo "$SDKROOT/.."; exit 0;;
        -f|--find|-find) want=find;;
        -*|macosx|iphoneos) ;;
        *) [ -n "$want" ] && { [ -x "$DGF_ENV/bin/$a" ] && { echo "$DGF_ENV/bin/$a"; exit 0; }; }
           [ -x "$DGF_ENV/bin/$a" ] && exec "$DGF_ENV/bin/$a" "${@:2}";;
    esac
done
echo "mac lane guard: xcrun $* is not supported" >&2; exit 1
XCRUN
    chmod +x "$DGF_LAB/shim/xcrun"
    touch "$DGF_LAB/shim/.done"
    say "shims written"
fi

# 2. micromamba (single static binary)
if [ ! -x "$MAMBA_EXE" ]; then
    say "downloading micromamba"
    rm -rf "$DGF_LAB/dl/mm"; mkdir -p "$DGF_LAB/dl/mm"
    /usr/bin/curl -fsSL --retry 3 -o "$DGF_LAB/dl/mm.tar.bz2" "$MM_URL"
    /usr/bin/tar -xjf "$DGF_LAB/dl/mm.tar.bz2" -C "$DGF_LAB/dl/mm" bin/micromamba
    cp "$DGF_LAB/dl/mm/bin/micromamba" "$MAMBA_EXE"; chmod +x "$MAMBA_EXE"
    rm -rf "$DGF_LAB/dl/mm" "$DGF_LAB/dl/mm.tar.bz2"
fi
"$MAMBA_EXE" --version
if [ ! -f "$CONDARC" ]; then
    printf 'channels:\n  - conda-forge\nchannel_priority: strict\nauto_update_conda: false\nnotify_outdated_conda: false\nshow_channel_urls: false\n' > "$CONDARC"
fi

# 3. the conda-forge env (re-run only when the package list changes)
if [ "$(cat "$DGF_LAB/.pkgs_done" 2>/dev/null)" != "$PKGS" ]; then
    say "installing conda-forge packages: $PKGS"
    if [ -d "$DGF_ENV/conda-meta" ]; then VERB=install; else VERB=create; fi
    # shellcheck disable=SC2086
    "$MAMBA_EXE" $VERB -y -p "$DGF_ENV" --override-channels -c conda-forge $PKGS
    echo "$PKGS" > "$DGF_LAB/.pkgs_done"
fi

# 3b. the osx-64 library env (SDL2, OpenAL-soft, Vorbis, libc++ for x86_64): the game runs as x86_64 under Rosetta 2
PKGS64="sdl2 openal-soft libvorbis libogg libcxx"
if [ "$(cat "$DGF_LAB/.pkgs64_done" 2>/dev/null)" != "$PKGS64" ]; then
    say "installing osx-64 packages: $PKGS64"
    if [ -d "$DGF_LAB/env_x64/conda-meta" ]; then VERB=install; else VERB=create; fi
    # shellcheck disable=SC2086
    "$MAMBA_EXE" $VERB -y -p "$DGF_LAB/env_x64" --platform osx-64 --override-channels -c conda-forge $PKGS64
    echo "$PKGS64" > "$DGF_LAB/.pkgs64_done"
fi

# 4. MacOSX SDK tarball (no Xcode): headers + .tbd stubs for libSystem, OpenGL, OpenAL, ...
if [ ! -f "$SDKROOT/SDKSettings.plist" ]; then
    say "downloading the MacOSX11.3 SDK"
    rm -rf "$DGF_LAB/dl/sdk_x"; mkdir -p "$DGF_LAB/dl/sdk_x"
    /usr/bin/curl -fsSL --retry 3 -o "$DGF_LAB/dl/sdk.tar.xz" "$SDK_URL"
    /usr/bin/tar -xf "$DGF_LAB/dl/sdk.tar.xz" -C "$DGF_LAB/dl/sdk_x"
    rm -rf "$DGF_LAB/sdk/MacOSX11.3.sdk"
    mv "$DGF_LAB/dl/sdk_x/MacOSX11.3.sdk" "$DGF_LAB/sdk/MacOSX11.3.sdk"
    rm -rf "$DGF_LAB/dl/sdk_x" "$DGF_LAB/dl/sdk.tar.xz"
fi
for f in System/Library/Frameworks/OpenGL.framework/OpenGL.tbd System/Library/Frameworks/OpenGL.framework/Headers/gl3.h \
         usr/lib/libSystem.tbd; do
    [ -e "$SDKROOT/$f" ] || { say "SDK is missing $f"; exit 3; }
done
say "toolchain files in place"

# 4b. guard check: none of the tool names the build can reach may resolve to a CLT shim in /usr/bin
BAD=0
for n in xcrun xcode-select cc c++ gcc g++ clang clang++ make ld ar ranlib libtool install_name_tool otool nm strip lipo git \
         python python3 cmake ninja rsync; do
    p=$(command -v "$n" || true)
    case "$p" in
        "$DGF_ENV"/*|"$DGF_LAB"/shim/*) ;;
        *) say "GUARD FAIL: $n resolves to '$p' (outside the lab)"; BAD=1;;
    esac
done
[ $BAD = 0 ] || exit 4
say "guard check ok (every tool name resolves into the lab)"

# 5. smoke test: the compiler links C++17 + SDL2 + the OpenGL framework + OpenAL-soft for both architectures, from the lab only
HELLO_SRC=$DGF_LAB/bin/mac_hello.cpp
if [ -f "$HELLO_SRC" ]; then
    mkdir -p "$DGF_LAB/tmp/hello"
    for A in arm64 x86_64; do
        if [ $A = x86_64 ]; then L=$DGF_LAB/env_x64; else L=$DGF_ENV; fi
        "$CXX" -arch $A -std=c++17 -O1 -isysroot "$SDKROOT" -mmacosx-version-min=13.0 -I"$L/include" -L"$L/lib" \
            -Wl,-rpath,"$L/lib" "$HELLO_SRC" -o "$DGF_LAB/tmp/hello/mac_hello_$A" -lSDL2 -lopenal -framework OpenGL
        say "hello ($A):"
        "$DGF_LAB/tmp/hello/mac_hello_$A"
    done
fi
