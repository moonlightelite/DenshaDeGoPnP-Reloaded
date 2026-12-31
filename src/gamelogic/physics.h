// physics.h — Train driving physics integrator (clean-room reimplementation of ttTrainGo).
// Spec: BLOCK_E_PHYSICS.md E1-E6, spec/tables/lim_speed.md, spec/structs/dgf_state_structs.h.
// This is NEW code written against the spec, not decompiled C.

#pragma once
#include "core_types.h"
#include <cstddef>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>
#include "../graphics/set_atc_event_point_top.h"  // set_atc_detail seams (atcSigBuf base @0x6d2494, ev())
#include "taikou_data.h" // taikou trigger tables (DGF_TaikouTriggerRecord corpus)

namespace dgf {

// ── Resistance functions (BLOCK_E_PHYSICS.md E2) ──

// Rolling resistance: [1.32 + 0.0164*v + v²*(0.00624*(axles-1)+0.028)/W] *
// coeff * weather.  Byte-exact RunRegist (0x1ba3ac) op order (dual-decompiled
// 2026-09-09, literal pool 0x1ba4b0 confirmed by data xrefs): `vmla.f32` /
// `vnmls.f32` are the VFP CHAINED multiply-accumulates (0x1ba434 vnmls, 0x1ba43c
// vmla): the product is rounded, then added - NOT the fused vfma - so the
// 1.32/0.0164 term is 1.32f + round(v*0.0164f) and the axle term is
// round(axles*0.00624f) - 0.00624f, then + 0.028f, v²*t/W, add, *coeff, *weather
// (the dgf_gamelogic flags -ffp-contract=off keep the compiler from fusing them).
inline float rollingResistance(float speed, int axles, float weight, float coeff, float weather) {
    float v = std::fabs(speed) * 1.055f;  // DAT_001ba4b0
    const float t =
        (static_cast<float>(axles) * kRollingAxlePerWheel - kRollingAxlePerWheel) +
        kRollingWheelBase;
    const float a = v * v * t / weight;
    const float b = kRollingCoeffBase + v * kRollingSpeedCoeff;
    return (b + a) * coeff * weather;
}

// Starting resistance: (3.5 - |Speed|) * 1.1428572 when |Speed| <= 3.5 and Speed != 0
inline float startingResistance(float speed) {
    float absSpeed = std::fabs(speed);
    if (absSpeed <= kStartRegistThreshold && absSpeed > kZeroSpeed) {
        return (kStartRegistThreshold - absSpeed) * kStartRegistFactor;
    }
    return 0.0f;
}

// 0x1b1d1c getSinCurveValue(float amp, int x, int half) — sinusoidal shaping
// used by the original's grade/curve presentation and the external-view sway
// oscillators (GameViewProc 0/2 chain). Byte-exact op order from the dgf
// disassembly (NOT the algebraically-equal (x-half/2)/(half/2) first form —
// the float mul/div order changes the low ulps):
//   r1 = (half + (half >> 31)) >> 1        (Thumb add/asr, arithmetic shift)
//   s14 = float(r1);   s13 = float(x - r1)
//   s15 = s13 * pi;     s0 = s15 / s14     (vmul THEN vdiv, DAT_001b1d58 pi)
//   s0 = sin(s0) * amplitude               (sin via PLT 0x17bfec, then vmul)
// pi = 0x4048f5c3 = 3.1400001f at DAT_001b1d58.  No half <= 0 guard: the
// original has none; its callers guarantee half > 0 (_addviewcant checks
// cycle > 0 before calling; the sway sites use fixed 12000/10000).
inline float getSinCurveValue(float amplitude, int x, int halfCycle) {
    int half2 = halfCycle + (halfCycle >> 31);  // half + sign(half)
    half2 >>= 1;                                // arithmetic (asr #1)
    const float s14 = static_cast<float>(half2);
    const float s13 = static_cast<float>(x - half2);
    float s = s13 * 3.1400001f;                 // vmul.f32 s15, s13, s15(pi)
    s = s / s14;                                // vdiv.f32 s0, s15, s14
    return std::sin(s) * amplitude;             // blx sin; vmul by amplitude
}


// TunnelRegist (0x1ba524, dual-decompiled): 0 outside a tunnel; with a rear ExtCapa row (front+rear tunnel coefficient, +0x18)
// * 0.5 * 1.7 (DAT_001ba584); a single-car formation (rear == -1, every shipped formation) uses front * 1.7 with NO 0.5.
inline float tunnelResistance(float frontTunnelCoeff, float rearTunnelCoeff, bool inTunnel, bool hasRear) {
    if (!inTunnel) return 0.0f;
    if (!hasRear) return frontTunnelCoeff * kTunnelResistanceMul;
    return (frontTunnelCoeff + rearTunnelCoeff) * 0.5f * kTunnelResistanceMul;
}

// CurveGradeRegist (0x1ba58c, dual-decompiled Ghidra + Binary Ninja 2026-10-20).
//
// For each powered car (front, then rear; their order swaps when the Train_updown argument is nonzero) the original samples the route
// at the reference point 20 m ahead of the run position (`_RunDir * 20 + dist`, 0x1ba5c0) and one car length behind it, once per axle
// of the car (the body is repeated `axle_count` times with identical inputs, so the per-car terms are summed `axles` times):
//   grade  = (y_front - y_rear) * 1000 * (1 / carLength), kgf/t; a positive grade below 10 km/h is scaled by 0.1 * speed
//            (DAT_001ba8cc 1000.0, DAT_001ba8dc 0.1, the `speed < 10` compare uses getSpeed(), km/h)
//   curve  = (800 / R) * (1/35) * (35 - |cant|)   (DAT_001ba8d0 800.0, DAT_001ba8d4 0x3CEA0EA1 = 1/35, DAT_001ba8d8 35.0)
//            R = distance from the rear sample (reference - carLength - 2.5 m) to the intersection of the two chord normals, taken
//            from the +-2.5 m samples at the reference point and at the rear point; 0 when the normals coincide or a sample is missing
// and returns   grade = sum(grade terms) / sum(axles),   curve = sum(curve terms) / (sum(axles) * sum(axles)).
// `vec(dist, out)` is trRilRoutePosToVector(_RunRoutePos.routeID, dist) (false = the original's -1 return); `cant(dist)` is
// trRilGetRouteCantAngle at the same route position; `routeDist` is _RunRoutePos.dist.
struct CurveGradeCar {
    int   model = -1;      // motor model (-1 = no such car: skipped)
    int   axles = 0;       // ExtCapa +0x08
    float length = 0.0f;   // MotorCapa_DC +0x7a0 (vehicleLengthPerAxle) / MotorCapa_AC +0xa80
};

template <class VecFn, class CantFn>
inline void curveGradeRegist(const CurveGradeCar& front, const CurveGradeCar& rear, bool swapCars, float speedKmh,
                             int runDir, float routeDist, VecFn&& vec, CantFn&& cant, float& gradeOut, float& curveOut) {
    const float dirF = static_cast<float>(runDir);
    const float ref = static_cast<float>(runDir * 0x14) + routeDist;   // 0x1ba5c0: the reference point 20 m ahead
    float gradeSum = 0.0f;
    float curveSum = 0.0f;
    float axleSum = 0.0f;
    const CurveGradeCar* cars[2] = {swapCars ? &rear : &front, swapCars ? &front : &rear};
    for (const CurveGradeCar* car : cars) {
        if (car->model == -1) continue;
        float axles = static_cast<float>(car->axles);
        const float len = car->length;
        axleSum += axles;
        if (!(axles > 0.0f)) continue;
        // The body's inputs do not change between the axle repetitions: evaluate it once, sum the terms `axles` times
        // (in the original's order, so the float accumulation is the same).
        float grade = 0.0f;
        float curve = 0.0f;
        bool valid = false;
        float c0[3], b0[3];
        const bool okF = vec(ref, c0);
        const bool okB = vec(ref - len * dirF, b0);
        if (okB && okF) {
            valid = true;
            grade = (c0[1] - b0[1]) * 1000.0f * (1.0f / len);
            if (grade > 0.0f && speedKmh < 10.0f) grade = grade * 0.1f * speedKmh;
            float a0[3], p90[3], c80[3], d70[3];
            const bool okA = vec(ref - 2.5f, a0);
            const bool okP = vec(ref + 2.5f, p90);
            const bool okC = vec((ref - len * dirF) - 2.5f, c80);
            const bool okD = vec((ref + 2.5f) - len * dirF, d70);
            if (okA && okP && okC && okD) {
                const float dz1 = a0[2] - p90[2];
                const float slope1 = (dz1 != 0.0f) ? -((a0[0] - p90[0]) / dz1) : 3e+20f;   // 0x61821ab1
                const float dz2 = c80[2] - d70[2];
                const float slope2 = (dz2 != 0.0f) ? -((c80[0] - d70[0]) / dz2) : 3e+20f;
                if (slope1 != slope2) {
                    const float z0 = c0[2] - slope1 * c0[0];
                    const float cx = ((b0[2] - slope2 * b0[0]) - z0) / (slope1 - slope2);
                    const float cz = z0 + cx * slope1;
                    const float dx = c80[0] - cx;
                    const float dz = c80[2] - cz;
                    const float radius = std::sqrt(dx * dx + dz * dz);
                    const float cantDeg = cant(ref);
                    if (radius >= 0.0f) {
                        curve = (800.0f / radius) * 0.028571429f * (35.0f - std::fabs(cantDeg));
                    }
                }
            }
        }
        do {
            if (valid) { gradeSum += grade; curveSum += curve; }
            axles -= 1.0f;
        } while (axles > 0.0f);
    }
    if (axleSum != 0.0f) {
        gradeOut = gradeSum / axleSum;
        curveOut = curveSum / (axleSum * axleSum);
    } else {
        gradeOut = 0.0f;
        curveOut = 0.0f;
    }
}

// ── Motor power (BLOCK_E_PHYSICS.md E2, getMotorPower/DC_MotorPower) ──
// The DC table is a packed 0x7a4-byte authored record. The opaque ranges are
// retained so a loader can copy the original record without reinterpreting
// unconsumed words.
struct MotorCapaDCRecord {
    int32_t authored_00;            // low halfword: number of power-notch rows (5 in every shipped DC record): ttTrainGo 0x1b9ae2
                                    // `ldrh r2,[r12,#0xe44]` (r12 = TrainFormation 0x58a030 + 0x7a4*model, i.e. MotorCapa_DC 0x58ae74 +0)
                                    // is the clamp for the notch (0x1b9caa); high halfword 100 (no reader)
    float force[13][36];            // +0x04, one row per power notch (row = notch-1), 36 samples at 10 km/h steps (km/h!);
                                    // DC_MotorPower 0x1b9d40 addresses (row-1)*0x24 floats; rows >= the row count are zero
    float secondary[15];             // +0x754, secondary force interpolation
    uint8_t authored_790_to_793[4]; // +0x790..+0x793
    float maxForce;                  // +0x794
    float fallbackForce;             // +0x798, negative sample fallback
    int32_t authored_79c;
    float vehicleLengthPerAxle;     // +0x7a0
    // Power-notch row count: ttTrainGo (0x1b9ae2 ldrh, sxth at 0x1b9ca0) reads the low halfword of +0x00.
    int rowCount() const { return static_cast<int16_t>(static_cast<uint32_t>(authored_00) & 0xffffu); }
};
static_assert(sizeof(MotorCapaDCRecord) == 0x7a4, "MotorCapaDCRecord layout");

// DC_MotorPower's secondary-interpolation table is documented as 16 samples
// (indices 0-15), but the authored file layout only reserves 15 floats at
// +0x754 — the 16th sample lives in the following 4-byte "authored gap" at
// +0x790..+0x793 (per BLOCK_E_PHYSICS.md's own note that this gap is where the
// saturated "entries 14/15" branch reads its 16th sample from). Indexing
// record.secondary[15] directly would read one element past the array bound
// (UB); this accessor reads index 15 from the correct backing field instead.
inline float dcMotorSecondarySample(const MotorCapaDCRecord& record, int index) {
    if (index >= 0 && index < 15) return record.secondary[index];
    if (index == 15) {
        float value;
        std::memcpy(&value, record.authored_790_to_793, sizeof(float));
        return value;
    }
    return 0.0f;
}

// The AC record is also 0xa84 bytes.  The threshold region is retained as raw
// bytes because the consumer proves six floats at each +0x1c row stride, but
// does not consume the seventh word or establish the authored meaning of the
// remaining tail words.
struct MotorCapaACRecord {
    int32_t authored_00;            // low halfword: number of power-notch rows (12), as the DC record
    float force[13][36];            // +0x04, 0x24-float rows (row = notch-1), 10-km/h samples
    float secondary[7][16];         // +0x754, 7 threshold buckets x 16
    uint8_t authored_914_to_917[4]; // +0x914..+0x917
    uint8_t authored_918_to_a7f[0x168]; // threshold/tail bytes
    float vehicleLength;            // +0xa80, read by ttTrainInit

    float threshold(int limCr, int index) const {
        float value = 0.0f;
        const auto* bytes = reinterpret_cast<const uint8_t*>(this);
        std::memcpy(&value, bytes + 0x918 + (limCr - 1) * 0x1c + index * 4,
                    sizeof(value));
        return value;
    }
    // Power-notch row count: ttTrainGo (0x1b9ad8 ldrh [record+0x3c0 from TrainFormation], sxth 0x1b9ca0) reads the low halfword of +0x00.
    int rowCount() const { return static_cast<int16_t>(static_cast<uint32_t>(authored_00) & 0xffffu); }
};
static_assert(sizeof(MotorCapaACRecord) == 0xa84, "MotorCapaACRecord layout");

// ExtCapa records are the capability rows selected by the formation pair
// table.  The named fields below are only given semantics where ttTrainInit or
// a physics consumer reads them directly.
struct ExtCapaRecord {
    int16_t motorModel;             // +0x00, low halfword
    uint16_t authored_02;
    float motorForceWeight;         // +0x04
    int16_t axleCount;              // +0x08
    uint16_t authored_0a;
    float vehicleMass;              // +0x0c, ttTrainInit weight term
    int16_t passengerCapacity;      // +0x10, ttTrainInit passenger term
    uint16_t authored_12;
    float rollingResistanceCoeff;   // +0x14
    float tunnelResistanceCoeff;    // +0x18
};
static_assert(sizeof(ExtCapaRecord) == 0x1c, "ExtCapaRecord layout");

struct TrainFormationPair {
    int16_t frontExtCapa;
    int16_t rearExtCapa;
};
static_assert(sizeof(TrainFormationPair) == 4, "TrainFormationPair layout");

struct MotorPhysicsTables {
    const MotorCapaDCRecord* dcRecords = nullptr;
    std::size_t dcRecordCount = 0;
    const MotorCapaACRecord* acRecords = nullptr;
    std::size_t acRecordCount = 0;
    float finalMotorScale = 1.3f;   // DAT_001ba218 in getMotorPower
};

struct MotorPhysicsTableStorage {
    std::vector<MotorCapaDCRecord> dcRecords;
    std::vector<MotorCapaACRecord> acRecords;

