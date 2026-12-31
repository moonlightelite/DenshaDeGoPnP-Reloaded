// src/graphics/tdb_render.h — the authored-model (TDB/PDB) renderer (L4),
// ported byte-exact from the original's TdbRendModel0 (0x196fb0) +
// PdbRendModel0 (0x202490) / PdbRendModel0_R (0x203314) / PdbRend0 (0x202768).
//
// These render the "authored" models (rail beds, walls, train models) as raw
// display-lists. The logic, confirmed against ARM disassembly:
//
//   TdbRendModel0 (0x196fb0):
//       iVar1 = DatGetTag(modelPtr);            // the (ptr,size) pass table
//       if (*(uint32*)(iVar1 + pass*8 + 4)) {   // passTable[pass].size != 0
//           raw = *(uint32*)(iVar1 + pass*8);   // the raw display-list pointer
//           header = ((raw[1]*6 + 0x11) & 0xff0);
//           if ((raw[0] & 1) == 0) header += 0x80;   // bit 0 CLEAR -> +0x80
//           WinAddDB2(win, matrix, raw + header);
//       }
//     The `+0x80` is gated on `lsls r1,r1,#0x1f` + `it pl / add.pl` in the
//     disassembly = "add if the N flag is clear" = "add if raw[0] bit 0 is
//     0" (raw[0] EVEN). The decompile's `-1 < (int)(raw[0] << 31)` reads
//     backwards; the disassembly is authoritative.
//
//   PdbRendModel0 (0x202490):
//       iVar1 = DatGetTag(datHead);             // the (ptr,size) model table
//       modelPtr = *(void**)(iVar1 + modelIdx*8);
//       if (flag) { TdbRendModelSis0(winArray[2],m,1); [4] 2; [8] 3; }
//       else      { TdbRendModel0 (winArray[1],m,1); [3] 2; [7] 3; }
//     The `flag` selects BOTH the WinAddDB2_Sis variant AND the sub-window
//     set [2],[4],[8] (vs [1],[3],[7] for the base).
//
//   PdbRendModel0_R (0x203314): same as the base but the WinAddDB2_R variant,
//     sub-windows [1],[3],[7].
//
//   PdbRend0 (0x202768): the DIRECT no-texture outer — no model-table
//     indexing; modelTag is the resolved model's DAT pass-table header:
//       if (flag) { TdbRendModelSis0(winArray[2],m,1); [4] 2; [8] 3; }
//       else      { TdbRendModel0 (winArray[1],m,1); [3] 2; [7] 3; }
//
// The whole 13-function TdbRendModel* family shares this header logic,
// differing only in the downstream WinAddDB2* shading variant — captured here
// as `variant`.
//
// The L4 sink is the Db2Command queue (the WinAddDB2 seam): the emitters emit
// {win, matrix, data, pass, variant} records; the window-system consumer
// (WinAddDB2, 0x195e20) turns each into a 0x60-byte ModelInfoBuffer slot.
// No GL.

#pragma once
#include <cstring>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "math.h"  // ALMatrix

