// oki_render.h — the Oki (area object) renderer, trRilRendOki (0x206ff4), byte-exact.
//
// Ported 2026-08-28 from the authoritative dump local/research/dumps/
// disasm_trRilRendOki.md (reconciled against the raw ARM/THUMB disassembly and
// the tests/map_data_test.cpp:1878-1888 record layout). This replaces the stale
// pre-2026-08-28 port, which had an inverted bit15 sentinel, a wrong distance
// gate (the y-axis + a wrong formula), wrong animation bits (18/17 instead of
// 9/11), a single emit path (no EMIT_B), wrong command fields, and a `continue`
// that bypassed the sentinel.
//
// The original walks a chain of 24-byte OKI_TAG records (stride 0x18) and, for
// each drawable record, transforms its position to view space, applies the
// distance/bound culling, computes the animation id, and emits a DALModelAdd
// command (EMIT_A or EMIT_B). The loop processes the current record and then
// stops when the record's modelIndex bit15 is set (the terminating record is
// itself drawable).
//
// The record layout is the existing dgf::OkiTableEntry (assets/map_data.h,
// 24 bytes): flags +0x00, x/y/z +0x04/0x08/0x0c, rotY +0x10, modelIndex +0x14,
// distanceScaleClass +0x16. The original's virtual cursor is r4 = record_base
// + 0x2e, so the fields are mapped via the typed offsets (NOT raw negative
// offsets from r4).
//
// The explicit input seam (OkiRenderState) mirrors TrackRenderState: the Oki
// data tables, the train-origin (baseVector), the base-space view matrix, the
// colors, and the window-group handles. The PENDING seams (the Oki data tables,
// the winGroupPtr, the culling/DB-color helpers) are bindable/default — the
// emitter is not wired until the map passes land their host bindings. The
// DB-color setter is a state callback (not a rend_map.h include) to avoid a
// circular dependency.

#pragma once

#include <cstdint>
#include "assets/map_data.h"     // OkiTableEntry (the 24-byte OKI_TAG record).
#include "graphics/math.h"       // ALVector, ALMatrix, ALMatrix44, ALQuat, sceVu0*.
#include "graphics/model_cmd.h"  // DALModelCommand, DALModelAdd.
 #include "gamelogic/game_loop.h"  // GameState.

