// cond_words.h - the words of the CONDUCTOR / LECTURE capture (2026-11-13, tools/lane/orig_cond_capture.sh), appended to nat_words.h by
//   EXTRA_WORDS=tools/lane/evs_extra_words.h,tools/lane/shimaudit_words.h,tools/lane/cond_words.h tools/lane/nat_deploy.sh c13phys/lane
// (shimaudit_words.h carries the PCM machine bgmend / pcmlist / lastpcm / pcmflag / gaptime and the lecture block lectst / lectcnt / lectpcm / lectpfrm / lectman; the names here must not repeat them).
// Addresses: Ghidra + Binary Ninja of the shipped ELF (image base 0x8000); the function statics are the local data symbols of the BN symbol list.
//   gameMode   game_status +0 (0x6d32f8: getGameMode 0x1c3e3c; 2 / 3 = conductor, CheckConductorMode 0x1e62fc)
//   condlect   CondLectureFlg 0x6d6544 (the once-per-session conductor lecture arm of startMapFunc case 0 -> StationStart mode 8)
//   lectgate   DAT_006d42dc (queueLecture 0x1c6f80 stamps 1, the load callback 2; __sub_entrymlecture 0x1c6e90 requires 2)
//   lectb4 / lectb8 / lectdisp   0x6d42b4 (the lecture id the earlier captures read as `lectman`), 0x6d42b8 (the minimum-display counter __sub_entrymlecture compares), LectDispFlg 0x6d42e8
//   ConductDoorFunc 0x1e5f5c statics mode 0x6d73e4 / frame 0x6d73e8, DoorChk 0x6d73ec; CheckDoorClose 0x1e619c statics mode 0x6d73f0 / frame 0x6d73f8;
//   SetFastAnnounce 0x1e5d70 static pcmflg 0x6d73cc; MakeAnnouceQuestion 0x1e5b58 static anscnt 0x6d7398
    {"gmode", 0x6d32f8, 'i'}, {"condlect", 0x6d6544, 'i'}, {"lectgate", 0x6d42dc, 'i'}, {"lectb4", 0x6d42b4, 'x'}, {"lectb8", 0x6d42b8, 'i'}, {"lectdisp", 0x6d42e8, 'i'},
    {"cdmode", 0x6d73e4, 'i'}, {"cdframe", 0x6d73e8, 'i'}, {"doorchk", 0x6d73ec, 'i'}, {"cdcmode", 0x6d73f0, 'i'}, {"cdcframe", 0x6d73f8, 'i'}, {"fapcm", 0x6d73cc, 'i'}, {"anscnt", 0x6d7398, 'i'},
