#!/bin/bash
# Cross-compile dgf for Windows x86-64 with static SDL2, optional OpenAL.
# Produces a self-contained .exe that doesn't require installing additional libraries.
# SDL2 is statically linked (libSDL2.a), opengl32 is a Windows system DLL,
# OpenAL is optional (game runs without audio if OpenAL32.dll not present).

set -e

TOOLCHAIN_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(dirname "$TOOLCHAIN_DIR")"
BUILD_DIR="$TOOLCHAIN_DIR/build"
SDL2_INCLUDE="$TOOLCHAIN_DIR/SDL2-2.30.11/x86_64-w64-mingw32/include"
SDL2_LIB="$TOOLCHAIN_DIR/SDL2-2.30.11/x86_64-w64-mingw32/lib"
SDL2_DLL="$TOOLCHAIN_DIR/SDL2-2.30.11/x86_64-w64-mingw32/bin/SDL2.dll"

echo "=== Cross-compiling dgf for Windows x86-64 ==="
echo "Toolchain: $TOOLCHAIN_DIR"
echo "Project:  $PROJECT_DIR"
echo "SDL2 include: $SDL2_INCLUDE"
echo "SDL2 static lib: $SDL2_LIB/libSDL2.a"

# Create build directory
mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"

# Cross-compile with mingw-w64
# Static SDL2 (SDL_STATIC), DGF_HAS_SDL2 defined, DGF_HAS_OPENAL undefined (optional audio)
# Link: libSDL2.a (static), libSDL2main.a (static), opengl32 (system DLL),
#        gdi32, winmm, ole32, imm32, version, setupapi (Windows system DLLs)
x86_64-w64-mingw32-g++ \
    -std=c++17 -O2 -DSDL_STATIC -DDGF_HAS_SDL2 \
    -I"$SDL2_INCLUDE/SDL2" -I"$SDL2_INCLUDE" \
    -I"$PROJECT_DIR/src" \
    -c "$PROJECT_DIR/src/main.cpp" \
    -o main.o
x86_64-w64-mingw32-g++ \
    -std=c++17 -O2 -DSDL_STATIC -DDGF_HAS_SDL2 \
    -I"$SDL2_INCLUDE/SDL2" -I"$SDL2_INCLUDE" \
    -I"$PROJECT_DIR/src" \
    -c "$PROJECT_DIR/src/platform/telemetry_arena.cpp" \
    -o telemetry_arena.o

# Link with static SDL2 and all Windows system DLLs that SDL2 static requires
# SDL2 renames main→SDL_main; libSDL2main.a provides WinMain that calls SDL_main.
# -mwindows: GUI-subsystem PE — dgf.exe opens as a windowed application
# (no console window; the game's own SDL window is the only UI surface).
x86_64-w64-mingw32-g++ \
    -std=c++17 -O2 -static -static-libgcc -static-libstdc++ \
    -mwindows \
    main.o telemetry_arena.o \
    "$SDL2_LIB/libSDL2.a" \
    -Wl,-u,WinMain \
    "$SDL2_LIB/libSDL2main.a" \
    "$SDL2_LIB/libSDL2.a" \
    -lopengl32 -lglu32 -lgdi32 -lwinmm -lole32 -loleaut32 -luuid \
    -limm32 -lversion -lsetupapi -lws2_32 -lshell32 -ladvapi32 \
    -luser32 -lkernel32 -ldwmapi -ldevmgr -lm \
    -o dgf.exe

echo ""
echo "=== Build complete ==="
ls -lh dgf.exe 2>/dev/null
file dgf.exe 2>/dev/null

# Copy SDL2.dll alongside the .exe as a convenience (static link means it's optional,
# but having it present allows dynamic-link fallback if static linking has issues)
if [ -f "$SDL2_DLL" ]; then
    cp "$SDL2_DLL" .
    echo "Bundled SDL2.dll alongside dgf.exe"
    ls -lh SDL2.dll
fi

# Copy the Data/ directory for a complete package
if [ -d "$PROJECT_DIR/../dgtyp3zzzz.tar/Data" ]; then
    echo "Data directory available at: $PROJECT_DIR/../dgtyp3zzzz.tar/Data"
fi

echo ""
echo "=== Package contents ==="
ls -lh dgf.exe SDL2.dll 2>/dev/null
echo ""
echo "To run on Windows:"
echo "  1. Copy dgf.exe and SDL2.dll to a folder"
echo "  2. Copy the Data/ directory from the game"
echo "  3. Run dgf.exe (or dgf.exe -gameloop for attract mode)"
echo "  4. Optional: install OpenAL32.dll for audio (game runs without it)"
