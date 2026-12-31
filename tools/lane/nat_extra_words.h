// nat_extra_words.h - the words the NATURAL-DRIVE census (tools/lane/orig_nat_census.sh, 2026-11-12) adds to the camera word set of tools/lane/cam_words.h
// (tools/lane/nat_deploy.sh generates nat_words.h = cam_words.h without its closing brace + this file + the closing brace). The gate takes ONE snapshot per logic
// frame (BeginProcess 0x2a6d78) and, with `sync1 1`, one update step per frame, so the timeline.csv rows are the ticks of the run: the lever (notch / brake) of every tick is the
// input log the port replays (src/main.cpp DGF_LEVER_REPLAY), the clock (secs / tcnt) pairs the two runs, and the words below tell what a tick is (mode, intro / wait counters),
// what the HUD / signals show (limits, ATS, LightColor) and where the other trains are (t1 / t2 slots of cam_words.h).
//   startMapFunc statics 0x6d7970.. (sCnt, sWait, sMode, sDoor: the departure intro / door-close wait), stn = _StationList.station_id state 0x6ec144, life 0x6d3300, sched 0x6d3610,
//   sys = _SysCount 0x6f05a8 (the motherTask logic tick, the stamp of tools/lane/rand_log.c: the libc rand() draw log pairs with the timeline through it),
//   the speed-limit block (setCommonSpeedLim lim[3] 0x6d2e20, comLim 0x6d2e2c, comLimNext 0x6d2e3c, speedLimit 0x6d2e40, comAtc 0x6d2e48) and the ATS block (sigChk 0x6d26d8,
//   atsTop 0x6d26dc, atsTmp 0x6d2de0, atsHit 0x6d2de4, atsChk 0x6d2de8, atsCTm 0x6d2dec, atsFrm 0x6d2df0),
//   LightColor (DALScreenExecCommand 0x199b34 case 4: 0x6c8c3c / 40 / 44, the world multiplier: tunnels and the day-night tint move it), BgLightNo 0x6cd6b0, the timezone class 0x6d364c.
    {"sCnt", 0x6d7970, 'i'}, {"sWait", 0x6d7974, 'i'}, {"sMode", 0x6d7978, 'i'}, {"sDoor", 0x6d7980, 'i'},
    {"stn", 0x6ec144, 'i'}, {"life", 0x6d3300, 'i'}, {"sched", 0x6d3610, 'i'}, {"sys", 0x6f05a8, 'i'},
    {"lim0", 0x6d2e20, 'f'}, {"lim1", 0x6d2e24, 'f'}, {"lim2", 0x6d2e28, 'f'}, {"comlim", 0x6d2e2c, 'f'}, {"comlimn", 0x6d2e3c, 'f'}, {"speedlim", 0x6d2e40, 'i'}, {"comatc", 0x6d2e48, 'f'},
    {"sigchk", 0x6d26d8, 'i'}, {"atstop", 0x6d26dc, 'i'}, {"atstmp", 0x6d2de0, 'i'}, {"atshit", 0x6d2de4, 'i'}, {"atschk", 0x6d2de8, 'i'}, {"atsctm", 0x6d2dec, 'i'}, {"atsfrm", 0x6d2df0, 'i'},
    {"lightr", 0x6c8c3c, 'f'}, {"lightg", 0x6c8c40, 'f'}, {"lightb", 0x6c8c44, 'f'}, {"bglight", 0x6cd6b0, 'i'}, {"tz", 0x6d364c, 'i'},
    // the words tools/lane/seq_pair.py pairs the departure intro by (the default word set of stop_gate.c / seq_words.h): TimeCtlMode 0x6f03e8 (the clock is frozen while it is 1), procFade
    // 0x6d221c / 0x6d2220, the route-map panel block 0x6d5494 .. 0x6d54b4 (StIntDispMode, stationIntMode, MaxDispStation, stIntMapCnt, OpenCnt, DispEndFlg, RouteDispCnt)
    {"tcmode", 0x6f03e8, 'i'}, {"pf_mode", 0x6d221c, 'i'}, {"pf_work", 0x6d2220, 'i'},
    {"si_disp", 0x6d5494, 'i'}, {"si_mode", 0x6d5498, 'i'}, {"si_max", 0x6d549c, 'i'}, {"si_mapcnt", 0x6d54a8, 'i'}, {"si_open", 0x6d54ac, 'i'}, {"si_end", 0x6d54b0, 'i'}, {"si_rdisp", 0x6d54b4, 'i'},