namespace dgf {
namespace gfx {

// The (pointer, size) pair a DAT container's DatGetTag resolves (8 bytes).
// Matches the original's `*(uint32*)(base + i*8)` (ptr) /
// `*(uint32*)(base + i*8 + 4)` (size) reads.
struct Db2Pair {
    uint32_t ptr;
    uint32_t size;
};

// DatGetTag (0x1b1d91): skip the 8-byte DAT header ("dAT\0" + count), return
// the (ptr,size) pair array that follows.
inline const Db2Pair* datGetTag(const void* h) {
    return reinterpret_cast<const Db2Pair*>(static_cast<const uint8_t*>(h) + 8);
}

// The WinAddDB2* shading variant (the 13-function TdbRendModel* family shares
// the header logic, differing only in this). Confirmed: base, Sis, R, NorOff.
enum Db2Variant : uint32_t {
    DB2_BASE = 0,  // WinAddDB2 (0x195e20)
    DB2_SIS = 1,   // WinAddDB2_Sis
    DB2_R = 2,     // WinAddDB2_R
    DB2_OFS_STZ = 3,      // WinAddDB2_OfsSTZ (the ETexSTOffset base path)
    DB2_SIS_OFS_STZ = 4,  // WinAddDB2_SisOfsSTZ (the ETexSTOffset sis path)
    DB2_NOR_OFF = 5,      // WinAddDB2_NorOff (0x195ed8; TdbRendModelNorOffT 0x1971f4)
};

// One raw-display-list submission: the exact inputs TdbRendModel* passes to
// WinAddDB2. `data` is the raw pointer PAST the small header.
struct Db2Command {
    uint32_t win;           // destination sub-window token (H_WIN*)
    ALMatrix matrix;        // the transform (sceVu0CopyMatrix'd by WinAddDB2)
    const uint8_t* data;    // raw display-list pointer (rawPtr + header)
    uint32_t pass;          // the pass index (1/2/3)
    uint32_t variant;       // Db2Variant
    float uv0 = 0.0f;       // the OfsSTZ uv offsets (WinAddDB2_OfsSTZ family)
    float uv1 = 0.0f;
};

// WinAddDB2-equivalent queue: the deferred raw-display-list submissions.
inline std::vector<Db2Command>& db2CommandList() {
    static std::vector<Db2Command> list;
    return list;
}
inline void db2Add(const Db2Command& cmd) { db2CommandList().push_back(cmd); }
inline void clearDb2Commands() { db2CommandList().clear(); }
inline size_t db2CommandCount() { return db2CommandList().size(); }

// TdbRendModel0 (0x196fb0): resolve the pass's (ptr,size) pair; if its size
// != 0, compute the header size and emit the raw pointer past the header.
// `modelPtr` is the model's DAT header (level 2: the (ptr,size) pass table).
inline void tdbRendModel0(uint32_t win, const ALMatrix& matrix, int pass,
                          const void* modelPtr, uint32_t variant) {
    const Db2Pair* passTable = datGetTag(modelPtr);
    const Db2Pair& e = passTable[pass];
    if (e.size != 0) {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(e.ptr));
        uint32_t header = (static_cast<uint32_t>(p[1]) * 6u + 0x11u) & 0xff0u;
        if ((p[0] & 1u) == 0u) header += 0x80u;  // raw[0] EVEN -> +0x80
        Db2Command cmd{};
        cmd.win = win;
        cmd.matrix = matrix;
        cmd.data = p + header;
        cmd.pass = static_cast<uint32_t>(pass);
        cmd.variant = variant;
        db2Add(cmd);
    }
}

// A window group (H_WINGROUP): an array of sub-window tokens. The PdbRend
// wrappers render the model to sub-windows [1],[3],[7] (base/R) or
// [2],[4],[8] (Sis).
struct WinGroup {
    const uint32_t* winArray;
};

// PdbRendModel0 (0x202490): resolve the model table, index modelIdx, render
// passes 1/2/3. `flag` selects the WinAddDB2_Sis variant AND sub-windows
// [2],[4],[8]; else WinAddDB2 + sub-windows [1],[3],[7].
inline void pdbRendModel0(const WinGroup& winGroup, const ALMatrix& matrix,
                          int modelIdx, const void* datHead, int flag) {
    const Db2Pair* modelTable = datGetTag(datHead);
    const void* modelPtr = reinterpret_cast<const void*>(static_cast<uintptr_t>(modelTable[modelIdx].ptr));
    if (flag != 0) {
        tdbRendModel0(winGroup.winArray[2], matrix, 1, modelPtr, DB2_SIS);
        tdbRendModel0(winGroup.winArray[4], matrix, 2, modelPtr, DB2_SIS);
        tdbRendModel0(winGroup.winArray[8], matrix, 3, modelPtr, DB2_SIS);
    } else {
        tdbRendModel0(winGroup.winArray[1], matrix, 1, modelPtr, DB2_BASE);
        tdbRendModel0(winGroup.winArray[3], matrix, 2, modelPtr, DB2_BASE);
        tdbRendModel0(winGroup.winArray[7], matrix, 3, modelPtr, DB2_BASE);
    }
}

// PdbRend0 (0x202768): the DIRECT no-texture outer — renders the already-
// resolved model (modelTag = its DAT pass-table header) to 3 sub-windows,
// with NO DAT model-table indexing (contrast pdbRendModel0, which indexes by
// modelIdx). Byte-exact port of 0x202768 (4 game callers): `flag` selects
// TdbRendModelSis0 (WinAddDB2_Sis) + sub-windows [2],[4],[8]; else
// TdbRendModel0 (WinAddDB2) + [1],[3],[7]. Passes 1/2/3. The size==0 cull
// gate lives in the TdbRendModel0 leaf.
inline void pdbRend0(const WinGroup& winGroup, const ALMatrix& matrix,
                     const void* modelTag, int flag) {
    if (flag != 0) {
        tdbRendModel0(winGroup.winArray[2], matrix, 1, modelTag, DB2_SIS);
        tdbRendModel0(winGroup.winArray[4], matrix, 2, modelTag, DB2_SIS);
        tdbRendModel0(winGroup.winArray[8], matrix, 3, modelTag, DB2_SIS);
    } else {
        tdbRendModel0(winGroup.winArray[1], matrix, 1, modelTag, DB2_BASE);
        tdbRendModel0(winGroup.winArray[3], matrix, 2, modelTag, DB2_BASE);
        tdbRendModel0(winGroup.winArray[7], matrix, 3, modelTag, DB2_BASE);
    }
}

// PdbRendModel0_R (0x203314): the WinAddDB2_R variant, sub-windows [1],[3],[7].
inline void pdbRendModel0_R(const WinGroup& winGroup, const ALMatrix& matrix,
                            int modelIdx, const void* datHead) {
    const Db2Pair* modelTable = datGetTag(datHead);
    const void* modelPtr = reinterpret_cast<const void*>(static_cast<uintptr_t>(modelTable[modelIdx].ptr));
    tdbRendModel0(winGroup.winArray[1], matrix, 1, modelPtr, DB2_R);
    tdbRendModel0(winGroup.winArray[3], matrix, 2, modelPtr, DB2_R);
    tdbRendModel0(winGroup.winArray[7], matrix, 3, modelPtr, DB2_R);
}

// PdbRendModel0A (0x2024fc): the single-window variant — all three passes go
// to the SAME sub-window ([5] base, [6] Sis), calling the TdbRendModel0 /
// TdbRendModelSis0 cores (not a distinct WinAddDB2* variant).
inline void pdbRendModel0A(const WinGroup& winGroup, const ALMatrix& matrix,
                           int modelIdx, const void* datHead, int flag) {
    const Db2Pair* modelTable = datGetTag(datHead);
    const void* modelPtr = reinterpret_cast<const void*>(static_cast<uintptr_t>(modelTable[modelIdx].ptr));
    if (flag != 0) {
        tdbRendModel0(winGroup.winArray[6], matrix, 1, modelPtr, DB2_SIS);
        tdbRendModel0(winGroup.winArray[6], matrix, 2, modelPtr, DB2_SIS);
        tdbRendModel0(winGroup.winArray[6], matrix, 3, modelPtr, DB2_SIS);
    } else {
        tdbRendModel0(winGroup.winArray[5], matrix, 1, modelPtr, DB2_BASE);
        tdbRendModel0(winGroup.winArray[5], matrix, 2, modelPtr, DB2_BASE);
        tdbRendModel0(winGroup.winArray[5], matrix, 3, modelPtr, DB2_BASE);
    }
}
// ── The textured model path (TdbRendModelT/TdbRendModelSisT + the textured
//    PdbRend* dispatchers) — the "TXM texture increment" ─────────────────────
//
// TdbTransTexAll (0x196e68): the TDB header carries `count = raw[1]` 6-byte
// texture entries at byte offsets {2+6i, 4+6i, 6+6i} = {texIdx, uvOx, uvOy}
// (ushort each; the +0/+1 bytes of every 6-byte slot are unused). For each
// entry it resolves the TXM from the texture pass table (8-byte (ptr,size)
// pairs) and decides whether to re-transmit it this frame:
//   stamp = TxmGetCount(txm) = (state_level_count & 0x3f) >> 4   // +0x09
//   transmit when (stamp != _SystemTime & 3)                      // else branch
//            OR  (stamp == _SystemTime & 3 AND cacheSlot != _SysCount
//                 AND (format0 valid OR format1 valid))           // if branch
//   where cacheSlot = the texture entry's (ptr,SIZE) pair's size field — the
//   original REUSES it as a per-frame stamp cache (overwritten with _SysCount
//   on transmit), and "format valid" = (format != 0xff) AND bit 6 (0x40) of
//   the format byte — `((uint)format << 0x19) < 0` in the decompile (bit 31
//   of the shifted word = bit 6 of the byte). Because the cache slot is
//   compared against the per-frame _SysCount, a format-valid texture
//   transmits EVERY frame; the stamp parity only gates the first/invalid cases.
//   Per-frame TXM dedup: the stamp AND the cache slot are both updated on
//   transmit, so a SECOND pass in the same frame that re-references the same
//   TXM sees (stamp == _SystemTime&3) AND (cacheSlot == _SysCount) -> skip.
//   A texture therefore transmits at most ONCE per frame, and the transmitted
//   uv pair is the FIRST referrer's. (Locked by gfx_tdb_render_test 13c.)
//   TxmSetCount(txm, _SystemTime) runs unconditionally (even on skip):
//   state_level_count = (v & 0x0f) | 0x80 | ((_SystemTime & 3) << 4) — it
//   preserves the low-nibble mip level, sets the bit-7 fast-upload flag, and
//   stores the frame stamp.
// _SystemTime (0x6f0418) is NOT a frame counter: it is initialized to 1 at
// map setup and toggled by ^= 2 on each map-bank switch, so _SystemTime & 3
// is the map-bank parity stamp. _SysCount (0x6f05a8) increments once per
// frame (motherTask, before DALModelDrawStart).

// The little-endian 16-bit read (unaligned-safe).
inline uint16_t tdbReadU16(const uint8_t* p) {
    uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}

// TxmGetCount (0x197468): bits 4..5 of state_level_count (TXM byte +0x09).
inline uint32_t txmGetCount(const uint8_t* txm) {
    return (static_cast<uint32_t>(txm[9]) & 0x3f) >> 4;
}

// TxmSetCount (0x197450): preserve the low nibble, set bit 7, store
// (count & 3) in bits 4..5.
inline void txmSetCount(uint8_t* txm, int systemTime) {
    txm[9] = static_cast<uint8_t>((txm[9] & 0x0f) | 0x80 |
                                  (static_cast<uint8_t>((systemTime & 3) << 4)));
}

// A TxmAddTransPacket submission: the exact inputs the original passes to
// TxmAddTransPacket (0x1974c8). The consumer (the L2/L3 texture-upload path)
// is separate; this is the producer-side seam.
struct TxmTransPacket {
    uint32_t win;           // the texture window (H_WIN* — the group's winArray[0])
    const uint8_t* txm;     // the TXM_HEAD (16-byte record)
    uint32_t uvOx;          // the TDB texture entry's uvOx (ushort)
    uint32_t uvOy;          // the TDB texture entry's uvOy (ushort)
    int32_t flag;           // 5th arg (0 from TdbTransTexAll)
};

inline std::vector<TxmTransPacket>& txmTransList() {
    static std::vector<TxmTransPacket> list;
    return list;
}
inline void txmTransAdd(const TxmTransPacket& p) { txmTransList().push_back(p); }
inline void clearTxmTrans() { txmTransList().clear(); }
inline size_t txmTransCount() { return txmTransList().size(); }

// TdbTransTexAll (0x196e68): walk the TDB header's texture entries and emit
// the TxmAddTransPacket seam records for the ones the frame decision selects.
// `texTable` is the texture pass table (the (ptr,size) pairs); the size field
// of each used entry is the per-frame cache slot the original overwrites, so
// the table must be the mutable loaded copy.
inline void tdbTransTexAll(uint32_t win, const uint8_t* tdbHead,
                           Db2Pair* texTable, int systemTime, int sysCount) {
    const uint32_t count = tdbHead[1];
    for (uint32_t off = 0; off < count * 6; off += 6) {
        const uint32_t texIdx = tdbReadU16(tdbHead + off + 2);
        const uint8_t* txm =
            reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(texTable[texIdx].ptr));
        const uint32_t stamp = txmGetCount(txm);
        int32_t* cacheSlot = reinterpret_cast<int32_t*>(&texTable[texIdx].size);
        bool transmit = (static_cast<uint32_t>(systemTime & 3) != stamp);
        if (!transmit && *cacheSlot != sysCount) {
            const bool f0 = txm[0] != 0xff && (txm[0] & 0x40) != 0;
            const bool f1 = txm[1] != 0xff && (txm[1] & 0x40) != 0;
            if (f0 || f1) transmit = true;
        }
        if (transmit) {
            TxmTransPacket pkt{};
            pkt.win = win;
            pkt.txm = txm;
            pkt.uvOx = tdbReadU16(tdbHead + off + 4);
            pkt.uvOy = tdbReadU16(tdbHead + off + 6);
            pkt.flag = 0;
            txmTransAdd(pkt);
            *cacheSlot = sysCount;
        }
        txmSetCount(const_cast<uint8_t*>(txm), systemTime);
    }
}

