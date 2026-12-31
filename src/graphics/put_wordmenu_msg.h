// src/graphics/put_wordmenu_msg.h - the byte-exact port of
// __put_wordmenu_msg (0x224989), the message-box text-rendering engine behind
// every entryLecture(0xNN) prompt. It drives TWO concurrent message-box
// instances (0x85dc bytes each) through a 7-state lifecycle, parses the raw
// message string through entryKanji with an escape-code markup DSL, and owns
// the per-instance kanji-glyph layout + the shared __entrymessage cursor
// statics.
//
// Source of truth: Ghidra program `dgf` - __put_wordmenu_msg @ 0x224989
// (Thumb; the disassembly lists the entry at 0x224988, 915 instructions, body
// to ~0x22540a). Raw disassembly (GROUND TRUTH) verified instruction-by-
// instruction for the state dispatch, the render path (LAB_00224a04), the
// 0x48 store gate, the tail/loop-advance, and the callback dispatch.
//
// Key layout facts (decompiler field names are decimal/byte offsets from the
// instance base wordmenu+iVar17):
//   +0x85dc..+0x85f4  7 callback slots (slot 0 = the SHARED defmenu default,
//                     slots 1-6 = per-instance optional). The slot's "type"
//                     arg == the slot index (verified: slot N is called with
//                     type N).
//   +0x8650  state     (the 7-state lifecycle; 0 = closed/idle)
//   +0x8654  state2    (0 = first frame of a state)
//   +0x864c  H_WIN     (pointer; entryKanji arg 0)
//   +0x8658/+0x865c  msg x/y base (added to the __entrymessage cursor)
//   +0x8660  entryKanji arg 4 (the glyph mode)
//   +0x8664..+0x8678  wx/wy/sx/sy/sw/sh (16-bit; seeded into the statics)
//   +0x867c  end flag   +0x8680  close kind +0x8684  confirmed bit
//   +0x8688  chars-on-line counter (the "m" param default)
//   +0x868c  line-length counter   (the "d" param default)
//   +0x8690  chars-until-newline counter (the per-frame decrement)
//   +0x10600  kanji-region base; +0x10600+0x2d*4 = +0x106b4 = the message
//             cursor (a byte* into the message string)
//   +0x106b8  kanji object array (320 x 4-byte slots; slot w = wcnt)
//   +0x10bb8  __voicecheck (the array end; zeroed by entryWordMenu)
//
// The two instances are 0x85dc apart: instance 0 (iVar17=0) at W=0x6fe16c,
// instance 1 (iVar17=-0x85dc) at W-0x85dc. This port's arena base is
// W-0x85dc so BOTH instances fit (instance 0 at offset 0x85dc, instance 1 at
// offset 0). The "global" reads wordmenu._116_4_ (W+0x74) and
// wordmenu._172_4_ (W+0xac) land on instance 1's state (0x8650) and F_8688
// fields respectively (arena offsets 0x8650/0x8688), verified against the
// disasm register r4 = W+0x8600.
//
// DECODE NOTE: the decompiler renders the loop-advance pointer re-basing as
// `local_2c/34 -= 0x2177`; that is a Ghidra artifact. The correct semantics
// (from the disasm: r8 = [0x224c38] + r11, r11 -= 0x85dc each pass, r11
// == -0x10bb8 -> return) is that local_2c/local_34 point at the instance's
// state2/state fields and move by -0x85dc between instances. The port
// recomputes the base per instance and is therefore immune to the artifact.
//
// The __entrymessage cursor statics (base 0x70e1d8) and the __fadeoutkm
// mode/frm statics are SHARED (not per-instance); this port models them as
// the `em`/`fade` structs. The fixed-point glyph math is ported verbatim from
// the decompile (verified faithful against the disasm: e.g. the fade alpha
// rsb/lsl/add computes (int16)(frm*-0x80+0x80), and the 0x48 gate matches
// (scale!=0x1000 || sy!=0x1000)).
//
// Seams (the original's callees/globals the host cannot provide) live in
// gfx::wmsg; the test binds them to recorders/fixtures.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dgf {

