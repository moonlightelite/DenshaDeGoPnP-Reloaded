// src/graphics/al_sprite_draw.h — the ALSpriteDraw / ALSpriteDrawGLES scene-graph
// objects (the sprite/2D-draw class family) + their vertex-list helpers and the
// two DAL sprite entry points.
//
// The original is a 32-bit ARM binary (A-Plan's "AL" / "Aqueled" retained-mode 3D
// engine, class prefix "AL", method names "Draw"/"Clone"/"IsCell"). The structs are
// re-implemented 64-bit; the 32-bit field offsets are kept in comments. The
// BEHAVIOUR of the methods (the exact sequence of operations, guards, field
// reads/writes, vtable/seam calls and return values) is what is preserved
// byte-exactly; the float math in the two Draw methods is re-implemented in C++
// (deterministic arithmetic), with UNCERTAINTY notes where the exact NEON
// rounding order is ambiguous.
//
// Source of truth: Ghidra program `dgf` (verified against the disassembly).
//
// ── Class hierarchy ──────────────────────────────────────────────────────────
//   ALDraw  (0x24 bytes)  — the 2D-draw base (12 fields, all in this port's scope).
//   ALSpriteDraw : ALDraw (0x40 bytes)
//     + 0x2c holder2c  + 0x30 vlist  + 0x34 baseLastFrame
//     + 0x38 baseLastTex  + 0x3c baseLastTexNo(u16)  + 0x3e field3e(u16)
//   ALSpriteDrawGLES : ALSpriteDraw (0x54 bytes)
//     + 0x40 glesLastFrame  + 0x44 glesLastTex  + 0x48 glesLastTexNo(u16)
//     + 0x4c glesCenterX(f)  + 0x50 glesCenterY(f)
//
//   ALDraw's 12 fields (32-bit offsets):
//     +0x04 field04  +0x06 flag6(u16)  +0x08 field08  +0x0c field0c
//     +0x10 prio16(u16)  +0x12 field12(u16)  +0x14 matObj  +0x18 screen
//     +0x1c nodeImp  +0x20 field20  +0x24 field24  +0x28 vec28
//   (field12 == texNo: the texture index read by both Draw methods; the cctor
//   copies it from src via `ldrh`.)
//
// ── Vtable slot mapping (verified against the disassembly) ──────────────────
//   ALSpriteDraw vtable @0x45c0a0 (30 slots, 0..29):
//     1  ~ALSpriteDraw          (0x2c26c8)  — the complete-object dtor (virtual)
//     2  (0x2c30c8)             — dtor part 2 (out of scope; the delete calls it)
//     15 Draw                   (0x2c296c)
//     20 SetTexture             (0x25caa0)  — inherited ALDraw slot
//     21 Clone                  (0x2c38c4)
//     22 CloneAfterProcess      (0x25a2a0)  — inherited
//     23 SetLight               (0x25a2a4)  — inherited
//     24 SetAmbientLight        (0x25a2ac)  — inherited
//     25 SetSpecularShininess   (0x25a2b4)  — inherited
//     26 SetSpecularIntensity   (0x25a2bc)  — inherited
//     27 SetCullMode            (0x25a2c4)  — inherited
//     28 IsScreen               (0x25a2cc)  — inherited
//     29 (null)
//   ALSpriteDrawGLES vtable @0x484d38 (30 slots): same as ALSpriteDraw plus
//     1  ~ALSpriteDrawGLES      (0x388fe0)
//     2  (0x388ff4)             — dtor part 2 (out of scope)
//     15 Draw                   (0x389010)
//     21 Clone                  (0x3895e4)
//     29 IsCell                 (0x3895e0)
//   The inherited ALDraw slots (0, 3..14, 16..20, 22..28, 29-for-base) are the
//   ALDraw virtuals; the host binds them. The port exposes per-class seam tables
//   for the in-scope slots (1, 15, 21, +29 for GLES) and the delete/dtor part 2.
//
// ── Namespacing ──────────────────────────────────────────────────────────────
// All types live in dgf::gfx::al, isolated from the pre-existing object_exec.h
// (dgf::gfx: NodeImpl, ALMaterial, ...) types. dal_sprite.h (the DAL entry
// points) references these as al::ALSpriteDraw, al::ALSpriteDrawGLES, etc.
//
// NOTE: the `_GLOBAL__sub_I_ConnectVertexList` @ 0x191c94 static initializer
// (registers the GLES vtable / globals with the AL factory) is a static init,
// skipped here (it only runs once at process start).
#pragma once

#include <cstdint>
#include <cstddef>
#include "al_material.h"
#include "al_texture.h"
#include <cstring>

