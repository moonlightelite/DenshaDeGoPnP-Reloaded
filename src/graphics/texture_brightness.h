// src/graphics/texture_brightness.h - the byte-exact port of the original's
// texture-fetch head resolver and the train/station brightness & texture-index
// tables:
//
//   getTxmDatHead   (0x213ffc)  _txm_dat head-array resolve
//   shadeSetLocate  (0x20e4f5)  shade-slot (x,y) locate
//   getStationTxmNo (0x1d1a65)  station texture-index formula (typeno table 0x429b88)
//   getTrainBriNo   (0x1ed0ad)  train brightness-id table (0x42c4a8)
//   setBriTrainRgbA (0x1b21b5)  train brightness RGB slot write (row base +0x604)
//   chgKRGB         (0x1e2199)  kanji glyph colour pass
//
// Source of truth: the Ghidra decompilations of the `dgf` program
// (ARM/little/32/v8, image base 0x8000) + the rodata table dumps + the original
// _txm_dat struct (which the sibling ports release_al_texture.h 0x2141b9 /
// map_txm_dat.h 0x213f51 cast to). The effective scalar math is taken directly
// from the decompilations (which already resolve the NEON/IT ops to their
// computed result); the 32-bit addresses are the audit trail.
//
// The _txm_dat the port keeps is NOT the original's 32-bit struct. The port
// synthesizes a host-modeled package (readCommonTextureDecode, native_ports.
// h:4172) with packMode at +0x00 and a host-width blob table inline at +0x08;
// getTxmDatHead reads THAT layout (the original's byte-exact offsets are
// documented on the function). The kanji pool is bound through the 0x6d6548
// kanjiSys block seam (kmBuff +0x50, kmBuff_end +0x54, 0x50-byte slots),
// matching init_kanji.h / prockanji.h.
//
// The native_ports.h stubs (marked [REVISIT] (reviewed 2026-09-12)) forward to these bodies at
// integration; the p_kanjiSys + p_stationTxmTypeno seams are bound in the host
// (seam_mirrors.h) to the same 0x6d6548 mirror / the authored typeno rodata.

#pragma once

#include <cstddef>
#include <cstring>
#include <cstdint>