// TdbRendModelT (0x197198) / TdbRendModelSisT (0x197250): the textured
// TdbRendModel0. Same cull gate + header-size logic; BEFORE the WinAddDB2 the
// original calls TdbTransTexAll(texWin = the group's winArray[0], the raw
// model header, the texture pass table). The only difference between the two
// is the WinAddDB2 variant (base vs Sis) — captured as `variant`.
inline void tdbRendModelT(uint32_t win, uint32_t texWin, const ALMatrix& matrix,
                          int pass, const void* modelPtr, const void* texHead,
                          int systemTime, int sysCount, uint32_t variant) {
    const Db2Pair* passTable = datGetTag(modelPtr);
    const Db2Pair& e = passTable[pass];
    if (e.size == 0) return;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(e.ptr));
    tdbTransTexAll(texWin, p, const_cast<Db2Pair*>(datGetTag(texHead)), systemTime, sysCount);
    uint32_t header = (static_cast<uint32_t>(p[1]) * 6u + 0x11u) & 0xff0u;
    if ((p[0] & 1u) == 0u) header += 0x80u;
    Db2Command cmd{};
    cmd.win = win;
    cmd.matrix = matrix;
    cmd.data = p + header;
    cmd.pass = static_cast<uint32_t>(pass);
    cmd.variant = variant;
    db2Add(cmd);
}

