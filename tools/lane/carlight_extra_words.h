// carlight_extra_words.h - the words of the CHUO 13 start-frame investigation (local/research/chuo13_carlight_2026-11-12.md), appended to the nat word set by
// tools/lane/nat_deploy.sh when EXTRA_WORDS=tools/lane/carlight_extra_words.h is given (nat_lane directory of its own, e.g. `EXTRA_WORDS=... tools/lane/nat_deploy.sh c3_lane`).
//   CarLight machine (src/graphics/car_light_funcs.h; the six handlers' file statics 0x6d4610 .. 0x6d4624 and the two mode words): CarLightMode 0x5bc65c (-1 off, 0 dark lamp slid in,
//   1 lit lamp (BrightFunc, DispCnt counts to 0x78), 2 slide-out), CarLightMode2 0x5bc658, DispCnts: InFunc 0x6d4610, OutFunc_Bright 0x6d4614, InBright 0x6d4618, OutFunc 0x6d461c,
//   BrightFunc 0x6d4620, EraseFunc_Bright 0x6d4624.
//   the guide queue `guide` 0x6d4988 (procGuide 0x1cfc38; three slots, SoA): state +0x00, pending +0x0c, fade +0x18, blink +0x24, countdown +0x30, counter +0x3c, flag +0x48,
//   target record +0x60 (a SprMoveEntry*; +0x34 is its done flag), target data +0x6c (guidedata entry pointer)
//   b_Frm 0x6d2e44 (controlSpeedLimit's announce countdown), gamesp words 0x6d4b9c (HUD active) / 0x6d4ba0 (gameSpAnim, the HUD slide alpha) / 0x6d4ba4 (slide direction).
    {"clm", 0x5bc65c, 'i'}, {"clm2", 0x5bc658, 'i'},
    {"cl_in", 0x6d4610, 'i'}, {"cl_outb", 0x6d4614, 'i'}, {"cl_inb", 0x6d4618, 'i'}, {"cl_out", 0x6d461c, 'i'}, {"cl_bri", 0x6d4620, 'i'}, {"cl_era", 0x6d4624, 'i'},
    {"gst0", 0x6d4988, 'i'}, {"gst1", 0x6d498c, 'i'}, {"gst2", 0x6d4990, 'i'},
    {"gpend0", 0x6d4994, 'i'}, {"gpend1", 0x6d4998, 'i'}, {"gpend2", 0x6d499c, 'i'},
    {"gfade0", 0x6d49a0, 'i'}, {"gfade1", 0x6d49a4, 'i'}, {"gfade2", 0x6d49a8, 'i'},
    {"gblink0", 0x6d49ac, 'i'}, {"gblink1", 0x6d49b0, 'i'}, {"gblink2", 0x6d49b4, 'i'},
    {"gcd0", 0x6d49b8, 'i'}, {"gcd1", 0x6d49bc, 'i'}, {"gcd2", 0x6d49c0, 'i'},
    {"gcnt0", 0x6d49c4, 'i'}, {"gcnt1", 0x6d49c8, 'i'}, {"gcnt2", 0x6d49cc, 'i'},
    {"gflag0", 0x6d49d0, 'i'}, {"gflag1", 0x6d49d4, 'i'}, {"gflag2", 0x6d49d8, 'i'},
    {"grec0", 0x6d49e8, 'x'}, {"grec1", 0x6d49ec, 'x'}, {"grec2", 0x6d49f0, 'x'},
    {"gtgt0", 0x6d49f4, 'x'}, {"gtgt1", 0x6d49f8, 'x'}, {"gtgt2", 0x6d49fc, 'x'},
    {"bfrm", 0x6d2e44, 'i'}, {"gsp_on", 0x6d4b9c, 'i'}, {"gsp_anim", 0x6d4ba0, 'i'}, {"gsp_dir", 0x6d4ba4, 'i'},
