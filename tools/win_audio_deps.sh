#!/bin/bash
# win_audio_deps.sh - fetch the user-space MinGW-w64 audio dev files for tools/build_windows.sh (no sudo, nothing in the repo).
#
# Result, under $WIN_AUDIO_DEPS (default $HOME/agent_data/win_audio_deps):
#   openal/include/AL/*.h          OpenAL Soft 1.24.3 official Windows binary zip (openal-soft.org/openal-binaries)
#   openal/lib/libOpenAL32.dll.a   its MinGW import library (link with -lOpenAL32)
#   openal/bin/OpenAL32.dll        soft_oal.dll of the zip, renamed: ship it next to the exe (the game imports OpenAL32.dll)
#   vorbis/include/{ogg,vorbis}    MSYS2 mingw-w64-x86_64-libvorbis 1.3.7-3 + libogg 1.3.6-1 (repo.msys2.org, zstd tarballs)
#   vorbis/lib/lib{vorbisfile,vorbis,ogg}.a   STATIC libraries only (the .dll.a import libs are left out on purpose, so
#                                  -lvorbisfile links statically and no Vorbis/Ogg DLL has to be shipped)
# build_windows.sh finds this tree on its own; OPENAL_MINGW_DIR / VORBIS_MINGW_DIR override it.
# Deps of this script: curl, unzip, zstd, tar.
set -euo pipefail
DEPS="${WIN_AUDIO_DEPS:-$HOME/agent_data/win_audio_deps}"
AL_VER=1.24.3
VORBIS_PKG=mingw-w64-x86_64-libvorbis-1.3.7-3-any.pkg.tar.zst
OGG_PKG=mingw-w64-x86_64-libogg-1.3.6-1-any.pkg.tar.zst
DL="$DEPS/dl"
mkdir -p "$DL"
cd "$DL"

fetch() { [ -s "$(basename "$1")" ] || curl -sSL --fail -O "$1"; }
fetch "https://openal-soft.org/openal-binaries/openal-soft-$AL_VER-bin.zip"
fetch "https://repo.msys2.org/mingw/mingw64/$VORBIS_PKG"
fetch "https://repo.msys2.org/mingw/mingw64/$OGG_PKG"

rm -rf "$DEPS/openal" "$DEPS/vorbis" "$DL/x"
mkdir -p "$DL/x/al" "$DL/x/vo" "$DEPS/openal/include" "$DEPS/openal/lib" "$DEPS/openal/bin" "$DEPS/vorbis/include" "$DEPS/vorbis/lib"

unzip -q -o "openal-soft-$AL_VER-bin.zip" -d "$DL/x/al"
AL="$DL/x/al/openal-soft-$AL_VER-bin"
cp -r "$AL/include/AL" "$DEPS/openal/include/"
cp "$AL/libs/Win64/libOpenAL32.dll.a" "$DEPS/openal/lib/"
cp "$AL/bin/Win64/soft_oal.dll" "$DEPS/openal/bin/OpenAL32.dll"

zstd -d -f -q "$VORBIS_PKG" -o "$DL/x/libvorbis.tar"
zstd -d -f -q "$OGG_PKG" -o "$DL/x/libogg.tar"
tar -xf "$DL/x/libvorbis.tar" -C "$DL/x/vo"
tar -xf "$DL/x/libogg.tar" -C "$DL/x/vo"
cp -r "$DL/x/vo/mingw64/include/ogg" "$DL/x/vo/mingw64/include/vorbis" "$DEPS/vorbis/include/"
cp "$DL/x/vo/mingw64/lib/libvorbisfile.a" "$DL/x/vo/mingw64/lib/libvorbis.a" "$DL/x/vo/mingw64/lib/libogg.a" "$DEPS/vorbis/lib/"
rm -rf "$DL/x"
echo "audio deps ready under $DEPS"
find "$DEPS/openal" "$DEPS/vorbis" -type f | sort