// PdbRendModel (0x202568): the textured model-table indexer. texHead == null
// -> the no-texture cores (TdbRendModel0 / TdbRendModelSis0); else the
// textured cores with texWin = winArray[0]. sisFlag selects the Sis cores AND
// sub-windows [2]/[4]/[8] (vs [1]/[3]/[7] base). Passes 1/2/3.
inline void pdbRendModel(const WinGroup& winGroup, const ALMatrix& matrix,
                         int modelIdx, const void* dataHead, const void* texHead,
                         int sisFlag, int systemTime, int sysCount) {
    const Db2Pair* modelTable = datGetTag(dataHead);
    const void* modelPtr =
        reinterpret_cast<const void*>(static_cast<uintptr_t>(modelTable[modelIdx].ptr));
    if (texHead == nullptr) {
        if (sisFlag != 0) {
            tdbRendModel0(winGroup.winArray[2], matrix, 1, modelPtr, DB2_SIS);
            tdbRendModel0(winGroup.winArray[4], matrix, 2, modelPtr, DB2_SIS);
            tdbRendModel0(winGroup.winArray[8], matrix, 3, modelPtr, DB2_SIS);
        } else {
            tdbRendModel0(winGroup.winArray[1], matrix, 1, modelPtr, DB2_BASE);
            tdbRendModel0(winGroup.winArray[3], matrix, 2, modelPtr, DB2_BASE);
            tdbRendModel0(winGroup.winArray[7], matrix, 3, modelPtr, DB2_BASE);
        }
        return;
    }
    if (sisFlag != 0) {
        tdbRendModelT(winGroup.winArray[2], winGroup.winArray[0], matrix, 1,
                      modelPtr, texHead, systemTime, sysCount, DB2_SIS);
        tdbRendModelT(winGroup.winArray[4], winGroup.winArray[0], matrix, 2,
                      modelPtr, texHead, systemTime, sysCount, DB2_SIS);
        tdbRendModelT(winGroup.winArray[8], winGroup.winArray[0], matrix, 3,
                      modelPtr, texHead, systemTime, sysCount, DB2_SIS);
    } else {
        tdbRendModelT(winGroup.winArray[1], winGroup.winArray[0], matrix, 1,
                      modelPtr, texHead, systemTime, sysCount, DB2_BASE);
        tdbRendModelT(winGroup.winArray[3], winGroup.winArray[0], matrix, 2,
                      modelPtr, texHead, systemTime, sysCount, DB2_BASE);
        tdbRendModelT(winGroup.winArray[7], winGroup.winArray[0], matrix, 3,
                      modelPtr, texHead, systemTime, sysCount, DB2_BASE);
    }
}

// PdbRendModelA (0x202668): the single-window textured variant — all three
// passes to the SAME sub-window ([5] base, [6] Sis).
inline void pdbRendModelA(const WinGroup& winGroup, const ALMatrix& matrix,
                          int modelIdx, const void* dataHead, const void* texHead,
                          int sisFlag, int systemTime, int sysCount) {
    const Db2Pair* modelTable = datGetTag(dataHead);
    const void* modelPtr =
        reinterpret_cast<const void*>(static_cast<uintptr_t>(modelTable[modelIdx].ptr));
    if (texHead == nullptr) {
        if (sisFlag != 0) {
            tdbRendModel0(winGroup.winArray[6], matrix, 1, modelPtr, DB2_SIS);
            tdbRendModel0(winGroup.winArray[6], matrix, 2, modelPtr, DB2_SIS);
            tdbRendModel0(winGroup.winArray[6], matrix, 3, modelPtr, DB2_SIS);
        } else {
            tdbRendModel0(winGroup.winArray[5], matrix, 1, modelPtr, DB2_BASE);
            tdbRendModel0(winGroup.winArray[5], matrix, 2, modelPtr, DB2_BASE);
            tdbRendModel0(winGroup.winArray[5], matrix, 3, modelPtr, DB2_BASE);
        }
        return;
    }
    if (sisFlag != 0) {
        tdbRendModelT(winGroup.winArray[6], winGroup.winArray[0], matrix, 1,
                      modelPtr, texHead, systemTime, sysCount, DB2_SIS);
        tdbRendModelT(winGroup.winArray[6], winGroup.winArray[0], matrix, 2,
                      modelPtr, texHead, systemTime, sysCount, DB2_SIS);
        tdbRendModelT(winGroup.winArray[6], winGroup.winArray[0], matrix, 3,
                      modelPtr, texHead, systemTime, sysCount, DB2_SIS);
    } else {
        tdbRendModelT(winGroup.winArray[5], winGroup.winArray[0], matrix, 1,
                      modelPtr, texHead, systemTime, sysCount, DB2_BASE);
        tdbRendModelT(winGroup.winArray[5], winGroup.winArray[0], matrix, 2,
                      modelPtr, texHead, systemTime, sysCount, DB2_BASE);
        tdbRendModelT(winGroup.winArray[5], winGroup.winArray[0], matrix, 3,
                      modelPtr, texHead, systemTime, sysCount, DB2_BASE);
    }
}