namespace gfx {
namespace wmsg {

// Arena base = W - 0x85dc. instance 0 base offset = 0x85dc (fields at
// W + offset), instance 1 base offset = 0 (fields at W - 0x85dc + offset).
// Size covers instance 0's kanji-array end (0x85dc + 0x10bb8 = 0x19180) + slack.
constexpr std::size_t kInst0Base = 0x85dc;
constexpr std::size_t kArenaSize = 0x19400;
constexpr std::size_t kKanjiCount = 320;  // 0x500 / 4

// Instance-relative field offsets (the decompile's F values).
constexpr std::size_t F_STATE    = 0x8650;
constexpr std::size_t F_STATE2   = 0x8654;
constexpr std::size_t F_SLOT0    = 0x85dc;
constexpr std::size_t F_SLOT1    = 0x85e0;
constexpr std::size_t F_SLOT2    = 0x85e4;
constexpr std::size_t F_SLOT3    = 0x85e8;
constexpr std::size_t F_SLOT4    = 0x85ec;
constexpr std::size_t F_SLOT5    = 0x85f0;
constexpr std::size_t F_SLOT6    = 0x85f4;
constexpr std::size_t F_8600     = 0x8600;
constexpr std::size_t F_8614     = 0x8614;
constexpr std::size_t F_HWIN     = 0x864c;
constexpr std::size_t F_MSGX     = 0x8658;
constexpr std::size_t F_MSGY     = 0x865c;
constexpr std::size_t F_8660     = 0x8660;
constexpr std::size_t F_WX       = 0x8664;
constexpr std::size_t F_WY       = 0x8668;
constexpr std::size_t F_SX       = 0x866c;
constexpr std::size_t F_SY       = 0x8670;
constexpr std::size_t F_SW       = 0x8674;
constexpr std::size_t F_SH       = 0x8678;
constexpr std::size_t F_867c     = 0x867c;
constexpr std::size_t F_8680     = 0x8680;
constexpr std::size_t F_8684     = 0x8684;
constexpr std::size_t F_8688     = 0x8688;
constexpr std::size_t F_868c     = 0x868c;
constexpr std::size_t F_8690     = 0x8690;
constexpr std::size_t F_KANBASE  = 0x10600;  // local_38 base; [0x2d] = 0x106b4
constexpr std::size_t F_CURSOR   = 0x106b4;
constexpr std::size_t F_KANJIARR = 0x106b8;
constexpr std::size_t F_ENDPI    = 0x10bb4;

constexpr std::size_t instBase(int i) { return i == 0 ? kInst0Base : 0; }

// The 32-bit address tokens the original passes as each callback's arg 0
// (local_30 = wordmenu + iVar17 + 0x85dc).
constexpr uint32_t ADDR0 = 0x706748;  // W + 0x85dc (instance 0)
constexpr uint32_t ADDR1 = 0x6fe16c;  // W           (instance 1)

// The original's drawF-partsinit callback: fn(addr32, type, mode).
using DrawFCb = int32_t (*)(uint32_t, int32_t, int32_t);

// The shared __entrymessage cursor statics (base 0x70e1d8). `scale` is the
// *(0x70edd0) fixed-point factor read at the render (set elsewhere in the
// original; host-set here).
struct Em {
    int32_t x = 0, y = 0;
    int32_t wx = 0, wy = 0, sx = 0, sy = 0, sw = 0, sh = 0;
    int32_t wcnt = 0;
    int32_t col[3] = {0, 0, 0};
    int32_t scale = 0x1000;  // fixed-point 1.0 default
};
// The shared __fadeoutkm statics.
struct Fade { int32_t mode = 0, frm = 0; };

struct Host {
    std::byte arena[kArenaSize];
    // Per-instance callback slots (slot 0..6).
    DrawFCb slotCb[2][7] = {};
    // Per-instance kanji object array (host pointers to fixture glyph objs).
    void* kanji[2][kKanjiCount] = {};
    // Per-instance H_WIN pointer (entryKanji arg 0).
    void* hwin[2] = {};
    // Per-instance message cursor (byte* into the fixture message string).
    char* cursor[2] = {};
    // Shared statics.
    Em em;
    Fade fade;
    // Callees (seams).
    int32_t (*getMenuKey)(int32_t) = nullptr;            // 0x1dbbf0
    void* (*entryKanji)(void*, const char*, int32_t, int32_t, int32_t) = nullptr;  // 0x1e1f44
    int32_t (*checkZenkaku)(const char*) = nullptr;      // 0x1e25bc
    int32_t (*checkUsableHankaku)(const char*) = nullptr;
    const char* (*getNumber)(const char*, int32_t*) = nullptr;     // _getnumber
    const char* (*getNumberN)(const char*, int32_t*, int32_t) = nullptr;  // _getnumberN
    const char* (*setColor)(const char*, int32_t*) = nullptr;      // _setcolor
    void (*cancelKanji)(void*) = nullptr;              // 0x1e209c
    void (*drawFPartsInit)(void*) = nullptr;           // 0x224598
    void (*menuSe)(int32_t) = nullptr;                 // 0x20a890
};

inline Host& host() {
    static Host h;
    return h;
}
// The real-game arena alias (2026-10-14, the chibi round): the ORIG lays
// [defmenu 0x85dc][wordmenu 0x10c00] contiguous; the impl's wordmenu Host
// (entry_word_menu.h) holds both halves in that order, and the bind points
// arenaExt at &defmenu[0] so this engine indexes the SAME memory the open
// path wrote. Null (the test fixtures) -> the engine keeps using its own
// arena array with the instance-base offsets.
inline std::byte* arenaExt = nullptr;
inline void resetHost() {
    Host h;
    std::memcpy(&host(), &h, sizeof(Host));
}

// Little-endian accessors (the original's byte order).
inline uint32_t rd32(const std::byte* p, std::size_t o) {
    uint32_t v; std::memcpy(&v, p + o, 4); return v;
}
inline void wr32(std::byte* p, std::size_t o, uint32_t v) {
    std::memcpy(p + o, &v, 4);
}
inline int32_t srd32(const std::byte* p, std::size_t o) {
    int32_t v; std::memcpy(&v, p + o, 4); return v;
}
inline int16_t rd16(const std::byte* p, std::size_t o) {
    int16_t v; std::memcpy(&v, p + o, 2); return v;
}

}  // namespace wmsg
}  // namespace gfx

