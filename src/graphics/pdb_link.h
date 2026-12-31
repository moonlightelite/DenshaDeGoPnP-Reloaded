// src/graphics/pdb_link.h — the _pdbctl block layout, the data-tag host
// registry, and objLinkPdb (0x200fc4). Dependency-free so both the render
// layer and the unit tests can include it without the seam-definition
// header (train_seams.h includes this file).
#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace dgf {
namespace gfx {

// The _pdbctl block (0x30 bytes): texDirPtr @ +0x8, dataTag @ +0xc,
// dataCount @ +0x1c, loadVariant @ +0x2c.
struct PdbCtl {
    uint32_t pad00[2] = {0, 0};  // +0x00..0x07 reserved
    uint32_t texDirPtr = 0;      // +0x08 (the texture-direction table, u32 ptr)
    uint32_t dataTag = 0;        // +0x0c (the DAT tag, u32 ptr)
    uint32_t pad10[3] = {0};     // +0x10..0x1b reserved
    uint32_t dataCount = 0;      // +0x1c
    uint32_t pad20[2] = {0};     // +0x20..0x27 reserved
    uint32_t inUseFlg = 0;       // +0x28 (the in-use/ready flag openPdbID sets)
    uint32_t loadVariant = 0;    // +0x2c (!= 0 = the loaded/extended-texture)
};
static_assert(sizeof(PdbCtl) == 0x30, "the _pdbctl block is 0x30 bytes");
static_assert(offsetof(PdbCtl, texDirPtr) == 0x08, "texDirPtr @ +0x08");
static_assert(offsetof(PdbCtl, dataTag) == 0x0c, "dataTag @ +0x0c");
static_assert(offsetof(PdbCtl, dataCount) == 0x1c, "dataCount @ +0x1c");
static_assert(offsetof(PdbCtl, inUseFlg) == 0x28, "inUseFlg @ +0x28");

// ── The PDB data-tag host registry ──────────────────────────────────────────
// The byte-exact PdbCtl keeps dataTag (+0xc) as a u32 word (the original's
// flat 32-bit pointer). On the 64-bit host a raw pointer cannot live in a
// u32 field, so the producers register the host pointer here and store the
// returned token; objLinkPdb resolves through this table. Token 0 = null.
// Registration is idempotent (the same host pointer returns the same
// token), the table grows on demand (no fixed capacity), and tokens are
// stable until pdbHostTagReset() (the init/teardown cycle may clear it;
// PdbCtl words holding older tokens die with the reset, matching the
// original's data reload discarding the flat pointers).
inline std::vector<std::pair<const void*, uint32_t>>& pdbHostTagTable() {
    static std::vector<std::pair<const void*, uint32_t>> table;
    return table;
}
inline uint32_t pdbHostTagRegister(const void* host) {
    if (host == nullptr) return 0;
    auto& table = pdbHostTagTable();
    for (size_t i = 0; i < table.size(); ++i)
        if (table[i].first == host)
            return table[i].second;                    // idempotent
    const uint32_t token = static_cast<uint32_t>(table.size() + 1);
    table.push_back({host, token});
    return token;
}
inline const void* pdbHostTagResolve(uint32_t token) {
    auto& table = pdbHostTagTable();
    return (token == 0 || token > table.size())
        ? nullptr : table[token - 1].first;
}
inline void pdbHostTagReset() { pdbHostTagTable().clear(); }
// The typed resolver for the PdbCtl blocks registered here (the consumers
// of the objctl modelPtr token — rendPdbDirectWithAttr's +0x8/+0x2c reads).
inline PdbCtl* pdbFromToken(uint32_t token) {
    return static_cast<PdbCtl*>(const_cast<void*>(pdbHostTagResolve(token)));
}

// ── objLinkPdb (0x200fc4) — the sub-object linker ───────────────────────────
// Links record `obj` to sub-object `subIdx` of the parent _pdbctl: gates on
// the record ACTIVE (flags bit 31 = negative) and the index within the
// parent's dataCount (+0x1c); stores the index (+0xd0), the parent token
// (+0xd4), and the sub-entry pointer (+0xd8) resolved from the parent's
// dataTag registry entry (8-byte entries, entry n at +n*8).
// Disassembly-verified 0x200fc4-0x200fec.
struct TrainObjCtl;
inline void objLinkPdb(TrainObjCtl& obj, const PdbCtl& pdb, int32_t subIdx);

}  // namespace gfx
}  // namespace dgf

// The definition needs the complete TrainObjCtl — included after the struct.
#include "train_objctl.h"

namespace dgf {
namespace gfx {

inline void objLinkPdb(TrainObjCtl& obj, const PdbCtl& pdb, int32_t subIdx) {
    if (static_cast<int32_t>(obj.flags) >= 0) return;
    if (static_cast<uint32_t>(subIdx) >= pdb.dataCount) return;
    const auto* tag = static_cast<const uint32_t*>(
        pdbHostTagResolve(pdb.dataTag));
    if (tag == nullptr) return;
    obj.dataIdx = static_cast<uint32_t>(subIdx);
    obj.modelPtr = pdbHostTagRegister(&pdb);   // the registry token
    obj.datPtr = tag[static_cast<uint32_t>(subIdx) * 2u];
}

}  // namespace gfx
}  // namespace dgf
