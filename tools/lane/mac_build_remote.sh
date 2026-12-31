#!/bin/bash
# mac_build_remote.sh TAG TARGET... - runs ON THE MAC (bash 3.2), started by tools/lane/mac_build.sh.
# Configures (once) and builds TARGET... in $DGF_LAB/impl_lane/TAG/build-$DGF_ARCH with the lab toolchain.
# Env: DGF_ARCH (x86_64 = default, runs under Rosetta 2; arm64 = native), JOBS (default 10 of the 12 cores),
#      MAC_CXXFLAGS=-g (one word, e.g. a debug-info lane), MAC_LDX (one extra linker word), FORCE_CONFIGURE=1 to re-run cmake, KEEP_GOING=1 to pass -k 0 to ninja.
set -u
. "$(dirname "$0")/mac_env.sh"
TAG=$1; shift
TARGETS="${*:-dgf}"
JOBS=${JOBS:-10}
LANE=$DGF_LAB/impl_lane/$TAG
BUILD=build-$DGF_ARCH
# x86_64: the executables get a tiny __PAGEZERO so MAP_32BIT / low MAP_FIXED work (Rosetta accepts it; the arm64 kernel
# kills such a binary). arm64: plain link.
LDX="-L$DGF_LIBS/lib -Wl,-rpath,$DGF_LIBS/lib"
[ "$DGF_ARCH" = x86_64 ] && LDX="$LDX -Wl,-pagezero_size,0x1000"
# MAC_LDX: one extra linker word. -Wl,-segaddr,__TEXT,0x200000000 moves the image (every static/global) above 4 GB like the
# Windows PE image, so a pointer truncated to 32 bits that a plain lane link hides (statics below 4 GB) faults here (use another TAG).
LDX="$LDX ${MAC_LDX:-}"
run_build() {
    set -e
    mkdir -p "$LANE/$BUILD"
    cd "$LANE"
    # Many tests hard-code the dev host's data tree ($HOME/code/dgtyp3zzzz.tar/Data), which cannot exist on the Mac
    # (everything stays inside the lab folder). The LANE COPY of tests/ and CMakeLists.txt is rewritten to the lab's data
    # copy (tools/lane/mac_data_sync.sh); the repo is untouched. MAC_DATA_REWRITE=0 disables it.
    if [ "${MAC_DATA_REWRITE:-1}" = 1 ] && [ -d "$DGF_LAB/gamedata/Data" ]; then
        for f in $(grep -rl '$HOME/code/dgtyp3zzzz.tar/Data' src/tests src/CMakeLists.txt 2>/dev/null); do
            /usr/bin/sed -i '' "s|$HOME/code/dgtyp3zzzz.tar/Data|$DGF_LAB/gamedata/Data|g" "$f"
        done
    fi
    if [ ! -f $BUILD/build.ninja ] || [ "${FORCE_CONFIGURE:-}" = 1 ]; then
        cmake -S src -B $BUILD -G Ninja -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" \
            -DCMAKE_AR="$DGF_ENV/bin/ar" -DCMAKE_RANLIB="$DGF_ENV/bin/ranlib" \
            -DCMAKE_INSTALL_NAME_TOOL="$DGF_ENV/bin/install_name_tool" -DCMAKE_MAKE_PROGRAM="$DGF_ENV/bin/ninja" \
            -DCMAKE_OSX_SYSROOT="$SDKROOT" -DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOSX_DEPLOYMENT_TARGET" \
            -DCMAKE_OSX_ARCHITECTURES="$DGF_ARCH" -DCMAKE_PREFIX_PATH="$DGF_LIBS" -DCMAKE_FIND_FRAMEWORK=LAST \
            -DCMAKE_DISABLE_FIND_PACKAGE_Vorbis=ON ${MAC_CXXFLAGS:+-DCMAKE_CXX_FLAGS=$MAC_CXXFLAGS} \
            -DCMAKE_EXE_LINKER_FLAGS="$LDX" -DCMAKE_SHARED_LINKER_FLAGS="-L$DGF_LIBS/lib -Wl,-rpath,$DGF_LIBS/lib" \
            > $BUILD/configure.log 2>&1 || { tail -30 $BUILD/configure.log; exit 11; }
    fi
    t0=$(date +%s)
    K=""; [ "${KEEP_GOING:-}" = 1 ] && K="-k 0"
    # shellcheck disable=SC2086
    if ! ninja -C $BUILD -j"$JOBS" $K $TARGETS > $BUILD/build.log 2>&1; then
        grep -E "error|Error|FAILED" $BUILD/build.log | head -40
        tail -5 $BUILD/build.log
        echo "BUILD_FAILED after $(( $(date +%s) - t0 )) s (see $LANE/$BUILD/build.log)"; exit 12
    fi
    report="BUILD_OK ($DGF_ARCH) in $(( $(date +%s) - t0 )) s"
    for T in $TARGETS; do
        if [ -f "$BUILD/$T" ]; then m=$(md5sum "$BUILD/$T" | cut -c1-32); else m=NO_OUTPUT; fi
        report="$report; $T md5 $m"
    done
    echo "$report"
}
export -f run_build
export LANE BUILD LDX TARGETS JOBS
exec "$DGF_ENV/bin/python" "$DGF_LAB/bin/mac_slot.py" build 1 bash -c run_build
