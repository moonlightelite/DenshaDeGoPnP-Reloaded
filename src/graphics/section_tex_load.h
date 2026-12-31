// src/graphics/section_tex_load.h — the section-texture DAT load
// (the clean-room materialization of the original's line scene-texture
// archives → the _SectionTextureDatHead/_SectionTextureDatTag word pair).
//
// ── Provenance (decompile-verified 2026-09-23, Ghidra program `dgf`) ─────
//
// A line's scene-texture archives are the *Texture{D,N}*.aar entries of the
// stage archive list (DGF_StageDataTable +0x4c, kStageArchiveLists — entry
// [0] is the *Model.aar, the rest are the scene atlases). The original reads
// them in Map_Read (0x1edf9d) / Map_Change (0x1ee195): per archive,
// ALArchiveImp::CreateTry opens it; the texture-classified archives (the AL
// engine's class word 0x40000000) get every entry turned into an ALTexture
// (ALTextureImp::CreateTry(entryID & 0xffffff)) and pushed onto MapTexList,
// while the model archive is stashed in MapAar. Each shipped archive holds
// exactly one ALTX container ("MergeImage*.atx") with a single 4096-wide
// ALIG (ETC1 or EC1A) image; the shipped ALAR entry IDs (the ALTexture IDs)
// are e.g. ChuoTextureD0..D5 = 0x200000, 0x201a18, 0x2017dd, 0x2017df,
// 0x201a19, 0x201a1a (the D and N variants share the same ID space).
//
// The DB2 model renderers consume the section-texture DAT:
//   _SectionTextureDatHead (0x6f0568) / _SectionTextureDatTag (0x6f0564),
// read by PdbRendModelWin (0x202f4c, the far afar pass via
// MapAnim_AfaeModel 0x1ef161), trRilRendOkiModel (0x2075dc),
// trRilRendWallModel (0x207514), trRilRendWallModel2 (0x207584),
// SetMapTexTrans (0x1ef30c), MapTexTrans (0x1ef358), TreeComRend (0x1fffxx).
//
// In the shipped binary _SectionTextureDatHead is written ONLY by MapInit
// (0x1ed218: the reset to 0 — the sole WRITE in the xref audit for both
// 0x6f0564 and 0x6f0568). The per-area section-texture files
// (cddata/mapdata/<line>_<D|N>/sectxmNN.dat, named by the stage
// GetSecTxmTbl, e.g. SecTxmChuoA_D_TBL @0x556ce0 / SecTxmChuoA_N_TBL
// @0x556ba8) are posted by NO live load path: the only other references are
// the dead GetMapTexFile (0x1ee784) / GetMapSecTxmFileSizeMax (0x1ee7f0)
// and the area-validity guard inside GameLoadDataMap (0x1ee6bc) — and the
// sectxm files are absent from the clean-room Data/ extraction (areapac +
// map.dat only). The original's section-texture upload walker
// (TransSectionTexAll 0x209bd4) has zero callers.
//
// This header therefore materializes the missing sectxm content in the
// clean room: one TXM record per line texture-archive entry, in the
// original's exact DAT/TXM layout, from the shipped .aar contents (the ALAR
// entry IDs + the ALIG image dims). The records are allocated below 4GB so
// the 32-bit pair tokens are real host pointers on a 64-bit build (the
// repo's MAP_32BIT convention, cf. init_kanji.h / seam_mirrors.h).
//
// ── Original layouts (byte-verified) ──────────────────────────────────────
//   DAT head : +0x00 "dAT\0" (the post-DatMapping magic; the file form is
//              "DAT\0" — DatMapping 0x1b1d5c rewrites byte 0 to 'd'),
//              +0x04 count (u32), +0x08 the (ptr, size) pair table
//              (DatGetTag 0x1b1d91 = head + 8; the consumer reads the count
//              at head + 4, cf. TransSectionTexAll `*(int*)(head+4)`).
//   pair     : 8 bytes — +0x00 ptr (u32 → TXM_HEAD), +0x04 size (0x10).
//              _SectionTextureDatTag (0x6f0564) is the same table (the
//              stepper walks `*(TXM_HEAD**)(tag + i*8)` — the pair's ptr
//              word).
//   TXM_HEAD : 16 bytes — byte-identical to maptxm_detail::TxmHead:
//              +0x00 u8 format0 (PSM code & 0x3f), +0x01 u8 gs_psm0,
//              +0x02 u16 width0, +0x04 u16 height0, +0x06 i16 texID0,
//              +0x08 u8 format1 (0xff = no CLUT), +0x09 u8 state,
//              +0x0a u16 width1, +0x0c u16 height1, +0x0e i16 texID1.
//              The shipped map texture records (map.dat TextureWork DAT)
//              show format0 = 0x14 (PSMCT32FB, the compressed 32-bpp
//              format) + gs_psm0 = 0x2c for the line's compressed
//              textures — this port uses the same pair.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(__x86_64__) && (defined(__linux__) || defined(__APPLE__))  // macOS x86_64 (Rosetta, pagezero-less link): MAP_32BIT works
#include <sys/mman.h>
#endif

