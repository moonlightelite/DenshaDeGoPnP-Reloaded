// gfx_object_cmd_test.cpp — Tests for the deferred object-draw command queue
// (src/graphics/object_cmd.h): the byte-exact 112-byte DALObjectCommand layout
// and the DALObjectAdd append-order semantics.
//
// The layout asserts (sizeof + offsetof) lock the field offsets to the original
// (DALObjectAdd @ 0x19b0b8, cross-checked against the __rendobj producer @
// 0x201478 and the DALObjectExecCommand consumer @ 0x19a454). The round-trip +
// order tests prove the queue carries the exact command bytes in submission
// order — the byte-exact contract the L4 object producers (__rendobj) rely on.

#include "../src/graphics/object_cmd.h"
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

using namespace dgf::gfx;

// ── Layout: 112 bytes, original field offsets ──
static void test_layout() {
    if (sizeof(DALObjectCommand) != 112)
        throw std::runtime_error("DALObjectCommand != 112 bytes");
    if (offsetof(DALObjectCommand, objectId) != 0x00) throw std::runtime_error("objectId @0x00");
    if (offsetof(DALObjectCommand, posX) != 0x04) throw std::runtime_error("posX @0x04");
    if (offsetof(DALObjectCommand, posY) != 0x08) throw std::runtime_error("posY @0x08");
    if (offsetof(DALObjectCommand, posZ) != 0x0C) throw std::runtime_error("posZ @0x0C");
    if (offsetof(DALObjectCommand, _reserved0x10) != 0x10) throw std::runtime_error("gap @0x10");
    if (offsetof(DALObjectCommand, scaleX) != 0x14) throw std::runtime_error("scaleX @0x14");
    if (offsetof(DALObjectCommand, scaleZ) != 0x1C) throw std::runtime_error("scaleZ @0x1C");
    if (offsetof(DALObjectCommand, _reserved0x20) != 0x20) throw std::runtime_error("gap @0x20");
    if (offsetof(DALObjectCommand, quatX) != 0x24) throw std::runtime_error("quatX @0x24");
    if (offsetof(DALObjectCommand, quatY) != 0x28) throw std::runtime_error("quatY @0x28");
    if (offsetof(DALObjectCommand, quatZ) != 0x2C) throw std::runtime_error("quatZ @0x2C");
    if (offsetof(DALObjectCommand, quatW) != 0x30) throw std::runtime_error("quatW @0x30");
    if (offsetof(DALObjectCommand, subObjPtr) != 0x34) throw std::runtime_error("subObjPtr @0x34");
    if (offsetof(DALObjectCommand, color0) != 0x38) throw std::runtime_error("color0 @0x38");
    if (offsetof(DALObjectCommand, color1) != 0x3C) throw std::runtime_error("color1 @0x3C");
    if (offsetof(DALObjectCommand, color2) != 0x40) throw std::runtime_error("color2 @0x40");
    if (offsetof(DALObjectCommand, color3) != 0x44) throw std::runtime_error("color3 @0x44");
    if (offsetof(DALObjectCommand, screenPtr) != 0x48) throw std::runtime_error("screenPtr @0x48");
    if (offsetof(DALObjectCommand, drawPrio) != 0x4C) throw std::runtime_error("drawPrio @0x4C");
    if (offsetof(DALObjectCommand, flag50) != 0x50) throw std::runtime_error("flag50 @0x50");
    if (offsetof(DALObjectCommand, visible) != 0x54) throw std::runtime_error("visible @0x54");
    if (offsetof(DALObjectCommand, useScale) != 0x55) throw std::runtime_error("useScale @0x55");
    if (offsetof(DALObjectCommand, texFlag) != 0x56) throw std::runtime_error("texFlag @0x56");
    if (offsetof(DALObjectCommand, active) != 0x57) throw std::runtime_error("active @0x57");
    if (offsetof(DALObjectCommand, flag58) != 0x58) throw std::runtime_error("flag58 @0x58");
    if (offsetof(DALObjectCommand, _reserved0x5C) != 0x5C) throw std::runtime_error("gap @0x5C");
    if (offsetof(DALObjectCommand, light) != 0x60) throw std::runtime_error("light @0x60");
    if (offsetof(DALObjectCommand, uvOffsetX) != 0x64) throw std::runtime_error("uvOffX @0x64");
    if (offsetof(DALObjectCommand, uvOffsetY) != 0x68) throw std::runtime_error("uvOffY @0x68");
    if (offsetof(DALObjectCommand, modeIndex) != 0x6C) throw std::runtime_error("modeIndex @0x6C");
    printf("[PASS] layout: 112 bytes, all field offsets match the original\n");
}

