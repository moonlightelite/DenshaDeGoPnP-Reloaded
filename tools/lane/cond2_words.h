// cond2_words.h - the words of the CONDUCTOR RUN capture beyond the lecture chain (2026-11-14, tools/lane/orig_cond_capture.sh QUIZ / live-run part), appended after cond_words.h:
//   EXTRA_WORDS=tools/lane/evs_extra_words.h,tools/lane/shimaudit_words.h,tools/lane/cond_words.h,tools/lane/cond2_words.h tools/lane/nat_deploy.sh pcmlag_lane
// Addresses: Binary Ninja symbols of the shipped ELF (image base 0x8000; local data symbols).
//   MakeQuestion 0x6d739c / DispQuestionFlg 0x6d73c8 / CondDist 0x6d73c4 (float, the quiz's countdown: MakeAnnouceQuestion 0x1e5b58 expires at CondDist < 0: subLifePoint(0xd))
//   dispcond 0x6d3158 (procDispConductor 0x1c3844 state: 2 / 4 message, 3 / 0xa select, 5 flash, 6 close), the select cursor 0x6d3164 (__select 0x1c24c8: arrows 0x1000..0x8000 move it
//   through nexttbl2 / 4 / 8 at 0x425d08 / 0x425d38 / 0x425d88, the decide bit 0x20 answers) and its option count 0x6d3160
//   AutoRunFlg 0x6d73f4 (CheckDoorClose mode 1's end sets it in gameMode 2; AutoRun 0x1a40cc / CheckAutoRunMove), CondFuncFlg 0x6d73e0 (CheckConductorRunDoor's gate)
    {"mkq", 0x6d739c, 'i'}, {"dispq", 0x6d73c8, 'i'}, {"conddist", 0x6d73c4, 'f'}, {"dispcond", 0x6d3158, 'i'}, {"selcur", 0x6d3164, 'i'}, {"selcnt", 0x6d3160, 'i'},
    {"autoflg", 0x6d73f4, 'i'}, {"cfuncflg", 0x6d73e0, 'i'},
