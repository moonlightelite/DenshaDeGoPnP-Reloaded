// hl4_words.h - words added to the sequence lane (tools/lane/seq_deploy.sh with EXTRA_SEQ_WORDS=tools/lane/hl4_words.h) for the guide plates of the Continue's hand-over frames (2026-11-14):
// the signal-guide block `guide` 0x6d4988 of procGuide 0x1cfc38 / outGuideFree 0x1cfb4c / outGuideAll 0x1cfab8 / inGuideAll 0x1cfa20 (Ghidra and Binary Ninja read) = arrays of three words, slot s at +4 * s:
// state [0] (0x6d4988), fade [6] (0x6d49a0), blink [9] (0x6d49ac), countdown [0xc] (0x6d49b8), counter [0xf] (0x6d49c4), flag [0x12] (0x6d49d0), target record pointer [0x18] (0x6d49e8),
// target counter pointer [0x1b] (0x6d49f4); the pending flags (outGuideAll sets, inGuideAll consumes) at 0x6d4994 .. 0x6d499c; queueGameSpState 0x6d4b9c; the HUD master fade gameSpAnim 0x6d4ba0 / gameSpFlg
// 0x6d4ba4 are in seq_words.h. Slot 1 and 2 words that seq_words.h already has (gd_st1 / gd_st2, gd_fade1 / 2, gd_blink1 / 2, gd_cd2, gd_cnt2, gd_flag2) are not repeated. endmode 0x6d74dc (endMapFunc's switch).
    {"gd_st0", 0x6d4988, 'i'}, {"gd_fade0", 0x6d49a0, 'i'}, {"gd_blink0", 0x6d49ac, 'i'},
    {"gd_cd0", 0x6d49b8, 'i'}, {"gd_cd1", 0x6d49bc, 'i'}, {"gd_cnt0", 0x6d49c4, 'i'}, {"gd_cnt1", 0x6d49c8, 'i'}, {"gd_flag0", 0x6d49d0, 'i'}, {"gd_flag1", 0x6d49d4, 'i'},
    {"gd_pend0", 0x6d4994, 'i'}, {"gd_pend1", 0x6d4998, 'i'}, {"gd_pend2", 0x6d499c, 'i'},
    {"gd_rec0", 0x6d49e8, 'x'}, {"gd_rec1", 0x6d49ec, 'x'}, {"gd_rec2", 0x6d49f0, 'x'},
    {"gd_tgt0", 0x6d49f4, 'x'}, {"gd_tgt1", 0x6d49f8, 'x'}, {"gd_tgt2", 0x6d49fc, 'x'},
    {"gspq", 0x6d4b9c, 'i'}, {"endmode", 0x6d74dc, 'i'},
