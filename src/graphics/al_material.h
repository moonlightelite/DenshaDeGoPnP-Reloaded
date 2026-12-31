// src/graphics/al_material.h — the ALMaterial scene-graph object for the model
// draw chain (the 4 DALModel* functions).
//
// The original is a 32-bit ARM binary. The struct is re-implemented 64-bit;
// the 32-bit field offsets are kept in comments. The BEHAVIOUR of the methods
// the 4 DALModel* functions call is what is preserved byte-exactly (see
// dal_model.h + tests/gfx_dal_model_*_test.cpp).
//
// Source of truth: Ghidra program `dgf`.
//   ALMaterial::GetTexture @ 0x2a6650
//     // puVar1 = mat[(slot+4)]  (the slot's texture-holder pointer)
//     // if (puVar1[0x10]) return puVar1[0x10];   // holder+0x40 = the texture
//     // (*puVar1)();                             // lazy init (holder->vtable[0])
//     // return puVar1[0x10];
//   ALMaterial::SetTexture @ 0x2a666c
//     // uVar1 = holder ? *(holder+4) : 0;        // texImp
//     // mat->vtable[0x30/4=12](mat, uVar1);       // the virtual setter
//
// ── Namespacing ──────────────────────────────────────────────────────────────
// All types live in dgf::gfx::al, isolated from the pre-existing object_exec.h
// (dgf::gfx: ALMaterial) types. dal_model.h references these as al::ALMaterial.
//
// ALMaterial vtable slots (verified):
//   0x0c/4=3  Begin        0x10/4=4  End
//   0x30/4=12 SetTexture (virtual; arg = texImp)
//   0x3c/4=15 SetMode(bool)
//   0x48/4=18 SetTexMode(u32)
//   0x4c/4=19 SetBlend(u32)

#pragma once

#include <cstdint>
#include <cstddef>
#include "al_texture.h"

namespace dgf {
namespace gfx {
namespace al {

// ALMaterial — material / shader object.
//   vtable   @0x00 — Begin 3, End 4, SetTexture(virtual) 12, SetMode 15,
//                    SetTexMode 18, SetBlend 19.
//   modeWord @0x0c — top nibble (bits 28-31) = flag10 (the colour/scale gate
//                    that DALModelExecCommand's flag50 path rewrites).
//   texture  @0x10 — slot 0's texture-holder pointer (GetTexture reads this).
struct ALMaterial {
    const void*  vtable;    // @0x00
    uint32_t     modeWord;  // @0x0c (top nibble = flag10)
    ALTextureImp* texture;  // @0x10 (slot 0 holder/texture)
};

// ── Seams (declared here; defined in the host or the byte-exact test) ───────
// ALMaterial::GetTexture(mat, slot) — return the slot's texture T0 (lazily
// initialising the holder if null). The original takes the material's ADDRESS
// (ALMaterial**); the port passes the pointer (clean C++). The imp is at
// T0->imp. 0x2a6650.
inline ALTexture* ALMaterial_GetTexture(ALMaterial* mat, uint32_t slot);
// ALMaterial::SetTexture(mat, tex) — set the slot-0 texture from `tex` (the
// original extracts texImp = holder ? *(holder+4) : 0 and calls the virtual
// setter mat->vtable[12](mat, texImp); the port passes the T0 directly).
// 0x2a666c.
inline void ALMaterial_SetTexture(ALMaterial* mat, ALTexture* tex);

}}}  // namespace dgf::gfx::al
