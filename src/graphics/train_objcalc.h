// src/graphics/train_objcalc.h — the train-object world-matrix compute + frustum
// cull (L4), ported byte-exact from the original ARM game.
//
// Two functions:
//   * `calccoord`   — the original's `__calccoord` (0x200878). The recursive
//     parent world-matrix compute. Returns (computedFlag & 0xc) != 0.
//   * `objCalcCoord` — the original's `objCalcCoord` (0x200ff0). The full
//     per-object compute: local matrix + world matrix + (flag bit 28) screen
//     bbox clip + PdbCheckBound frustum cull. Returns the cull result (>=0 in,
//     ==1 cull, <0 out, 0xffffffff no-cull-data).
//
// Source of truth: Ghidra program `dgf` — `objCalcCoord` @ 0x200ff0 and
// `__calccoord` @ 0x200878 (full decompiles, confirmed 2026-08-24). The +0xc0
// function pointer is `__rotmatrix_XYZ` (0x200828), resolved 2026-08-24.
//
// ── THE LOCAL-MATRIX COMPUTE (shared by both) ───────────────────────────────
// If (computedFlag bit 3) is set: skip (the local matrix is already computed).
// Else:
//   - If parent != 0: calccoord(parent) (recursively compute the parent).
//   - If (computedFlag & 3) == 0: skip the local-matrix rebuild (just load the
//     flag word).
//   - Else:
//     - If (flags & 0x02000000) (bit 25 set): VIEW-MATRIX PATH:
//         m = copy(viewMatrix); rotMatrixXYZ(m, +0x10); t = transpose(m);
//         local = t with the 2nd column (Y) negated; normalize the 3 columns;
//         if scale != (1,1,1): ttScaleMatrix(local, scale);
//         SetTranslation(local, +0x30); computedFlag = (computedFlag & ~3) | 4.
//     - Else if (flags & 0x00800000) == 0 (bit 23 clear): UNIT PATH:
//         - If (computedFlag bit 31 set): m = Unit(); rotMatrixXYZ(m, +0x10);
//           if scale != (1,1,1): ttScaleMatrix; SetTranslation;
//           computedFlag = computedFlag (no clear of bits 0,1).
//         - Else if (computedFlag bit 30 set): SetTranslation only;
//           computedFlag = computedFlag.
//         computedFlag = (computedFlag & ~3) | 4.
//
// ── THE WORLD-MATRIX BLOCK (shared by both) ─────────────────────────────────
// If (computedFlag bit 29) OR (parent returned 1):
//   - Copy +0x50..+0x7f -> +0x80..+0xaf (the local matrix into the world slot).
//   - If parent != 0:
//     - objCalcCoord: if (flags & 0x02000000) == 0 (bit 25 clear): world =
//       parent->world * world (d==b alias — the RHS is copied to avoid the
//       alias corruption); else TRANSLATION-ONLY: SetTranslation(local,
//       parent's world translation); world translation += local translation.
//     - calccoord: if (flags & 0x02000000) (bit 25 set): TRANSLATION-ONLY;
//       else world = parent->world * world. (Same condition, reversed order —
//       the mask is reconfirmed against the exact instruction before the two
//       are merged; see the research note.)
//   - computedFlag |= 8.
//
// ── THE SCREEN-BBOX BLOCK (objCalcCoord only) ───────────────────────────────
// If (flags & 0x10000000) (bit 28 set):
//   - m44 = proj * world (mulMatrix44_34).
//   - sceVu0RotTransPers(+0xb0, m44, ORIGIN, 0) — project the origin. The
//     input vector is a function-local static `__getlocalpoint(_objctl*)::pnt`
//     initialized to (0,0,0) by the C++ static-init guard (confirmed from the
//     full decomp 2026-08-24; matches UNRESOLVED_ITEMS lines 4653-4655, which
//     record the call as `..., {0,0,0}, 0`). The origin (0,0,0) in local space
//     maps to the object's world origin under proj*world.
//   - +0xbc = 0.
//   - x' = (+0xb0 >> 4) - 0x6c0; y' = (+0xb4 >> 3) - 0xf20.
//   - +0xb0 = x'; +0xb4 = y'.
//   - EXACT clamp (from the decomp's control flow):
//       if (x' < -0x3ff) { +0xbc=1; +0xb0=0xfffffc00;
//           if (y' > -0x400) { if (y' > 0x3ff) { +0xb4=0x400; +0xbc=1; } }
//           else { +0xbc=1; +0xb4=0xfffffc00; } }
//       else { if (x' > 0x3ff) { +0xb0=0x400; +0xbc=1; }
//           if (y' < -0x3ff) { +0xbc=1; +0xb4=0xfffffc00; }
//           else { if (y' > 0x3ff) { +0xb4=0x400; +0xbc=1; } } }
//   - If +0xb8 < 0 or +0xb8 > 0xffffff: +0xb8 = 0xffffff; +0xbc = 1.
//
// ── THE CULL (objCalcCoord only) ────────────────────────────────────────────
// If +0xd4 != 0 and +0xd8 != 0:
//   - If +0xe4 == 0 (no sub-object array):
//       bound = +0xdc; if bound == 0xfffffffe: bound = PdbCheckBound(win,
//       +0x80, +0xd8); +0xdc = bound; flags = (flags & 0xfffffff8) | (bound<0?1
//       : bound==1?2 : 4).
//   - Else (sub-object array, word-indexed like TrainObjCtl):
//       bound = sub[0x37]; if bound == 0xfffffffe: bound = PdbCheckBound(
//       sub[1], sub+0x20 (world matrix), sub[0x36] (DAT_HEAD*)); sub[0x37] =
//       bound; sub[0] = (sub[0] & 0xfffffff8) | (bound<0?1:bound==1?2:4).
//   - If bound >= 0: return bound.
// Return 0xffffffff.
//
// INPUT SEAMS. The original reads the window group (+0x04) to get the camera
// (view matrix at win+0x14+0x30, projection at win+0x14+0x70), reads the parent
// object (+0xe0, a raw 32-bit _objctl* handle), reads the sub-object array
// (+0xe4, a raw 32-bit handle), and calls PdbCheckBound (the frustum cull).
// This port reads them from the seam functions below, which the reimplementation
// provides. The 32-bit handles (parent, subObjArray) are NEVER dereferenced
// directly — the reimplementation maps them to host pointers via the resolvers.

