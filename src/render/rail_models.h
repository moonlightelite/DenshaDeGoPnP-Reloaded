// rail_models.h - the AUTHORED rail models of the track (rails, sleepers, ballast).
//
// The original draws the track through trRilRendRail (0x205de4) and trRilRendRailSub (0x2063dc).
// Both walk the RailTable (16-byte RAIL_TAG records, one per 1.25 m), coalesce same-type records
// into runs, place ONE authored model per run at the run midpoint and queue it with DALModelAdd
// (0x19b35c) as an 84-byte DALModelCommand {screen, model token, position, scale, quaternion,
// colour}. The model token is _AssembleRailModelTable[RailModelTable[16*type + 4*bit12 + band]]
// (assets/rail_model_tokens.h); DALModelExecCommand (0x19be54) -> DALModelDraw (0x19b958) ->
// ALAssemble::AssembleTry resolves it to the ALOD 0x43000000|token (RLnnXmm.aod) whose mesh is
// the ALMS file 0x44000000|token (RLnnXmm_0.ams) of the line's Model.aar, and the AL engine draws
// that mesh with the node transform  world = pos + R(quat) * (S * v).
//
// The two emitters are the byte-exact ports in graphics/track_render.h (gfx::trackRendRail,
// gfx::subRailRendRail); they append DALModelCommands to the global model command queue. This
// header is the CONSUMER side for the clean-room renderer:
//   * RailModelBank      : the line's RL meshes (decoded once from the Model.aar) + the token table.
//   * RailModelRenderer  : per frame, runs the emitters and expands the queued commands into
//                          instances, then into per-texture-plane triangle batches.
// The GL submission stays in GLRenderer::drawRailModels (gl_renderer.h).
//
// An RL mesh (e.g. RL00A00_0.ams, 18 triangles) is the track cross section for one run: the two
// rail heads (top quads at y = 0), the rail webs, the bed top between the rails (y = -0.15) and the
// two ballast shoulders sloping down to y = -0.35 at x = +-2.6, z = +-0.75 (A) .. +-5.3 (D). Model
// space: x lateral, y up, z along the run. The sleeper pattern is in the bed texture.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "../assets/alar.h"
#include "../assets/ams_oki.h"
#include "../assets/ams_pos_law.h"
#include "../assets/map_data.h"
#include "../assets/rail_model_tokens.h"
#include "../graphics/model_cull.h"
#include "../graphics/oki_bake.h"
#include "../graphics/track_render.h"

namespace dgf {

// Which line's rail token table + Model.aar a map directory uses.
enum class RailLineKind { Yamanote, Chuo, Osaka, Tokaido, Join, Unknown };

inline RailLineKind railLineKindForMapDir(const std::string& dirName) {
    auto starts = [&](const char* p) { return dirName.rfind(p, 0) == 0; };
    if (starts("yamanote")) return RailLineKind::Yamanote;
    if (starts("chuo")) return RailLineKind::Chuo;
    if (starts("osaka")) return RailLineKind::Osaka;
    if (starts("tokaido")) return RailLineKind::Tokaido;
    if (starts("join")) return RailLineKind::Join;
    return RailLineKind::Unknown;
}

// The Model.aar that carries the line's RL meshes. Yamanote A/B ship separate archives that share
// the rail token space (both resolve 0x4417xxxx); the map directory says which one.
inline const char* railModelArchiveName(const std::string& dirName) {
    switch (railLineKindForMapDir(dirName)) {
        case RailLineKind::Yamanote:
            return dirName.rfind("yamanoteb", 0) == 0 ? "YamanoteBModel.aar"
                                                      : "YamanoteAModel.aar";
        case RailLineKind::Chuo: return "ChuoModel.aar";
        case RailLineKind::Osaka: return "OsakaModel.aar";
        case RailLineKind::Tokaido: return "TokaidoModel.aar";
        case RailLineKind::Join: return "JoinModel.aar";
        default: return nullptr;
    }
}

// _AssembleRailModelTable of a line (the original's stage record +0x50).
inline const std::uint32_t* railTokenTable(RailLineKind k, int* count) {
    switch (k) {
        case RailLineKind::Yamanote: *count = kYamanoteRailTokenCount; return kYamanoteRailTokens;
        case RailLineKind::Chuo: *count = kChuoRailTokenCount; return kChuoRailTokens;
        case RailLineKind::Osaka: *count = kOsakaRailTokenCount; return kOsakaRailTokens;
        case RailLineKind::Tokaido: *count = kTokaidoRailTokenCount; return kTokaidoRailTokens;
        case RailLineKind::Join: *count = kJoinRailTokenCount; return kJoinRailTokens;
        default: *count = 0; return nullptr;
    }
}

// One decoded RL mesh: a triangle soup in model space plus the normalized per-vertex UV (the ALMS
// s16 UV / 4096, the exact value the original's shader receives) and, per triangle, the 24-bit
// ALTexture id of the block's material (ALMS texture-id table -> the stage's texture archive entry).
struct RailMesh {
    std::vector<float> xyz;            // 3 floats per vertex, 3 vertices per triangle
    std::vector<float> uv;             // 2 floats per vertex
    std::vector<uint32_t> triTid24;    // per triangle
    // The model's s16 position integers (3 per vertex, the order of `xyz`) and its position law (ConvIndexBlock 0x3924c0: scale = boundsF[3] * 0x38000100,
    // offset = boundsF[0..2]); the world bake of the original's DrawBind (graphics/oki_bake.h) works from them. rawValid = every vertex has its integers.
    std::vector<int16_t> rawPos;
    float posScale = 0.0f;
    float posOff[3] = {0.0f, 0.0f, 0.0f};
    float boundsExtent = 0.0f;   // the ALMS header extent (mesh +0x28): the radius of the model's frustum-test sphere (graphics/model_cull.h)
    bool rawValid = false;
    size_t triangleCount() const { return triTid24.size(); }
    bool valid() const { return !triTid24.empty() && xyz.size() == triTid24.size() * 9 &&
                                uv.size() == triTid24.size() * 6; }
};

class RailModelBank {
public:
    void clear() {
        tokens_.clear();
        meshes_.clear();
        modelMax_ = 0;
        ready_ = false;
    }