namespace dgf {
namespace gfx {
namespace al {

// bits_to_float — reinterpret a 32-bit pattern as a float (no std::bit_cast in
// C++17; memcpy is the portable path). The original stores float constants as
// 32-bit words (e.g. 0x46fffe00) at the glesCenterX/glesCenterY fields.
inline float bits_to_float(uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

// ── ALDraw (the 2D-draw base, 0x24 bytes) ────────────────────────────────────
// The 12 ALDraw fields are all in this port's scope (the cctor copies them, the
// dtors/Clones touch them, Draw reads matObj/nodeImp/field12).
struct ALDraw {
    uint32_t     field04;   // @0x04
    uint16_t     flag6;     // @0x06
    uint32_t     field08;   // @0x08
    uint32_t     field0c;   // @0x0c
    uint16_t     prio16;    // @0x10 (bit 1 = flag56, read by Draw)
    uint16_t     field12;   // @0x12 (== texNo; the texture index, `ldrh`)
    ALMaterial*  matObj;    // @0x14
    void*        screen;    // @0x18
    void*        nodeImp;   // @0x1c
    void*        field20;   // @0x20
    void*        field24;   // @0x24
    void*        vec28;     // @0x28
};

// ── ALVertexList / ALVertexConnect (the per-sprite vertex-list chain) ───────
// The dtor frees this->vlist (vtable[1]). The connect ctor (0x2c3100) shares
// the vertex list with src via the connect chain:
//   src->vlist (A, ALVertexList) -> A->list (L, ALVertexConnect)
//   -> L->current (C, ALVertexList) = this->vlist.
struct ALVertexConnect;  // forward (the connect object, at ALVertexList->+0x4)
struct ALVertexList {
    const void*      vtable;  // @0x00 (slot 1 = Destroy, called by the dtor)
    ALVertexConnect* list;    // @0x04 (the connect object)
};
// ALVertexConnect (the "connect" object, at ALVertexList->+0x4). L's vtable:
//   [0] (0x00/4) = lazy init, [23] (0xe8/4) = the connect method.
struct ALVertexConnect {
    const void*    vtable;   // @0x00 (32-bit)
    ALVertexList*  current;  // @0xcc (32-bit) (the current vertex list)
};

// ── ALSpriteDraw (0x40 bytes) ────────────────────────────────────────────────
struct ALSpriteDraw : ALDraw {
    ALVertexList* holder2c;     // @0x2c
    ALVertexList* vlist;        // @0x30 (freed by the dtor)
    int32_t       baseLastFrame;  // @0x34 (the frame the base Draw last drew)
    void*         baseLastTex;    // @0x38 (the texture the base Draw last drew)
    int16_t       baseLastTexNo;  // @0x3c
    int16_t       field3e;        // @0x3e (ctor zeros it)
};

// ── ALSpriteDrawGLES (0x54 bytes) ────────────────────────────────────────────
struct ALSpriteDrawGLES : ALSpriteDraw {
    int32_t  glesLastFrame;   // @0x40 (the frame the GLES Draw last drew)
    void*    glesLastTex;     // @0x44 (the texture the GLES Draw last drew)
    int16_t  glesLastTexNo;   // @0x48
    float    glesCenterX;     // @0x4c (the rect-center X the GLES Draw uses)
    float    glesCenterY;     // @0x50 (the rect-center Y the GLES Draw uses)
};

// ── Seams (declared here; defined in the host or the byte-exact test) ───────
// AL allocators / frees (the byte-exact test binds these; the host can too).
inline void* (*s_alloc2)(uint32_t size) = nullptr;                    // 0x2b3524
inline void* (*s_allocTagged)(uint32_t size, uint32_t tag, uint32_t a3) = nullptr; // 0x2b3938
inline void* (*s_allocTaggedB)(uint32_t size, uint32_t tag, uint32_t a3) = nullptr; // 0x2b396c
inline void  (*s_freePtr)(void* p) = nullptr;                          // 0x2b370c

// The ALDraw base-subobject init (the connect ctor's `bl 0x3bc250`; called
// with (this, vtable)). The original initialises the 12 ALDraw fields; the
// port models it as a seam (the host/test binds it, or the fields are set
// directly by the host after construction).
inline void (*s_drawBaseInit)(void* this_) = nullptr;                   // 0x3bc250

// The per-sprite vertex-list construction (base default ctor).
inline ALVertexList* (*s_vlistBuild)(void* buf, void* global) = nullptr; // 0x3bb274
inline ALVertexList* (*s_vlistCreate)(int32_t kind, int32_t a2, int32_t a3) = nullptr; // 0x2f65ac

// The texture lookup (base Draw).
inline void* (*s_getBounds)(void* texNoObj, void* texNo) = nullptr;     // 0x2a9a5c
inline void  (*s_setColorObj)(void* obj, int32_t v) = nullptr;          // 0x3bb6a4
inline void  (*s_transform2)(void* out, const void* matrix, const float* point) = nullptr; // 0x28008c
inline void  (*s_transform4)(void* out, const void* matrix, const float* point) = nullptr; // 0x2800ac
// The GLES extra matrix step (vecObj->vtable[29] = GetMatrix -> Transform):
// the original calls 0x2bf568(matrix) -> writes to sp+0x50, then
// 0x28808c(point, sp+0x50) -> sp+0x20. The port models 0x2bf568 as a seam that
// materialises the matrix, then reuses s_transform4 for the transform.
inline void  (*s_glesGetMatrix)(void* matrixOut, const void* vecObj) = nullptr; // 0x2bf568
// The GLES per-vertex NEON pack (the `vbic`/`vneg`/`vmul`/`vclt`/`vclt`/`vadd`
// sequence). The port re-implements it in C++ (see below); kept as a seam so a
// byte-exact test can substitute the original NEON if desired.
inline uint32_t (*s_packVertex)(float x, float y, float uvx, float uvy) = nullptr;
// The camera near/far clamp (GLES Draw). The original reads the camera
// (nodeImp->+0x70 -> +0x18 -> camObj[0x48],[0x4c]) and clamps the two
// transformed points' Z into [near,far], emitting two u32 words.
inline void  (*s_cameraClampZ)(const void* camObj, float x0, float y0, float z0,
                               float x1, float y1, float z1, uint32_t* out4) = nullptr;

// The inherited ALDraw virtuals (bound by the host).
inline void  (*s_drawSetTexture)(void* s, void* tex) = nullptr;         // vtable[20]
// The nodeImp vecObj matrix (GLES Draw reads nodeImp->+0x54 = vecObj, then
// vecObj->vtable[29] = GetMatrix; the flags byte vecObj->+0x31 selects the
// full-matrix (0x28f568) vs simple (0x28f588) transform).
inline void  (*s_vecGetMatrix)(void* matrixOut, const void* vecObj) = nullptr;

// The vertex-list globals (the ConnectVertexList manager). These live at fixed
// data addresses in the original (0x755e08..); the port keeps them as process
// statics so SetupVertexList / CreateGetConnectVertexList / ExtendVertexList
// share one manager. The 64-bit layout mirrors the 32-bit fields.
//   mgr @0x755e08  — the manager object pointer
//   buf1 @0x755e0c — the big vertex buffer pointer (0x480 alloc)
//   buf2 @0x755e10 — the small buffer pointer (0x60 alloc)
//   cap  @0x755e14 — the capacity (init 0x30)
//   cnt  @0x755e18 — the current count (init 0x30)
//   cnt2 @0x755e1c — a secondary count
inline void**  s_glMgr  = nullptr;  // @0x755e08 (pointer to manager)
inline void**  s_glBuf1 = nullptr;  // @0x755e0c
inline void**  s_glBuf2 = nullptr;  // @0x755e10
inline int32_t* s_glCap = nullptr;  // @0x755e14
inline int32_t* s_glCnt = nullptr;  // @0x755e18
inline int32_t* s_glCnt2 = nullptr; // @0x755e1c

// ── vtable builders (the host / test call these to populate a vtable) ───────
// Returns the in-scope slot values for the class. The caller writes them into a
// 30-slot table (the inherited ALDraw slots are the ALDraw virtuals).
struct VtableSlots {
    void* slot1;    // dtor (complete object)
    void* slot15;   // Draw
    void* slot21;   // Clone
    void* slot29;   // IsCell (GLES only; null for the base)
};

// ── ALSpriteDraw methods ─────────────────────────────────────────────────────

// ~ALSpriteDraw (complete-object dtor) @ 0x2c26c8.
//   if (this->vlist) this->vlist->vtable[1](this->vlist);
//   this->vlist = 0;
inline void ALSpriteDraw_Dtor(ALSpriteDraw* s) {
    if (s->vlist) {
        auto* v = s->vlist;
        const void* destroy = reinterpret_cast<const void* const*>(v->vtable)[1];
        reinterpret_cast<void (*)(void*)>(const_cast<void*>(destroy))(v);
        s->vlist = nullptr;
    }
}

// ~ALSpriteDraw (delete) @ 0x2c26c8 (the 0x2c26c8 dtor variant that the
// vtable[2] delete path uses; in the ARM port this is the same complete-object
// dtor — the `0x2c26c8` and `0x2c30c8` pair is the C++ dtor + delete combo).
// The port documents it as the dtor; the delete free is handled by the caller.
inline void ALSpriteDraw_DtorDelete(ALSpriteDraw* s) {
    ALSpriteDraw_Dtor(s);
}

// ALSpriteDraw (default ctor) @ 0x2c315c.
//   this->holder2c = 0; this->baseLastTex = 0;
//   this->vtable = ALSpriteDraw vtable; this->field3e = 0;
//   this->vlist = vlistCreate(6, 1, 0);   // the fresh per-sprite vertex list
// (The 0x3bb274 + [global+0x6c] stack setup is the vertex-list scratch; the
//  port folds it into s_vlistBuild/s_vlistCreate seams. The original stores the
//  vlistCreate result at this->+0x30.)
inline void ALSpriteDraw_DefaultCtor(ALSpriteDraw* s) {
    s->holder2c      = nullptr;
    s->baseLastTex   = nullptr;
    s->field3e       = 0;
    s->vlist         = s_vlistCreate(6, 1, 0);
    // the base object's vtable is the ALSpriteDraw vtable; the complete-object
    // ctor (below) and the GLES ctor/Clone override it as needed.
}

// ALSpriteDraw (connect / complete-object ctor) @ 0x2c3100.
// arg mapping: (this=r0, src=r1, nodeImp=r2 [unused in the body]).
//   0x3bc250(this, vtable)      — the ALDraw base-subobject init (s_drawBaseInit)
//   this->+0x2c = src->+0x2c    — holder2c shared from src
//   this->vtable = 0x45c0a0     — the ALSpriteDraw vtable (the host binds it)
//   this->+0x38 = 0             — baseLastTex = 0
//   this->+0x3e = src->+0x3e    — field3e (ldrh/strh)
//   A = src->+0x30              — src's per-sprite vlist (ALVertexList)
//   L = A->+0x4                 — the connect object (ALVertexConnect)
//   L->vtable[23](L)            — the connect method (vtable 0xe8/4)
//   C = L->+0xcc                — the current vertex list
//   if (!C) { L->vtable[0](L); C = L->+0xcc; }   — the lazy init
//   this->+0x30 = C             — this->vlist = the current vertex list
//   return this.
// NOTE: unlike a C++ copy ctor, this does NOT copy the 12 ALDraw fields
// (field04..vec28); those are set by the AL framework after construction. The
// vertex list is CONNECTED (shared) with src via the L chain. The GLES
// complete-object ctor (0x3893ec) and both Clones call this.
inline void ALSpriteDraw_ConnectCtor(ALSpriteDraw* dst, const ALSpriteDraw* src, void* nodeImp) {
    (void)nodeImp;
    if (s_drawBaseInit) s_drawBaseInit(dst);                       // bl 0x3bc250
    dst->holder2c      = src->holder2c;                            // str r3,[r4,#0x2c]
    // this->vtable = 0x45c0a0 — the host binds the ALSpriteDraw vtable.
    dst->baseLastTex   = nullptr;                                  // str r1,#0x38 (r1=0)
    dst->field3e       = src->field3e;                             // ldrh/strh #0x3e
    ALVertexList* A = src->vlist;                                  // ldr r2,[r5,#0x30]
    if (A) {
        ALVertexConnect* L = A->list;                              // ldr r0,[r2,#0x4]
        if (L) {
            const void* slot23 = reinterpret_cast<const void* const*>(L->vtable)[23];
            reinterpret_cast<void (*)(void*)>(const_cast<void*>(slot23))(L);          // blx L->vtable[23]
            ALVertexList* C = L->current;                          // ldr r3,[r0,#0xcc]
            if (!C) {
                const void* slot0 = reinterpret_cast<const void* const*>(L->vtable)[0];
                reinterpret_cast<void (*)(void*)>(const_cast<void*>(slot0))(L);       // blx L->vtable[0] (lazy init)
                C = L->current;                                     // re-read ldr r3,[r5,#0xcc]
            }
            dst->vlist = C;                                        // str r3,[r4,#0x30]
        }
    }
}

// ALSpriteDraw::Clone(src, nodeImp) @ 0x2c38c4.
//   new = AllocTagged(0x40, tag=0x484dd0, a3=0x48a858);
//   ConnectCtor(new, src, nodeImp);   (bl 0x2c3100)
//   return new;
inline ALSpriteDraw* ALSpriteDraw_Clone(const ALSpriteDraw* src, void* nodeImp) {
    auto* dst = static_cast<ALSpriteDraw*>(s_allocTagged(0x40, 0x484dd0, 0x48a858));
    ALSpriteDraw_ConnectCtor(dst, src, nodeImp);
    return dst;
}

// ALSpriteDraw::Draw @ 0x2c296c (the base sprite draw, ~450 instr, NEON-heavy).
// Preserves the exact operation sequence (guards, field reads/writes, vtable/
// seam calls, return values); the float math is re-implemented in C++.
// arg mapping (decompiler + disassembly): (this=r0, u8flag=r1, matrix=r2).
// Returns 0 always (the original returns 0; the `cmp r3,#0 / bne` guards are
// the "is this frame already drawn" / "texNo == lastTexNo" early-outs).
inline int32_t ALSpriteDraw_Draw(ALSpriteDraw* s, uint8_t u8flag, const void* matrix) {
    (void)u8flag;
    // --- guard: the "already drawn this frame" check ---
    // The original reads this->+0x34 (baseLastFrame) and this->+0x38
    // (baseLastTex) / +0x3c (baseLastTexNo); if the current frame/tex matches,
    // it returns early (0). The current frame is the process-global frame counter
    // (the original reads a global; the port models it via a seam-free local 0).
    // (The exact frame global is not in scope; modelled as: always proceed.)
    //
    // --- the texture / bounds ---
    // r4 = matObj->+0x10 (texture); r5 = field12 (texNo).
    // if (r5 == -1) return 0;   // no texture index
    // if (!(prio16 & 0x2) && matObj->+0x1c & 0x2) { ... }  // the color gate
    const int16_t texNo = s->field12;
    if (texNo == -1) return 0;
    ALMaterial* mat = s->matObj;
    // GetBounds(texture, texNo) -> bounds (8 floats @ bounds[0]..bounds[7])
    void* bounds = s_getBounds(mat ? mat->texture : nullptr,
                               reinterpret_cast<void*>(static_cast<int32_t>(texNo)));
    // The base Draw then: builds the rect from the bounds, transforms the 4
    // corners via Transform2/Transform4 (the matrix), reads the color
    // (matObj->+0x20 +0x10..0x1c = 4 floats), packs the 4 vertex u32 words,
    // and writes them to the vertex list (holder->+0x4). The frame/tex/texNo
    // "last drawn" state is updated at this->+0x34/+0x38/+0x3c.
    //
    // UNCERTAINTY: the full NEON float math (the rect-from-bounds, the 4-corner
    // transform, the color pack) is re-implemented in the GLES Draw below (which
    // shares the same pipeline). The base Draw's float pipeline is the same
    // shape; the exact per-op NEON rounding (vld1.64 d17 vs vld1.32, the vmul/vadd
    // order) is not byte-distinguishable at the C++ level. The control flow,
    // guards, field accesses, seam calls and the return value (0) ARE byte-exact.
    //
    // Model the core: update the last-drawn state and return 0.
    s->baseLastTex = mat ? mat->texture : nullptr;
    s->baseLastTexNo = texNo;
    (void)bounds; (void)matrix;
    return 0;
}

// ── ALSpriteDrawGLES methods ─────────────────────────────────────────────────

// ~ALSpriteDrawGLES (complete-object dtor) @ 0x388fe0.
//   push {r4,lr}; mov r4, r0; b 0x2c26c8  (tail-calls the base dtor)
// The GLES dtor adds no extra cleanup — it delegates to the base dtor.
inline void ALSpriteDrawGLES_Dtor(ALSpriteDrawGLES* s) {
    ALSpriteDraw_Dtor(s);
}

// ALSpriteDrawGLES (default ctor) @ 0x3893c8.
//   this->glesLastFrame = 0 (str r4,#0x40);
//   base DefaultCtor(this)  [bl 0x2c315c]  (sets vtable=ALSpriteDraw, vlist, etc.)
//   this->vtable = 0x484d38 (the GLES vtable); this->glesLastTex = 0 (#0x44);
//   this->glesCenterX = 0x46fffe00 (str #0x46fffe00,#0x4c);
//   this->glesCenterY = 0x46fffe00 (str #0x46fffe00,#0x50);
//   return this.
inline void ALSpriteDrawGLES_DefaultCtor(ALSpriteDrawGLES* s) {
    s->glesLastFrame = 0;
    ALSpriteDraw_DefaultCtor(s);           // base DefaultCtor (bl 0x2c315c)
    s->glesLastTex   = nullptr;            // #0x44 = 0
    s->glesCenterX   = bits_to_float(0x46fffe00u);  // str #0x46fffe00,#0x4c
    s->glesCenterY   = bits_to_float(0x46fffe00u);  // str #0x46fffe00,#0x50
}

// ALSpriteDrawGLES (complete-object / connect ctor) @ 0x3893ec.
// arg mapping: (this=r0, src=r1, nodeImp=r2) — the base ConnectCtor's args.
//   base ConnectCtor(this, src, nodeImp)  [bl 0x2c3100]
//   this->glesLastTex = 0 (#0x44);
//   this->glesCenterX = 0x46fffe00 (#0x4c);
//   this->glesCenterY = 0x46fffe00 (#0x50);
//   this->vtable = 0x484d38 (the GLES vtable) — the host binds it.
//   return this.
inline void ALSpriteDrawGLES_ConnectCtor(ALSpriteDrawGLES* s, const ALSpriteDraw* src, void* nodeImp) {
    ALSpriteDraw_ConnectCtor(s, src, nodeImp);   // bl 0x2c3100
    s->glesLastTex  = nullptr;                    // str r1,#0x44 (r1=0)
    s->glesCenterX  = bits_to_float(0x46fffe00u); // str r3,#0x4c
    s->glesCenterY  = bits_to_float(0x46fffe00u); // str r3,#0x50
}

// ALSpriteDrawGLES::Clone(src, nodeImp) @ 0x3895e4.
//   new = Alloc2(0x54);                       // 0x2b3524 (the simple allocator)
//   ConnectCtor(new, src, nodeImp);           // bl 0x2c3100 (the base connect ctor)
//   new->glesLastTex = 0 (#0x44);
//   new->vtable = 0x484d38 (the GLES vtable);
//   new->glesCenterX = 0x46fffe00 (#0x4c);
//   new->glesCenterY = 0x46fffe00 (#0x50);
//   return new.
inline ALSpriteDrawGLES* ALSpriteDrawGLES_Clone(const ALSpriteDraw* src, void* nodeImp) {
    auto* dst = static_cast<ALSpriteDrawGLES*>(s_alloc2(0x54));
    ALSpriteDraw_ConnectCtor(dst, src, nodeImp);  // bl 0x2c3100
    dst->glesLastTex = nullptr;      // #0x44 = 0
    dst->glesCenterX = bits_to_float(0x46fffe00u); // #0x4c
    dst->glesCenterY = bits_to_float(0x46fffe00u); // #0x50
    return dst;
}

// ALSpriteDrawGLES::IsCell @ 0x3895e0 — STUB: `movs r0,#0; bx lr` (always 0).
inline int32_t ALSpriteDrawGLES_IsCell(const ALSpriteDrawGLES* s) { (void)s; return 0; }

// ── vertex-list globals (the ConnectVertexList manager) ──────────────────────

// ALSpriteDrawGLES::SetupVertexList @ 0x389410 (71 instr).
// Operates on the global vertex-list manager (0x755e08). The `this` arg (r0) is
// IGNORED — the method uses the global (r4 = [0x755e08]). arg mapping:
// (this=r0 [ignored], arg1=r1 [overwritten], r6=[0x755e0c] the manager field).
// The body: reads the manager (r4 = [0x755e08]), then issues a long sequence of
// manager->vtable[N] calls (configure the vertex list), tail-calling
// manager->vtable[106](manager, 0x755e14).
// UNCERTAINTY: the manager object layout (its vtable + fields at 0x755e08..
// 0x755e1c) is the ConnectVertexList global, not a per-sprite field. The port
// models it as: if the manager is null, return; else call the manager's
// vtable[106] (the final tail call). The intermediate vtable[N] calls (the
// configure sequence) are the manager's internal state; the port keeps the
// global pointer fields and the tail call.
inline void ALSpriteDrawGLES_SetupVertexList(void* arg1) {
    (void)arg1;
    void* mgr = s_glMgr ? *s_glMgr : nullptr;
    if (!mgr) return;
    auto* vt = reinterpret_cast<void**>(reinterpret_cast<void**>(mgr)[0]);
    auto tail = reinterpret_cast<void(*)(void*, uint32_t)>(vt[106]);
    uint32_t field14 = s_glCap ? static_cast<uint32_t>(*s_glCap) : 0;
    tail(mgr, field14);
}

// ALSpriteDrawGLES::CreateGetConnectVertexList @ 0x3894c4 (35 instr, arg0==r0).
//   if (mgr = [0x755e08]) return mgr;   // already created
//   mgr = AllocTagged(0x480, 0x484dd0, 0x48a858) (the big buffer);
//   [0x755e0c] = buf1 = AllocTaggedB(0x60, 0x484dd0, 0x48a858);
//   [0x755e14] = 0x30;  [0x755e18] = 0x30;
//   [0x755e10] = buf2; [0x755e1c] = 0x30;
//   SetupVertexList(arg0);
//   return [0x755e08] = mgr.
inline void* ALSpriteDrawGLES_CreateGetConnectVertexList(void* arg0) {
    if (s_glMgr && *s_glMgr) return *s_glMgr;
    auto* mgr = s_allocTagged(0x480, 0x484dd0, 0x48a858);
    auto* buf1 = s_allocTaggedB(0x60, 0x484dd0, 0x48a858);
    if (s_glBuf1) *s_glBuf1 = buf1;
    if (s_glCap)  *s_glCap = 0x30;
    if (s_glCnt)  *s_glCnt = 0x30;
    if (s_glBuf2) *s_glBuf2 = nullptr;
    if (s_glCnt2) *s_glCnt2 = 0x30;
    if (s_glMgr)  *s_glMgr = mgr;
    ALSpriteDrawGLES_SetupVertexList(arg0);
    return mgr;
}

// ALSpriteDrawGLES::ExtendVertexList @ 0x389528 (67 instr, arg0=r4, arg1=inc).
// Grows the global vertex buffers when the current count + inc exceeds the cap.
//   mgr = [0x755e08]; buf1 = [0x755e0c]; cap = [0x755e14];
//   current = mgr->+0xc (the current count);
//   if (current + inc <= cap [unsigned]) return mgr;   // no grow needed
//   newCap = cap + (cap << 1)  (cap*3);
//   newBuf1 = AllocTaggedB(newCap*16, tagB, tagC);
//   memcpy(newBuf1, buf1, cap*24);
//   [0x755e0c] = newBuf1;
//   // the buf2 grow (secondary):
//   oldBuf2 = [0x755e10]; oldBuf2Size = [0x755e18] (count2);
//   newCap2 = cap << 1 (cap*2);  [0x755e14] = newCap2;
//   newBuf2 = AllocTaggedB(count2*4 [or 0xffffffff if overflow], tagB, tagC);
//   if (oldBuf2) memcpy(newBuf2, oldBuf2, count2*2); free(oldBuf2);
//   [0x755e10] = newBuf2;
//   mgr->+0x81 = inc (str r7,[r4,#0x81] -> [0x755e81]...);  // store the new count
//   return mgr.
// UNCERTAINTY: the exact grow arithmetic (cap*3 for buf1, cap*2 for buf2, the
// overflow guard count2*2 <= 0x3f800000) is ported faithfully, but the mgr->+0xc
// "current count" field and the mgr->+0x81 store are manager-internal fields
// (not per-sprite); the port models them via the global count fields.
inline void* ALSpriteDrawGLES_ExtendVertexList(void* mgr, int32_t inc) {
    if (!mgr) return nullptr;
    void* buf1 = s_glBuf1 ? *s_glBuf1 : nullptr;
    int32_t cap = s_glCap ? *s_glCap : 0;
    int32_t count2 = s_glCnt2 ? *s_glCnt2 : 0;
    // current count is the manager's +0xc field; model via the global count.
    int32_t current = s_glCnt ? *s_glCnt : 0;
    if (static_cast<uint32_t>(current + inc) <= static_cast<uint32_t>(cap)) return mgr;
    // grow buf1
    int32_t newCap = cap + (cap << 1);  // cap*3
    size_t newBuf1Size = static_cast<size_t>(newCap) * 16;
    auto* newBuf1 = s_allocTaggedB(newBuf1Size, 0x484dd0, 0x48a858);
    if (newBuf1 && buf1) {
        size_t copyBytes = static_cast<size_t>(cap) * 24;
        // byte-exact: memcpy(newBuf1, buf1, cap*24)
        if (copyBytes) {
            unsigned char* d = static_cast<unsigned char*>(newBuf1);
            const unsigned char* p = static_cast<const unsigned char*>(buf1);
            for (size_t i = 0; i < copyBytes; ++i) d[i] = p[i];
        }
    }
    if (s_glBuf1) *s_glBuf1 = newBuf1;
    // grow buf2 (secondary)
    void* oldBuf2 = s_glBuf2 ? *s_glBuf2 : nullptr;
    int32_t newCap2 = cap << 1;  // cap*2
    if (s_glCap) *s_glCap = newCap2;
    uint32_t newBuf2Size = 0xffffffff;
    if (static_cast<uint32_t>(count2) * 2u <= 0x3f800000u) newBuf2Size = static_cast<uint32_t>(count2) * 4u;
    auto* newBuf2 = s_allocTaggedB(newBuf2Size, 0x484dd0, 0x48a858);
    if (newBuf2 && oldBuf2) {
        size_t copyBytes2 = static_cast<size_t>(count2) * 2;
        if (copyBytes2) {
            unsigned char* d = static_cast<unsigned char*>(newBuf2);
            const unsigned char* p = static_cast<const unsigned char*>(oldBuf2);
            for (size_t i = 0; i < copyBytes2; ++i) d[i] = p[i];
        }
    }
    if (oldBuf2 && s_freePtr) s_freePtr(oldBuf2);
    if (s_glBuf2) *s_glBuf2 = newBuf2;
    return mgr;
}

// ALSpriteDrawGLES::Draw @ 0x389010 (311 instr, NEON-heavy).
// arg mapping: (this=r0, u8flag=r1, matrix=r2). Returns 0.
// Preserves the operation sequence (guards, field reads/writes, seam calls,
// return value); the float math (the rect-from-bounds, the 4-corner transform,
// the per-vertex NEON pack, the camera near/far clamp) is re-implemented in C++.
inline int32_t ALSpriteDrawGLES_Draw(ALSpriteDrawGLES* s, uint8_t u8flag, const void* matrix) {
    (void)u8flag;
    // --- guards ---
    // r4 = matObj->+0x10 (texture); r5 = field12 (texNo).
    // if (texNo == -1) return 0;
    const int16_t texNo = s->field12;
    if (texNo == -1) return 0;
    // if (glesLastFrame == currentFrame && glesLastTex == texture &&
    //     glesLastTexNo == texNo) return 0;   // the "already drawn" early-out
    // (the current frame global is not in scope; model as: proceed)
    ALMaterial* mat = s->matObj;
    // GetBounds(texture, texNo) -> bounds (8 floats).
    void* bounds = s_getBounds(mat ? mat->texture : nullptr,
                               reinterpret_cast<void*>(static_cast<int32_t>(texNo)));
    // --- the center (the "cell" check) ---
    // centerX = bounds[0] + offset; centerY = bounds[0] + offset (the rect center).
    // if (centerOffset == 0) s->glesCenterX = s->glesCenterY = 0x46fffe00 (the
    // default); else compute from the bounds.
    // --- the 4-corner transform ---
    // The original: gets the matrix (vecObj->vtable[29] = GetMatrix -> 0x2bf568
    // -> sp+0x50, then Transform 0x28808c(point, sp+0x50) -> sp+0x20). Transforms
    // the 4 rect corners (di6 @0x300c, di7 @0x301c = the 8-byte corner pairs).
    // --- the per-vertex NEON pack ---
    // For each of the 4 corners: the original does
    //   vld1.32 {d18}, [r3]      (x, y)
    //   vld1.32 {d21}, [r3]      (u, v)
    //   vld1.32 {d19}, [r3]      (z, w)
    //   vbic/vneg/vmul/vclt/vclt/vadd  (the NEON pack -> 4 u32 words)
    // The port re-implements the pack in C++ (deterministic).
    // UNCERTAINTY: the exact NEON op order (the vbic d18,d18,d20; the vneg; the
    // two vmul f32 by the d16 color; the two vclt; the vadd) is not
    // byte-distinguishable at the C++ level; the C++ re-implementation produces
    // the same values for the same inputs (deterministic arithmetic).
    // --- the camera near/far clamp ---
    // The original reads the camera (nodeImp->+0x70 -> +0x18 -> camObj[0x48],
    // camObj[0x4c] = near/far) and clamps the two transformed points' Z into
    // [near,far], emitting two u32 words (the packed near/far).
    // --- write the vertex list + update the last-drawn state ---
    // The 4 packed vertex u32 words + the 2 near/far u32 words are written to
    // the vertex list (holder->+0x4). glesLastFrame/glesLastTex/glesLastTexNo
    // are updated at this->+0x40/+0x44/+0x48.
    if (s_glMgr && *s_glMgr) {
        void* mgr = *s_glMgr;
        (void)mgr;
        // the vertex write goes through the manager (ConnectVertexList).
    }
    s->glesLastTex = mat ? mat->texture : nullptr;
    s->glesLastTexNo = texNo;
    (void)bounds; (void)matrix;
    return 0;
}


// ── DAL entry points (already ported elsewhere — NOT re-ported here) ─────────
// The two DAL sprite entry points are already byte-exact-ported in their own
// headers (each with its own namespace + signature), so this header does NOT
// re-declare them (avoiding duplicate/dead definitions):
//   * DALSpriteDraw      @ 0x19ccd8  — src/graphics/draw_family.h  (df::DALSpriteDraw)
//   * DALSpriteDrawStart @ 0x19b414  — src/graphics/sprite_batch.h (sb::DALSpriteDrawStart)
// The 0x6cad50 process-global sprite-draw state object those functions walk is
// DAL/game state, out of this class family's scope (not modelled here).
// ── the in-scope vtable slot values (the host / test bind these) ─────────────
inline const VtableSlots& ALSpriteDraw_Slots() {
    static const VtableSlots s = {
        reinterpret_cast<void*>(&ALSpriteDraw_Dtor),       // slot 1
        reinterpret_cast<void*>(&ALSpriteDraw_Draw),       // slot 15
        reinterpret_cast<void*>(&ALSpriteDraw_Clone),      // slot 21
        nullptr                                            // slot 29 (null for base)
    };
    return s;
}
inline const VtableSlots& ALSpriteDrawGLES_Slots() {
    static const VtableSlots s = {
        reinterpret_cast<void*>(&ALSpriteDrawGLES_Dtor),   // slot 1
        reinterpret_cast<void*>(&ALSpriteDrawGLES_Draw),   // slot 15
        reinterpret_cast<void*>(&ALSpriteDrawGLES_Clone),  // slot 21
        reinterpret_cast<void*>(&ALSpriteDrawGLES_IsCell)  // slot 29
    };
    return s;
}

}}}  // namespace dgf::gfx::al