#include "low4gb.h"                 // Windows sub-4GB arena (low4GbAlloc fallback)
#include "../assets/alar.h"         // loadAlar, extractAlarEntry, ArchiveEntry
#include "../assets/texture_mesh.h"  // walkAltxChildren, parseAlig*Image

namespace dgf {
namespace section_tex {

// TXM_HEAD (16 bytes) — byte-identical to maptxm_detail::TxmHead (the
// +0x02 width0 / +0x06 texID0 / +0x09 state / +0x0e texID1 offsets are the
// ones the MapTexTrans stepper and the tdbTransTexAll parity walk read).
struct TxmHead {
    uint8_t  format0;   // +0x00 (PSMCT32FB = 0x14 for the line ETC1 art)
    uint8_t  gs_psm0;   // +0x01 (0x2c — the shipped map record's value)
    uint16_t width0;    // +0x02 (the ALIG image width)
    uint16_t height0;   // +0x04 (the ALIG image height)
    int16_t  texID0;    // +0x06 (the ALTexture image id, i16-stored)
    uint8_t  format1;   // +0x08 (0xff = no second image/CLUT)
    uint8_t  state;     // +0x09 (state_level_count; 0 = not yet transferred)
    uint16_t width1;    // +0x0a (0 — ETC1 has no CLUT)
    uint16_t height1;   // +0x0c
    int16_t  texID1;    // +0x0e (0 — no CLUT)
};
static_assert(sizeof(TxmHead) == 0x10, "TXM_HEAD is 16 bytes");
static_assert(offsetof(TxmHead, width0) == 0x02, "width0 @+0x02");
static_assert(offsetof(TxmHead, texID0) == 0x06, "texID0 @+0x06");
static_assert(offsetof(TxmHead, state) == 0x09, "state @+0x09");
static_assert(offsetof(TxmHead, texID1) == 0x0e, "texID1 @+0x0e");

// DAT tag pair (8 bytes) — the original's (u32 ptr, u32 size) width; on the
// 64-bit host the ptr is a real low-4GB address (the MAP_32BIT mapping), so
// the DB2 walk's zero-extend of the token resolves it directly.
struct DatPair {
    uint32_t ptr;   // → TxmHead
    uint32_t size;  // 0x10
};
static_assert(sizeof(DatPair) == 8, "the DAT pair is 8 bytes");

// The original DAT header (8 bytes) + pair (8) + txm (16) sizes.
constexpr size_t kHeadBytes = 8;
constexpr size_t kPairBytes = 8;
constexpr size_t kTxmBytes = 0x10;

namespace detail {

// The low-4GB allocation the 32-bit pair tokens must resolve (the repo's
// MAP_32BIT convention — cf. init_kanji.h's kanjiPoolAlloc / the
// seam_mirrors.h XmallocAlign binding; the non-x86_64 fallback is a plain
// malloc).
inline void* low4GbAlloc(size_t n) {
#if defined(__x86_64__) && (defined(__linux__) || defined(__APPLE__))  // macOS x86_64 (Rosetta, pagezero-less link): MAP_32BIT works
    void* p = ::mmap(nullptr, n, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (p != MAP_FAILED) return p;
#endif
    if (void* w = dgf::low4gb::alloc(n, 16)) return w;  // Windows: sub-4GB arena
    return std::malloc(n);
}

inline void low4GbFree(void* p, size_t n) {
#if defined(__x86_64__) && (defined(__linux__) || defined(__APPLE__))  // macOS x86_64 (Rosetta, pagezero-less link): MAP_32BIT works
    if (p) ::munmap(p, n);
#else
    if (dgf::low4gb::owns(p)) return;  // arena block: bump-allocated, not freed
    (void)n;
    std::free(p);
#endif
}

}  // namespace detail

// The loaded section-texture DAT (the process-global mirror of the
// original's 0x6f0564/0x6f0568 word pair). One low-4GB mapping holds the
// original's layout end to end:
//   [u32 "dAT\0"][u32 count][DatPair × N][TxmHead × N]
// so _SectionTextureDatHead = the mapping base (DatGetTag = base + 8 → the
// pairs; count at base + 4) and _SectionTextureDatTag = base + 8 (the pair
// table the stepper walks at 8-byte stride).
struct SectionTextureDat {
    void*  lowMemBase = nullptr;   // the low-4GB mapping (the tokens point
                                   // here — never copied)
    size_t lowMemSize = 0;

