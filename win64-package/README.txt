Densha de Go! Plug & Play — Clean-Room Reimplementation
=======================================================

dgf.exe — Windows x86-64 (dynamically linked with SDL2; SDL2.dll bundled)

REQUIREMENTS
------------
- Windows 7 or later (x86-64)
- OpenGL 3.3 compatible GPU (standard on all modern Windows PCs)
- The original game Data/ directory (place alongside dgf.exe)

WHAT'S INCLUDED
---------------
- dgf.exe            The game executable (4.5 MB, dynamically linked with SDL2)
- run.bat            Launcher script (normal mode)
- run-attract.bat    Launcher script (attract mode, AI-driven demo with debug overlay)
- SDL2.dll           Required at runtime (bundled; built from SDL2 2.30.11 source)
- README.txt         This file

WHAT'S NEW (PLAYABLE SLICE)
---------------------------
- Full flow: Title → Route Select (Yamanote/Osaka) → Diagram Select (A00-A10)
  → depart → drive stop by stop against the schedule → stop-line grades →
  Route Complete or Game Over → continue/back-to-title.
- Menu navigation: arrow keys + Enter, Esc for back; gamepad D-pad + A/B.
- Station-to-station progression from the real Yamanote A timetable
  (11 diagrams recovered from the binary), schedule clock with late-time
  penalties, stop-grade scoring and life.
- 3D track ribbon with a station stop-line band, platform slab, and a
  green/red signal at the real next-stop position.
- Attract mode (-gameloop) auto-plays the whole flow as a demo loop.
- Tuned arcade physics: ~2.5 km/h/s start acceleration (205-kei figure),
  authored brake tables from the binary (brake 3 ≈ 4 km/h/s, EB ≈ 13 km/h/s).
- Audio: departure bell / arrival chime / penalty SEs (synthesized; no
  OpenAL needed. Install OpenAL32.dll only if you rebuild with DGF_HAS_OPENAL).

HOW TO RUN
----------
1. Ensure the Data/ directory is placed next to dgf.exe:
   dgf.exe
   Data/
       ├── cddata/
       │   └── mapdata/
       │       ├── yamanotea_d/
       │       │   └── map.dat        (Yamanote line day map)
       │       └── ... (12 routes total)
       └── ... (other game assets)

2. Double-click run.bat, or run from a command prompt:
   dgf.exe                     (normal mode — title screen, menus)
   dgf.exe -gameloop           (attract mode, AI-driven demo)
   dgf.exe -debugdata          (print physics/schedule overlay to console)

3. Controls:
   Menus : Up/Down select, Enter confirm, Esc back
   Cab   : number keys 0-5 set the power notch (0 = neutral)
           [ and ] step the brake down/up
           \ or Delete slam the emergency brake
   Hold the brake on the platform, then notch up to depart; stop within the
   5 m stop window at each station for the best grade.

REBUILDING
----------
Run tools/build_windows.sh on a Linux host with mingw-w64 and the SDL2 2.30.11
mingw dev package (set SDL2_MINGW_DIR to the extracted SDL2 tree). The produced
exe/SDL2.dll land in $OUT (default /tmp/dgf_win) — copy them here afterwards.