#pragma once

#include <cstdint>
#include "math.h"
#include "train_objctl.h"

namespace dgf {
namespace gfx {

// ── Input seams ─────────────────────────────────────────────────────────────
// The camera matrices (the original's H_WIN+0x14 camera: view at +0x30,
// projection at +0x70).
struct CameraMatrices {
    ALMatrix  view;  // camera+0x30 (the view matrix, 3x4)
    ALMatrix44 proj; // camera+0x70 (the projection matrix, 4x4)
};

// Seam: the reimplementation provides this. Returns the camera matrices for
// the window group (the original's WgpGetWin0(hWinGroup) + camera access at
// win+0x14). The returned reference must stay valid for the duration of the
// objCalcCoord/calccoord call.
const CameraMatrices& wgpGetCamera(uint32_t hWinGroup);

// Seam: the reimplementation provides this. The frustum cull (the original's
// PdbCheckBound). Returns <0 (out of bounds), ==1 (cull), >=0 (in bounds).
// The worldMatrix is the object's world matrix (the +0x80 slot); datPtr is the
// DAT_HEAD* (the +0xd8 slot) for the bounding volume.
int pdbCheckBound(uint32_t hWinGroup, const ALMatrix& worldMatrix, uint32_t datPtr);

// Seam: the reimplementation provides this. Resolves a 32-bit _objctl* handle
// (the original's raw pointer, stored in TrainObjCtl::parent) to a host
// TrainObjCtl* (or nullptr if the handle is 0 / unmapped). The reimplementation
// maps the original's 32-bit address space to its host allocation. NEVER
// reinterpret_cast the raw handle — on a 64-bit host it truncates/invalidates
// the pointer.
TrainObjCtl* resolveObj(uint32_t handle);

// Seam: the reimplementation provides this. Resolves a 32-bit sub-object-array
// handle (the original's raw pointer, stored in TrainObjCtl::subObjArray) to a
// host uint32_t* (word-indexed sub-object array, same layout as TrainObjCtl)
// or nullptr if the handle is 0 / unmapped.
uint32_t* resolveSubArray(uint32_t handle);

// The +0xc0 function: `__rotmatrix_XYZ` (0x200828). Rotate m in place by the
// euler angles in v (X, then Y, then Z; each applied only if non-zero). The
// original's argument order is (m, v); the sceVu0RotMatrix* calls are
// (rad, d, s) with d==s==m (in place).
inline void rotMatrixXYZ(ALMatrix& m, const ALVector& v) {
    if (v.x != 0.0f) sceVu0RotMatrixX(v.x, m, m);
    if (v.y != 0.0f) sceVu0RotMatrixY(v.y, m, m);
    if (v.z != 0.0f) sceVu0RotMatrixZ(v.z, m, m);
}

// ALMatrixImp::SetTranslation (3x4): set the translation column (m[r][3]).
// The original's `ALMatrixImp::SetTranslation` (0x287f7c) sets only the
// translation column (not the diagonal).
inline void setTranslation34(ALMatrix& m, const ALVector& v) {
    m.m[0][3] = v.x;
    m.m[1][3] = v.y;
    m.m[2][3] = v.z;
}

// The shared local-matrix build (the view-matrix and unit paths), inlined into
// both calccoord and objCalcCoord. Returns the updated computedFlag.
namespace detail {
inline uint32_t buildLocalMatrix(TrainObjCtl& o, uint32_t cf, uint32_t flags) {
    ALMatrix& local = *reinterpret_cast<ALMatrix*>(o.localMatrix);
    if ((int)(flags << 6) < 0) {
        // VIEW-MATRIX PATH (flags bit 25 set): local = transpose(view *
        // rot(euler)) with the Y column negated, normalized, scaled, translated.
        const CameraMatrices& cam = wgpGetCamera(o.hWinGroup);
        ALMatrix m;
        sceVu0CopyMatrix(m, cam.view);
        rotMatrixXYZ(m, *reinterpret_cast<const ALVector*>(o.v));
        ALMatrix t;
        sceVu0TransposeMatrix(t, m);
        local.m[0][0] = t.m[0][0]; local.m[0][1] = -t.m[0][1]; local.m[0][2] = t.m[0][2];
        local.m[1][0] = t.m[1][0]; local.m[1][1] = -t.m[1][1]; local.m[1][2] = t.m[1][2];
        local.m[2][0] = t.m[2][0]; local.m[2][1] = -t.m[2][1]; local.m[2][2] = t.m[2][2];
        ALVector c0{local.m[0][0], local.m[1][0], local.m[2][0]};
        ALVector n0;
        sceVu0Normalize(n0, c0);
        local.m[0][0] = n0.x; local.m[1][0] = n0.y; local.m[2][0] = n0.z;
        ALVector c1{local.m[0][1], local.m[1][1], local.m[2][1]};
        ALVector n1;
        sceVu0Normalize(n1, c1);
        local.m[0][1] = n1.x; local.m[1][1] = n1.y; local.m[2][1] = n1.z;
        ALVector c2{local.m[0][2], local.m[1][2], local.m[2][2]};
        ALVector n2;
        sceVu0Normalize(n2, c2);
        local.m[0][2] = n2.x; local.m[1][2] = n2.y; local.m[2][2] = n2.z;
        if (o.scale[0] != 1.0f || o.scale[1] != 1.0f || o.scale[2] != 1.0f) {
            ttScaleMatrix(local, *reinterpret_cast<const ALVector*>(o.scale));
        }
        setTranslation34(local, *reinterpret_cast<const ALVector*>(o.trans));
        return o.computedFlag & 0xfffffffc;
    }
    if ((int)(flags << 8) > -1) {
        // UNIT PATH (flags bit 23 clear).
        if ((int)(cf << 0x1f) < 0) {
            // computedFlag bit 31 set: Unit + rot.
            sceVu0UnitMatrix(local);
            rotMatrixXYZ(local, *reinterpret_cast<const ALVector*>(o.v));
            if (o.scale[0] != 1.0f || o.scale[1] != 1.0f || o.scale[2] != 1.0f) {
                ttScaleMatrix(local, *reinterpret_cast<const ALVector*>(o.scale));
            }
            setTranslation34(local, *reinterpret_cast<const ALVector*>(o.trans));
            cf = o.computedFlag;
        } else if ((int)(cf << 0x1e) < 0) {
            // computedFlag bit 30 set: translation-only.
            setTranslation34(local, *reinterpret_cast<const ALVector*>(o.trans));
            cf = o.computedFlag;
        }
        return cf & 0xfffffffc;
    }
    // No local-matrix rebuild (flags bit 23 set and bit 25 clear): cf is
    // unchanged (the decomp only clears bits 0,1 inside the view/unit branches).
    return cf;
}

// The shared world-matrix block. `transOnlyIfBit25Set` selects which flags
// bit-25 state picks the translation-only path: true = bit-25-SET ->
// translation-only (else multiply); false = bit-25-CLEAR -> translation-only
// (else multiply). Both decompiles show bit-25-SET -> translation-only, so
// both callers pass true — but the parameter is kept so the two can diverge
// if the exact instruction reconfirms a different mask (see the research note).
inline void buildWorldMatrix(TrainObjCtl& o, uint32_t cf, int parentRet,
                             bool transOnlyIfBit25Set) {
    if ((int)(cf << 0x1d) < 0 || parentRet == 1) {
        ALMatrix& world = *reinterpret_cast<ALMatrix*>(o.worldMatrix);
        uint32_t parentHandle = o.parent;
        for (int i = 0; i < 12; ++i) o.worldMatrix[i] = o.localMatrix[i];
        if (parentHandle != 0) {
            TrainObjCtl* p = resolveObj(parentHandle);
            if (p != nullptr) {
                const bool bit25Set = (o.flags & 0x02000000u) != 0;
                const bool transOnly = transOnlyIfBit25Set ? bit25Set : !bit25Set;
                if (transOnly) {
                    ALVector pt{p->worldMatrix[3], p->worldMatrix[7], p->worldMatrix[11]};
                    setTranslation34(*reinterpret_cast<ALMatrix*>(o.localMatrix), pt);
                    o.worldMatrix[3]  = o.worldMatrix[3]  + o.localMatrix[3];
                    o.worldMatrix[7]  = o.worldMatrix[7]  + o.localMatrix[7];
                    o.worldMatrix[11] = o.worldMatrix[11] + o.localMatrix[11];
                } else {
                    // world = parent->world * world (d==b alias — copy the RHS).
                    ALMatrix worldCopy = world;
                    sceVu0MulMatrix(world, *reinterpret_cast<const ALMatrix*>(p->worldMatrix),
                                    worldCopy);
                }
            }
        }
        o.computedFlag = cf | 8;
    }
}
}  // namespace detail

// ── __calccoord (0x200878): the recursive parent world-matrix compute ──────
// Returns (computedFlag & 0xc) != 0. Ported separately from objCalcCoord (the
// world-branch mask is reconfirmed against the exact instruction before the
// two are merged — see the research note).
inline bool calccoord(TrainObjCtl& o) {
    uint32_t cf = o.computedFlag;
    if ((int)(cf << 0x1c) > -1) {  // computedFlag bit 3 NOT set: compute.
        int parentRet = 0;
        if (o.parent != 0) {
            TrainObjCtl* p = resolveObj(o.parent);
            if (p != nullptr) {
                parentRet = calccoord(*p) ? 1 : 0;
            }
            cf = o.computedFlag;
        }
        if ((cf & 3) != 0) {
            cf = detail::buildLocalMatrix(o, cf, o.flags);
            cf = cf | 4;
            o.computedFlag = cf;
        }
        // calccoord: bit 25 SET -> translation-only, else multiply (decomp).
        detail::buildWorldMatrix(o, cf, parentRet, /*transOnlyIfBit25Set=*/true);
        cf = o.computedFlag;  // reload: buildWorldMatrix may have set bit 3.
    }
    return (cf & 0xc) != 0;
}

// ── objCalcCoord (0x200ff0): the full world-matrix compute + screen-bbox ────
// + PdbCheckBound cull. Returns the cull result (>=0 in, ==1 cull, <0 out,
// 0xffffffff no-cull-data).
// HANDLE INVARIANT: the handle fields are raw 32-bit values in the original's
// _objctl layout (train_objctl.h stores them as uint32_t). None is ever
// dereferenced directly as a host pointer here:
//   parent      -> resolveObj(handle)        (-> TrainObjCtl*)
//   subObjArray -> resolveSubArray(handle)   (-> uint32_t*)
//   hWinGroup   -> passed raw to wgpGetCamera / pdbCheckBound
//   datPtr      -> passed raw to pdbCheckBound (a data handle, not deref'd)
//   modelPtr    -> only a nonzero render gate (never dereferenced)
// A direct reinterpret_cast on a 64-bit host would zero-extend the 32-bit
// value and read out of bounds. worldMatrix is an inline float[12], not a
// handle, so it is safe to reinterpret.
inline uint32_t objCalcCoord(TrainObjCtl& o) {
    uint32_t cf = o.computedFlag;
    uint32_t flags = o.flags;
    if ((int)(cf << 0x1c) < 0) {
        // computedFlag bit 3 set: skip the local-matrix compute.
        flags = o.flags;
    } else {
        int parentRet = 0;
        if (o.parent != 0) {
            TrainObjCtl* p = resolveObj(o.parent);
            if (p != nullptr) {
                parentRet = calccoord(*p) ? 1 : 0;
            }
            cf = o.computedFlag;
        }
        if ((cf & 3) == 0) {
            flags = o.flags;
        } else {
            cf = detail::buildLocalMatrix(o, cf, o.flags);
            cf = cf | 4;
            o.computedFlag = cf;
            flags = o.flags;
        }
        // objCalcCoord: bit 25 SET -> translation-only, else multiply (decomp).
        detail::buildWorldMatrix(o, cf, parentRet, /*transOnlyIfBit25Set=*/true);
    }
    // SCREEN-BBOX BLOCK (flags bit 28 set).
    if ((flags & 0x10000000u) != 0) {
        const CameraMatrices& cam = wgpGetCamera(o.hWinGroup);
        ALMatrix44 m44;
        mulMatrix44_34(m44, cam.proj, *reinterpret_cast<const ALMatrix*>(o.worldMatrix));
        // The input vector is the origin (0,0,0) — the function-local static
        // `__getlocalpoint(_objctl*)::pnt` (see the header comment).
        static const ALVector kOrigin{0.0f, 0.0f, 0.0f};
        sceVu0RotTransPers(reinterpret_cast<int*>(&o.bboxX), &m44,
                           const_cast<ALVector*>(&kOrigin), 0);
        o.outOfBounds = 0;
        int x = (static_cast<int>(o.bboxX) >> 4) + -0x6c0;
        int y = (static_cast<int>(o.bboxY) >> 3) + -0xf20;
        o.bboxX = static_cast<uint32_t>(x);
        o.bboxY = static_cast<uint32_t>(y);
        // EXACT clamp (from the decomp's control flow).
        if (x < -0x3ff) {
            o.outOfBounds = 1;
            o.bboxX = 0xfffffc00u;
            if (y > -0x400) {
                if (y > 0x3ff) { o.bboxY = 0x400; o.outOfBounds = 1; }
            } else {
                o.outOfBounds = 1;
                o.bboxY = 0xfffffc00u;
            }
        } else {
            if (x > 0x3ff) { o.bboxX = 0x400; o.outOfBounds = 1; }
            if (y < -0x3ff) {
                o.outOfBounds = 1;
                o.bboxY = 0xfffffc00u;
            } else {
                if (y > 0x3ff) { o.bboxY = 0x400; o.outOfBounds = 1; }
            }
        }
        int depth = static_cast<int>(o.bboxDepth);
        if (depth < 0 || depth > 0xffffff) {
            o.bboxDepth = 0xffffff;
            o.outOfBounds = 1;
        }
    }
    // CULL BLOCK.
    if (o.modelPtr != 0 && o.datPtr != 0) {
        uint32_t* subArr = resolveSubArray(o.subObjArray);
        uint32_t bound;
        if (subArr == nullptr) {
            bound = o.bound;
            if (bound == 0xfffffffe) {
                int r = pdbCheckBound(o.hWinGroup,
                                      *reinterpret_cast<const ALMatrix*>(o.worldMatrix),
                                      o.datPtr);
                bound = static_cast<uint32_t>(r);
                o.bound = bound;
                uint32_t f = o.flags & 0xfffffff8u;
                if (static_cast<int>(bound) < 0)      o.flags = f | 1;
                else if (bound == 1)                  { o.flags = f | 2; return 1; }
                else                                  o.flags = f | 4;
            }
        } else {
            bound = subArr[0x37];
            if (bound == 0xfffffffe) {
                int r = pdbCheckBound(subArr[1],
                                      *reinterpret_cast<const ALMatrix*>(subArr + 0x20),
                                      subArr[0x36]);
                bound = static_cast<uint32_t>(r);
                subArr[0x37] = bound;
                uint32_t f = subArr[0] & 0xfffffff8u;
                if (static_cast<int>(bound) < 0)      subArr[0] = f | 1;
                else if (bound == 1)                  { subArr[0] = f | 2; return 1; }
                else                                  subArr[0] = f | 4;
            }
        }
        if (static_cast<int>(bound) > -1) return bound;
    }
    return 0xffffffff;
}

}  // namespace gfx
}  // namespace dgf
