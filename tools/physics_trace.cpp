// physics_trace.cpp - headless ttTrainGo trace.
//
// Replays a (frame, notch, brake) input script through physicsStep with the original's formation inputs (ttTrainInit: TrainFormation /
// ExtCapa -> weight, axles, motor model; Josyaritsu_ of the departure station) and prints the per-frame physics registers in the
// original's units (Speed in km/h), so the clean-room curve can be laid next to a probe of the original game
// (tools/lane/orig_physics_probe.sh writes probe.csv with the same columns).
//
//   dgf_physics_trace FORMATION JOSYARITSU INPUT.csv [FIRST_FRAME LAST_FRAME]
//     FORMATION     TrnFormation_ (0..29); Yamanote diagram 01 (E231) is 23
//     JOSYARITSU    passenger load rate (schedule rate_display_value_0c); Yamanote diagram 01 at Osaki is 80
//     INPUT.csv     header line + rows; the columns `frame`, `notch`, `brake` are used (other columns are ignored). The notch/brake of
//                   the most recent row at or before a frame applies to that frame.
//   Output (stdout, CSV): frame,notch,brake,speedKmh,runDist,gsensor,airBrakePressBk,motorPerT,brakePerT,resist
//
// Never run on the dev machine - the RPi5 lane runs it (tools/lane/rpi5_build.sh ... dgf_physics_trace).
#include "gamelogic/game_loop.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: %s FORMATION JOSYARITSU INPUT.csv [FIRST_FRAME LAST_FRAME]\n", argv[0]);
        return 2;
    }
    const int formation = std::atoi(argv[1]);
    const float josyaritsu = static_cast<float>(std::atof(argv[2]));
    std::ifstream in(argv[3]);
    if (!in) { std::fprintf(stderr, "cannot open %s\n", argv[3]); return 2; }

    std::string line;
    std::getline(in, line);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::vector<std::string> names;
    {
        std::stringstream ss(line);
        std::string c;
        while (std::getline(ss, c, ',')) names.push_back(c);
    }
    int cFrame = -1, cNotch = -1, cBrake = -1;
    for (size_t i = 0; i < names.size(); ++i) {
        if (names[i] == "frame") cFrame = static_cast<int>(i);
        if (names[i] == "notch") cNotch = static_cast<int>(i);
        if (names[i] == "brake") cBrake = static_cast<int>(i);
    }
    if (cFrame < 0 || cNotch < 0 || cBrake < 0) { std::fprintf(stderr, "need columns frame,notch,brake\n"); return 2; }

    std::map<long, std::pair<int, int>> inputs;   // frame -> (notch, brake)
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> f;
        std::stringstream ss(line);
        std::string c;
        while (std::getline(ss, c, ',')) f.push_back(c);
        if (static_cast<int>(f.size()) <= std::max(cFrame, std::max(cNotch, cBrake))) continue;
        inputs[std::atol(f[static_cast<size_t>(cFrame)].c_str())] = {std::atoi(f[static_cast<size_t>(cNotch)].c_str()),
                                                                       std::atoi(f[static_cast<size_t>(cBrake)].c_str())};
    }
    if (inputs.empty()) { std::fprintf(stderr, "no input rows\n"); return 2; }
    long first = inputs.begin()->first;
    long last = inputs.rbegin()->first;
    if (argc >= 6) { first = std::atol(argv[4]); last = std::atol(argv[5]); }

    const auto motorStorage = loadEmbeddedMotorPhysicsTables();
    const MotorPhysicsTables motorTables = motorStorage.view();
    const auto brakeStorage = loadEmbeddedBrakePhysicsTables();
    const BrakePhysicsTables brakeTables = brakeStorage.view();
    BrakeEnvironmentState brakeEnv;

    GameState state;
    state.physics.motorTables = &motorTables;
    state.physics.brakeTables = &brakeTables;
    state.physics.brakeEnvironment = &brakeEnv;
    state.mainMapMode = MainMapMode::Run;
    if (!ttTrainInitPhysics(state, formation, josyaritsu)) { std::fprintf(stderr, "ttTrainInitPhysics failed\n"); return 2; }
    std::fprintf(stderr, "formation %d josyaritsu %.1f -> TrnAllWeight %.4f t, axles %d, front model %d, motor weight %.2f\n", formation,
                 static_cast<double>(josyaritsu), static_cast<double>(state.physics.trainConfig.totalWeight),
                 state.physics.trainConfig.totalAxles, state.physics.trainConfig.frontMotorModel,
                 static_cast<double>(state.physics.trainConfig.frontMotorWeight));

    std::printf("frame,notch,brake,speedKmh,runDist,gsensor,airBrakePressBk,motorPerT,brakePerT,resist\n");
    SpeedLimitSystem limits;
    double runDist = 0.0;
    std::pair<int, int> cur{0, 0};
    for (long fr = first; fr <= last; ++fr) {
        auto it = inputs.upper_bound(fr);
        if (it != inputs.begin()) cur = std::prev(it)->second;
        state.notch = cur.first;
        state.brake = cur.second;
        const PhysicsInput pin = buildPhysicsInput(state);
        const PhysicsOutput out = physicsStep(state.train, pin, limits);
        state.train.speed = out.speed;
        state.train.runMove = out.runMove;
        state.train.gsensor = out.gsensor;
        state.train.preRunMove = out.preRunMove;
        runDist += static_cast<double>(out.runMove);
        std::printf("%ld,%d,%d,%.6f,%.4f,%.4f,%.2f,%.5f,%.5f,%.5f\n", fr, cur.first, cur.second,
                    static_cast<double>(out.speedKmh), runDist, static_cast<double>(out.gsensor),
                    static_cast<double>(brakeEnv.runtime.airBrakePressBk), static_cast<double>(out.motorForce),
                    static_cast<double>(out.brakeForce), static_cast<double>(out.totalResist));
    }
    return 0;
}
