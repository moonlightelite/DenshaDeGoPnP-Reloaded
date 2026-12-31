// src/graphics/entry_word_menu.h - the byte-exact port of entryWordMenu
// (0x224669), the word-input menu open/close pass, plus the SHARED
// wordmenu arena + defmenu + callback/callee seams used by the whole
// word-menu cluster (entryWordMenu, entryWordMenuOnce, __put_wordmenu_msg).
//
// Source of truth: Ghidra program `dgf` - entryWordMenu @ 0x224669 (Thumb;
// the disassembly lists the entry at 0x224668, 142 instructions, body to
// 0x224804). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   00224668: push {r3,r4,r5,r6,r7,r8,r9,lr}
//   0022466c: movw r6,#0xd258 ; movt r6,#0x6f        r6 = 0x6fd258 (BASE)
//   00224674: mov r8,r0                                   r8 = param_1 (the string)
//   0022467a: ldr r3,[r7,#0x64]  (r7=BASE+0x9500)         r3 = W+0x8650 = _34384
//   0022467c: cmp r3,#0 ; bne 0x224764                     _34384 != 0 -> CLOSE
//   00224680: ldr.w r5,[r6,#0xf88]                         r5 = W+0x74 = _116
//   0022468c: cmp r5,#0 ; beq 0x224706                      _116 == 0 -> FIRST OPEN
//   ...
//
// The "wordmenu" struct base is W = 0x6fe16c (the pool value at 0x224808).
// Every access below is a POSITIVE byte offset from W. The same arena also
// holds the defmenu copy target (W+0x85dc), the second message-box instance
// (W-0x85dc, used only by __put_wordmenu_msg), and the tail of the
// __entrymessage statics block (0x70e1d8+0xb4c .. +0xb88 = W+0x10bb8..0x10bf4),
// which overlaps the kanji-array end. The arena spans W .. W+0x10bff.
//
// Field map (offset from W = 0x6fe16c), cross-checked against the disasm:
//   +0x0000  wordmenu[0]          - the "common" callback (called w/ (W,0,5))
//   +0x0074  _116                 - the 0/1/2 state (0 = never opened)
//   +0x0078  _120                 - state2
//   +0x00ac  _172                 - tail A (set to 1 at the tail)
//   +0x00b0  _176                 - tail B (set to 2)
//   +0x00b4  _180                 - tail C (set to 2)
//   +0x00d8  string buffer        - the message string (0x6fe244)
//   +0x80d7  long-string NUL byte - written when strlen >= 0x8000
//   +0x80d8  _32984               - set to 0x6fe244 (the string buf address)
//   +0x85dc  _34268 / slot 0      - the current drawF callback
//   +0x8650  _34384               - the open flag (instance-0 state)
//   +0x8654  _34388               - open flag 2
//   +0x8658  _34392               - compared with defmenu[0x7c] on reopen
//   +0x865c  _34396               - compared with defmenu[0x80] on reopen
//   +0x106b8 kanji array          - 320 x 4-byte slots
//   +0x10bb8 __voicecheck         - the kanji array end (zeroed at the tail);
//                                   = 0x70ed24 = 0x70e1d8 + 0xb4c
//   +0x10bc4 .. +0x10bf4          - the __entrymessage statics (col/x/y/sy/sw/wcnt),
//                                   = 0x70e1d8 + 0xb58 .. +0xb88
//
// defmenu = 0x6f5b90 (a 0x85dc-byte default-template mirror). Its words
// defmenu[0], defmenu[0x7c], defmenu[0x80] are the "has the menu changed"
// check on reopen, and the whole block is memcpy'd into W on (re)open.
//
// Callbacks (the original's drawF-partsinit callback shape fn(addr32,a2,a3);
// the first arg is the original's 32-bit address token):
//   - close cb   : W+0x85dc,         gated by W+0x85dc != 0, args (0x706748,0,1)
//   - defmenu cb : defmenu[0],       gated by defmenu[0] != 0, args (0x706748,0,6)
//   - reopen cb  : W+0x85dc RELOAD,  gated by != 0 (re-read before the call),
//                  args (0x706748,0,0)
//   - common cb  : wordmenu[0],      gated by wordmenu[0] != 0 (re-read after the
//                  defmenu memcpy), args (W,0,5)
//   0x706748 = W+0x85dc; W = 0x6fe16c.
//
// Callees:
//   - __drawF_partsinit (0x224598): called once on close with the 32-bit
//     addr 0x706748.
//   - cancelKanji (0x1e209c): called 320x on close with &slot (the kanji
//     cursor, stepping by 4 from W+0x106b8 to W+0x10bb8).
//
// memcpy = 0x17bdb8 (dest,src,len); strlen = 0x17c04c.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "put_wordmenu_msg.h"  // wmsg::host() — the put engine's kanji-slot
                               // storage the close paths release (the ORIG's
                               // wordmenu+0x106b8 walk)

