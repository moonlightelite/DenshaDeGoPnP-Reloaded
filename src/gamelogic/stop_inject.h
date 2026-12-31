// stop_inject.h - DGF_STOP_INJECT=<file> (audit tooling, default off): the state of the ORIGINAL's first stop written into the run around the stop
// judgement, so that the station-result walk of the port can be compared with the original's capture (tools/lane/orig_stop_capture.sh) under equal
// conditions: the same stop error, the same clock, the same score / penalty words and the same replay window; the autodrive's own stop (2.25 m
// short, 5 s early, 190 points) differs in all of them and the difference is the noise floor of every pixel comparison.
//
// The file holds "key value" lines (tools/lane/stop_match_env.py writes it from the original's timeline.csv):
//   dist_stop  2.469559     DistStop at the judged frame, written BEFORE judgeStopLine (the train is moved along the route to that distance
//                           from the stop marker, runDist follows)
//   secs       52437        the game clock at the judged frame (currentTime, before the judge: the arrival-time bonus reads it)
//   tcnt       49           its sub-second counter (timecnt)
//   life / bonus / chain    written AFTER the judge: life, total score, chain count
//   bonus_accum 160         the chain total of the grade stage (the sum of the 42 per-type accumulators), put into one accumulator
//   pen<i> <v>              penaltyAccum[i] (the grade stage's per-category sums; page i / 3, column i % 3): pen1 -40, pen5 -5, pen9 -30
//   notch / brake           the lever at the judged frame
//   chain_pre <n>           the chain count BEFORE the judge (default: chain - 1, one award): a judge that awards twice (the stop and the arrival time, Chuo 13: chain 0 -> 2, popup cells 1 and 2) needs it
//   gsensor <v>             the G-sensor reading at the judged frame (getGsensor() 0x1b9610 = float 0x6d245c; the `gsens` word of tools/lane/leg_words.h), written before the judge: the autodrive's own
//                           last braking step leaves 34.28 on the gauge, the original's roll-out to the exact-zero judged frame ~0 (the gauge bar of the stop frames is 7 px wide there)
//   arm_m <m> / life_pre <v> / react <seq> / react_before <n> / approach_frames <m>   (the approach emulation): the original's life fell 95 -> 55 by two judgeLateTime hits (0x1c6498, 15 s and 25 s late) and its
//                           reaction widget (inReaction(1), the alarm clock plate, 295 frames) started 207 frames BEFORE the judged frame; the autodrive arrives early and clean. `life_pre` writes the life the
//                           first frame the stop error is inside `arm_m` metres (default 30) so that the life widget has finished its drop at the judge; `react` calls inReaction(seq) `react_before`
//                           frames before the judge, the autodrive's arm -> judge distance (`[stopinject] judge N frames after the arm`, deterministic for a recipe) being `approach_frames`.
//   gsensor_flg 1           judgeGSensor(int)::flg (0x6d4278) at the judged frame, written BEFORE the judge: eventStopLine's judgeGSensor(-2) (0x1c6c14: `if (flg == 0) setBonusScore(0x26)`)
//                           awards the smooth-ride bonus only while the flag is clear. The original's stop program brakes hard (B8: the G sensor passes 70, the flag is set), the port's autodrive
//                           brakes gently (flag clear): the port then made a SECOND award at the judged frame, a second chain cell, and procChainScore (0x1cd070 phase 0x10: `cell[idx+1] != 0` ->
//                           phase = -1, idx + 1) restarted the popup 17 ticks in for the second cell (the first popup never became visible): the nrr1 popup onset / fade lag of the 2026-11-12 note.
//                           The original's total moved by the stop award alone (60 -> 70, no +20 of the smooth ride): the flag was set. tools/lane/stop_match_env.py writes it from the `gsflg` word.
//   ring <file>             the replay window: one distance per line, slot 0 (the oldest) first (the original's rrp_d over the replay)
//   ring_route <id>         the route of every ring slot
// Only the first stop of the run is injected. Without DGF_STOP_INJECT nothing here is reached.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace dgf {

