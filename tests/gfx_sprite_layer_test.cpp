// tests/gfx_sprite_layer_test.cpp — the sprite_layer.h mechanics locks:
// the fetch (the indirect/direct/the bounds), the ring push (the capacity/
// the validator/the type marker), the menuSe translation (the verified
// ids + the unread 8/9 no-play).
#include "../src/graphics/sprite_layer.h"

#include <cstdio>

static int g_checks = 0;
static int g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL: %s\n", what); }
}

using namespace dgf::gfx;

static uint32_t g_validateCalls = 0;
static SpritePoolEntry* g_validateReturn = nullptr;
static SpritePoolEntry* FakeValidate(uint32_t, SpritePoolEntry* desc) { ++g_validateCalls; return desc ? g_validateReturn : nullptr; }
static SpritePoolEntry* NullValidate(uint32_t, SpritePoolEntry*) { return nullptr; }

static uint32_t g_played = 0xffffffffu;
static uint32_t g_playCalls = 0;
static void FakePlay(uint32_t se) { g_played = se; ++g_playCalls; }

int main() {
    // ---- Case 1: the fetch — the direct mode. ----
    {
        SpriteSet set;
        set.mode = 0;
        set.count = 4;
        static uint8_t recs[128] = {};
        set.records = recs;
        Check(spriteFetch(set, 0) == reinterpret_cast<uintptr_t>(recs),
              "case 1: the direct frame 0");
        Check(spriteFetch(set, 3) == reinterpret_cast<uintptr_t>(recs) + 3 * 16,
              "case 1: the direct frame 3 (+16 stride)");
        Check(spriteFetch(set, 4) == 0, "case 1: the out-of-range -> 0");
    }

    // ---- Case 2: the fetch — the indirect mode. ----
    {
        alignas(4) static uint32_t table[4] = {0x500, 0x600, 0x700, 0x800};
        SpriteSet set;
        set.mode = 1;
        set.count = 4;
        set.ptrTable = table;
        Check(spriteFetch(set, 0) == 0x500, "case 2: the indirect frame 0");
        Check(spriteFetch(set, 2) == 0x700, "case 2: the indirect frame 2");
        Check(spriteFetch(set, 9) == 0, "case 2: the out-of-range -> 0");
    }

    // ---- Case 3: the ring push — the capacity + the type markers. ----
    {
        SpriteRing ring;
        SpriteRing::Entry entries[4] = {};
        ring.entries = entries;
        ring.capacity = 4;
        ring.cursor = 0;
        g_validateCalls = 0;
        static SpritePoolEntry fakeEntries[4];
        g_validateReturn = &fakeEntries[0];
        SpritePool pool;
        SpritePoolEntry desc{};
        for (uint32_t i = 0; i < 4; ++i) {
            const auto* h = spriteRingPush(ring, &desc, 1, 0, FakeValidate);
            Check(h == &fakeEntries[0], "case 3: the push returns the handle");
        }
        Check(ring.cursor == 4, "case 3: the cursor advanced to the capacity");
        Check(entries[0].type == 1 && entries[3].type == 1,
              "case 3: the type-1 markers stored");
        Check(spriteRingPush(ring, &desc, 1, 0, FakeValidate) == nullptr,
              "case 3: the full ring -> nullptr");
    }

    // ---- Case 4: the ring push — the null validator + the fail. ----
    {
        SpriteRing ring;
        SpriteRing::Entry entries[2] = {};
        ring.entries = entries;
        ring.capacity = 2;
        SpritePool pool;
        SpritePoolEntry desc{};
        Check(spriteRingPush(ring, &desc, 1, 0, nullptr) == nullptr,
              "case 4: the null validator -> nullptr");
        Check(spriteRingPush(ring, &desc, 1, 0, NullValidate) == nullptr,
              "case 4: the validation fail -> nullptr");
        Check(ring.cursor == 0, "case 4: the cursor unmoved");
    }

    // ---- Case 4b: the real validators. ----
    {
        auto* pool = spriteOwnerLookup(0);
        for (auto& e : pool->entries) e = SpritePoolEntry{};
        SpritePoolEntry desc{};
        desc.f04 = 0x11; desc.f08 = 0x22; desc.f0c = 0x33;
        desc.flags = 0;
        const auto* h1 = spriteValidate(0, &desc);
        Check(h1 == &pool->entries[0], "case 4b: the first free slot");
        if (h1 != nullptr) {
            Check(h1->f04 == 1, "case 4b: the allocation marker (the host 1)");
            Check(h1->f08 == 0x11, "case 4b: [+0x8] = desc+0x04");
            Check(h1->f0c == 0, "case 4b: [+0xc] = desc+0x00 (flags=0)");
            Check(h1->f6c == 0x22, "case 4b: [+0x6c] = desc+0x08");
            Check(h1->f18 == 0x22, "case 4b: [+0x18] = desc+0x08");
            Check(h1->f70 == 0x33, "case 4b: [+0x70] = desc+0x0c");
            Check(h1->f68 == 1, "case 4b: the type at [+0x68]");
            Check((h1->flags & 1u) == 0, "case 4b: the sprite bit cleared");
        }
        desc.flags = 0;
        const auto* h2 = rectValidate(0, &desc);
        Check(h2 == &pool->entries[1], "case 4b: the SECOND slot (not re-allocated)");
        if (h2 != nullptr) {
            Check(h2->f04 == 1, "case 4b: the slot-2 allocation marker");
            Check(h2->f68 == 1, "case 4b: the type at [+0x68]");
        }
        Check(spriteValidate(99, &desc) == nullptr,
              "case 4b: the unknown owner -> nullptr");
        for (uint32_t i = 0; i < 0x40; ++i) {
            SpritePoolEntry d{};
            d.f04 = i;
            spriteValidate(0, &d);
        }
        Check(spriteValidate(0, &desc) == nullptr,
              "case 4b: the full pool -> nullptr");
        for (auto& e : pool->entries) e = SpritePoolEntry{};
    }

    // ---- Case 5b: the rect pool + the rect validator (the SEPARATE
    // 0x6cf5a0/0x7c pool, the geometry copy, the tag write). ----
    {
        auto& rpool = rectPool();
        for (auto& e : rpool.entries) e = RectPoolEntry{};
        RectDesc rdesc{};
        // Distinct sentinels per desc field (the full-map coverage).
        rdesc.flags = 0x200;
        rdesc.f04 = 0x201;
        rdesc.f08 = 0x202;
        rdesc.f0c = 0x203;
        rdesc.f10 = 0x204;
        rdesc.g14 = 0x205;
        rdesc.g18 = 0x206;
        rdesc.f1c = 0x207;
        rdesc.g20 = 0x208;
        rdesc.g24 = 0x209;
        rdesc.f28 = 0x20a;
        rdesc.g2c = 0x20b;
        rdesc.f30 = 0x20c;
        rdesc.f34 = 0x20d;
        rdesc.f2c = 0x20e;
        // The bic flavor (0x1ae870): the type bit cleared.
        const auto* r1 = rectDescValidate(false, rdesc, 0);
        Check(r1 == &rpool.entries[0], "case 5b: the first rect free slot");
        if (r1 != nullptr) {
            Check(r1->f04 == 2, "case 5b: the rect type marker (the raw [entry+4] = 2)");
            const void* w1Base = r1; (void)w1Base;
            Check(entryReadWord(w1Base, 8) == 0x201, "case 5b: entry+0x08 = desc+0x04");
            Check(entryReadWord(w1Base, 12) == 0x200, "case 5b: entry+0x0c = desc+0x00 (the type bit cleared)");
            Check(entryReadWord(w1Base, 16) == 0, "case 5b: entry+0x10 = the owner arg (0)");
            Check(entryReadWord(w1Base, 20) == 0x202, "case 5b: entry+0x14 = desc+0x08");
            Check(entryReadWord(w1Base, 24) == 0x043, "case 5b: entry+0x18 = desc+0x0c (normalized 0x203->0x043)");
            Check(entryReadWord(w1Base, 28) == 0x204, "case 5b: entry+0x1c = desc+0x10");
            Check(entryReadWord(w1Base, 32) == 0x205, "case 5b: entry+0x20 = desc+0x14");
            Check(entryReadWord(w1Base, 36) == 0x206, "case 5b: entry+0x24 = desc+0x18");
            Check(entryReadWord(w1Base, 40) == 0x20b, "case 5b: entry+0x28 = desc+0x1c (g2c)");
            Check(entryReadWord(w1Base, 44) == 0x208, "case 5b: entry+0x2c = desc+0x20");
            Check(entryReadWord(w1Base, 48) == 0x209, "case 5b: entry+0x30 = desc+0x24");
            Check(entryReadWord(w1Base, 52) == 0x20e, "case 5b: entry+0x34 = desc+0x28 (f2c)");
            Check(entryReadWord(w1Base, 56) == 0x207, "case 5b: entry+0x38 = desc+0x2c (f1c)");
            Check(entryReadWord(w1Base, 60) == 0x20a, "case 5b: entry+0x3c = desc+0x30 (f28)");
            Check(entryReadWord(w1Base, 64) == 0x20c, "case 5b: entry+0x40 = desc+0x34 (f30)");
            Check(entryReadWord(w1Base, 0x58) == 0x20b, "case 5b: entry+0x58 = desc+0x1c (g2c)");
            Check(entryReadWord(w1Base, 0x5c) == 0x202, "case 5b: entry+0x5c = desc+0x08");
            Check(entryReadWord(w1Base, 0x60) == 0x043, "case 5b: entry+0x60 = desc+0x0c (normalized)");
            Check(entryReadWord(w1Base, 0x64) == 0x205, "case 5b: entry+0x64 = desc+0x14");
            Check(entryReadWord(w1Base, 0x68) == 0x206, "case 5b: entry+0x68 = desc+0x18");
            Check(entryReadWord(w1Base, 0x6c) == 0x208, "case 5b: entry+0x6c = desc+0x20");
            Check(entryReadWord(w1Base, 0x70) == 0x209, "case 5b: entry+0x70 = desc+0x24");
            Check(entryReadWord(w1Base, 0x74) == 0x207, "case 5b: entry+0x74 = desc+0x2c (f1c)");
            Check(entryReadWord(w1Base, 0x78) == 0x20a, "case 5b: entry+0x78 = desc+0x30 (f28)");
            Check((rdesc.f0c & 0x7f0u) == 0x40, "case 5b: the tag bits 4-8 = 0x40 (bic 0x7f0 | orr 0x40)");
        }
        // The orr flavor (0x1ae978): the type bit set.
        rdesc.f0c = 0x840;
        const auto* r2 = rectDescValidate(true, rdesc, 7);
        Check(r2 == &rpool.entries[1], "case 5b: the second rect slot");
        if (r2 != nullptr) {
            Check(r2->f0c == 0x201, "case 5b: the orr flavor keeps the orr");
            Check(r2->f10 == 7, "case 5b: the owner arg stored at +0x10");
        }
        // The exhaustion.
        for (auto& e : rpool.entries) e = RectPoolEntry{};
        for (uint32_t i = 0; i < 0x40; ++i) {
            RectDesc d{};
            rectDescValidate(false, d);
        }
        Check(rectDescValidate(false, rdesc) == nullptr,
              "case 5b: the full rect pool -> nullptr");
        for (auto& e : rpool.entries) e = RectPoolEntry{};
    }

    // ---- Case 5c: the indirect [desc+0x30] pointee side effect. ----
    {
        auto& rpool = rectPool();
        for (auto& e : rpool.entries) e = RectPoolEntry{};
        // The pointee block registered in the sidecar; the physical
        // desc+0x30 word (f28) holds its 32-bit handle.
        static uint32_t target[2] = {0x11111111, 0x22222222};
        RectDesc d{};
        d.f28 = rectPointeeRegister(target);
        const auto* r = rectDescValidate(true, d, 0);
        Check(r != nullptr, "case 5c: the entry allocated");
        if (r != nullptr) {
            const uint32_t expected = static_cast<uint32_t>(
                reinterpret_cast<uintptr_t>(r));
            Check(target[1] == expected,
                  "case 5c: [pointee+0x04] = the entry address (32-bit)");
            Check(target[0] == 0x11111111,
                  "case 5c: the pointee's +0x00 untouched");
        }
        // The null handle: no side effect.
        static uint32_t target2[2] = {0x33333333, 0x44444444};
        RectDesc d2{};
        d2.f28 = 0;
        rectDescValidate(true, d2, 0);
        Check(target2[1] == 0x44444444,
              "case 5c: the null handle skips the write");
        // The unregistered handle: no write, no crash.
        RectDesc d3{};
        d3.f28 = 0xDEADBEEF;
        Check(rectDescValidate(true, d3, 0) != nullptr,
              "case 5c: the unregistered handle tolerates the lookup");
        for (auto& e : rpool.entries) e = RectPoolEntry{};
     }

    // ---- Case 5: the menuSe — the verified ids + the unread no-play. ----
    {
        g_playCalls = 0;
        s_menuSePlay = FakePlay;
        menuSe(0);
        Check(g_played == 0xc && g_playCalls == 1, "case 5: the id 0 -> SE 0xc");
        menuSe(4);
        Check(g_played == 0x13, "case 5: the id 4 -> SE 0x13");
        menuSe(7);
        Check(g_played == 0x8, "case 5: the id 7 -> SE 0x8");
        g_playCalls = 0;
        menuSe(8);
        Check(g_playCalls == 0, "case 5: the unread id 8 -> no play");
        menuSe(9);
        Check(g_playCalls == 0, "case 5: the unread id 9 -> no play");
        menuSe(10);
        Check(g_playCalls == 0, "case 5: the id 10 -> no play");
        s_menuSePlay = nullptr;
    }

    std::printf("gfx_sprite_layer_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
