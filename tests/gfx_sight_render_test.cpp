// tests/gfx_sight_render_test.cpp — the trRilRendSight (0x206f3c) sight/marker
// dispatcher port test.
//
// The dispatcher walks a SIGHT_TAG array ({railTag, subIndex, flags}, 8 bytes)
// and, per entry, dispatches to the sub-rail renderer (bit 14 clear) or the
// wall renderer (bit 14 set, gated on _WallRendFlag), terminating on bit 15.
// The railTag is NOT dereferenced by the dispatcher (it is passed straight
// through to the seam), so plain 32-bit values round-trip — no mmap needed.
//
// Run: ctest --test-dir build -R gfx_sight_render_test --output-on-failure

#include "../src/graphics/sight_render.h"
#include <cstdarg>
#include <cstdint>
#include <cstdio>

using namespace dgf::gfx;

static int g_fails = 0;
static void check(bool cond, const char* fmt, ...) {
    if (cond) return;
    va_list ap;
    va_start(ap, fmt);
    std::fprintf(stderr, "FAIL: ");
    std::vfprintf(stderr, fmt, ap);
    std::fprintf(stderr, "\n");
    va_end(ap);
    ++g_fails;
}
#define CHECK(cond, ...) check(cond, __VA_ARGS__)

static SIGHT_TAG tag(uint32_t rail, int16_t sub, uint16_t flags) {
    SIGHT_TAG t{}; t.railTag = rail; t.subIndex = sub; t.flags = flags; return t;
}

