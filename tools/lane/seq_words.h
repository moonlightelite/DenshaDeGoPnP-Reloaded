// seq_words.h - extra frame-gate words for the DEPARTURE-INTRO / in-game sequence captures (included by stop_gate.c when built with -DSEQ_WORDS together with
// -DPAUSE_WORDS; tools/lane/seq_deploy.sh builds ~/seq_lane/seq_gate.so, tools/lane/orig_gldt_seq.sh drives it). The default word set already holds the
// startMapFunc statics (sCnt / sWait / sMode / sDoor), the fade words, clock, life, gc; these are the rest of what the intro / HUD per-tick pairing needs.
//   StationInt route-map panel block (orig_intro_capture.sh): StIntDispMode 0x6d5494, stationIntMode 0x6d5498, MaxDispStation 0x6d549c, stIntMapCnt 0x6d54a8,
//   OpenCnt 0x6d54ac, DispEndFlg 0x6d54b0, RouteDispCnt 0x6d54b4
//   camera block (the camera words of tools/lane/cam_words.h, same addresses): _addviewcant statics 0x6d55a0.. (ril_point, cant_comprange, the trainsway oscillators
//   amp / out / phase, cnt / cycle / wave / comp_addviewcant, ViewType, userViewType), _MainViewRot 0x6d5604.., _ViewCant 0x6d5614, CameraVec1 (look) 0x6e17ec,
//   CameraVec0 (eye) 0x6e17fc, _RunDir 0x6f0458; sys = _SysCount 0x6f05a8 (the motherTask logic tick, the stamp of tools/lane/rand_log.c)
    {"si_disp", 0x6d5494, 'i'}, {"si_mode", 0x6d5498, 'i'}, {"si_max", 0x6d549c, 'i'}, {"si_mapcnt", 0x6d54a8, 'i'}, {"si_open", 0x6d54ac, 'i'},
    {"si_end", 0x6d54b0, 'i'}, {"si_rdisp", 0x6d54b4, 'i'},
    {"rundir", 0x6f0458, 'i'},
    {"ril", 0x6d55a0, 'i'}, {"crange", 0x6d55a4, 'f'},
    {"amp1", 0x6d55a8, 'f'}, {"out1", 0x6d55ac, 'f'}, {"ph1", 0x6d55b0, 'i'},
    {"amp3", 0x6d55b4, 'f'}, {"out3", 0x6d55b8, 'f'}, {"ph3", 0x6d55bc, 'i'},
    {"amp2", 0x6d55c0, 'f'}, {"out2", 0x6d55c4, 'f'}, {"ph2", 0x6d55c8, 'i'},
    {"acnt", 0x6d55cc, 'i'}, {"acyc", 0x6d55d0, 'i'}, {"aval", 0x6d55d4, 'f'}, {"acomp", 0x6d55d8, 'f'}, {"vt", 0x6d55dc, 'i'}, {"uvt", 0x6d55e0, 'i'},
    {"mrx", 0x6d5604, 'f'}, {"mry", 0x6d5608, 'f'}, {"mrh1", 0x6d560c, 'f'}, {"mrh2", 0x6d5610, 'f'}, {"vcant", 0x6d5614, 'f'},
    {"cv1x", 0x6e17ec, 'f'}, {"cv1y", 0x6e17f0, 'f'}, {"cv1z", 0x6e17f4, 'f'}, {"cv1w", 0x6e17f8, 'f'},
    {"cv0x", 0x6e17fc, 'f'}, {"cv0y", 0x6e1800, 'f'}, {"cv0z", 0x6e1804, 'f'}, {"cv0w", 0x6e1808, 'f'},
    {"g1c", 0x6d6174, 'i'}, {"roty", 0x6cd6b4, 'f'},
    {"sys", 0x6f05a8, 'i'},
    // getIsDencon 0x6d557c (the controller type that indexes nochMaxData / brakeMaxData in setNochBrake 0x200630) and the HUD's displayed notch / brake (Dnoch / Dbrake 0x6e17b8 / 0x6e17bc)
    {"dencon", 0x6d557c, 'x'}, {"dnoch", 0x6e17b8, 'i'}, {"dbrake", 0x6e17bc, 'i'},
    // the signal-guide widget (procGuide 0x1cfc38, state block `guide` 0x6d4988 = arrays of 3 words, slot s at +4s: state [0], fade [6], blink [9], countdown [0xc], counter [0xf], flag [0x12]; slot 2 = the
    // ATC plate group of the lower right, slot 1 = the posted-limit badge) and the HUD master fade gameSpAnim 0x6d4ba0 / gameSpFlg 0x6d4ba4 (the 2026-11-12 note: the plates BLINK in the original at Yamanote 07 and are
    // FROZEN at the game-over overlay)
    {"gd_st1", 0x6d498c, 'i'}, {"gd_st2", 0x6d4990, 'i'}, {"gd_fade1", 0x6d49a4, 'i'}, {"gd_fade2", 0x6d49a8, 'i'}, {"gd_blink1", 0x6d49b0, 'i'}, {"gd_blink2", 0x6d49b4, 'i'},
    {"gd_cd2", 0x6d49c0, 'i'}, {"gd_cnt2", 0x6d49cc, 'i'}, {"gd_flag2", 0x6d49d8, 'i'}, {"gspanim", 0x6d4ba0, 'i'}, {"gspflg", 0x6d4ba4, 'i'},