// PdbRend (0x2027c8): the DIRECT textured outer — `modelTag` is the resolved
// model's DAT pass-table header (no model-table indexing); same 4-way
// dispatch as pdbRendModel.
inline void pdbRend(const WinGroup& winGroup, const ALMatrix& matrix,
                    const void* modelTag, const void* texHead,
                    int sisFlag, int systemTime, int sysCount) {
    if (texHead == nullptr) {
        if (sisFlag != 0) {
            tdbRendModel0(winGroup.winArray[2], matrix, 1, modelTag, DB2_SIS);
            tdbRendModel0(winGroup.winArray[4], matrix, 2, modelTag, DB2_SIS);
            tdbRendModel0(winGroup.winArray[8], matrix, 3, modelTag, DB2_SIS);
        } else {
            tdbRendModel0(winGroup.winArray[1], matrix, 1, modelTag, DB2_BASE);
            tdbRendModel0(winGroup.winArray[3], matrix, 2, modelTag, DB2_BASE);
            tdbRendModel0(winGroup.winArray[7], matrix, 3, modelTag, DB2_BASE);
        }
        return;
    }
    if (sisFlag != 0) {
        tdbRendModelT(winGroup.winArray[2], winGroup.winArray[0], matrix, 1,
                      modelTag, texHead, systemTime, sysCount, DB2_SIS);
        tdbRendModelT(winGroup.winArray[4], winGroup.winArray[0], matrix, 2,
                      modelTag, texHead, systemTime, sysCount, DB2_SIS);
        tdbRendModelT(winGroup.winArray[8], winGroup.winArray[0], matrix, 3,
                      modelTag, texHead, systemTime, sysCount, DB2_SIS);
    } else {
        tdbRendModelT(winGroup.winArray[1], winGroup.winArray[0], matrix, 1,
                      modelTag, texHead, systemTime, sysCount, DB2_BASE);
        tdbRendModelT(winGroup.winArray[3], winGroup.winArray[0], matrix, 2,
                      modelTag, texHead, systemTime, sysCount, DB2_BASE);
        tdbRendModelT(winGroup.winArray[7], winGroup.winArray[0], matrix, 3,
                      modelTag, texHead, systemTime, sysCount, DB2_BASE);
    }
}

// PdbRendA (0x202908): the DIRECT single-window textured variant ([5] base,
// [6] Sis).
inline void pdbRendA(const WinGroup& winGroup, const ALMatrix& matrix,
                     const void* modelTag, const void* texHead,
                     int sisFlag, int systemTime, int sysCount) {
    if (texHead == nullptr) {
        if (sisFlag != 0) {
            tdbRendModel0(winGroup.winArray[6], matrix, 1, modelTag, DB2_SIS);
            tdbRendModel0(winGroup.winArray[6], matrix, 2, modelTag, DB2_SIS);
            tdbRendModel0(winGroup.winArray[6], matrix, 3, modelTag, DB2_SIS);
        } else {
            tdbRendModel0(winGroup.winArray[5], matrix, 1, modelTag, DB2_BASE);
            tdbRendModel0(winGroup.winArray[5], matrix, 2, modelTag, DB2_BASE);
            tdbRendModel0(winGroup.winArray[5], matrix, 3, modelTag, DB2_BASE);
        }
        return;
    }
    if (sisFlag != 0) {
        tdbRendModelT(winGroup.winArray[6], winGroup.winArray[0], matrix, 1,
                      modelTag, texHead, systemTime, sysCount, DB2_SIS);
        tdbRendModelT(winGroup.winArray[6], winGroup.winArray[0], matrix, 2,
                      modelTag, texHead, systemTime, sysCount, DB2_SIS);
        tdbRendModelT(winGroup.winArray[6], winGroup.winArray[0], matrix, 3,
                      modelTag, texHead, systemTime, sysCount, DB2_SIS);
    } else {
        tdbRendModelT(winGroup.winArray[5], winGroup.winArray[0], matrix, 1,
                      modelTag, texHead, systemTime, sysCount, DB2_BASE);
        tdbRendModelT(winGroup.winArray[5], winGroup.winArray[0], matrix, 2,
                      modelTag, texHead, systemTime, sysCount, DB2_BASE);
        tdbRendModelT(winGroup.winArray[5], winGroup.winArray[0], matrix, 3,
                      modelTag, texHead, systemTime, sysCount, DB2_BASE);
    }
}

// PdbRend0A (0x2028a8): the DIRECT single-window no-texture variant — all
// three passes to the SAME sub-window ([5] base, [6] Sis). The no-texture
// analogue of pdbRendA and the DIRECT analogue of pdbRendModel0A (no
// model-table indexing; modelTag is the resolved model's DAT pass-table
// header). Byte-exact port of 0x2028a8 (the rendPdbDirectWithAttr 0x2056e4
// no-texture alpha path): `flag` (the cull result, 0 vs non-zero) selects
// TdbRendModelSis0 + [6] vs TdbRendModel0 + [5]. Passes 1/2/3. The size==0
// cull gate lives in the TdbRendModel0 leaf.
inline void pdbRend0A(const WinGroup& winGroup, const ALMatrix& matrix,
                      const void* modelTag, int flag) {
    if (flag != 0) {
        tdbRendModel0(winGroup.winArray[6], matrix, 1, modelTag, DB2_SIS);
        tdbRendModel0(winGroup.winArray[6], matrix, 2, modelTag, DB2_SIS);
        tdbRendModel0(winGroup.winArray[6], matrix, 3, modelTag, DB2_SIS);
    } else {
        tdbRendModel0(winGroup.winArray[5], matrix, 1, modelTag, DB2_BASE);
        tdbRendModel0(winGroup.winArray[5], matrix, 2, modelTag, DB2_BASE);
        tdbRendModel0(winGroup.winArray[5], matrix, 3, modelTag, DB2_BASE);
    }
}

// ── The rendPdbDirectWithAttr (0x2056e4) special variants ──────────────────
// All but PdbRendETex/PdbRendETexSTOffset gate their draw bodies on
// WinGetCommonPacket (0x195c94), which is `return 0` in this ARM port — the
// packet-gated bodies are UNREACHABLE (the same dead-peripheral pattern as
// ScreenEffect*/the light-fog pipeline). The live parts are the window
// selections and (Specular family) the light-colour save/zero through the
// trLightColor matrix (0x6c3c24, 48 B = 3x4 words; UNRESOLVED_ITEMS.md:4917).
// PdbRendETex (0x203c14) and PdbRendETexSTOffset (0x203358) are LIVE DB2/TXM
// emission paths — explicitly NOT ported here yet (they need the
// TxmAddTransPacket/WinAddTexFlushF/WinAddDB2[_OfsSTZ]/TdbGetTexTag family);

