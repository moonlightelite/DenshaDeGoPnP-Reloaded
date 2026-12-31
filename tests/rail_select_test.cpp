// rail_select_test.cpp - locks the rail SELECTION the original's RendMap /
// rend_map_0 / rend_map_1 / trRilRendSight feed the rail emitters (src/assets/
// rail_select.h), 2026-10-17.
//
// Part A is synthetic: the window / sight-slot / pass-predicate / depth-cull math
// against the values read off the decompile (Ghidra + BinaryNinja):
//   rend_map_0 0x20948c  window [max(cursor - (ViewType>2 ? 10 : 0), 0), +180)
//                        clamped to RailTableMax, sight slot (cursor >> 4) - 3
//   rend_map_1 0x209338  window [max(cursor - 180 + 6, 0), +180), slot (cursor >> 4) + 2
//   trRilRendRailSub 0x2063dc  draws a run iff -7 <= viewZ <= _SubRailDispLimit
// Part B is a data test (skipped without the shipped Data/): the Osaki departure
// of Yamanote diagram 01 - the cab at the sel-0x15 stop marker (route 2336
// d20.79) in areapac01 - must select cursor 977, the 180-record window [977,
// 1157), sight slot 58 and the 19 sub-rail spans below. The span list was
// decoded independently (python reader of the .dat files) and every span lies
// in the SubRailTable zone (also true of all 148,442 sight rail spans of the 41
// yamanoteb_d packs).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/rail_select.h"
#include "render/rend_map_pick.h"
#include "gamelogic/schedule.h"

using namespace dgf;

static int g_failures = 0;
#define CHECK(cond, msg)                                                 \
    do {                                                                 \
        if (!(cond)) {                                                   \
            ++g_failures;                                                \
            std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        } else {                                                         \
            std::printf("[PASS] %s\n", msg);                             \
        }                                                                \
    } while (0)

static std::string findDataDir() {
    if (const char* env = std::getenv("DGF_DATA_DIR")) return env;
    if (const char* env = std::getenv("DGF_DATA")) return env;
    const char* cands[] = {"Data", "../dgtyp3zzzz.tar/Data",
                           "$HOME/code/dgtyp3zzzz.tar/Data",
                           "$HOME/dgf_orig_run/Data"};
    for (const char* c : cands) {
        std::ifstream probe(
            std::string(c) + "/cddata/mapdata/yamanoteb_d/map.dat",
            std::ios::binary);
        if (probe) return c;
    }
    return "";
}

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                                std::istreambuf_iterator<char>());
}

