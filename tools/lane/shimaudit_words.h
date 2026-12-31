// shimaudit_words.h - the words of the SHIM AUDIT (2026-11-13, local/research/shim_audit_2026-11-13.md), appended to nat_words.h by
//   EXTRA_WORDS=tools/lane/evs_extra_words.h,tools/lane/shimaudit_words.h tools/lane/nat_deploy.sh shimaudit/lane
// (own lane directory ~/shimaudit/lane; tools/lane/orig_nat_census.sh with NAT_LANE=$HOME/shimaudit/lane, PORT_DIR=$HOME/shimaudit/port = the audit shim).
// Addresses: Ghidra + Binary Ninja of the shipped ELF (image base 0x8000).
//   the PCM machine (PcmPlay / PcmPlay2 / PcmPlayList / PcmMan / PcmStop / PcmWaitFunc, 0x1a8ce8 .. 0x1a913c):
//     _BgmEndFlag 0x6cdac0 (PcmCheck returns it: 0 = the voice plays, 1 = ended; set by PcmWaitFunc 0x1a5790 when ALVoice::IsPlay(PcmVoice) == 0),
//     _PcmPlayFileList 0x6cdaf8, _LastPcmCode 0x6cdafc (u16), _PcmPlayFileListFlag 0x6cdb00 (PcmCheckPlayList), _GapTime 0x6cdb08 (u16), _PcmPlaySE 0x6cdb0c, se_endflag 0x6cdb14
//   the lecture engine (the PcmCheck callers procLecture 0x1c70ec / checkLecturePcmPlay 0x1c70c0): lectState 0x6d42bc, lectDispCnt 0x6d42c0, lectPcmState 0x6d42cc,
//     lectPcmFrm 0x6d42d0, lectman 0x6d42d8 (the current lecture id)
//   AirBrakePress 0x6d2448 (the physics' brake pressure; getBrakePower multiplies the step by 4 while GameCondition bit 2 is set)
    {"bgmend", 0x6cdac0, 'i'}, {"pcmlist", 0x6cdaf8, 'x'}, {"lastpcm", 0x6cdafc, 'x'}, {"pcmflag", 0x6cdb00, 'i'}, {"gaptime", 0x6cdb08, 'x'}, {"pcmse", 0x6cdb0c, 'i'}, {"seend", 0x6cdb14, 'i'},
    {"lectst", 0x6d42bc, 'i'}, {"lectcnt", 0x6d42c0, 'i'}, {"lectpcm", 0x6d42cc, 'i'}, {"lectpfrm", 0x6d42d0, 'i'}, {"lectman", 0x6d42d8, 'i'},
    {"airbp", 0x6d2448, 'f'},
