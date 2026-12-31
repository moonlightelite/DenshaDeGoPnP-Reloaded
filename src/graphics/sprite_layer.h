// src/graphics/sprite_layer.h — the sprite layer MECHANICS port (the
// ring manager, the fetch lookup, the creators' ring push, the validators
// (0x1b15f8/0x1b1724 decoded), the menuSe translation). PARTIAL: the
// play tail (0x20185c) is a seam; the menuSe ids 8/9 are UNREAD (no
// play); the 16-byte frame-record field layout is pending. NOT claimed
// byte-exact until those land.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unordered_map>

namespace dgf {
namespace gfx {

// ── The sprite/rect validators (0x1b15f8/0x1b1724) — decoded ──────────
// The same function with the type bit flipped: the free-slot allocation
// from the pool, the desc fields copied, the handle = the ENTRY ADDRESS.
// The raw layout: the 0x78-stride entries, the +0x00 flags (bit 0 = the
// type), +0x04 (0 = free; non-zero = allocated — the raw stores the
// 32-bit entry address), the desc fields at +0x0c/+0x68/+0x6c/+0x70/
// +0x10/+0x18.
// The desc == null → the allocation fallback (the 0x1af228 getter).
struct SpritePoolEntry {
    uint32_t flags = 0;       // +0x00 (bit 0 = the type)
    uint32_t f04 = 0;         // +0x04 (0 = free; non-zero = allocated —
                              //   the host marker 1)
    uint32_t f08 = 0;         // +0x08 (desc+0x04 copy)
    uint32_t f0c = 0;         // +0x0c (desc+0x00 copy)
    uint32_t f10 = 0;         // +0x10 (the owner arg copy)
    uint32_t pad14b = 0;      // +0x14 (the gap)
    uint32_t f18 = 0;         // +0x18 (desc+0x08 copy)
    uint32_t pad1c[0x13] = {};// +0x1c..0x67
    uint32_t f68 = 0;         // +0x68 (the type = 1)
    uint32_t f6c = 0;         // +0x6c (desc+0x08 copy)
    uint32_t f70 = 0;         // +0x70 (desc+0x0c copy)
    uint32_t pad74 = 0;       // +0x74
};
static_assert(sizeof(SpritePoolEntry) == 0x78, "the 0x78 stride");
static_assert(offsetof(SpritePoolEntry, f08) == 0x08, "f08 @ +0x08");
static_assert(offsetof(SpritePoolEntry, f0c) == 0x0c, "f0c @ +0x0c");
static_assert(offsetof(SpritePoolEntry, f10) == 0x10, "f10 @ +0x10");
static_assert(offsetof(SpritePoolEntry, f18) == 0x18, "f18 @ +0x18");
static_assert(offsetof(SpritePoolEntry, f68) == 0x68, "f68 @ +0x68");
static_assert(offsetof(SpritePoolEntry, f6c) == 0x6c, "f6c @ +0x6c");
static_assert(offsetof(SpritePoolEntry, f70) == 0x70, "f70 @ +0x70");

// ── The 10-pool model (0x1af71c/0x1af228 decoded) ──────────────────────
// The parent block (0x6cf5b0): the ten pool-base pointers at
// +0x00/+0x0c/+0x18/+0x24/+0x30/+0x3c/+0x48/+0x54/+0x60/+0x6c + the
// allocation pool at +0x78. The port: the ten pools + the allocation
// pool as the sibling arrays (the host model, not a byte-exact mirror
// of the pointer indirection).
constexpr int kSpritePoolCount = 10;

struct SpritePool {
    static constexpr int kCount = 0x40;
    SpritePoolEntry entries[kCount] = {};
    SpritePoolEntry* base = entries;         // +0x00
    SpritePoolEntry* cursor = entries;       // +0x04 (the walk cursor)
    SpritePoolEntry* end = entries + kCount; // +0x08 (the end bound)
};

struct SpritePoolParent {
    SpritePool pools[kSpritePoolCount] = {};   // the ten per-owner pools
    SpritePool allocPool = {};                 // the 11th (the allocation)
};

inline SpritePoolParent& spritePoolParent() {
    static SpritePoolParent parent;
    return parent;
}

// The owner lookup (0x1af71c): the owner arg (the owner index 0-9) ->
// the matching pool. Out of range -> nullptr (the raw's no-match
// return 0; the caller handles the null).
inline SpritePool* spriteOwnerLookup(uint32_t ownerIdx) {
    auto& parent = spritePoolParent();
    if (ownerIdx < kSpritePoolCount) return &parent.pools[ownerIdx];
    return nullptr;
}

// The allocation pool getter (0x1af228).
inline SpritePool& spriteAllocPool() {
    return spritePoolParent().allocPool;
}

// The validator (the shared body; the typeBit selects the clear/set).
inline SpritePoolEntry* spriteValidateImpl(SpritePool& pool,
                                           SpritePoolEntry* desc,
                                           bool isRect) {
    // The desc null → the allocation fallback (0x1b1716: bl 0x1af228 →
    // the getter 0x1af228 → the alloc pool's first entry).
    if (desc == nullptr) {
        desc = &spriteAllocPool().entries[0];
    }
    // The type bit: the sprite clears bit 0, the rect sets it (the raw
    // bic/orr on [desc+0]).
    if (isRect) desc->flags |= 1u;
    else desc->flags &= ~1u;
    // The free-slot scan (the raw: the entry +4 == 0 → free).
    for (auto& e : pool.entries) {
        if (e.f04 != 0) continue;
        // The allocation marker FIRST (the raw: [lr+4] = the entry
        // address; the port: the host marker 1).
        e.f04 = 1;  // the sprite allocation marker (the raw [entry+4] = 1)
        // The desc/arg writes (the raw's register-to-offset map:
        // r2 = desc+0x00, r1 = desc+0x04, r4 = desc+0x08,
        // r0 = desc+0x0c, r9 = the owner arg, r6 = the type).
        e.f0c = desc->flags;      // [r3+0xc] = r2
        e.f08 = desc->f04;        // [r3+0x8] = r1 (desc+0x04)
        e.f6c = desc->f08;        // [r3+0x6c] = r4
        e.f18 = desc->f08;        // [r3+0x18] = r4
        e.f70 = desc->f0c;        // [r3+0x70] = r0
        e.f10 = desc->f10;        // [r3+0x10] = r9
        e.f68 = 1;                // [r3+0x68] = r6 (the type)
        // The handle = the ENTRY ADDRESS (the raw's return).
        return &e;
    }
    return nullptr;  // the pool full
}
inline SpritePoolEntry* spriteValidate(uint32_t ownerIdx,
                                       SpritePoolEntry* desc) {
    auto* pool = spriteOwnerLookup(ownerIdx);
    if (pool == nullptr) return nullptr;
    return spriteValidateImpl(*pool, desc, false);
}
inline SpritePoolEntry* rectValidate(uint32_t ownerIdx,
                                     SpritePoolEntry* desc) {
    auto* pool = spriteOwnerLookup(ownerIdx);
    if (pool == nullptr) return nullptr;
    return spriteValidateImpl(*pool, desc, true);
}

// ── The rect pool (0x1ae870 decoded) — SEPARATE from the sprite pool ──
// The base 0x6cf5a0 (NOT 0x6cf62c), the 0x7c stride (NOT 0x78).
struct RectPoolEntry {
    uint32_t flags = 0;       // +0x00 (bit 0 cleared = the rect)
    uint32_t f04 = 0;         // +0x04 (0 = free)
    uint32_t f08 = 0;         // +0x08 (the owner arg)
    uint32_t f0c = 0;         // +0x0c (the tag: bic 0x7f0 / orr 0x40)
    uint32_t f10 = 0;         // +0x10
    uint32_t geom14 = 0;      // +0x14 (the rect geometry)
    uint32_t geom18 = 0;      // +0x18
    uint32_t geom2c = 0;      // +0x2c
    uint32_t geom20 = 0;      // +0x20
    uint32_t geom24 = 0;      // +0x24
    uint32_t pad28[20] = {};  // +0x28..0x77
    uint32_t f78 = 0;         // +0x78 (the last field of the 0x7c entry)
};
static_assert(sizeof(RectPoolEntry) == 0x7c, "the rect 0x7c stride");
static_assert(offsetof(RectPoolEntry, geom14) == 0x14, "geom14 @ +0x14");
static_assert(offsetof(RectPoolEntry, f78) == 0x78, "f78 @ +0x78 (the last 4 bytes)");
static_assert(offsetof(RectPoolEntry, pad28) == 0x28, "pad28 @ +0x28");
static_assert(offsetof(RectPoolEntry, f04) == 0x04, "f04 @ +0x04");
static_assert(offsetof(RectPoolEntry, f08) == 0x08, "f08 @ +0x08");
static_assert(offsetof(RectPoolEntry, f0c) == 0x0c, "f0c @ +0x0c");
static_assert(offsetof(RectPoolEntry, f10) == 0x10, "f10 @ +0x10");

struct RectPool {
    static constexpr int kCount = 0x40;
    RectPoolEntry entries[kCount] = {};
    RectPoolEntry* base = entries;
    RectPoolEntry* cursor = entries;
    RectPoolEntry* end = entries + kCount;
};

inline RectPool& rectPool() {
    static RectPool pool;
    return pool;
}

// The rect desc (the geometry fields at +0x14..+0x24).
struct RectDesc {
    uint32_t flags = 0;       // +0x00
    uint32_t f04 = 0;         // +0x04
    uint32_t f08 = 0;         // +0x08
    uint32_t f0c = 0;         // +0x0c (the tag)
    uint32_t f10 = 0;         // +0x10
    uint32_t g14 = 0;         // +0x14
    uint32_t g18 = 0;         // +0x18
    uint32_t g2c = 0;         // +0x1c
    uint32_t g20 = 0;         // +0x20
    uint32_t g24 = 0;         // +0x24
    uint32_t f2c = 0;         // +0x28
    uint32_t f1c = 0;         // +0x2c
    uint32_t f28 = 0;         // +0x30
    uint32_t f30 = 0;         // +0x34
    uint32_t f34 = 0;         // +0x38
};

// The rect validator (0x1ae870/0x1ae978): the SEPARATE pool (0x6cf5a0),
// the 0x7c stride, the rect geometry copy, the tag write (desc+0xc
// bic 0x7f0/orr 0x40).
// Defined-behavior word access for the entry storage (memcpy on std::byte,
// not reinterpret_cast pointer arithmetic across members/padding).
inline uint32_t entryReadWord(const void* entry, uint32_t byteOffset) {
    uint32_t v = 0;
    std::memcpy(&v, static_cast<const std::byte*>(entry) + byteOffset,
                sizeof(v));
    return v;
}
inline void entryWriteWord(void* entry, uint32_t byteOffset, uint32_t v) {
    std::memcpy(static_cast<std::byte*>(entry) + byteOffset, &v, sizeof(v));
}
// The rect pointee sidecar: the physical desc+0x30 word holds a 32-bit
// pointer to a block whose +0x04 receives the entry address (the decoded
// indirect write). The host registers the pointee blocks here and the
// validator rehydrates by handle (the truncated-pointer convention).
inline std::unordered_map<uint32_t, void*>& rectPointeeSidecar() {
    static std::unordered_map<uint32_t, void*> m;
    return m;
}
inline uint32_t rectPointeeRegister(void* block) {
    const uint32_t h = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(block));
    if (block != nullptr) rectPointeeSidecar()[h] = block;
    return h;
}
inline void* rectPointeeResolve(uint32_t handle) {
    auto& m = rectPointeeSidecar();
    auto it = m.find(handle);
    return (it != m.end()) ? it->second : nullptr;
}
// The rect validator (0x1ae870/0x1ae978): the COMPLETE write-set.
// The desc = the RectDesc-shaped block; the entry = the free slot.
// The store sequence maps entry offsets to desc fields (see the decode).
inline RectPoolEntry* rectValidateImpl(RectPool& pool, RectDesc& desc,
                                       bool setBit, uint32_t ownerArg) {
    if (setBit) desc.flags |= 1u;
    else desc.flags &= ~1u;
    // The tag normalize: the desc+0xc bic 0x7f0 / orr 0x40 (BEFORE the copies).
    desc.f0c = (desc.f0c & ~0x7f0u) | 0x40u;
    for (auto& e : pool.entries) {
        if (e.f04 != 0) continue;
        // The complete store sequence via raw u32 word writes (the safe
        // access for the all-u32 POD struct).
        entryWriteWord(&e, 4, 2);              // +0x04: the rect type marker
        entryWriteWord(&e, 8, desc.f04);       // +0x08: desc+0x04
        entryWriteWord(&e, 12, desc.flags);     // +0x0c: desc+0x00
        entryWriteWord(&e, 16, ownerArg);       // +0x10: the owner arg
        entryWriteWord(&e, 20, desc.f08);       // +0x14: desc+0x08
        entryWriteWord(&e, 24, desc.f0c);       // +0x18: desc+0x0c
        entryWriteWord(&e, 28, desc.f10);       // +0x1c: desc+0x10
        entryWriteWord(&e, 32, desc.g14);       // +0x20: desc+0x14
        entryWriteWord(&e, 36, desc.g18);       // +0x24: desc+0x18
        entryWriteWord(&e, 40, desc.g2c);      // +0x28: desc+0x1c
        entryWriteWord(&e, 44, desc.g20);      // +0x2c: desc+0x20
        entryWriteWord(&e, 48, desc.g24);      // +0x30: desc+0x24
        entryWriteWord(&e, 52, desc.f2c);      // +0x34: desc+0x28
        entryWriteWord(&e, 56, desc.f1c);      // +0x38: desc+0x2c
        entryWriteWord(&e, 60, desc.f28);      // +0x3c: desc+0x30
        entryWriteWord(&e, 64, desc.f30);      // +0x40: desc+0x34 (the raw's last entry+0x40 copy)

        entryWriteWord(&e, 88, desc.g2c);  // +0x58: desc+0x1c
        entryWriteWord(&e, 92, desc.f08);  // +0x5c: desc+0x08
        entryWriteWord(&e, 96, desc.f0c);  // +0x60: desc+0x0c
        entryWriteWord(&e, 100, desc.g14);  // +0x64: desc+0x14
        entryWriteWord(&e, 104, desc.g18);  // +0x68: desc+0x18
        entryWriteWord(&e, 108, desc.g20);  // +0x6c: desc+0x20
        entryWriteWord(&e, 112, desc.g24);  // +0x70: desc+0x24
        entryWriteWord(&e, 116, desc.f1c);  // +0x74: desc+0x2c
        entryWriteWord(&e, 120, desc.f28);  // +0x78: desc+0x30
        // The decoded side effect (0x1ae946 tail: r1 = [desc+0x30];
        // [r1+0x04] = the entry address): the word at the physical
        // desc+0x30 (f28) is a 32-bit POINTER to a block; the block's
        // +0x04 receives the entry. The host rehydrates the handle via
        // the rect pointee sidecar; the entry address truncates to the
        // 32-bit target width (the established port convention).
        {
            const uint32_t pointeeHandle = desc.f28;
            if (pointeeHandle != 0) {
                void* pointee = rectPointeeResolve(pointeeHandle);
                if (pointee != nullptr) {
                    const uint32_t entryAddr =
                        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&e));
                    entryWriteWord(pointee, 4, entryAddr);
                }
            }
        }
        // The handle = the ENTRY ADDRESS.
        return &e;
    }
    return nullptr;
}
inline RectPoolEntry* rectDescValidate(bool setBit, RectDesc& desc,
                                       uint32_t ownerArg) {
    return rectValidateImpl(rectPool(), desc, setBit, ownerArg);
}
inline RectPoolEntry* rectDescValidate(bool setBit, RectDesc& desc) {
    return rectValidateImpl(rectPool(), desc, setBit, 0);
}

