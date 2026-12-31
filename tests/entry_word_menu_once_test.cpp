// entry_word_menu_once.h lock test - entryWordMenuOnce (0x22481d, 7 instr).
// Locks: it is entryWordMenu followed by the W+0xac = 999 store (the "once"
// marker overriding entryWordMenu's tail value of 1).
#include "graphics/entry_word_menu_once.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace dgf;

static int g_checks = 0;
static int g_fails = 0;
static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
    return ok;
}

namespace wm = dgf::gfx::wordmenu;

int main() {
    auto& h = wm::host();
    std::byte* W = h.arena;
    wm::resetHost();

    // First-open path: entryWordMenu sets _116 = 1 and _172 = 1; the once
    // wrapper then overwrites _172 with 999.
    char msg[] = "once only";
    impl_entryWordMenuOnce(msg);

    Check(wm::rd32(W, wm::K_STATE) == 1, "once: _116 = 1 (entryWordMenu ran)");
    Check(wm::rd32(W, wm::K_TAILA) == 999, "once: _172 = 999 (the once marker)");
    Check(wm::rd32(W, wm::K_TAILB) == 2, "once: _176 = 2 (entryWordMenu tail)");
    Check(wm::rd32(W, wm::K_TAILC) == 2, "once: _180 = 2 (entryWordMenu tail)");
    Check(wm::rd32(W, wm::K_STRPTR) == 0x6fe244, "once: _32984 = 0x6fe244");
    Check(wm::rd32(W, wm::K_VOICE) == 0, "once: __voicecheck = 0");
    Check(std::memcmp(W + wm::K_STRBUF, "once only\0", 10) == 0, "once: the string");

    std::printf("\nentry_word_menu_once: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails;
}
