// stopwalk_extra_words.h - the station-stop walk words (shortReplayMapFunc / fadeOutMap_wait / mapFade / gradestg / procSReplay statics) of the stop-window census, appended to the nat word set by
// tools/lane/nat_deploy.sh with EXTRA_WORDS=tools/lane/weather_extra_words.h,tools/lane/stopwalk_extra_words.h. The addresses are the ones of tools/lane/stop_gate.c's own word set (read there from the
// decompile of the station-stop chain, local/research/station_stop_chain_2026-10-27.md): shortReplayMapFunc 0x1e9520 statics (frame 0x6d7960, mode 0x6d7964, key 0x6d7968), fadeOutMap_wait mode / frame
// 0x6d74fc / 0x6d7500, gradestg state / frame 0x6d40f8 / 0x6d40fc, procSReplay: replayStartNoWk 0x6d89b0, replayMode 0x6d89b4 (setSReplayMode 0x1ec82c), replayStartNo 0x6d89b8, replayEndNo 0x6d89bc,
// replayFrameAdd 0x6d89c0, replayPlayFlg 0x6d89c4. (pf_mode / pf_work are already in the camera word set.)
    {"srframe", 0x6d7960, 'i'}, {"srmode", 0x6d7964, 'i'}, {"srkey", 0x6d7968, 'i'},
    {"fow_mode", 0x6d74fc, 'i'}, {"fow_frame", 0x6d7500, 'i'}, {"gs_state", 0x6d40f8, 'i'}, {"gs_frame", 0x6d40fc, 'i'},
    {"rp_swk", 0x6d89b0, 'i'}, {"rp_mode", 0x6d89b4, 'i'}, {"rp_start", 0x6d89b8, 'i'}, {"rp_end", 0x6d89bc, 'i'}, {"rp_add", 0x6d89c0, 'i'}, {"rp_play", 0x6d89c4, 'i'},
