// src/graphics/al_texture.h — the ALTexture / ALTextureImp scene-graph objects
// for the model draw chain (the 4 DALModel* functions).
//
// The original is a 32-bit ARM binary (A-Plan's Aria / "Aqualead" retained-mode
// engine, class prefix `AL`). The structs here are re-implemented 64-bit; the
// 32-bit field offsets are kept in comments so the mapping is auditable. What
// is preserved byte-exactly is the BEHAVIOUR of the methods the 4 DALModel*
// functions call (the exact sequence of operations and their arguments) — see
// dal_model.h and tests/gfx_dal_model_*_test.cpp.
//
// ── Namespacing ──────────────────────────────────────────────────────────────
// All types live in dgf::gfx::al, isolated from the pre-existing object_exec.h
// / scene.h types (which stay in dgf::gfx / dgf::gfx::scene). dal_model.h
// references these as al::ALTexture, al::ALTextureImp, al::TexResult, etc.
//
// Source of truth: Ghidra program `dgf` (verified against the disassembly of
// DALModelExecCommand @ 0x19be54).
//   ALTextureImp::CreateTry  @ 0x29a130  (stream-tied loader; a direct call)
//   ALTextureImp::IsUseAlpha @ 0x29a5b4
//     -> return ((byte)this[0x28] & 0x7f) >> 6;   // bit 6 (0x40) of byte @+0x28
//
// The texture is a two-level object: an outer "result" (from CreateTry) whose
// texture wrapper (T0) is at +0x40 (lazy load = result->vtable[0]); the T0's
// imp lives at T0+0x04 (the imp's id at imp+0x08, the alpha byte at +0x28).
// ExecCommand's per-texture "finalize" call is T0->vtable[2](T0) — on the T0,
// not the imp. The model-level SetTexture (ModelMat vtable[20]) takes the imp.
//
// Porting conventions (matching object_exec.h / scene.h):
//   * 64-bit struct views, 32-bit offsets in comments.
//   * VTABLE calls go through VFuncO (slot = byteOff/4) — see dal_model.h.
//   * STATIC / free AL functions are SEAMS: declared here, defined by the host
//     or the byte-exact test.
//
// ── UNBOUND in the host (not a live renderer) ───────────────────────────────
// The seams (CreateTry) have no host definition yet; only the byte-exact test
// defines them. dal_model.h is not wired into main.cpp.

#pragma once

#include <cstdint>
#include <cstddef>

namespace dgf {
namespace gfx {
namespace al {

// ALTextureImp — the concrete texture implementation (the original's T0+0x04).
//   vtable   @0x00 — the imp's vtable (distinct from the T0's).
//   id       @0x08 — the texture ID (compared by ExecCommand's texID path).
//   flagByte @0x28 — bit 6 (0x40) = IsUseAlpha.
struct ALTextureImp {
    const void* vtable;    // @0x00
    uint32_t    id;        // @0x08
    uint8_t     flagByte;  // @0x28 (bit 0x40 => use alpha)
    // ALTextureImp::IsUseAlpha — bit 6 of the byte at +0x28 (0x29a5b4).
    uint32_t IsUseAlpha() const { return (flagByte & 0x40u) >> 6; }
};

// ALTexture (T0) — the texture wrapper. The imp lives at +0x04; the "finalize"
// call ExecCommand makes after a texture change is vtable[2](T0).
struct ALTexture {
    const void*   vtable;  // @0x00 (finalize at slot 2)
    ALTextureImp* imp;     // @+0x04 (the imp)
};

// TexResult — the ALTextureImp::CreateTry result. The texture (T0) is at +0x40;
// the lazy load is vtable[0].
struct TexResult {
    const void*  vtable;   // @0x00 (lazy load at slot 0)
    ALTexture*   texture;  // @+0x40 (the T0)
};

// ── Seams (declared here; defined in the host or the byte-exact test) ───────
// ALTextureImp::CreateTry(texID) — create/look up a texture by ID (direct call
// 0x29a130). The original is stream-tied (ALStreamImp + TextureLoader registry
// + ALImageImp fallback); the port flattens that to a single-arg seam returning
// the result (texture may be null for a not-ready texture, lazy-loaded via
// vtable[0], or a shared dummy imp when still null).
inline TexResult* ALTextureImp_CreateTry(uint32_t texID);

}}}  // namespace dgf::gfx::al
