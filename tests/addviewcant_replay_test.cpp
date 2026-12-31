// addviewcant_replay_test.cpp - replays the ORIGINAL's _addviewcant (0x1dc030; Ghidra and Binary Ninja pseudo-C agree with the port) against what
// the original really did, frame by frame.
//
// Source of the data: tools/lane/orig_physics_probe.sh CAM=1 on the original binary (RPi5, Yamanote 01 from Osaki, P5 to 62 km/h, B1 stop at
// Shinagawa): per sample the view block @0x6d55a0 incl. the function's statics (ril_point 0x6d55a0, cant_comprange 0x6d55a4, cnt 0x6d55cc, cycle
// 0x6d55d0, addviewcant 0x6d55d4, comp_addviewcant 0x6d55d8), _ViewCant (0x6d5614), the ViewType (0x6d55dc), _RunMove and the branch-point flag
// (gamese_lowerneeds+0x1c). tools/lane/addviewcant_excerpt.py cuts blocks of the run into tests/addviewcant_replay_data.h.
//
// The function draws getRand(2) once per call and adds a second cnt step when the draw is non-zero, so a live run can only match the original in
// distribution. The replay feeds the original's own draw (read back from the cnt step: +1 or +2) and its own inputs instead, and compares every
// static after the step with the next sample:
//   state(k) from sample k;  runMove = _RunMove of the frame;  g1c = the flag the step saw (the step ends with ril_point = g1c, so it is sample
//   k+1's ril);  odd = (cnt(k+1) - cnt(k) == 2)  ->  addViewCantStep  ->  compare ril_point, cycle, cant_comprange, addviewcant, comp_addviewcant.
// (cnt itself is read back from the probe, so it is right by construction; ril_point, cycle and the three floats are the real checks.)
// The probe prints floats with 6-7 significant digits (_RunMove with 6 decimals), so the floats are compared within that precision (relative 2e-5,
// 3e-9 rad absolute). Whether _RunMove of the sample or of the next one (or Speed/216) reproduces the step is decided by the data: all four are tried.
//
// The probe reads the frame stamp, _RunMove and the view block with separate reads while the game runs. Two samples with consecutive frame stamps
// can therefore hold view blocks of two game frames: the second pair class below ("spanned") replays TWO steps (comp is smoothed twice, the sin
// is taken at cnt + 1 or + 2, the cnt step is 2..4). A third artifact follows from the function's own two-phase cnt update (the decompile: val,
// cnt++, comp, then the draw's cnt++): a sample read between the two increments shows the same step again with only cnt moved ("re-read").
// A pair that matches none of the three classes is "unexplained" and fails the test.
// Not covered: the flag's 0 -> 1 seed (ril_point 0, g1c 1), which falls into a gap of the frame stamps in this run; the g1c = 1 overrides of
// cant_comprange at the recompute frames inside the branch-point window are covered by the pairs there.
//
// With a probe CSV as argv[1] (or DGF_ADDVIEWCANT_CSV) the same replay runs on the full run and prints the statistics; argv[2] = the lowest
// accepted share of the pairs reproduced as one step (default 0.98). Without a CSV it runs the embedded excerpt.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "addviewcant_replay_data.h"

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, ...) \
    do { \
        if (!(cond)) { \
            std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__); \
            std::printf("\n"); \
            g_fail++; \
        } \
    } while (0)

struct Row {
    int frame = 0;
    float speed = 0, runmove = 0;
    int g1c = 0, ril = 0;
    float crange = 0;
    int cnt = 0, cycle = 0;
    float val = 0, comp = 0, vcant = 0;
    int vt = 0, gc = 0;
};

static std::vector<Row> embedded() {
    std::vector<Row> v;
    for (int i = 0; i < kAddViewCantRowCount; i++) {
        const AddViewCantRow& e = kAddViewCantRows[i];
        Row r;
        r.frame = e.frame; r.speed = e.speed; r.runmove = e.runmove; r.g1c = e.g1c; r.ril = e.ril; r.crange = e.crange; r.cnt = e.cnt;
        r.cycle = e.cycle; r.val = e.val; r.comp = e.comp; r.vcant = e.vcant; r.vt = e.vt; r.gc = e.gc;
        v.push_back(r);
    }
    return v;
}

