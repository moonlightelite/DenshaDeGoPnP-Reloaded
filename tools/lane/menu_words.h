// menu_words.h - extra frame-gate words for the menu flow (included by stop_gate.c when built with -DMENU_WORDS).
// The addresses are the ORIGINAL's (armhf ELF /code/dgtyp3zzzz.tar/dgf; Ghidra + Binary Ninja), the same words orig_submenu_capture.sh polls:
//   loot_states 0x60b580 (+4 counter, +8 chip max, +0xc chip, +0x10 confirm 1 ok / 2 cancel, +0x18 route-info flag, +0x1c, +0x20, +0x24 sel,
//   +0x28 conductor, +0x2c jiggle), menuinfo 0x6dca60 / 0x6dca64 / 0x6dca6c / 0x6dca70, SubProc 0x6dcb64, MENUGID 0x616910, the cursor words
//   0x6f2b1e / 0x6f2b12 (halves, read as words here), the menu key word 0x6d5580 (getMenuKey), the menuwk block 0x6f2b00 .. 0x6f2b4c
//   (the original's menu work: field_28 = decide / close counter at 0x6f2b30), the title manager state 0x6dcba8, game_status (0x6d3630 train,
//   0x6d3634 diagram, 0x6d3638 chip, 0x6d3650 route-info flag), the pad words 0x6d557c (dencon), the clock 0x6d360c / 0x6d3610.
    {"ls_st", 0x60b580, 'i'}, {"ls_cnt", 0x60b584, 'i'}, {"ls_cmax", 0x60b588, 'i'}, {"ls_chip", 0x60b58c, 'i'}, {"ls_conf", 0x60b590, 'i'},
    {"ls_rinfo", 0x60b598, 'i'}, {"ls_jig", 0x60b5ac, 'i'},
    {"mi", 0x6dca60, 'i'}, {"mi4", 0x6dca64, 'i'}, {"mi6c", 0x6dca6c, 'i'}, {"mi70", 0x6dca70, 'i'}, {"subp", 0x6dcb64, 'i'},
    {"mgid", 0x616910, 'x'}, {"tmgr", 0x6dcba8, 'i'}, {"mnkey", 0x6d5580, 'x'},
    {"mw00", 0x6f2b00, 'x'}, {"mw04", 0x6f2b04, 'x'}, {"mw08", 0x6f2b08, 'x'}, {"mw0c", 0x6f2b0c, 'x'}, {"mw10", 0x6f2b10, 'x'},
    {"mw14", 0x6f2b14, 'x'}, {"mw18", 0x6f2b18, 'x'}, {"mw1c", 0x6f2b1c, 'x'}, {"mw20", 0x6f2b20, 'x'}, {"mw24", 0x6f2b24, 'x'},
    {"mw28", 0x6f2b28, 'x'}, {"mw2c", 0x6f2b2c, 'x'}, {"mw30", 0x6f2b30, 'i'}, {"mw34", 0x6f2b34, 'x'}, {"mw38", 0x6f2b38, 'x'},
    {"mw3c", 0x6f2b3c, 'x'}, {"mw40", 0x6f2b40, 'x'},
    {"gs_train", 0x6d3630, 'i'}, {"gs_dia", 0x6d3634, 'i'}, {"gs_chip", 0x6d3638, 'i'}, {"gs_rinfo", 0x6d3650, 'i'},
    {"dencon", 0x6d557c, 'x'}, {"proc", 0x6f0408, 'i'},
    // the museum gallery (intro_states 0x6dce30 .. 0x6dce74, proc_time 0x6de910, intro_ret_x / y 0x6de914 / 0x6de918, _T_proto_movie is not here)
    {"is_st", 0x6dce30, 'i'}, {"is_cols", 0x6dce34, 'i'}, {"is_rows", 0x6dce38, 'i'}, {"is_tab", 0x6dce48, 'i'}, {"is_scr", 0x6dce4c, 'i'}, {"is_prev", 0x6dce50, 'i'},
    {"is_col", 0x6dce54, 'i'}, {"is_row", 0x6dce58, 'i'}, {"is_sel", 0x6dce5c, 'i'}, {"is_mdir", 0x6dce60, 'i'}, {"is_rdel", 0x6dce64, 'i'}, {"is_slide", 0x6dce68, 'i'},
    {"is_exit", 0x6dce6c, 'i'}, {"is_init", 0x6dce70, 'i'}, {"is_jig", 0x6dce74, 'i'}, {"is_pt", 0x6de910, 'i'}, {"is_rx", 0x6de914, 'i'}, {"is_ry", 0x6de918, 'i'},
    // the museum viewers (the photo ring 0x6df3c8, the model ring 0x6df304 + the library load + the camera statics of __debugtraindispmove 0x1f6880, the movie ring),
    // the BgPic slots 0 / 2 and the fade colour (agent ad3b2460: tools/lane/orig_submenu_capture.sh MODE viewers)
    {"ph_state", 0x6df3c8, 'i'}, {"ph_zoom", 0x6df3cc, 'i'}, {"ph_latch", 0x6df3d0, 'i'}, {"ph_exit", 0x6df3d4, 'i'}, {"ph_idx", 0x6df3d8, 'i'},
    {"ph_nav", 0x6df3dc, 'i'}, {"ph_ptime", 0x6df3e0, 'i'}, {"ph_cnt", 0x6df3bc, 'i'}, {"s0_entry", 0x6cdb80, 'x'}, {"s0_state", 0x6cdb84, 'i'},
    {"s0_state2", 0x6cdb88, 'i'}, {"s0_cnt", 0x6cdb8c, 'i'}, {"s0_spr", 0x6cdbb0, 'x'}, {"s0_pstate", 0x6cdbd4, 'i'}, {"s0_pcnt", 0x6cdbdc, 'i'},
    {"s0_pspr", 0x6cdc00, 'x'}, {"s0_pic", 0x6cdc20, 'i'}, {"s0_req", 0x6cdc24, 'i'}, {"s2_entry", 0x6cdcf0, 'x'}, {"s2_state", 0x6cdcf4, 'i'},
    {"s2_state2", 0x6cdcf8, 'i'}, {"s2_cnt", 0x6cdcfc, 'i'}, {"s2_spr", 0x6cdd20, 'x'}, {"s2_pstate", 0x6cdd44, 'i'}, {"s2_pcnt", 0x6cdd4c, 'i'},
    {"s2_pspr", 0x6cdd70, 'x'}, {"s2_pic", 0x6cdd90, 'i'}, {"s2_req", 0x6cdd94, 'i'}, {"s2_cdbuf", 0x6cdd9c, 'x'}, {"col_r", 0x6ce1d0, 'i'},
    {"col_g", 0x6ce1d4, 'i'}, {"col_b", 0x6ce1d8, 'i'}, {"tgt_r", 0x6ce1c0, 'i'}, {"tgt_g", 0x6ce1c4, 'i'}, {"tgt_b", 0x6ce1c8, 'i'},
    {"md_state", 0x6df304, 'i'}, {"md_zoom", 0x6df308, 'i'}, {"md_latch", 0x6df30c, 'i'}, {"md_exit", 0x6df310, 'i'}, {"md_idx", 0x6df314, 'i'},
    {"md_ptime", 0x6df31c, 'i'}, {"md_con", 0x6df318, 'i'}, {"md_cnt", 0x6df2f8, 'i'}, {"init_uflg", 0x6de9b0, 'i'}, {"train_uno", 0x6de9cc, 'i'},
    {"dbg_init", 0x6de9a8, 'i'}, {"ts0_cars", 0x6d0cf0, 'i'}, {"ts0_flag", 0x6d0d0c, 'i'}, {"ts0_load", 0x6d0f7c, 'i'}, {"ts1_cars", 0x6d0f9c, 'i'},
    {"ts1_flag", 0x6d0fb8, 'i'}, {"ts1_load", 0x6d1228, 'i'}, {"ld_dist", 0x60b54c, 'f'}, {"ld_pitch", 0x60b550, 'f'}, {"ld_yaw", 0x60b554, 'f'},
    {"ld_ox", 0x60b558, 'f'}, {"ld_oy", 0x60b55c, 'f'}, {"ld_oz", 0x60b560, 'f'}, {"pos_x", 0x6de92c, 'f'}, {"pos_y", 0x6de930, 'f'},
    {"pos_z", 0x6de934, 'f'}, {"lpos_x", 0x6de940, 'f'}, {"lpos_y", 0x6de944, 'f'}, {"lpos_z", 0x6de948, 'f'}, {"trno", 0x6de9a4, 'i'},
    {"plusz", 0x6de9a0, 'f'}, {"lgt_x", 0x6de954, 'f'}, {"lgt_y", 0x6de958, 'f'}, {"lgt_z", 0x6de95c, 'f'}, {"lgl_x", 0x6de968, 'f'},
    {"lgl_y", 0x6de96c, 'f'}, {"lgl_z", 0x6de970, 'f'}, {"mv_state", 0x6df320, 'i'}, {"mv_card", 0x6df328, 'i'},
    // the title -> TOP transition (orig_submenu_capture.sh MODE title): the title manager record (+8 S, +0xc counter, +0x10 S3, +0x14 done of __tm_tomenu 0x1f14a8),
    // TitleBGFadeoutEnable 0x6ce1dc (read by __out_0 0x1aa070), the fade colour alpha, the BgPic slot 1 (the slot stride is 0xb8)
    {"tm_S", 0x6dcbb0, 'i'}, {"tm_cnt", 0x6dcbb4, 'i'}, {"tm_s3", 0x6dcbb8, 'i'}, {"tm_done", 0x6dcbbc, 'i'}, {"fadeen", 0x6ce1dc, 'i'}, {"tgt_a", 0x6ce1cc, 'i'},
    {"s1_entry", 0x6cdc38, 'x'}, {"s1_state", 0x6cdc3c, 'i'}, {"s1_state2", 0x6cdc40, 'i'}, {"s1_cnt", 0x6cdc44, 'i'}, {"s1_spr", 0x6cdc68, 'x'},
    {"s1_pstate", 0x6cdc8c, 'i'}, {"s1_pcnt", 0x6cdc94, 'i'}, {"s1_pspr", 0x6cdcb8, 'x'}, {"s1_pic", 0x6cdcd8, 'i'}, {"s1_req", 0x6cdcdc, 'i'},
    // the title put (procTitPut) block and the title circle block (MODE museum: titput 0x6e1698, counter 0x6e169c, lastentry 0x6e16a0, data pointer 0x6e16a4, the title sprite
    // pointers 0x6e16a8 .. 0x6e16c0; the circle state 0x6e1600 .. 0x6e1660: 24 words, counter / radius / centre / alpha per ring)
    {"tp_st", 0x6e1698, 'i'}, {"tp_cnt", 0x6e169c, 'i'}, {"tp_last", 0x6e16a0, 'i'}, {"tp_data", 0x6e16a4, 'x'}, {"tp_s0", 0x6e16a8, 'x'}, {"tp_s1", 0x6e16ac, 'x'},
    {"tp_s2", 0x6e16b0, 'x'}, {"tp_s3", 0x6e16b4, 'x'}, {"tp_s4", 0x6e16b8, 'x'}, {"tp_s5", 0x6e16bc, 'x'}, {"tp_s6", 0x6e16c0, 'x'},
    {"tc_00", 0x6e1600, 'x'}, {"tc_04", 0x6e1604, 'x'}, {"tc_08", 0x6e1608, 'x'}, {"tc_0c", 0x6e160c, 'x'}, {"tc_10", 0x6e1610, 'x'}, {"tc_14", 0x6e1614, 'x'},
    {"tc_18", 0x6e1618, 'x'}, {"tc_1c", 0x6e161c, 'x'}, {"tc_20", 0x6e1620, 'x'}, {"tc_24", 0x6e1624, 'x'}, {"tc_28", 0x6e1628, 'x'}, {"tc_2c", 0x6e162c, 'x'},
    {"tc_30", 0x6e1630, 'x'}, {"tc_34", 0x6e1634, 'x'}, {"tc_38", 0x6e1638, 'x'}, {"tc_3c", 0x6e163c, 'x'}, {"tc_40", 0x6e1640, 'x'}, {"tc_44", 0x6e1644, 'x'},
    {"tc_48", 0x6e1648, 'x'}, {"tc_4c", 0x6e164c, 'x'}, {"tc_50", 0x6e1650, 'x'}, {"tc_54", 0x6e1654, 'x'}, {"tc_58", 0x6e1658, 'x'}, {"tc_5c", 0x6e165c, 'x'},