    // Decode every distinct RL mesh the line's token table reaches (model ids 0..modelMax-1).
    // `aar` is the whole Model.aar file; `modelMax` = _RailModelMax (the map.dat ModelWork DAT
    // entry count). Returns the number of decoded meshes.
    int load(RailLineKind line, const uint8_t* aar, size_t aarSize, int modelMax) {
        clear();
        int count = 0;
        const std::uint32_t* tab = railTokenTable(line, &count);
        if (tab == nullptr || count <= 0 || aar == nullptr || aarSize == 0) return 0;
        std::vector<ArchiveEntry> entries;
        try {
            entries = loadAlar(aar, aarSize);
        } catch (...) {
            return 0;
        }
        std::unordered_map<uint32_t, size_t> byId;
        byId.reserve(entries.size());
        for (size_t i = 0; i < entries.size(); ++i) byId[entries[i].id] = i;
        tokens_.assign(tab, tab + count);
        modelMax_ = std::min(modelMax, count);
        int decoded = 0;
        for (int id = 0; id < modelMax_; ++id) {
            const uint32_t tok = tokens_[static_cast<size_t>(id)];
            if (meshes_.count(tok) != 0) continue;
            RailMesh mesh;
            auto it = byId.find(0x44000000u | (tok & 0xffffffu));
            if (it != byId.end()) mesh = decodeMesh(aar, aarSize, entries[it->second]);
            if (mesh.valid()) ++decoded;
            meshes_.emplace(tok, std::move(mesh));
        }
        ready_ = decoded > 0;
        return decoded;
    }

    bool ready() const { return ready_; }
    int modelMax() const { return modelMax_; }
    const std::uint32_t* tokenData() const { return tokens_.data(); }
    int tokenCount() const { return static_cast<int>(tokens_.size()); }
    const RailMesh* meshForToken(uint32_t token) const {
        auto it = meshes_.find(token);
        return (it != meshes_.end() && it->second.valid()) ? &it->second : nullptr;
    }

private:
    static RailMesh decodeMesh(const uint8_t* aar, size_t aarSize, const ArchiveEntry& e) {
        RailMesh out;
        std::vector<uint8_t> d;
        try {
            d = extractAlarEntry(aar, aarSize, e);
        } catch (...) {
            return out;
        }
        AmsOkiMesh m = decodeAmsOkiBlock(d.data(), d.size());
        const size_t tris = m.tris.size() / 9;
        if (tris == 0 || m.uv.size() != tris * 6 || m.triTid.size() != tris) return out;
        out.xyz = std::move(m.tris);
        out.uv = std::move(m.uv);
        if (m.rawValid && m.rawPos.size() == out.xyz.size()) {
            out.rawPos = std::move(m.rawPos);
            out.posScale = m.posScale;
            out.boundsExtent = m.boundsExtent;
            for (int a = 0; a < 3; ++a) out.posOff[a] = m.posOff[a];
            out.rawValid = true;
        }
        out.triTid24.resize(tris);
        for (size_t t = 0; t < tris; ++t) out.triTid24[t] = m.triTid[t] & 0xffffffu;
        return out;
    }

