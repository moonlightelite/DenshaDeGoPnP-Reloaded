// search_kanji_offset.h — searchKanjiOffset (0x1e24ec), the kanji-table
// offset binary search, byte-exact port.
//
// int searchKanjiOffset(uint16_t code, int32_t type):
//   type < 0 -> the inline searchKanjiType classify (0x1e2380; type -1 ->
//   not found). Then (the 0x6d65a0 kanjiSys global):
//     count = *(int*)(kanjiSys + (type + 6) * 4)   // +0x18 + type*4
//     table = *(int*)(kanjiSys + type * 4 + 0x24)  // +0x24 + type*4
//   (populated by initKanjiOffsetTable 0x1e2350 from the jt22.pak tag:
//   count0/1/2 = t[1]/t[2]/t[3]; table0 = t+16, table1/2 cumulative u16
//   code arrays). Binary-search the sorted u16 code table (the brief's
//   decompiled body, ported verbatim — the disasm-verified index/step
//   register split: the probe index returns, the step halves per probe,
//   the two previous probe values terminate the walk).
//
// The prior clean-room body (the rodata0..5 class tables + the standalone
// table-pointer seams) modelled data the real function does not read —
// replaced by this one. The base is a seam (bindKanjiGlyphPipeline binds
// it to kanjiSysMirror + 0x58); unbound -> -1 (not found).
#pragma once

#include <cstdint>
#include <cstring>

namespace dgf {

namespace search_kanji_offset_detail {

// 0x6d65a0 (the kanjiSys global: count[] at +0x18+type*4, table[] at
// +0x24+type*4; initKanjiOffsetTable populates +0x70/+0x74/+0x78 and
// +0x7c/+0x80/+0x84 of the 0x6d6548 mirror = these offsets).
inline const uint8_t* p_kanjiSys = nullptr;

inline uint32_t rd32(const uint8_t* p, uint32_t off) {
    uint32_t v;
    std::memcpy(&v, p + off, 4);
    return v;
}
inline void* asPtr(uint32_t w) {
    return reinterpret_cast<void*>(static_cast<uintptr_t>(w));
}

// searchKanjiType (0x1e2380) — the pure-arithmetic classifier, kept local
// for the type<0 path (this header sits before native_ports.h in the TU
// chain; the arithmetic is the disasm-verified one, identical to the
// native_ports.h definition).
inline int classify(uint16_t code) {
    const unsigned int hi = code >> 8;
    const unsigned int r1a = (hi + 0x60) & 0xff;
    const unsigned int r2a = (hi - 0x20) & 0xff;
    if (!(r2a > 0x5e && r1a > 0x3f)) return 4;
    unsigned int r2 = (hi + 0x7f) & 0xff;
    if (r2 <= 6) {
        const uint16_t sum = static_cast<uint16_t>(code + 0x7d61);
        return (sum < 0xf8) ? 3 : 0;
    }
    r2 = (hi + 0x78) & 0xff;
    if (r2 <= 0xf) return 1;
    const unsigned int r1 = (hi + 0x20) & 0xff;
    r2 = (hi + 0x68) & 0xff;
    if (r2 > 7 && r1 > 10) return -1;
    if (hi != 0x98) return 2;
    if ((code & 0xff) > 0x8f) return 2;
    return 1;
}

}  // namespace search_kanji_offset_detail

// searchKanjiOffset (0x1e24ec) — the byte-exact port.
inline int searchKanjiOffset(uint16_t code, int32_t type) {
    namespace sk = search_kanji_offset_detail;
    const uint8_t* ks = sk::p_kanjiSys;
    if (ks == nullptr) return -1;
    if (type < 0) {
        type = sk::classify(code);
        if (type < 0) return -1;
    }
    const int32_t count =
        static_cast<int32_t>(sk::rd32(ks, static_cast<uint32_t>(type + 6) * 4));
    const uint32_t tableW =
        sk::rd32(ks, static_cast<uint32_t>(type) * 4 + 0x24);
    if (count == 0 || tableW == 0) return -1;
    const uint16_t* table =
        static_cast<const uint16_t*>(sk::asPtr(tableW));

    // The decompiled body, verbatim (the disasm-verified register split:
    // iVar3 = the probe index (returned), iVar5 = the step, uVar1/uVar8 =
    // the two previous probe values).
    int32_t iVar3 = count >> 1;
    uint16_t uVar7 = table[iVar3];
    int32_t iVar5 = iVar3;
    uint16_t uVar1 = 0;
    uint16_t uVar8 = 0;
    uint16_t uVar9;
    do {
        while (true) {
            uVar9 = uVar1;
            if (code == uVar7) return iVar3;
            iVar5 = iVar5 >> 1;
            if (iVar5 == 0) iVar5 = 1;
            if (code <= uVar7) break;
            iVar3 = iVar3 + iVar5;
            uVar7 = table[iVar3];
            if (uVar7 == uVar8) return -1;
            uVar1 = uVar7;
            uVar8 = uVar9;
            if (count <= iVar3) return -1;
        }
        iVar3 = iVar3 - iVar5;
        uVar7 = table[iVar3];
    } while ((uVar7 != uVar8) && (uVar1 = uVar7, uVar8 = uVar9, -1 < iVar3));
    return -1;
}

}  // namespace dgf