// ── The sprite-set record (the fetch's input, 0x213ffc) ────────────────
// The host-pointer form (the fetch dereferences host-side; this struct
// is the port-side model, not a byte-exact mirror).
struct SpriteSet {
    const uint32_t* ptrTable = nullptr;  // the indirect mode: the frames
    const uint8_t* records = nullptr;    // the direct mode: 16B/frame
    uint32_t mode = 0;                   // 1 = indirect
    uint32_t count = 0;
};

// ── The fetch (0x213ffc) — the pure frame-table lookup ────────────────
// Returns the frame record address (uintptr_t; the callers treat it as
// the sprite-record handle).
inline uintptr_t spriteFetch(const SpriteSet& set, uint32_t frame) {
    if (frame >= set.count) return 0;
    if (set.mode == 1) {
        if (set.ptrTable == nullptr) return 0;
        return set.ptrTable[frame];
    }
    if (set.records == nullptr) return 0;
    return reinterpret_cast<uintptr_t>(set.records) + frame * 16u;
}

// ── The ring manager (0x6ce584) — the deferred creation ring ───────────
struct SpriteRing {
    uint32_t pad00 = 0;        // +0x00
    uint32_t cursor = 0;       // +0x04
    uint32_t capacity = 0;     // +0x08
    struct Entry { uintptr_t handle; uint32_t type; };
    Entry* entries = nullptr;
};

