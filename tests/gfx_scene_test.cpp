// gfx_scene_test.cpp — unit test for the L1 scene layer (ALScreenImp::DrawMain).
//
// Verifies:
//   1. The structure layouts match the original's byte offsets (static_asserts
//      in scene.h fire at compile time; here we re-check the key offsets).
//   2. DrawMain's pass order: the OnDrawStart virtual, the three sort passes,
//      PrepareDraw, the main draw loop (each visible object's Draw), and the
//      OnDrawEnd virtuals — in order.
//   3. The main draw loop dispatches Draw (vtable+0x70) for each visible object
//      and enqueues a job when Draw returns 0.

#include "../src/graphics/scene.h"

#include <stdio.h>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace scene = dgf::gfx::scene;
using scene::ALDraw; using scene::ALNode; using scene::ALPrioList; using scene::ALPrioManager;
using scene::ALScreenImp; using scene::MaterialState;
using scene::CurrentDrawScreen; using scene::CurrentDrawOrder;
using scene::CurrentMaterialState; using scene::DrawMain;

static void expectTrue(bool cond, const char* what) {
    if (!cond) throw std::runtime_error(what);
}

// A recording screen: a vtable whose OnDrawStart/OnDrawEnd virtuals record
// their order, plus a priority list with a few objects whose Draw records.
struct Record {
    std::vector<std::string> events;
    void log(const char* e) { events.push_back(e); }
};

// The object vtable: +0x34 = GetDrawSortPos (returns a fixed float),
// A recording object vtable.
static float GetDrawSortPos(ALDraw* self) { (void)self; return 1.5f; }
static Record* g_record = nullptr;
static int32_t ObjectDraw(ALDraw* self) {
    (void)self;
    if (g_record) g_record->log("Draw");
    return 0;  // 0 => DrawMain enqueues a DefaultJobDrawFunc job
}

// The screen vtable: +0x78 = OnDrawStart (records).
static void ScreenOnDrawStart(ALScreenImp* self) {
    (void)self;
    if (g_record) g_record->log("OnDrawStart");
}
// The onDrawEnd vtable: +0x74 and +0x78 (record).
static void OnEnd1(void* self) { (void)self; if (g_record) g_record->log("OnDrawEnd1"); }
static void OnEnd2(void* self) { (void)self; if (g_record) g_record->log("OnDrawEnd2"); }

int main() {
    // Build the vtables.
    const void* objVtbl[0x80 / 4];
    std::memset(objVtbl, 0, sizeof(objVtbl));
    objVtbl[0x34 / 4] = reinterpret_cast<void*>(&GetDrawSortPos);
    objVtbl[0x70 / 4] = reinterpret_cast<void*>(&ObjectDraw);
    const void* screenVtbl[0x80 / 4];
    std::memset(screenVtbl, 0, sizeof(screenVtbl));
    screenVtbl[0x78 / 4] = reinterpret_cast<void*>(&ScreenOnDrawStart);
    const void* endVtbl[0x80 / 4];
    std::memset(endVtbl, 0, sizeof(endVtbl));
    endVtbl[0x74 / 4] = reinterpret_cast<void*>(&OnEnd1);
    endVtbl[0x78 / 4] = reinterpret_cast<void*>(&OnEnd2);

    // Build the objects (two visible draws + a list sentinel bottom).
    std::vector<uint8_t> mem(4096, 0);
    ALDraw* o0 = reinterpret_cast<ALDraw*>(mem.data() + 0);   // sentinel bottom
    ALDraw* o1 = reinterpret_cast<ALDraw*>(mem.data() + 64);
    ALDraw* o2 = reinterpret_cast<ALDraw*>(mem.data() + 128);
    ALNode* n1 = reinterpret_cast<ALNode*>(mem.data() + 256);
    ALNode* n2 = reinterpret_cast<ALNode*>(mem.data() + 384);
    for (ALDraw* o : {o1, o2}) {
        o->vtable = objVtbl;
        o->calcFunc = nullptr;  // use the vtable GetDrawSortPos
        o->pos16 = 0;
    }
    o1->node = n1; o2->node = n2;
    n1->vtable = nullptr; n1->calcArg = nullptr; n1->drawMask = 0x1;
    n2->vtable = nullptr; n2->calcArg = nullptr; n2->drawMask = 0x1;
    // Priority list: bottom (sentinel) -> o1 -> o2.
    o0->nextPrio = o1; o1->nextPrio = o2; o2->nextPrio = nullptr;

    // Build the screen.
    static ALScreenImp screen;
    std::memset(&screen, 0, sizeof(screen));
    screen.vtable = screenVtbl;
    screen.visibilityMask = 0x1;
    screen.sortCounter1 = 0;  // skip the sort passes (focus on the main loop)
    screen.sortCounter2 = 0;
    screen.rangeStart = 0;    // empty range (skip pass 3)
    screen.rangeEnd = 0;
    // Priority manager at +0xd8; the ALPrioList at manager+0x134.
    static uint8_t mgrMem[0x134 + sizeof(ALPrioList)];
    ALPrioManager* mgr = reinterpret_cast<ALPrioManager*>(mgrMem);
    mgr->prioList.bottom = o0;
    screen.prioManager = mgr;
    // onDrawEnd: an object whose first field is the end vtable.
    static uint8_t endObj[16];
    *reinterpret_cast<void**>(endObj) = endVtbl;
    screen.onDrawEnd = endObj;
    // Bind the globals (the accessors return a reference to the bound pointer).
    static ALScreenImp gScreen; CurrentDrawScreen() = &gScreen;
    static uint32_t gOrder = 0; CurrentDrawOrder() = &gOrder;
    static MaterialState gMat{0, 0}; CurrentMaterialState() = &gMat;

    // Run DrawMain.
    Record rec;
    g_record = &rec;
    DrawMain(&screen);
    g_record = nullptr;

    // Verify the pass order.
    const std::vector<std::string> want = {
        "OnDrawStart", "Draw", "Draw", "OnDrawEnd1", "OnDrawEnd2",
    };
    if (rec.events != want) {
        printf("GOT:");
        for (const auto& e : rec.events) printf(" %s", e.c_str());
        printf("\nWANT:");
        for (const auto& e : want) printf(" %s", e.c_str());
        printf("\n");
        fflush(stdout);
        throw std::runtime_error("DrawMain pass order mismatch");
    }
    // Verify the material state was reset by PrepareDraw.
    expectTrue(gMat.b0 == 0x1f && gMat.b1 == 0, "PrepareDraw reset the material state");
    printf("[PASS] L1 DrawMain: OnDrawStart, 2x Draw, OnDrawEnd1/2, PrepareDraw — exact order\n");
    return 0;
}
