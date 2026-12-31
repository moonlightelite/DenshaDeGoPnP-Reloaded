# RPi5 implementation lane

Build and run the implementation natively (armhf, Mesa llvmpipe) on the RPi5 `<user>@<lan-host-1>`,
with per-agent source/build trees under `~/impl_lane/TAG/`, so several agents can verify patches at once.

- `rpi5_build.sh TAG WORKTREE [targets]` - rsync + incremental ninja build (`dgf` by default), 2 build slots.
- `rpi5_inplay.sh TAG OUTTAG DEST [VAR=VAL ...]` - run one capture, copy PPM+PNG+console log to DEST, print A/B metrics
  (default scenario: Osaki standstill, swap 150, reference `local/research/captures/2026-10-17_inplay/orig_p0.png`), 2 run slots.
- `roi_metrics.py ORIG IMPL [--crops DIR]` - per-region MAE and crops; regions in `rois_osaki.json`.
- `rpi5_orig.sh SCRIPT [ARGS]` - run a script for the ORIGINAL game on the RPi5 under the local mutex (no heavy slot: the original is light).
- `orig_inplay_robust.sh` - load-tolerant copy of `tools/inplay/run_orig_inplay.sh` (timing scale ORIG_TS=2, start-check retries); pass it to rpi5_orig.sh.
- `rpi5_perf.sh TAG OUTTAG DEST [BIN=name] [PROF=1] [VAR=VAL ...]` - like rpi5_inplay.sh but timestamped: console log with seconds since the start,
  1 Hz VmRSS/VmHWM/CPU-tick samples, smaps summary, "capture at X s", a stall watchdog (no CPU for 20 s = hung game), `BIN=` to run a
  saved binary (cp build/dgf build/dgf_base) and `PROF=1` for the per-thread sampling profiler `sigprof.c` (resolve main-binary
  PCs with `symbolize_prof.py PROF SYMS`). Game-side probes: `DGF_PERF=1` (phase timers), `DGF_UPLOAD_STATS=1`, `DGF_FRAMETIME=1`
  (see `src/render/perf_probe.h`); `DGF_PERF_LEGACY=1` / `DGF_PERF_OFF=getenv,lect` switch those optimisations off for A/B; `DGF_PERF_ON=owned,planes,quads` switches the opt-in features on (quads is opt-in: its draws reach views the identity frames do not measure).
- `slot.sh` - the remote flock-slot helper (installed by `rpi5_build.sh`).
- Departure intro / sprite blend (2026-10-20, local/research/area_hud_blend_departure_intro_2026-10-20.md):
  `orig_intro_capture.sh TAG [HOLD_S] [SHOTS_AFTER]` records the ORIGINAL's departure intro (scrot per ~0.4 s with the route-map panel and
  startMapFunc readouts; `orig_intro_stable_shots.py shots.log` lists the shots whose counters did not move during the scrot);
  game knobs `DGF_STINT_DBG=1` (panel counters per frame), `DGF_SHOT_SWAPS=<dir>:n,n,...` (one PPM per listed swap in one run; `stint_map_shots.py LOG`
  maps each shot to the panel counters), `DGF_SPRITE_BLEND_LOG=<swap>|new` (the bit-30 / additive sprite records), all default off;
  `gldt_sprite_align.py ORIG_DIR IMPL_DIR` compares the blend of the aligned 2D draws of two gldt captures; `roi_before_after.py ORIG BEFORE AFTER [name=x0,y0,x1,y1]`
  and `frame_pair_cmp.py ORIG IMPL [OUT.png]` give ROI / masked full-frame error numbers.
  Note: the swap counter is not the sim frame (about 6 sim frames per swap under `rpi5_ab.sh`, deterministic); DGF_STINT_DBG prints the sim frame.

Result / credit screen lane (2026-10-20, local/research/result_screen_port_2026-10-20.md, result_screen_original_evidence_2026-10-20.md):
- `impl_result_shots.sh TAG DEST "Result:Run:11:1234567:0:0:0" 1,24,60,110,160,200` - the IMPLEMENTATION on the lane with the Get Credit screen seeded like
  `menu_topneeds` after a run (`Result:No:STATIONS:SCORE` = the game-over No path, `Result:Run:STATIONS:SCORE:RETRIES:DAMAGE:SECRET` = a diagram that ran to its
  last station), PPMs at the listed swaps (swap n shows the frame with result counter cnt == n; `DGF_RESULT_DBG=1` prints `[rframe]` counters per swap,
  `DGF_RESULT_CREDITS=N` the credits held at the start). `result_cmp.py ORIG IMPL [OUT.png]` = MAE / pixel count / side-by-side with a x4 difference.
- `orig_result_capture.sh TAG no 0 0 [STRACE]` (the original: title -> Osaki -> life 0 -> No -> Get Credit; STRACE=1 runs under strace -f), and the capture agent's
  `orig_result_capture2.sh` / `orig_result_shots.py` (seeded topneeds, SIGSTOP-synchronised shots, counters per shot).
- Game knobs (all default off): `DGF_GAMEOVER_AUTO=yes|no` (decides the Continue? prompt 40 frames after it rests), `DGF_SHOT_RETRY=<dir>:<skip>:<count>` (a half-size
  PPM of every swap from the game-over outcome on, for the retry sequence), `DGF_FORCE_LIFE0=0 DGF_GAMEOVER_DBG=1` (life 0 at the first live frame, per-frame overlay line).

Run-start load (2026-10-20): `orig_load_probe.sh TAG [HOLD_S]` (through `rpi5_orig.sh`) times the ORIGINAL's map load after the Start Check of Yamanote diagram 01:
a 2 ms poll thread logs every change of gc / mainMapMode / getCurProc (0x6f0408) / _FileQueueNumber (0x6ce5c4) / _ReadingMapFlag (0x6d8b50) / the
introduction banner state (0x6d4a44) with the game's CPU ticks and the load average, plus a few timed scrots from the moment the game proc starts.
On the implementation `DGF_PERF=1` prints `[lap] +ms label` lines for every phase of loadLineAssets / startDiagramRun (perf_probe.h `lap()`),
`[span] label ms` lines time the departure BGM start and the pack stager start (`perf::Span`, 5 ms or more),
`DGF_PLANE_PREFETCH=0` starts the scene-plane decodes at the join instead of at the diagram confirm (A/B), `DGF_PLANE_SKIP=0` decodes planes
that are already resident on the GPU (the game-over retry) anyway, `DGF_START_TWICE=1` restarts the run once at loop 60 (the second-run path from
one launch). All default off.

Train physics lane (2026-10-20; the original's Speed register is km/h, see docs/ENGINE_DIVERGENCE.md V22):
- `orig_physics_probe.sh PROGRESS_M=1 0 TAG [16.5 - 0.6 0 0 mixed|stop|fixed [DIAGRAM_ROW [DIAGRAM_LINE]]]` - drives the ORIGINAL from a standstill (default
  Yamanote 01 at Osaki; DIAGRAM_LINE = Right presses of the line keys: 1 = Chuo) through a scripted notch/brake program (`fixed` = B1 and B8 held to standstill, the only steps
  the keys can hold) and logs every game frame (secs*60 + timecnt) of Speed [km/h], RunDist, DistStop, Noch/Brake, GSensePower,
  AirBrakePress, Rc ... to `~/inplay_runs/TAG/probe.csv` (use `rpi5_orig.sh`). `orig_leg_probe.sh` = `orig_inplay_robust.sh` that also logs
  TrnFormation_/Josyaritsu_/TrnAllWeight, to watch the per-leg ttTrainInit (NOT working yet: its two 2026-10-20 runs never went live, gc stayed 0 -
  the physics probe's live loop does; the later legs' weights were therefore only seen on the implementation).
- `rpi5_physics_trace.sh TAG PROBE.csv OUT.csv [FORMATION JOSY]` - replays the probe's notch/brake inputs through the lane build of
  `dgf_physics_trace` (headless `physicsStep`, no route geometry); `physics_compare.py PROBE.csv OUT.csv [--units]` lays the two curves side by side.
- `impl_physics_probe.py` (`rpi5_perf.sh ... DRIVER=tools/lane/impl_physics_probe.py FRAME=100000000 DGF_DEBUG_PERIOD=1 "GAME_ARGS=-autostart=0:1 -undead -debugdata"`)
  is the key-driven counterpart on the implementation; `impl_console_to_csv.py console.log` turns its overlay lines into the probe.csv layout.
  `grade_compare.py ORIG.csv IMPL.csv FORMATION JOSY` prints the original's grade (inferred from its one-step residual) next to the implementation's `grade`
  column per RunDist bin (the two runs may start at different places of the same track: see V28);
  `probe_vs_probe.py ORIG.csv IMPL.csv` lines the two full-game launches up on the departure frame (Speed / RunDist / G-sensor, and the original's Rc
  register against the implementation's `curve`); `stop_distances.py PROBE.csv TRACE.csv` prints the constant-brake stopping distances of the `stop`
  program next to the replay's; `physics_onestep.py PROBE.csv [FORMATION JOSY]` checks an independent float32 model of ttTrainGo against the
  original's logged registers frame by frame (residual in kgf/t; on a slope it is minus the original's grade term).
- `tools/rail_grade_probe.cpp`, `tunnel_event_census.cpp`, `atc_event_census.cpp` (plain g++ on the lane, `-Isrc`): the steepest 20 m grade of every areapac of a line
  (the Yamanote B map is flat, y = -3.000, from rail 64 to ~4400 = the whole Osaki-Shinagawa leg, so `grade=0.000` there is the data), the tunnel events
  (0xb4..0xb7) and the ATC speed signs of a map.
- `rpi5_run_tests.sh TAG TEST...` - run already-built test binaries of a lane tree under the heavy slot.

Validated 2026-10-17: HEAD 459cacb5 built in 100 s and captured in 66 s on the RPi5; the frame is pixel-identical
(0 differing pixels) to the EC2 qemu-arm run of the same commit (`lead_impl_osaki31.png`, MAE 55.045).
The original game is run with `tools/inplay/run_orig_inplay.sh` under the local mutex
`flock /tmp/dgf_rpi5_orig.lock` (private Xvfb :97; never touch :0 and :99).

Start Check lane (2026-10-27, docs/START_CHECK_CONTROLLER_TYPES_RE.md):
- `startcheck_deploy.sh` builds the GL tracer with the per-swap game-word stamps (`tools/glxtrace.c`, `GLXTRACE_WORDS=<hexaddr>[:n],...`: every armed swap writes a
  `swapwords` line with those words) into `~/startcheck_lane/glxtrace_w.so` on the RPi5.
- `orig_startcheck_capture.sh TAG LINE ROW CHIP PLAN` (through `rpi5_orig.sh`) records the ORIGINAL's Start Check. The shipped binary has one controller type (setGameKey
  0x1dbcb8 stores `isdencon = IsDencon(0)` every frame and `IsDencon` 0x1b5cdc is `movs r0, #2; bx lr`), so the plan step `type=N` patches that immediate byte of the
  running process through `/proc/PID/mem` (`type=0` = the keyboard: the exam leaves through state 6 at once). Poll log: every change of the exam words
  (ExamState 0x6dce20, frame 0x6dce24, exproc_alpha, exam_conflg, Maxbrake_Exam, `_Noch` / `_Brake`, `isdencon`) and, per exam frame, the attach group, the mover and the
  sprite records as hex (`EXAM` lines); `stops=S:F,...` SIGSTOPs the game at (ExamState, frame), takes a PNG and resumes; `arm=` / `disarm` bracket GL trace windows.
- `win_startcheck.sh NAME EXE "ENV" "ARGS" [OUTDIR]`: a private copy of `win_scn.sh` (directory `scx`, task `scx_run`) for the port's frames on the Windows PC.
- Port side: `DGF_MENU_STEP=StartCheck DGF_CONTROLLER_TYPE=<1..4> [DGF_CONTROLLER_TYPE_AT=<loop>:<type>,...] [DGF_EXAM_MAXBRAKE=<n>] DGF_EXAM_DBG=1` (one `[exam]`
  line per procExamMenu frame with the swap number); `DGF_KEYSCRIPT` passes the check (0 = N, rbracket / lbracket = brake +-1, backslash = EB).
- `startcheck_cmp.py ORIG.png PORT.ppm [SBS.png]` / `--best ORIG.png PORT_DIR`: per-region MAE of an original / port frame pair and the closest port frame of a series.
- `memhold=HEXADDR:VALUE[:SEC]` (plan step of `orig_startcheck_capture.sh`): writes the word again and again until ExamState leaves 3. A forced type has no `_Brake` / `_Noch` writer
  and the lane's EB key never registers inside the check, so the passes are `memhold=6d1a3c:8` (type 3), `mem=6dce1c:8 memhold=6d1a3c:8` (type 4), `memhold=6d1a3c:9` (type 2).
- `startcheck_poll.py POLL_LOG [--port CONSOLE] [--sprites]`: decodes the `EXAM` lines of poll.log (the racy counters, the attach group, the mover, every sprite record) and aligns them with a
  `DGF_EXAM_DBG=2` console of the port (colour words per sprite).
- `startcheck_trace_cmp.py orig|port TRACE` / `cmp ORIG_TRACE --range A B --port-trace PORT_TRACE [--console LOG]`: the exam sprites and cross lines of a GL trace as numbers (canvas position, alpha),
  and the frame-by-frame match of an original trace against a port trace (`DGF_GLTRACE_OUT` + `DGF_GLTRACE_VERTS=1`). The original's backdrop photo of the Start Check is menu_bg3: run the port with
  `DGF_MENU_BGPHOTO=3` for any pixel comparison.

# Mac lane (Apple M3 Pro MacBook, `ssh -p 8822 chunkila@127.0.0.1`)

