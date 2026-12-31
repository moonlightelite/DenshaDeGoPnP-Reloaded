// tests/pdb_rend_model_win_test.cpp — seam test for PdbRendModelWin (0x202f4c).
//
// PdbRendModelWin is classified as a BOUND SEAM (not a byte-exact port) per
// gfx_inventory.md:115,250 and the 2026-09-05 scope correction. The seam is
// in map_anim_afae_model.h:119-122. This test verifies:
//   1. The seam is called with the expected arguments when bound.
//   2. The seam is NOT called when unbound (null default).
//
// The fixture records the call arguments for verification.

#include "graphics/map_anim_afae_model.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace dgf;

// ── Recording fixture ───────────────────────────────────────────────────────
static bool g_called = false;
static uint32_t g_hwin = 0;
static int g_model = 0;
static uint32_t g_okiHead = 0;
static uint32_t g_texHead = 0;
static int g_flag = 0;

static void fixture_pdbRendModelWin(uint32_t hwin, const float* matrix,
                                     int model, uint32_t okiHead,
                                     uint32_t texHead, int flag) {
    (void)matrix;
    g_called = true;
    g_hwin = hwin;
    g_model = model;
    g_okiHead = okiHead;
    g_texHead = texHead;
    g_flag = flag;
}

// ── Static fixture buffer (lifetime spans the calls) ──────────────────────
static int32_t g_list[16];

static const int32_t* fixture_getList() { return g_list; }
static const int32_t* fixture_getNullList() { return nullptr; }

int main() {
    namespace st = map_afae_detail;

    // Test 1: unbound seam → no call.
    g_called = false;
    // Set up a minimal model list: one entry with idx=0, then -1 (terminator).
    // The list format: [idx, x, y, z, pad, scale, yaw, next_idx] per entry.
    g_list[0] = 0; g_list[7] = -1;  // idx=0, next=-1
    st::s_getStageAfarModelList = fixture_getList;
    st::s_okiModelTable = reinterpret_cast<const int16_t*>(g_list);  // model=0
    st::s_hwinFar = 0x6f05a0;
    st::s_okiModelDatHead = 0x1234;
    st::s_sectionTextureDatHead = 0x5678;
    st::s_pdbRendModelWin = nullptr;  // unbound
    st::s_winSetDBBaseColorF = nullptr;
    st::s_trRotMatrixY2 = nullptr;

    impl_MapAnim_AfaeModel();
    assert(!g_called);  // unbound → no call
    std::printf("  unbound: OK (no call)\n");

    // Test 2: bound seam → called with expected args.
    g_called = false;
    st::s_pdbRendModelWin = fixture_pdbRendModelWin;

    impl_MapAnim_AfaeModel();
    assert(g_called);  // bound → called
    assert(g_hwin == 0x6f05a0);
    assert(g_model == 0);  // model table[0] = 0
    assert(g_okiHead == 0x1234);
    assert(g_texHead == 0x5678);
    assert(g_flag == 1);  // the port always passes flag=1
    std::printf("  bound: OK (called with correct args)\n");

    // Test 3: null model list → early return, no call.
    g_called = false;
    st::s_getStageAfarModelList = fixture_getNullList;
    impl_MapAnim_AfaeModel();
    assert(!g_called);  // null list → early return
    std::printf("  null list: OK (early return)\n");

    std::printf("pdb_rend_model_win: all checks passed\n");
    return 0;
}