static void partA() {
    std::printf("--- A: window / slot / predicate / cull math\n");
    // rend_map_0 (the cab, RunDir >= 1): window starts at the cursor.
    RailWindow w = mainRailWindow(530, 1782, true, 0);
    CHECK(w.start == 530 && w.count == 180, "pass0 window at cursor 530 = [530, +180)");
    w = mainRailWindow(1700, 1782, true, 0);
    CHECK(w.start == 1700 && w.count == 82, "pass0 window clamps to RailTableMax (82 left)");
    w = mainRailWindow(1602, 1782, true, 0);
    CHECK(w.count == 180, "pass0 window exactly 180 when RailTableMax <= count + start is false (1602+180 = 1782 -> clamped to 180)");
    w = mainRailWindow(1603, 1782, true, 0);
    CHECK(w.count == 179, "pass0 window 179 one record later");
    w = mainRailWindow(530, 1782, true, 3);
    CHECK(w.start == 520 && w.count == 180, "pass0 ViewType > 2 starts 10 records earlier");
    w = mainRailWindow(4, 1782, true, 3);
    CHECK(w.start == 0, "pass0 start clamps at 0");
    // rend_map_1 (RunDir < 1): back 180 records, +6; count is not table-clamped.
    w = mainRailWindow(530, 1782, false, 0);
    CHECK(w.start == 356 && w.count == 180, "pass1 window = [cursor-174, +180)");
    w = mainRailWindow(100, 1782, false, 0);
    CHECK(w.start == 0 && w.count == 180, "pass1 start clamps at 0");
    // sight slots
    CHECK(sightSlotForCursor(977, true) == 58, "pass0 sight slot (977 >> 4) - 3 = 58");
    CHECK(sightSlotForCursor(20, true) == 0, "pass0 sight slot clamps at 0");
    CHECK(sightSlotForCursor(977, false) == 63, "pass1 sight slot (977 >> 4) + 2 = 63");
    CHECK(sightSlotForCursor(0, false) == 2, "pass1 sight slot at cursor 0 = 2");
    // dispatch predicate (RendMap 0x209784)
    CHECK(rendMapUsesPass0(1.0f, 0), "cab, RunDir +1 -> rend_map_0");
    CHECK(!rendMapUsesPass0(-1.0f, 0), "cab, RunDir -1 -> rend_map_1");
    CHECK(!rendMapUsesPass0(1.0f, 3, true), "ViewType 3, RunDir +1, inner -> rend_map_1");
    CHECK(rendMapUsesPass0(1.0f, 3, false), "ViewType 3, RunDir +1, not inner -> rend_map_0");
    CHECK(rendMapUsesPass0(-1.0f, 3, true), "ViewType 3, RunDir -1, inner -> rend_map_0");
    CHECK(!rendMapUsesPass0(-1.0f, 3, false), "ViewType 3, RunDir -1, not inner -> rend_map_1");
    // limits
    CHECK(kRailWindowRecords == static_cast<int>(kRailDispLimit * 0.8f),
          "180 records = (int)(_RailDispLimit 225 * 0.8)");
    CHECK(kRailDispLimit == 225.0f && kSubRailDispLimit == 225.0f &&
              kWallDispLimit == 101.25f && kOkiDispLimit == 375.0f,
          "RendMap limits 300/135/500 * 0.75");
    // sub-rail depth cull
    CHECK(subRailRunVisible(-7.0f) && !subRailRunVisible(-7.01f),
          "sub-rail near cull at -7");
    CHECK(subRailRunVisible(225.0f) && !subRailRunVisible(225.01f),
          "sub-rail far cull at _SubRailDispLimit 225");
    // view depth
    const float eye[3] = {10.0f, 2.0f, 0.0f};
    const float ctr[3] = {10.0f, 2.0f, 5.0f};
    const float p[3] = {13.0f, -1.0f, 40.0f};
    CHECK(std::fabs(railViewDepth(eye, ctr, p) - 40.0f) < 1e-4f,
          "view depth = distance along the view direction");
}

struct ExpectedSpan { int32_t start; int32_t count; };

