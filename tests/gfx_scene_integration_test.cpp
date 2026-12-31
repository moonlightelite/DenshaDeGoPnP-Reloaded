// gfx_scene_integration_test.cpp — L1→L3 integration (the byte-exact GFX port).
//
// Verifies the full producer→queue→executor flow:
//   * The L1 scene layer (ALScreenImp::DrawMain, src/graphics/scene.h) walks
//     its priority list and calls each visible object's Draw (vtable+0x70).
//   * The Draw producers emit draw packets into the L3 Recorder
//     (src/graphics/drawlist.h) via the CurrentPacketSink() global.
//   * The L3 Executor consumes the Recorder buffer and dispatches the GL calls
//     to a TraceBackend.
//   * The GL call sequence matches the objects' Draw order (the L1 pass order
//     preserved through the retained queue).
//
// This is the seam the original's "scene passes → packet queue → render thread"
// flow maps to: DrawMain (0x26c564) dispatches, the Recorder retains, the
// Executor (ExecPacketMain 0x393c74) replays.

#include "../src/graphics/scene.h"
#include "../src/graphics/drawlist.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace scene = dgf::gfx::scene;
using namespace dgf::gfx;  // Recorder, Executor, TraceBackend, DrawPacketOpcode

static void expectTrue(bool cond, const char* what) {
    if (!cond) throw std::runtime_error(what);
}

// The L1 object's Draw (vtable+0x70): the packet producer. Emits one DrawArrays
// packet per object (a distinct count per object so the order is checkable),
// then returns 0 (DrawMain enqueues a DefaultJobDrawFunc job).
static int32_t ObjectDraw(scene::ALDraw* self) {
    auto* rec = static_cast<Recorder*>(scene::CurrentPacketSink());
    expectTrue(rec != nullptr, "CurrentPacketSink bound to a Recorder");
    // A distinct count per object (pos16 doubles as an index here) so the
    // replayed GL order reveals the L1 dispatch order.
    uint32_t count = 10u + self->pos16 * 7u;
    rec->addDrawArrays(/*mode=*/0x0004 /*GL_TRIANGLES*/, /*first=*/0, count);
    return 0;
}
static float GetDrawSortPos(scene::ALDraw* self) { (void)self; return 1.0f; }
static void ScreenOnDrawStart(scene::ALScreenImp* self) { (void)self; }
static void OnEnd1(void* self) { (void)self; }
static void OnEnd2(void* self) { (void)self; }

int main() {
    // Build the object vtable (Draw @0x70/4=28, GetDrawSortPos @0x34/4=13).
    const void* objVtbl[0x100 / sizeof(void*)];
    std::memset(objVtbl, 0, sizeof(objVtbl));
    objVtbl[0x34 / 4] = reinterpret_cast<void*>(&GetDrawSortPos);
    objVtbl[0x70 / 4] = reinterpret_cast<void*>(&ObjectDraw);
    const void* screenVtbl[0x100 / sizeof(void*)];
    std::memset(screenVtbl, 0, sizeof(screenVtbl));
    screenVtbl[0x78 / 4] = reinterpret_cast<void*>(&ScreenOnDrawStart);
    const void* endVtbl[0x100 / sizeof(void*)];
    std::memset(endVtbl, 0, sizeof(endVtbl));
    endVtbl[0x74 / 4] = reinterpret_cast<void*>(&OnEnd1);
    endVtbl[0x78 / 4] = reinterpret_cast<void*>(&OnEnd2);

    // Three objects (distinct pos16 -> distinct DrawArrays count).
    std::vector<uint8_t> mem(4096, 0);
    scene::ALDraw* o0 = reinterpret_cast<scene::ALDraw*>(mem.data() + 0);    // sentinel
    scene::ALDraw* o1 = reinterpret_cast<scene::ALDraw*>(mem.data() + 64);
    scene::ALDraw* o2 = reinterpret_cast<scene::ALDraw*>(mem.data() + 128);
    scene::ALDraw* o3 = reinterpret_cast<scene::ALDraw*>(mem.data() + 192);
    scene::ALNode* n1 = reinterpret_cast<scene::ALNode*>(mem.data() + 256);
    scene::ALNode* n2 = reinterpret_cast<scene::ALNode*>(mem.data() + 384);
    scene::ALNode* n3 = reinterpret_cast<scene::ALNode*>(mem.data() + 512);
    for (int i = 0; i < 3; ++i) {
        scene::ALDraw* o = (i == 0) ? o1 : (i == 1) ? o2 : o3;
        o->vtable = objVtbl;
        o->calcFunc = nullptr;
        o->pos16 = static_cast<uint16_t>(i);  // -> count 10, 17, 24
    }
    o1->node = n1; o2->node = n2; o3->node = n3;
    for (scene::ALNode* n : {n1, n2, n3}) {
        n->vtable = nullptr; n->calcArg = nullptr; n->drawMask = 0x1;
    }
    // Priority list: sentinel -> o1 -> o2 -> o3.
    o0->nextPrio = o1; o1->nextPrio = o2; o2->nextPrio = o3; o3->nextPrio = nullptr;

    // Build the screen.
    static scene::ALScreenImp screen;
    std::memset(&screen, 0, sizeof(screen));
    screen.vtable = screenVtbl;
    screen.visibilityMask = 0x1;
    screen.sortCounter1 = 0; screen.sortCounter2 = 0;
    screen.rangeStart = 0; screen.rangeEnd = 0;
    static uint8_t mgrMem[0x134 + sizeof(scene::ALPrioList)];
    scene::ALPrioManager* mgr = reinterpret_cast<scene::ALPrioManager*>(mgrMem);
    mgr->prioList.bottom = o0;
    screen.prioManager = mgr;
    static uint8_t endObj[16];
    *reinterpret_cast<void**>(endObj) = endVtbl;
    screen.onDrawEnd = endObj;

    // Bind the globals.
    static scene::ALScreenImp gScreen; scene::CurrentDrawScreen() = &gScreen;
    static uint32_t gOrder = 0; scene::CurrentDrawOrder() = &gOrder;
    static scene::MaterialState gMat{0, 0}; scene::CurrentMaterialState() = &gMat;

    // The L3 pipeline: Recorder (producer queue) + Executor + TraceBackend.
    Recorder rec;
    scene::CurrentPacketSink() = &rec;  // the L1 Draw producers emit here
    TraceBackend backend;
    Executor exec(backend);

    // Run the L1 scene layer (DrawMain dispatches the three Draws).
    scene::DrawMain(&screen);

    // The Recorder should hold three DrawArrays packets (one per object).
    expectTrue(rec.size() > 0, "the Recorder has packets");

    // Run the L3 Executor over the Recorder buffer.
    const size_t n = exec.run(rec);
    expectTrue(n == 3, "the Executor ran three packets");

    // Verify the GL call sequence: three DrawArrays in the L1 dispatch order
    // (counts 10, 17, 24).
    const auto& calls = backend.calls();
    expectTrue(calls.size() == 3, "three GL calls");
    for (size_t i = 0; i < calls.size(); ++i) {
        expectTrue(calls[i].op == "DrawArrays", "GL call is DrawArrays");
        expectTrue(calls[i].args.size() == 3, "DrawArrays has 3 args");
        const uint32_t wantCount = 10u + i * 7u;  // 10, 17, 24
        expectTrue(calls[i].args[2] == wantCount,
                   "DrawArrays count matches the L1 dispatch order");
    }
    std::printf("[PASS] L1->L3: DrawMain dispatches 3 Draws -> Recorder -> "
                "Executor -> DrawArrays(10,17,24) in order\n");
    return 0;
}
