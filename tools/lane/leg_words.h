// leg_words.h - the words of the END OF A LEG, appended to stop_gate.c's WORDS table when it is built with -DLEG_GATE (tools/lane/leg_deploy.sh).
// Every address is a static of the original ELF (Ghidra and Binary Ninja agree, 2026-10-27):
//   endmode 0x6d74dc            endMapFunc's switch word (0 next station, 1 retry, 2 continue yes, 3 exit/no, 4 normal completion, 5/6 join)
//   proc / procnx / procrsev    trainMain (0x213a50): procman 0x6f0408 (the running task proc: 1 test, 2 GameTask, 3 MenuTask, 4 EndingTask),
//                               0x6f040c = the proc to start (setNextProc 0x213a10 / startRsevProc 0x213a28), 0x6f0414 = the reserved proc (setRsevProc 0x213a1c)
//   endmanage / staffn / staffend  procEndManage 0x1b7cac / EndingTask 0x1b7e78 statics: endmanage 0x6d2374 (1 staff roll + end score, 2 = the ED movie first),
//                               the frame counter 0x6d2378 (-100 .. 0xd8e + 0x64), IsStaffRollEnd 0x6d2370
//   endscore block 0x6d23b4     initEndScore 0x1b8441 / procEndScore 0x1b8a51 / outEndScore 0x1b89f9: state, scratch, diagram, route
//   endinfo 0x6d237c..0x6d2398  setEndManageInfo 0x1b7c30: diagram, train, route first index, route, schedule, station count, shown count
//   menu block                  MenuTask 0x1ef81c: menuinfo 0x6dca60, 0x6dca64 (fade counter), 0x6dca6c (next proc / sub-menu code), SubProc 0x6dcb64, MENUGID 0x616910
//   menu_topneeds 0x6dcb2c..44  endMapFunc's record for MenuInit (0x1ef710)
//   resultput / rescnt          initGameResult 0x1fc758 / procGameResult 0x1fceb4 state block 0x6e1378 / 0x6e137c
//   station status 0x6ec144..   stationStat+8 (current row), +0xc (first row), +0x10 (end row + 1 or -1), +0x14 (stop number), +0x28 (route-run flag), +0x30
//   gs*                         game_status 0x6d32f8 (+0 game mode), dia_status 0x6d3630 (+4 diagram, +8 chip or -1)
{"endmode", 0x6d74dc, 'i'}, {"proc", 0x6f0408, 'i'}, {"procnx", 0x6f040c, 'i'}, {"procrsev", 0x6f0414, 'i'},
{"endmanage", 0x6d2374, 'i'}, {"staffn", 0x6d2378, 'i'}, {"staffend", 0x6d2370, 'i'},
{"es_state", 0x6d23b4, 'i'}, {"es_b8", 0x6d23b8, 'i'}, {"es_dia", 0x6d23bc, 'i'}, {"es_route", 0x6d23c0, 'i'},
{"ei_train", 0x6d237c, 'i'}, {"ei_dia", 0x6d2380, 'i'}, {"ei_first", 0x6d2384, 'i'}, {"ei_route", 0x6d2388, 'i'}, {"ei_cnt", 0x6d238c, 'i'}, {"ei_shown", 0x6d2398, 'i'},
{"menuinfo", 0x6dca60, 'i'}, {"mi64", 0x6dca64, 'i'}, {"mi6c", 0x6dca6c, 'i'}, {"mi70", 0x6dca70, 'i'}, {"subp", 0x6dcb64, 'i'}, {"mgid", 0x616910, 'x'},
{"tn0", 0x6dcb2c, 'i'}, {"tn1", 0x6dcb30, 'i'}, {"tn2", 0x6dcb34, 'i'}, {"tn3", 0x6dcb38, 'i'}, {"tn4", 0x6dcb3c, 'i'}, {"tn5", 0x6dcb40, 'i'}, {"tn6", 0x6dcb44, 'i'},
{"resultput", 0x6e1378, 'i'}, {"rescnt", 0x6e137c, 'i'}, {"resflag", 0x6e1380, 'i'},
{"st_first", 0x6ec148, 'i'}, {"st_end", 0x6ec14c, 'i'}, {"st_stop", 0x6ec150, 'i'}, {"st_retry", 0x6ec160, 'i'}, {"st_route", 0x6ec164, 'i'}, {"st_30", 0x6ec16c, 'i'},
{"gsmode", 0x6d32f8, 'i'}, {"gstrain", 0x6d3630, 'i'}, {"gsdia", 0x6d3634, 'i'}, {"gschip", 0x6d3638, 'i'}, {"gs650", 0x6d3650, 'i'},
// the chain popup, the G-sensor flag and the reaction widget (2026-11-12, the BAD-stop result capture's popup onset / fade): procChainScore 0x1cd070 state block 0x6d4628 (mode, phase, the cells
// cell[0] / cell[1] = chainscore[2] / [3], pending 0x6d46f0, idx 0x6d46f4, last idx 0x6d46f8, particle mode 0x6d46fc, count 0x6d4700), gameSpAnim 0x6d4ba0 (the HUD fade: the popup alpha is
// table * gameSpAnim / 128), judgeGSensor(int)'s statics (0x1c6c14 literal 0x6d4270: [0] overSpdCtrl_base, [4] sysPass, [8] flg: the smooth-ride bonus 0x26 only while flg == 0),
// the reaction widget block 0x6d4d3c (state 1 hidden / 2 in / 3 shown / 4 out, fade, frame, entry)
{"chmode", 0x6d4628, 'i'}, {"chphase", 0x6d462c, 'i'}, {"chcell0", 0x6d4630, 'i'}, {"chcell1", 0x6d4634, 'i'}, {"chpend", 0x6d46f0, 'i'}, {"chidx", 0x6d46f4, 'i'}, {"chlast", 0x6d46f8, 'i'},
{"chpm", 0x6d46fc, 'i'}, {"chcnt", 0x6d4700, 'i'}, {"gspanim", 0x6d4ba0, 'i'},
{"gsbase", 0x6d4270, 'i'}, {"gssys", 0x6d4274, 'i'}, {"gsflg", 0x6d4278, 'i'},
{"rx_state", 0x6d4d3c, 'i'}, {"rx_fade", 0x6d4d40, 'i'}, {"rx_frame", 0x6d4d44, 'i'}, {"rx_entry", 0x6d4d48, 'i'},
// the controller type and the displayed lever (seq_words.h carries the same): dencon = getIsDencon() 0x6d557c (setNochBrake 0x200630 indexes nochMax / brakeMax / DbrakeMax by it),
// dnoch / dbrake = nochMax.Dnoch / Dbrake 0x6e17b8 / 0x6e17bc (the HUD's lever)
{"dencon", 0x6d557c, 'x'}, {"dnoch", 0x6e17b8, 'i'}, {"dbrake", 0x6e17bc, 'i'},
// the G-sensor reading the HUD gauge shows: getGsensor() 0x1b9610 = the float at 0x6d2444 + 0x18 (the stop capture's 7 px gauge bar at the standstill, hud gauge tex 216x21)
{"gsens", 0x6d245c, 'f'},