    std::vector<uint32_t> tokens_;                  // _AssembleRailModelTable (model id -> token)
    int modelMax_ = 0;                              // _RailModelMax
    std::unordered_map<uint32_t, RailMesh> meshes_; // token -> mesh
    bool ready_ = false;
};

// The camera the emitter's LOD distance is measured from (the original's view matrix of the main
// window: d = |view.z(rail - BaseVector)|).
struct RailView {
    float eye[3] = {0.0f, 0.0f, 0.0f};
    float center[3] = {0.0f, 0.0f, 1.0f};
    int viewType = 0;   // the original's ViewType (<= 2: the cab / default eye)
    // BaseVector (the route position of the frame, trRilSetBaseVector 0x205c54). The emitters subtract it from every record (rail - BaseVector) and the
    // view matrix is built in that base space; (0, 0, 0) = the earlier absolute-world frame.
    float base[3] = {0.0f, 0.0f, 0.0f};
    // The window's view matrix (camera block +0x30, `*(_MapHwinDef + 0x14) + 0x30`) of the original's camera chain, when the frame ran it (wallStripViewMatrix of the cab / two-point
    // chain's camera block: eye, forward and up of WinSetViewXYZ INCLUDING the roll _ViewCant + _addviewcant and _MainViewRot). trRilRendRail / trRilRendRailSub read exactly this
    // matrix (0x205de4: sceVu0ApplyMatrix(&view, *(_MapHwinDef + 0x14) + 0x30, rail - BaseVector)). Without it (hasView == false) the matrix is rebuilt from eye / center with no roll.
    gfx::ALMatrix44 view;
    bool hasView = false;
    // The BaseVector the LOD distance is measured against when it differs from `base` (a lagged emission pass, rail_lag.h): the instance positions stay relative to `base`, so they are
    // the positions the current frame's BaseVector gives and the model cull sees them in the camera's own space.
    float lodBase[3] = {0.0f, 0.0f, 0.0f};
    bool hasLodBase = false;
};

// One queued model instance: world = pos + R * (diag(scale) * v).
struct RailInstance {
    const RailMesh* mesh = nullptr;
    float pos[3] = {0.0f, 0.0f, 0.0f};
    float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};   // row-major 3x3, columns = the model axes
    float scale[3] = {1.0f, 1.0f, 1.0f};
    float color[3] = {1.0f, 1.0f, 1.0f};          // DALModelCommand colour (BaseColor / 128)
    uint32_t token = 0;
    float quat[4] = {0.0f, 0.0f, 0.0f, 1.0f};     // the command's quaternion (x, y, z, w) as ALQuatImp::Assign produced it (the node's SetQuat)
    bool scaled = false;                          // DALModelCommand +0x50: the node gets SetScale(scale) (else scale 1)
    int source = 0;                               // 0 = trRilRendRail (main window), 1 = trRilRendRailSub (sight-run span); DGF_RAIL_DUMP only
    float base[3] = {0.0f, 0.0f, 0.0f};           // the BaseVector `pos` is relative to (the emission's; the bake adds it back); hasBase = set by the emitting pass
    bool hasBase = false;
    bool culled = false;                          // the original's per-model frustum cull (ALModelDrawGLES::Draw 0x392240, graphics/model_cull.h): the node draws nothing
};

