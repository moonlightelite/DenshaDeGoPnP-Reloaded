// lines_test.cpp — Chuo/Osaka/Tokaido schedules (Lines): the extracted
// schedule tables (tools/extract_schedules.py → line_schedule_data.h) cross-
// validated against the authored Yamanote rows, per-line diagram/catalog
// wiring through schedule.h + menu_flow.h, and itinerary building. Pure
// logic — no GL/audio/input.

#include "../src/gamelogic/schedule.h"
#include "../src/gamelogic/menu_flow.h"
#include "../src/assets/route_loader.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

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

int main() {
    // ── 1. Extracted table shape ──
    check(kLineScheduleCount == 58,
          "catalog covers 58 non-empty authored schedules (4 authored-empty "
          "slots omitted)");
    check(sizeof(kCHUStationNames) / sizeof(char*) == 32,
          "Chuo catalog: 32 station slots");
    check(sizeof(kTOKStationNames) / sizeof(char*) == 28,
          "Tokaido catalog: 28 station slots");
    check(sizeof(kOSAStationNames) / sizeof(char*) == 19,
          "Osaka catalog: 19 station slots");
    check(sizeof(kYAMStationNames) / sizeof(char*) == 29,
          "Yamanote catalog: 29 station slots");

    // ── 2. Extract-vs-authored cross-validation (byte-level equality) ──
    // The authored Yamanote rows in schedule.h were recovered by hand from
    // the same ELF tables; schedule_Yam_A00/A01 must decode identically.
    {
        // Look up the extracted A00/A01 arrays by catalog name.
        const ExtractedSchedule* a00 = nullptr;
        const ExtractedSchedule* a01 = nullptr;
        for (const ExtractedSchedule& es : kLineSchedules) {
            if (std::strcmp(es.name, "YAM A00") == 0) a00 = &es;
            if (std::strcmp(es.name, "YAM A01") == 0) a01 = &es;
        }
        check(a00 && a01, "catalog contains YAM A00/A01");
        check(a00->count == 2 && a00->entries[0].key == 7 &&
              a00->entries[0].hour == 14 && a00->entries[0].minute == 31 &&
              a00->entries[0].depSec == 0 && a00->entries[0].dwell == 20 &&
              a00->entries[1].key == 8 && a00->entries[1].hour == 14 &&
              a00->entries[1].minute == 33 && a00->entries[1].depSec == 30 &&
              a00->entries[1].dwell == 0,
              "extracted A00 rows match the authored table for row 1 "
              "byte-exact; row 2's authored dwell=20 is corrected to the "
              "binary's 0");
        check(a01->count == 30 &&
              a01->entries[0].key == 7 && a01->entries[0].minute == 31 &&
              a01->entries[0].dwell == 20 &&
              a01->entries[29].key == 7,
              "extracted A01: 30 rows, first (7,14:31,dwell 20), closes at 7");
        // Spot the reverse-direction A02 (keys 25..28,0..): loop wrap order.
        const ExtractedSchedule* a02 = nullptr;
        for (const ExtractedSchedule& es : kLineSchedules)
            if (std::strcmp(es.name, "YAM A02") == 0) a02 = &es;
        check(a02 && a02->count == 12 &&
              a02->entries[0].key == 25 && a02->entries[4].key == 0,
              "extracted A02: 12 rows, wraps 28→0 (reverse loop)");
    }

    // ── 3. Per-line diagram wiring (schedule.h / menu_flow.h) ──
    {
        // Line membership comes from the ELF-extracted kDiagramLineId, not
        // a range test on the id: the authored space is sparse (Chuo owns
        // 11..29 including the four unshipped slots) so Osaka starts at 30
        // and Tokaido at 43.  TOK is 18 rows (D00..D17): `TOK COND` is
        // global 64, in the conductor block, not a line-menu row.
        auto& all = lineSchedules(-1);
        int counts[4] = {0, 0, 0, 0};
        for (const auto& d : all) {
            const int ln = diagramLineId(d.diagramId);
            if (isDriverDiagram(d.diagramId) && ln >= 0 && ln < 4) counts[ln]++;
        }
        check(counts[0] == 11 && counts[1] == 15 && counts[2] == 13 &&
              counts[3] == 18,
              "line diagrams: YAM 11 / CHU 15 / OSA 13 / TOK 18");
        check(diagramCountForLine(0) == 11 && diagramCountForLine(1) == 15 &&
              diagramCountForLine(2) == 13 && diagramCountForLine(3) == 18,
              "menu counts match the line tables");
        // Diagram lookup round-trips every offered row.
        bool allRows = true;
        for (int line = 0; line < 4; ++line) {
            const int n = diagramCountForLine(line);
            for (int i = 0; i < n; ++i) {
                const DiagramSchedule* d = diagramForCursor(line, i);
                if (!d || d->stops.empty()) allRows = false;
            }
            if (diagramForCursor(line, n) != nullptr) allRows = false;
        }
        check(allRows, "diagramForCursor round-trips every line's rows");
        // Specific diagrams.
        const DiagramSchedule* b00 = diagramForCursor(1, 0);
        check(b00 && b00->stops.size() == 2 &&
              b00->stops[0].stationKey == 0 && b00->stops[1].stationKey == 1,
              "CHU B00: 2 stops Tokyo→Kanda");
        const DiagramSchedule* c00 = diagramForCursor(2, 0);
        check(c00 && c00->stops.size() == 2 && c00->stops[0].stationKey == 3,
              "OSA C00: 2 stops starting at key 3 (lecture course)");
        // Every stop key stays inside its line's catalog span.
        bool inSpan = true;
        for (int line = 1; line < 4; ++line) {
            const int n = diagramCountForLine(line);
            for (int i = 0; i < n; ++i) {
                const DiagramSchedule* d = diagramForCursor(line, i);
                for (const ScheduleStop& s : d->stops)
                    if (s.stationKey < 0 ||
                        (line == 1 && s.stationKey >= 32) ||
                        (line == 2 && s.stationKey >= 19) ||
                        (line == 3 && s.stationKey >= 28))
                        inSpan = false;
            }
        }
        check(inSpan, "all extracted stops stay inside the line's key span");
    }

    // ── 4. Station-name resolution ──
    {
        check(std::strcmp(lineStationName(1, 0), "Tokyo") == 0 &&
              std::strcmp(lineStationName(1, 23), "Takao") == 0,
              "Chuo names: key 0 = Tokyo, key 23 = Takao");
        check(std::strcmp(lineStationName(3, 0), "Kyoto") == 0 &&
              std::strcmp(lineStationName(3, 25), "Kobe") == 0,
              "Tokaido names: key 0 = Kyoto (D diagrams start westward), "
              "key 25 = Kobe");
        check(std::strcmp(lineStationName(2, 0), "Osaka") == 0 &&
              std::strcmp(lineStationName(2, 3), "Kyobashi") == 0 &&
              std::strcmp(lineStationName(2, 10), "Tennoji") == 0 &&
              std::strcmp(lineStationName(2, 18), "Fukushima") == 0,
              "Osaka names: key 0 = Osaka, key 3 = Kyobashi and key 10 = Tennoji (the route-select page of diagram 36 reads "
              "Osaka-Kyobashi / Kyobashi-Tennoji with the route boundary keys {0, 3, 10}), key 18 = Fukushima (outer loop order)");
        check(std::strcmp(lineStationName(1, 31), "Otsuki[inh]") == 0,
              "Chuo key 31: inferred continuation slot (exact count match "
              "to the real Matsuhisa..Otsuki run)");
        check(std::strcmp(lineStationName(1, 99), "ST?") == 0,
              "out-of-range keys fall back safely");
    }

    // ── 5. Itinerary + times on a real extracted diagram's line ──
    {
        // YAM A04 (28 stops, full loop) exercises the wrap-around walk.
        const DiagramSchedule* a04 = diagramForCursor(0, 4);
        check(a04 && a04->stops.size() == 28, "YAM A04 exists (28 stops)");
        std::vector<float> dist;
        std::vector<int> keys;
        bool reverse = false;
        const float fakePos[29] = {0, 100, 200, 300, 400, 500, 600, 700, 800,
                                   900, 1000, 1100, 1200, 1300, 1400, 1500,
                                   1600, 1700, 1800, 1900, 2000, 2100, 2200,
                                   2300, 2400, 2500, 2600, 2700, 2800};
        check(buildRunItinerary(*a04, fakePos, 2900.0f, dist, keys, reverse),
              "A04 itinerary builds on a synthetic 29-station chain");
        bool monotone = true;
        for (size_t i = 1; i < dist.size(); ++i)
            if (dist[i] < dist[i - 1]) monotone = false;
        check(monotone, "cumulative distances stay monotone across the wrap");
        // Scheduled-time helpers stay sane for every diagram of every line.
        bool saneTimes = true;
        for (int line = 0; line < 4; ++line) {
            const int n = diagramCountForLine(line);
            for (int i = 0; i < n; ++i) {
                const DiagramSchedule* d = diagramForCursor(line, i);
                for (const ScheduleStop& s : d->stops) {
                    const int t = stopScheduledSeconds(s);
                    if (t < 0 || t >= 24 * 3600) saneTimes = false;
                    if (stopDepartureSeconds(s) < t) saneTimes = false;
                }
            }
        }
        check(saneTimes, "scheduled/departure seconds valid across all lines");
    }

    // ── 6. HUD "NEXT:" station-name resolution is PER-LINE ──
    // Regression: the HUD label called the Yamanote-only stationName() with
    // the running line's schedule keys, so an Osaka run printed Yamanote
    // names — "NEXT: AKIHABARA" (Yamanote key 2) where kOSAStationNames[2]
    // is "Sakuranomiya", and "NEXT: KANDA" (key 1) where kOSA[1] is "Tenma".
    // Catalogs: line_schedule_data.h kCHUStationNames[32] / kOSA[19] /
    // kTOK[28] (tools/extract_schedules.py LINE_NAMES).
    {
        // The exact witnessed symptoms, pinned to the catalog data.
        check(std::strcmp(lineStationDisplayName(2, 2), "Sakuranomiya") == 0,
              "Osaka key 2 resolves to Sakuranomiya (was AKIHABARA)");
        check(std::strcmp(lineStationDisplayName(2, 1), "Tenma") == 0,
              "Osaka key 1 resolves to Tenma (was KANDA)");
        check(std::strcmp(lineStationDisplayName(2, 3), "Kyobashi") == 0,
              "Osaka key 3 is Kyobashi (the witnessed run's start)");
        // Yamanote is unchanged by the fix.
        check(std::strcmp(lineStationDisplayName(0, 2), "HARAJUKU") == 0,
              "Yamanote raw key 2 resolves to HARAJUKU");

        // Negative, corpus-wide: every stop key of every non-Yamanote
        // diagram must resolve INSIDE that line's own catalog. Under the
        // old Yamanote-only lookup this fails for every key whose Yamanote
        // name is not also a name on the running line.
        for (int line = 1; line <= 3; ++line) {
            int catCount = 0;
            const char* const* cat = lineStationCatalog(line, catCount);
            bool allInOwnCatalog = true;
            bool sawKey = false;
            const int n = diagramCountForLine(line);
            for (int i = 0; i < n; ++i) {
                const DiagramSchedule* d = diagramForCursor(line, i);
                if (!d) continue;
                for (const ScheduleStop& s : d->stops) {
                    sawKey = true;
                    const char* got = lineStationDisplayName(line, s.stationKey);
                    if (s.stationKey < 0 || s.stationKey >= catCount) {
                        allInOwnCatalog = false;
                        continue;
                    }
                    // Must be that line's catalog entry (annotation stripped).
                    if (std::strncmp(got, cat[s.stationKey],
                                     std::strlen(got)) != 0)
                        allInOwnCatalog = false;
                    // Must never be an "ST?" / "?" fallback.
                    if (std::strcmp(got, "ST?") == 0 ||
                        std::strcmp(got, "?") == 0)
                        allInOwnCatalog = false;
                }
            }
            check(sawKey && allInOwnCatalog,
                  line == 1 ? "every Chuo stop key resolves in kCHU[32]"
                  : line == 2 ? "every Osaka stop key resolves in kOSA[19]"
                              : "every Tokaido stop key resolves in kTOK[28]");
        }

        // The extractor's provenance annotation "[inh]" (keys past the ELF
        // StAnnounce span) must never reach a user-visible label.
        bool noAnnotation = true;
        for (int line = 0; line <= 3; ++line) {
            int catCount = 0;
            lineStationCatalog(line, catCount);
            for (int k = 0; k < catCount; ++k)
                if (std::strstr(lineStationDisplayName(line, k), "[inh]"))
                    noAnnotation = false;
        }
        check(noAnnotation,
              "no display name leaks the [inh] extraction annotation");
        // …but the underlying catalog still carries it (provenance kept).
        check(std::strstr(lineStationName(1, 31), "[inh]") != nullptr,
              "kCHU[31] Otsuki keeps its [inh] provenance tag in the data");
    }

    std::printf("lines: %d checks passed\n", g_checks);
    return 0;
}
