// menu_alias_atlas.h - the menu packs' texture replacement of the original: ReplaceUsMenuTexture (0x21401c), ReplaceFjMenuTexture
// (0x2140b4) and ReplaceLectTexture (0x214108), called by __init_fj (0x1ef4d0) and __readok (0x1c6e70) right after CreateALTexture of
// the pack (Ghidra and Binary Ninja agree on all five).  Each walks a table of {pack slot, texture resource id} records and calls
//   SetALTexture(TXM_HEAD of the slot, ALTextureImp::CreateTry(resource id)'s ALTexture)
// which writes TextureMap[head] = the texture; sortSprite (0x1b1350) resolves a sprite's head through GetALTexture (TextureMap), so
// every sprite made from such a head draws the replacement texture, not the pack's own page:
//   US pack  (menu_mem_us.dat, CD file 0x15):  69 records at 0x43269c .. 0x4328c0 (the end word is -1)
//   FJ pack  (menu_mem_fj.dat, CD file 0x16):  1 record at 0x4328c8 (slot 257)
//   Lect     (lect_mem.dat):                   2 records at 0x4328d8 (slots 2 and 3)
// The resource ids (0x51xxxx) belong to the children of two ALTX files, found by ALTextureImp::CreateDirectTry (0x299fe4) through the
// ALShareList of the children that ALTextureAtxLoader::Load (0x328240) registers: 0x510001..0x510021 are the 33 photographs
// of Data/DiaThumb.atx (a 512x160 sheet, the line / train thumbnails of the diagram list), 0x510100..0x510128 the 41 children of
// Data/OptionMenu.atx (a 512x424 sheet: the controller pictures, the save / load icons and the 32 train / diagram name plates of
// the route-select page, "E231系500番台" ...).  MenuQueue (0x1ef691) creates both with ALTextureImp::CreateTry(name).
//
// What a replaced head draws (ALSpriteDrawGLES::Draw 0x389010, DALSpriteDraw 0x19ccd8 / CreateGetPatternNo 0x19cb78): the texture is
// an ALTextureChildImp with a resource id (ALTextureImp::SetID, impl +8; the loader sets it).  DALSpriteDraw only makes a pattern
// from the sprite's (x, y, w, h) for a texture whose id is 0 (the pack's own pages), so a child keeps pattern 0 = its bounds
// rectangle (x, y, w, h in the sheet); the quad is w x h with its top-left at the sprite position minus the pivot P = (the child's
// centre point + the sprite's vec28 = the record's +0x54 / +0x58), uv = (bounds + ALTextureImp::UVOffset = -0.5) / the sheet size.
// The head's own width / height (the pack page, e.g. 128 x 22 for the 32 plate slots) still size the sprite record (entrySprite),
// but not the quad.
#pragma once