// quaternion (x, y, z, w) -> row-major 3x3 rotation (the inverse of ALQuatImp::Assign 0x29704c).
inline void railQuatToMatrix(float qx, float qy, float qz, float qw, float r[9]) {
    const float n = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
    if (n > 0.0f) {
        qx /= n; qy /= n; qz /= n; qw /= n;
    } else {
        qx = qy = qz = 0.0f; qw = 1.0f;
    }
    r[0] = 1.0f - 2.0f * (qy * qy + qz * qz);
    r[1] = 2.0f * (qx * qy - qz * qw);
    r[2] = 2.0f * (qx * qz + qy * qw);
    r[3] = 2.0f * (qx * qy + qz * qw);
    r[4] = 1.0f - 2.0f * (qx * qx + qz * qz);
    r[5] = 2.0f * (qy * qz - qx * qw);
    r[6] = 2.0f * (qx * qz - qy * qw);
    r[7] = 2.0f * (qy * qz + qx * qw);
    r[8] = 1.0f - 2.0f * (qx * qx + qy * qy);
}

// The per-texture-plane triangle batches (GL layout of programTexLit3d_: x y z u v r g b).
struct RailPlaneBatches {
    static constexpr int kPlanes = 6;
    std::array<std::vector<float>, kPlanes> verts;   // 8 floats per vertex
    std::vector<float> unmatched;                    // tris whose texture is not a resident plane
    size_t triangles = 0;
    // The planes in the order their first triangle was emitted (instance order, then mesh triangle order): the order in which the original's DrawBind
    // meets the rail models' materials (ALScreenImpGLES::FindAddBindWorkIndex 0x3882d4 appends a work to the used-work array at its first use; DrawBindDraw 0x387e10
    // drains that array in order). trRilRendRail runs first in rend_map_0, so these works open the frame's list.
    std::vector<int> firstUse;
    // splitSub (an INPUT of buildBatches, kept by clear()): the sub-rail instances (RailInstance::source 1, trRilRendRailSub 0x2063dc, called by trRilRendSight 0x206f3c AFTER every OkiPtrTable slot of rend_map_0 0x20948c) go to
    // subVerts / subFirstUse instead of verts / firstUse. In the original's merged works they are the second rail segment of a work, behind the normal-band oki objects and in front of the alpha band (ring frame y01_3298:
    // rail * 54 + oki + rail * 198 + alpha-class oki in the 4096x4096 work of draw 7; the second segments are 436 / 872 / 40 / 198 / 356 triangles), the main window's rails (trRilRendRail 0x205de4, the FIRST submission) the first.
    bool splitSub = false;
    std::array<std::vector<float>, kPlanes> subVerts;
    std::vector<int> subFirstUse;
    void clear() {
        for (auto& v : verts) v.clear();
        for (auto& v : subVerts) v.clear();
        unmatched.clear();
        firstUse.clear();
        subFirstUse.clear();
        triangles = 0;
    }
};

class RailModelRenderer {
public:
    RailModelBank bank;
    std::vector<RailInstance> instances;
    // The BaseVector of the pass that is emitting (RailView::base): recorded in every instance so passes with different BaseVectors (the lagged emissions of the original's model
    // pipeline, local/research/rail_lod_lag_2026-11-12.md) bake back to the same world positions. Set by setEmitBase before emitMain / emitSub.
    float emitBase[3] = {0.0f, 0.0f, 0.0f};
    bool emitBaseSet = false;
    void setEmitBase(const float b[3]) { emitBase[0] = b[0]; emitBase[1] = b[1]; emitBase[2] = b[2]; emitBaseSet = true; }

    bool ready() const { return bank.ready(); }

    // Start a frame: drop last frame's instances and any stray queued commands.
    void beginFrame() {
        instances.clear();
        emitBaseSet = false;
        gfx::clearModelCommands();
    }