// The trLightColor light-colour matrix mirror (12 words, 3 rows x 4 cols;
// word [4*i + j] = light colour j's component i — the sceVu0LightColorMatrix
// layout, decompile-verified). Zero-initialised for DEFINED BEHAVIOUR only —
// NOT a fidelity claim (the original's initial values come from initLight,
// not ported); the host/tests bind explicit values via trLightColorBind().
inline float trLightColorMirror[12] = {};
inline void trLightColorBind(const float c[4][3]) {
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 3; i++) trLightColorMirror[4 * i + j] = c[j][i];
}

// ttTrGetLightColor (0x195288): out j = {m[4*0+j], m[4*1+j], m[4*2+j],
// alpha 1.0} (column j; the sceVu0CopyVectorToColor semantics).
inline void ttTrGetLightColor(float out0[4], float out1[4], float out2[4],
                              float out3[4]) {
    float* outs[4] = {out0, out1, out2, out3};
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 3; i++) outs[j][i] = trLightColorMirror[4 * i + j];
    for (int j = 0; j < 4; j++) outs[j][3] = 1.0f;
}

// ttTrSetLightColor (0x195268) = sceVu0LightColorMatrix (0x199720,
// decompile-verified): column j (words j, 4+j, 8+j) <- colour j's RGB;
// the alpha components are dropped.
inline void ttTrSetLightColor(const float c0[4], const float c1[4],
                              const float c2[4], const float c3[4]) {
    const float* cs[4] = {c0, c1, c2, c3};
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 3; i++) trLightColorMirror[4 * i + j] = cs[j][i];
}


// WinAddPacketDBCommonInfo (0x1962a4) — the byte-exact port (decompiled via
// Ghidra MLIL). The original:
//   r3 = [arg1 + 0x33c].d; if (r3 == 0) return;
//   var_8c = 12 words of 1.0f (0x3f800000); var_44/34/24 = 1.0f;
//   var_4c/48/3c/38/2c/28 = 0;
//   var_ac=arg1+0x33c; var_a8=arg1+0x340; var_a4=arg1+0x344; var_a0=arg1+0x338;
//   for (i=0; i<4; i++) { r3=i+3; p = 0x6d66c8 + r3*16;
//       *(r4-0x18)=[p]; *(r4-0x14)=[p+4]; *(r4-0x10)=[p+8]; *(r4-0xc)=[p+0xc]; r4+=0x10; }
//   DALScreenAdd(&var_e8);   // 0x19aed0
// The command is the opcode-4 (light) DALScreenCommand: the 12-word lightPos
// carries the light-colour words (initialised to 1.0f, overwritten by the
// light globals at 0x6d66c8 + r3*16), and the four lightSlots carry the H_WIN
// field pointers 0x338/0x33c/0x340/0x344 (the consumer dereferences them).
// The light globals are the original's lightinfo block (0 at boot, updated at
// runtime by the light setup); the host binds the real values via
// winAddPacketDBCommonInfoLightBind().
inline float winAddPacketDBCommonInfoLight[16] = {};  // 0x6d66f8..0x6d6737
inline void winAddPacketDBCommonInfoLightBind(const float v[16]) {
    for (int w = 0; w < 16; w++) winAddPacketDBCommonInfoLight[w] = v[w];
}
// Keep the seam counter for the live-call observability the tests rely on.
inline int (&winAddPacketDBCommonInfoCount()) {
    static int c = 0;
    return c;
}
// The real body (opcode-4 light DALScreenCommand + DALScreenAdd) is routed
// through a function-pointer seam because tdb_render.h can't include
// dal_screen.h (circular: dal_screen -> train_seams -> tdb_render). The seam
// is bound by winAddPacketDBCommonInfoBind() (in a TU that includes both
// tdb_render.h and dal_screen.h); until bound the call is a counted no-op.
inline void (*s_winAddPacketDBCommonInfoImpl)(uint32_t winToken) = nullptr;
inline void winAddPacketDBCommonInfoBind(void (*impl)(uint32_t)) {
    s_winAddPacketDBCommonInfoImpl = impl;
}
inline void winAddPacketDBCommonInfo(uint32_t winToken) {
    ++winAddPacketDBCommonInfoCount();
    if (s_winAddPacketDBCommonInfoImpl) s_winAddPacketDBCommonInfoImpl(winToken);
}

// PdbRend0Flare (0x202ab0): window 9 (cull == 0) / 10 (else); the packet-
// gated TdbRendModel0/TdbRendModelSis0 body is unreachable (WinGetCommonPacket
// 0x195c94 is `return 0`).
inline void pdbRend0Flare(const WinGroup& winGroup, const ALMatrix&,
                          const void*, int cull) {
    (void)winGroup.winArray[cull == 0 ? 9 : 10];
}

// PdbRendFlare (0x202c74): WgpGetWin(wg, 0) then window 9/10 by cull; the
// packet-gated TdbRendModelT body is unreachable.
inline void pdbRendFlare(const WinGroup& winGroup, const ALMatrix&,
                         const void*, const void*, int cull) {
    (void)winGroup.winArray[0];
    (void)winGroup.winArray[cull == 0 ? 9 : 10];
}