static std::vector<Row> loadCsv(const char* path) {
    std::vector<Row> v;
    std::ifstream f(path);
    std::string line;
    if (!std::getline(f, line)) return v;
    if (!line.empty() && line.back() == '\r') line.pop_back();   // the probe writes CRLF
    std::vector<std::string> head;
    {
        std::stringstream ss(line);
        std::string c;
        while (std::getline(ss, c, ',')) head.push_back(c);
    }
    std::map<std::string, int> col;
    for (size_t i = 0; i < head.size(); i++) col[head[i]] = static_cast<int>(i);
    for (const char* need : {"frame", "speed", "runmove", "g1c", "ril", "crange", "acnt", "acyc", "aval", "acomp", "vcant", "vt", "gc"})
        if (!col.count(need)) { std::printf("CSV lacks column %s\n", need); return v; }
    while (std::getline(f, line)) {
        std::vector<std::string> c;
        std::stringstream ss(line);
        std::string t;
        while (std::getline(ss, t, ',')) c.push_back(t);
        if (c.size() < head.size()) continue;
        Row r;
        r.frame = std::atoi(c[col["frame"]].c_str());
        r.speed = static_cast<float>(std::atof(c[col["speed"]].c_str()));
        r.runmove = static_cast<float>(std::atof(c[col["runmove"]].c_str()));
        r.g1c = std::atoi(c[col["g1c"]].c_str());
        r.ril = std::atoi(c[col["ril"]].c_str());
        r.crange = static_cast<float>(std::atof(c[col["crange"]].c_str()));
        r.cnt = std::atoi(c[col["acnt"]].c_str());
        r.cycle = std::atoi(c[col["acyc"]].c_str());
        r.val = static_cast<float>(std::atof(c[col["aval"]].c_str()));
        r.comp = static_cast<float>(std::atof(c[col["acomp"]].c_str()));
        r.vcant = static_cast<float>(std::atof(c[col["vcant"]].c_str()));
        r.vt = std::atoi(c[col["vt"]].c_str());
        r.gc = std::atoi(c[col["gc"]].c_str());
        v.push_back(r);
    }
    return v;
}

struct Stats {
    int pairs = 0;          // consecutive-frame cab sample pairs with a cnt step of 1..4
    int skipped = 0;        // consecutive-frame pairs whose cnt step is outside 1..4 (a lost sample: not replayable)
    int exact = 0;          // reproduced as ONE step
    int spanned = 0;        // reproduced as TWO steps: the two samples' view blocks are one game frame further apart than their stamps say
    int reread = 0;         // the same step read twice (before and after the draw's cnt++): no new step in the pair
    int oddSteps = 0;       // one-step pairs where the original drew non-zero (cnt +2)
    int reseeds = 0;        // pairs where the flag started a re-seed
    double maxRollDiffDeg = 0.0, sumSq = 0.0;
    int explained() const { return exact + spanned + reread; }
    int unexplained() const { return pairs - explained(); }
};

static bool nearf(float pred, float orig, double rel, double abs) {
    return std::fabs(static_cast<double>(pred) - static_cast<double>(orig)) <= abs + rel * std::fabs(static_cast<double>(orig));
}

// The _RunMove the step saw is one of the probe's readings: _RunMove or Speed/216 of sample k, k+1 or k+2 (the probe reads _RunMove with its own
// read, which can precede the frame's physics update). It only matters on the frames that recompute cant_comprange (cnt % 500 == 0 or 200), where
// the readings differ by ~1e-5 relative; every pair is replayed with each reading until one reproduces the next sample, and the readings that did are
// counted.
static const int kRmKinds = 6;
static const char* kRmName[kRmKinds] = {"_RunMove(k)", "_RunMove(k+1)", "_RunMove(k+2)", "Speed(k)/216", "Speed(k+1)/216", "Speed(k+2)/216"};

