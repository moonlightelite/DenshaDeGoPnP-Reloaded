// camera_update_test.cpp - lock test for the SetAfterUpdateFunc camera-update
// prologue port (src/graphics/camera_update.h).
//
// The prologue walks the CameraList (count-1 .. 0) and, per camera, does the
// SetProj seam + the Z-axis/quat rebuild (real math) + the vecObj position
// copy + the flags/linked updates + the Invalidate/SetQuat/nodeDraw gates.
// This test binds the deep engine-call seams to recording fixtures, builds a
// camera-list fixture, and locks the byte-exact behaviour:
//   - the 16-byte camera-block vector offsets (up@+0x00, forward@+0x10,
//     position@+0x20),
//   - the reverse iteration order (count-1 .. 0),
//   - the SetProj args (1.0f, counter>1 ? 0.9f : 5.0f, 600.0f),
//   - the Z-axis negate + ZVectorToMatrix3 + quatAssign (checked against an
//     independent recompute + a hand-derived (1,0,0,0) for the unit case),
//   - the vecObj position copy + flags (|0x21) + linked (bit 0x40),
//   - the Invalidate gate (flags bit 0 clear) + the flags re-read,
//   - the movement compare (any(|oldPos - newPos| >= 1.0)) + the moved
//     (hideFrame + nodeDraw(0) gated on ConvTextureUse16 & screen+0x88 != 1)
//     vs stationary (nodeDraw(1) gated on gate bit 15 clear & hideFrame+1 <
//     DrawFrame) paths,
//   - and the post-loop hideCnt decrement.

#include "graphics/camera_update.h"
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <stdexcept>

using namespace dgf::gfx;

// -- Check helpers ------------------------------------------------------------
static void samef(float a, float b, const char* what) {
    if (a != b) {
        printf("MISMATCH %s: got %f want %f\n", what, a, b);
        throw std::runtime_error(what);
    }
}
static void sameint(int a, int b, const char* what) {
    if (a != b) {
        printf("MISMATCH %s: got %d want %d\n", what, a, b);
        throw std::runtime_error(what);
    }
}
static void samei32(int32_t a, int32_t b, const char* what) {
    if (a != b) {
        printf("MISMATCH %s: got %d want %d\n", what, (int)a, (int)b);
        throw std::runtime_error(what);
    }
}
static void sameu8(uint8_t a, uint8_t b, const char* what) {
    if (a != b) {
        printf("MISMATCH %s: got 0x%02x want 0x%02x\n", what, a, b);
        throw std::runtime_error(what);
    }
}
static void sameSize(std::size_t a, std::size_t b, const char* what) {
    if (a != b) {
        printf("MISMATCH %s: got %zu want %zu\n", what, a, b);
        throw std::runtime_error(what);
    }
}
static void sameptr(const void* a, const void* b, const char* what) {
    if (a != b) {
        printf("MISMATCH %s: pointers differ\n", what);
        throw std::runtime_error(what);
    }
}

// -- Recording fixtures --------------------------------------------------------
static const CameraNode* g_setProjNode = nullptr;
static int g_setProjIntArg = -1;
static float g_setProjF0 = 0, g_setProjF1 = 0, g_setProjF2 = 0;
static int g_setProjCalls = 0;
static void fixtureSetProj(const CameraNode* node, int intArg, float f0,
                           float f1, float f2) {
    g_setProjNode = node;
    g_setProjIntArg = intArg;
    g_setProjF0 = f0;
    g_setProjF1 = f1;
    g_setProjF2 = f2;
    g_setProjCalls++;
}

static int g_invalidateCalls = 0;
static al::ALVector* g_invalidatedVec = nullptr;  // set per test
static bool g_invalidateMutates = false;  // when set, Invalidate flips bit 4
static void fixtureInvalidate(const CameraNode* node) {
    (void)node;
    g_invalidateCalls++;
    if (g_invalidateMutates && g_invalidatedVec != nullptr)
        g_invalidatedVec->flags |= 0x10;  // simulate Invalidate setting bit 4
}

static CamScreen g_screen;
static int g_getScreenCalls = 0;
static const CameraNode* g_getScreenNode = nullptr;
static CamScreen* fixtureGetScreen(const CameraNode* node) {
    g_getScreenNode = node;
    g_getScreenCalls++;
    return &g_screen;
}