    MotorPhysicsTables view() const {
        MotorPhysicsTables result{};
        result.dcRecords = dcRecords.empty() ? nullptr : dcRecords.data();
        result.dcRecordCount = dcRecords.size();
        result.acRecords = acRecords.empty() ? nullptr : acRecords.data();
        result.acRecordCount = acRecords.size();
        return result;
    }
};

template <typename Record>
inline std::vector<Record> copyPhysicsRecords(const uint8_t* bytes,
                                              std::size_t byteCount) {
    if (bytes == nullptr && byteCount != 0) {
        throw std::invalid_argument("physics record source is null");
    }
    if (byteCount % sizeof(Record) != 0) {
        throw std::runtime_error("physics record bytes are not record-aligned");
    }
    std::vector<Record> records(byteCount / sizeof(Record));
    if (byteCount != 0) std::memcpy(records.data(), bytes, byteCount);
    return records;
}

// The original tables are compiled static records rather than a standalone
// asset file.  This loader preserves the authored bytes exactly and exposes a
// non-owning view for physicsStep; callers can provide the extracted ELF table
// ranges or another build's corresponding ranges.
inline MotorPhysicsTableStorage loadMotorPhysicsTables(const uint8_t* dcBytes,
                                                       std::size_t dcByteCount,
                                                       const uint8_t* acBytes,
                                                       std::size_t acByteCount) {
    MotorPhysicsTableStorage storage;
    storage.dcRecords = copyPhysicsRecords<MotorCapaDCRecord>(dcBytes, dcByteCount);
    storage.acRecords = copyPhysicsRecords<MotorCapaACRecord>(acBytes, acByteCount);
    return storage;
}

struct TrainPhysicsConfig {
    int formation = -1;
    int frontExtCapa = -1;
    int rearExtCapa = -1;
    int frontMotorModel = -1;
    int rearMotorModel = -1;
    float frontMotorWeight = 1.0f;
    float rearMotorWeight = 1.0f;
    float frontRollingResistanceCoeff = 0.0f;
    float rearRollingResistanceCoeff = 0.0f;
    float frontTunnelResistanceCoeff = 0.0f;
    float rearTunnelResistanceCoeff = 0.0f;
    int frontAxles = 1;
    int rearAxles = 0;
    int totalAxles = 1;
    float totalWeight = 1.0f;
    float totalLength = 0.0f;
    float frontCarLength = 0.0f;   // MotorCapa +0x7a0 of the front model (CurveGradeRegist's vehicle length)
    float rearCarLength = 0.0f;
};

inline bool motorVehicleLength(const MotorPhysicsTables& tables, int model,
                               float& length) {
    if (model < 0) return false;
    if (model < 0x16) {
        if (tables.dcRecords == nullptr ||
            model >= static_cast<int>(tables.dcRecordCount)) return false;
        length = tables.dcRecords[model].vehicleLengthPerAxle;
        return true;
    }
    const int acIndex = model - 0x16;
    if (tables.acRecords == nullptr || acIndex < 0 ||
        acIndex >= static_cast<int>(tables.acRecordCount)) return false;
    length = tables.acRecords[acIndex].vehicleLength;
    return true;
}

// Exact ttTrainInit formation/capability selection.  The original's
// DAT_001b9954 is the passenger-mass scale 0.0007; Josyaritsu is the selected
// schedule's rate_display_value_0c.  This helper deliberately returns false
// for malformed indices instead of silently choosing a different formation.
inline bool resolveTrainPhysicsConfig(const TrainFormationPair* formations,
                                      std::size_t formationCount,
                                      const ExtCapaRecord* extCapa,
                                      std::size_t extCapaCount,
                                      const MotorPhysicsTables& motorTables,
                                      int formation, float josyaritsu,
                                      TrainPhysicsConfig& out) {
    if (formations == nullptr || extCapa == nullptr || formation < 0 ||
        formation >= static_cast<int>(formationCount)) return false;
    const TrainFormationPair pair = formations[formation];
    if (pair.frontExtCapa < 0 ||
        pair.frontExtCapa >= static_cast<int>(extCapaCount)) return false;
    if (pair.rearExtCapa < -1 ||
        pair.rearExtCapa >= static_cast<int>(extCapaCount)) return false;

    const ExtCapaRecord& front = extCapa[pair.frontExtCapa];
    const ExtCapaRecord* rear = (pair.rearExtCapa >= 0)
                                    ? &extCapa[pair.rearExtCapa] : nullptr;
    float frontLength = 0.0f;
    if (!motorVehicleLength(motorTables, front.motorModel, frontLength)) return false;
    float rearLength = 0.0f;
    if (rear != nullptr && !motorVehicleLength(motorTables, rear->motorModel, rearLength)) {
        return false;
    }

    out = {};
    out.formation = formation;
    out.frontExtCapa = pair.frontExtCapa;
    out.rearExtCapa = pair.rearExtCapa;
    out.frontMotorModel = front.motorModel;
    out.rearMotorModel = rear != nullptr ? rear->motorModel : -1;
    out.frontMotorWeight = front.motorForceWeight;
    out.rearMotorWeight = rear != nullptr ? rear->motorForceWeight : 0.0f;
    out.frontRollingResistanceCoeff = front.rollingResistanceCoeff;
    out.rearRollingResistanceCoeff = rear != nullptr ? rear->rollingResistanceCoeff : 0.0f;
    out.frontTunnelResistanceCoeff = front.tunnelResistanceCoeff;
    out.rearTunnelResistanceCoeff = rear != nullptr ? rear->tunnelResistanceCoeff : 0.0f;
    out.frontAxles = front.axleCount;
    out.rearAxles = rear != nullptr ? rear->axleCount : 0;
    out.totalAxles = out.frontAxles + out.rearAxles;
    const float rearMass = rear != nullptr ? rear->vehicleMass : 0.0f;
    const int rearCapacity = rear != nullptr ? rear->passengerCapacity : 0;
    out.totalWeight = front.vehicleMass + rearMass +
        josyaritsu * 0.0007f *
        static_cast<float>(front.passengerCapacity + rearCapacity);
    out.totalLength = frontLength * static_cast<float>(out.frontAxles) +
                      rearLength * static_cast<float>(out.rearAxles);
    out.frontCarLength = frontLength;
    out.rearCarLength = rearLength;
    return true;
}

struct BrakeCapaRecord {
    float speedLower;       // +0x00
    float speedUpper;       // +0x04
    float pressureValueA;   // +0x08
    float pressureValueB;   // +0x0c
};
static_assert(sizeof(BrakeCapaRecord) == 0x10, "BrakeCapaRecord layout");

// Raw BrakeJumpTbl rows are 32-bit ARM pointers in the original ELF.  Keep
// them as integers in the clean-room loader so the extracted table can be
// inspected without dereferencing addresses from another process/image.
struct BrakeJumpTableEntry {
    uint32_t helperAddress; // +0x00; current corpus is BrakeFunc_E (0x1b9005)
    uint32_t recordAddress; // +0x04; pointer to a BrakeCapaRecord or authored data
};
static_assert(sizeof(BrakeJumpTableEntry) == 0x08, "BrakeJumpTableEntry layout");

struct BrakePhysicsTables {
    const BrakeJumpTableEntry* dispatch = nullptr;
    std::size_t dispatchCount = 0;
    const BrakeCapaRecord* records = nullptr;
    std::size_t recordCount = 0;
    uint32_t dispatchAddress = 0;
    uint32_t recordAddress = 0;
    // Tuning knob: the authored pressure values and the formation weight are
    // not on the same scale as the motor-force records in the clean-room
    // defaults, so the platform layer scales the authored brake force to
    // arcade-plausible deceleration (0.14 at totalWeight 17 gives brake
    // level 3 ≈ 4 km/h/s, EB ≈ 12 km/h/s). Oracle tests pass their own
    // tables with the default 1.0 and are unaffected.
    float finalBrakeScale = 1.0f;
};

struct BrakePhysicsTableStorage {
    std::vector<BrakeJumpTableEntry> dispatch;
    std::vector<BrakeCapaRecord> records;
    uint32_t dispatchAddress = 0;
    uint32_t recordAddress = 0;

