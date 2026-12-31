// gfx_model_cmd_test.cpp — Tests for the deferred model-draw command queue
// (src/graphics/model_cmd.h): the byte-exact 84-byte DALModelCommand layout and
// the DALModelAdd append-order semantics.
//
// The layout asserts (sizeof + offsetof) lock the field offsets to the original
// (DALModelAdd @ 0x19b35c). The round-trip + order tests prove the queue carries
// the exact command bytes in submission order — the byte-exact contract the L4
// emitters (trRilRend*/BgRend/TdbRend*/PdbRend*) rely on.

#include "../src/graphics/model_cmd.h"
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <stdexcept>

using namespace dgf::gfx;

// ── Layout: 84 bytes, original field offsets ──
static void test_layout() {
    if (sizeof(DALModelCommand) != 84)
        throw std::runtime_error("DALModelCommand != 84 bytes");
    if (offsetof(DALModelCommand, winGroupPtr) != 0x00) throw std::runtime_error("winGroupPtr @0x00");
    if (offsetof(DALModelCommand, modelDataPtr) != 0x04) throw std::runtime_error("modelDataPtr @0x04");
    if (offsetof(DALModelCommand, posX) != 0x08) throw std::runtime_error("posX @0x08");
    if (offsetof(DALModelCommand, posY) != 0x0C) throw std::runtime_error("posY @0x0C");
    if (offsetof(DALModelCommand, posZ) != 0x10) throw std::runtime_error("posZ @0x10");
    if (offsetof(DALModelCommand, _reserved0x14) != 0x14) throw std::runtime_error("gap @0x14");
    if (offsetof(DALModelCommand, scaleX) != 0x18) throw std::runtime_error("scaleX @0x18");
    if (offsetof(DALModelCommand, scaleZ) != 0x20) throw std::runtime_error("scaleZ @0x20");
    if (offsetof(DALModelCommand, _reserved0x24) != 0x24) throw std::runtime_error("gap @0x24");
    if (offsetof(DALModelCommand, quatX) != 0x28) throw std::runtime_error("quatX @0x28");
    if (offsetof(DALModelCommand, quatW) != 0x34) throw std::runtime_error("quatW @0x34");
    if (offsetof(DALModelCommand, colorR) != 0x38) throw std::runtime_error("colorR @0x38");
    if (offsetof(DALModelCommand, colorA) != 0x44) throw std::runtime_error("colorA @0x44");
    if (offsetof(DALModelCommand, flag48) != 0x48) throw std::runtime_error("flag48 @0x48");
    if (offsetof(DALModelCommand, flag4C) != 0x4C) throw std::runtime_error("flag4C @0x4C");
    if (offsetof(DALModelCommand, flag50) != 0x50) throw std::runtime_error("flag50 @0x50");
    if (offsetof(DALModelCommand, flag51) != 0x51) throw std::runtime_error("flag51 @0x51");
    if (offsetof(DALModelCommand, flag52) != 0x52) throw std::runtime_error("flag52 @0x52");
    printf("[PASS] layout: 84 bytes, all field offsets match the original\n");
}

// ── Default-constructed command: reserved words + flags zero ──
static void test_defaults() {
    DALModelCommand c;
    if (c._reserved0x14 != 0 || c._reserved0x24 != 0) throw std::runtime_error("reserved gaps");
    if (c.flag48 != 0 || c.flag4C != 0) throw std::runtime_error("flag48/4C");
    if (c.flag50 != 0 || c.flag51 != 0 || c.flag52 != 0 || c._pad0x53 != 0)
        throw std::runtime_error("flag50/51/52/pad");
    printf("[PASS] defaults: reserved words + flags zero\n");
}

// ── Round-trip: every field survives the append byte-for-byte ──
static void test_add_roundtrip() {
    clearModelCommands();
    DALModelCommand c{};
    c.winGroupPtr = 0x11111111u;
    c.modelDataPtr = 0x22222222u;
    c.posX = 1.5f; c.posY = -2.25f; c.posZ = 3.75f;
    c.scaleX = 1.0f; c.scaleY = 4.0f; c.scaleZ = 2.0f;   // a stretched run
    c.quatX = 0.0f; c.quatY = 0.0f; c.quatZ = 0.7071068f; c.quatW = 0.7071067f;
    c.colorR = 121 * 0.0078125f; c.colorG = 121 * 0.0078125f;
    c.colorB = 38 * 0.0078125f;  c.colorA = 255 * 0.0078125f;
    c.flag48 = 0; c.flag4C = 0;
    c.flag50 = 1;   // scale != identity
    c.flag51 = 1;
    c.flag52 = 0;
    DALModelAdd(c);
    if (modelCommandCount() != 1) throw std::runtime_error("count != 1");
    const DALModelCommand& r = modelCommandList()[0];
    if (std::memcmp(&c, &r, sizeof(DALModelCommand)) != 0)
        throw std::runtime_error("command bytes did not round-trip");
    if (r.winGroupPtr != 0x11111111u || r.modelDataPtr != 0x22222222u)
        throw std::runtime_error("ptr fields");
    if (r.posX != 1.5f || r.posY != -2.25f || r.posZ != 3.75f) throw std::runtime_error("pos");
    if (r.scaleX != 1.0f || r.scaleY != 4.0f || r.scaleZ != 2.0f) throw std::runtime_error("scale");
    if (r.quatZ != 0.7071068f || r.quatW != 0.7071067f) throw std::runtime_error("quat");
    if (r.colorB != 38 * 0.0078125f || r.colorA != 255 * 0.0078125f) throw std::runtime_error("color");
    if (r.flag50 != 1 || r.flag51 != 1 || r.flag52 != 0) throw std::runtime_error("flags");
    printf("[PASS] add round-trip: all 84 command bytes preserved\n");
}

// ── Order: submission order is preserved across appends ──
static void test_add_order() {
    clearModelCommands();
    for (uint32_t i = 0; i < 8; ++i) {
        DALModelCommand c{};
        c.modelDataPtr = 0xA000u + i;
        c.posX = static_cast<float>(i);
        DALModelAdd(c);
    }
    if (modelCommandCount() != 8) throw std::runtime_error("count != 8");
    for (uint32_t i = 0; i < 8; ++i) {
        const DALModelCommand& r = modelCommandList()[i];
        if (r.modelDataPtr != 0xA000u + i) throw std::runtime_error("modelDataPtr order");
        if (r.posX != static_cast<float>(i)) throw std::runtime_error("posX order");
    }
    printf("[PASS] add order: 8 commands in submission order\n");
}

// ── Clear: frame-boundary reset empties the queue ──
static void test_clear() {
    clearModelCommands();
    DALModelCommand c{};
    c.modelDataPtr = 0xBEEF;
    DALModelAdd(c);
    if (modelCommandCount() != 1) throw std::runtime_error("pre-clear count");
    clearModelCommands();
    if (modelCommandCount() != 0) throw std::runtime_error("post-clear count");
    printf("[PASS] clear: queue emptied\n");
}

int main() {
    test_layout();
    test_defaults();
    test_add_roundtrip();
    test_add_order();
    test_clear();
    printf("\nAll gfx_model_cmd tests passed.\n");
    return 0;
}