static Stats replay(const std::vector<Row>& rows, bool verbose, int* rmHist) {
    Stats st;
    for (size_t k = 0; k + 1 < rows.size(); k++) {
        const Row& a = rows[k];
        const Row& b = rows[k + 1];
        if (b.frame != a.frame + 1 || a.vt != 0 || b.vt != 0) continue;
        const int dcnt = b.cnt - a.cnt;
        if (dcnt < 1 || dcnt > 4) { st.skipped++; continue; }
        const int g1c = b.ril;   // the step ends with ril_point = g1c
        const Row& c2 = k + 2 < rows.size() ? rows[k + 2] : b;
        const float rm[kRmKinds] = {a.runmove, b.runmove, c2.runmove, a.speed / 216.0f, b.speed / 216.0f, c2.speed / 216.0f};
        auto fromA = [&](GameState& t) {
            t.addviewcantRilPoint = a.ril;
            t.addviewcantCantRange = a.crange;
            t.addviewcantCycle = a.cycle;
            t.addviewcantVal = a.val;
            t.addviewcantComp = a.comp;
            t.addviewcantCnt = a.cnt;
        };
        auto reproducesB = [&](const GameState& t, float comp) {
            return t.addviewcantRilPoint == b.ril && t.addviewcantCnt == b.cnt && t.addviewcantCycle == b.cycle &&
                   nearf(t.addviewcantCantRange, b.crange, 2e-5, 0.0) && nearf(t.addviewcantVal, b.val, 2e-5, 3e-9) && nearf(comp, b.comp, 2e-5, 3e-9);
        };
        st.pairs++;
        if (a.ril == 0 && g1c == 1) st.reseeds++;
        bool matched = false;
        // class 1: one step (the draw is what the cnt step says)
        if (dcnt <= 2) {
            for (int r = 0; r < kRmKinds && !matched; r++) {
                GameState t;
                fromA(t);
                const float c = addViewCantStep(t, rm[r], g1c, dcnt == 2);
                if (reproducesB(t, c)) {
                    st.exact++;
                    if (dcnt == 2) st.oddSteps++;
                    if (rmHist) rmHist[r]++;
                    const double d = std::fabs(static_cast<double>(b.vcant + c) - static_cast<double>(b.vcant + b.comp)) * 57.29577951308232;
                    if (d > st.maxRollDiffDeg) st.maxRollDiffDeg = d;
                    st.sumSq += d * d;
                    matched = true;
                }
            }
        }
        // class 2: two steps with draws d1 + d2 = dcnt - 2
        for (int d1 = 0; d1 <= 1 && !matched && dcnt >= 2; d1++) {
            const int d2 = dcnt - 2 - d1;
            if (d2 < 0 || d2 > 1) continue;
            for (int r1 = 0; r1 < kRmKinds && !matched; r1++)
                for (int r2 = 0; r2 < kRmKinds && !matched; r2++) {
                    GameState t;
                    fromA(t);
                    addViewCantStep(t, rm[r1], g1c, d1 == 1);   // (the flag of the middle frame is unknown: both steps take the later one)
                    const float c = addViewCantStep(t, rm[r2], g1c, d2 == 1);
                    if (reproducesB(t, c)) { matched = true; st.spanned++; }
                }
        }
        // class 3: a probe read inside the function's own two-phase cnt update (the decompile: val, cnt++, comp, then the draw's cnt++)
        if (!matched && dcnt == 1 && a.val == b.val && a.comp == b.comp && a.crange == b.crange) {
            // the same step read before and after the draw's cnt++: nothing but cnt moved, no new step
            st.reread++;
            matched = true;
        }
        if (!matched && verbose && st.unexplained() <= 12) {
            GameState t;
            fromA(t);
            const float c = addViewCantStep(t, rm[1], g1c, dcnt == 2);
            std::printf("  unexplained frame %d: cnt %d->%d cycle %d/%d ril %d/%d crange %g/%g val %g/%g comp %g/%g (speed %.3f runmove %g)\n", b.frame, a.cnt,
                        b.cnt, t.addviewcantCycle, b.cycle, t.addviewcantRilPoint, b.ril, t.addviewcantCantRange, b.crange, t.addviewcantVal, b.val, c, b.comp,
                        b.speed, rm[1]);
        }
    }
    return st;
}