#include "../assets/altx_atlas.h"
#include "com_mem_registry.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace dgf {
namespace menualias {

struct Rec {
    int32_t slot;     // the pack slot (the TXM head index)
    uint32_t id;      // the texture resource id (ALTextureImp::SetID of the ALTX child)
};

// ReplaceUsMenuTexture 0x21401c: the records at 0x43269c (the loop starts with slot 0x169 = 361, then reads each next slot from the
// previous record's second word); the table ends with -1 at 0x4328c0.
inline constexpr Rec kUsRecs[] = {
    {361, 0x510001}, {362, 0x510002}, {363, 0x510003}, {364, 0x510004},
    {365, 0x510005}, {366, 0x510006}, {367, 0x510007}, {368, 0x510008},
    {634, 0x510009}, {635, 0x51000a}, {636, 0x51000b}, {637, 0x51000c},
    {638, 0x51000d}, {655, 0x510021}, {656, 0x51000f}, {657, 0x510010},
    {658, 0x510011}, {659, 0x510012}, {660, 0x510013}, {661, 0x510014},
    {662, 0x510015}, {663, 0x510016}, {664, 0x510017}, {665, 0x510018},
    {666, 0x510019}, {667, 0x51001a}, {668, 0x51001b}, {669, 0x51001c},
    {670, 0x51001d}, {703, 0x51001e}, {704, 0x51001f}, {705, 0x510020},
    {476, 0x510101}, {477, 0x510102}, {495, 0x510105}, {496, 0x510104},
    {497, 0x510106}, {291, 0x510109}, {292, 0x51010a}, {293, 0x51010b},
    {294, 0x51010c}, {295, 0x51010d}, {296, 0x51010e}, {297, 0x51010f},
    {298, 0x510110}, {299, 0x510111}, {300, 0x510112}, {301, 0x510113},
    {302, 0x510114}, {303, 0x510115}, {304, 0x510116}, {305, 0x510117},
    {306, 0x510118}, {307, 0x510119}, {308, 0x51011a}, {309, 0x51011b},
    {310, 0x51011c}, {311, 0x51011d}, {312, 0x51011e}, {313, 0x51011f},
    {314, 0x510120}, {315, 0x510121}, {316, 0x510122}, {317, 0x510123},
    {318, 0x510124}, {319, 0x510125}, {320, 0x510126}, {321, 0x510127},
    {322, 0x510128},
};
inline constexpr size_t kUsRecCount = sizeof(kUsRecs) / sizeof(kUsRecs[0]);
static_assert(kUsRecCount == 69, "the original's table holds 69 records (0x43269c .. 0x4328c0)");

// ReplaceFjMenuTexture 0x2140b4: the record at 0x4328c8 {0x101, 0x510100} (the end -1 at 0x4328d0).
inline constexpr Rec kFjRecs[] = {{257, 0x510100}};
// ReplaceLectTexture 0x214108: the records at 0x4328d8 {2, 0x510107}, {3, 0x510108} (the end -1 at 0x4328e8).
inline constexpr Rec kLectRecs[] = {{2, 0x510107}, {3, 0x510108}};

// The loaded .atx textures: the original's ALShareList of ALTextureImp, searched by resource id (CreateDirectTry 0x299fe4).
struct Pool {
    struct Item {
        const AltxAtlas* atlas = nullptr;
        uintptr_t gl = 0;               // the GL name of the shared sheet
    };
    std::vector<Item> items;
    bool find(uint32_t id, const Item*& item, const AltxChild*& child) const {
        for (const auto& it : items) {
            if (!it.atlas) continue;
            if (const AltxChild* c = it.atlas->find(id)) {
                item = &it;
                child = c;
                return true;
            }
        }
        return false;
    }
};

// The unique handle of a child texture: the sort drain carries one 32-bit texture handle per sprite (s_sortTexResolve returns the
// registry's gl), and many children share one GL sheet, so each child entry is keyed by its own handle (never a real GL name:
// those are small integers) and names the sheet in atlasGl.
inline constexpr uintptr_t kChildHandleBase = 0x70000000u;
inline uintptr_t& childHandleCounter() {
    static uintptr_t n = 0;
    return n;
}

// SetALTexture(head, child texture): the registry entry of `head` becomes the child's (the sheet, the bounds, the centre).
// Returns false when the child has no bounds rectangle.
inline bool bindChild(const void* head, const Pool::Item& item, const AltxChild& child) {
    if (!head || child.bounds.empty()) return false;
    gfx::ComMemTexEntry e;
    e.gl = kChildHandleBase + childHandleCounter()++;
    e.atlasGl = item.gl;
    e.child = true;
    e.w = item.atlas->width;
    e.h = item.atlas->height;
    e.rx = child.bounds[0].x;                 // pattern 0 = bounds[0] (CreateGetPatternNo 0x19cb78 / the DALSpriteDraw default)
    e.ry = child.bounds[0].y;
    e.rw = child.bounds[0].w;
    e.rh = child.bounds[0].h;
    e.cx = child.centerX(0);                  // ALTextureImp::GetCenterX / GetCenterY (0x29a594 family)
    e.cy = child.centerY(0);
    gfx::comMemTexRegistry()[head] = e;
    return true;
}

// ALSpriteDrawGLES::Draw (0x389010): the quad of a child texture is placed at -P from the node position, P = (the child's centre
// point + the draw's vec28), scaled by the node scale. vec28 is the sprite record's +0x54 / +0x58 (DALSpriteExecCommand +0x18 /
// +0x1c = SpriteCommand cropW / cropH). Units: the sprite's own (SpBase) units, before the canvas scale.
struct Pivot {
    float x, y;
};
inline Pivot childPivot(const gfx::ComMemTexEntry& e, float cropW, float cropH, float scaleX, float scaleY) {
    return {(static_cast<float>(e.cx) + cropW) * scaleX, (static_cast<float>(e.cy) + cropH) * scaleY};
}
// The uv rectangle of pattern 0: (bounds + ALTextureImp::UVOffset) / the sheet size (Draw 0x389010: invW * (x + UVOffset) ..
// invW * (x + w + UVOffset)); uvOffset = -0.5 (ALMain 0x198ccc). v grows downwards (the first sheet row).
struct Uv {
    float u0, v0, u1, v1;
};
inline Uv childUv(const gfx::ComMemTexEntry& e, float uvOffset) {
    const float tw = static_cast<float>(e.w), th = static_cast<float>(e.h);
    return {(static_cast<float>(e.rx) + uvOffset) / tw, (static_cast<float>(e.ry) + uvOffset) / th,
            (static_cast<float>(e.rx + e.rw) + uvOffset) / tw, (static_cast<float>(e.ry + e.rh) + uvOffset) / th};
}

// One Replace*Texture call: `headOf(slot)` is the pack's head of that slot (null when the pack has no such slot).
// Returns the number of heads bound.
inline size_t bindRecords(const Rec* recs, size_t n, const Pool& pool, const std::function<const void*(int)>& headOf) {
    size_t bound = 0;
    for (size_t i = 0; i < n; ++i) {
        const Pool::Item* item = nullptr;
        const AltxChild* child = nullptr;
        if (!pool.find(recs[i].id, item, child)) continue;
        if (bindChild(headOf(recs[i].slot), *item, *child)) ++bound;
    }
    return bound;
}

}  // namespace menualias
}  // namespace dgf
