// procLoadPut (0x1e2ee4) lock tests — the loading spinner (lever-following).
// Locks the brief's 8 behaviours: the loadcnt gate, the lever decode with the
// ±0x30 deadzone + 0xff clamp + the 0x10e/0x154 scales (with the VERIFIED axis
// swap: loadx <- +0x7e, loady <- +0x7f), the /5 truncating ease, the triangle
// wave, the three blades' alpha/scale laws (incl. the state leaks), the color
// word packing, and the exactly-three-submissions + loadcnt++ contract.
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/hud_gamesp.h"        // dgf::hudsp::cancelEntry1
#include "graphics/sprite_drain.h"
#include <cstdint>
#include <cstdio>

using namespace dgf;

static int g_checks = 0;
static int g_fails = 0;
static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
    return ok;
}

static uint32_t bits(float f) { uint32_t u; __builtin_memcpy(&u, &f, 4); return u; }

// A com_mem stand-in: getTxmDatHead(pkg, 0x1a) with mode != 1 resolves to
// pkg + 4 + i*0x14 — any non-1 mode word works. The head of texture 0x1a carries the 288 x 48 size of the
// original's blade page (entrySprite reads width0 / height0 from the head).
alignas(8) static uint8_t g_testComMem[0x400] = {};
static uint8_t g_pad[0x100] = {};   // the inkeyP stand-in

static void resetState(GameState& s) {
    s = GameState{};
    nativeGameSession() = &s;
    static uint32_t pool[0x140 * 8];
    s.entry1 = pool;
    s.entry1max = 0x140;
    s.entry1cnt = 0;
    s.comMem = g_testComMem;
    s.inkeyP = g_pad;
    uint16_t* head = reinterpret_cast<uint16_t*>(g_testComMem + 4 + 0x1a * 0x14);
    head[1] = 288; head[2] = 48;
    initSprPool(8);   // procLoadPut's blades are entrySprite1 (0x1ac104): real pool records + the entry1 ledger {record, 1}
}