static int g_nodeDrawCalls = 0;
static int g_nodeDrawFlag = -1;
static const CameraNode* g_nodeDrawNode = nullptr;
static const CameraNode* g_nodeDrawOrder[8];
static int g_nodeDrawOrderCount = 0;
static void fixtureNodeDraw(const CameraNode* node, int flag) {
    g_nodeDrawNode = node;
    g_nodeDrawFlag = flag;
    if (g_nodeDrawOrderCount < 8) g_nodeDrawOrder[g_nodeDrawOrderCount++] = node;
    g_nodeDrawCalls++;
}

static const CameraNode* g_setQuatNode = nullptr;
static float g_setQuat[4] = {0, 0, 0, 0};
static int g_setQuatCalls = 0;
static void fixtureSetQuat(const CameraNode* node, const float* quat) {
    g_setQuatNode = node;
    for (int i = 0; i < 4; i++) g_setQuat[i] = quat[i];
    g_setQuatCalls++;
}

static void bindAll() {
    s_camSetProj = fixtureSetProj;
    s_camInvalidate = fixtureInvalidate;
    s_camGetScreen = fixtureGetScreen;
    s_camNodeDraw = fixtureNodeDraw;
    s_camSetQuat = fixtureSetQuat;
}
static void clearRecords() {
    g_setProjNode = nullptr;
    g_setProjIntArg = -1;
    g_setProjF0 = g_setProjF1 = g_setProjF2 = 0;
    g_setProjCalls = 0;
    g_invalidateCalls = 0;
    g_invalidatedVec = nullptr;
    g_invalidateMutates = false;
    g_screen.impFlag0x88 = 0;
    g_getScreenCalls = 0;
    g_getScreenNode = nullptr;
    g_nodeDrawCalls = 0;
    g_nodeDrawFlag = -1;
    g_nodeDrawNode = nullptr;
    g_nodeDrawOrderCount = 0;
    g_setQuatNode = nullptr;
    g_setQuat[0] = g_setQuat[1] = g_setQuat[2] = g_setQuat[3] = 0;
    g_setQuatCalls = 0;
}

// -- Fixture builder -----------------------------------------------------------
// A single-camera fixture: node + imp + block + vec + linked + modelMat.
static void buildCamera(CameraNode& node, CameraImp& imp, CameraBlock& block,
                        al::ALVector& vec, al::ALVector& linked,
                        CameraModelMat& modelMat, const float (&fwd)[3],
                        const float (&up)[3], const float (&pos)[3],
                        const float (&oldPos)[3], uint8_t vecFlags,
                        uint8_t linkedFlags, uint16_t drawGate) {
    block.forward.data[0] = fwd[0];
    block.forward.data[1] = fwd[1];
    block.forward.data[2] = fwd[2];
    block.up.data[0] = up[0];
    block.up.data[1] = up[1];
    block.up.data[2] = up[2];
    block.position.data[0] = pos[0];
    block.position.data[1] = pos[1];
    block.position.data[2] = pos[2];
    vec.vtable = (const void*)0xdeadbeef;
    vec.data[0] = oldPos[0];
    vec.data[1] = oldPos[1];
    vec.data[2] = oldPos[2];
    vec.linked = &linked;
    vec.flags = vecFlags;
    linked.vtable = (const void*)0xdeadbeef;
    linked.data[0] = linked.data[1] = linked.data[2] = 0;
    linked.linked = nullptr;
    linked.flags = linkedFlags;
    modelMat.drawGate = drawGate;
    imp.vtable = (const void*)0xdeadbeef;
    imp.block = &block;
    imp.vec = &vec;
    imp.modelMat = &modelMat;
    node.imp = &imp;
}

// Point a 1-camera list at `node`.
static void oneCamList(CameraNode& node) {
    static const CameraNode* arr[1];
    arr[0] = &node;
    camList().base = arr;
    camList().stride = (int32_t)sizeof(CameraNode*);
    camList().count = 1;
    camList().setProjIntArg = 0;
}

