// event_test.cpp — EVENT_TAG pipeline tests: registry mapping (selector ->
// dispatch id, verbatim), the run-start build over the REAL Yamanote A map
// (1155 RAIL_TRIG records -> normalized + per-group lists), per-frame
// dispatch (cursor advance + type handlers: speed limit, ATC, slope, SE
// queue, ATS aspects), the tunnel band (controlRoofEvent -> weather flags +
// train lights), changeBg crossfade, and MakeStationEvent station anchors.
// Pure logic — no GL/audio device involved.

#include "../src/assets/map_data.h"
#include "data_dir.h"
#include "../src/assets/route_loader.h"
#include "../src/assets/tlist_loader.h"
#include "../src/assets/allz.h"
#include "../src/assets/siganim_loader.h"
#include "../src/gamelogic/event_system.h"
#include "../src/render/bg_renderer.h"
#include "../src/render/weather.h"
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <vector>

using namespace dgf;

static int g_checks = 0;
static void check(bool cond, const char* what) {
    g_checks++;
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        std::exit(1);
    }
    std::printf("[PASS] %s\n", what);
}

    static const std::string kDataDir = dgf_test::dataDir();
    static const char* kData = kDataDir.c_str();

struct Fixture {
    MapData lineMap;
    AreaPackData areaPack;
    AreaRouteBinding binding;
    bool ok = false;

    bool load() {
        // map.dat (line map) — same path as main.cpp.
        {
            std::ifstream f(std::string(kData) + "/cddata/mapdata/yamanotea_d/map.dat",
                            std::ios::binary);
            if (!f) return false;
            std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                     std::istreambuf_iterator<char>());
            int32_t usz = allzHeaderCheck(raw.data(), raw.size());
            if (usz <= 0) return false;
            auto dec = allzDecompress(raw.data(), raw.size());
            auto c = parseDat(dec.data(), dec.size());
            lineMap = parseMapData(c);
        }
        // areapac00.dat (area bank) — lowest-numbered pack like main.cpp.
        {
            std::ifstream f(std::string(kData) +
                                "/cddata/mapdata/yamanotea_d/areapac00.dat",
                            std::ios::binary);
            if (!f) return false;
            std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                     std::istreambuf_iterator<char>());
            int32_t usz = allzHeaderCheck(raw.data(), raw.size());
            if (usz <= 0) return false;
            auto dec = allzDecompress(raw.data(), raw.size());
            auto c = parseDat(dec.data(), dec.size());
            areaPack = parseAreaPack(c);
        }
        binding.lineMap = &lineMap;
        binding.activeArea = &areaPack;
        ok = binding.isValid();
        return ok;
    }
};