namespace dgf {
namespace gfx {

// -- The _txm_dat head-resolve parameter record (the port's comMem layout) ---
// The port does NOT keep the original's 32-bit _txm_dat. readCommonTextureDecode
// (native_ports.h:4172) synthesizes a host-modeled package:
//     +0x00  packMode   (the 4-byte word; comMem is always 1)
//     +0x04  (padding, 4 bytes)
//     +0x08  blob table (host-width pointers, stride sizeof(void*))
// and points GameState::comMem at it. Every getTxmDatHead caller in the port
// (procLoadPut, pad_proc, input) resolves through this comMem, so the resolver
// must read THIS layout. The original's byte-exact layout is documented on
// getTxmDatHead below for reference.

namespace texture_brightness_detail {

// ── Pointer helpers (the original is 32-bit; the host is 64-bit) ─────────────
// 32-bit field -> pointer (the original's 32-bit ARM pointer read; the host is
// 64-bit, so the field holds the low 32 bits of a low-4GB pointer). Mirrors
// prockanji_detail::asPtr.
inline void* asPtr32(const void* p) {
    return reinterpret_cast<void*>(
        static_cast<uint32_t>(*reinterpret_cast<const uint32_t*>(p)));
}

// (int)(short)v — truncate to 16 bits and sign-extend to 32 bits (the
// decompiler's `(int)(short)param_N` colour writes).
inline int32_t se16(int v) {
    return static_cast<int32_t>(((v & 0xffff) ^ 0x8000) - 0x8000);
}

// ── The kanjiSys block (0x6d6548): kmBuff +0x50, kmBuff_end +0x54 ────────────
// Matched to init_kanji.h / prockanji.h's p_kanjiSys (the host binds all the
// per-header p_kanjiSys seams to the same 0x6d6548 mirror).
inline uint8_t* p_kanjiSys = nullptr;  // 0x6d6548
inline void bindKanjiSys(uint8_t* p) { p_kanjiSys = p; }

// ── The station texture-index (typeno) table @ 0x429b88 ──────────────────────
// The reimpl comment's 0x4254d0 was wrong; the real base is 0x429b88 (movw
// #0x9b88 / movt #0x42 at 0x1d1a64/0x1d1a6c). The original indexes it DIRECTLY
// by `kind` (0x1d1a70 `ldr.w r3,[r3,r2,lsl#2]` — no mask); every caller
// (DispStationName / initDist / __update_distmeter / entryDispConductor) passes
// kind in {0,1}. The confirmed first 32 entries are embedded; the seam lets the
// host bind the full authored table (it continues past the 32 dumped words).
inline const int32_t kStationTxmTypeno[32] = {
    472, 604, 0, 6, 0, 6, 0, 12,         // 0x429b88
    36, 60, 84, 0, 80, 96, 108, 96,      // 0x429ba8
    128, 128, 128, 0, 4, 3, 6, 5,        // 0x429bc8
    8, 7, 9, 9, 8, 4, 3, 6,              // 0x429be8
};
inline const int32_t* p_stationTxmTypeno = kStationTxmTypeno;  // 0x429b88
inline void bindStationTxmTypeno(const int32_t* p) { if (p) p_stationTxmTypeno = p; }

}  // namespace texture_brightness_detail

// ── getTxmDatHead (0x213ffc) — the _txm_dat head-array resolver ──────────────
// ORIGINAL byte-exact logic (0x213ffc Thumb, the 32-bit _txm_dat):
//   00213ffc: cbz r0                 if (!pkg) return null
//   00213ffe: ldr r3,[r0,#0x18]      r3 = entryCount
//   00214000: cmp r1,r3; bcs ret     if (index >= entryCount) unsigned -> null
//   00214004: ldr r3,[r0,#0x14]      r3 = packMode
//   00214006: cmp r3,#1
//   0021400a: ldr.eq  r3,[r0,#0x8]   packMode==1: r3 = headPtrArray (base ptr)
//   0021400c: ldr.eq.w r0,[r3,r1,lsl#2]   ==1: head = headPtrArray[index]
//   00214010: ldr.ne  r0,[r0,#0x10]  packMode!=1: head = headArray
//   00214012: add.ne.w r0,r0,r1,lsl#4     !=1: head = headArray + index*0x10
// Original _txm_dat layout (32-bit): headPtrArray +0x08 (base ptr, 4-byte
// table stride), headArray +0x10 (0x10 stride), packMode +0x14, entryCount +0x18.
//
// PORT convention: the port's comMem (readCommonTextureDecode, native_ports.h:
// 4172) synthesizes a host-modeled _txm_dat — packMode at +0x00 and the blob
// pointer table INLINE at +0x08 (host-width, stride sizeof(void*)) — with NO
// headPtrArray base pointer and NO entryCount. Every caller resolves through
// this comMem, so the resolver reads THIS layout. mode==1 (the only path the
// comMem takes) reads the i-th blob straight from +0x08; mode!=1 falls back to
// the original's inline headArray (base +0x10, 0x10 stride) — a path the comMem
// never exercises, kept byte-exact with the original for any other _txm_dat.
// NOTE: the resolver is NOT defined here — the live getTxmDatHead is
// dgf::getTxmDatHead in gamelogic/native_ports.h (its mode==1 comMem path is
// byte-identical to the one above). A second getTxmDatHead in namespace
// dgf::gfx made unqualified calls inside namespace dgf ambiguous. The
// original's byte-exact logic is documented in the comment above (reference).

// ── shadeSetLocate (0x20e4f5) — set each shade slot's (x, y) ─────────────────
// _sprshade layout (32-bit original offsets): +0x7c is the start of an inline
// array of `count` slot-record pointers (4-byte entries); +0xdc is `count`.
// Each pointed-to record takes its x at +0x18 and y at +0x1c.
//   0020e4f6: ldr r4,[r0,#0xdc]      r4 = count
//   0020e4fa: cmp r4,#0; ble ret     if (count <= 0) return
//   0020e4fe: add.w r4,r0,r4,lsl#2   end = p + count*4
//   TOP:  0020e502: ldr r3,[r0,#0x7c]    r3 = *(p + 0x7c)  (a slot-record ptr)
//          0020e504: adds r0,#4         p += 4
//          0020e506: cmp r0,r4
//          0020e508: str r1,[r3,#0x18]  *rec+0x18 = x
//          0020e50a: str r2,[r3,#0x1c]  *rec+0x1c = y
//          0020e50c: bne TOP
// HOST LAYOUT (64-bit): the host's shade group (native_ports.h shade_detail::Group, sprite_system.h SprShadeGroup) widens the head
// pointer and the 24 clone-record slots to the host pointer width, so the slots start at +0x78 + kPtr (0x7c on ARM, 0x80 on a
// 64-bit host), are kPtr apart and hold full host pointers, and `count` sits after them at +0x78 + 25 * kPtr (0xdc on ARM, 0x140
// on a 64-bit host). The original's raw offsets (+0xdc / +0x7c, 4-byte slots; Ghidra and Binary Ninja agree on 0x20e4f5) read a
// 64-bit host group wrongly (the title circle's clones stayed at (0, 0): 3075862e worked around it locally). On a 32-bit host every
// offset below equals the original's.
inline void shadeSetLocate(void* p, int x, int y) {
    if (!p) return;  // hardening (the original dereferences directly)
    char* base = static_cast<char*>(p);
    int32_t count = 0;
    std::memcpy(&count, base + 0x78 + 25 * sizeof(void*), sizeof count);  // 0x20e4f6: count (+0xdc on ARM)
    if (count <= 0) return;  // 0x20e4fa-fc (ble, signed)
    if (count > 24) count = 24;  // hardening: the group holds 24 slots (the original never exceeds it)
    for (int32_t k = 0; k < count; ++k) {  // 0x20e504-0c
        void* rec = nullptr;
        std::memcpy(&rec, base + 0x78 + sizeof(void*) + static_cast<size_t>(k) * sizeof(void*), sizeof rec);  // 0x20e502: slot k (+0x7c + 4k on ARM)
        if (!rec) continue;  // hardening (a claimed group has no null slot below count)
        int32_t* r = static_cast<int32_t*>(rec);
        r[0x18 / 4] = x;  // 0x20e508
        r[0x1c / 4] = y;  // 0x20e50a
    }
}

// ── getStationTxmNo (0x1d1a65) — the flat station texture-index formula ──────
//   001d1a64: movw r3,#0x9b88; 001d1a6c: movt r3,#0x42   r3 = 0x429b88 (typeno)
//   001d1a68: add.w r0,r0,r0,lsl#5           r0 = line*0x21
//   001d1a70: ldr.w r3,[r3,r2,lsl#2]         r3 = typeno[kind]  (no mask)
//   001d1a74: add r0,r3                      r0 += typeno[kind]
//   001d1a76: add r0,r1                      r0 += station
// (line = param_1, station = param_2, kind = param_3)
inline int getStationTxmNo(int line, int station, int kind) {
    return line * 0x21 +
           texture_brightness_detail::p_stationTxmTypeno[kind] + station;
}

// ── getTrainBriNo (0x1ed0ad) — the train brightness-id table ─────────────────
//   001ed0ac: subs r0,#0xb4
//   001ed0ae: cmp r0,#3
//   001ed0b0: ittte ls
//   001ed0b2: movw.ls r3,#0xc4a8; 001ed0b6: movt.ls r3,#0x42   r3 = 0x42c4a8
//   001ed0ba: ldr.ls.w r0,[r3,r0,lsl#2]      ls: r0 = table[code-0xb4]
//   001ed0be: mov.hi.w r0,#0xffffffff        hi: r0 = -1
// Table @ 0x42c4a8 = {1, 1, 1, 0}.
inline int getTrainBriNo(int code) {
    static const int32_t kTrainBriNo[4] = {1, 1, 1, 0};  // 0x42c4a8
    if (static_cast<uint32_t>(code) - 0xb4u < 4u)
        return kTrainBriNo[code - 0xb4];
    return -1;
}

// ── setBriTrainRgbA (0x1b21b5) — write a train brightness RGB slot ───────────
// _britrain layout: +0x00 is `index` (>= 0 means the train is active, cf.
// freeBriTrain at 0x1b2241 which sets it to -1); the per-window colour array
// starts at +0x604 with a 4-byte stride (the reimpl's row base of +4 was wrong).
//   001b21b4: ldr r3,[r0,#0x0]         r3 = index (+0x00)
//   001b21b6: cmp r3,#0; itt ge
//   001b21ba: add.ge.w r0,r0,r1,lsl#2   ge: r0 = p + i*4
//   001b21be: str.w.ge r2,[r0,#0x604]   ge: *(p + i*4 + 0x604) = v
inline void setBriTrainRgbA(void* p, int i, int v) {
    if (!p) return;  // hardening
    const int32_t index = *reinterpret_cast<int32_t*>(p);  // 0x1b21b4 (+0x00)
    if (index >= 0) {  // 0x1b21b6-b8 (ge, signed)
        *reinterpret_cast<int32_t*>(static_cast<char*>(p) + i * 4 + 0x604) = v;  // 0x1b21ba-be
    }
}

// ── chgKRGB (0x1e2199) — the kanji glyph colour pass ─────────────────────────
// Reads kmBuff / kmBuff_end from the 0x6d6548 kanjiSys block, walks the 0x50-
// byte slot pool, and on the slot whose id (+0x0c) matches `id`, writes the
// (short)-cast colour bytes to +0x38/+0x3c/+0x40.
//   iVar1 = kmBuff_end;
//   if (kmBuff != kmBuff_end) {
//     for (rec = kmBuff; ; rec += 0x50) {
//       if (id == *(int*)(rec + 0x0c)) {
//         *(int*)(rec + 0x38) = (short)r;
//         *(int*)(rec + 0x3c) = (short)g;
//         *(int*)(rec + 0x40) = (short)b;
//       }
//       if (rec + 0x50 == kmBuff_end) break;
//     }
//   }
inline void chgKRGB(int id, int r, int g, int b) {
    namespace d = texture_brightness_detail;
    uint8_t* K = d::p_kanjiSys;  // 0x6d6548
    if (!K) return;  // unbound pool (matches the original's empty-pool skip)
    char* start = static_cast<char*>(
        d::asPtr32(K + 0x50));  // kmBuff
    char* end = static_cast<char*>(
        d::asPtr32(K + 0x54));  // kmBuff_end
    if (start == end) return;  // empty pool
    for (char* rec = start; rec != end; rec += 0x50) {  // 0x50 stride
        if (*reinterpret_cast<int32_t*>(rec + 0x0c) == id) {  // match id
            *reinterpret_cast<int32_t*>(rec + 0x38) = d::se16(r);
            *reinterpret_cast<int32_t*>(rec + 0x3c) = d::se16(g);
            *reinterpret_cast<int32_t*>(rec + 0x40) = d::se16(b);
        }
    }
}

}  // namespace gfx
}  // namespace dgf
