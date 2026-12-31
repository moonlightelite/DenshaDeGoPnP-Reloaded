// gfx_dal_screen_test.cpp — Tests for the screen command path
// (src/graphics/dal_screen.h + al_screen.h): the byte-exact DALScreenCommand
// (204 bytes 32-bit; 200 bytes in the 64-bit port with the pointers widened)
// and the DALScreenAdd/ExecCommand consumer (the 8 cases).
//
// The consumer (the decompiled 0x198b34) drives the screen lifecycle through
// the al:: registry: case 0 creates a screen + camera + 4 lights (writing their
// IDs through the command's slots); case 1 destroys a screen; case 3 binds the
// draw (ALDMapScreen = the screen + SetUseDrawBind); cases 6/7 draw the
// screen's attached node on/off. The deep engine calls (camera setup, matrix
// assign, node Draw, screen destroy) are seams — the test binds the ones it
// asserts and leaves the rest no-ops.

#include "../src/graphics/dal_screen.h"
#include "../src/graphics/al_screen.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>

using namespace dgf::gfx;

// The s_nodeDraw seam body (records the attached-node draw flag).
static uint32_t g_nodeDrawNode = 0;
static int g_nodeDrawFlag = -1;
static int g_nodeDrawCalls = 0;
static void fixtureNodeDraw(uint32_t node, int flag) {
    g_nodeDrawNode = node;
    g_nodeDrawFlag = flag;
    g_nodeDrawCalls++;
}

// The command's slot fields are uintptr_t (64-bit); wrap a pointer for them.
static inline uintptr_t P(const void* p) { return reinterpret_cast<uintptr_t>(p); }

// The s_screenDestroy seam body (records the destroy call, no capture).
static int g_screenDestroyCalls = 0;
static void fixtureScreenDestroy(uint32_t id) { (void)id; g_screenDestroyCalls++; }

