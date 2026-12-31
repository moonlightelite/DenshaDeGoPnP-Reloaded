// pause_words.h - extra frame-gate words for the in-game pause menu and the game-over overlay (included by stop_gate.c when built with -DPAUSE_WORDS;
// tools/lane/pause_gate_deploy.sh builds ~/hudres_lane/pause_gate.so, MODE=pause / MODE=over of tools/lane/orig_stop_shots.py use it).
// The addresses are the ORIGINAL's (armhf ELF; docs/ORIGINAL_MENU_NAVIGATION_RE.md section 17, local/research/pause_menu_port_2026-11-05.md, the poll block of
// tools/menus_b/orig_pause_capture.sh):
//   pause page machine (pauseFunc 0x1e7764 / pauseFuncMain 0x1eb544, block at 0x6d7988): menuNo, pFunc (pFuncMain index), selMenu (cursor row), fadeWFlg / fadeMFlg
//   (banner / rows fade states 1 hidden, 2 in, 4 shown, 8 out), curFrm / curReg (controlFadeCursor 0x1ea060), fadeMCnt / fadeWCnt, selBk, toneMode / toneFrm (the dark box,
//   setScreenTone()::poly), dpat0 (display pattern), the autosave option optiondata + 0x20 (0x6e182c)
//   game over (gmOverInit 0x1e6bbc / gmOverFuncMain 0x1e6f14, block 0x6d7400..0x6d7440): the overlay's function / cursor / counters
//   the menu key word getMenuKey (0x6d5580): bit 11 (0x800) = decide / resume, 0x20 = choose, 0x40 = back
    {"mnkey", 0x6d5580, 'x'},
    {"p_menuNo", 0x6d7988, 'i'}, {"p_pFunc", 0x6d798c, 'i'}, {"p_selMenu", 0x6d7990, 'i'}, {"p_fadeW", 0x6d7998, 'i'}, {"p_fadeM", 0x6d799c, 'i'},
    {"p_curFrm", 0x6d79a4, 'i'}, {"p_curReg", 0x6d79a8, 'i'}, {"p_fadeMCnt", 0x6d79ac, 'i'}, {"p_selBk", 0x6d7aa8, 'i'}, {"p_fadeWCnt", 0x6d7ab0, 'i'},
    {"p_toneMode", 0x6d7a98, 'i'}, {"p_toneFrm", 0x6d7b00, 'i'}, {"p_dpat0", 0x6d7a80, 'i'}, {"p_opt20", 0x6e182c, 'i'},
    {"go00", 0x6d7400, 'x'}, {"go04", 0x6d7404, 'x'}, {"go08", 0x6d7408, 'x'}, {"go0c", 0x6d740c, 'x'}, {"go10", 0x6d7410, 'x'}, {"go14", 0x6d7414, 'x'},
    {"go18", 0x6d7418, 'x'}, {"go1c", 0x6d741c, 'x'}, {"go20", 0x6d7420, 'x'}, {"go24", 0x6d7424, 'x'}, {"go28", 0x6d7428, 'x'}, {"go2c", 0x6d742c, 'x'},
    {"go30", 0x6d7430, 'x'}, {"go34", 0x6d7434, 'x'}, {"go38", 0x6d7438, 'x'}, {"go3c", 0x6d743c, 'x'}, {"go40", 0x6d7440, 'x'}, {"go44", 0x6d7444, 'x'},
    // gm_over.h field map: +0x48 goFuncEnd mode, +0x4c contMde, +0x50 toneMode, +0x54 goFuncEnd frame, +0x5c main state, +0x60 / +0x64 goFuncContinue mode / frame,
    // +0x68 / +0x6c goFuncIn mode / frame, +0xbc toneFrm, +0xc0 contFrm
    {"go48", 0x6d7448, 'i'}, {"go4c", 0x6d744c, 'i'}, {"go50", 0x6d7450, 'i'}, {"go54", 0x6d7454, 'i'}, {"go5c", 0x6d745c, 'i'}, {"go60", 0x6d7460, 'i'},
    {"go64", 0x6d7464, 'i'}, {"go68", 0x6d7468, 'i'}, {"go6c", 0x6d746c, 'i'}, {"gobc", 0x6d74bc, 'i'}, {"goc0", 0x6d74c0, 'i'},