namespace dgf {

namespace gfx {
namespace wordmenu {

// The wordmenu arena (base W = 0x6fe16c). Spans W .. W+0x10bff (0x10c00
// bytes) so it covers every field of all three cluster functions, including
// the __entrymessage statics tail.
constexpr std::size_t kArenaSize = 0x10c00;
// defmenu (0x6f5b90) template size, copied into W on (re)open.
constexpr std::size_t kDefmenuSize = 0x85dc;
// Kanji slot count (0x500 / 4).
constexpr std::size_t kKanjiCount = 320;

// Field offsets from W = 0x6fe16c.
constexpr std::size_t K_COMMON = 0x0000;
constexpr std::size_t K_STATE  = 0x0074;
constexpr std::size_t K_STATE2 = 0x0078;
constexpr std::size_t K_TAILA  = 0x00ac;
constexpr std::size_t K_TAILB  = 0x00b0;
constexpr std::size_t K_TAILC  = 0x00b4;
constexpr std::size_t K_STRBUF = 0x00d8;
constexpr std::size_t K_NUL    = 0x80d7;
constexpr std::size_t K_STRPTR = 0x80d8;
constexpr std::size_t K_CB0    = 0x85dc;  // drawF callback slot 0
constexpr std::size_t K_OPEN   = 0x8650;  // _34384 (instance-0 open flag / state)
constexpr std::size_t K_OPEN2  = 0x8654;  // _34388
constexpr std::size_t K_MSGX   = 0x8658;  // _34392
constexpr std::size_t K_MSGY   = 0x865c;  // _34396
constexpr std::size_t K_KANJI  = 0x106b8; // kanji array start
constexpr std::size_t K_VOICE  = 0x10bb8; // __voicecheck (kanji array end)

// The __entrymessage statics (base 0x70e1d8), expressed as W-relative offsets.
constexpr std::size_t EM_COL0  = 0x10bc4;  // 0x70ed30 = 0x70e1d8 + 0xb58
constexpr std::size_t EM_COL1  = 0x10bc8;  // 0x70ed34 = +0xb5c
constexpr std::size_t EM_COL2  = 0x10bcc;  // 0x70ed38 = +0xb60
constexpr std::size_t EM_X     = 0x10bd8;  // 0x70ed44 = +0xb6c
constexpr std::size_t EM_Y     = 0x10be0;  // 0x70ed4c = +0xb74
constexpr std::size_t EM_SY    = 0x10be8;  // 0x70ed54 = +0xb7c
constexpr std::size_t EM_SW    = 0x10bec;  // 0x70ed58 = +0xb80
constexpr std::size_t EM_WCNT  = 0x10bf4;  // 0x70ed60 = +0xb88

// The 32-bit address tokens the original passes as callback args.
constexpr uint32_t ADDR_CB0 = 0x706748;  // W + 0x85dc
constexpr uint32_t ADDR_W   = 0x6fe16c;  // W

// The original's drawF-partsinit callback: fn(addr32, a2, a3).
using DrawFCb = int32_t (*)(uint32_t, int32_t, int32_t);

// The shared cluster state + bindable seams. The test binds the function
// pointers to recorders; the arena/defmenu hold the data the port reads/writes.
// MEMBER ORDER IS LOAD-BEARING (2026-10-14, the chibi round): the ORIG lays
// [defmenu 0x85dc][wordmenu 0x10c00] contiguous at 0x6f5b90/0x6fe16c — the
// second message-box instance's high fields (the defmenu+0x8650 = the
// wordmenu+0x74 shared state) only address correctly across the boundary.
// The put_wordmenu_msg engine aliases this span via Host::arenaExt (bound
// to &defmenu[0]); keep defmenu first.
struct Host {
    std::byte defmenu[kDefmenuSize];
    std::byte arena[kArenaSize];
    // Current-instance drawF callbacks (instance 0/1 x slot 0..6).
    DrawFCb slotCb[2][7] = {};
    // The defmenu (default) drawF callbacks (slot 0..6).
    DrawFCb defCb[7] = {};
    // The common callback (wordmenu[0]).
    DrawFCb commonCb = nullptr;
    // Callees.
    void (*drawFPartsInit)(uint32_t) = nullptr;  // __drawF_partsinit (0x224598)
    void (*cancelKanji)(void*) = nullptr;        // cancelKanji (0x1e209c)
    // The close tail's glyph-record sweep (entry_kanji.h
    // releaseAllGlyphRecords — the persistent-record deviation's cleanup;
    // unbound => the close skips it, the ORIG's one-frame records need no
    // sweep).
    void (*releaseGlyphRecords)() = nullptr;
};

inline Host& host() {
    static Host h;
    return h;
}
inline void resetHost() {
    Host h{};  // value-initialised: defmenu/arena must start zeroed (a bare `Host h;` copied uninitialised stack bytes)
    std::memcpy(&host(), &h, sizeof(Host));
}

// Little-endian 32-bit / 16-bit accessors (the original's byte order).
inline uint32_t rd32(const std::byte* p, std::size_t o) {
    uint32_t v; std::memcpy(&v, p + o, 4); return v;
}
inline void wr32(std::byte* p, std::size_t o, uint32_t v) {
    std::memcpy(p + o, &v, 4);
}
inline int16_t rd16(const std::byte* p, std::size_t o) {
    int16_t v; std::memcpy(&v, p + o, 2); return v;
}
inline void wr16(std::byte* p, std::size_t o, int16_t v) {
    std::memcpy(p + o, &v, 2);
}

}  // namespace wordmenu
}  // namespace gfx

// impl_entryWordMenu - the open/close pass (0x224668, 142 instr).
//
// Control flow (disasm-verified):
//   1. If _34384 (W+0x8650) != 0: CLOSE - call the close cb, __drawF_partsinit,
//      cancelKanji over 320 slots, set _34384 = 0.
//   2. Read oldState = _116 (W+0x74).
//      a. oldState == 0 (never opened): memcpy(W, defmenu, 0x85dc); _116 = 1.
//      b. oldState != 0 (reopen): self-copy W[0..0x85dc) -> W+0x85dc; then
//         - if defmenu[0]/[0x7c]/[0x80] differ from W[0x85dc]/[0x8658]/[0x865c]:
//           RE-INIT: memcpy(W, defmenu); _116 = 1; _120 = 0; _34388 = 0;
//           _34384 = (oldState == 1 ? 7 : 6).
//         - else ALL-EQUAL: defmenu[0](0x706748,0,6); reload+call W+0x85dc
//           (0x706748,0,0); memcpy(W, defmenu); reload+call wordmenu[0] (W,0,5);
//           _116 = 2; _120 = 0; _34388 = 0; _34268 = 0; _34384 = 6.
//   3. String copy: strlen < 0x8000 -> copy strlen+1 bytes into W+0xd8; else
//      copy 0x7fff bytes + set W+0x80d7 = 0.
//   4. Tail: __voicecheck = 0; _32984 = 0x6fe244; _172 = 1; _180 = 2; _176 = 2.
inline void impl_entryWordMenu(char* s) {
    using namespace gfx::wordmenu;
    auto& h = host();
    std::byte* W = h.arena;

    const auto copyString = [&]() {
        const uint32_t len = static_cast<uint32_t>(std::strlen(s));
        if (len < 0x8000) {
            std::memcpy(W + K_STRBUF, s, len + 1);
        } else {
            std::memcpy(W + K_STRBUF, s, 0x7fff);
            W[K_NUL] = std::byte{0};
        }
    };
    const auto tail = [&]() {
        wr32(W, K_VOICE, 0);        // __voicecheck = 0 (0x70ed24)
        wr32(W, K_STRPTR, 0x6fe244);  // _32984 = the string buf address
        wr32(W, K_TAILA, 1);         // _172 = 1
        wr32(W, K_TAILC, 2);         // _180 = 2
        wr32(W, K_TAILB, 2);         // _176 = 2
    };

    // The glyph-record sweep (the releaseGlyphRecords seam — see
    // entry_kanji.h releaseAllGlyphRecords): every entryWordMenu call arms a
    // fresh message, so every live glyph record + kmBuff slot from the
    // previous messages dies here. The ORIG needs no sweep — its glyph
    // sprites are one-frame entry1-ledger records and its kmBuff ring
    // reuses the slots through entryKanji's free scan — but the port's
    // records are persistent (the documented deviation) and the put
    // engine's 320-cell array is overwritten by every open, so without the
    // sweep the earlier messages' text keeps rendering through the prockanji
    // pass (the stale lecture text through the live run).
    if (h.releaseGlyphRecords) h.releaseGlyphRecords();

    // (1) CLOSE (0x224764) when _34384 != 0.
    if (rd32(W, K_OPEN) != 0) {
        // cb = W+0x85dc; if (cb != 0) cb(0x706748, 0, 1).
        if (rd32(W, K_CB0) != 0) h.slotCb[0][0](ADDR_CB0, 0, 1);
        // __drawF_partsinit(0x706748) (0x22477c).
        if (h.drawFPartsInit) h.drawFPartsInit(ADDR_CB0);
        // cancelKanji over the 320 kanji slots (0x224782..0x224790). The ORIG
        // walks wordmenu+0x106b8 — the cells the put engine's message machine
        // uses as its glyph-slot storage: the impl's engine instance-1 array
        // (the span walk read alias memory the engine never wrote, so the
        // close released nothing and every page's glyphs leaked).
        if (h.cancelKanji) {
            auto& eh = gfx::wmsg::host();
            for (std::size_t i = 0; i < kKanjiCount; ++i)
                h.cancelKanji(&eh.kanji[1][i]);
        }
        // The glyph-record sweep ran at the head (every open arms a fresh
        // message); the close's own cleanup stays the ORIG's 320-walk.
        // _34384 = 0 (0x224794).
        wr32(W, K_OPEN, 0);
    }

    // (2) The init state machine (0x224680).
    const uint32_t oldState = rd32(W, K_STATE);  // _116
    if (oldState == 0) {
        // FIRST OPEN (0x224706): copy defmenu into W.
        std::memcpy(W, h.defmenu, 0x85dc);
        wr32(W, K_STATE2, oldState);  // _120 = old _116 (0)
        wr32(W, K_STATE, 1);          // _116 = 1
    } else {
        // REOPEN (0x224690): self-copy W[0..0x85dc) -> W+0x85dc.
        std::memcpy(W + 0x85dc, W, 0x85dc);
        // The "changed?" check (0x2246ae..0x2247ac).
        const uint32_t d0  = rd32(h.defmenu, 0x00);
        const uint32_t d7c = rd32(h.defmenu, 0x7c);
        const uint32_t d80 = rd32(h.defmenu, 0x80);
        if (d0 != rd32(W, K_CB0) || d7c != rd32(W, K_MSGX) || d80 != rd32(W, K_MSGY)) {
            // RE-INIT (0x2246ba): copy defmenu into W.
            std::memcpy(W, h.defmenu, 0x85dc);
            wr32(W, K_STATE, 1);                  // _116 = 1
            wr32(W, K_STATE2, 0);                 // _120 = 0
            wr32(W, K_OPEN2, 0);                  // _34388 = 0
            wr32(W, K_OPEN, oldState == 1 ? 7 : 6);  // _34384
        } else {
            // ALL-EQUAL (0x224798): the default is unchanged.
            if (d0 != 0) h.defCb[0](ADDR_CB0, 0, 6);          // defmenu[0]
            if (rd32(W, K_CB0) != 0) h.slotCb[0][0](ADDR_CB0, 0, 0);  // reload
            std::memcpy(W, h.defmenu, 0x85dc);
            if (rd32(W, K_COMMON) != 0) h.commonCb(ADDR_W, 0, 5);  // reload
            wr32(W, K_STATE, 2);   // _116 = 2
            wr32(W, K_STATE2, 0);  // _120 = 0
            wr32(W, K_OPEN2, 0);   // _34388 = 0
            wr32(W, K_CB0, 0);     // _34268 = 0
            wr32(W, K_OPEN, 6);    // _34384 = 6
        }
    }

    // (3) String copy + (4) the shared tail (0x224724 / 0x22473c).
    copyString();
    tail();
}

}  // namespace dgf
