// native_globals.h — Port manifest: named data objects of the original binary
// mapped to their clean-room state homes. Each entry carries the original
// address + symbol name (coverage anchors) and the doc-derived semantic;
// the port implements the equivalent state in the listed home. Tables whose
// storage is all-zero at rest are runtime-initialized in the original; their
// ports re-derive the values at runtime.
// Spec: FEASIBILITY_REIMPLEMENTATION.md, BLOCK_* docs (per-entry citation).
// This file is NEW documentation written against the RE notes, not decompiled C.
#pragma once

// Runtime state and tables below are grouped by subsystem. All addresses are
// the original ELF data VAs (0x400000-0x700000 range).

// 0x4cee48 _FileList — [BLOCK_K_SOUND.md] pTime` (ushort, bit 15 = end marker), `_PcmPlaySE`, `_PcmPlaySE_Channel` - `_LastPcmCode` (ushort, init `0xffff`), `se_endflag`, `playlistSeVol`, `PcmVoice` - `_FileList` (`0x4cee4
//   -> src/assets/asset_pipeline.h (file manifest / DAT directory)
// 0x5bfd38 _ZZL16DispTeisokuSpeediiiiiiE3rsp — [BLOCK_F_SCORE.md] recent speed, projecting an *expected arrival time* and comparing it against a stored `TargetTime` from `ttdtbl`; `TT_Flg==1` is a **speed-based** challenge — `DispTeisokuSpeed` re
//   -> src/gamelogic/game_loop.h (speed-display state)
// 0x5bfd98 _ZL6TTmode — [BLOCK_F_SCORE.md] iled with "too many branches", the same recovery technique already used for `controlSectionEvent`'s `secFlg` table): `procTeitsuTeisoku` (`0x1dafb4`) gates on `TTmode` (`0x5bfd98`,
//   -> src/gamelogic/scoring.h (time-trial mode flag)
// 0x5c0018 _ZL8engSeTbl — [BLOCK_K_SOUND.md] 63e`, well within `controlEngineSe`'s `0x1e162c`-based range), confirming the "presumably polls" hypothesis exactly — `controlEngineSe` only walks its `engSeTbl` speed/pitch lookup
//   -> src/sound/sound.h (engine SE table)
// 0x5c8a00 _ZL8lightdef — [BLOCK_J_RENDERING.md] (J3). Live memory read confirmed its value: **`128.0`**. The underlying light *direction and color* data (`lightinfo`, populated once via `memcpy(&lightinfo, &lightdef, 0x84)` in `
//   -> src/render/renderer.h (light direction/color)
// 0x605528 _ZL8cameraNo — [BLOCK_J_RENDERING.md] teral `8` argument: `playDemo` passes `3`, `mapViewer3` passes `0`, `initMapMainAfter` passes `3` then (a second call site) a *dynamic* value read from global `cameraNo` (`0x605528
//   -> src/render/renderer.h (camera index)
// 0x6167f4 _ZL8procfunc — [CONTEXT_DUMP.md] ocman` (cur id) @ **0x6f0408**; next-proc @ **0x6f040c** (`setNextProc(i)` writes it; dispatch switches at frame boundary running endFn then next mainFn). - `procfunc` table @ **0x
//   -> src/gamelogic/menu_flow.h (process-function dispatch table)
// 0x616918 menu_entrytable — [BLOCK_C_MENU.md] puted 12, off by one" discrepancy noted further below; the real boundary is `param_1 < 0x2b` (43), giving 30-42 inclusive (13 values), not 30-41 (12). See the `menu_entrytable` sec
//   -> src/gamelogic/menu.h (menu entry table)
// 0x61e880 _ZL14FragShaderData — [NO-DOC] EXCLUDED family: semantics not yet traced
//   -> excluded (ALLZ codec payload)
// 0x61eca0 _ZL14VertShaderData — [NO-DOC] EXCLUDED family: semantics not yet traced
//   -> excluded (ALLZ codec payload)
// 0x61f460 _ZL13UseShaderData — [NO-DOC] EXCLUDED family: semantics not yet traced
//   -> excluded (ALLZ codec payload)
// 0x6c8744 _PSWFd — [BLOCK_A_PLATFORM.md] (`0x198938`, `ALTask*, uint`) — distinct from the fiber-level `ALMain`/`MainFiberFunc` in A6 — is boot-time initialization only: opens a *third* input device (`_PSWFd = open("/dev/
//   -> src/save/save.h (PSW save handle)
// 0x6c8748 UndeadFlag — [ROUTE_PLAYTEST_JOURNAL2.md] aning | |---|---|---| | 0 | 0x001 | Running/active | | 1 | 0x002 | Pause | | 2 | 0x004 | Stopped at station | | 4 | 0x010 | Lecture mode active | | 6 | 0x040 | UndeadFlag (set by t
//   -> src/gamelogic/game_loop.h (undead/no-death flag)
// 0x6c874c MenuLoopFlag — [BLOCK_A_PLATFORM.md] sh-prefixed command-line flags into globals that gate behavior seen throughout this whole doc set (e.g. `MainTask`'s `UndeadFlag`/`DebugData`/ `JoinDebugFlag`/`MenuLoopFlag` checks
//   -> src/gamelogic/menu.h (menu loop flag)
// 0x6cd2a0 _ZL14moviecancel_ok — [BLOCK_G_PROGRESSION.md]  0;`) with **zero callers anywhere in the binary** — an orphaned, unrelated entry point, not part of this live pipeline; **`setMovieCancel(int)`** just sets a `moviecancel_ok` flag
//   -> src/gamelogic/menu.h (movie-cancel permission)
// 0x6cf448 _ZL3mem — [BLOCK_A_PLATFORM.md] d(); // memory-card init -- decompiled, follow-up // session: trivial, just memset(&mem, 0, 0x54) // (84 bytes) through a PLT-resolved memset stub. // Closes ps_main's own callee l
//   -> src/assets/asset_pipeline.h (allocator state)
// 0x6cf4b8 _ZZ10writeMCardPcS_iE5fname — [BLOCK_A_PLATFORM.md]  Sony PS2 SDK type, from the binary's own retained debug info, not a guess). The `fno==0` call allocates exactly `0x3c4` (964) bytes and writes it via `writeMCard(mcfn, buff, 0x3c4
//   -> src/save/save.h (save-path buffer)
// 0x6cf4bc _ZZ10writeMCardPcS_iE4buff — [BLOCK_A_PLATFORM.md]  Sony PS2 SDK type, from the binary's own retained debug info, not a guess). The `fno==0` call allocates exactly `0x3c4` (964) bytes and writes it via `writeMCard(mcfn, buff, 0x3c4
//   -> src/save/save.h (save I/O buffer)
// 0x6cf4c0 _ZZ10writeMCardPcS_iE4size — [BLOCK_A_PLATFORM.md]  Sony PS2 SDK type, from the binary's own retained debug info, not a guess). The `fno==0` call allocates exactly `0x3c4` (964) bytes and writes it via `writeMCard(mcfn, buff, 0x3c4
//   -> src/save/save.h (save size)
// 0x6cf62c _ZL6spBuff — [BLOCK_J_RENDERING.md] yte (`0x78`) stride**, independently cross-confirmed by `sortSprite`'s own per-record pointer walk (steps by `0x1e` 4-byte units = `0x78` bytes) over the same `spBuff` pool. `entry
//   -> src/render/draw_packet.h (sprite buffer)
// 0x6cf64c _ZL3bri — [BLOCK_J_RENDERING.md] gion-complex because no single function had been read that touches all three plus the boundary-defining pointer field together. **Verification**: retyped the `bri` global (`0x6cf64
//   -> src/render/renderer.h (brightness table)
// 0x6d0ce8 _ZL8trainsys — [BLOCK_J_RENDERING.md] 0" or "300" in whatever unit `DAT_006d0d04+slot*0x2ac+0x1c` uses — **follow-up session: this field is now precisely located.** `DAT_006d0d04` turned out to be `trainsys+0x1c` (conf
//   -> src/gamelogic/game_loop.h (train roster, TrainState)
// 0x6d1618 _ZL8riltrain — [BLOCK_J_RENDERING.md] ere by `_trainsys`), not a large pool like `_TaikouList`. The decompiled form of `entryRilTrain` (`0x1b5774`) initially showed the stride only as index math (`&riltrain + iVar1 * 0
//   -> src/render/renderer.h (train model slot)
// 0x6d1780 _ZL13usb_order_tbl — [BLOCK_A_PLATFORM.md] tiondata+0x30`'s vibration-level setting (`0`/`1`/`2` intensity tiers via a `vibelevel[]` lookup and `UnsignedSaturate`). `DenOnMotor` writes `param_2` to `usb_order_tbl[port] +0x9
//   -> TODO-home
// 0x6d21c0 _ZL20_dispadj_decideSound — [NO-DOC] semantics not yet traced
//   -> src/sound/sound.h (options decide-SE flag)
// 0x6d2450 _ZL9in_tunnel — [BLOCK_E_PHYSICS.md] etGsensor`'s `GSensePower`/`PreDiff`/`PreRunMove`, all part of one shared per-frame physics state block | | `AcceleUp` | — | int | Double motor force flag | | `in_tunnel` | 0x6D245
//   -> src/gamelogic/physics.h (tunnel flag)
// 0x6d2460 _ZL7PreDiff — [BLOCK_E_PHYSICS.md] | | `PreRunMove` | 0x6D2464 | float | Previous frame speed (m/frame); read at function entry, overwritten with the new value at exit for next frame's read | | `PreDiff` | 0x6D2460 
//   -> src/gamelogic/physics.h (previous differential)
// 0x6d2468 _ZL13TrnFormation_ — [BLOCK_G_PROGRESSION.md] ain` forwards `+0x04`, `+0x0c`, and `+0x10` into `entryRilTrain`; the latter reaches `queueTrainModelTime` and `setTrainWayno`. `ttTrainInit` reads `+0x08` as `TrnFormation_` and r
//   -> src/gamelogic/physics.h (formation id)
// 0x6d246c _ZL11Weather_mot — [BLOCK_K_SOUND.md]  session — ruled out, not the sound trigger, but a real unrelated system found along the way.** `setEngineWeather`/`RunRegist`/`getBrakePower`/`ttTrainInit`'s `Weather_mot` state (
//   -> src/gamelogic/physics.h (weather motion state)
// 0x6d26d8 _ZL6sigChk — [BLOCK_D_DEPARTURE.md] t list at `SigEventTop`. Advances `SigEventTop` forward by `_RunDir * 0x24` per event. Checks for signal type (0-9 range), handles ATC/ATS signal events, sets `sigChk`, calls `inGu
//   -> src/gamelogic/progression.h (signal check)
// 0x6d2de0 _ZL6atsTmp — [GAME_ENGINE_RE.md] oth 0, no limit is enforced `controlAts` (0x1bd220) — ATS/signal enforcement: - Skips when `GameCondition & 0x302` - Restriction states map to 65/45/25 km/h; `atsTmp==4` is stop - 
//   -> src/gamelogic/scoring.h (ATS temp)
// 0x6d2de4 _ZL6atsHit — [BLOCK_K_SOUND.md] s" guess precisely. `on_seAts()` plays every frame the ATS alert is active (the continuous/repeating alarm tone, gated on `atsFrm==0` inside the per-frame `atsHit==1` loop). `chang
//   -> src/gamelogic/scoring.h (ATS hit)
// 0x6d2de8 _ZL6atsChk — [BLOCK_K_SOUND.md] 0`) within the 300-frame response window (`atsFrm<300 && atsCTm<2 && atsTmp!=4`) — covering both outcomes of that response: a successful acknowledgment (`atsChk==4` → resets `atsHi
//   -> src/gamelogic/scoring.h (ATS check)
// 0x6d2dec _ZL6atsCTm — [BLOCK_K_SOUND.md] e the player **begins pressing brake in response** (`getPlayKey()` brake-key bit set and `Brake != 0`) within the 300-frame response window (`atsFrm<300 && atsCTm<2 && atsTmp!=4`) 
//   -> src/gamelogic/scoring.h (ATC counter)
// 0x6d2df0 _ZL6atsFrm — [BLOCK_K_SOUND.md]  the "different alert severities" guess precisely. `on_seAts()` plays every frame the ATS alert is active (the continuous/repeating alarm tone, gated on `atsFrm==0` inside the per-
//   -> src/gamelogic/scoring.h (ATC frame)
// 0x6d2df8 _ZL11throughJsig — [BLOCK_E_PHYSICS.md] rm` | 0x6D2DF0 (`0x6d26d8+0x718`) | int | ATS acknowledgement frame counter (300-frame/`0x12C` window, confirmed via direct comparison in the disassembly) | | `throughJsig` | 0x6D2
//   -> src/gamelogic/physics.h (through-signal)
// 0x6d2e18 _ZL8frontChk — [NO-DOC] semantics not yet traced
//   -> src/gamelogic/physics.h (front check)
// 0x6d2e3c _ZL10comLimNext — [BLOCK_E_PHYSICS.md] l are zero. When `param_1 == -1`, all sources reset to 0. ### setCommonSpeedLimNext (0x1bdde4) Same 3-source system for the **upcoming** limit (`lim_n_0[]` → `comLimNext`). ### lim
//   -> src/gamelogic/physics.h (next common-limit)
// 0x6d3158 _ZL8dispcond — [BLOCK_D_DEPARTURE.md] amiliar "architecture confirmed, field-level trace unreliable/not attempted" treatment already applied to `initEndRoll` (`BLOCK_C_MENU.md`) and others. - **A `dispcond`-indexed sta
//   -> src/gamelogic/scoring.h (display condition)
// 0x6d32f8 _ZL11game_status — [GAME_ENGINE_REVERSE_ENGINEERING.md] `. ### The old `0x6d4b18` “life/points” interpretation is false **Confirmed.** The real score/life integer is the first word of the embedded score status at `game_status + 8`, addr
//   -> src/gamelogic/core_types.h (GameState)
// 0x6d39d0 _ZL7beginGs — [NO-DOC] semantics not yet traced
//   -> src/gamelogic/core_types.h (GameState begin copy)
// 0x6d3d3c _ZL7retryGs — [BLOCK_A_PLATFORM.md] rvice restart (e.g. `systemctl restart dgf-game`) silently reverts to the last save, discarding any progress made since.** ### `game_status` / `continueGs` / `retryGs` — three sepa
//   -> src/gamelogic/core_types.h (GameState retry copy)
// 0x6d40ac _ZZL14__putgradebaseiE1p — [BLOCK_F_SCORE.md] ()`, `endMapStation()`. Then clears sprites and resets to 0. - **Active display (state 3)**: Increments `gradestg._4_4_` each frame (faster with input). Calls `__putgradebase` with
//   -> src/gamelogic/physics.h (grade-base local)
// 0x6d40f8 _ZL8gradestg — [BLOCK_H_WINLOSE.md] routeID, `+0x10` dist, plus a `+0` "populated" flag) weren't traced this pass. ### Mode 7 — Score Check ```c case 7: iVar3 = chkGradeStgExec(); // returns gradestg._0_4_ != 0 if (i
//   -> src/gamelogic/physics.h (grade stage)
// 0x6d5514 _ZL11StStartType — [CONTEXT_DUMP.md] 4 = control type) | `plkey` / `plkeyjust` | 0x6d5574 / 0x6d5578 | | `denkeyF` (array of ptrs) | 0x6d1df8 | `denkeyP` | 0x6d1b20 | | `StStartMode` | 0x5bfcd0 | `StStartType` | 0x6d5
//   -> src/gamelogic/progression.h (start-station type)
// 0x6d5574 _ZL5plkey — [CONTEXT_DUMP.md] erent selection field (see §7, dia poke). ### Train control — `getPlayKey`/`getPlayKey_just` hooks (WORKS) - `getPlayKey` @ **0x1dbaec** returns `*0x6d5574` (`plkey`); `getPlayKey_
//   -> src/platform/platform.h (play key)
// 0x6d5578 _ZL10plkey_just — [BLOCK_A_PLATFORM.md] ment — the same "runs every frame, gated on a device-type match that never happens" pattern as the rest of this subsection. - **`setPlayKey`/`plkey`/`plkey_just` — a second, previo
//   -> src/platform/platform.h (play key just-pressed)
// 0x6d5580 _ZL5mnkey — [CONTEXT_DUMP.md]  r12; bx r12` + `__builtin___clear_cache` — **i-cache flush MANDATORY on native ARM** — + `mprotect(R|W|X)`) → `hooked_getMenuKey`, which returns the real `mnkey[n]` but for `n==0`
//   -> src/platform/platform.h (menu key)
// 0x6d61d8 gamese_lowerctl — [BLOCK_K_SOUND.md] irst se_cancelIntervalChg(&gamese_lowerctl.intervalChg); SetVoiceStatusLock(gamese_lowerctl.channel, false); stopSe(gamese_lowerctl.channel); } gamese_lowerctl.code = 100; // <-- s
//   -> src/sound/sound.h (game-SE lower control)
// 0x6d674c _ZL10global_bri — [BLOCK_J_RENDERING.md]  haze seen at low camera-far-clip values was most plausibly just aggressive frustum clipping combined with the scene's general ambient/exposure color grading (`global_bri`, seen sc
//   -> src/render/renderer.h (global brightness)
// 0x6d73a0 _ZL8ConStTbl — [BLOCK_K_SOUND.md] cked against the correct answer, each other, and // already-visited stations (LineStationMax). ... MakeQuestion = 1; entryDispConductor(8, ..., ConStTbl, ...); // show the 8-option
//   -> src/gamelogic/menu.h (conductor-state table)
// 0x6d73c4 _ZL8CondDist — [BLOCK_K_SOUND.md] 8, ..., ConStTbl, ...); // show the 8-option question UI SePlay(0x58); // question-appear chime anscnt = 0; } if (CondDist < 0.0) { // ran out of distance before answering cancelDi
//   -> src/gamelogic/progression.h (condition distance)
// 0x6d7400 _ZZL11title_flushvE3frm — [BLOCK_H_WINLOSE.md] 5c`) — the main continue/retry flow already documented above. - `ttlFunc[0..3]` @ `0x42c318`, indexed by `goFunc` (`0x6d7424`) — **`title_wait`/`title_in`/`title_flush`/`title_out`
//   -> src/gamelogic/menu.h (title flush frame)
// 0x6d7408 _ZL5goSpm — [BLOCK_H_WINLOSE.md] covered by disassembling `gmOverInit` (init writes) and `gmOverFuncMain` (per-frame dispatch reads): | Field | Address | Offset | Notes | |---|---|---|---| | `goSpm[0..6]` | 0x6D74
//   -> src/gamelogic/winlose.h (game-over sprite)
// 0x6d7424 _ZL6ttlMde — [BLOCK_H_WINLOSE.md] s (textures 0x111-0x116), sets dark red screen tone, calls `StopTimeCtl()`, `stopNoiseSe()`, `initItem()`. Initializes: - `goFunc = 0` (state machine index) - `ttlMde = 0` (title/d
//   -> src/gamelogic/menu.h (title mode)
// 0x6d742c _ZL6curMde — [BLOCK_H_WINLOSE.md] topNoiseSe()`, `initItem()`. Initializes: - `goFunc = 0` (state machine index) - `ttlMde = 0` (title/display mode) - `contMde = 0` (continue animation mode) - `curMde = 0` (cursor 
//   -> src/gamelogic/menu.h (cursor mode)
// 0x6d744c _ZL7contMde — [BLOCK_H_WINLOSE.md] red screen tone, calls `StopTimeCtl()`, `stopNoiseSe()`, `initItem()`. Initializes: - `goFunc = 0` (state machine index) - `ttlMde = 0` (title/display mode) - `contMde = 0` (contin
//   -> src/gamelogic/menu.h (continue mode)
// 0x6d7450 _ZL8toneMode — [BLOCK_H_WINLOSE.md] `ttlFunc[goFunc]()`. Handles continue/menu fade animation (`contMde` 1=fade in 20 frames, 2=fade out), cursor selection (`curMde`), and screen tone animation (`toneMode` 1=fade in 
//   -> src/gamelogic/menu.h (tone mode)
// 0x6d7458 _ZL9scrnTPoly — [BLOCK_H_WINLOSE.md] nue/menu fade mode: 1=fade in (20 frames), 2=fade out | | `toneMode` | 0x6D7450 | +0x50 | Screen tone fade mode: 1=fade in (30 frames to 0x1E), 2=fade out | | `scrnTPoly` | 0x6D745
//   -> src/gamelogic/winlose.h (screen polygon)
// 0x6d745c _ZL6goFunc — [BLOCK_H_WINLOSE.md]  @ 0x1e6bbc Creates game-over sprites (textures 0x111-0x116), sets dark red screen tone, calls `StopTimeCtl()`, `stopNoiseSe()`, `initItem()`. Initializes: - `goFunc = 0` (state ma
//   -> src/gamelogic/menu.h (game-over function)
// 0x6d74c0 _ZZL17controlContinueSpvE3frm — [NO-DOC] semantics not yet traced
//   -> src/gamelogic/game_loop.h (continue-control frame)
// 0x6d74c8 _ZZL19chgConditionMapFuncvE9gmOverFlg — [BLOCK_H_WINLOSE.md] 9 (0x200) via `(GameCondition << 0x16) < 0`: - If bit 9 is NOT set → normal flow (check pause, dispatch mainFunc) - If bit 9 IS set → game-over transition via `chgConditionMapFunc(
//   -> src/gamelogic/game_loop.h (condition-map game-over flag)
// 0x6d7528 _ZL6ssBack — [BLOCK_C_MENU.md]  // Clear game status backup (876 bytes) ssBack._4_4_ = 0; // Clear save state backup fields ssBack._8_4_ = 0; // ... (zeros ssBack offsets 4 through 52) setJoinGame(int)::joinmode
//   -> src/gamelogic/menu.h (sub-screen back)
// 0x6dcb48 _ZL11DiaThumbTex — [BLOCK_I_TUTORIAL.md] 0x23]` at route *entry*, nothing else — not a reader, not a completion writer, and not reachable from any route-*list* rendering path. Ruled out. Also checked `DiaThumbTex` (the di
//   -> src/gamelogic/menu.h (diagram thumbnail tex)
// 0x6dcb64 _ZL13subprocess_no — [DEVLOG.md] g mascon/brake position feedback a digital controller can't give. Fix: a worker sets `examstates` (0x6dce20) `= 8` whenever the exam sub-proc is active (`subprocess_no`@0x6dcb64 `=
//   -> src/gamelogic/menu.h (subprocess no.)
// 0x6dcd54 con_states — [CONTEXT_DUMP.md]  binary patch (fix #2). 2. Controller-type / `getIsDencon` — see §6. 3. **「始業検査」/ Controller-Type inspection** — this is **NOT `procConCheck`** (that needs `con_states!=0`/`gn_denk
//   -> src/gamelogic/menu.h (conductor states)
// 0x6dce20 _ZL11exam_states — [CONTROLLER_INPUT.md] call-site-gated injection; - the `getIsDencon()` constant-return patch; - the optional `controlAts()`/`DGF_FREERUN` code patch; - startup-inspection writes to `exam_states` and bra
//   -> src/gamelogic/menu.h (exam states)
// 0x6de9e8 _ZL13alpha_dis_cnt — [NO-DOC] semantics not yet traced
//   -> src/gamelogic/menu.h (alpha display counter)
// 0x6df100 _ZL10glo_dia_no — [_extract_block_c.md]  selects 15 vs 16 | | 0x006dca7c | DAT_006dca7c | Texture-memory handle for menu asset (txm ID 0x16), polled by gmenuopen_play via checkTxmDat | | 0x006df100 | glo_dia_no | Current
//   -> src/gamelogic/menu.h (global diagram no.)
// 0x6e2584 _ZL6pdbctl — [BLOCK_G_PROGRESSION.md]  `TxmAddTransPacket`, etc.), a whole subsystem this session hadn't touched before. Traced the actual chain: `openPdbID` (allocates a slot in a fixed 128-entry `pdbctl` pool — not i
//   -> src/assets/asset_pipeline.h (PDB control slots)
// 0x6eaeb8 _ZL14se_intervalchg — [BLOCK_K_SOUND.md] - **`se_entryIntervalChg` (`0x20a61c`) decompiled — resolves the registration side.** This function is a **slot allocator** into a fixed-size static pool (`se_intervalchg`, base `0
//   -> src/sound/sound.h (SE interval change)
// 0x6eb548 _ZL6intcnt — [BLOCK_K_SOUND.md] eaeb8`, records `0x15`/21 words = 84 bytes apart, walked linearly for a free slot — `flags==0` — returning `NULL` if the whole pool is full, end boundary `&intcnt` at `0x6eb548`): 
//   -> src/sound/sound.h (interrupt counter)
// 0x6ebef8 _ZL5sesys — [BLOCK_K_SOUND.md] a per-call behavior selector.** Traced back through `SeManKeyOnVPMon`'s callers (`PcmMan`/`PcmPlayList`) — both obtain their `VP_HEAD*` via `getSeSys(i) = &sesys + i*7` (a 7-word/2
//   -> src/sound/sound.h (SE system)
// 0x6ec138 _StationList — [NO-DOC] semantics not yet traced
//   -> src/gamelogic/progression.h (station list)
// 0x6ec1c4 _DistStop — [DEVLOG.md] 12. Play-through & debug — 2026-06-13 (native Graviton2) Drove the game with a memory-driven **autopilot** (`/proc/$PID/mem`: read `_Speed` float @ 0x6d2470, `_DistStop` float @ 0x
//   -> src/gamelogic/progression.h (dist-stop model)
// 0x6f0454 _RunDist — [NO-DOC] semantics not yet traced
//   -> src/gamelogic/progression.h (run distance)
// 0x6f0538 _OkiModelTable — [BLOCK_J_RENDERING.md] (0x2b0 B) = WallModelTable (confirms earlier live-read match) puVar18 = puVar6[0]; // sub1 (0xe05a0 B) pointer, about to be re-mapped below _OkiModelTable = puVar6[4]; // sub3 (0x6
//   -> src/render/renderer.h (model table)
// 0x6f0548 _OkiModelTableMax — [BLOCK_J_RENDERING.md]  = puVar6[0]; // sub1 (0xe05a0 B) pointer, about to be re-mapped below _OkiModelTable = puVar6[4]; // sub3 (0x6510 B) = OkiModelTable _OkiModelTableMax = puVar6[5] >> 1; // size3/2
//   -> src/render/renderer.h (model-table max)
// 0x6f28b4 _ZL7txm_dat — [BLOCK_G_PROGRESSION.md]  // path), else loaded/idle // 36 (0x24) bytes total — exact match, no gaps ``` **Verification**: retyped the `txm_dat` global itself to `_txm_dat` and re-decompiled all four origi
//   -> src/assets/map_data.h (texture-manager data)
// 0x6f59f8 gn_denkon — [CONTEXT_DUMP.md] ix #2). 2. Controller-type / `getIsDencon` — see §6. 3. **「始業検査」/ Controller-Type inspection** — this is **NOT `procConCheck`** (that needs `con_states!=0`/`gn_denkon==4`, both sta
//   -> platform input (Den controller flag)
// 0x733458 ALYield_ — [BLOCK_A_PLATFORM.md] EXCLUDED family: bl (movie name) + "/root/Data/" prefix. Optionally creates ALSoundPlayerImp for audio track. Then: InitVideo() → SetSourceAndPlay(path) → loop { IsPlayVideo(); ALYield_(); check ge
//   -> excluded (Aqualead ALYield_)
// 0x7558ec eglCreateImageKHR — [BLOCK_A_PLATFORM.md] EXCLUDED family:  directly. Used by the render thread. ### Key Findings - **EGL Context Creation**: InitOpenGLES calls eglGetDisplay(0) → eglInitialize → eglGetProcAddress for eglCreateImageKHR, eg
//   -> excluded (GLES extension static)
// 0x7558f0 eglDestroyImageKHR — [BLOCK_A_PLATFORM.md] EXCLUDED family: the render thread. ### Key Findings - **EGL Context Creation**: InitOpenGLES calls eglGetDisplay(0) → eglInitialize → eglGetProcAddress for eglCreateImageKHR, eglDestroyImageKHR, e
//   -> excluded (GLES extension static)
// 0x7558f4 eglPostSubBufferNV — [BLOCK_A_PLATFORM.md] EXCLUDED family: ### Key Findings - **EGL Context Creation**: InitOpenGLES calls eglGetDisplay(0) → eglInitialize → eglGetProcAddress for eglCreateImageKHR, eglDestroyImageKHR, eglPostSubBufferNV →
//   -> excluded (GLES extension static)
// ── Wave 2: doc-mentioned runtime data (auto-mapped homes; entries without
//    a confident home carry [REVISIT] until traced). ──
// 0x6cd620 isStrFileInit — [BLOCK_A_PLATFORM.md] y and left no addressable Ghidra function to decompile, callers or no callers. Consistent with the already-established `isStrFileInit`/`debug_check`/`
//   -> src/save/save.h (str-file init flag)
// 0x609434 _T_exam_attrain — [BLOCK_C_MENU.md] tIsDencon(); _TP_exam_sp = _T_exam_sptrain + (iVar1 - 2) * 0xa8; // Sprite data for controller type _TP_exam_at = &_T_exam_attrain + (iVar1 - 2) * 0x1
//   -> src/gamelogic/menu.h (exam train sprite)
// 0x6d1a3c _Brake — [PORT_HANDOFF.md] eat behavior to the game. 7. **Controller type changes the inspection target**: For type 2, “maximum brake” is EB (`_Brake == 9`), not B8. Reverse the
//   -> src/gamelogic/physics.h (brake state)
// 0x6ea3b0 HwinScreenEffect — [BLOCK_J_RENDERING.md] else shares it. `freeEffectAll` does **not** call the paired `ScreenEffectDeleteWork` at all — it directly `WinClose`s `HwinScreenEffect` and nulls th
//   -> excluded (H_WIN screen-effect window)
// 0x510570 YAMANOTEB_D_IDList — [BLOCK_G_PROGRESSION.md]  roots: `JOIN_IDList` (0x08 bytes), `CHUOA_D_IDList` (0x130), `TOKAIDO_D_IDList` (0x16c), `YAMANOTEA_D_IDList` (0x70), `YAMANOTEB_D_IDList` (0xa4), `O
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6ec1a0 _DistNext — [BLOCK_K_SOUND.md]  gate VoicePlay2(&syupatu.playlist); } syupatu.pending = false; } // Arrival announcement: fires once _DistNext (distance to next station) drops // be
//   -> src/gamelogic/game_loop.h (GameState::distNext)
// 0x6e6ce4 _PointPack — [BLOCK_J_RENDERING.md] ` + `PdbMapping` | | `[6]` | `[3]` | `_RailModelTable` | rail model index/table, then `DatMapping` | | `[8]` | `[4]` | `_PointPack` | route branch/poi
//   -> src/assets/map_data.h (MapData::pointPack)
// 0x6f0544 _WallModelTableMax — [BLOCK_J_RENDERING.md] nk`/`MapSet`/`checkMapChg`) reads `RailTableMax`, `SubRailTableMax`, `OkiTableMax`, `OkiPtrTableMax`, `RouteTableMax`, `_WallModelTableMax`, `SightTab
//   -> src/render/renderer.h
// 0x6d30dc _EventTaikouList — [BLOCK_G_PROGRESSION.md] ..3 and appends matching normalized `EVENT_TAG` records to `_EventGameList`, `_EventSoundList`, `_EventEffectList`, or `_EventTaikouList`. The first w
//   -> src/assets/map_data.h (event Taikou list)
// 0x6d18c0 ucDenconControllType — [BLOCK_A_PLATFORM.md] f the same pattern as `IsDencon`/`UsbDenconInit`.** It ignores its parameter entirely and unconditionally sets `ucDenconControllType = 0`, returning `
//   -> platform input (Den controller type)
// 0x6ec1fc _StopPos — [BLOCK_E_PHYSICS.md] ove)` — advances route position - `trStUpdateDist(_RunRoutePos)` — updates distance to stations - `_RunPos = DistStop + _StopPos` (forward) or `_StopP
//   -> src/gamelogic/progression.h (stop position)
// 0x73bf78 ALSinTable — [BLOCK_J_RENDERING.md] econd, different overload**, `ALQuatImp::Assign(ALQuat&, ALVector const&, int)` (axis vector + angle, converted via an `ALSinTable` lookup rather than
//   -> src/assets/asset_pipeline.h
// 0x55e9b0 OSAKAA_D_IDList — [BLOCK_G_PROGRESSION.md] ytes), `CHUOA_D_IDList` (0x130), `TOKAIDO_D_IDList` (0x16c), `YAMANOTEA_D_IDList` (0x70), `YAMANOTEB_D_IDList` (0xa4), `OSAKAA_D_IDList` (0x5c), or `O
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61fae0 ModelInfoBufferID — [BLOCK_J_RENDERING.md] 5144`) is a one-liner, `ModelInfoBufferNumber = 0`. Its sibling `SwapModelInfoBuffer()` (`0x19512c`) does that *and* `ModelInfoBufferID ^= 1` — the sa
//   -> src/render/renderer.h (model-info buffers)
// 0x6f057c _OkiModelDatTag — [BLOCK_G_PROGRESSION.md] ainst the count, rejects negative model indices, and then resolves the model through the 8-byte `(pointer, byte_size)` `_OkiModelDatTag` directory. Fo
//   -> src/render/renderer.h
// 0x6c874b GameLoopFlag — [BLOCK_A_PLATFORM.md] s all diagrams and sets `credits=99,999,999`). | | `-debugjoin` | `JoinDebugFlag` | Debug join mode. | | `-gameloop` | `GameLoopFlag` | Auto-loop game
//   -> src/platform/sdl2_platform.h (LaunchArgs::gameLoop)
// 0x7583c0 demoPlayer — [BLOCK_A_PLATFORM.md] o: Resets XPlayer, saves state. - [0x194174] DestroyVideo: Destroys XPlayer instance. - [0x194198] IsPlayVideo: Returns demoPlayer._8_4_ != 0. - [0x19
//   -> src/video/movie.h (XPlayer demo player)
// 0x6f04ac SightTableMax2 — [BLOCK_J_RENDERING.md]  | 4 B | `size>>2`, pointer-sized entries, matching the "Ptr" name | | `[0xa]` | `SightTable2` (ptr) | | | | `[0xb]` | `SightTableMax2` | 8 B | `size>
//   -> src/assets/asset_pipeline.h
// 0x6ec1e4 _SerchDirStopStoplimit — [BLOCK_G_PROGRESSION.md] ependent route targets: `_NextRoutePos`/`_SerchDirNext`, `_StopRoutePos`/`_SerchDirStop`, and `_StopRoutePosStoplimit`/`_SerchDirStopStoplimit`. Each 
//   -> src/sound/sound.h
// 0x6de7ec _T_intro_sp — [BLOCK_C_MENU.md] ized functions — documented at architecture level): - A `DAT_006dce34`-column, paged grid of trains (`_T_intro_at`/ `_T_intro_sp` per-entry tables), w
//   -> src/graphics/entry_leaf_sprites.h (intro train sprite)
// 0x6f041c _WallRendFlag — [BLOCK_J_RENDERING.md] unclamped index) do { trRilRendRailSub(...); // consumes SIGHT_TAG.railTag (RAIL_TAG*) if (_WallRendFlag != 0) { trRilRendWall2(...); // conditionally
//   -> src/graphics/sight_render.h (gfx::g_wallRendFlag)
// 0x6d4b94 gamespman — [BLOCK_F_SCORE.md] n-layout variants based on a companion flag (`DAT_006d4994[slot]`), resolves the icon's texture data via `getTxmDatHead(gamespman, ...)`, copies width
//   -> src/gamelogic/game_loop.h (GameState::gameSpMan)
// 0x6d30d0 _EventGameList — [BLOCK_G_PROGRESSION.md] EventGrpTable` (`0x1c18e4`) selects those lists for groups 0..3 and appends matching normalized `EVENT_TAG` records to `_EventGameList`, `_EventSoundL
//   -> src/assets/asset_pipeline.h
// 0x6ec200 _DistStopMax — [BLOCK_E_PHYSICS.md] pdates distance to stations - `_RunPos = DistStop + _StopPos` (forward) or `_StopPos - DistStop` (reverse) - `RunDist = _DistStopMax - DistStop` ### s
//   -> src/gamelogic/game_loop.h (GameState::distStopMax)
// 0x6f04bc RailTableMax — [BLOCK_G_PROGRESSION.md] +0x38` span lies in the loaded `RailTable` window, the data satisfies `local_start = clamp(global_start - RailStart, 0, RailTableMax-1)` and the same 
//   -> src/assets/asset_pipeline.h
// 0x6f042c MapBank — [BLOCK_J_RENDERING.md] adMapArea_RailTag(int position) { int area = PosToMapArea((float)position * 1.25); if (area != getReadMapStatus(MapBank)) { _MapArea = area; GameLoadD
//   -> src/gamelogic/game_loop.h (GameState::mapBank)
// 0x6168d0 mdgroup — [BLOCK_G_PROGRESSION.md] Returns current value. ### Menu System **`MMenu_Open(int menuId)`** - Sets `menugid = menuId` - Loads menu data from `mdgroup[menuId * 4]` into `menuw
//   -> src/graphics/mmenu.h (MMenuState::mdgroup)
 // 0x60e23c _RendPow — [BLOCK_J_RENDERING.md] NOTE: Ghidra misnames this symbol.
 // The authoritative dump (disasm_trRilRendOki.md 43-44, verified against raw
 // disassembly) confirms 0x60e23c = the Oki distance BASE (R_base = this *
 // 700/1000.0 in trRilRendOki 0x206ff4) and 0x60e238 = the SCALE (nearConst).
 //   -> src/graphics/oki_render.h
// 0x6e6cdc _SubRailDispLimit — [BLOCK_J_RENDERING.md] -viewer-only path) unconditionally resets four "display limit" globals every frame from hardcoded float literals: ```c _SubRailDispLimit = 300.0; _Rai
//   -> src/graphics/rend_map.h (g_subRailDispLimit)
// 0x6eb5b0 _VoiceStatus — [BLOCK_K_SOUND.md] ; } } return -1; // no free channel found } assign_owner: if (ch != -1) _VoiceStatus[ch].owner = owner; // store a caller-supplied tag/callback pointe
//   -> src/sound/sound.h
// 0x6d5808 ViewCommandList — [BLOCK_J_RENDERING.md] then applies the current segment's authored parameters via `ViewComSet`/`ViewComSetMacroPer` (indexing into a separate `ViewCommandList`, `0x60`-byte 
//   -> src/assets/asset_pipeline.h
// 0x6f04b4 SightTableMax — [BLOCK_J_RENDERING.md] Chg`) reads `RailTableMax`, `SubRailTableMax`, `OkiTableMax`, `OkiPtrTableMax`, `RouteTableMax`, `_WallModelTableMax`, `SightTableMax`/`SightPtrTableM
//   -> src/assets/asset_pipeline.h
// 0x6f04a0 OkiPtrTableMax — [BLOCK_J_RENDERING.md] 9488) + -1; // DAT_00209488 = 0.1 (tags/unit) if (0 < iVar6) { ... loop up to iVar6 iterations, WITH an `iVar2 < OkiPtrTableMax` bounds check before e
//   -> src/assets/asset_pipeline.h
// 0x6d1a44 _Noch — [CONTEXT_DUMP.md]  callers per frame** (GameViewProc 0x1dc512, replay, HUD, …); only the call inside `__setpadcontrol` actually drives `_Noch`/`_Brake`. So the hook inj
//   -> src/gamelogic/core_types.h (TrainState::notch)
// 0x6df300 _TP_model_sp — [BLOCK_C_MENU.md] able-style 3D model inspector, structurally the closest sibling to PhotoMenu of the three viewers (same `_TP_model_at`/`_TP_model_sp`/ `_T_color_model
//   -> src/render/renderer.h
// 0x6f04a4 OkiTableMax — [BLOCK_J_RENDERING.md] te/map-bank load from `changeLoadMap`/`ChangeMapBank`/`MapSet`/`checkMapChg`) reads `RailTableMax`, `SubRailTableMax`, `OkiTableMax`, `OkiPtrTableMax`
//   -> src/assets/asset_pipeline.h
// 0x7583f4 fd — [CONTROLLER_INPUT.md]  the cabinet controller: ```text X11 KeyPress/KeyRelease ↓ shim-owned virtual controller state ↓ ioctl(fd, EVIOCGKEY(96), bitmap) ↓ original game inpu
//   -> excluded (platform: X11 file descriptor)
// 0x521af8 YAMANOTEA_D_IDList — [BLOCK_G_PROGRESSION.md] rd targets one of seven named roots: `JOIN_IDList` (0x08 bytes), `CHUOA_D_IDList` (0x130), `TOKAIDO_D_IDList` (0x16c), `YAMANOTEA_D_IDList` (0x70), `Y
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6ce568 com_vram — [BLOCK_G_PROGRESSION.md]  # Common data │ ├── common.pak # Common packed data │ ├── com_mem.dat # Common memory data │ ├── com_vram.dat # Common VRAM data │ └── ls.dat # Loadi
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x568038 ifsize — [BLOCK_A_PLATFORM.md] econd `saveIcon` invocation from `McmSaveIcon`'s loop) writes a *different* file — `writeMCard((&mcfn)[1], icon[0], ifsize[1])` — consistent with the 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6f0450 _RunMove — [BLOCK_B_GAMELOOP.md] 9 set) { // gmOverFlg state machine: 0→1 (init fade)→2 (transition) // mode 4+local_48==2: wait for _RunMove==0, then fadeOutMap(8) // mode 4+local_48
//   -> src/gamelogic/core_types.h (TrainState::runMove)
// 0x6d6158 gamese_lowerneeds — [BLOCK_K_SOUND.md] shot `on_se*` triggers already resolved in K2), each managed through its own sub-block of the shared `gamese_lowerctl`/`gamese_lowerneeds` structs, fo
//   -> src/sound/sound.h
// 0x6c8708 _DrawFrameCount — [BLOCK_A_PLATFORM.md]  0, 0x10000, 0x40); // 0x10000 requested; wrapper does not consume stackSize _SysCount = 0; do { _DrawFrameCount = 0; _PacketMakeEnd = 1; WinSwapDB();
//   -> src/engine/mother_task.h (s_drawFrameCount)
// 0x6df160 loot_arrshade — [BLOCK_C_MENU.md] here in this game's station data. - Applies shadow/highlight coloring via `Entry_Shadow`/`Coating_Color` against a `loot_arrshade`/`loot_mapshade` sha
//   -> src/render/renderer.h
// 0x52ee70 CHUO_D_RailIDList — [BLOCK_G_PROGRESSION.md] (refreshed 2026-08-03).** The ELF symbol table also names and bounds every authored `+0x50` target. The five roots are `CHUO_D_RailIDList` (0x700 byte
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d310c _EventGamePoint — [BLOCK_B_GAMELOOP.md] o // confirms **exactly 5 named event groups exist in total** // (`getEventGrpPointAddr`'s own switch: `0`=`_EventGamePoint`, // `1`=`_EventSoundPoint
//   -> src/gamelogic/event_system.h (EventState::cursor[0])
// 0x6f0558 _OkiModelMax — [BLOCK_J_RENDERING.md]  J4). Look the index up in `OkiModelTable` to get a remapped catalog ID (`iVar16`), bounds-checked again against `_OkiModelMax`. Only then look up the
//   -> src/render/renderer.h
// 0x6ebd58 _NowMasterVolumeL — [BLOCK_A_PLATFORM.md]  background task (id `0x46`) if not already running, then resets a 32-voice state array plus master-volume defaults (`_NowMasterVolumeL`/ `R = 0x3fff0
//   -> src/sound/bgm.h (g_seMasterL)
// 0x4dd758 JOIN_IDList — [BLOCK_G_PROGRESSION.md] l table rather than described only as pointer-shaped data. Every static stage record targets one of seven named roots: `JOIN_IDList` (0x08 bytes), `CH
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6defe0 loot_mappoint2 — [BLOCK_C_MENU.md] vation as the rest of the menu system, not a separate scheme. - Builds the station-point sprite row (`loot_mappoint`/`loot_mappoint2` — two parallel i
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6ec19c _SerchDirNext — [BLOCK_G_PROGRESSION.md] ay contract (2026-08-03).** `trStUpdateDist` (`0x002105e4`) maintains three independent route targets: `_NextRoutePos`/`_SerchDirNext`, `_StopRoutePos
//   -> src/sound/sound.h
// 0x6d5810 ViewMacroID — [BLOCK_J_RENDERING.md] ePosDistForword` against `AreaStartRoutepos`, offset-corrected by `TrainTopOffset`/`getOuterViewOffset`), and advances `ViewMacroID` forward or backwa
//   -> src/gamelogic/game_loop.h (GameState::viewMacroID)
// 0x61fae4 ModelInfoBufferNumber — [BLOCK_J_RENDERING.md] lar`/etc. siblings — 13 callers total, spanning far more than just the Oki path traced here) share one global counter, `ModelInfoBufferNumber`, and on
//   -> src/render/renderer.h
// 0x6f04f0 _SectionModelWork — [BLOCK_G_PROGRESSION.md]  (`section texture`, matching the still-present but seemingly-unused `_SectionTextureDatHead`/ `_SectionTextureDatTag`/`_SectionModelWork`/`_SectionMo
//   -> src/render/renderer.h
// 0x6cd284 vblankCount — [BLOCK_A_PLATFORM.md] kHandler(int)` (`0x1a3424`) is a v-blank interrupt-style callback: on each call, if `isCountVblank` is set, increments `vblankCount` and (unless `hand
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6cd280 isCountVblank — [BLOCK_A_PLATFORM.md] ll paths found between them. `vblankHandler(int)` (`0x1a3424`) is a v-blank interrupt-style callback: on each call, if `isCountVblank` is set, increme
//   -> src/gamelogic/game_loop.h (GameState::isCountVblank)
// 0x6d5744 OldViewType — [BLOCK_J_RENDERING.md]  // HUD text/menu overlay procSprMove(); // 2D sprite system procSprAttach(); procSprShade(); OldViewType = ViewType; ttDelayTask(1); // frame pacing 
//   -> src/graphics/map_init.h (MapViewGlobals::oldViewType @0x6d5744)
// 0x6f04f8 _MapWork — [BLOCK_J_RENDERING.md] 4 41 54 00 04 00 00 00 30 00 00 00 10 61 0b 00 ... "DAT\0" type=4 0x00000030 0x000b6110 _MapWork[1] header: 64 41 54 00 04 00 00 00 38 e0 03 db 70 60 
//   -> src/graphics/map_init.h (MapRenderGlobals::mapWork0)
// 0x735960 _ZGVZNK20ALTexturePatternInfo9GetBoundsEjjE1r — [BLOCK_J_RENDERING.md] ` at `0x389010` — decompiled in full: - Reads the sprite's bound texture and per-frame UV bounds via `ALTextureImp:: GetBounds`/`GetCenterX`/`GetCente
//   -> src/render/renderer.h
// 0x6d5800 _CameraScale — [BLOCK_J_RENDERING.md] s between `ViewType 2` and `3` — strongly suggesting these two view types are two flavors of "outer view" (plain vs. a `_CameraScale`-adjusted wide va
//   -> src/render/renderer.h
// 0x6d311c _EventPoint — [BLOCK_B_GAMELOOP.md] `0`=`_EventGamePoint`, // `1`=`_EventSoundPoint`, `2`=`_EventEffectPoint`, // `3`=`_EventTaikouPoint`, `4`=`_EventPoint`) — groups `3`/`4` weren't // 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x50fdb0 YAMANOTE_D_RailIDList — [BLOCK_G_PROGRESSION.md] ds, uniform family ID `0x25`), `OSAKA_D_RailIDList` (0x780, 480, `0x33`), `TOKAIDO_D_RailIDList` (0x780, 480, `0x46`), `YAMANOTE_D_RailIDList` (0x780,
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x557510 OSAKA_D_RailIDList — [BLOCK_G_PROGRESSION.md]  authored `+0x50` target. The five roots are `CHUO_D_RailIDList` (0x700 bytes, 448 records, uniform family ID `0x25`), `OSAKA_D_RailIDList` (0x780, 48
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d2488 TrnAllLength — [BLOCK_E_PHYSICS.md] DAT_001b9954 = 0.0007`, `TrnAllWeight = frontMass + rearMass + Josyaritsu_ * 0.0007 * (frontCapacity + rearCapacity)`. `TrnAllLength` sums each select
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x60dfd0 movie_fileno — [BLOCK_G_PROGRESSION.md]  decompiled fresh, just surfaced into docs) plays a diagram's ending movie (`moviePlay`, looked up via `end_movie_tbl`/`movie_fileno`) and calls `setM
//   -> src/assets/asset_pipeline.h
// 0x4dcfc8 JOIN_RailIDList — [BLOCK_G_PROGRESSION.md] ` (0x780, 480, `0x33`), `TOKAIDO_D_RailIDList` (0x780, 480, `0x46`), `YAMANOTE_D_RailIDList` (0x780, 480, `0x17`), and `JOIN_RailIDList` (0x780, 480, 
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cd534 voBuf — [BLOCK_A_PLATFORM.md] ive fiber yield) until IsPlayVideo returns false - Skip input mask 0x820 allows early termination ### `vblankHandler`/`voBuf` — a second, separate vid
// -> src/gamelogic/game_loop.h (GameState::voBuf)
// 0x6d6198 gamese_lowerneeds_pre — [BLOCK_K_SOUND.md] 0x6d6268`) are reset in lockstep with index 1 (`gamese_ctlRailRun`) — identical `flag_0x20=1`/`volA=volB=unk_0c=0`/`gamese_lowerneeds_pre` reset patte
//   -> src/sound/sound.h
// 0x6f0508 _MapTrigMdlRinkData — [BLOCK_G_PROGRESSION.md]  **RESOLVED afterward from the live consumer.** The 28-byte entry-7 records are the top-level `map.dat` slot `[0xe]`, `_MapTrigMdlRinkData`, aliased b
//   -> src/assets/asset_pipeline.h
// 0x6df180 loot_mapshade — [BLOCK_C_MENU.md] e's station data. - Applies shadow/highlight coloring via `Entry_Shadow`/`Coating_Color` against a `loot_arrshade`/`loot_mapshade` shade-table pair. -
//   -> src/render/renderer.h
// 0x6f05a4 HwgpMain — [BLOCK_J_RENDERING.md] /offset via `getRand`, build a transform via `sceVu0*` matrix ops seeded from the camera's own view matrix (`WgpGetWin0(HwgpMain)+0x14`), position the
//   -> src/graphics/map_init.h (MapRenderGlobals::hwgpMain)
// 0x6f059c HwgpHuman — [BLOCK_J_RENDERING.md] wn leading field, tested directly against `ViewType`, switches the render target window-group from `HwgpMain` to `HwgpHuman` and calls `earlyLatelyChe
//   -> src/graphics/map_init.h (MapRenderGlobals::hwgpHuman)
// 0x4cedd0 _VU_Code_Entry — [BLOCK_J_RENDERING.md] solved**: it's a **VU microprogram selector**, not an arbitrary tag. `presetDBInfo(slot, tag)` writes `slot+0x5c = (_VU_Code_Entry[tag] >> 3) | 0x1500
//   -> src/assets/train_model.h (presetDBInfo VU code entry table)
// 0x6f0430 _MapArea — [BLOCK_J_RENDERING.md] t position) { int area = PosToMapArea((float)position * 1.25); if (area != getReadMapStatus(MapBank)) { _MapArea = area; GameLoadDataMap(area, MapBank
//   -> src/graphics/map_init.h (MapRenderGlobals::mapArea)
// 0x6cd300 db — [BLOCK_J_RENDERING.md]  "DAT\0" type=4 0x00000030 0x000b6110 _MapWork[1] header: 64 41 54 00 04 00 00 00 38 e0 03 db 70 60 0b 00 ... "dAT\0" type=4 0xdb03e038 0x000b6070 ```
//   -> [REVISIT] (reviewed 2026-09-12: db: address reads but has NO code xrefs in Ghidra (symtab entry only); quoted fr)
// 0x6d3110 _EventSoundPoint — [BLOCK_B_GAMELOOP.md] named event groups exist in total** // (`getEventGrpPointAddr`'s own switch: `0`=`_EventGamePoint`, // `1`=`_EventSoundPoint`, `2`=`_EventEffectPoint`
//   -> src/sound/sound.h
// 0x6ec180 _StationMax — [BLOCK_J_RENDERING.md] ). **`InitOuterView`'s build pass is genuinely per-station**: it walks every station in the current line (`_LineName`/`_StationMax`, in `_RunDir`-appr
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6c839c _BaseColor — [BLOCK_J_RENDERING.md]  float colorA; // +0x34 -- matches trRilRendOki's // _BaseColor * fVar6 tint assignment uint unk38, unk3c, unk40, unk44, unk48, unk4c; // +0x38-0x4c u
//   -> src/sound/sound.h
// 0x6d42b4 lectman — [_extract_block_i.md] 0 bytes) array of DGF_LectRecord; walked by pointer stepping, terminated by sentinel record dmy_conddist | | 0x6D42D8 | lectman | Current lecture para
//   -> src/gamelogic/game_loop.h (GameState::lectman)
// 0x74c2d0 RF_FLAG — [BLOCK_J_RENDERING.md] ngs a lookup table needs (no interpolation between adjacent palette entries, no wraparound at the edges). An `RF_FLAG`-gated alternate path reshapes t
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6ec1cc _StopRoutePosStoplimit — [BLOCK_G_PROGRESSION.md] 5e4`) maintains three independent route targets: `_NextRoutePos`/`_SerchDirNext`, `_StopRoutePos`/`_SerchDirStop`, and `_StopRoutePosStoplimit`/`_Serc
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6f25b0 strr — [BLOCK_G_PROGRESSION.md]  function that actually populates a slot): `uVar4 = param_1->unk00;` is immediately used as a plain integer in `sprintf(strr, "5 ptx%d", uVar4)` — a s
//   -> src/graphics/map_read.h (p_strr)
// 0x6f32f0 command_attach — [BLOCK_C_MENU.md] t one function called with a direction flag. Given `cirmenu`'s name ("circle menu"?) diverges from `__choicemenuout`'s `command_attach`- adjacent nami
//   -> src/graphics/entry_menu_sprites.h (command_attach)
// 0x6f0528 _AssembleOkiModelTable — [BLOCK_J_RENDERING.md]  signed 16-bit `model_index`, and skips negative entries. Valid entries resolve `_OkiModelDatTag[model_index]` and use `_AssembleOkiModelTable[index *
//   -> src/render/renderer.h
// 0x6f052c _EventTable — [FEASIBILITY_REIMPLEMENTATION.md] d; the current record's `+0x10..+0x17` and `+0x34..+0x37` remain unconsumed. A whole-binary static xref audit of `_EventTable` also checked the initia
//   -> src/assets/asset_pipeline.h
// 0x6c834c ZBUF_PSM — [BLOCK_G_PROGRESSION.md] k28; // +0x28 -- set to the literal 0x5150b uint zbufFormat; // +0x2c -- (ZBUF_PSM<<24)|0x8c char gap30[752]; // +0x30-+0x31f, unconfirmed (the bulk o
//   -> src/graphics/init_kanji.h (p_zbufPsm)
// 0x6f2b5c chgmode — [BLOCK_C_MENU.md] ill only referenced, `795` instructions).** This is the real input-handling hub every other state loops back into. Its `chgmode` local (`0`-`5`, `-1`,
//   -> src/gamelogic/mmenu.h (chgmode())
// 0x6f053c _WallModelTable — [BLOCK_J_RENDERING.md] ]=size4 _OkiModelDatHead = puVar6[2]; // sub2 (0x285780 B, largest) = Oki MODEL/mesh geometry tag (type 397) _WallModelTable = puVar6[6]; // sub4 (0x2
//   -> src/render/renderer.h
// 0x6f04b8 SubRailTableMax — [BLOCK_J_RENDERING.md] called once per route/map-bank load from `changeLoadMap`/`ChangeMapBank`/`MapSet`/`checkMapChg`) reads `RailTableMax`, `SubRailTableMax`, `OkiTableMax
//   -> src/assets/asset_pipeline.h
// 0x6e6d10 _RailDispLimit — [FEASIBILITY_REIMPLEMENTATION.md] trix`/`SetBoneMatrix` bone palette and recovered GLES2 skinning — `BLOCK_J` J9/J10 | | Scenery/draw-distance | Known | `_RailDispLimit`/`_OkiDispLimit
//   -> src/graphics/rend_map.h (g_railDispLimit)
// 0x6f0564 _SectionTextureDatTag — [BLOCK_G_PROGRESSION.md] nal-build asset category (`section texture`, matching the still-present but seemingly-unused `_SectionTextureDatHead`/ `_SectionTextureDatTag`/`_Secti
//   -> src/render/renderer.h
// 0x609470 _T_exam_sptrain — [BLOCK_C_MENU.md] nData(); Maxbrake_Exam = *(int*)(iVar1 + 0x40); // Load max brake threshold iVar1 = getIsDencon(); _TP_exam_sp = _T_exam_sptrain + (iVar1 - 2) * 0xa8;
//   -> src/graphics/destroy_exammenu.h (_T_exam_sptrain)
// 0x6f0580 _OkiModelDatHead — [BLOCK_J_RENDERING.md] , [1]=size1, // [2]=ptr2, [3]=size2, [4]=ptr3, [5]=size3, [6]=ptr4, [7]=size4 _OkiModelDatHead = puVar6[2]; // sub2 (0x285780 B, largest) = Oki MODEL/
//   -> src/render/renderer.h
// 0x60b580 loot_states — [BLOCK_G_PROGRESSION.md]  — see below) when it holds. **Fully resolved, follow-up session**: `lootstate+0x18` is `DAT_0060b598`, a field inside `loot_states` (`BLOCK_C_MENU.md
// -> src/graphics/menu_task.h (lootWrite)
// 0x6cd290 isFrameEnd — [BLOCK_A_PLATFORM.md] parity state machine gated on a global `oddeven` flag: phase `0` flips tag state `2→1`, phase `1` flips `1→0` and sets `isFrameEnd = 1` — the classic 
// -> src/gamelogic/game_loop.h (GameState::isFrameEnd)
// 0x6e6cbc _MapHwinDef — [BLOCK_J_RENDERING.md] heckBoundBox`/ `CheckBoundBall4` perform actual bounding-sphere and bounding-box tests against the view frustum (`_MapHwinDef`) before an object is su
//   -> src/render/renderer.h
// 0x52f5b0 CHUOA_D_IDList — [BLOCK_G_PROGRESSION.md] d only as pointer-shaped data. Every static stage record targets one of seven named roots: `JOIN_IDList` (0x08 bytes), `CHUOA_D_IDList` (0x130), `TOKA
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4ced9c FA — [FEASIBILITY_REIMPLEMENTATION.md] ghting | **Static, session-constant** | `BLOCK_J` J8 — light direction decoded, zero runtime writers | | Fog | **Legacy FA/FB code dead; shader fog va
//   -> [REVISIT] (reviewed 2026-09-12: FA: address confirmed (written only by SetFog @0x195194, dead fog coeff per Ghid)
// 0x6d8b58 _ReadMapStatus — [BLOCK_J_RENDERING.md] ne holds the currently-active area's raw package bytes, the other receives the next/previous area being preloaded. `_ReadMapStatus[bank]` is the small
//   -> src/gamelogic/game_loop.h (GameState::readMapStatus[2])
// 0x6d65a0 kanjiSys — [BLOCK_J_RENDERING.md] e, same body as `cancelKanjiGroup(-1)` but standalone. - **`checkKanjiProcess()`** (decompiled): trivial init-check, `kanjiSys._8_4_ != 0` — the same 
//   -> src/graphics/init_kanji.h (kanjiSys block)
// 0x6f0540 _RailModelTable — [BLOCK_G_PROGRESSION.md] ping` scenery-directory type. The remaining raw map entry used by the renderer is also resolved. Logical entry `[3]` (`_RailModelTable`; Ghidra direct
//   -> src/render/renderer.h
// 0x6d58ac ViewOuterAddr — [BLOCK_J_RENDERING.md] sn't the `-1` sentinel, calls `CdBuffLoadFileB` against it with the literal tag `"4 vcamera"`, storing the result in **`ViewOuterAddr`** — confirming 
// -> src/graphics/viewcom_read_data.h (p_viewOuterAddr)
// 0x6deed8 loot_mappoint — [BLOCK_C_MENU.md] gram-number derivation as the rest of the menu system, not a separate scheme. - Builds the station-point sprite row (`loot_mappoint`/`loot_mappoint2` 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6f0434 _RunRoutePos — [BLOCK_J_RENDERING.md] `, its writer untraced) reveals a special case: passing `8` computes `getTrainLen(0,...)` and calls **`setShashouCamera(_RunRoutePos, direction, train
//   -> src/graphics/map_init.h (MapRenderGlobals::runRoutePos[6])
// 0x60e038 end_movie_tbl — [BLOCK_G_PROGRESSION.md] te comment — not decompiled fresh, just surfaced into docs) plays a diagram's ending movie (`moviePlay`, looked up via `end_movie_tbl`/`movie_fileno`)
//   -> src/assets/asset_pipeline.h
// 0x6ec1a8 _StopRoutePos — [BLOCK_G_PROGRESSION.md] -08-03).** `trStUpdateDist` (`0x002105e4`) maintains three independent route targets: `_NextRoutePos`/`_SerchDirNext`, `_StopRoutePos`/`_SerchDirStop`
//   -> src/graphics/set_train_join_game_stop_trigger.h (p_stopRoutePos)
// 0x60df70 library_moviesort — [BLOCK_G_PROGRESSION.md] obal diagram 60 maps to a unique ending movie ID 12). `setMoviePermit` (`0x205998`, also pre-existing-commented) scans `library_moviesort` (`0x60df70`
// -> src/video/movie.h (kLibraryMoviesort)
// 0x6d8b54 _SetMapFlag — [BLOCK_J_RENDERING.md] 0) return; _ReadingMapFlag = 1; ReadMapStatus[param_2] = param_1; // record what this bank now holds _SetMapFlag = 1; do { result = CdPostReadFile(tag
//   -> src/sound/sound.h
// 0x6dce18 _TP_exam_sp — [BLOCK_C_MENU.md] ar1 = getOptionData(); Maxbrake_Exam = *(int*)(iVar1 + 0x40); // Load max brake threshold iVar1 = getIsDencon(); _TP_exam_sp = _T_exam_sptrain + (iVar
//   -> src/graphics/destroy_exammenu.h (_TP_exam_sp)
// 0x7583f0 layer — [README.md] Aqualead `*ImpGLES`/`*ImpUnix` platform layer against desktop EGL — this shim documents exactly the contract that layer must satisfy. 
//   -> [AQUAL]
// 0x6ec1f0 _RunPos — [BLOCK_G_PROGRESSION.md] x1a` slope, `0x1b`-`0x1d` electrified-section) and **`+0x18`, a `float` route position** (`*(float*)(samp_event+0x18) - _RunPos` / `_RunPos - *(float*
//   -> src/gamelogic/game_loop.h (GameState::runPos)
// 0x6e17fc CameraVec0 — [BLOCK_J_RENDERING.md] arate from the cab-view math** that occupies the rest of `GameViewProc` (`ViewType 0`/`1`, the existing `_MainViewRot`/`CameraVec0`/`CameraVec1` block
//   -> src/render/renderer.h
// 0x6f0530 _SectionModelTable — [BLOCK_G_PROGRESSION.md]  matching the still-present but seemingly-unused `_SectionTextureDatHead`/ `_SectionTextureDatTag`/`_SectionModelWork`/`_SectionModelTable` globals `M
//   -> src/render/renderer.h
// 0x6f0504 _TextureWork — [BLOCK_G_PROGRESSION.md] e map texture-directory chain are now resolved.** `MappingMap` (`0x1edad4`) assigns the per-line map.dat slot `[2]` to `_TextureWork`, applies `DatMap
//   -> src/render/renderer.h
// 0x6d56f0 _ViewRailTagID — [BLOCK_B_GAMELOOP.md] ot of run-start context — diagram number (`useDiaNo`), route number (`useRouteNo`), rail tag IDs (`_MainRailTagID`/`_ViewRailTagID`), initial route po
//   -> src/gamelogic/game_loop.h (GameState::viewRailTagID)
// 0x6f04c0 RouteTableMax — [BLOCK_G_PROGRESSION.md] iner match yet.** `BLOCK_J_RENDERING.md`'s live-memory trace of `GameMappingDataMap` already documented a `RouteTable`/`RouteTableMax` field pair with
//   -> src/assets/asset_pipeline.h
// 0x6f04a8 SightPtrTableMax2 — [BLOCK_J_RENDERING.md] `SightTableMax2` | 8 B | `size>>3`, same stride as `SightTable` | | `[0xc]` | `SightPtrTable2` (ptr) | | | | `[0xd]` | `SightPtrTableMax2` | 4 B | `si
//   -> src/assets/asset_pipeline.h
// 0x6ec1c0 _SerchDirStop — [BLOCK_G_PROGRESSION.md] UpdateDist` (`0x002105e4`) maintains three independent route targets: `_NextRoutePos`/`_SerchDirNext`, `_StopRoutePos`/`_SerchDirStop`, and `_StopRout
//   -> src/sound/sound.h
// 0x6d8b50 _ReadingMapFlag — [BLOCK_J_RENDERING.md]  // ... also walks GetSecTxmTbl() to confirm a matching section-texture entry exists ... if (tagID < 0) return; _ReadingMapFlag = 1; ReadMapStatus[par
//   -> src/gamelogic/game_loop.h (GameState::readingMapFlag)
// 0x6cf4c8 mcfn — [BLOCK_A_PLATFORM.md] ned debug info, not a guess). The `fno==0` call allocates exactly `0x3c4` (964) bytes and writes it via `writeMCard(mcfn, buff, 0x3c4)` — **`964` is t
//   -> src/save/save.h (save-path buffer)
// 0x6f054c _RailModelTableMax — [FEASIBILITY_REIMPLEMENTATION.md] the count-sized payload through `trRilSetModelTable`, and `trRilRendRail` checks every model short index against `_RailModelTableMax`; no known consum
//   -> src/render/renderer.h
// 0x6d30e0 _EventList — [BLOCK_G_PROGRESSION.md] event loop applies the same gate as an inclusion filter: nonzero records are skipped and only zero-gated records enter `_EventList`. `checkTaikouTrig`
//   -> src/assets/asset_pipeline.h
// 0x6cd288 handler_error — [BLOCK_A_PLATFORM.md] ) is a v-blank interrupt-style callback: on each call, if `isCountVblank` is set, increments `vblankCount` and (unless `handler_error` is set) fetches
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x61e620 ALMemCopyFunc — [BLOCK_A_PLATFORM.md] =element size, `+0x10`=count, `+0x14`=capacity; doubling-growth policy (`operator_new__` at `2×` the current capacity, `ALMemCopyFunc` copy-and-free o
//   -> src/assets/asset_pipeline.h
// 0x6dce14 _TP_exam_at — [BLOCK_C_MENU.md] ke)) goto success; } else if ((iVar3 == 2) && (Notch == 0) && (Brake == 9)) { success: Position_Set(&exam_attach, _TP_exam_at[2], _TP_exam_at[3]); Exa
//   -> src/graphics/destroy_exammenu.h (p_examAt)
// 0x6c874a JoinDebugFlag — [BLOCK_A_PLATFORM.md]  flags into globals that gate behavior seen throughout this whole doc set (e.g. `MainTask`'s `UndeadFlag`/`DebugData`/ `JoinDebugFlag`/`MenuLoopFlag` 
//   -> [DEBUG]
// 0x6f0418 _SystemTime — [BLOCK_J_RENDERING.md] apFlag` is nonzero does it spin on `_ReadingMapFlag`, toggle `MapBank`, call `GameMappingDataMap(MapBank)`, and toggle `_SystemTime` bit `0x02`. It do
//   -> src/graphics/map_init.h (MapRenderGlobals::systemTime)
// 0x6cd28c oddeven — [BLOCK_A_PLATFORM.md]  (plausibly "frame(s) repeated/dropped"). Otherwise it drives a two-phase field-parity state machine gated on a global `oddeven` flag: phase `0` flips
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6cd530 frd — [BLOCK_A_PLATFORM.md] blankCount` and (unless `handler_error` is set) fetches a tag via `voBufGetTag(voBuf)`. If the tag is null, increments `frd` (plausibly "frame(s) repe
//   -> src/gamelogic/game_loop.h (GameState::frd)
// 0x6c870c _PacketMakeEnd — [BLOCK_A_PLATFORM.md]  _DrawFrameCount = 0; _PacketMakeEnd = 1; WinSwapDB(); // display-buffer swap _PacketMakeEnd = 0; ttReadPad(); // poll controller ReadControl(); setGa
//   -> src/engine/mother_task.h (s_packetMakeEnd)
// 0x6f05a0 HwinFar — [BLOCK_J_RENDERING.md] -entry uniform SCALE position = piVar2[1..3]; // per-entry (X, Y, Z) PdbRendModelWin(HwinFar, matrix, modelIdx, _OkiModelDatHead, _SectionTextureDatHe
//   -> src/render/renderer.h
// 0x6cdafc _LastPcmCode — [BLOCK_K_SOUND.md] ListFlag`, `_PcmPlayFileListCallback` - `_GapTime` (ushort, bit 15 = end marker), `_PcmPlaySE`, `_PcmPlaySE_Channel` - `_LastPcmCode` (ushort, init `0
//   -> src/sound/sound.h
// 0x6cbe88 inkeyP_just — [BLOCK_A_PLATFORM.md] therTask` (direct call) and `DenCopyPadData`. But `DenCopyPadData` itself — despite having a complete body (copies `inkeyP_just`/ `dencon_key_buf`/`de
//   -> [STUB]
// 0x6f044c _LineName — [BLOCK_G_PROGRESSION.md] _dia_no` | Global diagram number (via Get_Glo_Dia_No) | | `train_senno` | Train selection number (via Get_TrainNo) | | `_LineName` | Current line name
//   -> src/graphics/map_init.h (MapRenderGlobals::lineName)
// 0x6dce78 _T_intro_at — [BLOCK_C_MENU.md] r genuinely oversized functions — documented at architecture level): - A `DAT_006dce34`-column, paged grid of trains (`_T_intro_at`/ `_T_intro_sp` per
//   -> src/graphics/entry_leaf_sprites.h (intro_at)
// 0x6d5804 _CameraRoll — [BLOCK_J_RENDERING.md] alue `GameViewProc`'s `ViewType==3` branch reads to adjust aspect ratio), and `+0x58`/`+0x5c` (roll start/end, feeding `_CameraRoll`). A classic two- 
//   -> src/render/renderer.h
// 0x557cd0 OSAKAB_D_IDList — [BLOCK_G_PROGRESSION.md] 0), `TOKAIDO_D_IDList` (0x16c), `YAMANOTEA_D_IDList` (0x70), `YAMANOTEB_D_IDList` (0xa4), `OSAKAA_D_IDList` (0x5c), or `OSAKAB_D_IDList` (0x4c). The `
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6e6cac BaseVector — [BLOCK_J_RENDERING.md] ing/load time), not resolved via a runtime list-membership lookup.** 3. **Camera-relative projection.** Position minus `BaseVector` (camera/reference 
//   -> src/sound/sound.h
// 0x6d30d4 _EventSoundList — [BLOCK_G_PROGRESSION.md] x1c18e4`) selects those lists for groups 0..3 and appends matching normalized `EVENT_TAG` records to `_EventGameList`, `_EventSoundList`, `_EventEffec
//   -> src/sound/sound.h
// 0x6d3144 _EventPointBack — [BLOCK_B_GAMELOOP.md] ur calls here, one per class, every single frame. It also advances the two directional lookahead cursors `_EventPoint`/`_EventPointBack` forward/backw
//   -> src/gamelogic/game_loop.h (EventState::backCursor[3])
// 0x4ed3a0 TOKAIDO_D_RailIDList — [BLOCK_G_PROGRESSION.md] e `CHUO_D_RailIDList` (0x700 bytes, 448 records, uniform family ID `0x25`), `OSAKA_D_RailIDList` (0x780, 480, `0x33`), `TOKAIDO_D_RailIDList` (0x780, 
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d5604 _MainViewRot — [BLOCK_J_RENDERING.md] e, entirely separate from the cab-view math** that occupies the rest of `GameViewProc` (`ViewType 0`/`1`, the existing `_MainViewRot`/`CameraVec0`/`Ca
//   -> src/gamelogic/game_loop.h (GameState::mainViewRot)
// 0x6e17ec CameraVec1 — [BLOCK_J_RENDERING.md] e cab-view math** that occupies the rest of `GameViewProc` (`ViewType 0`/`1`, the existing `_MainViewRot`/`CameraVec0`/`CameraVec1` block already impl
//   -> src/render/renderer.h
// 0x6dee84 loot_mapname — [BLOCK_C_MENU.md] , plausibly current-direction and reverse-direction views, or a base layer plus an overlay) and station-name labels (`loot_mapname`/`_T_loot_spmapname
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6f5a10 musicname_attach — [BLOCK_C_MENU.md] ge being bucketed into a handful of display steps; exact source range not pinned down this pass). It then builds a **`musicname_attach` alphabetic lis
//   -> src/sound/sound.h
// 0x6eb670 _DALVoice — [BLOCK_K_SOUND.md] and bit 1 (lock/hold) must be clear // -- _VoiceStatus is 8 bytes/channel if (channel ch is free) { _DALVoice[ch] = DALPlaySound(id, arg3, false, vol1
//   -> src/sound/sound.h
// 0x6d18c8 inkeyP — [BLOCK_A_PLATFORM.md]  gameplay flow. Calls `trainViewer()`, `initGradeStg`/`procGradeStg`/`exitGradeStg` ("Grade Stage"), gated on specific `inkeyP` button-bit checks. Nev
//   -> src/gamelogic/game_loop.h (GameState::inkeyP)
// 0x6d30d8 _EventEffectList — [BLOCK_G_PROGRESSION.md] hose lists for groups 0..3 and appends matching normalized `EVENT_TAG` records to `_EventGameList`, `_EventSoundList`, `_EventEffectList`, or `_EventT
//   -> src/assets/asset_pipeline.h
// 0x6ec174 _NowSection — [BLOCK_B_GAMELOOP.md] on `getStationStop(...)==1` (is the upcoming/current station a scheduled stop) — when it is, the trigger only fires if `_NowSection` has also reached/
//   -> src/sound/sound.h
// 0x6d5618 _CockpitType — [BLOCK_J_RENDERING.md] *Small bonus finding, same search**: `GameViewInit` (`0x1dc2ac`, `InitOuterView`'s caller) also resolves the source of `_CockpitType` — previously use
//   -> src/gamelogic/game_loop.h (GameState::trainHType)
// 0x6d580c ViewMacroList — [BLOCK_J_RENDERING.md]  already documented in J0's pipeline list) — not a rare/special mode, but an always-active background system. It walks `ViewMacroList`, a per-route ta
//   -> src/assets/asset_pipeline.h
// 0x6d3118 _EventTaikouPoint — [BLOCK_B_GAMELOOP.md] PointAddr`'s own switch: `0`=`_EventGamePoint`, // `1`=`_EventSoundPoint`, `2`=`_EventEffectPoint`, // `3`=`_EventTaikouPoint`, `4`=`_EventPoint`) — g
//   -> src/gamelogic/game_loop.h (EventState::cursor[3])
// 0x6cf404 _FileQueueCount — [BLOCK_G_PROGRESSION.md] l at `+0x20`, and state `2` at `+0x24`. It clears the per-file end flag, wraps the serial after 10,000, and recomputes `_FileQueueCount` from nonzero 
//   -> src/assets/asset_pipeline.h
// 0x6d3114 _EventEffectPoint — [BLOCK_B_GAMELOOP.md]  in total** // (`getEventGrpPointAddr`'s own switch: `0`=`_EventGamePoint`, // `1`=`_EventSoundPoint`, `2`=`_EventEffectPoint`, // `3`=`_EventTaikouPo
//   -> src/gamelogic/game_loop.h (EventState::cursor[2])
// 0x6ec184 _NextRoutePos — [BLOCK_G_PROGRESSION.md] n-distance overlay contract (2026-08-03).** `trStUpdateDist` (`0x002105e4`) maintains three independent route targets: `_NextRoutePos`/`_SerchDirNext`
//   -> src/graphics/set_train_join_game_stop_trigger.h (p_nextRoutePos)
// 0x4edb60 TOKAIDO_D_IDList — [BLOCK_G_PROGRESSION.md] ata. Every static stage record targets one of seven named roots: `JOIN_IDList` (0x08 bytes), `CHUOA_D_IDList` (0x130), `TOKAIDO_D_IDList` (0x16c), `YA
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f0500 _ModelWork — [BLOCK_J_RENDERING.md] load as `RouteTable` | | `[2]` | `[1]` | `_TextureWork` | map texture directory, then `DatMapping` | | `[4]` | `[2]` | `_ModelWork` | rail/model PDB d
//   -> src/render/renderer.h
// 0x6e6ce0 _WallDispLimit — [BLOCK_J_RENDERING.md] (RAIL_TAG*) if (_WallRendFlag != 0) { trRilRendWall2(...); // conditionally -- this is what _WallDispLimit // (J4's third patched constant) actually r
//   -> src/graphics/rend_map.h (g_wallDispLimit)
// 0x6f0458 _RunDir — [GAME_ENGINE_RE.md]  | RunDist | Section run distance (float, m) | | 0x6f0450 | _RunMove | Run movement (float; 0 = stopped) | | 0x6f0458 | _RunDir | Run direction (1 = f
//   -> src/graphics/map_init.h (MapRenderGlobals::runDir)
// 0x4d9060 _FileNameData — [BLOCK_G_PROGRESSION.md] parator (/ or \) if not present **`ALStreamImp::CreateTry(filename, ...)`** — Opens a file stream for reading: - Uses `_FileNameData` array indexed by
//   -> src/assets/asset_pipeline.h
// 0x6f05a8 _SysCount — [BLOCK_A_PLATFORM.md] ; // poll controller ReadControl(); setGameKey(); DenTouchJustState(); _SysCount = _SysCount + 1; DALModelDrawStart(); // kick off this frame's draw-p
//   -> src/graphics/map_init.h (MapRenderGlobals::sysCount)
// 0x6df3ec replay_states — [BLOCK_C_MENU.md]  mark the selected start/end stations; their movement is driven by two different mechanisms depending on route length (`replay_states._24_4_`, the sta
//   -> src/gamelogic/core_types.h (ReplayMenuState)
// 0x617ac8 conduct_no — [BLOCK_C_MENU.md] gram selection - checks item availability - type 0xf (Conductor): Checks item availability, sets train number from conduct_no - **case 1**: `_openproc
//   -> src/graphics/menu_task.h (conductNoAt)
// 0x6df2fc _TP_model_at — [BLOCK_C_MENU.md] ). It's a turntable-style 3D model inspector, structurally the closest sibling to PhotoMenu of the three viewers (same `_TP_model_at`/`_TP_model_sp`/ 
//   -> src/render/renderer.h
// 0x6ce564 com_mem — [BLOCK_G_PROGRESSION.md] t # Rain texture ├── common/ # Common data │ ├── common.pak # Common packed data │ ├── com_mem.dat # Common memory data │ ├── com_vram.dat # Common VR
//   -> src/assets/asset_pipeline.h
// 0x6f045c _MainRailTagID — [BLOCK_J_RENDERING.md] or/ATS (Block E) moveMap(); // advances map/route streaming position procSReplay(...); MainGameMapCheck(_MainRailTagID); GameViewProc(); // camera/vie
//   -> src/gamelogic/game_loop.h (GameState::mainRailTagID)
// 0x6e1044 replay_atarrow — [BLOCK_C_MENU.md] ship*, not the exact selector/index value that reaches `replay_choice` specifically. **Two on-screen arrow markers** (`replay_atarrow`, two `0xb4`-byt
//   -> src/gamelogic/core_types.h (startSta/endSta)
// 0x6f056c _TextureDatTag — [BLOCK_G_PROGRESSION.md] igns the per-line map.dat slot `[2]` to `_TextureWork`, applies `DatMapping`, and retains `DatGetTag(_TextureWork)` as `_TextureDatTag`: a pair-array 
//   -> src/render/renderer.h
// 0x6ce600 _FileQueueTable — [BLOCK_G_PROGRESSION.md] ng from `CdPostReadFile` (already known from `BLOCK_J_RENDERING.md`'s J4 work). `CdGetFileQueue` (`0x1aca3c`) confirms `_FileQueueTable`'s stride is e
//   -> src/assets/asset_pipeline.h
// 0x6f04b0 SightPtrTableMax — [BLOCK_J_RENDERING.md] lTableMax`, `SubRailTableMax`, `OkiTableMax`, `OkiPtrTableMax`, `RouteTableMax`, `_WallModelTableMax`, `SightTableMax`/`SightPtrTableMax` (and more) *
//   -> src/assets/asset_pipeline.h
// 0x616998 _T_loot_pointstation — [BLOCK_C_MENU.md] rchitecture level, not field-by-field) that, in one pass: - Resolves the active diagram's per-station route data from `_T_loot_pointstation` (a per-me
//   -> src/graphics/tablemenu_create.h (p_T_loot_pointstation)
// 0x6cbe14 ttRunningNum — [BLOCK_A_PLATFORM.md]  same cooperative scheduler: `puts("TASK MEMORY BROKEN")` bracketed by separator lines, with `printf(" NUMBER = %d\n", ttRunningNum)` reporting which 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6f0568 _SectionTextureDatHead — [BLOCK_J_RENDERING.md] r-entry (X, Y, Z) PdbRendModelWin(HwinFar, matrix, modelIdx, _OkiModelDatHead, _SectionTextureDatHead, 1); } while (/* -1-terminated list */); } } ```
//   -> src/render/renderer.h
// 0x567394 _ZL8saka_flg — [BLOCK_B_GAMELOOP.md] wo more special markers (`0x22`/`0x23`). - `samp_event2` scans for **track-condition** events: slope/gradient (`saka_flg`, type range `0x18`-`0x1a`) a
//   -> src/graphics/auto_run_init.h (p_sakaFlg)
// 0x6cd624 _ZL10samp_event — [BLOCK_G_PROGRESSION.md] idence available this pass wasn't clean enough to type confidently"). `AutoRun`'s two independent event-list scanners (`samp_event`/`samp_event2`) set
//   -> src/graphics/auto_run_init.h (p_sampEvent)
// 0x6cd628 _ZL11event_kyori — [BLOCK_B_GAMELOOP.md]  future deeper dive): 1. **Two independent event-list scanners**, each tracking "distance to next relevant event" (`event_kyori`/`event_kyori2`, both 
//   -> src/graphics/auto_run_init.h (p_eventKyori)
// 0x6cd62c _ZL8km_speed — [BLOCK_B_GAMELOOP.md] 8`-`0x1a`) and electrified-section (`den_flg`, "電" = electric, type range `0x1b`-`0x1d`). 2. **Target speed (`km`/`km_speed`) computed from whichever 
//   -> src/graphics/auto_run_init.h (p_kmSpeed)
// 0x6cd638 _ZL10kaizyo_flg — [BLOCK_B_GAMELOOP.md] ly.** Not pursued further this pass: the individual `DAT_001a44xx`-family tuning constants and the exact semantics of `kaizyo_flg`/`zeroret`/`samatc_f
//   -> src/graphics/auto_run_init.h (p_kaizyoFlg)
// 0x6cd644 _ZL13stop_train_no — [BLOCK_B_GAMELOOP.md]  for `judgeStopLine`/`judgeArriveTime` (`BLOCK_F_SCORE.md`), just driving a target speed instead of a score grade. `stop_train_no`/`stop_start_point` 
//   -> src/graphics/auto_run_init.h (p_stopTrainNo)
// 0x6cd64c _ZL10samatc_flg — [BLOCK_B_GAMELOOP.md] her this pass: the individual `DAT_001a44xx`-family tuning constants and the exact semantics of `kaizyo_flg`/`zeroret`/`samatc_flg`/`over_flg` — a fol
//   -> src/graphics/auto_run_init.h (p_samatcFlg)
// 0x6cd650 _ZL7zeroret — [BLOCK_B_GAMELOOP.md] rsued further this pass: the individual `DAT_001a44xx`-family tuning constants and the exact semantics of `kaizyo_flg`/`zeroret`/`samatc_flg`/`over_fl
//   -> src/graphics/auto_run_init.h (p_zeroret)
// 0x6cd654 _ZL12event_kyori2 — [BLOCK_B_GAMELOOP.md]  dive): 1. **Two independent event-list scanners**, each tracking "distance to next relevant event" (`event_kyori`/`event_kyori2`, both counted down e
//   -> src/graphics/auto_run_init.h (p_eventKyori2)
// 0x6cd658 _ZL9max_speed — [BLOCK_B_GAMELOOP.md] lot max speed, distinct from any per-event speed limit. Zeroes/initializes every flag this section names, backs up `max_speed` into `himax_speed`, get
//   -> src/graphics/auto_run_init.h (p_maxSpeed)
// 0x6cd65c _ZL11himax_speed — [BLOCK_B_GAMELOOP.md] distinct from any per-event speed limit. Zeroes/initializes every flag this section names, backs up `max_speed` into `himax_speed`, gets the initial `
//   -> src/graphics/auto_run_init.h (p_himaxSpeed)
// 0x6cd660 _ZL11samp_event2 — [BLOCK_G_PROGRESSION.md] ble this pass wasn't clean enough to type confidently"). `AutoRun`'s two independent event-list scanners (`samp_event`/`samp_event2`) settle the quest
//   -> src/graphics/auto_run_init.h (p_sampEvent2)
// 0x6cd668 _ZL8over_flg — [BLOCK_B_GAMELOOP.md] : the individual `DAT_001a44xx`-family tuning constants and the exact semantics of `kaizyo_flg`/`zeroret`/`samatc_flg`/`over_flg` — a follow-up area i
//   -> src/graphics/auto_run_init.h (p_overFlg)
// 0x5bc658 _ZL13CarLightMode2 — [BLOCK_J_RENDERING.md] n't traced further this pass (a third lighting system, distinct from both `BLOCK_D_DEPARTURE.md`'s dual `CarLightMode`/`CarLightMode2` interior system
//   -> src/render/renderer.h
// 0x5bc65c _ZL12CarLightMode — [BLOCK_J_RENDERING.md] themselves weren't traced further this pass (a third lighting system, distinct from both `BLOCK_D_DEPARTURE.md`'s dual `CarLightMode`/`CarLightMode2` 
//   -> src/render/renderer.h
// 0x6d4610 _ZZL15InFunc_CarLightiE7DispCnt — [BLOCK_D_DEPARTURE.md]  activates interior car light (sets `CarLightMode = 0` if was non-zero, triggers transition from `OutFunc_CarLight` to `InFunc_CarLight`). - `setMapDi
//   -> src/render/renderer.h
// 0x6d461c _ZZL16OutFunc_CarLightiE7DispCnt — [BLOCK_D_DEPARTURE.md]  - `InCarLight()` -- activates interior car light (sets `CarLightMode = 0` if was non-zero, triggers transition from `OutFunc_CarLight` to `InFunc_Car
//   -> src/render/renderer.h
// 0x5bfc70 _ZZL13DispBonusInfoiiE3rsp — [BLOCK_D_DEPARTURE.md] isplay via `DispStationName`. - Max frames: 0xfa (250) for type 0, 0x190 (400) for type 3. - After max: transitions to `DispBonusInfo` display. - `StS
//   -> [LOCAL]
// 0x5bfca0 _ZZL15DispStationNameiiiE3rsp — [BLOCK_G_PROGRESSION.md] ge policy remains open. | | +0x0C | 4 | `rate_display_value_0c` | Authored fallback for the station-name rate display. `DispStationName` uses it when 
//   -> [LOCAL]
// 0x6d5518 _ZZL19InProc_StationStartiE7DispCnt — [CONTEXT_DUMP.md] ust be 3; at 0 the platform force-holds `_Noch=0`. Findings: - The start-station countdown machine (`ProcStationStart`→`InProc_StationStart`, sets `St
//   -> [LOCAL]
// 0x6d551c _ZL12D_Mes_Offset — [BLOCK_D_DEPARTURE.md] nko_Etc(0)` -- plays kanko sound. - If `gameMode == 2` AND mode != 0: `InStationStatrt(0)` (shows station start sign, D_Mes_Offset = 0, StStartType = 
//   -> src/sound/sound.h
// 0x6d5520 _ZZL20OutProc_StationStartiE7DispCnt — [CONTEXT_DUMP.md] · `getGameStatus` 0x1c3d50 · `Get_Diano_Nor` 0x219d10 · `ProcStationStart` 0x1d9258 · `InProc_StationStart` 0x1d8918 · `OutProc_StationStart` 0x1d8cf8
//   -> [LOCAL]
// 0x5bfd68 _ZZL14DispTeitsuTimeiiiiiiE3rsp — [BLOCK_F_SCORE.md] ed by **`TT_Flg`** (`0`/`1`) and confirmed via `getDispData` (`0x1d9c54`): `TT_Flg==0` is a **time-based** challenge — `DispTeitsuTime` renders a `MM:
//   -> [LOCAL]
// 0x5bfda0 _ZZL20InProc_TeitsuTeisokuiE3rsp — [BLOCK_F_SCORE.md]  (`0x5bfd98`, `-1`=inactive) and calls `TeitsuTeisokuFunc[TTmode]`, a 4-entry table at `0x42a3b0` hexdumped directly: `{InProc_TeitsuTeisoku (0x1da220
//   -> [LOCAL]
// 0x6d5528 _ZL6TT_Flg — [BLOCK_F_SCORE.md] 2)`. On completing all three panels (`dispcnt==0x28`=40), fires a voice line via `SetEntryLecture` — **`0x39`** if `TT_Flg==0`, **`0x3e`** if `TT_Flg=
//   -> [REVISIT] (reviewed 2026-09-12: Address/symbol confirmed (SetTeitsuTeisokuDataTbl @0x1db65c decompiles to TT_Flg)
// 0x6d552c _ZZ11getDispDataiE9PassSpeed — [BLOCK_F_SCORE.md] lide/fade in sequentially (`dispcnt` `0-15` per panel, two `dmode` phases), each showing one of three data slots via `getDispData(0/1/2)`. On completi
//   -> src/assets/asset_pipeline.h
// 0x6d5530 _ZL6ttdtbl — [BLOCK_F_SCORE.md] e player's own recent speed, projecting an *expected arrival time* and comparing it against a stored `TargetTime` from `ttdtbl`; `TT_Flg==1` is a **sp
//   -> src/assets/asset_pipeline.h
// 0x6d5534 _ZZ11getDispDataiE8PassDiff — [BLOCK_F_SCORE.md] lide/fade in sequentially (`dispcnt` `0-15` per panel, two `dmode` phases), each showing one of three data slots via `getDispData(0/1/2)`. On completi
//   -> src/assets/asset_pipeline.h
// 0x6d5538 _ZZ11getDispDataiE11DispDataCnt — [BLOCK_F_SCORE.md] lide/fade in sequentially (`dispcnt` `0-15` per panel, two `dmode` phases), each showing one of three data slots via `getDispData(0/1/2)`. On completi
//   -> src/assets/asset_pipeline.h
// 0x6d553c _ZZ11getDispDataiE4runm — [BLOCK_F_SCORE.md] lide/fade in sequentially (`dispcnt` `0-15` per panel, two `dmode` phases), each showing one of three data slots via `getDispData(0/1/2)`. On completi
//   -> src/assets/asset_pipeline.h
// 0x6d5540 _ZZ11getDispDataiE14PassExpectTime — [BLOCK_F_SCORE.md] lide/fade in sequentially (`dispcnt` `0-15` per panel, two `dmode` phases), each showing one of three data slots via `getDispData(0/1/2)`. On completi
//   -> src/assets/asset_pipeline.h
// 0x6d5544 _ZZ11getDispDataiE10TargetTime — [BLOCK_F_SCORE.md] lide/fade in sequentially (`dispcnt` `0-15` per panel, two `dmode` phases), each showing one of three data slots via `getDispData(0/1/2)`. On completi
//   -> src/assets/asset_pipeline.h
// 0x6d5548 _ZZL20InProc_TeitsuTeisokuiE7dispcnt — [BLOCK_F_SCORE.md]  (`0x5bfd98`, `-1`=inactive) and calls `TeitsuTeisokuFunc[TTmode]`, a 4-entry table at `0x42a3b0` hexdumped directly: `{InProc_TeitsuTeisoku (0x1da220
//   -> [LOCAL]
// 0x6d554c _ZZL20InProc_TeitsuTeisokuiE5dmode — [BLOCK_F_SCORE.md]  (`0x5bfd98`, `-1`=inactive) and calls `TeitsuTeisokuFunc[TTmode]`, a 4-entry table at `0x42a3b0` hexdumped directly: `{InProc_TeitsuTeisoku (0x1da220
//   -> [LOCAL]
// 0x6d5558 _ZZL27PassPointProc_TeitsuTeisokuiE7DispCnt — [BLOCK_F_SCORE.md] sTime`/ `checkPassSpeed` are the grading functions behind this file's own "Teitsu Teisoku on-screen display" section's `PassPointProc_TeitsuTeisoku` c
//   -> [LOCAL]
// 0x6d555c _ZZL21OutProc_TeitsuTeisokuiE7dispcnt — [BLOCK_F_SCORE.md] ntry table at `0x42a3b0` hexdumped directly: `{InProc_TeitsuTeisoku (0x1da220), PassPointProc_TeitsuTeisoku (0x1da734), OutProc_TeitsuTeisoku (0x1db1c
//   -> [LOCAL]
// 0x6d5560 _ZZL21OutProc_TeitsuTeisokuiE5dmode — [BLOCK_F_SCORE.md] ntry table at `0x42a3b0` hexdumped directly: `{InProc_TeitsuTeisoku (0x1da220), PassPointProc_TeitsuTeisoku (0x1da734), OutProc_TeitsuTeisoku (0x1db1c
//   -> [LOCAL]
// 0x6055c4 _ZL7JoinDia — [BLOCK_G_PROGRESSION.md] ocal `md` stores continue mode - param != -1: sets md = param - Returns md == 1 **`checkJoinGame(int param)`** - Uses `JoinDia`, `JoinDebugFlag`, game
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d7514 _ZZL16connectionImpactiE3mde — [BLOCK_G_PROGRESSION.md] ntinue, 2=restore - param=0: set normal mode - param=1: set continue/join mode - param=2: set restore mode - Writes to `connectionImpact::mde[0xee]` *
//   -> src/gamelogic/game_loop.h (GameState::mdeConn)
// 0x6d7518 _ZZL16connectionImpactiE3cnt — [BLOCK_G_PROGRESSION.md] ntinue, 2=restore - param=0: set normal mode - param=1: set continue/join mode - param=2: set restore mode - Writes to `connectionImpact::mde[0xee]` *
//   -> [LOCAL]
// 0x6d751c _ZZL16connectionImpactiE4bkmv — [BLOCK_G_PROGRESSION.md] ntinue, 2=restore - param=0: set normal mode - param=1: set continue/join mode - param=2: set restore mode - Writes to `connectionImpact::mde[0xee]` *
//   -> [LOCAL]
// 0x6d7520 _ZZL12writeJoinEndiE5frame — [BLOCK_D_DEPARTURE.md] oinDebugFlag` is set): - If not join end station: `outFade(0x29)`, `PcmChangeVolume`, `outflg = 2`. - If join end: `writeJoinEnd::mode = 0`, `outflg =
//   -> src/gamelogic/game_loop.h (GameState::joinEndFrame)
// 0x6d7524 _ZZL12writeJoinEndiE4mode — [BLOCK_D_DEPARTURE.md] oinDebugFlag` is set): - If not join end station: `outFade(0x29)`, `PcmChangeVolume`, `outflg = 2`. - If join end: `writeJoinEnd::mode = 0`, `outflg =
//   -> src/gamelogic/game_loop.h (GameState::joinEndMode)
// 0x6d7560 _ZL6gsBack — [BLOCK_C_MENU.md]  and the scheduler picks up the next proc ### initJoinGameData (0x1e85fc) ```c void initJoinGameData(void) { memset(gsBack, 0, 0x36c); // Clear game s
//   -> src/gamelogic/game_loop.h (GameState::gsBack)
// 0x6d78cc _ZZ11setJoinGameiE8joinmode — [BLOCK_C_MENU.md]  // Clear save state backup fields ssBack._8_4_ = 0; // ... (zeros ssBack offsets 4 through 52) setJoinGame(int)::joinmode = 0; // Reset join mode to 
//   -> src/sound/sound.h
// 0x6d78d0 _ZZ11joinMapFunciE4mode — [BLOCK_D_DEPARTURE.md]  | fadeOutMapWait | Fade out wait | | 10 | ConductDoor | Conductor door | | 11 | joinMapFunc | Train coupling/join | --- ## D1: startMapFunc (mainFunc
//   -> [LOCAL]
// 0x6d78e0 _ZZL17setMoveJoinCameraiE8startpos — [BLOCK_D_DEPARTURE.md] # Mode 3: Approach Camera Movement - Increments frame. - If `frame < 0x12e` (302): - At frame 300: camera transition (setMoveJoinCamera mode 1), adjus
//   -> src/render/renderer.h
// 0x6d78f8 _ZZL17setMoveJoinCameraiE7lookpos — [BLOCK_D_DEPARTURE.md] # Mode 3: Approach Camera Movement - Increments frame. - If `frame < 0x12e` (302): - At frame 300: camera transition (setMoveJoinCamera mode 1), adjus
//   -> src/render/renderer.h
// 0x6d7910 _ZZL17setMoveJoinCameraiE6attpos — [BLOCK_D_DEPARTURE.md] # Mode 3: Approach Camera Movement - Increments frame. - If `frame < 0x12e` (302): - At frame 300: camera transition (setMoveJoinCamera mode 1), adjus
//   -> src/render/renderer.h
// 0x6d7928 _ZL11moveJoinLen — [BLOCK_D_DEPARTURE.md]  Increments frame. - If `frame < 0x12e` (302): - At frame 300: camera transition (setMoveJoinCamera mode 1), adjusts `moveJoinLen` via `RilMoveRoute`.
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d792c _ZZL17setMoveJoinCameraiE2md — [BLOCK_D_DEPARTURE.md] # Mode 3: Approach Camera Movement - Increments frame. - If `frame < 0x12e` (302): - At frame 300: camera transition (setMoveJoinCamera mode 1), adjus
//   -> src/render/renderer.h
// 0x6d7930 _ZZ11joinMapFunciE6result — [BLOCK_D_DEPARTURE.md]  | fadeOutMapWait | Fade out wait | | 10 | ConductDoor | Conductor door | | 11 | joinMapFunc | Train coupling/join | --- ## D1: startMapFunc (mainFunc
//   -> [LOCAL]
// 0x6d7934 _ZZ11joinMapFunciE5frame — [BLOCK_D_DEPARTURE.md]  | fadeOutMapWait | Fade out wait | | 10 | ConductDoor | Conductor door | | 11 | joinMapFunc | Train coupling/join | --- ## D1: startMapFunc (mainFunc
//   -> [LOCAL]
// 0x6d7938 _ZZL8gameJoiniE4mode — [BLOCK_D_DEPARTURE.md] JoinCamera mode 1), adjusts `moveJoinLen` via `RilMoveRoute`. - When `moveJoinLen < 23.0`: - `mode = 4`, initializes `gameJoin` state (hornBonusFlg=0,
//   -> [LOCAL]
// 0x6d793c _ZZL8gameJoiniE12stopBonusFlg — [BLOCK_D_DEPARTURE.md] JoinCamera mode 1), adjusts `moveJoinLen` via `RilMoveRoute`. - When `moveJoinLen < 23.0`: - `mode = 4`, initializes `gameJoin` state (hornBonusFlg=0,
//   -> [LOCAL]
// 0x6d7940 _ZZL8gameJoiniE12hornBonusFlg — [BLOCK_D_DEPARTURE.md] JoinCamera mode 1), adjusts `moveJoinLen` via `RilMoveRoute`. - When `moveJoinLen < 23.0`: - `mode = 4`, initializes `gameJoin` state (hornBonusFlg=0,
//   -> [LOCAL]
// 0x6d7944 _ZZL8gameJoiniE6endret — [BLOCK_D_DEPARTURE.md] JoinCamera mode 1), adjusts `moveJoinLen` via `RilMoveRoute`. - When `moveJoinLen < 23.0`: - `mode = 4`, initializes `gameJoin` state (hornBonusFlg=0,
//   -> [LOCAL]
// 0x6d7948 _ZZL15writeJoinResultiiE7initflg — [BLOCK_D_DEPARTURE.md] eJoinLen < 23.0`: - `mode = 4`, initializes `gameJoin` state (hornBonusFlg=0, stopBonusFlg=0, endret=0, mode=0). - `writeJoinResult` state reset. - `s
//   -> [LOCAL]
// 0x6d794c _ZZL15writeJoinResultiiE9chainwait — [BLOCK_D_DEPARTURE.md] eJoinLen < 23.0`: - `mode = 4`, initializes `gameJoin` state (hornBonusFlg=0, stopBonusFlg=0, endret=0, mode=0). - `writeJoinResult` state reset. - `s
//   -> [LOCAL]
// 0x6d7950 _ZZL15writeJoinResultiiE9writewait — [BLOCK_D_DEPARTURE.md] eJoinLen < 23.0`: - `mode = 4`, initializes `gameJoin` state (hornBonusFlg=0, stopBonusFlg=0, endret=0, mode=0). - `writeJoinResult` state reset. - `s
//   -> [LOCAL]
// 0x6d7954 _ZZL15writeJoinResultiiE5frame — [BLOCK_D_DEPARTURE.md] eJoinLen < 23.0`: - `mode = 4`, initializes `gameJoin` state (hornBonusFlg=0, stopBonusFlg=0, endret=0, mode=0). - `writeJoinResult` state reset. - `s
//   -> [LOCAL]
// 0x6d7958 _ZZL15writeJoinResultiiE6outflg — [BLOCK_D_DEPARTURE.md] eJoinLen < 23.0`: - `mode = 4`, initializes `gameJoin` state (hornBonusFlg=0, stopBonusFlg=0, endret=0, mode=0). - `writeJoinResult` state reset. - `s
//   -> [LOCAL]
// 0x6d7b08 _ZL13replayDataNow — [BLOCK_G_PROGRESSION.md] *: `setReplayTimeData` (`0x?`, called with `param_2 == -1`) overwrites this exact same 4 bytes with a **pointer** to a `replayDataNow`/`replayGrpData`
//   -> src/assets/asset_pipeline.h
// 0x6d7b0c _ZL13replayDataEnd — [BLOCK_B_GAMELOOP.md] rake` — plus a pointer (`+0x6c`) to the actual **6000-frame** per-frame data buffer (`replayDataTop`/`replayDataNow`/`replayDataEnd`). - **Mode `1` (s
//   -> src/assets/asset_pipeline.h
// 0x6d7b10 _ZL8nowframe — [BLOCK_B_GAMELOOP.md] 1 - **replayProc()** (0x1ec794): If GameCondition bit1 is NOT set and replayFunc!=null, calls replayFunc and increments nowframe - **mainMap()** (0x1e
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d7b14 _ZL13replayDataTop — [BLOCK_B_GAMELOOP.md] RoutePos`), initial `Notch`/`Brake` — plus a pointer (`+0x6c`) to the actual **6000-frame** per-frame data buffer (`replayDataTop`/`replayDataNow`/`re
//   -> src/assets/asset_pipeline.h
// 0x6d7b18 _ZL13replayGrpData — [BLOCK_G_PROGRESSION.md] eData` (`0x?`, called with `param_2 == -1`) overwrites this exact same 4 bytes with a **pointer** to a `replayDataNow`/`replayGrpData` record instead 
//   -> src/assets/asset_pipeline.h
// 0x6d8994 _ZL8useDiaNo — [BLOCK_B_GAMELOOP.md] -byte (`0x70`) headers (indexed `groupIdx * 0x70`), each holding a snapshot of run-start context — diagram number (`useDiaNo`), route number (`useRout
//   -> src/sound/sound.h
// 0x6d8998 _ZL10useRouteNo — [BLOCK_B_GAMELOOP.md] ndexed `groupIdx * 0x70`), each holding a snapshot of run-start context — diagram number (`useDiaNo`), route number (`useRouteNo`), rail tag IDs (`_Ma
//   -> src/sound/sound.h
// 0x6d899c _ZL10replayMode — [BLOCK_H_WINLOSE.md] s), purely for the brief "here's your approach to the station" instant-replay clip shown by `shortReplayMapFunc`. - **`replayMode == 1` (recording — t
//   -> src/gamelogic/game_loop.h (GameState::replayMode)
// 0x6d89a4 _ZL10replayFunc — [BLOCK_B_GAMELOOP.md] eckOnGameSp()** (0x1d1a7c): Returns DAT_006d4ba4==1 - **replayProc()** (0x1ec794): If GameCondition bit1 is NOT set and replayFunc!=null, calls replay
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6defd8 _ZL9arrow_flg — [BLOCK_C_MENU.md]  positioned from its own attach table. - Builds a progress **arrow** indicator (`_T_loot_sparrow`, position gated by `arrow_flg`) showing where along 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6df038 _ZL10nameen_flg — [BLOCK_C_MENU.md] elected run starts/ends. - Tracks per-station-slot "name used" flags in two parallel bitmap-style arrays (`name_flg`/`nameen_flg`, 10 slots each per r
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6df188 _ZL8name_flg — [BLOCK_C_MENU.md]  line the selected run starts/ends. - Tracks per-station-slot "name used" flags in two parallel bitmap-style arrays (`name_flg`/`nameen_flg`, 10 slots
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6df250 _ZL7stenflg — [_extract_block_c.md] timeout; state 8 = complete | | 0x1ef590 | GameGo | Route start: clears station grades (unless continue slot 1), resets stenflg, calls InitTimeFlg(par
//   -> src/gamelogic/game_loop.h (GameState::stenflg)
// 0x61e488 _ZZ13_putmenumove0P7_menuwkE12point_sprite — [BLOCK_C_MENU.md] 868` | `_putmenuclose0` (`0x21e738`) | close | | `0x61686c` | `_putmenunomove0` (`0x21bffc`) | nomove | | `0x616870` | `_putmenumove0` (`0x21c1e4`) | 
//   -> [LOCAL]
// 0x61e498 _ZZ21Entry_MenuArrowSpriteiiiiiiE3rsp — [BLOCK_C_MENU.md] ed structures verbatim — `menu_entrytable` (per-type sprite/row counts) and the `command_attach`/`Entrytable_Addrget`/ `Entry_MenuArrowSprite` sprite-
//   -> src/render/renderer.h
// 0x6f5890 _ZZL21Pmenu_Arrow_Move_ProcvE7aro_cnt — [BLOCK_B_GAMELOOP.md] inkage functions, same Ghidra symbol-resolution limitation already documented elsewhere this session for `DispDiaNo`/`Pmenu_Arrow_Move_Proc` — not dir
//   -> [LOCAL]
// 0x6f59c0 _ZZ13_putmenumove0P7_menuwkE9point_cnt — [BLOCK_C_MENU.md] 868` | `_putmenuclose0` (`0x21e738`) | close | | `0x61686c` | `_putmenunomove0` (`0x21bffc`) | nomove | | `0x616870` | `_putmenumove0` (`0x21c1e4`) | 
//   -> [LOCAL]
// 0x6f59c4 _ZZ17_putmenuselerror0P7_menuwkE5ret_x — [BLOCK_C_MENU.md]  | `_putmenumove0` (`0x21c1e4`) | move | | `0x616874` | `_putmenuseldecide0` (`0x21caac`) | seldecide | | `0x616878` | `_putmenuselerror0` (`0x21d858`
//   -> src/sound/sound.h
// 0x6f59c8 _ZZ17_putmenuselerror0P7_menuwkE5ret_y — [BLOCK_C_MENU.md]  | `_putmenumove0` (`0x21c1e4`) | move | | `0x616874` | `_putmenuseldecide0` (`0x21caac`) | seldecide | | `0x616878` | `_putmenuselerror0` (`0x21d858`
//   -> src/sound/sound.h
// 0x72fd40 _ZGVZNK18ALBlendModePropImp14GetItemCaptionEPK12ALPropSetImpjE12BlendCaption — [BLOCK_J_RENDERING.md] hored AMT channel index. `ALEulerRotOrderPropImp` closes the first scalar: `GetItemCount` (`0x24f860`) returns six and `GetItemCaption` (`0x24f864`) p
//   -> [AQUAL]
// 0x72fd58 _ZGVZNK23ALColorOperationPropImp14GetItemCaptionEPK12ALPropSetImpjE16OperationCaption — [BLOCK_J_RENDERING.md] hored AMT channel index. `ALEulerRotOrderPropImp` closes the first scalar: `GetItemCount` (`0x24f860`) returns six and `GetItemCaption` (`0x24f864`) p
//   -> [AQUAL]
// 0x73bd78 _ZGVZN14ALMixingPadImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73bdac _ZGVZN13ALProxyPadImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x74e404 _ZL7Factory — [BLOCK_G_PROGRESSION.md]  if needed - Calls stream's open/read/decode methods - Adds to `ALShareList` `ALArchiveImp::CreateTry(ALStreamImp*)` — Factory: - Gets file type from 
//   -> [AQUAL]
// 0x752dd8 _ZGVZN20ALTableControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> src/assets/asset_pipeline.h
// 0x6c7c80 _ZL11draw_s_time — [BLOCK_A_PLATFORM.md] ra function to decompile, callers or no callers. Consistent with the already-established `isStrFileInit`/`debug_check`/`draw_s_time` pattern of stripp
//   -> [DEBUG]
// 0x6c7f68 _ZL9DrawFrame — [BLOCK_G_PROGRESSION.md] onymous byte regions) and the `framePtr0`/`framePtr1` self-pointer computation (its exact target formula, `matrixData + DrawFrame*8 - 0x28`, wasn't in
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6c7f6c _ZL7volLeft — [BLOCK_K_SOUND.md] Play(player, sound, (float)(volLeft + volRight) * SCALE_CONST, DEFAULT_PARAM); float pan = (volLeft == volRight) ? DEFAULT_PARAM : (float)(volRight - 
//   -> src/graphics/init_view_volume_vec.h (volLeft)
// 0x6c7f7c _ZL8volRight — [BLOCK_K_SOUND.md] , sound, (float)(volLeft + volRight) * SCALE_CONST, DEFAULT_PARAM); float pan = (volLeft == volRight) ? DEFAULT_PARAM : (float)(volRight - volLeft) / 
//   -> src/graphics/init_view_volume_vec.h (volRight)
// 0x6c8760 _ZL8TaskList — [BLOCK_A_PLATFORM.md]  represented in Ghidra as `DGF_DALUpdaterCommand`: | Offset | Field | Evidence | |---|---|---| | `+0x00` | pointer to `TaskList[task_id]` | `ttStartTa
//   -> src/assets/asset_pipeline.h
// 0x6c8b60 _ZL16ModelCommandList — [BLOCK_J_RENDERING.md]  dropping the command, it falls back to **`std::vector<DALModelCommand>::_M_emplace_back_aux`** on a named global (`ModelCommandList`) — a dynamically
//   -> src/render/renderer.h
// 0x6c8bc0 _ZL17SpriteCommandList — [BLOCK_J_RENDERING.md] + template instantiation, not a placeholder), and its "append in place" fast path does a field-by-field copy ending in `SpriteCommandList._4_4_ += 0x4
//   -> src/render/renderer.h
// 0x6cbdf4 _ZZL18SetAfterUpdateFuncPvE7hidecnt — [FEASIBILITY_REIMPLEMENTATION.md] ) | **Lifecycle and frame-boundary rules traced** | `ttStartTask`/`ttStopTask`/`ttCountTask`, `DALUpdaterExecCommand`, `SetAfterUpdateFunc`, `ttDelayT
//   -> src/sound/sound.h
// 0x6cbdf8 _ZZL18SetAfterUpdateFuncPvE9hideframe — [FEASIBILITY_REIMPLEMENTATION.md] ) | **Lifecycle and frame-boundary rules traced** | `ttStartTask`/`ttStopTask`/`ttCountTask`, `DALUpdaterExecCommand`, `SetAfterUpdateFunc`, `ttDelayT
//   -> src/sound/sound.h
// 0x4dc668 _ZL21_StationEventTbl_Kaze — [BLOCK_G_PROGRESSION.md] able. The station initializer `trStInitMainStationTable` (`0x20ed5c`) consumes the normalized `_EventList`, the static `_StationEventTbl_Kaze` from `G
//   -> src/assets/asset_pipeline.h
// 0x4dc6c0 _ZL10trainSeDat — [BLOCK_K_SOUND.md] -tap volume scale; values 19/20 select the alternate rail-tap meter copy size. The two remaining words in the 20-byte `trainSeDat` records are now bou
//   -> src/sound/sound.h
// 0x4dcf54 _ZL20_StageDataTable_join — [BLOCK_G_PROGRESSION.md] x3a` full-corpus refinement (2026-08-03).** The complete static stage-data symbols `_StageDataTable_chuo` (2 records), `_StageDataTable_join` (1), `_S
//   -> src/assets/asset_pipeline.h
// 0x4dce3c _ZL13schedulejoin0 — [BLOCK_G_PROGRESSION.md] il. **Schedule payload corpus census (2026-08-02).** The ELF contains 63 aligned static `schedule*` arrays, including `schedulejoin0`, `schedule_Tok_C
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6cbe60 _ZL21debugStationName_join — [BLOCK_J_RENDERING.md] x28-byte view omitted the final word at `+0x28`. Across all 78 records that word is one of five line-family BSS slots: `debugStationName_join` (`0x006
//   -> [DEBUG]
// 0x4ed2a4 _ZL21_StageDataTable_tokai — [BLOCK_G_PROGRESSION.md] static stage-data symbols `_StageDataTable_chuo` (2 records), `_StageDataTable_join` (1), `_StageDataTable_osaka` (4), `_StageDataTable_tokai` (3), an
//   -> src/assets/asset_pipeline.h
// 0x6cbe68 _ZL22debugStationName_tokai — [BLOCK_J_RENDERING.md] `+0x28`. Across all 78 records that word is one of five line-family BSS slots: `debugStationName_join` (`0x006cbe60`), `debugStationName_tokai` (`0x00
//   -> [DEBUG]
// 0x4df188 _ZL17schedule_Tok_COND — [BLOCK_G_PROGRESSION.md] ayload corpus census (2026-08-02).** The ELF contains 63 aligned static `schedule*` arrays, including `schedulejoin0`, `schedule_Tok_COND`, and the li
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x50fc5c _ZL24_StageDataTable_yamanote — [BLOCK_G_PROGRESSION.md] DataTable_chuo` (2 records), `_StageDataTable_join` (1), `_StageDataTable_osaka` (4), `_StageDataTable_tokai` (3), and `_StageDataTable_yamanote` (4) 
//   -> src/assets/asset_pipeline.h
// 0x6cbe70 _ZL25debugStationName_yamanote — [BLOCK_J_RENDERING.md] is one of five line-family BSS slots: `debugStationName_join` (`0x006cbe60`), `debugStationName_tokai` (`0x006cbe68`), `debugStationName_yamanote` (`0
//   -> [DEBUG]
// 0x52edc4 _ZL20_StageDataTable_chuo — [BLOCK_G_PROGRESSION.md]  the primary instances. **Stage `+0x3a` full-corpus refinement (2026-08-03).** The complete static stage-data symbols `_StageDataTable_chuo` (2 record
//   -> src/assets/asset_pipeline.h
// 0x6cbe78 _ZL21debugStationName_chuo — [BLOCK_J_RENDERING.md] StationName_join` (`0x006cbe60`), `debugStationName_tokai` (`0x006cbe68`), `debugStationName_yamanote` (`0x006cbe70`), `debugStationName_chuo` (`0x006
//   -> [DEBUG]
// 0x5573bc _ZL21_StageDataTable_osaka — [BLOCK_G_PROGRESSION.md] (2026-08-03).** The complete static stage-data symbols `_StageDataTable_chuo` (2 records), `_StageDataTable_join` (1), `_StageDataTable_osaka` (4), `_
//   -> src/assets/asset_pipeline.h
// 0x6cbe80 _ZL22debugStationName_osaka — [BLOCK_J_RENDERING.md] tionName_tokai` (`0x006cbe68`), `debugStationName_yamanote` (`0x006cbe70`), `debugStationName_chuo` (`0x006cbe78`), or `debugStationName_osaka` (`0x00
//   -> [DEBUG]
// 0x50fbf0 _ZL18sigAnimTbl_tokaido — [BLOCK_G_PROGRESSION.md] 6]`) with `model_id` at `+0x00` and a negative model ID terminator. The ELF has three populated static list instances: `sigAnimTbl_tokaido` at `0x0050
//   -> src/assets/asset_pipeline.h
// 0x52ebe4 _ZL18yamanote_movemodel — [BLOCK_J_RENDERING.md] stances were checked at their `+0x28` pointers: join, Chuo, Osaka, and Tokaido are NULL; Yamanote points to the 8-byte `yamanote_movemodel` object, wh
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x557350 _ZL15sigAnimTbl_chuo — [BLOCK_G_PROGRESSION.md] D terminator. The ELF has three populated static list instances: `sigAnimTbl_tokaido` at `0x0050fbf0` (eight records), `sigAnimTbl_chuo` at `0x0055735
//   -> src/assets/asset_pipeline.h
// 0x5671dc _ZL16sigAnimTbl_osaka — [BLOCK_G_PROGRESSION.md] c list instances: `sigAnimTbl_tokaido` at `0x0050fbf0` (eight records), `sigAnimTbl_chuo` at `0x00557350` (eight), and `sigAnimTbl_osaka` at `0x005671
//   -> src/assets/asset_pipeline.h
// 0x6cbe28 _ZL16mainGameDataAddr — [BLOCK_G_PROGRESSION.md] ts `nextStation = nowStation + 1` --- ## G2: Game Data Structure ### Game Data Pointer **`getGameData()`** returns `mainGameDataAddr` (global) — point
//   -> src/assets/asset_pipeline.h
// 0x6cbe2c _ZL16readGameDataAddr — [BLOCK_G_PROGRESSION.md] ata_ptr | Pointer to game data structure | `setGameData(int station)` iterates stAllData, sets `mainGameDataAddr` and `readGameDataAddr` from `stAllDa
//   -> src/assets/asset_pipeline.h
// 0x6cbe34 _ZL20changeReadGameDataNo — [BLOCK_G_PROGRESSION.md] ay of station data (4 ints per entry, indexed by station) | | `changeGameDataNo` | Current game data change number | | `changeReadGameDataNo` | Read g
//   -> src/assets/asset_pipeline.h
// 0x6cbe38 _ZL9stAllData — [FEASIBILITY_REIMPLEMENTATION.md] ath follows static `+0x20` and `+0x24` only; `getGameDataToStName` and `getStNameNo` use the separate `stChainData`/`stAllData` runtime structures and
//   -> src/assets/asset_pipeline.h
// 0x6cbe3c _ZL10stationMax — [BLOCK_G_PROGRESSION.md] tation_flags | Station flags/mode — set by `p2` | | +0x10 | 4 | max_end_station | Maximum end station (-1 = use global `stationMax`) — set by `p3`; **
//   -> src/gamelogic/game_loop.h (GameState::stAllStationMax)
// 0x6cbe50 _ZL11stChainData — [FEASIBILITY_REIMPLEMENTATION.md] GameData` path follows static `+0x20` and `+0x24` only; `getGameDataToStName` and `getStNameNo` use the separate `stChainData`/`stAllData` runtime str
//   -> src/assets/asset_pipeline.h
// 0x6cc640 _ZL2db — [BLOCK_J_RENDERING.md]  "DAT\0" type=4 0x00000030 0x000b6110 _MapWork[1] header: 64 41 54 00 04 00 00 00 38 e0 03 db 70 60 0b 00 ... "dAT\0" type=4 0xdb03e038 0x000b6070 ```
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6cc990 _ZL12ucPhotoCount — [BLOCK_A_PLATFORM.md] the original PS2 hardware. Decompiling confirms these are fully stubbed: `ttInitSnapShot` only resets a frame counter (`ucPhotoCount = 0`), and `ttSna
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6cca60 _ZL7command — [ROUTE_PLAYTEST.md] difying it. 3. When `GameCondition == 1` and `StaStart == 4`, immediately send Return to pause. 4. Decide the departure command while paused; resume o
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6cd670 _ZL7bgunity — [BLOCK_J_RENDERING.md] rred from code. `GetAreaPacTbl()` resolves through a genuinely deep chain (`readGameDataAddr` → `GetBgMapTimeMode` → a `bgunity`/per-station-condition
//   -> src/render/bg_renderer.h (bgstate::bgunity)
// 0x6cd6b4 _ZZ6BgRendvE4roty — [BLOCK_J_RENDERING.md] fore rendering, not the render itself — consistent with typical update-then-render frame structure. **Also checked**: `BgRend()` (`0x1a53b4`, called f
//   -> [LOCAL]
// 0x567de8 _ZL13playlistSeVol — [BLOCK_K_SOUND.md] hort, bit 15 = end marker), `_PcmPlaySE`, `_PcmPlaySE_Channel` - `_LastPcmCode` (ushort, init `0xffff`), `se_endflag`, `playlistSeVol`, `PcmVoice` - `
//   -> src/sound/sound.h
// 0x6cdac0 _ZL11_BgmEndFlag — [BLOCK_K_SOUND.md] ce` (loads PCM data, creates an `ALSoundPlayerImp`) → `ALVoice::IsPlay` polling via `DALUpdaterAdd(PcmWaitFunc)` → `_BgmEndFlag` set on completion → `
//   -> src/sound/sound.h
// 0x6cdaf8 _ZL16_PcmPlayFileList — [BLOCK_K_SOUND.md] EndFlag` set on completion → `PcmWaitFunc` counts down 9999 frames before self-removing. - **PCM playlist manager**: `_PcmPlayFileList` linked list, 8
//   -> src/sound/sound.h
// 0x6cdb00 _ZL20_PcmPlayFileListFlag — [BLOCK_K_SOUND.md] lly wins backend selection on this hardware. ### Data Structures Already Known - `_BgmEndFlag`, `_PcmPlayFileList`, `_PcmPlayFileListFlag`, `_PcmPlayF
//   -> src/sound/sound.h
// 0x6cdb04 _ZL24_PcmPlayFileListCallback — [BLOCK_K_SOUND.md] tion on this hardware. ### Data Structures Already Known - `_BgmEndFlag`, `_PcmPlayFileList`, `_PcmPlayFileListFlag`, `_PcmPlayFileListCallback` - `_G
//   -> src/sound/sound.h
// 0x6cdb08 _ZL8_GapTime — [BLOCK_K_SOUND.md] ata Structures Already Known - `_BgmEndFlag`, `_PcmPlayFileList`, `_PcmPlayFileListFlag`, `_PcmPlayFileListCallback` - `_GapTime` (ushort, bit 15 = en
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6cdb0c _ZL10_PcmPlaySE — [BLOCK_K_SOUND.md] g`, `_PcmPlayFileList`, `_PcmPlayFileListFlag`, `_PcmPlayFileListCallback` - `_GapTime` (ushort, bit 15 = end marker), `_PcmPlaySE`, `_PcmPlaySE_Chann
//   -> src/sound/sound.h
// 0x6cdb10 _ZL18_PcmPlaySE_Channel — [BLOCK_K_SOUND.md] ileList`, `_PcmPlayFileListFlag`, `_PcmPlayFileListCallback` - `_GapTime` (ushort, bit 15 = end marker), `_PcmPlaySE`, `_PcmPlaySE_Channel` - `_LastPc
//   -> src/sound/sound.h
// 0x6cdb14 _ZL10se_endflag — [BLOCK_K_SOUND.md] `_GapTime` (ushort, bit 15 = end marker), `_PcmPlaySE`, `_PcmPlaySE_Channel` - `_LastPcmCode` (ushort, init `0xffff`), `se_endflag`, `playlistSeVol`, 
//   -> src/sound/sound.h
// 0x6cdb40 _ZL5sbuff — [BLOCK_K_SOUND.md] Voice`). - **BGM RPC protocol**: a trivial shared-buffer setter, not a real IPC mechanism — `BgmRpc(int,int,int)` is `sbuff = param_2; DAT_006cdb44 = 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6cdb80 _ZL8mdglobal — [BLOCK_C_MENU.md] ly "loading" vs "displaying/current"). **`procBgPic`** drives up to **6 parallel background-picture slots** (`automd`/`mdglobal` arrays), each running
//   -> src/render/bg_renderer.h (bgstate::g_mdglobal)
// 0x6cdfd0 _ZL6automd — [BLOCK_C_MENU.md]  (plausibly "loading" vs "displaying/current"). **`procBgPic`** drives up to **6 parallel background-picture slots** (`automd`/`mdglobal` arrays), eac
//   -> src/render/bg_renderer.h (bgstate::g_automd)
// 0x6ce060 _ZL7mdprocF — [BLOCK_C_MENU.md] es via `entryBgPicFunc(state, onFunc, procFunc, offFunc)` — three callback function pointers per state, populating the `mdprocF` dispatch table `procB
//   -> src/render/bg_renderer.h (bgstate::g_mdprocF)
// 0x6ce160 _ZL10choicemenu — [BLOCK_C_MENU.md]  0), then: ### ChoiceMenu — general-purpose grid selection popup, new/previously undocumented Found via the original `choicemenu.cpp` C++ symbol famil
//   -> src/menu/circle_square_menu.h (cs::pool)
// 0x6ce1e0 _ZL8HwinSpBg — [BLOCK_C_MENU.md] ed background *images* shown on menu screens, not decoration. **`com_initBgPic`** opens a dedicated rendering window (`HwinSpBg = WinOpen(3)`, `CRopen
//   -> src/render/renderer.h
// 0x567e20 _ZZ10initBgWordvE3rsp — [BLOCK_C_MENU.md] ve background glyph animation, new/previously undocumented Found via the original `com_bgword.cpp` C++ symbol family (`initBgWord`/`procBgWord`/`onBgW
//   -> [LOCAL]
// 0x6ce4e8 _ZL9bgwordman — [BLOCK_C_MENU.md] y respawning while active — the kind of drifting-symbol ambient effect common behind menu screens. **State machine** (`bgwordman._0_4_`): `0`=off (the
//   -> src/render/bg_renderer.h (bgstate::g_bgwordman)
// 0x567e50 _ZZ8inCreditvE3rsp — [BLOCK_C_MENU.md] ds `optiondata+0x48` (**`autosave_enabled`**, see `BLOCK_A_PLATFORM.md`) and branches: if OFF, shows a credit display (`inCredit()`) and reopens the c
//   -> [LOCAL]
// 0x6ce4f8 _ZL9creditput — [BLOCK_C_MENU.md] e odometer**, one digit-sprite object per decimal place (`DAT_006ce528`/`_52c`/`_530`/.../`_544`, 8 slots total). - **`creditput` states**: `2` = fade
//   -> src/gamelogic/game_loop.h (GameState::creditput)
// 0x567eb0 _ZZL8__msgputP8_explmsgE1p — [BLOCK_C_MENU.md] ssic marquee/ticker-tape loop, not a one-shot reveal. `4`=fade-out (alpha ramps back down, then returns to `1`). - **`__msgput(_explmsg*)`** is the ac
//   -> [LOCAL]
// 0x567f00 _ZZL8__msgputP8_explmsgE2sp — [BLOCK_C_MENU.md] ssic marquee/ticker-tape loop, not a one-shot reveal. `4`=fade-out (alpha ramps back down, then returns to `1`). - **`__msgput(_explmsg*)`** is the ac
//   -> [LOCAL]
// 0x6ce548 _ZL7explmsg — [BLOCK_C_MENU.md]  procExplainMsg — a scrolling hint-text ticker, `procExplainMsg` decompiled ```c void entryExplainMsg(int param_1) { explmsg = 2; // Set to "appearing
//   -> src/gamelogic/game_loop.h (GameState::explmsg)
// 0x6ce56c _ZL9_font_txm — [BLOCK_A_PLATFORM.md] ` (all zero-caller, confirmed via `xrefs`): `crGetDebugWindow()` (`return HcrWinDebug;`), `crCheckDebugFont()` (`return _font_txm != 0 && HcrWinDebug 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6ce570 _ZL11HcrWinDebug — [BLOCK_A_PLATFORM.md] inding Three tiny functions from `crdebug.cpp` (all zero-caller, confirmed via `xrefs`): `crGetDebugWindow()` (`return HcrWinDebug;`), `crCheckDebugFo
//   -> src/render/renderer.h
// 0x6ce580 _ZZL9debugProcvE8framecnt — [BLOCK_A_PLATFORM.md] `crGetDebugWindow()` (`return HcrWinDebug;`), `crCheckDebugFont()` (`return _font_txm != 0 && HcrWinDebug != 0;`), and `debugProc()` (an infinite `fra
//   -> [LOCAL]
// 0x6ce584 _ZL6entry1 — [BLOCK_A_PLATFORM.md] `R = 0x3fff00`, full volume). `initEntry1` is a fourth instance of the free-then-reallocate generic pool pattern (`"1 entry1"` tag), this one type-tag
//   -> src/gamelogic/game_loop.h (GameState::entry1)
// 0x6cf49c _ZZ15checkMCardExistvE3mde — [BLOCK_A_PLATFORM.md] calls saveGameData, checks memory card status - [0x1ad3f8] getMCardStatus: Returns memory card status code - [0x1ad430] checkMCardExist: Decompiled, f
//   -> [LOCAL]
// 0x6cf4a0 _ZZ10checkMCardvE3mde — [BLOCK_A_PLATFORM.md] ependent instances of in the `Den` mascon controller subsystem, now confirmed in the save subsystem too. - [0x1ad450] checkMCard, [0x1ad480] checkMCar
//   -> [LOCAL]
// 0x6cf4a4 _ZZ13checkMCardDirPciE3mde — [BLOCK_A_PLATFORM.md] n the `Den` mascon controller subsystem, now confirmed in the save subsystem too. - [0x1ad450] checkMCard, [0x1ad480] checkMCardDir: Found via a ReVa 
//   -> [LOCAL]
// 0x6cf4a8 _ZZ12makeMCardDirPcE3mde — [BLOCK_A_PLATFORM.md] g) short-circuits straight to `mde=3`, an error state. - **`McmSaveDir`** (`0x1adda0`) — creates the save directory (`makeMCardDir("/")`) on the memor
//   -> [LOCAL]
// 0x6cf4c4 _ZZ10writeMCardPcS_iE3mde — [BLOCK_A_PLATFORM.md] s own retained debug info, not a guess). The `fno==0` call allocates exactly `0x3c4` (964) bytes and writes it via `writeMCard(mcfn, buff, 0x3c4)` — *
//   -> [LOCAL]
// 0x6cf4d0 _ZL4icon — [BLOCK_G_PROGRESSION.md]  # Camera animation files ├── mcard/ # Memory card │ └── icon01.ico # Memory card icon ├── tref/ # Texture references │ ├── effall_pdb.dat # Effect po
//   -> [REVISIT] (reviewed 2026-09-12: Clean-room GameState::icon (game_loop.h:392) exists; original freeIconData 0x1ad)
// 0x6cf4d4 _ZZ8saveIconiE4init — [BLOCK_A_PLATFORM.md] status: `mde=0x17` (23, an error display state). - **`McmSaveIcon`** (`0x1add0c`) — saves a memory-card icon via `saveIcon(fno)`, looping `fno` 0→1 (*
//   -> [LOCAL]
// 0x6cf4d8 _ZZ8saveIconiE4buff — [BLOCK_A_PLATFORM.md] status: `mde=0x17` (23, an error display state). - **`McmSaveIcon`** (`0x1add0c`) — saves a memory-card icon via `saveIcon(fno)`, looping `fno` 0→1 (*
//   -> [LOCAL]
// 0x6cf558 _ZL3mde — [BLOCK_A_PLATFORM.md] ng the name-collision risk since these were plain `FUN_` addresses, not overloaded class methods). Full table, `mde` = index: | mde | Function | mde |
//   -> [REVISIT] (reviewed 2026-09-12: Clean-room GameState::mde (game_loop.h:1053) + CardCheckState::mde (core_types.h)
// 0x6cf564 _ZZL10McmSaveAskvE3seF — [BLOCK_A_PLATFORM.md] ate via memcheck - [0x1ad604] saveGameData: Serializes save payload, Base64 encodes, stores in SaveReg.xml - [0x1ada34] McmSaveAsk: Save-wizard step 1
//   -> [LOCAL]
// 0x6cf568 _ZZL10McmSaveAskvE4wait — [BLOCK_A_PLATFORM.md] ate via memcheck - [0x1ad604] saveGameData: Serializes save payload, Base64 encodes, stores in SaveReg.xml - [0x1ada34] McmSaveAsk: Save-wizard step 1
//   -> [LOCAL]
// 0x6cf56c _ZL8funcType — [BLOCK_A_PLATFORM.md] ckMCardExist()`, and — once a short `wait` countdown elapses — advances `mde` to `0x19` (25, or `-2` for a special `funcType==3` case) on confirm, or 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6cf570 _ZZL10McmLoadAskvE3seF — [BLOCK_A_PLATFORM.md] `0x1adcc4`) | | 0x09 | `McmALAsk` | 0x16 | `McmEnd` | | 0x0A | `McmChange` | 0x17 | `McmChange` | | 0x0B | `McmLoadAsk` (`0x1adab8`) | 0x18 | `McmChan
//   -> [LOCAL]
// 0x6cf574 _ZZL10McmLoadAskvE4wait — [BLOCK_A_PLATFORM.md] `0x1adcc4`) | | 0x09 | `McmALAsk` | 0x16 | `McmEnd` | | 0x0A | `McmChange` | 0x17 | `McmChange` | | 0x0B | `McmLoadAsk` (`0x1adab8`) | 0x18 | `McmChan
//   -> [LOCAL]
// 0x6cf578 _ZZL12McmFormatAskvE3seF — [BLOCK_A_PLATFORM.md] adc3c`) | 0x0F | `McmChange` | | 0x03 | `McmChange` (`0x1adba8`) | 0x10 | `McmSaveAsk` (`0x1ada34`) | | 0x04 | `McmFormatAsk` (`0x1adb24`) | 0x11 | `M
//   -> [LOCAL]
// 0x6cf57c _ZZL12McmFormatAskvE4wait — [BLOCK_A_PLATFORM.md] adc3c`) | 0x0F | `McmChange` | | 0x03 | `McmChange` (`0x1adba8`) | 0x10 | `McmSaveAsk` (`0x1ada34`) | | 0x04 | `McmFormatAsk` (`0x1adb24`) | 0x11 | `M
//   -> [LOCAL]
// 0x6cf580 _ZZL9McmChangevE4wait — [BLOCK_A_PLATFORM.md] --| | 0x00 | `McmWait` (`0x1ad980`) | 0x0D | `McmEnd` (`0x1addd4`) | | 0x01 | `McmCheck` (`0x1adf64`) | 0x0E | `McmChange` (`0x1adba8`) | | 0x02 | `Mc
//   -> [LOCAL]
// 0x6cf584 _ZZL8McmALAskvE3seF — [BLOCK_A_PLATFORM.md] | 0x0D | `McmEnd` (`0x1addd4`) | | 0x01 | `McmCheck` (`0x1adf64`) | 0x0E | `McmChange` (`0x1adba8`) | | 0x02 | `McmALAsk` (`0x1adc3c`) | 0x0F | `McmCh
//   -> [LOCAL]
// 0x6cf588 _ZZL8McmALAskvE4wait — [BLOCK_A_PLATFORM.md] | 0x0D | `McmEnd` (`0x1addd4`) | | 0x01 | `McmCheck` (`0x1adf64`) | 0x0E | `McmChange` (`0x1adba8`) | | 0x02 | `McmALAsk` (`0x1adc3c`) | 0x0F | `McmCh
//   -> [LOCAL]
// 0x6cf58c _ZL3fno — [BLOCK_A_PLATFORM.md] rectory (`makeMCardDir("/")`) on the memory card. On success with `getMCardStatus()==3` (OK): `mde=0x13` (19), `fno=0` (icon-save loop counter reset);
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6cf590 _ZZL6McmEndvE3seF — [BLOCK_A_PLATFORM.md] mde | Function | mde | Function | |-----|----------|-----|----------| | 0x00 | `McmWait` (`0x1ad980`) | 0x0D | `McmEnd` (`0x1addd4`) | | 0x01 | `McmCh
//   -> [LOCAL]
// 0x6cf594 _ZZL6McmEndvE3cnt — [BLOCK_A_PLATFORM.md] mde | Function | mde | Function | |-----|----------|-----|----------| | 0x00 | `McmWait` (`0x1ad980`) | 0x0D | `McmEnd` (`0x1addd4`) | | 0x01 | `McmCh
//   -> [LOCAL]
// 0x6cf598 _ZZ17mcardFunctionMainvE3flg — [BLOCK_A_PLATFORM.md] CK_G_PROGRESSION.md`'s save-system section.) Pushed an updated plate comment to `writeMCard` recording this. - **`mcardFunctionMain` (`0x1ae014`) foun
//   -> [LOCAL]
// 0x6cf59c _ZZ17mcardFunctionMainvE3mbk — [BLOCK_A_PLATFORM.md] CK_G_PROGRESSION.md`'s save-system section.) Pushed an updated plate comment to `writeMCard` recording this. - **`mcardFunctionMain` (`0x1ae014`) foun
//   -> [LOCAL]
// 0x6cf628 _ZL6Hwin2D — [BLOCK_A_PLATFORM.md] izer**: stops its own background task, frees all sprite/poly slots, closes and nulls the primary 2D window handle (`Hwin2D`, resolved against a whole 
//   -> src/render/renderer.h
// 0x6cf630 _ZL9sp_search — [BLOCK_J_RENDERING.md] /`->flags`/`->win`/`->width`/ `->height`/`->tex` all resolve to named-field access, and the pool's pointer arithmetic (`sp_search + 1`, `p_Var1 + para
//   -> src/sound/sound.h
// 0x6cf63c _ZL9delayfree — [BLOCK_A_PLATFORM.md]  surprises, no open ends left in this family. `initDelayFree(int count)` is clearer: allocates an 8-byte-per-slot `delayfree`/`dfreeend`/`delayfreemax
//   -> src/gamelogic/game_loop.h (GameState::delayfree)
// 0x6cf640 _ZL12delayfreemax — [BLOCK_A_PLATFORM.md] ds left in this family. `initDelayFree(int count)` is clearer: allocates an 8-byte-per-slot `delayfree`/`dfreeend`/`delayfreemax`/`dfreecur` ring buff
//   -> src/gamelogic/game_loop.h (GameState::delayfreemax)
// 0x6cf644 _ZL8dfreecur — [BLOCK_A_PLATFORM.md]  family. `initDelayFree(int count)` is clearer: allocates an 8-byte-per-slot `delayfree`/`dfreeend`/`delayfreemax`/`dfreecur` ring buffer (`"0 madelay
//   -> src/gamelogic/game_loop.h (GameState::dfreecur)
// 0x6cf648 _ZL8dfreeend — [BLOCK_A_PLATFORM.md]  no open ends left in this family. `initDelayFree(int count)` is clearer: allocates an 8-byte-per-slot `delayfree`/`dfreeend`/`delayfreemax`/`dfreecur
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x568150 _ZL4noon — [BLOCK_G_PROGRESSION.md] deeper current-ELF reader assigning a final authored meaning | | +0x08 | 4 | `bg_light_no` | Background light number (0=noon fallback to 7) | | +0x0C 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x5680f0 _ZL5night — [BLOCK_G_PROGRESSION.md] ns │ ├── osaka_siganim_D.dat # Osaka signal animation (day) │ └── osaka_siganim_N.dat # Osaka signal animation (night) ├── view/ # View/camera data │ 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d14f4 _ZZL15__setdiststatusP9_trainsysE8sortbuff — [BLOCK_J_RENDERING.md] t fadeAlphaA[32]; // +0x684..+0x704, zeroed here; written by // __setdiststatus's fade-alpha formula uint fadeAlphaB[32]; // +0x704..+0x784, the other
//   -> src/sound/sound.h
// 0x5715f4 _ZL8trainmdl — [BLOCK_G_PROGRESSION.md] -entry ranges: IDs `270..362` are `cddata/trm/...`, and IDs `363..455` are the same basenames under `cddata/trm2/...`. `trainmdl` at `0x005715f4` is s
//   -> src/graphics/init_train_mdl_table.h (inittrainmdltab_detail::p_trainMdlBase)
// 0x58926c _ZL8_BrakeFd — [BLOCK_A_PLATFORM.md]  pressed keys. The 96-byte buffer covers Linux key codes 0-768. The mascon controller (_MasconFd) and brake controller (_BrakeFd) are separate evdev d
//   -> [REVISIT] (reviewed 2026-09-12: Clean-room GameState::brakeFd (game_loop.h:1079, '0x1b618d EndPnPCon') exists; o)
// 0x589270 _ZL9_MasconFd — [BLOCK_A_PLATFORM.md]  to read the current state of all pressed keys. The 96-byte buffer covers Linux key codes 0-768. The mascon controller (_MasconFd) and brake controlle
//   -> [REVISIT] (reviewed 2026-09-12: Clean-room GameState::brakeFd (game_loop.h:1079, '0x1b618d EndPnPCon') exists; o)
// 0x589274 _ZL10just_clear — [BLOCK_A_PLATFORM.md] on_key_buf`/ `dencon_key_bufF` vs. their own `_copy_buf` previous-frame snapshots) — all cleared together once per `just_clear` cycle (the flag `DenCo
//   -> [REVISIT] (reviewed 2026-09-12: Clean-room GameState::masconFd (game_loop.h:1080) exists; same PnP/dencon functi)
// 0x6d1a40 _ZL4Noch — [DEVLOG.md]  the autopilot appeared to **stick at a mid-section signal (~RunDist 1015–1025)**: the train would sit with `Speed=0`, `Noch=4`, `GameCondition` toggl
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d20fc _ZL9_PnPBrake — [CONTROLLER_INPUT.md] …`KEY_5` | | Brake | release, B1…B8, EB | `KEY_B`…`KEY_K` | `UpdatePnPCon()` converts those bits into `_PnPNotch` and `_PnPBrake`; the game's normal c
//   -> src/gamelogic/game_loop.h (GameState::pnpBrake)
// 0x6d2100 _ZL9_PnPNotch — [CONTROLLER_INPUT.md]  P1…P5 | `KEY_0`…`KEY_5` | | Brake | release, B1…B8, EB | `KEY_B`…`KEY_K` | `UpdatePnPCon()` converts those bits into `_PnPNotch` and `_PnPBrake`; the
//   -> src/gamelogic/game_loop.h (GameState::pnpNotch)
// 0x6d2108 _ZL4just — [BLOCK_J_RENDERING.md]  // call — cumulative distance traveled, not // just speculated. Pushed to the actual // Ghidra struct (not just this doc) and // re-decompiled to ver
//   -> [REVISIT] (reviewed 2026-09-12: Description 'cumulative distance traveled' is inaccurate: DenTouchJustState (0x1)
// 0x6d2110 _ZL6d_just — [BLOCK_A_PLATFORM.md]  controller, from `inkeyP_just`/`DAT_006cbe8c`'s `+0x2c` fields masked against `controller`'s previous-frame state), `d_just`/ `df_just` (the Den-cont
//   -> [REVISIT] (reviewed 2026-09-12: Description 'cumulative distance traveled' is inaccurate: DenTouchJustState (0x1)
// 0x6d2118 _ZL7df_just — [BLOCK_A_PLATFORM.md]  from `inkeyP_just`/`DAT_006cbe8c`'s `+0x2c` fields masked against `controller`'s previous-frame state), `d_just`/ `df_just` (the Den-controller equiv
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d2120 _ZL11_act_direct — [BLOCK_A_PLATFORM.md] .e. exactly 2 physical motor/port slots) — **`usb_order_tbl` shares the identical base address as `DenSetPadAct`'s `_act_direct`, `0x6d1780`** (confir
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d21c8 _ZL10dispadjman — [BLOCK_A_PLATFORM.md] `, called from `disp_play` — `menu_subprocF[1]`, `0x1eff88`, the display/sound "Options" screen) reads both on entry — `dispadjman._16_4_ = dispadjman
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d2374 _ZL9endmanage — [BLOCK_H_WINLOSE.md] d too, follow-up session — a distinct sub-component, not part of the score-tally state machine.** Separate global (`endmanage`, not `endscore`): `init
//   -> src/gamelogic/game_loop.h (GameState::endmanageBase)
// 0x589470 _ZL10endrolltbl — [BLOCK_C_MENU.md] ction cluster (`initEndRoll(int maxFrames)`, `procEndRoll()`, `freeEndRoll()`, `setEndRollFrame(int)`) built around an `endrolltbl` table of `0x10`-by
//   -> src/assets/asset_pipeline.h
// 0x6d23a8 _ZL7playend — [BLOCK_C_MENU.md] lks the table each call and invokes any entry whose trigger frame the running `playfrm` counter has reached, returning `playend==1` once every entry h
//   -> [STUB]
// 0x6d23b0 _ZL7playfrm — [BLOCK_C_MENU.md] ack function pointer** — `procEndRoll` walks the table each call and invokes any entry whose trigger frame the running `playfrm` counter has reached, 
//   -> [STUB]
// 0x589d60 _ZZ12initEndScoreiiP12_scheduletblE2sp — [BLOCK_H_WINLOSE.md] op-level process, staff-roll/credits sequence) — an entire family with zero prior references anywhere in this doc set: `initEndScore`/`procEndScore`/ 
//   -> [LOCAL]
// 0x6d23b4 _ZL8endscore — [BLOCK_H_WINLOSE.md] digit readout — already establishes as a recurring pattern). - `procEndScore()` is a per-frame state machine on global `endscore` (states `2`→`3`→`4`,
//   -> src/gamelogic/game_loop.h (GameState::endscore)
// 0x6d2458 _ZL11Kassou_time — [BLOCK_E_PHYSICS.md] 4 * 8]` (rear) 2. Multiplies by `ExtCapa[...+8] * 0.5` (one-half axle count) 3. **Weather/tunnel slip**: If in tunnel, `Kassou_time` decrements by `DA
//   -> src/gamelogic/physics.h (BrakeRuntimeState::kassouTime)
// 0x6d245c _ZL11GSensePower — [BLOCK_E_PHYSICS.md]  without protective items, `fVar4` capped at 100.0 (DAT_001b96e8); with items, target is 0.0 (decay) 7. **Smoothing**: `GSensePower += (capped_value -
//   -> src/sound/sound.h
// 0x6d2474 _ZL6Direc_ — [BLOCK_E_PHYSICS.md] orce/weight) * 0.00054042`; brake has **precedence** over motor (if brake != 0, motor force = 0) 11. **Direction**: if `Direc_ != 0`, motor force is n
//   -> src/gamelogic/physics.h (p_atcFallbackEnd)
// 0x6d2476 _ZL6LimCr_ — [BLOCK_E_PHYSICS.md] rent `BrakeJumpTbl` function words dispatch to `BrakeFunc_E`. The helper receives the selected `DGF_BrakeCapaRecord*`, `LimCr_`, brake level, and spee
//   -> [REVISIT] (reviewed 2026-09-12: Clean-room PhysicsFrameState::limCr exists (game_loop.h:2211 physIn.limCr=frameS)
// 0x6d2480 _ZL11Josyaritsu_ — [BLOCK_E_PHYSICS.md] elow `0x16`, otherwise `MotorCapa_AC[model-0x16]`. With `DAT_001b9954 = 0.0007`, `TrnAllWeight = frontMass + rearMass + Josyaritsu_ * 0.0007 * (frontC
//   -> [REVISIT] (reviewed 2026-09-12: Clean-room PhysicsFrameState::limCr exists (game_loop.h:2211 physIn.limCr=frameS)
// 0x6d2484 _ZL5dist5 — [BLOCK_E_PHYSICS.md] (or 0 if speed is 0) 13. `setGsensor(0)` — update G-sensor 14. **Coasting score**: if notch=0 and brake=0, accumulates `dist5 += |_RunMove|`; at `dist
//   -> [REVISIT] (reviewed 2026-09-12: Modeled as resolveTrainPhysicsConfig parameter (physics.h:275, sourced from sche)
// 0x6d2490 _ZL12Train_updown — [BLOCK_G_PROGRESSION.md] zero. `MapInit` and `trEvSetEventDist` store the normalized result in `_RunDir`; `ttTrainInit` stores the raw value in `Train_updown`; `trStInitMainSt
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d2494 _ZL9atcSigBuf — [BLOCK_F_SCORE.md] ed elsewhere this session (G-sensor gauge, Diatime clock, Navi strip). Manages signal-position tracking via a 64-entry `atcSigBuf` ring, `inGuide`/`fl
//   -> src/graphics/set_atc_event_point_top.h (set_atc_detail::p_atcGrp)
// 0x6d2698 _ZL7atcSign — [BLOCK_K_SOUND.md] d`'s earlier `if (*piVar2 == 0) { kanko._8_4_ = getAtcLimitKanko(); }` branch).** A trivial one-line lookup — `kanko_no[atcSign]` — indexing a fixed t
//   -> src/gamelogic/game_loop.h (GameState::atcSign)
// 0x6d26a0 _ZL5b_Frm — [BLOCK_F_SCORE.md]  ring search — presumably a "no live candidate this frame, fall back to the raw upcoming-signal list" path. 3. **`b_Frm`, a banked promotion countdown
// -> src/graphics/set_atc_event_point_top.h (set_atc_detail::p_atcGrp + 0x20c, via _ZL9atcSigBuf @ 0x6d2494)
// 0x6d26a4 _ZL11atcEventTop — [BLOCK_F_SCORE.md]  list" path. 3. **`b_Frm`, a banked promotion countdown**: once decremented to exactly `0` (via `checkTriggerPass(0, atcEventTop, judgeDist)`), perfor
// -> src/graphics/set_atc_event_point_top.h (set_atc_detail::p_atcGrp + 0x210, via _ZL9atcSigBuf @ 0x6d2494)
// 0x6d26b4 _ZL12roofEventTop — [BLOCK_J_RENDERING.md] tirely"). `controlRoofEvent` (`0x1bba94`) and `setRoofEventPointTop` (`0x1bb9cc`) both decompiled directly. Both walk `roofEventTop` (an `EVENT_TAG*`,
//   -> src/gamelogic/game_loop.h (GameState::roofTop)
// 0x6d26b8 _ZL6secFlg — [BLOCK_F_SCORE.md] dra's decompiler failed with "too many branches", the same recovery technique already used for `controlSectionEvent`'s `secFlg` table): `procTeitsuTei
//   -> src/sound/sound.h
// 0x6d26c8 _ZL11fumikiriTop — [BLOCK_K_SOUND.md] etTunnelFlg(1)` for selectors `0xb4`/`0xb5` — a **third** tunnel-flag setter alongside `controlRoofEvent`) and manages `fumikiriTop` (the crossing-eve
//   -> src/gamelogic/game_loop.h (GameState::fumikiriTop)
// 0x6d26d0 _ZL10onFumikiri — [BLOCK_K_SOUND.md] -scanning branch already established. - **Trigger window is ±20 (route-position units)**: entering the window with `onFumikiri==0` calls `on_seFumikir
//   -> src/gamelogic/game_loop.h (GameState::onFumikiri)
// 0x6d26dc _ZL6atsTop — [BLOCK_E_PHYSICS.md]  **Skip conditions**: `GameCondition & 0x302` → return immediately. **Signal processing**: - Iterates signal points (`atsTop` array, max 0x40 entries)
//   -> src/gamelogic/game_loop.h (GameState::atsTop)
// 0x6d26e0 _ZL6atsSig — [BLOCK_K_SOUND.md]  — the same "look at current and next" shape already established for other lookahead systems in this project, e.g. `atsSig`), computing signed distanc
// -> src/graphics/set_sig_event_front.h (set_sig_detail::p_sigGrp + 0x08, via _ZL6atsSig @ 0x6d26e0)
// 0x6d2df4 _ZL11SigEventTop — [BLOCK_D_DEPARTURE.md] al data. The "GO" aspect is typically index 4 (green). - `setSigEventFront()` -- processes the signal event list at `SigEventTop`. Advances `SigEventT
//   -> src/gamelogic/game_loop.h (GameState::sigEventTop)
// 0x6d2dfc _ZZL16checkJoinSigStopiE6stpFlg — [BLOCK_E_PHYSICS.md] m(2, -1.0)` 7. **Stop signal** (atsHit == 2): when `speed == 0.0`, clears emergency, resets ATS **Signal join stop** (`checkJoinSigStop`): - When appr
//   -> [LOCAL]
// 0x6d2e00 _ZZL16checkJoinSigStopiE6stpFrm — [BLOCK_E_PHYSICS.md] m(2, -1.0)` 7. **Stop signal** (atsHit == 2): when `speed == 0.0`, clears emergency, resets ATS **Signal join stop** (`checkJoinSigStop`): - When appr
//   -> [LOCAL]
// 0x6d2e20 _ZZ17setCommonSpeedLimifE3lim — [ROUTE_PLAYTEST_JOURNAL2.md]  #### joinMapFunc (0x1E8C40) — Station Arrival/Joining: - Case 0: Init, sets `GameConditionBk |= 0x1100` (join mode), `setCommonSpeedLim(0, 5.0)` (5 k
//   -> src/sound/sound.h
// 0x6d2e44 _ZL5b_Frm — [BLOCK_F_SCORE.md]  ring search — presumably a "no live candidate this frame, fall back to the raw upcoming-signal list" path. 3. **`b_Frm`, a banked promotion countdown
// -> src/graphics/set_speed_event_point_top.h (set_speed_detail::p_speedGrp + 0x2c, via _ZL5b_Frm @ 0x6d2e44)
// 0x6d2e4c _ZL11spdEventTop — [BLOCK_E_PHYSICS.md] .md`'s `eventPassLine` and `BLOCK_I_TUTORIAL.md`'s `CheckEventLecture` use) for the next matching event, storing it in `spdEventTop` and calling `setS
//   -> src/gamelogic/game_loop.h (GameState::spdEventTop)
// 0x6d2e50 _ZZ13eventStopLinevE9switchFlg — [BLOCK_H_WINLOSE.md] s lecture 0x5f (95). The `LectDispFlg` ensures it only triggers once. --- ## H4: EventStopLine / EventLimitStop ### `eventStopLine` @ 0x1be6cc Station
//   -> [LOCAL]
// 0x6d2e54 _ZZ13eventStopLinevE13overRunAtsFlg — [BLOCK_H_WINLOSE.md] s lecture 0x5f (95). The `LectDispFlg` ensures it only triggers once. --- ## H4: EventStopLine / EventLimitStop ### `eventStopLine` @ 0x1be6cc Station
//   -> [LOCAL]
// 0x6d2e58 _ZZ13eventStopLinevE18overRunReactionFlg — [BLOCK_H_WINLOSE.md] s lecture 0x5f (95). The `LectDispFlg` ensures it only triggers once. --- ## H4: EventStopLine / EventLimitStop ### `eventStopLine` @ 0x1be6cc Station
//   -> [LOCAL]
// 0x6d2e5c _ZL13deadLineEvent — [BLOCK_H_WINLOSE.md]  and not severe condition: `inReaction(2)` (overrun reaction), sets `overRunReactionFlg = 1`. **Map deadline event** (`deadLineEvent`): - `deadLineFlg
//   -> src/graphics/set_dead_line_event_point_top.h (set_deadline_detail::p_deadLineGrp +0x0c)
// 0x6d2e60 _ZL11deadLineFlg — [BLOCK_H_WINLOSE.md] ition: `inReaction(2)` (overrun reaction), sets `overRunReactionFlg = 1`. **Map deadline event** (`deadLineEvent`): - `deadLineFlg == 0`: If approachi
//   -> src/graphics/set_dead_line_event_point_top.h (set_deadline_detail::p_deadLineGrp +0x10)
// 0x596a60 _ZL19taikouDatTbl_Join00 — [BLOCK_G_PROGRESSION.md] 2,071 records including 72 terminators, or 1,999 nonterminal records: `+0x24 == 5` occurs exactly 13 times and only in `taikouDatTbl_Join00` through `
//   -> src/assets/asset_pipeline.h
// 0x6d2e6c _ZL17taikouAllTrigAddr — [BLOCK_J_RENDERING.md] .** A near-duplicate of `makeTaikouList`'s own per-entry `eventArray`/`briNoArray`/ `stopInfo` fill loop above — reads `taikouAllTrigAddr` (a `DatMapp
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d2e70 _ZL8list_num — [BLOCK_J_RENDERING.md]  allocator) directly. The per-entry stride is visible straight from the function's own array arithmetic (`_TaikouList + list_num * 0x1b0`) — an unambi
//   -> src/assets/asset_pipeline.h
// 0x6d2e74 _ZL11_TaikouList — [BLOCK_J_RENDERING.md] g/oncoming trains, not the player's own train (that's `chgMapTrain`, which only manages `mTrainAddr`) — are tracked in `_TaikouList`, a dynamically-al
//   -> src/assets/asset_pipeline.h
// 0x6d2e80 _ZL10contactFlg — [BLOCK_D_DEPARTURE.md] m==-1`-queries-else-sets accessors (the same convention used throughout this codebase) wrapping two plain globals (`contactFlg`/`joinBackFlg`). **`xre
//   -> src/gamelogic/game_loop.h (GameState::contactFlg)
// 0x6d2ea8 _ZZ13TaikouControlvE7stopFlg — [BLOCK_J_RENDERING.md] ID); GameViewProc(); // camera/view setup for this frame commonMapFunc(); // -> controlGameSe(), TaikouControl() (J5), PlayAnnounce() RendMap(); // th
//   -> [LOCAL]
// 0x6d2eb8 _ZL11joinBackFlg — [BLOCK_D_DEPARTURE.md] s-else-sets accessors (the same convention used throughout this codebase) wrapping two plain globals (`contactFlg`/`joinBackFlg`). **`xrefs` on both f
//   -> src/gamelogic/game_loop.h (GameState::joinBackFlg)
// 0x6d2ebc _ZL8evteitsu — [BLOCK_F_SCORE.md] edBelt(TTaiOKcnt)` — `TTaiOKcnt` is a per-event counter that increments by 1 each time the player's speed stays within `evteitsu+0xc`'s target corrido
//   -> [REVISIT] (reviewed 2026-09-12: Clean-room GameState::evTeitsu (game_loop.h:767, InitTeitsuTeisokuEvent port) + )
// 0x6d2ec4 _ZL9TT_TblCnt — [BLOCK_A_PLATFORM.md] reads `*(int*)(getOptionData()+0x14)` and, if `== 0`, disables the entire teitsu-teisoku challenge system for the run (`TT_TblCnt = 0; return;`, skipp
//   -> src/assets/asset_pipeline.h
// 0x6d2ec8 _ZL7TTaiFlg — [BLOCK_F_SCORE.md] tays within `evteitsu+0xc`'s target corridor (±2 km/h) for a qualifying frame, across up to 10 total check iterations (`TTaiFlg < 10`) of one "teitsu 
//   -> src/gamelogic/game_loop.h (GameState::ttaiFlg)
// 0x6d2ecc _ZL9TTaiOKcnt — [BLOCK_F_SCORE.md] route checkpoint evaluator" for station-pass/speed/time/multi-point speed-belt checks), which calls `judgePassSpeedBelt(TTaiOKcnt)` — `TTaiOKcnt` is a
//   -> src/gamelogic/game_loop.h (GameState::ttaiOkCnt)
// 0x6d314c _ZL17dispm_point_point — [BLOCK_B_GAMELOOP.md] e`... high-bit test) or while `getLoadMapMode() != 0` (still loading). Architecture-level only; the `dispm_point_dist`/`dispm_point_point` fixed-point
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d3154 _ZL16dispm_point_dist — [BLOCK_B_GAMELOOP.md] Condition` bit `0x1e`... high-bit test) or while `getLoadMapMode() != 0` (still loading). Architecture-level only; the `dispm_point_dist`/`dispm_point
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x5b8318 _ZL8pad_cond — [BLOCK_D_DEPARTURE.md] TransPosXZ`, arms the pad-input prompt for the eventual confirm/select step (`setPadTexturePointer((_padentry*)&pad_cond)`, `initPadPut(0x37)`, `entry
// -> src/graphics/padentry_template.h (pad_cond template)
// 0x5b8720 _ZZ18entryDispConductoriiPiPfE1p — [BLOCK_K_SOUND.md] the correct answer, each other, and // already-visited stations (LineStationMax). ... MakeQuestion = 1; entryDispConductor(8, ..., ConStTbl, ...); // 
//   -> [LOCAL]
// 0x5b8770 _ZZ18entryDispConductoriiPiPfE2sp — [BLOCK_K_SOUND.md] the correct answer, each other, and // already-visited stations (LineStationMax). ... MakeQuestion = 1; entryDispConductor(8, ..., ConStTbl, ...); // 
//   -> [LOCAL]
// 0x6d3664 _ZL10continueGs — [GAME_ENGINE_REVERSE_ENGINEERING.md]  | `optiondata` at `0x006e180c` | sound/display/control/options; autosave at payload `+0x48` | | `0x004c` | `0x036c` | `continueGs` at `0x006d3664` | 
//   -> src/gamelogic/game_loop.h (GameState::gameStatusContinueBuf)
// 0x6d40a8 _ZZ17checkContinueGameiE2md — [BLOCK_G_PROGRESSION.md] 0 + +0x338-0x35c), then clears gsBack - param=0: restore stationStatus from `ssBack` (52 bytes), then clears ssBack **`checkContinueGame(int param)`**
//   -> [LOCAL]
// 0x5b87a0 _ZZ12initGradeStgvE2sp — [BLOCK_H_WINLOSE.md] amera, `GameConditionBk |= 0x400` (short replay), `RendMapON()`, `initMapTrain()`, play BGM/se | | 4 | Wait 21 frames, `initGradeStg()`, fade in map, 
//   -> [LOCAL]
// 0x6d4268 _ZL7useItem — [BLOCK_B_GAMELOOP.md] ining-use counter (`dia_status+0x28`/`+0x30`) and a "currently active" one-shot latch (the low/high half of a 2-byte `useItem` pair) — using an item r
//   -> src/sound/sound.h
// 0x6d4270 _ZZ12judgeGSensoriE3frm — [BLOCK_H_WINLOSE.md]  setStopLine(fVar3); // Store -DistStop*100 as display cm judgeArriveTime(iVar4); // Time judgment judgeGSensor(-2); // G-sensor judgment getGameData_
//   -> src/sound/sound.h
// 0x6d4274 _ZZ12judgeGSensoriE7sysPass — [BLOCK_H_WINLOSE.md]  setStopLine(fVar3); // Store -DistStop*100 as display cm judgeArriveTime(iVar4); // Time judgment judgeGSensor(-2); // G-sensor judgment getGameData_
//   -> src/sound/sound.h
// 0x6d4278 _ZZ12judgeGSensoriE3flg — [BLOCK_H_WINLOSE.md]  setStopLine(fVar3); // Store -DistStop*100 as display cm judgeArriveTime(iVar4); // Time judgment judgeGSensor(-2); // G-sensor judgment getGameData_
//   -> src/sound/sound.h
// 0x6d4280 _ZL14overSpdCnt_atc — [GAME_ENGINE_RE.md] nt(1, 0)` + `inReaction(1)` - Early running is NOT penalized here ### judgeAtcOverSpeed (0x1c6820) — ATC overspeed - `overSpdCnt_atc` cooldown counter
//   -> src/gamelogic/game_loop.h (GameState::overSpdCntAtc)
// 0x6d4298 _ZZL17judgeRoughControliE3cnt — [GAME_ENGINE_RE.md]  | 4 | judgeGSensor | G-sensor/jerk (severity 0) | | 5 | judgeOpenDoorRun | Moving before door close/permission | | 6 | judgeRoughControl | Excessive 
//   -> [LOCAL]
// 0x6d429c _ZZL17judgeRoughControliE3frm — [GAME_ENGINE_RE.md]  | 4 | judgeGSensor | G-sensor/jerk (severity 0) | | 5 | judgeOpenDoorRun | Moving before door close/permission | | 6 | judgeRoughControl | Excessive 
//   -> [LOCAL]
// 0x6d42a0 _ZZL17judgeRoughControliE5nchBk — [GAME_ENGINE_RE.md]  | 4 | judgeGSensor | G-sensor/jerk (severity 0) | | 5 | judgeOpenDoorRun | Moving before door close/permission | | 6 | judgeRoughControl | Excessive 
//   -> [LOCAL]
// 0x6d42a4 _ZZL17judgeRoughControliE5brkBk — [GAME_ENGINE_RE.md]  | 4 | judgeGSensor | G-sensor/jerk (severity 0) | | 5 | judgeOpenDoorRun | Moving before door close/permission | | 6 | judgeRoughControl | Excessive 
//   -> [LOCAL]
// 0x6d42a8 _ZZL15judgeStReaccessiE3flg — [GAME_ENGINE_RE.md] | G-sensor threshold | | 8 | judgeMaxBrake | Max brake while moving | | 9 | judgeNoiseHorn | Horn misuse | | 10 (0xa) | judgeStReaccess | Re-power nea
//   -> [LOCAL]
// 0x6d42ac _ZZL15judgeStReaccessiE5nchBk — [GAME_ENGINE_RE.md] | G-sensor threshold | | 8 | judgeMaxBrake | Max brake while moving | | 9 | judgeNoiseHorn | Horn misuse | | 10 (0xa) | judgeStReaccess | Re-power nea
//   -> [LOCAL]
// 0x5b87d0 _ZL7lectdat — [BLOCK_K_SOUND.md] s numeric message codes, e.g. `entryLecture(0x67)`) directly: after resolving the lecture message table entry (walking `lectdat`/`DAT_005b8870` — a **
//   -> src/assets/asset_pipeline.h
// 0x5bb700 _ZZL16_lect_naviin_subP9_wordmenuiiiE3rsp — [BLOCK_I_TUTORIAL.md] odies are byte-for-byte identical except for one constant (`DAT_005bb70c`), and every one calls a shared static helper `_lect_naviin_sub(_wordmenu*,in
//   -> [LOCAL]
// 0x5bb750 _ZL12dmy_conddist — [_extract_block_i.md] y: flat fixed-stride (0x50/80 bytes) array of DGF_LectRecord; walked by pointer stepping, terminated by sentinel record dmy_conddist | | 0x6D42D8 | le
//   -> [REVISIT] (reviewed 2026-09-12: Clean-room GameState::lectOobWord (game_loop.h:1103) is bound to 0x5bb750; lect_)
// 0x5bb758 _ZZ12_lect_cond18P9_wordmenuiiE3rsp — [BLOCK_I_TUTORIAL.md] nd03`, `_lect_cond05`, `_lect_cond06`, `_lect_cond08`, `_lect_cond10`, `_lect_cond11`, `_lect_cond13`, `_lect_cond17`, `_lect_cond18`, `_lect_cond20`;
//   -> [LOCAL]
// 0x5bb788 _ZZ12_lect_cond03P9_wordmenuiiE3rsp — [BLOCK_I_TUTORIAL.md] utine rather than compiler-inlined repetition. **Group 3 — Conductor-challenge / score-objective one-shot triggers** (`_lect_cond03`, `_lect_cond05`, 
//   -> [LOCAL]
// 0x5bb7b8 _ZZ12_lect_sigl05P9_wordmenuiiE3rsp — [BLOCK_I_TUTORIAL.md] isp08`/`09`'s "2-step vs 3-step" pattern from §14. **Group 2 — Signal-aspect demos** (`_lect_sigl00`, `_lect_sigl01`, `_lect_sigl05`; ~350-470 bytes e
//   -> [LOCAL]
// 0x5bb7e8 _ZZ12_lect_sigl01P9_wordmenuiiE3rsp — [BLOCK_I_TUTORIAL.md] rroring `_lect_disp08`/`09`'s "2-step vs 3-step" pattern from §14. **Group 2 — Signal-aspect demos** (`_lect_sigl00`, `_lect_sigl01`, `_lect_sigl05`; 
//   -> [LOCAL]
// 0x5bb818 _ZZ12_lect_sigl00P9_wordmenuiiE3rsp — [BLOCK_I_TUTORIAL.md] ism per step, mirroring `_lect_disp08`/`09`'s "2-step vs 3-step" pattern from §14. **Group 2 — Signal-aspect demos** (`_lect_sigl00`, `_lect_sigl01`, 
//   -> [LOCAL]
// 0x5bb848 _ZZ12_lect_disp19P9_wordmenuiiE3rsp — [BLOCK_I_TUTORIAL.md] e messages that teach the player what a HUD element looks like.** There are **18 of these callbacks** (`_lect_disp01`-`_lect_disp19`, missing `00` and
//   -> [LOCAL]
// 0x5bb8a8 _ZZ12_lect_disp17P9_wordmenuiiE3rsp — [BLOCK_I_TUTORIAL.md] -message tutorial teaching-aid widgets, new/previously undocumented Found while chasing `BLOCK_D_DEPARTURE.md`'s open `_lect_disp17` thread (see `BLOC
//   -> [LOCAL]
// 0x5bb8d8 _ZZ12_lect_disp16P9_wordmenuiiE3rsp — [BLOCK_I_TUTORIAL.md] ross-reference | |---|---|---| | `_lect_cond05` | `inScoresubj(0x22)` | Score-objective popup, same mechanism as §14's `_lect_disp16` | | `_lect_cond0
//   -> [LOCAL]
// 0x5bba28 _ZZ12_lect_disp09P9_wordmenuiiE3rsp — [BLOCK_F_SCORE.md] -combo popup widget, new/previously undocumented Found while cross-referencing `BLOCK_I_TUTORIAL.md`'s `_lect_disp08`/`_lect_disp09` tutorial teaching
//   -> [LOCAL]
// 0x5bba58 _ZZ12_lect_disp08P9_wordmenuiiE3rsp — [BLOCK_F_SCORE.md] ore — the chain-combo popup widget, new/previously undocumented Found while cross-referencing `BLOCK_I_TUTORIAL.md`'s `_lect_disp08`/`_lect_disp09` tu
//   -> [LOCAL]
// 0x5bbb78 _ZZ16_lect_basewindowP9_wordmenuiiE3rsp — [_extract_block_i.md] ay (base 0x6d42e8); if judgment_type!=0 sets LectDispFlg+0x38 (DAT_006d4320)=1, pre-arming ATC-pass gate | | 0x1c9cf4 | _lect_basewindow | Lecture tex
//   -> src/render/renderer.h
// 0x6d4338 _ZL9dmy_shock — [BLOCK_I_TUTORIAL.md]  telemetry globals** (`dmy_` prefix — this codebase's own naming, not this project's: `dmy_life`/`dmy_now`/`dmy_speed`/`dmy_shock`/ `dmy_lim`/`dmy_lim
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d433c _ZL12dmy_lim_next — [BLOCK_I_TUTORIAL.md] dmy_` prefix — this codebase's own naming, not this project's: `dmy_life`/`dmy_now`/`dmy_speed`/`dmy_shock`/ `dmy_lim`/`dmy_lim_next`/`dmy_score`/`dmy
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d4340 _ZL7dmy_lim — [BLOCK_I_TUTORIAL.md] obals** (`dmy_` prefix — this codebase's own naming, not this project's: `dmy_life`/`dmy_now`/`dmy_speed`/`dmy_shock`/ `dmy_lim`/`dmy_lim_next`/`dmy_s
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d4344 _ZL9dmy_speed — [BLOCK_I_TUTORIAL.md] t of **dummy telemetry globals** (`dmy_` prefix — this codebase's own naming, not this project's: `dmy_life`/`dmy_now`/`dmy_speed`/`dmy_shock`/ `dmy_l
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d4348 _ZL9dmy_score — [BLOCK_I_TUTORIAL.md] this codebase's own naming, not this project's: `dmy_life`/`dmy_now`/`dmy_speed`/`dmy_shock`/ `dmy_lim`/`dmy_lim_next`/`dmy_score`/`dmy_chain`/`dmy_br
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d434c _ZL9dmy_chain — [BLOCK_I_TUTORIAL.md] e's own naming, not this project's: `dmy_life`/`dmy_now`/`dmy_speed`/`dmy_shock`/ `dmy_lim`/`dmy_lim_next`/`dmy_score`/`dmy_chain`/`dmy_brake`/`dmy_no
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d4350 _ZL9dmy_brake — [BLOCK_I_TUTORIAL.md] ng, not this project's: `dmy_life`/`dmy_now`/`dmy_speed`/`dmy_shock`/ `dmy_lim`/`dmy_lim_next`/`dmy_score`/`dmy_chain`/`dmy_brake`/`dmy_noch`) and han
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d4354 _ZL8dmy_noch — [BLOCK_I_TUTORIAL.md]  project's: `dmy_life`/`dmy_now`/`dmy_speed`/`dmy_shock`/ `dmy_lim`/`dmy_lim_next`/`dmy_score`/`dmy_chain`/`dmy_brake`/`dmy_noch`) and handing them to
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d4358 _ZL8dmy_life — [BLOCK_I_TUTORIAL.md] lways by seeding a set of **dummy telemetry globals** (`dmy_` prefix — this codebase's own naming, not this project's: `dmy_life`/`dmy_now`/`dmy_speed
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d435c _ZL7dmy_now — [BLOCK_I_TUTORIAL.md] eding a set of **dummy telemetry globals** (`dmy_` prefix — this codebase's own naming, not this project's: `dmy_life`/`dmy_now`/`dmy_speed`/`dmy_shoc
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x5bbba8 _ZL11overtaketbl — [BLOCK_F_SCORE.md]  session already found for rain zones (`rain_tbl`/`OV_Rain`, `BLOCK_J_RENDERING.md`) and passing-train cinematics (`overtaketbl`, this file's §D6 cros
//   -> src/assets/asset_pipeline.h
// 0x6d4360 _ZL11OverTakeFlg — [BLOCK_D_DEPARTURE.md] _Init`** (`0x1cc90c`'s caller context — reached once the diagram/ station match above fires) decompiled directly: sets `OverTakeFlg = 1`, looks up `ot
//   -> src/gamelogic/game_loop.h (GameState::overTakeFlg)
// 0x6d4364 _ZL7MaskCnt — [BLOCK_D_DEPARTURE.md] s/box-close animation** independent of `fadeOutMap`/`fadeInMap`, shrinking the letterbox bars frame-by-frame via a `MaskCnt` counter (`±6` per frame) 
//   -> [REVISIT] (reviewed 2026-09-12: Address confirmed, but clean-room equivalent EXISTS: GameState::maskCnt (game_lo)
// 0x6d4368 _ZZL18BlackMaskTopBottomiE2rp — [BLOCK_D_DEPARTURE.md]  station}` matching pairs), builds a **letterboxing effect** — two black bars (top and bottom, via two `entryFastBox1`/`BlackMaskTopBottom` calls with
//   -> [LOCAL]
// 0x6d43b4 _ZL12OverTakeTime — [BLOCK_D_DEPARTURE.md]  pair) and waits for either the confirm key (`getMenuKey(0)` bit `0x20`) or a **per-event configurable timeout** — `OverTakeTime == ot_inf[8] * 0x3c` 
//   -> [REVISIT] (reviewed 2026-09-12: Address confirmed, but clean-room equivalent EXISTS: GameState::overTakeTime (ga)
// 0x6d43b8 _ZL6ot_inf — [BLOCK_F_SCORE.md] uted value at all — it's **authored per-event** in the map data, exactly like the already-resolved duration field (`ot_inf`-style per-event parameteri
//   -> [REVISIT] (reviewed 2026-09-12: Address confirmed, but clean-room equivalent EXISTS: GameState::overTakeTime (ga)
// 0x6d43bc _ZL13OverTakeTblNo — [BLOCK_D_DEPARTURE.md] bling globals, each pair checked in sequence) — a genuine authored scripting table, not runtime-computed. A match sets `OverTakeTblNo` (0-13, identify
//   -> src/assets/asset_pipeline.h
// 0x6d43d0 _ZL8rainfall — [BLOCK_J_RENDERING.md] tch" particle spawner noted in earlier investigation — despite the name, that's a weather *prop* spawner sharing the `rainfall` counter array, not the
//   -> src/render/weather.h (rainfallVec)
// 0x6d4420 _ZL10RainPdbctl — [BLOCK_J_RENDERING.md] w/previously undocumented Never itself decompiled before this pass — only placed in the pipeline list above. Gated on `RainPdbctl != 0 && DAT_006d43e8
//   -> src/render/weather.h (pdbActive)
// 0x6d4424 _ZL7raininf — [BLOCK_K_SOUND.md] nd while chasing `DispFallRain`'s new rain-zone finding below), but is a purely visual particle-pool reset (clears the `raininf`/`foginf` raindrop/ fo
//   -> src/render/weather.h (raininf)
// 0x6d44d4 _ZL6foginf — [BLOCK_K_SOUND.md] hasing `DispFallRain`'s new rain-zone finding below), but is a purely visual particle-pool reset (clears the `raininf`/`foginf` raindrop/ fog-patch ob
//   -> src/render/weather.h (foginf)
// 0x5bc5c8 _ZZ12initCameraSpvE2sp — [BLOCK_D_DEPARTURE.md] t pushed to Ghidra. --- ## D6.7: `CameraSp` — the "camera view changed" HUD popup icon, new/previously undocumented `initCameraSp`/`inCameraSp`/`outCa
//   -> src/render/renderer.h
// 0x5bc660 _ZZ14initChainScorevE2sp — [BLOCK_F_SCORE.md] rth revisiting if `entryBriTrain`-style allocator tracing turns up a `kirastar` construction site. ### setChainScore / initChainScore — the chain-comb
//   -> [LOCAL]
// 0x6d4628 _ZL10chainscore — [BLOCK_F_SCORE.md] prite (`setSprAttach`), both anchors independently animated via `entrySprMoveSlowdown` (an eased slide-in motion). A `chainscore` global tracks the cu
//   -> src/gamelogic/game_loop.h (GameState::chainscoreMode)
// 0x6d4828 _ZL8alphatbl — [BLOCK_K_SOUND.md] on=2`, floating-point display constants, `checkDisp_navi()`-gated animation frame selection, `seq[]` table indexing, `alphatbl` reset). A3's own origi
//   -> src/assets/asset_pipeline.h
// 0x6d4890 _ZL7diatime — [BLOCK_D_DEPARTURE.md] utDiatime()` (decompiled, follow-up session — same trivial single-slot hardcoded-reset shape as `outNavi`: `if (diatime - 2U < 2) { ... diatime = 4; }
//   -> src/gamelogic/game_loop.h (GameState::diatime)
// 0x5bc730 _ZZ8initDistiiE2sp — [BLOCK_E_PHYSICS.md] eStatus` and station stop status - Calls `setDistInfo(mode, gameData, stationName, &_DistNext)` or `inDistInfo(...)` - `initDist(1, -1)` initializes t
//   -> [LOCAL]
// 0x6d4988 _ZL5guide — [BLOCK_F_SCORE.md]  a zero-reader static result is as complete as this kind of check gets. **`inGuide`/`flushoffGuide` (the on-screen ATC guide-icon pair, `0x1cf7e8`/ `0
//   -> src/gamelogic/game_loop.h (GameState::signalGuide)
// 0x5bd820 _ZZ12initGameItemvE2sp — [BLOCK_F_SCORE.md]  `BLOCK_B_GAMELOOP.md`'s item-effect table) have their own separate icon **display** widget family here: `setGameItem`/`initGameItem`/`inGameItem`/`ou
//   -> [LOCAL]
// 0x5bd850 _ZL8alphatbl — [BLOCK_K_SOUND.md] on=2`, floating-point display constants, `checkDisp_navi()`-gated animation frame selection, `seq[]` table indexing, `alphatbl` reset). A3's own origi
//   -> src/assets/asset_pipeline.h
// 0x6d4a60 _ZL8gameitem — [BLOCK_F_SCORE.md] tion`-gated per-frame counters — not individually cross-checked which bit this pass). Alpha-fade in/out state machine (`gameitem` states `1`-`4`) matc
//   -> src/gamelogic/game_loop.h (GameState::gameitem)
// 0x5bd930 _ZZ12initJoinTimeiE4spwk — [BLOCK_D_DEPARTURE.md] eed limit system uses 3 sources: [0]=route/manual, [1]=ATC, [2]=ATS. The active limit is the minimum positive value. - `initJoinTime(0x1e or 0x19)` --
//   -> [LOCAL]
// 0x6d4ad0 _ZZL16setJoinTimeAlphaiiiE9timeAlpha — [BLOCK_D_DEPARTURE.md] Head`, with two independent sprite groups sliding on/off screen at specific coordinates depending on mode transitions. `setJoinTimeAlpha` (called thro
//   -> src/sound/sound.h
// 0x6d4ad8 _ZZL16setJoinTimeAlphaiiiE8timemode — [BLOCK_D_DEPARTURE.md] Head`, with two independent sprite groups sliding on/off screen at specific coordinates depending on mode transitions. `setJoinTimeAlpha` (called thro
//   -> src/sound/sound.h
// 0x6d4b08 _ZL12JoinTimeMode — [BLOCK_D_DEPARTURE.md] rary constant) and builds a two-slot digit-sprite display. `drawJoinTime()` is the per-frame renderer/state machine on `JoinTimeMode` (`0`=idle, `1`=s
//   -> src/assets/asset_pipeline.h
// 0x6d4b0c _ZL8JoinTime — [BLOCK_D_DEPARTURE.md] -up session — this is a genuine on-screen MM:SS countdown timer, not just a numeric limit.** Found via `list_functions("JoinTime")`, discovered while 
//   -> src/gamelogic/game_loop.h (GameState::joinTime)
// 0x6d4b10 _ZL13JoinTimeFrame — [BLOCK_D_DEPARTURE.md] JoinTimeMode` (`0`=idle, `1`=slide-out/hide, `2`=active countdown — decrements `JoinTime` every call, `3`=expired) and `JoinTimeFrame` (a 16-frame sli
//   -> src/gamelogic/game_loop.h (GameState::joinTimeFrame)
// 0x5bd960 _ZZ8initLifevE2sp — [BLOCK_F_SCORE.md] auge-fill renderer; the warning flash is a separate always-present or conditionally-shown icon layered on top. Family (`initLife`/`inLife`/`outLife`/`
//   -> [LOCAL]
// 0x5bd990 _ZL8alphatbl — [BLOCK_K_SOUND.md] on=2`, floating-point display constants, `checkDisp_navi()`-gated animation frame selection, `seq[]` table indexing, `alphatbl` reset). A3's own origi
//   -> src/assets/asset_pipeline.h
// 0x6d4ba8 _ZZ10initGameSpvE7InitTex — [BLOCK_F_SCORE.md] me session**: `procScore`'s two pointers are set by `setScoreInfo(param_1, param_2, cap1, cap2)`, whose sole caller is `initGameSp` — `setScoreInfo(pi
//   -> [LOCAL]
// 0x5bdaa0 _ZZ14initSpeedMetervE2sp — [BLOCK_A_PLATFORM.md] sibility toggles (`getGameMode()==1` lecture-mode override aside) — `+0x00` gates the speedometer (`setSpeedMeterType`/`initSpeedMeter`/`inSpeedMeter`
//   -> [LOCAL]
// 0x6d4bc8 _ZL10speedmeter — [BLOCK_D_DEPARTURE.md] mputing hundreds/tens/units via repeated `/10` `%10`, with each digit's texture offset selected through a `switch(speedmeter)` on **train-type ID** (c
//   -> src/gamelogic/game_loop.h (GameState::speedMeterType)
// 0x6d4c58 _ZL8alphatbl — [BLOCK_K_SOUND.md] on=2`, floating-point display constants, `checkDisp_navi()`-gated animation frame selection, `seq[]` table indexing, `alphatbl` reset). A3's own origi
//   -> src/assets/asset_pipeline.h
// 0x5bdb00 _ZZ8initNavivE2sp — [BLOCK_D_DEPARTURE.md] ons. --- ## D6.8: `Navi` — the scrolling upcoming-events forecast strip, new/previously undocumented, major finding `initNavi`/`inNavi`/`outNavi`/`fre
//   -> [LOCAL]
// 0x6d4ca0 _ZL7navisys — [BLOCK_D_DEPARTURE.md] nge. `outNavi()` — also newly decompiled — is the equivalent teardown for a fourth, independent sprite slot, `navisys` (hardcoded reset to `0x2ad/0x8a
//   -> src/gamelogic/game_loop.h (GameState::navisys)
// 0x5bdb30 _ZZ13_put_atclimitP8_navisysP9EVENT_TAGfiE2sp — [BLOCK_G_PROGRESSION.md] T_atc_kmspeed`" from the `AutoRun` evidence) are separately confirmed live from the Navi-strip side too, dispatched to `_put_atclimit`. **`0x4E`** is 
//   -> [LOCAL]
// 0x5bdb60 _ZZL10__drawlineiiiiiiiiE1p — [BLOCK_D_DEPARTURE.md]  draws a **two-edge colored corridor** (`entryFastBox1`, two calls per event — near-edge and far-edge lines via `__drawline`) positioned by linear int
//   -> [LOCAL]
// 0x5bdbb0 _ZZ10_put_limitP8_navisysP9EVENT_TAGfiE2sp — [BLOCK_G_PROGRESSION.md] ather than a judgment function: **`0x35`-`0x4D`** (`type - 0x35 < 0x19`) are plain track speed-limit signs, handled by `_put_limit`, whose displayed v
//   -> [LOCAL]
// 0x5bdbe0 _ZZ13_put_limitendP8_navisysfiE2sp — [BLOCK_G_PROGRESSION.md] un` evidence) are separately confirmed live from the Navi-strip side too, dispatched to `_put_atclimit`. **`0x4E`** is `_put_limitend` (the "restricti
//   -> [LOCAL]
// 0x5bdc10 _ZZ11_put_signalP8_navisysP9EVENT_TAGfiE2sp — [BLOCK_G_PROGRESSION.md] -chain also carves out **`0x24`-`0x2C`** (`0x23 < type` AND `type < 0x2D`) as the **signal-icon range**, dispatched to `_put_signal` — a previously un
//   -> [LOCAL]
// 0x5bdc70 _ZZ12_put_lineobjiP8_navisysfiE10lineobjpat — [BLOCK_D_DEPARTURE.md] rridor challenge zones the scoring system judges, not a separate copy. - Places a "next station" line marker via `_put_lineobj` unless the train is al
//   -> [LOCAL]
// 0x5bdce0 _ZZ12_put_lineobjiP8_navisysfiE2sp — [BLOCK_D_DEPARTURE.md] rridor challenge zones the scoring system judges, not a separate copy. - Places a "next station" line marker via `_put_lineobj` unless the train is al
//   -> [LOCAL]
// 0x5bdd10 _ZZL12_put_beltobjP8_navisysfiE10beltobjpat — [BLOCK_D_DEPARTURE.md] targets (`_put_limit`/`_put_atclimit`/`_put_signal`/`_put_limitend`) are now decompiled and documented (`_put_lineobj`/`_put_beltobj`, the station-mar
//   -> [LOCAL]
// 0x5bdd68 _ZZL12_put_beltobjP8_navisysfiE2sp — [BLOCK_D_DEPARTURE.md] targets (`_put_limit`/`_put_atclimit`/`_put_signal`/`_put_limitend`) are now decompiled and documented (`_put_lineobj`/`_put_beltobj`, the station-mar
//   -> [LOCAL]
// 0x6d4ce4 _ZL7counter — [BLOCK_K_SOUND.md] s int pitchDuration; // +0x38, frames int volumeElapsed; // +0x3c, shared L/R counter int volumeDuration; // +0x40, frames int appliedPitch; // +0x44,
//   -> [REVISIT] (reviewed 2026-09-12: Address confirmed, but description appears misattributed: all xrefs are navi-str)
// 0x5bddc8 _ZL8alphatbl — [BLOCK_K_SOUND.md] on=2`, floating-point display constants, `checkDisp_navi()`-gated animation frame selection, `seq[]` table indexing, `alphatbl` reset). A3's own origi
//   -> src/assets/asset_pipeline.h
// 0x6d4cec _ZL9nochbrake — [BLOCK_D_DEPARTURE.md] es — values matching the already-documented 0/2/3/4 controller-type encoding) and `optiondata+0x44`, and derives a `nochbrake` selector (0-4, or -1/er
//   -> src/gamelogic/game_loop.h (GameState::nochBrake)
// 0x5be180 _ZZ12initReactionvE2sp — [BLOCK_F_SCORE.md]  never previously individually checked). A complete `init*`/`in*`/`out*`/`check*`/`free*`/ `proc*` HUD-element family (`initReaction`/`inReaction`/`ou
//   -> [LOCAL]
// 0x5be1b0 _ZL8alphatbl — [BLOCK_K_SOUND.md] on=2`, floating-point display constants, `checkDisp_navi()`-gated animation frame selection, `seq[]` table indexing, `alphatbl` reset). A3's own origi
//   -> src/assets/asset_pipeline.h
// 0x6d4d3c _ZL8reaction — [BLOCK_K_SOUND.md] ectly categorized as display, not audio**: re-decompiled directly — zero sound-related calls anywhere in its body (`reaction=2`, floating-point displa
//   -> src/gamelogic/game_loop.h (GameState::reaction)
// 0x6d4dcc _ZL9scoresubj — [BLOCK_F_SCORE.md] te in). - `inLife()`: Sets life display to state 2 (animate in). Only if state is 1 or 4. - `outScoresubj()`: Iterates `scoresubj` array (up to 0x18 e
//   -> src/gamelogic/game_loop.h (GameState::scoresubj)
// 0x6d508c _ZL8kirastar — [BLOCK_F_SCORE.md] e identical persisted byte, not just conceptually related. ### outKiraStar / inKiraStar - `outKiraStar(int idx)`: Sets kirastar state to 4 (show). Cal
//   -> src/gamelogic/game_loop.h (GameState::kirastar)
// 0x6d5494 _ZL13StIntDispMode — [BLOCK_D_DEPARTURE.md]  Mode 1: Fade In & Station Intro - Waits for `fadeInMap(0)` to complete (returns 0). - Calls `OpenStationInt()` (sets `StIntDispMode = 1` -- begins st
// -> src/gamelogic/game_loop.h (GameState::stIntDispMode)
// 0x6d5498 _ZL14stationIntMode — [BLOCK_G_PROGRESSION.md] 1) - If `dia_status+0x08` (route selection) != -1, uses `getStnameToAllSt_Route_direct` to find sub-route boundaries - `stationIntMode`: 0=normal, 2=s
//   -> src/gamelogic/game_loop.h (GameState::stationIntMode)
// 0x6d54b0 _ZL10DispEndFlg — [BLOCK_D_DEPARTURE.md] `cnt`. - Calls `CheckStartStationInt()`: Returns true when station intro display is finished (checks `stationIntMode`, `DispEndFlg`, `RouteDispCnt`, a
// -> src/gamelogic/game_loop.h (GameState::dispEndFlg)
// 0x6d54b4 _ZL12RouteDispCnt — [BLOCK_D_DEPARTURE.md]  `CheckStartStationInt()`: Returns true when station intro display is finished (checks `stationIntMode`, `DispEndFlg`, `RouteDispCnt`, and `PcmCheckPl
// -> src/gamelogic/game_loop.h (GameState::routeDispCnt)
// 0x6d54b8 _ZL10nowStation — [BLOCK_G_PROGRESSION.md] 3` (out param) and `param_4` (next station out param) ### Station Tracking The game tracks stations via two globals: `nowStation` and `nextStation`. *
// -> src/gamelogic/native_ports.h (siView24 file-static)
// 0x6d54bc _ZL11nextStation — [BLOCK_G_PROGRESSION.md] y different means depending on mode — a station-status-local cache of the next-station index, distinct from the global `nextStation` also documented i
// -> src/gamelogic/native_ports.h (siBound28 file-static)
// 0x6d54c4 _ZL9DispDiaNo — [BLOCK_B_GAMELOOP.md] c/local- linkage functions, same Ghidra symbol-resolution limitation already documented elsewhere this session for `DispDiaNo`/`Pmenu_Arrow_Move_Proc`
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d54c8 _ZZL18BlackMaskTopBottomvE2rp — [BLOCK_D_DEPARTURE.md]  station}` matching pairs), builds a **letterboxing effect** — two black bars (top and bottom, via two `entryFastBox1`/`BlackMaskTopBottom` calls with
//   -> [LOCAL]
// 0x5bfe04 _ZZ14DispTrainLightvE4ypos — [BLOCK_J_RENDERING.md] Feather` and `ScreenEffectFocusDepth` every frame, but both are no-op identity stubs (`return param_1`). It also calls `DispTrainLight` (live, not an 
//   -> src/render/renderer.h
// 0x6d5570 _ZL9plkeylock — [BLOCK_A_PLATFORM.md] ey`'s menu-navigation bitmask — not decompiled further to confirm individual bit meanings this pass. - **The `plkeylock` gate `setPlayKey` checks is d
//   -> src/gamelogic/game_loop.h (GameState::playKeyLock)
// 0x6d5588 _ZL7mninkey — [BLOCK_A_PLATFORM.md] *`setPlayKey`/`plkey`/`plkey_just` — a second, previously-undocumented normalized input bitmask sibling to `mnkey`/`mninkey`, new finding.** `setGameK
//   -> src/gamelogic/game_loop.h (GameState::mninkey)
// 0x6d5590 _ZL7padtype — [BLOCK_A_PLATFORM.md] rame input pipeline, is where `isdencon` actually gets its *live* value: `isdencon = IsDencon(0)`. It also derives `padtype` from `isdencon` (`1` if `
//   -> [REVISIT] (reviewed 2026-09-12: Address confirmed; no stored global, but a functional equivalent now exists: get)
// 0x6d55e0 _ZL12userViewType — [BLOCK_J_RENDERING.md] ou" (conductor) camera.** Decompiling `changeGameViewType(int)` (`0x1dc230`, the single setter for both `ViewType` and `userViewType` — previously onl
//   -> src/sound/sound.h
// 0x6d5614 _ZL9_ViewCant — [BLOCK_J_RENDERING.md]  result through the exact same `(prev + prev*6.0 + new) * 0.125` exponential smoothing formula `GameViewProc`'s own `_ViewCant` computation already us
//   -> src/gamelogic/game_loop.h (GameState::cantAngle)
// 0x6d56a0 _ZL14_CockpitEyePos — [BLOCK_J_RENDERING.md] tOuterView`'s caller) also resolves the source of `_CockpitType` — previously used throughout `GameViewProc` (indexing `_CockpitEyePos`/`_CockpitEyeRo
//   -> src/render/scene_camera.h (kCockpitEyePos)
// 0x6d56f4 _ZL14_CockpitEyeRot — [BLOCK_J_RENDERING.md] ler) also resolves the source of `_CockpitType` — previously used throughout `GameViewProc` (indexing `_CockpitEyePos`/`_CockpitEyeRot`) but never tra
//   -> src/render/scene_camera.h (kCockpitEyeRot)
// 0x6d5748 _ZL17AreaStartRoutepos — [BLOCK_J_RENDERING.md] ), computes `AreaPos` = the train's distance into the *current* macro segment (via `RilGetRoutePosDistForword` against `AreaStartRoutepos`, offset-cor
//   -> src/gamelogic/game_loop.h (GameState::areaStartRouteID)
// 0x6d5778 _ZL7AreaPos — [BLOCK_J_RENDERING.md] 600 entries) built once at route load by **`InitOuterView(float)`** (`0x1dde70`, called from `GameViewInit`), computes `AreaPos` = the train's distanc
// -> src/graphics/set_outer_view.h (view block w12 +0x30)
// 0x6d577c _ZL14TrainTopOffset — [BLOCK_J_RENDERING.md] nce into the *current* macro segment (via `RilGetRoutePosDistForword` against `AreaStartRoutepos`, offset-corrected by `TrainTopOffset`/`getOuterViewO
//   -> src/sound/sound.h
// 0x6d5780 _ZL12ViewMacroMul — [BLOCK_J_RENDERING.md] d interpolated every frame by `setOuterView` via `AreaPos`: `+0x00`/`+0x04` (a run-distance start/ end pair, scaled by `ViewMacroMul`), `+0x10`-`+0x28
// -> src/graphics/set_outer_view.h (view block w14 +0x38)
// 0x6d57b0 _ZL18_CameraRunRoutepos — [BLOCK_J_RENDERING.md] tion path.** Called only from `GameViewProc`'s `ViewType==3` branch (the wide-outer-view variant): copies `_CameraOfs`/`_CameraRunRoutepos`/ `_CameraR
//   -> src/render/renderer.h
// 0x6d57e0 _ZL10_CameraOfs — [BLOCK_J_RENDERING.md] pair, scaled by `ViewMacroMul`), `+0x10`-`+0x28` (three X/Y/Z camera- offset start/end pairs — position, computed into `_CameraOfs`), `+0x50`/ `+0x54`
//   -> src/render/renderer.h
// 0x6d5814 _ZL13_GameViewAttr — [BLOCK_J_RENDERING.md] nRoutepos`/ `_CameraRoll` (the interpolated per-frame values `setOuterView`/`ViewComSet` already compute) into a local `_GameViewAttr` staging struct,
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d58b4 _ZL10replayData — [BLOCK_J_RENDERING.md] e)` covering values this project had never enumerated before: - **`ViewType 4`**: a **replay/overrun camera** — reads `replayData` indexed by a per-st
//   -> src/assets/asset_pipeline.h
// 0x6d5de0 _ZL14trainrouteAddr — [BLOCK_J_RENDERING.md] tands**), and calls `SetViewCant2` for the cant/tilt angle at that position — storing the result in dedicated globals (`trainrouteAddr`/`trainLen`/`tr
//   -> src/gamelogic/game_loop.h (GameState::trainrouteAddr0)
// 0x6d5de8 _ZL8trainLen — [BLOCK_J_RENDERING.md] ls `SetViewCant2` for the cant/tilt angle at that position — storing the result in dedicated globals (`trainrouteAddr`/`trainLen`/`trainDir`/ `trainCa
//   -> src/gamelogic/game_loop.h (GameState::trainLen)
// 0x6d5dec _ZL7CamRotx — [BLOCK_J_RENDERING.md] gh the `cameraNo` slot whose own writer still hasn't been found. - **`ViewType 6`**: a **debug free camera** — reads `CamRotx`/`CamRoty`/ `CamLen` glo
//   -> src/gamelogic/game_loop.h (GameState::camRotX)
// 0x6d5df0 _ZL6CamLen — [BLOCK_J_RENDERING.md] whose own writer still hasn't been found. - **`ViewType 6`**: a **debug free camera** — reads `CamRotx`/`CamRoty`/ `CamLen` globals via `getTransPosXZ
//   -> src/gamelogic/game_loop.h (GameState::camLen)
// 0x6d5df4 _ZL7CamRoty — [BLOCK_J_RENDERING.md] meraNo` slot whose own writer still hasn't been found. - **`ViewType 6`**: a **debug free camera** — reads `CamRotx`/`CamRoty`/ `CamLen` globals via `
//   -> src/gamelogic/game_loop.h (GameState::camRotY)
// 0x6d5df8 _ZL9trainCant — [BLOCK_J_RENDERING.md] he cant/tilt angle at that position — storing the result in dedicated globals (`trainrouteAddr`/`trainLen`/`trainDir`/ `trainCant`) that `GameViewProc
//   -> src/gamelogic/game_loop.h (GameState::trainCant)
// 0x6d5dfc _ZL8trainDir — [BLOCK_J_RENDERING.md] Cant2` for the cant/tilt angle at that position — storing the result in dedicated globals (`trainrouteAddr`/`trainLen`/`trainDir`/ `trainCant`) that `
//   -> src/gamelogic/game_loop.h (GameState::trainDir)
// 0x5bfe08 _ZL6kandat — [BLOCK_K_SOUND.md] rrent station, then calls `VoicePlay2`. - **Kanko (chime) system**: `PlayKanko_LateStation`/`PlayKanko_Etc` index into `kandat` (`0x28`-byte entries) 
//   -> src/assets/asset_pipeline.h
// 0x5bfea8 _ZZ22PlayKanko_StationStartvE5kanko — [BLOCK_K_SOUND.md]  **`getAtcLimitKanko` decompiled too — resolves the "why does the station-start chime depend on ATC state" detail from `PlayKanko_StationStart` (`BLOC
//   -> [LOCAL]
// 0x5bfee0 _ZZ21PlayKanko_StartSignaliE5kanko — [BLOCK_K_SOUND.md]  (`0x28`-byte entries) and call `EntryKankoList`. - **Kanko signal-announcement trio, new/previously undocumented**: `PlayKanko_StartSignal`/`PlayKank
//   -> [LOCAL]
// 0x5bfef0 _ZZ23PlayKanko_HeisokuSignaliiE5kanko — [BLOCK_K_SOUND.md] nd call `EntryKankoList`. - **Kanko signal-announcement trio, new/previously undocumented**: `PlayKanko_StartSignal`/`PlayKanko_HeisokuSignal`/`PlayKa
//   -> [LOCAL]
// 0x5bff08 _ZZ13PlayKanko_AtciE5kanko — [BLOCK_F_SCORE.md] Limit`, already in this file's bonus table). `setAtcLimit`'s sole other action (found this session, tracing its callee `PlayKanko_Atc`) is to fire a s
//   -> [LOCAL]
// 0x5bff18 _ZZ20PlayKanko_SpeedLimitiE5kanko — [BLOCK_E_PHYSICS.md] s `comLim` and `comLimNext` - Calls `initJudgeOverSpeed()` to reset overspeed cooldown - Displays speed limit sign via `PlayKanko_SpeedLimit` ### cont
//   -> [LOCAL]
// 0x5bff28 _ZZ18PlayKanko_LongStopvE5kanko — [BLOCK_F_SCORE.md] `PcmPlay(0x8A4, 0)`: Exact stop celebration sound. - `PlayKanko_LateStation()`: Lateness announcement (at 60s late). - `PlayKanko_LongStop()`: Long st
//   -> [LOCAL]
// 0x5bff40 _ZZ23PlayKanko_LongStopNoProvE5kanko — [BLOCK_F_SCORE.md]  - `PlayKanko_LateStation()`: Lateness announcement (at 60s late). - `PlayKanko_LongStop()`: Long stop announcement. - `PlayKanko_LongStopNoPro()`: Lo
//   -> [LOCAL]
// 0x5bff50 _ZZ21PlayKanko_LateStationvE5kanko — [ROUTE_PLAYTEST_JOURNAL2.md] - param_1 = lateness in time units - Skips if `getGameMode() == 2` (ATC tutorial) - If `param_1 == 0x3C` (60 seconds): `PlayKanko_LateStation()` (anno
//   -> [LOCAL]
// 0x6d5e30 _ZL12KankoStopFlg — [BLOCK_K_SOUND.md] ko_playlst`/`KankoPlaySE`/`GapTime`/ `kanko_endflag`. `InitKankoFlg` is its thin wrapper: resets two additional flags (`KankoStopFlg`, `KankoLateFlg` 
//   -> [REVISIT] (reviewed 2026-09-12: Address confirmed, but clean-room equivalent EXISTS: GameState::kankoStopFlg (ga)
// 0x6d5e34 _ZL12KankoLateFlg — [BLOCK_K_SOUND.md] koPlaySE`/`GapTime`/ `kanko_endflag`. `InitKankoFlg` is its thin wrapper: resets two additional flags (`KankoStopFlg`, `KankoLateFlg` — the late-stati
//   -> [REVISIT] (reviewed 2026-09-12: Address confirmed, but clean-room equivalent EXISTS: GameState::kankoStopFlg (ga)
// 0x6d5e38 _ZZ21PlayKanko_JonaiSignaliiE5kanko — [BLOCK_K_SOUND.md] - **Kanko signal-announcement trio, new/previously undocumented**: `PlayKanko_StartSignal`/`PlayKanko_HeisokuSignal`/`PlayKanko_JonaiSignal` (all `0x1
//   -> [LOCAL]
// 0x6d5e68 _ZZ17PlayKanko_StationiiiE5kanko — [BLOCK_B_GAMELOOP.md] ffset+4] but <= DAT[offset+8]: grade 2, setBonusScore(0xA) - |timeDiff| > DAT[offset+8]: grade 0, no bonus - Also calls PlayKanko_Station for announce
//   -> [LOCAL]
// 0x6d5ea8 _ZZ21PlayKanko_StationMiniiE5kanko — [BLOCK_B_GAMELOOP.md] iff| > DAT[offset+8]: grade 0, no bonus - Also calls PlayKanko_Station for announcement - gameMode 2 (conductor): calls PlayKanko_StationMini instead 
//   -> [LOCAL]
// 0x6d5ec0 _ZL9kanko_lst — [BLOCK_K_SOUND.md] playlist GapTime = DAT_006d5ec4; if (list[0] != -2) { KankoPlaySE = 1; KankoSE_Channel = DriverPlay(kanko_lst); // <-- routes through DriverPlay, } //
//   -> [REVISIT] (reviewed 2026-09-12: Address confirmed, but clean-room equivalent EXISTS: GameState::kankoLst (game_l)
// 0x6d6050 _ZL15KankoSE_Channel — [BLOCK_K_SOUND.md]  // as the main PCM playlist GapTime = DAT_006d5ec4; if (list[0] != -2) { KankoPlaySE = 1; KankoSE_Channel = DriverPlay(kanko_lst); // <-- routes thro
//   -> src/sound/sound.h
// 0x6d6054 _ZL13kanko_playlst — [BLOCK_K_SOUND.md]  // slot 0 free memcpy(&kanko_lst, list, len * 8); // 8-byte-stride entries, same format kanko_playlst = &kanko_lst; // as the main PCM playlist GapTi
//   -> src/gamelogic/game_loop.h (GameState::kankoPlaylst)
// 0x6d6058 _ZL11KankoPlaySE — [BLOCK_K_SOUND.md] kanko_lst; // as the main PCM playlist GapTime = DAT_006d5ec4; if (list[0] != -2) { KankoPlaySE = 1; KankoSE_Channel = DriverPlay(kanko_lst); // <-- r
//   -> src/sound/sound.h
// 0x6d605c _ZL7GapTime — [BLOCK_K_SOUND.md] -byte-stride entries, same format kanko_playlst = &kanko_lst; // as the main PCM playlist GapTime = DAT_006d5ec4; if (list[0] != -2) { KankoPlaySE = 1
//   -> src/gamelogic/game_loop.h (GameState::kankoGapTime)
// 0x6d6060 _ZL13kanko_endflag — [BLOCK_K_SOUND.md] onfirming kanko chimes use if (KankoSE_Channel == -1) return; // the driver-SFX volume channel kanko_endflag = 0; setVoiceEndflag(KankoSE_Channel, ...
//   -> src/gamelogic/game_loop.h (GameState::kankoEndflag)
// 0x5bff68 _ZZL16controlRailRunSevE5limit — [BLOCK_K_SOUND.md] ther than just an offset. - **Index 1, renamed `gamese_ctlRailRun`**: driven by a local static array literally named `controlRailRunSe()::seno` inside
//   -> src/sound/sound.h
// 0x6d63f8 _ZL5ttlBk — [BLOCK_K_SOUND.md] ain`.** This is the "passing/oncoming train" sound (code `0xa7`), and it directly explains the previously-mysterious `ttlBk+0x20` proximity logic this
//   -> src/gamelogic/game_loop.h (GameState::ttlBk0)
// 0x6d6408 _ZL4sech — [BLOCK_K_SOUND.md] initEngineSe()` (`Play = 0`, plus clears the entire per-slot pitch/volume/channel state pool — `pitBk`/`volBk`/`sech`/`f_vol`/`seint`, all reset to `-
//   -> src/sound/sound.h
// 0x6d6428 _ZL5seint — [BLOCK_K_SOUND.md]  (`Play = 0`, plus clears the entire per-slot pitch/volume/channel state pool — `pitBk`/`volBk`/`sech`/`f_vol`/`seint`, all reset to `-1`/`0`) and `of
//   -> src/sound/sound.h
// 0x6d6448 _ZL5volBk — [BLOCK_K_SOUND.md] ple**: `initEngineSe()` (`Play = 0`, plus clears the entire per-slot pitch/volume/channel state pool — `pitBk`/`volBk`/`sech`/`f_vol`/`seint`, all res
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d6468 _ZL5pitBk — [BLOCK_K_SOUND.md] /off triple**: `initEngineSe()` (`Play = 0`, plus clears the entire per-slot pitch/volume/channel state pool — `pitBk`/`volBk`/`sech`/`f_vol`/`seint`,
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d6488 _ZL4Play — [BLOCK_D_DEPARTURE.md] # Block D: Play Initiation & Station Departure ## Overview Block D covers the state machines and functions that govern how the game initiates play at 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d6490 _ZL5f_vol — [BLOCK_K_SOUND.md] ineSe()` (`Play = 0`, plus clears the entire per-slot pitch/volume/channel state pool — `pitBk`/`volBk`/`sech`/`f_vol`/`seint`, all reset to `-1`/`0`)
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
//   -> src/gamelogic/game_loop.h (GameState::trType)
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d64bc _ZZ12InitMainGamevE6light0 — [BLOCK_J_RENDERING.md] /`p4` are almost certainly in the same world-space distance unit the HUD uses for meters. Two call sites matter: - **`InitMainGame`** (`0x1e1900`, run
//   -> [LOCAL]
// 0x6d64d0 _ZZ12InitMainGamevE6light1 — [BLOCK_J_RENDERING.md] /`p4` are almost certainly in the same world-space distance unit the HUD uses for meters. Two call sites matter: - **`InitMainGame`** (`0x1e1900`, run
//   -> [LOCAL]
// 0x6d64e4 _ZZ12InitMainGamevE6light2 — [BLOCK_J_RENDERING.md] /`p4` are almost certainly in the same world-space distance unit the HUD uses for meters. Two call sites matter: - **`InitMainGame`** (`0x1e1900`, run
//   -> [LOCAL]
// 0x6d64f8 _ZZ12InitMainGamevE4col0 — [BLOCK_J_RENDERING.md] /`p4` are almost certainly in the same world-space distance unit the HUD uses for meters. Two call sites matter: - **`InitMainGame`** (`0x1e1900`, run
//   -> [LOCAL]
// 0x6d650c _ZZ12InitMainGamevE4col1 — [BLOCK_J_RENDERING.md] /`p4` are almost certainly in the same world-space distance unit the HUD uses for meters. Two call sites matter: - **`InitMainGame`** (`0x1e1900`, run
//   -> [LOCAL]
// 0x6d6520 _ZZ12InitMainGamevE4col2 — [BLOCK_J_RENDERING.md] /`p4` are almost certainly in the same world-space distance unit the HUD uses for meters. Two call sites matter: - **`InitMainGame`** (`0x1e1900`, run
//   -> [LOCAL]
// 0x6d6534 _ZZ12InitMainGamevE3amb — [BLOCK_J_RENDERING.md] /`p4` are almost certainly in the same world-space distance unit the HUD uses for meters. Two call sites matter: - **`InitMainGame`** (`0x1e1900`, run
//   -> [LOCAL]
// 0x5c8998 _ZL12tempword_txm — [BLOCK_J_RENDERING.md] ata, parsed via `DatGetTag`) — uploads the atlas as a GPU texture (`CreateALTexture`, twice: `permanentword_txm` and `tempword_txm`, two separate text
//   -> src/graphics/seam_mirrors.h (tempwordTxmMirror)
// 0x6d6548 _ZL17permanentword_txm — [BLOCK_J_RENDERING.md] anjipack"` (packed metadata, parsed via `DatGetTag`) — uploads the atlas as a GPU texture (`CreateALTexture`, twice: `permanentword_txm` and `tempword
//   -> src/graphics/seam_mirrors.h (kanjiSysMirror)
// 0x6d6598 _ZL6kmBuff — [BLOCK_J_RENDERING.md] handles sharing one loaded atlas), then allocates a **circular pool of `slotCount` glyph slots** (`80` bytes/slot, `kmBuff`/`kmBuff_search`/`kmBuff_en
//   -> src/gamelogic/game_loop.h (GameState::kmBuff)
// 0x6d659c _ZL10kmBuff_end — [BLOCK_J_RENDERING.md] d atlas), then allocates a **circular pool of `slotCount` glyph slots** (`80` bytes/slot, `kmBuff`/`kmBuff_search`/`kmBuff_end`), each pre-tagged with
//   -> src/graphics/seam_mirrors.h (kanjiSysMirror + 0x54, via p_kanjiSys)
// 0x6d65d0 _ZL13kmBuff_search — [BLOCK_J_RENDERING.md] haring one loaded atlas), then allocates a **circular pool of `slotCount` glyph slots** (`80` bytes/slot, `kmBuff`/`kmBuff_search`/`kmBuff_end`), each
//   -> src/sound/sound.h
// 0x6d65d8 _ZL11tempwordChk — [BLOCK_J_RENDERING.md] irect UV offset into `permanentword_txm`; types `≤2` instead go through a **210-slot temp-word allocation table** (`tempwordChk[0xd2]`, first-empty-sl
//   -> src/graphics/seam_mirrors.h (kanjiSysMirror +0x90)
// 0x6d66c8 _ZL9lightinfo — [BLOCK_J_RENDERING.md]  parameters (J3). Live memory read confirmed its value: **`128.0`**. The underlying light *direction and color* data (`lightinfo`, populated once via 
//   -> src/render/renderer.h
// 0x6d67d4 _ZL7loadcnt — [BLOCK_C_MENU.md] r input, new/previously undocumented `procLoadPut` (`0x1e2ee4`) draws a **3-blade rotating loading indicator** during `loadcnt`-gated load screens (a 
//   -> src/gamelogic/game_loop.h (GameState::loadcnt)
// 0x6d67d8 _ZL5loadx — [BLOCK_C_MENU.md] by where in the cycle each blade currently sits). **The genuinely notable part**: the spinner's on-screen *position* (`loadx`/`loady`) isn't fixed — e
//   -> src/gamelogic/game_loop.h (GameState::loadx)
// 0x6d67dc _ZL5loady — [BLOCK_C_MENU.md]  in the cycle each blade currently sits). **The genuinely notable part**: the spinner's on-screen *position* (`loadx`/`loady`) isn't fixed — every fra
//   -> src/gamelogic/game_loop.h (GameState::loady)
// 0x6d67e0 _ZZ12setMenuDianoiE9MenuDiano — [BLOCK_C_MENU.md]  | v GameGo(1 or 3) + setMenuDiano + setGameStatusContinue | v DAT_006dca6c=2 -> menuinfo=5 -> fade out -> setNextPr
//   -> src/sound/sound.h
// 0x6d67e8 _ZZL8playDemoiE4mode — [BLOCK_J_RENDERING.md] w-up same session.** Checked each of `changeGameViewType`'s six known callers' disassembly for a literal `8` argument: `playDemo` passes `3`, `mapView
//   -> [LOCAL]
// 0x6d67ec _ZZL8playDemoiE3cnt — [BLOCK_J_RENDERING.md] w-up same session.** Checked each of `changeGameViewType`'s six known callers' disassembly for a literal `8` argument: `playDemo` passes `3`, `mapView
//   -> [LOCAL]
// 0x6d67f0 _ZZ14checkStartDemoiE12startdemoFlg — [CONTEXT_DUMP.md] e`; `MytrainPlay(0xa0)`; → mode 4. - **4** (Normal Mode, `getGameMode()!=1`): `setMainMapMode(2)` (driving map mode) + `checkStartDemo(1)` + `GameCond
//   -> [LOCAL]
// 0x6d67f4 _ZL8fadeMode — [BLOCK_J_RENDERING.md] layer's own driven train, specifically for this cinematic shot. `checkStartDemoFade` is a two-mode fade-progress poll (`fadeMode==1`: fading out, done
//   -> src/gamelogic/game_loop.h (GameState::fadeMode)
// 0x6d6804 _ZL13ann_startdist — [BLOCK_K_SOUND.md] nough past // ann_startdist, gated by ConductModeCheck's own distance/mode logic. if (syupatu.pending && (RunDist - ann_startdist) > syupatu.threshold
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d6808 _ZL7syupatu — [BLOCK_K_SOUND.md] lecture */) && opt->at(0x20) != 1) { // <-- voice-announcements-disabled gate VoicePlay2(&syupatu.playlist); } syupatu.pending = false; } // Arrival a
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d6814 _ZL7tochaku — [BLOCK_K_SOUND.md] xt station) drops // below a threshold, same gating pattern. if (tochaku.pending && _DistNext < 10.0 && _DistNext < tochaku.threshold && ConductModeCh
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d7398 _ZZL19MakeAnnouceQuestioniiE6anscnt — [ROUTE_PLAYTEST_JOURNAL2.md] r door | | CheckConductorRunDoor (0x1E6334) | — | Conductor run door | | CheckDoorClose (0x1E619C) | — | Door close | | MakeAnnouceQuestion (0x1E5B58)
//   -> [LOCAL]
// 0x6d739c _ZL12MakeQuestion — [BLOCK_K_SOUND.md] correctStation) { setBonusScore(CorrectGrade[anscnt]); // CorrectGrade = {0x1F,0x1E,0x1D} @ 0x42C2C8 MakeQuestion = 0; // indexed by attempt count -- 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d73c8 _ZL15DispQuestionFlg — [BLOCK_D_DEPARTURE.md] its at `r10+0x2c` in a small static struct based at `0x6d7398` (which also holds `MakeQuestion`@+4, `ConStTbl`@+8, `DispQuestionFlg`@+0x30); the "fres
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d73cc _ZZL15SetFastAnnounceiiE6pcmflg — [BLOCK_K_SOUND.md] s for these three rows, now backed by the concrete implementing function rather than inferred from naming alone. **`SetFastAnnounce`/`SetEndAnnouce` d
//   -> src/sound/sound.h
// 0x6d73d0 _ZL9startcond — [BLOCK_K_SOUND.md] CheckPlayList() != 0) return false; // wait for any current playlist first cond = isArrival ? arricecond : startcond; if (cond has no playlist at +0x2
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d73d4 _ZL10arricecond — [BLOCK_K_SOUND.md] ing if (PcmCheckPlayList() != 0) return false; // wait for any current playlist first cond = isArrival ? arricecond : startcond; if (cond has no playl
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6d73d8 _ZZL13SetEndAnnouceiiE3flg — [BLOCK_K_SOUND.md] ; } // fire once else if (PcmCheck() != 0) return 1; // wait for completion } ... } bool SetEndAnnouce(int trigger, int isArrival) { if (trigger == -1
//   -> src/sound/sound.h
// 0x6d73dc _ZL11CondModeFlg — [BLOCK_D_DEPARTURE.md] `CondFunc`'s entries are themselves init/poll-shaped functions rather than one-shot actions. A short-circuit: when `CondModeFlg==0` (no challenge acti
//   -> [REVISIT] (reviewed 2026-09-12: Address confirmed in dgf, but a clean-room equivalent DOES exist: GameState::con)
// 0x6d73e0 _ZL11CondFuncFlg — [BLOCK_D_DEPARTURE.md] `ConductModeCheck(distance, param2)`** is the **per-frame driver**: a function-pointer-table state machine (`CondFunc[CondFuncFlg]`, indexed by a glob
//   -> [REVISIT] (reviewed 2026-09-12: Address confirmed in dgf, but a clean-room equivalent DOES exist: GameState::con)
// 0x6d73e4 _ZZ15ConductDoorFunciE4mode — [BLOCK_B_GAMELOOP.md] { case 1: EndRunLecture(1); // Tutorial end case 2,3: setMainMapMode(10); // ConductDoorFunc case 4: setEndMapMode(0); setMainMapMode(9); setNochBrake
//   -> [LOCAL]
// 0x6d73e8 _ZZ15ConductDoorFunciE5frame — [BLOCK_B_GAMELOOP.md] { case 1: EndRunLecture(1); // Tutorial end case 2,3: setMainMapMode(10); // ConductDoorFunc case 4: setEndMapMode(0); setMainMapMode(9); setNochBrake
//   -> [LOCAL]
// 0x6d73ec _ZL7DoorChk — [BLOCK_F_SCORE.md] or side from schedule data `schedule[station*0x28+0x24]` (bit 0x40000000 = left, bit 0x8 = right). - **Correct door**: `DoorChk = 2`, `setBonusScore(0
//   -> [REVISIT] (reviewed 2026-09-12: Address confirmed in dgf, but a clean-room equivalent DOES exist with identical )
// 0x6d73f4 _ZL10AutoRunFlg — [BLOCK_B_GAMELOOP.md]  sibling functions decompiled, completing the family:** - **`CheckAutoRunMove`** (`0x1e6310`): trivial getter, `return AutoRunFlg;` — this is the gate
//   -> src/gamelogic/game_loop.h (GameState::autoRunFlg)
// 0x6d7428 _ZZL10cursor_outvE3frm — [BLOCK_H_WINLOSE.md] ted in the field table below but previously without its own dispatch table identified) — **`cursor_none`/`cursor_in`/`cursor_out`**, the Yes/No cursor
//   -> [LOCAL]
// 0x6d7434 _ZZL9cursor_invE5selbk — [BLOCK_H_WINLOSE.md] lready listed in the field table below but previously without its own dispatch table identified) — **`cursor_none`/`cursor_in`/`cursor_out`**, the Yes
//   -> [LOCAL]
// 0x6d7438 _ZZL9cursor_invE3frm — [BLOCK_H_WINLOSE.md] lready listed in the field table below but previously without its own dispatch table identified) — **`cursor_none`/`cursor_in`/`cursor_out`**, the Yes
//   -> [LOCAL]
// 0x6d743c _ZZL9title_outvE3frm — [BLOCK_H_WINLOSE.md] ed above. - `ttlFunc[0..3]` @ `0x42c318`, indexed by `goFunc` (`0x6d7424`) — **`title_wait`/`title_in`/`title_flush`/`title_out`**. Purely cosmetic: a
//   -> [LOCAL]
// 0x6d7440 _ZZL8title_invE3frm — [BLOCK_H_WINLOSE.md] try flow already documented above. - `ttlFunc[0..3]` @ `0x42c318`, indexed by `goFunc` (`0x6d7424`) — **`title_wait`/`title_in`/`title_flush`/`title_o
//   -> [LOCAL]
// 0x6d7444 _ZZL8title_invE3flg — [BLOCK_H_WINLOSE.md] try flow already documented above. - `ttlFunc[0..3]` @ `0x42c318`, indexed by `goFunc` (`0x6d7424`) — **`title_wait`/`title_in`/`title_flush`/`title_o
//   -> [LOCAL]
// 0x6d7448 _ZZL9goFuncEndvE3mde — [ROUTE_PLAYTEST_JOURNAL2.md] etMainMapMode, gmOverInit, gmOverFuncMain, ttTrainInit, eventLimitStop, cancelLecture, mapstart_DoorClose, pFuncAllEnd, goFuncEnd, replayPlayProc, cha
//   -> [LOCAL]
// 0x6d7454 _ZZL9goFuncEndvE3frm — [ROUTE_PLAYTEST_JOURNAL2.md] etMainMapMode, gmOverInit, gmOverFuncMain, ttTrainInit, eventLimitStop, cancelLecture, mapstart_DoorClose, pFuncAllEnd, goFuncEnd, replayPlayProc, cha
//   -> [LOCAL]
// 0x6d7460 _ZZL14goFuncContinuevE3mde — [BLOCK_H_WINLOSE.md] sh decompilation shows unambiguously: `(*(code*)(&goFuncMain)[frm.ttlMde])()` runs first — `goFuncMain[]` (the goFuncIn/goFuncContinue/goFuncContSelec
//   -> [LOCAL]
// 0x6d7464 _ZZL14goFuncContinuevE3frm — [BLOCK_H_WINLOSE.md] sh decompilation shows unambiguously: `(*(code*)(&goFuncMain)[frm.ttlMde])()` runs first — `goFuncMain[]` (the goFuncIn/goFuncContinue/goFuncContSelec
//   -> [LOCAL]
// 0x6d7468 _ZZL8goFuncInvE3mde — [BLOCK_K_SOUND.md] ble: `initPause` (stop announcements when the game is paused), `endMapStation` (route/station-transition cleanup), and `goFuncIn` (the game-over scree
//   -> [LOCAL]
// 0x6d746c _ZZL8goFuncInvE3frm — [BLOCK_K_SOUND.md] ble: `initPause` (stop announcements when the game is paused), `endMapStation` (route/station-transition cleanup), and `goFuncIn` (the game-over scree
//   -> [LOCAL]
// 0x60552c _ZZ7mapFadeiE1p — [BLOCK_F_SCORE.md] map, then transition to mode 3. - **Mode 3**: Init replay camera (`setReplayCamera`), `RendMapON()`, `initMapTrain()`, `mapFade(-1)`. - **Mode 4**: Wa
//   -> [LOCAL]
// 0x6d74e0 _ZZ7mapFadeiE4mode — [BLOCK_F_SCORE.md] map, then transition to mode 3. - **Mode 3**: Init replay camera (`setReplayCamera`), `RendMapON()`, `initMapTrain()`, `mapFade(-1)`. - **Mode 4**: Wa
//   -> [LOCAL]
// 0x6d74e4 _ZZ7mapFadeiE3len — [BLOCK_F_SCORE.md] map, then transition to mode 3. - **Mode 3**: Init replay camera (`setReplayCamera`), `RendMapON()`, `initMapTrain()`, `mapFade(-1)`. - **Mode 4**: Wa
//   -> [LOCAL]
// 0x6d74e8 _ZZ7mapFadeiE3rot — [BLOCK_F_SCORE.md] map, then transition to mode 3. - **Mode 3**: Init replay camera (`setReplayCamera`), `RendMapON()`, `initMapTrain()`, `mapFade(-1)`. - **Mode 4**: Wa
//   -> [LOCAL]
// 0x6d74ec _ZZ9fadeInMapiE4mode — [BLOCK_D_DEPARTURE.md] ::StationStart` (static local) **Initialization** (param_1 == -1): Calls `outGuideAll()`, `EntryDispStartStation(-1)`, `fadeInMap(-1)`, `InitStationIn
//   -> [LOCAL]
// 0x6d74f0 _ZZ9fadeInMapiE5frame — [BLOCK_D_DEPARTURE.md] ::StationStart` (static local) **Initialization** (param_1 == -1): Calls `outGuideAll()`, `EntryDispStartStation(-1)`, `fadeInMap(-1)`, `InitStationIn
//   -> [LOCAL]
// 0x6d74f4 _ZZ10fadeOutMapiE4mode — [BLOCK_D_DEPARTURE.md]  | gameOver | Game over | | 7 | pause | Pause | | 8 | fadeOutMap | Fade out | | 9 | fadeOutMapWait | Fade out wait | | 10 | ConductDoor | Conductor do
//   -> [LOCAL]
// 0x6d74f8 _ZZ10fadeOutMapiE5frame — [BLOCK_D_DEPARTURE.md]  | gameOver | Game over | | 7 | pause | Pause | | 8 | fadeOutMap | Fade out | | 9 | fadeOutMapWait | Fade out wait | | 10 | ConductDoor | Conductor do
//   -> [LOCAL]
// 0x6d750c _ZZ14fadeOutMapFunciE4mode — [GAME_ENGINE_RE.md]  5 | freeMapFunc | Free map resources | | 6 | gameOverMapFunc | Game-over screen | | 7 | pauseFunc | Pause menu | | 8 | fadeOutMapFunc | Fade out | | 
//   -> [LOCAL]
// 0x6d7510 _ZZ19fadeOutMapWait_FunciE4mode — [GAME_ENGINE_RE.md] ces | | 6 | gameOverMapFunc | Game-over screen | | 7 | pauseFunc | Pause menu | | 8 | fadeOutMapFunc | Fade out | | 9 | fadeOutMapWait_Func | Fade out
//   -> [LOCAL]
// 0x6d7960 _ZZ18shortReplayMapFunciE5frame — [BLOCK_D_DEPARTURE.md]  | startMapFunc | Station departure | | 2 | runMap | Running/driving | | 3 | shortReplayMapFunc | Station result/replay | | 4 | endMap | End-of-map tr
//   -> [LOCAL]
// 0x6d7964 _ZZ18shortReplayMapFunciE4mode — [BLOCK_D_DEPARTURE.md]  | startMapFunc | Station departure | | 2 | runMap | Running/driving | | 3 | shortReplayMapFunc | Station result/replay | | 4 | endMap | End-of-map tr
//   -> [LOCAL]
// 0x6d7968 _ZZ18shortReplayMapFunciE6keyold — [BLOCK_D_DEPARTURE.md]  | startMapFunc | Station departure | | 2 | runMap | Running/driving | | 3 | shortReplayMapFunc | Station result/replay | | 4 | endMap | End-of-map tr
//   -> [LOCAL]
// 0x6d7970 _ZZ12startMapFunciE3cnt — [BLOCK_D_DEPARTURE.md] ----|-----------------|----------------------------| | 0 | initMap | Map initialization | | 1 | startMapFunc | Station departure | | 2 | runMap | Runn
//   -> [LOCAL]
// 0x6d7974 _ZZ12startMapFunciE13morimori_wait — [BLOCK_D_DEPARTURE.md] ----|-----------------|----------------------------| | 0 | initMap | Map initialization | | 1 | startMapFunc | Station departure | | 2 | runMap | Runn
//   -> [LOCAL]
// 0x6d7978 _ZZ12startMapFunciE4mode — [BLOCK_D_DEPARTURE.md] ----|-----------------|----------------------------| | 0 | initMap | Map initialization | | 1 | startMapFunc | Station departure | | 2 | runMap | Runn
//   -> [LOCAL]
// 0x6d797c _ZZ12startMapFunciE10yurasi_cnt — [BLOCK_D_DEPARTURE.md] ----|-----------------|----------------------------| | 0 | initMap | Map initialization | | 1 | startMapFunc | Station departure | | 2 | runMap | Runn
//   -> [LOCAL]
// 0x6d7980 _ZZ12startMapFunciE8doorchan — [BLOCK_D_DEPARTURE.md] ----|-----------------|----------------------------| | 0 | initMap | Map initialization | | 1 | startMapFunc | Station departure | | 2 | runMap | Runn
//   -> [LOCAL]
// 0x6057f8 _ZZL18entryPauseMenuMainvE2sp — [BLOCK_H_WINLOSE.md]  fadeMCnt = 0; pFunc = 0; fadeMFlg = 1; // Menu fade-in // Create pause menu sprite (texture 0x13a) entryPauseMenuMain(); controlFadeCursor(frm=0xf, r
//   -> src/sound/sound.h
// 0x6d7988 _ZL6menuNo — [BLOCK_H_WINLOSE.md]  GameConditionBk |= 2; // Set pause flag (bit 1) GameCondition |= 2; fadeWFlg = 2; // White fade-in menuNo = 0; selMenu = 0; selBk = 0; nextSel = 0; f
//   -> src/gamelogic/core_types.h (PauseMenuState::menuNo)
// 0x6d798c _ZL5pFunc — [BLOCK_H_WINLOSE.md]  // White fade-in menuNo = 0; selMenu = 0; selBk = 0; nextSel = 0; fadeWCnt = 0; fadeMCnt = 0; pFunc = 0; fadeMFlg = 1; // Menu fade-in // Create paus
// -> src/gamelogic/game_loop.h (GameState::pfunc)
// 0x6d7990 _ZL7selMenu — [BLOCK_H_WINLOSE.md] Bk |= 2; // Set pause flag (bit 1) GameCondition |= 2; fadeWFlg = 2; // White fade-in menuNo = 0; selMenu = 0; selBk = 0; nextSel = 0; fadeWCnt = 0; f
//   -> src/sound/sound.h
// 0x6d7998 _ZL8fadeWFlg — [BLOCK_H_WINLOSE.md] # `initPause` ```c void initPause(void) { GameConditionBk |= 2; // Set pause flag (bit 1) GameCondition |= 2; fadeWFlg = 2; // White fade-in menuNo = 
//   -> src/gamelogic/core_types.h (PauseMenuState::fadeWFlg)
// 0x6d799c _ZL8fadeMFlg — [BLOCK_H_WINLOSE.md] / White fade-in menuNo = 0; selMenu = 0; selBk = 0; nextSel = 0; fadeWCnt = 0; fadeMCnt = 0; pFunc = 0; fadeMFlg = 1; // Menu fade-in // Create pause 
//   -> src/gamelogic/core_types.h (PauseMenuState::fadeMFlg)
// 0x6d79a0 _ZZL17controlFadeCursoriE3mbk — [BLOCK_H_WINLOSE.md] = 0; fadeMFlg = 1; // Menu fade-in // Create pause menu sprite (texture 0x13a) entryPauseMenuMain(); controlFadeCursor(frm=0xf, reg=1, mbk=0); SePlay(
//   -> [LOCAL]
// 0x6d79a4 _ZZL17controlFadeCursoriE3frm — [BLOCK_H_WINLOSE.md] = 0; fadeMFlg = 1; // Menu fade-in // Create pause menu sprite (texture 0x13a) entryPauseMenuMain(); controlFadeCursor(frm=0xf, reg=1, mbk=0); SePlay(
//   -> [LOCAL]
// 0x6d79a8 _ZZL17controlFadeCursoriE3reg — [BLOCK_H_WINLOSE.md] = 0; fadeMFlg = 1; // Menu fade-in // Create pause menu sprite (texture 0x13a) entryPauseMenuMain(); controlFadeCursor(frm=0xf, reg=1, mbk=0); SePlay(
//   -> [LOCAL]
// 0x6d79ac _ZL8fadeMCnt — [BLOCK_H_WINLOSE.md]  fadeWFlg = 2; // White fade-in menuNo = 0; selMenu = 0; selBk = 0; nextSel = 0; fadeWCnt = 0; fadeMCnt = 0; pFunc = 0; fadeMFlg = 1; // Menu fade-in 
//   -> src/gamelogic/core_types.h (PauseMenuState::fadeMCnt)
// 0x6d7a94 _ZZL11pFuncAllEndvE3mde — [ROUTE_PLAYTEST_JOURNAL2.md] MainBefore, setMainMapMode, gmOverInit, gmOverFuncMain, ttTrainInit, eventLimitStop, cancelLecture, mapstart_DoorClose, pFuncAllEnd, goFuncEnd, replay
//   -> [LOCAL]
// 0x6d7a98 _ZL8toneMode — [BLOCK_H_WINLOSE.md] nu fade animation (`contMde` 1=fade in 20 frames, 2=fade out), cursor selection (`curMde`), and screen tone animation (`toneMode` 1=fade in 30 frames 
//   -> src/gamelogic/core_types.h (PauseMenuState::toneMode)
// 0x6d7a9c _ZL9scrnTPoly — [BLOCK_H_WINLOSE.md] iseSe(); PcmStop(); stopKanko(); viberation(-1, 0, 0); // Stop vibration // Set screen tone (dark overlay) scrnTPoly = entryFastBox(...); toneFrm = 0;
//   -> src/render/renderer.h
// 0x6d7aa4 _ZL7nextSel — [BLOCK_H_WINLOSE.md] g (bit 1) GameCondition |= 2; fadeWFlg = 2; // White fade-in menuNo = 0; selMenu = 0; selBk = 0; nextSel = 0; fadeWCnt = 0; fadeMCnt = 0; pFunc = 0; f
//   -> src/sound/sound.h
// 0x6d7aa8 _ZL5selBk — [BLOCK_H_WINLOSE.md] Set pause flag (bit 1) GameCondition |= 2; fadeWFlg = 2; // White fade-in menuNo = 0; selMenu = 0; selBk = 0; nextSel = 0; fadeWCnt = 0; fadeMCnt = 0;
//   -> src/sound/sound.h
// 0x6d7ab0 _ZL8fadeWCnt — [BLOCK_H_WINLOSE.md] eCondition |= 2; fadeWFlg = 2; // White fade-in menuNo = 0; selMenu = 0; selBk = 0; nextSel = 0; fadeWCnt = 0; fadeMCnt = 0; pFunc = 0; fadeMFlg = 1; 
//   -> src/gamelogic/core_types.h (PauseMenuState::fadeWCnt)
// 0x6d89ac _ZL10replayInfo — [BLOCK_H_WINLOSE.md] packed input-key bitfields; this one is a much smaller, always-on **600-slot circular buffer of raw route positions** (`replayInfo`, `0x24`=36 bytes/s
//   -> src/gamelogic/game_loop.h (GameState::replayInfo)
// 0x6d89b0 _ZL15replayStartNoWk — [BLOCK_H_WINLOSE.md]  `shortReplayMapFunc` mode `3`'s `setSReplayMode(2)`)**: reads positions back out of the same buffer starting from `replayStartNoWk`, and — a nice det
//   -> src/gamelogic/game_loop.h (GameState::replayStartNoWk)
// 0x6d89b4 _ZL10replayMode — [BLOCK_H_WINLOSE.md] s), purely for the brief "here's your approach to the station" instant-replay clip shown by `shortReplayMapFunc`. - **`replayMode == 1` (recording — t
//   -> src/gamelogic/game_loop.h (GameState::replayMode)
// 0x6d89b8 _ZL13replayStartNo — [BLOCK_H_WINLOSE.md] E_POS*` parameter) into the circular buffer at `replayEndNo`, wrapping at `600`; once the buffer is full, advances `replayStartNo` in lockstep — a gen
//   -> src/gamelogic/game_loop.h (GameState::replayStartNo)
// 0x6d89bc _ZL11replayEndNo — [BLOCK_H_WINLOSE.md] *: every frame, pushes the current `{routeID, dist}` (from the `ROUTE_POS*` parameter) into the circular buffer at `replayEndNo`, wrapping at `600`; o
//   -> src/gamelogic/game_loop.h (GameState::replayEndNo)
// 0x6d89c0 _ZL14replayFrameAdd — [BLOCK_H_WINLOSE.md] a bit shared across both controller ports) to fast-forward the replay**: normally advances `1` buffer slot per call (`replayFrameAdd = 1`), or `3` slo
//   -> src/gamelogic/game_loop.h (GameState::replayFrameAdd)
// 0x6d89c4 _ZL13replayPlayFlg — [BLOCK_H_WINLOSE.md] ces `1` buffer slot per call (`replayFrameAdd = 1`), or `3` slots per call while the button is held. Playback stops (`replayPlayFlg = 0`) once it catc
// -> src/gamelogic/station_result.h (StationReplayClip::playing)
// 0x6d89e8 _ZL10mTrainAddr — [BLOCK_J_RENDERING.md] -interactive cutscene. **Follow-up, same session**: `onMapTrain`/`getMapTrainAddr` are thin accessors around a single `mTrainAddr` handle (`onMapTrain
//   -> src/gamelogic/game_loop.h (GameState::mTrainAddr)
// 0x6d89ec _ZL8onoffFlg — [BLOCK_J_RENDERING.md] n accessors around a single `mTrainAddr` handle (`onMapTrain` calls the already-documented `onRilTrain` on it and sets `onoffFlg=1`) — confirms "map t
//   -> src/gamelogic/game_loop.h (GameState::onoffFlg)
// 0x6d8af0 _ZL13RouteTableAll — [FEASIBILITY_REIMPLEMENTATION.md] nate systems, with boundary spans clamped to the resident `RailTable` window. A global-xref audit also rules out `RouteTableAll` as a hidden fallback:
//   -> src/assets/asset_pipeline.h
// 0x6d8b04 _ZL12RouteBinAddr — [BLOCK_G_PROGRESSION.md] do not reveal a hidden rebasing layer. `setMapData` first sets both `RouteTableAll` and `RouteTable` to the line-level `RouteBinAddr+1` table before b
//   -> src/gamelogic/game_loop.h (GameState::routeBinAddr)
// 0x6d8b40 _ZL8readMode — [BLOCK_J_RENDERING.md] -area prefetch. It stops rendering, compares the current and target time-mode-selected stage-data pointers, and chooses readMode `3` for the same game
//   -> src/gamelogic/game_loop.h (GameState::readMode)
// 0x6d8b44 _ZL13jumpStationNo — [BLOCK_J_RENDERING.md] s `GameMappingDataMap(MapBank)`, `GameViewInit()`, and `TransAllTexFast()`, then the coordinator clears `readMode` and `jumpStationNo`. The accessor b
//   -> src/gamelogic/game_loop.h (GameState::jumpStationNo)
// 0x6d8b48 _ZL15_StartRouteDown — [BLOCK_G_PROGRESSION.md] t and normalizes the value as `direction == 0 ? -1 : 1`. `GetStartRoute` ignores its own integer parameter and selects `_StartRouteDown` for nonzero `
// -> src/gamelogic/game_loop.h (GameState::startRouteDown)
// 0x6d8b4c _ZL13_StartRouteUp — [BLOCK_G_PROGRESSION.md] 1 : 1`. `GetStartRoute` ignores its own integer parameter and selects `_StartRouteDown` for nonzero `GetStageDir()` or `_StartRouteUp` for zero. `MapI
// -> src/gamelogic/game_loop.h (GameState::startRouteUp)
// 0x6d8b60 _ZL12SpecialModel — [BLOCK_J_RENDERING.md] ete case of the `xrefs` tool giving a false negative. **`CheckSpecialModel`/`GetSigAnimNo` traced**: the former builds `SpecialModel[]` by testing all
//   -> src/render/renderer.h
// 0x6dc9e8 _ZL15MapTexTransData — [BLOCK_J_RENDERING.md] ointer inside `_MapWork`'s buffers, not a static global. **Section-texture transition runtime closure (2026-08-02).** `MapTexTransData` at `0x006dc9e8
//   -> src/render/renderer.h
// 0x6dcb2c _ZL13menu_topneeds — [_extract_block_c.md] tion pointers (SubProc 0-19) for sub-process dispatch — NOT indexed by menuinfo, indexed by SubProc ID | | 0x006dcb2c | menu_topneeds | Initial menu b
//   -> src/gamelogic/game_loop.h (GameState::menuTopNeeds)
// 0x6dcb4c _ZL13OptionMenuTex — [BLOCK_C_MENU.md] x16` (22), loaded via the generic numeric-ID queue path (distinct from `MenuQueue`'s other two textures, `DiaThumbTex`/`OptionMenuTex`, which use name
//   -> src/render/renderer.h
// 0x6dcb60 _ZZL14default_choiceiE2cm — [BLOCK_K_SOUND.md]  decimal/hex synthetic-offset mixup). - **BGM volume**: `optiondata+0x24`, confirmed via both `getBgmVolume()` and `default_choice`'s `PcmChangeVolume
//   -> [LOCAL]
// 0x6dcb68 _ZZL15trainbuy_choiceiE2cm — [_extract_block_c.md] ut-purchasable diagram (availability_state==2); on confirm deducts credits and sets availability_state=1 | | 0x1f0064 | trainbuy_choice | SubProc 4: S
//   -> [LOCAL]
// 0x6dcb6c _ZZL16trainbuyq_choiceiE2cm — [_extract_block_c.md] 08 | default_choice | SubProc 2: Reset-to-default confirmation dialog (initOptionData + PcmChangeVolume) | | 0x1f0118 | trainbuyq_choice | SubProc 3: 
//   -> [LOCAL]
// 0x6dcb70 _ZZL12item_choice2iE2cm — [BLOCK_C_MENU.md] ry ``` [User selects route in menu] | v [MenuTask menuinfo=3, case 0, types 0xb-0xe] | v [loot_play or item_choice2] | +---> if isdencon==0: GameGo(1)
//   -> [LOCAL]
// 0x6dcb78 _ZZL11item_choiceiE2cm — [BLOCK_C_MENU.md] iVar4 == 0) { // Start route selection sub-menu *(iVar3 + 0x20) = 1; DAT_006dca70 = 0xb; SubProc = 0xb; item_choice(1); if (psVar2[5] != 0) Get_CopyGa
//   -> [LOCAL]
// 0x6dcb7c _ZZL14getcredit_playiE7initchk — [GAME_ENGINE_REVERSE_ENGINEERING.md] es the autosave word at `optiondata + 0x48` to zero. `checkAutoSave()` immediately returns false while it is zero, and `getcredit_play()` returns to t
//   -> [LOCAL]
// 0x6dcb80 _ZZL13player_choiceiE7cnt_flg — [_extract_block_c.md]  | SubProc 10: Model viewer mode | | 0x1f0524 | item_choice | SubProc 11: Item/loot selection sub-screen | | 0x1f0894 | player_choice | SubProc 12: Pl
//   -> [LOCAL]
// 0x6dcb84 _ZZL13player_choiceiE7cm_fast — [_extract_block_c.md]  | SubProc 10: Model viewer mode | | 0x1f0524 | item_choice | SubProc 11: Item/loot selection sub-screen | | 0x1f0894 | player_choice | SubProc 12: Pl
//   -> [LOCAL]
// 0x6dcb88 _ZZL13player_choiceiE2cm — [_extract_block_c.md]  | SubProc 10: Model viewer mode | | 0x1f0524 | item_choice | SubProc 11: Item/loot selection sub-screen | | 0x1f0894 | player_choice | SubProc 12: Pl
//   -> [LOCAL]
// 0x6dcb90 _ZZL13player_choiceiE8cm_state — [_extract_block_c.md]  | SubProc 10: Model viewer mode | | 0x1f0524 | item_choice | SubProc 11: Item/loot selection sub-screen | | 0x1f0894 | player_choice | SubProc 12: Pl
//   -> [LOCAL]
// 0x6dcb98 _ZZL13player_choiceiE5timer — [_extract_block_c.md]  | SubProc 10: Model viewer mode | | 0x1f0524 | item_choice | SubProc 11: Item/loot selection sub-screen | | 0x1f0894 | player_choice | SubProc 12: Pl
//   -> [LOCAL]
// 0x6dcb9c _ZZL13player_choiceiE10con_player — [_extract_block_c.md]  | SubProc 10: Model viewer mode | | 0x1f0524 | item_choice | SubProc 11: Item/loot selection sub-screen | | 0x1f0894 | player_choice | SubProc 12: Pl
//   -> [LOCAL]
// 0x6dcba0 _ZZL13player_choiceiE5timer_0 — [_extract_block_c.md]  | SubProc 10: Model viewer mode | | 0x1f0524 | item_choice | SubProc 11: Item/loot selection sub-screen | | 0x1f0894 | player_choice | SubProc 12: Pl
//   -> [LOCAL]
// 0x6dcbfc _ZL7cirmenu — [BLOCK_C_MENU.md] usibly a "currently mid-transition" guard flag exclusive to the open side. It iterates a differently-named row table (`&cirmenu`, not `__choicemenuout
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6dcca8 _ZL12controler_no — [BLOCK_E_PHYSICS.md] ontroller connected?" check, `inConCheck` (`0x1f2b90`) is a **controller-selection menu screen builder**: lays out per-`controler_no` selectable sprit
// -> src/gamelogic/game_loop.h (GameState::controlerNo)
// 0x6dcd4c _ZL8step_cnt — [BLOCK_A_PLATFORM.md] controllers' analog-brake calibration screen, rendering a live pass/fail indicator comparing `|Brake - adjbrake[step_cnt]|` against tolerance `adjcomp
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6dcd68 _ZZ12procConCheckvE7end_flg — [CONTEXT_DUMP.md] patch (fix #2). 2. Controller-type / `getIsDencon` — see §6. 3. **「始業検査」/ Controller-Type inspection** — this is **NOT `procConCheck`** (that needs `c
//   -> [LOCAL]
// 0x6dcd80 _ZL11exam_attach — [BLOCK_C_MENU.md] e_Exam <= Brake)) goto success; } else if ((iVar3 == 2) && (Notch == 0) && (Brake == 9)) { success: Position_Set(&exam_attach, _TP_exam_at[2], _TP_exa
//   -> src/graphics/entry_leaf_sprites.h (exam_attach)
// 0x6dce1c _ZL13Maxbrake_Exam — [_extract_block_c.md] pdates until ExamState reaches 8, then cleans up and returns 1 | | 0x1f4120 | inExamMenu | Initializes exam menu: loads Maxbrake_Exam from option data
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6dce28 _ZL12exproc_alpha — [_extract_block_c.md] a +0x40) | | 0x006dce2c | exam_conflg | Controller type flag remembered during exam (initial isdencon) | | 0x006dce28 | exproc_alpha | Alpha value for
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6dce2c _ZL11exam_conflg — [_extract_block_c.md] counter) | | 0x006dce1c | Maxbrake_Exam | Max brake threshold for exam (loaded from option data +0x40) | | 0x006dce2c | exam_conflg | Controller type 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6de7f0 _ZL14_T_proto_movie — [BLOCK_C_MENU.md]  — `procIntroMenu`, the train gallery/encyclopedia hub documented in §C6 — and gated there by its own dedicated table, `_T_proto_movie`, not by `playe
//   -> src/graphics/entry_leaf_sprites.h (proto_movie)
// 0x6de870 _ZL11debug_check — [BLOCK_A_PLATFORM.md] dressable Ghidra function to decompile, callers or no callers. Consistent with the already-established `isStrFileInit`/`debug_check`/`draw_s_time` pat
//   -> [DEBUG]
// 0x6de910 _ZZ13procIntroMenuvE9proc_time — [BLOCK_C_MENU.md] gPic, procExplainMsg, procTitPut, procTitCircle, procChoiceMenu, procLootMenu, procCredit, procLoadPut, procReplayMenu, procIntroMenu, procPhotoMenu, 
//   -> [LOCAL]
// 0x60b4c8 _ZZL20__debugtraindispmoveiiE9lightdat0 — [BLOCK_J_RENDERING.md] fixed for the entire game, set once at process startup and never modified. `initLight` has three callers (`trainMain`, `__debugtraindispmove`, `initMe
//   -> [LOCAL]
// 0x60b54c _ZZL20__debugtraindispmoveiiE4ldef — [BLOCK_J_RENDERING.md] fixed for the entire game, set once at process startup and never modified. `initLight` has three callers (`trainMain`, `__debugtraindispmove`, `initMe
//   -> [LOCAL]
// 0x6de92c _ZZL20__debugtraindispmoveiiE3POS — [BLOCK_J_RENDERING.md] fixed for the entire game, set once at process startup and never modified. `initLight` has three callers (`trainMain`, `__debugtraindispmove`, `initMe
//   -> [LOCAL]
// 0x6de940 _ZZL20__debugtraindispmoveiiE4LPOS — [BLOCK_J_RENDERING.md] fixed for the entire game, set once at process startup and never modified. `initLight` has three callers (`trainMain`, `__debugtraindispmove`, `initMe
//   -> [LOCAL]
// 0x6de954 _ZZL20__debugtraindispmoveiiE6LGTPOS — [BLOCK_J_RENDERING.md] fixed for the entire game, set once at process startup and never modified. `initLight` has three callers (`trainMain`, `__debugtraindispmove`, `initMe
//   -> [LOCAL]
// 0x6de968 _ZZL20__debugtraindispmoveiiE7LGTLPOS — [BLOCK_J_RENDERING.md] fixed for the entire game, set once at process startup and never modified. `initLight` has three callers (`trainMain`, `__debugtraindispmove`, `initMe
//   -> [LOCAL]
// 0x6de97c _ZZL20__debugtraindispmoveiiE7LGTPOS2 — [BLOCK_J_RENDERING.md] fixed for the entire game, set once at process startup and never modified. `initLight` has three callers (`trainMain`, `__debugtraindispmove`, `initMe
//   -> [LOCAL]
// 0x6de990 _ZZL20__debugtraindispmoveiiE8LGTLPOS2 — [BLOCK_J_RENDERING.md] fixed for the entire game, set once at process startup and never modified. `initLight` has three callers (`trainMain`, `__debugtraindispmove`, `initMe
//   -> [LOCAL]
// 0x6de9a0 _ZZL20__debugtraindispmoveiiE5plusz — [BLOCK_J_RENDERING.md] fixed for the entire game, set once at process startup and never modified. `initLight` has three callers (`trainMain`, `__debugtraindispmove`, `initMe
//   -> [LOCAL]
// 0x6de9a4 _ZZL20__debugtraindispmoveiiE4trno — [BLOCK_J_RENDERING.md] fixed for the entire game, set once at process startup and never modified. `initLight` has three callers (`trainMain`, `__debugtraindispmove`, `initMe
//   -> [LOCAL]
// 0x6df304 _ZL12model_states — [BLOCK_C_MENU.md] eeTrainModel(1)` then reloads via `set_init_uflg`. - **Detail/zoom toggle** (command `5`): flips a nested sub-state (`model_states._8_4_`/`._4_4_`) be
//   -> src/render/renderer.h
// 0x6df31c _ZZ13procModelMenuvE9proc_time — [BLOCK_C_MENU.md] ut, procTitCircle, procChoiceMenu, procLootMenu, procCredit, procLoadPut, procReplayMenu, procIntroMenu, procPhotoMenu, procModelMenu, procConCheck, p
//   -> src/render/renderer.h
// 0x6df3c8 _ZL12photo_states — [BLOCK_C_MENU.md] photo gallery viewer, new/previously undocumented `procPhotoMenu` (`proc*` list above) drives a **10-state** machine (`photo_states._0_4_`, states `0,
//   -> src/graphics/proc_photo_menu.h (PhotoMenuState)
// 0x6df3e0 _ZZ13procPhotoMenuvE9proc_time — [BLOCK_C_MENU.md] inMsg, procTitPut, procTitCircle, procChoiceMenu, procLootMenu, procCredit, procLoadPut, procReplayMenu, procIntroMenu, procPhotoMenu, procModelMenu, 
//   -> [LOCAL]
// 0x6df3e8 _ZL12replay_diano — [BLOCK_C_MENU.md] ey_00` (both structs are pre-existing, already-typed project structs, not new this pass) for the diagram identified by `replay_diano`. **`DispStationI
//   -> src/graphics/proc_replay_menu.h (ReplayMenuState::diano)
// 0x6df418 _ZL13aro_point_max — [BLOCK_C_MENU.md] `replay_states._24_4_`, the station count): - **≤5 stations**: arrows move directly, clamped between `aro_point_min`/`aro_point_max`. - **&gt;5 statio
//   -> src/graphics/proc_replay_menu.h (ReplayMenuState::aroPointMax)
// 0x6df41c _ZL13aro_point_min — [BLOCK_C_MENU.md] n route length (`replay_states._24_4_`, the station count): - **≤5 stations**: arrows move directly, clamped between `aro_point_min`/`aro_point_max`. 
//   -> src/graphics/proc_replay_menu.h (ReplayMenuState::aroPoint)
// 0x6e11dc _ZL14start_replayno — [BLOCK_C_MENU.md] a new finding requiring fresh analysis. **Confirm/cancel**: `getMenuKey(0)` bit `0x20` commits the selection — writes `start_replayno + replay_states.
//   -> [REVISIT] (reviewed 2026-09-12: Address CONFIRMED correct: 20 code xrefs hit 0x6e11dc (0x1fbbb2-0x1fc720, procRe)
// 0x6e1348 _ZZL15Cursor_AutomovevE9arr_count — [BLOCK_C_MENU.md] , transitions to `5`, returns `1` to signal completion to the caller), plus a **31-frame "breathing" idle animation** (`Cursor_Automove()::arr_count`)
//   -> [LOCAL]
// 0x6e1478 _ZL7squmenu — [BLOCK_C_MENU.md] e grid-menu instances** it's closing (`param_1 == DAT_006e14e0` → row 0, `param_1 == DAT_006e1550` → row 1, indexing a `squmenu` table at `0x70`-byte 
//   -> src/menu/circle_square_menu.h (squmenu)
// 0x6e1558 _ZL7con_flg — [BLOCK_C_MENU.md] tive piece of logic: every tick it compares live controller-connection status (`getIsDencon()`) against a cached flag (`con_flg`) and, if they've dive
//   -> src/gamelogic/taiken_menu.h (con_flg)
// 0x6e155c _ZL13taiken_states — [BLOCK_C_MENU.md] cumented `procTaikenMenu` (`proc*` list above; "taiken" = 体験, "trial/experience") drives a small **5-state** machine (`taiken_states._0_4_`, states `1
//   -> src/gamelogic/taiken_menu.h (state)
// 0x6e1698 _ZL6titput — [BLOCK_C_MENU.md] ; ExamState._0_4_ = 0; // Reset to inactive } ``` ### inTitPut / outTitPut ```c void inTitPut(int param_1) { if (titput - 1 < 3) { // titput in [1,3] 
//   -> src/gamelogic/game_loop.h (GameState::titput)
// 0x60de80 _ZZ18initMenuTrainModeliiiiiiiE9lightdat0 — [BLOCK_J_RENDERING.md] e, set once at process startup and never modified. `initLight` has three callers (`trainMain`, `__debugtraindispmove`, `initMenuTrainModel`) — the las
//   -> src/render/renderer.h
// 0x60e170 _ZZL15__setpadcontrolvE5H2set — [CONTEXT_DUMP.md] *CRITICAL:** `getPlayKey` has **~9 callers per frame** (GameViewProc 0x1dc512, replay, HUD, …); only the call inside `__setpadcontrol` actually drives
//   -> src/sound/sound.h
// 0x6e17b4 _ZZL15__setpadcontrolvE10handlelock — [CONTEXT_DUMP.md] *CRITICAL:** `getPlayKey` has **~9 callers per frame** (GameViewProc 0x1dc512, replay, HUD, …); only the call inside `__setpadcontrol` actually drives
//   -> src/sound/sound.h
// 0x6e17c4 _ZZ12setNochBrakevE12hardBrakeFlg — [BLOCK_B_GAMELOOP.md]  case 2,3: setMainMapMode(10); // ConductDoorFunc case 4: setEndMapMode(0); setMainMapMode(9); setNochBrake(); // fadeOutMapWait default: setMainMapMo
//   -> src/sound/sound.h
// 0x6e1858 _ZL8BgmVoice — [BLOCK_K_SOUND.md] s the station-announcement priority-takeover sequence: ```c void VoicePlay2(PCM_PLAYLIST *playlist) { ALVoice::Stop(&BgmVoice); // forcibly stop any p
//   -> src/sound/sound.h
// 0x6e3d88 _ZL10playerdata — [GAME_ENGINE_REVERSE_ENGINEERING.md] : - game logic: `game_cond.cpp`, `game_judge.cpp`, `game_score.cpp`, `m_map_*.cpp`, `gamedata.cpp`, `saveData.cpp`, `playerdata.cpp`; - menu/UI: `menu
//   -> src/assets/asset_pipeline.h
 // 0x60e238 _ZL11_OkiDistArg — [BLOCK_J_RENDERING.md] NOTE: Ghidra misnames this
 // symbol. The authoritative dump (disasm_trRilRendOki.md 43-44, verified
 // against raw disassembly) confirms 0x60e238 = the Oki distance SCALE
 // (nearConst; R = R_base * this) and 0x60e23c = the BASE (_OkiDistArg).
 //   -> src/graphics/oki_render.h
// 0x6e6d14 _ZL13_OkiDispLimit — [BLOCK_J_RENDERING.md]  (int)(_RailDispLimit * DAT_00209484), // <-- raw COUNT, no bounds check here 0); ... iVar6 = (int)(_OkiDispLimit * DAT_00209488) + -1; // DAT_0020948
//   -> src/graphics/rend_map.h (g_okiDispLimit)
// 0x6e6d24 _ZL8savedata — [GAME_ENGINE_REVERSE_ENGINEERING.md] ` | credits, diagram availability, scores, and route-clear progression | | end `0x1b44` | | | exact serialized size | `savedata` at `0x006e6d24` and `
//   -> src/assets/asset_pipeline.h
// 0x6e8868 _ZZ11getSaveDatavE2sd — [GAME_ENGINE_REVERSE_ENGINEERING.md] ty, scores, and route-clear progression | | end `0x1b44` | | | exact serialized size | `savedata` at `0x006e6d24` and `getSaveData()::sd` at `0x006e88
//   -> src/assets/asset_pipeline.h
// 0x6eba44 _ZL13_VagAttrTable — [BLOCK_K_SOUND.md] ng entry and delegates to that release path. `SeManKeyOff` (`0x20c6d4`) resolves a VAG attribute's channel through `_VagAttrTable+0x08`, performs the 
//   -> src/assets/asset_pipeline.h
// 0x6ec124 _ZL7sprmove — [BLOCK_J_RENDERING.md] ove` (`0x20db60`, called every frame per J0) is **pure animation/interpolation logic** — it walks a sprite-pool array (`sprmove`, stride `0x38`) compu
//   -> src/render/renderer.h
// 0x6ec13c _ZL11stationStat — [BLOCK_G_PROGRESSION.md] volving a `setStationStatus` parameter was corrected this session** — the previous table (and its "Sets fields" prose, `stationStat._0_4_` etc.) was c
//   -> src/engine/game_task.h (stationStatus)
// 0x6ec178 _ZL8trainLen — [BLOCK_J_RENDERING.md] ls `SetViewCant2` for the cant/tilt angle at that position — storing the result in dedicated globals (`trainrouteAddr`/`trainLen`/`trainDir`/ `trainCa
//   -> [REVISIT] (reviewed 2026-09-12: Clean-room equivalent EXISTS: native setStationTrainLen (0x20ec49) reads/writes )
// 0x6ec270 _ZZL12_2ddraw_testvE2no — [BLOCK_A_PLATFORM.md] ives a train along the currently-loaded route (`RilMoveRoute`/`trStUpdateDist`) under direct debug-key control, with a `_2ddraw_test()::no` cycling in
//   -> [LOCAL]
// 0x6f03d8 _ZL10ReplayTime — [BLOCK_B_GAMELOOP.md] o **param_1 == -1 or 1 (route start initialization):** - timecnt = 0, passflg = 0 - TimeInitFlg 2: Sets game time from ReplayTime - TimeInitFlg 1: Set
//   -> src/gamelogic/game_loop.h (GameState::replayTime)
// 0x6f03dc _ZL11TimeInitFlg — [BLOCK_B_GAMELOOP.md] er, increments each frame, resets at 60 (0x3c) - **TimeCtlMode**: 0=normal (time advances), 1=stopped (time frozen) - **TimeInitFlg**: Time initializa
//   -> src/gamelogic/game_loop.h (GameState::timeInitFlg)
// 0x6f03e4 _ZL7passflg — [BLOCK_B_GAMELOOP.md] hedule pointer - Calls judgePassStationTime(currentTime - scheduledTime) to grade arrival - Sets PassNow from schedule, passflg from schedule flag - S
//   -> src/gamelogic/game_loop.h (GameState::timePassFlg)
// 0x6f03e8 _ZL11TimeCtlMode — [BLOCK_B_GAMELOOP.md]  currentTime) ### TimeCtl() (0x2137ec) Called every frame from commonMapFunc. ```c if ((GameCondition & 0x402) == 0 && TimeCtlMode != 1) { timecnt++; 
//   -> src/gamelogic/game_loop.h (GameState::timeCtlMode)
// 0x6f03ec _ZL7PassNow — [BLOCK_B_GAMELOOP.md]  NowMin = temp / 60; NowSec = temp % 60; // Passenger arrival countdown (300 frames = 5 seconds) if (PassNow != 0) { PassCnt++; if (PassCnt > 299) { P
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6f03f0 _ZL7PassArv — [BLOCK_B_GAMELOOP.md]  countdown (300 frames = 5 seconds) if (PassNow != 0) { PassCnt++; if (PassCnt > 299) { PassArv = 0; PassNow = 0; PassCnt = 0; setDiatimeInfo(schedule
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6f03f4 _ZL7PassCnt — [BLOCK_B_GAMELOOP.md]  NowSec = temp % 60; // Passenger arrival countdown (300 frames = 5 seconds) if (PassNow != 0) { PassCnt++; if (PassCnt > 299) { PassArv = 0; PassNow 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6f0404 _ZL11StopNowTime — [BLOCK_B_GAMELOOP.md]  // Train has stopped at station (bit0=running cleared) SaveStationStopTime(); // Save StopNowTime = gameStatus+0x314 switch (gameMode) { case 1: EndR
//   -> src/gamelogic/game_loop.h (GameState::stopNowTime)
// 0x6f26b0 _ZL7sigtrig — [BLOCK_G_PROGRESSION.md]  records are the top-level `map.dat` slot `[0xe]`, `_MapTrigMdlRinkData`, aliased by `InitSigAnimData` (`0x213b68`) as `sigtrig` and scanned by `SetSi
//   -> src/assets/map_data.h (SigTriggerTable)
// 0x6f26b4 _ZL7siganim — [BLOCK_J_RENDERING.md] etSigAnimNo` exact-matches it with `OKI_TAG.z` | On a match, `SetSigAnimData` stores the trigger pointer in one of 64 `siganim` slots. `GetSigAnimNo` 
//   -> src/graphics/get_sig_anim_no.h (p_siganimBridge)
// 0x6f2af4 _ZL7ttrBuff — [BLOCK_A_PLATFORM.md] instance of this exact same 12-byte-slot generic pool pattern (`"1 ttrman"` allocator tag, `ttr_search`/ `ttr_end`/`ttrBuff`/`ttrmax`), this one for t
//   -> src/graphics/free_txm_trans.h (p_ttrBuff)
// 0x6f2af8 _ZL6ttrmax — [BLOCK_A_PLATFORM.md] f this exact same 12-byte-slot generic pool pattern (`"1 ttrman"` allocator tag, `ttr_search`/ `ttr_end`/`ttrBuff`/`ttrmax`), this one for texture-tra
// -> src/gamelogic/game_loop.h (GameState::ttrmax)
// 0x6f2afc _ZL10ttr_search — [BLOCK_A_PLATFORM.md]  same session** — a third instance of this exact same 12-byte-slot generic pool pattern (`"1 ttrman"` allocator tag, `ttr_search`/ `ttr_end`/`ttrBuff`
//   -> src/sound/sound.h
// 0x6f2b00 _ZL7ttr_end — [BLOCK_A_PLATFORM.md] — a third instance of this exact same 12-byte-slot generic pool pattern (`"1 ttrman"` allocator tag, `ttr_search`/ `ttr_end`/`ttrBuff`/`ttrmax`), this
// -> src/gamelogic/game_loop.h (GameState::ttrEnd)
// 0x616910 _ZL7menugid — [BLOCK_G_PROGRESSION.md] l `MenuDiano`. Only stores if param > -1. Returns current value. ### Menu System **`MMenu_Open(int menuId)`** - Sets `menugid = menuId` - Loads menu d
//   -> src/graphics/mmenu.h (MMenuState::menugid)
// 0x6f2b08 _ZL11train_senno — [BLOCK_G_PROGRESSION.md] ult here (`piVar1[0xd2]`), same flag-selected pair. | | +0x34C | 4 | train_no | Train number. **Verified distinct from `train_senno`** (below) — check
//   -> src/sound/sound.h
// 0x6f2b0c _ZL13title_ret_flg — [DEVLOG.md] ey (bit 6 decide-button + bit 15 "new-press trigger"); **gdb-confirmed** firing `__MM_menuseldecide`(0x218ed4) / the `title_ret_flg=1` write (0x2190c8
// -> src/gamelogic/game_loop.h (GameState::titleRetFlg)
// 0x6f2b10 _ZL14oneopen_switch — [BLOCK_G_PROGRESSION.md]  Loads menu data from `mdgroup[menuId * 4]` into `menuwk` (68+ byte structure at 0x6f2b14) - Frees existing sprites if `oneopen_switch == 1` - Seeds `
//   -> src/graphics/mmenu.h (MMenuState::oneopenSwitch)
// 0x6f2b58 _ZL12opclo_switch — [BLOCK_G_PROGRESSION.md] data pointers indexed by menu ID | | `menugid` | Current menu group ID | | `oneopen_switch` | Menu open/close flag | | `opclo_switch` | Menu open/clos
//   -> src/graphics/mmenu.h (MMenuState::opcloSwitch)
// 0x6f2b60 _ZZL17__MM_menuselreadyP7_menuwkE13music_waitcnt — [BLOCK_G_PROGRESSION.md] is a real, self-updating **function pointer** driving a full 8-state menu-selection state machine (`__MM_menuopen`→`__MM_menuselready`→`{menuselmove, 
//   -> src/sound/sound.h
// 0x61e4cc _ZZL13Con_InitCheckvE16mascon_check_ano — [BLOCK_C_MENU.md] ller hot-swap detection during menu display**: on entry, calls `getIsDencon()` and compares it against a cached value (`Con_InitCheck()::mascon_check_
//   -> [LOCAL]
// 0x6f5a04 _ZL9cur_alpha — [BLOCK_C_MENU.md] ursor helper (`Allmenu_Arrow_Moveloop`/`Cursor2_Move`), and fade the currently-selected item's highlight alpha in/out (`cur_alpha`, stepping by `±2`, 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6f5acc _ZL9cur_alpha — [BLOCK_C_MENU.md] ursor helper (`Allmenu_Arrow_Moveloop`/`Cursor2_Move`), and fade the currently-selected item's highlight alpha in/out (`cur_alpha`, stepping by `±2`, 
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x61e4d0 _ZL7wgpinfo — [BLOCK_A_PLATFORM.md] x returns the cached handle directly if already populated. On a cache miss, it looks up a per-`type` descriptor in `wgpinfo` (window count + an init-c
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x6f5b80 _ZL6wgpctl — [BLOCK_A_PLATFORM.md] slot pool (`Xcalloc(count*0xc, ...)`, each 12-byte slot's own `+4` field pre-stamped with its index) into a global `wgpctl`/`wgpmax`/`wgp_end` triple.
//   -> src/gamelogic/game_loop.h (GameState::wgpctl)
// 0x6f5b84 _ZL7wgp_end — [BLOCK_A_PLATFORM.md] c(count*0xc, ...)`, each 12-byte slot's own `+4` field pre-stamped with its index) into a global `wgpctl`/`wgpmax`/`wgp_end` triple. **Purpose fully r
//   -> src/gamelogic/game_loop.h (GameState::wgpEnd)
// 0x6f5b88 _ZL6wgpmax — [BLOCK_A_PLATFORM.md]  (`Xcalloc(count*0xc, ...)`, each 12-byte slot's own `+4` field pre-stamped with its index) into a global `wgpctl`/`wgpmax`/`wgp_end` triple. **Purpos
//   -> src/gamelogic/game_loop.h (GameState::wgpmax)
// 0x6f5b90 _ZL7defmenu — [BLOCK_C_MENU.md] de `0` every frame across every active state (`1`-`5`) — the only slot active that broadly, consistent with it being **`defmenu`, a single shared/glob
//   -> src/gamelogic/game_loop.h (GameState::defmenu)
// 0x70ed64 _ZZL11__fadeoutkmP9_wordmenuiE4mode — [BLOCK_C_MENU.md] nction entry) driving the transition onward or back to state `2` for the next page. - `6`/`7` = **close/fade-out** — `__fadeoutkm` static state (`mode
//   -> [LOCAL]
// 0x70ed68 _ZZL11__fadeoutkmP9_wordmenuiE3frm — [BLOCK_C_MENU.md] nction entry) driving the transition onward or back to state `2` for the next page. - `6`/`7` = **close/fade-out** — `__fadeoutkm` static state (`mode
//   -> [LOCAL]
// 0x70ed70 _ZL15AEDebugRegistry — [BLOCK_A_PLATFORM.md]  (`AERegistry.cpp`), `AEGetSaveRegistry` turns out to have two siblings sharing its exact singleton-constructor shape (`AEDebugRegistry`/`AEGameRegist
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x70ed74 _ZL14AEGameRegistry — [BLOCK_A_PLATFORM.md] ), `AEGetSaveRegistry` turns out to have two siblings sharing its exact singleton-constructor shape (`AEDebugRegistry`/`AEGameRegistry` globals, lazy-
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x70ed78 _ZL14AESaveRegistry — [BLOCK_A_PLATFORM.md]  bytes) - savedata (static buffer): Used by stackSaveData/checkSaveData — stores optiondata + gameStatusContinue only - AESaveRegistry: Global pointer
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x72ee00 _ZGVZN11ALSystemImp7ProcessEvE15updatesynccount — [BLOCK_B_GAMELOOP.md] tAll(); // Draw all effects 23. LectDispCheck(); // Lecture display check 24. procLecture(); // Process tutorial/lecture 25. procGameSp(); // Game spe
//   -> [AQUAL]
// 0x72eefc _ZGVZN11ALSystemImp18InitInternalStaticEPS_E4simp — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f358 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E11Matrix2DImp — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f360 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E9MatrixImp — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f368 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E11Matrix44Imp — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f370 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E11Matrix33Imp — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f378 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E9VectorImp — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f380 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E10Vector2Imp — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f388 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E10Vector3Imp — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f390 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E10Vector4Imp — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f398 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E7QuatImp — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f3a0 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E14EulerAnglesImp — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f3a8 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E14TextureManager — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f3b0 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E15MaterialFactory — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f3b8 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E11MeshFactory — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f3c0 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E13randomfactory — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x72f3c8 _ZGVZN11ALSystemImp18InitInternalStaticEPS_E10amthandler — [BLOCK_A_PLATFORM.md] aragraph above flagged) finds it is **not** dead or single-call — `xrefs` shows real callers from `main`, `ALSystemImp::InitInternalStatic`, and (most
//   -> [AQUAL]
// 0x733460 _ZL16s_scriptStackTop — [BLOCK_A_PLATFORM.md] x04 child fiber, +0x08 stack pointer, +0x0c stack size (0x100), +0x10/0x14 flags. - **ALFiber::InitStack**: Sets global s_scriptStackTop = base + size
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x735950 _ZGVZNK12ALTextureImp9GetBoundsEjjE1r — [BLOCK_J_RENDERING.md] ` at `0x389010` — decompiled in full: - Reads the sprite's bound texture and per-frame UV bounds via `ALTextureImp:: GetBounds`/`GetCenterX`/`GetCente
//   -> src/render/renderer.h
// 0x7359cc _ZGVZN15ALControllerImp20CreateMasterPropBindEvE8propbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x737d50 _ZGVZN20ALFrameControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x737d80 _ZGVZN19ALFuncControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x737db4 _ZGVZN24ALFramePropControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x737de8 _ZGVZN19ALPropControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x737e34 _ZGVZN17ALIPControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x737e6c _ZGVZN21ALIPMoveControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x737ea0 _ZGVZN23ALMotionIPControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x737ed4 _ZGVZN29ALNormalMotionIPControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x737f08 _ZGVZN28ALBlendMotionIPControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x737f3c _ZGVZN23ALDelaySetControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> src/sound/sound.h
// 0x737f70 _ZGVZN25ALDelayStartControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x737fa4 _ZGVZN26ALPropProcessControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x737fd8 _ZGVZN25ALMulAddPropControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73800c _ZGVZN23ALCopyPropControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x738040 _ZGVZN21ALHomingControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x738074 _ZGVZN27ALChainDestroyControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x7380a8 _ZGVZN24ALOwnerPropControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x7380dc _ZGVZN27ALDelayDestroyControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x738114 _ZGVZN24ALDelayFuncControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x738148 _ZGVZN24ALDelayStopControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x7381b8 _ZGVZN29ALFadeoutDestroyControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73a788 _ZL12HandlerCount — [BLOCK_G_PROGRESSION.md] t` `ALArchiveImp::CreateTry(ALStreamImp*)` — Factory: - Gets file type from stream - Iterates `ArchiveHandlers` array (HandlerCount entries) - First m
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x73a790 _ZL15ArchiveHandlers — [FEASIBILITY_REIMPLEMENTATION.md] d** (field order/offsets code-verified) | | ALAR v1/v2/v3 (archive) | `DGF_ALAR1/2/3_Header` + entries | `ALArchiveImp::ArchiveHandlers` | **Confirmed
//   -> [REVISIT] (reviewed 2026-09-12: address confirmed, mapping pending)
// 0x73ba34 _ZGVZN14ALCollisionImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73bad0 _ZGVZN20AL2DGridCollisionImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73bad4 _ZGVZN22AL2DCircleCollisionImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73bb08 _ZGVZN21AL2DPointCollisionImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73bb3c _ZGVZN20AL2DRectCollisionImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73bba0 _ZGVZN20AL3DLineCollisionImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73bba4 _ZGVZN22AL3DRadiusCollisionImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73bc08 _ZGVZN22ALCylinderCollisionImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73bc3c _ZGVZN20ALSphereCollisionImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73bc40 _ZGVZN18ALMeshCollisionImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> src/render/renderer.h
// 0x73bc74 _ZGVZN25ALHeightFieldCollisionImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73bca8 _ZGVZN17ALBoxCollisionImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73bcdc _ZGVZN21ALCapsuleCollisionImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x73beb0 _ZL7Manager — [BLOCK_A_PLATFORM.md] Add(PcmWaitFunc) → _BgmEndFlag set when voice ends → PcmWaitFunc counts down 9999 frames then returns. - **PCM Playlist Manager (PcmMan)**: Processes 
//   -> [REVISIT] (reviewed 2026-09-12: Description inaccurate: xrefs show 0x73beb0 is written by ALVertexListImp::Init )
// 0x73bf4c _ZGVZNK18ALTextAlignPropImp14GetItemCaptionEPK12ALPropSetImpjE12AlignCaption — [BLOCK_J_RENDERING.md] hored AMT channel index. `ALEulerRotOrderPropImp` closes the first scalar: `GetItemCount` (`0x24f860`) returns six and `GetItemCaption` (`0x24f864`) p
//   -> src/render/renderer.h
// 0x73bf5c _ZGVZNK22ALTextTableTextPropImp8GetValueEPK12ALPropSetImpE1v — [BLOCK_J_RENDERING.md] n first use and leaving its fourth word untouched. **ALOD Center getter boundary (2026-08-02).** `ALNodeCenterPropImp::GetValue` (`0x25a48c`) returns 
//   -> src/render/renderer.h
// 0x74c130 _ZGVZN25ALAngleSpeedControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x74c168 _ZGVZN23ALPadMove8ControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x74c1d8 _ZGVZN23ALHoming2DControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x74c20c _ZGVZN26ALRouteMove2DControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x74c240 _ZGVZN26ALDebug3DMoveControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x74c274 _ZGVZN26ALDebugCameraControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> src/render/renderer.h
// 0x74e964 _ZGVZN27ALParticleHVRangeEmitterImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x74e998 _ZGVZN23ALParticleBoxEmitterImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x74e9cc _ZGVZN24ALParticleRingEmitterImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x74ea30 _ZGVZN26ALParticleCircleEmitterImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x74ea34 _ZGVZN21ALParticleAffectorImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x74eaa0 _ZGVZN27ALParticleWindAffector3DImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> src/render/renderer.h
// 0x74eb3c _ZGVZN29ALParticleResistAffector3DImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x74eb70 _ZGVZN27ALParticleVortexAffectorImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> src/render/renderer.h
// 0x754f08 _ZL4Sync — [BLOCK_A_PLATFORM.md] nt" pattern as the rest of this section. Backed by its own raw-USB layer (`UsbShinconInit`/`GetInfo`/`GetLocation`/`Sync`/ `Read`, plus a `_GLOBAL__su
//   -> [AQUAL]
// 0x754f80 _ZGVZN18ALFsmControllerImp20CreateMasterPropBindEvE5pbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x7553ac _ZGVZN18ALLuaControllerImp20CreateMasterPropBindEvE8propbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x755418 _ZGVZN15ALSystemImpGLES12InitInternalEvE14TextureManager — [BLOCK_G_PROGRESSION.md] dler` (`.bmp`), and `ALTgaImageHandler` (`.tga`). A fourth, `ALKtxImageHandler`, registers later from `ALSystemImpGLES::InitInternal` (`0x394a44`) rat
//   -> [AQUAL]
// 0x755420 _ZGVZN15ALSystemImpGLES12InitInternalEvE15MaterialFactory — [BLOCK_G_PROGRESSION.md] dler` (`.bmp`), and `ALTgaImageHandler` (`.tga`). A fourth, `ALKtxImageHandler`, registers later from `ALSystemImpGLES::InitInternal` (`0x394a44`) rat
//   -> [AQUAL]
// 0x755428 _ZGVZN15ALSystemImpGLES12InitInternalEvE17VertexListManager — [BLOCK_G_PROGRESSION.md] dler` (`.bmp`), and `ALTgaImageHandler` (`.tga`). A fourth, `ALKtxImageHandler`, registers later from `ALSystemImpGLES::InitInternal` (`0x394a44`) rat
//   -> [AQUAL]
// 0x755430 _ZGVZN15ALSystemImpGLES12InitInternalEvE11meshfactory — [BLOCK_G_PROGRESSION.md] dler` (`.bmp`), and `ALTgaImageHandler` (`.tga`). A fourth, `ALKtxImageHandler`, registers later from `ALSystemImpGLES::InitInternal` (`0x394a44`) rat
//   -> [AQUAL]
// 0x755438 _ZGVZN15ALSystemImpGLES12InitInternalEvE10palfactory — [BLOCK_G_PROGRESSION.md] dler` (`.bmp`), and `ALTgaImageHandler` (`.tga`). A fourth, `ALKtxImageHandler`, registers later from `ALSystemImpGLES::InitInternal` (`0x394a44`) rat
//   -> [AQUAL]
// 0x755440 _ZGVZN15ALSystemImpGLES12InitInternalEvE15KtxImageHandler — [BLOCK_G_PROGRESSION.md] dler` (`.bmp`), and `ALTgaImageHandler` (`.tga`). A fourth, `ALKtxImageHandler`, registers later from `ALSystemImpGLES::InitInternal` (`0x394a44`) rat
//   -> [AQUAL]
// 0x755448 _ZGVZN15ALSystemImpGLES12InitInternalEvE12soundmanager — [BLOCK_G_PROGRESSION.md] dler` (`.bmp`), and `ALTgaImageHandler` (`.tga`). A fourth, `ALKtxImageHandler`, registers later from `ALSystemImpGLES::InitInternal` (`0x394a44`) rat
//   -> [AQUAL]
// 0x755450 _ZGVZN15ALSystemImpGLES12InitInternalEvE9VectorImp — [BLOCK_G_PROGRESSION.md] dler` (`.bmp`), and `ALTgaImageHandler` (`.tga`). A fourth, `ALKtxImageHandler`, registers later from `ALSystemImpGLES::InitInternal` (`0x394a44`) rat
//   -> [AQUAL]
// 0x755458 _ZGVZN15ALSystemImpGLES12InitInternalEvE11Matrix44Imp — [BLOCK_G_PROGRESSION.md] dler` (`.bmp`), and `ALTgaImageHandler` (`.tga`). A fourth, `ALKtxImageHandler`, registers later from `ALSystemImpGLES::InitInternal` (`0x394a44`) rat
//   -> [AQUAL]
// 0x755460 _ZGVZN15ALSystemImpGLES12InitInternalEvE9MatrixImp — [BLOCK_G_PROGRESSION.md] dler` (`.bmp`), and `ALTgaImageHandler` (`.tga`). A fourth, `ALKtxImageHandler`, registers later from `ALSystemImpGLES::InitInternal` (`0x394a44`) rat
//   -> [AQUAL]
// 0x755470 _ZGVZN15ALSystemImpGLES7ProcessEvE15updatesynccount — [BLOCK_B_GAMELOOP.md] tAll(); // Draw all effects 23. LectDispCheck(); // Lecture display check 24. procLecture(); // Process tutorial/lecture 25. procGameSp(); // Game spe
//   -> [AQUAL]
// 0x755900 _ZGVZ4mainE13screenfactory — [PORTING_SPEC.md] ber scheduler ├─ ALSystemImpGLES::InitOpenGLES() # §4 — EGL/GLES2 bring-up (MAIN GPU CONTRACT) ├─ ALScreenImp::Entry(screenfactory) ├─ ALSystemImp::AL
//   -> src/render/renderer.h
// 0x755904 _ZZ4mainE13screenfactory — [PORTING_SPEC.md] ber scheduler ├─ ALSystemImpGLES::InitOpenGLES() # §4 — EGL/GLES2 bring-up (MAIN GPU CONTRACT) ├─ ALScreenImp::Entry(screenfactory) ├─ ALSystemImp::AL
//   -> src/render/renderer.h
// 0x755e24 _ZGVZN30ALVertexListImpShaderIndexGLES4DrawEP11ALScreenImpP13ALMaterialImpP17ALVertexListStatejjE1m — [BLOCK_J_RENDERING.md]  └─ ALModelDrawGLES::Draw (3D models) ← CONFIRMED LIVE └─ ALSpriteDrawGLES::Draw (2D sprites) ← CONFIRMED LIVE └─ (model path) ALModelDraw::Draw_ → vt
//   -> src/render/renderer.h
// 0x75717c _ZGVZN24ALBaseSwipeControllerImp20CreateMasterPropBindEvE8propbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> src/sound/sound.h
// 0x7571b4 _ZGVZN29ALSwipeRecognizeControllerImp20CreateMasterPropBindEvE8propbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x7571ec _ZGVZN24ALPageSwipeControllerImp20CreateMasterPropBindEvE8propbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x757224 _ZGVZN26ALScrollSwipeControllerImp20CreateMasterPropBindEvE8propbind — [BLOCK_G_PROGRESSION.md]  (2026-08-02).** `HMG2` (`0x32474d48`, `ALHoming2DControllerImp`) is registered by `ALControllerImp::EntryAll` through `CreateMasterPropBind` (`0x31f9
//   -> [AQUAL]
// 0x75725c _ZGVZNK11ALLzDecoder10DecodePartEPvPKvjjE2de — [BLOCK_G_PROGRESSION.md] ss — only its destructors had names via plain function search; the class listing surfaced `HeaderCheck`, `Decode`, and `DecodePart` too). `ALLzDecoder
// ── Wave 3: mechanically-inferred mappings (name-derived, [MECHANICAL];
//    revisit when a domain-specific doc trace exists) ──
// 0x512770 YAMANOTEB_D_IDList35 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x567260 ttDefaultScreen — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x4dd748 JOIN_AAR — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x568040 ifcode — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x617ca8 md_MODETRAIN_CHUO — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / src/render/renderer.h (model select data)
// 0x4f0948 TOKAIDO_D_IDList83 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4fecc8 TOKAIDO_D_IDList46 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f0554 _CommonModelMax — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6cacd4 ModelDestroyList — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / src/render/renderer.h (model select data)
// 0x6c8724 _TdbTxmDangerFlag — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x5175c8 YAMANOTEB_D_IDList23 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x755e1c CurrentPaletteIndex — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x52c250 YAMANOTEA_D_IDList05 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x617c00 md_MODETRAIN_OSAKA — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / src/render/renderer.h (model select data)
// 0x5591d8 OSAKAB_D_IDList14 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x552338 CHUOA_D_IDList06 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x53c2d8 CHUOA_D_IDList47 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4dd8a0 JOIN_IDList00 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x519aa0 YAMANOTEB_D_IDList18 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6ec1f8 _NextPos — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x561c28 OSAKAA_D_IDList14 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x507198 TOKAIDO_D_IDList20 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x54e478 CHUOA_D_IDList13 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x53a098 CHUOA_D_IDList52 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6c7c8c _CoreTime — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6ebdd8 _ChangeVolumeR — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x61bef8 _T_entry_command_11 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x51f9c8 YAMANOTEB_D_IDList04 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d8b28 CurrentStage — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5684a0 TRAIN_TEXN_AAR — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6d2160 _Noch_raw — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d30f4 _EventListBottom — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x73beb4 VertexListUseCell — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6d4bb8 test_limspeed — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5bd9e4 test_litemno — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x503f18 TOKAIDO_D_IDList30 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5498b8 CHUOA_D_IDList20 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x755e48 StarShader — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6f2c98 perflg_CONTINUE — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6c8bf0 ZVectorToMatrixWork — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6180c8 _T_color_trainselection — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x4f1d58 TOKAIDO_D_IDList80 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4ffa48 TOKAIDO_D_IDList43 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x516f68 YAMANOTEB_D_IDList24 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f2ca0 permit_CONTINUE — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6c8398 _HwinFast — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x55f4a0 OSAKAA_D_IDList20 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cf444 _heapbase — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6d312c _EventTaikouPoint1000 — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6cb550 SpriteDestroyItemList — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x551910 CHUOA_D_IDList07 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x53bb60 CHUOA_D_IDList48 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5191d8 YAMANOTEB_D_IDList19 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x55b4d0 OSAKAB_D_IDList08 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6c7c88 _DrawTime — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x506d58 TOKAIDO_D_IDList21 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x54da40 CHUOA_D_IDList14 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x539938 CHUOA_D_IDList53 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x51f288 YAMANOTEB_D_IDList05 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6180c0 nextid_TOP — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x564ac8 OSAKAA_D_IDList06 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f0578 _RefModelDatHead — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x755f28 DrawPacketOrderWork — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5039d0 TOKAIDO_D_IDList31 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6ce5c4 _FileQueueNumber — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5490d0 CHUOA_D_IDList21 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f2b70 ssel_MODETRAIN_CONDUCTOR — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6e6d00 OkiModelInfoList — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6c8350 CLIP_Z — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ebd68 _ChangeMasterVolumeGradR — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6195e8 _T_xyz_trainselection — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6c3bf4 trLightMatrix — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x4f1618 TOKAIDO_D_IDList81 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4ff5b8 TOKAIDO_D_IDList44 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6eb85c _VoiceState — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6cd60c videoDecTh — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x516940 YAMANOTEB_D_IDList25 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6de9ec loot_map — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6d7378 carEventTbl — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x558720 OSAKAB_D_IDList16 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6c83b0 FRAME_PSM — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x507790 TOKAIDO_D_IDList19 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4fa218 TOKAIDO_D_IDList58 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6ebd74 _ChangeMasterVolumeR — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6ebb78 _ChangeVolumeTime — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x550ed0 CHUOA_D_IDList08 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x53b4d8 CHUOA_D_IDList49 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d4bbc test_speed — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x617d50 md_MODETRAIN_YAMANOTE — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / src/render/renderer.h (model select data)
// 0x55d9e0 OSAKAB_D_IDList01 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x560ef8 OSAKAA_D_IDList16 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f2c58 ssel_MODETRAIN_YAMANOTE — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x617c68 permit_MODETRAIN_OSAKA — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x54d118 CHUOA_D_IDList15 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x617bb0 permit_MODETRAIN_TOKAIDO — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x539208 CHUOA_D_IDList54 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x51ed20 YAMANOTEB_D_IDList06 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61e7f8 MAX_JOB_THREAD — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617d78 maxsp_MODETRAIN_YAMANOTE — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x566570 OSAKAA_D_IDList01 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4f2248 TOKAIDO_D_IDList79 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cf000 _FileEndFlag — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5488d8 CHUOA_D_IDList22 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61f828 wB2 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60ca94 _T_photo_attrain — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617af8 md_MODETRAIN_CONDUCTOR — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / src/render/renderer.h (model select data)
// 0x514bd8 YAMANOTEB_D_IDList30 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d4bc0 test_time — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x60caa8 _T_photo_sptrain — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61d988 _T_entry_command_5 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x50b8f0 TOKAIDO_D_IDList08 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x500578 TOKAIDO_D_IDList41 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f0520 _CommonTexDatHead — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x521ab8 YAMANOTEA_NAAR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cbe20 _gp — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x516388 YAMANOTEB_D_IDList26 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x757170 LogOpen — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2bb0 sel_MODETRAIN_TOKAIDO — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x609978 _T_intro_sptrain — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x55ea10 OSAKAA_D_IDList22 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x510550 YAMANOTEB_DAAR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4f9c28 TOKAIDO_D_IDList59 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x550760 CHUOA_D_IDList09 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6c7c68 ReadModelP — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x55e970 OSAKAA_NAAR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x54c6f0 CHUOA_D_IDList16 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x538a00 CHUOA_D_IDList55 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x617e50 nextid_DEFAULT — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x51e838 YAMANOTEB_D_IDList07 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f0510 _MapAnimModDatTag — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x60df08 movie_txmno — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x563dd0 OSAKAA_D_IDList08 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cc090 ttLightColorMatrix — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6ec1c8 _DistStopNN — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6c8170 _WindowGroupNum — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x548128 CHUOA_D_IDList23 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5363f0 CHUOA_D_IDList60 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6df424 replay_attach — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60b468 _T_intro_atarrow — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ebc98 _ChangePitchTime — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6f050c _MapAnimTexDatTag — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x5144f8 YAMANOTEB_D_IDList31 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x731148 _TTest — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4cedf8 _VU_Code_End — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x61d348 _T_entry_command_6 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x50b418 TOKAIDO_D_IDList09 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4fff70 TOKAIDO_D_IDList42 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x617d30 nextid_MODETRAIN_CHUO — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x52ff30 CHUOA_D_IDList73 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5405f8 CHUOA_D_IDList38 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6ec208 _CurrentPoint — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x515e80 YAMANOTEB_D_IDList27 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x52a290 YAMANOTEA_D_IDList09 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x55a7f0 OSAKAB_D_IDList10 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x617e40 perflg_DEFAULT — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d1a50 usbshincon_bak — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x51baf0 YAMANOTEB_D_IDList14 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6e6cf0 _CommonBoundBoxWork — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6f2c38 sel_MODETRAIN_CHUO — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x55d110 OSAKAB_D_IDList03 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x560158 OSAKAA_D_IDList18 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6ec1a4 _DistNextNN — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x4f5c10 TOKAIDO_D_IDList69 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d2164 _Brake_raw — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f0524 _AssembleRailModelTable — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x51e378 YAMANOTEB_D_IDList08 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d3134 _EventGamePointBack — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d30fc _EventSoundMax — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x502a50 TOKAIDO_D_IDList34 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x547718 CHUOA_D_IDList24 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x535bd0 CHUOA_D_IDList61 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5bd9f0 test_score — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6ec20c _DivFlag — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617e00 maxsp_CONTINUE — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x50c370 TOKAIDO_D_IDList06 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cc960 ttViewScreenMatrix — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6c7c70 ReadTextureP — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x61f808 scramble — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x52f958 CHUOA_D_IDList74 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x53fec8 CHUOA_D_IDList39 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x515878 YAMANOTEB_D_IDList28 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x52e630 YAMANOTEA_D_IDList00 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d3108 _EventMax — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6f2c70 sel_MODETRAIN_YAMANOTE — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6ebe38 _NowPitch — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x50adf0 TOKAIDO_D_IDList10 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cc630 oddEven — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e6ce8 OkiAlphaModelTable — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x51b398 YAMANOTEB_D_IDList15 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x525ac0 YAMANOTEA_D_IDList19 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x567390 isWithAudio — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x550158 CHUOA_D_IDList10 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61ac38 _T_entry_command_14 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x51dd40 YAMANOTEB_D_IDList09 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61f848 wG — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ebb18 _NowVolumeR — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x55e990 OSAKAA_DAAR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x565ff0 OSAKAA_D_IDList02 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4f56a0 TOKAIDO_D_IDList70 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5022d0 TOKAIDO_D_IDList35 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x546d08 CHUOA_D_IDList25 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x617d10 permit_MODETRAIN_CHUO — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x535240 CHUOA_D_IDList62 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cdb1c AutoDmaCallbackCnt — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61fa30 g_Screen_id — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x61e2e8 _T_entry_command_0 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x50bce0 TOKAIDO_D_IDList07 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x500b38 TOKAIDO_D_IDList40 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61a5b8 _T_xyz_selection — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x52f6e0 CHUOA_D_IDList75 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d4bc4 test_chain — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x515238 YAMANOTEB_D_IDList29 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6ebe98 _ChangePitch — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x4cee20 _VU_Code_Start — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6f0514 _MapAnimTexDatHead — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x559cd0 OSAKAB_D_IDList12 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f051c _CommonTexDatTag — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6d3140 _EventTaikouPointBack — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6cf400 _FileIdCount — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x60b268 _T_intro_atmovie — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6c8174 _WindowNum — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x51ac18 YAMANOTEB_D_IDList16 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cf414 _ReadCondition — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x526150 YAMANOTEA_D_IDList18 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x56738c isTransImage — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6ebd60 _ChangeMasterVolumeTime — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6c7c74 SCREEN_HEIGHT — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6d3124 _EventSoundPoint1000 — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x55c698 OSAKAB_D_IDList05 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f0550 _TextureMax — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x4f6548 TOKAIDO_D_IDList67 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x54f760 CHUOA_D_IDList11 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x53aec8 CHUOA_D_IDList50 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6c8710 _AllPolyNum — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6dc9e4 _open_shinkobe_cnt — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x619fd8 _T_xyz_selection2 — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6f0584 _CommonModelDatTag — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6d30f8 _EventGameMax — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6cf440 _heapsize — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x503500 TOKAIDO_D_IDList32 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x546448 CHUOA_D_IDList26 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x534a28 CHUOA_D_IDList63 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61f838 wR2 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617e48 permit_DEFAULT — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ebbd8 _ChangeVolumeGradL — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x737aa8 MessageSleepFlag — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617cd0 maxsp_MODETRAIN_CHUO — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x61e158 _T_entry_command_1 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cc000 ttClippingMatrix — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x50cf68 TOKAIDO_D_IDList04 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61f818 unscramble — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617cf0 perflg_MODETRAIN_CHUO — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6d58a8 _ViewComEditPer — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4ceda8 mainSema — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x617dd8 md_CONTINUE — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / src/render/renderer.h (model select data)
// 0x51a390 YAMANOTEB_D_IDList17 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5268a8 YAMANOTEA_D_IDList17 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4edb20 TOKAIDO_NAAR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x562c80 OSAKAA_D_IDList11 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x557cb0 OSAKAB_DAAR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4f6148 TOKAIDO_D_IDList68 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x54edc8 CHUOA_D_IDList12 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x53a848 CHUOA_D_IDList51 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61b8b8 _T_entry_command_12 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x510618 YAMANOTEB_D_IDList40 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cbe10 ttTaskDebugFlag — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6f2c90 sel_CONTINUE — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x565460 OSAKAA_D_IDList04 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x74c040 _DummyImp — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d4bb4 test_limspeed2 — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x503020 TOKAIDO_D_IDList33 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5bd9ec test_life — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x545ce8 CHUOA_D_IDList27 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x72f470 DefaultHeap — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x534320 CHUOA_D_IDList64 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cb55c SpriteDestroyIdxList — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6cbdd8 PrimDestroyItemList — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6f31f0 coma_shade — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x557c90 OSAKAB_NAAR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61dfc8 _T_entry_command_2 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x50c920 TOKAIDO_D_IDList05 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x542520 CHUOA_D_IDList34 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6ec1f4 _StartPos — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6cbdf0 SpBase — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6cc0d0 ttFA — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2bd8 ssel_MODETRAIN_OSAKA — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x4fcf90 TOKAIDO_D_IDList52 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x509bf0 TOKAIDO_D_IDList13 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x568030 _FileReadFB — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6ebd70 _ChangeMasterVolumeL — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x61e868 UpdateSkip — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6f058c _WallModelDatTag — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x55edd0 OSAKAA_D_IDList21 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d30e4 _EventGameListBottom — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x51d6c0 YAMANOTEB_D_IDList10 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x527048 YAMANOTEA_D_IDList16 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x55bc28 OSAKAB_D_IDList07 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f0518 _MapAnimModDatHead — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6e6d04 WallModelInfoList — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x504b40 TOKAIDO_D_IDList28 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4f7280 TOKAIDO_D_IDList65 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61f830 wG2 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61f840 wB — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61f850 wR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x523c10 YAMANOTEA_D_IDList23 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f2cb0 sel_DEFAULT — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x564470 OSAKAA_D_IDList07 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6de908 intro_arr_shade — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x501268 TOKAIDO_D_IDList38 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4f46a0 TOKAIDO_D_IDList73 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f04e8 _SectionTexWork — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x5455c0 CHUOA_D_IDList28 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x533b58 CHUOA_D_IDList65 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x511fb0 YAMANOTEB_D_IDList36 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x617e38 maxsp_DEFAULT — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6c8758 DebugStartDia — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6df148 loot_shade — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6c802c nvolvecs — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6c8360 DefGsEnv — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x617e08 nextid_CONTINUE — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f0598 _RailModelDatHead — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6f0588 _CommonModelDatHead — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6d1ae0 usbrjcon_bak — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f5874 pmenufunc0 — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x50dc78 TOKAIDO_D_IDList02 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4ee870 TOKAIDO_D_IDList88 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f0494 OkiCheckNumber — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60a7e8 _T_intro_spmovie — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x531498 CHUOA_D_IDList70 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x541e10 CHUOA_D_IDList35 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f2c88 ssel_CONTINUE — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x52ca50 YAMANOTEA_D_IDList04 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f2ca8 ssel_DEFAULT — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6e6cc0 _MapHwinDef2 — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x558ce8 OSAKAB_D_IDList15 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f0560 _RailModelMax — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x61e478 T_daiya_teble — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617d90 perflg_MODETRAIN_YAMANOTE — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x617bd8 nextid_MODETRAIN_TOKAIDO — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x4fc868 TOKAIDO_D_IDList53 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x509570 TOKAIDO_D_IDList14 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x755e44 backingWidth — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x53f688 CHUOA_D_IDList40 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4dd760 JOIN_IDList01 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6c3c58 SCRATCH_ADDRESS — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x51d030 YAMANOTEB_D_IDList11 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x755e40 backingHeight — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5276e8 YAMANOTEA_D_IDList15 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6dea40 loot_attach — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6c7c5c lightType — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x60ca1c _T_model_sptrain — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6cd548 videoDec — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cbe0c ttMotherP — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x55e0b0 OSAKAB_D_IDList00 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5621d0 OSAKAA_D_IDList13 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6c9c9c UseModelMap — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x504538 TOKAIDO_D_IDList29 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4f6b80 TOKAIDO_D_IDList66 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61c538 _T_entry_command_10 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5bd9e0 test_ritemno — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2de0 perflg_TOP — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x524468 YAMANOTEA_D_IDList22 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6c7c6c ReadClutP — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x500f10 TOKAIDO_D_IDList39 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4f3f30 TOKAIDO_D_IDList74 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x544e60 CHUOA_D_IDList29 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x533398 CHUOA_D_IDList66 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5119e8 YAMANOTEB_D_IDList37 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x617b30 nextid_MODETRAIN_CONDUCTOR — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6f2b78 sel_MODETRAIN_CONDUCTOR — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x50d630 TOKAIDO_D_IDList03 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4ee180 TOKAIDO_D_IDList89 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f5894 pmenu0_arrow — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x530cc0 CHUOA_D_IDList71 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x541798 CHUOA_D_IDList36 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f0428 _StartRoute — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cf410 _ReadMode — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x52d118 YAMANOTEA_D_IDList03 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d30e8 _EventSoundListBottom — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6f0424 _IDistM — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6f2c18 ssel_MODETRAIN_CHUO — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x4fd948 TOKAIDO_D_IDList50 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x50a888 TOKAIDO_D_IDList11 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x556668 CHUOA_D_IDList00 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x53ee78 CHUOA_D_IDList41 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x51c928 YAMANOTEB_D_IDList12 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61a1f8 _T_color_selection — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x527e78 YAMANOTEA_D_IDList14 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x60b490 _T_intro_sparrow — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x55adf0 OSAKAB_D_IDList09 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d3104 _EventTaikouMax — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d4bb0 test_atcspeed — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6cdb20 _BgmCondition — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x5056f8 TOKAIDO_D_IDList26 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4f7f08 TOKAIDO_D_IDList63 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d4bac test_gsensor — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x617c88 nextid_MODETRAIN_OSAKA — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6d8b2c MapAar — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617b28 permit_MODETRAIN_CONDUCTOR — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x524cc0 YAMANOTEA_D_IDList21 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cc030 ttLightPosition — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x563810 OSAKAA_D_IDList09 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x501c58 TOKAIDO_D_IDList36 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4f50a8 TOKAIDO_D_IDList71 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d30ec _EventEffectListBottom — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x532b08 CHUOA_D_IDList67 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x521ad8 YAMANOTEA_DAAR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x511190 YAMANOTEB_D_IDList38 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f2df0 data_NULL — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x617b60 maxsp_MODETRAIN_TOKAIDO — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x4edb40 TOKAIDO_DAAR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ec210 _RunRouteID — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x4fde60 TOKAIDO_D_IDList49 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x50e790 TOKAIDO_D_IDList00 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4ef4a0 TOKAIDO_D_IDList86 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x530618 CHUOA_D_IDList72 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x540f00 CHUOA_D_IDList37 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f2b88 ssel_MODETRAIN_TOKAIDO — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x617b88 perflg_MODETRAIN_TOKAIDO — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x52d868 YAMANOTEA_D_IDList02 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x52f590 CHUOA_DAAR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cc870 ttDefaultView — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5581c8 OSAKAB_D_IDList17 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f2b80 perflg_MODETRAIN_CONDUCTOR — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6cc0c0 ttFB — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f05b0 dbgstr0 — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6f0460 _NowRouteID — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4fd4a0 TOKAIDO_D_IDList51 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x50a268 TOKAIDO_D_IDList12 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5558b8 CHUOA_D_IDList01 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x567240 ttDefaultClipVolume — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6d3130 _EventPoint1000 — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x53e720 CHUOA_D_IDList42 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f2bf8 sel_MODETRAIN_OSAKA — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x51c288 YAMANOTEB_D_IDList13 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5284c8 YAMANOTEA_D_IDList13 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x567348 bmpHeader — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d3120 _EventGamePoint1000 — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x55d558 OSAKAB_D_IDList02 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5615e8 OSAKAA_D_IDList15 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d217c _AtsFlag — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x505180 TOKAIDO_D_IDList27 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4f77a8 TOKAIDO_D_IDList64 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5253e8 YAMANOTEA_D_IDList20 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6dc9e0 _open_shinkobe — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x566ae0 OSAKAA_D_IDList00 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x501708 TOKAIDO_D_IDList37 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6c7c64 isClip — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4f4b30 TOKAIDO_D_IDList72 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x532228 CHUOA_D_IDList68 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5109f0 YAMANOTEB_D_IDList39 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6ebd64 _ChangeMasterVolumeGradL — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x617da8 permit_MODETRAIN_YAMANOTE — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x50e188 TOKAIDO_D_IDList01 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4eee48 TOKAIDO_D_IDList87 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x544510 CHUOA_D_IDList30 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d30f0 _EventTaikouListBottom — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6f0590 _WallModelDatHead — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x52e010 YAMANOTEA_D_IDList01 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x557d20 OSAKAB_D_IDList18 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6df3c0 _TP_photo_at — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6194c8 _T_xyz_trainselection_plus — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x4fb360 TOKAIDO_D_IDList56 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x508430 TOKAIDO_D_IDList17 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x554bb0 CHUOA_D_IDList02 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6c7c60 nsCount — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x53e080 CHUOA_D_IDList43 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d2170 shincon_rep — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x733464 s_globalStackPointer — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x528af0 YAMANOTEA_D_IDList12 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6def2c loot_arrow — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6e6cfc _RailBoundBoxWork — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x617b38 md_MODETRAIN_TOKAIDO — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / src/render/renderer.h (model select data)
// 0x6d3138 _EventSoundPointBack — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6d2180 _PauseFlag — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6c7c78 SCREEN_WIDTH — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x4f8d08 TOKAIDO_D_IDList61 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x505f68 TOKAIDO_D_IDList24 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6ec204 _DistStopMaxNN — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x563218 OSAKAA_D_IDList10 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x54b948 CHUOA_D_IDList17 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5382e8 CHUOA_D_IDList56 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61a5f8 _T_entry_command_15 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6c7c58 LastTransferTex — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x521620 YAMANOTEB_D_IDList00 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x521b68 YAMANOTEA_D_IDList27 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6e6cf4 _OkiBoundBoxWork — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6d313c _EventEffectPointBack — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e6d08 RailModelInfoList — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x565a08 OSAKAA_D_IDList03 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f2dd8 sel_TOP — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x4f2d00 TOKAIDO_D_IDList77 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x531bd8 CHUOA_D_IDList69 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cdb18 _BgmLoop — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x513d38 YAMANOTEB_D_IDList32 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6ec1ec _ContinueStation — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6ce1dc TitleBGFadeoutEnable — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6196d8 _T_color_selection2 — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6ebc38 _ChangeVolumeGradR — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6c8720 _TdbTxmDangerFrame — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6d8b30 MapTexList — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x75706c TraceImp — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cf40c _FileReadFB_bk — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x61cd08 _T_entry_command_7 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4f02f8 TOKAIDO_D_IDList84 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4fe758 TOKAIDO_D_IDList47 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x543ae0 CHUOA_D_IDList31 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f2de8 permit_TOP — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f055c _WallModelMax — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x5189b8 YAMANOTEB_D_IDList20 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x52a970 YAMANOTEA_D_IDList08 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x55a2b0 OSAKAB_D_IDList11 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cbde4 PrimDestroyIdxList — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6172f8 _T_loot_entryname — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6d55e4 _CameraVec — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x507d80 TOKAIDO_D_IDList18 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4faab8 TOKAIDO_D_IDList57 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5540f8 CHUOA_D_IDList03 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x53d898 CHUOA_D_IDList44 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d3150 _EventAllMax — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6c3bf0 trFogColor — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x529330 YAMANOTEA_D_IDList11 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6eb550 _SePlayPlayListAttr — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x733408 DummyAMTData — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6f0570 _TextureDatHead — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6c83ac specular_s — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x55cc20 OSAKAB_D_IDList04 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x560868 OSAKAA_D_IDList17 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x737b54 DummyFactory — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x505bf0 TOKAIDO_D_IDList25 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4f86d0 TOKAIDO_D_IDList62 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x617c28 maxsp_MODETRAIN_OSAKA — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x54ac10 CHUOA_D_IDList18 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x537af8 CHUOA_D_IDList57 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x520cc8 YAMANOTEB_D_IDList01 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5220d0 YAMANOTEA_D_IDList26 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x58927c _KeyConfigList — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4f26d0 TOKAIDO_D_IDList78 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6d3128 _EventEffectPoint1000 — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x61fa34 g_video_layer — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x513580 YAMANOTEB_D_IDList33 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x617dc0 nextid_MODETRAIN_YAMANOTE — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6f0464 _BaseLW — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6e6cf8 _WallBoundBoxWork — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x61c6c8 _T_entry_command_8 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4fe2f0 TOKAIDO_D_IDList48 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4efbc8 TOKAIDO_D_IDList85 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5432d8 CHUOA_D_IDList32 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5181c8 YAMANOTEB_D_IDList21 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x52b100 YAMANOTEA_D_IDList07 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6f2dd0 ssel_TOP — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6f0420 _IDistCM — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6ebd5c _NowMasterVolumeR — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x4fc140 TOKAIDO_D_IDList54 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x508fa0 TOKAIDO_D_IDList15 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5535e8 CHUOA_D_IDList04 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x53d188 CHUOA_D_IDList45 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x529b38 YAMANOTEA_D_IDList10 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5681b0 TRAIN_AAR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ebcf8 _ChangePitchGrad — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x6096b8 _T_intro_attrain — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5627a0 OSAKAA_D_IDList12 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x506820 TOKAIDO_D_IDList22 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x60ca08 _T_model_attrain — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x54a2b8 CHUOA_D_IDList19 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61b278 _T_entry_command_13 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cc060 ttLightMatrix — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6ebd78 _ChangeVolumeL — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x537160 CHUOA_D_IDList58 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x52f570 CHUOA_NAAR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x520488 YAMANOTEB_D_IDList02 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5229d8 YAMANOTEA_D_IDList25 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x564f98 OSAKAA_D_IDList05 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6df3c4 _TP_photo_sp — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d3100 _EventEffectMax — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x4f37b8 TOKAIDO_D_IDList75 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6cd5d8 infile — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x512ec0 YAMANOTEB_D_IDList34 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x7382b8 TileMapHandlers — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f0574 _RefModelDatTag — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x4f0f00 TOKAIDO_D_IDList82 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4ff1e0 TOKAIDO_D_IDList45 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6c8c64 ModelMap — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / src/render/renderer.h (model select data)
// 0x542b90 CHUOA_D_IDList33 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x517b08 YAMANOTEB_D_IDList22 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x52b980 YAMANOTEA_D_IDList06 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x617b20 maxsp_MODETRAIN_CONDUCTOR — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x559730 OSAKAB_D_IDList13 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x61808c md_TOP — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / src/render/renderer.h (model select data)
// 0x6c3c24 trLightColor — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x4fba90 TOKAIDO_D_IDList55 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x4edcd0 TOKAIDO_D_IDList90 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x508a90 TOKAIDO_D_IDList16 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x552cc0 CHUOA_D_IDList05 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x53cb40 CHUOA_D_IDList46 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x617e0c md_DEFAULT — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / src/render/renderer.h (model select data)
// 0x6f0498 OkiRendNumber — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f0594 _RailModelDatTag — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x510530 YAMANOTEB_NAAR — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x55c158 OSAKAB_D_IDList06 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x55fb10 OSAKAA_D_IDList19 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6c8754 DebugStartLine — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd610 readBuf — [MECHANICAL] module-global state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4f94b0 TOKAIDO_D_IDList60 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x5062f8 TOKAIDO_D_IDList23 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6180b8 maxsp_TOP — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f59e8 pmenu0_arrshade — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x5369a8 CHUOA_D_IDList59 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x51ffb8 YAMANOTEB_D_IDList03 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x568328 TRAIN_TEXD_AAR — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x6ec1e8 _DistStopStoplimit — [MECHANICAL] module-global state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e6cd0 _MapHwinSis2 — [MECHANICAL] module-global state
//   -> src/render/renderer.h
// 0x523310 YAMANOTEA_D_IDList24 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6ebab8 _NowVolumeL — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x617c48 perflg_MODETRAIN_OSAKA — [MECHANICAL] module-global state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bd9e8 test_maxlife — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4f32f0 TOKAIDO_D_IDList76 — [MECHANICAL] module-global state
//   -> src/gamelogic/schedule.h (route diagram tables)
// 0x6eb6d0 _VoiceMasterState — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x737a8c DummyFontImp — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd630 _ZL12san_kyori_ho — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd634 _ZL13san_kyori_flg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd63c _ZL12ret_splayflg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd648 _ZL11restart_flg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd66c _ZL7samp_km — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5bc5f8 _ZZL9DispLightiE3rsp — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x5bc628 _ZZL10DispBrightiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d4614 _ZZL22OutFunc_BrightCarLightiE7DispCnt — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d4618 _ZZL21InBrightFunc_CarLightiE7DispCnt — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d4620 _ZZL19BrightFunc_CarLightiE7DispCnt — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d4624 _ZZL24EraseFunc_BrightCarLightiE7DispCnt — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x5bfcd8 _ZZL8RateDispiiiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5bfd08 _ZZL17DispTitle_stationiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5bfdd0 _ZZL11DispTTtitleP8TXM_HEADiimE3rsp — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d5550 _ZL8titlespm — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6d5554 _ZL10titleshade — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d78d4 _ZGVZL17setMoveJoinCameraiE7lookpos — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d78d8 _ZGVZL17setMoveJoinCameraiE6attpos — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d78dc _ZGVZL17setMoveJoinCameraiE8startpos — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d8988 _ZL12bonuspointBk — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d898c _ZL6vibeBk — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d8990 _ZL10mainRDBuff — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d89a0 _ZL13replayGrpAddr — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d89a8 _ZL7useBuff — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x60b5b0 _ZL15loot_attach_max — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x60b5b8 _ZL15_T_loot_spentry — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6df108 _ZL15lootrain_states — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6df168 _ZL9loot_test — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6df254 _ZZL13Push_Key_ProcvE5ret_x — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6df258 _ZZL13Push_Key_ProcvE5ret_y — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6df25c _ZZL15Train_Line_ProciE10cource_cnt — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6df260 _ZZL17Train_Cpoint_ProciE10cpoint_cnt — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6df264 _ZZL15Loot_SourcemovevE14source_counter — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6f57f0 _ZL10sprite_max — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6f5870 _ZL11print_rimit — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f5884 _ZL6addr_0 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6f5888 _ZL8ugdia_no — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6f588c _ZL9arr_inflg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f59bc _ZZ20Allmenu_Arrow_PomoveP7_menuwkiiE1y — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6f59d0 _ZL6fastlg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f59e0 _ZL11Arrow_shade — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6f59f0 _ZL11rand_cursor — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x72fd70 _ZL17CollisionNameHash — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x72fd72 _ZL14ShaderNameHash — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6c7c84 _ZL11core_s_time — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6c7c90 _ZL16_WindowGroupList — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6c7d10 _ZL11_WindowList — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6c7f8c _ZL5volUp — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6c7f9c _ZL7volDown — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6c7fac _ZL8nvolLeft — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6c7fbc _ZL9nvolRight — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6c7fcc _ZL6nvolUp — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6c7fdc _ZL8nvolDown — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6c7fec _ZL9involLeft — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6c7ffc _ZL10involRight — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6c800c _ZL7involUp — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6c801c _ZL9involDown — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6c83c0 _ZL4dbDc — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6c8700 _ZL11_trans_bank — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6c8704 _ZL12_trans_state — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6c8728 _ZL11dmaEntryNum — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6c872c _ZL10TextureMap — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6c8750 _ZL10WarningTex — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6c8b78 _ZL17ObjectCommandList — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6c8b90 _ZL17ScreenCommandList — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6c8ba8 _ZL18UpdaterCommandList — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6c8bd8 _ZL15PrimCommandList — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6c8c20 _ZL10CameraList — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6c8c38 _ZL10CAMERA_FOV — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6c8c3c _ZL10LightColor — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6c8c4c _ZGVZ20DALScreenExecCommandvE1v — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6c8c60 _ZL9LastModel — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cace0 _ZL9SpriteMap — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cb118 _ZL12UseSpriteMap — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cb568 _ZL7PrimMap — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cb9a0 _ZL10UsePrimMap — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6cbdfc _ZL8FogColor — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e2a90 _ZL17gameData_yamanote — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e5e30 _ZL13gameData_chuo — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ea9c8 _ZL14gameData_osaka — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dda04 _ZL14gameData_tokai — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dc878 _ZL13gameData_join — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dc6bc _ZZ13getHourToTimeiP10_game_dataE5dmytd — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x4dcdb4 _ZL16trainDat_join_D0 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dcdf4 _ZL12diaData_join — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dcd74 _ZL16trainDat_join_D1 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dcd34 _ZL16trainDat_join_D2 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dccf4 _ZL16trainDat_join_D3 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dccb4 _ZL16trainDat_join_D4 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dcc74 _ZL16trainDat_join_D5 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dcc34 _ZL16trainDat_join_D6 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dcbf4 _ZL16trainDat_join_D7 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dcbb4 _ZL16trainDat_join_D8 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dcb74 _ZL16trainDat_join_D9 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dcb34 _ZL17trainDat_join_D10 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dcaf4 _ZL17trainDat_join_D11 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dcab4 _ZL17trainDat_join_D12 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dcfb8 _ZL15AreaPacJoin_TBL — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dcfa8 _ZL14SecTxmJoin_TBL — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x4debf0 _ZL20trainDat_Tokaido_D00 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e2a18 _ZL16schedule_Tok_D00 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de7a0 _ZL14sigctl_Tok_D00 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4dec30 _ZL13diaData_tokai — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4debb0 _ZL20trainDat_Tokaido_D01 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e2590 _ZL16schedule_Tok_D01 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de6c0 _ZL14sigctl_Tok_D01 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4deb70 _ZL20trainDat_Tokaido_D02 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e2108 _ZL16schedule_Tok_D02 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de5e0 _ZL14sigctl_Tok_D02 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4deb30 _ZL20trainDat_Tokaido_D03 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e1f28 _ZL16schedule_Tok_D03 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de588 _ZL14sigctl_Tok_D03 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4deaf0 _ZL20trainDat_Tokaido_D04 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e1aa0 _ZL16schedule_Tok_D04 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de4a8 _ZL14sigctl_Tok_D04 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4deab0 _ZL20trainDat_Tokaido_D05 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e1618 _ZL16schedule_Tok_D05 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de3c8 _ZL14sigctl_Tok_D05 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4dea70 _ZL20trainDat_Tokaido_D06 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e1190 _ZL16schedule_Tok_D06 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de2e8 _ZL14sigctl_Tok_D06 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4dea30 _ZL20trainDat_Tokaido_D07 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e0f60 _ZL16schedule_Tok_D07 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de280 _ZL14sigctl_Tok_D07 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de9f0 _ZL20trainDat_Tokaido_D08 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e0ad8 _ZL16schedule_Tok_D08 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de1a0 _ZL14sigctl_Tok_D08 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de9b0 _ZL20trainDat_Tokaido_D09 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e0880 _ZL16schedule_Tok_D09 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de130 _ZL14sigctl_Tok_D09 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de970 _ZL20trainDat_Tokaido_D10 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e0600 _ZL16schedule_Tok_D10 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de0b8 _ZL14sigctl_Tok_D10 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de930 _ZL20trainDat_Tokaido_D11 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e03a8 _ZL16schedule_Tok_D11 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de048 _ZL14sigctl_Tok_D11 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de8f0 _ZL20trainDat_Tokaido_D12 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e0150 _ZL16schedule_Tok_D12 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4ddfd8 _ZL14sigctl_Tok_D12 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de8b0 _ZL20trainDat_Tokaido_D13 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dfd18 _ZL16schedule_Tok_D13 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4ddf08 _ZL14sigctl_Tok_D13 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de870 _ZL20trainDat_Tokaido_D14 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4dfac0 _ZL16schedule_Tok_D14 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4dde98 _ZL14sigctl_Tok_D14 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de830 _ZL20trainDat_Tokaido_D15 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4df868 _ZL16schedule_Tok_D15 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4dde28 _ZL14sigctl_Tok_D15 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de7f0 _ZL20trainDat_Tokaido_D16 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4df610 _ZL16schedule_Tok_D16 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4dddb8 _ZL14sigctl_Tok_D16 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4de7b0 _ZL20trainDat_Tokaido_D17 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4df3b8 _ZL16schedule_Tok_D17 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4ddd48 _ZL14sigctl_Tok_D17 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e35e0 _ZL21trainDat_yamanote_A00 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e5db8 _ZL16schedule_Yam_A00 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e3350 _ZL14sigctl_Yam_A00 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e37d0 _ZL16diaData_yamanote — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e35a0 _ZL21trainDat_yamanote_A01 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e58e0 _ZL16schedule_Yam_A01 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e3260 _ZL14sigctl_Yam_A01 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e2ca0 _ZL18gameData_yamanote2 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e3560 _ZL21trainDat_yamanote_A02 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e56d8 _ZL16schedule_Yam_A02 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e3258 _ZL14sigctl_Yam_A02 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e3520 _ZL21trainDat_yamanote_A03 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e5660 _ZL16schedule_Yam_A03 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e3250 _ZL14sigctl_Yam_A03 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e34e0 _ZL21trainDat_yamanote_A04 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e51d8 _ZL16schedule_Yam_A04 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e3170 _ZL14sigctl_Yam_A04 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e34a0 _ZL21trainDat_yamanote_A05 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e4d00 _ZL16schedule_Yam_A05 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e3080 _ZL14sigctl_Yam_A05 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e3460 _ZL21trainDat_yamanote_A06 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e4af8 _ZL16schedule_Yam_A06 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e3020 _ZL14sigctl_Yam_A06 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e3420 _ZL21trainDat_yamanote_A07 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e47d8 _ZL16schedule_Yam_A07 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e2f88 _ZL14sigctl_Yam_A07 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e33e0 _ZL21trainDat_yamanote_A08 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e44b8 _ZL16schedule_Yam_A08 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e2f80 _ZL14sigctl_Yam_A08 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e33a0 _ZL21trainDat_yamanote_A09 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e3fe0 _ZL16schedule_Yam_A09 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e2e90 _ZL14sigctl_Yam_A09 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e3360 _ZL21trainDat_yamanote_A10 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e3b30 _ZL16schedule_Yam_A10 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e2da8 _ZL14sigctl_Yam_A10 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e3620 _ZL17diaData_yamanote2 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e7008 _ZL17trainDat_Chuo_B00 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ea950 _ZL16schedule_Chu_B00 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6b78 _ZL14sigctl_Chu_B00 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e7048 _ZL12diaData_chuo — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e6fc8 _ZL17trainDat_Chuo_B01 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ea928 _ZL16schedule_Chu_B01 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6b70 _ZL14sigctl_Chu_B01 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6f88 _ZL17trainDat_Chuo_B02 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ea400 _ZL16schedule_Chu_B02 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6a70 _ZL14sigctl_Chu_B02 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6f48 _ZL17trainDat_Chuo_B03 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ea3d8 _ZL16schedule_Chu_B03 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6a68 _ZL14sigctl_Chu_B03 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6f08 _ZL17trainDat_Chuo_B04 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e9eb0 _ZL16schedule_Chu_B04 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6968 _ZL14sigctl_Chu_B04 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6ec8 _ZL17trainDat_Chuo_B05 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e9e88 _ZL16schedule_Chu_B05 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6960 _ZL14sigctl_Chu_B05 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6e88 _ZL17trainDat_Chuo_B06 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e9960 _ZL16schedule_Chu_B06 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6860 _ZL14sigctl_Chu_B06 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6e48 _ZL17trainDat_Chuo_B07 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e9938 _ZL16schedule_Chu_B07 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6858 _ZL14sigctl_Chu_B07 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6e08 _ZL17trainDat_Chuo_B08 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e9410 _ZL16schedule_Chu_B08 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6758 _ZL14sigctl_Chu_B08 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6dc8 _ZL17trainDat_Chuo_B09 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e90c8 _ZL16schedule_Chu_B09 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e66b8 _ZL14sigctl_Chu_B09 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6d88 _ZL17trainDat_Chuo_B10 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e8d30 _ZL16schedule_Chu_B10 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6608 _ZL14sigctl_Chu_B10 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6d48 _ZL17trainDat_Chuo_B11 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e89e8 _ZL16schedule_Chu_B11 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6568 _ZL14sigctl_Chu_B11 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6d08 _ZL17trainDat_Chuo_B12 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e8510 _ZL16schedule_Chu_B12 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6478 _ZL14sigctl_Chu_B12 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6cc8 _ZL17trainDat_Chuo_B13 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e83f8 _ZL16schedule_Chu_B13 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6448 _ZL14sigctl_Chu_B13 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6c88 _ZL17trainDat_Chuo_B14 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e80b0 _ZL16schedule_Chu_B14 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e63a8 _ZL14sigctl_Chu_B14 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6c48 _ZL17trainDat_Chuo_B15 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e7d18 _ZL16schedule_Chu_B15 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e62f8 _ZL14sigctl_Chu_B15 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6c08 _ZL17trainDat_Chuo_B16 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e7a48 _ZL16schedule_Chu_B16 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6270 _ZL14sigctl_Chu_B16 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6bc8 _ZL17trainDat_Chuo_B17 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e7700 _ZL16schedule_Chu_B17 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e61d0 _ZL14sigctl_Chu_B17 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e6b88 _ZL17trainDat_Chuo_B18 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4e75e8 _ZL16schedule_Chu_B18 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4e61a0 _ZL14sigctl_Chu_B18 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb4bc _ZL18trainDat_osaka_C00 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ed22c _ZL16schedule_Osa_C00 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb1ac _ZL14sigctl_Osa_C00 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb6f4 _ZL13diaData_osaka — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4eb47c _ZL18trainDat_osaka_C01 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ed164 _ZL16schedule_Osa_C01 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb18c _ZL14sigctl_Osa_C01 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb43c _ZL18trainDat_osaka_C02 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ed04c _ZL16schedule_Osa_C02 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb15c _ZL14sigctl_Osa_C02 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb3fc _ZL18trainDat_osaka_C03 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ece1c _ZL16schedule_Osa_C03 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb0f4 _ZL14sigctl_Osa_C03 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eac30 _ZL15gameData_osaka2 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4eb3bc _ZL18trainDat_osaka_C04 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ecad4 _ZL16schedule_Osa_C04 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb054 _ZL14sigctl_Osa_C04 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb37c _ZL18trainDat_osaka_C05 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4eca0c _ZL16schedule_Osa_C05 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb034 _ZL14sigctl_Osa_C05 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb33c _ZL18trainDat_osaka_C06 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ec82c _ZL16schedule_Osa_C06 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eafdc _ZL14sigctl_Osa_C06 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb2fc _ZL18trainDat_osaka_C07 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ec4e4 _ZL16schedule_Osa_C07 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eaf3c _ZL14sigctl_Osa_C07 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb2bc _ZL18trainDat_osaka_C08 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ec2b4 _ZL16schedule_Osa_C08 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eaed4 _ZL14sigctl_Osa_C08 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb27c _ZL18trainDat_osaka_C09 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ec0fc _ZL16schedule_Osa_C09 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eae84 _ZL14sigctl_Osa_C09 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb23c _ZL18trainDat_osaka_C10 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ebecc _ZL16schedule_Osa_C10 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eae1c _ZL14sigctl_Osa_C10 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb1fc _ZL18trainDat_osaka_C11 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ebd14 _ZL16schedule_Osa_C11 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eadcc _ZL14sigctl_Osa_C11 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb1bc _ZL18trainDat_osaka_C12 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x4ebae4 _ZL16schedule_Osa_C12 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4ead64 _ZL14sigctl_Osa_C12 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4eb4fc _ZL14diaData_osaka2 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x50f068 _ZL18AreaPacTokaido_TBL — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x50eef8 _ZL19SecTxmTokaido_D_TBL — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x50f8e0 _ZL17TokaiEraseModelNo — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x50f1d8 _ZL24_MapOkiAnimTable_Tokaido — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x50faf0 _ZL18tokaido_HumanModel — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x50f238 _ZL20tokai_ScrolModel_inf — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x50ed88 _ZL19SecTxmTokaido_N_TBL — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x50fbe8 _ZL18TokaidoFlarModelNo — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x50f6c8 _ZL18TokaiEraseModelNo2 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x50f220 _ZL23_MapAnim_Tokaido_GATE01 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x50f208 _ZL23_MapAnim_Tokaido_GATE02 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x52eb70 _ZL20AreaPacYamanoteA_TBL — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x52eaf8 _ZL20SecTxmYamanoteAD_TBL — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x52ebf8 _ZL20YamanoteEraseModelNo — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x52eca8 _ZL19yamanote_HumanModel — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x52e9d8 _ZL20AreaPacYamanoteB_TBL — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x52e930 _ZL20SecTxmYamanoteBD_TBL — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x52ea80 _ZL20SecTxmYamanoteAN_TBL — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x52ebf0 _ZL19YamanoteFlarModelNo — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x52e888 _ZL20SecTxmYamanoteBN_TBL — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x556e18 _ZL16AreaPacChuoA_TBL — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x556ce0 _ZL17SecTxmChuoA_D_TBL — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x557208 _ZL16ChuoEraseModelNo — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x556f4c _ZL21_MapOkiAnimTable_Chuo — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x557320 _ZL15chuo_HumanModel — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x557114 _ZL19Chuo_ScrolModel_inf — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x556ba8 _ZL17SecTxmChuoA_N_TBL — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x5571f8 _ZL15ChuoFlarModelNo — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x5570fc _ZL25_MapAnim_Chuo_GATE35_01_A — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5570e4 _ZL25_MapAnim_Chuo_GATE35_01_B — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5570cc _ZL25_MapAnim_Chuo_GATE35_02_A — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5570b4 _ZL25_MapAnim_Chuo_GATE35_02_B — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x55709c _ZL25_MapAnim_Chuo_GATE55_01_A — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x557084 _ZL25_MapAnim_Chuo_GATE55_02_A — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x55706c _ZL25_MapAnim_Chuo_GATE55_02_B — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x557054 _ZL25_MapAnim_Chuo_GATE65_01_A — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x55703c _ZL25_MapAnim_Chuo_GATE65_02_A — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x557024 _ZL25_MapAnim_Chuo_GATE90_01_B — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x55700c _ZL25_MapAnim_Chuo_GATE90_02_A — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567060 _ZL17AreaPacOsakaA_TBL — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x567000 _ZL17SecTxmOsakaAD_TBL — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x567160 _ZL17OsakaEraseModelNo — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x567108 _ZL16osaka_HumanModel — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x567100 _ZL21osaka_ReflectionModel — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x5670d0 _ZL20osaka_ScrolModel_inf — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x566f50 _ZL17AreaPacOsakaB_TBL — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x566f00 _ZL17SecTxmOsakaBD_TBL — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x566fa0 _ZL17SecTxmOsakaAN_TBL — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x5670c0 _ZL16osakaFlarModelNo — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x566eb0 _ZL17SecTxmOsakaBN_TBL — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cbe40 _ZL14stChainDataMax — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6cc2c0 _ZL8masterID — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cc2d0 _ZL7screenW — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cc2d4 _ZL7screenH — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cc2d8 _ZL11screenDepth — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cc2dc _ZL7isInter — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cc2e0 _ZL7isClear — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cc2e4 _ZL9videoMode — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6cc2e8 _ZL5zTest — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cc2ec _ZL6zDepth — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cc2f0 _ZL7isField — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cc300 _ZL4dbDc — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cc9c0 _ZL5sdata — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6cc9e0 _ZZ15ExecMotorCmdPnPjE7motoron — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567380 _ZZL19LevelPositionMasconiE9old_level — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x567384 _ZZL18LevelPositionBrakeiE9old_level — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6cca00 _ZL5rdata — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6cca40 _ZL5sdata — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6cca68 _ZL11set_command — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6cca80 _ZL6_0_buf — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x567388 _ZL18_MovieMasterVolume — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x5675f0 _ZL21lightdat_bg_morning_1 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd6dc _ZL16amb_bg_morning_1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd6cc _ZL18trbri_bg_morning_1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567d88 _ZL8BRI_NOON — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567674 _ZL21lightdat_bg_morning_2 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd70c _ZL16amb_bg_morning_2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd6fc _ZL18trbri_bg_morning_2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5676f8 _ZL21lightdat_bg_morning_3 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd73c _ZL16amb_bg_morning_3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd72c _ZL18trbri_bg_morning_3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x56777c _ZL21lightdat_bg_evening_1 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd76c _ZL16amb_bg_evening_1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd75c _ZL18trbri_bg_evening_1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567800 _ZL21lightdat_bg_evening_2 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd79c _ZL16amb_bg_evening_2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd78c _ZL18trbri_bg_evening_2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567d28 _ZL9BRI_NIGHT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567884 _ZL21lightdat_bg_evening_3 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd7cc _ZL16amb_bg_evening_3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd7bc _ZL18trbri_bg_evening_3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567908 _ZL18lightdat_bg_noon_1 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd7fc _ZL13amb_bg_noon_1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd7ec _ZL15trbri_bg_noon_1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x56798c _ZL18lightdat_bg_noon_2 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd82c _ZL13amb_bg_noon_2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd81c _ZL15trbri_bg_noon_2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567a10 _ZL18lightdat_bg_noon_3 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd85c _ZL13amb_bg_noon_3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd84c _ZL15trbri_bg_noon_3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567a94 _ZL19lightdat_bg_night_1 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd88c _ZL14amb_bg_night_1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd87c _ZL16trbri_bg_night_1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567b18 _ZL19lightdat_bg_night_2 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd8bc _ZL14amb_bg_night_2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd8ac _ZL16trbri_bg_night_2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567b9c _ZL20lightdat_bg_cloudy_1 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd8ec _ZL15amb_bg_cloudy_1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd8dc _ZL17trbri_bg_cloudy_1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567c20 _ZL20lightdat_bg_cloudy_2 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd91c _ZL15amb_bg_cloudy_2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd90c _ZL17trbri_bg_cloudy_2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567ca4 _ZL20lightdat_bg_cloudy_3 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd94c _ZL15amb_bg_cloudy_3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd93c _ZL17trbri_bg_cloudy_3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd680 _ZL6_BGArc — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd684 _ZL7_BGArc0 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd688 _ZL7_BGArc1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd68c _ZL10_BGTexture — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd690 _ZL13_FarBGTexture — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cd69c _ZL7chgMode — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6cd6a4 _ZL8_FarBGNo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd6a8 _ZL12_PrevFarBGNo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd6ac _ZZL8chgBgTimiE8oldTimNo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cd6b8 _ZGVZL5bgObjvE7zerocol — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cdad0 _ZL8_BellCnt — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cdaec _ZGVZL12PlayPcmVoicesE9chimelist — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x567df0 _ZL8sp_proto — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ce1c0 _ZL7tgt_col — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x567e80 _ZZL12__put_creditiiiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x567f30 _ZL11explmsgdata — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x568020 _ZL10asciiColor — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ce574 _ZL4curX — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ce578 _ZL12asciiLocateX — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ce57c _ZL12asciiLocateY — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ce588 _ZL9entry1cnt — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ce58c _ZL9entry1max — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ce5c0 _ZL12filereadtime — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6cf408 _ZL13totalreadtime — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6cf4ac _ZZ9readMCardPcS_iE5fname — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cf4b0 _ZZ9readMCardPcS_iE4buff — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6cf4b4 _ZZ9readMCardPcS_iE4size — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x568050 _ZZL11makeIconSysP12sceMcIconSysE2bg — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6cf4dc _ZGVZL11makeIconSysP12sceMcIconSysE4ldir — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6cf4e0 _ZZL11makeIconSysP12sceMcIconSysE4ldir — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6cf510 _ZGVZL11makeIconSysP12sceMcIconSysE4lcol — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6cf514 _ZZL11makeIconSysP12sceMcIconSysE4lcol — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6cf544 _ZGVZL11makeIconSysP12sceMcIconSysE3amb — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6cf548 _ZZL11makeIconSysP12sceMcIconSysE3amb — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6cf55c _ZZL10McmLastAskvE3seF — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6cf560 _ZZL10McmLastAskvE4wait — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6cf5a0 _ZL8polyBuff — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cf5a4 _ZL11poly_search — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cf5a8 _ZL8poly_end — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cf5ac _ZL7polymax — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6cf634 _ZL6sp_end — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6cf638 _ZL5spmax — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x568090 _ZL15bripat_standard — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d14ec _ZZL14__getwindowgrpP9_trainsysiE7filecnt — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d14f0 _ZZL14__getwindowgrpP9_trainsysiE7filetbl — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d15f8 _ZL6hm_cnt — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d1608 _ZL6hm_pat — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x58917c _ZL9d_top_std — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x58907c _ZL16d_top_add_lgtoff — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x588f6c _ZL11d_top_sabo3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x588e4c _ZL22d_top_sabo3_add_lgtoff — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x588d4c _ZL10d_top3_std — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x588c2c _ZL12d_top3_sabo3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x588b1c _ZL10d_top4_std — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5889ec _ZL12d_top4_sabo3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5888ac _ZL17d_top4_add_lgtoff — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x58877c _ZL10d_top6_std — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5886ec _ZL12d_top_ef66_0 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x58865c _ZL12d_top_ef66_1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x58858c _ZL12d_top_ef66_2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x58850c _ZL12d_top_ef66_3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x58848c _ZL12d_top_ef66_4 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5883ec _ZL12d_top_ef66_5 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x58834c _ZL12d_top_ef66_6 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x58827c _ZL14d_top_monorail — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x58820c _ZL9d_mid_std — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5881ac _ZL14d_mid_div_sabo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x58811c _ZL11d_mid_sabo3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5880ac _ZL11d_mid_div_c — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x58801c _ZL17d_mid_sabo3_div_c — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x587fec _ZL15d_mid_container — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x587fac _ZL18d_mid_container_sp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x587f5c _ZL14d_mid_monorail — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x568618 _ZL9trainform — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x589278 _ZZL11read_pad_noiE10startframe — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d1880 _ZL15_DenSendCommand — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6d1890 _ZL15shincon_rep_dmy — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d18a0 _ZL16usbrjcon_key_dmy — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d20f4 _ZL13_USB_FixCount — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d20f8 _ZL7_PadBuf — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d212c _ZL13usb_ins_after — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d2168 _ZZL11read_pad_noiE8lightcnt — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d216c _ZZL11read_pad_noiE5diano — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6d21c4 _ZL20_dispadj_cancelSound — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x5892dc _ZZL6__hideP9_dispfadeE1p — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x589328 _ZZL7__out02P9_dispfadeE1p — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x589374 _ZZL6__in02P9_dispfadeE1p — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d221c _ZL8dispfade — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5893c0 _ZZL11__staffrollP10_endmanageE1p — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d2370 _ZL14IsStaffRollEnd — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x589410 _ZZL11__taito_endP11_endrolltbliE2sp — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x589440 _ZZL14__staff_scrollP11_endrolltbliE2sp — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d23ac _ZL6maxfrm — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x589d90 _ZZL12__endscopeinP9_endscoreE1p — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d2694 _ZL6atcHit — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d269c _ZL8frontChk — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x595690 _ZL17eventGameTypeFunc — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x595be0 _ZL18eventSoundTypeFunc — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x595d80 _ZL19eventEffectTypeFunc — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x595eb0 _ZL19eventTaikouTypeFunc — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d26a8 _ZL7hornDat — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d26b0 _ZL12hornEventTop — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d26c0 _ZL8frontChk — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x596510 _ZZL16getFrontScheduleiE10dmy_sigtbl — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d2e04 _ZZL16getFrontScheduleiE10sigctlTime — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d2e30 _ZL5lim_n — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d2e64 _ZL13joinLineEvent — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d2e68 _ZL11joinLineFlg — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x59ba38 _ZL15taikouDatTbl_A1 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x59b990 _ZL15taikouDatTbl_A2 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x59b958 _ZL15taikouDatTbl_A3 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x59a730 _ZL15taikouDatTbl_A4 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x599230 _ZL15taikouDatTbl_A5 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x598ba0 _ZL15taikouDatTbl_A6 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x597f60 _ZL15taikouDatTbl_A7 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x597d68 _ZL15taikouDatTbl_A8 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x596ec0 _ZL15taikouDatTbl_A9 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x596ad0 _ZL16taikouDatTbl_A10 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5af110 _ZL15taikouDatTbl_B2 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5b0108 _ZL15taikouDatTbl_B1 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5af0d8 _ZL15taikouDatTbl_B3 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5adfc8 _ZL15taikouDatTbl_B4 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5aad78 _ZL15taikouDatTbl_B5 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a9cd8 _ZL15taikouDatTbl_B6 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a9ca0 _ZL15taikouDatTbl_B7 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a87a0 _ZL15taikouDatTbl_B8 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5ad158 _ZL15taikouDatTbl_B9 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5ac828 _ZL16taikouDatTbl_B10 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5ac080 _ZL16taikouDatTbl_B11 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5ab280 _ZL16taikouDatTbl_B12 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5aadb0 _ZL16taikouDatTbl_B13 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a7ff8 _ZL16taikouDatTbl_B14 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a7b60 _ZL16taikouDatTbl_B15 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a74d0 _ZL16taikouDatTbl_B16 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a72a0 _ZL16taikouDatTbl_B17 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a6fc8 _ZL16taikouDatTbl_B18 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5b2980 _ZL15taikouDatTbl_C1 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5b27c0 _ZL15taikouDatTbl_C2 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5b22b8 _ZL15taikouDatTbl_C3 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5b1c98 _ZL15taikouDatTbl_C4 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5b14b8 _ZL15taikouDatTbl_C5 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5b13a0 _ZL15taikouDatTbl_C6 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5b0c68 _ZL15taikouDatTbl_C7 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5b0760 _ZL15taikouDatTbl_C8 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5b19f8 _ZL15taikouDatTbl_C9 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5b1528 _ZL16taikouDatTbl_C10 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5b0488 _ZL16taikouDatTbl_C11 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5b0140 _ZL16taikouDatTbl_C12 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a53c8 _ZL15taikouDatTbl_D1 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a4868 _ZL15taikouDatTbl_D2 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a4210 _ZL15taikouDatTbl_D3 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a33a0 _ZL15taikouDatTbl_D4 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a0428 _ZL15taikouDatTbl_D5 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x59f8c8 _ZL15taikouDatTbl_D6 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x59f430 _ZL15taikouDatTbl_D7 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x59e518 _ZL15taikouDatTbl_D8 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a2e28 _ZL15taikouDatTbl_D9 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a2990 _ZL16taikouDatTbl_D10 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a2488 _ZL16taikouDatTbl_D11 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a1d50 _ZL16taikouDatTbl_D12 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a1228 _ZL16taikouDatTbl_D13 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x59e080 _ZL16taikouDatTbl_D14 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x59dc90 _ZL16taikouDatTbl_D15 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x59d5c8 _ZL16taikouDatTbl_D16 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x59cec8 _ZL16taikouDatTbl_D17 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5a60b0 _ZL18taikouDatTbl_B_CON — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x59ca68 _ZL18taikouDatTbl_D_CON — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5969f0 _ZL19taikouDatTbl_Join01 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x596980 _ZL19taikouDatTbl_Join02 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x596910 _ZL19taikouDatTbl_Join03 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5968a0 _ZL19taikouDatTbl_Join04 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x596830 _ZL19taikouDatTbl_Join05 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5967c0 _ZL19taikouDatTbl_Join06 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x596750 _ZL19taikouDatTbl_Join07 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5966e0 _ZL19taikouDatTbl_Join08 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x596670 _ZL19taikouDatTbl_Join09 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x596600 _ZL19taikouDatTbl_Join10 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x596590 _ZL19taikouDatTbl_Join11 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x596520 _ZL19taikouDatTbl_Join12 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d2e78 _ZL9oikosiFlg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d2e7c _ZL13taikouRendFlg — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d2e84 _ZL12TaikouStopRp — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d2e9c _ZL10STrainDemo — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d2ea0 _ZL7demoFlg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d2ea4 _ZL7mainDir — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d2eac _ZL7mainDir — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d2eb0 _ZL14TaikouJoinTrig — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d2eb4 _ZL9TrainJoin — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5b8218 _ZL9tt_yam_a1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b8158 _ZL9tt_yam_a2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b8128 _ZL9tt_yam_a3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b7e78 _ZL9tt_yam_a4 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b7b98 _ZL9tt_yam_a5 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b7b08 _ZL9tt_yam_a6 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b79f8 _ZL9tt_yam_a7 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b7868 _ZL9tt_yam_a8 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b7568 _ZL9tt_yam_a9 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b7288 _ZL10tt_yam_a10 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b7058 _ZL9tt_chu_b2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b6cb8 _ZL9tt_chu_b4 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b6a98 _ZL9tt_chu_b6 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b66a8 _ZL9tt_chu_b8 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b65d8 _ZL9tt_chu_b9 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b6448 _ZL10tt_chu_b10 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b61c8 _ZL10tt_chu_b11 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5e68 _ZL10tt_chu_b12 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5d18 _ZL10tt_chu_b13 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5c48 _ZL10tt_chu_b14 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5ad8 _ZL10tt_chu_b15 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5998 _ZL10tt_chu_b16 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5838 _ZL10tt_chu_b17 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5738 _ZL10tt_chu_b18 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5708 _ZL9tt_osa_c1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b56c8 _ZL9tt_osa_c2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5608 _ZL9tt_osa_c3 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5478 _ZL9tt_osa_c4 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5448 _ZL9tt_osa_c5 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b53e8 _ZL9tt_osa_c6 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5338 _ZL9tt_osa_c7 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5228 _ZL9tt_osa_c8 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b5158 _ZL9tt_osa_c9 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b4ff8 _ZL10tt_osa_c10 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b4f38 _ZL10tt_osa_c11 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b4de8 _ZL10tt_osa_c12 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b4c28 _ZL10tt_tok_d01 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b4998 _ZL10tt_tok_d02 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b4868 _ZL10tt_tok_d03 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b4488 _ZL10tt_tok_d04 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b42b8 _ZL10tt_tok_d05 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b4018 _ZL10tt_tok_d06 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b3f08 _ZL10tt_tok_d07 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b3b18 _ZL10tt_tok_d08 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b3a58 _ZL10tt_tok_d09 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b38b8 _ZL10tt_tok_d10 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b36f8 _ZL10tt_tok_d11 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b3538 _ZL10tt_tok_d12 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b3148 _ZL10tt_tok_d13 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b2ff8 _ZL10tt_tok_d14 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b2e28 _ZL10tt_tok_d15 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b2c58 _ZL10tt_tok_d16 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5b2a28 _ZL10tt_tok_d17 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d2ec0 _ZL7TTEvent — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d2ed0 _ZL14TeitsusokuDist — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d2ed8 _ZZL19getJoinStopRailTrigiE16JoinStopRailTrig — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d3148 _ZL18_RailTrigVectorTbl — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d4240 _ZL7datItem — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d4290 _ZZL13judgeLongStayiE3cnt — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d4294 _ZZL13judgeLongStayiE3frm — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5bb730 _ZL4stno — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5bb878 _ZZ12_lect_disp18P9_wordmenuiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bb908 _ZZ12_lect_disp14P9_wordmenuiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bb938 _ZZ12_lect_disp13P9_wordmenuiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bb968 _ZZ12_lect_disp12P9_wordmenuiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bb998 _ZZ12_lect_disp11P9_wordmenuiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bb9c8 _ZZ12_lect_disp11P9_wordmenuiiE4rsp2 — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bb9f8 _ZZ12_lect_disp10P9_wordmenuiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bba88 _ZZ12_lect_disp07P9_wordmenuiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bbab8 _ZZ12_lect_disp06P9_wordmenuiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bbae8 _ZZ12_lect_disp05P9_wordmenuiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bbb18 _ZZ12_lect_disp04P9_wordmenuiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bbb48 _ZZ12_lect_disp03P9_wordmenuiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bbc50 _ZL8padentry — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5bc058 _ZL7padsort — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d43c0 _ZL12__padentryno — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d43c4 _ZL11__padsortno — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d43c8 _ZL9__padinit — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d43cc _ZL11__padsortbk — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5bc590 _ZL11RainTbl_A02 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5bc4e8 _ZL13RainTbl_A10_0 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5bc408 _ZL13RainTbl_A10_1 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5bc328 _ZL11RainTbl_B16 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5bc2e8 _ZL11RainTbl_C02 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5bc2c0 _ZL13RainTbl_C03_0 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5bc258 _ZL13RainTbl_C03_1 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5bc248 _ZL13RainTbl_C07_0 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5bc200 _ZL13RainTbl_C07_1 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5bc180 _ZL11RainTbl_D09 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5bc0d0 _ZL11RainTbl_D14 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5bc0cc _ZL12SaveViewMode — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6d45dc _ZL11RainWgpAddr — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d45e0 _ZL8HwgpRain — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d45e8 _ZL8camerasp — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x5bc690 _ZZL10__colorchgP8_diatimeiE6colpat — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5bc6d0 _ZZ11initDiatimevE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5bc700 _ZZL10__colorchgP10_distmeteriE6colpat — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d4900 _ZL9distmeter — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d4948 _ZL9SPDIST_X2 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d494c _ZL9SPDIST_Y2 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d4950 _ZL8SPDIST_X — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d4954 _ZL8SPDIST_Y — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5bc760 _ZZ11initGSensorvE2sp — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x5bc790 _ZZ9initGuidevE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5bc7c0 _ZL9guidedata — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5bd7f0 _ZZ16initIntroductionvE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d4a40 _ZL7introsp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5bd888 _ZL7timedat — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d4ae0 _ZL6timesp — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d4af8 _ZL7timeath — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d4b00 _ZL6timemv — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5bd9f8 _ZZL11__limitinitiE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5bda28 _ZL11spdmetertbl — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5bdad0 _ZZL11__itemflushP11_speedmeterE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5bdc40 _ZZ16_put_relaysignalP8_navisysfiE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5bdd98 _ZZ9_put_hornP8_navisysfiE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d4ce8 _ZL9event_tag — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5bdde0 _ZL12nochbraketbl — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5be150 _ZZ13initNochBrakevE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5be304 _ZL4seq0 — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x5be2a4 _ZL4seq1 — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x5be244 _ZL4seq2 — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x5be1f0 _ZL4seq3 — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x5be1c0 _ZL4seq4 — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x5be358 _ZZ9initScorevE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5be388 _ZZ13initScoresubjvE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x5be3b8 _ZZ10initSpSignvE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5be3e8 _ZZ10initSpSignvE1p — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d5074 _ZL6spsign — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5be438 _ZZ12initKiraStarvE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5bf5fc _ZL15yamanote_mapinf — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5beefc _ZL11chuo_mapinf — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5beab8 _ZL12osaka_mapinf — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5be498 _ZL12tokai_mapinf — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5be468 _ZZL7MapDispvE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d549c _ZL14MaxDispStation — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d54a0 _ZL12startStation — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d54a4 _ZL10endStation — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d54a8 _ZL11stIntMapCnt — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d54ac _ZL7OpenCnt — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d54c0 _ZL10DispLineNo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5bfe00 _ZL10LightAlpha — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d5564 _ZL10TrainLight — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d556c _ZL10TrainHType — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d55a0 _ZZL12_addviewcantiE9ril_point — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d55a4 _ZL14cant_comprange — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d55a8 _ZL9trainsway — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d55cc _ZZL12_addviewcantiE3cnt — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d55d0 _ZZL12_addviewcantiE5cycle — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d55d4 _ZZL12_addviewcantiE11addviewcant — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d55d8 _ZZL12_addviewcantiE16comp_addviewcant — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d561c _ZL8wideView — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d5620 _ZL14_DefaultEyePos — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d5760 _ZL12AreaRoutepos — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d5788 _ZL14_CameraRunMove — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d5790 _ZL11_CameraMove — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d58b0 _ZGVZL13replay_CameravE10overRunPos — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d5dc4 _ZZL13replay_CameravE10overRunPos — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d5ddc _ZZL13replay_CameravE9searchPer — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d5e00 _ZL14trainrouteWork — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5bffb8 _ZZL17controlSideWindSevE5limit — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d6400 _ZZ14controlNotchSeiE5masBk — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6d64b8 _ZGVZ12InitMainGamevE6light0 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d64cc _ZGVZ12InitMainGamevE6light1 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d64e0 _ZGVZ12InitMainGamevE6light2 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d64f4 _ZGVZ12InitMainGamevE4col0 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d6508 _ZGVZ12InitMainGamevE4col1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d651c _ZGVZ12InitMainGamevE4col2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d6530 _ZGVZ12InitMainGamevE3amb — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5c89f0 _ZL7mbColor — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d66b0 _ZL6mbCurX — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d66b4 _ZL9mbLocateX — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d66b8 _ZL9mbLocateY — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d66bc _ZL9mbLocateZ — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d66c0 _ZL9mbLocateH — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d66c4 _ZL9mbLocateW — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d6750 _ZL9lightbkup — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x5c8ab8 _ZZL8__selcurP9_wordmenuiiE3rsp — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x5c8ae8 _ZZL9__putmaruP9_wordmenuiiiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5c8b18 _ZZL14__putattensionP9_wordmenuiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x5c8b48 _ZZL11__sub_baseFP9_wordmenuiiiE3rsp — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x5c8b78 _ZL6lsmenu — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6d67e4 _ZZL14play2DDemo_subiiE7waitMax — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5c8c90 _ZL5polyv — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d67f8 _ZL7fadeCol — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d67fc _ZL8fadeDist — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6d6800 _ZL6fadePm — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5de1a8 _ZL16Ann_Dat_yamanote — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5d64c8 _ZL12Ann_Dat_chuo — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5f8278 _ZL13Ann_Dat_osaka — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5e8c18 _ZL15Ann_Dat_tokaido — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x5cc84c _ZL14annst_Yamanote — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5c8cdc _ZL10annst_Chuo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d4e10 _ZL11annst_Osaka — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cf6b4 _ZL13annst_Tokaido — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cc70c _ZL20StAnnounce_CHU_Tokyo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cc60c _ZL20StAnnounce_CHU_Kanda — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cc34c _ZL25StAnnounce_CHU_Ochanomizu — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x5cc1cc _ZL21StAnnounce_CHU_Yotuya — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cbd0c _ZL22StAnnounce_CHU_Sinjuku — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cba0c _ZL21StAnnounce_CHU_Nakano — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cb88c _ZL21StAnnounce_CHU_Koenji — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cb70c _ZL22StAnnounce_CHU_Asagaya — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cb58c _ZL22StAnnounce_CHU_Ogikubo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cb40c _ZL26StAnnounce_CHU_Nisiogikubo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cb28c _ZL23StAnnounce_CHU_Kitijoji — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cafcc _ZL21StAnnounce_CHU_Mitaka — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5caf0c _ZL26StAnnounce_CHU_Musasisakai — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cae4c _ZL28StAnnounce_CHU_Higasikoganei — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cad0c _ZL28StAnnounce_CHU_Musasikoganei — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cab8c _ZL24StAnnounce_CHU_Kokubunji — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5caa8c _ZL28StAnnounce_CHU_Nisikokubunji — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ca9cc _ZL23StAnnounce_CHU_Kunitati — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ca3cc _ZL23StAnnounce_CHU_Tatikawa — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ca2cc _ZL19StAnnounce_CHU_Hino — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ca14c _ZL21StAnnounce_CHU_Toyoda — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5c9b8c _ZL22StAnnounce_CHU_Hatioji — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5c9acc _ZL26StAnnounce_CHU_Nisihatioji — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5c97cc _ZL20StAnnounce_CHU_Takao — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cbc0c _ZL27StAnnounce_CHU_Higasinagano — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cf5b4 _ZL20StAnnounce_YAM_Osaki — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cdb34 _ZL23StAnnounce_YAM_Sinagawa — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cdc34 _ZL21StAnnounce_YAM_Tamati — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cdd34 _ZL26StAnnounce_YAM_Hamamatucho — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cddf4 _ZL22StAnnounce_YAM_Sinbasi — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cdef4 _ZL24StAnnounce_YAM_Yurakucho — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cdfb4 _ZL20StAnnounce_YAM_Tokyo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ce074 _ZL20StAnnounce_YAM_Kanda — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ce134 _ZL24StAnnounce_YAM_Akihabara — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ce234 _ZL24StAnnounce_YAM_Okatimati — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ce334 _ZL19StAnnounce_YAM_Ueno — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ce434 _ZL25StAnnounce_YAM_Uguisudani — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ce4f4 _ZL22StAnnounce_YAM_Nippori — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ce5b4 _ZL26StAnnounce_YAM_Nisinippori — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ce674 _ZL21StAnnounce_YAM_Tabata — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ce734 _ZL23StAnnounce_YAM_Komagome — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ce7f4 _ZL21StAnnounce_YAM_Sugamo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ce8b4 _ZL20StAnnounce_YAM_Otuka — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ce974 _ZL24StAnnounce_YAM_Ikebukuro — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ceaf4 _ZL21StAnnounce_YAM_Mejiro — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cebf4 _ZL27StAnnounce_YAM_Takadanobaba — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cecf4 _ZL24StAnnounce_YAM_Sin_okubo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cedb4 _ZL22StAnnounce_YAM_Sinjuku — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cef34 _ZL21StAnnounce_YAM_Yoyogi — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5ceff4 _ZL23StAnnounce_YAM_Harajuku — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cf0f4 _ZL21StAnnounce_YAM_Sibuya — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cf1f4 _ZL20StAnnounce_YAM_Ebisu — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cf2b4 _ZL21StAnnounce_YAM_Meguro — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5cf434 _ZL22StAnnounce_YAM_Gotanda — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d48d0 _ZL20StAnnounce_TOK_Kyoto — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d4c50 _ZL20StAnnounce_Toukaicom — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d4710 _ZL22StAnnounce_TOK_Nisioji — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d4550 _ZL24StAnnounce_TOK_Mukomachi — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d4390 _ZL25StAnnounce_TOK_Nagaokakyo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d41d0 _ZL23StAnnounce_TOK_Yamazaki — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d3e90 _ZL23StAnnounce_TOK_Takatuki — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d3c90 _ZL25StAnnounce_TOK_Settutonda — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x5d3a10 _ZL22StAnnounce_TOK_Ibaraki — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d3810 _ZL23StAnnounce_TOK_Senrioka — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x5d3690 _ZL21StAnnounce_TOK_Kisibe — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d3490 _ZL20StAnnounce_TOK_Suita — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d3290 _ZL29StAnnounce_TOK_Higasiyodogawa — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d26d0 _ZL24StAnnounce_TOK_Sin_osaka — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d2150 _ZL20StAnnounce_TOK_Osaka — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d1fd0 _ZL23StAnnounce_TOK_Tukamoto — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d1d50 _ZL24StAnnounce_TOK_Amagasaki — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d1b90 _ZL23StAnnounce_TOK_Tatibana — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d1990 _ZL25StAnnounce_TOK_Kosienguti — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d16d0 _ZL25StAnnounce_TOK_Nisinomiya — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d13d0 _ZL20StAnnounce_TOK_Asiya — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d1190 _ZL26StAnnounce_TOK_Konanyamate — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d0f50 _ZL23StAnnounce_TOK_Sumiyosi — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d0d90 _ZL19StAnnounce_TOK_Nada — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d0990 _ZL24StAnnounce_TOK_Sannomiya — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d0750 _ZL23StAnnounce_TOK_Motomati — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d0410 _ZL19StAnnounce_TOK_Kobe — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d5948 _ZL19StAnnounce_Kyobashi — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d6448 _ZL19StAnnounce_Osakacom — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d5cc8 _ZL16StAnnounce_Osaka — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d6088 _ZL19StAnnounce_Tennouji — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d5888 _ZL20StAnnounce_Turuhashi — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x5d5c08 _ZL21StAnnounce_SinImamiya — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d6820 _ZL7lectflg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x602628 _ZL11carFlareLoc — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x602670 _ZL11carModelTbl — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d6824 _ZL7CarInfo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d68e4 _ZL9carPdbctl — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d68e8 _ZL8carOnOff — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d68ec _ZL13carTireLocate — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6050d4 _ZL14CondErrTbl_Yam — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6045b4 _ZL14CondErrTbl_Chu — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x603ce0 _ZL14CondErrTbl_Osa — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x602fc8 _ZL14CondErrTbl_Tok — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x605120 _ZL17YamStationNameVag — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x604600 _ZL17ChuStationNameVag — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x603d28 _ZL17OsaStationNameVag — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x603010 _ZL17TokStationNameVag — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x604684 _ZL11CondTbl_Yam — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x603d74 _ZL11CondTbl_Chu — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x603080 _ZL11CondTbl_Osa — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x602890 _ZL11CondTbl_Tok — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x605198 _ZZL13gmoverEntrySpvE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d7470 _ZZL13setScreenTonevE4poly — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x605440 _ZL15kankyouYamanote — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x605340 _ZL11kankyouChuo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6052a8 _ZL12kankyouOsaka — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6051c8 _ZL14kankyouTokaido — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x605578 _ZZ10hideScreeniE1p — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d74fc _ZZ15fadeOutMap_waitiE4mode — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6d7500 _ZZ15fadeOutMap_waitiE5frame — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d7504 _ZZ15fadeOutMap_fastiE4mode — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6d7508 _ZZ15fadeOutMap_fastiE5frame — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d795c _ZL7ch_wait — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x605798 _ZZL19entryPauseMenuSoundvE2sp — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6057c8 _ZZL19entryPauseMenuYesNovE2sp — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x605828 _ZZL21entryPauseMenuDispPatvE2sp — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x605858 _ZZL13entryPauseWinvE2sp — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d7994 _ZZL10pFuncWinInvE3mde — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d79b0 _ZL8pauseSpm — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6d7a80 _ZL4dpat — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d7aa0 _ZZL11pFuncChangevE3mde — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6d7aac _ZZL9pFuncSavevE3mde — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d7ab4 _ZZL13setScreenTonevE4poly — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6d89c8 _ZGVZL19setReplayTrainSpeediE4rtbk — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6d89cc _ZZL19setReplayTrainSpeediE4rtbk — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x605888 _ZZ16changeMTrainSaboiE21stname_yam_15_1_u_tbl — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6059f0 _ZZ16changeMTrainSaboiE21stname_yam_15_1_s_tbl — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x605b58 _ZZ16changeMTrainSaboiE21stname_tok_19_1_d_tbl — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x605cb4 _ZZ16changeMTrainSaboiE21stname_tok_19_1_u_tbl — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6d89f0 _ZL7ev_exec — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d8a70 _ZL10initBright — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d8af4 _ZL7WgpAddr — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d8af8 _ZL9WgpHmAddr — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d8b00 _ZL9readCheck — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6d8b08 _ZL11ReadMapData — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d8b0c _ZL12ReadAnimData — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d8b10 _ZL17ReadAnimData_Next — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d8b14 _ZL16ReadMapData_Next — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d8b18 _ZL13ReadAnimDataP — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d8b1c _ZL12ReadMapDataP — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d8b20 _ZL9MapDataID — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6d8b24 _ZL10AnimDataID — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6dca8c _ZZL12InitMenuMaskvE2pl — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6dcad8 _ZL5MaskL — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dcadc _ZZL12InitMenuMaskvE2pr — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6dcb28 _ZL5MaskR — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x605e10 _ZL8padentry — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x608660 _ZL7padsort — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dcb50 _ZL12__padentryno — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dcb54 _ZL11__padsortno — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dcb58 _ZL9__padinit — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dcb5c _ZL11__padsortbk — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dcb74 _ZL13item_init_flg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x609058 _ZZL10__tm_titleP9_titlemanE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6dcba8 _ZL8titleman — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6dcbf4 _ZL8moviecnt — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dcbf8 _ZL12TitleMenuTex — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x609118 _ZZL12__put_creditiiiiiiiiiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x609148 _ZL11cirmenudata — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6093b8 _ZZ15mn_inCircleMenuiiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6093e8 _ZZ17Control_CrosslineiE1p — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dccac _ZL14control_attach — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dcd40 _ZL12before_conno — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dcd48 _ZL9con_shade — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6dcd50 _ZL6al_cnt — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dcd64 _ZL10check_cont — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dcd6c _ZZL16__movebrakeleverP9_spmanageiE6pbrake — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dcd70 _ZL12brake_answer — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x609668 _ZZ14Exam_CrosslineiE1p — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6096b4 _ZZL13Exam_Key_PushvE13exp_alpha_add — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6dce30 _ZL12intro_states — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6dce7c _ZL16intro_nor_attach — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6de874 _ZL16intro_arr_attach — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6de914 _ZL11intro_ret_x — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6de918 _ZL11intro_ret_y — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60b568 _ZZL13__debugselectiE3sel — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6de920 _ZGVZL20__debugtraindispmoveiiE9lightdat0 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6de924 _ZGVZL20__debugtraindispmoveiiE4ldef — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6de928 _ZGVZL20__debugtraindispmoveiiE3POS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6de93c _ZGVZL20__debugtraindispmoveiiE4LPOS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6de950 _ZGVZL20__debugtraindispmoveiiE6LGTPOS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6de964 _ZGVZL20__debugtraindispmoveiiE7LGTLPOS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6de978 _ZGVZL20__debugtraindispmoveiiE7LGTPOS2 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6de98c _ZGVZL20__debugtraindispmoveiiE8LGTLPOS2 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6de9a8 _ZZL13__debugselectiE4init — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6de9ac _ZZL13__debugselectiE8infomode — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6de9b0 _ZL9init_uflg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6de9b8 _ZZL13__debugselectiE3cur — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6de9cc _ZL9train_uno — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6df268 _ZL12model_attach — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6df318 _ZL12con_check_no — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6df320 _ZL12movie_states — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6df32c _ZL12photo_attach — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60cb20 _ZL15_T_replay_spbox — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6df414 _ZL9aro_point — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6df420 _ZL11sikibetu_no — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e11b0 _ZL13rearrow_shade — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6e11d8 _ZL12end_replayno — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e11e0 _ZL13replay_enddia — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6e12a8 _ZL10pass_space — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e1350 _ZL12replay_shade — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x60d7a0 _ZZ14initGameResultvE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60d7d0 _ZZL13__resultputinP10_resultputE1p — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60d820 _ZZL11__secretputP10_resultputE3rsp — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6e1378 _ZL9resultput — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60d850 _ZL15saveload_states — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60d860 _ZZL15__putcontrollerP8_squmenuE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x60d890 _ZL11squmenudata — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x60dc70 _ZZ15mn_inSquareMenuiiiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6e156c _ZL13taiken_attach — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60dca0 _ZZ13initTitCirclevE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e1600 _ZL9titcircle — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60dcd0 _ZZ10initTitPutvE2sp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60dd00 _ZL10titputdata — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6e16c8 _ZL12mntrainmodel — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6e16ec _ZGVZ18initMenuTrainModeliiiiiiiE9lightdat0 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6e16f0 _ZGVZL15__traindispmoveiiE4ldef — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e16f4 _ZGVZL15__traindispmoveiiE3POS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e16f8 _ZZL15__traindispmoveiiE3POS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e1708 _ZGVZL15__traindispmoveiiE4LPOS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e170c _ZZL15__traindispmoveiiE4LPOS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e171c _ZGVZL15__traindispmoveiiE6LGTPOS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e1720 _ZZL15__traindispmoveiiE6LGTPOS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e1730 _ZGVZL15__traindispmoveiiE7LGTLPOS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e1734 _ZZL15__traindispmoveiiE7LGTLPOS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e1744 _ZGVZL15__traindispmoveiiE7LGTPOS2 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e1748 _ZZL15__traindispmoveiiE7LGTPOS2 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e1758 _ZGVZL15__traindispmoveiiE8LGTLPOS2 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e175c _ZZL15__traindispmoveiiE8LGTLPOS2 — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e176c _ZZL15__traindispmoveiiE4ldef — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e1788 _ZZL15__traindispmoveiiE2xx — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e178c _ZZL15__traindispmoveiiE4mode — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6e1790 _ZZL15__traindispmoveiiE5outdz — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e1794 _ZZL15__traindispmoveiiE4trno — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e17c8 _ZL6objctl — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e17cc _ZL7obj_end — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e17d0 _ZL10obj_search — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6e17d4 _ZL6objmax — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e17d8 _ZGVZL15__getlocalpointP7_objctlE3pnt — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6e17dc _ZZL15__getlocalpointP7_objctlE3pnt — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x60e1a8 _ZZL9__fadeoutP9_padexaddiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60e1d8 _ZZL6__drawP9_padexaddiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60e208 _ZZL8__fadeinP9_padexaddiE3rsp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e185c _ZL8padexman — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e2100 _ZL8padentry — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e2550 _ZL8entryflg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e2554 _ZL9cancelflg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e2558 _ZL10FlareAlpha — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6e5514 _ZL15playerdataBegin — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6e6d18 _ZL9RefleSoff — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e6d1c _ZL12_MapRendFlag — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6e6d20 _ZGVZ10getRendPowifE4rpos — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6ea3b8 _ZL22dispbufferfeather_addr — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6ea4b8 _ZL14copyframe_addr — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6ea5b8 _ZL15focusdepth_addr — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6ea6b8 _ZL11kagero_list — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x60ecd0 _ZL11seg_0status — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x60ecc0 _ZL11seg_1status — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x60e600 _ZL11seg_2status — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x60e4c0 _ZL11seg_3status — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x60e288 _ZL11seg_4status — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x60e240 _ZL11seg_5status — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6eba3c _ZL11_KeyOnVoice — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6eba40 _ZL12_KeyOffVoice — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6ebd6c _ZL9_iop_work — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6ebfd8 _ZL6sechan — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6ec098 _ZL5semem — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6ec118 _ZL12sprattachmax — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec11c _ZL9sprattach — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec120 _ZL10attach1max — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ec128 _ZL10sprmovemax — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec12c _ZL8sprshade — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec130 _ZL12sprshade_end — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec134 _ZL11sprshademax — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec17c _ZL12_RouteAllLen — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f80c _ZL7SF_noon — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f800 _ZL7PL_noon — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x615bec _ZL12YAM_B__IN_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x615a9c _ZL12YAM_B__IN_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x615e1c _ZL12YAM_A__IN_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x615d84 _ZL12YAM_A__IN_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f7e4 _ZL9obj_noon0 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f7cc _ZL9obj_noon1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f7b4 _ZL9obj_noon2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f334 _ZL7SF_even — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f328 _ZL7PL_even — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f30c _ZL9obj_even0 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f2f4 _ZL9obj_even1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f2dc _ZL9obj_even2 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61607c _ZL12YAM_A_OUT_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x615f6c _ZL12YAM_A_OUT_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f2ac _ZL8SF_night — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f2a0 _ZL8PL_night — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f284 _ZL10obj_night0 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f26c _ZL10obj_night1 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x615f1c _ZL12YAM_B_OUT_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x615e2c _ZL12YAM_B_OUT_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x614e9c _ZL11CHU_B_04_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x614c24 _ZL11CHU_B_04_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x614c14 _ZL11CHU_B_06_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6149c4 _ZL11CHU_B_06_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6141fc _ZL11CHU_B_09_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61411c _ZL11CHU_B_09_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61351c _ZL11CHU_B_12_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6132a4 _ZL11CHU_B_12_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x613294 _ZL11CHU_B_14_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6130ec _ZL11CHU_B_14_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x612bbc _ZL12OSA_C_07A_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x612abc _ZL12OSA_C_07A_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x612a5c _ZL12OSA_C_07B_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x612a14 _ZL12OSA_C_07B_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61307c _ZL12OSA_C_04A_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x612fdc _ZL12OSA_C_04A_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x612eac _ZL12OSA_C_04B_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x612e64 _ZL12OSA_C_04B_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6127d4 _ZL12OSA_C_12A_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61268c _ZL12OSA_C_12A_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x611ea4 _ZL8TOK_A_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6108ac _ZL8TOK_A_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6113f4 _ZL8TOK_B_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6106ac _ZL8TOK_B_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6112cc _ZL8TOK_C_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61063c _ZL8TOK_C_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6109cc _ZL8TOK_D_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61055c _ZL8TOK_D_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6109ac _ZL8TOK_F_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61022c _ZL8TOK_F_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6109bc _ZL8TOK_E_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x610484 _ZL8TOK_E_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61099c _ZL8TOK_G_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60feac _ZL8TOK_G_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61098c _ZL8TOK_M_NM — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60fc8c _ZL8TOK_M_OT — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x60f220 _ZZ12InitSunFlarevE1p — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ec218 _ZL11FlarePdbctl — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ec21c _ZL16InitFlareTexture — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec220 _ZL11SunFlareTbl — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6ec224 _ZL8FlareMax — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ec228 _ZL7SunPoly — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec230 _ZL11SunFlareObj — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ec23c _ZL11flareObjMax — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ec240 _ZL8SunPos_X — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6ec244 _ZL8SunPos_Y — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6ec248 _ZL8SunPos_Z — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6ec24c _ZL9FlareTrig — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ec250 _ZL8FlareFlg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ec254 _ZL10FlareAlpha — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec258 _ZL15FlareAlphaTrace — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec25c _ZL11FlarDispFlg — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ec260 _ZL12saveViewType — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ec264 _ZL13SunflgDispInf — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ec268 _ZL13TopSunflgAddr — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6ec274 _ZZL15debugMoveEnginevE5speng — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6160b0 _ZZL11__setcameraiP7_objctlE4ldef — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec278 _ZZ15pdbviewTest_NxNvE3obj — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6ec2dc _ZGVZL11__setcameraiP7_objctlE4ldef — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec2e0 _ZGVZL11__setcameraiP7_objctlE3POS — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec2e4 _ZGVZL11__setcameraiP7_objctlE4LPOS — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec2e8 _ZGVZL11__setcameraiP7_objctlE6LGTPOS — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec2ec _ZGVZL11__setcameraiP7_objctlE7LGTLPOS — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec2f0 _ZGVZL11__setcameraiP7_objctlE7LGTPOS2 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec2f4 _ZGVZL11__setcameraiP7_objctlE8LGTLPOS2 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec30c _ZZL11__setcameraiP7_objctlE3POS — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec31c _ZZL11__setcameraiP7_objctlE4LPOS — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6160cc _ZZL11__setcameraiP7_objctlE4ldef — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec330 _ZZ17txmTransTest_BillvE3obj — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec334 _ZGVZL11__setcameraiP7_objctlE4ldef — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec338 _ZGVZL11__setcameraiP7_objctlE3POS — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec33c _ZGVZL11__setcameraiP7_objctlE4LPOS — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec340 _ZGVZL11__setcameraiP7_objctlE6LGTPOS — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec344 _ZGVZL11__setcameraiP7_objctlE7LGTLPOS — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec348 _ZGVZL11__setcameraiP7_objctlE7LGTPOS2 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec34c _ZGVZL11__setcameraiP7_objctlE8LGTLPOS2 — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec364 _ZZL11__setcameraiP7_objctlE3POS — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6ec374 _ZZL11__setcameraiP7_objctlE4LPOS — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6160e8 _ZL8border_8 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x616168 _ZL8border_4 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6161e8 _ZL9border_32 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x616268 _ZL10border_32z — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6162e8 _ZL11border_16zs — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x616368 _ZL10border_16z — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6163e8 _ZL10border_16s — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x616468 _ZL9border_16 — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6164e8 _ZL13traindat_file — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6ec388 _ZL16_GsBlockUseTable — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6167d8 _ZZL10debugbgcamiE4ldef — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f0390 _ZGVZL10debugbgcamiE4ldef — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f0394 _ZGVZL10debugbgcamiE3POS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6f0398 _ZGVZL10debugbgcamiE4LPOS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6f039c _ZZL10debugbgcamiE5plusz — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f03a0 _ZZL10debugbgcamiE4trno — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f03b8 _ZZL10debugbgcamiE3POS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x6f03c8 _ZZL10debugbgcamiE4LPOS — [MECHANICAL] local static state
//   -> src/gamelogic/progression.h / core_types.h
// 0x618054 _ZL7md_MUSI — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x618010 _ZL9md_OPTION — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x617fcc _ZL15md_INTRODUCTION — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617f90 _ZL13md_INSPECTION — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617f38 _ZL10md_DISPSET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x617edc _ZL12md_VOLUMESET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x617ea0 _ZL13md_CONTROLLER — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617e54 _ZL11md_LOADSAVE — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617e98 _ZL15nextid_LOADSAVE — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2cc0 _ZL15permit_LOADSAVE — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2cb8 _ZL15perflg_LOADSAVE — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617e90 _ZL12sel_LOADSAVE — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x617e88 _ZL13ssel_LOADSAVE — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x617e80 _ZL14maxsp_LOADSAVE — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617ed8 _ZL17nextid_CONTROLLER — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2cd8 _ZL17permit_CONTROLLER — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2cd0 _ZL17perflg_CONTROLLER — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617ed0 _ZL14sel_CONTROLLER — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6f2cc8 _ZL15ssel_CONTROLLER — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x617ec8 _ZL16maxsp_CONTROLLER — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617f28 _ZL16nextid_VOLUMESET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6f2d00 _ZL16permit_VOLUMESET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6f2cf0 _ZL16perflg_VOLUMESET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x617f18 _ZL13sel_VOLUMESET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6f2ce0 _ZL14ssel_VOLUMESET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x617f08 _ZL15maxsp_VOLUMESET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x617f80 _ZL14nextid_DISPSET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6f2d30 _ZL14permit_DISPSET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6f2d20 _ZL14perflg_DISPSET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x617f70 _ZL11sel_DISPSET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6f2d10 _ZL12ssel_DISPSET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x617f60 _ZL13maxsp_DISPSET — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x617fc8 _ZL17nextid_INSPECTION — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x617fc0 _ZL17permit_INSPECTION — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2d50 _ZL17perflg_INSPECTION — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2d48 _ZL14sel_INSPECTION — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6f2d40 _ZL15ssel_INSPECTION — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x617fb8 _ZL16maxsp_INSPECTION — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x618008 _ZL19nextid_INTRODUCTION — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x618000 _ZL19permit_INTRODUCTION — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2d68 _ZL19perflg_INTRODUCTION — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2d60 _ZL16sel_INTRODUCTION — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6f2d58 _ZL17ssel_INTRODUCTION — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x617ff8 _ZL18maxsp_INTRODUCTION — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x618048 _ZL13nextid_OPTION — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6f2da0 _ZL13permit_OPTION — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6f2d90 _ZL13perflg_OPTION — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x6f2d80 _ZL10sel_OPTION — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6f2d70 _ZL11ssel_OPTION — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x618038 _ZL12maxsp_OPTION — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x618088 _ZL11nextid_MUSI — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2dc8 _ZL11permit_MUSI — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2dc0 _ZL11perflg_MUSI — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2db8 _ZL8sel_MUSI — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6f2db0 _ZL9ssel_MUSI — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x618080 _ZL10maxsp_MUSI — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2b64 _ZL7keyinfo — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f2b68 _ZL12keybuffercnt — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x61e4c8 _ZL11uli_initche — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f59fc _ZL11print_rimit — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f5a00 _ZL6addr_1 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6f5a08 _ZL11print_rimit — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x6f5a0c _ZL6addr_2 — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6f5aa8 _ZL14music_alphabox — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x6f5ac8 _ZL12autoseve_flg — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x6f5b00 _ZL5rdata — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x6f5b40 _ZL5sdata — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x70ed24 _ZL12__voicecheck — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x70ed30 _ZZL14__entrymessageP9_wordmenuiE3col — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x70ed40 _ZZL14__entrymessageP9_wordmenuiE2wx — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x70ed44 _ZZL14__entrymessageP9_wordmenuiE1x — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x70ed48 _ZZL14__entrymessageP9_wordmenuiE2wy — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x70ed4c _ZZL14__entrymessageP9_wordmenuiE1y — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x70ed50 _ZZL14__entrymessageP9_wordmenuiE2sx — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x70ed54 _ZZL14__entrymessageP9_wordmenuiE2sy — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x70ed58 _ZZL14__entrymessageP9_wordmenuiE2sw — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x70ed5c _ZZL14__entrymessageP9_wordmenuiE2sh — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x70ed60 _ZZL14__entrymessageP9_wordmenuiE4wcnt — [MECHANICAL] local static state
//   -> src/gamelogic/menu.h / menu_flow.h
// 0x72ee3c _ZGVZ19_ALStaticWideToUTF8PKwE7ConvMap — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x72ee40 _ZZ19_ALStaticWideToUTF8PKwE7ConvMap — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x72f638 _ZL12RetStrBuffer — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x61e520 _ZL7PADDING — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x733448 _ZL13MotionExtList — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x733468 _ZL12FiberFactory — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x7359c8 _ZL17ControllerImpInit — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x737c50 _ZL8HeapList — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x737c60 _ZL12UseHeapCount — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x737c64 _ZL16CurrentLargeHeap — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x737c68 _ZL16CurrentSmallHeap — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x737d1c _ZL13DummySoundImp — [MECHANICAL] local static state
//   -> src/sound/sound.h
// 0x73852c _ZL13RandomFactory — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x738530 _ZL7SysRand — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x73a750 _ZL15ArchiveDummyImp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x73b7e8 _ZL10ArcExtList — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x74c2b8 _ZL14PaletteFactory — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x7552a8 _ZL17EntryPropBindList — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x755328 _ZL13EntryFuncList — [MECHANICAL] local static state
//   -> src/assets/asset_pipeline.h / map_data.h
// 0x755400 _ZL10DefaultImp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61e864 _ZL9FrameRate — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x7558e8 _ZL14ExternalWindow — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x755908 _ZGVZ4mainE4simp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x755910 _ZZ4mainE4simp — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x755d70 _ZL12DummyTexture — [MECHANICAL] local static state
//   -> src/render/renderer.h
// 0x757070 _ZL7LogName — [MECHANICAL] local static state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61fa2c completed.8855 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4cecd8 mLayerControlOps — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61fa38 gLayerInfo — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4ced50 mSoundControlOps — [MECHANICAL] module-global state
//   -> src/sound/sound.h
// 0x4ced78 mSubCtrl — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x4ced84 di — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61f7b4 static_l_desc — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61f7c8 static_d_desc — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x61f7dc static_bl_desc — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x757294 aes_init_done — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x757298 FSb — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x757398 FT0 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x757798 FT1 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x757b98 FT2 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x757f98 FT3 — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
// 0x758398 RCON — [MECHANICAL] module-global state
//   -> src/gamelogic/core_types.h (runtime state)