// Pairs whose frame stamps are two apart (the probe missed one sample): two game frames ran in between, so the pair is replayed as two steps with
// the draws split over them. This is where the flag's 0 -> 1 seed lands in the run (ril_point 0, g1c 1 re-seeds cant_comprange, cycle's phase and the
// oscillator C amplitude), so it is the replay's only coverage of the seed. The flag of the middle frame is unknown: both orders are tried.
struct GapStats {
    int pairs = 0, twoSteps = 0, seedPairs = 0, seedOk = 0;
    int unexplained() const { return pairs - twoSteps; }
};
static GapStats replayGap2(const std::vector<Row>& rows, bool verbose) {
    GapStats gs;
    for (size_t k = 0; k + 1 < rows.size(); k++) {
        const Row& a = rows[k];
        const Row& b = rows[k + 1];
        if (b.frame != a.frame + 2 || a.vt != 0 || b.vt != 0) continue;
        const int dcnt = b.cnt - a.cnt;
        if (dcnt < 2 || dcnt > 4) continue;
        const Row& c2 = k + 2 < rows.size() ? rows[k + 2] : b;
        const float rm[kRmKinds] = {a.runmove, b.runmove, c2.runmove, a.speed / 216.0f, b.speed / 216.0f, c2.speed / 216.0f};
        const bool seed = a.ril == 0 && b.ril == 1;
        gs.pairs++;
        if (seed) gs.seedPairs++;
        bool matched = false;
        for (int d1 = 0; d1 <= 1 && !matched; d1++) {
            const int d2 = dcnt - 2 - d1;
            if (d2 < 0 || d2 > 1) continue;
            for (int gm = 0; gm < 2 && !matched; gm++) {
                const int g1 = gm == 0 ? b.ril : a.ril;   // the flag the first step saw
                for (int r1 = 0; r1 < kRmKinds && !matched; r1++)
                    for (int r2 = 0; r2 < kRmKinds && !matched; r2++) {
                        GameState t;
                        t.addviewcantRilPoint = a.ril;
                        t.addviewcantCantRange = a.crange;
                        t.addviewcantCycle = a.cycle;
                        t.addviewcantVal = a.val;
                        t.addviewcantComp = a.comp;
                        t.addviewcantCnt = a.cnt;
                        addViewCantStep(t, rm[r1], g1, d1 == 1);
                        const float c = addViewCantStep(t, rm[r2], b.ril, d2 == 1);
                        if (t.addviewcantRilPoint == b.ril && t.addviewcantCnt == b.cnt && t.addviewcantCycle == b.cycle &&
                            nearf(t.addviewcantCantRange, b.crange, 2e-5, 0.0) && nearf(t.addviewcantVal, b.val, 2e-5, 3e-9) && nearf(c, b.comp, 2e-5, 3e-9) &&
                            (!seed || (nearf(t.trainsway.amp2, 0.15f, 1e-6, 0.0) && t.trainsway.phase2 == 0 && t.trainsway.out2 == 0.0f))) {
                            matched = true;
                        }
                    }
            }
        }
        if (matched) {
            gs.twoSteps++;
            if (seed) gs.seedOk++;
        } else if (verbose && gs.unexplained() <= 8) {
            std::printf("  gap-2 pair unexplained: frames %d->%d cnt %d->%d ril %d->%d crange %g->%g val %g->%g comp %g->%g\n", a.frame, b.frame, a.cnt, b.cnt,
                        a.ril, b.ril, a.crange, b.crange, a.val, b.val, a.comp, b.comp);
        }
    }
    return gs;
}