    BrakePhysicsTables view() const {
        BrakePhysicsTables result{};
        result.dispatch = dispatch.empty() ? nullptr : dispatch.data();
        result.dispatchCount = dispatch.size();
        result.records = records.empty() ? nullptr : records.data();
        result.recordCount = records.size();
        result.dispatchAddress = dispatchAddress;
        result.recordAddress = recordAddress;
        return result;
    }
};

// The table pointers are image addresses, so the loader also receives the
// source address of each extracted range.  This maps a raw record pointer to
// a copied record only when it is inside the supplied aligned record range.
inline BrakePhysicsTableStorage loadBrakePhysicsTables(
    const uint8_t* dispatchBytes, std::size_t dispatchByteCount,
    uint32_t dispatchAddress, const uint8_t* recordBytes,
    std::size_t recordByteCount, uint32_t recordAddress) {
    BrakePhysicsTableStorage storage;
    storage.dispatchAddress = dispatchAddress;
    storage.recordAddress = recordAddress;
    storage.dispatch = copyPhysicsRecords<BrakeJumpTableEntry>(
        dispatchBytes, dispatchByteCount);
    storage.records = copyPhysicsRecords<BrakeCapaRecord>(
        recordBytes, recordByteCount);
    return storage;
}

inline constexpr float kPressResist[10] = {
    0.0f, 0.1857142746f, 0.3428571522f, 0.5f, 0.6428571343f,
    0.8285714388f, 1.0f, 1.1714285612f, 1.3285714388f, 1.6000000238f,
};

struct BrakeRuntimeState {
    float airBrakePress = 99999.0f;  // DAT_001b90f0 sentinel
    float airBrakePressBk = 99999.0f;
    float brakePowerBk = 0.0f;
};

// Exact BrakeFunc_E state update from 0x1b9005. This is the selected
// BrakeJumpTbl helper; getBrakePower's capability/weather/emergency wrapper
// remains a separate layer.
inline void brakeFuncE(const BrakeCapaRecord& record, int limCr, int brakeLevel,
                       float speed, BrakeRuntimeState& state) {
    const float speedLower = record.speedLower;
    const float pressureA = record.pressureValueA;
    state.brakePowerBk = record.pressureValueB;
    if (record.speedUpper <= speed) {
        if (pressureA == state.brakePowerBk) {
            state.brakePowerBk = (pressureA - speedLower) + speed;
        } else {
            state.brakePowerBk = pressureA +
                ((speed - speedLower) / (speedLower - record.speedUpper)) *
                (pressureA - state.brakePowerBk);
        }
    }

    int level = brakeLevel;
    if (level < 0) level = 0;
    if (level > 9) level = 9;
    const float target = (static_cast<float>(limCr) + 5.0f) *
                         0.1666666716337204f * kPressResist[level] *
                         state.brakePowerBk;
    float next = target;
    if (state.airBrakePress != 99999.0f) {
        if (state.airBrakePress <= target) {
            next = state.airBrakePress;
            if (target != state.airBrakePress) {
                state.airBrakePress += record.pressureValueA * 0.006666666828095913f;
                next = target;
                if (state.airBrakePress < target) {
                    state.airBrakePressBk = state.airBrakePress;
                    return;
                }
            }
        } else {
            state.airBrakePress -= record.pressureValueA *
                                   0.006666666828095913f * 1.5f;
            if (target < state.airBrakePress) {
                state.airBrakePressBk = state.airBrakePress;
                return;
            }
        }
    }
    state.airBrakePress = next;
    state.airBrakePressBk = state.airBrakePress;
}

// 0x1b9155 getPressResist(int) — PressResist[index]: the 10-entry brake
// pressure-resistance table (kPressResist) indexed by brake level.
inline float getPressResist(int index) {
    if (index < 0 || index >= 10) return 0.0f;
    return kPressResist[index];
}

// 0x1b9169 getNowPressResist() — current smoothed pressure ratio
// (AirBrakePressBk / BrakePowerBk) once both are initialized, else the
// startup fallback 0.0 (DAT_001b9198).
inline float getNowPressResist(const BrakeRuntimeState& b) {
    if (b.airBrakePressBk != 0.0f && b.brakePowerBk != 0.0f) {
        return b.airBrakePressBk / b.brakePowerBk;
    }
    return 0.0f;
}

struct BrakeEnvironmentState {
    BrakeRuntimeState runtime;
    float kassouTime = 1.0f; // shared Kassou_time; BrakeInit starts at 1.0
};

inline constexpr uint32_t kBrakeFuncEAddress = 0x001b9005;
inline constexpr float kBrakeTunnelDecay = 0.05f; // DAT_001b934c
inline constexpr float kBrakeWeatherCoeff2 = 0.003f; // DAT_001b9348
inline constexpr float kBrakeWeatherCoeff3 = 0.006f; // DAT_001b9344
inline constexpr float kBrakeWeatherCoeff4 = 0.009f; // DAT_001b9340
inline constexpr float kBrakeWeatherCoeff5 = 0.011f; // DAT_001b933c

inline float brakeWeatherFactor(int weather, bool inTunnel,
                                float& kassouTime) {
    if (inTunnel) {
        kassouTime -= kBrakeTunnelDecay;
        if (kassouTime < 0.0f) kassouTime = 0.0f;
    } else {
        kassouTime = 1.0f;
    }
    float coefficient = 0.0f;
    switch (weather) {
    case 2: coefficient = kBrakeWeatherCoeff2; break;
    case 3: coefficient = kBrakeWeatherCoeff3; break;
    case 4: coefficient = kBrakeWeatherCoeff4; break;
    case 5: coefficient = kBrakeWeatherCoeff5; break;
    default: break;
    }
    return 1.0f - kassouTime * coefficient;
}

inline const BrakeCapaRecord* brakeRecordForModel(
    const BrakePhysicsTables& tables, int model) {
    if (tables.dispatch == nullptr || model < 0 ||
        model >= static_cast<int>(tables.dispatchCount) ||
        tables.records == nullptr || tables.recordCount == 0) return nullptr;
    const uint32_t address = tables.dispatch[model].recordAddress;
    if (address < tables.recordAddress) return nullptr;
    const uint32_t delta = address - tables.recordAddress;
    if (delta % sizeof(BrakeCapaRecord) != 0) return nullptr;
    const std::size_t index = delta / sizeof(BrakeCapaRecord);
    if (index >= tables.recordCount) return nullptr;
    return &tables.records[index];
}

// Consumer-backed getBrakePower wrapper for the active corpus.  All 30 rows
// currently point at BrakeFunc_E; rows whose record pointer is outside the
// supplied brake_capa range are rejected instead of silently reinterpreted.
inline bool brakePowerFromTables(const BrakePhysicsTables& tables,
                                 int frontCapability, int rearCapability,
                                 int frontModel, int rearModel, int limCr,
                                 int brakeLevel, float speed, int frontAxles,
                                 int rearAxles, int weather, bool inTunnel,
                                 bool atsEmergency, bool emergencyBrakeMode,
                                 BrakeEnvironmentState& environment,
                                 float& outForce) {
    (void)frontCapability;
    (void)rearCapability;
    if (frontModel < 0 || frontModel >= static_cast<int>(tables.dispatchCount)) {
        return false;
    }
    const BrakeJumpTableEntry& frontEntry = tables.dispatch[frontModel];
    const BrakeCapaRecord* frontRecord = brakeRecordForModel(tables, frontModel);
    if (frontEntry.helperAddress != kBrakeFuncEAddress || frontRecord == nullptr) {
        return false;
    }
    const float lookupSpeed = std::fabs(speed);
    brakeFuncE(*frontRecord, limCr, brakeLevel, lookupSpeed, environment.runtime);
    float force = static_cast<float>(frontAxles) * 0.5f *
                  environment.runtime.airBrakePressBk;

    if (rearCapability != -1) {
        if (rearModel < 0 || rearModel >= static_cast<int>(tables.dispatchCount)) {
            return false;
        }
        const BrakeJumpTableEntry& rearEntry = tables.dispatch[rearModel];
        const BrakeCapaRecord* rearRecord = brakeRecordForModel(tables, rearModel);
        if (rearEntry.helperAddress != kBrakeFuncEAddress || rearRecord == nullptr) {
            return false;
        }
        brakeFuncE(*rearRecord, limCr, brakeLevel, lookupSpeed, environment.runtime);
        force += static_cast<float>(rearAxles) * 0.5f *
                 environment.runtime.airBrakePressBk;
    }
    force *= brakeWeatherFactor(weather, inTunnel, environment.kassouTime);
    // 0x1b9288-0x1b92b8: GameCondition bit 2 (ATS emergency) -> x4; ELSE EmergencyBrakeMode == 1 (item) -> x2.
    if (atsEmergency) force *= 4.0f;
    else if (emergencyBrakeMode) force *= 2.0f;
    force *= tables.finalBrakeScale;
    outForce = force;
    return true;
}

// Exact DC_MotorPower table walk from 0x1b9d40. `limCr` is the 1-based power-notch row ((row-1)*0x24 floats); `speed` is the
// original's km/h Speed (the 36 samples are 10 km/h apart). The next sample is accepted only when it is >= +0.01 or <= -0.01
// (disassembly 0x1b9db2-0x1b9dd2: vcmpe against -0.01 / +0.01); the open interval (-0.01, +0.01) - which includes the zero
// padding behind a row's last real sample - walks the base/next pair backward, so a row is linearly extrapolated from its
// last two real samples. The force interpolation uses a 0.1 speed fraction, then the 50-unit / 0.02 secondary table and the
// authored max/fallback values.
inline float dcMotorPower(const MotorCapaDCRecord& record, int limCr, float speed) {
    if (limCr < 1 || limCr > 13) return 0.0f;   // the record holds 13 rows; the caller clamps the notch to rowCount() <= 5

    float lookupSpeed = speed;
    int base = 0;
    if (lookupSpeed >= 0.0f) {
        base = static_cast<int>(lookupSpeed) / 10;
        if (base > 34) base = 34;
    } else {
        lookupSpeed = 0.0f;
    }

    int next = base + 1;
    const int row = limCr - 1;
    auto sample = [&](int index) { return record.force[row][index]; };
    while (next > 0) {
        const float candidate = sample(next);
        if (candidate >= 0.01f || candidate <= -0.01f) break;   // 0x1b9db2-0x1b9dd2: 0.01 <= x || x <= -0.01
        --base;
        next = base + 1;
    }
    if (base < 0) {
        base = 0;
        next = 1;
    }

    float force = sample(base);
    if (force < 0.0f) {
        force = record.fallbackForce;
    } else {
        force += (sample(next) - force) * 0.1f * (lookupSpeed - base * 10.0f);
        if (force > record.maxForce) force = record.maxForce;
        if (force < 0.0f) return 0.0f;
    }

    int secondaryIndex = static_cast<int>((force - 50.0f) * 0.02f);
    if (secondaryIndex < 0) return 0.0f;
    int secondaryNext;
    float secondaryBase;
    if (secondaryIndex < 15) {
        secondaryNext = secondaryIndex + 1;
        secondaryBase = secondaryIndex * 50.0f;
    } else {
        secondaryIndex = 14;
        secondaryNext = 15;
        secondaryBase = 700.0f;
    }
    const float lower = dcMotorSecondarySample(record, secondaryIndex);
    return lower + (force - 50.0f - secondaryBase) * 0.02f *
                       (dcMotorSecondarySample(record, secondaryNext) - lower);
}

// Exact AC branch of getMotorPower (0x1b9ee0).  The force walk shares the
// 10-km/h sample shape with DC but accepts only samples >= +0.01 or <= -0.001;
// the open interval (-0.001, +0.01) walks the base/next pair backward.  Its
// second stage selects one of seven threshold buckets and interpolates the
// corresponding 16-entry row in 25-unit force segments.
inline float acMotorPower(const MotorCapaACRecord& record, int limCr, float speed) {
    if (limCr < 1 || limCr > 13) return 0.0f;   // 13 force rows are present in the record (header row count 12)

    float lookupSpeed = speed;
    int base = 0;
    if (lookupSpeed >= 0.0f) {
        base = static_cast<int>(lookupSpeed) / 10;
        if (base > 34) base = 34;
    } else {
        lookupSpeed = 0.0f;
    }

    int next = base + 1;
    const int row = limCr - 1;
    auto sample = [&](int index) { return record.force[row][index]; };
    while (next > 0) {
        const float candidate = sample(next);
        if (candidate >= 0.01f || candidate <= -0.001f) break;
        --base;
        next = base + 1;
    }
    if (base < 0) {
        base = 0;
        next = 1;
    }

    float force = sample(base);
    const float upper = sample(next);
    force += (upper - force) * 0.1f * (lookupSpeed - base * 10.0f);
    if (force < 0.0f) force = 0.0f;

    int bucket = 6;
    for (int i = 0; i < 6; ++i) {
        if (lookupSpeed < record.threshold(limCr, i)) {
            bucket = i;
            break;
        }
    }

    const int segment = static_cast<int>((force - 25.0f) * 0.04f);
    const float segmentForce = segment * 25.0f;
    const float lower = record.secondary[bucket][segment];
    const float upperSecondary = record.secondary[bucket][segment + 1];
    return lower + (force - 25.0f - segmentForce) * 0.04f *
                       (upperSecondary - lower);
}

struct MotorParams {
    int   notch;       // current notch (0-5, from getEngineNoch)
    float speed;       // current speed (km/h)
    int   motorModel;  // < 0x16 = DC, >= 0x16 = AC
    float weight;      // TrnAllWeight
    float acceleUp;    // AcceleUp multiplier (item effect: 2x motor power)
};

// Brake power (BLOCK_E_PHYSICS.md E1, getBrakePower)
struct BrakeParams {
    int   brake;        // current brake level (0-8, 9=EB)
    float weight;       // TrnAllWeight
    bool  atsEmergency; // GameCondition & 0x4
    bool  emergencyBrakeMode;
    float brakeJumpTableValue; // from BrakeJumpTbl[motorModel * 8]
    float extCapaHalf;  // ExtCapa[...+8] * 0.5 (half axle count)
    float weatherFactor;// 1.0 - Kassou_time * coefficient
};

inline float computeBrakeForce(const BrakeParams& p) {
    float force = p.brakeJumpTableValue * p.extCapaHalf;
    // Weather/tunnel slip factor
    force *= p.weatherFactor;
    // Emergency multiply
    if (p.atsEmergency)    force *= 4.0f;
    if (p.emergencyBrakeMode) force *= 2.0f;
    return force;
}

// ── G-sensor (BLOCK_E_PHYSICS.md E4, setGsensor) ──
struct GSensorState {
    float value;      // current G-sensor value
    float preRunMove; // previous frame runMove
};

// setGsensor(0) (0x1b9620), the tail of ttTrainGo. `speedKmh` is the original's Speed register (getSpeed 0x1b9d0c, km/h).
inline void updateGSensor(GSensorState& gs, float speedKmh) {
    // Dual-decompiled (Ghidra + Binary Ninja, 2026-10-20):
    //   fVar2 = getSpeed() * 0.00462963         -- DAT_001b96e0 = 0x3B97B427, m/frame from km/h (1/216)
    //   fVar3 = fVar2 - PreRunMove              -- delta
    //   braking (fVar3<0): fVar4 = fVar3 * -80000; stop-jolt amplifies ONLY
    //     here: fVar4 += (0.2 - fVar2)*fVar4*10 when fVar2 < 0.2 (0.2 m/frame = 43 km/h)
    //   accelerating:   fVar4 = fVar3 *  80000
    //   cap 100.0 (no protective item; the item path feeds 0 into the smoothing)
    //   GSensePower += (capped - GSensePower) * 0.4
    //   PreRunMove = fVar2  (speed-derived, NOT _RunMove - directionless)
    float fVar2 = speedKmh * kGSensorSpeedToMFrame;
    float fVar3 = fVar2 - gs.preRunMove;          // delta (acceleration/deceleration)
    float fVar4;
    if (fVar3 < 0.0f) {
        fVar4 = fVar3 * kGSensorBrakeMul;         // braking (negative * -80000 = positive)
        // Stop-jolt amplification: inside the braking branch only
        if (fVar2 < kGSensorStopJoltThresh) {
            fVar4 += (kGSensorStopJoltThresh - fVar2) * fVar4 * kGSensorStopJoltMul;
        }
    } else {
        fVar4 = fVar3 * kGSensorAccelMul;         // acceleration
    }
    // Cap at 100.0 without protective items (the no-item path of the binary;
    // the item path would feed GSensePower toward 0 instead).
    float fVar5 = fVar4;
    if (fVar4 > kGSensorCap) fVar5 = kGSensorCap;
    // Exponential smoothing: GSensePower += (fVar5 - GSensePower) * 0.4
    gs.value += (fVar5 - gs.value) * kGSensorSmoothCoeff;
    gs.preRunMove = fVar2;
}

// ── Speed limit system (BLOCK_E_PHYSICS.md E3, setCommonSpeedLim) ──
// Three sources: lim[0] = route/manual, lim[1] = ATC, lim[2] = ATS.
// Active limit = min positive value; zero/negative ignored unless all zero.
struct SpeedLimitSystem {
    float limRoute = 0.0f;  // lim[0] — route/manual posted limit
    float limAtc   = 0.0f;  // lim[1] — ATC limit (also sets comAtc)
    float limAts   = 0.0f;  // lim[2] — ATS limit
};
inline float activeSpeedLimit(const SpeedLimitSystem& s) {
    float min = 0.0f;
    bool found = false;
    if (s.limRoute > 0.0f) { min = s.limRoute; found = true; }
    if (s.limAtc   > 0.0f && (!found || s.limAtc   < min)) { min = s.limAtc;   found = true; }
    if (s.limAts   > 0.0f && (!found || s.limAts   < min)) { min = s.limAts;   found = true; }
    return found ? min : 0.0f;
}

inline void resetSpeedLimits(SpeedLimitSystem& s) {
    s.limRoute = 0.0f;
    s.limAtc = 0.0f;
    s.limAts = 0.0f;
}

// ── ATC speed limit (getAtcLimit 0x1ba8e4, the atcSpeed rows) ──────────────
// The original's per-event ATC limit: the event's selector (signed 16-bit at
// source_rail_trig + 0x4) minus 0x4e is the atcSpeed index; if the event sits
// in the 64-entry atcSigBuf (0x6d2494, filled by the byte-exact
// setAtcEventPointTop with stored value 7), the index is clamped to that
// entry's stored value first. Returns the atcSpeed row (km/h, float in s0).
//
// Dual decompiler evidence (both agree; the plan's 0x1ba8e5 is the second
// halfword of the first Thumb instruction — the function starts 0x1ba8e4):
//   Ghidra `dgf` getAtcLimit @ 0x001ba8e4:
//     iVar3 = param_1->source_rail_trig->selector - 0x4e;
//     iVar1 = 0;
//     while (true) {
//       iVar2 = iVar1 + 1;
//       if (atcSigBuf[iVar1].ptr == 0) break;
//       if (param_1 == atcSigBuf[iVar1].ptr) {
//         iVar3 = param_1->source_rail_trig->selector - 0x4e;  // recompute
//         if (atcSigBuf[iVar1].val <= iVar3) iVar3 = val;  // idx = min
//         break;
//       }
//       iVar1 = iVar2; if (iVar2 == 0x40) break;
//     }
//     return atcSpeed[iVar3];
//   BinaryNinja `dgf.bndb` _Z11getAtcLimitP9EVENT_TAG @ 0x1ba8e6:
//     r6 = sx.d(*(*(arg1+0x20)+4)) - 0x4e;          (ldrsh — signed)
//     do { r1 = atcSigBuf[i].ptr; i++;
//          if (r1 == 0) break;
//          if (arg1 == r1) { r3 = atcSigBuf[i-1].val;
//                           r6 = recompute; if (r6 s>= r3) r6 = r3; break; }
//     } while (i != 0x40);
//     return atcSpeed[r6];                          (vldr s0 — float)
//
// Disassembly ground truth (Thumb):
//   001ba8e4 ldr r2,[r0,#0x20]  001ba8e6 movs r3,#0   001ba8e8 push {r4,r5,r6}
//   001ba8ea movw/movt r4,#0x6d2494        (atcSigBuf base)
//   001ba8f2 ldrsh r6,[r2,#4]  001ba8f6 subs r6,#0x4e
//   001ba902 ldr r1,[r4,r3,lsl#3] (ptr[i])  001ba90a lsls r5,r3,#3
//   001ba910 adds r3,#1         001ba912 cmp r1,#0    001ba914 bne match-check
//   001ba8fa cmp r0,r1          001ba8fc beq clamp
//   001ba8fe cmp r3,#0x40       001ba900 beq end
//   001ba92a ldr r1,[r0,#0x20]  001ba92c add r2,r5    001ba92e ldr r3,[r2,#4]
//   001ba930 ldrsh r6,[r1,#4]   001ba934 subs r6,#0x4e  001ba936 cmp r6,r3
//   001ba938 it ge             001ba93a movge r6,r3    001ba93c b end
//   001ba916 movw/movt r3,#0x4251c8 (atcSpeed base)  001ba91e add r3,r3,r6,lsl#2
//   001ba924 vldr s0,[r3]      001ba928 bx lr
//
// atcSpeed @ 0x4251c8 — 10 floats, verbatim from the binary (symbol
// _ZL8atcSpeed). Index 0 = no ATC; 1..7 = the seven ATC speed grades
// (15..90 km/h); 8/9 = the clear/sentinel zeros that controlAtc's
// atcSign == 8 "ATC cleared" state reads (setAtcLimit(-1) -> atcSign = 8).
constexpr float kAtcSpeedTable[10] = {
    0.0f, 15.0f, 25.0f, 45.0f, 55.0f, 65.0f, 75.0f, 90.0f, 0.0f, 0.0f};

// limSpeed @ 0x425380 (nm -C on dgf; 27 floats [5, 10, ..., 125, 25, 0]) - the ORIG's posted-limit table, indexed by (sign selector - 0x35):
// 0x35..0x4D -> 5..125 km/h (index 11 = 60, 12 = 65), index 25 = 25 (the slow zone of setSlowEvent), index 26 (0x1a) = 0 = no posted limit.
// An earlier port read it at file offset 0x41d38c = VA 0x42538c, i.e. 3 floats into the table (20 km/h first), which made every posted limit
// 15 km/h too high (selector 0x41 judged at 80). Original check: at the Chuo 13 start the next-limit register (comLimNext 0x6d2e3c) reads 60.0
// with the 0x40 sign ahead (limSpeed[0x40 - 0x35] = limSpeed[11] = 60). Shared by controlSpeedLimit's overspeed judge (game_loop) and the
// autodrive's cruise target (main.cpp), so both enforce the ACTIVE sign limit (the ORIG judges against speedLimit, not the announced comLim).
constexpr float kLimSpeedTable[27] = {
    5.0f,   10.0f,  15.0f,  20.0f,  25.0f,  30.0f,  35.0f,  40.0f,
    45.0f,  50.0f,  55.0f,  60.0f,  65.0f,  70.0f,  75.0f,  80.0f,
    85.0f,  90.0f,  95.0f,  100.0f, 105.0f, 110.0f, 115.0f, 120.0f,
    125.0f, 25.0f,  0.0f};

// gtype @ 0x4251f0 — 8 ints, verbatim (setAtcGuide(int)::gtype): the
// guide-icon ID setAtcLimit passes to inGuide(2, gtype[atcSign]). The 8
// kanko_no sound codes follow adjacently at 0x425210 — bound via the
// s->kankoNoBase seam (getAtcLimitKanko reads the same table:
// 001bb034-001bb038).
constexpr int kAtcGuideType[8] = {
    0x33, 0x1c, 0x1e, 0x22, 0x24, 0x26, 0x28, 0x2b};

// getAtcLimit_index — the byte-exact index computation of getAtcLimit
// (0x1ba8e4..0x1ba93c): the signed (ldrsh) selector read minus 0x4e, then
// the 64-entry atcSigBuf scan (NULL entry terminates; a matching entry
// clamps idx to its stored value, 001ba936-001ba93a), returning the
// atcSpeed index. No host hardening — the original's register flow
// verbatim (a null tag32 faults here, as in the original; callers that need
// host safety use impl_getAtcLimit). The unbound-seam guard (`if (base)`)
// is the shared seam convention (unbound global = zeroed memory: entry 0
// ptr = 0 terminates the scan — the same result the original gets from the
// fresh BSS), not a behavior change.
inline int getAtcLimit_index(uint32_t tag32) {
    namespace a = set_atc_detail;
    // 001ba8e4/001ba8f2/001ba8f6: idx = (int16)*(tag->source_rail_trig + 4) - 0x4e.
    // ldrsh — an explicitly signed int16_t load (sign-extended to int by
    // promotion); identical to the u16 read for the in-range selectors
    // [0x4f,0x55] that the ATC band uses.
    const uint8_t* e = a::ev(tag32);
    const uint32_t srt = *reinterpret_cast<const uint32_t*>(e + 0x20);
    auto readIdx = [&]() {
        return *reinterpret_cast<const int16_t*>(a::ev(srt) + 4) - 0x4e;
    };
    int idx = readIdx();

    // 001ba8ea..001ba93c: scan atcSigBuf (64 x 8-byte {u32 ptr, i32 val} at
    // base + i*8); a NULL entry terminates; a matching entry clamps idx to its
    // stored value. The base is the setAtcEventPointTop global (0x6d2494).
    const uint8_t* base = a::p_atcGrp;
    if (base) {
        for (int i = 0; i < 0x40; i++) {
            const uint8_t* ent = base + i * 8;
            const uint32_t ptr = *reinterpret_cast<const uint32_t*>(ent);
            if (ptr == 0) break;  // 001ba912-001ba914
            if (ptr == tag32) {   // 001ba8fa-001ba8fc
                const int32_t lim = *reinterpret_cast<const int32_t*>(ent + 4);
                idx = readIdx();  // 001ba92a-001ba934 (recompute)
                if (idx >= lim) idx = lim;  // 001ba936-001ba93a (it ge/movge)
                break;
            }
        }
    }
    return idx;
}

// impl_getAtcLimit_exact — the byte-exact core of getAtcLimit (0x1ba916-
// 001ba924: `vldr s0, [atcSpeed + idx*4]`). Direct table indexing — no
// bounds clamp, no null check. Matches the original exactly, including its
// crash-on-null / garbage-on-OOB behavior, which the original's callers
// never reach.
inline float impl_getAtcLimit_exact(uint32_t tag32) {
    return kAtcSpeedTable[getAtcLimit_index(tag32)];
}

// impl_getAtcLimit — the host wrapper (what the native_ports.h forwarder
// calls). The byte-exact core plus the two host hardenings: a null event
// returns 0.0f instead of faulting, and the index is kept inside the
// 10-row table (real ATC selectors [0x4f,0x55] give idx [1,7] and are
// unaffected by either guard).
inline float impl_getAtcLimit(uint32_t tag32) {
    if (tag32 == 0) return 0.0f;
    int idx = getAtcLimit_index(tag32);
    if (idx < 0) idx = 0;
    if (idx >= 10) idx = 9;
    return kAtcSpeedTable[idx];
}

// impl_getAtcLimit_sel — getAtcLimit for a host-resident tag (the navi walk's EventTagEntry, a plain C++ struct).
// getAtcLimit_index dereferences the tag's +0x20 source token and that token's +4 selector as 32-bit pointers,
// which only round-trips below 4 GB (the 32-bit armhf build); on a 64-bit host (Windows) the heap address
// truncates and the read faults. The selector the token would resolve to is the same int16 the entry already
// holds (EventTagEntry.type == RailTrigEntry.selector), so it is passed in; the atcSigBuf scan keeps comparing the
// truncated tag token exactly as its writers store it. Same result as impl_getAtcLimit where both work.
inline float impl_getAtcLimit_sel(uint32_t tag32, int16_t selector) {
    namespace a = set_atc_detail;
    int idx = static_cast<int>(selector) - 0x4e;
    const uint8_t* base = a::p_atcGrp;
    if (base) {
        for (int i = 0; i < 0x40; i++) {
            const uint8_t* ent = base + i * 8;
            const uint32_t ptr = *reinterpret_cast<const uint32_t*>(ent);
            if (ptr == 0) break;
            if (ptr == tag32) {
                const int32_t lim = *reinterpret_cast<const int32_t*>(ent + 4);
                if (idx >= lim) idx = lim;
                break;
            }
        }
    }
    if (idx < 0) idx = 0;
    if (idx >= 10) idx = 9;
    return kAtcSpeedTable[idx];
}

// RunRegist (0x1ba3ac) — byte-exact port of the rolling-resistance helper,
// dual-decompiled (Ghidra + BN, 2026-09-09).  The two model parameters of the
// original signature are unused.  Literal pool 0x1ba4b0-0x1ba4cc resolved by
// data xrefs: 1.055f (v factor, both formation paths), 0.00624f/0.028f (axle
// term), 0.0164f/1.32f (linear term), weather 1.01f/1.03f/1.02f (tbb table
// 0x1ba470: weather 2,4 -> 1.01f; 3 -> 1.02f; 5 -> 1.03f).  Op order from the
// disassembly (the vmla/vnmls are the chained, non-fused VFP forms):
//   v = fabs(speed) * 1.055f                       (vabs + vmul)
//   rear == -1: axles = front.axleCount; coeff = front.rolling
//   else:       axles = float(front.axleCount) + float(rear.axleCount)
//               coeff = (front.rolling + rear.rolling) * 0.5f
//   w = tunnel ? 1.0f : {2,4:1.01f 3:1.02f 5:1.03f default:1.0f}
//   t = (axles*0.00624f - 0.00624f) + 0.028f        (vnmls chained, then vadd)
//   a = v*v * t / W                                (vmul, vmul, vdiv)
//   b = 1.32f + v*0.0164f                           (vmla chained)
//   return (b + a) * coeff * w                     (vadd, vmul, vmul)
inline float impl_RunRegist(float speed, const ExtCapaRecord* front,
                            const ExtCapaRecord* rear, float weight,
                            bool inTunnel, int weather) {
    const float v = std::fabs(speed) * 1.055f;
    float axles;
    float coeff;
    if (rear == nullptr) {
        axles = static_cast<float>(front->axleCount);
        coeff = front->rollingResistanceCoeff;
    } else {
        axles = static_cast<float>(front->axleCount) +
                static_cast<float>(rear->axleCount);
        coeff = (front->rollingResistanceCoeff + rear->rollingResistanceCoeff) * 0.5f;
    }
    float w;
    if (inTunnel) {
        w = 1.0f;
    } else {
        switch (weather) {
        case 2:
        case 4: w = 1.01f; break;
        case 3: w = 1.02f; break;
        case 5: w = 1.03f; break;
        default: w = 1.0f; break;
        }
    }
    const float t =
        (axles * kRollingAxlePerWheel - kRollingAxlePerWheel) + kRollingWheelBase;
    const float a = v * v * t / weight;
    const float b = kRollingCoeffBase + v * kRollingSpeedCoeff;
    return (b + a) * coeff * w;
}

// TunnelRegist (0x1ba524) — byte-exact, dual-decompiled (Ghidra + BN).
// Not in tunnel: 0.0.  Two cars: (front+rear tunnel coeff at ExtCapa +0x18)
// * 0.5f * 1.7f (DAT_001ba584); single car: front coeff * 1.7f (NO 0.5f —
// the 0.5 average only exists on the two-car path).
inline float impl_TunnelRegist(const ExtCapaRecord* front, const ExtCapaRecord* rear,
                               bool inTunnel) {
    if (!inTunnel) return 0.0f;
    if (rear == nullptr) return front->tunnelResistanceCoeff * kTunnelResistanceMul;
    return (front->tunnelResistanceCoeff + rear->tunnelResistanceCoeff) *
           0.5f * kTunnelResistanceMul;
}

// ── The physics step (BLOCK_E_PHYSICS.md E2, ttTrainGo) ──
// One 60Hz frame of train physics integration.
//
// UNITS: the original's Speed register (0x6d2470, getSpeed 0x1b9d0c) is km/h. ttTrainGo feeds it unchanged to every table and
// constant it consults - the RunRegist polynomial (1.32 + 0.0164 v + ...), StartRegist (<= 3.5), the 10-km/h motor-force rows,
// the brake records' 35.2 km/h thresholds, CurveGradeRegist's `speed < 10`, DenDigitalSpeed((int)Speed) on the speed meter - and
// converts only for the position step, `_RunMove = Speed * (1/216)` metres per frame (DAT_001b9d08, 0x1b9ba4/0x1b9c76). The
// clean room keeps TrainState::speed in m/s (the judges, HUD feed and replay ring all multiply by kKmhPerMps), so physicsStep
// converts at its boundary: state.speed [m/s] -> km/h in, km/h -> m/s out, and runs the whole integrator in the original's units.
// (The earlier build fed km/h tables with an m/s register and added the same per-frame increment, so the train accelerated ~3.6x
// too fast; docs/ENGINE_DIVERGENCE.md V22.)
struct PhysicsInput {
    // Controller state
    int   notch;        // raw notch (0=N, 1-5=P1-P5); getEngineNoch (0x20054c) is the identity for controller types 0/2
    int   brake;        // raw brake (0=release, 1-8=B1-B8, 9=EB); getEngineBrake (0x200588) likewise
    // Motor model
    int   motorModel;   // < 0x16 = DC, >= 0x16 = AC
    int   limCr = 1;    // LimCr_ (0x6d2476): ttTrainInit writes 1 and nothing else writes it. getBrakePower's BrakeFunc_E target
                        // factor (LimCr_+5)/6. NOT the motor row (that is the clamped notch, see motorRowForNotch).
    const MotorPhysicsTables* motorTables = nullptr;
    const BrakePhysicsTables* brakeTables = nullptr;
    BrakeEnvironmentState* brakeEnvironment = nullptr;
    int   frontMotorModel = -1;
    int   rearMotorModel = -1;
    int   frontBrakeCapability = -1;   // front ExtCapa index
    int   rearBrakeCapability = -1;    // rear ExtCapa index, -1 = single-car formation
    int   frontBrakeAxles = 0;
    int   rearBrakeAxles = 0;
    float frontMotorWeight = 1.0f;  // ExtCapa[capability+0x04]
    float rearMotorWeight = 1.0f;   // ExtCapa[capability+0x04]
    float trnAllWeight; // train total weight
    int   axles;        // total axle count (front + rear)
    float frontExtCapa; // rolling-resistance coefficient (ExtCapa[...+0x14])
    float rearExtCapa;  // rolling-resistance coefficient
    float frontTunnelResistanceCoeff = 0.0f; // ExtCapa[...+0x18]
    float rearTunnelResistanceCoeff = 0.0f;  // ExtCapa[...+0x18]
    // Environment
    bool  inTunnel;
    int   weather;      // 0=dry, 2/4=rain, 3=heavy, 5=snow (Weather_mot is only ever written 0 in the shipped game)
    float gradeResist = 0.0f;  // CurveGradeRegist grade output (local_48 in ttTrainGo), kgf/t; positive = uphill
    float curveResist = 0.0f;  // CurveGradeRegist curve output = Rc (0x6d2478), kgf/t
    // Item effects
    float acceleUp;     // 2x motor power while active
    // Direction
    int   direc;        // Direc_: nonzero = reverse (never set in the shipped game)
    // Emergency
    bool  atsEmergency;      // GameCondition & 0x4
    bool  emergencyBrakeMode; // EmergencyBrakeMode == 1
};

struct PhysicsOutput {
    float speed;       // new runtime speed (m/s)
    float speedKmh;    // the same value in the original's units (the Speed register, km/h)
    float runMove;     // new runMove (m/frame)
    float runDir;      // direction (1 or -1)
    float gsensor;     // updated G-sensor value
    float preRunMove;  // runMove to carry into next frame's G-sensor delta
    float motorForce;  // computed motor force per tonne of train weight (kgf/t)
    float brakeForce;  // computed brake force per tonne of train weight (kgf/t)
    float totalResist; // total resistance (rolling + starting + tunnel + curve), kgf/t
};

// The row selector ttTrainGo passes to getMotorPower (0x1b9c9c-0x1b9cb6): the power notch clamped to [0, rowCount] where the row
// count is the first halfword of the FRONT car's motor record (5 in every shipped DC record). Row 0 (notch N) means no force.
inline int motorRowForNotch(const MotorPhysicsTables& tables, int frontModel, int notch) {
    int rows = 0;
    if (frontModel >= 0 && frontModel < 0x16) {
        if (tables.dcRecords == nullptr || frontModel >= static_cast<int>(tables.dcRecordCount)) return -1;
        rows = tables.dcRecords[frontModel].rowCount();
    } else if (frontModel >= 0x16) {
        const int acIndex = frontModel - 0x16;
        if (tables.acRecords == nullptr || acIndex >= static_cast<int>(tables.acRecordCount)) return -1;
        rows = tables.acRecords[acIndex].rowCount();
    } else {
        return -1;
    }
    const int want = notch & ~(notch >> 31);   // bic r1,r1,r1,asr #31: max(notch, 0)
    return rows >= want ? want : rows;
}

// getMotorPower (0x1b9ee0, dual-decompiled): per car, the DC_MotorPower / AC table force for (row, km/h Speed) times the car's
// ExtCapa motor-force weight; front and rear (if present) are summed and the sum is multiplied by 1.3 (DAT_001ba218,
// MotorPhysicsTables::finalMotorScale). row == 0 gives 0 for the car. A nonzero Direc_ negates the speed for the table lookup.
// Returns false when a model's record is not available (the caller then uses its compatibility fallback).
inline bool trainMotorForce(const MotorPhysicsTables& tables, int frontModel, int rearModel,
                            float frontWeight, float rearWeight, int row, float speedKmh,
                            int direc, float& outForce) {
    const float lookup = (direc != 0) ? -speedKmh : speedKmh;
    auto car = [&](int model, float& force) -> bool {
        if (row == 0) { force = 0.0f; return true; }
        if (model >= 0 && model < 0x16) {
            if (tables.dcRecords == nullptr || model >= static_cast<int>(tables.dcRecordCount)) return false;
            force = dcMotorPower(tables.dcRecords[model], row, lookup);
            return true;
        }
        if (model >= 0x16) {
            const int acIndex = model - 0x16;
            if (tables.acRecords == nullptr || acIndex >= static_cast<int>(tables.acRecordCount)) return false;
            force = acMotorPower(tables.acRecords[acIndex], row, lookup);
            return true;
        }
        return false;
    };
    float front = 0.0f;
    if (!car(frontModel, front)) return false;
    float force = front * frontWeight;
    if (rearModel >= 0) {
        float rear = 0.0f;
        if (!car(rearModel, rear)) return false;
        force = force + rear * rearWeight;
    }
    outForce = force * tables.finalMotorScale;
    return true;
}

// ttTrainGo (0x1b9960) - single frame physics integration, dual-decompiled (Ghidra + Binary Ninja + Thumb disassembly 2026-10-20).
// Order of the original: getEngineNoch/Brake -> RunRegist, StartRegist, TunnelRegist, CurveGradeRegist -> getMotorPower (only
// while the brake level is <= 0; x2 with AcceleUp) / TrnAllWeight (negated for Direc_) -> getBrakePower (EVERY frame, level 0
// included, so the air-brake pressure keeps smoothing after a release) / TrnAllWeight -> integration -> position step -> setGsensor.
inline PhysicsOutput physicsStep(const TrainState& state, const PhysicsInput& in, SpeedLimitSystem& /*speedLimits*/) {
    PhysicsOutput out{};
    const float speed = state.speedKmh();   // the original's Speed register (km/h): the shadow of the last step, not the m/s round trip (TrainState::speedKmh)
    const int effNotch = in.notch;
    const int effBrake = in.brake;
    const bool hasRear = in.rearBrakeCapability != -1;

    // RunRegist 0x1ba3ac: single car -> front coefficient; else the mean. Skips the weather factor inside a tunnel.
    const float coeff = hasRear ? (in.frontExtCapa + in.rearExtCapa) * 0.5f : in.frontExtCapa;
    float weather = 1.0f;
    if (!in.inTunnel) {
        if (in.weather == 2 || in.weather == 4) weather = 1.01f;
        else if (in.weather == 3) weather = 1.02f;
        else if (in.weather == 5) weather = 1.03f;
    }
    const float rRoll = rollingResistance(speed, in.axles, in.trnAllWeight, coeff, weather);
    const float rStart = startingResistance(speed);
    const float rTunnel = tunnelResistance(in.frontTunnelResistanceCoeff, in.rearTunnelResistanceCoeff, in.inTunnel, hasRear);

    // ttTrainGo 0x1b9b3c-0x1b9b56: the resistance sum is zero at standstill and takes the sign of the speed.
    float resist = 0.0f;
    if (speed != 0.0f) {
        resist = rRoll + rStart + in.curveResist + rTunnel;   // ((run + start) + Rc) + tunnel
        if (speed < 0.0f) resist = -resist;
    }
    out.totalResist = resist;

    // Motor: evaluated while the brake level is <= 0 (0x1b9ae6-0x1b9aee, 0x1b9ce4).
    float motor = 0.0f;
    if (effBrake <= 0) {
        bool done = false;
        if (in.motorTables != nullptr) {
            const int frontModel = (in.frontMotorModel >= 0) ? in.frontMotorModel : in.motorModel;
            const int row = motorRowForNotch(*in.motorTables, frontModel, effNotch);
            float force = 0.0f;
            if (row >= 0 && trainMotorForce(*in.motorTables, frontModel, in.rearMotorModel, in.frontMotorWeight,
                                            in.rearMotorWeight, row, speed, in.direc, force)) {
                motor = force;
                done = true;
            }
        }
        if (!done && effNotch > 0) {
            // Compatibility fallback for callers that have not loaded authored tables yet. It is intentionally isolated
            // from the recovered path.
            motor = static_cast<float>(effNotch);
        }
        if (in.acceleUp != 0.0f) motor = motor + motor;   // 0x1b9cdc: AcceleUp doubles the force
    }
    float motorPerWeight = motor / in.trnAllWeight;       // 0x1b9b1e
    if (in.direc != 0) motorPerWeight = -motorPerWeight;  // 0x1b9b28
    out.motorForce = motorPerWeight;

    // Brake: getBrakePower runs every frame with the clamped level (< 0 -> 0, >= 10 -> 9).
    const int brakeLevel = effBrake < 0 ? 0 : (effBrake >= 10 ? 9 : effBrake);
    float brakeForce = 0.0f;
    float authoredBrakeForce = 0.0f;
    const bool hasAuthoredBrakePath =
        in.brakeTables != nullptr && in.brakeEnvironment != nullptr &&
        in.frontMotorModel >= 0 && in.frontBrakeAxles != 0 &&
        in.frontBrakeCapability >= 0;
    if (hasAuthoredBrakePath && brakePowerFromTables(
            *in.brakeTables, in.frontBrakeCapability,
            in.rearBrakeCapability, in.frontMotorModel,
            in.rearMotorModel, in.limCr, brakeLevel,
            speed, in.frontBrakeAxles, in.rearBrakeAxles,
            in.weather, in.inTunnel, in.atsEmergency,
            in.emergencyBrakeMode, *in.brakeEnvironment,
            authoredBrakeForce)) {
        brakeForce = authoredBrakeForce / in.trnAllWeight;
    } else if (effBrake > 0) {
        // Compatibility fallback for callers that have not supplied the verified authored brake tables yet.
        BrakeParams bp{};
        bp.brake = effBrake;
        bp.weight = in.trnAllWeight;
        bp.atsEmergency = in.atsEmergency;
        bp.emergencyBrakeMode = in.emergencyBrakeMode;
        bp.brakeJumpTableValue = (float)effBrake;
        bp.extCapaHalf = in.frontExtCapa;
        bp.weatherFactor = weather;
        brakeForce = computeBrakeForce(bp) / in.trnAllWeight;
    }
    out.brakeForce = brakeForce;

    // Integration (0x1b9b5a-0x1b9b7a): Speed += (((motor/W) - grade) - resist) * K; the brake term is (brake/W) * K.
    const float brakeTerm = brakeForce * kAccelerationFactor;
    const float v = speed + ((motorPerWeight - in.gradeResist) - resist) * kAccelerationFactor;

    // 0x1b9b7e-0x1b9be8: the brake term is subtracted from a positive speed (never below 0); without a brake term a negative
    // speed is floored at 0. baseMove is Speed * (1/216), metres per frame.
    float newSpeed = 0.0f;
    float baseMove = 0.0f;
    if (brakeTerm == 0.0f) {
        if (v >= 0.0f) { newSpeed = v; baseMove = v * kKmPerMFrame; }
    } else if (v > 0.0f) {
        const float w = v - brakeTerm;
        if (w >= 0.0f) { newSpeed = w; baseMove = w * kKmPerMFrame; }
    }   // v == 0 or v < 0 with a brake term: Speed = 0, _RunMove = 0

    out.speedKmh = newSpeed;
    out.speed = newSpeed / kKmhPerMps;
    out.runDir = state.runDir;                        // _RunMove = (Speed * (1/216)) * (float)_RunDir
    out.runMove = baseMove * out.runDir;

    // setGsensor(0) (0x1b9c16)
    GSensorState gs{state.gsensor, state.preRunMove};
    updateGSensor(gs, newSpeed);
    out.gsensor = gs.value;
    out.preRunMove = gs.preRunMove;

    // Coasting score (notch=0 and brake=0): `dist5 += |runMove|; if (dist5 >= 5.0) setInertiaRunScore()` is handled in the
    // scoring module, not physics.

    return out;
}

// ── Taikou (overtake) trigger matching ───────────────────────────────────
// The original works on per-station chains of 0x38-byte
// DGF_TaikouTriggerRecords: getTaikouDataTbl (0x1bed21) maps the current
// station key (first int of the station status) to a record chain via the
// 0x4253fc slot table (0x14 stride). The clean-room host (taikou_data.h)
// holds the same records as flat per-diagram const TaikouTable[]; the
// per-station chain is the stationKey == current subsequence, and the
// authored corpus has (stationKey, selector, auxId) unique per table, so
// chain-order first match is well-defined.

// 0x1c0619 checkTaikouTrig(selector, aux) - dual-decompiled (Ghidra + BN
// 0x1c0628, agree): gate the int16 RAIL_TRIG+0x04 selector (ldrsh),
// unsigned (selector - 0xd2) < 0x5f, i.e. selector in [0xd2, 0x130); walk
// the current station's chain matching record +0x04 (selector) and +0x08
// (aux) strictly, stride 0x38; return the record else 0.
inline const TaikouRecord* impl_checkTaikouTrig(int selector, int aux,
                                                int stationKey,
                                                const TaikouTable* table) {
  if (table == nullptr) return nullptr;
  if (static_cast<uint32_t>(selector - 0xd2) >= 0x5fu) return nullptr;
  for (int i = 0; i < table->count; ++i) {
    const TaikouRecord& r = table->records[i];
    if (static_cast<int>(r.stationKey) != stationKey) continue;
    if (static_cast<int>(r.selector) == selector &&
        static_cast<int>(r.auxId) == aux) {
      return &table->records[i];
    }
  }
  return nullptr;
}

// 0x1bfdc5 checkJoinTaikouTrig(RAIL_TRIG) - disasm-verified
// (0x1bfdc6-0x1bfdda): ldrsh r0,[r0,#4] (int16 selector); ldr r1,[r0,#0x30]
// (aux); bl checkTaikouTrig; ldr r3,[r0,#0x24]; cmp r3,#5; movne r0,#0 -
// returns the record only when record+0x24 (mode) == 5. The original
// dereferences the checkTaikouTrig result unconditionally (a no-match 0
// would read address 0x24); host hardening: report no-join (0) instead of
// the null deref. Not a behavior change on reachable paths.
inline const TaikouRecord* impl_checkJoinTaikouTrig(int selector, int aux,
                                                    int stationKey,
                                                    const TaikouTable* table) {
  const TaikouRecord* r = impl_checkTaikouTrig(selector, aux, stationKey, table);
  if (r == nullptr) return nullptr;
  return static_cast<int>(r->mode) == 5 ? r : nullptr;
}

// ── Brake code -> level (0x1b61c8) ───────────────────────────────────────
// 0x1b61c8 BrakeCode2Level(code) - dual-decompiled (Ghidra):
//   if ((code - 0x12U) < 0x21) return (int)(char)DAT_004250e6[code];
//   else return -1;
// i.e. brake codes 0x12..0x32 (18..50) map to a level byte, anything else
// -1. The gate implies code in [0x12, 0x32] exactly (as a signed int), so
// the table index is always in bounds. DAT_004250e6 (54 bytes, hex-dumped
// from dgf.bndb 2026-09-09):
static const uint8_t kBrakeCode2LevelTbl[0x36] = {
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  // 0x00
    0xff, 0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x03, 0xff,  // 0x0a
    0xff, 0xff, 0xff, 0x07, 0x09, 0x09, 0xff, 0xff, 0xff, 0xff,  // 0x14
    0xff, 0xff, 0x02, 0x04, 0x05, 0x06, 0x08, 0x09, 0x09, 0xff,  // 0x1e
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x01, 0xff, 0x00, 0x09,  // 0x28
    0x09, 0x00, 0x00, 0x00                                       // 0x32
};
inline int impl_BrakeCode2Level(int code) {
  if (static_cast<uint32_t>(code - 0x12) >= 0x21u) return -1;
  return static_cast<int>(static_cast<signed char>(kBrakeCode2LevelTbl[code]));  // (int)(char)
}


// -- Event table construction (setTrainEventTbl family) ----------------------
// 0x1c0c30 setTrainEventTbl(RAIL_TRIG*, int pointSel, int* outCount) builds
// the per-trigger normalized EventTag list; 0x1c0a60 sub fills it by walking
// the per-station RAIL_TRIG chain. Both dual-decoded against clean Ghidra
// disassembly 2026-09-10 (163 + 151 insns; BN Thumb decode garbled for these).
//
// Native globals (stub-resolved; the impls stay pure):
//   0x6f00052c _EventChainHead  - head of the 0x38-byte RAIL_TRIG chain
//   0x6f0004e4 _RouteTableBase  - 0x4c-byte route-table entries (E[6]/E[8]
//   point-pack gate indices, E[(bit^1)+6|8] second-call gate)
//   0x6e006ce4 _PointBitTable   - 8 bytes per route: two 32-bit pointSel bit
//   words (w0 normal path, w1 when the first sub matched nothing)
//   0x6d003150 _EventAllMax     - EventTag capacity (record clamp)
//   0x6e00c208 _CurrentPoint    - save/set/restore around each distance call
//   0x209104 RilGetRoutePosDistForword(a,b) - seam (native_ports.h:7004);
//     returns the -1.0f failure sentinel when the pair is undefined

// 0x24-byte EventTag record. Offsets from the sub's writes (0x1c0b58-0x1c0b8c)
// and the sentinel writes (0x1c0d06-0x1c0d14): the two int16s pack at
// +0x00/+0x02, +0x0a is padding, and the selection-sort swap (0x1c0d34-0x1c0d86)
// touches only +0x02/+0x04/+0x08/+0x0c/+0x18/+0x20 — +0x00/+0x10/+0x14/+0x1c
// are written once by the sub (0/-1/-1/0) and never swapped.
struct EventTagRecord {
  int16_t f00;   // +0x00: 0 (sub)
  int16_t f02;   // +0x02: 0 (sub) / 0xffff (sentinel)
  int32_t f04;   // +0x04: 0 (sub) / -1 (sentinel)
  int16_t f08;   // +0x08: chain-record class (sub) / -1 (sentinel)
  int32_t f0c;   // +0x0c: chain-record +0x30 (sub) / -1 (sentinel)
  int32_t f10;   // +0x10: -1 (sub)
  int32_t f14;   // +0x14: -1 (sub)
  float  f18;    // +0x18: distance (sub) / -1.0f (sentinel); sort key
  int32_t f1c;   // +0x1c: 0 (calloc)
  int32_t f20;   // +0x20: source chain record (sub)
};  // sizeof == 0x24

// 0x1c0a60 setTrainEventTbl_sub(EVENT_TAG* buf, int routeWord, int pointSel,
// int cpVal, int countIn, ...) - chain walk + record fill. Pure: every native
// global arrives as a parameter.
//
// Argument roles (verified against the top-level sp stores
// 0x1c0c6e-0x1c0c76/0x1c0cb2-0x1c0cb8 and the sub's loads 0x1c0a6a-0x1c0a7c;
// csp = caller sp at the bl):
//   [csp+0] = pointSel, [csp+4] = routeWord (the first call's store is
//   reused for the second call - no re-store), [csp+8] = cpVal in BOTH
//   calls, [csp+12] = cpVal (call 1) / 0 (call 2). [csp+12] feeds only
//   clobbered/dead flag sources (distFn arg-order select 0x1c0af8/0x1c0b1a,
//   the vneg 0x1c0b3e, the E[bit+6] branch 0x1c0bac), so it is
//   observationally irrelevant and not passed.
// routeWord == -1 -> no-op returning countIn (0x1c0a70/0x1c0a80).
//
// Per 0x38-byte chain record (r4 = rec+0x38 in the disasm):
//   * gate = (int)rec+0x08: gate < 0 ends the walk (0x1c0ac4/0x1c0ace);
//     gate != routeWord skips (0x1c0ad6).
//   * class = (int16)rec+0x04: 0x15 or in [0xb4,0xb7] (0x1c0ae2-0x1c0aec:
//     ==0x15 passes, else (cls-0xb4) in [0,3] unsigned).
//   * match: (int16)rec+0x06 == cpVal (0x1c0af2-0x1c0af4).
// On match: _CurrentPoint := pointSel (0x1c0b16); d = distFn(&routeWord,
// &routeWord) - BOTH args are the route word (0x1c0b0a/0x1c0b0c store the
// route word at sp[0x48]/sp[0x30]; the 0x1c0b1c/0x1c0c1a paths differ only
// in argument order); _CurrentPoint restored; the record is skipped when
// d == -1.0f or NaN (vcmpe/vmrs/beq at 0x1c0b30-0x1c0b38: Z=1 also for
// unordered). f18 stores d UN-negated: the intended "negate when
// [csp+8] != [csp+12]" (cmp r7,r9 at 0x1c0b3e) loses its flags to the
// mov.w #0 pairs at 0x1c0b54/0x1c0b64, so the vneg.ne at
// 0x1c0b70-0x1c0b72 never fires and the vstr.ne at 0x1c0b80-0x1c0b82
// (flags from mov.w #0xffffffff, Z=0) merely re-stores the unchanged s0.
// Capacity: after writing, count+1 >= eventAllMax clamps count to
// eventAllMax-1 and stops the walk (0x1c0b9c-0x1c0ba6).
//
// Post-walk: the sub computes E = RouteTable + 0x4c*routeWord and
// bit = ((1u << ((pointSel-1) & 31)) & w1[routeWord]) ? 0 : 1 (w1 = the
// SECOND 32-bit word of the route's point-bit pair; pointSel == 0 -> bit 0)
// and re-walks the chain when E[bit+8] >= 0 (0x1c0ba8-0x1c0be2). E is
// constant across iterations, so that back edge is an infinite loop on any
// data with E[bit+8] >= 0 - real route tables keep it < 0, and the
// observable contract is a single walk. The w0/E[bit+6] variant at
// 0x1c0bf2-0x1c0c0e sits behind a dead branch: its `cmp.w r9,#0` at
// 0x1c0bac loses flags to the `mov.w r2,#0x4c` at 0x1c0bb0, so the `ble`
// at 0x1c0bb8 never fires.
inline int impl_setTrainEventTblSub(EventTagRecord* buf, int routeWord,
                                    int pointSel, int cpVal, int countIn,
                                    const int32_t* chain, int eventAllMax,
                                    int* currentPointSlot,
                                    float (*distFn)(const void*, const void*)) {
  int count = countIn;
  if (routeWord == -1 || chain == nullptr) return count;  // 0x1c0a70/0x1c0a80
  for (const int32_t* rec = chain;; rec += 0x38 / 4) {
    const int gate = rec[8 / 4];                  // rec+0x08 (int)
    if (gate < 0) break;                          // 0x1c0ac6/0x1c0ad4
    if (gate != routeWord) continue;              // 0x1c0ad6/0x1c0adc
    const int16_t cls =
        static_cast<int16_t>(rec[4 / 4] & 0xffff);  // rec+0x04 (int16)
    if (cls != 0x15) {
      const int t = static_cast<int>(cls) - 0xb4;
      if (t < 0 || t > 3) continue;               // 0x1c0ae2-0x1c0aec
    }
    const int16_t mf =
        static_cast<int16_t>(rec[6 / 4] & 0xffff);  // rec+0x06 (int16)
    if (mf != cpVal) continue;                    // 0x1c0af2/0x1c0af4
    // -- matched --
    const int savedCp = *currentPointSlot;        // 0x1c0b14
    *currentPointSlot = pointSel;                 // 0x1c0b16
    const float d = distFn(&routeWord, &routeWord);  // bl 0x209104 (r0=r1)
    *currentPointSlot = savedCp;                  // 0x1c0b94/0x1c0c16
    if (d == -1.0f || d != d) continue;           // 0x1c0b30-0x1c0b38
    EventTagRecord* o = &buf[count];
    o->f00 = 0;                                   // 0x1c0b58 (int16 store)
    o->f02 = 0;                                   // 0x1c0b68
    o->f04 = 0;                                   // 0x1c0b76
    o->f08 = cls;                                 // 0x1c0b7c
    o->f0c = rec[0x30 / 4];                       // 0x1c0b86
    o->f10 = -1;                                  // 0x1c0b88
    o->f14 = -1;                                  // 0x1c0b8a
    o->f18 = d;                                   // 0x1c0b6c (no vneg — see above)
    o->f20 = static_cast<int32_t>(reinterpret_cast<uintptr_t>(rec));  // 0x1c0b8c
    ++count;                                      // 0x1c0b9c/0x1c0ba0
    if (count >= eventAllMax) {                   // 0x1c0b9e cmp (count+1) vs max
      count = eventAllMax - 1;                    // 0x1c0ba4
      break;
    }
  }
  return count;
}

// 0x1c0c30 setTrainEventTbl(RAIL_TRIG* trig, int pointSel, int* outCount) -
// top level. routeWord = *(trig+0x08), cpVal = (int16)*(trig+0x06).
// TMP = XcallocB(_EventAllMax*0x24, "8 ttrigTmp", 0); two sub walks (the
// second gated below, appends at count1 - the chain/match are unchanged
// between calls, so matching records are duplicated when the gate passes,
// exactly as native); FINAL = Xcalloc((total+1)*0x24, "8 tTrig", 0);
// memcpy(FINAL, TMP); XfreeN(&TMP); sentinel; sort; *outCount = total+1.
//
// Second-call gate (0x1c0c7c-0x1c0ca8): E = RouteTable + 0x4c*routeWord.
// The `cmp r4,#0` at 0x1c0c80 (cpVal) feeds the `ble` at 0x1c0c92, but its
// flags are clobbered by the `mov.w r2,#0x4c` at 0x1c0c86 (Z=C=0), so the
// count1==0/w1/bit+8/match=1 branch at 0x1c0dca-0x1c0df4 is DEAD - the
// always-taken path is: pointSel == 0 -> E[6]; else bit = ((w0[routeWord]
// >> (pointSel-1)) & 1) ^ 1 (w0 = FIRST 32-bit word of the route's
// point-bit pair; the ARM lsr shift is mod 32, hence the & 31 guard),
// E[bit+6]; the second call runs when E[idx] != -1 (adds r2,r3,#1; beq).
//
// Sentinel at fin[total] (0x1c0cde-0x1c0d14): the Xcalloc zeroes give
// +0x00/+0x06/+0x0a/+0x10/+0x14/+0x1c/+0x20 = 0; the explicit stores are
// +0x18 = 0xbf800000 (-1.0f), +0x02 = 0xffff, +0x04 = -1, +0x08 = 0xffff,
// +0x0c = -1.
//
// Sort (0x1c0d18-0x1c0d8a): descending selection sort on f18 over
// records [0..total-1] - pass i (1..total-1), j (i..total-1): swap when
// fin[i-1].f18 > fin[j].f18 (vcmpe.f32 s15,s14; vmrs; ble skips on
// s15 <= s14 and on unordered). The swap is PARTIAL (0x1c0d34-0x1c0d86):
// +0x02 (int16), +0x04, +0x08 (int16), +0x0c, the 8-byte pair
// +0x18/+0x1c (vldr/vstr.32 pair), +0x20 - +0x00/+0x06/+0x0a/+0x10/+0x14
// are never swapped. (The `bge` guard at 0x1c0d16 is dead: its flags come
// from the movt r1,#0xbf80 pair at 0x1c0cfe, N=1, V=0.)
inline EventTagRecord* impl_setTrainEventTbl(int routeWord, int pointSel,
                                             int cpVal, int* outCount,
                                             const int32_t* chain,
                                             const int32_t* routeTable,
                                             const int32_t* pointBitTable,
                                             int eventAllMax,
                                             int* currentPointSlot,
                                             float (*distFn)(const void*,
                                                            const void*)) {
  EventTagRecord* tmp = static_cast<EventTagRecord*>(
      std::calloc(static_cast<size_t>(eventAllMax) * 0x24, 1));
  if (tmp == nullptr) {
    if (outCount != nullptr) *outCount = 0;
    return nullptr;
  }
  int total = impl_setTrainEventTblSub(tmp, routeWord, pointSel, cpVal, 0,
                                       chain, eventAllMax, currentPointSlot,
                                       distFn);
  const int32_t* e =
      routeTable + static_cast<size_t>(routeWord) * (0x4c / 4);
  int gateIdx;
  if (pointSel == 0) {
    gateIdx = 6;
  } else {
    const int bit = ((pointBitTable[static_cast<size_t>(routeWord) * 2] >>
                     ((pointSel - 1) & 31)) &
                     1) ^
                    1;
    gateIdx = bit + 6;
  }
  if (e[gateIdx] != -1) {  // 0x1c0ca6/0x1c0ca8
    total = impl_setTrainEventTblSub(tmp, routeWord, pointSel, cpVal, total,
                                     chain, eventAllMax, currentPointSlot,
                                     distFn);
  }
  const size_t finalBytes = static_cast<size_t>(total + 1) * 0x24;
  EventTagRecord* fin =
      static_cast<EventTagRecord*>(std::calloc(finalBytes, 1));
  if (fin == nullptr) {
    std::free(tmp);
    if (outCount != nullptr) *outCount = 0;
    return nullptr;
  }
  std::memcpy(fin, tmp, finalBytes);
  std::free(tmp);  // XfreeN(&TMP) - nulling a local is unobservable
  fin[total].f02 = -1;   // 0x1c0d0a
  fin[total].f04 = -1;   // 0x1c0d10
  fin[total].f08 = -1;   // 0x1c0d12
  fin[total].f0c = -1;   // 0x1c0d14
  fin[total].f18 = -1.0f;  // 0x1c0d06 (0xbf800000)
  for (int i = 1; i < total; ++i) {
    for (int j = i; j < total; ++j) {
      if (fin[i - 1].f18 > fin[j].f18) {  // strict > (ble skips <=/unordered)
        const int16_t t2 = fin[i - 1].f02;
        fin[i - 1].f02 = fin[j].f02;
        fin[j].f02 = t2;
        const int32_t t4 = fin[i - 1].f04;
        fin[i - 1].f04 = fin[j].f04;
        fin[j].f04 = t4;
        const int16_t t8 = fin[i - 1].f08;
        fin[i - 1].f08 = fin[j].f08;
        fin[j].f08 = t8;
        const int32_t tc = fin[i - 1].f0c;
        fin[i - 1].f0c = fin[j].f0c;
        fin[j].f0c = tc;
        const float td = fin[i - 1].f18;
        fin[i - 1].f18 = fin[j].f18;
        fin[j].f18 = td;
        const int32_t t1c = fin[i - 1].f1c;
        fin[i - 1].f1c = fin[j].f1c;
        fin[j].f1c = t1c;
        const int32_t t20 = fin[i - 1].f20;
        fin[i - 1].f20 = fin[j].f20;
        fin[j].f20 = t20;
      }
    }
  }
  if (outCount != nullptr) *outCount = total + 1;  // 0x1c0d98 epilogue
  return fin;
}

// ─────────────────────────────────────────────────────────────────────────────
// 4th-gen physics ATC trio: getBrakePower (0x1b91b8), controlAtc (0x1baa4c),
// _put_atclimit (0x1d3c54). Byte-exact ports following the set_atc_detail
// seam convention: unbound function seams are no-op / zero-return; unbound
// global seams read as zeroed memory. The native_ports.h forwarders call these
// impls. Shared ATC state: the 0x6d2494 block (atcSigBuf @+0x0, frontChk
// @+0x208, b_Frm @+0x20c, atcEventTop @+0x210) is set_atc_detail::p_atcGrp;
// _RunDir (0x6f0458) is set_atc_detail::p_runDir. The atcSpeed (0x4251c8) and
// gtype (0x4251f0) tables are kAtcSpeedTable / kAtcGuideType above.
// ─────────────────────────────────────────────────────────────────────────────

namespace atc_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using SetEngineWeatherFn = int (*)(int);                // 0x001b973d
using GetSpeedFn = float (*)();                         // controlAtc
using Check1ConConductorFn = int (*)();                 // controlAtc
using DenLevelAtcFn = void (*)(int);                    // controlAtc
using GetGameModeFn = int (*)();                        // controlAtc
using GetStationStatusFn = void* (*)();                 // controlAtc (record ptr)
using TrStGetEndStationFn = int (*)();                  // controlAtc
using GetFrontTrainPosFn = float (*)(int, int, int);    // controlAtc
using InGuideFn = void (*)(int, int);                   // controlAtc
using FlushoffGuideFn = void (*)(int);                  // controlAtc
using SetCommonSpeedLimNextFn = void (*)(int, float);   // controlAtc
using CheckTriggerPassFn = int (*)(int, uint32_t, float); // controlAtc
using GetJudgeDistFn = float (*)();                     // controlAtc
using JudgeAtcOverSpeedFn = void (*)(int);              // controlAtc
using AtcLectPassFn = void (*)(int);                    // controlAtc
using SetAtcLimitFn = void (*)(int);                    // controlAtc
using GetAtcLimitFn = float (*)(uint32_t);              // _put_atclimit
using GetTxmDatHeadFn = void* (*)(void*, int);          // _put_atclimit
using EntrySprite1Fn = int (*)(void*, void*, void*);    // _put_atclimit
using EntryFastBox1Fn = void (*)(void*, void*);         // _put_atclimit

// true while the index-world ATC buffer (event_system.h atcAnnounceFrame: the sign ranking behind the front trains and the announce of the next sign) runs: the announce
// blocks of impl_controlAtc below, which read a raw memory mirror that nothing fills, stand down. Written each frame by atcAnnounceFrame.
inline bool indexWorld = false;

inline SetEngineWeatherFn s_setEngineWeather = nullptr;
inline GetSpeedFn s_getSpeed = nullptr;
inline Check1ConConductorFn s_check1ConConductor = nullptr;
inline DenLevelAtcFn s_denLevelAtc = nullptr;
inline GetGameModeFn s_getGameMode = nullptr;
inline GetStationStatusFn s_getStationStatus = nullptr;
inline TrStGetEndStationFn s_trStGetEndStation = nullptr;
inline GetFrontTrainPosFn s_getFrontTrainPos = nullptr;
inline InGuideFn s_inGuide = nullptr;
inline FlushoffGuideFn s_flushoffGuide = nullptr;
inline SetCommonSpeedLimNextFn s_setCommonSpeedLimNext = nullptr;
inline CheckTriggerPassFn s_checkTriggerPass = nullptr;
inline GetJudgeDistFn s_getJudgeDist = nullptr;
inline JudgeAtcOverSpeedFn s_judgeAtcOverSpeed = nullptr;
inline AtcLectPassFn s_atcLectPass = nullptr;
inline SetAtcLimitFn s_setAtcLimit = nullptr;
inline GetAtcLimitFn s_getAtcLimit = nullptr;
inline GetTxmDatHeadFn s_getTxmDatHead = nullptr;
inline EntrySprite1Fn s_entrySprite1 = nullptr;
inline EntryFastBox1Fn s_entryFastBox1 = nullptr;

inline void bindSetEngineWeather(SetEngineWeatherFn f) { s_setEngineWeather = f; }
inline void bindGetSpeed(GetSpeedFn f) { s_getSpeed = f; }
inline void bindCheck1ConConductor(Check1ConConductorFn f) { s_check1ConConductor = f; }
inline void bindDenLevelAtc(DenLevelAtcFn f) { s_denLevelAtc = f; }
inline void bindGetGameMode(GetGameModeFn f) { s_getGameMode = f; }
inline void bindGetStationStatus(GetStationStatusFn f) { s_getStationStatus = f; }
inline void bindTrStGetEndStation(TrStGetEndStationFn f) { s_trStGetEndStation = f; }
inline void bindGetFrontTrainPos(GetFrontTrainPosFn f) { s_getFrontTrainPos = f; }
inline void bindInGuide(InGuideFn f) { s_inGuide = f; }
inline void bindFlushoffGuide(FlushoffGuideFn f) { s_flushoffGuide = f; }
inline void bindSetCommonSpeedLimNext(SetCommonSpeedLimNextFn f) { s_setCommonSpeedLimNext = f; }
inline void bindCheckTriggerPass(CheckTriggerPassFn f) { s_checkTriggerPass = f; }
inline void bindGetJudgeDist(GetJudgeDistFn f) { s_getJudgeDist = f; }
inline void bindJudgeAtcOverSpeed(JudgeAtcOverSpeedFn f) { s_judgeAtcOverSpeed = f; }
inline void bindAtcLectPass(AtcLectPassFn f) { s_atcLectPass = f; }
inline void bindSetAtcLimit(SetAtcLimitFn f) { s_setAtcLimit = f; }
inline void bindGetAtcLimit(GetAtcLimitFn f) { s_getAtcLimit = f; }
inline void bindGetTxmDatHead(GetTxmDatHeadFn f) { s_getTxmDatHead = f; }
inline void bindEntrySprite1(EntrySprite1Fn f) { s_entrySprite1 = f; }
inline void bindEntryFastBox1(EntryFastBox1Fn f) { s_entryFastBox1 = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline int32_t* p_atcSign = nullptr;             // 0x6d2698
inline int32_t* p_atcHit = nullptr;              // 0x6d2694 (base+0x200)
inline int32_t* p_gameCondition = nullptr;       // 0x6d74cc
inline int32_t* p_gameConditionBk = nullptr;     // 0x6d74d0
inline uint8_t* p_atcFallbackStart = nullptr;    // 0x6d2674
inline uint8_t* p_atcFallbackEnd = nullptr;      // &Direc_
// getBrakePower process globals
inline const BrakePhysicsTables* p_brakeTables = nullptr;  // BrakeJumpTbl
inline const ExtCapaRecord* p_extCapa = nullptr;           // ExtCapa records
inline BrakeEnvironmentState* p_brakeEnv = nullptr;        // runtime + Kassou_time
inline int32_t* p_inTunnel = nullptr;               // 0x6d2450
inline int32_t* p_emergencyBrakeMode = nullptr;     // 0x6d2454
// _put_atclimit navi-icon state
inline int32_t* p_naviBdb34 = nullptr;             // DAT_005bdb34
inline int32_t* p_naviBdb38 = nullptr;             // DAT_005bdb38
inline int32_t* p_naviBdb3c = nullptr;             // DAT_005bdb3c
inline int32_t* p_naviBdb40 = nullptr;             // DAT_005bdb40
inline int32_t* p_frameCounter = nullptr;          // counter
inline void* p_gamespman = nullptr;
inline const uint8_t* p_depthTbl = nullptr;        // 0x429be0 (0x1c-stride)
inline const uint8_t* p_digitPosTbl = nullptr;     // 0x429c44 (0xc-stride)

// ── Read helpers (the 0x6d2494 block is set_atc_detail::p_atcGrp) ────────────
// 64-entry atcSigBuf, 8-byte {u32 ptr, i32 val} at base + idx*8 (reads).
inline uint32_t atcBufPtrRead(const uint8_t* base, int idx) {
    return *reinterpret_cast<const uint32_t*>(base + idx * 8);
}
inline int32_t atcBufValRead(const uint8_t* base, int idx) {
    return *reinterpret_cast<const int32_t*>(base + idx * 8 + 4);
}
// ATC sign index of an event: (int16 at source_rail_trig+4) - 0x4e.
inline int atcSignIndex(uint32_t ev32) {
    const uint8_t* e = set_atc_detail::ev(ev32);
    const uint32_t srt = *reinterpret_cast<const uint32_t*>(e + 0x20);
    return *reinterpret_cast<const int16_t*>(set_atc_detail::ev(srt) + 4) - 0x4e;
}

}  // namespace atc_detail

// 0x1b91b8 getBrakePower(short frontCap, short rearCap, short frontModel,
// short rearModel, short limCr, short brakeLevel, float* speed).
// Brake force: the BrakeJumpTbl helper (BrakeFunc_E) scaled by the axle count
// (ExtCapa[capability].axleCount), the tunnel/weather slip factor (Kassou_time
// via brakeWeatherFactor), and the ATS (4x) / emergency (2x) multiplier — ATS
// (GameCondition bit 2) takes precedence over emergency (the original's
// if/else: ATS -> 4x; else if not emergency -> no mult; else -> 2x). Absolute
// speed is read from *speed and restored on return.
inline float impl_getBrakePower(short frontCap, short rearCap, short frontModel,
                                short rearModel, short limCr, short brakeLevel,
                                float* speed) {
    namespace d = atc_detail;
    if (d::p_brakeTables == nullptr || d::p_extCapa == nullptr ||
        d::p_brakeEnv == nullptr || speed == nullptr) {
        return 0.0f;
    }
    const BrakePhysicsTables& tables = *d::p_brakeTables;
    const int rearCapI = rearCap;
    const float orig = *speed;
    float absSpeed = orig;
    if (absSpeed < 0.0f) absSpeed = -absSpeed;
    *speed = absSpeed;  // 0x1b91c8: store abs before the helper calls

    const BrakeCapaRecord* frontRecord = brakeRecordForModel(tables, frontModel);
    if (frontRecord == nullptr) {
        *speed = orig;
        return 0.0f;
    }
    const float frontAxle = static_cast<float>(d::p_extCapa[frontCap].axleCount);
    brakeFuncE(*frontRecord, limCr, brakeLevel, absSpeed, d::p_brakeEnv->runtime);
    float force = frontAxle * 0.5f * d::p_brakeEnv->runtime.airBrakePressBk;

    if (rearCapI != -1) {
        const BrakeCapaRecord* rearRecord = brakeRecordForModel(tables, rearModel);
        if (rearRecord != nullptr) {
            brakeFuncE(*rearRecord, limCr, brakeLevel, absSpeed,
                       d::p_brakeEnv->runtime);
            const float rearAxle =
                static_cast<float>(d::p_extCapa[rearCapI].axleCount);
            force += rearAxle * 0.5f * d::p_brakeEnv->runtime.airBrakePressBk;
        }
    }

    const int weather = d::s_setEngineWeather ? d::s_setEngineWeather(-1) : 0;
    const bool tunnel = d::p_inTunnel != nullptr && *d::p_inTunnel == 1;
    force *= brakeWeatherFactor(weather, tunnel, d::p_brakeEnv->kassouTime);

    const bool ats =
        d::p_gameCondition != nullptr && ((*d::p_gameCondition << 29) < 0);
    // 0x1b9288-0x1b92b8: ATS (GameCondition bit 2) x4; else EmergencyBrakeMode == 1 (the brake-up item) x2; else plain.
    const bool emergency = d::p_emergencyBrakeMode != nullptr &&
                           (*d::p_emergencyBrakeMode == 1);
    if (ats) {
        force *= 4.0f;
    } else if (emergency) {
        force *= 2.0f;
    }
    *speed = orig;
    return force;
}

// 0x1baa4c controlAtc() — ATC speed-limit enforcement + atcSigBuf lookahead.
// Skips when atcSign == 8 (ATC cleared) or GameCondition & 0x102. DenLevelAtc
// is driven by the speed-vs-limit margin (clamped 0..10). The 3
// getFrontTrainPos-gated scans (and the 0x6d2674 linear-scan fallback when no
// live candidate is found) re-rank the 64-slot atcSigBuf, driving
// inGuide/flushoffGuide/setCommonSpeedLimNext for the atcEventTop match. b_Frm
// is a banked promotion countdown gating checkTriggerPass. Overspeed
// (speed >= limit + 1) latches atcHit + GameConditionBk bit 0x8 (then every
// 300 frames via the caller); recovery (limit >= speed) clears them.
inline void impl_controlAtc() {
    namespace d = atc_detail;
    namespace a = set_atc_detail;
    const int32_t atcSign = d::p_atcSign ? *d::p_atcSign : 0;
    const int32_t gameCond = d::p_gameCondition ? *d::p_gameCondition : 0;
    if (atcSign == 8 || (gameCond & 0x102) != 0) return;

    const float speed = d::s_getSpeed ? d::s_getSpeed() : 0.0f;
    const float limit =
        (atcSign == -1) ? 0.0f : kAtcSpeedTable[atcSign < 0 ? 0 : atcSign];

    const int con = d::s_check1ConConductor ? d::s_check1ConConductor() : 0;
    if (con == 0) {
        int32_t den = 0;
        if (speed != 0.0f) {
            den = static_cast<int32_t>(speed) - static_cast<int32_t>(limit) + 10;
            if (den > 9) den = 10;
            den = den & ~((uint32_t)den >> 31);
        }
        if (d::s_denLevelAtc) d::s_denLevelAtc(den);
    }

    if ((gameCond & 0x200) != 0) return;

    uint8_t* base = a::p_atcGrp;
    const int runDir = a::p_runDir ? *a::p_runDir : 0;
    int32_t* bFrm = base ? reinterpret_cast<int32_t*>(base + 0x20c) : nullptr;
    const uint32_t atcEventTop =
        base ? *reinterpret_cast<const uint32_t*>(base + 0x210) : 0;
    const int bFrmVal = bFrm ? *bFrm : 0;

    // 0x1bae7d block: clamp an event's ATC sign index to the atcSigBuf
    // companion min, then drive inGuide/flushoffGuide/setCommonSpeedLimNext.
    auto applySign = [&](uint32_t ev32) {
        int idx = d::atcSignIndex(ev32);
        int i = 0;
        while (true) {
            const int next = i + 1;
            const uint32_t ptr = base ? d::atcBufPtrRead(base, i) : 0;
            if (ptr == 0) break;
            if (ev32 == ptr) {
                idx = d::atcSignIndex(ev32);
                const int val = base ? d::atcBufValRead(base, i) : 0;
                if (val <= idx) idx = val;
                break;
            }
            i = next;
            if (next == 0x40) break;
        }
        if (idx < 0) idx = 0;
        if (idx > 7) idx = 7;  // gtype[8] / atcSpeed[10] bounds (host hardening)
        if (d::s_inGuide) d::s_inGuide(2, kAtcGuideType[idx]);
        if (atcSign == idx && d::s_flushoffGuide) d::s_flushoffGuide(2);
        if (d::s_setCommonSpeedLimNext)
            d::s_setCommonSpeedLimNext(1, kAtcSpeedTable[idx]);
    };

    const int gameMode = d::s_getGameMode ? d::s_getGameMode() : 0;
    int iVar2 = bFrmVal;
    if (gameMode != 2 && !d::indexWorld) {
        bool bVar11 = false;
        for (int scan = 0; scan != 3; ++scan) {
            const void* st =
                d::s_getStationStatus ? d::s_getStationStatus() : nullptr;
            const int iVar10 =
                runDir * scan + (st != nullptr
                                     ? static_cast<int>(
                                           *reinterpret_cast<const int32_t*>(
                                               static_cast<const uint8_t*>(st) + 0x18))
                                     : 0);
            const void* st2 =
                d::s_getStationStatus ? d::s_getStationStatus() : nullptr;
            const int iVar4 =
                runDir * scan + (st2 != nullptr
                                     ? static_cast<int>(
                                           *reinterpret_cast<const int32_t*>(
                                               static_cast<const uint8_t*>(st2) + 0x1c))
                                     : 0);
            if (iVar4 < 0) break;
            const int endSt =
                d::s_trStGetEndStation ? d::s_trStGetEndStation() : 0;
            if (runDir < 1) {
                if (iVar4 < endSt) break;
            } else {
                if (endSt < iVar4) break;
            }
            const float pos =
                d::s_getFrontTrainPos
                    ? d::s_getFrontTrainPos(iVar10, iVar4, scan)
                    : -1.0f;
            if (pos != -1.0f && base != nullptr) {
                // ── outer scan: find the insertion slot ──
                int iVar5 = -2;  // -2 = skip (first slot empty/passed)
                bool foundEmpty = false;
                for (int s = 0; s != 0x40; ++s) {
                    const uint32_t evPtr = d::atcBufPtrRead(base, s);
                    bool treatEmpty = (evPtr == 0);
                    if (!treatEmpty) {
                        const uint8_t* e = set_atc_detail::ev(evPtr);
                        const int32_t f4 =
                            *reinterpret_cast<const int32_t*>(e + 4);
                        if (f4 == iVar10) {
                            const float f1c =
                                *reinterpret_cast<const float*>(e + 0x1c);
                            if (f1c <= pos) treatEmpty = true;
                        } else if (f4 == iVar4) {
                            treatEmpty = true;
                        }
                    }
                    if (treatEmpty) {
                        iVar5 = (s == 0) ? -2 : s - 1;
                        foundEmpty = true;
                        break;
                    }
                }
                if (!foundEmpty) iVar5 = 0x3f;  // scan ran out -> slot 0x3f
                if (iVar5 >= 0) {
                    // ── inner loop: re-rank slots [iVar5 .. 0] ──
                    int companion = 0;
                    for (int s = iVar5;; --s) {
                        const uint32_t evPtr = d::atcBufPtrRead(base, s);
                        const int32_t oldVal = d::atcBufValRead(base, s);
                        a::atcBufVal(base, s, companion);
                        if (evPtr == atcEventTop && oldVal != companion &&
                            bFrmVal == -1) {
                            applySign(evPtr);
                        }
                        if (companion < 7) ++companion;
                        if (s == 0) break;
                    }
                    bVar11 = true;
                }
            }
        }
        iVar2 = bFrmVal;
        if (!bVar11 && base != nullptr) {
            // ── linear-scan fallback (0x6d2674 -> &Direc_, -8 step). The
            // decompiler typed the pointer as undefined2*, so its element
            // offsets +0xc/+0xe and step -4 are +0x18/+0x1c/-8 in bytes, with
            // a 32-bit val (the ldr/str [r4,#0x18]/[r4,#0x1c]). Disasm
            // shape: body; p-=8; exit-when-p==end (do-while); the body
            // runs at p = start .. end+8, never at p==end. ──
            uint8_t* fs = d::p_atcFallbackStart;
            const uint8_t* fe = d::p_atcFallbackEnd;
            if (fs != nullptr && fe != nullptr) {
                uint8_t* p = fs;
                do {
                    const uint32_t evPtr =
                        *reinterpret_cast<const uint32_t*>(p + 0x18);
                    const int32_t val =
                        *reinterpret_cast<const int32_t*>(p + 0x1c);
                    *reinterpret_cast<uint32_t*>(p + 0x1c) = 7;
                    if (evPtr == atcEventTop && val != 7 && bFrmVal == -1) {
                        int idx = d::atcSignIndex(evPtr);
                        int i = 0;
                        while (true) {
                            const int next = i + 1;
                            const uint32_t ptr = d::atcBufPtrRead(base, i);
                            if (ptr == 0) break;
                            if (evPtr == ptr) {
                                idx = d::atcSignIndex(evPtr);
                                const int v = d::atcBufValRead(base, i);
                                if (v <= idx) idx = v;
                                break;
                            }
                            i = next;
                            if (next == 0x40) break;
                        }
                        if (idx < 0) idx = 0;
                        if (idx > 7) idx = 7;
                        if (d::s_inGuide) d::s_inGuide(2, kAtcGuideType[idx]);
                        if (atcSign == idx && d::s_flushoffGuide)
                            d::s_flushoffGuide(2);
                        if (d::s_setCommonSpeedLimNext)
                            d::s_setCommonSpeedLimNext(1, kAtcSpeedTable[idx]);
                        iVar2 = bFrmVal;
                    }
                    p -= 8;
                } while (p != fe);
            }
        }
    }

    // ── b_Frm countdown / promotion ──
    if (bFrm != nullptr && iVar2 > -1 && !d::indexWorld) {
        if (iVar2 == 0) {
            const float jd = d::s_getJudgeDist ? d::s_getJudgeDist() : 0.0f;
            const int ct = d::s_checkTriggerPass
                               ? d::s_checkTriggerPass(0, atcEventTop, jd)
                               : 0;
            if (ct != 0) {
                applySign(atcEventTop);
                *bFrm = -1;
            }
        } else {
            *bFrm = iVar2 - 1;
        }
    }

    if (d::s_judgeAtcOverSpeed) d::s_judgeAtcOverSpeed(0);
    const int32_t atcHit = d::p_atcHit ? *d::p_atcHit : 0;
    {
        // DGF_LIFE_DBG=1 (diagnostic, default off): trace the controlAtc ATC sign / hit transitions.
        static const bool lifeDbg = std::getenv("DGF_LIFE_DBG") != nullptr;
        static int lastSign = 99, lastHit = -1;
        if (lifeDbg && (atcSign != lastSign || atcHit != lastHit)) {
            std::fprintf(stderr, "[atc] controlAtc sign %d->%d hit %d->%d speed=%.2f limit=%.1f cond=%#x\n", lastSign, atcSign,
                         lastHit, atcHit, speed, limit, (unsigned)gameCond);
            lastSign = atcSign;
            lastHit = atcHit;
        }
    }
    if (atcHit == 0) {
        if (1.0f <= speed - limit) {
            if (d::p_atcHit) *d::p_atcHit = 1;
            if (d::p_gameConditionBk) *d::p_gameConditionBk |= 8;
            if (d::s_judgeAtcOverSpeed) d::s_judgeAtcOverSpeed(1);
            if (atcSign != -1) {
                if (d::s_atcLectPass) d::s_atcLectPass(1);
                return;
            }
        }
    } else if (0.0f <= limit - speed) {
        if (d::p_atcHit) *d::p_atcHit = 0;
        if (d::p_gameConditionBk) *d::p_gameConditionBk &= 0xfffffff7;
        if (atcSign == 0) {
            if (d::s_setAtcLimit) d::s_setAtcLimit(1);
            return;
        }
    }
}

// 0x1d3c54 _put_atclimit(_navisys*, EVENT_TAG*, float, int) — navi-strip icon
// placer for the ATC-imposed speed limit. Reads the navi position fields,
// computes the 1-3 digit readout from getAtcLimit(event), places the digit
// sprites (getTxmDatHead/entrySprite1), and draws the connector line
// (entryFastBox1). The host-observable state is the DAT_005bdb34/38/3c/40
// navi-icon words; the graphics callees are stubs in the host (a null
// entrySprite1 handle skips the sprite-bound adjustments).
inline void impl__put_atclimit(void* navi, void* event, float pos, int depth) {
    namespace d = atc_detail;
    const uint8_t* n = reinterpret_cast<const uint8_t*>(navi);
    if (n == nullptr) return;
    const int naviC = *reinterpret_cast<const int32_t*>(n + 0xc);
    const int32_t naviSub = *reinterpret_cast<const int32_t*>(n + 0x1c);
    const uint8_t* sub = reinterpret_cast<const uint8_t*>(naviSub);
    const int iVar9 =
        sub ? *reinterpret_cast<const int32_t*>(sub + 0x14) : 0;
    const int iVar13 =
        sub ? *reinterpret_cast<const int32_t*>(sub + 0x18) : 0;
    const int iVar10 = iVar9 + 0x30;
    int iVar1 = (naviC != 0)
                    ? (((naviC - static_cast<int>(pos)) * 0x98) / naviC)
                    : 0;
    if (iVar1 < 1) {
        if (iVar1 < 0) iVar1 = iVar1 + 1;
    } else if (iVar1 < 0) {
        iVar1 = iVar1 - 1;
    }
    const int32_t uVar14 =
        static_cast<int32_t>(static_cast<uint32_t>(depth) << 0x18);
    iVar1 = iVar13 + 0xb + iVar1;

    if (d::p_naviBdb40)
        *d::p_naviBdb40 = (*d::p_naviBdb40 & 0xffffff) | uVar14;
    const int32_t counter = d::p_frameCounter ? *d::p_frameCounter : 0;
    const int depthGroupInit = d::p_depthTbl
                                   ? *reinterpret_cast<const int32_t*>(
                                         d::p_depthTbl + (counter / 0x3c) * 0x1c) +
                                       0x41
                                   : 0x41;
    const int depthGroupDigit = d::p_depthTbl
                                    ? *reinterpret_cast<const int32_t*>(
                                          d::p_depthTbl + 4 +
                                          (counter / 0x3c) * 0x1c) +
                                      0x41
                                    : 0x41;
    if (d::p_naviBdb34) *d::p_naviBdb34 = depthGroupInit;
    if (d::p_naviBdb38) *d::p_naviBdb38 = iVar10;
    if (d::p_naviBdb3c) *d::p_naviBdb3c = iVar1;

    // Connector sprite (id 0x13).
    if (d::s_getTxmDatHead && d::s_entrySprite1) {
        void* txm = d::s_getTxmDatHead(d::p_gamespman, 0x13);
        int32_t sp = 0x8000;
        int handle = d::s_entrySprite1(nullptr, txm, &sp);
        uint8_t* h = reinterpret_cast<uint8_t*>(handle);
        if (h != nullptr) {
            const int iVar4 = *reinterpret_cast<int32_t*>(h + 0x1c);
            const int32_t iVar7 =
                *reinterpret_cast<const int16_t*>(
                    reinterpret_cast<const uint8_t*>(
                        *reinterpret_cast<const int32_t*>(h + 0x50)) +
                    4);
            const int half = iVar7 / 2;
            int w = iVar4;
            if (iVar4 <= half + 0x8b) {
                w = half + 0x8c;
                *reinterpret_cast<int32_t*>(h + 0x1c) = w;
                *reinterpret_cast<int32_t*>(h + 0x2c) = w - iVar4;
                const int r = iVar7 - (w - iVar4);
                *reinterpret_cast<int32_t*>(h + 0x24) = (r < 0) ? 0 : r;
            }
            if (0x13b - half < w) {
                const int r = iVar7 - (w + half - 0x13a);
                *reinterpret_cast<int32_t*>(h + 0x24) = (r < 0) ? 0 : r;
            }
        }
    }

    // ATC limit value + digit sprites (1-3 digits, right to left).
    const float atcLimit = d::s_getAtcLimit
                               ? d::s_getAtcLimit(
                                     static_cast<uint32_t>(
                                         reinterpret_cast<uintptr_t>(event)))
                               : 0.0f;
    int value = static_cast<int>(atcLimit);
    int digits;
    uint32_t digitBase;
    if (value < 100) {
        digits = (9 < value) ? 2 : 1;
        digitBase = (9 < value) ? 1u : 0u;
    } else {
        digitBase = 2u;
        digits = 3;
    }
    if (d::p_digitPosTbl != nullptr && d::s_getTxmDatHead != nullptr &&
        d::s_entrySprite1 != nullptr) {
        const int32_t* piVar15 = reinterpret_cast<const int32_t*>(
            d::p_digitPosTbl + digitBase * 0xc);
        if (d::p_naviBdb34) *d::p_naviBdb34 = depthGroupDigit;
        if (d::p_naviBdb40)
            *d::p_naviBdb40 = (*d::p_naviBdb40 & 0xffffff) | uVar14;
        if (d::p_naviBdb3c) *d::p_naviBdb3c = iVar1;
        for (int i = 0; i < digits; ++i) {
            piVar15 = piVar15 + 1;
            if (d::p_naviBdb38) *d::p_naviBdb38 = *piVar15 + iVar10;
            void* txm =
                d::s_getTxmDatHead(d::p_gamespman, value % 10 + 0x15);
            int32_t sp = 0x8000;
            int handle = d::s_entrySprite1(nullptr, txm, &sp);
            uint8_t* h = reinterpret_cast<uint8_t*>(handle);
            if (h != nullptr) {
                const int iVar4 = *reinterpret_cast<int32_t*>(h + 0x1c);
                const int32_t iVar7 =
                    *reinterpret_cast<const int16_t*>(
                        reinterpret_cast<const uint8_t*>(
                            *reinterpret_cast<const int32_t*>(h + 0x50)) +
                        4);
                const int half = iVar7 / 2;
                for (int c = 0; c < 4; ++c) {
                    uint32_t* cw =
                        reinterpret_cast<uint32_t*>(h + 0x30 + c * 8);
                    *cw = (*cw & 0xff000000u) | 0x181818u;
                }
                int w = iVar4;
                const int target = half + 0x8c;
                if (iVar4 <= half + 0x8b) {
                    *reinterpret_cast<int32_t*>(h + 0x1c) = target;
                    const int r = iVar7 - (target - iVar4);
                    *reinterpret_cast<int32_t*>(h + 0x2c) = target - iVar4;
                    *reinterpret_cast<int32_t*>(h + 0x24) = (r < 0) ? 0 : r;
                    w = target;
                }
                const int r2 = iVar7 - (half - 0x13a + w);
                if (0x13b - half < w) {
                    *reinterpret_cast<int32_t*>(h + 0x24) = (r2 < 0) ? 0 : r2;
                }
            }
            value = value / 10;
        }
    }

    // Connector line (drawn only when the icon is near the top).
    if (d::s_entryFastBox1 != nullptr && (iVar1 - 0x8c < 0xaf)) {
        int32_t poly[13] = {0};
        poly[2] = iVar9 + 0x14;         // _8_4_
        poly[1] = depthGroupDigit + 1;  // _4_4_ (DAT_005bdb34 after the digit pass)
        poly[4] = uVar14 | 0x22c4ce;    // _16_4_
        poly[3] = iVar1 - 1;            // _12_4_
        poly[9] = iVar1 + 1;            // _36_4_
        poly[5] = iVar10;               // _20_4_
        poly[6] = poly[3];              // _24_4_
        poly[8] = poly[2];              // _32_4_
        poly[11] = iVar10;              // _44_4_
        poly[12] = poly[9];             // _48_4_
        d::s_entryFastBox1(nullptr, poly);
    }
}
}  // namespace dgf