struct StopInject {
    bool on = false;
    bool preDone = false, postDone = false;
    bool haveDist = false;
    float distStop = 0.0f;
    int secs = -1, tcnt = -1;
    int life = -1, bonus = -1, chain = -1, bonusAccum = -1, notch = -1, brake = -1, gsensorFlg = -1;
    float gsensorVal = -1.0f;
    int chainPre = -1;                // chain_pre: the chain count written BEFORE the judge (default: chain - 1)
    // the approach emulation (default off, keys below): the original reached its judged stop through a history the autodrive does not reproduce
    float armM = 30.0f;               // arm_m: the approach is armed the first Run frame the stop error is inside this many metres
    int lifePre = -1;                 // life_pre: the life written at the arm (the original lost it to the two late-time hits long before the judge; the life widget animates the drop meanwhile)
    int reactSeq = -1, reactBefore = 0, approachFrames = 0;   // react <seq> / react_before <n> / approach_frames <m>: inReaction(seq) n frames before the judge, the arm -> judge distance of the autodrive being m frames
    bool armed = false, reactDone = false;
    int armFrames = 0;
    std::vector<std::pair<int, int>> pen;
    std::vector<float> ring;
    int ringRoute = -1;
};

inline StopInject loadStopInject() {
    StopInject s;
    const char* path = std::getenv("DGF_STOP_INJECT");
    if (path == nullptr || *path == '\0') return s;
    std::FILE* f = std::fopen(path, "r");
    if (f == nullptr) {
        std::fprintf(stderr, "[stopinject] cannot open %s\n", path);
        return s;
    }
    char line[512];
    std::string ringPath;
    while (std::fgets(line, sizeof line, f) != nullptr) {
        char key[64] = {};
        char val[400] = {};
        if (std::sscanf(line, "%63s %399s", key, val) != 2 || key[0] == '#') continue;
        if (!std::strcmp(key, "dist_stop")) { s.haveDist = true; s.distStop = static_cast<float>(std::atof(val)); }
        else if (!std::strcmp(key, "secs")) s.secs = std::atoi(val);
        else if (!std::strcmp(key, "tcnt")) s.tcnt = std::atoi(val);
        else if (!std::strcmp(key, "life")) s.life = std::atoi(val);
        else if (!std::strcmp(key, "bonus")) s.bonus = std::atoi(val);
        else if (!std::strcmp(key, "chain")) s.chain = std::atoi(val);
        else if (!std::strcmp(key, "bonus_accum")) s.bonusAccum = std::atoi(val);
        else if (!std::strcmp(key, "notch")) s.notch = std::atoi(val);
        else if (!std::strcmp(key, "brake")) s.brake = std::atoi(val);
        else if (!std::strcmp(key, "gsensor_flg")) s.gsensorFlg = std::atoi(val);
        else if (!std::strcmp(key, "chain_pre")) s.chainPre = std::atoi(val);
        else if (!std::strcmp(key, "gsensor")) s.gsensorVal = static_cast<float>(std::atof(val));
        else if (!std::strcmp(key, "arm_m")) s.armM = static_cast<float>(std::atof(val));
        else if (!std::strcmp(key, "life_pre")) s.lifePre = std::atoi(val);
        else if (!std::strcmp(key, "react")) s.reactSeq = std::atoi(val);
        else if (!std::strcmp(key, "react_before")) s.reactBefore = std::atoi(val);
        else if (!std::strcmp(key, "approach_frames")) s.approachFrames = std::atoi(val);
        else if (!std::strcmp(key, "ring_route")) s.ringRoute = std::atoi(val);
        else if (!std::strcmp(key, "ring")) ringPath = val;
        else if (!std::strncmp(key, "pen", 3)) s.pen.emplace_back(std::atoi(key + 3), std::atoi(val));
    }
    std::fclose(f);
    if (!ringPath.empty()) {
        if (ringPath[0] != '/') {   // relative to the inject file
            const std::string base(path);
            const size_t slash = base.rfind('/');
            if (slash != std::string::npos) ringPath = base.substr(0, slash + 1) + ringPath;
        }
        if (std::FILE* r = std::fopen(ringPath.c_str(), "r")) {
            double d = 0.0;
            while (std::fscanf(r, "%lf", &d) == 1) s.ring.push_back(static_cast<float>(d));
            std::fclose(r);
        } else {
            std::fprintf(stderr, "[stopinject] cannot open the ring file %s\n", ringPath.c_str());
        }
    }
    s.on = true;
    std::fprintf(stderr, "[stopinject] on: dist_stop=%s%.6f secs=%d tcnt=%d life=%d bonus=%d chain=%d accum=%d pens=%zu ring=%zu route=%d gsflg=%d\n", s.haveDist ? "" : "(none) ",
                 static_cast<double>(s.distStop), s.secs, s.tcnt, s.life, s.bonus, s.chain, s.bonusAccum, s.pen.size(), s.ring.size(), s.ringRoute, s.gsensorFlg);
    return s;
}

inline StopInject& stopInject() {
    static StopInject s = loadStopInject();
    return s;
}

}  // namespace dgf