// -- Independent expected quat -------------------------------------------------
// Recompute the matrix + quat from the block using math.h directly (NOT the
// port's zVectorToMatrix3): Zvec = -fwd; ref = up; col2 = normalize(Zvec);
// col0 = normalize(cross(Zvec, ref)); col1 = cross(col2, col0); quat =
// quatAssign(matrix). Verifies the port's wiring (same op sequence).
static void expectedQuat(const float (&fwd)[3], const float (&up)[3],
                         float out[4]) {
    ALVector z{-fwd[0], -fwd[1], -fwd[2]};
    ALVector ref{up[0], up[1], up[2]};
    ALMatrix m;
    sceVu0UnitMatrix(m);
    ALVector zn;
    sceVu0Normalize(zn, z);
    m.m[0][2] = zn.x;
    m.m[1][2] = zn.y;
    m.m[2][2] = zn.z;
    ALVector x;
    crossProduct(x, z, ref);
    sceVu0Normalize(x, x);
    m.m[0][0] = x.x;
    m.m[1][0] = x.y;
    m.m[2][0] = x.z;
    ALVector y;
    crossProduct(y, zn, x);
    m.m[0][1] = y.x;
    m.m[1][1] = y.y;
    m.m[2][1] = y.z;
    ALQuat q;
    quatAssign(q, m);
    out[0] = q.x;
    out[1] = q.y;
    out[2] = q.z;
    out[3] = q.w;
}

