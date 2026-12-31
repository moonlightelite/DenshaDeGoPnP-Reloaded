// entry_word_menu.h lock test - entryWordMenu (0x224669, 142 instr).
// Locks: the close pass (close cb + __drawF_partsinit + 320x cancelKanji +
// the _34384 clear), the first-open defmenu copy, the reopen RE-INIT (the
// self-copy + the defmenu[0]/[0x7c]/[0x80] changed check + the 7/6
// open-flag choice), the reopen ALL-EQUAL path (defmenu cb + reload reopen
// cb + common cb + the _116=2/_34384=6 tail), the long-string (>= 0x8000)
// truncation + NUL, and the shared tail stores.
//
// Field layout note: the defmenu copy is 0x85dc bytes (W[0..0x85dc)). The
// config fields K_CB0/K_OPEN/K_OPEN2/K_MSGX/K_MSGY (0x85dc..0x865c) sit OUTSIDE
// that copy - they are set only by the tail / the close pass, never by the
// defmenu copy. The reopen self-copy (W[0..0x85dc) -> W+0x85dc) maps W[0]->
// K_CB0, W[0x7c]->K_MSGX, W[0x80]->K_MSGY, so the changed check effectively
// compares defmenu[0]/[0x7c]/[0x80] against W[0]/[0x7c]/[0x80].
#include "graphics/entry_word_menu.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace dgf;

static int g_checks = 0;
static int g_fails = 0;
static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
    return ok;
}

namespace wm = dgf::gfx::wordmenu;

struct Rec {
    std::vector<std::array<uint32_t, 3>> slot[2][7];
    std::vector<std::array<uint32_t, 3>> def[7];
    std::vector<std::array<uint32_t, 3>> common;
    std::vector<uint32_t> drawF;
    std::vector<std::byte*> kanji;
    void reset() {
        for (auto& s : slot) for (auto& v : s) v.clear();
        for (auto& d : def) d.clear();
        common.clear(); drawF.clear(); kanji.clear();
    }
};
static Rec rec;

#define GEN_CB(name, store) \
    static int32_t name(uint32_t a, int32_t b, int32_t c) { \
        store.push_back(std::array<uint32_t, 3>{a, (uint32_t)b, (uint32_t)c}); return 0; }
GEN_CB(cb_s00, rec.slot[0][0])
GEN_CB(cb_d0, rec.def[0])
GEN_CB(cb_com, rec.common)

static void cbDrawF(uint32_t a) { rec.drawF.push_back(a); }
static void cbKanji(void* p) { rec.kanji.push_back(static_cast<std::byte*>(p)); }

static void bindAll() {
    auto& h = wm::host();
    h.slotCb[0][0] = cb_s00;
    for (int i = 1; i < 7; ++i) h.slotCb[0][i] = nullptr;
    for (int i = 0; i < 7; ++i) h.slotCb[1][i] = nullptr;
    h.defCb[0] = cb_d0;
    for (int i = 1; i < 7; ++i) h.defCb[i] = nullptr;
    h.commonCb = cb_com;
    h.drawFPartsInit = cbDrawF;
    h.cancelKanji = cbKanji;
}

static void w32(std::byte* p, std::size_t o, uint32_t v) { std::memcpy(p + o, &v, 4); }

static void reset(std::byte* W, std::byte* def) {
    wm::resetHost();
    rec.reset();
    bindAll();
    // Seed the defmenu template (the words the changed check reads).
    w32(def, 0x00, 0xA000);   // defmenu[0]
    w32(def, 0x7c, 0xB000);   // defmenu[0x7c]
    w32(def, 0x80, 0xC000);   // defmenu[0x80]
    (void)W;
}