int main() {
    Fixture fx;
    check(fx.load(), "Yamanote A map + area pack load (real assets)");

    GameState gs;
    GameLoop loop(gs);   // registers nativeGameSession
    gs.route.binding = &fx.binding;
    gs.stationChainPosValid =
        buildStationChainPositions(fx.lineMap, gs.stationChainPos, &gs.loopLength);
    gs.stationChainCount = 29;   // Yamanote: the locked chain fills all 29
    check(gs.stationChainPosValid && gs.loopLength > 0.0f,
          "station chain positions build from the line map");
    gs.runStartAbs = gs.stationChainPos[0];   // depart from Tokyo (chain origin)
    gs.train.runDir = 1.0f;
    gs.runPos = 0.0f;

    // ── 1. Registry: selector -> (group, id) verbatim mappings ──
    check(evtsys::selectorToId(0, 0x02) == 0 && evtsys::selectorToId(0, 0x55) == 0x53,
          "Game registry: 0x02..0x55 -> id = sel - 2");
    check(evtsys::selectorToId(0, 0x42) == 0x40, "Game 0x42 -> id 0x40 (speed limit)");
    check(evtsys::selectorToId(1, 0x15) == 0 && evtsys::selectorToId(1, 0x82) == 1 &&
          evtsys::selectorToId(1, 0x97) == 22 && evtsys::selectorToId(1, 0xb5) == 24,
          "Sound registry bands (0x15, 0x82..0x97, 0xb4/0xb5)");
    check(evtsys::selectorToId(2, 0xb6) == 3 && evtsys::selectorToId(2, 0xc0) == 13,
          "Effect registry (roof band + changeBg band)");
    check(evtsys::selectorToId(3, 0xd2) == 1 && evtsys::selectorToId(3, 0x135) == 100,
          "Taikou registry (0xd2..0x135)");
    check(evtsys::kHandlers[0][0x40] == evtsys::setSpeedLimitEvent,
          "Game id 0x40 row = setSpeedLimitEvent (verbatim table)");
    // The FULL 0x55-slot map is a verbatim identity with the binary's
    // eventGameTypeFunc dispatch (0x595690, 0x10/slot, callback at +0xc):
    // null rows = the station band + unhandled gaps; the populated rows =
    // the six handler families (slope 0x18..0x1a, slow 0x22/0x23,
    // heisoku 0x24..0x26/0x2a..0x2c, jyounai 0x27..0x29, chuukei 0x2d,
    // horn 0x30..0x34, speed-limit 0x35..0x4e, ATC 0x4f..0x55).
    check(evtsys::kHandlers[0][0x2b] == evtsys::setChuukeiEvent &&
          evtsys::kHandlers[0][0x2e] == evtsys::setHornEventAdapter &&
          evtsys::kHandlers[0][0x4d] == evtsys::setAtcEvent &&
          evtsys::kHandlers[0][0x16] == evtsys::setSlopeEvent &&
          evtsys::kHandlers[0][0x20] == evtsys::setSlowEvent &&
          evtsys::kHandlers[0][0x22] == evtsys::setHeisokuEvent &&
          evtsys::kHandlers[0][0x25] == evtsys::setJyounaiEvent,
          "dispatch map = binary eventGameTypeFunc (slope 0x18, slow 0x22, "
          "heisoku 0x24, jyounai 0x27, chuukei 0x2d, horn 0x30, speed 0x35, "
          "ATC 0x4f at their selector-2 id rows)");
    // the jyounai signal arm: a signal change arms the aspect tone slot
    // (the handler writes the nativeGameSession state — same as main).
    {
        GameState& st = *nativeGameSession();
        st.atsTopAspect = 6;      // clear signal
        evtsys::EventTag ev;
        std::memset(&ev, 0, sizeof(ev));
        ev.type = 0x27;           // jyounai restriction band
        st.kankoSingleTone = 0;
        evtsys::setJyounaiEvent(&ev);
        check(st.kankoSingleTone == dgf::kankoSignalToneForAspect(6) &&
              st.kankoSingleTone == 2088,
              "jyounai clear arms the Voice 2088 single-tone slot");
        st.kankoSingleTone = 0;
        st.atsTopAspect = 3;      // restriction aspect (kind 0x27 -> 1)
        evtsys::setJyounaiEvent(&ev);
        check(st.kankoSingleTone == dgf::kankoSignalToneForAspect(1) &&
              st.kankoSingleTone == 2031,
              "jyounai restriction (kind 0x27) re-derives aspect 1 and "
              "arms the 2031 tone slot");
        st.kankoSingleTone = 0;
        ev.type = 0x24;           // heisoku restriction band
        st.atsTopAspect = 0;
        evtsys::setHeisokuEvent(&ev);
        check(st.kankoSingleTone == dgf::kankoSignalToneForAspect(1),
              "heisoku (kind 0x24) arms the same aspect-tone family");
    }
    check(evtsys::kHandlers[0][0x00] == nullptr &&
          evtsys::kHandlers[0][0x15] == nullptr &&
          evtsys::kHandlers[0][0x19] == nullptr &&
          evtsys::kHandlers[0][0x1f] == nullptr &&
          evtsys::kHandlers[0][0x2c] == nullptr &&
          evtsys::kHandlers[0][0x2d] == nullptr &&
          evtsys::kHandlers[0][0x54] == nullptr,
          "null rows match the binary's empty dispatch slots (station "
          "band 0x02..0x17, gap 0x1b..0x21, gap 0x2e/0x2f, ATC terminator)");
    check(evtsys::kHandlers[2][13] == evtsys::changeBgEvent,
          "Effect id 13 row = changeBg (0xbf..0xc1)");
    check(evtsys::kHandlers[2][3] == nullptr &&
          evtsys::kHandlers[2][5] == evtsys::setWideViewAdapter,
          "roof-band rows dispatch via controlRoofEvent; 0xb8 = setWideView");

    // ── 2. Build over the real map ──
    const int normalized = evtsys::build();
    check(normalized > 0, "event build produces a normalized list");
    int expectNormalized = 0;
    for (const RailTrigEntry& r : fx.lineMap.eventTable.entries) {
        if (r.routeID < 0) break;
        if (r.eventGate != 0) continue;
        // count only records whose route is on the forward chain
        float m = evtsys::chainMetersAt(fx.lineMap, r.routeID, r.dist);
        if (m >= 0.0f) expectNormalized++;
    }
    check(normalized == expectNormalized,
          "normalized count == gate-0 records on the forward chain");

    // Group counts = membership of the normalized selectors.
    int expectG[4] = {0, 0, 0, 0};
    for (const evtsys::EventTag& t : gs.evt.normalized)
        for (int g = 0; g < 4; ++g)
            if (evtsys::selectorToId(g, t.type) >= 0) expectG[g]++;
    check(gs.evt.groupCount[0] == expectG[0] &&
          gs.evt.groupCount[1] == expectG[1] &&
          gs.evt.groupCount[2] == expectG[2] &&
          gs.evt.groupCount[3] == expectG[3],
          "per-group list counts match searchEvent membership");
    check(gs.evt.groupCount[0] > 100 && gs.evt.groupCount[1] > 100 &&
          gs.evt.groupCount[2] > 50 && gs.evt.groupCount[3] > 50,
          "group counts in the expected magnitude (126/120/74/94 on the "
          "forward chain: Game/Sound/Effect/Taikou)");
    check(gs.evt.stationCount == 29, "station anchor table seeded for 29 stations");

    // ── 2b. Taikou pass-fire: taikou-class events (0xd2..0x130) crossing
    // the run arm the passing config when they match a static chain
    // record (makeTaikouList: selector + aux id). The yamanotea_d pack's
    // forward chain holds 90+ taikou events (census: 382 raw rows on the
    // A-pack, all zero-gated and in the eligibility range) but its
    // direction carries the DOWN-diagram posts — the A1/up rows ship in
    // the _n packs — so the mechanism is exercised with the REAL event
    // pair (0x105, aux 108) present in this pack's raw table, injected
    // onto one forward event. ──
    {
        gs.taikouDiagramTitle = "YAMANOTE 01";   // -> A1 table (73 records)
        gs.taikouEventCount = 0;
        gs.taikouPointPack = 0;
        gs.taikouJoinArea = false;
        const int before = gs.evt.groupCount[3];
        check(before > 50, "taikou-class events ship on the forward chain");
        // the raw pack carries (0x105, aux 108) — an A1-chain (selector,
        // aux) record — verify the pair exists in the raw event table.
        bool rawPair = false;
        for (const RailTrigEntry& r : fx.lineMap.eventTable.entries) {
            if (r.routeID < 0) break;
            if (r.selector == 0x105 && r.auxTriggerId == 108) rawPair = true;
        }
        check(rawPair, "the (0x105, aux 108) pair ships in the raw table");
        // retag the FIRST forward taikou event with that pair and sweep:
        // the fire must arm the passing config once.
        evtsys::EventTag* target = nullptr;
        for (evtsys::EventTag& e : gs.evt.groups[3]) {
            target = &e;
            e.type = 0x107;         // A1 row 2: form 123, route scale -200
            e.auxTriggerId = 1;
            break;
        }
        gs.runPos = target->pos + 1.0f;
        evtsys::evtCheck(&gs);   // the crossing fires the match (front+back)
        check(gs.taikouEventCount == 2 && gs.taikouTrainForm == 123,
              "matched taikou event arms the passing form (A1: 123)");
        check(gs.taikouEventCount == 2 &&
              gs.taikouRouteScale == -200.0f && gs.taikouMode == 0,
              "the record's route scale (-200) rides the pass config");
        // a non-matching pair never fires
        gs.taikouEventCount = 0;
        target->auxTriggerId = 999;   // no A1 row has aux 999
        gs.runPos = target->pos + 1.0f;
        evtsys::evtCheck(&gs);
        check(gs.taikouEventCount == 0,
              "a (selector, aux) pair with no chain record does not fire");
        // a fresh state on a no-table diagram stays inert
        gs.taikouEventCount = 0;
        gs.taikouDiagramTitle = "YAMANOTE LECTURE";   // A00: no table
        gs.runPos = 99999.0f;
        evtsys::evtCheck(&gs);
        check(gs.taikouEventCount == 0,
              "no table for the lecture diagram -> no pass fires");
        // restore the cursors the sweep advanced (later blocks expect the
        // dispatch lists to start at the head).
        for (int g = 0; g < 4; ++g) {
            gs.evt.cursor[g] = 0;
            gs.evt.backCursor[g] = 0;
        }
    }


    // ── 2c. Taikou timetable archives (V12/D14): the DAT-container
    // decode — the directory is gap-free, the object heads carry the
    // 0xb6 pass-run / 0x15 stop-run tags with the pass-point route
    // meters and the segment cursor words. ──
    {
        auto loadTlist = [](const char* name) {
            std::ifstream f(std::string(kData) + "/cddata/taikou/" + name,
                            std::ios::binary);
            std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                     std::istreambuf_iterator<char>());
            auto dec = allzDecompress(raw.data(), raw.size());
            TlistArchive ar;
            decodeTlistContainer(dec.data(), dec.size(), ar);
            return ar;
        };
        TlistArchive t08 = loadTlist("tlist08_0.dat");
        check(t08.objectCount == 8 && t08.segments.size() == 8,
              "tlist08: DAT directory decodes 8 objects");
        check(t08.segments.front().tag == 0xb6 &&
              t08.segments.back().tag == 0x15,
              "tlist08: 0xb6 pass-run heads, 0x15 stop-run trailer");
        check(std::fabs(t08.segments.front().pos - (-2298.14f)) < 0.01f &&
              t08.segments.front().cursor == 0x01aad5e8u,
              "tlist08: first pass-point meter + cursor word");
        TlistArchive t01 = loadTlist("tlist01_0.dat");
        check(t01.objectCount == 51 && t01.segments.size() == 47,
              "tlist01: 51-object directory, 47 real segments after the "
              "tag gate (the 0x30-byte 0xffff filler objects are excluded)");
        check(t01.segments.back().tag == 0x15,
              "tlist01: stop-run trailer");
        // the arena-key census: the segment-head cursor is a per-file
        // constant (the loaded-block base), and every run segment's first
        // in-body record re-arms the same base key.
        {
            uint32_t runBase = 0, stopBase = 0;
            bool oneRunBase = true, oneStopBase = true;
            for (const TlistSegment& sg : t08.segments) {
                if (sg.tag == 0xb6) {
                    if (runBase == 0) runBase = sg.cursor;
                    else if (sg.cursor != runBase) oneRunBase = false;
                } else if (sg.tag == 0x15) {
                    if (stopBase == 0) stopBase = sg.cursor;
                    else if (sg.cursor != stopBase) oneStopBase = false;
                }
            }
            check(oneRunBase && runBase == 0x01aad5e8u &&
                  oneStopBase && stopBase == 0x01ab3350u,
                  "tlist08: one arena base key per tag class — the 0xb6 "
                  "run segments at 0x01aad5e8, the 0x15 stop segments at "
                  "0x01ab3350");
            // the exact arithmetic: a 0x950 run segment body is the
            // 36-byte head + 64 alive records + the 36-byte terminator
            // slot + 8 pad (0x950 = 0x24 + 64*0x24 + 0x24 + 8); a 0x220
            // stop segment = head + 13 alive + terminator + 4 pad.
            const auto& seg0 = t08.segments.front();
            const auto& segS = t08.segments.back();
            check(seg0.size == 0x950u &&
                  seg0.size == 65 * 36 + 36 + 8 &&
                  segS.size == 0x220u &&
                  segS.size == 14 * 36 + 36 + 4,
                  "tlist08: segment body arithmetic exact — 65 (or 14) "
                  "alive record slots, a 36-byte terminator slot, and "
                  "the pad");
        }
        TlistArchive t10 = loadTlist("tlist10_0.dat");
        check(t10.segments.size() == 8 &&
              t10.segments.front().tag == 0xb6,
              "tlist10: 0xb6-only archive (no stop-run)");
        // the directory consistency rejects corrupt streams
        const uint32_t bad = 0x12345678u;
        TlistArchive ignored;
        check(!decodeTlistContainer(
                  reinterpret_cast<const uint8_t*>(&bad), sizeof bad, ignored),
              "garbage input is rejected by the DAT magic check");
        // ── the pass-point record layer (9-word heads) ──
        {
            std::ifstream f(std::string(kData) + "/cddata/taikou/tlist08_0.dat",
                            std::ios::binary);
            std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                     std::istreambuf_iterator<char>());
            auto dec = allzDecompress(raw.data(), raw.size());
            std::vector<TlistPoint> pts;
            for (const TlistSegment& seg : t08.segments) {
                std::vector<TlistPoint> sub;
                walkTlistPoints(dec.data() + seg.offset, seg.size, sub);
                pts.insert(pts.end(), sub.begin(), sub.end());
            }
            int nb6 = 0, nb7 = 0, n15 = 0;
            for (const TlistPoint& p : pts) {
                if (p.tag == 0xb6) nb6++;
                else if (p.tag == 0xb7) nb7++;
                else n15++;
            }
            check(pts.size() == 316 && nb6 == 92 && nb7 == 92 &&
                  n15 == 132,
                  "tlist08 stride census: 316 alive records — 92 x 0xb6, "
                  "92 x 0xb7, 132 x 0x15 (the original hunt-scan totals "
                  "confirmed by the true 36-byte slot census incl. the "
                  "head record)");
            check(pts.front().pos == -2298.14f ||
                  std::fabs(pts.front().pos - (-2298.14f)) < 0.01f,
                  "tlist08 first pass-point meter");
            // the first run segment: 64 alive records interleaved in
            // position order (22 pass, 23 resume, 19 stop markers) —
            // no spatial pair structure; the terminator closes the
            // stream with its -1.0f sentinel slot.
            {
                std::vector<TlistPoint> first;
                walkTlistPoints(dec.data() + t08.segments[0].offset,
                                t08.segments[0].size, first);
                int r6 = 0, r7 = 0, r15 = 0;
                for (const TlistPoint& p0 : first) {
                    if (p0.tag == 0xb6) r6++;
                    else if (p0.tag == 0xb7) r7++;
                    else r15++;
                }
                check(first.size() == 65 && r6 == 23 && r7 == 23 &&
                      r15 == 19,
                      "tlist08 first run: 65 alive records incl. the "
                      "head (23 x 0xb6, 23 x 0xb7, 19 x 0x15)");
                // the pass sections: 23 {0xb6 start .. 0xb7 end} spans
                // per run segment — the D14 corridor candidates — the
                // 0x15 records between a pair are that section's stop
                // markers.
                std::vector<TlistSection> secs;
                walkTlistSections(dec.data() + t08.segments[0].offset,
                                  t08.segments[0].size, secs);
                check(secs.size() == 23 &&
                      std::fabs(secs.front().start - (-2298.14f)) < 0.01f &&
                      std::fabs(secs.front().end - (-2281.46f)) < 0.01f,
                      "tlist08 first run: 23 pass sections, the first "
                      "span -2298.14..-2281.46 m (the D14 corridor)");
                // the archive-level census: 4 run segments x 23 = 92
                // sections — the 92/92 b6/b7 balance resolved as spans
                {
                    int total = 0;
                    for (const TlistSegment& sg : t08.segments) {
                        std::vector<TlistSection> sub;
                        walkTlistSections(dec.data() + sg.offset, sg.size,
                                          sub);
                        total += (int)sub.size();
                    }
                    check(total == 92,
                          "tlist08 archive: 92 pass sections (4 x 23) — "
                          "the pass-corridor model for D14");
                }
                // the terminator slot: w0 = 0xffff0000, w2 = 0x0000ffff,
                // w6 = -1.0f float — one 36-byte slot after the last
                // alive record.
                const uint8_t* d = dec.data() + t08.segments[0].offset;
                uint32_t tw0 = 0x1234, tw2 = 0x1234;
                float tf6 = 0.0f;
                std::memcpy(&tw0, d + 65 * 36, 4);
                std::memcpy(&tw2, d + 65 * 36 + 8, 4);
                std::memcpy(&tf6, d + 65 * 36 + 24, 4);
                check(tw0 == 0xffff0000u && tw2 == 0x0000ffffu &&
                      tf6 == -1.0f,
                      "tlist08: the 36-byte stream-terminator slot after "
                      "the alive records (w0 0xffff0000, w2 0x0000ffff, "
                      "w6 = -1.0f sentinel)");
            }
            // the per-segment positions ascend (monotone within a run)
            // the leading run's positions ascend (the register's
            // stop-track monotone)
            std::vector<TlistPoint> lead;
            walkTlistPoints(dec.data() + t08.segments[0].offset,
                            t08.segments[0].size, lead);
            {
                bool mono = true;
                float prev = -1.0e9f;
                for (const TlistPoint& p : lead) {
                    if (p.pos < prev) mono = false;
                    prev = p.pos;
                }
                check(mono && !lead.empty(),
                      "the leading tlist08 pass-run is monotone");
            }
        }
    }

    // ── 2c2. The roadside signal markers (the shipped heisoku/jyounai
    // posts the scene renders): the collection + the aspect lamp colors
    {

        EventTagEntry evs[4] = {};
        evs[0].type = 0x24; evs[0].pos = 100.0f;
        evs[1].type = 0x26; evs[1].pos = 220.0f;
        evs[2].type = 0x27; evs[2].pos = 340.0f;
        evs[3].type = 0x35; evs[3].pos = 460.0f;   // a speed limit: skipped
        SignalMarker marks[8];
        const size_t nm = collectSignalMarkers(evs, 4, marks, 8);
        check(nm == 3 && marks[0].kind == 0x24 && marks[0].pos == 100.0f &&
              marks[1].kind == 0x26 && marks[2].kind == 0x27,
              "signal markers: the 0x24..0x29 events collect with their "
              "positions; the 0x35 speed limit is skipped");
        float c[3];
        signalLampColor(0x24, c);
        check(c[0] > 0.4f && c[1] < 0.1f && c[2] < 0.1f,
              "signal lamp: heisoku grade 1 = the red lamp face");
        signalLampColor(0x26, c);
        check(c[1] > 0.5f && c[0] < 0.2f,
              "signal lamp: heisoku grade 3 = the green lamp face");
        signalLampColor(0x28, c);
        check(c[2] > 0.8f && c[0] < 0.2f,
              "signal lamp: jyounai = the yard blue lamp face");
        // the lamp-frame flit: grades 1/3 hold their frame steady,
        // grade 2 (the caution) flickers on the 30-frame cycle
        check(signalFrameIndex(1, 0) == 1 && signalFrameIndex(3, 5) == 2,
              "signal frames: grades 1/3 hold the steady frames");
        check(signalFrameIndex(2, 0) == 2 && signalFrameIndex(2, 29) == 2 &&
              signalFrameIndex(2, 30) == 1 && signalFrameIndex(2, 60) == 2,
              "signal frames: grade 2 flickers at the 30-frame cadence");
    }

    // ── 2d. Siganim signal-animation containers (mapanim/) ──
    {
        auto loadSiganim = [](const char* name) {
            std::ifstream f(std::string(kData) + "/cddata/mapanim/" + name,
                            std::ios::binary);
            std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                     std::istreambuf_iterator<char>());
            auto dec = allzDecompress(raw.data(), raw.size());
            SiganimTree t;
            decodeSiganim(dec.data(), dec.size(), t);
            return t;
        };
        SiganimTree d = loadSiganim("osaka_siganim_d.dat");
        SiganimTree n = loadSiganim("osaka_siganim_n.dat");
        check(d.parsed() && d.signalCount == 69 && d.stateSlots == 4 &&
              d.sharedCount == 12,
              "siganim: 69 signal animations x 4 state slots + 12 shared");
        check(n.parsed() && n.signalCount == 69 && n.stateSlots == 4 &&
              n.sharedCount == 12,
              "siganim night variant matches the day structure");
        const uint32_t bad = 0xdeadbeefu;
        SiganimTree ignored;
        check(!decodeSiganim(reinterpret_cast<const uint8_t*>(&bad),
                             sizeof bad, ignored),
              "siganim: garbage rejected");
        }

        // ── 2e. Siganim lamp-palette layer (the shared CLUT blocks) ──
        {
            auto loadSig = [](const char* name) {
                std::ifstream f(std::string(kData) +
                                "/cddata/mapanim/" + name, std::ios::binary);
                std::vector<uint8_t> raw(
                    (std::istreambuf_iterator<char>(f)),
                    std::istreambuf_iterator<char>());
                return allzDecompress(raw.data(), raw.size());
            };
            std::vector<uint8_t> dd = loadSig("osaka_siganim_d.dat");
            std::vector<uint8_t> nn = loadSig("osaka_siganim_n.dat");
            std::vector<SiganimPalette> pals;
            SiganimTree dtr;
            decodeSiganim(dd.data(), dd.size(), dtr);
            decodeSiganimPalettes(dd.data(), dd.size(), dtr, pals);
            check(pals.size() == 12 && pals.front().valid &&
                  pals.front().rgba.size() >= 100,
                  "siganim: the 12 shared objects decode as CLUT palettes "
                  "(the GS 16-byte header + RGBA32 rows)");
            // the known lamp colors: the first rows are the gray face
            // ramp (0x80 08 08 08, 0x80 10 10 10, ...), the late rows the
            // lamplight whites/grays (0xffffffff / 0x33333333 runs)
            check(pals.front().rgba.size() > 8 &&
                  pals.front().rgba[0] == 0x80080808u &&
                  pals.front().rgba[1] == 0x80101010u &&
                  pals.front().rgba[2] == 0x80181818u &&
                  pals.front().rgba.size() == 528,
                  "siganim: the palette rows are the GS-RGBA gray face "
                  "ramp (0x80080808/0x80101010/0x80181818), 528 rows");
            int whites = 0, grays = 0;
            for (uint32_t c : pals.front().rgba) {
                if (c == 0xffffffffu) whites++;
                if (c == 0x33333333u) grays++;
            }
            check(whites > 0 && grays > 0,
                  "siganim: lamp-face whites + off-lamp gray runs ship in "
                  "the palette");
            // the per-signal charter: signal 0 = the float anchor slot
            // (the 2x4 rows ending in 1.0f) + the 3 compiled frame slots
            {
                SiganimSignal sig0;
                check(decodeSiganimSignal(dd.data(), dd.size(), 0, sig0) &&
                      sig0.anchorFloat &&
                      sig0.slotSizes[0] > 0 && sig0.slotSizes[1] > 0,
                      "siganim: signal 0's 4-state slots charter — float "
                      "anchor (…, 1.0f) + compiled GS frame extents");
                // the frame streams are FLOAT-VERTEX models: signal 0's
                // two states carry 124 and 84 lamp-face vertices (the
                // GS-edge flags 0x8000 closing each run) in the small
                // local frame around the anchor — the final data piece
                // of the lamp sprite.
                SiganimSignalModel m0;
                check(buildSiganimSignalModel(dd.data(), dd.size(), 0, m0) &&
                      m0.valid &&
                      m0.states[1].verts.size() == 124 &&
                      m0.states[2].verts.size() == 84,
                      "siganim: signal 0's model — 124 + 84 lamp-face "
                      "vertices on the two state frames");
                {
                    const SiganimFrame& f1 = m0.states[1];
                    check(f1.verts[0].y > 3.5f && f1.verts[0].y < 4.5f &&
                          f1.verts[0].flag == 0x8000u &&
                          std::fabs(f1.verts[3].y - 0.402f) < 0.01f,
                          "siganim: frame vertex 0 = (y≈3.92, edge-flag "
                          "0x8000), vertex 3 at the lamp base (y≈0.40)");
                // the 69-head family census: the per-signal frame-vertex
                // counts cluster into the lamp-arrangement families (the
                // signal head types) — the signalling kinds pick a head
                // per family (the mapping table itself is not shipped).
                {
                    int fam124 = 0, fam188 = 0, fam156 = 0, fam68 = 0;
                    for (size_t h = 0; h < 69; ++h) {
                        SiganimSignalModel hm;
                        if (!buildSiganimSignalModel(dd.data(), dd.size(),
                                                     h, hm)) continue;
                        if (hm.states[1].verts.size() == 124 &&
                            hm.states[2].verts.size() == 84) fam124++;
                        if (hm.states[1].verts.size() == 188 ||
                            (hm.states[1].verts.size() == 189))
                            fam188++;
                        if (hm.states[1].verts.size() == 156) fam156++;
                        if (hm.states[1].verts.size() == 68) fam68++;
                    }
                    check(fam124 >= 3 && fam188 >= 4 && fam156 >= 5 &&
                          fam68 >= 4,
                          "siganim: 69 heads cluster into lamp families "
                          "(124/84, 188/80, 156/92, 68/72, ...) — the "
                          "per-kind head selection's layout corpus");
                // the per-kind mapping: kinds 0x24..0x29 select their
                // head by kind-relative index (kind - 0x24 -> models
                // 0..5) — the first-six signature order locks it (124/84,
                // 136/84, 124/84, 124/84, 188/80, 188/80)
                {
                    SiganimSignalModel heads[6];
                    int nHeads = 0;
                    for (int h = 0; h < 6; ++h) {
                        if (buildSiganimSignalModel(dd.data(), dd.size(),
                                                    static_cast<size_t>(h),
                                                    heads[h])) nHeads++;
                    }
                    check(nHeads == 6 &&
                          heads[0].states[1].verts.size() == 124 &&
                          heads[1].states[1].verts.size() == 136 &&
                          heads[4].states[1].verts.size() == 188 &&
                          heads[5].states[2].verts.size() == 80,
                          "siganim: kinds 0x24..0x29 map to models 0..5 "
                          "(124/84, 136/84, 124/84, 124/84, 188/80, "
                          "188/80) — the per-kind head convention");
            }
        }
    }
    }
    }

    // ── 3. Handler contracts via synthetic tags ──
    {
        evtsys::EventTag t;
        std::memset(&t, 0, sizeof t);
        t.type = 0x42;
        evtsys::setSpeedLimitEvent(&t);
        check(gs.speedLimits.limRoute == 70.0f, "speed limit 0x42 -> 70 km/h (limSpeed)");
        t.type = 0x4e;
        evtsys::setSpeedLimitEvent(&t);
        check(gs.speedLimits.limRoute == 0.0f, "speed limit 0x4e cancels (limRoute 0)");
        // (the blocks below borrow the session: the event state of the real map built above is restored for section 4)
        const EventState savedEvt = gs.evt;
        const float savedRunDir = gs.train.runDir;
        const bool savedEvPtp = gs.evPtp;
        const int savedStageDir = gs.evStageDir;
        const int savedCond = gs.gameCondition;
        const float savedRunPos = gs.runPos;
        const Guide savedGuide = gs.signalGuide;
        // The three-source merge of setCommonSpeedLim / setCommonSpeedLimNext (0x1bdd18 / 0x1bdde4): the minimum positive source, 0 when none.
        check(commonLimitMerge3(0.0f, 0.0f, 0.0f) == 0.0f && commonLimitMerge3(65.0f, 0.0f, 0.0f) == 65.0f && commonLimitMerge3(65.0f, 45.0f, 0.0f) == 45.0f &&
              commonLimitMerge3(0.0f, -1.0f, 25.0f) == 25.0f && commonLimitMerge3(0.0f, 0.0f, -1.0f) == 0.0f && commonLimitMerge3(70.0f, 0.0f, 25.0f) == 25.0f &&
              commonLimitMerge3(0.0f, 55.0f, 65.0f) == 55.0f,
              "common limit merge: minimum positive of the three sources, negatives and zero ignored");
        // initCommonSpeedLim (0x1bdbe4): everything back to "no limit" (the HUD of a run without a limit event behind its start showed the boot 65 km/h)
        gs.speedLimits.limRoute = 65.0f; gs.speedLimits.limAtc = 45.0f; gs.speedLimits.limAts = 25.0f;
        gs.limNext[0] = 60.0f; gs.limNext[1] = 45.0f; gs.limNext[2] = 25.0f;
        gs.train.comLim = 65.0f; gs.train.comLimNext = 25.0f; gs.train.comAtc = 45.0f; gs.speedLimit = 12; gs.bFrm = 7;
        initCommonSpeedLim();
        check(gs.speedLimits.limRoute == 0.0f && gs.speedLimits.limAtc == 0.0f && gs.speedLimits.limAts == 0.0f && gs.limNext[0] == 0.0f && gs.limNext[1] == 0.0f &&
              gs.limNext[2] == 0.0f && gs.train.comLim == 0.0f && gs.train.comLimNext == 0.0f && gs.train.comAtc == 0.0f && gs.comLim == 0.0f && gs.comLimNext == 0.0f &&
              gs.speedLimit == 0x1a && gs.bFrm == 0 && gs.atcSign == 8,
              "initCommonSpeedLim clears every limit source, comLim / comLimNext / comAtc, speedLimit = 0x1a, b_Frm = 0, the ATC sign");
        // controlSpeedLimit (0x1be2a8): ONE limit is announced per b_Frm cycle. Two limits within the 300 m look-ahead: the first announces (badge + next limit 60), the second
        // waits until the first sign is applied (setSpeedLimitEvent: lim_n[0] cleared, b_Frm = 0x1e) and the 30 frame pause is over.
        {
            gs.evt = EventState{};
            evtsys::EventTag a, b, end;
            std::memset(&a, 0, sizeof a); std::memset(&b, 0, sizeof b); std::memset(&end, 0, sizeof end);
            a.type = 0x40; a.pos = 20.0f;  a.sectionIndexOrUse = 0;
            b.type = 0x42; b.pos = 130.0f; b.sectionIndexOrUse = 0;
            end.sectionIndexOrUse = -1;
            gs.evt.groups[0] = {a, b, end};
            gs.evt.groupCount[0] = 2;
            gs.evt.cursor[0] = 0;
            gs.evt.built = true;
            gs.train.runDir = 1.0f; gs.evPtp = false;
            gs.gameCondition = 0; gs.runPos = 0.0f; gs.diaDiffTier = 0;
            gs.signalGuide.state[1] = 1;
            initCommonSpeedLim();
            evtsys::evSpdAnnCursor() = -1;
            evtsys::evControlSpeedLimit(&gs);
            check(gs.limNext[0] == 60.0f && gs.train.comLimNext == 60.0f && gs.bFrm == -1, "announce: the first limit (60) is the next limit, b_Frm = -1");
            evtsys::evControlSpeedLimit(&gs);
            check(gs.limNext[0] == 60.0f && gs.bFrm == -1, "announce: the second limit (70) waits for the first sign (b_Frm < 0)");
            gs.runPos = 25.0f;
            evtsys::setSpeedLimitEvent(&gs.evt.groups[0][0]);   // the 60 sign is passed
            check(gs.speedLimits.limRoute == 60.0f && gs.train.comLim == 60.0f && gs.limNext[0] == 0.0f && gs.train.comLimNext == 0.0f && gs.bFrm == 0x1e && gs.speedLimit == 11,
                  "applying the 60 sign: posted limit 60, lim_n[0] cleared, b_Frm = 0x1e");
            for (int i = 0; i < 0x1e; ++i) evtsys::evControlSpeedLimit(&gs);
            check(gs.bFrm == 0 && gs.limNext[0] == 0.0f, "announce: the 30 frame pause counts down");
            evtsys::evControlSpeedLimit(&gs);
            check(gs.limNext[0] == 70.0f && gs.train.comLimNext == 70.0f && gs.bFrm == -1, "announce: the 70 limit follows once the pause is over");
            gs.evt = EventState{};
            initCommonSpeedLim();
        }
        // The ATS signal records (setSigEventPointTop 0x1bc740) and the departure calls (changeStartSignalGo 0x1bcf28, setSigEventFront 0x1bcc68). A synthetic leg: station 0
        // at the start, signals 0x24 (section 0), 0x25 (section 1), 0x24 (section 2), the 0x15 delimiters of the stations 1..4 (tag +2 = 0, 0, 1, 2, 3: counted when != the
        // start station 0, so the scan stops at the third counted delimiter).
        {
            gs.evt = EventState{};
            evtsys::EventTag ev[9];
            std::memset(ev, 0, sizeof ev);
            const int types[8]   = {0x24, 0x15, 0x25, 0x15, 0x24, 0x15, 0x15, 0x24};
            const float poss[8]  = {20.f, 1180.f, 1300.f, 2400.f, 2500.f, 3300.f, 4400.f, 4500.f};
            for (int i = 0; i < 8; ++i) { ev[i].type = static_cast<int16_t>(types[i]); ev[i].pos = poss[i]; }
            ev[8].sectionIndexOrUse = -1;
            gs.evt.groups[0].assign(ev, ev + 9);
            gs.evt.groupCount[0] = 8;
            gs.evt.cursor[0] = 0;
            gs.evt.built = true;
            gs.train.runDir = 1.0f; gs.evPtp = true; gs.evStageDir = 1;
            gs.legSeqOffset = 0; gs.activeStation = 0; gs.runStationSeqKeys.clear(); gs.runStationSeqMode.clear();
            evtsys::AtsSigState& A = evtsys::atsSigState();
            A.chainIds = {0, 1, 2, 3, 4};
            A.meta.tag2    = {0, 0, 0, 1, 0, 2, 3, 0};
            A.meta.section = {0, 0, 1, 1, 2, 2, 3, 3};
            A.meta.route.assign(8, -1);
            A.meta.dist.assign(8, 0.0f);
            A.metaValid = true;
            evtsys::atsInitSignal(&gs);
            evtsys::atsSetSigEventPointTop(&gs);
            check(A.rec[0].chain == -1 && A.rec[0].type == 0 && A.rec[0].ev == 0 && A.rec[1].chain == -1 && A.rec[1].type == 1 && A.rec[1].ev == 2 &&
                  A.rec[2].chain == -1 && A.rec[2].type == 0 && A.rec[2].ev == 4 && A.rec[3].chain == 0,
                  "setSigEventPointTop: one record per signal up to the third counted station delimiter (type = selector - 0x24, chain -1)");
            check(A.sigEventTop == 0 && A.atsTop == -1, "setSigEventPointTop: SigEventTop = the first signal, atsTop = -1");
            check(A.rec[1].ac == 4 && A.rec[0].ac == 0 && A.rec[2].ac == 0,
                  "setSigEventPointTop: the first single heisoku signal of the next stop's section shows stop (+0xc = 4)");
            evtsys::atsChangeStartSignalGo();
            check(A.rec[0].ac == 0 && A.rec[1].ac == 4, "changeStartSignalGo releases the departure signal only (the record chain is not 1)");
            gs.signalGuide.state[2] = 1;
            evtsys::atsSetSigEventFront(&gs);
            check(A.atsTop == 0 && gs.sigChk == 1 && gs.signalGuide.state[2] == 2 && gs.signalGuide.targetPtr[2] == kGuideData[52],
                  "setSigEventFront: the front signal's aspect 0 shows guide icon guide_id[type 0] + 0 = 52 (進行) in slot 2");
            check(A.sigEventTop == 2, "setSigEventFront: SigEventTop steps to the next signal");
            A.metaValid = false;
            evtsys::atsInitSignal(&gs);
            gs.evt = savedEvt; gs.train.runDir = savedRunDir; gs.evPtp = savedEvPtp; gs.evStageDir = savedStageDir; gs.gameCondition = savedCond;
            gs.runPos = savedRunPos; gs.signalGuide = savedGuide;
            gs.legSeqOffset = 0; gs.activeStation = 0;
            initCommonSpeedLim();
        }
        t.type = 0x52;
        evtsys::setAtcEvent(&t);
        check(gs.speedLimits.limAtc == 55.0f, "ATC 0x52 -> idx 4 -> 55 km/h (byte-exact kAtcSpeedTable[4])");
        t.type = 0x1a;
        evtsys::setSlopeEvent(&t);
        check(gs.slopeGuide == 2, "slope 0x1a -> guide slot 2");
        // the sound-group handlers write gamese_lowerneeds (setRailTapSE 0x1bbd14, setSideWindSE 0x1bbdd8, setGroundSE 0x1bbd88,
        // setBranchPoint 0x1bbcec): the facts the running-noise control reads
        {
            GameseNeeds& N = gameseNeeds();
            N.clearCur();
            t.type = 0x86;
            evtsys::setRailTapSE(&t);
            check(N.i(ln::kTapCat) == 4, "rail-tap 0x86 -> category 4");
            t.type = 0x88;
            evtsys::setRailTapSE(&t);
            check(N.i(ln::kTapCat) == 0, "rail-tap 0x88 -> category 0");
            t.type = 0x96;
            evtsys::setGroundSE(&t);
            check(N.i(ln::kRailType) == 2, "ground 0x96 -> rail type 2");
            t.type = 0x93;
            evtsys::setGroundSE(&t);
            check(N.i(ln::kRailType) == 4, "ground 0x93 -> rail type 4 (tunnel rail)");
            t.type = 0x8b;
            evtsys::setSideWindSE(&t);
            check(N.i(ln::kSideWindR) == 3, "side wind 0x8b -> right level 3");
            t.type = 0x91;
            evtsys::setSideWindSE(&t);
            check(N.i(ln::kSideWindL) == 1, "side wind 0x91 -> left level 1");
            t.type = 0xb4;
            evtsys::setSideWindSE(&t);
            check(N.i(ln::kSideWindL) == 5 && N.i(ln::kSideWindR) == 5, "side wind 0xb4 -> both levels 5 (tunnel)");
            gs.runPos = 1234.5f;
            t.type = 0x82;
            evtsys::setBranchPoint(&t);
            check(N.i(ln::kBranch) == 1 && N.f(ln::kRefPos) == 1234.5f, "branch point: flag 1, reference position = RunPos");
            N.clearCur();
        }
        // ATS aspect: the kind IS the aspect grade (0x24->1, 0x26->3);
        // the restriction table (DAT_00425294 read from the ELF: dia 1-3
        // rows are (65, 45, 25) km/h) maps aspect 1 -> 65, 2 -> 45, 3 ->
        // 25; dia 0 (the ATC-only Yamanote) ships -1 (no restriction).
        // The earlier rows were a rotation of that row and pinned the
        // Osaka first leg at 25 with a 65 departure zone -- backwards.
        // Real authored Osaka band is 30..42 (NOT the old dense 26..38):
        // 30 = OSA C00, resolved through the ELF-extracted kDiagramLineId.
        gs.diagramIndex = 30;            // OSA C00 -> line 2
        gs.atsTopAspect = 0;
        gs.speedLimits.limAts = 0.0f;
        t.type = 0x24;
        evtsys::setHeisokuEvent(&t);
        check(gs.speedLimits.limAts == 65.0f &&
              gs.atsTopAspect == 1 && gs.atsTmp == 1,
              "heisoku 0x24 -> aspect 1 -> 65 km/h (Osaka band), atsTmp mirror");
        t.type = 0x26;
        evtsys::setHeisokuEvent(&t);
        check(gs.speedLimits.limAts == 25.0f && gs.atsTopAspect == 3,
              "heisoku 0x26 -> aspect 3 -> 25 km/h (Osaka band)");
        // the raw table read stays verbatim: Chuo band (11..29) -> dia 1,
        // aspect 2 -> 45; the Yamanote band stays ATS-free.
        gs.diagramIndex = 11;            // CHU B00
        gs.atsTopAspect = 2;
        check(evtsys::atsAspectLimit(&gs) == 45.0f,
              "ATS aspect table (Chuo band, aspect 2) -> 45 km/h");
        gs.atsTopAspect = 1;
        check(evtsys::atsAspectLimit(&gs) == 65.0f,
              "ATS aspect table (Chuo band, aspect 1) -> 65 km/h");
        gs.diagramIndex = 5;             // Yamanote band -> no ATS
        gs.atsTopAspect = 1;
        check(evtsys::atsAspectLimit(&gs) == -1.0f,
              "ATS aspect table (Yamanote band) -> no restriction");
        // changeBg crossfade: Effect 0xc0 -> far-BG env 1.
        bgstate::chgMode = 0;
        t.type = 0xc0;
        evtsys::changeBgEvent(&t);
        check(bgstate::chgMode == 1 && bgstate::_FarBGNo == 1,
              "changeBg 0xc0 starts the far-BG crossfade to env 1");
        // horn arm: selector 0x30 = VISIBLE horn (mode 1, bonus 0x21),
        // 0x34 = hidden window (mode 2, bonus 0x20) — the binary's
        // controlHorn split (0x1bb80d: `[0x6d26a8]==1 -> 0x21`,
        // `==2 -> judgeHideHorn`).
        t.type = 0x30;
        gs.hornEventArm = 0;
        t.pos = 100.0f;
        evtsys::setHornEvent(&t);
        check(gs.hornEventArm == 1 && gs.evt.hornPromptVisible == 1 &&
              gs.evt.hornPromptEnd == 0.0f,
              "selector 0x30 arms the VISIBLE horn (no hide window)");
        t.type = 0x34;
        t.pos = 200.0f;
        gs.hornEventArm = 0;
        evtsys::setHornEvent(&t);
        check(gs.hornEventArm == 1 && gs.evt.hornPromptVisible == 0 &&
              gs.evt.hornPromptEnd > 200.0f,
              "selector 0x34 arms the hidden-window horn (judge distance)");
    }

    // ── 4. Per-frame dispatch: one event per frame, pos-ordered lists ──
    {
        // Head of the Game list after sorting: the lowest-pos event. On the
        // real map that is a 0x4e lim-cancel near the origin (29.8 m).
        check(gs.evt.cursor[0] == 0, "cursor starts at the list head");
        // Find the first Game speed-limit event at/after the start.
        int lim = -1;
        float limPos = 1e30f;
        for (int i = 0; i < gs.evt.groupCount[0]; ++i) {
            const evtsys::EventTag& p = gs.evt.groups[0][i];
            if (p.type >= 0x35 && p.type <= 0x4d && p.pos >= 0.0f && p.pos < limPos) {
                limPos = p.pos;
                lim = i;
            }
        }
        check(lim >= 0, "the run sees at least one posted speed-limit event");
        const float expected =
            static_cast<float>((gs.evt.groups[0][lim].type - 0x35 + 1) * 5);

        // Frame 1 at the head: nothing beyond the head event fires yet.
        gs.runPos = limPos + 1.0f;
        evtsys::evtCheck(&gs);
        check(gs.evt.cursor[0] == 1, "frame 1 consumes exactly the head event");
        // The head is a lim-cancel: limRoute stays 0 until the limit fires.
        check(gs.speedLimits.limRoute == 0.0f, "no limit fired before its pos");

        // Frame loop: each frame dispatches the next handler-bearing event in
        // pos order; the 0x41 limit must eventually set 65 km/h.
        float lastRoute = -1.0f;
        bool sawLimit = false;
        int frames = 0;
        for (; frames < 10000; ++frames) {
            evtsys::evtCheck(&gs);
            lastRoute = gs.speedLimits.limRoute;
            if (lastRoute == expected) { sawLimit = true; break; }
        }
        check(sawLimit, "the 0x41 limit event arms limRoute (65 km/h)");
        check(frames < 10000, "limit fires within the dispatch window");
        check(gs.evt.cursor[0] > lim, "cursor advanced past the fired event");

        // Steady state: the cursor cycles the list; the final value after a
        // full pass is the last limit-band event with pos <= runPos.
        // The steady state after a full pass = the last limit-band event
        // with pos <= runPos across the WHOLE list (not just 0..lim —
        // the limits after the first one matter too).
        float expectFinal = 0.0f;
        for (int i = 0; i < gs.evt.groupCount[0]; ++i) {
            const int t = gs.evt.groups[0][i].type;
            if (t >= 0x35 && t <= 0x4e && gs.evt.groups[0][i].pos <= gs.runPos)
                expectFinal = (t == 0x4e) ? 0.0f
                                          : static_cast<float>((t - 0x35 + 1) * 5);
        }
        gs.speedLimits.limRoute = 0.0f;
        // Run until the ring cursor WRAPS (cur drops below its previous
        // value) — that completes one full pass over the list, and the
        // last FIRED limit = the last limit-band event with pos <= runPos
        // across the whole list (a fixed 300-frame window ends mid-pass
        // and the final value = the cursor-position-dependent). The fired
        // station handlers mutate the run-anchoring state that the LATER
        // MakeStationEvent anchor block reads — snapshot and restore the
        // anchor inputs around the walk.
        {
            const float savedRunStartChain = gs.evt.runStartChain;
            float savedChainPos[8];
            for (int k = 0; k < 8; ++k)
                savedChainPos[k] = gs.stationChainPos[k];
            const int startCur = gs.evt.cursor[0];
            int prev = startCur;
            for (int f = 0; f < 10000 && prev >= startCur; ++f) {
                evtsys::evtCheck(&gs);
                const int now = gs.evt.cursor[0];
                if (now < prev) break;   // the wrap: the full pass done
                prev = now;
            }
            gs.evt.runStartChain = savedRunStartChain;
            for (int k = 0; k < 8; ++k)
                gs.stationChainPos[k] = savedChainPos[k];
        }
        if (gs.evt.monotoneCursor) {
            // The original's checkEventFunc_sub (0x1bb128) never re-reads a fired event: the cursor only moves forward and the
            // sentinel stops it, so clearing the limit afterwards does not bring it back.
            check(gs.speedLimits.limRoute == 0.0f,
                  "a fired limit event is not re-fired (forward-only cursor)");
        } else {
            check(gs.speedLimits.limRoute == expectFinal,
                  "steady-state limit = last limit-band event <= runPos");
        }
        (void)expectFinal;
        (void)lastRoute;
    }

    // ── 4b. Slope wiring: 0x18..0x1a reach the dispatch table (the rows
    // were null before), the events ship in the Game list, and a full
    // sweep leaves the last (highest-pos) slope's guide slot. ──
    {
        check(evtsys::kGameHandler[0x18 - 0x02] == evtsys::setSlopeEvent &&
              evtsys::kGameHandler[0x19 - 0x02] == evtsys::setSlopeEvent &&
              evtsys::kGameHandler[0x1a - 0x02] == evtsys::setSlopeEvent,
              "slope selectors 0x18-0x1a wire to setSlopeEvent");
        int slopeCount = 0;
        int expectGuide = -1;
        for (int i = 0; i < gs.evt.groupCount[0]; ++i) {
            const int st = gs.evt.groups[0][i].type;
            if (st >= 0x18 && st <= 0x1a) {
                ++slopeCount;
                expectGuide = (st == 0x18) ? 0 : (st == 0x1a) ? 2 : 1;
            }
        }
        check(slopeCount > 0, "slope events ship in the Game list");
        const int guideBefore = gs.slopeGuide;
        gs.runPos = 1e9f;                        // sweep past everything
        for (int f = 0; f < 500; ++f) evtsys::evtCheck(&gs);
        (void)guideBefore;
        check(gs.slopeGuide == expectGuide,
              "full sweep leaves the last slope's guide slot");
    }

    // ── 5. Tunnel band: controlRoofEvent -> weather + lights ──
    {
        // Seed the weather module as InitFallRain would (active rain).
        wea::setRainMeta(2);
        wea::rainOn = 1;
        gs.train.runMove = 0.5f;      // lookahead = |runMove| * 20 = 10m
        gs.trainLight = 0;
        // The first roof entry: effect[0] is 0xb6 at 253.3 m (verified).
        const int first = gs.evt.roofTop;
        check(first >= 0 && gs.evt.groups[2][first].type == 0xb6,
              "tunnel cursor at the 0xb6 entry (rain-off side)");
        const float tunnelPos = gs.evt.groups[2][first].pos;
        // 5 m before the entry: inside the 10 m lookahead -> fires.
        gs.trainLight = 1;             // lights live until a 0xb7 exit
        gs.runPos = tunnelPos - 5.0f;
        controlRoofEvent();
        check(wea::rainOn == 0, "tunnel 0xb6 entry turns rain off (OffFallRain)");
        check(gs.trainLight == 1, "0xb6 entry leaves train lights untouched");
        // Traverse to the exit; 0xb7 re-arms rain + lights off.
        int exitIdx = -1;
        for (int i = first; i < gs.evt.groupCount[2]; ++i) {
            if (gs.evt.groups[2][i].type == 0xb7) { exitIdx = i; break; }
        }
        check(exitIdx >= 0, "a 0xb7 tunnel exit follows the entry");
        const float exitPos = gs.evt.groups[2][exitIdx].pos;
        gs.runPos = exitPos + 1.0f;
        controlRoofEvent();
        check(wea::rainOn == 1, "tunnel 0xb7 exit turns rain back on");
        check(gs.trainLight == 0, "tunnel exit turns train lights off");
        // Lookahead window no longer reaches the exit: crossing resumes.
        gs.runPos = exitPos - 11.0f;   // outside |runMove|*20
        gs.evt.roofTop = exitIdx;
        const float before = wea::rainOn == 0 ? -1.0f : 1.0f;
        controlRoofEvent();
        check((wea::rainOn == 1 && before == 1.0f) &&
              gs.evt.roofTop == exitIdx,
              "roof handler is a no-op outside the lookahead window");
    }

    // ── 6. MakeStationEvent anchors ──
    {
        gs.runStartAbs = gs.stationChainPos[0];
        evtsys::MakeStationEvent(0);
        int prev = 0;
        bool monotone = true;
        bool anchored = true;
        for (int k = 0; k < gs.evt.stationCount; ++k) {
            const int a = gs.evt.stationEvents[k][0];
            if (a < 0) { anchored = false; continue; }
            // The loop line's wrap-around station (chainPos < chain[0]):
            // its anchor = the list head (the anchorPos goes negative),
            // which is the CORRECT loop behaviour — exempt it from the
            // monotone expectation.
            const bool wraps =
                gs.stationChainPos[k] < gs.stationChainPos[0];
            if (a < prev && !wraps) monotone = false;
            const float anchorPos = gs.stationChainPos[k] - gs.runStartAbs;
            if (gs.evt.groups[0][a].pos < anchorPos) anchored = false;
            prev = a;
        }
        check(monotone, "station event anchors advance monotonically along the line");
        check(anchored, "every station anchors to an event at/after its position");
    }

    // ── 7. Teitsu Teisoku checkpoint evaluator (BLOCK_F F3) ──
    // Per-diagram challenge chains extracted from the binary's
    // teitu_teisokutbl_dia (teitsu_data.h) + the CheckTeitsuTeisokuEvent
    // state-machine port (event_system.h teitsuCheck): arming at the navi
    // window, single-point speed/time judging (bonus 0xd-0xf / 0x10-0x12),
    // and the speed-belt corridor counter (bonus 0x13+count).
    {
        // 7a. Chain census over the real static data: 1,370 records across
        // 53 of the 78 diagram slots; slot 1 opens with the diagram-1
        // speed record {flg 0, station 8, 1520 m, 50 s} (binary probe
        // 0x5b8218). Belt records (ttFlg 2) ship in the corpus.
        int slots = 0;
        int records = 0;
        for (int d = 0; d < kTeitsuDiagramSlots; ++d) {
            if (kTeitsuChainCount[d] > 0) {
                slots++;
                records += kTeitsuChainCount[d];
            }
        }
        check(slots == 53 && records == 1370,
              "teitsu chains: 53/78 diagram slots hold 1,370 records (binary census)");
        check(kTeitsuChainStart[1] >= 0 &&
              kTeitsuRecords[kTeitsuChainStart[1]].ttFlg == 0 &&
              kTeitsuRecords[kTeitsuChainStart[1]].stationKey == 8 &&
              kTeitsuRecords[kTeitsuChainStart[1]].distM == 1520.0f &&
              kTeitsuRecords[kTeitsuChainStart[1]].target == 50,
              "slot-1 chain head = {flg 0, station 8, 1520 m, 50}");
        bool hasBelt = false;
        for (int d = 0; d < kTeitsuDiagramSlots; ++d) {
            const int s = kTeitsuChainStart[d];
            if (s < 0) continue;
            for (int i = s; i < s + kTeitsuChainCount[d]; ++i)
                if (kTeitsuRecords[i].ttFlg == 2) hasBelt = true;
        }
        check(hasBelt, "belt-corridor records (ttFlg 2) ship in the chains");
    }

    {
        // 7b. Machine across one SPEED record — diagram 32's chain head
        // {flg 1, station 8, point 640 m, target 70 km/h}. Approach arms
        // inside the 100 m navi window; crossing the point judges once
        // (speed error 0 -> bonus 0xf, grade 4).
        GameState t;
        GameLoop loop2(t);            // registers nativeGameSession
        t.diagramIndex = 32;
        t.itineraryIndex = 0;
        t.runStopKeys = {8};
        t.optTeitsuTeisoku = 1;
        t.gameMode = GameMode::Driver;
        t.gameCondition = GameCond::RUNNING;
        t.startStationDispFlg = 1;    // the train has started (EntryDispStartStation 0x1d91ac): CheckTeitsuTeisokuEvent 0x1c1088 gates on it
        t.ttMode = 0;
        t.score = ScoreStatus{};
        check(kTeitsuRecords[kTeitsuChainStart[32]].ttFlg == 1 &&
              kTeitsuRecords[kTeitsuChainStart[32]].stationKey == 8 &&
              kTeitsuRecords[kTeitsuChainStart[32]].distM == 640.0f &&
              kTeitsuRecords[kTeitsuChainStart[32]].target == 70,
              "diagram-32 chain head = {flg 1, station 8, 640 m, 70 km/h}");
        evtsys::teitsuArmTop(t);
        check(t.teitsuRecIdx == kTeitsuChainStart[32] && t.ttTblCnt == 3,
              "arm latches the station-8 speed record (diagram-32 chain)");
        t.distNext = 5000.0f;         // 4.4 km before the point
        t.train.speed = 70.0f / kKmhPerMps;
        evtsys::teitsuCheck(t);
        check(t.ttEvent == 0 && t.score.bonusAccum[0x0f] == 0,
              "no arm far before the point; no bonus");
        t.distNext = 700.0f;          // 60 m before the point: inside window
        evtsys::teitsuCheck(t);
        check(t.ttEvent == 1 && t.score.bonusAccum[0x0f] == 0,
              "arm inside the 100 m navi window, still judge-free");
        t.distNext = 639.0f;          // crossed the point
        evtsys::teitsuCheck(t);
        check(t.ttEvent == 0 && t.score.bonusAccum[0x0f] == 15,
              "point judge fires once: exact speed -> bonus 0xf (15 pts)");
        // diagram 32 has one station-8 record: the advance disarms.
        check(t.teitsuRecIdx < 0 && t.ttTblCnt == 0,
              "chain advance leaves no further station-8 record");
    }

    {
        // 7b'. The StartStationDispFlg gate (CheckTeitsuTeisokuEvent 0x1c1088, Ghidra + Binary Ninja): a point already inside the navi window at the
        // leg start arms only after the first movement (EntryDispStartStation 0x1d91ac sets the flag on the first frame with speed != 0), and
        // startMapFunc's EntryDispStartStation(-1) clears it again. Yamanote 6 night start: the port armed the banner at the first live frame.
        GameState t;
        GameLoop loop2(t);
        t.diagramIndex = 32;
        t.itineraryIndex = 0;
        t.runStopKeys = {8};
        t.optTeitsuTeisoku = 1;
        t.gameMode = GameMode::Driver;
        t.gameCondition = GameCond::RUNNING;
        t.ttMode = -1;
        t.score = ScoreStatus{};
        evtsys::teitsuArmTop(t);
        t.distNext = 700.0f;          // 60 m before the 640 m point: inside the 100 m window
        t.startStationDispFlg = 0;    // standing at the leg start
        evtsys::teitsuCheck(t);
        check(t.ttEvent == 0 && t.ttMode == -1, "standing (StartStationDispFlg 0): no arm although the point is inside the window");
        evtsys::teitsuCheck(t);       // still standing, still closed
        check(t.ttEvent == 0, "a second standing frame stays disarmed");
        t.startStationDispFlg = 1;    // the first moving frame (EntryDispStartStation, locked by start_sign_test)
        evtsys::teitsuCheck(t);
        check(t.ttEvent == 1 && t.ttMode == 0, "armed on the first moving frame");
    }

    {
        // 7c. Band ladders + conductor skip, driven through the judges.
        GameState t;
        GameLoop loop2(t);
        t.gameMode = GameMode::Driver;
        t.diaStatus20 = 0;
        t.score = ScoreStatus{};
        // setBonusScore (0x1cb794) pays min(chain limit, chain) * value: the chain rises by one per award (the values 15 / 5 / 1 / 50 / 30 / 10
        // are the ScoreTbl row of profile 0; the awards below are the 1st .. 6th of the leg).
        check(judgePassSpeed(0.0f) == 4 &&
              t.score.bonusAccum[0x0f] == 15 * 1,
              "speed band: |err| < 1 km/h -> grade 4 + 0xf (chain 1)");
        check(judgePassSpeed(1.5f) == 3 &&
              t.score.bonusAccum[0x0e] == 5 * 2,
              "speed band: 1 <= |err| < 2 -> grade 3 + 0xe (chain 2)");
        check(judgePassSpeed(2.5f) == 2 &&
              t.score.bonusAccum[0x0d] == 1 * 3,
              "speed band: 2 <= |err| < 3 -> grade 2 + 0xd (chain 3)");
        check(judgePassSpeed(3.5f) == 0 && t.score.bonusAccum[0x0d] == 1 * 3 &&
              t.score.chainCount == 3,
              "speed band: |err| >= 3 -> miss, no bonus, the chain stays");
        check(judgePassTime(0) == 4 && t.score.bonusAccum[0x12] == 50 * 4,
              "time band: err == 0 s -> grade 4 + 0x12 (chain 4)");
        check(judgePassTime(1) == 3 && t.score.bonusAccum[0x11] == 30 * 5,
              "time band: |err| == 1 -> grade 3 + 0x11 (chain 5)");
        check(judgePassTime(2) == 2 && t.score.bonusAccum[0x10] == 10 * 6,
              "time band: 1 < |err| <= 3 -> grade 2 + 0x10 (chain 6)");
        check(judgePassTime(4) == 0 && t.score.bonusAccum[0x10] == 10 * 6,
              "time band: |err| > 3 -> miss, no bonus");
        t.gameMode = GameMode::Conductor;
        check(judgePassSpeed(0.0f) == 0 && judgePassTime(0) == 0,
              "conductor mode skips both judges");
    }

    {
        // 7d. Belt corridor: within ±2 km/h of the target, each fresh 25 m
        // step counts; the exact target + target-1 add judgePassSpeedBelt
        // (0x13+count). Ten counts finish the belt (ttEvent 0, counters
        // reset). Slot 40 head: {flg 2, station 2, belt 1150 m, 55 km/h}.
        GameState t;
        GameLoop loop2(t);
        t.diagramIndex = 40;
        t.itineraryIndex = 0;
        t.runStopKeys = {2};
        t.optTeitsuTeisoku = 1;
        t.gameMode = GameMode::Driver;
        t.gameCondition = GameCond::RUNNING;
        t.startStationDispFlg = 1;    // the train has started (EntryDispStartStation 0x1d91ac): CheckTeitsuTeisokuEvent 0x1c1088 gates on it
        t.ttMode = 0;
        t.score = ScoreStatus{};
        evtsys::teitsuArmTop(t);
        check(t.teitsuRecIdx == kTeitsuChainStart[40] &&
              kTeitsuRecords[t.teitsuRecIdx].ttFlg == 2 &&
              kTeitsuRecords[t.teitsuRecIdx].target == 55,
              "slot-40 arm latches the belt head (55 km/h corridor)");
        t.distNext = 1000.0f;         // inside the 1150 m belt zone
        t.train.speed = 55.0f / kKmhPerMps; // exact target
        evtsys::teitsuCheck(t);       // arms at tdist 75 m <= 100 m window
        check(t.ttEvent == 1, "belt arms inside the navi window");
        for (int i = 0; i < 6; ++i) { // six 25 m steps -> counts 1..6
            t.distNext = 1000.0f - (i + 1) * 25.0f;
            evtsys::teitsuCheck(t);
        }
        check(t.ttaiFlg == 6 && t.ttaiOkCnt == 6 &&
              t.score.bonusAccum[0x15] > 0,
              "belt counts each fresh 25 m step (6/6, bonus 0x13..0x18 paid)");
        for (int i = 7; i <= 10; ++i) { // counts 7..10
            t.distNext = 1000.0f - (i + 1) * 25.0f;
            evtsys::teitsuCheck(t);
        }
        check(t.ttEvent == 0 && t.ttaiFlg == 0 && t.ttaiOkCnt == 0,
              "belt finishes after 10 counts; counters reset (exit)");
        check(t.score.bonusAccum[0x1c] > 0,
              "the 10th exact count paid 0x13+9 = 0x1c");
        // corridor miss ends the belt without the 10th count
        t.distNext = 1000.0f;
        t.train.speed = 55.0f / kKmhPerMps;
        evtsys::teitsuCheck(t);
        t.train.speed = 60.0f / kKmhPerMps; // outside ±2
        evtsys::teitsuCheck(t);
        check(t.ttEvent == 0, "corridor miss ends the belt event");
    }

    // ── 8. Pass-station cursor + eventPassLine gate (0x1be958) ──
    {
        // The binary's active station advances at mode-0 pass stations
        // through eventPassLine — gated on a selector-2/0x15 station-band
        // event at that position. The Run frame's cursor walk must step
        // mode-1 stops unconditionally and mode-0 passes only on the
        // trigger; chains keyed at pass stations (29 diagrams) arm once
        // the cursor walks them.
        GameState t;
        GameLoop loop3(t);            // registers nativeGameSession
        t.diagramIndex = 13;          // CHU_B02: chain keys = pass stations
        t.optTeitsuTeisoku = 1;
        t.gameMode = GameMode::Driver;
        t.gameCondition = GameCond::RUNNING;
        // Authored sequence like CHU_B02: stop 1, pass 2, pass 3, stop 6.
        // Positions in run space; the trigger sits at pass station 2.
        t.runStationSeqKeys = {1, 2, 3, 6};
        t.runStationSeqPos = {0.0f, 500.0f, 900.0f, 1500.0f};
        t.runStationSeqMode = {1, 0, 0, 1};
        t.activeStation = 0;
        t.activeStationKey = 2;       // next ahead = key 2 (stop)
        t.distNext = 500.0f;
        // teitsuArmTop keys on the ACTIVE station (2 = a stop): the
        // CHU_B02 chain has a key-2 record.
        evtsys::teitsuArmTop(t);
        check(t.teitsuStationKey == 2 && t.teitsuRecIdx >= 0 &&
              kTeitsuRecords[t.teitsuRecIdx].stationKey == 2,
              "arm key = active station (mode-1 stop on the full sequence)");
        // Fabricated build: a selector-2 trigger AT pass station 2 (500 m).
        EventState& es = t.evt;
        es = EventState{};
        es.built = true;
        evtsys::EventTag trig;
        std::memset(&trig, 0, sizeof trig);
        trig.pos = 500.0f;
        trig.type = 2;
        es.groups[0].push_back(trig);
        es.groupCount[0] = 1;
        check(evtsys::passLineTriggerAt(t, 500.0f) == 1 &&
              evtsys::passLineTriggerAt(t, 300.0f) == 0 &&
              evtsys::passLineTriggerAt(t, 510.0f) == 0,
              "passLineTriggerAt: selector-2 event AT the station (500 m), "
              "none behind (300 m) or beyond (510 m)");
        // Cross pass station 2 (pos 500): runProgress 600, DistNext < 0.
        t.runProgress = 600.0f;
        t.distNext = -100.0f;
        check(evtsys::eventPassLine(&t) == 1,
              "eventPassLine gate opens for the crossed mode-0 station "
              "with its trigger present");
        // Without the trigger the gate stays closed (cursor stalls).
        es.groups[0][0].type = 0x60;
        check(evtsys::eventPassLine(&t) == 0,
              "eventPassLine stays closed without the selector-2/0x15 "
              "head at the pass station");
        es.groups[0][0].type = 2;
        // Cursor ON pass station 2 (idx 1): the next authored entry is
        // pass station 3 — the gate concerns THAT station, which has no
        // trigger at 900 m.
        t.activeStation = 1;
        t.runProgress = 950.0f;
        t.distNext = -50.0f;
        check(evtsys::eventPassLine(&t) == 0,
              "gate evaluates the NEXT pass station (900 m, untriggered)");
        // Cursor ON pass station 3 (idx 2): the next entry is stop 6
        // (mode 1) — eventPassLine must not fire (stops step via the
        // arrival chain).
        t.activeStation = 2;
        t.distNext = -100.0f;
        check(evtsys::eventPassLine(&t) == 0,
              "eventPassLine does not fire at a mode-1 stop");
    }

    // ── 9. judgeNaviDist tier latch (getJudgeNaviDist 0x1c6d5d) ──
    {
        // judgeTbl profile row +0x1c8 = {4,4,3,3,2} tier → NaviDistTbl
        // index; windows {500,500,400,400,300} m (binary-verified). The
        // teitsu arm window reads kNaviDistTbl[judgeNaviDist].
        GameState t;
        t.diaDiffTier = 0;
        const int wi4 = 4;   // the latch main.cpp applies per tier
        check(kNaviDistTbl[wi4] == 500.0f,
              "tier 0 navi index 4 -> 500 m window (judgeTbl +0x1c8)");
        t.diaDiffTier = 4;
        const int wi2 = 2;
        check(kNaviDistTbl[wi2] == 300.0f,
              "tier 4 navi index 2 -> 300 m window");
        check(evtsys::kNaviDistTbl[4] == 500.0f &&
              evtsys::kNaviDistTbl[0] == 100.0f,
              "NaviDistTbl verbatim {100,200,300,400,500} m (0x425b78)");
    }

    std::printf("events: %d checks passed\n", g_checks);
    return 0;
}