A second test host next to the RPi5: 12 cores, Apple GPU (OpenGL 4.1 Metal), macOS 26. The Mac is a managed laptop with NO
developer tools (the `/usr/bin` clang/git/python3/make/xcrun entries are Xcode-CLT shims that pop an install dialog on the
console user's screen) and no sudo, so everything is a user-space toolchain inside ONE folder, `$HOME/dgf_lab`
(delete that folder to remove everything; `mac_env.sh` redirects HOME/XDG/TMPDIR/MAMBA/PIP/LIMA to it and puts guard stubs
for every CLT shim name ahead of `/usr/bin`; no dotfile is edited, no launch agent is installed).

- `mac_setup.sh` - idempotent: micromamba + conda-forge (clang, cmake, ninja, git, python, SDL2, OpenAL-soft, Vorbis, rsync, coreutils; an
  osx-64 library env too) + a MacOSX11.3 SDK tarball; smoke-tests C++17 + SDL2 + OpenGL framework + OpenAL for arm64 and x86_64 (~1 min on rerun).
- `mac_build.sh TAG WORKTREE [targets]` - rsync + ninja in `$HOME/dgf_lab/impl_lane/TAG/build-$DGF_ARCH`; one build at a time (python flock slot),
  `JOBS` (10), `KEEP_GOING=1`, `MAC_CXXFLAGS=-g` (debug-info lane, use another TAG). The lane copy of `tests/` and `CMakeLists.txt` has the dev
  host's `$HOME/code/dgtyp3zzzz.tar/Data` rewritten to the lab's data copy (the repo is untouched; `MAC_DATA_REWRITE=0` disables).
- `mac_exec.sh TAG -c 'CMD' | SCRIPT [ARGS]` - run a command/script on the Mac in the lane build dir with the lab environment (e.g. `ctest -j8`).
- `mac_data_sync.sh` - copy the game data (1.1 GB) RPi5 -> Mac lab (`$HOME/dgf_lab/gamedata/Data`).
- `mac_ab.sh TAG DEST FRAME BIN NAME ENVWORDS...` - the capture, same shape as `rpi5_ab.sh` (gate env: 1280x720, DGF_FIXED_DT_MS=100, hidden window, no Dock
  icon); prints wall/CPU/RSS, md5 and the pixel error against the first configuration and `REF_PPM`. `MAC_SEGV=1` prints a crash backtrace.
- `mac_audit.sh [clean-crash-reports]` - list what the effort left outside the lab (macOS crash reports of our own segfaulting binaries) and the lab size.
- `mac_vm_orig.sh setup|stage|fps|stop|delete` - EXPERIMENT: the original game in a Lima/Virtualization.framework Debian arm64 VM under qemu-arm-static
  (see `orig_fps_run.sh`, which also runs natively on the RPi5 via `rpi5_orig.sh` for the comparison).

`DGF_ARCH=x86_64` (default) cross-compiles with the native arm64 clang and RUNS UNDER ROSETTA 2: the implementation keeps 32-bit
"pointers" in u32 fields and needs memory below 4 GB, which macOS arm64 cannot give (`__PAGEZERO` is 4 GB and a binary linked with a smaller
pagezero is killed by the kernel); an x86_64 binary linked with `-pagezero_size` gets `MAP_32BIT`. `DGF_ARCH=arm64` builds natively (compile/link
parity, ~45 of the 278 unit tests and the game itself fail on the low pointers). `-pagezero_size` is deprecated for macOS 13+: fragile.

# 64-bit audit tools (2026-10-20)

The port mirrors the original's 32-bit ARM structs and keeps 32-bit pointers in u32 tokens; the Windows build is a 64-bit process in which
EVERYTHING is above 4 GB (measured with `tools/addr_probe.cpp` on the PC: image 0x7ff7..., heap/new/vector/VirtualAlloc(null) 0x194..., stack 0x47...;
only `dgf::low4gb::alloc` (src/graphics/low4gb.h, `VirtualAlloc` at 0x04000000) is below). The Mac x86_64 lane models the same for statics (with
`MAC_LDX=-Wl,-segaddr,__TEXT,0x200000000`), heap, stack and code, but NOT for plain `mmap(nullptr)` / `MAP_32BIT` (the tiny pagezero puts those low on
the Mac while Windows `VirtualAlloc(nullptr)` is high).
- `tools/x64_layout_audit.py main32.o main64.o [--all] [--json out.json]` - every struct whose layout differs between the 32-bit ARM build and a 64-bit
  host, from the DWARF of the same translation unit compiled on both (`g++ ... -O0 -g -fno-eliminate-unused-debug-types -c src/main.cpp`; the 32-bit one
  on the RPi5). A struct that moved is only a bug if its fields are also reached at the ORIGINAL's raw byte offsets (the guide-icon bug, 88e408b5).
- `tools/addr_probe.cpp` - prints the address class (low 2 GB / below 4 GB / above 4 GB) of statics, malloc/new/vector/mmap/VirtualAlloc on the host.
- `DGF_KEYSCRIPT=<loop>:<key>[:<hold>],...` (game knob, default off; keys up down left right enter esc space q e 0..9 lbracket rbracket backslash) pushes SDL
  key events (and sets SDL's keyboard-state array) at fixed main-loop iterations, so menus, the pause menu, the game-over prompt and the result screens run
  with the same timing on every host (the Mac has no input injection). With `DGF_MENU_STEP=<screen>`, `DGF_AUTODRIVE=1`, `DGF_SHOT_SWAPS=<dir>:<swap>,...` and
  `DGF_EXIT_AFTER=<loops>` a whole flow becomes a frame series: `mac_scn.sh TAG NAME "ENV" "ARGS" [LOOPS]`, `rpi_scn.sh TAG NAME "ENV" "ARGS" LASTSWAP`,
  `win_scn.sh NAME EXE "ENV" "ARGS" [OUTDIR]` run it on the three hosts; `frame_dir_cmp.py DIR_A DIR_B` lists MAE / pixels >= 24 / structural 4-px cells per
  frame, `contact_sheet.py OUT.png COLS SCALE files...` makes a sheet, `sim_log_cmp.py A.log B.log` compares the `[n] speed= ... cond=` sim records
  of two runs (RPi5 vs Mac vs Windows: station, bonus, chain, life, cond exact).
- Teleport recipe (this tree): `progress = DGF_TELEPORT - 1301.0` (the console prints `[teleport] chain 1800m -> ... progress 499m`); set
  `DGF_SHOT_AT_METERS = progress - 1.5` and `DGF_SHOT_SETTLE=60`, otherwise the metres trigger never fires and the run waits until its timeout.

`MAC_LDX=-Wl,-segaddr,__TEXT,0x200000000` (an extra linker word for `mac_build.sh`) moves the image, and with it every static, above 4 GB like the
Windows x64 build, so a u32 token made from the address of a static array / global truncates and fails here instead of only on Windows. Heap,
`new`, `malloc`, `std::vector` and the stack are already above 4 GB on this lane. A unit test whose code under test dereferences u32 tokens
must therefore allocate its fixtures with `tests/low4gb_fixture.h` (`lowfx::lowAlloc`, MAP_32BIT / the Windows sub-4GB arena / plain on 32-bit)
and make tokens with `lowfx::u32()`, which aborts when an address does not fit 32 bits - never a `static` array or a stack object.

# Audio (OpenAL Soft + Vorbis)

The game plays through OpenAL Soft (the original links `libopenal.so.1`); the implementation's mixer (`src/platform/sdl2_audio.h`, `src/sound/*.h`) is compiled
in when `DGF_HAS_OPENAL` / `DGF_HAS_VORBIS` are defined. Without them (headless tests) a stub mixer with a virtual clock keeps the voice bookkeeping.

## Windows build with audio

- `tools/win_audio_deps.sh` (once, no admin): downloads the official OpenAL Soft Windows zip and the MSYS2 libvorbis / libogg MinGW packages into
  `$HOME/agent_data/win_audio_deps/{openal,vorbis}` (override with `WIN_AUDIO_DEPS`). `openal/bin/OpenAL32.dll` is `soft_oal.dll` renamed (the name
  the import library `libOpenAL32.dll.a` expects); Vorbis is linked statically (no Vorbis DLL).
- `tools/build_windows.sh` finds that directory by itself (`OPENAL_MINGW_DIR` / `VORBIS_MINGW_DIR` / `WIN_AUDIO_DEPS` override it, `AUDIO=0` builds the silent
  variant) and copies `OpenAL32.dll` next to `dgf.exe`. The deployable set of a Windows build is `dgf.exe`, `SDL2.dll`, `OpenAL32.dll` (+ the game's `Data/`).
- The first audio line of every run: `[audio] t=0.000 f=0 device open=ok name=<device> freq=44100 ...` (stderr) - or `device open=FAIL` / `not compiled in`.
- A run can be fully healthy at this level and still be INAUDIBLE: the default render ENDPOINT being muted / at zero volume is invisible to
  OpenAL (`alcOpenDevice` succeeds, the mixer plays, the loopback-render WAV is non-silent). The 2026-11-04 no-audio case on the PC was exactly
  that: Realtek Speaker/HP `mute=1 volume=0.000`. `tools/win_audio_check.cpp` (cross-build line in its header; run the exe on the PC) reports
  the endpoint's volume/mute, captures the live endpoint mix into a WAV with peak/RMS (peak 0 while the game plays = inaudible despite a
  healthy run), and — with the optional volume argument — unmutes/sets the level in the same call, which is the whole fix.

## Proving the audio without ears

- `DGF_AUDIO_RENDER=<file.wav>`: the whole mix is rendered through OpenAL Soft's `ALC_SOFT_loopback` device into a 16-bit stereo WAV, paced by the simulation
  clock (not the wall clock), so the same flow gives the same sound on every host; the real device is not opened.
- `DGF_AUDIO_LOG=1|2`: one `[audio] t=<s> f=<frame> play|end|stop|cut ...` line per voice event (2 adds gain / pitch / pan changes); `t` is the audio clock.
- `tools/lane/audio_timeline.py CONSOLE.log AUDIO.wav` joins both: an event timeline (time, loop, voice, asset, gain, length, WAV level in the first 100 ms of
  each play), per-asset counts, clipping, silent stretches, gaps in looping voices, and plays that are silent in the WAV.
- Scenario runners (same words as the frame scenarios): `mac_scn.sh`, `rpi_scn.sh`, `rpi_audio_scn.sh TAG NAME "ENV" "ARGS" [OUTDIR] [TMO]` (the RPi5 lane build
  `~/impl_lane/TAG/build/dgf`, own Xvfb, loopback render, fixed sim step), `win_audio_scn.sh NAME dgf_audio*.exe "ENV" "ARGS" [OUTDIR] [TMO]`
  (own directory `C:\Users\<user>\densha\aud\` and own task `aud_run` on the PC; refuses to start while a `dgf*` / `phys_*` / `aud_*` image runs there).
  A typical flow: `DGF_AUDIO_LOG=2 DGF_AUDIO_RENDER=%AUD_OUT%\x.wav DGF_AUTODRIVE=1 DGF_KEYSCRIPT=700:x:30 DGF_EXIT_AFTER=6000` with `-autostart=0:1 -debugdata -undead`.
- The ORIGINAL's sound events (one command): `ORIG_TS=4 tools/lane/orig_audio_run.sh 1500 0 TAG 16.5 - 0.6 30 0` drives the original to a run progress (the
  load-tolerant `orig_inplay_robust.sh`, under `rpi5_orig.sh`'s mutex) with `libalspy.so` preloaded into the game and OpenAL Soft's wave backend writing its mix to
  `~/inplay_runs/TAG/orig.wav`; the header of the script lists the build / copy / fetch steps. `tools/lane/alspy.c` is the `LD_PRELOAD` logger for the original's OpenAL calls (alBufferData / alSourcePlay / alSourcef /
  alSource3f ... with the `.asn` file each buffer came from); build it with `arm-linux-gnueabihf-gcc -O1 -fPIC -shared -U_FILE_OFFSET_BITS -U_TIME_BITS -o libalspy.so
  tools/lane/alspy.c -ldl -lpthread`, copy it to the RPi5 and run the game with `LD_PRELOAD=...libalspy.so ALSPY_LOG=... ALSOFT_DRIVERS=null` (or the
  `wave` backend for a WAV) inside the `rpi5_orig.sh` mutex. `audio_timeline.py alspy.log` reads that log too (the sources become voices; the times are
  RPi5 wall seconds under load, so compare the ORDER of events, the assets and the gains with the implementation's timeline, not the times). What it shows about
  the original: every looping sound is a queue of two buffers `[intro, body]` (AL_LOOPING off, `ALVoiceImpOAL::LoopUpdateFunc` 0x395d64 requeues).
- `tools/lane/win_unit_tests.sh OUTDIR TEST...`: cross-compiles single-file unit tests with MinGW and runs them on the PC (a second lane while the RPi5 slots are
  full; the RPi5 stays the authority: 32-bit-pointer tests such as `chainscore_test` crash on 64-bit Windows, Data-tree tests fail where the PC's tree differs).
  The pass-train and chain debug knobs are gone; `DGF_AUDIO_TRACE_CRASH=1` prints the voice states when OpenAL Soft faults. `ORIG_PROBE=hexaddr,...` on
  `orig_audio_run.sh` samples original memory words next to the alspy log (`probe.log`).
- Looping voices in the implementation are buffer queues too (`OpenALMixer::startVoice` / `topUpLoops`): OpenAL Soft 1.24.x crashes in `alcRenderSamplesSOFT` for a
  looping STATIC buffer when a later resampler pass of a multi-pass mix starts exactly at the loop end (`core/voice.cpp` `LoadBufferStatic`, `remaining = min(size,
  loopEnd - dataPosInt)` = 0). `tools/lane/openal_loop_sweep.py LIBDIR INCDIR` (with `openal_loop_check.cpp`, native Linux, needs a built OpenAL Soft in LIBDIR) reproduces
  the crash with the static scheme and shows the queue scheme survives a sweep of loop regions / pitches and is bit-identical at single-pass pitches.

# Enjoy-mode items (2026-10-27, `src/gamelogic/item_system.h`, `src/graphics/hud_gameitem.h`, `src/graphics/kira_star.h`)

The two-slot consumable items of the original's Enjoy mode (dia_status+0x20 == 1). Logic: `setItem / initItem / getUseItemNow / whichUseItemNow / controlItem /
funcItemSpeedChange / BrakeUp / JustTime / WScore / Rescue / endItemJustTime / checkItemWScore` (0x1c5b50..0x1c5ee0); HUD: the item panel (`initGameItem` ..
`procGameItem`, 0x1d02f8..0x1d0790) and the star effect (`initKiraStar` .. `procKiraStar`, 0x1d7748..0x1d7de0). Unit test: `dgf_item_system_test` (+ `dgf_gameitem_test`,
`dgf_kirastar_test`, `dgf_drawtime_test`).
- Keys (the implementation): `C` = slot A, `B` = slot B (the original's pad bits 0x80 / 0x40 -> plkey_just bits 0 / 1, setPlayKey 0x1dbb14; the original's lane shim uses
  `c` / Escape; Escape raised no pad bit in the en2 capture, so the lane's key for slot B is still unknown). Run mode only, and only while the Enjoy flag is 1. `DGF_KEYSCRIPT` knows `c` and `b`.
  The script's loop numbers count main-loop iterations, not run time: a slow host (the Windows PC) reaches the run (`mainMapMode` Run) after 700 .. 1500 iterations, and a press before that is lost
  (the item buttons are latched for Run steps only). For a run walk give `DGF_AUTODRIVE=1` and press the item key at several loops (`c` is ignored while its slot runs).
- Game knob (TEMPORARY, default off): `DGF_ENJOY=<itemA>[,<itemB>]` plays the run as an Enjoy run with those items (0 SpeedChange, 1 BrakeUp, 2 JustTime, 3 WScore, 4 Rescue;
  B defaults to 3) - set at the HUD start, until the route-select page's Enjoy start (item_choice / item_choice2) lands. Example (frames of the panel and the stars on the lane):
  `tools/lane/rpi_scn.sh TAG en1 "DGF_ENJOY=2,0 DGF_KEYSCRIPT=200:c,260:b DGF_SHOT_SWAPS=$HOME/impl_lane/out/x64sw_en1:150,199,230,300,400" "-autostart=0:1 -debugdata" 400`
- `DGF_KIRA_EXACT=1` (default off): the exact stop plays the real star burst (judgeStopLine 0x1c61da: kind 5, 90 frames, both pools) instead of the port's own flash.
- `DGF_GAMEITEM_DBG=1` (default off): one `[gameitem] f= mode= val= flag= timer= t60= count= use=` line per procGameItem call (the original's counterpart: the DUMP of the 0x6d4a60 block in
  `$HOME/agent_data/enjoy/evidence/en1/poll.log`: mode, fade, the kinds, the count cells 0x6d3658 / 0x6d3660, flags, timers, the shared 60-frame timer, 14 sprite records).
- Evidence check (2026-10-27, Windows PC, `DGF_ENJOY=0,0` + `DGF_KEYSCRIPT=260:c`, Osaki -> Shinagawa, vs `evidence/en1/live0.png`, `useA_2.png`, `late_30.png`): the idle panel (two badges "Spd5 Spd5",
  position, glint, icon, count digit, colours) is visually identical and its patch means are within 1-3 levels of the original; after the use the slot A digit reads 4, the icon's ripple ghost appears, the
  blue KiraStar sparkles scatter over the speed meter around the kind-3 spot (12, 320) +- 40 like the original's. Caveat: the original's screenshots lag its simulation by more than a second
  (useA_1 still shows digit 5 although poll.log has itAn = 4 from the key frame on), so the ripple phase of a screenshot cannot be matched to a timer value.


# Enjoy mode: the route-select page's S key and the item screens (2026-10-27, `src/graphics/item_choice.h`)

- `orig_enjoy_capture.sh TAG LINE ROW [PLAN]` (through `rpi5_orig.sh`): the ORIGINAL on the RPi5 with the page's S key (KEY_S -> getMenuKey bit 0x10; the stock shim has
  no X11 key for it, so the script preloads a PRIVATE shim built from `dgf_shim_key_s.patch`, SHIM_SO, default ~/enjoy_lane/shim/libdgf_shim.so), the item screens
  (SubProc 11 item_choice, 18 item_choice2: square menus), the start check, the departure and the first live seconds with the item keys (`c` = slot A on the lane;
  Escape = slot B is refused when both slots hold the same item). A PLAN is a comma list of steps (keys, `w<s>`, `shot:`, `burst:`, `dump:`, `until:k=v:s`, `trace:`,
  `start`, `use:A|B`, `live:`); the default plan walks everything. poll.log (one POLL line per game frame) also logs itA / itAn / itB / itBn (dia_status +0x24..+0x30),
  use0 / use1, d00..d28 (the 0x6d4240 block), p0*/p1* (the two `_choicemenu` pool entries: state, cursor, frame, latched), icm / icm2, plk / plkj / isden, and DUMP
  blocks (game_status 0x6d3630, 0x6d4240, the pool, squmenu, the game item panel 0x6d4a60). `enjoy_enjoy_poll_trace.py POLL_LOG FROM TO keys...` condenses it.
- `win_enjoy_scn.sh NAME EXE "ENV" "ARGS" [OUTDIR]` is the private Windows driver (task `enjw_run`; my own exe `enjw_dgf.exe`), `win_enjoy_photos.sh` runs the item screen with
  each of the four menu photographs (`DGF_MENU_BGPHOTO` 0..3: the original capture's photograph is 3: ROI MAE 0.83 against 14-17 for the others).
- Port knobs (default off): `DGF_ITEM_DBG=1` prints the item transitions, `=2` one `[itemf]` line per menu tick (SubProc, both pool entries' state / cursor / frame / latched, the
  two squmenu row counters: the same words the original's poll.log has), `DGF_ITEM_DENCON=<n>` the controller type the item screens see (the original's lane run is type 2: the
  circled A / B pictures; a keyboard shows L2 / R2), `DGF_KEYSCRIPT` knows `s`. A port walk (list boot, S, confirm, items, back, confirm, items):
  `DGF_MENU_STEP=LineSelect:0 DGF_MENU_BGPHOTO=3 DGF_ITEM_DENCON=2 DGF_KEYSCRIPT=40:down,70:enter,200:s,240:enter,340:down,... DGF_SHOT_SWAPS=...` (tools/lane/win_enjoy_scn.sh).

## The end of a leg (2026-10-27, local/research/leg_end_2026-10-27.md)

- `leg_deploy.sh` (own `~/leg_lane` on the RPi5, never `~/stop_lane`), `orig_leg_capture.sh TAG DIAGRAM_LINE=2 DIAGRAM_ROW=6 DIAGRAM_CHIP=0 EXPECT_DIA=36 EXPECT_CHIP=0 ...`
  through `rpi5_orig.sh` (one lock hold; `orig_leg_batch.sh` = two captures under one hold) drive the ORIGINAL through a route-select chip stop by stop to the
  last stop's chain (walk -> endMapFunc -> EndingTask -> MenuTask -> "Get Credit" -> line menu). `orig_leg_end.py` documents the drive (a closed-loop
  stopping program that works for any train: DistStop / Speed only, B8 -> B1 / release / creep; life topped up when the late penalties would end the run;
  a safe row check: a priced diagram is refused with "not enough credits" - free rows with two or more routes: Yamanote 1 2 6 7, Chuo 13 17, Osaka 36,
  Tokaido 44 48 - `route_menu_data.h` column 14 is the price) and the gate modes (DRIVE natural pacing, FAST, EXACT = sync1: the original SIGSEGVs at the map
  hand-over without it). `stop_gate.c` built with `-DLEG_GATE` adds `leg_words.h`; `leg_post.py RUN_DIR` condenses the timeline. `leg_brake_watch.py` is the
  rescue for a run started with the first driver version (it never released the brake lever of the 2nd leg on).
  The driver holds B1 in the cruise when a downhill coast gains speed toward the limit (the first Yamanote run's last leg ended unjudged when the ATC took
  over: `gc 9` = RUNNING | ATC_FORCE is not the end of a leg). A leg of the original costs 6..15 minutes of wall time (about 8 logic frames/s on the lane), a
  3-judged-stop slice (Osaka 36 chip 0) about one hour with its chain. Result of the first complete capture: local/research/leg_end_2026-10-27.md.
- The port: `DGF_END_TRACE=1` prints one `[end]` line per presented frame from the last stop's judged edge to the line menu after the result screen;
  `win_leg.sh NAME dgf_xxx.exe "ENV" "ARGS" [OUT] [TMO]` is `win_scn.sh` with its own task / directory (`legend_run`, `C:\Users\<user>\densha\legend\`).
  A slice from the menu page: `DGF_MENU_STEP=SubChoose:<line>:<row> DGF_MENU_CONFIRM=<row> DGF_MENU_CHIP=<n> DGF_AUTODRIVE=1` (+ `-undead`).
  `DGF_FIXED_DT_MS=100 DGF_FIXED_DT_WALK=17` makes the run independent of the PC's frame rate (a walk / hand-over frame per loop), `DGF_SHOT_SWAPS` shots by swap
  (the swap numbers repeat between runs of the same exe, so one run with a trace and a second with the shots, or a wide range, works).
- `rpi5_tests.sh TAG TEST...` runs built lane tests in the heavy slots.

# Original rand() stream (2026-11-05, docs/ORIGINAL_MENU_NAVIGATION_RE.md section 17)

- `randlog_deploy.sh` builds `rand_log.c` (an LD_PRELOAD logger of the ORIGINAL's `rand` / `random` / `srand`: draw index, value, `_SysCount`, the title / menu words, the call chain through `backtrace()`) into `~/randlog_lane/rand_log.so`.
- `orig_randlog.sh TAG [menus|full]` (through `rpi5_orig.sh`) walks the title -> TOP -> Museum -> Options -> line list -> title -> TOP flow (`full`: also the gallery, a card's photo ring, the model ring, the Movie show, the Options pages, a route-select page) with state-checked keys and no gate;
  outputs `~/submenu_runs/TAG/rand.log` + `flow.log`. `rand_analyze.py rand.log [--all]` lists the call-site runs with each draw's index in glibc's seed-1 sequence (a gap = draws the logger did not see).
- `randlog_keyscript.py FLOW_LOG` prints the `DGF_KEYSCRIPT` that replays the keys of an original run's `flow.log` in the port; with `DGF_RAND_TRACE=1` the port prints one `[rand] idx= val= loop=` line per draw, and
  `rand_compare.py rand.log PORT_CONSOLE` sets them side by side (the rl2 flow of the original, 78 game draws from the first title to the second TOP: every draw of the port has the original's index and value,
  at the original's tick to within 2: the stream is the original's end to end).
- `commem_hash.py [--png DIR] [ENTRY ..]` decodes com_mem pages the way the original uploads them (4444, the coin's palette entry 2 zeroed) and prints the trace's sampled payload hash.

# Pause menu lane (2026-11-05, local/research/pause_menu_port_2026-11-05.md, src/graphics/pause_menu.h)

- Port side: the pause menu is mainMapMode 7 (the Return key in the Run mode; Return = menu key 0x820 resumes from every page, `q` = 0x20 chooses a row,
  Escape = 0x40, arrows). `DGF_PAUSE_DBG=1` prints one `[pause]` line per menu frame (page, cursor, fades, tone, highlight phase), `DGF_GLTRACE_PAUSE=<from>,<to>`
  (with `DGF_GLTRACE_OUT` + `DGF_GLTRACE_VERTS=1`) records only the GL frames of the menu, each after a `pauseLoop N pFunc P menuNo M sel S cur C` line
  (`tools/menus_b/trace_sprites.py --flavour impl` reads the colour of the port's sprite shader at uniform 5). A key script that opens the menu and walks
  the pages: `DGF_KEYSCRIPT=500:enter:2,520:down:2,524:q:2,...` with `DGF_FIXED_DT_MS=100` (6 sim frames per loop; one key edge reaches one sim frame).
- `win_pause.sh NAME EXE "ENV" "ARGS" [OUTDIR] [TMO]` is `win_scn.sh` with its own task / directory (`pz_run`, `C:\Users\<user>\densha\pz\`);
  `win_pause_ut.sh OUTDIR TEST...` is `win_unit_tests.sh` with its own directory (`pzut`).
- The original: `tools/menus_b/orig_pause_capture.sh TAG menus,pause2` (through `rpi5_orig.sh`) = `orig_menus_capture.sh` plus the phase `pause2`: GL-trace
  windows armed around the pause key (the fade-in frame by frame), the cursor move, the save page's yes / no page, the save itself and the resume fade-out.

# Moving frames of the original: the frame gate (2026-11-10, local/research/moving_frame_camera_2026-11-10.md)

The freezes of `orig_route_multi*.sh` (SIGSTOP at a marker metre, scrot, read the live memory) pair the picture with registers 8 .. 10 update steps AHEAD of it on the loaded RPi5 (1 step with the gate's sync1 + drain) (the original
is a logic / AL draw / GL thread pipeline): a 60 km/h freeze is 2.2 .. 2.8 m off (HUD stop distance 437 m against the register 434.8 m). Moving frames are therefore captured with the
frame gate (`stop_gate.c`: a snapshot of the registers at the end of every logic frame, paired with the presented picture of that frame by the swap hook):
- `cam_deploy.sh` builds `~/cam_lane/cam_gate.so` (stop_gate.c + `cam_words.h`: position, speed, _RunMove, _addviewcant statics, the three trainsway oscillators, _ViewCant,
  CameraVec0/1, sky phase, other trains) and `gldt_cam.so` (the per-draw GL tracer with the ring-arm patch).
- `orig_cam_sync.sh TARGETS TAG LINE ROW 1 1 FREEZE` (through `rpi5_orig.sh`, variables exported at the top of a wrapper copy: ORIG_TS=3, NEAR_M=60, and for priced diagram rows
  `CREDITS=2000000 BUY=auto DIA=<global diagram>` - Chuo 13 and Tokaido 44 are priced, Yamanote 01 is not (availability_state 1 does not imply a price: BUY=auto overshot there); the lock is on the DEV host, see `lslocks | grep dgf_rpi5`): within NEAR_M metres of a freeze the plan switches to `sync1 1`, `drain 1`,
  `timeline 1` and arms the GL ring; `rule GEF rundist <m>` (new float threshold rule of the gate) stops the whole process right after the swap of the first frame whose snapshot RunDist
  reaches the metre. The capture record carries `gate.snapshot` (the registers of THAT frame), `gate.lag`, and the GL ring copy ($OUT/gl/fzN/); $OUT/timeline.csv has one row per logic frame.
- `cam_snapshot.py CAPS.jsonl` prints the snapshot as port pins; `impl_match_batch.py CAPS OUT --tag T --sel L:R --by-route --snapshot` places the implementation on them
  (DGF_TELEPORT_ROUTE + DGF_TELEPORT_BACK, speed, DGF_SWAY_PIN, DGF_COMP_PIN = comp_addviewcant, DGF_SKY_ROTY, other trains). `--lane win` with `WIN_RUNNER=win_cam.sh` runs it on the Windows
  PC (private task `cam_run`, directory `cam`; give it your own exe copy).
- `cam_timeline.py RUN` (the per-frame registers around a freeze, |d eye| against _RunMove), `cam_gl_ring.py FZ_DIR` (the camera motion between the frames of a GL ring from the draws' MVPs),
  `cam_mae.py ORIG IMPL...` (the masked frame MAE of the route audits), `shift_field.py --rng 8` (the default `--rng 3` drops the near patches).
- Port knobs (default off): `DGF_COMP_PIN=<rad>` (the roll rocking comp_addviewcant of the compared frame; the fixed-step lanes draw none otherwise), `DGF_VCANT_PIN=<rad>` (_ViewCant),
  `DGF_TELEPORT_BACK=<m>` now also walks a `DGF_TELEPORT_ROUTE` landing back (the freeze then stops ON the registers).
- Departure dwell sway (intro camera audit 2026-11-11, local/research/intro_camera_2026-11-11.md): the "settling eye" of the original's departure intro (ring 3296 .. 3303 of the Yamanote 01 start: 16.5 mm in height, 34 mm along the view axis)
  is osc C of the trainsway block, started at random by startMapFunc case 3 (`set_cantrange`, `getRand(0x80) == 0`). The port has the oscillator (0.06 mm RMS against that ring); the fixed-step lanes draw no sway. `DGF_SWAY_TRIGGER_CNT=<cnt>[,<cnt>...]`
  (default off) fires `set_cantrange` at the given `startMapFunc::cnt` values instead of the draw and draws the sway in the fixed-step lanes; `sway_triggers.py TIMELINE.csv` prints the word for one original run from the gate timeline
  (camera words amp2 / ph2 + the default words sCnt / sMode in one word set). `dgf_intro_sway_test` locks the ring numbers; `DGF_CAMLOG`'s P line carries `swap=` (the GL recorder's frame index).

# Draw-stream diff (2026-11-10, tools/lane/draw_stream_diff.py)

The original issues one `DrawElements` per atlas plane (a few hundred draws a frame); the port issues many small `DrawArrays`. Draw lists therefore cannot be compared
draw by draw. `draw_stream_diff.py ORIG_CAPTURE IMPL_CAPTURE` (two `tools/gldraw_trace.c` captures, section "Original GL recorder" above) reduces every draw to
SCREEN-SPACE TRIANGLES (`dsd_tris.py`: window position and depth after MVP + `uZOffset` + viewport, near-plane clipped; texel UV with the original's
`uTextureMatrix` / `uTextureTrans` / `uUVOffset` applied; effective colour `aColor * uColor` and fade alpha; texture key = unit-0 size plus the mask plane
size of the alpha-tested programs; the draw's state), matches the two triangle sets per texture key by the nearest centroid in (x, y, u, v) and prints:

1. per CLASS (`hud-tex`, `hud-flat`, `sky`, `plane` = opaque atlas, `masked` = alpha-tested EC1A atlas / car atlas, `masked-dead` = a draw whose fade alpha cannot
   pass the alpha test, `prop`, `flat3d`, `+add` = additive): draws, triangles, matched (exact <= 0.02 px / near <= 0.25 px / off), displaced (second pass,
   10x the window; flat 2D rectangles are matched per draw by rectangle and colour), orig-only, impl-only and the VISIBLE pixels each owns in a software id buffer
   (recorded depth state; additive and fully transparent draws own nothing; alpha-tested texels still own their pixel);
2. vertex residuals of the matched triangles; 3. the state fields that differ on matched pairs (blend, depth, cull, filters, wrap, alpha reference, ...) and the
   colour / alpha residuals; 4. the unmatched geometry as screen blobs (`--out DIR` also writes `unmatched_orig.png` / `unmatched_impl.png`) and the unmatched hud draws;
5. the draw order as class runs; 6. with `--orig-png` / `--impl-png`: the screenshot error by the class (and texture key) that owns the pixel;
7. the CAMERA POSE difference (`dsd_pose.py`): the rigid motion of the original's camera-space vertices that best explains the port's window positions, with the residual
   per class after it (a harness offset such as the original creeping on a grade, or a real placement error, shows up as millimetres; the original's own ring of the
   Tokaido 44 start moves 1.5 / 17 / 52 mm after 1 / 3 / 5 frames, so compare against the earliest ring frame: `--ring-pose` lists every ring frame's pose; Osaka 32's ring
   is static, Yamanote 01's intro rocks by +-1 cm), plus the residual by view depth (an error growing as 1 / w);
8. texture content parity (`dsd_tex.py`, needs `<capture>/tex/<token>.bin` of both sides: the original always dumps, the port with `GLDT_TEXDUMP=1`): the original's ETC1 /
   4444 payload decoded against the port's decoded plane, texel by texel; 9. the sky dome phase (`BgRend()::roty`: UV-paired dome triangles, view-azimuth difference
   in BgRend steps; pin the port with `DGF_SKY_ROTY` and repeat); 10. with `--labels FILE`: the port's object labels (below).

- Port side: `tools/lane/impl_gldt_run.sh TAG DEST NAME LINE:ROW [FRAME=150] [ENV ...]` records one standstill start on the lane (frames FRAME-1 .. FRAME+1 with their
  screenshots, `DGF_DRAWLABEL` labels, optional `TEXDUMP=1` payloads). `DGF_DRAWLABEL=<file>` (default off) labels every draw of the scene job: the writer counts its
  draw records and marks section starts (sky, rings, rails, stop marker, signal posts, masts, wire strips, ground fill, headlight, car bodies / lights, taikou trains)
  and every oki object (`oki mi=<model> pl=<plane>`); the file has one block per frame (`F <swap> total <n>` + `<first draw> <label>` lines).
- Original side: `ORIG_TS=4 GLDT_KEEP=8 GLDT_SHOT=1 tools/lane/rpi5_orig.sh orig_route_multi.sh - TAG LINE ROW 1 1` (a wrapper script that exports the knobs and
  bumps the driver's 5 s xdotool timeouts to 30 s: the recorder slows the game; without that the key presses time out and the run dies after the start check, leaving
  the ring of the intro frames, which is still a usable standstill original). The recorder writes `shot_N.ppm` per ring frame with `GLDT_SHOT=1`.
- Test: `python3 tests/draw_stream_diff_test.py` (CMake `dgf_draw_stream_diff_test`): planted differences in synthetic captures must come out as the expected counts. It needs
  numpy + scipy (exit 77 = skipped where scipy is missing: the RPi5 lane's python has numpy only), keeps its captures under the working directory (the lane's `/tmp` is full).
- Pixel A/B without the lane: `win_dsd.sh NAME dgf_xxx.exe "ENV" "ARGS" [OUT]` is `win_scn.sh` with its own task / directory (`dsd_run`, `C:\Users\<user>\densha\dsd\`) for frames on the
  PC (swap 400, `DGF_TAIKOU_RUN=0` for a deterministic frame; the first run of a batch sometimes leaves no frame: run a throwaway name first).
- `dsd_f32_shader.py CAPTURE_DIR FRAME`: float32-versus-float64 evaluation of the port's `uMvp * aPosition` by view depth: the error of the GPU's own float32 evaluation of
  the recorded data. It is NOT the diff's near-range residual (the diff evaluates both captures' recorded floats in float64, so it contains no GPU rounding, and the original
  evaluates the same absolute-coordinate data on its GPU too: its merged world vertices are absolute, up to 2e4, with a uMVPMatrix translation of the same size); the
  residual is the difference of the two captures' input bits, `dsd_bits.py` below (local/research/vertex_precision_2026-11-11.md).
- `dsd_bits.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME`: the bit-level difference of the two captures' world inputs: the 16 entries of the first merged-geometry
  uMVPMatrix as bit patterns and ulp differences, the absolute world vertices paired by position (x / z ulp histograms) and the screen error by view depth of a matrix-only,
  a vertex-only and a combined difference.
- `mk_al_camera_chain_data.py` cuts tests/al_camera_chain_data.h (the bit-exact regression data of src/graphics/al_camera_chain.h) from the frame-synchronous captures.
- Direct draws (2026-11-11, local/research/direct_draws_depth_2026-11-11.md): `dsd_wire_cmp.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME` pairs the overhead-wire strips of two captures
  (the original's direct draws: int16 positions, per-draw uMVPMatrix, alpha < 1) and prints alpha / uMVPMatrix bit identity and the vertex position error; `dsd_wire_merged_cmp.py` does the
  alpha-1 strips the original merges (DrawBind-baked absolute vertices: how many of the original's are reproduced bit for bit); `dsd_wire_lab.cpp` (+ `dsd_direct_dump.py`) is the bit-exactness
  lab that pairs recorded strips with rail records, searches the BaseVector and cuts tests/wall_strip_chain_data.h; `dsd_depth_study.py` is the offline depth study (owner of every pixel under
  GL_LESS / GL_LEQUAL, draw-order variants, depth gap of the pixels that still disagree); `dsd_class_depth.py` the per label / class exact fraction and window-depth difference in 24-bit steps;
  `tools/wall_raw_scan.cpp` (plain g++, `-Isrc`) the corpus scan of every wall model's raw s16 grid (the renderer's `rawValid` contract). Knob: `DGF_WIRE_CHAIN_LEGACY=1` restores the absolute float wire vertices (default off).
- `oki_bits.py OKIDUMP ORIG_DIR FRAME [--names a.tsv] [--before DUMP_OF_DGF_OKI_AMS=0]`: the port's baked oki vertices (`DGF_OKI_DUMP=<file>:<swap>` on the implementation run: `OKI2` chunks with
  the s16 integers, the position law, the model entry id and BaseVector, then the `OKI1` chunk of the object) looked up in the ORIGINAL's merged world vertex set as 32-bit patterns (exact hits) and by the
  nearest vertex within 4 mm (ulp histograms per axis), split by rotation, by model and (with `--names`: `oki_names` of `tools/lane/oki_names.cpp` prints id -> entry name) by name-stem family, before / after
  against a `DGF_OKI_AMS=0` dump. `mk_oki_bake_data.py` cuts tests/oki_bake_data.h from it (the regression data of src/graphics/oki_bake.h). local/research/oki_ams_path_2026-11-11.md.
- Rails / track geometry (2026-11-11, local/research/rail_geometry_2026-11-11.md): `geo_bits.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME LABELS` = per `DGF_DRAWLABEL` class of the port, how many world vertices are bit-identical members
  of the original's merged vertex set (all and in front of the camera), within 4 mm, or have no counterpart, and the reverse table (the original's merged vertices per draw that no port vertex is within 4 mm of);
  `rail_bits.py RAIL.bin ORIG_DIR FRAME` the same for the instances of the track models (`DGF_RAIL_DUMP=<file>[:<swap>]` on the port run: one `RAI1` chunk per queued instance of trRilRendRail / trRilRendRailSub with the inputs
  of the DrawBind bake and the baked vertices); `mk_rail_bake_data.py` cuts tests/rail_bake_data.h (dgf_rail_bake_test); `rail_cull_rule.py` tests "absent in the original <=> fully off screen" per instance;
  `rail_lab.cpp` (build with `g++ -std=c++17 -O1 -w -Isrc -o rail_lab tools/lane/rail_lab.cpp`, reads the shipped Data/) writes every full-run instance a record of a pack could produce (baked through the chain; `RECDUMP=lo:hi`
  prints the records) and `rail_hyp_check.py` finds which of them the original's vertex set / the port's dump contain; `rail_flags_scan.cpp` counts the flag bits 14 / 15 of the records the sub-rail walk reads in every pack;
  `rail_tail_ab.cpp` runs the port's emitters over the cursors of a pack (the instance-set hash per cursor, DGF_SUBRAIL_TAIL15 old / new); `rail_sim.cpp` re-runs the main window + sub spans with a chosen LOD viewpoint and
  dumps RAI1 chunks (rail_bits.py reads them); `rail_ext_ab.cpp` the exterior-view (ViewType 3) comparison of the chain bake against the float formula and of the base-space against the absolute view matrix;
  `rail_ring_sets.py` the original-only rail instances per ring frame (stale nodes only disappear); `dsd_fill_diff.py` the ground-fill census (differing pixels per route mark).
  Knobs: `DGF_RAIL_BAKE=0` (absolute placement), `DGF_SUBRAIL_TAIL15=1` (old sub-rail end flag), `DGF_GROUND_FILL_OFF=1` (no ground-fill cover; `DGF_GROUND_FILL=0` never disabled it).
- Faded oki objects (state alpha < 1: the original's unbaked direct draws, src/graphics/oki_direct.h, local/research/oki_faded_direct_2026-11-11.md): `DGF_OKID_LOG=<file>` on the implementation run writes
  one `OKF` line per frame (VP, camera block, BaseVector as bit patterns) and one `OKD` line per direct object (model, placement, alpha bits, the uMVPMatrix the implementation computed);
  `dsd_okid_cmp.py ORIG_DIR ORIG_FRAME OKID_LOG SWAP [IMPL_DIR IMPL_FRAME]` pairs them with the original's int16-position draws by the 16 bit patterns of the matrix and prints the objects found, the
  uColor.a bit identity and the original draws nothing explains; `mk_oki_direct_data.py OUT.h (ORIG_DIR ORIG_FRAME LOG SWAP)...` cuts tests/oki_direct_data.h (the regression data of
  tests/oki_direct_test.cpp). `DGF_OKI_DIRECT=0` restores the baked path and the eye-distance gate.
- Sky (2026-11-11, local/research/sky_chain_2026-11-11.md): `dsd_sky_cmp.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME` lists the sky draws of two captures (the dome's 48 + 480 index draws and the BG0 / BG1 ring draws of BgRend),
  their uMVPMatrix / uColor bit patterns, state and raw vertex arrays side by side, and solves the dome's euler index N (BgRend: AssignEulerZXY(0, N, 0), N = round(roty * 10430.378)) from each side's matrices (the ring, N = 0xc000,
  fixes the view), printing the azimuth difference in BgRend calls. `mk_sky_chain_data.py SETS_ROOT OUT.h` cuts tests/sky_chain_data.h (the regression data of tests/sky_chain_test.cpp). `DGF_BGROTY_LOG=<file>` (implementation,
  default off) writes one line per BgRend call (call index, game clock secs / timecnt, GameCondition, MainMapMode, scroll rate, roty); `DGF_SKY_CHAIN_LEGACY=1` restores the world-space sky soup; `DGF_DOT_XZY=1` the old
  ALVectorImp::Dot accumulate order.
- Findings of the first audit: local/research/draw_stream_diff_2026-11-10.md; of the vertex-precision audit: local/research/vertex_precision_2026-11-11.md; of the oki data path audit: local/research/oki_ams_path_2026-11-11.md.
- Trains (2026-11-11, local/research/trains_neighbour_2026-11-11.md): `dsd_train_cmp.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME` pairs the car-part draws of the original's other trains (2048-wide atlas, int16
  positions, per-draw uMVPMatrix) with the port's `taikou-train` draws (DGF_DRAWLABEL labels of the implementation run) by index count and the nearest matrix and prints the bit-identical entries and the ulp
  difference. The other trains' PHASE: the original's leg-start frames show the trains at the game time the harness's decide key ended the departure intro (25 / 35 / 56 frames after the port's autonomous
  timeline at Osaka 32 / Yamanote 01 / Chuo 13): `DGF_TAIKOU_AHEAD=<frames>` (default off) runs that many extra train frames at the first frame a train moves; `DGF_TAIKOU_LOG=<file>` is the port's
  other-train timeline (sim frame, clock, slots), `DGF_TKCHAIN_DUMP=<file>` the exact car chain's inputs / node / per-part matrices (bit patterns); `DGF_TRAIN_CHAIN=0` restores the world-space car draw.
- Defaults of the 2026-11-11 landing (local/research/trains_neighbour_2026-11-11.md): the other trains' exact car draw (`DGF_TRAIN_CHAIN=0` opts out) and the faded oki direct draws (`DGF_OKI_DIRECT=0` opts out) are ON; the exact sky draw is OFF
  (`DGF_SKY_CHAIN=1` enables it) and so is the loading-display RendMap skip (`DGF_BGREND_LOADING_SKIP=1`): both move the Osaki gate frame without a demonstrable improvement on it (cloud phase). Osaki frame md5 by configuration on the merged tip: default
  `663bb8d3ad079cd61295751b7f058ad7` (faded oki direct only), `DGF_OKI_DIRECT=0` `6db1f6c30c7704f210c95c6bd6391045` (master), `DGF_SKY_CHAIN=1` `a718ef2bc38bfb009561533289a472ea`, `DGF_SKY_CHAIN=1 DGF_OKI_DIRECT=0` `a3f8592677173efef24a4e7991ad961a`.

# 2D draw-stream diff (2026-11-11, tools/lane/draw_stream_diff_2d.py; local/research/draw_stream_diff_2d_2026-11-11.md)

The 2D side (menus, HUD, pause, result screens) at draw-call level, the counterpart of `draw_stream_diff.py` (3D scene). The original draws one sprite per `DrawArrays` (6 vertices,
`aColor` / `aTexCoord` / `aPosition`, `uColor`, `uMVPMatrix`); the port batches. Both captures (`tools/gldraw_trace.c`, `fr_N.jsonl` + `geo_N.bin` + `shot_N.ppm`) are reduced to RECORDS (one per quad,
two triangles sharing two vertices, else per triangle): window-space corners after MVP and viewport, texel UVs, effective colour (`aColor * uColor`) and alpha, the draw state, texture size / token / upload type.
- `draw_stream_diff_2d.py --orig DIR [--of N] --impl DIR [--if N] [--best [--impl-frames A-B] [--max-orig K]] [--hud-only] [--classes tools/lane/dsd2d_classes_menu.txt] [--md OUT.md]`: records are matched per
  texture size by a minimum-cost assignment (centroid / bounding-box distance, uv, alpha; identical copies pair in draw order), then across textures (same rectangle, colour, alpha) and displaced (up to 12 x tol);
  every pair is measured (vertex residual over the best cyclic / mirrored corner correspondence, uv, colour, alpha, state fields, texture token) and counted exact (<= 0.02 px, <= 0.02 texel, colour / alpha identical to 2e-4,
  same state, same size) / near (<= 0.25 px) / off. Per class: records of both sides, matched / exact / near / off / displaced / cross-key, original-only and port-only with the VISIBLE pixels they own (not covered by a later
  opaque record; black records over the black clear own nothing), draw-order conflicts of overlapping matched records, state fields that differ, texture payload (same upload format) and upload-format differences
  (the original's 4444 sprites against the port's expanded 8888 have other tokens for the same texels), the unmatched records and, with the shots, the image error by the class of the topmost record at the pixel.
  `--best` pairs every frame of the original snapshot with every frame of the port series and reports the best pair (rest states of animated screens: only an animation phase is searched, not a tick).
  `--classes FILE`: class rules (`NAME: python expression over tkey w h x0 y0 x1 y1 alpha add area`); `dsd2d_classes_menu.txt` names the menu classes (photograph backdrop, title rings / word / sub labels, coin, cursor arrows, row plates / labels / icons, footer, pillar boxes, fades).
- `dsd2d_series.py --orig-root DIR/snap --prefix tt_ --impl DIR --base SWAP [--shifts=-4:8]`: TICK-EXACT series: the original's gate stops (below) against the port's consecutive swaps `BASE + n + s` (the best constant shift is searched), one line per stop and the per-class totals.
- `dsd2d_ordscan.py scan|pairs|perm ORIG_DIR OF IMPL_DIR [IF | LO HI]`: draw-order conflicts of matched overlapping records per port frame (`scan`), the conflicting pairs with both draw indices (`pairs`), every inversion of the matched order (`perm`); tells a draw-order bug (conflicts in every frame) from a z-sort phase difference (the navi strip's plates alternate every 60 frames: conflicts flip inside one capture window; local/research/leftovers_2d_2026-11-11.md). Knobs of the 2D leftovers pass (all default on, each with an opt-out): `DGF_SPRITE_CULL_LEGACY=1` (sprite batches inherit the scene's cull state), `DGF_MENU_UNDERLAY_LEGACY=1` (the legacy black underlay is drawn), `DGF_SPRITE_GHOST=0` (the retained unused sprite nodes of the last tick are not drawn: the original's one-tick node ghosts).
- Original side, `tools/lane/orig_gldt_2d.sh TAG MODE [LINE] [ROW]` (through `rpi5_orig.sh`; recorder from `gldt_deploy.sh d2d`): MODE `menus` (title, TOP, four line lists, route select, Museum list / gallery / photo ring, Options list / page), `ingame` (departure, standstill, notch
  P5, pause menu, resume, life 0), `trans` (the title -> TOP ticks with the blocking frame gate, `TT_EVS=0,5,..` stop list; 47 stops took 70 s). Every snapshot is a FROZEN game (SIGSTOP of the own pid, all threads checked) with the ring of the last 10 presented frames
  copied to `snap/<name>/`; the referenced texture payloads are copied to `tex/` (`texcmp`-style comparison with the port's `GLDT_TEXDUMP=1` dumps). A gate stop copies the newest ring frame (the frame the stop's PNG shows). Output `~/gldt2d_runs/TAG/`: fetch, then delete it on the RPi5.
- Port side, `tools/lane/impl_gldt_menu.sh TAG DEST NAME FROM TO "ENV words" ["GAME ARGS"]`: one scripted flow (`DGF_KEYSCRIPT`, `DGF_MENU_STEP`, `-autostart=L:R`) with the recorder; `GLDT_RANGES=a-b,c-d,..` (new recorder knob) records several windows of swaps in one run
  (`KEEP_REMOTE=1 SHOTS=1` keeps / fetches the PPMs). `txm_decode_probe.cpp` decodes a TXM with the port's decoder (plain g++ on the lane) for payload comparisons.
- Test: `python3 tests/draw_stream_diff_2d_test.py` (CMake `dgf_draw_stream_diff_2d_test`; numpy + scipy, exit 77 without); `dgf_menu_bg_upload_test` (the menu photographs against the original's recorded upload tokens; needs the game data).
- Knobs (default-on paths with env opt-outs): `DGF_MENU_BG_NOSWIZZLE=1` (menu_bg0..3 decoded without the T8 palette swizzle of CreateALTexture 0x197a2c), `DGF_TITLE_TINT_128=1` (title BgPic colour as byte / 128 instead of byte x 2 / 255).

# Sequence capture: departure intro, pause, game over, HUD in motion (2026-11-11)

TICK-EXACT draw streams of the ORIGINAL's in-game sequences against the port, paired by the game's own state words (`tools/lane/orig_gldt_seq.sh`, `seq_deploy.sh`, `seq_words.h`, `seq_pair.py`, `seq_ranges.py`, `dsd2d_seq.py`, `impl_seq.sh`).
- `tools/lane/seq_deploy.sh` (no lock): builds on the RPi5 under `~/seq_lane` the frame gate with the default + pause / game-over + `seq_words.h` words (`seq_gate.so`: StationInt panel block, camera block cv0 / cv1 / trainsway oscillators, `sys`), the GL recorder with the ring-arm patch (`gldt_seq.so`, `GLDT_ARM` file, `GLDT_GEOMAX=n`: vertex data only for draws of at most n vertices, i.e. no 3D geometry) and `rand_log.so`.
- `tools/lane/rpi5_orig.sh tools/lane/orig_gldt_seq.sh TAG MODE LINE ROW` (one hold of the original lock, `HOLD_CAP_S` 2100 s): MODE `intro` (title -> TOP -> diagram -> Start Check -> natural pacing to the route-map panel; at the panel the gate switches `sync1 + drain + finish` on at the arming edge (`edgesync`): P1 = a stop at every tick of the panel opening, the decide key (down at ev 62, up at 68: keys are pressed AT stops, so the port replays them in sim frames), the panel closing and the HUD slide-in; the door-close wait (17 s of game clock = 1000 ticks) is shortened by a clock poke (`poke_clock`, SaveStartNowTime - 3 s); P2 = from the door chime: the chime, the departure, the first live frames), `pauseover` (natural intro to the live standstill, then the pause fade-in / out per tick, `life = 0` written while STANDING, the game-over overlay, the Continue prompt Down / Up / q, the first ticks of the retry intro), `motion` (notch P5 in motion). Env: `CREDITS=2000000 BUY=auto DIA=13` for the priced rows (Chuo 13, Tokaido 44), `PAUSE/OVER/MOTION`.
  Per stop: `snap/<tag>/{fr_N.jsonl, geo_N.bin, shot_N.ppm}` (the frame that stop presented), `stops.jsonl` (the gate words of that logic frame), `timeline.csv` (every word, EVERY logic frame from the first plan on), `rand.log` (every libc rand() draw with the `_SysCount` tick).
  The recorder is armed by the gate around the planned stops only (`glarm 1` + a trailing `gl` on the rules: frames ev-1 .. ev+2): the recorder costs about 1 s per frame on the loaded RPi5, a tick about 0.4 .. 4 s with the gate in sync1 mode, so dense windows are short and every sparse stretch runs at natural pacing.
- Gate additions (`stop_gate.c`): plan words `arm now 0 <token>` (ev 0 at the next logic frame), `edgesync 1` (natural pacing until the arming edge, exact ticks from it), `glarm 1`; word set `-DSEQ_WORDS -DPAUSE_WORDS`.
- Port side: `tools/lane/impl_seq.sh TAG DEST NAME LASTSWAP "ENV words"` (`DGF_NO_AUTODECIDE=1` = the original's key-gated route-map panel instead of the autostart's immediate decide, `DGF_START_TRACE=1` = the `[start]` / `[seq]` per-sim-frame lines with `swap=`, `DGF_KEYSCRIPT=F405:enter:6` = key down for SIM FRAME 405 of the sequence (1 = the first intro frame), `DGF_GLARM_F=a-b:step,..` = the recorder armed at those sequence frames; `seq_ranges.py stops.jsonl` writes that list from the original's stops: sequence frame f = original ev + 2 in the intro). `seq_pair.py intro` pairs stops and sim frames by the state words (sMode / sCnt / sWait / sDoor / fade / panel counters / clock): in the intro the two timelines agree tick for tick (hold 59 frames, fade-in 22, panel at f = ev + 2).
- `dsd2d_seq.py --orig-root RUN/snap --impl DIR --map PAIRS.txt [--hud-only]`: one row per tick (records, matched, exact, near, off, orig-only / port-only and their pixels, order conflicts, image MAE) + per-class totals.
- Pause / game over: `seq_pause_pair.py ORIGRUN PORT_CONSOLE [--ignore-cur] [--out pairs.json]` pairs the pause stops (`pi_<ev>` opening, `po_<ev>` resume) with the port's `[pause]` lines (`DGF_PAUSE_DBG=1`) by the whole state tuple, walking both sequences in order; `--kind over` pairs the game-over stops (`go_<n>`, the 19 words of the block 0x6d7400 .. 0x6d74c0) with the `[gmover]` lines (`DGF_GAMEOVER_DBG=1`, the port reaches it with `DGF_FORCE_LIFE0=<live frames>`). The port frame of a paired swap is shown one swap later on the Windows lane: capture `DGF_SHOT_SWAPS` at swap + 1 and `seq_img_cmp.py --shift 1` (a swap that two sim frames share, visible as two `[pause]` / `[gmover]` lines with one swap, cannot show the first of them: expect one outlier tick there). A tick whose tuple the port never has is reported before any picture is compared. The recorder rows of a port run: `DGF_GLARM_F` with ONE continuous window (a sparse list recorded 20 % of the frames on the loaded lane: the GL thread draws a frame after the sim has already toggled the arm file); run `dsd2d_seq.py` only after `impl_seq.sh` has returned (a fetch still extracting gives rows with 0 port records).


# Along-route draw-stream census (2026-11-11, local/research/route_census_2026-11-11.md)

The draw-stream diff over MANY positions of a line, not just the run start: the ORIGINAL recorded with the GL recorder at freezes and standstills along a diagram, the port placed on
the same registers, `draw_stream_diff.py` per position, one census table (`census_diff.py`).
- Original, `orig_route_census.sh` (a wrapper exports the knobs; run it through `rpi5_orig.sh WRAPPER - TAG LINE ROW 1 1 FREEZE_LIST`; keep every hold under 40 minutes: `DEADLINE=2100` is measured from the
  script start): `orig_cam_sync.sh` plus freezes in EVERY leg (FREEZE = cumulative metres from the chip's first departure; the gate rule is leg-relative), a FRAME-GATED standstill ring at every leg start
  (kind `legstart`: sync1 + drain, ring armed, `rule GEF rundist` at the live RunDist stops the process at a frame boundary, `gate.snapshot` like a freeze), `CHIP=<n>` = where the diagram starts
  (route chips of `kDiagramRouteBoundary`: Yamanote 01 chips 0 / 1 / 2 start at Osaki / Ueno / Shinjuku, Chuo 13 chips 0..2, Tokaido 44 chips 0..3, Osaka 32 one), `RING_STOP=1` also rings the platform stop.
  Rows: Yamanote 01 `0 1`, Chuo 13 `1 1` (priced: `CREDITS=2000000 BUY=auto DIA=13`), Osaka 32 `2 2`, Tokaido 44 `3 1` (priced: `DIA=44`), Yamanote 06 (night) `0 6`, Yamanote 02 (rain) `0 2`.
- SKIP MODE (default on, `SKIP=0` off): the original under software GL on the loaded RPi5 runs at about ONE logic frame per second (Yamanote 01: 63 m in 11 minutes), so a 2 km leg is an hour. The recorder knob
  `GLDT_SKIP=<file>` (tools/gldraw_trace.c) swallows every glDrawArrays / glDrawElements while the file exists: the game then runs at about 1.2 x real time (Yamanote 01 leg 1, 2054 m, in 3.5 minutes, the
  whole sequence legstart ring - freeze - platform stop - result screens - leg 2 start ring in 5 minutes). The driver keeps the file while it only drives and switches the real drawing on for the ring.
  EVERY freeze of a leg gets a gate rule `pre<n>` (`PREM` = 6 m before it) installed at the leg start (`pre_rules`): the gate stops the game there whatever the driver is doing (a driver stalled in a slow xdotool
  call missed two freezes of the first hold: the train covers 17 m per second of wall time), the driver turns drawing + ring arming + sync1 on, sets the `fz<n>` rule and resumes; the standstill rings draw for real.
  `FRAC=0.5[,0.8]` adds a freeze at that fraction of EVERY leg (the length is known at the leg start), `MAX_LEGS=n` ends the session after n legs (`STOP_AFTER_LAST=0`), `FRZ_OVR` replaces the freeze list from the wrapper.
- Port, `impl_match_batch.py CAPS OUT --tag T --sel 0:1 --by-route --snapshot --gldt [--extra "DGF_TAIKOU_AHEAD=35"]` (one slot hold for all captures): the patched recorder `~/cam_lane/gldt_cam.so` with `GLDT_ARM`,
  the game creates the arm file 4 swaps before the shot (`DGF_GLDT_ARM_FILE`, default off), `DGF_DRAWLABEL` labels (oki labels carry the archive entry id `id=%08x`); the captures land in OUT/gl/c<idx>/.
- Table: `census_manifest.py OUT.json NAME:LINE:ORIG_RUN:IMPL_RUN ...` -> `census_diff.py run MANIFEST OUTDIR --names names_<line>.tsv` (`oki_names` of tools/lane/oki_names.cpp, one TSV per line archive) ->
  `census_diff.py table OUTDIR --md census.md`. Test: `python3 tests/census_diff_test.py` (CMake `dgf_census_diff_test`). `gldt_result.patch` was regenerated against the current recorder (the old one no longer applied).
- Pixel census (`census_pix.py`, `census_manifest_pix.py`; originals recorded WITHOUT a GL ring, e.g. the route audits' scrots): the error image against the port's frame, attributed to the PORT's label / oki family
  through its id buffer, with a PLACEMENT GATE per row (scene drawn, textured 96 px patches at best shift (0,0), stop distance of the teleport line equal) and the ground-fill cover as a missing-geometry flag.
  The teleported standstills of the old audits are NOT trustworthy without the gate: the port's area-pack stager may not have finished (Osaka 32 leg 2: 217k px of ground fill) and the other trains / signal state
  of a teleport differ from the original's.
- Finding tools (the Yamanote 01 3300 m building): `blob_uv`-style steps are in the research note; `oki_near.cpp` (every area pack's oki records near a world position, with triangle counts) and `oki_mesh.cpp`
  (one archive mesh placed like a record: bounding box, or an ALOD printed as hex) are plain g++ tools (`g++ -std=c++17 -O1 -Wno-narrowing -I src -o X tools/lane/X.cpp`, run on the lane against Data/);
  `tools/platform/oki_dump.cpp` dumps the world triangles of the pack's records around a route position.

# The Continue after a Game Over (2026-11-11, local/research/continue_every_line_2026-11-11.md)

- Original side: `orig_clock_gojn.sh TAG [WALL_CAP_S=2000] [RES=480]` (through `rpi5_orig.sh`; one hold well under 40 minutes) = `orig_clock_goj2.sh` for any line / row / chip. Environment (export it in a wrapper copy:
  `{ echo 'export LINE=1 ROW=1 CHIP=0 DIA=13 CREDITS=2000000 BUY=auto GOJ_DEPS=3 GOJ_LIFE_ONLY_AFTER_M=400'; cat tools/lane/orig_clock_gojn.sh; } > wrapper.sh`): `LINE` / `ROW` / `CHIP` as the menu keys
  (Chuo 13 = `LINE=1 ROW=1`, priced: `DIA=13 CREDITS=2000000 BUY=auto`; Osaka 36 = `LINE=2 ROW=6 CHIP=2`; Yamanote 01 = `LINE=0 ROW=1`), `GOJ_DEPS=N` the departure count at which life 0 is poked (3 = leg 2),
  `GOJ_LIFE_ONLY_AFTER_M` waits for that runDist in the leg (score words move there), `GOJ_JUDGED=1` also writes the judged flag, `LIFE_MIN` / `LIFE_TOP` top the life up when the driver's penalties would end the run
  early (a natural Game Over at the first stop of Chuo 13 broke the first attempt). poll.log has per change: secs / tcnt / tmode / sched / sSave, stn / st24 / st28 (stationStat+8 / +0x24 / +0x28), the score block
  (life, score, w08 chain count, w0c max chain, retr, w14 stop grade), `_RunRoutePos` (rrid / rrd), `_TaikouList` count and the three riltrain slot states. `continue_pollview.py poll.log T0 T1 [fields]` prints the lines of a time window with consecutive equal lines collapsed; `continue_tkview.py` does the same for the port's DGF_TAIKOU_LOG.
  A manual `life = 0` poke into a run of this script makes the driver abort on gc 517 (it kills the game): only the script's own poke (do_goj) is safe.
- Port side: `DGF_FORCE_LIFE0_LEG=<k>[:<n>]` (default off) sets life 0 once, n live frames (default 300) into the leg with stationIndex k (and drops -undead for it); `DGF_FORCE_LIFE0_AT_WIDE=1` waits for the judged flag
  (0xb8 wide-view tag) instead of counting frames. With `-autostart=L:R -undead DGF_AUTODRIVE=1 DGF_GAMEOVER_AUTO=yes DGF_CLOCK_TRACE=1` the console has `[continue] endmode ...` (the registers read at the Yes and the seat row),
  `[continue] seated: ...` (clock, score, life, retries, runDist, distStop of the resumed leg) and the `[clk]` series. `DGF_TAIKOU_LOG=<file>` the other-train timeline.
- Tests: `dgf_continue_retry_test` (retryGs snapshot / setStartScore(1)), `dgf_continue_series_test` (the Chuo 13 series of the original, the event cursors of the seat), `dgf_continue_seat_test` (the station table covers every
  diagram and route; `DGF_CONT_COVER=1` prints the table).

# ALMS block kinds (2026-11-11, local/research/ams_block_kinds_2026-11-11.md)

The .ams decoder reads every block kind of the original's ALAmsMeshBlockV9Imp (CreateWork 0x332fc0): `decodeAmsV10CarMesh` is descriptor-driven (stride words, formats, shifts, the block's own vertex / index counts).
- `tools/ams_block_census.cpp` (plain `g++ -std=c++17 -I src`, run from `Data/` on every non-texture `.aar`): the census of all ALMS blocks by kind (stride 9 / 13 / 15 / 17 with their stream descriptors), the count consistency checks and, with `-v`, one line per block.
- `tools/ams_dropped_placements.cpp DATA_ROOT [-v]`: where the non-13-byte blocks are placed along the six lines (oki records of every OkiPtrTable slot, wall spans, rail token tables), distinct places per model, area packs and slot ranges (slot * 8 + RailStart = the rail tag, x 1.25 m).
- `tools/lane/ams_untex_world.cpp DATA_ROOT [all] > world.txt` (the world vertices of every placed untextured block through the DrawBind bake, `all` = the textured triangles of the same models too) and `ams_untex_lookup.py WORLD.txt CAPTURE_DIR FRAME [LINEDIR ...]` (which of them a recorded frame of the original contains).
- Test: `dgf_ams_block_kinds_test` (all 116,984 blocks; the 13-byte kind bit for bit against a frozen copy of the old decoder; the 120 other blocks decode; the stride-15 meshes against the sun flare decoder).
- Knob: `DGF_OKI_UNTEX=0` drops the untextured blocks again (default on: they are drawn black, the original's recorded draw); `DGF_OKIDRAW=1` prints the model entry id and the untextured triangle count per object.

# Exterior / special views (2026-11-11, local/research/view_chains_2026-11-11.md)

The original's exterior view (ViewType 3, GameViewUpdate 0x1ddaa4) and the special views (setCameraLib 0x1de1c4: 4 = station replay, 5, 6, 8; setRouteposToCamera 0x1de05c) build a TWO-POINT camera
(BaseVector := the camera anchor A, CameraVec0 = R_A * ofsA, CameraVec1 = B + R_B * ofsB - A, WinSetView with the roll) and the AL camera uses the near plane 0.9 for every ViewType > 1 (SetAfterUpdateFunc
0x19e74c); `_CameraScale` is NOT a zoom of the AL camera. `src/graphics/al_camera_chain.h` `twoPointCameraVecs` / `twoPointCameraMvp` port it, `tests/view_chain_test.cpp` locks it.
- `view_chain_check.py CAPTURE_DIR [FRAME]` - the projection (P11, P00 / P11, the near plane from P22) and the camera pose (eye, forward, up) the baked world draws of a capture imply; 0.9 / unit rows = the
  right projection (orig_wheel0 exterior: P11 2.7473864 although `_CameraScale` is 1.2).
- `orig_view_sync.sh` (+ `view_words.h`, `view_deploy.sh`): `orig_cam_sync.sh` with the view word set (BaseVector 0x6e6cac, `_CameraVec` 0x6d55e4, `_CameraRoll` / `_CameraScale`, `_CameraRunRoutepos` 0x6d57b0, `_CameraOfs` 0x6d57e0,
  ViewMacroID ...), the private KEY_S shim (`VIEW_SHIM`, default `~/impl_lane/ext/shim/libdgf_shim.so`) and `EXTKEY=1` (the exterior key once at the first departure, ViewType checked): frame-synchronous moving frames of the
  exterior view. Written and deployed (`~/view_lane`), NOT yet run on the original (the original lane queue was 6 deep): `mkwrap.sh`-style wrapper with `ORIG_TS=3 NEAR_M=60 EXTKEY=1`, then
  `rpi5_orig.sh WRAP TARGETS TAG 0 1 0 1 FREEZE` (Yamanote 01: `1060 vwext1 0 1 0 1 20,250,700,1020`, macros 0 / 1 / 3 (roll ramp) / 5). `mk_view_chain_data.py OUT.h RUNDIR...` cuts tests/view_chain_data.h from its output
  (the test picks the file up when it exists).
- `gldt_result.patch` was refreshed against the current `gldraw_trace.c` (the ring-arm hunk had drifted: `cam_deploy.sh` / `stop_deploy.sh` failed to patch).
- Port knobs: `DGF_VIEW_CHAIN_LEGACY=1` (the float look-at matrix of the exterior / special views), `DGF_EXT_FOV_SCALE=1` (the `_CameraScale` zoom of the exterior view), `DGF_VIEW_CHAIN_DBG=1` (bit patterns of the first special-view
  frames: BaseVector, CameraVec0 / 1, roll, the 16 uMVP entries, compare with a recorded frame).

# Start-frame residual: harness phase versus port error (2026-11-12, local/research/start_frame_residual_2026-11-12.md)

A harness frame of the original (orig_p0.png, the leg-start captures) differs from the port by (a) its HARNESS PHASE: the decide-key frame F (it fixes the cloud phase K = BgRend call count, the navi plate row,
the other trains' age, the badge blink and the clock tick of the departure intro) and the state its key presses left (life, lever), and (b) the port's own errors. Method: reproduce the phase, then measure what is left.
- `orig_tick_match.py REF.png SEQ_RUN [--smode 3 --lo --hi]`: which tick of the original's tick-exact sequence capture (tools/lane/orig_gldt_seq.sh, its stops.jsonl + shots) a harness frame is, from the phase-carrying HUD regions.
- `series_cmp.py REF DIR [--lo --hi --rois a,b]`: per-ROI MAE of every `DIR/sw_NNNNN.ppm` (a `DGF_SHOT_SWAPS` series) against REF and the best swap per ROI (numpy + PIL only: runs on the lane).
- `agree_mask.py ORIG1 ORIG2 PORT`: the port's error restricted to the pixels where two ORIGINAL frames of the same moment agree exactly (no harness phase there); `diff_clusters.py A B`: MAE and clustered error mass; `sky_shift.py A B`: cloud shift in px.
  Test: `tests/agree_mask_test.py` (`dgf_agree_mask_test`, needs scipy: exit 77 on the lane).
- Port knobs (default off): `DGF_NO_AUTODECIDE=1 DGF_KEYSCRIPT=F<n>:enter:6` (the decide key at sequence frame n; the panel accepts it from n = 146), `DGF_HUD_STATE=life=..,brake=..,notch=.. DGF_HUD_STATE_INTRO=1` (the harness state pin
  also inside the departure intro), `DGF_SKY_ROTY_SWEEP=<roty0>:<step>:<n0>` (a cloud-phase sweep inside one run), `DGF_FIXED_DT_FAST=<ms>:<loops>[,<ms>:<from>-<to>...]` (coarse 100 ms steps for the first loops and for stretches
  of a run with `DGF_FIXED_DT_MS=16`: pixel-identical to the pure 16 ms run, measured on Windows; the lead-in is quick, the capture window runs one sim frame per swap; key frames must lie in a 16 ms stretch),
  `navirow=<0..3>` in the HUD state list, `DGF_FS_FIXED8=1` (8-bit fixed-point oki fragment product: NEGATIVE A/B, 0.0074 -> 0.0462).
- Default-on changes with opt-outs: `DGF_BGREND_LOADING_SKIP=0` (the loading display calls RendMap again), `DGF_SKY_CHAIN=0` (world-space sky soup), `DGF_OKI_MASK_SORT=0` (the EC1A masked oki batch in object order instead of far to near like the original's alpha band).
- Second pass (local/research/start_frame_clusters_2026-11-12.md), default-on with opt-outs: `DGF_EVENT_PAIR=0` (the limit-end pairing pass of trEvInitMainEventTable: an unpaired 0x4e is retyped 0x436 and listed nowhere; `DGF_EVENT_DUMP=1` prints the pairing state, the `[hudev]` dump the link id),
  `DGF_TAIKOU_READWAIT=0` (the other trains' __readwait frame: the call that finds the model ready does not move the train), `DGF_SUN_POLY_ORDER=0` (the sun flare veil through the prim path under the ghost sprites instead of over them like the original's draw 200). `DGF_GAME2D_T8_4444=0` (the T8 game2d HUD blobs keep their 8-bit channels instead of the original's RGBA4444 upload; the navi lamp glow ring).
  Audit pins, default off: `DGF_HUD_STATE=...,horn=<sequence frame>` (the harness horn press as inReaction(3) at that [seq] f; Chuo 13 fitted pin 1317, Osaka 32 pin 1119), `DGF_TAIKOU_LATE=<frames>` (extra frames in __readwait; Osaka 32 fitted 27).
  `DGF_GUIDE_DBG=1` prints the guide blink machine per slot per frame; compare with `hud.guide` of an original capture (countdown at +0x30 of the SoA block).
  Replay lab (RPi5, llvmpipe, GLES2 over EGL like the original, the original's own shaders; build with `gcc -O1 -o X X.c -lEGL -lGLESv2 -lX11 -lm`, run under a private Xvfb): `replay_frame_extract.py CAPDIR FRAME TEXDIR OUT.bin` (+ `DRAWSEL=a-b` for a draw range) writes a recorded frame of an original gldt capture as a script, `replay_frame.c` plays it
  and writes the colour buffer (`replay_draw_extract.py` / `replay_draw.c`: one draw with the texture as ETC1 / RGBA8 / RGB8; the sqa capture's sky draw: 131354 of 131994 visible pixels bit-identical to the original's screenshot); `gltie_flat.c` / `gltie_etc1_linear.c` (texture formats and ETC1 sampling), `gltie_etc1_dump.c` + `etc1_cmp.cpp` (llvmpipe's ETC1 decode against `decodeEtc1Block`),
  `flare_probe.cpp` (the sun flare textures as 4444 against the original's upload tokens). `game2d_probe.cpp` (the same for game2d_mem / game2d_vram: finds a gldt texture token among the decoded blobs and says T4 / T8).

# Rail LOD / model cull audit (2026-11-12, local/research/rail_lod_lag_2026-11-12.md)

- Port capture with the rail instances: `impl_match_batch.py CAPS OUT --tag T --sel L:R --by-route --snapshot --gldt --extra "DGF_RAIL_DUMP={RD}/rail.bin:last"` (RPi5; `{RD}` = the capture's remote gl directory, fetched with it) or, on the Windows PC with a private runner,
  `WIN_RUNNER=win_rcl.sh python3 -I impl_match_batch.py CAPS OUT --lane win --exe NAME.exe --sel L:R --by-route --snapshot --extra "DGF_RAIL_DUMP=%RCL_OUT%\\{NAME}_d\\rail.bin:last"` (`win_rcl.sh`: task `rcl_run`, directory `rcl`; the game's 17 ms steps: `DGF_FIXED_DT_MS=17`).
  `DGF_RAIL_DUMP=<file>[:<swap>|:last|:all]` (`:last` rewrites the file every scene pass from swap 150: a frozen shot leaves its own list, `:all` writes `<file>.<swap>`); every chunk carries its BaseVector and a culled flag (flags bit 3).
- `rail_frame_cmp.py IMPL_DIR IDX ORIG_RUN_DIR`: per record and tier, which full-run instances the original and the port have (needs `rail_lab` built on the RPi5: `g++ -std=c++17 -O2 -I src tools/lane/rail_lab.cpp -o ~/rcl_lab/rail_lab`; `rail_hyp_diff.py` is the engine).
- `rail_sim2.cpp DATADIR MAPDIR PACK BV CURSOR SLOT CAMFILE OUT` (plain g++ against Data/): the port's emitters with a given window view matrix (12 floats, x / y / z rows) or camera block (eye, look, rx, ry, rz), cursor and sight slot; `rail_whatif.py` scans view shifts / cursors / slots against an original frame
  (the view comes from the original's own uMVPMatrix: rows x, -y, -z of P^-1 MVP); `rail_spans.cpp` prints the sight run and the sub-rail spans of a position; `rail_cull_state.py RAIL.bin ORIG_DIR FRAME` evaluates `CheckVisibilityState` on a rail dump against the original's vertex set.
- Port knobs: `DGF_MODEL_CULL=0` (the original's per-model frustum test off), `DGF_RAIL_VIEW_LEGACY=1` (the rail LOD matrix rebuilt from eye / center without the roll), `DGF_RAIL_LAG=<n>[,<m>]` (default `1,3`: emissions of the sim states n, m back; `0` = the current state only),
  `DGF_MODEL_CULL_LOG=1` (per-pass counts).

# Menu transition series, tick-exact (2026-11-12, tools/lane/orig_gldt_menuseq.sh; local/research/menu_ticks_2026-11-12.md)

Every menu transition of the ORIGINAL against the port at record level, tick by tick, from scenarios (`mseq_scen.py`) that both sides replay: the original with KEYS PRESSED AT STOPS of the frame gate (exact in ticks), the port with `DGF_KEYSCRIPT`.
- `mseq_deploy.sh` (no lock): `~/mseq_lane` on the RPi5 = the gate with the menu words (`stop_gate.c -DMENU_WORDS`: title manager, MENUGID, SubProc, menuwk block, Museum / viewer words, BgPic slots), the GL recorder with the ring-arm patch (`gldt_seq.so`) and `rand_log.so`.
- `mseq_run.sh TAG SCEN.txt [ENV=V ..]` (through `rpi5_orig.sh`, one hold of the original lock; a hold of 4 000 .. 9 000 ticks took 7 .. 15 min on a quiet RPi5): ONE epoch from the arming edge (`arm tmgr 0x8` = the first title idle tick = ev 0, or `arm tmgr 0x2` = the title manager's state 2, the boot), `sync1 + drain + finish` from the edge on, the recorder armed
  around the planned stops (`GLDT_SKIP_LOG=2`: the draws of every frame are swallowed, the records and the vertex data are logged, a recorded frame costs a fraction of a rasterised one; `SKIP_LOG=0 SHOTS=1` for pictures), keys down / up at stops, `timeline.csv` (every word of every tick), `rand.log`, `keys.jsonl`, `stops.jsonl`, `tex/` (`TEX_ALL=1`: every upload payload).
  Scenario lines: `stops PREFIX FROM TO STEP`, `key EV KEY HOLD`, `poke EV HEXADDR VALUE`, `guard EV WORD VALUE` (the flow derailed if a word differs: reported in run.log). `PORT_DIR=$HOME/zoom_lane/port` for the Tab (zoom) and `s` keys. `mseq_fetch.sh TAG DEST` fetches and deletes the run on the RPi5.
- Port: `mseq_port.sh TAG DEST NAME SCEN [--b0 30] [--key-delta 4] [--lo -3] [--hi 2]` (`TEX=1` also dumps the textures): DGF_KEYSCRIPT swap = B0 + ev + 4 (B0 = the port's first `tm=8` `[ttsw]` swap; the original's key latency is 4 ticks for every key: key down at the stop of ev K, `mnkey` nonzero at the row K + 4), recorder windows `GLDT_RANGES` B0 + ev + [lo, hi], `GLDT_SKIP=<file> GLDT_SKIP_LOG=2`.
- Analysis: `mseq_analyze.py ORIG_RUN PORT_DIR --b0 30 [--prefixes tt,tc]` (per segment: the best constant shift, one row per stop, the per-class totals; `dsd2d_series.py` underneath), `mseq_detail.py ... --shift S --prefixes tt` (every record that is NOT exact grouped into issues with the ticks it occurs at), `mseq_texcmp.py ORIG_RUN PORT_DIR` (texture class decode check: every payload the original uploaded against the port's uploads of the same size: EXACT / NEAR-4444 / DIFF / NONE).
- Scenarios: `a` title idle, title -> TOP (every tick), TOP idle / cursor, TOP -> Yamanote list (every tick), line change Right / Left, list cursor Down / Up, list -> route select; `a2` = a + chip cursor, Enjoy toggle, cancel, route select again, Start Check; `b3` Museum (list, gallery, card cursor, photo ring keys / zoom / exit, model ring, Movie show, movie ring) + Options (list, the four pages, the Default dialog Left / Right / Escape / No / Yes); `d` boot (state 2 ..), Conductor's work list, TOP Escape = back to the title, title restart, title -> TOP again.
- Pitfalls: the RPi5's `/tmp` can be full (compile with `TMPDIR` on the SD card; `rpi5_orig.sh` switches to a private /tmp itself); a stale `Xvfb :97` of a dead hold blocks the next one (`pgrep -x dgf` is empty but the display is taken: report it, do not guess); `GLDT_SKIP_LOG=1` keeps no vertex data (no records can be matched): use 2.
- A/B of the menu fixes on ONE binary: `mseq_port.sh TAG DEST NAME SCEN -- DGF_LIST_MOVE_LEGACY=1 DGF_CREDIT_PARK=0 DGF_LOADPUT_TITLE=0 DGF_FOOTER_ALPHA0=1 DGF_FOOTER_GHOST=0 DGF_TOP_ARROW_SWING=0 DGF_TITLE_PACK_TEX=0 DGF_LINE_PLACARD_LEGACY=1 DGF_LOOT_OVERLAY_PILLARS=1 DGF_COMMEM_T8_8BIT=1 DGF_LINE_CHANGE_DELAY=0 DGF_CLOSE_FREE=0 DGF_ARO_CNT_RESET=1` restores the defaults of this series that have a knob (list cursor move state, parked credit panel, title -> TOP loading blades, footer ticker edge nodes, TOP arrow swing, title pack pages, line placard, route select pillar boxes, com_mem T8 channel width, the one tick wait of a line change, the rows' free at the 20th close call, aro_cnt across lists); the TOP idle step / cursor row fix and the Conductor list's missing edge arrows have none; the same scenario without the words is the "after" run.
## The merged world draws bit for bit, and the render target (2026-11-12, local/research/world_pipeline_2026-11-12.md)

- `wld_cmp.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME`: every triangle of the original's merged plane / masked draws (stride-20 float positions + s16 UV, UV evaluated as its vertex shader does) against
  the port's world draws, keyed by the position and UV bit patterns of the three vertices; prints the exact matches, the port-only triangles and the cyclic order / winding of the matched vertex triples.
  `wld_mvp_cmp.py` does the first world draw's `uMVPMatrix` entries (bit patterns, ulp differences). Both frames of a start match bit for bit (Tokaido 44, Osaka 32, the Osaki matched phase).
- Replay lab (`replay_frame_extract.py` + `replay_frame.c`, GLES 2 over EGL on the RPi5's llvmpipe, the original's own shaders and ETC1 payloads): one aspect of the original's recorded frame changed at a time
  (the environment words are listed in the extractor's docstring: ROT vertex order, VSPATCH / FSPATCH shader text, DEPTHPATCH, BLENDOFF, DRAWARRAYS, TEXRGB, SPLICE geometry of another capture, `RPFBO` / `RPFLIP`
  render target). The replay of the unchanged frame equals the original's screenshot; the render target (FBO instead of the window) is the aspect that moves ~10 k pixels by one level.
  `pipe_tie.c` renders a flat-texel x colour grid through the original's GLES 2 world pipeline and the port's GL 3.3 core one (verbatim shaders) and compares them.
- Port knob: `DGF_DIRECT_WINDOW=0` restores the offscreen FBO + blit (default: the scene is drawn into the window like the original).
- One draw through both pipelines (`dome_tie.c`, blobs from `dome_blob.py` / `plane_blob.py` / `mask_blob.py`, shaders in `dome_tie_shaders/`): the original's sky dome, a merged plane and the masked batch of the Osaki
  start through the original's GLES 2 program and through the port's (GL 3.3 core), window target. Found the `bgmodel` difference (`vColor = uColor` against `vColor = aColor * uColor`: 2 941 of 520 890 pixels) and showed
  the world plane / masked programs identical to the original's (planes 13 / 1 / 5 pixels from GL_LEQUAL against GL_LESS, masked 0 at the same depth function). `wld_fade_cmp.py`: the fade alpha bit-exactness.

# Shim audit (2026-11-13, local/research/shim_audit_2026-11-13.md)

Every "original" capture of the RPi5 lane runs under the desktop port shim `~/dgf-port/port/libdgf_shim.so` (source `~/dgf-port/port/src/input_shim.c`, which other lanes use and which must not be edited
in place), and that shim PATCHES the shipped binary in memory: `PcmCheck` 0x1a8e14 -> `movs r0,#1; bx lr`, and byte 0x200681 `d0 -> e0` (the `beq` of `setNochBrake` 0x200680 -> `b`: the forced N0 / B9 path of
`GameCondition & 0x204` is never taken). The audit adds:
- `~/shimaudit/port/` on the RPi5 (built from a COPY of the shim, `input_shim_audit.c`, sources in `/code/lane_wt/shimaudit/src/`): the same `libdgf_shim.so` interface, but both patches are opt-in:
  `SHIMA_PCM=1` (PcmCheck stub), `SHIMA_NOCH=1` (setNochBrake patch); neither set = the shipped code. `SHIMA_MENUHOOK=0` skips the getMenuKey adapter, `SHIMA_MENUPRINT=1` restores its per-call stderr line.
  `[input-shim-audit] bytes: ...` in game.log proves which code ran. Use it through the scripts' `PORT_DIR` variable: `export PORT_DIR=$HOME/shimaudit/port` (every `orig_*.sh` honours it; `SHIM=` / `STUBS=` follow).
- `shimaudit_words.h` (PCM / lecture words: `bgmend` `pcmflag` `pcmlist` `lastpcm` `gaptime` `pcmse` `seend` `lectst` `lectcnt` `lectpcm` `lectpfrm` `lectman` `airbp`): deploy the gate lane with
  `EXTRA_WORDS=tools/lane/evs_extra_words.h,tools/lane/shimaudit_words.h tools/lane/nat_deploy.sh shimaudit/lane`, run with `NAT_LANE=$HOME/shimaudit/lane`.
- `shimaudit_nat_census.sh`: `orig_nat_census.sh` + `LIFE0_AT_M=<marker metres>` (write life 0 once the live train passes that position: a MOVING game over; `LIFE0_HOLD=<s>` of rows afterwards, use `KEEPLIFE=0`).
- `shimaudit_cmp.py TIMELINE.csv`: segments (gc, mmm, sMode) with ticks per wall second, every window with `gc & 0x204` and the lever tuples in it, the PCM word changes.
- `nat_lever_table.py --raw`: the lever table made from the CONTROLLER words (`nochr` / `brker`) instead of the registers: the input of the port's REAL lever gate when the original was unpatched.
- `win_shimaudit.sh`: `win_evs.sh` with its own Windows task `shimaudit_run` / directory `shimaudit`.

Port modes of `setNochBrakeGate` (game_loop.h, `levergate::mode()`):
- REAL (default since 2026-11-13): `GameCondition & 0x204` forces Notch 0 / Brake 9 / Dnoch 0 / Dbrake 9, standing train included. This is the shipped game's code and what the UNPATCHED original does.
- COMPAT (`DGF_SHIM_COMPAT=1`, older name `DGF_SHIM_NOFORCE=1`; ON by default while `DGF_LEVER_REPLAY` is set unless `=0`): no forced path = the production shim's PATCHED original that every census hold, orig_p0 and the
  overlay / game-over captures before 2026-11-13 were taken under. Use it (it is the default for replays) whenever a port run is compared with those captures; replays of an UNPATCHED hold (`shimaudit_*` runs) use
  `DGF_SHIM_COMPAT=0` and a `nat_lever_table.py --raw` table.
- LEGACY (`DGF_EB_LEVER=0`): the pre-audit default (game over forces for a moving train only, the ATS bit never).
- The landing gate (`gate.sh`) and `rpi5_ab.sh` run the port in REAL mode: the gate frames (Osaki swap 150 / matched phase, title, LineSelect) have the same md5 in REAL and COMPAT because they lie outside every forced window (gate `shimag1`, 2026-11-13).

# Menu leftovers 2 (2026-11-14, local/research/menu_leftovers2_2026-11-14.md)

- **Every port run needs its own save directory.** The game saves to `$XDG_DATA_HOME/.local/share/densha_de_go` (asset_pipeline.h `resolveSavePath`), by default `/home/<user>/.local/share/densha_de_go` on the RPi5 = ONE directory for the runs of
  every agent: the options (Display page values, volumes) and the card (credits, unlocked diagrams) written by an earlier run are loaded by the next (a b2 run after a w run showed the Display page's chip at another value). `mseq_port.sh` now
  passes `XDG_DATA_HOME=$HOME/impl_lane/TAG/xdg_NAME` (a fresh directory per run = the original's fresh card); `MSEQ_KEEP_SAVE=1` keeps the shared one. Holds before 2026-11-14 ran on the shared one.
- `mseq_scen.py`: `Scen.key(..., opt=True)` marks the cursor keys that an Options PAGE reads (optpage::mmenuMain through setOptionPageKey: the same latency as Return / Escape, so no extra loop); the Default dialog's cursor keys and the lists' keep
  the extra loop. Scenario `cr` (original hold of the priced rows: trainbuyq_choice / trainbuy_choice, `poke` of the credits word playerdata 0x6e3d88).
- Port knobs for the b3 hold: `DGF_MOVIE_PLAYER_FRAMES=10` (the ticks of the film's player: the lane's CedarX stub completes after ~70 ms of wall time, 10 ticks at the gate's pace).
- Analysis helpers used in this round are in the note (arrows.py / cls.py / tab.py live in /code/lane_wt/mopt, not in git).
# Scene leftovers round 2 (2026-11-14, local/research/scene_leftovers2_2026-11-14.md)

- `pxstack.py CAPDIR FRAME X Y [X Y ...] [--leq]` - every triangle of every draw of a GL capture that covers the centre of a pixel (recorded cull state applied), in draw order, with float32 depth, the perspective-correct texel x vertex colour, fade alpha, blend / depth state and a one-pixel replay of GL_LESS / GL_LEQUAL. (`px_tris.py` lists the same set without colours.)
- `direct_perm.py ORIGDIR ORIGFRAME IMPLDIR IMPLFRAME [--list]` - the original's per-object (direct) draws matched with the implementation's by the set of raw vertex positions, and the inverted pairs of the implementation's order against the original's (the original's alpha-band draws are in OkiPtrTable slot-descending order).
- `ring_phase.py ORIGDIR F0 F1 IMPLDIR IMPLFRAME` - which original ring frame has the implementation frame's camera phase (translation column of the matched direct draws' uMVPMatrix).
- `work_order.py KEYLOG SWAP [CAPDIR FRAME]` - the emission order of the held oki runs (works, rail runs `rail` / `subrail`) of one swap from a `DGF_OKI_KEYLOG` file.
- `nat_ab.py MANIFEST.json DEF_DIR LEQ_DIR` - the GL_LESS risk check of a natural-drive replay: the pixels where the default and the `DGF_GL_DEPTH_LEQUAL=1` frames differ and which is closer to the original's ring shot.
- Game knobs (default on, each restores the previous order with =0): `DGF_OKI_RAIL_WORK` (the rail planes are held and merged into the plane works of `OkiBatchOrder`), `DGF_OKI_RAIL_SPLIT` (the sub-rails are the second rail segment of a work), `DGF_OKI_DIRECT_ORDER` (faded oki objects' direct draws in slot-descending / record order, one draw per mesh block in block order), `DGF_OKI_WIRE_ORDER` (the alpha-1 wire strips before the direct draws, the faded strips after them, then the flares). `DGF_OKI_ORDER_LEGACY=1` turns all of them off.

## Sequence lane additions of 2026-11-14 (hl3, `local/research/hud_leftovers2_2026-11-14.md`)
- `seq_deploy.sh LANE` with `EXTRA_SEQ_WORDS=tools/lane/hl3_words.h` appends words to the sequence gate: the ATS signal records `sg<k>_ty / a8 / ac / a10 / ch / ev` of atsSig 0x6d26e0 (k = 0..9), the ATS block (`sigchk` `atstop` ..) and the other trains' slots (`t1_*`, `t2_*`).
  `~/seq_lane_hl3` on the RPi5 is built that way. `sig_rows`-style reading: every timeline column of the hold (`timeline.csv`) carries them; the Osaka C05 hold `hl3c05` (unpatched audit shim: `PORT_DIR=$HOME/shimaudit/port`).
- `orig_gldt_seq.sh` waits (up to 90 s) for the `dgf` process instead of a fixed `sleep 3` (a loaded Pi lost a hold to an empty pid), `RETRY_PANEL=1` (after the Continue's retry stops: Return at the retry's route-map panel, stops `rt_<n>` from the HUD slide-in at
  mapstart_DoorClose; `RT_RANGES`), `MODE pauseback` (live standstill -> pause -> Down to the row 2 -> decide -> yes -> the recorded stretch `pb_<n>` through the restart: `PB_RANGES`; keys are gated presses at stops, never held keys).
- Port diagnostics (default off): `DGF_TAP_TRACE=1` (every rail-tap variant draw with the distance base), `DGF_MODE_TRACE=1` (`[mmm]` per sim frame), `DGF_ATS_REC_TRACE=1` (`[atsrec]` the ATS records per frame, `[navisig]` the navi strip's signals and their aspects).
- `draw_stream_diff_2d.py` compares the dither / polygon-offset enables and a non-zero z-offset uniform as state too (test `dgf_draw_stream_diff_2d_test`, case L).

## Sprite rot matrix, sun / sky labs, coverage re-run (2026-11-14, `local/research/coverage_sweep_2026-11-14.md`)
- `mk_sprite_rot_data.py OUT.h CAPDIR...` (env `MAX_PER_ROT`) cuts `tests/sprite_rot_matrix_data.h` (`dgf_sprite_rot_matrix_test`: `src/render/sprite_rot_matrix.h`, the original's object-local quad + own uMVPMatrix of a rotated scale-1 sprite, 128 recorded matrices bit-exact; knob `DGF_SPRITE_ROT_MATRIX=0` opts out).
- The labs of the sky / sun questions are scratch scripts (`/code/lane_wt/cvr/sunlab/`: `sunlab_extract.py` = `replay_frame_extract.py` + `PORTGEO=capdir:frame` (the original's draws with the port's vertex positions, uv and matrix of the same ordinal draws) + `PORTRGB` (the port's own ETC1 decode as an RGB8 upload),
  `etc1scan.cpp` (the ALIG / EC1A images of an archive: fast64 tokens of the ETC1 streams against a capture's upload tokens, block statistics, `DUMPDIR` payload dumps), `run_replay.sh` (compile and play blobs under a private Xvfb :188)); not in git.
- Game knobs of that note: `DGF_SPRITE_ROT_MATRIX` (default on for the Playing screen's rotated scale-1 sprites; `=menu` adds the menu screens, `=0` off), `DGF_SUN_DIRECT` (default on: the sun / moon flare objects as direct draws of the raw s16 positions with VP * A * L, `src/graphics/sun_flare_chain.h`, `dgf_sun_flare_chain_test`; `=0` restores the world-space bake),
  `DGF_TRAINLIGHT_DIRECT` (default on: the cab headlight patch as the same kind of direct draw, `=0` restores the world-space bake; the Chuo 23 night replays: 107 907 -> 50 405 differing pixels, the placement formed on base-relative samples as DispTrainLight does), `DGF_SPRITE_QUAD_ORIG=1` (A/B, default off: native sprites in the original's vertex order TL TR BR | BR BL TL). The coverage re-run of the merged tip used `impl_nat.sh` with the plans of the original holds (`/code/lane_wt/cov/orig/<hold>/plan`) twice per hold on one binary (default and `DGF_GL_DEPTH_LEQUAL=1`), `nat_manifest.py` + `census_diff.py run / table` + `cov_table.py` and `nat_ab.py`.

# Menu credit flow (2026-11-14, local/research/menu_credit_flow_2026-11-14.md)

- `mseq_scen.py` scenario `cr` (hold of the priced rows: trainbuyq_choice / trainbuy_choice / the route-select page / the Enjoy item screens) now has a port counterpart: the `poke` of the credits word becomes `DGF_CREDITS_AT=<loop>:<credits>` (default-off game knob, loop = the DGF_KEYSCRIPT counter), printed as the third line of `mseq_scen.py port cr` and passed by `mseq_port.sh`; `mseq_port.sh` adds `DGF_ITEM_DENCON=2` for the holds `cr` / `en` (the original's item screens were captured with the lane's controller type 2: the circled A / B pictures). Run the priced rows WITHOUT `-unlockall`: `MSEQ_GAME_ARGS="-debugdata" tools/lane/mseq_port.sh TAG DEST pcr cr`; the fresh card (a new `XDG_DATA_HOME` per run) has 0 credits and Yamanote 03 at availability 2.
- `gldt_deploy.sh TAG` must have run once for a new lane TAG (the port run records nothing without `~/impl_lane/TAG/gldt.so`: the frames directory stays empty, 8 minutes lost).
- Scenario `k` (original hold mcrdk, 279 stops, 32 s): TOP row 1 = the Conductor's list, Return on row 0 = a PRICE row on a fresh card (MenuTask case 0xf: SubProc 3 trainbuyq_choice, the not-enough-credits message), Escape on it (the cancel key jumps to the item and decides: outCredit, MMenu_Open) = the list again, Escape = the TOP. Port: `MSEQ_GAME_ARGS=-debugdata tools/lane/mseq_port.sh TAG DEST pk k`.
- Draw-level comparison of 3D models: `seqsum3d.py ORIG_SNAP PORT_DIR B0 SHIFT PREFIXES` / `seqdiff3d.py` (the sequence of (index count, depth func, blend dst) of the depth-tested draws of every stop; records counted by `mseq_detail.py` without `--hud-only` count every triangle pair of a DrawElements draw, which is not comparable with the port's DrawArrays); `mseq_timeline.py TIMELINE EV_FROM EV_TO COL...` prints the changing words of the original hold's timeline.csv per tick.
- Game knobs, opt-in: `DGF_LOOT_CULL=1` (the mesh-sphere frustum test on the route-select page train / museum ring: NOT the original's rule, see the note), `DGF_LOOT_CULL_DBG=1`, `DGF_RECORD_GHOST=1` (the record copy of graphics/record_ghost.h, a third copy next to the retained-node ghost). Default on, each restores the previous behaviour: `DGF_BUY_FLOW_LEGACY=1` (the instant purchase on the list), `DGF_BUY_BACK_TITLE_LEGACY=1`, `DGF_BUY_BACK_IDLE=1` (the reopened line list's arrow swing is advanced in the tick of the dialog's return too), `DGF_DIALOG_CANCEL_LEGACY=1` (the circle menus' cancel key acts in the tick of the key, not one tick after the decide key's), `DGF_LOOT_DECODE_ASYNC=1` (no decode wait in fixed-step lane runs), `DGF_TITLE_REPLAY_GHOST=1` (the record copy of the title label replay).
