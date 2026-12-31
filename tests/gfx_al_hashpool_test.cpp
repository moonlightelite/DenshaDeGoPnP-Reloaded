// gfx_al_hashpool_test.cpp — Tests for ALHashPoolImp (src/graphics/al_hashpool.h):
// the AL framework's open-addressing hash pool, re-implemented 64-bit.
//
// The pool protocol (the 32-bit original, kept 64-bit): a 256-word directory
// indexed by the low byte of calcHash(key) (0 = empty; sign-set = direct slot;
// unsigned = a chain), an entry array (key + node-list + use-count), and the
// remove operation (ALHashPoolItem::Remove + ALArrayBaseImp::Remove: the
// swap-with-last + directory update the prim GC uses).
//
// This test proves the byte-exact behavior: find (the three-way bucket test),
// insert (add-or-extend, the chain conversion on a bucket collision), and
// remove (the directory cleanup on the swap-with-last).

#include "../src/graphics/al_hashpool.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>

using namespace dgf::gfx;

// The test key: 8 bytes, exposes bytes() + kSize (the pool protocol).
struct TestKey {
    uint32_t a;
    uint32_t b;
    static constexpr size_t kSize = 8;
    const uint8_t* bytes() const { return reinterpret_cast<const uint8_t*>(this); }
};

using Pool = al::ALHashPoolImp<TestKey>;
static constexpr uint32_t NOTFOUND = 0xFFFFFFFF;

int main() {
    // ── find: empty pool -> not found ──
    {
        Pool pool;
        TestKey k{}; k.a = 1; k.b = 2;
        if (pool.find(k) != NOTFOUND)
            throw std::runtime_error("find: empty pool should be not-found");
    }
    printf("[PASS] find_empty\n");

    // ── insert + find: a fresh key is added, then found ──
    {
        Pool pool;
        TestKey k{}; k.a = 10; k.b = 20;
        const uint32_t idx = pool.insert(k, 0xAA, 1);
        if (idx != 0) throw std::runtime_error("insert: first index");
        if (pool.size != 1) throw std::runtime_error("insert: size");
        if (pool.find(k) != idx) throw std::runtime_error("find: should find the inserted key");
        if (pool.entryAt(idx).useCount != 1) throw std::runtime_error("insert: useCount");
        if (pool.entryAt(idx).nodes[0] != 0xAA) throw std::runtime_error("insert: node");
    }
    printf("[PASS] insert_find\n");

    // ── insert (same key): extends the node-list, updates useCount ──
    {
        Pool pool;
        TestKey k{}; k.a = 30; k.b = 40;
        pool.insert(k, 0xB1, 1);
        pool.insert(k, 0xB2, 2);  // same key -> extend
        if (pool.size != 1) throw std::runtime_error("extend: size should stay 1");
        auto& e = pool.entryAt(pool.find(k));
        if (e.nodes.size() != 2) throw std::runtime_error("extend: node-list should have 2");
        if (e.nodes[0] != 0xB1 || e.nodes[1] != 0xB2) throw std::runtime_error("extend: nodes");
        if (e.useCount != 2) throw std::runtime_error("extend: useCount should update");
    }
    printf("[PASS] insert_extend\n");

    // ── remove: the last entry is removed, size-- ──
    {
        Pool pool;
        TestKey k1{}; k1.a = 1; k1.b = 1;
        const uint32_t idx = pool.insert(k1, 0, 1);
        pool.remove(idx);
        if (pool.size != 0) throw std::runtime_error("remove: size should be 0");
        TestKey k1b{}; k1b.a = 1; k1b.b = 1;
        if (pool.find(k1b) != NOTFOUND)
            throw std::runtime_error("remove: key should be gone");
    }
    printf("[PASS] remove_last\n");

    // ── remove (non-last): the swap-with-last + directory redirect ──
    {
        Pool pool;
        TestKey k1{}; k1.a = 100; k1.b = 100;
        TestKey k2{}; k2.a = 200; k2.b = 200;
        TestKey k3{}; k3.a = 300; k3.b = 300;
        pool.insert(k1, 0, 1);  // idx 0
        pool.insert(k2, 0, 1);  // idx 1
        pool.insert(k3, 0, 1);  // idx 2
        if (pool.size != 3) throw std::runtime_error("remove mid: size 3");
        // Remove idx 0 (k1). k3 (the last) moves into slot 0.
        pool.remove(0);
        if (pool.size != 2) throw std::runtime_error("remove mid: size 2");
        if (pool.find(k1) != NOTFOUND)
            throw std::runtime_error("remove mid: k1 should be gone");
        if (pool.find(k2) == NOTFOUND)
            throw std::runtime_error("remove mid: k2 should survive");
        if (pool.find(k3) == NOTFOUND)
            throw std::runtime_error("remove mid: k3 should survive (moved to slot 0)");
    }
    printf("[PASS] remove_mid: swap-with-last + directory redirect\n");

    // ── remove (collision): the chain bucket is cleaned up ──
    // Find two distinct keys that collide on the low byte of calcHash (the same
    // bucket -> a chain), then remove one and confirm the other is findable.
    {
        TestKey ka{}, kb{};
        bool found = false;
        for (uint32_t x = 0; x < 200000 && !found; ++x) {
            for (uint32_t y = x + 1; y < 200000; ++y) {
                TestKey cx{}; cx.a = x; cx.b = y;
                TestKey cy{}; cy.a = 0xFFFFFFFFu - x; cy.b = 0xFFFFFFFFu - y;
                const uint32_t h1 = al::calcHash(cx.bytes(), cx.kSize) & 0xFFu;
                const uint32_t h2 = al::calcHash(cy.bytes(), cy.kSize) & 0xFFu;
                if (h1 == h2) { ka = cx; kb = cy; found = true; break; }
            }
        }
        if (!found) { printf("[SKIP] remove_collision: no colliding pair\n"); return 0; }
        Pool pool;
        pool.insert(ka, 0, 1);  // idx 0
        pool.insert(kb, 0, 1);  // idx 1 (same bucket -> chain)
        const uint32_t h = al::calcHash(ka.bytes(), ka.kSize) & 0xFFu;
        if (pool.buckets[h] == 0) throw std::runtime_error("collision: bucket empty");
        if (pool.buckets[h] & Pool::kDirect)
            throw std::runtime_error("collision: expected a chain, got a direct slot");
        // Remove idx 0 (ka). kb should survive + be findable.
        pool.remove(0);
        if (pool.find(ka) != NOTFOUND)
            throw std::runtime_error("collision: ka should be gone");
        if (pool.find(kb) == NOTFOUND)
            throw std::runtime_error("collision: kb should survive");
    }
    printf("[PASS] remove_collision: chain bucket cleaned up\n");

    printf("\nAll gfx_al_hashpool tests passed.\n");
    return 0;
}