static void partB() {
    std::printf("--- B: Osaki departure, areapac01, cab at route 2336 d20.79\n");
    const std::string dataDir = findDataDir();
    if (dataDir.empty()) {
        std::printf("[SKIP] shipped Data/ not present\n");
        return;
    }
    const std::string mapDir = dataDir + "/cddata/mapdata/yamanoteb_d";
    std::vector<uint8_t> mraw = readFile(mapDir + "/map.dat");
    std::vector<uint8_t> araw = readFile(mapDir + "/areapac01.dat");
    if (mraw.empty() || araw.empty()) {
        std::printf("[SKIP] yamanoteb_d files missing\n");
        return;
    }
    std::vector<uint8_t> mdec = allzHeaderCheck(mraw.data(), mraw.size()) > 0
                                    ? allzDecompress(mraw.data(), mraw.size())
                                    : mraw;
    std::vector<uint8_t> adec = allzDecompress(araw.data(), araw.size());
    MapData lineMap = parseMapData(parseDat(mdec.data(), mdec.size()));
    AreaPackData ap = parseAreaPack(parseDat(adec.data(), adec.size()));
    AreaRouteBinding b;
    b.lineMap = &lineMap;
    b.activeArea = &ap;
    CHECK(b.isValid(), "binding valid");
    CHECK(ap.railStart == 64 && ap.railTable.count == 1808, "areapac01: railStart 64, 1808 rails");

    float pos[3] = {0, 0, 0};
    CHECK(b.samplePosition(2336, 20.79024f, pos), "marker position samples");
    CHECK(std::fabs(pos[0] + 1999.788f) < 0.02f && std::fabs(pos[1] + 3.0f) < 0.02f &&
              std::fabs(pos[2] - 6847.476f) < 0.02f,
          "marker world position (-1999.79, -3.0, 6847.48)");

    const RailSelection s = selectRailRender(ap, pos, 1.0f, 0);
    CHECK(s.cursor == 977, "cursor = nearest RailTable slot = 977 (global rail 1041 = the event's mapPos10)");
    CHECK(s.pass0, "cab, RunDir +1 -> rend_map_0");
    CHECK(s.window.start == 977 && s.window.count == 180, "main window [977, +180)");
    CHECK(s.sightSlot == 58, "sight slot 58");

    // The same slot through the ported binding (selectSightRenderStart).
    SightRenderSelection sel0, sel1;
    CHECK(b.selectSightRenderStart(s.cursor, 0, true, sel0) &&
              sel0.pointerSlot == 58 && sel0.sightIndex == 6102,
          "binding: pass0 SightPtrTable[58] -> SightTable index 6102");
    CHECK(b.selectSightRenderStart(s.cursor, 0, false, sel1) &&
              sel1.pointerSlot == sightSlotForCursor(s.cursor, false),
          "binding: pass1 slot agrees with sightSlotForCursor (63)");

    // The run's bit-14-clear spans (the sub-rails: every other track in view).
    static const ExpectedSpan kExpected[19] = {
        {2738, 434},  {4553, 403},  {5932, 401},  {7000, 126},  {7768, 98},
        {7867, 347},  {8597, 440},  {9823, 441},  {10747, 289}, {11547, 279},
        {12584, 403}, {13199, 402}, {13646, 207}, {13968, 25},  {13994, 25},
        {14020, 269}, {14365, 310}, {15611, 16},  {15628, 17}};
    CHECK(s.subRails.size() == 19, "19 sub-rail spans in the run");
    bool spansOk = s.subRails.size() == 19;
    bool inSubZone = true;
    const int32_t railCount = static_cast<int32_t>(ap.railTable.count);
    const int32_t streamEnd = railCount + static_cast<int32_t>(ap.subRailTable.count);
    for (size_t i = 0; i < s.subRails.size() && i < 19; ++i) {
        if (s.subRails[i].startRecord != kExpected[i].start ||
            s.subRails[i].endRecord - s.subRails[i].startRecord != kExpected[i].count)
            spansOk = false;
        if (s.subRails[i].startRecord < railCount || s.subRails[i].endRecord > streamEnd)
            inSubZone = false;
    }
    CHECK(spansOk, "the 19 spans match the independent decode (start, count)");
    CHECK(inSubZone, "every span lies in the SubRailTable zone of the combined stream");
    // The switch lane (route 552, tags [13968, 13993]) is one of them.
    bool hasSwitch = false;
    for (const auto& sp : s.subRails)
        if (sp.startRecord == 13968 && sp.endRecord - sp.startRecord == 25) hasSwitch = true;
    CHECK(hasSwitch, "the switch lane (route 552, 25 records at tag 13968) is in the run");
    const RouteTableEntry* r552 = b.activeRoute(552);
    CHECK(r552 != nullptr && r552->railTagStartIdx == 13968,
          "route 552's pack-local tag start is 13968 (combined RailTable+SubRailTable space)");

    // The PLAYER's route walker (moveMap 0x1ee578 -> RilMoveRoute) reads the
    // persistent _CurrentPoint = setMapData's GetStagePointBank() (0 for A01/B01;
    // read from the original's memory at the Osaki standstill). The AI-train law
    // (___run: _CurrentPoint = trainType, 23 for the E231) is NOT the player's:
    // the B map's PointPack masks are 0x1f, so a point >= 6 selects Alt1, which
    // is -1 on route 2336 - the cab could not leave its 32.5 m end.
    {
        RoutePosition ok{};
        ok.routeId = 2336;
        ok.dist = 20.79024f;
        const bool moved0 = b.move(ok, 40.0f, /*currentPoint=*/0);
        CHECK(moved0 && ok.routeId == 2493 && std::fabs(ok.dist - 4.54024f) < 0.01f,
              "bank 0 (Alt0): +40 m from the Osaki marker crosses 2336 -> 2265 -> 2493 (d 4.54)");
        RoutePosition dead{};
        dead.routeId = 2336;
        dead.dist = 20.79024f;
        CHECK(!b.move(dead, 40.0f, /*currentPoint=*/23),
              "formation id 23 as _CurrentPoint dead-ends at the end of route 2336 (Alt1 = -1)");
    }

    // The 19 station start markers (kYamanoteBStartMarkers) must lie on the Alt0 walk
    // from the OSAKI marker (the player's path, _CurrentPoint = 0) in station order,
    // and the walked distance from OSAKI must follow the schedule chain tags within
    // 20 m (0..18 m measured: tag - marker offsets vary by station).
    {
        const auto& rt = lineMap.routeTable.entries;
        std::vector<float> chain(rt.size(), -1.0f);
        float acc = 0.0f;
        int cur = kYamanoteBStartMarkers[0].routeId;
        while (cur >= 0 && static_cast<size_t>(cur) < rt.size() && chain[static_cast<size_t>(cur)] < 0.0f) {
            chain[static_cast<size_t>(cur)] = acc;
            const RouteTableEntry& e = rt[static_cast<size_t>(cur)];
            acc += static_cast<float>(e.pointCount - 1) * 1.25f;
            if (e.forwardLinkAlt0 >= 0) acc += e.cantDivA;
            cur = e.forwardLinkAlt0;
        }
        const float base0 = chain[static_cast<size_t>(kYamanoteBStartMarkers[0].routeId)] +
                            kYamanoteBStartMarkers[0].dist;
        int onPath = 0, fits = 0;
        float prevWalk = -1.0f;
        bool ordered = true;
        for (int i = 0; i < 19; ++i) {
            const StationRouteMarker& mk = kYamanoteBStartMarkers[i];
            if (mk.routeId < 0 || static_cast<size_t>(mk.routeId) >= rt.size() ||
                chain[static_cast<size_t>(mk.routeId)] < 0.0f)
                continue;
            ++onPath;
            const float walk = chain[static_cast<size_t>(mk.routeId)] + mk.dist - base0;
            if (walk <= prevWalk) ordered = false;
            prevWalk = walk;
            const float tagGap = kYamanoteBSchedChain[i] - kYamanoteBSchedChain[0];
            if (std::fabs(walk - tagGap) <= 20.0f) ++fits;
        }
        CHECK(onPath == 19, "all 19 station markers lie on the Alt0 walk from the OSAKI marker");
        CHECK(ordered, "the markers are visited in station order along the walk");
        CHECK(fits == 19, "walk distance from OSAKI follows the schedule chain tags within 20 m at all 19 stations");
        // SHINAGAWA: the original's _StopRoutePos is route 671 d186.043884 and the HUD
        // distance 2054.0037 m (read from the original's memory).
        const StationRouteMarker& sh = kYamanoteBStartMarkers[1];
        const float shWalk = chain[static_cast<size_t>(sh.routeId)] + sh.dist - base0;
        CHECK(sh.routeId == 671 && std::fabs(sh.dist - 186.043884f) < 1e-4f &&
                  std::fabs(shWalk - 2054.0037f) < 0.01f,
              "SHINAGAWA marker = the original's stop position, walk distance 2054.00 m");
    }
}


