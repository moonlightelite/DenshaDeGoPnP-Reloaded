// src/graphics/al_hashpool.h — ALHashPoolImp (the AL framework hash pool), the
// 64-bit re-implementation of the original's `ALHashDicImp<Key, Value, 256>`
// open-addressing pool.
//
// Source of truth: Ghidra program `dgf` — the pool protocol as exercised by
// DALPrimDrawStart (0x19b65c) and DALPrimExecCommand (0x19e17c), cross-checked
// against the already-ported poolFind/poolInsert in draw_family.h (the
// same three-way bucket test, ported from the sprite/prim/model draw family).
//
// THE PROTOCOL (32-bit original, kept 64-bit here):
//   * A 256-word DIRECTORY, indexed by the low byte of ALCalcHash(key).
//     Per bucket: 0 = empty; a SIGN-SET word = a direct slot (slot = word>>1);
//     an unsigned word = an index into the chain pool (chain = word, 1-based).
//   * The ENTRY array is the value storage (key + value side-by-side). The
//     original's value for the prim retained maps is a std::vector<ALPrim*>;
//     the use maps carry a use-count. This template keeps the port's
//     {key, nodes, useCount} entry (the same shape draw_family.h's ALHashPool
//     uses, so the retained/use maps stay one type end-to-end).
//   * find: three-way bucket test (empty / direct / chain-walk) + key memcmp.
//   * insert: add-or-extend; a second key in a direct bucket converts the
//     bucket to a two-slot chain.
//   * remove (the original's ALHashPoolItem::Remove + ALArrayBaseImp::Remove,
//     the GC operation DALPrimExecCommand performs on a fully-unreferenced key):
//     swap the LAST entry into the removed slot, redirect the directory
//     reference that named the last entry to the removed index, then drop the
//     last entry from its bucket (direct slot cleared, or chain slot erased)
//     and decrement the size.
//
// ALCalcHash (the original's polynomial hash, confirmed in the porting
// notes: hash = hash * 31 + byte) is provided here as a real function so the
// pool is self-contained; draw_family.h keeps its s_hash SEAM (the host binds
// the real one) — both compute the identical value.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace dgf {
namespace gfx {
namespace al {

// ALCalcHash (the original's polynomial hash): hash = hash * 31 + byte,
// over the whole key image.
inline uint32_t calcHash(const uint8_t* data, size_t n) {
    uint32_t h = 0;
    for (size_t i = 0; i < n; ++i) h = h * 31u + static_cast<uint32_t>(data[i]);
    return h;
}

// The per-entry node-list (the original's std::vector<ALPrim*> / <ALNode*>).
using NodeList = std::vector<uintptr_t>;

// ALHashPoolImp<Key>: the 64-bit open-addressing pool. Key must expose
// `bytes()` (the hash/memcmp image) and `kSize` (its byte width).
template <typename Key>
struct ALHashPoolImp {
    struct Entry {
        Key       key;       // the key image
        NodeList  nodes;     // the retained object nodes
        uint32_t  useCount = 0;  // the use-count (the use maps' value)
    };
    struct Chain {
        std::vector<uint32_t> slots;  // the slot-index array
        uint32_t count = 0;           // slot count
    };

    std::vector<Entry>  entries;   // the entry array (the value storage)
    std::vector<Chain>  chains;    // the chain pool
    uint64_t            buckets[256] = {0};  // the 256-entry directory
    uint32_t            size = 0;            // the entry count

    static constexpr uint64_t kDirect = 0x8000000000000000ULL;  // the sign bit

    Entry&  entryAt(uint32_t i) { return entries[i]; }
    const Entry& entryAt(uint32_t i) const { return entries[i]; }
    Chain&  chainAt(uint32_t i) { return chains[i]; }
    uint32_t count() const { return size; }
    void reset() {
        entries.clear();
        chains.clear();
        size = 0;
        for (auto& b : buckets) b = 0;
    }

    // ── find (the byte-exact three-way bucket test) ──────────────────────
    // Returns the entry index for `key`, or 0xFFFFFFFF if absent.
    uint32_t find(const Key& key) const {
        const uint32_t h = calcHash(key.bytes(), Key::kSize) & 0xFFu;
        const uint64_t b = buckets[h];
        if (b == 0) return 0xFFFFFFFF;                       // empty
        if (b & kDirect) {                                   // direct slot
            const uint32_t idx = (uint32_t)(b >> 1);
            return std::memcmp(&key, &entries[idx].key, Key::kSize) == 0
                       ? idx : 0xFFFFFFFF;
        }
        const Chain& c = chains[(uint32_t)b - 1];            // chain (b = idx+1)
        for (uint32_t i = 0; i < c.count; ++i) {
            const uint32_t idx = c.slots[i];
            if (std::memcmp(&key, &entries[idx].key, Key::kSize) == 0)
                return idx;
        }
        return 0xFFFFFFFF;
    }

