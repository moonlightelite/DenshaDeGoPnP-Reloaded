# Windows Build — Step-by-Step

Target: cross-compile the clean-room Densha de Go! reimplementation into a
`dgf.exe` that runs normally on Windows. Everything below was executed on a
Linux build host with the MinGW-w64 cross toolchain; the produced binary is a
small, self-contained 64-bit PE.

Commit that delivered it: `50f074d` (build + portability fixes) and `de85663`
(the `DGF_EXIT_AFTER` smoke knob). Contained here is the exact procedure so it
can be reproduced or built on a clean host.

---

## 1. The target layout

The game is built from two translation units plus a large header-only
renderer/physics core:

```
src/main.cpp                       — game loop, SDL2 window, input, menu, run
src/platform/telemetry_arena.cpp   — Linux autodrive shim (local-telemetry mirror)
src/**/*.h                         — the rest (renderer, physics, menus, assets)
```

On Linux the CMake target compiles `main.cpp + telemetry_arena.cpp`. The same
two files are the Windows compile unit; the telemetry arena has a `_WIN32`
no-op arm so it needs no POSIX calls.

## 2. What Windows actually needs (audit)

Two real portability breaks were found and fixed:

| Location | Problem | Fix (committed) |
|---|---|---|
| `src/main.cpp` (`DGF_SYNC_SHOT` path) | `setenv()` does not exist on Windows | `_putenv_s("DGF_SHOT", …)` under `#ifdef _WIN32`, else `setenv` |
| `src/platform/telemetry_arena.cpp` (`_WIN32` arm) | stub lacked `dgfTelemetryArenaBase()` which `main.cpp`'s `DGF_PIN_MEM` path links against | added the no-op `void* dgfTelemetryArenaBase() { return nullptr; }` |

Everything else was already portable:

- The only X11 calls (`XOpenDisplay`, `XRaiseWindow`, `XSetInputFocus`) are
  already under `#ifdef __linux__`.
- SDL2 is `#ifdef DGF_HAS_SDL2`-gated, with a graceful headless fallback if
  the window or GL context can't be created.
- Every GL extension entry point (GL 3.x functions) is loaded through
  `SDL_GL_GetProcAddress`, which is `wglGetProcAddress` on Windows — portable.
  Only GL 1.1 core calls (`glClear`, `glReadPixels`, `glDrawArrays`) are
  direct, and those are exported by `opengl32`.
- OpenAL and Vorbis are optional (`DGF_HAS_OPENAL` / `DGF_HAS_VORBIS`); the
  Windows build compiles them out (no audio) for minimal dependencies.

## 3. Prerequisites on the build host

- The MinGW-w64 cross toolchain: `x86_64-w64-mingw32-g++`.
- The SDL2 development package for mingw-w64 (a downloaded tree with an
  `x86_64-w64-mingw32/` subdir containing `include`, `lib/libSDL2main.a`,
  `lib/libSDL2.a`, `lib/libSDL2.dll.a`, `bin/SDL2.dll`).
- `opengl32`, `gdi32`, `winmm` come from the mingw runtime (present on the
  host at `/usr/x86_64-w64-mingw32/lib/`).

## 4. The compile/link command

```
SDK=<SDL2-x.y.z>/x86_64-w64-mingw32
x86_64-w64-mingw32-g++ -std=gnu++17 -O2 -w \
  -Isrc -I$SDK/include -I$SDK/include/SDL2 \
  -DDGF_HAS_SDL2 \
  src/main.cpp src/platform/telemetry_arena.cpp \
  -L$SDK/lib -lmingw32 -lSDL2main -lSDL2 \
  -lopengl32 -lwinmm -lgdi32 \
  -static-libgcc -static-libstdc++ \
  -o dgf.exe
```

Notes that matter:

- **Two include roots** are required because the code mixes conventions:
  `#include <SDL2/SDL.h>` (so `-I$SDK/include`) and `#include <SDL.h>` (so
  `-I$SDK/include/SDL2`).
- **The link order matters for `WinMain`**: `-lmingw32` must precede
  `-lSDL2main -lSDL2`, or the linker cannot find `WinMain` (the SDL2main
  static lib provides it). A correct order links to a clean PE32+ console exe.
- `-static-libgcc -static-libstdc++` keeps the `libgcc_s`/`libstdc++-6` DLLs
  from being needed at runtime.

## 5. Reproducible script

`tools/build_windows.sh` wraps all of the above. Env overrides:

- `SDL2_MINGW_DIR` — path to the SDL2 `.../x86_64-w64-mingw32` tree.
- `OPENAL_MINGW_DIR` / `VORBIS_MINGW_DIR` — set both to build **with** audio;
  otherwise audio is compiled out.
- `OUT` — output dir (default `/tmp/dgf_win`).
- `CXX` — cross compiler (default `x86_64-w64-mingw32-g++`).

It also copies `SDL2.dll` beside the exe so the game runs without PATH
surgery.

## 6. The bounded-run smoke knob (`DGF_EXIT_AFTER`)

A one-command "does it run" proof for a Windows host (and any build). Added a
per-loop counter and a cap in `main()`:

```
DGF_EXIT_AFTER=<N>   # env: boot, run N game-loop frames, print a status line, exit 0
```

On the Linux build it prints:

```
[run] DGF_EXIT_AFTER 3 frames reached; exiting cleanly
Main loop ended after 7 frames
Final state: speed=0.00 km/h, runDist=0.0 m, life=100/100
exit=0
```

The knob is read via `getenv` (not a CLI positional arg — a bare positional
arg is treated as the data path).

## 7. Verification performed

- Cross-compile + link: clean, valid **PE32+ x86-64 console** executable.
- Import table (`x86_64-w64-mingw32-objdump -p dgf.exe` → `DLL Name`):
  `KERNEL32`, `OPENGL32`, `SDL2.dll`, `SHELL32`, `msvcrt` — only the bundled
  SDL2 is non-system, so it loads on a stock Windows host.
- Linux source tree: **ctest 34 / 34** pass, no portability regression.
- The `DGF_EXIT_AFTER` smoke path verified on the Linux build (status line +
  exit 0).
- **Not executed on this host**: no wine and no root to install it, and
  `sudo` requires a password that is unavailable. Executing the `.exe` needs a
  Windows host (or wine with the wheel).

## 8. Running it on Windows (the one-command proof)

```
copy dgf.exe + SDL2.dll into a folder with the game's Data/
set DGF_EXIT_AFTER=300
dgf.exe -gameloop
echo %errorlevel%      -> 0
```

`dgf.exe -gameloop` alone runs the attract demo normally; all the Linux
`DGF_*` env knobs and CLI flags apply unchanged. The game data (`Data/`) must
reside under the working directory.

**Menu screen now presents** (fixed `2026-08-16`): a *flagless* launch used to
leave the window black until a run started (the menu branch skipped the frame
submit/present entirely). It now renders + presents the menu via
`writeMenuPackets`, so `dgf.exe` alone shows the title/menu immediately.

## 9. Result

Artifacts in `/tmp/dgf_win/`:

- `dgf.exe` — 3.7 MB PE32+ x86-64 console, links clean.
- `SDL2.dll` — the only external runtime dependency.

The Windows build compiles, links, and imports only standard Windows DLLs;
the runtime smoke knob gives a Windows host a clean, exit-code-based
verification that it "runs normally".
