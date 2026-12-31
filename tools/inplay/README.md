# In-play matched capture: original (RPi5) vs implementation (EC2)

Goal: the same in-play frame from the ORIGINAL game and from the IMPLEMENTATION at
1280x720, for pixel comparison. Route: Yamanote diagram 01 (普通 E231系 内回り 大崎-大崎),
the first non-tutorial diagram (row 00 is the 入門ダイヤ tutorial). Both sides stand still
at the same run progress.

## Status (2026-10-17): no matched pair yet

- **Original:** the run sequence works (title, menus, diagram 01, route select,
  start check, departure, in-play GC 1, driving). But the capture cannot start: on the
  RPi5, `/tmp` is a 2 GB tmpfs at 100% (4 KB free, other sessions' dumps). The private
  Xvfb `:97` cannot write its XKB keymap there and exits at startup. `:0` is 1024x768, so
  a 1280x720 window cannot be captured there. `run_orig_inplay.sh` exits with code 4
  before starting the game. Fix: free space in `/tmp` on the RPi5 (do not delete other
  sessions' files without asking), then rerun.
- **Implementation:** the run and the PPM capture work (`run_impl_inplay.sh 0 0 p0`). But
  the train does not start where the original does. For `-autostart=0:1` the route
  binding starts at chain 4012 (the impl's chain table labels it NISHI-NIPPORI), and the
  HUD names the next stop TABATA 743 m away. The original is at Osaki, with Shinagawa
  2054 m away. The cause (route binding vs stop keys for this diagram) is not isolated.
- **Teleport:** `DGF_TELEPORT` for a mid-route position is skipped silently for this
  diagram (no `[teleport]` line; runDist stays 0). The teleport computes
  `progress = chain - runStartAbs`, and `runStartAbs` comes from the authored schedule
  table, not from the chain table used by the route binding.

The results and the readouts are in `local/research/captures/2026-10-17_inplay/`
(`impl_p0.png` is a real impl frame at its own start, NOT the original's position;
`state_p0.txt` has every readout and failure).

## Update (2026-10-17, coordinator review)

- **Cleanup:** the RPi5 `/tmp` tmpfs was emptied of large dumps and logs (25% used now).
  The reference install (`$HOME/dgf_orig_run`, `$HOME/dgf-port`) and the
  other session's Xvfb `:99` were left alone.
- **Position of the implementation:** the impl's train physically stands at NISHI-NIPPORI.
  The authored Yamanote-B schedule puts NISHI-NIPPORI at 16415.5 and TABATA at 17159.3,
  so the HUD's 743.8 m is exact. Osaki is 1197.2 in the same frame, so the original's
  Nishi-Nippori progress would be 15218.3 m.
- **Code, why the start is wrong:** `loadLineAssets(0)` seeds the route binding at boot
  (src/main.cpp ~6429-6462) from the menu's default cursor. The `-autostart=LINE:ROW` block
  (~7578) sets the cursors and calls `startDiagramRun` but never re-seeds the binding.
  `-autostart=0:1` already selects the matching cursor: line 0 is Yamanote and
  `diagramForCursor(0,1)` is YAMANOTE 01 (start Osaki, key 23). So the line index is not the
  problem.
- **Teleport:** `progress = chain - runStartAbs`, where `runStartAbs` is the authored
  schedule position (stationSchedPos), while the position is `routePositionAtChainMeters`
  (chain space). The two frames differ for this diagram, so a mid-route teleport is not
  reliable.
- **Original progress cells are NOT speed and progress.** Writing 0x6D2E70 = 1.0,
  0x6D2E74 = 0.0, 0x6D2E78 = 15218.3 at standstill segfaulted the original. Before the
  write the cells held 7.1e-44, 1.7e-37 and 0.0, which are not float speed and progress.
  Those addresses belong to the implementation's arena (the pin cells in the
  DGF_PIN_MEM block of src/main.cpp), not to the original. The original's runDist (0x6f0454) is
  overwritten by the game, so the original cannot be placed at Nishi-Nippori except by
  driving about 15.2 km (hours at the current simulation rate).

## Files

| File | Runs on | Purpose |
|---|---|---|
| `run_orig_inplay.sh` | RPi5 (over ssh) | Starts the original on a private 1280x720 Xvfb, starts diagram 01, departs, drives to PROGRESS_M and brakes to a standstill, captures a PNG and writes the state log |
| `run_impl_inplay.sh` | EC2 (over ssh) | Starts the implementation under qemu-arm and captures a 1280x720 PPM at standstill, with the state log |

Nothing is compiled or installed on either host. The scripts only run the existing
binaries, data and drivers, and stop only the processes they started (by PID).

## Usage

Arguments are the same for both: `PROGRESS_M SPEED_MPS TAG`.

```sh
# 1. original (RPi5): output in $HOME/inplay_runs/<TAG>/
ssh <user>@<lan-host-1> 'bash -s -- 0 0 p0' < tools/inplay/run_orig_inplay.sh
scp <user>@<lan-host-1>:$HOME/inplay_runs/p0/orig_p0.png <dest>/

# 2. implementation (EC2): output in /home/admin/inplay_runs/<TAG>/
ssh admin@ec2-arm 'bash -s -- 0 0 p0' < tools/inplay/run_impl_inplay.sh
scp admin@ec2-arm:/home/admin/inplay_runs/p0/impl_p0.ppm <dest>/
python3 -I -c "from PIL import Image; Image.open('impl_p0.ppm').save('impl_p0.png')"

# 3. metrics (only with both frames)
python3 -I tools/ab_frame_metrics.py orig_p0.png impl_p0.png <prefix>
```

- `PROGRESS_M` is the run progress in metres from the Osaki departure. `0` is the
  departure platform (no teleport, no drive). For `PROGRESS_M > 0` the original drives to
  that point and brakes to a standstill; the implementation uses `DGF_TELEPORT`, which
  is currently skipped for this diagram (see Status).
- `SPEED_MPS` must be `0` on both sides; the scripts reject anything else. Only a
  standstill can be placed on the implementation side (the telemetry arena cannot be
  mapped under qemu, so DGF_PIN_MEM cannot set speed; see below).
- For `PROGRESS_M=0` the implementation captures at swap `FRAME` (default 200, env
  `FRAME=`); the state reaches Run with speed 0 by itself by about frame 120.

## Known limits (verified)

- **No speed injection on the implementation.** `telemetry arena: cannot map
  0x200000..0x710000 or 0x40000000..0x40510000 (File exists)` under qemu-arm: the guest's
  libraries occupy 0x40000000. DGF_PIN_MEM therefore has nothing to read.
- **The original's run progress cannot be pinned.** Writing 0x6f0454 (runDist) is
  overwritten by the game on the next frame (wrote 1000.0, read back 18.85, distStop
  unchanged). Speed (0x6d2470) does hold. The original must be driven to the point.
- **1897 m is not a stop.** Earlier commits used 1897 m as the "Shinagawa stop". That is
  the HUD's distance to the next stop at one moment (停車 品川 1897m). From Osaki,
  Shinagawa is 2054 m away (distStop at departure).
- **Original runs slowly.** The original renders on llvmpipe on the RPi5 (CPU-bound, about
  327% CPU) and its simulation advances per frame. The probe drive reached 610.6 m in about
  5.7 minutes of wall time (roughly 1.3 m/s of progress).
- **GC values are not run states by themselves.** The original stays in-play at GC 517
  (an in-play overlay with a clock icon). Do not stop on any GC other than 0/260/262
  without looking.
- **Controller readouts differ.** The original reports brake 0 after EB. The
  implementation's brake and notch are logged, not forced equal.
