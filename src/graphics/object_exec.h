// src/graphics/object_exec.h — the byte-exact port of DALObjectExecCommand
// (0x19a454), the deferred object-command CONSUMER (L4 large consumer).
//
// The L4 producers (train_rendobj.h: __rendobj) append 112-byte
// DALObjectCommand entries (object_cmd.h) to the process-global
// ObjectCommandList. This consumer runs on the draw thread: it walks the whole
// list, drives each command through the retained-mode scene graph
// (ALAssemble / ALNode / ALModel / ALMaterialExec -> GLES2), then CLEARS the list.
//
// Source of truth: Ghidra program `dgf` — DALObjectExecCommand @ 0x19a454
// (944 Thumb instructions, body to 0x19adcf). Raw disassembly (GROUND TRUTH):
// local/research/dumps/disasm_DALObjectExecCommand.txt. Every vtable slot and
// field offset below was verified against that disassembly (the byte offset is
// the `ldr [vtable, #0xXX]` immediate; the slot passed to VFuncO is 0xXX/4).
//
// ── UNBOUND in the host (not a live renderer) ───────────────────────────────
// The body above is byte-exact, but it is NOT wired into the live render:
//  * The scene-graph seams it calls (seamDestroy / seamSetScale / nodeimplOf /
//    resolveCmdSlot / ...) are declared "defined in object_seams.h"; NO host
//    object_seams.h exists — only the byte-exact test
//    (tests/gfx_object_exec_test.cpp) supplies recording-fixture vtables and
//    objects. main.cpp does not include this header.
//  * The live SDL path is the deferred draw-packet pipeline
//    (glRenderer.writeScenePackets() / writeHudPackets() -> DrawPacketWriter ->
//    RenderThread -> GL); it never consumes ObjectCommandList.
// Bridging this consumer to the live render requires (a) real host seam
// implementations and (b) an adapter from the NodeImpl/vtable scene graph to
// DrawPacketWriter / GLRenderer, verified by an end-to-end integration test.
// Until that boundary exists, do NOT inject DALObjectExecCommand() into the
// game loop as a presumed renderer bridge.
//
// ── Porting conventions (matching scene.h / train_seams.h) ──────────────────
//  * The original is a 32-bit ARM binary. The layout structs below are
//    re-implemented 64-bit; the 32-bit field offsets are kept in comments so
//    the mapping is auditable. What is preserved byte-exactly is the BEHAVIOUR
//    (control flow + the exact sequence of operations and their arguments).
//    The host / test build the objects with these 64-bit structs, so the port
//    accesses fields via struct MEMBERS (never raw 32-bit offsets).
//  * VTABLE calls go through VFuncO (slot = byteOff/4). The host binds real
//    objects; the byte-exact test binds recording-fixture vtables.
//  * STATIC functions and process-global data are SEAMS: declared here, defined
//    in object_seams.h (host) or by the byte-exact test.
//  * cmd.subObjPtr is a 32-bit TOKEN, not a host pointer. resolveCmdSlot maps
//    it to a host `void**` SLOT holding the node handle N (a host pointer).
//    nodeimpl = N->nodeimpl (N+4 in 32-bit).
//
// ── Vtable slot tables (verified) ───────────────────────────────────────────
//  NodeImpl: 0x40/4=16 Attach(u32)  0x114/4=69 GetModelCount  0x11c/4=71
//    GetFirstModel(u32)  0x128/4=74 GetModel(i32)  0x140/4=80 ShowHide(i32)
//    0x194/4=101 SetDrawPrio(i32*)  0x1ac/4=107 SetBaseColor(f*)  0x1bc/4=111
//    SetObjFlag0(i32)  0x1c0/4=112 SetUseScale(u8)  0x1d8/4=118
//    InvalidateMaterial  0x1e8/4=122 SetUVOffset(f*,i32)  0x1ec/4=123 GetUVOffset
//  ALMaterialExec: 0x0c/4=3 Begin  0x10/4=4 End  0x48/4=18 SetTexMode  0x4c/4=19
//    SetBlend  0x68/4=26 SetModeIndex
//  MeshList (sub+0x70): 0x88/4=34 UpdateLight   (+0x10 u16 flag, +0x2c inner)
//  MeshInner (list+0x2c): 0x3c/4=15 GetMeshCount
//  ALModel: 0x2c/4=11 GetMaterialTag   Loadable: 0x00/4=0 Load
//  VecObj (vecObj, nodeimpl+0x54): 0x10/4=4 Invalidate  0x3c/4=15 GetScale
//
// ── Mesh hierarchy (verified at 0x19a78c/0x19a792/0x19a798) ─────────────────
//  sub = model->sub (model+4); list = sub->meshList (sub+0x70);
//  inner = list->inner (list+0x2c). GetMeshMaterial(sub, i) and GetMeshCount
//  dispatch on inner; the ATTR pass clears list->flag16 (+0x10) and TEXPASS-B
//  calls list->UpdateLight().
//
// ── The MatState object (NodeImpl+0x70) ─────────────────────────────────────
//  u16 flag @+0x10 (bit 6 cleared by the INSERT ATTR pass, j==0) AND a pointer
//  S @+0x14 (the state word, used by the SHOW/COLOR paths). Same object, two
//  fields.
//
// ── Latent-NULL note ─────────────────────────────────────────────────────────
//  * When GetMaterialTag(model) != sentinel the original nulls `model` and then
//    dereferences it (a crash). In practice the tag is always the sentinel, so
//    the branch is dead; the port no-ops it (skip the meshes) to preserve the
//    observable control flow without crashing.

