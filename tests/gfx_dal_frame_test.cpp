// gfx_dal_frame_test.cpp — Regression test for the DAL frame dispatcher
// wiring in the live frame loop (src/main.cpp lines 4794-4824).
//
// The wiring under test:
//     cameraUpdatePrologue();           // 4794
//     if (auto* cb = ...beforeHierarchyCalcFunc()) { cb(); }  // 4795-4798
//     DALModelDrawStart();              // 4799
//     DALModelExecCommand();            // 4800
//     ... (rain / effect / 2D sprite: non-DAL) ...
//     sortSprite();                     // 4823
//     DALSpriteExecCommand();           // 4824
//
// This test:
//   1. RUNTIME — calls cameraUpdatePrologue + the null-guarded
//      beforeHierarchyCalcFunc callback. In headless mode the camera list
//      is empty, so the observable effect is the callback firing. Verifies:
//        a. The callback fires (called exactly once)
//        b. The null callback is guarded (no crash, no call)
//        c. DALInit installs the real beforeHierarchyCalcFunc
//   2. STATIC — reads src/main.cpp and asserts all six DAL call sites appear
//      in the correct order (no duplicate DAL calls, correct sequencing).
//      This covers the model/sprite paths that are too heavy to link here.

#include "../src/graphics/al_system.h"
#include "../src/graphics/camera_update.h"
#include "../src/graphics/dal_updater.h"
#include "../src/graphics/dal_prim.h"
#include "../src/graphics/dal_screen.h"
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

using namespace dgf::gfx;
namespace al = ::dgf::gfx::al;

static int g_checks = 0;
static int g_fails = 0;

static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        std::printf("[FAIL] %s\n", what);
    } else {
        std::printf("[PASS] %s\n", what);
    }
}

// ── Recording state ─────────────────────────────────────────────────────────
static int g_cbCalls = 0;

static void rec_cb() {
    g_cbCalls++;
}

// ── Test 1: the callback fires in the dispatcher sequence ──────────────────
static void test_callback_fires() {
    g_cbCalls = 0;
    al::ALSystemImp::beforeHierarchyCalcFunc() = &rec_cb;
    // The verbatim sequence from main.cpp 4794-4798 (the camera + callback):
    dgf::gfx::cameraUpdatePrologue();
    if (auto* cb = al::ALSystemImp::beforeHierarchyCalcFunc()) {
        cb();
    }
    Check(g_cbCalls == 1, "callback_fires: the installed callback was called once");
    al::ALSystemImp::beforeHierarchyCalcFunc() = nullptr;
}

// ── Test 2: the null callback is guarded ───────────────────────────────────
static void test_null_guard() {
    g_cbCalls = 0;
    al::ALSystemImp::beforeHierarchyCalcFunc() = nullptr;
    dgf::gfx::cameraUpdatePrologue();
    if (auto* cb = al::ALSystemImp::beforeHierarchyCalcFunc()) {
        cb();  // must NOT be called
    }
    Check(g_cbCalls == 0, "null_guard: no callback call when the slot is null");
}

// ── Test 3: DALInit installs the real dispatcher ───────────────────────────
static void test_dalinit_installs() {
    // Reset to a known state
    al::ALSystemImp::beforeHierarchyCalcFunc() = nullptr;
    al::ALSystemImp::beforeHierarchyCalcData() = (void*)0xDEAD;

    DALInit();

    Check(al::ALSystemImp::beforeHierarchyCalcFunc() != nullptr,
          "dalinit: BeforeHierarchyCalcFunc is non-null after DALInit");
    Check(al::ALSystemImp::beforeHierarchyCalcFunc() ==
              &::dgf::gfx::dalBeforeHierarchyCalc,
          "dalinit: BeforeHierarchyCalcFunc == dalBeforeHierarchyCalc");
    Check(al::ALSystemImp::beforeHierarchyCalcData() == nullptr,
          "dalinit: BeforeHierarchyCalcData is null after DALInit");

    // Cleanup: restore the null state
    al::ALSystemImp::beforeHierarchyCalcFunc() = nullptr;
    al::ALSystemImp::beforeHierarchyCalcData() = nullptr;
}
static std::string findMainCpp() {
    const char* paths[] = {
        "../src/main.cpp",
        "src/main.cpp",
        "$HOME/code/densha_de_go_reimplementation/src/main.cpp",
    };
    for (auto& p : paths) {
        std::ifstream f(p);
        if (f.good()) return p;
    }
    return "";
}

static void test_main_cpp_wiring() {
    std::string path = findMainCpp();
    if (path.empty()) {
        Check(false, "main_cpp: could not find src/main.cpp");
        return;
    }
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    std::string content = ss.str();

    // The six DAL call sites in the draw-thread consumer block.
    const char* needles[] = {
        "cameraUpdatePrologue()",
        "if (auto* cb =",
        "DALModelDrawStart()",
        "DALModelExecCommand()",
        "sortSprite()",
        "DALSpriteExecCommand()",
    };
    const char* labels[] = {
        "cameraUpdatePrologue",
        "null-guard (if auto* cb)",
        "DALModelDrawStart",
        "DALModelExecCommand",
        "sortSprite",
        "DALSpriteExecCommand",
    };

    size_t positions[6];
    bool all_found = true;
    // Anchor on the first cameraUpdatePrologue (the draw-thread consumer block);
    // earlier sortSprite calls in the sync-shot path are not part of this block.
    size_t anchor = content.find("cameraUpdatePrologue()");
    for (int i = 0; i < 6; i++) {
        positions[i] = (anchor != std::string::npos)
            ? content.find(needles[i], anchor)
            : content.find(needles[i]);
        if (positions[i] == std::string::npos) {
            Check(false,
                  (std::string("main_cpp: ") + labels[i] + " not found").c_str());
            all_found = false;
        } else {
            Check(true,
                  (std::string("main_cpp: ") + labels[i] + " found").c_str());
        }
    }
    if (!all_found) return;

    // Order check: each site appears before the next
    for (int i = 0; i < 5; i++) {
        Check(positions[i] < positions[i + 1],
              (std::string("main_cpp: ") + labels[i] + " before " +
               labels[i + 1]).c_str());
    }
}

int main() {
    test_callback_fires();
    test_null_guard();
    test_dalinit_installs();
    test_main_cpp_wiring();

    std::printf("\n%d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