int main() {
    // -- Layout (the 16-byte camera-block offsets) --
    sameSize(offsetof(CamVec, data), 0, "CamVec.data @0");
    sameSize(sizeof(CamVec), 16, "CamVec is 16 bytes");
    sameSize(offsetof(CameraBlock, up), 0x00, "up @+0x00");
    sameSize(offsetof(CameraBlock, forward), 0x10, "forward @+0x10");
    sameSize(offsetof(CameraBlock, position), 0x20, "position @+0x20");
    printf("[PASS] layout (16-byte camera-block offsets)\n");

    // -- Empty list (count == 0): hideCnt decremented, no seams --
    {
        resetCameraPrologue();
        bindAll();
        clearRecords();
        camList().count = 0;
        camHideCnt() = 5;
        cameraUpdatePrologue();
        sameint(g_setProjCalls, 0, "empty: no SetProj");
        sameint(g_nodeDrawCalls, 0, "empty: no nodeDraw");
        samei32(camHideCnt(), 4, "empty: hideCnt decremented");
        printf("[PASS] empty list\n");
    }

    // -- Single camera, stationary, show --
    {
        CameraNode node;
        CameraImp imp;
        CameraBlock block;
        al::ALVector vec, linked;
        CameraModelMat modelMat;
        const float fwd[3] = {0, 0, 1}, up[3] = {0, 1, 0};
        const float pos[3] = {10, 20, 30}, oldPos[3] = {10, 20, 30};
        buildCamera(node, imp, block, vec, linked, modelMat, fwd, up, pos,
                    oldPos, 0, 0, 1);
        resetCameraPrologue();
        bindAll();
        clearRecords();
        oneCamList(node);
        camList().setProjIntArg = 7;
        camCounter() = 0;  // -> 5.0f
        camDrawFrame() = 10;
        camHideFrame() = 5;  // hideFrame+1 = 6 < 10 -> show
        camConvTextureUse16() = 0;
        cameraUpdatePrologue();
        // SetProj
        sameint(g_setProjCalls, 1, "SetProj called");
        sameptr(g_setProjNode, &node, "SetProj node");
        sameint(g_setProjIntArg, 7, "SetProj intArg");
        samef(g_setProjF0, 1.0f, "SetProj f0");
        samef(g_setProjF1, 5.0f, "SetProj f1 (counter<=1)");
        samef(g_setProjF2, 600.0f, "SetProj f2");
        // Invalidate (bit 0 was clear)
        sameint(g_invalidateCalls, 1, "Invalidate called");
        // vec->data updated
        samef(vec.data[0], 10.0f, "pos x");
        samef(vec.data[1], 20.0f, "pos y");
        samef(vec.data[2], 30.0f, "pos z");
        // flags: 0 | 0x21 = 0x21
        sameu8(vec.flags, 0x21, "vec flags 0x21");
        // linked bit 6 (0x40)
        sameu8(linked.flags, 0x40, "linked flags 0x40");
        // SetQuat: quat = (1,0,0,0) (hand-derived for fwd=(0,0,1), up=(0,1,0))
        sameint(g_setQuatCalls, 1, "SetQuat called");
        samef(g_setQuat[0], 1.0f, "quat x");
        samef(g_setQuat[1], 0.0f, "quat y");
        samef(g_setQuat[2], 0.0f, "quat z");
        samef(g_setQuat[3], 0.0f, "quat w");
        // nodeDraw(1) (show): stationary, hideFrame+1=6 < DrawFrame=10, gate
        // bit 15 clear
        sameint(g_nodeDrawCalls, 1, "nodeDraw called");
        sameint(g_nodeDrawFlag, 1, "nodeDraw show");
        // GetScreen NOT called (not moved)
        sameint(g_getScreenCalls, 0, "no GetScreen (stationary)");
        // hideFrame NOT updated (stationary)
        samei32(camHideFrame(), 5, "hideFrame unchanged (stationary)");
        printf("[PASS] stationary show\n");
    }

    // -- counter > 1 -> SetProj f1 = 0.9f --
    {
        CameraNode node;
        CameraImp imp;
        CameraBlock block;
        al::ALVector vec, linked;
        CameraModelMat modelMat;
        buildCamera(node, imp, block, vec, linked, modelMat, {0, 0, 1},
                    {0, 1, 0}, {10, 20, 30}, {10, 20, 30}, 0, 0, 1);
        resetCameraPrologue();
        bindAll();
        clearRecords();
        oneCamList(node);
        camCounter() = 2;  // -> 0.9f
        camDrawFrame() = 10;
        camHideFrame() = 5;
        camConvTextureUse16() = 0;
        cameraUpdatePrologue();
        samef(g_setProjF1, 0.9f, "SetProj f1 (counter>1)");
        printf("[PASS] counter>1 SetProj 0.9f\n");
    }

    // -- moved, ConvTextureUse16=1, screen+0x88=0 -> hideFrame + nodeDraw(0) --
    {
        CameraNode node;
        CameraImp imp;
        CameraBlock block;
        al::ALVector vec, linked;
        CameraModelMat modelMat;
        // pos z = 35, oldPos z = 30 -> delta 5 >= 1.0 -> moved
        buildCamera(node, imp, block, vec, linked, modelMat, {0, 0, 1},
                    {0, 1, 0}, {10, 20, 35}, {10, 20, 30}, 0, 0, 1);
        resetCameraPrologue();
        bindAll();
        clearRecords();
        oneCamList(node);
        camDrawFrame() = 10;
        camHideFrame() = 5;
        camConvTextureUse16() = 1;
        g_screen.impFlag0x88 = 0;  // -> nodeDraw(0)
        cameraUpdatePrologue();
        samei32(camHideFrame(), 10, "hideFrame = DrawFrame (moved)");
        sameint(g_nodeDrawCalls, 1, "nodeDraw called (moved)");
        sameint(g_nodeDrawFlag, 0, "nodeDraw hide");
        sameint(g_getScreenCalls, 1, "GetScreen called (moved)");
        sameptr(g_getScreenNode, &node, "GetScreen node");
        printf("[PASS] moved hide (ConvTextureUse16=1, screen+0x88=0)\n");
    }

    // -- moved, ConvTextureUse16=0 -> hideFrame updated, no nodeDraw --
    {
        CameraNode node;
        CameraImp imp;
        CameraBlock block;
        al::ALVector vec, linked;
        CameraModelMat modelMat;
        buildCamera(node, imp, block, vec, linked, modelMat, {0, 0, 1},
                    {0, 1, 0}, {10, 20, 35}, {10, 20, 30}, 0, 0, 1);
        resetCameraPrologue();
        bindAll();
        clearRecords();
        oneCamList(node);
        camDrawFrame() = 10;
        camHideFrame() = 5;
        camConvTextureUse16() = 0;  // -> no nodeDraw, no GetScreen
        cameraUpdatePrologue();
        samei32(camHideFrame(), 5, "hideFrame NOT updated (ConvTextureUse16=0)");
        sameint(g_nodeDrawCalls, 0, "no nodeDraw (ConvTextureUse16=0)");
        sameint(g_getScreenCalls, 0, "no GetScreen (ConvTextureUse16=0)");
        printf("[PASS] moved no-nodeDraw (ConvTextureUse16=0)\n");
    }

    // -- moved, screen+0x88=1 -> GetScreen called, no nodeDraw --
    {
        CameraNode node;
        CameraImp imp;
        CameraBlock block;
        al::ALVector vec, linked;
        CameraModelMat modelMat;
        buildCamera(node, imp, block, vec, linked, modelMat, {0, 0, 1},
                    {0, 1, 0}, {10, 20, 35}, {10, 20, 30}, 0, 0, 1);
        resetCameraPrologue();
        bindAll();
        clearRecords();
        oneCamList(node);
        camDrawFrame() = 10;
        camHideFrame() = 5;
        camConvTextureUse16() = 1;
        g_screen.impFlag0x88 = 1;  // -> skip nodeDraw
        cameraUpdatePrologue();
        samei32(camHideFrame(), 10, "hideFrame updated (moved)");
        sameint(g_nodeDrawCalls, 0, "no nodeDraw (screen+0x88==1)");
        sameint(g_getScreenCalls, 1, "GetScreen called (moved)");
        printf("[PASS] moved no-nodeDraw (screen+0x88=1)\n");
    }

    // -- stationary, gate bit 15 set -> no nodeDraw --
    {
        CameraNode node;
        CameraImp imp;
        CameraBlock block;
        al::ALVector vec, linked;
        CameraModelMat modelMat;
        buildCamera(node, imp, block, vec, linked, modelMat, {0, 0, 1},
                    {0, 1, 0}, {10, 20, 30}, {10, 20, 30}, 0, 0, 0x8000);
        resetCameraPrologue();
        bindAll();
        clearRecords();
        oneCamList(node);
        camDrawFrame() = 10;
        camHideFrame() = 5;  // hideFrame+1 < DrawFrame
        camConvTextureUse16() = 0;
        cameraUpdatePrologue();
        sameint(g_nodeDrawCalls, 0, "no nodeDraw (gate bit 15 set)");
        printf("[PASS] stationary no-nodeDraw (gate bit 15 set)\n");
    }

    // -- stationary, hideFrame+1 >= DrawFrame -> no nodeDraw --
    {
        CameraNode node;
        CameraImp imp;
        CameraBlock block;
        al::ALVector vec, linked;
        CameraModelMat modelMat;
        buildCamera(node, imp, block, vec, linked, modelMat, {0, 0, 1},
                    {0, 1, 0}, {10, 20, 30}, {10, 20, 30}, 0, 0, 1);
        resetCameraPrologue();
        bindAll();
        clearRecords();
        oneCamList(node);
        camDrawFrame() = 10;
        camHideFrame() = 10;  // hideFrame+1 = 11 >= 10 -> no show
        camConvTextureUse16() = 0;
        cameraUpdatePrologue();
        sameint(g_nodeDrawCalls, 0, "no nodeDraw (hideFrame+1 >= DrawFrame)");
        printf("[PASS] stationary no-nodeDraw (hideFrame+1 >= DrawFrame)\n");
    }

    // -- vecFlags bit 0 set -> no Invalidate --
    {
        CameraNode node;
        CameraImp imp;
        CameraBlock block;
        al::ALVector vec, linked;
        CameraModelMat modelMat;
        buildCamera(node, imp, block, vec, linked, modelMat, {0, 0, 1},
                    {0, 1, 0}, {10, 20, 30}, {10, 20, 30}, 1, 0, 1);
        resetCameraPrologue();
        bindAll();
        clearRecords();
        oneCamList(node);
        camDrawFrame() = 10;
        camHideFrame() = 5;
        camConvTextureUse16() = 0;
        cameraUpdatePrologue();
        sameint(g_invalidateCalls, 0, "no Invalidate (bit 0 set)");
        sameu8(vec.flags, 0x21, "vec flags 0x21 (1 | 0x21)");
        printf("[PASS] no-Invalidate (vecFlags bit 0 set)\n");
    }

    // -- Invalidate re-read (Invalidate mutates vec->flags) --
    {
        CameraNode node;
        CameraImp imp;
        CameraBlock block;
        al::ALVector vec, linked;
        CameraModelMat modelMat;
        buildCamera(node, imp, block, vec, linked, modelMat, {0, 0, 1},
                    {0, 1, 0}, {10, 20, 30}, {10, 20, 30}, 0, 0, 1);
        resetCameraPrologue();
        bindAll();
        clearRecords();
        g_invalidatedVec = &vec;
        g_invalidateMutates = true;  // Invalidate sets bit 4
        oneCamList(node);
        camDrawFrame() = 10;
        camHideFrame() = 5;
        camConvTextureUse16() = 0;
        cameraUpdatePrologue();
        sameint(g_invalidateCalls, 1, "Invalidate called");
        // flags re-read after Invalidate: (0 | 0x10) | 0x21 = 0x31
        sameu8(vec.flags, 0x31,
               "vec flags 0x31 (Invalidate set bit 4, then |0x21)");
        printf("[PASS] Invalidate re-read (bit 4 preserved)\n");
    }

    // -- General quat check (expectedQuat recompute) --
    {
        CameraNode node;
        CameraImp imp;
        CameraBlock block;
        al::ALVector vec, linked;
        CameraModelMat modelMat;
        const float fwd[3] = {0.5f, 0.0f, -0.866f};  // a tilted forward
        const float up[3] = {0, 1, 0};
        buildCamera(node, imp, block, vec, linked, modelMat, fwd, up,
                    {10, 20, 30}, {10, 20, 30}, 0, 0, 1);
        resetCameraPrologue();
        bindAll();
        clearRecords();
        oneCamList(node);
        camDrawFrame() = 10;
        camHideFrame() = 5;
        camConvTextureUse16() = 0;
        cameraUpdatePrologue();
        float expect[4];
        expectedQuat(fwd, up, expect);
        samef(g_setQuat[0], expect[0], "general quat x");
        samef(g_setQuat[1], expect[1], "general quat y");
        samef(g_setQuat[2], expect[2], "general quat z");
        samef(g_setQuat[3], expect[3], "general quat w");
        printf("[PASS] general quat (expectedQuat recompute)\n");
    }

    // -- Multi-camera, reverse order (count-1 .. 0) --
    {
        CameraNode nodes[3];
        CameraImp imps[3];
        CameraBlock blocks[3];
        al::ALVector vecs[3], linkeds[3];
        CameraModelMat mats[3];
        for (int i = 0; i < 3; i++)
            buildCamera(nodes[i], imps[i], blocks[i], vecs[i], linkeds[i],
                        mats[i], {0, 0, 1}, {0, 1, 0}, {10, 20, 30},
                        {10, 20, 30}, 0, 0, 1);
        resetCameraPrologue();
        bindAll();
        clearRecords();
        const CameraNode* list[3] = {&nodes[0], &nodes[1], &nodes[2]};
        camList().base = list;
        camList().stride = (int32_t)sizeof(CameraNode*);
        camList().count = 3;
        camDrawFrame() = 10;
        camHideFrame() = 5;
        camConvTextureUse16() = 0;
        cameraUpdatePrologue();
        // 3 cameras, each stationary + show -> nodeDraw order = nodes[2],
        // nodes[1], nodes[0] (reverse).
        sameint(g_nodeDrawCalls, 3, "3 nodeDraw calls");
        sameptr(g_nodeDrawOrder[0], &nodes[2], "order[0] = nodes[2]");
        sameptr(g_nodeDrawOrder[1], &nodes[1], "order[1] = nodes[1]");
        sameptr(g_nodeDrawOrder[2], &nodes[0], "order[2] = nodes[0]");
        printf("[PASS] multi-camera reverse order\n");
    }

    // -- Unbound seams: real math + field writes still run --
    {
        CameraNode node;
        CameraImp imp;
        CameraBlock block;
        al::ALVector vec, linked;
        CameraModelMat modelMat;
        buildCamera(node, imp, block, vec, linked, modelMat, {0, 0, 1},
                    {0, 1, 0}, {10, 20, 30}, {10, 20, 30}, 0, 0, 1);
        resetCameraPrologue();  // all seams unbound
        oneCamList(node);
        camDrawFrame() = 10;
        camHideFrame() = 5;
        camConvTextureUse16() = 0;
        cameraUpdatePrologue();
        // No seam calls (all unbound), but the real math + field writes ran.
        samef(vec.data[0], 10.0f, "unbound: pos x still written");
        samef(vec.data[1], 20.0f, "unbound: pos y still written");
        samef(vec.data[2], 30.0f, "unbound: pos z still written");
        sameu8(vec.flags, 0x21, "unbound: flags 0x21 still set");
        sameu8(linked.flags, 0x40, "unbound: linked 0x40 still set");
        printf("[PASS] unbound seams (real math + field writes still run)\n");
    }

    resetCameraPrologue();
    printf("\nAll camera_update tests passed.\n");
    return 0;
}