    // ── insert (add-or-extend; byte-exact control flow) ──────────────────
    // Inserts `key` (carrying `node` / `use`) into the pool; on a bucket
    // collision a direct slot converts to a two-slot chain. Returns the entry
    // index (the existing one on a key match, with its node-list extended).
    uint32_t insert(const Key& key, uintptr_t node, uint32_t use) {
        const uint32_t h = calcHash(key.bytes(), Key::kSize) & 0xFFu;
        const uint64_t b = buckets[h];
        if (b == 0) {
            entries.push_back(Entry{key, NodeList{node}, use});
            const uint32_t idx = (uint32_t)entries.size() - 1;
            buckets[h] = (idx << 1) | kDirect;
            size++;
            return idx;
        }
        if (b & kDirect) {
            const uint32_t idx = (uint32_t)(b >> 1);
            if (std::memcmp(&key, &entries[idx].key, Key::kSize) == 0) {
                entries[idx].nodes.push_back(node);
                entries[idx].useCount = use;
                return idx;
            }
            entries.push_back(Entry{key, NodeList{node}, use});
            const uint32_t nidx = (uint32_t)entries.size() - 1;
            Chain& c = chains.emplace_back(Chain{});
            c.slots = {idx, nidx};
            c.count = 2;
            buckets[h] = (uint64_t)chains.size();  // chain = idx+1
            size++;
            return nidx;
        }
        Chain& c = chains[(uint32_t)b - 1];
        for (uint32_t i = 0; i < c.count; ++i) {
            const uint32_t idx = c.slots[i];
            if (std::memcmp(&key, &entries[idx].key, Key::kSize) == 0) {
                entries[idx].nodes.push_back(node);
                entries[idx].useCount = use;
                return idx;
            }
        }
        entries.push_back(Entry{key, NodeList{node}, use});
        const uint32_t nidx = (uint32_t)entries.size() - 1;
        c.slots.push_back(nidx);
        c.count++;
        size++;
        return nidx;
    }

    // ── remove (ALHashPoolItem::Remove + ALArrayBaseImp::Remove) ─────────
    // Removes entry `idx` (the GC operation DALPrimExecCommand performs on a
    // fully-unreferenced key). The original's sequence:
    //   1. Remove the directory ref that names `idx` (for idx's own key);
    //   2. if idx is not the last entry: copy the last entry into idx's slot,
    //      remove the directory ref that names `last`, and add a ref naming
    //      `idx` for last's key;
    //   3. drop the last entry, size--.
    // The node TOKENS are host-owned (the engine's ALPrim objects) and are
    // destroyed by the host's Destroy call, not here (the std::vector move
    // frees the removed entry's node-vector storage).
    // Directory primitives:
    void removeSlotFromBucket(uint32_t h, uint32_t slot) {
        uint64_t& b = buckets[h];
        if (b & kDirect) {
            if ((uint32_t)(b >> 1) == slot) b = 0;
        } else {
            Chain& c = chains[(uint32_t)b - 1];
            for (auto it = c.slots.begin(); it != c.slots.end(); ) {
                if (*it == slot) it = c.slots.erase(it);
                else ++it;
            }
            c.count = (uint32_t)c.slots.size();
            if (c.count == 0) b = 0;
            else if (c.count == 1) b = (c.slots[0] << 1) | kDirect;  // collapse
        }
    }
    void addSlotToBucket(uint32_t h, uint32_t slot) {
        uint64_t& b = buckets[h];
        if (b == 0) {
            b = (slot << 1) | kDirect;
            return;
        }
        if (b & kDirect) {
            const uint32_t existing = (uint32_t)(b >> 1);
            Chain& c = chains.emplace_back(Chain{});
            c.slots = {existing, slot};
            c.count = 2;
            b = (uint64_t)chains.size();  // chain = idx+1
            return;
        }
        Chain& c = chains[(uint32_t)b - 1];
        c.slots.push_back(slot);
        c.count++;
    }
    void remove(uint32_t idx) {
        if (size == 0) return;
        const uint32_t last = size - 1;
        const uint32_t idxHash = calcHash(entries[idx].key.bytes(), Key::kSize) & 0xFFu;
        const uint32_t lastHash = calcHash(entries[last].key.bytes(), Key::kSize) & 0xFFu;
        // 1. Drop the directory ref naming `idx` (for idx's own key).
        removeSlotFromBucket(idxHash, idx);
        // 2. Swap the last entry into idx's slot (if not already the last).
        if (idx != last) {
            entries[idx] = std::move(entries[last]);
            removeSlotFromBucket(lastHash, last);
            addSlotToBucket(lastHash, idx);
        }
        // 3. Drop the last entry + size--.
        entries.pop_back();
        size--;
    }
};

}  // namespace al
}  // namespace gfx
}  // namespace dgf
