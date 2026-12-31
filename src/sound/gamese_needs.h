// gamese_needs.h - gamese_lowerneeds, the 0x40-byte block of facts the running-noise control (controlGameSe 0x1e0464) reads, and
// gamese_lowerneeds_pre, its previous-frame copy (0x6d6198).
//
// Original: gamese_lowerneeds @0x6d6158 (16 words; getGameSe_lowerNeeds 0x1df48c returns its address), gamese_lowerneeds_pre @0x6d6198
// (the 16 words as they were at the end of the previous controlGameSe). initGameSe 0x1df494 clears the first (memset 0x40); the pre copy
// is not cleared there. Several words are used both as an int and as float bits (+0x20: the branch point's DistStop), so the block is
// kept as raw words with typed accessors, exactly as the original aliases them.
//
//   +0x00 float  Speed (getSpeed 0x1b9d0c, km/h), set by controlGameSe
//   +0x04 float  the passing train's relative speed (ttlBk train +0x10 * 216), set by controlGameSe while a pass train is tracked
//   +0x08 int    rail (ground) type 0..4, set by setGroundSE 0x1bbd88 / setFrontSectionSE 0x1bbe60 (selectors 0x93..0x97)
//   +0x0c int    left side-wind level 0..5, set by the side-wind selectors 0x8f..0x92 / 0xb4 / 0xb5
//   +0x10 int    right side-wind level 0..5, set by 0x8b..0x8e / 0xb4 / 0xb5
//   +0x14 int    the signed distance to the level crossing in metres, set by controlFumikiriEvent 0x1bc0cc, read by controlFumikiriSe
//   +0x18 int    1 when the train's sound profile is 0x13 or 0x14 (startRunSe: picks the metervol_ef table)
//   +0x1c int    branch-point flag (setBranchPoint 0x1bbcec sets 1, startRunSe clears; also read by _addviewcant 0x1dc030)
//   +0x20 float  DistStop at the branch point (setBranchPoint)
//   +0x24 int    rail-tap category 0..5 (setRailTapSE 0x1bbd14: selectors 0x85..0x8a)
//   +0x28 float  the distance run since the reference position (controlGameSe: |RunPos - +0x2c|, sign by _RunDir)
//   +0x2c float  the reference RunPos (setRailTapSE while priming, setBranchPoint)
//   +0x30 int    the train's coupling-sound enable (train_se_data_ptr_18 +0x0c, startRunSe)
//   +0x34 int    the train's sound state word (train_se_data_ptr_18 +0x08, startRunSe)
//   +0x38 int    getEngineBrake(), set by controlGameSe
//   +0x3c int    getEngineNoch(), set by controlGameSe
#pragma once
#include <cstdint>
#include <cstring>

namespace dgf {

namespace ln {   // byte offsets into gamese_lowerneeds
constexpr int kSpeed = 0x00, kPassSpeed = 0x04, kRailType = 0x08, kSideWindL = 0x0c, kSideWindR = 0x10, kFumiDist = 0x14, kEfFlag = 0x18,
              kBranch = 0x1c, kBranchStop = 0x20, kTapCat = 0x24, kDist = 0x28, kRefPos = 0x2c, kCoupling = 0x30, kSoundState = 0x34,
              kBrake = 0x38, kNotch = 0x3c;
}  // namespace ln

struct GameseNeeds {
    int32_t cur[16] = {};   // gamese_lowerneeds @0x6d6158
    int32_t pre[16] = {};   // gamese_lowerneeds_pre @0x6d6198
    int32_t& i(int off) { return cur[off >> 2]; }
    int32_t& preI(int off) { return pre[off >> 2]; }
    float f(int off) const { float v; std::memcpy(&v, &cur[off >> 2], 4); return v; }
    float preF(int off) const { float v; std::memcpy(&v, &pre[off >> 2], 4); return v; }
    void setF(int off, float v) { std::memcpy(&cur[off >> 2], &v, 4); }
    void clearCur() { std::memset(cur, 0, sizeof cur); }                              // initGameSe: memset(gamese_lowerneeds, 0, 0x40)
    void copyToPre() { std::memcpy(pre, cur, sizeof cur); }                           // the end of controlGameSe
};
inline GameseNeeds& gameseNeeds() { static GameseNeeds g; return g; }

}  // namespace dgf
