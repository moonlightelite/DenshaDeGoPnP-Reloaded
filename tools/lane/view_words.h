// cam_words.h - the word set of the frame gate for the MOVING-FRAME CAMERA audit (tools/lane/orig_cam_sync.sh, built by tools/lane/cam_deploy.sh).
// Included by stop_gate.c with -DRG_WORDS_H='"cam_words.h"'. With the plan `sync1 1` + `drain 1` + `timeline 1` the gate takes one snapshot per logic frame
// (the entry of ALMaterialImp::BeginProcess 0x2a6d78, after every update step of the frame and before the draw thread is posted), and the swap hook
// pairs the snapshot of logic frame L with the presented picture L: the registers of one row of timeline.csv / stop.cur are the registers of the frame
// on screen. (A SIGSTOP at an arbitrary moment and a read of the live memory is NOT that: the registers of a free-running freeze were 8 .. 10 update
// steps ahead of the picture on the loaded RPi5 - Osaka 32 p400: HUD stop distance 437 m against the register 434.8 m = 2.2 m; with sync1 + drain the live memory is 1 step ahead.)
// Addresses: Ghidra + Binary Ninja of the original ELF (image base 0x8000); the view block 0x6d55a0.. is GameViewProc 0x1dc358's (r4 = 0x6d55a0), the
// CameraVec pair 0x6e17ec / 0x6e17fc is what WinSetViewXYZ gets, tools/lane/orig_physics_probe.sh CAM=1 reads the same registers.
static const Word WORDS[] = {
    {"gc", 0x6d74cc, 'x'}, {"mmm", 0x6d74d4, 'i'}, {"secs", 0x6d360c, 'i'}, {"tcnt", 0x6f03e0, 'i'}, {"notch", 0x6d1a44, 'i'}, {"brake", 0x6d1a3c, 'i'},
    // train: Speed (km/h), _RunMove (m / frame), RunDist, DistStop, _RunRoutePos {route id, dist}, _RunDir
    {"speed", 0x6d2470, 'f'}, {"runmove", 0x6f0450, 'f'}, {"rundist", 0x6f0454, 'f'}, {"diststop", 0x6ec1c4, 'f'},
    {"rrp_id", 0x6f0434, 'i'}, {"rrp_d", 0x6f0438, 'f'}, {"rundir", 0x6f0458, 'i'},
    // _addviewcant statics 0x6d55a0..: ril_point, cant_comprange; trainsway oscillators (amp / out / phase): osc1 (A, x) 0x6d55a8, osc3 (B, y) 0x6d55b4, osc2 (C, y) 0x6d55c0;
    // cnt 0x6d55cc, cycle 0x6d55d0, addviewcant (the wave) 0x6d55d4, comp_addviewcant 0x6d55d8 (the roll rocking), ViewType 0x6d55dc, userViewType 0x6d55e0
    {"ril", 0x6d55a0, 'i'}, {"crange", 0x6d55a4, 'f'},
    {"amp1", 0x6d55a8, 'f'}, {"out1", 0x6d55ac, 'f'}, {"ph1", 0x6d55b0, 'i'},
    {"amp3", 0x6d55b4, 'f'}, {"out3", 0x6d55b8, 'f'}, {"ph3", 0x6d55bc, 'i'},
    {"amp2", 0x6d55c0, 'f'}, {"out2", 0x6d55c4, 'f'}, {"ph2", 0x6d55c8, 'i'},
    {"acnt", 0x6d55cc, 'i'}, {"acyc", 0x6d55d0, 'i'}, {"aval", 0x6d55d4, 'f'}, {"acomp", 0x6d55d8, 'f'}, {"vt", 0x6d55dc, 'i'}, {"uvt", 0x6d55e0, 'i'},
    // _MainViewRot 0x6d5604.. (rx, ry, holds) and _ViewCant 0x6d5614 (radians, the EMA of the route cant)
    {"mrx", 0x6d5604, 'f'}, {"mry", 0x6d5608, 'f'}, {"mrh1", 0x6d560c, 'f'}, {"mrh2", 0x6d5610, 'f'}, {"vcant", 0x6d5614, 'f'},
    // CameraVec1 (look) 0x6e17ec, CameraVec0 (eye) 0x6e17fc: base space (trRilVec2BaseVec), + the _DefaultEyePos offset rotated by the basis
    {"cv1x", 0x6e17ec, 'f'}, {"cv1y", 0x6e17f0, 'f'}, {"cv1z", 0x6e17f4, 'f'}, {"cv1w", 0x6e17f8, 'f'},
    {"cv0x", 0x6e17fc, 'f'}, {"cv0y", 0x6e1800, 'f'}, {"cv0z", 0x6e1804, 'f'}, {"cv0w", 0x6e1808, 'f'},
    {"g1c", 0x6d6174, 'i'},
    // the sky phase (BgRend()::roty 0x6cd6b4) and the other trains (riltrain 0x6d1618, 0x74 bytes per slot; slots 1..3: +0 index, +8 move mode, +0x10 speed, +0x18 pb, +0x1c cum,
    // +0x28 run state, +0x58 route id, +0x5c route dist), so a frame pair can pin the other trains to the PICTURE's frame (tools/lane/riltrain_dump.py reads the live memory, which is ahead)
    {"roty", 0x6cd6b4, 'f'},
    {"t1_idx", 0x6d168c, 'i'}, {"t1_mode", 0x6d1694, 'i'}, {"t1_speed", 0x6d169c, 'f'}, {"t1_pb", 0x6d16a4, 'f'}, {"t1_cum", 0x6d16a8, 'f'}, {"t1_rs", 0x6d16b4, 'i'},
    {"t1_rid", 0x6d16e4, 'i'}, {"t1_rd", 0x6d16e8, 'f'},
    {"t2_idx", 0x6d1700, 'i'}, {"t2_mode", 0x6d1708, 'i'}, {"t2_speed", 0x6d1710, 'f'}, {"t2_pb", 0x6d1718, 'f'}, {"t2_cum", 0x6d171c, 'f'}, {"t2_rs", 0x6d1728, 'i'},
    {"t2_rid", 0x6d1758, 'i'}, {"t2_rd", 0x6d175c, 'f'},
    // ---- view audit (tools/lane/orig_view_sync.sh, view_deploy.sh): the exterior / special-view state of GameViewProc 0x1dc358 -> GameViewUpdate 0x1ddaa4 / setCameraLib 0x1de1c4 ----
    // BaseVector 0x6e6cac (trRilSetBaseVector 0x205c54: ALVector, 16 bytes: the DrawBind translation = the exterior camera's anchor A, the cab's P0), _CameraVec 0x6d55e4 (CameraVec0 = eye
    // in base space, +0x10 = look in base space: what WinSetView 0x196644 gets), _CameraRoll 0x6d5804, _CameraScale 0x6d5800, _CameraRunRoutepos 0x6d57b0 (ViewComSet 0x1dd0f0: route A /
    // dist A at +0 / +4, route B / dist B at +0x18 / +0x1c), _CameraOfs 0x6d57e0 (ofsA xyz at +0..+8, ofsB xyz at +0x10..+0x18), ViewMacroID 0x6d5810, AreaPos 0x6d5778, ViewMacroMul 0x6d5780,
    // _ViewRailTagID 0x6d56f0, _MainRailTagID 0x6f045c
    {"bv_x", 0x6e6cac, 'f'}, {"bv_y", 0x6e6cb0, 'f'}, {"bv_z", 0x6e6cb4, 'f'}, {"bv_w", 0x6e6cb8, 'f'},
    {"cv_ex", 0x6d55e4, 'f'}, {"cv_ey", 0x6d55e8, 'f'}, {"cv_ez", 0x6d55ec, 'f'}, {"cv_ew", 0x6d55f0, 'f'},
    {"cv_lx", 0x6d55f4, 'f'}, {"cv_ly", 0x6d55f8, 'f'}, {"cv_lz", 0x6d55fc, 'f'}, {"cv_lw", 0x6d5600, 'f'},
    {"c_roll", 0x6d5804, 'f'}, {"c_scale", 0x6d5800, 'f'},
    {"crp_ra", 0x6d57b0, 'i'}, {"crp_da", 0x6d57b4, 'f'}, {"crp_rb", 0x6d57c8, 'i'}, {"crp_db", 0x6d57cc, 'f'},
    {"co_ax", 0x6d57e0, 'f'}, {"co_ay", 0x6d57e4, 'f'}, {"co_az", 0x6d57e8, 'f'},
    {"co_bx", 0x6d57f0, 'f'}, {"co_by", 0x6d57f4, 'f'}, {"co_bz", 0x6d57f8, 'f'},
    {"vmid", 0x6d5810, 'i'}, {"areapos", 0x6d5778, 'f'}, {"vmmul", 0x6d5780, 'f'},
    {"vrtag", 0x6d56f0, 'i'}, {"mrtag", 0x6f045c, 'i'},
};
