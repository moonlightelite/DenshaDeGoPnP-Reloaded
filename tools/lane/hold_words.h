// hold_words.h - the word set of the frame gate for the KEY REPEAT measurement (tools/lane/orig_submenu_capture.sh hold).
// Included by stop_gate.c with -DRG_WORDS_H='"hold_words.h"' (tools/lane/hold_deploy.sh builds ~/hold_lane/hold_gate.so). One CSV row per logic frame
// (the plan `timeline 1` + `sync1 1`: ALMaterialImp::BeginProcess once per frame, exactly one update step per frame), so a pulse of one logic tick
// (the unit of motherTask: WinSwapDB -> DenCopyPadData, ttReadPad, ReadControl, setGameKey, DenTouchJustState, ttDelayTask(1); and of MenuTask:
// MMenu_Main once per loop) can not fall between two samples.  Addresses: Ghidra + Binary Ninja of the original ELF (image base 0x8000).
//
//   tick counters   _SysCount 0x6f05a8 (motherTask loop), ALSystemImp::UpdateFrame 0x61e4f0
//   the menu key    mnkey[0..1] 0x6d5580 (setGameKey 0x1dbcb8, also tail-called by DenCopyPadData 0x1b6048 = WinSwapDB 0x196b5c);
//                   keyinfo 0x6f2b64 / keybuffercnt 0x6f2b68 (MMenu_Main 0x219bb0 latch: key != 0 -> keyinfo = key, keybuffercnt = 9)
//   live pad record inkeyP_just[0] = 0x6cbe90 (ttReadPad 0x1a1854 writes; ReadControl 0x1b633c ORs the ALPad level into +0x2c):
//                   +0x28 raw 0x6cbeb8, +0x2c level 0x6cbebc, +0x30 old 0x6cbec0, +0x34 edge 0x6cbec4, +0x38 repeat|edge 0x6cbec8
//   dencon_key_bufF 0x6d1f68 (ReadControl copies the live record): +0x2c level 0x6d1f94, +0x30 old 0x6d1f98, +0x34 edge 0x6d1f9c, +0x38 repeat
//                   0x6d1fa0, repeat counters +0x3c + 4 * bit (bit 12 up 0x6d1fd4, 13 right 0x6d1fd8, 14 down 0x6d1fdc, 15 left 0x6d1fe0)
//   dencon_key_copy_bufF 0x6d1e00 (denkeyF[0], DenCopyPadData copies bufF each tick): +0x2c 0x6d1e2c, +0x30 0x6d1e30, +0x34 0x6d1e34 (= df_just),
//                   +0x38 0x6d1e38 (what setGameKey reads: mnkey = ((+0x34 | +0x38) & 0xf000) | (+0x34 & 0xfff))
//   dencon_key_copy_buf 0x6d1b28 (denkeyP[0]): +0x2c level 0x6d1b54 (the line list's L/R gate reads it), +0x34 0x6d1b5c (d_just)
//   d_just 0x6d2110, df_just 0x6d2118 (DenTouchJustState 0x1b5f7c)
//   menuwk 0x6f2b14 (+0 type, +4 sel_index, +0xa cursor, +0x40 state_fn at 0x6f2b54, +0x1c field_28 at 0x6f2b30), MENUGID 0x616910, titleman state 0x6dcba8
//   loot_states 0x60b580 (+4 page counter, +8 chip max, +0xc chip, +0x10 confirm, +0x18 route info, +0x2c jiggle)
static const Word WORDS[] = {
    {"sys", 0x6f05a8, 'i'}, {"uf", 0x61e4f0, 'i'}, {"tm", 0x6dcba8, 'i'}, {"mgid", 0x616910, 'x'},
    {"mnkey", 0x6d5580, 'x'}, {"mnkey1", 0x6d5584, 'x'}, {"kinfo", 0x6f2b64, 'x'}, {"kbc", 0x6f2b68, 'i'},
    {"lv28", 0x6cbeb8, 'x'}, {"lv2c", 0x6cbebc, 'x'}, {"lv30", 0x6cbec0, 'x'}, {"lv34", 0x6cbec4, 'x'}, {"lv38", 0x6cbec8, 'x'},
    {"fcur", 0x6d1f94, 'x'}, {"fold", 0x6d1f98, 'x'}, {"fedge", 0x6d1f9c, 'x'}, {"frep", 0x6d1fa0, 'x'},
    {"fc12", 0x6d1fd4, 'i'}, {"fc13", 0x6d1fd8, 'i'}, {"fc14", 0x6d1fdc, 'i'}, {"fc15", 0x6d1fe0, 'i'},
    {"cfcur", 0x6d1e2c, 'x'}, {"cfold", 0x6d1e30, 'x'}, {"cfedge", 0x6d1e34, 'x'}, {"cfrep", 0x6d1e38, 'x'},
    {"pcur", 0x6d1b54, 'x'}, {"pedge", 0x6d1b5c, 'x'}, {"djust", 0x6d2110, 'x'}, {"dfjust", 0x6d2118, 'x'},
    {"m14", 0x6f2b14, 'x'}, {"m18", 0x6f2b18, 'x'}, {"m1c", 0x6f2b1c, 'x'}, {"m20", 0x6f2b20, 'x'}, {"m24", 0x6f2b24, 'x'}, {"m28", 0x6f2b28, 'x'},
    {"m30", 0x6f2b30, 'x'}, {"sfn", 0x6f2b54, 'x'},
    {"ls", 0x60b580, 'i'}, {"cnt", 0x60b584, 'i'}, {"cmax", 0x60b588, 'i'}, {"chip", 0x60b58c, 'i'}, {"conf", 0x60b590, 'i'}, {"rinfo", 0x60b598, 'i'},
    {"jig", 0x60b5ac, 'i'},
};
