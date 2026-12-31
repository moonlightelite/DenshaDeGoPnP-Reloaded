#!/bin/bash
# build_windows.sh — cross-compile a runnable Windows build of the game with
# the MinGW-w64 toolchain. The result (dgf.exe + SDL2.dll [+ OpenAL32.dll]) runs natively on
# Windows (console subsystem; SDL2 windowed GL). The
# telemetry arena (a Linux autodrive shim) is compiled out on Windows.
#
# Deps:
#   - x86_64-w64-mingw32-g++ (the mingw-w64 cross toolchain)
#   - the SDL2 development package for mingw-w64 (inquire SDL2_MINGW_DIR to
#     the extracted package root, e.g. .../SDL2-2.30.10/x86_64-w64-mingw32).
#   - opengl32/gdi32/winmm (ship with the mingw runtime).
#
# Audio (OpenAL Soft + Vorbis, -DDGF_HAS_OPENAL -DDGF_HAS_VORBIS and the link libs) is compiled in when its MinGW dev dirs are found:
#   OPENAL_MINGW_DIR / VORBIS_MINGW_DIR  explicit dirs (include/ + lib/), or
#   WIN_AUDIO_DEPS (default $HOME/agent_data/win_audio_deps) holding openal/ and vorbis/, which
#   tools/win_audio_deps.sh creates (see tools/lane/README.md, "Windows build with audio").
# AUDIO=0 forces the silent build. Without -DDGF_HAS_OPENAL the game makes no sound at all (the mixer is the
# headless bookkeeping stub); the audio build needs OpenAL32.dll next to the exe (copied here).
set -euo pipefail
SRC="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${OUT:-/tmp/dgf_win}"
CXX="${CXX:-x86_64-w64-mingw32-g++}"
SDK="${SDL2_MINGW_DIR:-/tmp/sdl2w/SDL2-2.30.10/x86_64-w64-mingw32}"
[ -d "$SDK" ] || SDK=$HOME/agent_data/win_build/SDL2-2.30.10/x86_64-w64-mingw32
WIN_AUDIO_DEPS="${WIN_AUDIO_DEPS:-$HOME/agent_data/win_audio_deps}"
if [ "${AUDIO:-1}" != 0 ]; then
  [ -n "${OPENAL_MINGW_DIR:-}" ] || { [ -d "$WIN_AUDIO_DEPS/openal/include/AL" ] && OPENAL_MINGW_DIR="$WIN_AUDIO_DEPS/openal"; } || true
  [ -n "${VORBIS_MINGW_DIR:-}" ] || { [ -d "$WIN_AUDIO_DEPS/vorbis/include/vorbis" ] && VORBIS_MINGW_DIR="$WIN_AUDIO_DEPS/vorbis"; } || true
else
  OPENAL_MINGW_DIR=""; VORBIS_MINGW_DIR=""
fi
mkdir -p "$OUT"

DEFS=(-DDGF_HAS_SDL2)
INCS=(-Isrc -I"$SDK/include" -I"$SDK/include/SDL2")
LIBS=(-L"$SDK/lib" -lmingw32 -lSDL2main -lSDL2)

if [ -n "${OPENAL_MINGW_DIR:-}" ]; then
  # the import library of OpenAL32.dll (OpenAL Soft's soft_oal.dll renamed); -lOpenAL32 is libOpenAL32.dll.a
  DEFS+=(-DDGF_HAS_OPENAL); INCS+=(-I"$OPENAL_MINGW_DIR/include"); LIBS+=(-L"$OPENAL_MINGW_DIR/lib" -lOpenAL32)
fi
if [ -n "${VORBIS_MINGW_DIR:-}" ]; then
  # static libvorbisfile/libvorbis/libogg (win_audio_deps.sh leaves the .dll.a import libs out): no Vorbis DLL to ship
  DEFS+=(-DDGF_HAS_VORBIS); INCS+=(-I"$VORBIS_MINGW_DIR/include")
  LIBS+=(-L"$VORBIS_MINGW_DIR/lib" -lvorbisfile -lvorbis -logg)
fi

echo "Cross-compiling dgf.exe (SDL2=$SDK, OpenAL=${OPENAL_MINGW_DIR:-none}, Vorbis=${VORBIS_MINGW_DIR:-none})"
(cd "$SRC" && "$CXX" -std=gnu++17 -O2 -w "${DEFS[@]}" "${INCS[@]}" \
  src/main.cpp src/platform/telemetry_arena.cpp \
  "${LIBS[@]}" -lopengl32 -lwinmm -lgdi32 -static-libgcc -static-libstdc++ \
  -o "$OUT/dgf.exe")

# Ship the SDL2 runtime alongside the exe so it runs without PATH surgery; with audio also OpenAL32.dll (OpenAL Soft).
cp "$SDK/bin/SDL2.dll" "$OUT/" 2>/dev/null || true
if [ -n "${OPENAL_MINGW_DIR:-}" ]; then cp "$OPENAL_MINGW_DIR/bin/OpenAL32.dll" "$OUT/"; fi

echo "Built:"
ls -la "$OUT/dgf.exe" "$OUT/SDL2.dll"
[ -z "${OPENAL_MINGW_DIR:-}" ] || ls -la "$OUT/OpenAL32.dll"
