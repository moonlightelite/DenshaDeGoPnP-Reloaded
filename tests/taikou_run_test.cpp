// tests/taikou_run_test.cpp - the other-train system (src/gamelogic/taikou_run.h) against the probed ORIGINAL.
//
// Ground truth: /proc/PID/mem reads of the original game on the RPi5 (tools/lane/orig_taikou_probe.sh): _TaikouList
// (51 entries on Yamanote diagram 01), and the _riltrain slot of entry 24 (row key 8, aux 0x6c, kind 5, 70 km/h):
//   cum 456.3 m: accelPhase 151.90, speed 0.3241 m/frame (braking began 160 m before the stop marker, stop at 607.97)
//   cum 552.0 m: accelPhase  56.19, speed 0.2617
//   cum 571.2 m: accelPhase  36.99, speed 0.1723
//   cum 584.9 m: accelPhase  23.25, speed 0.1082
// and the row words tools/extract_taikou_ext.py reads from the ELF.
#include "../src/assets/allz.h"
#include "../src/gamelogic/taikou_run.h"
#include "../src/gamelogic/taikou_tlist_table.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace dgf;

static int g_fails = 0, g_checks = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}
static bool Near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }

int main() {
    // the km/h -> m/frame literal (0x3b97b425)
    Check(Near(tkrun::kmhToMetersPerFrame() * 70.0f, 0.3241f, 1e-4f), "70 km/h = 0.3241 m/frame");

    // every table has its parallel ext rows
    int tables = 0, rows = 0;
    for (const TaikouTable& t : kTaikouTables) {
        int n = 0;
        const TaikouRecordExt* e = taikouExtNamed(t.name, &n);
        Check(e != nullptr && n == t.count, "ext rows parallel to the table rows");
        ++tables;
        rows += t.count;
    }
    Check(tables == 72 && rows == 1999, "72 tables, 1999 rows");

    // A1 rows probed in the original's list
    const TaikouTable* a1 = taikouTableForDiagramName("YAMANOTE 01");
    int n1 = 0;
    const TaikouRecordExt* x = a1 ? taikouExtNamed(a1->name, &n1) : nullptr;
    Check(a1 && x && n1 == a1->count, "A1 + ext");
    if (a1 && x) {
        Check(a1->records[0].stationKey == 8 && a1->records[0].selector == 0x105 && a1->records[0].auxId == 0x6c &&
                  a1->records[0].trainForm == 130 && x[0].kind == 5 && x[0].speedKmh == 70,
              "A1 row 0 = key 8 / 0x105 / 0x6c / form 130 / kind 5 / 70 km/h");
        Check(x[2].kind == 2 && x[2].speedKmh == 90 && Near(x[2].posParamA, 0.0004f, 1e-7f),
              "A1 row 2 = kind 2 / 90 km/h / posA 0.0004");
        Check(a1->records[72].trainForm == 186 && x[72].kind == 0 && x[72].speedKmh == 0, "A1 row 72 = form 186, kind 0");
    }

    // The pass tables of the other lines by the diagram titles the run carries (the extracted schedule names, spelled with a space): "CHU B13" -> B13,
    // "OSA C04" -> C4, "TOK D05" -> D5 (the underscore spelling of the old lookup stays); the lecture rows and the conductor titles have none.
    {
        const char* titles[] = {"CHU B13", "OSA C04", "TOK D05", "CHU_B13", "TOK_D05"};
        const char* names[] = {"B13", "C4", "D5", "B13", "D5"};
        for (int i = 0; i < 5; ++i) {
            const TaikouTable* tt = taikouTableForDiagramName(titles[i]);
            Check(tt != nullptr && std::strcmp(tt->name, names[i]) == 0, "the line diagram titles map to their pass tables");
        }
        Check(taikouTableForDiagramName("CHU B00") == nullptr && taikouTableForDiagramName("TOK COND") == nullptr &&
                  taikouTableForDiagramName("CHU CONDUCTOR B02") == nullptr && taikouTableForDiagramName("JOIN") == nullptr,
              "lecture / conductor / join titles have no pass table");
    }

    // ___run braking profile against the probed original
    tkrun::Train t;
    t.used = true;
    t.moveMode = 0;
    t.posB = 70.0f * tkrun::kmhToMetersPerFrame();
    t.speed = t.posB;
    t.accel = 151.90f;
    t.cum = 456.3f;
    struct S {
        float acc, spd;
    } want[] = {{56.19f, 0.2617f}, {36.99f, 0.1723f}, {23.25f, 0.1082f}};
    int wi = 0;
    int guard = 0;
    while (wi < 3 && guard++ < 5000) {
        tkrun::advanceSpeed(t);
        if (t.accel <= want[wi].acc) {
            Check(Near(t.speed, want[wi].spd, 0.01f), "braking speed matches the original at the sampled accelPhase");
            Check(Near(t.cum, 456.3f + (151.90f - want[wi].acc), 0.5f), "cum advances with the accelPhase drain");
            ++wi;
        }
    }
    Check(wi == 3, "reached all three sample points");
    while (t.accel != 0.0f && guard++ < 20000) tkrun::advanceSpeed(t);
    Check(t.accel == 0.0f && t.posB == 0.0f && t.speed == 0.0f, "the train comes to rest (accelPhase < 0.02 resets)");
    Check(Near(t.cum, 456.3f + 151.90f, 1.0f), "the train stops where accelPhase reached 0 (stop marker)");

    // ___accel: speed rises by posParamA per frame up to posParamB (original entry 8: 0.0004/frame, 90 km/h)
    tkrun::Train a;
    a.moveMode = 1;
    a.posA = 0.0004f;
    a.posB = 90.0f * tkrun::kmhToMetersPerFrame();
    for (int i = 0; i < 90; ++i) tkrun::advanceSpeed(a);
    Check(Near(a.speed, 0.036f, 1e-3f), "accel: 90 frames -> 0.036 m/frame");
    for (int i = 0; i < 5000; ++i) tkrun::advanceSpeed(a);
    Check(Near(a.speed, a.posB, 1e-6f), "accel: capped at posParamB");

    // __disptrain layout (0x1b4ee8 / queueTrainModelTime 0x1b3a64) for the 130 formation, trainform key 36 (row 0x56bc3c):
    // 180 182 183 184 182 183 185 182 183 185 699 (699 = model 181 + 0x206: the model flag). The lane trace tk1 (original, Osaki
    // standstill, GL frame 4498) draws the 11 cars of the oncoming train in that order, the body index counts 1749 984 1548 960 984 1548
    // 1416 984 1548 1416 1749 (models 180 182 183 184 182 183 185 182 183 185 181), 20 m apart (depth steps 19.8..20.0).
    {
        tkrun::Train tr;
        tr.form = 130;
        tr.neg = 1;   // line direction 0 -> trainId -1 -> negTrainId +1; formSign -1 (130 >= 0x5f): dirSign +1, the list keeps the row order
        std::vector<tkrun::CarLayout> lay;
        Check(tkrun::layoutTrain(tr, lay) && lay.size() == 11, "form 130: 11 cars");
        if (lay.size() == 11) {
            Check(lay[0].part == 0 && lay[10].part == 10, "form 130 / dirSign +1: row order");
            Check(!lay[0].flipped && lay[10].flipped && lay[10].modelId == 181, "form 130: only the alias tail car carries the model flag (181)");
            bool allMid = true;
            for (int i = 1; i < 10; ++i) allMid = allMid && !lay[static_cast<size_t>(i)].flipped;
            Check(allMid, "form 130: the middle cars are unflagged");
            bool pitchOk = true;
            for (int i = 0; i < 10; ++i)
                pitchOk = pitchOk && Near(lay[static_cast<size_t>(i + 1)].s - lay[static_cast<size_t>(i)].s, 20.0f, 0.2f);
            Check(pitchOk, "form 130: car centres 20 m apart (half lengths 10.0 + 10.0)");
            Check(Near(lay[0].s, 10.0f, 0.3f), "form 130: the first car's centre is one half length behind the head (neg * h0)");
            Check(Near(lay[0].mid, 6.87f, 0.01f), "form 130 car 0: bogie mid (6.82 + 6.92) / 2");
        }
        tr.neg = -1;   // line direction 1: dirSign -1 -> the reversed list
        if (tkrun::layoutTrain(tr, lay) && lay.size() == 11) {
            Check(lay[0].part == 10 && lay[10].part == 0, "form 130 / dirSign -1: the reversed list");
            Check(lay[0].flipped && !lay[10].flipped, "form 130 / reversed: the flagged car comes first");
            Check(Near(lay[1].s - lay[0].s, -20.0f, 0.2f), "form 130 / neg -1: the cars trail toward lower route distance");
        }
        // Chuo form 18 (formSign +1, trainform key 18, ids < 0x5f): every id toggles by 0x206, so the unaliased cars are flagged
        // and the aliased last car (608) is not.
        tkrun::Train ch;
        ch.form = 18;
        ch.neg = -1;   // line direction 1: dirSign +1 (formSign +1), the row order
        std::vector<tkrun::CarLayout> cl;
        if (tkrun::layoutTrain(ch, cl) && cl.size() == 10) {
            bool toggled = cl[0].flipped && cl[1].flipped && !cl[9].flipped;
            Check(toggled, "form 18 (formSign +1): the +-0x206 toggle flags the plain cars and clears the alias car");
        } else {
            Check(false, "form 18 layout");
        }
    }

    // pacing: one game frame per step() call (TaikouControl runs once per game frame, commonMapFunc 0x1e777c), never a function of the loop
    // iteration's dt: the host calls it once per sim frame, and an iteration of k sim frames used to advance the trains k * k frames.
    {
        tkrun::Sys S;
        tkrun::Ctx c;
        c.nextKey = 5;                       // live (nextKey -2 would hold the diagnostic preroll back)
        const int a = tkrun::framesToRun(S, c);
        const int b = tkrun::framesToRun(S, c);
        const int d = tkrun::framesToRun(S, c);
        Check(a == 1 && b == 1 && d == 1, "step runs exactly one game frame per call (no preroll/hold knobs set)");
    }

    // freeTaikou_select (0x1bf200): 13 sweeps by the row's mode word (+0x24) in the order 0, 1, 5, 2, 3, 4, 6..12; param 0 runs all of them, param 2 skips
    // 0 / 1 / 5, any other value skips 0 / 1. Per entry clrPassTrainData (the g_onDespawn seam, also for an entry without a train) and, when the entry
    // holds a train, freeRilTrain (the slot is cleared). The entries' trigger state stays.
    {
        static std::vector<int> order;
        order.clear();
        tkrun::g_onDespawn = [](tkrun::Sys&, int idx) { order.push_back(idx); };
        const uint32_t modes[] = {2, 0, 5, 1, 7, 12, 4, 5};   // entry i has the row mode modes[i]
        static TaikouRecord rows[8];
        auto build = [&](tkrun::Sys& S) {
            S = tkrun::Sys{};
            for (int i = 0; i < 8; ++i) {
                rows[i] = TaikouRecord{};
                rows[i].mode = modes[i];
                tkrun::Entry e;
                e.row = &rows[i];
                e.trigArmed = (i >= 6);        // entries 6, 7 never spawned (armed, no train)
                if (i < 2) {
                    e.slot = i + 1;            // entries 0 and 1 hold the slots 1 and 2
                    S.tr[i + 1].used = true;
                    S.tr[i + 1].entry = i;
                }
                S.list.push_back(e);
            }
        };
        tkrun::Sys S;
        build(S);
        tkrun::freeSelect(S, 0);
        // sweep order by mode: 0 (entry 1), 1 (entry 3), 5 (entries 2, 7), 2 (entry 0), 3 (-), 4 (entry 6), 6 (-), 7 (entry 4), 12 (entry 5)
        const std::vector<int> want0 = {1, 3, 2, 7, 0, 6, 4, 5};
        Check(order == want0, "param 0: all 13 sweeps, in the order 0 1 5 2 3 4 6 .. 12");
        Check(!S.tr[1].used && !S.tr[2].used && S.list[0].slot == -1 && S.list[1].slot == -1, "param 0: the trains are freed (freeRilTrain)");
        Check(S.list[6].trigArmed && S.list[7].trigArmed, "the trigger state of an armed entry is not touched");
        Check(S.despawns == 2, "two trains were freed");
        order.clear();
        build(S);
        tkrun::freeSelect(S, 2);
        const std::vector<int> want2 = {0, 6, 4, 5};
        Check(order == want2, "param 2: the sweeps for modes 0, 1 and 5 are skipped");
        Check(!S.tr[1].used && S.tr[2].used && S.list[1].slot == 2, "param 2: the mode-0 entry keeps its train");
        order.clear();
        build(S);
        tkrun::freeSelect(S, 1);
        const std::vector<int> want1 = {2, 7, 0, 6, 4, 5};
        Check(order == want1, "param 1: only the sweeps for modes 0 and 1 are skipped");
        tkrun::g_onDespawn = nullptr;
    }

    // reMakeTaikouList (0x1bf0a8; callers endMapFunc 0x1e7adc endmode 1 / 2 only): every train is released and every trigger armed again
    // (`trigPtr1 = trigPtr2`); the list, the entries' state (+0x1a4) and phase (+0x1a8) words stay as they were (the list is NOT rebuilt:
    // makeTaikouList 0x1bedd0 returns at once while _TaikouList exists, so a fired entry is otherwise dead for the whole map, also across legs).
    {
        TaikouRecord rows[3] = {};
        tkrun::Sys S;
        for (int i = 0; i < 3; ++i) {
            tkrun::Entry e;
            e.row = &rows[i];
            e.trigArmed = (i == 2);               // entries 0 and 1 fired earlier, entry 2 never did
            e.state = 3 + i;
            e.phase = i;
            if (i < 2) {
                e.slot = i + 1;
                S.tr[i + 1].used = true;
                S.tr[i + 1].entry = i;
            }
            S.list.push_back(e);
        }
        S.built = true;
        const uint32_t gen = S.gen;
        tkrun::reMake(S);
        Check(S.built && S.gen == gen && S.list.size() == 3, "reMake keeps the list (no rebuild)");
        Check(S.list[0].trigArmed && S.list[1].trigArmed && S.list[2].trigArmed, "reMake arms every trigger again");
        Check(!S.tr[1].used && !S.tr[2].used && S.list[0].slot == -1 && S.list[1].slot == -1, "reMake releases the trains");
        Check(S.list[0].state == 3 && S.list[1].state == 4 && S.list[2].state == 5 && S.list[1].phase == 1 && S.list[2].phase == 2,
              "reMake does not touch the state / phase words");
    }

    // The TList path (makeTaikouList 0x1bedd0 `taikouAllDatTbl >= 0` + setTaikouTrig 0x1bec54 + searchTaikouStop 0x1c0fb4): a synthetic DAT container, two objects.
    {
        auto put = [](std::vector<uint8_t>& v, const void* p, size_t n) { v.insert(v.end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n); };
        auto rec = [&](std::vector<uint8_t>& v, int16_t marker, int16_t type, float pos) {
            uint8_t r[36] = {};
            std::memcpy(r + 2, &marker, 2);
            std::memcpy(r + 8, &type, 2);
            const int32_t m1 = -1;
            std::memcpy(r + 0xc, &m1, 4);
            std::memcpy(r + 0x18, &pos, 4);
            put(v, r, 36);
        };
        std::vector<uint8_t> o0, o1;
        rec(o0, 0, 0xb6, -50.0f); rec(o0, 0, 0x15, -2.5f); rec(o0, 0, 0xb7, 10.0f); rec(o0, 0, 0x15, 420.1f); rec(o0, 0, 0x15, 900.0f); rec(o0, -1, 0xffff, -1.0f);
        rec(o1, 0, 0x15, -5.0f); rec(o1, -1, 0xffff, -1.0f);
        std::vector<uint8_t> file = {'D', 'A', 'T', 0};
        const uint32_t cnt = 2, off0 = 8 + 16, off1 = off0 + static_cast<uint32_t>(o0.size()), sz0 = static_cast<uint32_t>(o0.size()), sz1 = static_cast<uint32_t>(o1.size());
        put(file, &cnt, 4); put(file, &off0, 4); put(file, &sz0, 4); put(file, &off1, 4); put(file, &sz1, 4);
        put(file, o0.data(), o0.size()); put(file, o1.data(), o1.size());
        tkrun::TlistObjects objs;
        Check(tkrun::decodeTlistObjects(file.data(), file.size(), objs) && objs.size() == 2, "the DAT container decodes into two objects");
        if (objs.size() == 2) {
            Check(objs[0].size() == 5 && objs[1].size() == 1, "each object ends at the record whose short at +2 is -1 (the terminator is not an event)");
            float stop = 0.0f;
            Check(tkrun::searchTaikouStopIn(objs[0], &stop) && std::fabs(stop - 420.1f) < 1e-3f, "searchTaikouStop: the first type-0x15 record with pos >= 0 (the -2.5 one is skipped)");
            Check(!tkrun::searchTaikouStopIn(objs[1], &stop), "an object whose only stop lies behind the train has no stopInfo");
        }
        Check(!tkrun::decodeTlistObjects(file.data(), 6, objs), "a truncated container is refused");
    }
    // The shipped files (skipped without the game data): the original's Tokaido 44 list is POSITIONAL on TList44_0 (object 20 = 420.1 m, the stop the original's entry-20 train
    // took: lane run tko_t44b slot 2 stopped at cum 420.17), Osaka 31 on TList31_0 (object 1 = 564.1 m, the stop of the lane run's train: cum 564.15).
    {
        const char* roots[] = {"Data", "../dgtyp3zzzz.tar/Data", "$HOME/code/dgtyp3zzzz.tar/Data"};
        auto load = [&](const char* rel, tkrun::TlistObjects& out) -> bool {
            for (const char* r : roots) {
                std::string path = std::string(r) + "/" + rel;
                std::FILE* f = std::fopen(path.c_str(), "rb");
                if (!f) continue;
                std::vector<uint8_t> raw;
                uint8_t buf[65536];
                size_t n;
                while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) raw.insert(raw.end(), buf, buf + n);
                std::fclose(f);
                if (raw.size() > 4 && std::memcmp(raw.data(), "ALLZ", 4) == 0) {
                    try { raw = allzDecompress(raw.data(), raw.size()); } catch (...) { return false; }
                }
                return tkrun::decodeTlistObjects(raw.data(), raw.size(), out);
            }
            return false;
        };
        tkrun::TlistObjects t44, t31;
        if (load("cddata/taikou/tlist44_0.dat", t44) && load("cddata/taikou/tlist31_0.dat", t31)) {
            float s = 0.0f;
            Check(t44.size() == 61 && t31.size() == 2, "TList44_0 has 61 objects, TList31_0 two");
            Check(tkrun::searchTaikouStopIn(t44[20], &s) && std::fabs(s - 420.10f) < 0.02f, "TList44_0 object 20: first stop 420.10 m");
            Check(tkrun::searchTaikouStopIn(t44[21], &s) && std::fabs(s - 1405.61f) < 0.02f, "TList44_0 object 21: first stop 1405.61 m (the stop the computed model gives entry 20)");
            Check(tkrun::searchTaikouStopIn(t31[1], &s) && std::fabs(s - 564.10f) < 0.05f, "TList31_0 object 1: first stop 564.1 m");
            // The original's own runtime list of Tokaido 44 (lane run otr_t44b, list dump at the leg 1 start: `_TaikouList` read from /proc/PID/mem, list_num = 58 = the port's entry
            // count, every entry's trigger and row equal the port's): for each entry i, (stopInfo +0x114 - mainEventPtr +0x11c) / 0x24 = the index of its first stop record inside
            // object i of TList44_0 (-1: stopInfo 0). 58 of 58 equal the index searchTaikouStop (0x1c0fb4) finds in the file's object i: the list is positional on the file.
            static const int kOrigStopIdx[58] = {16, 27, 1, 1, 2, 5, 11, 22, 24, 82, 94, 95, 49, 80, 23, 52, 47, 11, 59, 50, 98, 99, 38, 64, 59, 44, 73, 5, 8, 11, 15, 22, 23, 30, 30,
                                                 35, 44, 44, 64, 18, 79, 82, 95, 49, 8, 14, 79, 76, 67, 63, 59, 40, 45, 45, 87, 49, 0, -1};
            int idxOk = 0;
            for (int i = 0; i < 58 && i < static_cast<int>(t44.size()); ++i) {
                int idx = -1;
                for (size_t k = 0; k < t44[static_cast<size_t>(i)].size(); ++k)
                    if (t44[static_cast<size_t>(i)][k].selector == 0x15 && t44[static_cast<size_t>(i)][k].pos >= 0.0f) { idx = static_cast<int>(k); break; }
                if (idx == kOrigStopIdx[i]) ++idxOk;
            }
            Check(idxOk == 58, "TList44_0: the first stop record of object i sits at the index the original's entry i carries (58 of 58 entries, original memory dump)");
        } else {
            std::printf("taikou_run_test: game data not found, the TList file checks are skipped\n");
        }
        // the generated file table: Tokaido 44 and Osaka 31 read their own files, the Chuo rows 12 / 14 / 16 / 18 and the lecture rows none
        Check(kTaikouTlistFile[44][0] != nullptr && std::strcmp(kTaikouTlistFile[44][0], "cddata/taikou/TList44_0.dat") == 0, "diagram 44 reads TList44_0");
        Check(kTaikouTlistFile[31][0] != nullptr && std::strcmp(kTaikouTlistFile[31][0], "cddata/taikou/TList31_0.dat") == 0, "diagram 31 reads TList31_0");
        Check(kTaikouTlistFile[1][1] != nullptr && kTaikouTlistFile[12][0] == nullptr && kTaikouTlistFile[14][0] == nullptr && kTaikouTlistFile[70][0] == nullptr,
              "diagram 1 has a second segment file, rows 12 / 14 / 70 have none");
    }

    std::printf("taikou_run_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
