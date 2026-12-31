// src/assets/ams_pos_law.h - the position law of every ALMS (.ams) mesh the original draws: ALModelDrawGLES::ConvIndexBlock 0x3924c0.
//
//   list->SetPosTransParam(*(float*)(mesh + 0x28) * *(float*)0x3925cc, mesh[+0x1c .. +0x24])      (ALVertexListImp::SetPosTransParam 0x2f6060)
//   world / local position = k * scale + offset  (k = the s16 raw position), scale = boundsF[3] * 0x38000100, offset = boundsF[0..2]
//
// ALMeshLoaderAms::LoadAms 0x333b08 copies the ALMS header floats +0x0c .. +0x18 to mesh +0x1c .. +0x28 (versions above 1). The literal at 0x3925cc is 0x38000100 = 1 / 32767
// (RE_assembler.md section 2 read it as 2^-15, i.e. 1 / 32768: 0.003 % too small, 0.3 mm on a 10 m part).
//
// Evidence (2026-11-11, tools/lane/oki_bits.py, local/research/oki_ams_path_2026-11-11.md): (1) every baked oki vertex of Tokaido 44 / Osaka 32 / Yamanote 01 equals the original's merged
// world vertex bit for bit (31728 / 35352 / 50004 vertices, the unpaired ones are blocks the original draws unbaked); (2) every unbaked draw of the same three captures (267 + 171 +
// 156 draws, identified by the hash of their raw s16 vertex sets: oki models, the trains of Yam15_1 / Osa01, the BG domes, the effect meshes, JoinModel) has the linear scale of its
// uMVPMatrix, M = VP^-1 * uMVP, equal to boundsF[3] * 0x38000100 to 2e-7 and 1.0000305 times boundsF[3] / 32768.
//
// DGF_OKI_AMS=0 (default on) restores the earlier boundsF[3] / 32768 law for oki scenery, the BG domes, the rail models, the trains and the sun flare, and the earlier oki placement.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace dgf {

constexpr uint32_t kAmsPosScaleLitBits = 0x38000100u;   // the float literal at 0x3925cc: 1 / 32767

inline bool okiAmsEnabled() {
    static const bool on = [] {
        const char* e = std::getenv("DGF_OKI_AMS");
        return !(e && e[0] == '0');
    }();
    return on;
}

// The scale of the position law for a model whose ALMS header extent is `b3` (boundsF[3]): b3 * 0x38000100 (one binary32 multiplication, ConvIndexBlock 0x392682).
inline float amsPosScale(float b3) {
    if (!okiAmsEnabled()) return b3 / 32768.0f;
    float lit;
    std::memcpy(&lit, &kAmsPosScaleLitBits, 4);
    return b3 * lit;
}

}  // namespace dgf