int main() {
    // 1. loadcnt == 0 -> no submissions, no counter change.
    {
        GameState s; resetState(s);
        s.loadcnt = 0;
        procLoadPut(s);
        Check(s.entry1cnt == 0, "gate: no sprite submissions at loadcnt 0");
        Check(s.loadcnt == 0, "gate: counter unchanged");
    }
    // 2+3. Lever decode + ease. Center and deadzone bytes target 0; the 0xff
    // byte gives (0x7f*scale)/128. The ease converges by (target-loadx)/5.
    {
        GameState s; resetState(s);
        s.loadcnt = 1;
        g_pad[0x7e] = 0x80; g_pad[0x7f] = 0x80;   // center
        procLoadPut(s);
        Check(s.loadx == 0 && s.loady == 0, "lever: center -> no movement");
    }
    {
        GameState s; resetState(s);
        s.loadcnt = 1;
        g_pad[0x7e] = 0x80 + 0x2f; g_pad[0x7f] = 0x80 - 0x2f;   // inside deadzone
        procLoadPut(s);
        Check(s.loadx == 0 && s.loady == 0, "lever: +-0x2f inside the deadzone");
    }
    {
        // A negative deflection moves the target (byte 0: (0 - 0x80) * 0x10e = -34560, + 0x7f, >> 7 = -270 / (0 - 0x80) * 0x154 = -43520 -> -340); the ease takes a fifth.
        GameState s; resetState(s);
        s.loadcnt = 1;
        g_pad[0x7e] = 0x00;
        g_pad[0x7f] = 0x00;
        procLoadPut(s);
        Check(s.loadx == -270 / 5, "lever: byte 0 X target -270 eased (-54)");
        Check(s.loady == -340 / 5, "lever: byte 0 Y target -340 eased (-68)");
        Check(s.loadSprX == s.loadx + 0x1b8, "anchor: X = loadx + 0x1b8");
        Check(s.loadSprY == s.loady + 0x17c, "anchor: Y = loady + 0x17c");
    }
    {
        // A positive deflection gives 0 (the product is ANDed with its sign mask at 0x1e2f38 / 0x1e2f74): the spinner only follows a lever pushed the negative way
        GameState s; resetState(s);
        s.loadcnt = 1;
        g_pad[0x7e] = 0xff;
        g_pad[0x7f] = 0xff;
        procLoadPut(s);
        Check(s.loadx == 0 && s.loady == 0, "lever: 0xff (positive) -> target 0");
    }
    {
        // The ease truncates toward zero: loadx 9, target 0 -> -(9/5) = -1.
        GameState s; resetState(s);
        s.loadcnt = 1;
        s.loadx = 9; s.loady = -9;
        g_pad[0x7e] = 0x80; g_pad[0x7f] = 0x80;
        procLoadPut(s);
        Check(s.loadx == 9 - 1, "ease: 9 - 9/5 = 8 (trunc)");
        Check(s.loady == -9 + 1, "ease: -9 + -9/5 = -8 (trunc toward 0)");
    }
    // 4-7. Blade laws at a fixed phase. phase = loadcnt % 120; use loadcnt 5
    // (phase 5 < 0x3c) and loadcnt 0x50 (phase 0x50 >= 0x3c).
    {
        GameState s; resetState(s);
        s.loadcnt = 5;   // phase 5
        procLoadPut(s);
        const int tri = 5;
        const int a1 = tri * 0x80 / 0x3c;
        Check(s.loadBright == 0, "blade3 <0x3c: brightness 0 (the shared tail)");
        // Blade 3 in the <0x3c branch overwrote loadScaleA (0x2000 - 5*0x1000/0x3c)
        // and left loadScaleB at blade 1's 0x1000 (blade 2 <0x3c only touched A).
        Check(s.loadScaleA == 0x2000 - (5 * 0x1000) / 0x3c, "blade3 <0x3c: scaleA law");
        Check(s.loadScaleB == 0x1000, "blade3 <0x3c: scaleB leaked 0x1000 (blade 1)");
        // The LAST color word written is blade 3's (alpha a3 in bits 24+).
        Check(s.loadColor == ((static_cast<uint64_t>(a1) << 24) | 0x305464u),
              "color: RGB 0x305464 with the blade alpha in bits 24-31");
        Check(s.entry1cnt == 3, "exactly three submissions per active frame");
        Check(s.loadcnt == 6, "loadcnt incremented exactly once");
    }
    {
        GameState s; resetState(s);
        s.loadcnt = 0x50;   // phase 0x50 >= 0x3c
        procLoadPut(s);
        const int a = ((0x78 - 0x50) * 0x80) / 0x3c;   // blade-2 else alpha
        Check(s.loadScaleB == ((0x80 - a) * 0x1800) / 0x3c + 0x1000,
              "blade3 >=0x3c: scaleB law (uses the rebased alpha)");
        Check(s.loadScaleA == 0x1000,
              "blade2 >=0x3c: scaleA keeps blade 1's 0x1000 (untouched in else)");
        Check(s.loadBright == 0, "blade3 >=0x3c: brightness 0");
        Check(s.entry1cnt == 3, "three submissions in the else phase too");
    }
    // 8. The three blades are pool sprites (entrySprite1 0x1ac104, NOT the 0x1a1c04 album wrapper): the ledger holds {record, 1}, the record carries the static _regsprite of 0x5c8a88
    //    (flags 0x8000 | 1, +0x04 the blade class 2 / 1 / 0, the colour (alpha << 24) | 0x305464, the scales) and the com_mem 0x1a head. loadcnt 1: tri = 1, alpha byte (1 * 0x80) / 0x3c = 2.
    {
        GameState s; resetState(s);
        s.loadcnt = 1;
        g_pad[0x7e] = 0x80; g_pad[0x7f] = 0x80;   // the lever at the centre
        procLoadPut(s);
        auto* led = static_cast<uint32_t*>(s.entry1);
        Check(s.entry1cnt == 3, "three ledger records");
        const int cls[3] = {2, 1, 0};
        const uint32_t sa[3] = {0x1000u, static_cast<uint32_t>(0x1800 - (1 * 0x800) / 0x3c), static_cast<uint32_t>(0x2000 - (1 * 0x1000) / 0x3c)};
        for (int i = 0; i < 3; ++i) {
            Check(led[i * 2 + 1] == 1u, "ledger kind 1 (sprite)");
            namespace sd = dgf::gfx::spritedrain;
            void* rec = reinterpret_cast<void*>(static_cast<uintptr_t>(static_cast<uint32_t>(led[i * 2])));
            if (sizeof(void*) > 4) rec = static_cast<char*>(s.spBuff) + (static_cast<uint32_t>(led[i * 2]) - static_cast<uint32_t>(reinterpret_cast<uintptr_t>(s.spBuff)));
            Check(sd::recLoad(rec, 0x04) == 1u, "record active");
            Check(sd::recLoad(rec, 0x08) == static_cast<uint32_t>(cls[i]), "blade class (depth) 2 / 1 / 0");
            Check(sd::recLoad(rec, 0x18) == static_cast<uint32_t>(0x1b8) && sd::recLoad(rec, 0x1c) == static_cast<uint32_t>(0x17c), "position (0x1b8, 0x17c) at the lever centre");
            Check(sd::recLoad(rec, 0x30) == ((2u << 24) | 0x305464u) && sd::recLoad(rec, 0x34) == 0u, "colour (alpha 2 << 24) | 0x305464, high word 0");
            Check(sd::recLoad(rec, 0x5c) == sa[i] && sd::recLoad(rec, 0x60) == 0x1000u, "scale A (blade law) / scale B 0x1000");
            Check(sd::recLoad(rec, 0x20) == 288u && sd::recLoad(rec, 0x24) == 48u, "the 288 x 48 head");
            Check(sd::recLoad(rec, 0x54) == 144u && sd::recLoad(rec, 0x58) == 24u, "crop -999 = half the page (entrySprite)");
        }
        // __cancelentry1 releases them after the drain
        dgf::hudsp::cancelEntry1();
        Check(s.entry1cnt == 0, "cancelEntry1 empties the ledger");
    }

    std::printf("load_put_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
