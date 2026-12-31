// com_mem_registry.h — the com_mem texture registry (the shared state for
// the loader/bridge and the sprite-draw consumer, breaking the
// native_ports <-> com_mem_textures include cycle).
//
// The registry: the blob pointer (the tex handle the sprite creations
// carry) -> the entry. gl = 0 = no GL name. The name is made by
// s_comMemUpload (main.cpp:624) inside the context window of the
// registration call (the boot registration, main.cpp:617-619).
#pragma once

#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace dgf {
namespace gfx {

struct ComMemTexEntry {
    uintptr_t gl = 0;             // the GL texture name (0 = pending)
    std::vector<uint8_t> rgba;    // the retained decode (the lazy upload)
    int w = 0, h = 0;
    // Stage 2c: a source region of the texture (rw = 0: none, the record's own rectangle is used). The region's quad sits
    // at the record position plus (ox, oy) in SpBase units and is rw x rh; its UVs are (rx, ry, rw, rh) over (w, h).
    int rx = 0, ry = 0, rw = 0, rh = 0;
    float ox = 0.0f, oy = 0.0f;
    // A child of an ALTX sheet (menu_alias_atlas.h: SetALTexture of a pack head to an ALTextureChildImp): `gl` is then the child's
    // own handle (the sort drain's key), atlasGl the GL name of the shared sheet (w x h), (rx, ry, rw, rh) the child's bounds and
    // (cx, cy) its centre point; the quad is placed by ALSpriteDrawGLES::Draw (0x389010), not by (ox, oy).
    bool child = false;
    uintptr_t atlasGl = 0;
    int cx = 0, cy = 0;
};

inline std::unordered_map<const void*, ComMemTexEntry>& comMemTexRegistry() {
    static std::unordered_map<const void*, ComMemTexEntry> m;
    return m;
}

// The resolve hook: the handle -> the GL texture name (0 = unresolved).
// The main.cpp binds it to the registry lookup; the default returns 0
// (the dummy — never a raw pointer token to GL).
inline uintptr_t (*s_comMemGlResolve)(uint32_t handle) = nullptr;

}  // namespace gfx
}  // namespace dgf