    // trRilRendRail (0x205de4) over `count` RailTable records starting at `recs` (rend_map_0 /
    // rend_map_1 hand it the display window; the selection is the caller's). The queued
    // DALModelCommands are expanded into instances immediately.
    //
    // The original reads up to 31 records PAST the window (the run walk and the endpoint of the last
    // run are not bounded by the count): `available` is the number of valid records from `recs`
    // (>= count); the window is copied with that tail so those reads stay inside the table, and
    // padded with the last record when the table ends first.
    void emitMain(const RailView& view, const RailModelTable& rmt, const RailTableEntry* recs,
                  int count, int available = -1) {
        if (!bank.ready() || recs == nullptr || count <= 0) return;
        if (available < count) available = count;
        const int want = count + 40;
        const int have = std::min(available, want);
        window_.assign(recs, recs + have);
        while (static_cast<int>(window_.size()) < want) window_.push_back(window_.back());
        // (2026-10-22) The full-tier group's endRail orientation read
        // (track_render.h:307) can land one record PAST the window: the
        // run fills at consumed + 31 < walkLimit <= have, the group takes
        // the tier stride (up to 32), and endRail = consumed + 32 <= have
        // — the read at [have] falls past the vector when have == want
        // (the ASAN heap-buffer-overflow the walk's second leg hit). Pad
        // the max tier stride extra records so the over-scan reads the
        // padding; the run walk itself stays bounded by railAvailable.
        for (int i = 0; i < 32; ++i) window_.push_back(window_.back());
        gfx::TrackRenderState st{};
        fillState(st, view, rmt);
        st.rail = reinterpret_cast<const gfx::RAIL_TAG*>(window_.data());
        st.railCount = count;
        // The run walk may read past the window (see TrackRenderState::railAvailable): hand it
        // the real records that follow, never the padding.
        st.railAvailable = have;
        // (2026-10-22) The padded window's full extent: the endRail
        // orientation read may reach into the padding at the window's end.
        st.railReadable = static_cast<int>(window_.size());
        gfx::trackRendRail(st);
        drainQueue(0);
    }

    // trRilRendRailSub (0x2063dc): the caller fills the SubRailRenderState selection fields
    // (rail window, SubRailDispLimit, NoClip); the model plumbing (token table, model table,
    // view matrix, colour) is completed here and the queued commands are expanded.
    void emitSub(const RailView& view, const RailModelTable& rmt, gfx::SubRailRenderState st) {
        if (!bank.ready()) return;
        gfx::TrackRenderState common{};
        fillState(common, view, rmt);
        st.basePos = common.basePos;
        st.lodBase = common.lodBase;
        st.hasLodBase = common.hasLodBase;
        st.viewType = common.viewType;
        st.viewMatrix = common.viewMatrix;
        st.modelTable = common.modelTable;
        st.modelTableMax = common.modelTableMax;
        st.assembleTable = common.assembleTable;
        st.modelMax = common.modelMax;
        for (int i = 0; i < 4; ++i) st.baseColor[i] = common.baseColor[i];
        st.winGroup = common.winGroup;
        gfx::subRailRendRail(st, 0);
        drainQueue(1);
    }

    // The model pool's stale nodes (DALModelDrawStart 0x19b1ac / DALModelExecCommand 0x19be54, local/research/scene_leftovers_2026-11-13.md section 6): `instances[0, n0)` are the passes of the current frame, the
    // instances from n0 on are the emission of the previous one. The n-th use of a token takes node n of that token; a node whose index is >= this frame's use count of the token (but was used last frame) is
    // not touched and not yet destroyed: it is drawn once more with its last matrix. Keeps the instances from n0 on whose per-token use index (in emission order) is >= the number of uses of the token before
    // n0 and drops the others. Returns the number kept.
    size_t keepPoolTails(size_t n0) {
        if (n0 > instances.size()) n0 = instances.size();
        std::unordered_map<uint32_t, size_t> uses;
        for (size_t i = 0; i < n0; ++i) ++uses[instances[i].token];
        std::unordered_map<uint32_t, size_t> idx;
        std::vector<RailInstance> kept(instances.begin(), instances.begin() + static_cast<std::ptrdiff_t>(n0));
        size_t nk = 0;
        for (size_t i = n0; i < instances.size(); ++i) {
            const size_t k = idx[instances[i].token]++;
            if (k >= uses[instances[i].token]) { kept.push_back(instances[i]); ++nk; }
        }
        instances.swap(kept);
        return nk;
    }

    // Drops instances that duplicate an earlier one (same token, quaternion, scale and world position = pos + base, to 0.1 mm): the passes of DGF_RAIL_LAG re-emit most of the same runs,
    // and the standing frame (every pass the same state) emits each run once per pass. The kept instance is the first one. Returns the number dropped.
    size_t dedupeInstances() {
        std::unordered_map<std::string, size_t> seen;
        std::vector<RailInstance> kept;
        kept.reserve(instances.size());
        for (const RailInstance& in : instances) {
            int32_t k[11];
            for (int a = 0; a < 3; ++a) k[a] = static_cast<int32_t>(std::lround((static_cast<double>(in.pos[a]) + (in.hasBase ? static_cast<double>(in.base[a]) : 0.0)) * 1.0e4));
            std::memcpy(&k[3], in.quat, 16);
            std::memcpy(&k[7], in.scale, 12);
            k[10] = static_cast<int32_t>(in.token ^ (in.scaled ? 0x80000000u : 0u));
            std::string key(reinterpret_cast<const char*>(k), sizeof(k));
            if (seen.emplace(std::move(key), kept.size()).second) kept.push_back(in);
        }
        const size_t dropped = instances.size() - kept.size();
        instances.swap(kept);
        return dropped;
    }