#pragma once

#include <cstdint>
#include <cstddef>
#include "object_cmd.h"

namespace dgf {
namespace gfx {

// ── Vtable dispatch helper (identical to scene.h's) ─────────────────────────
template <typename Fn>
static inline Fn VFuncO(const void* vtbl, size_t slotIndex) {
    auto slot = static_cast<const void* const*>(vtbl) + slotIndex;
    return reinterpret_cast<Fn>(const_cast<void*>(*slot));
}

static constexpr uint32_t kSentinelTag = 0x2020444du;  // *(0x46ef10)

// ── Object-layout structs (32-bit offsets in comments; logical 64-bit view) ──
struct NodeImpl;  // forward decl (NodeHandle::nodeimpl)

struct NodeHandle {
    NodeImpl* nodeimpl;   // @0x04
};
struct Loadable {
    const void* vtable;   // @0x00
    void*       content;  // @0x08 — node handle (INSERT) / model (GetModel)
};
struct ALModel {
    const void* vtable;   // @0x00
    void*       sub;      // @0x04 — mesh-list owner (ALModelImp)
};
struct ALModelImp {
    void* meshList;       // @0x70
};
// The mesh list (sub+0x70): u16 flag @0x10, inner @0x2c, UpdateLight vtable[34].
struct MeshList {
    const void* vtable;   // @0x00 — UpdateLight at slot 34
    uint16_t    flag16;   // @0x10 — bit 6 (0x40) cleared by ATTR pass
    void*       inner;    // @0x2c — null => no meshes
};
// The mesh inner (list+0x2c): GetMeshCount vtable[15].
struct MeshInner {
    const void* vtable;   // @0x00 — GetMeshCount at slot 15
};
struct VecObj {
    const void* vtable;   // @0x00
    float       data[3];  // @0x0c — the 3-float position/scale
    VecObj*   linked;   // @0x24 — 2nd vecObj
    uint8_t     flags;    // @0x30
};
struct MatState {
    uint16_t  flag16;     // @0x10
    void*     S;          // @0x14 — state word
};
struct MatStateS {
    int32_t    w;                 // @0x0c — bit15 gates DRAWPRIO; >>28 = flag50
    uint8_t    flags;             // @0x1c — bit 4 (0x10): customColor gate
    const float* customColor;     // @0x20 — colour ref (+0x10) when bit4 set
};
struct NodeImpl {
    const void* vtable;   // @0x00
    uint32_t    id;       // @0x0c
    void*       ctx;      // @0x38 — updater ctx (+0x824 = destroy gate)
    VecObj*   vec;      // @0x54 — vecObj (position/scale)
    MatState*   matState; // @0x70
};
struct ALMaterialExec {
    const void* vtable;   // @0x00
    uint32_t    modeWord; // @0x0c — FLAG-SYNC rewrites its top nibble
};
struct UpdaterCtx {
    uint32_t quiescent;   // @0x824 — 0 => Destroy is allowed
};

// ── Global data (bindable; the host / test sets these) ──────────────────────
inline uint32_t g_sentinelTag      = kSentinelTag;
inline float    g_lightColor[4]    = {1, 1, 1, 1};
inline uint8_t  g_convTextureUse16 = 0;
inline float    g_one[3]           = {1, 1, 1};
inline float    g_white[4]         = {1, 1, 1, 1};
inline int32_t  g_gameStatus0x354  = 0;

// ── Seams (declared here; defined in object_seams.h or the byte-exact test) ──
inline void**        resolveCmdSlot(uint32_t token);
inline Loadable*     seamAssembleTry(int a, uint32_t objectId, int b);      // 0x2a9414
inline ALMaterialExec*   seamGetMeshMaterial(const void* sub, int i);           // 0x32d2cc
inline void*         seamGetTexture(ALMaterialExec** mat, int idx);             // 0x2a6650
inline int           seamIsUseAlpha(const void* tex);                       // 0x29a5b4
inline void          seamSetScale(NodeImpl* n, const float* scale);         // 0x252cd0
inline void          seamSetScaleF(NodeImpl* n, float s);                   // 0x252ae8
inline void          seamSetQuat(NodeImpl* n, const float* quat);           // 0x2554bc
inline void          seamVecAssign(float* dst, const float* src);           // 0x281c3c
inline int           seamVecIsEquals(const void* a, const void* b);         // 0x281c88
inline void          seamGetBaseDrawPrio(NodeImpl* n, int32_t* out);        // 0x256cc8
inline void          seamSetScreen(const void* N, void* screen);            // 0x251ee4
inline void          seamDestroy(NodeImpl* n);                              // 0x24a374
inline void          seamMatSetUVOffset(ALMaterialExec* mat, const float* uv, int idx);  // 0x2a6de4

// ── Field access helpers (struct-member access) ─────────────────────────────
inline NodeImpl* nodeimplOf(void** slot) {
    return static_cast<NodeHandle*>(*slot)->nodeimpl;
}
struct MeshWalk {
    const void* sub;     // model+4 — passed to GetMeshMaterial
    MeshList*   list;    // sub+0x70 — flag16, UpdateLight, empty check
    MeshInner*  inner;   // list+0x2c — GetMeshCount
    bool        empty;
};
inline MeshWalk meshWalk(const void* model) {
    const auto* am = static_cast<const ALModel*>(model);
    auto* imp      = static_cast<ALModelImp*>(am->sub);          // sub = model+4
    MeshList* list = static_cast<MeshList*>(imp->meshList);      // sub+0x70
    MeshInner* inner = static_cast<MeshInner*>(list->inner);     // list+0x2c
    return {am->sub, list, inner, inner == nullptr};
}
inline void* loadContent(Loadable* h) {
    if (h->content == nullptr)
        VFuncO<void (*)(Loadable*)>(h->vtable, 0)(h);
    return h->content;
}
inline uint32_t modelTag(const void* model) {
    const auto* am = static_cast<const ALModel*>(model);
    return VFuncO<uint32_t (*)(ALModel*)>(am->vtable, 0x2c / 4)(
        const_cast<ALModel*>(am));
}

// ── DALObjectExecCommand (0x19a454) — the byte-exact port ───────────────────
// Sections are in the ORIGINAL's address order. All per-iteration locals are
// declared at the top of the for-body so the flat goto/label structure is
// valid C++ (no jump-over-initialization).
inline void DALObjectExecCommand() {
    auto& list = objectCommandList();
    const size_t count = list.size();
    if (count == 0) { list.clear(); return; }
    const float kUvScale   = 1.0f / 32.0f;   // d8 (verified @0x19a730)
    const float kPrioScale = 4096.0f;        // s18 (verified @0x19a734)

    for (size_t i = 0; i < count; ++i) {
        const DALObjectCommand& cmd = list[i];
        void** slot = nullptr;
        NodeImpl* ni = nullptr;
        Loadable* H = nullptr;
        const void* model = nullptr;
        int32_t mc = 0, j = 0, mi = 0;
        float uv[2] = {0, 0};
        float color[4] = {0, 0, 0, 0};
        MatStateS* S = nullptr;
        VecObj* vec = nullptr;
        float* cur = nullptr;
        int32_t base = 0;
        const float* ref = nullptr;
        bool changed = false;
        ALMaterialExec* mat = nullptr;
        ALMaterialExec* matB = nullptr;
        void* tex = nullptr;
        int alpha = 0;
        MeshWalk w;

        // ── LOOP_HEAD / REMOVE (0x19a4b4-0x19a4d6) ─────────────────────────
        if (cmd.active != 0) {
            slot = resolveCmdSlot(cmd.subObjPtr);
            ni = nodeimplOf(slot);
            if (static_cast<UpdaterCtx*>(ni->ctx)->quiescent == 0)
                seamDestroy(ni);                 // 0x19a7f8
            *slot = nullptr;                     // 0x19a4d2
            continue;                            // loop tail (0x19a4d8)
        }

        // ── PROCESS (0x19a50e-0x19a53c) ────────────────────────────────────
        PROCESS:
        if (cmd.objectId == 0) goto COMMON;      // 0x19a512
        slot = resolveCmdSlot(cmd.subObjPtr);
        if (*slot == nullptr) goto INSERT;       // 0x19a51a
        ni = nodeimplOf(slot);
        if (ni->id == cmd.objectId) goto COMMON_GATE;  // 0x19a524
        // id mismatch (0x19a526-0x19a53c):
        if (static_cast<UpdaterCtx*>(ni->ctx)->quiescent == 0)
            goto DESTROY_RECHECK;                // 0x19a52e
        *slot = nullptr;                         // 0x19a534
        if (*slot == nullptr) goto INSERT;       // 0x19a53c
        // 0x19a540: active re-check (always 0 here) -> COMMON_GATE
        goto COMMON_GATE;

        // ── COMMON_GATE (0x19a54a-0x19a552) ────────────────────────────────
        COMMON_GATE:
        if (cmd.objectId == 0) goto COMMON;      // 0x19a54a
        if (cmd.texFlag == 0) continue;          // 0x19a552 -> loop tail
        // fall through to COMMON

        // ── COMMON (0x19a554-0x19a55c) ─────────────────────────────────────
        COMMON:
        if (cmd.visible == 0) goto HIDE;         // 0x19a55c

        // ── SHOW (0x19a560-0x19a5da) ───────────────────────────────────────
        slot = resolveCmdSlot(cmd.subObjPtr);
        ni = nodeimplOf(slot);
        VFuncO<void (*)(NodeImpl*, int32_t)>(ni->vtable, 0x140 / 4)(ni, 1);  // ShowHide(1)
        if (cmd.flag58 != 0) {
            seamSetScale(ni, &cmd.scaleX);       // 0x19a57e
        } else {
            // SCALE_FROM_CMD (0x19a804-0x19a826):
            vec = ni->vec;
            cur = VFuncO<float* (*)(VecObj*)>(vec->vtable, 0x3c / 4)(vec);
            if (seamVecIsEquals(cur, g_one) == 0)
                seamSetScaleF(ni, 1.0f);         // scale != 1.0 -> SetScale(1.0)
        }
        // 0x19a582: Assign(pos) + flags + quat:
        vec = ni->vec;
        seamVecAssign(&vec->data[0], &cmd.posX); // 0x19a58c
        if ((vec->flags & 1) == 0)
            VFuncO<void (*)(VecObj*)>(vec->vtable, 0x10 / 4)(vec);  // Invalidate
        vec->flags = static_cast<uint8_t>(vec->flags | 0x21);         // 0x19a5ae
        if (vec->linked)
            vec->linked->flags = static_cast<uint8_t>(
                (vec->linked->flags & ~0x40) | 0x40);                 // 0x19a5c2
        seamSetQuat(ni, &cmd.quatX);             // 0x19a5c8
        S = static_cast<MatStateS*>(ni->matState->S);
        if (S->w & 0x8000) goto DRAWPRIO;        // 0x19a5da (bit15 of w)
        // ── USESCALE (0x19a5de-0x19a614) ──────────────────────────────────
        USESCALE:
        VFuncO<void (*)(NodeImpl*, uint8_t)>(ni->vtable, 0x1c0 / 4)(
            ni, cmd.useScale);                   // 0x19a5e8
        if (static_cast<int32_t>(cmd.flag50) != (S->w >> 28)) {        // 0x19a5f4
            VFuncO<void (*)(NodeImpl*)>(ni->vtable, 0x1d8 / 4)(ni);   // InvalidateMaterial
            mc = VFuncO<int32_t (*)(NodeImpl*)>(ni->vtable, 0x114 / 4)(ni);
            if (mc > 1) goto FLAGSYNC;           // 0x19a614
        }
        goto COLOR;

        // ── FLAGSYNC (0x19a616-0x19a64e, j = count-1 .. 0) ─────────────────
        FLAGSYNC:
        j = mc - 1;
        for (; j > 0; --j) {                     // 0x19a644 (stop at j==0, skip model 0)
            H = VFuncO<Loadable* (*)(NodeImpl*, int32_t)>(
                ni->vtable, 0x128 / 4)(ni, j);
            loadContent(H);
            model = H->content;
            if (modelTag(model) != g_sentinelTag) continue;  // 0x19a640 (skip)
            H = VFuncO<Loadable* (*)(NodeImpl*, int32_t)>(
                ni->vtable, 0x128 / 4)(ni, j);
            loadContent(H);
            model = H->content;
            if (modelTag(model) != kSentinelTag) continue;   // 0x19a84e (skip)
            w = meshWalk(model);
            if (w.empty) continue;                        // 0x19a85c
            for (mi = 0;; ++mi) {
                int32_t n = VFuncO<int32_t (*)(MeshInner*)>(
                    w.inner->vtable, 0x3c / 4)(w.inner);  // inner->GetMeshCount
                if (mi >= n) break;                       // 0x19a868
                mat = seamGetMeshMaterial(w.sub, mi);
                VFuncO<void (*)(ALMaterialExec*)>(mat->vtable, 0x0c / 4)(mat);   // Begin
                uint32_t word = mat->modeWord & ~0xf0000000u;  // 0x19a88a
                word |= static_cast<uint32_t>(cmd.flag50) << 28;  // 0x19a88e
                mat->modeWord = word;                          // 0x19a894
                VFuncO<void (*)(ALMaterialExec*)>(mat->vtable, 0x10 / 4)(mat);   // End
            }
        }
        goto COLOR;

        // ── COLOR (0x19a64e-0x19a6ce) ───────────────────────────────────────
        COLOR:
        color[0] = cmd.color0; color[1] = cmd.color1;
        color[2] = cmd.color2; color[3] = cmd.color3;
        if (g_convTextureUse16 != 0) {            // 0x19a66a
            if (g_gameStatus0x354 != 3) {         // 0x19a8e6
                for (int k = 0; k < 4; ++k)       // LIGHT (0x19a8ee-0x19a90e)
                    color[k] *= g_lightColor[k];
            }
        }
        COLOR_CMP:
        ref = (S->flags & 0x10) ? (S->customColor + 0x10 / 4) : g_white;  // 0x19a672
        changed = (ref[0] != color[0]) || (ref[1] != color[1]) ||
                  (ref[2] != color[2]) || (ref[3] != color[3]);
        if (changed) goto SETBASE;                // 0x19a7e0
        goto UV;                                  // 0x19a6ce -> 0x19a6d2

        // ── UV (0x19a6d2-0x19a722) ──────────────────────────────────────────
        UV:
        uv[0] = cmd.uvOffsetX * kUvScale;         // 0x19a6dc (uv /= 32)
        uv[1] = cmd.uvOffsetY * kUvScale;
        cur = VFuncO<float* (*)(NodeImpl*)>(ni->vtable, 0x1ec / 4)(ni);  // GetUVOffset
        if (cur[0] != uv[0]) goto UV_SET;         // 0x19a700 (uvx changed)
        goto UVY;                                 // uvx equal -> uvy check
        UV_SET:
        VFuncO<void (*)(NodeImpl*, const float*, int32_t)>(
            ni->vtable, 0x1e8 / 4)(ni, uv, 0);    // SetUVOffset (0x19a70e)
        mc = VFuncO<int32_t (*)(NodeImpl*)>(ni->vtable, 0x114 / 4)(ni);
        if (mc > 1) goto UVMESH;                  // 0x19a722
        continue;                                 // loop tail
        // ── UVY (0x19a914-0x19a938) ───────────────────────────────────────
        UVY:
        cur = VFuncO<float* (*)(NodeImpl*)>(ni->vtable, 0x1ec / 4)(ni);
        if (cur[1] != uv[1]) {                    // 0x19a930 (uvy changed)
            VFuncO<void (*)(NodeImpl*, const float*, int32_t)>(
                ni->vtable, 0x1e8 / 4)(ni, uv, 0);  // SetUVOffset (0x19a938)
            mc = VFuncO<int32_t (*)(NodeImpl*)>(ni->vtable, 0x114 / 4)(ni);
            if (mc > 1) goto UVMESH;
        }
        continue;                                 // loop tail

        // ── UVMESH (0x19a726-0x19a7d0, j = count-1 .. 0) ──────────────────
        UVMESH:
        j = mc - 1;
        for (; j > 0; --j) {                      // 0x19a73c (stop at j==0, skip model 0)
            H = VFuncO<Loadable* (*)(NodeImpl*, int32_t)>(
                ni->vtable, 0x128 / 4)(ni, j);
            loadContent(H);
            model = H->content;
            if (modelTag(model) != g_sentinelTag) continue;  // 0x19a764 (skip)
            H = VFuncO<Loadable* (*)(NodeImpl*, int32_t)>(
                ni->vtable, 0x128 / 4)(ni, j);
            loadContent(H);
            model = H->content;
            if (modelTag(model) != kSentinelTag) continue;   // 0x19a78a (skip)
            w = meshWalk(model);
            if (w.empty) continue;                        // 0x19a796
            for (mi = 0;; ++mi) {
                int32_t n = VFuncO<int32_t (*)(MeshInner*)>(
                    w.inner->vtable, 0x3c / 4)(w.inner);  // inner->GetMeshCount
                if (mi >= n) break;                       // 0x19a7a0
                mat = seamGetMeshMaterial(w.sub, mi);
                VFuncO<void (*)(ALMaterialExec*)>(mat->vtable, 0x0c / 4)(mat);   // Begin
                seamMatSetUVOffset(mat, uv, 0);           // 0x19a7b8
                VFuncO<void (*)(ALMaterialExec*)>(mat->vtable, 0x10 / 4)(mat);   // End
            }
        }
        continue;                                 // loop tail

        // ── HIDE (0x19a7d2-0x19a7de) ───────────────────────────────────────
        HIDE:
        slot = resolveCmdSlot(cmd.subObjPtr);
        ni = nodeimplOf(slot);
        VFuncO<void (*)(NodeImpl*, int32_t)>(ni->vtable, 0x140 / 4)(ni, 0);  // ShowHide(0)
        continue;                                 // loop tail (0x19a7de)

        // ── SETBASE (0x19a7e0-0x19a7f6) ────────────────────────────────────
        SETBASE:
        VFuncO<void (*)(NodeImpl*, const float*)>(ni->vtable, 0x1ac / 4)(
            ni, color);                           // SetBaseColor (0x19a7e8)
        if (cmd.texFlag != 0) goto TEXPASS_A;     // 0x19a7f0
        goto UV;                                  // 0x19a7f4 -> 0x19a6d2

        // ── DRAWPRIO (0x19a8a6-0x19a8dc) ───────────────────────────────────
        DRAWPRIO:
        base = 0;
        seamGetBaseDrawPrio(ni, &base);           // 0x19a8c0
        {
            int32_t prio = base + static_cast<int32_t>(cmd.drawPrio * kPrioScale);
            VFuncO<void (*)(NodeImpl*, int32_t*)>(ni->vtable, 0x194 / 4)(ni, &prio);  // SetDrawPrio(nodeimpl, &prio)
        }
        seamSetScreen(*slot, reinterpret_cast<void*>(cmd.screenPtr));  // 0x19a8d6
        goto USESCALE;                            // 0x19a8dc -> 0x19a5de

        // ── TEXPASS_A (0x19a942-0x19aa5a, after SetBaseColor) ─────────────
        TEXPASS_A:
        H = VFuncO<Loadable* (*)(NodeImpl*, uint32_t)>(
            ni->vtable, 0x11c / 4)(ni, g_sentinelTag);   // GetFirstModel
        if (H == nullptr) goto UV;                // 0x19a958 (latent) -> UV
        loadContent(H);
        model = H->content;
        if (modelTag(model) != kSentinelTag) goto UV;  // latent -> UV
        w = meshWalk(model);
        if (w.empty) goto UV;                     // 0x19a970 (latent) -> UV
        for (mi = 0;; ++mi) {
            int32_t n = VFuncO<int32_t (*)(MeshInner*)>(
                w.inner->vtable, 0x3c / 4)(w.inner);    // inner->GetMeshCount
            if (mi >= n) break;                              // -> UV
            mat = seamGetMeshMaterial(w.sub, mi);
            VFuncO<void (*)(ALMaterialExec*)>(mat->vtable, 0x0c / 4)(mat);   // Begin (matA)
            tex = seamGetTexture(&mat, 0);
            if (tex == nullptr) goto SETTEXMODE0;
            matB = seamGetMeshMaterial(w.sub, mi);
            VFuncO<void (*)(ALMaterialExec*)>(matB->vtable, 0x0c / 4)(matB);   // Begin (matB)
            tex = seamGetTexture(&matB, 0);
            alpha = seamIsUseAlpha(reinterpret_cast<const uint8_t*>(tex) + 4);  // tex+4 (texture impl)
            if (alpha != 0) {
                if (cmd.color3 != 1.0f) goto ENDBOTH;  // 0x19a998
                VFuncO<void (*)(ALMaterialExec*)>(matB->vtable, 0x10 / 4)(matB);  // End
                VFuncO<void (*)(ALMaterialExec*)>(mat->vtable, 0x10 / 4)(mat);    // End
                if (cmd.flag50 != 0) goto SETTEXMODE0;  // 0x19a9b2
                {
                    ALMaterialExec* m1 = seamGetMeshMaterial(w.sub, mi);
                    VFuncO<void (*)(ALMaterialExec*)>(m1->vtable, 0x0c / 4)(m1);
                    VFuncO<void (*)(ALMaterialExec*, int32_t)>(m1->vtable, 0x48 / 4)(m1, 1);  // SetTexMode(1)
                    VFuncO<void (*)(ALMaterialExec*)>(m1->vtable, 0x10 / 4)(m1);
                    ALMaterialExec* m2 = seamGetMeshMaterial(w.sub, mi);
                    VFuncO<void (*)(ALMaterialExec*)>(m2->vtable, 0x0c / 4)(m2);
                    VFuncO<void (*)(ALMaterialExec*, int32_t)>(m2->vtable, 0x4c / 4)(m2, 0xaf);  // SetBlend
                    VFuncO<void (*)(ALMaterialExec*)>(m2->vtable, 0x10 / 4)(m2);
                }
            } else {
                ENDBOTH:
                VFuncO<void (*)(ALMaterialExec*)>(matB->vtable, 0x10 / 4)(matB);  // End
                VFuncO<void (*)(ALMaterialExec*)>(mat->vtable, 0x10 / 4)(mat);    // End
            }
            SETTEXMODE0:
            {
                ALMaterialExec* m0 = seamGetMeshMaterial(w.sub, mi);
                VFuncO<void (*)(ALMaterialExec*)>(m0->vtable, 0x0c / 4)(m0);
                VFuncO<void (*)(ALMaterialExec*, int32_t)>(m0->vtable, 0x48 / 4)(m0, 0);  // SetTexMode(0)
                VFuncO<void (*)(ALMaterialExec*)>(m0->vtable, 0x10 / 4)(m0);
            }
        }
        goto UV;                                  // 0x19a7f4 -> full UV path

        // ── INSERT (0x19aaac-0x19aae8) ─────────────────────────────────────
        INSERT:
        H = seamAssembleTry(0, cmd.objectId, 0);  // 0x19aab0
        loadContent(H);                           // H->Load() if N==0
        slot = resolveCmdSlot(cmd.subObjPtr);
        *slot = H->content;                       // 0x19aabe *slot = N
        ni = nodeimplOf(slot);
        VFuncO<void (*)(NodeImpl*, uint32_t)>(ni->vtable, 0x40 / 4)(
            ni, cmd.objectId);                    // Attach (0x19aacc)
        if (static_cast<uint32_t>(cmd.objectId - 0x530030u) <= 0x70u)
            VFuncO<void (*)(NodeImpl*, int32_t)>(ni->vtable, 0x1bc / 4)(
                ni, 0);                           // SetObjFlag0(0) (0x19ad5c)
        if (cmd.screenPtr != 0)
            seamSetScreen(*slot, reinterpret_cast<void*>(cmd.screenPtr));  // 0x19aae4
        if (cmd.texFlag != 0) goto ATTR;          // 0x19aaee
        if (cmd.modeIndex == 3) goto COMMON_GATE; // 0x19aaf4
        goto MODE;                                // 0x19aaf8

        // ── ATTR (0x19aba2-0x19abe8): clear bit6 of list/flag16 per model ──
        ATTR:
        mc = VFuncO<int32_t (*)(NodeImpl*)>(ni->vtable, 0x114 / 4)(ni);
        for (j = 0; j < mc; ++j) {                // 0x19abc4
            if (j == 0) {
                ni->matState->flag16 =
                    static_cast<uint16_t>(ni->matState->flag16 & ~0x40u);
            } else {
                H = VFuncO<Loadable* (*)(NodeImpl*, int32_t)>(
                    ni->vtable, 0x128 / 4)(ni, j);
                loadContent(H);
                model = H->content;
                w = meshWalk(model);
                w.list->flag16 = static_cast<uint16_t>(w.list->flag16 & ~0x40u);
            }
        }
        // 0x19abea: GetFirstModel + tag check -> TEXPASS_B
        H = VFuncO<Loadable* (*)(NodeImpl*, uint32_t)>(
            ni->vtable, 0x11c / 4)(ni, g_sentinelTag);   // GetFirstModel
        if (H == nullptr) goto TEXPASS_B;         // 0x19ac00 (latent)
        loadContent(H);
        model = H->content;
        if (modelTag(model) != kSentinelTag) goto TEXPASS_B;  // latent
        goto TEXPASS_B;                           // 0x19ad9e (sentinel)

        // ── MODE (0x19aaf8-0x19ab74) ───────────────────────────────────────
        MODE:
        H = VFuncO<Loadable* (*)(NodeImpl*, uint32_t)>(
            ni->vtable, 0x11c / 4)(ni, g_sentinelTag);   // GetFirstModel
        if (H == nullptr) goto TAIL;              // 0x19ab0e (latent)
        loadContent(H);
        model = H->content;
        if (modelTag(model) == kSentinelTag) {    // 0x19ab26 -> MODE inner
            w = meshWalk(model);
            if (!w.empty) {                       // 0x19ab36
                for (mi = 0;; ++mi) {
                    int32_t n = VFuncO<int32_t (*)(MeshInner*)>(
                        w.inner->vtable, 0x3c / 4)(w.inner);  // inner->GetMeshCount
                    if (mi >= n) break;                       // 0x19ab42
                    mat = seamGetMeshMaterial(w.sub, mi);
                    VFuncO<void (*)(ALMaterialExec*)>(mat->vtable, 0x0c / 4)(mat);   // Begin
                    VFuncO<void (*)(ALMaterialExec*, int32_t)>(mat->vtable, 0x68 / 4)(
                        mat, static_cast<int32_t>(cmd.modeIndex));  // SetModeIndex
                    VFuncO<void (*)(ALMaterialExec*)>(mat->vtable, 0x10 / 4)(mat);   // End
                }
            }
        }
        goto COMMON_GATE;                         // 0x19ab74 -> 0x19a540

        // ── TEXPASS_B (0x19ac1e-0x19ad5a, INSERT texture pass) ────────────
        TEXPASS_B:
        w = meshWalk(model);
        if (w.empty) goto MODE_GATE;              // 0x19ac26 -> 0x19aaf0
        for (mi = 0;; ++mi) {                     // 0x19acc8
            int32_t n = VFuncO<int32_t (*)(MeshInner*)>(
                w.inner->vtable, 0x3c / 4)(w.inner);    // inner->GetMeshCount
            if (mi >= n) break;                              // -> MODE_GATE
            mat = seamGetMeshMaterial(w.sub, mi);
            VFuncO<void (*)(ALMaterialExec*)>(mat->vtable, 0x0c / 4)(mat);   // Begin
            VFuncO<void (*)(ALMaterialExec*, int32_t)>(mat->vtable, 0x68 / 4)(
                mat, 2);                                // SetModeIndex(2)
            VFuncO<void (*)(ALMaterialExec*)>(mat->vtable, 0x10 / 4)(mat);   // End
            matB = seamGetMeshMaterial(w.sub, mi);
            VFuncO<void (*)(ALMaterialExec*)>(matB->vtable, 0x0c / 4)(matB);  // Begin
            tex = seamGetTexture(&matB, 0);
            if (tex == nullptr) {
                VFuncO<void (*)(ALMaterialExec*)>(matB->vtable, 0x10 / 4)(matB);  // End
                goto SETTEXMODE0_B;
            }
            // 0x19ac30: IsUseAlpha + mode1/blend
            mat = seamGetMeshMaterial(w.sub, mi);
            VFuncO<void (*)(ALMaterialExec*)>(mat->vtable, 0x0c / 4)(mat);   // Begin
            tex = seamGetTexture(&mat, 0);
            alpha = seamIsUseAlpha(reinterpret_cast<const uint8_t*>(tex) + 4);  // tex+4 (texture impl)
            VFuncO<void (*)(ALMaterialExec*)>(mat->vtable, 0x10 / 4)(mat);    // End
            VFuncO<void (*)(ALMaterialExec*)>(matB->vtable, 0x10 / 4)(matB);  // End (stale)
            if (alpha != 0) {
                {
                    ALMaterialExec* m1 = seamGetMeshMaterial(w.sub, mi);
                    VFuncO<void (*)(ALMaterialExec*)>(m1->vtable, 0x0c / 4)(m1);
                    VFuncO<void (*)(ALMaterialExec*, int32_t)>(m1->vtable, 0x48 / 4)(m1, 1);  // SetTexMode(1)
                    VFuncO<void (*)(ALMaterialExec*)>(m1->vtable, 0x10 / 4)(m1);
                    ALMaterialExec* m2 = seamGetMeshMaterial(w.sub, mi);
                    VFuncO<void (*)(ALMaterialExec*)>(m2->vtable, 0x0c / 4)(m2);
                    VFuncO<void (*)(ALMaterialExec*, int32_t)>(m2->vtable, 0x4c / 4)(m2, 0xaf);  // SetBlend
                    VFuncO<void (*)(ALMaterialExec*)>(m2->vtable, 0x10 / 4)(m2);
                }
            }
            SETTEXMODE0_B:
            {
                ALMaterialExec* m0 = seamGetMeshMaterial(w.sub, mi);
                VFuncO<void (*)(ALMaterialExec*)>(m0->vtable, 0x0c / 4)(m0);
                VFuncO<void (*)(ALMaterialExec*, int32_t)>(m0->vtable, 0x48 / 4)(m0, 0);  // SetTexMode(0)
                VFuncO<void (*)(ALMaterialExec*)>(m0->vtable, 0x10 / 4)(m0);
            }
            if (cmd.light != 0.0f)                // 0x19ad40
                VFuncO<void (*)(MeshList*)>(w.list->vtable, 0x88 / 4)(w.list);  // UpdateLight
        }
        MODE_GATE:
        if (cmd.modeIndex == 3) goto COMMON_GATE; // 0x19aaf2
        goto MODE;                                // 0x19aaf8

        // ── DESTROY_RECHECK (0x19a93a-0x19a940) ────────────────────────────
        DESTROY_RECHECK:
        seamDestroy(ni);                          // 0x19a93a
        *slot = nullptr;                          // 0x19a534
        if (*slot == nullptr) goto INSERT;        // 0x19a53c
        goto COMMON_GATE;                         // 0x19a540

        // ── TAIL (loop tail, 0x19a4d8) ─────────────────────────────────────
        TAIL:
        continue;
    }
    list.clear();                                 // DONE (0x19a500)
}

}  // namespace gfx
}  // namespace dgf