int main() {
    // ---- Case 1: the full dispatch matrix (wallRendFlag = 1). ----
    // Entry 0: bit 14 clear -> RAIL_SUB.
    // Entry 1: bit 14 set, wall_type = 0x1AB3 -> WALL2 (type 0x1AB3).
    // Entry 2: bit 14 clear, negative subIndex -> RAIL_SUB.
    // Entry 3: bit 15 set (terminator) + bit 14 clear -> the rail path
    //           dispatches FIRST, then the walk stops (per the disassembly:
    //           trRilRendRailSub at 0x206f8a precedes the bit-15 check at
    //           0x206f94).
    {
        SIGHT_TAG arr[4] = {
            tag(0x40001000u, 7, 0x0000u),
            tag(0x40002000u, -3, 0x4000u | 0x1AB3u),
            tag(0x40003000u, -128, 0x0000u),
            tag(0x40004000u, 99, 0x8000u),
        };
        clearSightDispatch();
        trRilRendSight(arr, 1);
        const auto& l = sightDispatchList();
        CHECK(l.size() == 4, "case 1: four dispatches (got %zu)", l.size());
        if (l.size() == 4) {
            CHECK(l[0].kind == SightDispatch::RAIL_SUB, "case 1: entry 0 is RAIL_SUB");
            CHECK(l[0].railTag == 0x40001000u, "case 1: entry 0 railTag (got 0x%X)", l[0].railTag);
            CHECK(l[0].subIndex == 7, "case 1: entry 0 subIndex (got %d)", l[0].subIndex);
            CHECK(l[0].wallType == 0, "case 1: entry 0 wallType is 0");

            CHECK(l[1].kind == SightDispatch::WALL2, "case 1: entry 1 is WALL2");
            CHECK(l[1].railTag == 0x40002000u, "case 1: entry 1 railTag (got 0x%X)", l[1].railTag);
            CHECK(l[1].subIndex == -3, "case 1: entry 1 subIndex (got %d)", l[1].subIndex);
            CHECK(l[1].wallType == 0x1AB3u, "case 1: entry 1 wallType (got 0x%X)", l[1].wallType);

            CHECK(l[2].kind == SightDispatch::RAIL_SUB, "case 1: entry 2 is RAIL_SUB");
            CHECK(l[2].railTag == 0x40003000u, "case 1: entry 2 railTag (got 0x%X)", l[2].railTag);
            CHECK(l[2].subIndex == -128, "case 1: entry 2 subIndex (got %d)", l[2].subIndex);

            CHECK(l[3].kind == SightDispatch::RAIL_SUB, "case 1: entry 3 (terminator) still dispatches on the rail path");
            CHECK(l[3].railTag == 0x40004000u, "case 1: entry 3 railTag (got 0x%X)", l[3].railTag);
            CHECK(l[3].subIndex == 99, "case 1: entry 3 subIndex (got %d)", l[3].subIndex);
        }
    }

    // ---- Case 2: _WallRendFlag = 0 suppresses the wall path (the rail
    //      path is unaffected; the terminator entry still dispatches). ----
    {
        SIGHT_TAG arr[3] = {
            tag(0x40001000u, 7, 0x0000u),
            tag(0x40002000u, -3, 0x4000u | 0x1AB3u),  // suppressed
            tag(0x40004000u, 99, 0x8000u),
        };
        clearSightDispatch();
        trRilRendSight(arr, 0);
        const auto& l = sightDispatchList();
        CHECK(l.size() == 2, "case 2: two dispatches (got %zu)", l.size());
        if (l.size() == 2) {
            CHECK(l[0].kind == SightDispatch::RAIL_SUB, "case 2: entry 0 is RAIL_SUB");
            CHECK(l[0].railTag == 0x40001000u, "case 2: entry 0 railTag");
            CHECK(l[1].kind == SightDispatch::RAIL_SUB, "case 2: entry 2 (terminator) dispatches");
            CHECK(l[1].railTag == 0x40004000u, "case 2: entry 2 railTag (got 0x%X)", l[1].railTag);
        }
    }

    // ---- Case 3: the terminator entry dispatches before the walk stops. ----
    // Rail path (bit 14 clear, bit 15 set): one dispatch, then stop.
    {
        SIGHT_TAG arr[2] = {
            tag(0x40001000u, 7, 0x8000u),
            tag(0x40002000u, 1, 0x0000u),  // never reached
        };
        clearSightDispatch();
        trRilRendSight(arr, 1);
        CHECK(sightDispatchCount() == 1, "case 3: one dispatch (got %zu)", sightDispatchCount());
        if (sightDispatchCount() == 1) {
            const auto& d = sightDispatchList()[0];
            CHECK(d.kind == SightDispatch::RAIL_SUB, "case 3: RAIL_SUB");
            CHECK(d.railTag == 0x40001000u, "case 3: railTag");
        }
    }

    // ---- Case 3b: wall path with _WallRendFlag = 0 -> no dispatch at all. ----
    {
        SIGHT_TAG arr[2] = {
            tag(0x40001000u, 7, 0xC000u),  // bits 14+15, wall path
            tag(0x40002000u, 1, 0x0000u),  // never reached
        };
        clearSightDispatch();
        trRilRendSight(arr, 0);
        CHECK(sightDispatchCount() == 0, "case 3b: no dispatches (got %zu)", sightDispatchCount());
    }

    // ---- Case 4: wall_type is the low 14 bits (bits 14/15 masked out). ----
    {
        SIGHT_TAG arr[2] = {
            tag(0x40001000u, 1, 0xC000u | 0x2000u),  // wall bit + top type bit
            tag(0x40002000u, 1, 0x8000u),
        };
        clearSightDispatch();
        trRilRendSight(arr, 1);
        const auto& l = sightDispatchList();
        CHECK(l.size() == 1, "case 4: one dispatch");
        if (l.size() == 1) {
            CHECK(l[0].kind == SightDispatch::WALL2, "case 4: WALL2");
            CHECK(l[0].wallType == 0x2000u, "case 4: wallType (got 0x%X)", l[0].wallType);
        }
    }

    // ---- Case 5: mixed terminator bits — the walk only stops at bit 15. ----
    // Entry 0: rail. Entry 1: wall (no terminator). Entry 2: rail + terminator.
    {
        SIGHT_TAG arr[3] = {
            tag(0x40001000u, 1, 0x0000u),
            tag(0x40002000u, 2, 0x4000u | 0x0005u),
            tag(0x40003000u, 3, 0x8000u),
        };
        clearSightDispatch();
        trRilRendSight(arr, 1);
        const auto& l = sightDispatchList();
        CHECK(l.size() == 3, "case 5: three dispatches (got %zu)", l.size());
        if (l.size() == 3) {
            CHECK(l[0].kind == SightDispatch::RAIL_SUB, "case 5: 0 RAIL_SUB");
            CHECK(l[1].kind == SightDispatch::WALL2, "case 5: 1 WALL2");
            CHECK(l[1].wallType == 0x0005u, "case 5: 1 wallType (got 0x%X)", l[1].wallType);
            CHECK(l[2].kind == SightDispatch::RAIL_SUB, "case 5: 2 RAIL_SUB (terminator still dispatches)");
        }
    }

    // ---- Case 6: the 1-arg global version (dgf::trRilRendSight) reads the
    //      _WallRendFlag global (gfx::g_wallRendFlag) internally. With the
    //      global = 1 the wall path is taken; with the global = 0 the wall
    //      path is suppressed (the rail path is unaffected). ----
    {
        SIGHT_TAG arr[2] = {
            tag(0x50001000u, 1, 0x0000u),              // rail path (bit 14 clear).
            tag(0x50002000u, 2, 0x4000u | 0x0007u | 0x8000u),  // wall path + terminator (bit 15 set).
        };
        // Global = 1: both the rail and wall paths dispatch.
        dgf::gfx::g_wallRendFlag = 1;
        clearSightDispatch();
        dgf::trRilRendSight(arr);
        const auto& l1 = sightDispatchList();
        CHECK(l1.size() == 2, "case 6: global=1 -> two dispatches (got %zu)", l1.size());
        if (l1.size() == 2) {
            CHECK(l1[0].kind == SightDispatch::RAIL_SUB, "case 6: global=1 0 RAIL_SUB");
            CHECK(l1[1].kind == SightDispatch::WALL2, "case 6: global=1 1 WALL2");
            CHECK(l1[1].wallType == 0x0007u, "case 6: global=1 1 wallType (got 0x%X)", l1[1].wallType);
        }
        // Global = 0: only the rail path dispatches (the wall path is suppressed).
        dgf::gfx::g_wallRendFlag = 0;
        clearSightDispatch();
        dgf::trRilRendSight(arr);
        const auto& l2 = sightDispatchList();
        CHECK(l2.size() == 1, "case 6: global=0 -> one dispatch (got %zu)", l2.size());
        if (l2.size() == 1) {
            CHECK(l2[0].kind == SightDispatch::RAIL_SUB, "case 6: global=0 0 RAIL_SUB (wall suppressed)");
        }
    }

    if (g_fails == 0) {
        std::printf("all sight_render_test checks pass\n");
        return 0;
    }
    std::printf("%d sight_render_test failures\n", g_fails);
    return 1;
}