namespace dgf {
namespace gfx {  // the renderer namespace (the Oki test/API and rend_map.h resolve symbols from here).

// ── OkiRenderState — the explicit input seam ──
struct OkiRenderState {
    // The Oki data tables (PENDING — not yet mirrored in the clean room).
    const int16_t*     okiModelTable;    // _OkiModelTable (0x6e6ca0+8) — int16 array.
    int                okiModelTableMax;  // _OkiModelTableMax — bounds the idx.
    int                okiModelMax;       // _OkiModelMax — bounds the model.
    const int32_t*     assembleTable;    // _AssembleOkiModelTable (0x6f0528) — int, [model].
    const void* const* datTag;           // _OkiModelDatTag (0x6f057c) — DAT_HEAD*, [model].
    float              baseColor[4];     // _BaseColor (0x6c839c) — RGBA.
    // The distance-gate globals (0x60e23c = the base, 0x60e238 = the scale).
    float              distArg;          // _OkiDistArg (0x60e23c) — the base (fade denominator).
    float              nearConst;        // nearConst/_RendPow (0x60e238) — the scale.
    // The train-origin (baseVector) — the record positions are relative to this.
    float              baseVector[3];
    // The view type (0x6d55dc) — the wingroup selection (bit 12) uses this.
    int                viewType;
    // The base-space world->view matrix (*(_MapHwinDef+0x14)+0x30).
    ALMatrix44         viewMatrix;
    // The window-group handles + the emit target + the map window def.
    uint32_t           hwgpMain;         // HwgpMain (0x6f05a4).
    uint32_t           hwgpHuman;        // HwgpHuman (0x6f059c).
    uint32_t           winGroupPtr;      // **HwgpMain + 0x334 (the emit target).
    uint32_t           mapHwinDef;       // _MapHwinDef (0x6e6ca0+0x1c).
    // The bindable/default helper seams (the helpers are not yet ported).
    // CheckBoundBall4(win0, &rel, viewPos.z, size) -> int (0=cull, 1=in, other=skip box).
    int    (*checkBoundBall4)(uint32_t win0, const float* rel, float vz, float size);
    // PdbCheckBoundBox(_MapHwinDef, m, datHead) -> int (<0=cull).
    int    (*pdbCheckBoundBox)(uint32_t mapHwinDef, const ALMatrix& m, const void* datHead);
    // PdbCheckBoundBox_nz(_MapHwinDef, m, datHead) -> int (<0=cull).
    int    (*pdbCheckBoundBoxNz)(uint32_t mapHwinDef, const ALMatrix& m, const void* datHead);
    // earlyLatelyCheck() -> int (0 = HwgpHuman).
    int    (*earlyLatelyCheck)();
    // WgpGetWin0(wingroup) -> uint32_t (the window-0 handle).
    uint32_t (*wgpGetWin0)(uint32_t wingroup);
    // PdbGetBoundBallSize(datHead) -> float (the bound-ball size).
    float  (*pdbGetBoundBallSize)(const void* datHead);
    // WinSetDBBaseColorF(r, g, b, a) — the DB base-color setter (no-op default).
    void   (*dbColorFn)(float, float, float, float);
    // GetAnimOkiID(idx) -> int (the animation id for the Oki index).
    int    (*getAnimOkiID)(int idx);
    // GetSigAnimNo(arg1) -> int (the signal animation id).
    int    (*getSigAnimNo)(const void* arg1);
    // walkScroll(idx) — walks the scroll-model list (side-effect only; both
    //   outcomes fall through to EMIT_A).
    void   (*walkScroll)(int idx);
    // isFlare(idx) -> bool (true if idx is in the stage-flare-model list).
    bool   (*isFlare)(int idx);
};

// The default helper seams (no cull / no-op — the helpers are not yet ported).
// 2026-10-02: the REAL bound-ball check replacing the always-1 stub.
// The original's CheckBoundBall4 (0x1a9970 family) rejects a record when
// its bound sphere lies outside the display frustum — including the
// NEAR side (a ball whose near extent is behind the camera plane). The
// always-1 stub let near structures draw through the camera: the
// full-frame "buildings in the middle of the tracks" slabs.
// win0 unused (the display-window id; the port's single window).
inline int okiDefaultCheckBoundBall4(uint32_t, const float* rel, float vz,
                                     float size) {
    const float depth = std::fabs(rel[2]);
    // Far side: beyond the display window (the original's 400 m window).
    if (depth > 400.0f + size) return 0;
    // NEAR side: the ball's near extent is behind the camera plane —
    // the whole geometry would draw through the eye.
    if (depth - size < 0.2f) return 0;
    // Lateral: the ball outside the frustum's horizontal/vertical span.
    // tan(30deg) ~= 0.577 for the 60-degree vertical FOV; the aspect
    // ~16:9 gives tanH ~= 1.03. Match the original's generous window.
    const float tanV = 0.577f, tanH = 1.03f;
    const float z = (depth > 0.001f) ? depth : 0.001f;
    if (std::fabs(rel[0]) > tanH * z + size ||
        std::fabs(rel[1]) > tanV * z + size)
        return 0;
    return 1;
}
inline int okiDefaultPdbCheckBoundBox(uint32_t, const ALMatrix&, const void*) { return 0; }
inline int okiDefaultPdbCheckBoundBoxNz(uint32_t, const ALMatrix&, const void*) { return 0; }
inline int okiDefaultEarlyLatelyCheck() { return 0; }
inline uint32_t okiDefaultWgpGetWin0(uint32_t wg) { return wg; }
inline float okiDefaultPdbGetBoundBallSize(const void*) { return 0.0f; }
inline void okiDefaultDbColor(float, float, float, float) {}
inline int okiDefaultGetAnimOkiID(int) { return -1; }
inline int okiDefaultGetSigAnimNo(const void*) { return -1; }
inline void okiDefaultWalkScroll(int) {}
inline bool okiDefaultIsFlare(int) { return false; }

// buildOkiRenderState — the OkiRenderState CONSTRUCTION SITE. Maps the
// reimplementation's game state onto the Oki emitter's inputs. The PENDING
// seams (the Oki data tables, the winGroupPtr, the view matrix, the colors,
// the culling/DB-color helpers) are left null/0/default EXPLICITLY — the Oki
// emitter is not wired until the map passes land their host bindings.
inline OkiRenderState buildOkiRenderState(const GameState& s) {
    OkiRenderState st{};
    st.baseVector[0] = s.baseVector[0];
    st.baseVector[1] = s.baseVector[1];
    st.baseVector[2] = s.baseVector[2];
    st.viewType = s.viewTypeNative;
    // The PENDING data tables (null/0 — not yet mirrored in the clean room).
    st.okiModelTable = nullptr;
    st.okiModelTableMax = 0;
    st.okiModelMax = 0;
    st.assembleTable = nullptr;
    st.datTag = nullptr;
    st.distArg = 0.0f;
    st.nearConst = 0.0f;
    st.hwgpMain = 0;
    st.hwgpHuman = 0;
    st.winGroupPtr = 0;
    st.mapHwinDef = 0;
    // The default helper seams.
    st.checkBoundBall4 = okiDefaultCheckBoundBall4;
    st.pdbCheckBoundBox = okiDefaultPdbCheckBoundBox;
    st.pdbCheckBoundBoxNz = okiDefaultPdbCheckBoundBoxNz;
    st.earlyLatelyCheck = okiDefaultEarlyLatelyCheck;
    st.wgpGetWin0 = okiDefaultWgpGetWin0;
    st.pdbGetBoundBallSize = okiDefaultPdbGetBoundBallSize;
    st.dbColorFn = okiDefaultDbColor;
    st.getAnimOkiID = okiDefaultGetAnimOkiID;
    st.getSigAnimNo = okiDefaultGetSigAnimNo;
    st.walkScroll = okiDefaultWalkScroll;
    st.isFlare = okiDefaultIsFlare;
    return st;
}

// trGetOkiMatrix — the Oki rotation-matrix builder, 0x206fcc (38 bytes, 13
// insns), the standalone helper that trRilRendOki (below) inlines per record.
// VERIFIED against the raw ARM/THUMB disassembly (local/research/disasm_dump.py
// on the ARM ELF): vldr s16,[r0,#0x10] (rotY), bl 0x199254 (sceVu0UnitMatrix),
// then a TAIL-CALL b.w 0x199514 (sceVu0RotMatrixY) with (d=p2, rad=rotY, s=p2).
// No production caller in the ported source (call-trace fidelity only — the
// ported trRilRendOki inlines the equivalent two calls). The original tail-calls
// the void sceVu0RotMatrixY, so its int32 return is undefined; `return 0` is
// faithful.
inline int trGetOkiMatrix(const OkiTableEntry* p1, ALMatrix* p2) {
    sceVu0UnitMatrix(*p2);
    sceVu0RotMatrixY(p1->rotY, *p2, *p2);
    return 0;
}

// trRilRendOki — the Oki (area object) renderer, 0x206ff4, byte-exact.
//
// Walks the OKI_TAG chain (24-byte records) and emits a DALModelAdd command for
// each drawable record. Returns the emitted count.
inline int trRilRendOki(const OkiTableEntry* arg1, float refleSoff,
                        const OkiRenderState& st) {
    (void)refleSoff;  // unused (per the raw decode).
    int emitted = 0;
    const OkiTableEntry* rec = arg1;  // the typed record-base pointer.
    while (true) {
        const uint32_t flags = rec->flags;
        const float x = rec->x;
        const float y = rec->y;
        const float z = rec->z;
        const float rotY = rec->rotY;
        const uint16_t modelIndexRaw = rec->modelIndex;
        const uint16_t distClass = rec->distanceScaleClass & 0x1fff;
        const uint16_t idx = rec->modelCatalogIndex();

        // The record-processing state (kept in scope through the culling,
        // bounds, and emission — the cull paths skip the emit but every field
        // must survive to the post-processing terminator check).
        int model = -1;
        uint32_t wingroup = 0;
        ALVector rel{};
        ALVector viewPos{};
        ALMatrix m{};
        const void* datHead = nullptr;
        bool cull = false;

        // ── cull checks (idx / model bounds) ──
        if (idx == 0x7fff) {
            cull = true;  // the terminator index.
        } else if (idx >= st.okiModelTableMax) {
            cull = true;
        } else {
            model = static_cast<int>(st.okiModelTable[idx]);
            if (model < 0) {
                cull = true;
            } else if (model >= st.okiModelMax) {
                cull = true;
            }
        }

        // ── wingroup selection (bit 12 of flags) ──
        if (!cull) {
            if (static_cast<int32_t>(flags) << 19 >= 0) {  // bit 12 clear
                wingroup = st.hwgpMain;
            } else if (st.viewType == 4) {  // bit 12 set, ViewType == 4
                cull = true;
            } else if (st.earlyLatelyCheck() == 0) {  // bit 12 set, earlyLatelyCheck == 0
                wingroup = st.hwgpHuman;
            } else {  // bit 12 set, earlyLatelyCheck != 0
                cull = true;
            }
        }

        // ── view-space transform ──
        if (!cull) {
            rel.x = x - st.baseVector[0];
            rel.y = y - st.baseVector[1];
            rel.z = z - st.baseVector[2];
            sceVu0ApplyMatrix44(viewPos, st.viewMatrix, rel);

            // ── distance gate (distClass vs 1000) ──
            const float R_base = (distClass <= 1000) ? (st.distArg * 700.0f)
                                                     : (st.distArg * 1000.0f);
            const float R = R_base * st.nearConst;
            const float R2 = R * R;
            const float d2 = viewPos.x * viewPos.x + viewPos.z * viewPos.z;  // NO y.
            if (R2 < d2) {
                cull = true;  // too far.
            } else {
                // Raw (0x207136-0x207162): the denominator base 0x60e23c is
                // RendPow 0.75 at runtime, so R_base * 10 = 5250 at the 700
                // scale. vmovhi clamps s3 to 128, and the cull is s3 <= 0
                // (the old "s3 < 128" cull misread the IT block).
                const float s3 = (R2 - d2) * 128.0f / (R_base * 10.0f);
                if (s3 <= 0.0f) {
                    cull = true;  // fully faded (at or beyond the limit)
                } else {
                    st.dbColorFn(128.0f, 128.0f, 128.0f,
                                 s3 < 128.0f ? s3 : 128.0f);
                }
            }
        }

        // ── rotation matrix + dat head + bound check ──
        if (!cull) {
            sceVu0UnitMatrix(m);
            sceVu0RotMatrixY(rotY, m, m);
            datHead = st.datTag[model];  // the host pointer is 8-byte strided.

            // ── bound check (only when viewPos.z < 100.0) ──
            if (viewPos.z < 100.0f) {
                const float size = st.pdbGetBoundBallSize(datHead);
                if (viewPos.z <= size) {
                    const int r = st.pdbCheckBoundBox(st.mapHwinDef, m, datHead);
                    if (r < 0) {
                        cull = true;
                    }
                } else {  // viewPos.z > size
                    const uint32_t win0 = st.wgpGetWin0(wingroup);
                    const float size2 = st.pdbGetBoundBallSize(datHead);
                    const int r = st.checkBoundBall4(win0, &rel.x, viewPos.z, size2);
                    if (r == 0) {
                        cull = true;
                    } else if (r == 1) {
                        const int r2 = (viewPos.z <= 100.0f)
                                         ? st.pdbCheckBoundBox(st.mapHwinDef, m, datHead)
                                         : st.pdbCheckBoundBoxNz(st.mapHwinDef, m, datHead);
                        if (r2 < 0) {
                            cull = true;
                        }
                    }
                    // else (r != 0 && r != 1): skip the bound box (goto ANIM, no cull).
                }
            }
        }

        // ── ANIM: animation id (bits 9, 11 of flags) ──
        int animId = -1;
        if (!cull) {
            if (static_cast<int32_t>(flags) << 22 < 0) {  // bit 9 set
                animId = st.getSigAnimNo(arg1);  // arg = the record base (r9 = arg1).
            }
            if (static_cast<int32_t>(flags) << 20 < 0) {  // bit 11 set (overrides)
                animId = st.getAnimOkiID(idx);
            }
        }

        // ── emit / scroll selection (bits 13, 14 of flags) ──
        if (!cull) {
            const bool bit13 = (static_cast<int32_t>(flags) << 18) < 0;
            const bool bit14 = (static_cast<int32_t>(flags) << 17) < 0;
            bool doScroll = false;
            bool emitB = false;
            if (bit13) {
                if (bit14) doScroll = true;
                // EMIT_A.
            } else {
                if (bit14) {
                    doScroll = true;
                    // EMIT_A.
                } else if (animId >= 0) {
                    emitB = true;  // EMIT_B.
                }
                // else: EMIT_A.
            }

            // SCROLL_WALK (side-effect only — the emit is EMIT_A either way).
            if (doScroll) {
                st.walkScroll(idx);  // both outcomes -> EMIT_A.
            }

            // ── EMIT_A / EMIT_B ──
            const int32_t base = st.assembleTable[model];
            DALModelCommand cmd{};
            cmd.winGroupPtr = static_cast<int>(st.winGroupPtr);
            cmd.modelDataPtr = emitB ? (base + (animId << 3)) : base;
            if (emitB && (base & ~8) == 0x440140) {
                cmd.modelDataPtr = base;  // override (drop animId<<3).
            }
            cmd.posX = rel.x;
            cmd.posY = rel.y;
            cmd.posZ = rel.z;
            ALQuat q;
            quatAssign(q, m);
            cmd.quatX = q.x; cmd.quatY = q.y; cmd.quatZ = q.z; cmd.quatW = q.w;
            cmd.colorR = st.baseColor[0] * 0.0078125f;
            cmd.colorG = st.baseColor[1] * 0.0078125f;
            cmd.colorB = st.baseColor[2] * 0.0078125f;
            cmd.colorA = st.baseColor[3] * 0.0078125f;
            if (emitB) {
                const int flag48 = static_cast<int>(flags & 0x4000);
                cmd.flag48 = flag48;
                cmd.flag4C = flag48;
                cmd.flag50 = flag48;
                cmd.flag52 = flag48;
            } else {
                cmd.flag48 = 0;
                cmd.flag4C = 0;
                cmd.flag50 = 0;
                cmd.flag52 = 0;
            }
            cmd.flag51 = 1;
            // flare walk: if idx is in the stage-flare-model list: cmd.flag4C = 1.
            if (st.isFlare(idx)) {
                cmd.flag4C = 1;
            }
            // EMIT_A special-case: base == 0x4328f8 && model == 0x12f: NO DALModelAdd.
            if (!emitB && base == 0x4328f8 && model == 0x12f) {
                // goto next (NO DALModelAdd).
            } else {
                DALModelAdd(cmd);
                emitted++;
            }
        }

        // ── post-processing terminator check ──
        if (rec->isTerminator()) {  // bit15 set: stop (the record was drawn).
            return emitted;
        }
        // else: continue to the next record (stride 0x18).
        rec = reinterpret_cast<const OkiTableEntry*>(
            reinterpret_cast<const uint8_t*>(rec) + 0x18);
    }
}

}  // namespace gfx
}  // namespace dgf
