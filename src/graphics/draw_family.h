// draw_family.h — the DAL draw family (DALSpriteDraw / DALPrimDraw /
// DALModelDraw): the per-object retained-mode draw entry points.
//
// Byte-exact port of the original's draw family, from the Ghidra decompile of
// DALSpriteDraw (0x19ccd8). Each draw call:
//   1. Builds the draw key {screen, tex, rect, scale}.
//   2. Looks the key up in the "retained" map (SpriteMap) for the existing
//      object's node-list, and in the "use" map (UseSpriteMap) for the
//      use-count that indexes that list.
//   3. Reuses an existing object node when the list still has a free slot,
//      else creates a fresh one (ALSpriteImp::Create) and configures it
//      (texture / pattern / sprite-base), appending it to the list.
//   4. Bumps the use-count, SetScale + SetScreen the node, sets the screen's
//      +0x88 draw-flag, and dispatches the node's Draw (vtable slot 0x140/4).
//
// The hash pool (ALHashPool) is the original's open-addressing map with a
// 256-entry directory. The 32-bit directory (SpriteMap+0x20 .. +0x41f) holds,
// per hash byte: 0 = empty, a sign-set word = direct slot (word>>1), a pointer
// = a chain. The port keeps those semantics 64-bit (the layout offsets are
// kept in comments so the mapping is auditable).
//
// The original is 32-bit: its key is 24 bytes {screen(4),tex(4),rect(8),
// scale(8)}. The port widens the two pointers to 64-bit (the reimplementation's
// width), so the key is 32 bytes; the hash/memcmp seams are bound to operate
// over the port's key width. All engine calls are seams, so the control flow
// is auditable and independently testable.

#pragma once

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <vector>

namespace dgf::gfx::drawfamily {

// Host pointer width in bytes: 4 on 32-bit (x86-32 / armhf — matching the
// original N-Gage ABI), 8 on 64-bit. Every pointer-sensitive ABI assert in
// this file is expressed in terms of kPtr so the same source builds for both
// the 32-bit target and a 64-bit host.
inline constexpr size_t kPtr = sizeof(void*);

// ── The draw key ─────────────────────────────────────────────────────────────
// The original (32-bit) key is 24 bytes: {screen(4), tex(4), rect(8),
// scale(8)}. The port widens the two pointers to 64-bit (the host's width),
// so the key is 32 bytes. Layout (64-bit): screen@0, tex@8, rect@0x10,
// scale@0x18.
struct DrawKey {
    uintptr_t   screen;   // @0x00
    uintptr_t   tex;      // @0x08
    float       rect[2];  // @0x10 — ALXYWH (the 8-byte rect the key carries)
    float       scale[2]; // @0x18 — ALVector2 (scaleX, scaleY)
    static constexpr size_t kSize = 2 * kPtr + 16;
    const uint8_t* bytes() const { return reinterpret_cast<const uint8_t*>(this); }
};
static_assert(sizeof(DrawKey) == 2 * kPtr + 16,
              "DrawKey = {screen,tex} (2 ptrs) + rect(8) + scale(8)");

// The prim-draw key. The original (32-bit) key is 32 bytes: {screen(4),
// scale(8), point(16 = 8 shorts), primType(4)}. The port widens the screen
// pointer to 64-bit, so the key is 36 bytes (8 + 8 + 16 + 4). It is packed
// (no tail padding) so the byte image the hash / memcmp walk is exactly the
// 36-byte port key — the pointer is preserved in full, never truncated.
struct PrimKey {
    uintptr_t   screen;    // @0x00
    float       scale[2];  // @0x08
    int16_t     point[8];  // @0x10 — the ALPoint (8 shorts) the prim carries
    int32_t     primType;  // @0x20 — DALPrimType
    static constexpr size_t kSize = kPtr + 28;
    const uint8_t* bytes() const { return reinterpret_cast<const uint8_t*>(this); };
} __attribute__((packed));
static_assert(sizeof(PrimKey) == kPtr + 28,
              "PrimKey = {screen}(1 ptr) + scale(8) + point(16) + primType(4)");
static_assert(offsetof(PrimKey, screen)   == 0,        "screen @ 0");
static_assert(offsetof(PrimKey, scale)    == kPtr,     "scale @ kPtr");
static_assert(offsetof(PrimKey, point)    == kPtr + 8, "point @ kPtr+8");
static_assert(offsetof(PrimKey, primType) == kPtr + 24, "primType @ kPtr+24");

// The per-entry node-list (the original's std::vector<ALNode*> / <ALSprite*>).
using NodeList = std::vector<uintptr_t>;

// ── The hash pool (ALHashPool) ───────────────────────────────────────────────
// 32-bit: entries base @+0x08 (._8_4_), stride @+0x0c (._12_4_ = 0x24), chain
// pool @+0x10 (._16_4_), directory @+0x20..0x41f (256 words), hash-byte store
// @+0x420, size @+0x28 (._28_4_). The port re-implements it 64-bit: the
// directory is 256 u64, entries/chains are vectors, size is a u32.
// Templated on the draw-key type (the sprite/prim/model keys).
template <typename Key>
struct ALHashPool {
    struct Entry {
        Key       key;       // @+0x00
        NodeList  nodes;     // @+0x18 — retained object nodes
        uint32_t  useCount;  // @+0x24 — the use-count (Use*Map entries)
    };
    struct Chain {
        std::vector<uint32_t> slots;  // @+0x08 — slot-index array
        uint32_t count = 0;           // @+0x10
    };
    std::vector<Entry>  entries;       // the entry array
    std::vector<Chain>  chains;        // the chain pool
    uint64_t         buckets[256] = {0};  // the 256-entry directory
    uint32_t         size = 0;            // (._28_4_) entry count

