// dump_draw_layout.cpp — prints the exact LegacyDrawPacketWriter record layout
// for each Draw test case, so the byte-exact expectations can be read off
// directly instead of hand-computed. Build & run standalone.
#include "../src/render/draw_packet.h"
#include "../src/graphics/draw_vertex_list.h"
#include <cstdint>
#include <cstdio>

using namespace dgf;

static size_t recSize(uint16_t op) {
    switch (op) {
        case 0x02: case 0x03: return 0x08;
        case 0x0f: case 0x1b: case 0x1c: return 0x0c;
        case 0x11: case 0x30: case 0x34: return 0x10;
        case 0x31: case 0x33: return 0x14;
        case 0x13: case 0x32: return 0x18;
        case 0x38: return 0x2c;
        case 0x37: return 0x48;
        default: return 0;
    }
}

static void dump(const char* name, const gfx::DrawInputs& in) {
    LegacyDrawPacketWriter w;
    gfx::Draw(in, w);
    const uint8_t* b = w.buffer();
    uint32_t cur = w.cursor();
    printf("%-6s cursor=0x%02x |", name, cur);
    for (uint32_t off = 0; off < cur; ) {
        uint16_t op = (uint16_t)(b[off] | (b[off + 1] << 8));
        size_t sz = recSize(op);
        if (sz == 0) { printf(" 0x%02x:unk(op=0x%02x)", off, op); off += 2; continue; }
        printf(" 0x%02x:0x%02x", off, op);
        off += (uint32_t)sz;
    }
    printf("\n");
}

int main() {
    gfx::DrawInputs in;
    in.entryBase = 0x1000; in.matBase = 0x2000; in.uniformBase = 0x3000;
    in.thisPlus0xd9 = 1; in.thisPlus0x5a = 1;

    // Case 8
    gfx::DrawInputs c8 = in;
    c8.thisPlus0x1b = 1; c8.thisPlus0x40 = 0x5000; c8.thisPlus0x2c = 0; c8.uvType = 0x37;
    dump("Case8", c8);

    // Case 9
    gfx::DrawInputs c9 = in;
    c9.swFlag0x88 = (1u << 1); c9.thisPlus0x1b = 0; c9.thisPlus0x44 = 0;
    dump("Case9", c9);

    // Case 10
    gfx::DrawInputs c10 = in;
    c10.swFlag0x88 = (1u << 3); c10.thisPlus0x1b = 0; c10.thisPlus0x50 = 0;
    dump("Case10", c10);

    // Case 10a
    gfx::DrawInputs c10a = in;
    c10a.swFlag0x88 = (1u << 1); c10a.thisPlus0x1b = 1;
    c10a.thisPlus0x44 = 0x6000; c10a.thisPlus0x2d = 5; c10a.thisPlus0x38 = 3;
    dump("Case10a", c10a);

    // Case 10b
    gfx::DrawInputs c10b = in;
    c10b.swFlag0x88 = 0; c10b.thisPlus0x1b = 1;
    c10b.thisPlus0x50 = 0x8000; c10b.thisPlus0x2e = 7; c10b.thisPlus0x39 = 2;
    dump("Case10b", c10b);

    // Case 10c
    gfx::DrawInputs c10c = in;
    c10c.swFlag0x88 = (1u << 1); c10c.thisPlus0x1b = 1;
    c10c.thisPlus0x44 = 0x6000; c10c.thisPlus0x2d = 4; c10c.thisPlus0x38 = 3;
    dump("Case10c", c10c);

    // Case 11
    gfx::DrawInputs c11 = in;
    c11.swFlag0x88 = (1u << 2); c11.thisPlus0x1b = 0;
    dump("Case11", c11);

    // Case 16
    gfx::DrawInputs c16 = in;
    c16.swFlag0x88 = (1u << 1) | (1u << 3); c16.thisPlus0x1b = 0;
    c16.thisPlus0x44 = 0x6000; c16.thisPlus0x54 = 0x6400; c16.thisPlus0x50 = 0x6800;
    c16.thisPlus0xb0 = 0x5000; c16.thisPlus0x34 = 0xfc; c16.thisPlus0x36 = 0x24;
    c16.thisPlus0x35 = 0x08; c16.thisPlus0xd4 = 0x07;
    dump("Case16", c16);

    // Case 17 (fog-only gate passes → sp8=1)
    gfx::DrawInputs c17 = in;
    c17.thisPlus0xd9 = 0; c17.statePlus0x184 = 1; c17.indexBuffer = 0xBEEF;
    c17.drawBind20Plus0xc = 1.0f; c17.thisPlus0x1b = 0;
    dump("Case17", c17);

    // Case 18
    gfx::DrawInputs c18 = in;
    c18.swFlag0x88 = (1u << 1) | (1u << 2); c18.thisPlus0x1b = 1;
    c18.thisPlus0x44 = 0; c18.thisPlus0x54 = 0;
    dump("Case18", c18);

    return 0;
}