// The creator (0x1ac0c4 / 0x1ac01c shared shape): the capacity gate, the
// validator, the handle stored at the cursor, the cursor++, the type
// marker. Returns the handle (the entry address) or nullptr.
inline SpritePoolEntry* spriteRingPush(SpriteRing& ring, void* desc,
                                       uint32_t type, uint32_t ownerIdx,
                                       SpritePoolEntry* (*validate)(
                                           uint32_t, SpritePoolEntry*)) {
    if (ring.entries == nullptr) return nullptr;
    if (ring.cursor >= ring.capacity) return nullptr;
    if (validate == nullptr) return nullptr;
    auto* handle = validate(ownerIdx, static_cast<SpritePoolEntry*>(desc));
    if (handle == nullptr) return nullptr;
    ring.entries[ring.cursor].handle = reinterpret_cast<uintptr_t>(handle);
    ring.entries[ring.cursor].type = type;
    ring.cursor += 1;
    return handle;
}

// ── The menuSe (0x20a890) — the menu-sound id translation ─────────────
// The ids 0-7 verified; the ids 8/9 UNREAD (no play until the table
// bytes are read). The SE engine (0x20a920): the play seam — the host
// binds the actual audio output.
inline void (*s_menuSePlay)(uint32_t seId) = nullptr;
inline void menuSe(uint32_t id) {
    static const uint32_t kMap[10] = {
        0xc, 0x4, 0xf, 0x2, 0x13, 0x3, 0x7, 0x8, 0, 0};
    if (id > 9) return;
    const uint32_t se = kMap[id];
    if (se == 0 || s_menuSePlay == nullptr) return;
    s_menuSePlay(se);
}

}  // namespace gfx
}  // namespace dgf