int main() {
    auto& h = wm::host();
    std::byte* W = h.arena;
    std::byte* def = h.defmenu;

    // ── 1. First open (_116 == 0): defmenu copy into W[0..0x85dc), tail ──
    {
        reset(W, def);
        char msg[] = "hello world";
        impl_entryWordMenu(msg);
        Check(wm::rd32(W, wm::K_STATE) == 1, "first-open: _116 = 1");
        Check(wm::rd32(W, wm::K_STATE2) == 0, "first-open: _120 = 0");
        Check(wm::rd32(W, wm::K_OPEN) == 0, "first-open: _34384 stays 0 (out of copy)");
        // The defmenu copy (IN copy): W[0], W[0x7c], W[0x80].
        Check(wm::rd32(W, 0x00) == 0xA000, "first-open: defmenu[0] -> W[0]");
        Check(wm::rd32(W, 0x7c) == 0xB000, "first-open: defmenu[0x7c] -> W[0x7c]");
        Check(wm::rd32(W, 0x80) == 0xC000, "first-open: defmenu[0x80] -> W[0x80]");
        Check(std::memcmp(W + wm::K_STRBUF, "hello world\0", 12) == 0,
              "first-open: the string + NUL copied");
        Check(wm::rd32(W, wm::K_VOICE) == 0, "first-open: __voicecheck = 0");
        Check(wm::rd32(W, wm::K_STRPTR) == 0x6fe244, "first-open: _32984 = 0x6fe244");
        Check(wm::rd32(W, wm::K_TAILA) == 1, "first-open: _172 = 1");
        Check(wm::rd32(W, wm::K_TAILB) == 2, "first-open: _176 = 2");
        Check(wm::rd32(W, wm::K_TAILC) == 2, "first-open: _180 = 2");
        Check(rec.slot[0][0].empty() && rec.def[0].empty() && rec.common.empty(),
              "first-open: no callbacks");
        Check(rec.drawF.empty() && rec.kanji.empty(), "first-open: no close callees");
    }

    // ── 2. Close + reopen (oldState == 2): close pass + RE-INIT (_34384=6) ─
    {
        reset(W, def);
        w32(W, wm::K_OPEN, 6);    // open
        w32(W, wm::K_STATE, 2);   // old _116 = 2
        w32(W, wm::K_CB0, 0x1111); // the close cb gate (W+0x85dc)
        char msg[] = "close me";
        impl_entryWordMenu(msg);
        Check(rec.slot[0][0].size() == 1 && rec.slot[0][0][0][0] == 0x706748 &&
              rec.slot[0][0][0][1] == 0 && rec.slot[0][0][0][2] == 1,
              "close: close cb (0x706748, 0, 1)");
        Check(rec.drawF.size() == 1 && rec.drawF[0] == 0x706748,
              "close: __drawF_partsinit(0x706748)");
        Check(rec.kanji.size() == 320, "close: 320x cancelKanji");
        // (2026-11-03) The ORIG's walk = wordmenu+0x106b8 — the cells the put
        // engine's message machine uses as its glyph-slot storage: the impl's
        // wmsg::host().kanji[1] array (the span walk read alias memory the
        // engine never wrote and released nothing).
        Check(rec.kanji[0] == reinterpret_cast<std::byte*>(&dgf::gfx::wmsg::host().kanji[1][0]),
              "close: first kanji slot = the engine's message slot 0");
        Check(rec.kanji[319] == reinterpret_cast<std::byte*>(&dgf::gfx::wmsg::host().kanji[1][319]),
              "close: last kanji slot");
        Check(wm::rd32(W, wm::K_STATE) == 1, "close+reinit: _116 = 1");
        Check(wm::rd32(W, wm::K_OPEN) == 6, "close+reinit: _34384 = 6 (old _116 = 2)");
        Check(std::memcmp(W + wm::K_STRBUF, "close me\0", 9) == 0, "close+reinit: string");
    }

    // ── 2b. Close + reopen (oldState == 1): RE-INIT _34384 = 7 ───────────
    {
        reset(W, def);
        w32(W, wm::K_OPEN, 1);
        w32(W, wm::K_STATE, 1);   // old _116 = 1
        w32(W, wm::K_CB0, 0x2222);
        char msg[] = "x";
        impl_entryWordMenu(msg);
        Check(wm::rd32(W, wm::K_STATE) == 1, "reinit: _116 = 1");
        Check(wm::rd32(W, wm::K_OPEN) == 7, "reinit: _34384 = 7 (old _116 = 1)");
    }

    // ── 3. Reopen ALL-EQUAL (W[0]/[0x7c]/[0x80] match defmenu) ───────────
    {
        reset(W, def);
        w32(W, wm::K_STATE, 2);   // old _116 = 2 (reopen, not first open)
        w32(W, wm::K_OPEN, 0);    // no close pass
        // Set W's low-region words so the self-copy makes the check pass:
        //   W[0]->K_CB0, W[0x7c]->K_MSGX, W[0x80]->K_MSGY.
        w32(W, 0x00, 0xA000);  // = defmenu[0]
        w32(W, 0x7c, 0xB000);  // = defmenu[0x7c]
        w32(W, 0x80, 0xC000);  // = defmenu[0x80]
        char msg[] = "equal";
        impl_entryWordMenu(msg);
        Check(rec.def[0].size() == 1 && rec.def[0][0][0] == 0x706748 &&
              rec.def[0][0][1] == 0 && rec.def[0][0][2] == 6,
              "all-equal: defmenu cb (0x706748,0,6)");
        Check(rec.slot[0][0].size() == 1 && rec.slot[0][0][0][0] == 0x706748 &&
              rec.slot[0][0][0][2] == 0,
              "all-equal: reopen cb (0x706748,0,0)");
        Check(rec.common.size() == 1 && rec.common[0][0] == 0x6fe16c &&
              rec.common[0][2] == 5, "all-equal: common cb (W,0,5)");
        Check(wm::rd32(W, wm::K_STATE) == 2, "all-equal: _116 = 2");
        Check(wm::rd32(W, wm::K_OPEN) == 6, "all-equal: _34384 = 6");
        Check(wm::rd32(W, wm::K_CB0) == 0, "all-equal: _34268 = 0");
        Check(wm::rd32(W, wm::K_OPEN2) == 0, "all-equal: _34388 = 0");
        Check(wm::rd32(W, 0x00) == 0xA000, "all-equal: defmenu re-copied into W[0]");
    }

    // ── 4. Long string (strlen >= 0x8000): truncate to 0x7fff + NUL ──────
    {
        reset(W, def);
        std::string big(0x8000, 'A');
        char* buf = const_cast<char*>(big.c_str());
        impl_entryWordMenu(buf);
        bool allA = true;
        for (int i = 0; i < 0x7fff; ++i) if (W[wm::K_STRBUF + i] != std::byte{'A'}) { allA = false; break; }
        Check(allA, "long: first 0x7fff bytes = 'A'");
        Check(W[wm::K_NUL] == std::byte{0}, "long: W+0x80d7 NUL written");
    }

    // ── 5. Close with _34268 == 0: no close cb, but drawF + cancelKanji ──
    {
        reset(W, def);
        w32(W, wm::K_OPEN, 6);   // open
        w32(W, wm::K_STATE, 2);
        // W[K_CB0] = 0 (no close cb gate).
        char msg[] = "z";
        impl_entryWordMenu(msg);
        Check(rec.slot[0][0].empty(), "close-gate: no close cb when _34268 == 0");
        Check(rec.drawF.size() == 1, "close-gate: drawF still called");
        Check(rec.kanji.size() == 320, "close-gate: cancelKanji still called");
    }

    std::printf("\nentry_word_menu: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails;
}