    // The original's per-model frustum cull: ALModelDrawGLES::Draw 0x392240 tests the mesh's bounding sphere (centre = the node's translation + the mesh offset, unrotated; radius = the ALMS
    // header extent) with ALCameraImp::CheckVisibilityState 0x329478 and queues nothing for state 2 (graphics/model_cull.h). Only UNSCALED nodes are tested: of the 200 scaled
    // instances of the Tokaido 44 / Osaka 32 / Yamanote 01 starts the original draws every one (17 lie outside the sphere with the radius times max|scale| that the pseudo-C
    // applies), while it omits all 120 unscaled instances that lie outside (tools/lane/rail_cull_state.py; the posture flag test at 0x3923dc .. 0x3923ec is the likely reason).
    // `pos` is BaseVector-relative here (railBakeOn), like the camera's view matrix. Returns the number of instances culled.
    size_t cullInstances(const gfx::ModelCullCamera& cam) {
        size_t n = 0;
        for (RailInstance& in : instances) {
            in.culled = false;
            const RailMesh* m = in.mesh;
            if (m == nullptr || !m->rawValid || !(m->boundsExtent > 0.0f) || in.scaled) continue;
            const float c[3] = {in.pos[0] + m->posOff[0], in.pos[1] + m->posOff[1], in.pos[2] + m->posOff[2]};
            if (gfx::checkVisibilityState(cam, c, m->boundsExtent) == 2) {
                in.culled = true;
                ++n;
            }
        }
        return n;
    }