int main() {
    // ── Layout: key field offsets (arch-aware: 64-bit widens the pointers) ──
#ifdef __LP64__
    constexpr size_t kCamSlot=0x08, kScreen2Id=0x10, kCamArg=0x14, kMatrix=0x18, kOpcode=0x20, kTrans=0x24, kEuler=0x34, kZoom=0x40, kLightSlots=0x48, kUpdaters=0x68, kLightPos=0x98;
#else
    constexpr size_t kCamSlot=0x04, kScreen2Id=0x08, kCamArg=0x0C, kMatrix=0x10, kOpcode=0x14, kTrans=0x18, kEuler=0x28, kZoom=0x34, kLightSlots=0x3C, kUpdaters=0x4C, kLightPos=0x6C;
#endif
    if (offsetof(DALScreenCommand, outScreenSlot) != 0x00) throw std::runtime_error("outScreenSlot @0x00");
    if (offsetof(DALScreenCommand, cameraSlot) != kCamSlot) throw std::runtime_error("cameraSlot offset");
    if (offsetof(DALScreenCommand, screen2Id) != kScreen2Id) throw std::runtime_error("screen2Id offset");
    if (offsetof(DALScreenCommand, cameraArg) != kCamArg) throw std::runtime_error("cameraArg offset");
    if (offsetof(DALScreenCommand, matrixPtr) != kMatrix) throw std::runtime_error("matrixPtr offset");
    if (offsetof(DALScreenCommand, opcode) != kOpcode) throw std::runtime_error("opcode offset");
    if (offsetof(DALScreenCommand, translation) != kTrans) throw std::runtime_error("translation offset");
    if (offsetof(DALScreenCommand, euler) != kEuler) throw std::runtime_error("euler offset");
    if (offsetof(DALScreenCommand, zoom) != kZoom) throw std::runtime_error("zoom offset");
    if (offsetof(DALScreenCommand, lightSlots) != kLightSlots) throw std::runtime_error("lightSlots offset");
    if (offsetof(DALScreenCommand, updaters) != kUpdaters) throw std::runtime_error("updaters offset");
    if (offsetof(DALScreenCommand, lightPos) != kLightPos) throw std::runtime_error("lightPos offset");
    printf("[PASS] layout: key field offsets match the platform\n");

    // ── Case 0 (create): a screen + camera + 4 lights, IDs written ──
    {
        al::resetScreenGlobals();
        clearScreenCommands();
        uint32_t screenId = 0, cameraId = 0;
        uint32_t lightIds[4] = {0, 0, 0, 0};
        uint32_t matrixDst = 0;

        DALScreenCommand c{};
        c.outScreenSlot = P(&screenId);
        c.cameraSlot = P(&cameraId);
        c.cameraArg = 0x55;
        c.matrixPtr = P(&matrixDst);
        c.zoom = 1.0f;
        c.flag1 = 0;
        c.flag2 = 1;
        c.opcode = 0;
        for (int k = 0; k < 4; ++k) c.lightSlots[k] = P(&lightIds[k]);
        DALScreenAdd(c);
        if (screenCommandCount() != 1) throw std::runtime_error("case0: pre count");
        DALScreenExecCommand();

        if (screenId == 0) throw std::runtime_error("case0: screenId should be written");
        if (cameraId == 0) throw std::runtime_error("case0: cameraId should be written");
        if (screenId == cameraId) throw std::runtime_error("case0: screen + camera distinct");
        for (int k = 0; k < 4; ++k)
            if (lightIds[k] == 0) throw std::runtime_error("case0: lightIds should be written");
        // The screen is in the registry + holds the camera + lights.
        al::ALScreenImp* s = al::screenById(screenId);
        if (s == nullptr) throw std::runtime_error("case0: screen should be registered");
        if (s->cameraId != cameraId) throw std::runtime_error("case0: screen->cameraId");
        for (int k = 0; k < 4; ++k)
            if (s->lightIds[k] != lightIds[k]) throw std::runtime_error("case0: screen->lightIds");
        if (screenCommandCount() != 0) throw std::runtime_error("case0: queue should clear");
        printf("[PASS] case0_create: screen + camera + 4 lights created, IDs written\n");
    }

    // ── Case 3 (bind on): ALDMapScreen = the screen + SetUseDrawBind(true) ──
    {
        al::resetScreenGlobals();
        clearScreenCommands();
        const uint32_t screenId = al::createScreen(0);
        // Case 3 reads the screen ID from *outScreenSlot.
        DALScreenCommand c{};
        c.outScreenSlot = P(&screenId);
        c.opcode = 3;
        DALScreenAdd(c);
        DALScreenExecCommand();
        al::ALScreenImp* s = al::screenById(screenId);
        if (s == nullptr) throw std::runtime_error("case3: screen registered");
        if (!s->useDrawBind) throw std::runtime_error("case3: useDrawBind should be true");
        if (al::dMapScreen() != s) throw std::runtime_error("case3: ALDMapScreen should be the screen");
        printf("[PASS] case3_bind: ALDMapScreen set + useDrawBind\n");
    }

    // ── Cases 6/7 (node on / node off): the attached node is drawn ──
    {
        al::resetScreenGlobals();
        clearScreenCommands();
        g_nodeDrawCalls = 0; g_nodeDrawFlag = -1; g_nodeDrawNode = 0;
        al::s_nodeDraw = fixtureNodeDraw;
        const uint32_t screenId = al::createScreen(0);
        al::ALScreenImp* s = al::screenById(screenId);
        s->attachedNode = 0x77;
        al::dMapScreen() = s;
        // Case 6: node on (flag 1).
        {
            DALScreenCommand c{};
            c.opcode = 6;
            DALScreenAdd(c);
            DALScreenExecCommand();
            if (g_nodeDrawCalls != 1) throw std::runtime_error("case6: node draw not called");
            if (g_nodeDrawNode != 0x77) throw std::runtime_error("case6: wrong node");
            if (g_nodeDrawFlag != 1) throw std::runtime_error("case6: flag should be 1");
        }
        // Case 7: node off (flag 0).
        {
            clearScreenCommands();
            g_nodeDrawCalls = 0;
            DALScreenCommand c{};
            c.opcode = 7;
            DALScreenAdd(c);
            DALScreenExecCommand();
            if (g_nodeDrawCalls != 1) throw std::runtime_error("case7: node draw not called");
            if (g_nodeDrawFlag != 0) throw std::runtime_error("case7: flag should be 0");
        }
        al::s_nodeDraw = nullptr;
        printf("[PASS] case6/7_node_on_off: attached node drawn (flag 1 / 0)\n");
    }

    // ── Case 1 (destroy): the screen is destroyed + ALDMapScreen cleared ──
    {
        al::resetScreenGlobals();
        clearScreenCommands();
        const uint32_t screenId = al::createScreen(0);
        al::ALScreenImp* s = al::screenById(screenId);
        al::dMapScreen() = s;  // ALDMapScreen points at the screen being destroyed
        g_screenDestroyCalls = 0;
        al::s_screenDestroy = fixtureScreenDestroy;
        DALScreenCommand c{};
        c.screen2Id = screenId;
        c.opcode = 1;
        DALScreenAdd(c);
        DALScreenExecCommand();
        if (g_screenDestroyCalls != 1) throw std::runtime_error("case1: screen destroy not called");
        if (al::dMapScreen() != nullptr)
            throw std::runtime_error("case1: ALDMapScreen should be cleared");
        al::s_screenDestroy = nullptr;
        printf("[PASS] case1_destroy: screen destroyed + ALDMapScreen cleared\n");
    }

    al::resetScreenGlobals();
    printf("\nAll gfx_dal_screen tests passed.\n");
    return 0;
}