// The Specular zerocol static (the cxa_guard init in both originals):
// {0, 0, 0} + {1.0f, 1.0f} = a 4-word colour with black RGB and alpha 1.
inline const float* specularZerocol() {
    static const float z[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    return z;
}

// PdbRend0Specular (0x2031fc): window 0xd (cull == 0) / 0xe; the live light
// save/zero (ttTrGetLightColor -> ttTrSetLightColor(orig, zerocol x3));
// WinAddPacketDBCommonInfo(win); the packet-gated TdbRendModel0_Specular /
// TdbRendModelSis0_Specular body is unreachable. NOTE the restore
// (ttTrSetLightColor back to the saved colours, decompile 0x2031fc lines
// 50-54) sits behind a SECOND WinGetCommonPacket != 0 gate — equally dead —
// so the original's observable behaviour IS the permanent zeroing; the
// port's missing restore is byte-exact, not an omission.
inline void pdbRend0Specular(const WinGroup& winGroup, const ALMatrix&,
                             const void*, int cull) {
    (void)winGroup.winArray[cull == 0 ? 0xd : 0xe];
    float c0[4], c1[4], c2[4], c3[4];
    ttTrGetLightColor(c0, c1, c2, c3);
    ttTrSetLightColor(c0, specularZerocol(), specularZerocol(),
                      specularZerocol());
    winAddPacketDBCommonInfo(winGroup.winArray[cull == 0 ? 0xd : 0xe]);
}

// PdbRendETexSpecular (0x20442c): the textured analogue — same light
// save/zero + WinAddPacketDBCommonInfo; the packet-gated body (SetDefAlpha-
// DmaTag + the DatGetTag(dat)/DatGetTag(texDir) TXM walk) is unreachable.
inline void pdbRendETexSpecular(const WinGroup& winGroup, const ALMatrix&,
                                const void*, const void*, int cull) {
    (void)winGroup.winArray[cull == 0 ? 0xd : 0xe];
    float c0[4], c1[4], c2[4], c3[4];
    ttTrGetLightColor(c0, c1, c2, c3);
    ttTrSetLightColor(c0, specularZerocol(), specularZerocol(),
                      specularZerocol());
    winAddPacketDBCommonInfo(winGroup.winArray[cull == 0 ? 0xd : 0xe]);
}

// PdbRendETexFlare (0x2037c8): WgpGetWin(wg, 0) then window 9/10 by cull;
// the packet-gated body (SetDefAlphaDmaTag + the DatGetTag TXM walk) is
// unreachable.
inline void pdbRendETexFlare(const WinGroup& winGroup, const ALMatrix&,
                             const void*, const void*, int cull) {
    (void)winGroup.winArray[0];
    (void)winGroup.winArray[cull == 0 ? 9 : 10];
}


}  // namespace gfx

namespace gfx {

// _SystemTime (0x6f0418) / _SysCount (0x6f05a8): the per-frame counters the
// texture-dedup parity (_SysCount & 1) and the textured PdbRend* variants
// read. Bindable; the host sets them each frame.
inline int s_systemTime = 0;
inline int s_sysCount = 0;
inline void BindSystemTime(int t) { s_systemTime = t; }
inline void BindSysCount(int c) { s_sysCount = c; }

// ── The TDB texture-header accessors + the TXM emission family ─────────────
// (the PdbRendETex 0x203c14 / PdbRendETexA 0x204020 / PdbRendETexSTOffset
// 0x203358 walk; the TDB block is byte-oriented: byte[1] = the texture
// count, the tag array at byte[2] (6-byte stride: u16 tex id + 4 bytes),
// the model data at (byte[1]*6 + 0x11) & 0xff0 rounded to 16, + 0x80 when
// byte[0] bit 0 is CLEAR — the disassembly-verified inversion matching the
// landed tdbRendModel0 header walk).

// TdbGetTexTag (0x196f3c).
inline const uint8_t* tdbGetTexTag(const uint8_t* tdb) { return tdb + 2; }

// TdbGetTexMax (0x196f40): byte[1] = the texture count.
inline int tdbGetTexMax(const uint8_t* tdb) { return tdb[1]; }

// TdbGetModelAddress (0x196f1c).
inline const uint8_t* tdbGetModelAddress(const uint8_t* tdb) {
    uint32_t off = (tdb[1] * 6u + 0x11u) & 0xff0u;
    if ((tdb[0] & 1u) == 0) off += 0x80;
    return tdb + off;
}

// WinGetCommonPacket (0x195c94) is `return 0` in this ARM port, so
// TxmAddTransPacket (0x1974c8) returns immediately (the packet gate) — a
// documented no-op. The CALLER's state_level_count bookkeeping still runs
// (the store is not gated on the packet result).
inline void txmAddTransPacket(uint32_t /*win*/, void* /*txm*/, int /*texID0*/,
                              int /*texID1*/, int /*cull*/) {}

// WinAddTexFlushF (0x19637c): builds a GIF flush packet into a STACK-LOCAL
// buffer (PacketInitGif/OpenGifTag/AddGifPacked_AD(0x3f,0)/CloseGifTag/
// GetGifTagSize) and never stores it — observably a no-op.
inline void winAddTexFlushF(uint32_t /*win*/) {}

// PdbRendETex (0x203c14): the live textured emitter. texDir == 0 delegates
// to pdbRend0. Otherwise the 3 dat sub-entries (pairs[1..3]: size gate at
// +4, TDB_HEAD ptr at +0) each: walk the TDB texture tag array (6-byte
// stride; texDir pairs indexed by tex id), TxmAddTransPacket per unseen
// texture (the TXM_HEAD::state_level_count byte at +9 tracks the _SysCount&1
// parity — the caller-side bookkeeping is live even though the packet add is
// dead), WinAddTexFlushF (no-op), then TdbGetModelAddress + the WinAddDB2
// family emit (cull == 0: BASE windows [1],[3],[7]; else SIS [2],[4],[8] —
// mirroring pdbRend0's window duality).
inline void pdbRendETex(const WinGroup& winGroup, const ALMatrix& matrix,
                        const void* dat, const void* texDir, int cull) {
    if (texDir == nullptr) {
        pdbRend0(winGroup, matrix, dat, cull);
        return;
    }
    const Db2Pair* datPairs = datGetTag(dat);
    const Db2Pair* texPairs = datGetTag(texDir);
    const uint32_t parity = static_cast<uint32_t>(s_sysCount) & 1u;
    static const int kWins[2][3] = {{1, 3, 7}, {2, 4, 8}};
    const int* wins = kWins[cull != 0 ? 1 : 0];
    const uint32_t variant = (cull != 0) ? DB2_SIS : DB2_BASE;
    for (int e = 0; e < 3; e++) {
        const Db2Pair& entry = datPairs[1 + e];
        if (entry.size == 0) continue;
        const uint8_t* tdb =
            reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(entry.ptr));
        const uint8_t* texTag = tdbGetTexTag(tdb);
        const int texMax = tdbGetTexMax(tdb);
        if (texMax > 0) {
            for (int off = 0; off != texMax * 6; off += 6) {
                const uint16_t texId = tdbReadU16(texTag + off);
                const uint8_t* txm = reinterpret_cast<const uint8_t*>(
                    static_cast<uintptr_t>(texPairs[texId].ptr));
                if (txm == nullptr) continue;
                if (txm[9] != parity) {
                    txmAddTransPacket(wins[e], const_cast<uint8_t*>(txm),
                                      static_cast<int16_t>(tdbReadU16(txm + 6)),
                                      static_cast<int16_t>(tdbReadU16(txm + 14)),
                                      0);
                    const_cast<uint8_t*>(txm)[9] = static_cast<uint8_t>(parity);
                }
            }
        }
        winAddTexFlushF(wins[e]);
        const uint8_t* model = tdbGetModelAddress(tdb);
        db2Add({static_cast<uint32_t>(winGroup.winArray[wins[e]]), matrix,
                model, 0, variant});
    }
}