    // Expand the instances into the per-plane batches. `planeOfTid24` maps a 24-bit ALTexture id
    // to the resident plane index (0..5) or -1. `light` (optional, rgb) is the environment's
    // LightColor: DALModelExecCommand (0x19be54) multiplies the command colour by it (or, for the
    // opaque models of the DMap screen, the batched draw's uColor is the DrawBindColor =
    // LightColor); either way the original's GL uColor.rgb of every rail draw is LightColor
    // (GL trace of the Osaki frame: (0.9453, 0.9141, 0.6484), alpha 1).
    //
    // `base` (BaseVector, optional) selects the world bake of the original's DrawBind (graphics/oki_bake.h; DGF_OKI_AMS=0 or no base = the earlier placement): the instances'
    // `pos` are then base-relative (rail - BaseVector, as trRilRendRail emits them) and every vertex is baked from the mesh's s16 integers through C = (Binv * A) * L,
    // A = the node matrix (railNodeMatrix), exactly as ALVertexListImpShaderIndexGLES::DrawBind 0x38d7f0 merges a model whose draw alpha is 1.0 (the rails' is).
    template <class PlaneOf>
    void buildBatches(RailPlaneBatches& out, PlaneOf planeOfTid24, const float* light = nullptr,
                      const float* base = nullptr) const {
        out.clear();
        const float lr = light ? light[0] : 1.0f;
        const float lg = light ? light[1] : 1.0f;
        const float lb = light ? light[2] : 1.0f;
        for (const RailInstance& in : instances) {
            const RailMesh* m = in.mesh;
            if (m == nullptr || in.culled) continue;
            const bool bake = base != nullptr && m->rawValid && okiAmsEnabled();
            gfx::OkiBake C;
            if (bake) {
                ALQuat q;
                q.x = in.quat[0]; q.y = in.quat[1]; q.z = in.quat[2]; q.w = in.quat[3];
                ALMatrix A;
                gfx::railNodeMatrix(q, in.scaled, in.scale, in.pos, A);
                gfx::okiBakeMatrix(A, in.hasBase ? in.base : base, m->posScale, m->posOff, C);
            }
            const size_t tris = m->triangleCount();
            for (size_t t = 0; t < tris; ++t) {
                const int plane = planeOfTid24(m->triTid24[t]);
                const bool toSub = out.splitSub && in.source == 1;
                std::vector<int>& firstUseList = toSub ? out.subFirstUse : out.firstUse;
                if (plane >= 0 && plane < RailPlaneBatches::kPlanes &&
                    std::find(firstUseList.begin(), firstUseList.end(), plane) == firstUseList.end())
                    firstUseList.push_back(plane);
                std::vector<float>& dst =
                    (plane >= 0 && plane < RailPlaneBatches::kPlanes) ? (toSub ? out.subVerts[plane] : out.verts[plane])
                                                                      : out.unmatched;
                for (int k = 0; k < 3; ++k) {
                    const size_t vi = t * 3 + static_cast<size_t>(k);
                    if (bake) {
                        const int16_t raw[3] = {m->rawPos[vi * 3 + 0], m->rawPos[vi * 3 + 1], m->rawPos[vi * 3 + 2]};
                        float wv[3];
                        gfx::okiBakeVertex(C, raw, wv);
                        dst.push_back(wv[0]);
                        dst.push_back(wv[1]);
                        dst.push_back(wv[2]);
                        dst.push_back(m->uv[vi * 2 + 0]);
                        dst.push_back(m->uv[vi * 2 + 1]);
                        dst.push_back(in.color[0] * lr);
                        dst.push_back(in.color[1] * lg);
                        dst.push_back(in.color[2] * lb);
                        continue;
                    }
                    const float lx = m->xyz[vi * 3 + 0] * in.scale[0];
                    const float ly = m->xyz[vi * 3 + 1] * in.scale[1];
                    const float lz = m->xyz[vi * 3 + 2] * in.scale[2];
                    // (the earlier absolute placement; with a base the instance is base-relative, e.g. a mesh without s16 integers: add it back)
                    const float bx = base ? base[0] : 0.0f, by = base ? base[1] : 0.0f, bz = base ? base[2] : 0.0f;
                    dst.push_back(in.pos[0] + bx + in.rot[0] * lx + in.rot[1] * ly + in.rot[2] * lz);
                    dst.push_back(in.pos[1] + by + in.rot[3] * lx + in.rot[4] * ly + in.rot[5] * lz);
                    dst.push_back(in.pos[2] + bz + in.rot[6] * lx + in.rot[7] * ly + in.rot[8] * lz);
                    dst.push_back(m->uv[vi * 2 + 0]);
                    dst.push_back(m->uv[vi * 2 + 1]);
                    dst.push_back(in.color[0] * lr);
                    dst.push_back(in.color[1] * lg);
                    dst.push_back(in.color[2] * lb);
                }
                ++out.triangles;
            }
        }
    }

    // DGF_RAIL_DUMP (diagnostic, default off): every queued instance with the inputs and the outputs of its world bake, for the bit-exactness lab (tools/lane/geo_bits.py and
    // the regression data tests/rail_bake_data.h). One chunk per instance: {u32 'RAI1', u32 token, u32 flags (bit 0: sub-rail, bit 1: scaled, bit 2: baked, bit 3: culled by the original's model frustum test, graphics/model_cull.h), u32 nvert,
    // f32 quat[4], f32 scale[3], f32 rel[3], f32 BaseVector[3], f32 posScale, f32 posOff[3], s16 raw[3 * nvert], f32 baked[3 * nvert]} (nvert = 3 * the mesh's triangles).
    void dumpInstances(std::FILE* f, const float* base) const {
        if (f == nullptr) return;
        for (const RailInstance& in : instances) {
            const RailMesh* m = in.mesh;
            if (m == nullptr) continue;
            const bool bake = base != nullptr && m->rawValid && okiAmsEnabled();
            const uint32_t nv = static_cast<uint32_t>(m->triangleCount() * 3);
            const uint32_t hdr[4] = {0x31494152u, in.token, static_cast<uint32_t>((in.source & 1) | (in.scaled ? 2 : 0) | (bake ? 4 : 0) | (in.culled ? 8 : 0)), nv};
            std::fwrite(hdr, 4, 4, f);
            std::fwrite(in.quat, 4, 4, f);
            std::fwrite(in.scale, 4, 3, f);
            std::fwrite(in.pos, 4, 3, f);
            const float zero3[3] = {0.0f, 0.0f, 0.0f};
            std::fwrite(in.hasBase ? in.base : (base ? base : zero3), 4, 3, f);
            std::fwrite(&m->posScale, 4, 1, f);
            std::fwrite(m->posOff, 4, 3, f);
            if (m->rawValid) std::fwrite(m->rawPos.data(), 2, m->rawPos.size(), f);
            else {
                const std::vector<int16_t> z(static_cast<size_t>(nv) * 3, 0);
                std::fwrite(z.data(), 2, z.size(), f);
            }
            std::vector<float> baked(static_cast<size_t>(nv) * 3, 0.0f);
            if (bake) {
                ALQuat q;
                q.x = in.quat[0]; q.y = in.quat[1]; q.z = in.quat[2]; q.w = in.quat[3];
                ALMatrix A;
                gfx::railNodeMatrix(q, in.scaled, in.scale, in.pos, A);
                gfx::OkiBake C;
                gfx::okiBakeMatrix(A, in.hasBase ? in.base : base, m->posScale, m->posOff, C);
                for (uint32_t vi = 0; vi < nv; ++vi) {
                    const int16_t raw[3] = {m->rawPos[vi * 3 + 0], m->rawPos[vi * 3 + 1], m->rawPos[vi * 3 + 2]};
                    gfx::okiBakeVertex(C, raw, &baked[static_cast<size_t>(vi) * 3]);
                }
            }
            std::fwrite(baked.data(), 4, baked.size(), f);
        }
    }

private:
    std::vector<RailTableEntry> window_;   // padded copy of the RailTable window (see emitMain)