// Part C: GameCheckInnerDir 0x1dcec4 (the one per-frame RendMap dispatch, render/rend_map_pick.h).
// Disassembly: the function loads the ZVectorToMatrix(viewPtr+0x10) words at +0x88/+0x98/+0xa8 = the
// normalised look direction (WinSetView 0x196644 stores normalize(look - eye) at viewPtr+0x10), ground-
// projects it, and returns (dot(normalize(RailTable[c + RunDir] - RailTable[c]), that) <= 0) - the camera
// roll never enters (the 2026-11-08 port read it as "column 1 -> runVec.z * sign(roll)").
static AreaPackData makeStraightRail() {
    AreaPackData ap;
    ap.railStart = 64;
    ap.railTable.entries.clear();
    for (int i = 0; i < 40; ++i) {
        RailTableEntry e{};
        e.x = 100.0f;
        e.y = 0.0f;
        e.z = 1.25f * static_cast<float>(i);   // the route runs +z
        ap.railTable.entries.push_back(e);
    }
    ap.railTable.count = static_cast<uint32_t>(ap.railTable.entries.size());
    return ap;
}

static void partC() {
    std::printf("--- C: GameCheckInnerDir = look direction against the run direction\n");
    const AreaPackData ap = makeStraightRail();
    const float eye[3] = {110.0f, 3.0f, 25.0f};
    float dot = 0.0f;
    // Looking along +z (with the route) at RunDir +1: not inner -> rend_map_0.
    const float lookAhead[3] = {110.0f, 3.0f, 45.0f};
    CHECK(!stagedPoseInnerDir(ap, 10, 1.0f, eye, lookAhead, 0, 0, 0, &dot) && dot > 0.99f,
          "camera looks WITH the run direction -> not inner (dot +1)");
    CHECK(rendMapUsesPass0(1.0f, 3, false), "...so ViewType 3 dispatches rend_map_0");
    // Looking back along -z: inner -> rend_map_1.
    const float lookBack[3] = {110.0f, 3.0f, 5.0f};
    CHECK(stagedPoseInnerDir(ap, 10, 1.0f, eye, lookBack, 0, 0, 0, &dot) && dot < -0.99f,
          "camera looks AGAINST the run direction -> inner (dot -1)");
    CHECK(!rendMapUsesPass0(1.0f, 3, true), "...so ViewType 3 dispatches rend_map_1");
    // The camera roll is irrelevant (the 2026-11-08 reading made it the deciding input).
    for (float roll : {-0.7f, -0.2f, 0.0f, 0.2f, 0.7f}) {
        CHECK(!stagedPoseInnerDir(ap, 10, 1.0f, eye, lookAhead, 0, 0, roll),
              "roll does not change a forward look");
        CHECK(stagedPoseInnerDir(ap, 10, 1.0f, eye, lookBack, 0, 0, roll),
              "roll does not change a backward look");
    }
    // The magnitude, not just the sign: WinSetView stores normalize(look - eye) before the roll, so the dot must be bit-for-bit
    // (1e-6) independent of rz for an oblique look (a roll-tilted forward would move it near the dot == 0 flip).
    {
        const float lookOblique[3] = {118.0f, 4.0f, 41.0f};
        float d0 = 0.0f, d1 = 0.0f;
        stagedPoseInnerDir(ap, 10, 1.0f, eye, lookOblique, 0, 0, 0.0f, &d0);
        const float fx = lookOblique[0] - eye[0], fz = lookOblique[2] - eye[2];
        const float expect = fz / std::sqrt(fx * fx + fz * fz);   // rail vector is +z
        CHECK(std::fabs(d0 - expect) < 1e-6f, "dot equals the ground cosine of look - eye");
        for (float roll : {-1.2f, -0.4f, 0.3f, 0.9f, 1.4f}) {
            stagedPoseInnerDir(ap, 10, 1.0f, eye, lookOblique, 0, 0, roll, &d1);
            CHECK(std::fabs(d1 - d0) < 1e-6f, "the dot does not move with the roll (rx = ry = 0)");
        }
    }
    // RunDir -1 reverses the rail vector (RailTable[c + RunDir]): the same look flips.
    CHECK(stagedPoseInnerDir(ap, 10, -1.0f, eye, lookAhead, 0, 0, 0),
          "RunDir -1: looking +z is against the (reversed) run direction -> inner");
    CHECK(!stagedPoseInnerDir(ap, 10, -1.0f, eye, lookBack, 0, 0, 0),
          "RunDir -1: looking -z is with it -> not inner");
    // A side look (perpendicular): dot ~ 0 reads by sign; the ground projection ignores pitch.
    const float lookSide[3] = {130.0f, -15.0f, 25.0f};
    stagedPoseInnerDir(ap, 10, 1.0f, eye, lookSide, 0, 0, 0, &dot);
    CHECK(std::fabs(dot) < 1e-5f, "a side look is perpendicular on the ground (dot 0)");
    CHECK(stagedPoseInnerDir(ap, 10, 1.0f, eye, lookSide, 0, 0, 0),
          "dot == 0 reads as inner (`ite ls`: <= 0)");
    // A steep look-down still decides on its ground projection.
    const float lookDownBack[3] = {110.0f, -60.0f, 20.0f};
    CHECK(stagedPoseInnerDir(ap, 10, 1.0f, eye, lookDownBack, 0, 0, 0, &dot) && dot < -0.99f,
          "pitch is dropped (y := 0) before the test");
    // A vertical look: the ground vector is zero; sceVu0Normalize leaves it zero -> dot 0 -> inner.
    const float lookUp[3] = {110.0f, 53.0f, 25.0f};
    CHECK(stagedPoseInnerDir(ap, 10, 1.0f, eye, lookUp, 0, 0, 0, &dot) && dot == 0.0f,
          "a vertical look (zero ground vector) reads dot 0 -> inner");
    // Table edge: no next record -> not inner (guard; the original reads the neighbouring table).
    CHECK(!stagedPoseInnerDir(ap, 39, 1.0f, eye, lookBack, 0, 0, 0), "no next record: not inner");

    // The frame's single decision: every consumer reads the same pick.
    const float trainPos[3] = {100.0f, 0.0f, 30.0f};   // nearest record 24
    const RendMapPick a = rendMapPick(ap, 3, true, 1.0f, trainPos, eye, lookBack, 0, 0, 0.5f);
    CHECK(a.staged && a.cursor == 20 && a.inner && !a.pass0,
          "ViewType 3 + staged pose: keyed on the VIEW rail (20), looking back -> rend_map_1");
    const RendMapPick b = rendMapPick(ap, 3, true, 1.0f, trainPos, eye, lookAhead, 0, 0, -0.5f);
    CHECK(b.staged && !b.inner && b.pass0, "looking ahead -> rend_map_0, whatever the roll");
    const RendMapPick c = rendMapPick(ap, 0, false, 1.0f, trainPos, eye, lookBack, 0, 0, 0.5f);
    CHECK(!c.staged && c.cursor == 24 && c.pass0, "the cab keys on the train's rail and reduces to RunDir >= 1");
    const RendMapPick d = rendMapPick(ap, 3, false, 1.0f, trainPos, eye, lookBack, 0, 0, 0.0f);
    CHECK(!d.staged && d.cursor == 24 && d.pass0, "ViewType 3 without a staged pose keeps the train-anchored pass0");
}

int main() {
    partA();
    partB();
    partC();
    std::printf(g_failures ? "FAILED: %d\n" : "ALL PASSED\n", g_failures);
    return g_failures ? 1 : 0;
}