    static constexpr uint64_t kDirect = 0x8000000000000000ULL;  // sign bit
    Entry& entryAt(uint32_t i) { return entries[i]; }
    Chain& chainAt(uint32_t i) { return chains[i]; }
    void reset() {
        entries.clear(); chains.clear(); size = 0;
        for (auto& b : buckets) b = 0;
    }
};

// ── Seams (the engine calls this layer reaches into) ─────────────────────────
// Bound by the host / the byte-exact test. nullptr => the call is skipped.
inline uint32_t   (*s_hash)(const uint8_t*, size_t)        = nullptr;  // ALCalcHash
inline int        (*s_memcmp)(const void*, const void*, size_t) = nullptr;  // ALMemCompare
inline uintptr_t  (*s_createSprite)()                      = nullptr;  // ALSpriteImp::Create
inline uintptr_t  (*s_createPrim)()                        = nullptr;  // ALPrimImp::Create
inline uintptr_t  (*s_assembleTry)(int, uintptr_t, int)    = nullptr;  // ALAssemble::AssembleTry
inline void       (*s_setScale)(uintptr_t, float, float)   = nullptr;  // ALNodeImp::SetScale
inline void       (*s_setScreen)(uintptr_t, uintptr_t)     = nullptr;  // ALNode::SetScreen
inline void       (*s_nodeDraw)(uintptr_t, int)            = nullptr;  // node Draw (vtable+0x140)
inline uint16_t   (*s_createPattern)(uintptr_t, const float*) = nullptr;  // CreateGetPatternNo
inline uint32_t   (*s_texTiled)(uintptr_t)                 = nullptr;  // tex->imp+0x08
inline void       (*s_setTexture)(uintptr_t, uintptr_t, int) = nullptr;  // imp vtable[20]
inline void       (*s_setPattern)(uintptr_t, uint16_t)     = nullptr;  // imp+0x12
inline void       (*s_setSpriteBase)(uintptr_t, uintptr_t) = nullptr;  // imp vtable[79]
inline void       (*s_setScreenFlag)(uintptr_t)            = nullptr;  // screen+0x88 = 1
inline uintptr_t  g_dummyTexImp = 0;   // ALTextureImp::DummyTexImp
inline uintptr_t  g_spBase4     = 0;   // SpBase+4

// ── Prim-draw seams (the ALPrimDraw object at imp+0x70) ─────────────────────
// The receiver of the prim methods (the ALPrimDraw object at imp+0x70).
inline uintptr_t  (*s_primObj)(uintptr_t node) = nullptr;
// Begin: the two vtable calls (30, 31), no args, receiver = the prim object.
inline void       (*s_primBegin1)(uintptr_t primp) = nullptr;
inline void       (*s_primBegin2)(uintptr_t primp) = nullptr;
// End: the vtable call (32), no args.
inline void       (*s_primEnd)(uintptr_t primp) = nullptr;
// AddTriangle(primp, v0, v1, v2, c0, c1, c2, u0, u1, u2) — the original's
// 10-arg shape: 3 ALVector2 vertices (short→float via vcvt.f32.s32 in the
// port), 3 ALColor (4 floats each), 3 ALVector2 UVs (always Zero here).
inline void (*s_primAddTriangle)(uintptr_t primp,
                                 const float v0[2], const float v1[2],
                                 const float v2[2], const float c0[4],
                                 const float c1[4], const float c2[4],
                                 const float u0[2], const float u1[2],
                                 const float u2[2]) = nullptr;
// AddFillRectList(primp, 1, rect, White, One) — rect is 4 floats (the port
// casts the point shorts with vcvt.f32.s32), White/One the engine constants.
inline void (*s_primAddFillRect)(uintptr_t primp, const float rect[4],
                                 const float white[4], const float one[4]) = nullptr;
inline const float* g_whiteColor = nullptr;  // ALColor::White (0x730012dc)
inline const float* g_rectOne    = nullptr;  // ALFRect::One (0x73001324)
static const float k_zeroVec2[2] = {0.0f, 0.0f};  // ALVector2::Zero (0x73003638)

// ── The maps (global singletons; the host binds the real ones) ───────────────
inline ALHashPool<DrawKey>& SpriteMap()   { static ALHashPool<DrawKey> p; return p; }
inline ALHashPool<DrawKey>& UseSpriteMap(){ static ALHashPool<DrawKey> p; return p; }
inline ALHashPool<PrimKey>& PrimMap()     { static ALHashPool<PrimKey> p; return p; }
inline ALHashPool<PrimKey>& UsePrimMap()  { static ALHashPool<PrimKey> p; return p; }
inline ALHashPool<DrawKey>& ModelMap()    { static ALHashPool<DrawKey> p; return p; }
inline ALHashPool<DrawKey>& UseModelMap() { static ALHashPool<DrawKey> p; return p; }

// ── Hash-pool find (byte-exact three-way bucket test) ────────────────────────
// Returns the entry index for `key`, or 0xFFFFFFFF if absent.
template <typename Key>
inline uint32_t poolFind(ALHashPool<Key>& pool, const Key& key) {
    const uint32_t h = s_hash(key.bytes(), Key::kSize) & 0xFFu;
    const uint64_t b = pool.buckets[h];                  // dir @(h+8)*4
    if (b == 0) return 0xFFFFFFFF;                       // empty
    if (b & ALHashPool<Key>::kDirect) {                  // direct slot
        const uint32_t idx = (uint32_t)(b >> 1);
        return s_memcmp(&key, &pool.entryAt(idx).key, Key::kSize) == 0
                   ? idx : 0xFFFFFFFF;
    }
    const auto& c = pool.chainAt((uint32_t)b - 1);       // chain (b = idx+1)
    for (uint32_t i = 0; i < c.count; ++i) {
        const uint32_t idx = c.slots[i];
        if (s_memcmp(&key, &pool.entryAt(idx).key, Key::kSize) == 0)
            return idx;
    }
    return 0xFFFFFFFF;
}

// ── Hash-pool insert (add-or-extend; byte-exact control flow) ────────────────
// Inserts `key` (with `node` / `use`) into the pool; on a bucket collision it
// converts a direct slot to a two-slot chain. Returns the entry index.
template <typename Key>
inline uint32_t poolInsert(ALHashPool<Key>& pool, const Key& key,
                           uintptr_t node, uint32_t use) {
    const uint32_t h = s_hash(key.bytes(), Key::kSize) & 0xFFu;
    const uint64_t b = pool.buckets[h];
    if (b == 0) {
        pool.entries.push_back(typename ALHashPool<Key>::Entry{key, NodeList{node}, use});
        const uint32_t idx = (uint32_t)pool.entries.size() - 1;
        pool.buckets[h] = (idx << 1) | ALHashPool<Key>::kDirect;
        pool.size++;
        return idx;
    }
    if (b & ALHashPool<Key>::kDirect) {
        const uint32_t idx = (uint32_t)(b >> 1);
        if (s_memcmp(&key, &pool.entryAt(idx).key, Key::kSize) == 0) {
            pool.entryAt(idx).nodes.push_back(node);
            pool.entryAt(idx).useCount = use;
            return idx;
        }
        pool.entries.push_back(typename ALHashPool<Key>::Entry{key, NodeList{node}, use});
        const uint32_t nidx = (uint32_t)pool.entries.size() - 1;
        auto& c = pool.chains.emplace_back(typename ALHashPool<Key>::Chain{});
        c.slots = {idx, nidx};
        c.count = 2;
        pool.buckets[h] = (uint64_t)pool.chains.size();  // chain = idx+1
        pool.size++;
        return nidx;
    }
    auto& c = pool.chainAt((uint32_t)b - 1);
    for (uint32_t i = 0; i < c.count; ++i) {
        if (s_memcmp(&key, &pool.entryAt(c.slots[i]).key, Key::kSize) == 0) {
            pool.entryAt(c.slots[i]).nodes.push_back(node);
            pool.entryAt(c.slots[i]).useCount = use;
            return c.slots[i];
        }
    }
    pool.entries.push_back(typename ALHashPool<Key>::Entry{key, NodeList{node}, use});
    const uint32_t nidx = (uint32_t)pool.entries.size() - 1;
    c.slots.push_back(nidx);
    c.count++;
    pool.size++;
    return nidx;
}

// ── Sprite configuration (the create-path setup, byte-exact) ─────────────────
// Sets the texture (imp vtable[20]), the pattern word (imp+0x12) when the tex
// is non-tiled, and the sprite-base (imp vtable[79]).
inline void configureSprite(uintptr_t node, uintptr_t tex, const DrawKey& key) {
    const uintptr_t texImp = (tex != 0) ? tex : g_dummyTexImp;
    if (s_setTexture) s_setTexture(node, texImp, 0);
    if (tex != 0 && s_texTiled && s_texTiled(tex) == 0) {
        const uint16_t pat = s_createPattern(tex, key.rect);
        if (s_setPattern) s_setPattern(node, pat);
    }
    if (s_setSpriteBase) s_setSpriteBase(node, g_spBase4);
}

// ── DALSpriteDraw (0x19ccd8) — the byte-exact port ───────────────────────────
// Returns the object node (the original's ALNode* return). Control flow follows
// the decompile: retained-map lookup, use-map lookup, reuse-or-create,
// use-count bump, SetScale + SetScreen + the +0x88 flag + the node Draw.
inline uintptr_t DALSpriteDraw(uintptr_t screen, uintptr_t tex,
                               const float rect[2], const float scale[2]) {
    DrawKey key{};
    key.screen = screen;
    key.tex    = tex;
    key.rect[0] = rect[0];
    key.rect[1] = rect[1];
    key.scale[0] = scale[0];
    key.scale[1] = scale[1];

    auto& smap = SpriteMap();
    auto& umap = UseSpriteMap();
    const uint32_t sidx = poolFind(smap, key);  // retained index
    const uint32_t uidx = poolFind(umap, key);  // use index

    uintptr_t node = 0;
    if (sidx != 0xFFFFFFFF) {
        auto& entry = smap.entryAt(sidx);
        const uint32_t use = (uidx != 0xFFFFFFFF) ? umap.entryAt(uidx).useCount : 0;
        if (use < entry.nodes.size()) {
            node = entry.nodes[use];                          // reuse a slot
        } else {
            node = s_createSprite();                          // create + config
            configureSprite(node, tex, key);
            entry.nodes.push_back(node);
        }
        if (uidx != 0xFFFFFFFF) umap.entryAt(uidx).useCount = use + 1;
        else poolInsert(umap, key, node, 1);
    } else {
        node = s_createSprite();                              // new entry
        configureSprite(node, tex, key);
        poolInsert(smap, key, node, 0);
        poolInsert(umap, key, node, 1);
    }

    if (s_setScale)  s_setScale(node, scale[0], scale[1]);
    if (s_setScreen) s_setScreen(node, screen);
    if (s_setScreenFlag) s_setScreenFlag(screen);            // screen+0x88 = 1
    if (s_nodeDraw)  s_nodeDraw(node, 1);                    // vtable+0x140
    return node;
}

// ── DALPrimDraw (0x19da24) — the byte-exact port ────────────────────────────
// Original: ALNode* DALPrimDraw(ALScreen*, short* point, int primType,
// ALVector2* scale, ALColor* color) — color is 4 ALColors (used only when
// primType == 2). Control flow per the decompile: PrimMap/UsePrimMap lookups,
// reuse-or-create (ALPrimImp::Create; extend = push into the retained
// node-vector + useCount++), sprite-base (imp vtable[79]) BEFORE the prim
// draw, then the prim draw on the ALPrimDraw object at imp+0x70 (Begin
// vtable[30]/[31] → AddTriangle×2 | AddFillRectList → End vtable[32]), then
// SetScale + SetScreen + node Draw (vtable 0x140). No +0x88 screen flag
// (the sprite draw has one; this does not).
//
// Geometry (derived from the 0x19dcd0-0x19e082 instruction stream; every
// vertex/rect component is a point short via vcvt.f32.s32 = a plain cast):
//   primType 0: Begin; if the point is a rectangle (p4==p0 && p2==p6 &&
//     p1==p3 && p7==p5) → AddFillRectList(1, {p0,p1,p2,p5}, White, One);
//     else AddTriangle×2 white: (p0,p1)(p2,p3)(p6,p7) then (p0,p1)(p4,p5)(p6,p7); End.
//   primType 2: Begin; AddTriangle×2 with color c0..c3 = color[0..15]:
//     (p0,p1)(p2,p3)(p6,p7) colors {c0,c1,c3}, then (p0,p1)(p4,p5)(p6,p7)
//     colors {c0,c2,c3}; End.
//   UVs are always ALVector2::Zero; White = 0x730012dc, One = 0x73001324.
inline uintptr_t DALPrimDraw(uintptr_t screen, const int16_t point[8],
                             int32_t primType, const float scale[2],
                             const float color[16]) {
    PrimKey key{};
    key.screen   = screen;
    key.scale[0] = scale[0];
    key.scale[1] = scale[1];
    for (int i = 0; i < 8; ++i) key.point[i] = point[i];
    key.primType = primType;

    auto& pmap = PrimMap();
    auto& ump  = UsePrimMap();
    const uint32_t pidx = poolFind(pmap, key);
    const uint32_t uidx = poolFind(ump, key);

    uintptr_t node = 0;
    if (pidx != 0xFFFFFFFF) {
        auto& entry = pmap.entryAt(pidx);
        const uint32_t use = (uidx != 0xFFFFFFFF) ? ump.entryAt(uidx).useCount : 0;
        if (use < entry.nodes.size()) {
            node = entry.nodes[use];                          // reuse a slot
        } else {
            node = s_createPrim();                            // extend
            entry.nodes.push_back(node);
        }
        if (uidx != 0xFFFFFFFF) ump.entryAt(uidx).useCount = use + 1;
        else poolInsert(ump, key, node, 1);
    } else {
        node = s_createPrim();                                // new entry
        poolInsert(pmap, key, node, 0);
        poolInsert(ump, key, node, 1);
    }

    // Sprite base (imp vtable[79]) — before the prim draw.
    if (s_setSpriteBase) s_setSpriteBase(node, g_spBase4);

    // The prim draw (only primType 0 and 2 emit geometry).
    if (primType == 0 || primType == 2) {
        const uintptr_t primp = s_primObj ? s_primObj(node) : 0;
        if (s_primBegin1) s_primBegin1(primp);
        if (s_primBegin2) s_primBegin2(primp);
        if (primType == 0) {
            float v0[2] = {(float)point[0], (float)point[1]};
            float v1[2] = {(float)point[2], (float)point[3]};
            float v2[2] = {(float)point[6], (float)point[7]};
            if (point[4] == point[0] && point[2] == point[6] &&
                point[1] == point[3] && point[7] == point[5]) {
                float rect[4] = {(float)point[0], (float)point[1],
                                 (float)point[2], (float)point[5]};
                if (s_primAddFillRect)
                    s_primAddFillRect(primp, rect, g_whiteColor, g_rectOne);
            } else if (s_primAddTriangle) {
                s_primAddTriangle(primp, v0, v1, v2, g_whiteColor, g_whiteColor,
                                  g_whiteColor, k_zeroVec2, k_zeroVec2, k_zeroVec2);
                v1[0] = (float)point[4]; v1[1] = (float)point[5];
                s_primAddTriangle(primp, v0, v1, v2, g_whiteColor, g_whiteColor,
                                  g_whiteColor, k_zeroVec2, k_zeroVec2, k_zeroVec2);
            }
        } else {  // primType == 2
            const float* c0 = color + 0;
            const float* c1 = color + 4;
            const float* c2 = color + 8;
            const float* c3 = color + 12;
            float v0[2] = {(float)point[0], (float)point[1]};
            float v1[2] = {(float)point[2], (float)point[3]};
            float v2[2] = {(float)point[6], (float)point[7]};
            if (s_primAddTriangle) {
                s_primAddTriangle(primp, v0, v1, v2, c0, c1, c3,
                                  k_zeroVec2, k_zeroVec2, k_zeroVec2);
                v1[0] = (float)point[4]; v1[1] = (float)point[5];
                s_primAddTriangle(primp, v0, v1, v2, c0, c2, c3,
                                  k_zeroVec2, k_zeroVec2, k_zeroVec2);
            }
        }
        if (s_primEnd) s_primEnd(primp);
    }

    // Tail (LAB_0019dc0c): SetScale, SetScreen, node Draw (vtable 0x140).
    if (s_setScale)  s_setScale(node, scale[0], scale[1]);
    if (s_setScreen) s_setScreen(node, screen);
    if (s_nodeDraw)  s_nodeDraw(node, 1);
    return node;
}

}  // namespace dgf::gfx::drawfamily