// ── Default-constructed command: every member zero ──
// The default construction is an all-zero baseline (the producer overwrites
// the fields it sets). Verify the WHOLE command is zero, not just the reserved
// words, so any field that loses its zero-init is caught.
static void test_defaults() {
    DALObjectCommand c;
    uint8_t zeros[sizeof(DALObjectCommand)] = {0};
    if (std::memcmp(&c, zeros, sizeof(DALObjectCommand)) != 0)
        throw std::runtime_error("default-constructed command is not all-zero");
    // Explicit spot-checks for readability / diagnostics.
    if (c.objectId != 0) throw std::runtime_error("default objectId != 0");
    if (c.posX != 0.0f || c.quatW != 0.0f || c.color3 != 0.0f)
        throw std::runtime_error("default floats != 0");
    if (c.subObjPtr != 0 || c.screenPtr != 0 || c.modeIndex != 0)
        throw std::runtime_error("default pointers/index != 0");
    if (c.visible != 0 || c.useScale != 0 || c.texFlag != 0 || c.active != 0)
        throw std::runtime_error("default flags != 0");
    printf("[PASS] defaults: all 112 bytes zero\n");
}

// ── Round-trip: every field survives the append byte-for-byte ──
static void test_add_roundtrip() {
    clearObjectCommands();
    DALObjectCommand in;
    in.objectId = 0xA1B2C3D4u;
    in.posX = 1.5f; in.posY = -2.25f; in.posZ = 3.75f;
    in.scaleX = 2.0f; in.scaleY = 0.5f; in.scaleZ = 4.0f;
    in.quatX = 0.1f; in.quatY = 0.2f; in.quatZ = 0.3f; in.quatW = 0.9f;
    in.subObjPtr = 0x00112233u;
    in.color0 = 0.5f; in.color1 = 0.25f; in.color2 = 0.75f; in.color3 = 0.125f;
    in.screenPtr = 0xDEADBEEFu;
    in.drawPrio = -1.0f;
    in.flag50 = 1u;
    in.visible = 1; in.useScale = 1; in.texFlag = 1; in.active = 0;
    in.light = 0.875f;
    in.uvOffsetX = 0.125f; in.uvOffsetY = -0.25f;
    in.modeIndex = 2u;
    DALObjectAdd(in);
    if (objectCommandCount() != 1) throw std::runtime_error("count != 1 after add");
    const DALObjectCommand& out = objectCommandList().front();
    const uint8_t* ib = reinterpret_cast<const uint8_t*>(&in);
    const uint8_t* ob = reinterpret_cast<const uint8_t*>(&out);
    // Every byte of the command must round-trip exactly (the reserved gaps are
    // zero in both, since the default constructor zeroes them).
    for (size_t i = 0; i < sizeof(DALObjectCommand); ++i) {
        if (ib[i] != ob[i])
            throw std::runtime_error(std::string("byte mismatch @ ") + std::to_string(i));
    }
    printf("[PASS] round-trip: all 112 bytes survive the append\n");
}

// ── Order: submission order is preserved across appends ──
static void test_add_order() {
    clearObjectCommands();
    for (uint32_t i = 0; i < 8; ++i) {
        DALObjectCommand c;
        c.objectId = i;
        c.posX = static_cast<float>(i);
        DALObjectAdd(c);
    }
    if (objectCommandCount() != 8) throw std::runtime_error("count != 8 after 8 adds");
    for (size_t i = 0; i < 8; ++i) {
        if (objectCommandList()[i].objectId != i)
            throw std::runtime_error(std::string("order broken at ") + std::to_string(i));
    }
    printf("[PASS] order: 8 appends preserve submission order\n");
}

// ── Clear: frame-boundary reset empties the queue ──
static void test_clear() {
    clearObjectCommands();
    DALObjectCommand c; c.objectId = 42;
    DALObjectAdd(c);
    if (objectCommandCount() != 1) throw std::runtime_error("count != 1 before clear");
    clearObjectCommands();
    if (objectCommandCount() != 0) throw std::runtime_error("count != 0 after clear");
    printf("[PASS] clear: frame-boundary reset empties the queue\n");
}

int main() {
    test_layout();
    test_defaults();
    test_add_roundtrip();
    test_add_order();
    test_clear();
    printf("gfx_object_cmd_test: all pass\n");
    return 0;
}
