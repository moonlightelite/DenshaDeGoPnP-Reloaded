// Locks the cab-view ego headlight patch (`InitTrainLight` 0x001db6a8 /
// `DispTrainLight` 0x001db78c) against the disassembly and the shipped
// rain_pdb.dat.  Every constant asserted here cites the address it was read
// from; see src/assets/train_light.h for the transcription.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/train_light.h"
#include "gamelogic/bg_time_mode.h"
#include "gamelogic/game_loop.h"
#include "gamelogic/departure.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);        \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

static bool nearly(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

int main(int argc, char** argv) {
    // ── the two route sample offsets: DAT_001db8f4 / DAT_001db8f8 ──
    CHECK(nearly(kTrainLightSampleNear, 2.3f), "near sample = 2.3 (0x001db8f4)");
    CHECK(nearly(kTrainLightSampleFar, 3.3f), "far sample = 3.3 (0x001db8f8)");

    // ── the alpha ramp: +2 capped 0x14 / -2 floored 0 (0x001db8dc/0x001db7cc) ──
    CHECK(kTrainLightAlphaMax == 0x14, "alpha cap 0x14");
    CHECK(kTrainLightAlphaStep == 2, "alpha step 2");
    int a = 0;
    for (int i = 0; i < 9; ++i) a = trainLightStepAlpha(a, true);
    CHECK(a == 0x12, "9 on-frames from 0 reach 18");
    a = trainLightStepAlpha(a, true);
    CHECK(a == 0x14, "10th on-frame reaches the 0x14 cap");
    a = trainLightStepAlpha(a, true);
    CHECK(a == 0x14, "the cap holds");
    for (int i = 0; i < 10; ++i) a = trainLightStepAlpha(a, false);
    CHECK(a == 0, "10 off-frames drain to 0");
    a = trainLightStepAlpha(a, false);
    CHECK(a == 0, "the floor holds (never negative)");

    // ── colour: objRGBA is a bare vcvt (0x00200d5e), __rendobj scales by
    //    DAT_00201744 = 1/128 ──
    CHECK(kTrainLightRgbByte == 0x80, "RGB byte 0x80");
    CHECK(nearly(kObjColorScale, 1.0f / 128.0f), "obj colour scale 1/128");
    CHECK(nearly(trainLightNormalizedAlpha(kTrainLightAlphaMax), 0.15625f),
          "peak normalised alpha = 0x14/128");
    CHECK(nearly(trainLightNormalizedAlpha(0), 0.0f), "zero alpha");
    // The 0x40 in InitTrainLight is a seed the display path overwrites; it is
    // NOT a displayed alpha.  Guard against it creeping back in as the peak.
    CHECK(kTrainLightAlphaMax != 0x40, "0x40 is the init seed, not the cap");

    // ── YPos_L @ 0x0042a3c0 ──
    CHECK(nearly(kTrainLightYPos[0], -0.6f), "YPos_L[0]");
    CHECK(nearly(kTrainLightYPos[1], -0.5f), "YPos_L[1]");
    CHECK(nearly(kTrainLightYPos[2], -0.4f), "YPos_L[2]");
    CHECK(nearly(kTrainLightYPos[3], -0.3f), "YPos_L[3]");
    CHECK(nearly(kTrainLightYPos[4], -0.1f), "YPos_L[4]");
    CHECK(nearly(kTrainLightYPos[5], -0.6f), "YPos_L[5]");
    CHECK(nearly(kTrainLightYPos[6], 0.5f), "YPos_L[6]");
    CHECK(nearly(kTrainLightYPos[7], -0.8f), "YPos_L[7]");
    CHECK(nearly(trainLightYPosForType(-1), -0.6f), "out-of-range clamps to [0]");
    CHECK(nearly(trainLightYPosForType(99), -0.6f), "out-of-range clamps to [0]");

    // ── the night gate: bg_unitenv +0x14 (0x005673ac + no*0x28) ──
    // GetBgTrainTimeMode(-1) == 1 is what ForceOnTrainLight keys off in
    // startMapFunc (0x001e9b80) and what stops OffTrainLight (0x001db93a).
    CHECK(kBgTrainTimeMode[7] == 0, "env 7 (the bg_light_no 0 default, "
                                             "lightdat_bg_noon_1) is day");
    CHECK(kBgTrainTimeMode[5] == 1, "env 5 is night");
    CHECK(kBgTrainTimeMode[10] == 1, "env 10 is night");
    CHECK(kBgTrainTimeMode[11] == 1, "env 11 is night");
    CHECK(kBgTrainTimeMode[14] == 1, "env 14 is night");
    {
        int nightCount = 0;
        for (int i = 0; i < 15; ++i) nightCount += kBgTrainTimeMode[i];
        CHECK(nightCount == 4, "exactly 4 of the 15 envs are night");
    }

    // ── per-diagram bg_light_no: DGF_DiagramMetadata +0x08 ────────────────
    // Extracted from the arcade ELF by tools/extract_difficulty.py
    // (gameDataAll @ 0x422848 -> DGF_GameData+0x24 -> metadata+0x08).
    // The read sites that prove the offset and that it is a DIRECT index:
    //   GetBgTrainTimeMode 0x001a5008, GetBgMapTimeMode 0x001a5054,
    //   GetBgUnitenv 0x001a4fc5, BgReadData 0x001a5220 — all decompile to
    //   `...->diagram_metadata_ptr_24->bg_light_no_08`, `if (==0) = 7`,
    //   then `+ no * 0x28` into bg_unitenv @ 0x00567398. No mask.
    {
        // Self-proving bound: the corpus hits exactly all 15 slots.
        bool seen[15] = {false};
        for (int i = 0; i < kDiagramCount; ++i) {
            CHECK(kDiagramBgLightNo[i] < 15, "bg_light_no in range");
            if (kDiagramBgLightNo[i] < 15) seen[kDiagramBgLightNo[i]] = true;
        }
        for (int i = 0; i < 15; ++i) {
            CHECK(seen[i], "every bg_unitenv slot is used by some diagram");
        }
        CHECK(kDiagramCount == 78, "78 diagram records");
    }
    // Spot values straight out of the extraction dump.
    CHECK(kDiagramBgLightNo[0] == 9, "diagram 0 (Yamanote) light 9");
    CHECK(kDiagramBgLightNo[6] == 14, "diagram 6 light 14 (night)");
    CHECK(kDiagramBgLightNo[47] == 4, "diagram 47 light 4");
    // All 13 Join rows (65..77) share one metadata block: bg_light_no 0,
    // which BgReadData maps to the noon default slot 7.
    for (int i = 65; i < 78; ++i) {
        CHECK(kDiagramBgLightNo[i] == 0, "Join rows carry bg_light_no 0");
    }
    // The night set the data actually produces, exactly.
    {
        const int expected[] = {3, 5, 6, 10, 21, 23, 29, 35,
                                37, 40, 46, 48, 55, 56, 57, 58};
        int nExpected = static_cast<int>(std::size(expected));
        int found = 0;
        for (int i = 0; i < kDiagramCount; ++i) {
            if (kBgTrainTimeMode[bgLightEnvIndex(kDiagramBgLightNo[i])] == 1) {
                CHECK(found < nExpected && expected[found] == i,
                      "night diagram set matches the extraction");
                ++found;
            }
        }
        CHECK(found == nExpected, "exactly 16 night diagrams");
    }
    // The downstream selectors must respond to a non-default value: slot 7
    // (the old constant fallback) is day on both words, the night slots are
    // night on both, and the map-time-mode word is what picks the _N row.
    CHECK(bgLightEnvIndex(0) == 7, "bg_light_no 0 -> env 7 (BgReadData)");
    CHECK(kBgMapTimeMode[bgLightEnvIndex(0)] == 0, "default env selects _D");
    CHECK(kBgMapTimeMode[bgLightEnvIndex(kDiagramBgLightNo[6])] == 1,
          "diagram 6 (light 14) selects the _N map row");
    CHECK(kBgTrainTimeMode[bgLightEnvIndex(kDiagramBgLightNo[6])] == 1,
          "diagram 6 forces the cab headlights on");
    CHECK(kBgMapTimeMode[bgLightEnvIndex(kDiagramBgLightNo[0])] == 0,
          "diagram 0 (light 9) stays on the _D map row");
    // bgLightNoForDiagram is the param-honouring resolver the three Get*
    // accessors use (inLootMenu 0x001f8938 previews other diagrams).
    CHECK(bgLightNoForDiagram(6) == 14, "resolver honours the diagram index");
    CHECK(bgLightNoForDiagram(-1) == 0, "out-of-range -> 0 -> env 7");
    CHECK(bgLightNoForDiagram(78) == 0, "past the corpus -> 0 -> env 7");

    // ── the run-start seam actually consumes it ───────────────────────────
    // Table assertions alone would pass even if `state.bgLightNo` were never
    // assigned.  These drive `GameLoop::setRouteBinding` — the clean room's
    // inline of `initMapMainBefore` (0x001e7864) -> `InitTrainLight` +
    // `startMapFunc` (0x001e9b80) -> `ForceOnTrainLight` — the same way
    // main.cpp's startDiagramRun does (bgLightNo assigned from
    // kDiagramBgLightNo, THEN setRouteBinding), and check the state it seeds.
    {
        auto seedAndBind = [](int diagramIndex, int& lightOut, int& alphaOut) {
            GameState st;
            st.diagramIndex = diagramIndex;
            st.bgLightNo = bgLightNoForDiagram(diagramIndex);
            st.bgMapTimeMode = kBgMapTimeMode[bgLightEnvIndex(st.bgLightNo)];
            GameLoop loop(st);
            loop.setRouteBinding(nullptr, RoutePosition{});
            // startMapFunc's case 0 (departure.h stepDeparture, the frame after the 59-frame hold) is where the original calls
            // ForceOnTrainLight (0x1e9b80); the map init (InitTrainLight) only clears the lamps.
            CHECK(st.trainLight == 0 && st.lightAlpha == 0, "the map init clears the cab headlights (InitTrainLight)");
            DepartureState dep;
            dep.morimoriWait = 0x3b;   // the hold is over
            stepDeparture(dep, st, st.gameMode);
            lightOut = st.trainLight;
            alphaOut = st.lightAlpha;
        };
        int light = -1, alpha = -1;
        // Diagram 6 -> bg_light_no 14 -> env 14 -> trainTimeMode 1 -> night.
        seedAndBind(6, light, alpha);
        CHECK(light == 1 && alpha == 0x14,
              "night diagram 6 starts with the cab headlights forced on "
              "(ForceOnTrainLight seed 0x14)");
        // Diagram 3 -> bg_light_no 11 -> env 11 -> night as well.
        seedAndBind(3, light, alpha);
        CHECK(light == 1 && alpha == 0x14, "night diagram 3 starts lit");
        // Diagram 0 -> bg_light_no 9 -> env 9 -> day: lights start off, so the
        // tunnel branch (controlRoofEvent -> OnTrainLight) remains the only
        // way they come on.
        seedAndBind(0, light, alpha);
        CHECK(light == 0 && alpha == 0, "day diagram 0 starts unlit");
        // And the night mapTimeMode really is the _N row selector.
        {
            GameState st;
            st.bgLightNo = bgLightNoForDiagram(6);
            st.bgMapTimeMode = kBgMapTimeMode[bgLightEnvIndex(st.bgLightNo)];
            CHECK(st.bgMapTimeMode == 1,
                  "night diagram selects stage row [1+3] = GameData+0x10 (_N)");
        }
    }

    // ── the progressive area-pack re-bind of a run in progress keeps the lamps ──
    // main.cpp re-binds the route at every pack swap (nextLoadAreaPack's port). The original's pack change does not run InitTrainLight, so a lit night run stays lit:
    // the reset at every swap darkened the headlight patch of the night diagrams from the first swap on (Tokaido 48: lit at the start, off from route 2707 / 52 m,
    // while the original's frames at 500 m and 1000 m have it lit).
    {
        GameState st;
        st.diagramIndex = 6;
        st.bgLightNo = bgLightNoForDiagram(6);
        st.bgMapTimeMode = kBgMapTimeMode[bgLightEnvIndex(st.bgLightNo)];
        GameLoop loop(st);
        loop.setRouteBinding(nullptr, RoutePosition{});
        DepartureState dep;
        dep.morimoriWait = 0x3b;
        stepDeparture(dep, st, st.gameMode);
        CHECK(st.trainLight == 1 && st.lightAlpha == 0x14, "night diagram lit after the departure");
        loop.setRouteBinding(nullptr, RoutePosition{}, 0, /*newMap=*/false);
        CHECK(st.trainLight == 1 && st.lightAlpha == 0x14, "a pack re-bind mid-run keeps the lamps lit");
        loop.setRouteBinding(nullptr, RoutePosition{});
        CHECK(st.trainLight == 0 && st.lightAlpha == 0, "a new map (run / leg init) clears them again (InitTrainLight)");
    }

    // ── the placement basis ──
    {
        // A straight run along +X: near is 2.3 m out, far 3.3 m out.
        const float nearP[3] = {2.3f, 0.0f, 0.0f};
        const float farP[3] = {3.3f, 0.0f, 0.0f};
        TrainLightPlacement p = trainLightPlacement(nearP, farP, 0.0f);
        CHECK(p.valid, "placement valid");
        // Z = normalize(near - far) points BACKWARD, at the train.
        CHECK(nearly(p.axisZ[0], -1.0f) && nearly(p.axisZ[1], 0.0f) &&
                  nearly(p.axisZ[2], 0.0f),
              "Z axis = near - far, i.e. back toward the train");
        // Y comes out world-up (cross(Z, X) with X = normalize(cross(v,(0,-1,0)))).
        CHECK(nearly(p.axisY[0], 0.0f) && nearly(p.axisY[1], 1.0f) &&
                  nearly(p.axisY[2], 0.0f),
              "Y axis is world up");
        // X is horizontal and perpendicular.
        CHECK(nearly(p.axisX[1], 0.0f), "X axis is horizontal");
        CHECK(nearly(p.axisX[0] * p.axisZ[0] + p.axisX[1] * p.axisZ[1] +
                         p.axisX[2] * p.axisZ[2],
                     0.0f),
              "X perpendicular to Z");
        // Origin is the midpoint of the two samples: 2.8 m ahead.
        CHECK(nearly(p.origin[0], 2.8f), "origin is the 2.8 m midpoint");
        CHECK(nearly(p.origin[1], 0.0f), "origin y");
        // The ypos trim rides the basis Y (M = M * B).
        TrainLightPlacement q = trainLightPlacement(nearP, farP, -0.6f);
        CHECK(nearly(q.origin[1], -0.6f), "ypos applied along basis Y");
        CHECK(nearly(q.origin[0], 2.8f), "ypos does not move the along-axis");
    }

    // ── the shipped geometry ──
    const char* path = argc > 1 ? argv[1] : std::getenv("DGF_RAIN_PDB");
    // No explicit path: look under the game data directory (DGF_DATA_DIR).
    std::string fromDataDir;
    if (!path) {
        if (const char* dataDir = std::getenv("DGF_DATA_DIR")) {
            fromDataDir = std::string(dataDir) + "/cddata/3d/effect/rain_pdb.dat";
            if (std::ifstream(fromDataDir, std::ios::binary)) path = fromDataDir.c_str();
        }
    }
    if (!path) {
        std::printf("SKIP rain_pdb.dat geometry (no path given)\n");
        std::printf(failures == 0 ? "train_light_test: PASS\n"
                                  : "train_light_test: FAIL\n");
        return failures == 0 ? 0 : 1;
    }
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(f),
                               std::istreambuf_iterator<char>()};
    CHECK(!bytes.empty(), "rain_pdb.dat readable");
    if (!bytes.empty()) {
        TrainLightMesh m = decodeTrainLightMesh(bytes.data(), bytes.size(), 2);
        CHECK(m.triangleCount() == 4, "model 2 decodes to exactly 4 triangles "
                                      "(two strips of 5 and 3 vertices)");
        CHECK(m.xyz.size() / 3 == 8, "8 strip vertices");
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        for (size_t v = 0; v + 2 < m.xyz.size(); v += 3) {
            for (int k = 0; k < 3; ++k) {
                lo[k] = std::min(lo[k], m.xyz[v + k]);
                hi[k] = std::max(hi[k], m.xyz[v + k]);
            }
        }
        CHECK(nearly(lo[0], -1.26114f, 1e-3f), "mesh x lo");
        CHECK(nearly(hi[0], 1.26114f, 1e-3f), "mesh x hi");
        CHECK(nearly(lo[1], 0.55275f, 1e-3f), "mesh y lo");
        CHECK(nearly(hi[1], 2.89916f, 1e-3f), "mesh y hi");
        CHECK(nearly(lo[2], 0.0f) && nearly(hi[2], 0.0f), "mesh is planar z=0");
        // Independent check: the model's own bound box (pass slot 0) must
        // agree with the strip decode.  If a future decode change silently
        // reverts to the quad heuristic this fails.
        float blo[3], bhi[3];
        CHECK(trainLightModelBounds(bytes.data(), bytes.size(), 2, blo, bhi),
              "bound box readable");
        for (int k = 0; k < 3; ++k) {
            CHECK(nearly(blo[k], lo[k], 1e-3f), "bound box lo matches mesh");
            CHECK(nearly(bhi[k], hi[k], 1e-3f), "bound box hi matches mesh");
        }
        // With the most common trim the patch bottom lands on the railhead —
        // the check that local +Y is UP.
        CHECK(nearly(lo[1] + kTrainLightYPos[0], -0.047f, 1e-3f),
              "trim -0.6 puts the lower edge at track level");
        // The UV half of the pass (V2-16 blocks, 1/4096 units) and the texture directory entry (rain_txm.dat entry 2): the patch maps u = 0.0198 at
        // the outer edges (|x| = 1.26114) to 0.98 at x = 0, v = 0.98 at the lower edge to 0.0198 at the upper one.
        CHECK(m.tex == 2, "the pass names rain_txm.dat entry 2");
        CHECK(m.uv.size() == 16, "one UV pair per strip vertex (5 + 3)");
        if (m.uv.size() == 16) {
            const float lo4 = 81.0f / 4096.0f, hi4 = 4014.0f / 4096.0f;   // 0x0051 / 0x0fae
            for (size_t v = 0; v < 8; ++v) {
                const float x = m.xyz[3 * v], y = m.xyz[3 * v + 1];
                const float wantU = (std::fabs(x) < 1e-4f) ? hi4 : lo4;
                const float wantV = (y < 1.0f) ? hi4 : lo4;
                CHECK(nearly(m.uv[2 * v], wantU, 1e-4f), "u: outer edge 0.0198, centre 0.98");
                CHECK(nearly(m.uv[2 * v + 1], wantV, 1e-4f), "v: bottom 0.98, top 0.0198");
            }
        }
    }

    std::printf(failures == 0 ? "train_light_test: PASS\n"
                              : "train_light_test: FAIL\n");
    return failures == 0 ? 0 : 1;
}