    // The original's globals the emitters read, mapped onto the clean-room frame. BaseVector is
    // the origin (the renderer works in absolute world coordinates), so the commands' positions
    // are world positions; the view matrix carries the camera so view.z is the depth along the
    // camera forward axis exactly as `*(_MapHwinDef+0x14)+0x30` does.
    void fillState(gfx::TrackRenderState& st, const RailView& view, const RailModelTable& rmt) const {
        st.basePos = ALVector{view.base[0], view.base[1], view.base[2]};
        st.hasLodBase = view.hasLodBase;
        st.lodBase = ALVector{view.lodBase[0], view.lodBase[1], view.lodBase[2]};
        st.viewType = view.viewType;
        const float rot0[3] = {0.0f, 0.0f, 0.0f};
        const float base0[3] = {view.base[0], view.base[1], view.base[2]};
        const float dx = view.center[0] - view.eye[0];
        const float dy = view.center[1] - view.eye[1];
        const float dz = view.center[2] - view.eye[2];
        if (view.hasView)
            st.viewMatrix = view.view;
        else if (dx * dx + dy * dy + dz * dz > 0.0f)
            st.viewMatrix = gfx::viewFinalToMatrix44(view.eye, view.center, rot0, base0);
        else
            st.viewMatrix = unitMatrix44();
        st.modelTable = rmt.entries.data();
        st.modelTableMax = static_cast<int>(rmt.shortCount);
        st.assembleTable = bank.tokenData();
        st.modelMax = bank.modelMax();
        // WinSetDBBaseColorF(128,128,128,128) (RendMap 0x209784): _BaseColor * 1/128 = 1.0.
        for (int i = 0; i < 4; ++i) st.baseColor[i] = 128.0f;
        st.winGroup = 1;   // the screen handle is not interpreted here
    }

    void drainQueue(int source) {
        auto& q = gfx::modelCommandList();
        for (const gfx::DALModelCommand& c : q) {
            const RailMesh* mesh = bank.meshForToken(c.modelDataPtr);
            if (mesh == nullptr) continue;
            RailInstance in;
            in.mesh = mesh;
            in.token = c.modelDataPtr;
            in.pos[0] = c.posX; in.pos[1] = c.posY; in.pos[2] = c.posZ;
            railQuatToMatrix(c.quatX, c.quatY, c.quatZ, c.quatW, in.rot);
            if (c.flag50 != 0) {
                in.scale[0] = c.scaleX; in.scale[1] = c.scaleY; in.scale[2] = c.scaleZ;
            }
            in.color[0] = c.colorR; in.color[1] = c.colorG; in.color[2] = c.colorB;
            in.quat[0] = c.quatX; in.quat[1] = c.quatY; in.quat[2] = c.quatZ; in.quat[3] = c.quatW;
            in.scaled = c.flag50 != 0;
            in.source = source;
            if (emitBaseSet) {
                for (int k = 0; k < 3; ++k) in.base[k] = emitBase[k];
                in.hasBase = true;
            }
            instances.push_back(in);
        }
        q.clear();
    }
};

}  // namespace dgf