    // Per-record archive identity (index-aligned with the pair/record
    // tables): the original's ALTexture side.
    std::vector<uint32_t> entryIds;     // ALAR entry id & 0xffffff
    std::vector<std::string> archiveNames;  // the source .aar path
    // uploadedSlot: 0 when the record's texture is the resident GPU upload
    // (the scene atlas loadSceneAtlas queued — the variant [1] of the stage
    // list), -1 when the variant is not resident (the original streams the
    // per-area subsets via the missing sectxm files; the clean room keeps
    // the D0/N0 atlas only, the documented reduction).
    std::vector<int> uploadedSlot;

    bool loaded = false;

    size_t count() const { return entryIds.size(); }
    // The DAT head token (u32) — the original's _SectionTextureDatHead word.
    uint32_t headToken() const {
        return (loaded && lowMemBase)
                   ? static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
                         lowMemBase))
                   : 0;
    }
    // The tag-table token — the original's _SectionTextureDatTag word
    // (DatGetTag(head) = head + 8).
    uint32_t tagToken() const {
        return (loaded && lowMemBase)
                   ? static_cast<uint32_t>(
                         reinterpret_cast<uintptr_t>(lowMemBase) + 8)
                   : 0;
    }
    const uint8_t* base() const {
        return static_cast<const uint8_t*>(lowMemBase);
    }
    const TxmHead* txmAt(size_t i) const {
        if (!loaded || !lowMemBase || i >= count()) return nullptr;
        return reinterpret_cast<const TxmHead*>(
            static_cast<const uint8_t*>(lowMemBase) + kHeadBytes +
            kPairBytes * count() + kTxmBytes * i);
    }
    const DatPair* pairs() const {
        if (!loaded || !lowMemBase) return nullptr;
        return reinterpret_cast<const DatPair*>(
            static_cast<const uint8_t*>(lowMemBase) + kHeadBytes);
    }
};

// The process-global mirror (the original's 0x6f0564/0x6f0568 block).
inline SectionTextureDat& store() {
    static SectionTextureDat s;
    return s;
}

// freeSectionTextureDat — the Map_Free side (the original's texture release
// is the MapTexList clear in Map_Read's re-load branch; the clean-room DAT
// drops with the line change).
inline void freeSectionTextureDat() {
    SectionTextureDat& s = store();
    if (s.lowMemBase) {
        detail::low4GbFree(s.lowMemBase, s.lowMemSize);
    }
    s.lowMemBase = nullptr;
    s.lowMemSize = 0;
    s.entryIds.clear();
    s.archiveNames.clear();
    s.uploadedSlot.clear();
    s.loaded = false;
}

// One parsed archive entry (the first parse's record).
namespace detail {
struct TexRec {
    uint32_t id24 = 0;
    uint16_t width = 4096;   // the shipped atlases
    uint16_t height = 4096;
    int uploadedSlot = -1;
    std::string archive;
};

// Parse one texture archive (the Map_Read texture branch's per-archive
// work): ALAR entries → ALTX children → ALIG dims. Appends one TexRec per
// ALAR entry. Returns false when the file is not a readable ALAR texture
// archive (the model archive lands here — skipped, like the original's
// non-texture classification).
inline bool parseTexArchive(const std::string& path, int aIndex,
                            int uploadedVariantIndex,
                            std::vector<TexRec>& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long fsz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> raw(static_cast<size_t>(fsz > 0 ? fsz : 0));
    if (!raw.empty() && std::fread(raw.data(), 1, raw.size(), f) != raw.size()) {
        std::fclose(f);
        return false;
    }
    std::fclose(f);
    if (raw.empty()) return false;

    std::vector<ArchiveEntry> entries;
    try {
        entries = loadAlar(raw.data(), raw.size());
    } catch (std::exception&) {
        return false;  // not an ALAR
    }
    if (entries.empty()) return false;

    std::vector<uint8_t> atx;
    try {
        atx = extractAlarEntry(raw.data(), raw.size(), entries[0]);
    } catch (std::exception&) {
        return false;
    }
    std::vector<AltxImageChild> children =
        walkAltxChildren(atx.data(), atx.size());

    for (size_t e = 0; e < entries.size(); ++e) {
        TexRec r;
        r.id24 = entries[e].id & 0xffffffu;
        r.archive = path;
        r.uploadedSlot =
            (static_cast<int>(aIndex) == uploadedVariantIndex) ? 0 : -1;
        if (e < children.size()) {
            AligEtc1Image img{};
            if (parseAligEtc1Image(atx.data(), atx.size(),
                                   children[e].aligOffset, img)) {
                r.width = static_cast<uint16_t>(img.width & 0xffff);
                r.height = static_cast<uint16_t>(img.height & 0xffff);
            } else {
                AligEtc1Image ec{};
                if (parseAligEc1aImage(atx.data(), atx.size(),
                                       children[e].aligOffset, ec)) {
                    r.width = static_cast<uint16_t>(ec.width & 0xffff);
                    r.height = static_cast<uint16_t>(ec.height & 0xffff);
                }
            }
        }
        out.push_back(r);
    }
    return true;
}
}  // namespace detail

// loadSectionTextureDat — the port of the texture-archive branch of
// Map_Read (0x1edf9d). For each path (the line's *Texture{D,N}*.aar
// archives, in stage-list order; entry [0] of the authored list — the
// *Model.aar — is skipped exactly as the original's non-texture
// classification skips it): open the ALAR (the original's
// ALArchiveImp::CreateTry), and for each entry (the original's
// ALTextureImp::CreateTry(entryID & 0xffffff) loop) materialize one TXM
// record:
//   format0 = 0x14 / gs_psm0 = 0x2c (the shipped map TXM records' PSM pair)
//   width0/height0 = the ALIG image dims (the ALIG header, parse-only —
//       the pixel upload is the host's loadSceneAtlas → queueSceneTexture)
//   texID0 = the entry id's low 16 bits (the i16 store of the ALTexture id)
//   format1 = 0xff / width1 = height1 = texID1 = 0 (ETC1 — no CLUT)
//   state = 0 (not yet transferred — the parity walks stamp it)
// and one DAT pair {&txm, 0x10}. Returns false when no archive parsed (the
// DAT stays empty; the head stays 0 = the original's untextured state).
// `uploadedVariantIndex` marks which archive (index within `archivePaths`)
// is the resident GPU upload (the scene atlas) — that record's
// uploadedSlot = 0, the rest -1.
inline bool loadSectionTextureDat(const std::vector<std::string>& archivePaths,
                                  int uploadedVariantIndex = 0) {
    freeSectionTextureDat();

    std::vector<detail::TexRec> recs;
    for (size_t a = 0; a < archivePaths.size(); ++a) {
        detail::parseTexArchive(archivePaths[a], static_cast<int>(a),
                                uploadedVariantIndex, recs);
    }
    if (recs.empty()) return false;

    const size_t n = recs.size();
    const size_t total = kHeadBytes + kPairBytes * n + kTxmBytes * n;
    uint8_t* base = static_cast<uint8_t*>(detail::low4GbAlloc(total));
    if (!base) return false;
    std::memset(base, 0, total);

    // [0..3] "dAT\0" (the post-DatMapping magic).
    base[0] = 'd';
    base[1] = 'A';
    base[2] = 'T';
    base[3] = '\0';
    // [4..7] count (u32).
    const uint32_t cnt = static_cast<uint32_t>(n);
    std::memcpy(base + 4, &cnt, 4);
    // [8 .. 8+8n) the pair table; [8+8n .. +16n) the TXM records.
    DatPair* pairs = reinterpret_cast<DatPair*>(base + kHeadBytes);
    TxmHead* txms = reinterpret_cast<TxmHead*>(
        base + kHeadBytes + kPairBytes * n);
    for (size_t i = 0; i < n; ++i) {
        TxmHead& t = txms[i];
        t.format0 = 0x14;   // PSMCT32FB (the shipped map TXM pair)
        t.gs_psm0 = 0x2c;
        t.width0 = recs[i].width;
        t.height0 = recs[i].height;
        t.texID0 = static_cast<int16_t>(recs[i].id24 & 0xffffu);
        t.format1 = 0xff;   // no CLUT (ETC1)
        t.state = 0;
        t.width1 = 0;
        t.height1 = 0;
        t.texID1 = 0;
        pairs[i].ptr = static_cast<uint32_t>(
            reinterpret_cast<uintptr_t>(&txms[i]));
        pairs[i].size = 0x10;
    }

    SectionTextureDat& s = store();
    s.lowMemBase = base;
    s.lowMemSize = total;
    for (size_t i = 0; i < n; ++i) {
        s.entryIds.push_back(recs[i].id24);
        s.archiveNames.push_back(recs[i].archive);
        s.uploadedSlot.push_back(recs[i].uploadedSlot);
    }
    s.loaded = true;

    std::printf("Section texture DAT: %zu records (head=0x%x tag=0x%x)\n",
                n, s.headToken(), s.tagToken());
    // 2026-10-05 (addendum 365n): the eid→archive mapping log — the oki
    // textureIds resolve against these entry ids to pick the D0-D5 plane;
    // the mapping order is the plane-index law.
    for (size_t i = 0; i < n && i < 8; ++i)
        std::printf("[eidmap] %zu: id=0x%06x archive=%s uploaded=%d\n", i,
                    s.entryIds[i], s.archiveNames[i].c_str(),
                    s.uploadedSlot[i]);
    return true;
}

}  // namespace section_tex
}  // namespace dgf