// PdbRendETexA (0x204020): the single-window analogue of pdbRendETex.
// texDir == 0 delegates to pdbRend0A. cull == 0: window [5] + WinAddDB2
// (BASE); cull != 0: window [6] + WinAddDB2_Sis. The texture walk and the
// WinAddTexFlushF target the MASTER window ([0]) in all cases (contrast
// pdbRendETex, whose flush follows the emit window).
inline void pdbRendETexA(const WinGroup& winGroup, const ALMatrix& matrix,
                         const void* dat, const void* texDir, int cull) {
    if (texDir == nullptr) {
        pdbRend0A(winGroup, matrix, dat, cull);
        return;
    }
    const Db2Pair* datPairs = datGetTag(dat);
    const Db2Pair* texPairs = datGetTag(texDir);
    const uint32_t parity = static_cast<uint32_t>(s_sysCount) & 1u;
    const uint32_t win = winGroup.winArray[cull != 0 ? 6 : 5];
    const uint32_t master = winGroup.winArray[0];
    const uint32_t variant = (cull != 0) ? DB2_SIS : DB2_BASE;
    for (int e = 0; e < 3; e++) {
        const Db2Pair& entry = datPairs[1 + e];
        if (entry.size == 0) continue;
        const uint8_t* tdb =
            reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(entry.ptr));
        const uint8_t* texTag = tdbGetTexTag(tdb);
        const int texMax = tdbGetTexMax(tdb);
        if (texMax > 0) {
            for (int off = 0; off != texMax * 6; off += 6) {
                const uint16_t texId = tdbReadU16(texTag + off);
                const uint8_t* txm = reinterpret_cast<const uint8_t*>(
                    static_cast<uintptr_t>(texPairs[texId].ptr));
                if (txm == nullptr) continue;
                if (txm[9] != parity) {
                    txmAddTransPacket(master, const_cast<uint8_t*>(txm),
                                      static_cast<int16_t>(tdbReadU16(txm + 6)),
                                      static_cast<int16_t>(tdbReadU16(txm + 14)),
                                      0);
                    const_cast<uint8_t*>(txm)[9] = static_cast<uint8_t>(parity);
                }
            }
        }
        winAddTexFlushF(master);
        const uint8_t* model = tdbGetModelAddress(tdb);
        db2Add({win, matrix, model, 0, variant});
    }
}

// PdbRendETexSTOffset (0x203358): the live textured emitter with the uv0/uv1
// offsets. WgpGetWin(wg, 0) (the texture/flush window) unconditionally;
// cull == 0: window 0xb + WinAddDB2_OfsSTZ; cull != 0: window 0xc +
// WinAddDB2_SisOfsSTZ. The 3 dat sub-entries (+0xc/+0x14/+0x1c, TDB ptrs
// +8/+0x10/+0x18) each walk the TDB texture tag array (the state_level_count
// parity dedup; TxmAddTransPacket targets the wg window 0 — the wg window 0
// read is UNGATED and its result feeds the dead Txm/flush calls).
inline void pdbRendETexSTOffset(const WinGroup& winGroup, const ALMatrix& matrix,
                                const void* dat, const void* texDir, float uv0,
                                float uv1, int cull) {
    (void)winGroup.winArray[0];  // WgpGetWin(wg, 0) — read, feeds dead calls
    const Db2Pair* datPairs = datGetTag(dat);
    const Db2Pair* texPairs = datGetTag(texDir);
    const uint32_t parity = static_cast<uint32_t>(s_sysCount) & 1u;
    const uint32_t win = winGroup.winArray[cull != 0 ? 0xc : 0xb];
    const uint32_t variant = (cull != 0) ? DB2_SIS_OFS_STZ : DB2_OFS_STZ;
    for (int e = 0; e < 3; e++) {
        const Db2Pair& entry = datPairs[1 + e];
        if (entry.size == 0) continue;
        const uint8_t* tdb =
            reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(entry.ptr));
        const uint8_t* texTag = tdbGetTexTag(tdb);
        const int texMax = tdbGetTexMax(tdb);
        if (texMax > 0) {
            for (int off = 0; off != texMax * 6; off += 6) {
                const uint16_t texId = tdbReadU16(texTag + off);
                const uint8_t* txm = reinterpret_cast<const uint8_t*>(
                    static_cast<uintptr_t>(texPairs[texId].ptr));
                if (txm == nullptr) continue;
                if (txm[9] != parity) {
                    txmAddTransPacket(winGroup.winArray[0],
                                      const_cast<uint8_t*>(txm),
                                      static_cast<int16_t>(tdbReadU16(txm + 6)),
                                      static_cast<int16_t>(tdbReadU16(txm + 14)),
                                      0);
                    const_cast<uint8_t*>(txm)[9] = static_cast<uint8_t>(parity);
                }
            }
        }
        winAddTexFlushF(winGroup.winArray[0]);
        const uint8_t* model = tdbGetModelAddress(tdb);
        db2Add({win, matrix, model, 0, variant, uv0, uv1});
    }
}

}  // namespace gfx
}  // namespace dgf