// impl_putWordMenuMsg - the message-box engine (0x224988, 915 instr).
//
// Two-instance loop: iVar17 = 0 (instance 0) then -0x85dc (instance 1); the
// advance is `iVar17 -= 0x85dc; if (iVar17 == -0x10bb8) return;` (disasm-
// verified). Each instance dispatches on its 7-state field (F_STATE).
inline void impl_putWordMenuMsg() {
    using namespace gfx::wmsg;
    auto& h = host();
    // (2026-10-14, the chibi round) The bound path aliases the wordmenu
    // Host's [defmenu][arena] span; the instance bases then collapse to 0
    // (the F offsets are already instance-relative). The fixture path keeps
    // the engine-local arena + the 0x85dc instance stride.
    std::byte* A;
    std::size_t B;
    if (arenaExt != nullptr) {
        A = arenaExt;
        B = 0;
    } else {
        A = h.arena;
    }

    // getMenuKey(0) bit picks (disasm 0x2249aa..0x2249d2).
    const int32_t key = h.getMenuKey ? h.getMenuKey(0) : 0;
    const uint32_t m3c = static_cast<uint32_t>(key) & 0x60;    // local_3c
    const uint32_t m40 = static_cast<uint32_t>(key) & 0x20;    // local_40
    const uint32_t m44 = static_cast<uint32_t>(key) & 0x5000;  // local_44
    const uint32_t m4c = static_cast<uint32_t>(key) & 0x40;    // local_4c

    // The kanji-object field writes (the render's writes to the glyph obj).
    const auto kanjiField = [](void* obj, std::size_t off, uint32_t v) {
        wr32(static_cast<std::byte*>(obj), off, v);
    };

    for (int32_t i17 = 0;;) {
        const int inst = (i17 == 0) ? 0 : 1;
        // The instance base from the span: instance 0 = the wordmenu W (the
        // span's arena half), instance 1 = the defmenu-template base the
        // ORIG's iVar17=-0x85dc walk addresses. The arenaExt alias keeps the
        // same split (the F offsets are span-relative); collapsing both to 0
        // drove the instance-1 machine twice per frame.
        const std::size_t B = instBase(inst);
        const uint32_t addr = (inst == 0) ? ADDR0 : ADDR1;

        const auto callSlot = [&](int slot, int type, int mode) {
            if (h.slotCb[inst][slot]) h.slotCb[inst][slot](addr, type, mode);
        };
        // *local_34 = N; *local_2c = 0  (state = N; state2 = 0).
        const auto setTrans = [&](int32_t ns) {
            wr32(A, B + F_STATE, static_cast<uint32_t>(ns));
            wr32(A, B + F_STATE2, 0);
        };

        // LAB_00224eba: the shared close path (case 6 state2!=0, case 7
        // state2!=0, case 7 F_8600): if slot0(addr,0,0)==1: slot0(addr,0,1),
        // partsInit, cancelKanji 320x, state=0, state2=0 (LAB_00224f04).
        const auto closeEba = [&]() {
            if (h.slotCb[inst][0] != nullptr &&
                h.slotCb[inst][0](addr, 0, 0) == 1) {
                if (h.slotCb[inst][0]) h.slotCb[inst][0](addr, 0, 1);
                if (h.drawFPartsInit) h.drawFPartsInit(A + B);
                if (h.cancelKanji) {
                    for (std::size_t i = 0; i < kKanjiCount; ++i)
                        h.cancelKanji(&h.kanji[inst][i]);
                }
                wr32(A, B + F_STATE, 0);  // LAB_00224f04
                wr32(A, B + F_STATE2, 0);
            }
        };
        // LAB_00224bb8: the state2==0 cleanup (case 7 state2==0, the
        // fade-loop frm>=2 exit): if slot0: (F_8600: slot0(,0,4); state2=1;
        // closeEba) else slot0(,0,1); partsInit; cancelKanji 320x; state=0,
        // state2=0.
        const auto cleanupBb8 = [&]() {
            if (h.slotCb[inst][0] != nullptr) {
                if (rd32(A, B + F_8600) != 0) {
                    h.slotCb[inst][0](addr, 0, 4);
                    wr32(A, B + F_STATE2, 1);
                    closeEba();
                    return;
                }
                h.slotCb[inst][0](addr, 0, 1);
            }
            if (h.drawFPartsInit) h.drawFPartsInit(A + B);
            if (h.cancelKanji) {
                for (std::size_t i = 0; i < kKanjiCount; ++i)
                    h.cancelKanji(&h.kanji[inst][i]);
            }
            wr32(A, B + F_STATE, 0);  // LAB_00224f04
            wr32(A, B + F_STATE2, 0);
        };
        // LAB_00224b74: the fade loop (case 6): alpha=(int16)(frm*-0x80+0x80);
        // kanji+0x44=alpha (320x); frm++; frm<2 ? (state2?closeEba:cleanupBb8)
        // : (fade.mode=state2, fade.frm=state2, state=7, state2=0, cleanupBb8).
        const auto fadeLoop = [&]() {
            const int32_t alpha = static_cast<int32_t>(static_cast<int16_t>(
                static_cast<int16_t>(h.fade.frm) * -0x80 + 0x80));
            for (std::size_t i = 0; i < kKanjiCount; ++i) {
                void* obj = h.kanji[inst][i];
                if (obj) kanjiField(obj, 0x44, static_cast<uint32_t>(alpha));
            }
            h.fade.frm = h.fade.frm + 1;
            if (h.fade.frm < 2) {
                if (srd32(A, B + F_STATE2) != 0)
                    closeEba();
                else
                    cleanupBb8();
            } else {
                h.fade.mode = srd32(A, B + F_STATE2);
                h.fade.frm = h.fade.mode;
                setTrans(7);  // state=7, state2=0
                cleanupBb8();
            }
        };

        const uint32_t state = rd32(A, B + F_STATE);
        switch (state) {
        case 1:
            if (rd32(A, B + F_STATE2) == 0) {
                if (h.slotCb[inst][0] == nullptr) {
                    setTrans(2);
                    break;
                }
                h.slotCb[inst][0](addr, 0, 2);
                wr32(A, B + F_STATE2, 1);
            }
            if (h.slotCb[inst][0] != nullptr &&
                h.slotCb[inst][0](addr, 0, 0) == 1) {
                setTrans(2);
            }
            break;
        case 2: {
            const int32_t st2 = srd32(A, B + F_STATE2);
            if (st2 == 0) {
                wr32(A, B + F_8690, 0);
                h.em.wy = rd16(A, B + F_WY);
                h.em.wx = rd16(A, B + F_WX);
                h.em.sx = rd16(A, B + F_SX);
                h.em.sy = rd16(A, B + F_SY);
                h.em.sw = rd16(A, B + F_SW);
                h.em.sh = rd16(A, B + F_SH);
                h.em.col[0] = 0x60; h.em.col[1] = 0x60; h.em.col[2] = 0x60;
                h.em.x = h.em.wx;
                h.em.y = h.em.wy;
                h.em.wcnt = st2;  // 0
                callSlot(3, 3, 1);
                callSlot(4, 4, 1);
                callSlot(5, 5, 1);
                callSlot(6, 6, 1);
                wr32(A, B + F_STATE2, 1);
            }
            callSlot(0, 0, 0);
            callSlot(3, 3, 0);
            callSlot(4, 4, 0);
            callSlot(5, 5, 0);
            callSlot(6, 6, 0);
            if (m3c != 0) {
                wr32(A, B + F_8688, 999);
                wr32(A, B + F_8690, 0);
            }
            // The bound game path: the ORIG's cursor = the instance's
            // F_CURSOR (the K_STRPTR the entryWordMenu tail re-seeds to the
            // string buffer every open). The engine-local fixture path keeps
            // the host-seeded cursors. Seeded on the state-2 ENTRY only (the
            // per-frame cursor advance below must survive).
            if (st2 == 0 && arenaExt != nullptr) {
                h.cursor[inst] = reinterpret_cast<char*>(
                    const_cast<std::byte*>(A) + instBase(inst) + 0x85dc + 0xd8);
            }
            char* cur = h.cursor[inst];
            if (cur == nullptr || *cur == 0) {
                if (cur) wr32(A, B + F_867c, 1);
                break;
            }
            const int32_t v = srd32(A, B + F_8690);
            wr32(A, B + F_8690, static_cast<uint32_t>(v - 1));
            if (v - 1 < 1) {
                wr32(A, B + F_8690, rd32(A, B + F_868c));
                if (srd32(A, B + F_8688) > 0) {
                    bool bAdvance = false;
                    uint32_t u12 = static_cast<uint32_t>(static_cast<unsigned char>(*cur));
                    for (;;) {
        parse_top:
                        // Space handling (0x81/0x40 2-byte, 0x20 1-byte).
                        bool escJump = false;
                        for (;;) {
                            for (;;) {
                                if (u12 == 0) {
                                    // LAB_0022535c (end of message).
                                    h.cursor[inst] = cur;
                                    wr32(A, B + F_8688, 1);
                                    wr32(A, B + F_8690, 2);
                                    wr32(A, B + F_868c, 2);
                                    bAdvance = true;
                                    goto done_parse;
                                }
                                if (u12 != 0x81) break;
                                if (static_cast<unsigned char>(cur[1]) != 0x40) {
                                    escJump = true; break;
                                }
                                h.em.x = h.em.sw + h.em.x;
                                u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[2]));
                                cur += 2;
                            }
                            if (escJump) break;
                            if (u12 != 0x20) break;
                            const int32_t adv =
                                static_cast<int32_t>((((int64_t)(h.em.sw - (h.em.sw >> 31)) *
                                                        0x8000) >> 16));
                            h.em.x = h.em.x + adv;
                            u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[1]));
                            cur += 1;
                        }
                        // Renderable-char gate (LAB_0022501e).
                        if (h.checkZenkaku && h.checkZenkaku(cur)) goto render;
                        if (h.checkUsableHankaku && h.checkUsableHankaku(cur)) goto render;
                        u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[1]));
                        if (static_cast<unsigned char>(*cur) == 0x24 ||
                            static_cast<unsigned char>(*cur) == 0x7e) {
                            int32_t u11 = 0;
                            bool escAdvance = false;
                            switch (u12) {
                            case 0x48:  // H = box height
                                if (static_cast<unsigned char>(cur[2]) - 0x30 < 10) {
                                    cur = h.getNumber ? const_cast<char*>(h.getNumber(cur + 2, &h.em.sy)) : cur + 2;
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(*cur));
                                } else {
                                    h.em.sy = rd16(A, B + F_WY);
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[2]));
                                    cur += 2;
                                }
                                goto parse_top;
                            case 0x4e:  // N = reset x, advance y by sh + sh/2
                                h.em.x = h.em.wx;
                                h.em.y =
                                    static_cast<int32_t>(
                                        static_cast<int16_t>(static_cast<int16_t>(h.em.sh) +
                                                             static_cast<int16_t>(h.em.sh / 2))) +
                                    h.em.y;
                                u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[2]));
                                cur += 2;
                                goto parse_top;
                            case 0x57:  // W = box width
                                if (static_cast<unsigned char>(cur[2]) - 0x30 < 10) {
                                    cur = h.getNumber ? const_cast<char*>(h.getNumber(cur + 2, &h.em.sx)) : cur + 2;
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(*cur));
                                } else {
                                    h.em.sx = rd16(A, B + F_WX);
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[2]));
                                    cur += 2;
                                }
                                goto parse_top;
                            case 0x63:  // c = color
                                if (h.setColor) cur = const_cast<char*>(h.setColor(cur + 2, h.em.col));
                                u12 = static_cast<uint32_t>(static_cast<unsigned char>(*cur));
                                goto parse_top;
                            case 0x64:  // d = line-length param
                                if (static_cast<unsigned char>(cur[2]) - 0x30 < 10) {
                                    int32_t d = 0;
                                    cur = h.getNumber ? const_cast<char*>(h.getNumber(cur + 2, &d)) : cur + 2;
                                    wr32(A, B + F_868c, static_cast<uint32_t>(d));
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(*cur));
                                } else {
                                    wr32(A, B + F_868c, 2);
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[2]));
                                    cur += 2;
                                }
                                goto parse_top;
                            case 0x68:  // h = text height
                                if (static_cast<unsigned char>(cur[2]) - 0x30 < 10) {
                                    cur = h.getNumber ? const_cast<char*>(h.getNumber(cur + 2, &h.em.sh)) : cur + 2;
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(*cur));
                                } else {
                                    h.em.sh = 0x16;
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[2]));
                                    cur += 2;
                                }
                                goto parse_top;
                            case 0x6b:  // k = jump to state 3 (confirmed)
                                u11 = 3;
                                h.cursor[inst] = cur + 2;
                                escAdvance = true;
                                break;
                            case 0x6c:  // l = position (x,y)
                                {
                                    int32_t nums[6] = {};
                                    cur = h.getNumberN ? const_cast<char*>(h.getNumberN(cur + 2, nums, 2)) : cur + 2;
                                    h.em.y = static_cast<int32_t>(static_cast<int16_t>(nums[1]));
                                    h.em.x = static_cast<int32_t>(static_cast<int16_t>(nums[0]));
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(*cur));
                                }
                                goto parse_top;
                            case 0x6d:  // m = chars-on-line param
                                if (static_cast<unsigned char>(cur[2]) - 0x30 < 10) {
                                    int32_t m = 0;
                                    cur = h.getNumber ? const_cast<char*>(h.getNumber(cur + 2, &m)) : cur + 2;
                                    wr32(A, B + F_8688, static_cast<uint32_t>(m));
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(*cur));
                                } else {
                                    wr32(A, B + F_8688, 1);
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[2]));
                                    cur += 2;
                                }
                                goto parse_top;
                            case 0x6e:  // n = newline
                                h.em.y = h.em.sh + h.em.y;
                                h.em.x = h.em.wx;
                                u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[2]));
                                cur += 2;
                                goto parse_top;
                            case 0x70:  // p = clear all glyphs / reset cursor
                                {
                                    char* save = cur + 2;
                                    if (h.cancelKanji) {
                                        for (std::size_t i = 0; i < kKanjiCount; ++i)
                                            h.cancelKanji(&h.kanji[inst][i]);
                                    }
                                    h.em.y = h.em.wy;
                                    h.em.wcnt = 0;
                                    h.em.x = h.em.wx;
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[2]));
                                    cur = save;
                                }
                                goto parse_top;
                            case 0x73:  // s = param + jump to state 4 (confirmed)
                                {
                                    char* save = cur + 2;
                                    if (static_cast<unsigned char>(cur[2]) - 0x30 < 10) {
                                        int32_t n = 0;
                                        save = h.getNumber ? const_cast<char*>(h.getNumber(cur + 2, &n)) : cur + 2;
                                        wr32(A, B + F_8684, static_cast<uint32_t>(n));
                                    }
                                    u11 = 4;
                                    h.cursor[inst] = save;
                                }
                                escAdvance = true;
                                break;
                            case 0x77:  // w = char width
                                if (static_cast<unsigned char>(cur[2]) - 0x30 < 10) {
                                    cur = h.getNumber ? const_cast<char*>(h.getNumber(cur + 2, &h.em.sw)) : cur + 2;
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(*cur));
                                } else {
                                    h.em.sw = 0x16;
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[2]));
                                    cur += 2;
                                }
                                goto parse_top;
                            case 0x78:  // x = absolute x
                                u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[2]));
                                if (9u < u12 - 0x30u) goto badesc;  // unsigned (decompile uVar12)
                                cur = h.getNumber ? const_cast<char*>(h.getNumber(cur + 2, &h.em.x)) : cur + 2;
                                u12 = static_cast<uint32_t>(static_cast<unsigned char>(*cur));
                                goto parse_top;
                            case 0x79:  // y = absolute y
                                u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[2]));
                                if (u12 - 0x30u < 10u) {  // unsigned (decompile uVar12)
                                    cur = h.getNumber ? const_cast<char*>(h.getNumber(cur + 2, &h.em.y)) : cur + 2;
                                    u12 = static_cast<uint32_t>(static_cast<unsigned char>(*cur));
                                } else {
                            badesc:
                                    cur += 2;
                                }
                                goto parse_top;
                            default:
                                u12 = static_cast<uint32_t>(static_cast<unsigned char>(cur[2]));
                                cur += 2;
                                goto parse_top;
                            }
                            if (escAdvance) {
                                wr32(A, B + F_8688, 1);
                                wr32(A, B + F_8690, 2);
                                wr32(A, B + F_868c, 2);
                                setTrans(u11);
                                bAdvance = true;
                                goto done_parse;
                            }
                        }
                        cur += 1;
                        u12 = static_cast<uint32_t>(static_cast<unsigned char>(*cur));
                        continue;
        render:
                        // The kanji render (LAB_00224a04).
                        if (*cur == 0) {
                            h.cursor[inst] = cur;
                            wr32(A, B + F_8688, 1);
                            wr32(A, B + F_8690, 2);
                            wr32(A, B + F_868c, 2);
                            bAdvance = true;
                            goto done_parse;
                        }
                        if (0x13f < h.em.wcnt) {
                            *cur = 0;
                            h.cursor[inst] = cur;
                            bAdvance = true;
                            goto done_parse;
                        }
                        if (h.entryKanji) {
                            void* obj = h.entryKanji(
                                h.hwin[inst], cur,
                                srd32(A, B + F_MSGX) + h.em.x,
                                h.em.y + srd32(A, B + F_MSGY),
                                srd32(A, B + F_8660));
                            if (obj) {
                                const int32_t type = srd32(static_cast<std::byte*>(obj), 0x34);
                                const bool bVar18 = (type == 1);
                                h.kanji[inst][h.em.wcnt] = obj;  // *(local_30 + (wcnt+0x2036)*4 + 4)
                                int32_t u12k = bVar18 ? 0x66666667 : 0;
                                kanjiField(obj, 0xc, 0x1e61);
                                kanjiField(obj, 0x44, 0x80);
                                const int32_t s7 = h.em.scale * 7;  // iVar6*7 (32-bit)
                                // iVar7: kanji = ((int)uVar12>>2) - (scale*7>>31);
                                // hankaku = scale (the decompile leaves iVar7=iVar6).
                                int32_t iVar7 = bVar18 ? (s7 >> 31) : h.em.scale;
                                if (bVar18) {
                                    const int64_t prod =
                                        (int64_t)(int32_t)u12k * (int64_t)(int32_t)s7;
                                    u12k = static_cast<int32_t>(prod >> 32);
                                    iVar7 = (u12k >> 2) - iVar7;
                                }
                                kanjiField(obj, 0x30, static_cast<uint32_t>(h.em.sy));
                                kanjiField(obj, 0x2c, static_cast<uint32_t>(iVar7));
                                kanjiField(obj, 0x38, static_cast<uint32_t>(h.em.col[0]));
                                kanjiField(obj, 0x3c, static_cast<uint32_t>(h.em.col[1]));
                                kanjiField(obj, 0x40, static_cast<uint32_t>(h.em.col[2]));
                                if ((h.em.scale != 0x1000) || (h.em.sy != 0x1000))
                                    kanjiField(obj, 0x48, 0x1ac105);
                                const int32_t lineCount = srd32(A, B + F_8688);  // *local_58
                                if (bVar18) {
                                    cur += 1;
                                    const int64_t prod =
                                        (int64_t)(h.em.sw * 7) * 0x66666667;
                                    const int32_t a = static_cast<int32_t>(prod >> 32);
                                    const int32_t b = (h.em.sw * 7) >> 31;
                                    h.em.x = h.em.x + ((a >> 2) - b);
                                } else {
                                    cur += 2;
                                    h.em.x = h.em.x + h.em.sw;
                                }
                                h.em.wcnt = h.em.wcnt + 1;
                                h.cursor[inst] = cur;
                                // F_8688 = max(F_8688 - 1, 1) (LAB_00224b18: when the
                                // decrement would reach 0 it is clamped back to 1).
                                const int32_t nf = lineCount - 1;
                                wr32(A, B + F_8688, static_cast<uint32_t>(nf < 1 ? 1 : nf));
                                if (nf < 1) { bAdvance = true; goto done_parse; }
                            }
                        }
                        u12 = static_cast<uint32_t>(static_cast<unsigned char>(*cur));
                        continue;
        done_parse:
                        break;
                    }
                    if (bAdvance) {
                        // (reached via the 0x6b/0x73 state-change or the end path)
                    }
                    // LAB_00224b18 fallback: *(0x8688) = 1 (only when the parse
                    // loop exits without advancing - the decompile's outer tail).
                    if (!bAdvance) wr32(A, B + F_8688, 1);
                }
            }
            break;
        }
        case 3:
            callSlot(1, 1, 0);
            callSlot(0, 0, 0);
            callSlot(3, 3, 0);
            callSlot(4, 4, 0);
            callSlot(5, 5, 0);
            callSlot(6, 6, 0);
            {
                const int32_t st2 = srd32(A, B + F_STATE2);
                wr32(A, B + F_STATE2, static_cast<uint32_t>(st2 + 1));
                if ((8 < st2 + 1) &&
                    (wr32(A, B + F_STATE2, 8), m40 != 0)) {
                    wr32(A, B + F_8680, 1);
                    setTrans(2);
                    wr32(A, B + F_STATE2, 1);
                }
            }
            break;
        case 4:
            callSlot(2, 2, 5);
            callSlot(0, 0, 0);
            callSlot(3, 3, 0);
            callSlot(4, 4, 0);
            callSlot(5, 5, 0);
            callSlot(6, 6, 0);
            {
                const int32_t st2 = srd32(A, B + F_STATE2);
                wr32(A, B + F_STATE2, static_cast<uint32_t>(st2 + 1));
                if (8 < st2 + 1) {
                    if (m44 != 0) {
                        if (h.menuSe) h.menuSe(1);
                        wr32(A, B + F_8614, 0);
                        wr32(A, B + F_8684, rd32(A, B + F_8684) == 0 ? 1 : 0);
                    }
                    if (m40 != 0) {
                        if (h.menuSe) h.menuSe(2);
                        setTrans(5);
                    } else if ((m4c != 0) && (rd32(A, B + F_8684) == 0)) {
                        wr32(A, B + F_8684, 1);
                        if (h.menuSe) h.menuSe(3);
                    }
                }
            }
            break;
        case 5:
            callSlot(2, 2, 6);
            callSlot(0, 0, 0);
            {
                const int32_t st2 = srd32(A, B + F_STATE2);
                wr32(A, B + F_STATE2, static_cast<uint32_t>(st2 + 1));
                if (0x20 < st2 + 1) {
                    wr32(A, B + F_8680, rd32(A, B + F_8684) == 0 ? 1 : 2);
                    setTrans(2);
                    wr32(A, B + F_STATE2, 1);
                }
            }
            break;
        case 6:
            if (rd32(A, B + F_STATE2) == 0) {
                if (h.drawFPartsInit) h.drawFPartsInit(A + B);
                // wordmenu._116_4_ (W+0x74) == instance-1 state; the
                // F_8688==0x3e7 (instance-1) gates the cancelKanji path.
                // The kanji walk targets the MESSAGE BOX's glyphs (instance
                // 1 — the array the typewriter filled; the ORIG's close
                // clears the text the box shows, not instance 0's own
                // input-menu slots).
                if (rd32(A, F_STATE) == 2) {
                    for (std::size_t i = 0; i < kKanjiCount; ++i) {
                        void* obj = h.kanji[1][i];
                        if (!obj) continue;
                        if (rd32(A, F_8688) == 0x3e7) {
                            if (h.cancelKanji) h.cancelKanji(&h.kanji[1][i]);
                        } else {
                            kanjiField(obj, 0x10,
                                static_cast<uint32_t>(
                                    static_cast<int16_t>(
                                        static_cast<int16_t>(rd32(A, B + F_8660)) + 1)));
                        }
                    }
                } else {
                    for (std::size_t i = 0; i < kKanjiCount; ++i) {
                        void* obj = h.kanji[1][i];
                        if (!obj) continue;
                        kanjiField(obj, 0x10,
                            static_cast<uint32_t>(
                                static_cast<int16_t>(
                                    static_cast<int16_t>(rd32(A, B + F_8660)) + 1)));
                    }
                }
                h.fade.mode = 1;
                h.fade.frm = 1;
                wr32(A, B + F_STATE2, 1);
                fadeLoop();  // -> LAB_00224b74
            } else if (h.fade.mode != 0) {
                fadeLoop();  // -> LAB_00224b74
            } else {
                closeEba();  // -> LAB_00224eba
            }
            break;
        case 7:
            // iVar8 = state2; LAB_00224eb0: state2!=0 ? closeEba : cleanupBb8.
            if (srd32(A, B + F_STATE2) != 0)
                closeEba();
            else
                cleanupBb8();
            break;
        default:
            // state 0 (idle) or out-of-range: the tbh `bhi` skips the dispatch
            // straight to the loop advance (no per-instance work).
            break;
        }

        // switchD_default: the loop advance (disasm 0x2249d8..0x224b1e).
        i17 -= 0x85dc;
        if (i17 == -0x10bb8) return;
    }
}

}  // namespace dgf