static Stats report(const char* name, const std::vector<Row>& rows) {
    float peak = 0.0f;
    int moving = 0;
    for (const Row& r : rows) {
        if (r.vt == 0 && std::fabs(r.comp) > peak) peak = std::fabs(r.comp);
        if (r.speed > 10.0f) moving++;
    }
    std::printf("[replay] %s: %zu samples, %d above 10 km/h, original roll rocking peak %.4f deg\n", name, rows.size(), moving, peak * 57.29577951308232);
    int rmHist[kRmKinds] = {0};
    const Stats st = replay(rows, true, rmHist);
    std::printf("[replay]   %d pairs of consecutive-frame samples (%d lost samples skipped, %d flag re-seeds):\n", st.pairs, st.skipped, st.reseeds);
    std::printf("[replay]     one step            %5d (%.2f %%; %d with a non-zero draw)\n", st.exact, st.pairs ? 100.0 * st.exact / st.pairs : 0.0, st.oddSteps);
    std::printf("[replay]     two steps           %5d (the two samples' view blocks are a game frame further apart than their stamps)\n", st.spanned);
    std::printf("[replay]     same step re-read   %5d (sample taken after the draw's cnt++ of the previous sample's step)\n", st.reread);
    std::printf("[replay]     unexplained         %5d\n", st.unexplained());
    std::printf("[replay]   roll (_ViewCant + comp) difference over the one-step pairs: max %.2e deg, rms %.2e deg\n", st.maxRollDiffDeg,
                st.exact ? std::sqrt(st.sumSq / st.exact) : 0.0);
    std::printf("[replay]   _RunMove reading that reproduced the one-step pairs (first match):");
    for (int r = 0; r < kRmKinds; r++) std::printf(" %s %d,", kRmName[r], rmHist[r]);
    std::printf("\n");
    return st;
}

int main(int argc, char** argv) {
    const char* csv = argc > 1 ? argv[1] : std::getenv("DGF_ADDVIEWCANT_CSV");
    const double minRate = argc > 2 ? std::atof(argv[2]) : 0.98;
    const std::vector<Row> rows = (csv && *csv) ? loadCsv(csv) : embedded();
    CHECK(rows.size() > 100, "no rows (%zu)", rows.size());
    const Stats best = report((csv && *csv) ? csv : "embedded excerpt", rows);
    const GapStats gap = replayGap2(rows, true);
    std::printf("[replay]   pairs two frame stamps apart, replayed as two steps: %d of %d reproduced (%d flag seeds, %d of them reproduced)\n", gap.twoSteps, gap.pairs,
                gap.seedPairs, gap.seedOk);
    CHECK(gap.unexplained() <= gap.pairs / 20, "%d of %d pairs two frames apart are not reproduced as two steps", gap.unexplained(), gap.pairs);
    CHECK(gap.seedOk == gap.seedPairs, "the flag seed is reproduced in %d of %d pairs", gap.seedOk, gap.seedPairs);
    CHECK(best.pairs > 100, "only %d replayable pairs", best.pairs);
    CHECK(best.pairs > 0 && best.exact >= minRate * best.pairs, "one step reproduces %d of %d pairs (want >= %.1f %%)", best.exact, best.pairs, 100.0 * minRate);
    CHECK(best.unexplained() == 0, "%d pairs are reproduced by no replay class (one step, two steps, re-read)", best.unexplained());
    CHECK(best.maxRollDiffDeg < 0.001, "roll difference %.3e deg over the one-step pairs (want < 0.001)", best.maxRollDiffDeg);
    CHECK(best.oddSteps > 0.3 * best.exact && best.oddSteps < 0.7 * best.exact, "non-zero draws %d of %d (getRand(2) should be ~50 %%)", best.oddSteps, best.exact);
    if (g_fail) {
        std::printf("addviewcant_replay_test: %d FAILURES\n", g_fail);
        return 1;
    }
    std::printf("addviewcant_replay_test: all passed\n");
    return 0;
}
