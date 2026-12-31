// src/graphics/al_draw.h — ALDraw (the AL framework's draw-state object), the
// draw-priority property classes, and the ALDraw2D / ALDrawBindDraw destructors,
// the 64-bit re-implementation of the original's ALDraw hierarchy.
//
// Source of truth: Ghidra program `dgf` (image base 0x8000), verified
// instruction-by-instruction against the disassembly (the decompiler was used
// only for the vtable-method parameter mapping).
//
// The 32-bit ALDraw is 0x2c bytes (11 words); kept 64-bit here with the 32-bit
// field offsets in the comments. What is preserved byte-exactly is the
// BEHAVIOUR: the control flow + the exact sequence of operations (vtable
// calls, field reads/writes, return values) + their arguments.
//
// ── ALDraw vtable (32-bit @0x48a9b8), 30 slots (0..29; slot 29 = null) ──────
//   1   0x3bb530  ~ALDraw
//  15   0x2c3648  Draw                 (stub: `bx lr`)
//  20   0x25caa0  SetTexture
//  21   0x26e60c  Clone
//  22   0x25a2a0  CloneAfterProcess    (stub: `bx lr`)
//  23   0x25a2a4  SetLight
//  24   0x25a2ac  SetAmbientLight
//  25   0x25a2b4  SetSpecularShininess
//  26   0x25a2bc  SetSpecularIntensity
//  27   0x25a2c4  SetCullMode
//  28   0x25a2cc  IsScreen             (always returns 0)
//  0,2,3,4,5,6,7,8,9,10,11,12,13,14,16,17,18,19,29 = the other (unlisted)
//  slots; the host binds those, the port leaves them out of scope.
//
// The NON-virtual ALDraw methods (called directly by `bl`, not through the
// vtable): the copy ctor (0x3bc250, the Clone body), SetPrioMain (0x3bc058),
// RefreshDrawStatus (0x3bb46c), RefreshChildDrawStatus (0x3bb3c8).
//
// ── Property classes (their own vtables; the ported methods below) ──────────
//  ALDrawPrioProp          GetValueCopy 0x24f908, SetValue 0x24f91c, GetMin
//                          0x25a544 (=1.0f), GetMax 0x25a54c (=254.0f),
//                          GetMasterProp 0x25a558, ~ 0x25bf04.
//  ALDrawLinkPropImp       GetValueCopy 0x25a7a8, SetValue 0x25a7b4,
//                          ~ 0x25b694.
//  ALDrawPrioOffsetPropImp GetValueCopy 0x25e5cc, SetValue 0x25ead0,
//                          ~ 0x25bed4. (No GetMin/GetMax in this binary; the
//                          base provides them.)
//
// UNBOUND in the live host for now; the byte-exact test
// (tests/al_draw_test.cpp) defines the seams + the recording-fixture vtables.
#pragma once

#include <cstddef>
#include <cstdint>

#include "al_material.h"   // al::ALMaterial (the matObj field type)
#include "object_exec.h"   // dgf::gfx::VFuncO (the vtable dispatch helper)

