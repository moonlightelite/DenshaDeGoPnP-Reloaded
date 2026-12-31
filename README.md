# Reports
[![Original game binary's analysis](https://moonlightelite.github.io/DenshaPnP_technical_report/)](https://moonlightelite.github.io/DenshaPnP_technical_report/)

[![Reverse engineering + reimplementation report](https://moonlightelite.github.io/DenshaDeGoPnP-Reloaded/)](https://moonlightelite.github.io/DenshaDeGoPnP-Reloaded/)

# Web WASM port

[![Web WASM version](https://densha.nandekore.org/)](https://densha.nandekore.org/)

# Densha de GO! Plug & Play — decompilation with mostly local LLM

[![Gameplay video](https://www.youtube.com/watch?v=afWZcW3usFI)](https://www.youtube.com/watch?v=afWZcW3usFI)

<img width="2242" height="1306" alt="Screen Recording 2026-12-30 213520 mp4_snapshot_00 41 281" src="https://github.com/user-attachments/assets/481df721-d57f-4e0e-b355-73ae0e8d13d9" />

A from-scratch C++17 decompilation of the game logic and rendering of the
PC version of *Densha de GO! Plug & Play*. It is developed by studying how the
original program behaves (disassembly traces, and side-by-side comparison
against the original running) and rebuilding that behavior as portable,
testable C++. The project is a work in progress: the Yamanote, Chuo, Osaka,
Tokaido and Conductor diagrams are playable to different degrees, and the
test suite (415 tests) pins the behavior that has been ported.

The source comments frequently cite an address such as `0x1a4878`: that is
the location of the function in the original program whose behavior the
surrounding code reproduces. Some comments also refer to research notes and
harvested specs (`local/research/...`, and documents cited under `docs/` or
`spec/`) that are not part of this published tree.

## Building

Requirements: a C++17 compiler, CMake 3.16 or newer, and the development
headers for SDL2, OpenAL, OpenGL, libvorbis and X11.

```sh
sudo apt install build-essential cmake libsdl2-dev libopenal-dev \
                 libgl-dev libvorbis-dev libx11-dev
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

## Running

The program needs the data files of the original game. **They are not part
of this repository**; Download the data files from [![Internet Archive](https://archive.org/details/densha_de_go_playdata.tar)](https://archive.org/details/densha_de_go_playdata.tar).

```sh
./build/dgf /path/to/Data
```

The data directory is found in this order: the first non-option argument, the
`DGF_DATA_DIR` environment variable, `./Data`, then `../Data`. Saves are
written to `$XDG_DATA_HOME/densha_de_go` (default `~/.local/share/densha_de_go`).

Useful options:

| Option | Effect |
|---|---|
| `-autostart` or `-autostart=LINE:DIAGRAM` | Skip the menu and start a run (lines: 0 Yamanote, 1 Chuo, 2 Osaka, 3 Tokaido, 4 Conductor) |
| `-gameloop` | Loop the gameplay automatically (attract mode) |
| `-menuloop` | Loop the menu automatically |
| `-480` | Open at 854x480 instead of 1280x720 |

## Tests

401 of the 415 tests run without the game's files. The other 14 read them,
so point `DGF_DATA_DIR` at your copy of `Data` to run the whole suite:

```sh
DGF_DATA_DIR=/path/to/Data ctest --test-dir build --output-on-failure --timeout 600
```

## License and notices

The source code in this repository is released under the MIT License; see
[LICENSE](LICENSE).

This project is not affiliated with, endorsed by or sponsored by Taito
Corporation or any other rights holder of the game. *Densha de GO!* and
related names are trademarks of their respective owners. No game assets —
art, audio, video, route data or executables — are included here, and none
may be added to this repository.