namespace dgf {
namespace gfx {
namespace al {

// ── The screen imp (ALDraw::screen, @0x18) ──────────────────────────────────
// Only the fields the ALDraw methods touch are named (32-bit offsets in the
// comments). The host binds the rest.
struct ALDrawScreen {
    uint32_t  pad_lo[0x6c / 4];            // @0x00..0x68
    int32_t   refLow;                      // @0x6c  (the PrioOffset P-ref)
    int32_t   refMid;                      // @0x70  (the PrioOffset Q-ref)
    int32_t   prioMax;                     // @0x74  (the range max)
    int32_t   prioBase;                    // @0x78  (the range base)
    uint32_t  pad_mid[(0xd8 - 0x7c) / 4];  // @0x7c..0xd4
    void*     prioMgr;                     // @0xd8  (->0x134 = the ALPrioList)
};

// ── The node imp (ALDraw::nodeImp, @0x1c) ───────────────────────────────────
// vtable slots used: 82 (0x148/4), 83 (0x14c/4), 97 (0x184/4).
struct ALDrawNodeImp {
    const void* vtable;                    // @0x00
    uint32_t    pad1[0x14 / 4 - 1];        // @0x04..0x10
    int32_t     flag14;                    // @0x14  (the sign-tested flag)
    uint32_t    pad2[(0x4c - 0x18) / 4];   // @0x18..0x48
    void*       firstChild;                // @0x4c  (the first child node)
};

// A child node (ALDrawNodeImp::firstChild; the RefreshChildDrawStatus walk).
// The child's ALDraw is at +0x70; the next sibling is at +0x50.
struct ALDrawChildNode {
    uint32_t  pad[0x50 / 4];               // @0x00..0x4c
    void*     nextSibling;                 // @0x50
    uint32_t  pad2[(0x70 - 0x54) / 4];     // @0x54..0x6c
    void*     draw;                        // @0x70  (the child's ALDraw)
};

// ── The prio holder (ALDrawPropSet::holder, @0x70) ──────────────────────────
struct ALDrawPrioHolder {
    uint32_t       pad0[2];                // @0x00, @0x04
    uint16_t       prio16;                 // @0x06  (the fixed-point prio)
    uint16_t       pad2;                   // @0x08
    uint32_t       pad3[4];                // @0x0c..0x14
    ALDrawScreen*  screen;                 // @0x18  (the PrioOffset screen)
};

// ── The prop set (the property-class parameter) ─────────────────────────────
// vtable slots used: 101 (0x194/4, PrioProp / PrioOffset SetValue),
// 127 (0x1fc/4, LinkProp SetValue).
struct ALDrawPropSet {
    const void*  vtable;                   // @0x00
    uint32_t     pad1[4];                  // @0x04..0x0c
    uint32_t     flag14;                   // @0x14  (LinkProp: bit 18)
    uint32_t     pad2[(0x70 - 0x18) / 4];  // @0x18..0x6c
    void*        holder;                   // @0x70  (the prio holder)
};

// ── ALDraw (the 32-bit layout is 0x2c bytes, 11 words) ──────────────────────
struct ALDraw {
    const void*    vtable;    // @0x00  (30 slots; see the header)
    uint16_t       field04;   // @0x04  (=1 in the copy ctor)
    uint16_t       flag6;     // @0x06  (=0x8000 in the copy ctor; = *prio>>4
                              //         in SetPrioMain; the priority index x16)
    uint32_t       field08;   // @0x08  (=0 in the copy ctor)
    uint32_t       field0c;   // @0x0c  (=0 in the copy ctor)
    uint16_t       prio16;    // @0x10  (the draw priority / status bits)
    uint16_t       field12;   // @0x12  (the texture slot flag)
    ALMaterial*    matObj;    // @0x14  (the material object)
    ALDrawScreen*  screen;    // @0x18  (the screen imp)
    ALDrawNodeImp* nodeImp;   // @0x1c  (the node imp)
    uint32_t       field20;   // @0x20
    uint32_t       field24;   // @0x24
    void*          vec28;     // @0x28  (the ALVectorImp)
};

// ── Property classes ────────────────────────────────────────────────────────
// ALDrawPrioProp — the draw-priority property. GetMasterProp reads this+0x1c.
struct ALDrawPrioProp {
    const void* vtable;      // @0x00
    uint32_t    pad[6];      // @0x04..0x18
    void*       masterProp;  // @0x1c
};
// ALDrawLinkPropImp — the link property (the prop-set bit-18 flag).
struct ALDrawLinkPropImp {
    const void* vtable;      // @0x00
};
// ALDrawPrioOffsetPropImp — the priority-offset property (screen-relative).
struct ALDrawPrioOffsetPropImp {
    const void* vtable;      // @0x00
};

// ── Seams (declared here; defined in the host or the byte-exact test) ───────
// GlobalUseCount (the original's *(0x75757178), the live ALDraw use counter):
// ++ in the copy ctor, -- in ~ALDraw.
inline uint32_t& ALDraw_GlobalUseCount();
// The vtable pointers the copy ctor / destructors install (the host/test binds
// the canonical / dead / base / derived vtables).
inline const void* ALDraw_Vtable();
inline const void* ALDraw_DeadVtable();
inline const void* ALDraw_BaseVtable();
inline const void* ALDraw2D_Vtable();
inline const void* ALDrawBindDraw_Vtable();
inline const void* ALDrawPrioProp_DeadVtable();
inline const void* ALDrawLinkPropImp_DeadVtable();
inline const void* ALDrawPrioOffsetPropImp_DeadVtable();
// ALVectorImp::Assign(dst, src) (0x281c3c): copy src's vector into dst.
inline void ALVectorImp_Assign(void* dst, const void* src);
// ALPrioList::Add(pl, item) (0x225e24) / Remove(pl, item) (0x225eb8): the
// draw-priority list membership.
inline void ALPrioList_Add(void* pl, void* item);
inline void ALPrioList_Remove(void* pl, void* item);
// The engine allocator (0x2b3938): alloc(size, tagA, tagB, fileTag). The tags
// are the original's (0x2c, 0x40404498, 0x4848a858, 0x14b) for ALDraw and
// (0x10, 0x48aa48, 0x48a858, 0x9b) for the vec.
inline void* ALDraw_Alloc(size_t size, uint32_t tagA, uint32_t tagB,
                          uint32_t fileTag);
// The vec deleter (0x2b36ec) + the base-object cleanup (0x225570) in ~ALDraw.
inline void ALDraw_FreeVec(void* p);
inline void ALDraw_BaseDtor(void* p);
// The property-class base dtor (0x22c138).
inline void ALProp_BaseDtor(void* p);

// ── ALDraw vtable-slot methods (byte-exact bodies) ──────────────────────────

// SetLight (0x25a2a4): matObj->vtable[22](matObj, light).
inline void ALDraw_SetLight(ALDraw* d, void* light) {
    VFuncO<void (*)(ALMaterial*, void*)>(d->matObj->vtable, 0x58 / 4)(
        d->matObj, light);
}
// SetAmbientLight (0x25a2ac): matObj->vtable[23](matObj, arg).
inline void ALDraw_SetAmbientLight(ALDraw* d, void* arg) {
    VFuncO<void (*)(ALMaterial*, void*)>(d->matObj->vtable, 0x5c / 4)(
        d->matObj, arg);
}
// SetSpecularShininess (0x25a2b4): matObj->vtable[24](matObj, arg).
inline void ALDraw_SetSpecularShininess(ALDraw* d, void* arg) {
    VFuncO<void (*)(ALMaterial*, void*)>(d->matObj->vtable, 0x60 / 4)(
        d->matObj, arg);
}
// SetSpecularIntensity (0x25a2bc): matObj->vtable[25](matObj, arg).
inline void ALDraw_SetSpecularIntensity(ALDraw* d, void* arg) {
    VFuncO<void (*)(ALMaterial*, void*)>(d->matObj->vtable, 0x64 / 4)(
        d->matObj, arg);
}
// SetCullMode (0x25a2c4): matObj->vtable[26](matObj, arg).
inline void ALDraw_SetCullMode(ALDraw* d, void* arg) {
    VFuncO<void (*)(ALMaterial*, void*)>(d->matObj->vtable, 0x68 / 4)(
        d->matObj, arg);
}
// IsScreen (0x25a2cc): always returns 0 (a plain ALDraw is never a screen).
inline int32_t ALDraw_IsScreen(ALDraw* d) { (void)d; return 0; }
// CloneAfterProcess (0x25a2a0): stub (`bx lr`, no-op).
inline void ALDraw_CloneAfterProcess(ALDraw* d) { (void)d; }
// Draw (0x2c3648): stub (`bx lr`, no-op).
inline void ALDraw_Draw(ALDraw* d, void* arg) { (void)d; (void)arg; }

// SetTexture (0x25caa0):
//   if (texHandle != 0) {
//     slot = *(texHandle + 0x1c + 0x4);
//     if ((int16)field12 >= slot) field12 = 0;   (unsigned cmp of the i16)
//     texHandle->vtable[32](texHandle, screen, param2);
//   }
//   matObj->vtable[12](matObj, texHandle, param2);
inline void ALDraw_SetTexture(ALDraw* d, void* texHandle, void* param2) {
    if (texHandle != nullptr) {
        const uint32_t slot = *reinterpret_cast<const uint32_t*>(
            reinterpret_cast<const uint8_t*>(texHandle) + 0x1c + 0x4);
        if (static_cast<uint32_t>(static_cast<int16_t>(d->field12)) >= slot)
            d->field12 = 0;
        VFuncO<void (*)(void*, void*, void*)>(
            *reinterpret_cast<const void* const**>(texHandle), 0x80 / 4)(
            texHandle, d->screen, param2);
    }
    VFuncO<void (*)(ALMaterial*, void*, void*)>(d->matObj->vtable, 0x30 / 4)(
        d->matObj, texHandle, param2);
}

// ── The non-virtual ALDraw methods ──────────────────────────────────────────

// The nodeImp re-parenting (0x3bc096-0x3bc0be), shared by the SetPrioMain
// paths: if (prio16&1) and nodeImp != 0, call nodeImp->vtable[97] TWICE (the
// original does a redundant second call), then result->vtable[82](result,
// nodeImp).
static void alDrawReparentNode(ALDraw* d) {
    ALDrawNodeImp* ni = d->nodeImp;
    if (ni == nullptr) return;
    ALDrawNodeImp* r1 =
        VFuncO<ALDrawNodeImp* (*)(ALDrawNodeImp*)>(ni->vtable, 0x184 / 4)(ni);
    if (r1 == ni) return;
    ALDrawNodeImp* r2 =
        VFuncO<ALDrawNodeImp* (*)(ALDrawNodeImp*)>(ni->vtable, 0x184 / 4)(ni);
    VFuncO<void (*)(ALDrawNodeImp*, ALDrawNodeImp*)>(r2->vtable, 0x148 / 4)(
        r2, ni);
}

// SetPrioMain (0x3bc058): (this, &prio). Sets flag6 = *prio>>4, updates the
// matObj modeWord bit 0x800000, and (if prio16&1) re-parents the nodeImp.
inline void ALDraw_SetPrioMain(ALDraw* d, int32_t* prio) {
    const uint16_t p16 = d->prio16;
    const int32_t p = *prio;
    if ((p16 & 1) == 0 &&
        static_cast<int32_t>(static_cast<uint32_t>(p16) << 23) < 0) {
        // The "in-list" path (0x3bc0cc): Remove, set flag6, Add, update the
        // modeWord bit. (No screen null-check: the original derefs directly.)
        void* pl = *reinterpret_cast<void**>(
            reinterpret_cast<uint8_t*>(d->screen->prioMgr) + 0x134);
        ALPrioList_Remove(pl, d);
        d->flag6 = static_cast<uint16_t>(p >> 4);
        ALPrioList_Add(pl, d);
        const int32_t max = d->screen->prioMax;
        const int32_t base = d->screen->prioBase;
        const uint32_t bit = (p < max - base || max <= p)
            ? (static_cast<uint32_t>(p16 & 0x1fffu) >> 12) << 23
            : 0x800000u;
        d->matObj->modeWord = (d->matObj->modeWord & 0xff7fffffu) | bit;
        if ((p16 & 1) != 0) alDrawReparentNode(d);
    } else {
        // The common path (0x3bc06a).
        d->flag6 = static_cast<uint16_t>(p >> 4);
        uint32_t bit;
        if (d->screen != nullptr) {
            const int32_t max = d->screen->prioMax;
            const int32_t base = d->screen->prioBase;
            bit = (p < max - base || max <= p)
                ? (static_cast<uint32_t>(p16 & 0x1fffu) >> 12) << 23
                : 0x800000u;
        } else {
            bit = (static_cast<uint32_t>(p16 & 0x1fffu) >> 12) << 23;
        }
        d->matObj->modeWord = (d->matObj->modeWord & 0xff7fffffu) | bit;
        if ((p16 & 1) != 0) alDrawReparentNode(d);
    }
}

// RefreshChildDrawStatus (0x3bb3c8): walk the nodeImp's child list and
// propagate the draw-status bits (bit1/bit2) to each child's ALDraw.
inline void ALDraw_RefreshChildDrawStatus(ALDraw* d);

// RefreshDrawStatus (0x3bb46c): recompute the draw-status target bit from
// prio16, sync the ALPrioList membership + the prio16 bit 0x100, notify the
// nodeImp (vtable[83]), then tail-call RefreshChildDrawStatus.
inline void ALDraw_RefreshDrawStatus(ALDraw* d) {
    const uint16_t p = d->prio16;
    // The target-bit computation (0x3bb470-0x3bb52a).
    uint32_t target;
    if ((p & 0xa0) != 0xa0) {
        target = 0;
    } else if ((p & 2) == 0 &&
               static_cast<int32_t>(static_cast<uint32_t>(p) << 28) < 0) {
        target = 0;
    } else {
        target = (static_cast<int32_t>(static_cast<uint32_t>(p) << 29) < 0)
            ? 1u : (static_cast<uint32_t>(p ^ 0x10) >> 4) & 1u;
    }
    const uint32_t bit8 = (p >> 8) & 1;
    const bool bit0 = static_cast<int32_t>(static_cast<uint32_t>(p) << 31) < 0;
    if (bit0) {
        // L2 (0x3bb4da): no ALPrioList Add/Remove, just the bit-0x100 +
        // nodeImp->vtable[82].
        if (target == bit8) {
            ALDraw_RefreshChildDrawStatus(d);
            return;
        }
        ALDrawNodeImp* ni = d->nodeImp;
        if (target != 0) {
            d->prio16 = static_cast<uint16_t>(d->prio16 | 0x100);
            if (ni != nullptr &&
                static_cast<int32_t>(static_cast<uint32_t>(ni->flag14) << 20)
                    >= 0)
                VFuncO<void (*)(ALDrawNodeImp*, int32_t)>(
                    ni->vtable, 0x14c / 4)(ni, 1);
        } else {
            d->prio16 = static_cast<uint16_t>(d->prio16 & ~0x100u);
            if (ni != nullptr &&
                static_cast<int32_t>(static_cast<uint32_t>(ni->flag14) << 20)
                    >= 0)
                VFuncO<void (*)(ALDrawNodeImp*, int32_t)>(
                    ni->vtable, 0x14c / 4)(ni, 0);
        }
        ALDraw_RefreshChildDrawStatus(d);
    } else {
        // The bit0-clear path (0x3bb496): the ALPrioList Add/Remove + the
        // bit-0x100 + nodeImp->vtable[82].
        if (target == bit8) return;  // 0x3bb52c: return (no child refresh)
        void* pl = *reinterpret_cast<void**>(
            reinterpret_cast<uint8_t*>(d->screen->prioMgr) + 0x134);
        ALDrawNodeImp* ni = d->nodeImp;
        if (target != 0) {
            ALPrioList_Add(pl, d);
            d->prio16 = static_cast<uint16_t>(d->prio16 | 0x100);
            if (ni != nullptr &&
                static_cast<int32_t>(static_cast<uint32_t>(ni->flag14) << 20)
                    >= 0)
                VFuncO<void (*)(ALDrawNodeImp*, int32_t)>(
                    ni->vtable, 0x14c / 4)(ni, 1);
        } else {
            ALPrioList_Remove(pl, d);
            d->prio16 = static_cast<uint16_t>(d->prio16 & ~0x100u);
            if (ni != nullptr &&
                static_cast<int32_t>(static_cast<uint32_t>(ni->flag14) << 20)
                    >= 0)
                VFuncO<void (*)(ALDrawNodeImp*, int32_t)>(
                    ni->vtable, 0x14c / 4)(ni, 0);
        }
        ALDraw_RefreshChildDrawStatus(d);
    }
}

// RefreshChildDrawStatus (0x3bb3c8) — the body (declared above for the
// forward reference from RefreshDrawStatus).
inline void ALDraw_RefreshChildDrawStatus(ALDraw* d) {
    const uint16_t p = d->prio16;
    uint32_t r8 = 0, r9 = 0;
    if ((p & 0x80) != 0)
        r8 = (static_cast<int32_t>(static_cast<uint32_t>(p) << 30) < 0)
            ? 1u : (static_cast<uint32_t>(p ^ 0x8) >> 3) & 1u;
    if ((p & 0x20) != 0)
        r9 = (static_cast<int32_t>(static_cast<uint32_t>(p) << 29) < 0)
            ? 1u : (static_cast<uint32_t>(p ^ 0x10) >> 4) & 1u;
    ALDrawNodeImp* ni = d->nodeImp;
    if (ni == nullptr) return;
    ALDrawChildNode* child =
        reinterpret_cast<ALDrawChildNode*>(ni->firstChild);
    if (child == nullptr) return;
    const uint32_t r7 = r8 << 1;   // 0 or 2
    const uint32_t r6 = r9 << 2;   // 0 or 4
    for (;;) {
        ALDraw* cd = reinterpret_cast<ALDraw*>(child->draw);
        uint16_t cp = cd->prio16;
        const uint32_t bit3 = (cp >> 3) & 1;
        const uint32_t bit4 = (cp >> 4) & 1;
        if ((bit3 | bit4) != 0) {
            if (bit3 != 0) {
                const uint32_t childBit1 = (cp >> 1) & 1;
                const uint16_t newp =
                    static_cast<uint16_t>((cp & ~0x2u) | r7);
                if (r8 != childBit1) {
                    cd->prio16 = newp;
                    ALDraw_RefreshDrawStatus(cd);
                }
                if (bit4 != 0) {
                    cp = cd->prio16;  // re-read (may have been updated)
                    const uint32_t childBit2 = (cp >> 2) & 1;
                    const uint16_t newp4 =
                        static_cast<uint16_t>((cp & ~0x4u) | r6);
                    if (r9 != childBit2) {
                        cd->prio16 = newp4;
                        ALDraw_RefreshDrawStatus(cd);
                    }
                }
            } else {
                // bit4 only.
                const uint32_t childBit2 = (cp >> 2) & 1;
                const uint16_t newp4 =
                    static_cast<uint16_t>((cp & ~0x4u) | r6);
                if (r9 != childBit2) {
                    cd->prio16 = newp4;
                    ALDraw_RefreshDrawStatus(cd);
                }
            }
        }
        child = reinterpret_cast<ALDrawChildNode*>(child->nextSibling);
        if (child == nullptr) return;
    }
}

// The copy ctor (0x3bc250): the Clone body. (this, src, nodeImp).
inline void ALDraw_CopyCtor(ALDraw* d, const ALDraw* src, void* nodeImp);

// Clone (0x26e60c): alloc(0x2c, 0x40404498, 0x4848a858, 0x14b) + the copy
// ctor. param_1 = the nodeImp (the copy ctor stores it in this->nodeImp).
inline ALDraw* ALDraw_Clone(ALDraw* src, void* nodeImp) {
    ALDraw* d = static_cast<ALDraw*>(
        ALDraw_Alloc(0x2c, 0x40404498u, 0x4848a858u, 0x14bu));
    ALDraw_CopyCtor(d, src, nodeImp);
    return d;
}

// The copy ctor (0x3bc250) — the body (declared above for the forward
// reference from Clone).
inline void ALDraw_CopyCtor(ALDraw* d, const ALDraw* src, void* nodeImp) {
    d->vtable   = ALDraw_Vtable();
    d->field12  = src->field12;
    d->field08  = 0;
    d->field0c  = 0;
    d->field04  = 1;
    d->flag6    = 0x8000;
    d->prio16   = src->prio16;
    d->matObj   = static_cast<ALMaterial*>(
        VFuncO<ALMaterial* (*)(ALMaterial*)>(src->matObj->vtable, 0x6c / 4)(
            src->matObj));  // matObj->vtable[27] (clone the material)
    d->field24  = src->field24;
    d->screen   = src->screen;
    d->nodeImp  = static_cast<ALDrawNodeImp*>(nodeImp);
    d->prio16   = static_cast<uint16_t>(src->prio16 & ~0x100u);
    ALDraw_GlobalUseCount()++;
    // The SetPrioMain argument (the priority index = src->flag6 * 16) + the
    // range mapping (0x3bc2ba-0x3bc352).
    uint32_t idx = static_cast<uint32_t>(src->flag6) * 16;
    const uint16_t p16 = d->prio16;
    int32_t local;
    if (static_cast<int32_t>(static_cast<uint32_t>(p16) << 17) >= 0) {
        // A (0x3bc346): no range adjust, no 0x80000 check.
        local = static_cast<int32_t>(idx);
        ALDraw_SetPrioMain(d, &local);
    } else if ((p16 & 0x600) == 0) {
        const int32_t max = d->screen->prioMax;
        const int32_t base = d->screen->prioBase;
        if (!(idx < static_cast<uint32_t>(max - base))) {
            if (idx < static_cast<uint32_t>(max))
                idx += static_cast<uint32_t>(base);
        }
        // C (0x3bc2e0): the 0x80000 (= flag6*16) check.
        if (idx != 0x80000u) {
            local = static_cast<int32_t>(idx);
            ALDraw_SetPrioMain(d, &local);
        }
    } else {
        // B (0x3bc328).
        const int32_t max = d->screen->prioMax;
        const int32_t base = d->screen->prioBase;
        if (!(idx < static_cast<uint32_t>(max))) {
            if (idx < static_cast<uint32_t>(max + base))
                idx -= static_cast<uint32_t>(base);
        }
        // C (0x3bc33a): the 0x80000 check.
        if (idx != 0x80000u) {
            local = static_cast<int32_t>(idx);
            ALDraw_SetPrioMain(d, &local);
        }
    }
    // The vec28 logic (0x3bc2f6).
    if (src->vec28 == nullptr) {
        d->vec28 = nullptr;
    } else {
        d->vec28 = ALDraw_Alloc(0x10, 0x48aa48u, 0x48a858u, 0x9bu);
        ALVectorImp_Assign(d->vec28, src->vec28);
    }
    ALDraw_RefreshDrawStatus(d);
}

// ~ALDraw (0x3bb530): install the dead vtable, GlobalUseCount--, (if prio16
// bit7 set: clear it + RefreshDrawStatus), matObj->vtable[4] (Destroy), delete
// vec28, install the base vtable, base dtor.
inline void ALDraw_Destroy(ALDraw* d) {
    d->vtable = ALDraw_DeadVtable();
    ALDraw_GlobalUseCount()--;
    const uint16_t p = d->prio16;
    if (static_cast<int32_t>(static_cast<uint32_t>(p) << 24) < 0) {
        d->prio16 = static_cast<uint16_t>(p & ~0x80u);
        ALDraw_RefreshDrawStatus(d);
    }
    VFuncO<void (*)(ALMaterial*)>(d->matObj->vtable, 0x10 / 4)(d->matObj);
    if (d->vec28 != nullptr) ALDraw_FreeVec(d->vec28);
    d->vtable = ALDraw_BaseVtable();
    ALDraw_BaseDtor(d);
}

// ~ALDraw2D (0x2c37c8): install the ALDraw2D vtable, then ~ALDraw.
inline void ALDraw2D_Destroy(ALDraw* d) {
    d->vtable = ALDraw2D_Vtable();
    ALDraw_Destroy(d);
}
// ~ALDrawBindDraw (0x3868c0): install the ALDrawBindDraw vtable, then ~ALDraw.
inline void ALDrawBindDraw_Destroy(ALDraw* d) {
    d->vtable = ALDrawBindDraw_Vtable();
    ALDraw_Destroy(d);
}

// ── ALDrawPrioProp (the draw-priority property) ─────────────────────────────
// GetValueCopy (0x24f908): *out = (float)(int32)((u16)holder->prio16 << 4) /
// 4096.  (i.e. holder->prio16 / 256.)
inline ALDrawPrioProp* ALDrawPrioProp_GetValueCopy(ALDrawPrioProp* self,
                                                   ALDrawPropSet* ps,
                                                   float* out) {
    const ALDrawPrioHolder* h =
        reinterpret_cast<const ALDrawPrioHolder*>(ps->holder);
    const int32_t fixed = static_cast<int32_t>(static_cast<uint32_t>(
        h->prio16) << 4);
    *out = static_cast<float>(fixed) / 4096.0f;
    return self;
}
// SetValue (0x24f91c): ps->vtable[101](ps, &v), v = (int32)(*in * 4096.0).
inline void ALDrawPrioProp_SetValue(ALDrawPrioProp* self, ALDrawPropSet* ps,
                                    const float* in) {
    (void)self;
    int32_t v = static_cast<int32_t>(*in * 4096.0f);
    VFuncO<void (*)(ALDrawPropSet*, int32_t*)>(ps->vtable, 0x194 / 4)(ps, &v);
}
// GetMin (0x25a544): returns 1.0f.
inline float ALDrawPrioProp_GetMin(ALDrawPrioProp* self) { (void)self; return 1.0f; }
// GetMax (0x25a54c): returns 254.0f.
inline float ALDrawPrioProp_GetMax(ALDrawPrioProp* self) { (void)self; return 254.0f; }
// GetMasterProp (0x25a558): returns this->masterProp (@0x1c).
inline void* ALDrawPrioProp_GetMasterProp(ALDrawPrioProp* self) {
    return self->masterProp;
}
// ~ALDrawPrioProp (0x25bf04): install the dead vtable, then the base dtor.
inline void ALDrawPrioProp_Destroy(ALDrawPrioProp* self) {
    self->vtable = ALDrawPrioProp_DeadVtable();
    ALProp_BaseDtor(self);
}

// ── ALDrawLinkPropImp (the link property) ───────────────────────────────────
// GetValueCopy (0x25a7a8): *out = (u8)((ps->flag14 >> 18) & 1).
inline ALDrawLinkPropImp* ALDrawLinkPropImp_GetValueCopy(
    ALDrawLinkPropImp* self, ALDrawPropSet* ps, uint8_t* out) {
    *out = static_cast<uint8_t>((ps->flag14 >> 18) & 1u);
    return self;
}
// SetValue (0x25a7b4): ps->vtable[127](ps, *in).
inline void ALDrawLinkPropImp_SetValue(ALDrawLinkPropImp* self, ALDrawPropSet* ps,
                                       const uint8_t* in) {
    (void)self;
    VFuncO<void (*)(ALDrawPropSet*, uint32_t)>(ps->vtable, 0x1fc / 4)(
        ps, *in);
}
// ~ALDrawLinkPropImp (0x25b694): install the dead vtable, then the base dtor.
inline void ALDrawLinkPropImp_Destroy(ALDrawLinkPropImp* self) {
    self->vtable = ALDrawLinkPropImp_DeadVtable();
    ALProp_BaseDtor(self);
}

// ── ALDrawPrioOffsetPropImp (the priority-offset property) ──────────────────
// The screen-relative reference selection (shared by GetValueCopy / SetValue,
// 0x25e5d4-0x25e612 / 0x25eaf0-0x25eb3a):
//   val = (u16)holder->prio16 << 4
//   if   (val <  max - base)   ref = screen->refLow        (0x6c)
//   elif (val <  max)          ref = screen->refMid - base (0x70 - base)
//   elif (val <= max + base)   ref = screen->refMid        (0x70)
//   else                       ref = (max+base) + round((0xff000-(max+base))/2)
static int32_t alDrawPrioOffsetRef(const ALDrawPrioHolder* h, int32_t val) {
    const ALDrawScreen* s = h->screen;
    if (val < s->prioMax - s->prioBase) return s->refLow;
    if (val < s->prioMax) return s->refMid - s->prioBase;
    if (val <= s->prioMax + s->prioBase) return s->refMid;
    int32_t half = 0xff000 - (s->prioMax + s->prioBase);
    half += half >> 31;  // round-toward-zero for the /2
    return s->prioMax + s->prioBase + (half >> 1);
}
// GetValueCopy (0x25e5cc): *out = (float)(val - ref) / 4096.
inline ALDrawPrioOffsetPropImp* ALDrawPrioOffsetPropImp_GetValueCopy(
    ALDrawPrioOffsetPropImp* self, ALDrawPropSet* ps, float* out) {
    const ALDrawPrioHolder* h =
        reinterpret_cast<const ALDrawPrioHolder*>(ps->holder);
    const int32_t val = static_cast<int32_t>(static_cast<uint32_t>(
        h->prio16) << 4);
    const int32_t ref = alDrawPrioOffsetRef(h, val);
    *out = static_cast<float>(val - ref) / 4096.0f;
    return self;
}
// SetValue (0x25ead0): ps->vtable[101](ps, &v), v = ref + (int32)(*in * 4096).
inline void ALDrawPrioOffsetPropImp_SetValue(
    ALDrawPrioOffsetPropImp* self, ALDrawPropSet* ps, const float* in) {
    (void)self;
    const ALDrawPrioHolder* h =
        reinterpret_cast<const ALDrawPrioHolder*>(ps->holder);
    const int32_t val = static_cast<int32_t>(static_cast<uint32_t>(
        h->prio16) << 4);
    const int32_t ref = alDrawPrioOffsetRef(h, val);
    int32_t v = ref + static_cast<int32_t>(*in * 4096.0f);
    VFuncO<void (*)(ALDrawPropSet*, int32_t*)>(ps->vtable, 0x194 / 4)(ps, &v);
}
// ~ALDrawPrioOffsetPropImp (0x25bed4): install the dead vtable, then the base
// dtor.
inline void ALDrawPrioOffsetPropImp_Destroy(ALDrawPrioOffsetPropImp* self) {
    self->vtable = ALDrawPrioOffsetPropImp_DeadVtable();
    ALProp_BaseDtor(self);
}

}}}  // namespace dgf::gfx::al
