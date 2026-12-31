// src/render/oki_mask_order.h - the draw order of the EC1A-masked oki (area scenery) batch.
//
// Evidence (2026-11-10, Osaka 31 left mesh fence, local/research/route_audit_tokaido_osaka_2026-11-05.md section 4.3):
// the fence is a 1-texel checker mask (mask texels 0 / 255, magnified about 1:1 horizontally, 3:1 vertically), so a
// bilinear mask sample is 0.5 .. 1.0 on the surviving pixels, and the world shader writes that value as the blend alpha
// (SRC_ALPHA, ONE_MINUS_SRC_ALPHA, depth write on). The pixel behind a survivor with alpha < 1 is whatever was drawn
// BEFORE the fence. The original draws the EC1A masked batch AFTER every colour-only plane batch:
//   orig_o31g   frame 3349 draws 4..8 (p16, planes D3 D5 D2 D1 D4) then draw 9 (p7, EC1A plane D0, 12975 indices)
//   orig_t44s   frame 3293 draws 7..10 (p16) then draw 11 (p7, EC1A)
//   orig_t48g   frame 4512 draws 4..7 (p16) then draw 8 (p10, EC1A)
//   osaki_bld   frame 2796 draws 4..8 (p16) then draw 9 (p7, EC1A plane D1, 13011 indices)
// (tools/gldt_report.py DIR --frame N --draws). The engine side: static opaque objects are merged by ALScreenImpGLES::DrawBind
// into per-material works, ALScreenImpGLES::FindAddBindWorkIndex 0x3882d4 appends a work to the frame's used-work array
// (this+0x154) when it is first used, and ALScreenImpGLES::DrawBindDraw 0x387e10 drains that array in order (one
// glDrawElements per work slot); the alpha-test (EC1A) materials are the ones ALDraw::UseAlpha 0x3bc560 moves into the
// alpha band (prio - length, ALScreenImp::DrawMain 0x26c564 draws the higher prio value first), so their works are
// appended after the colour-only ones. The port builds one draw per object and plane, in object order, so a fence object
// that precedes a wall object drew over the sky and its depth write then rejected the wall behind its survivors
// (the pixel at 60,330 of Osaka 31: orig draws 5 (wall, z 0.9258) then 9 (fence, z 0.9096); port draws 70 (fence) then 88 (wall)).
//
// The fix keeps the per-object build and moves the masked draws' records behind the rest of the object loop:
// OkiMaskOrder::draw() cuts the records one masked draw wrote out of the stream (DrawPacketWriter::recordMark /
// cutRecords) and OkiMaskOrder::flush() appends them, in submission order, after the loop.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "draw_packet.h"

namespace dgf {

// DGF_OKI_MASK_LAST=0 keeps the object order (A/B), =1 forces the deferral; unset = the default (kOkiMaskLastDefault).
// Default ON after the exact-lane A/B of 2026-11-10 (same build, knob 0 / 1): Osaka 31 998.9 m masked MAE 0.570 -> 0.242 (left_mesh_fence 6.04 -> 0.28),
// Osaki gate frame vs orig_p0.png masked 0.687 -> 0.506 (full frame 1.236 -> 1.140).
constexpr bool kOkiMaskLastDefault = true;

inline bool okiMaskLastEnabled(const char* env) {
    if (env && env[0] == '0') return false;
    if (env && env[0] == '1') return true;
    return kOkiMaskLastDefault;
}

// DGF_OKI_MASK_SORT (default ON, =0 restores the object-list order, A/B): the held masked draws are emitted FAR TO NEAR by their view depth. The original's masked batch (one DrawElements of the EC1A plane)
// is in that order: ALDraw::UseAlpha 0x3bc560 puts the alpha materials into the alpha band, ALScreenImp::DrawMain 0x26c564 sorts the band with ALScreenImp::DrawSort 0x26c26c on the draws' sort position
// (float at item +0x20, ALModelDraw::DoCalcDrawSortPos 0x32c0c0: the node translation plus the mesh's bounding sphere centre (the ALMS header floats +0x0c .. +0x14, added unrotated) through the view
// matrix, z), and DrawBind appends the objects to the merged work in that order. Measured on the Yamanote 01 start (original y01dead ring 3298, draw 9 = 13011 indices): the index order of the batch
// against view depth has Spearman -0.975 and the port's per-object masked draws (object list order) were in the reverse order (60.9 % of the pairs inverted), 2.6 % inverted with the object key.
// Pixels (Osaki frame at the reference's harness phase against orig_p0.png, exact RPi5 lane): whole-frame MAE 0.0429 -> 0.0074, pixels above 8 levels 1212 -> 20 (local/research/start_frame_residual_2026-11-12.md).
inline bool okiMaskSortEnabled(const char* env) { return !(env && env[0] == '0'); }

// The sort position of an object in the original (ALModelDraw::DoCalcDrawSortPos 0x32c0c0, Ghidra and Binary Ninja): the node translation plus the mesh's bounding sphere centre (ALAmsMeshBlockV5Imp::
// GetBoundingSphereCenter 0x331dc0 = the ALMS header floats +0x0c .. +0x14 = the port's amsOff, added UNROTATED), taken through the screen's view matrix; the depth of that point
// (clip w of the world view-projection `m`, column-major; larger = farther). The port's objects have the same two inputs: obj.wx / wy / wz and obj.amsOff.
inline float okiPointDepthKey(float x, float y, float z, const float* m) { return m[3] * x + m[7] * y + m[11] * z + m[15]; }

// The depth (clip w) of the centre of the AABB of a run's vertices (an approximation of the key above for a run without its object's inputs): `buf` holds `stride` floats per vertex starting with
// x y z.
inline float okiRunDepthKey(const std::vector<float>& buf, int stride, const float* m) {
    if (stride < 3 || buf.size() < static_cast<size_t>(stride)) return 0.0f;
    float lo[3] = {buf[0], buf[1], buf[2]}, hi[3] = {buf[0], buf[1], buf[2]};
    for (size_t k = static_cast<size_t>(stride); k + 2 < buf.size(); k += static_cast<size_t>(stride))
        for (int a = 0; a < 3; ++a) {
            lo[a] = buf[k + a] < lo[a] ? buf[k + a] : lo[a];
            hi[a] = buf[k + a] > hi[a] ? buf[k + a] : hi[a];
        }
    return okiPointDepthKey(0.5f * (lo[0] + hi[0]), 0.5f * (lo[1] + hi[1]), 0.5f * (lo[2] + hi[2]), m);
}

class OkiMaskOrder {
public:
    // dispatchOrder: the held draws go out in the order of the original's alpha band: OkiPtrTable slots from the high end down, the records of a slot in OkiTable order (drawAt), production order for equal keys.
    explicit OkiMaskOrder(bool enabled = true, bool sortFarToNear = false, bool dispatchOrder = false) : enabled_(enabled), sort_(sortFarToNear), dispatch_(dispatchOrder) {}

    bool enabled() const { return enabled_; }
    size_t deferredRuns() const { return runs_.size(); }

    // Run `emit` (which appends the draw's records to `w`). A masked draw's records are held back until flush(); `key` is its view depth (larger = farther), used only when sorting.
    template <class Emit>
    void draw(DrawPacketWriter& w, bool masked, float key, Emit&& emit) {
        if (!enabled_ || !masked) {
            emit();
            return;
        }
        const size_t at = w.recordMark();
        emit();
        runs_.push_back({key, w.cutRecords(at), tag_});
        tag_.clear();
    }
    // The dispatch-order variant (OkiDirectOrder, the distance-faded objects' direct draws): the draw of the object at OkiPtrTable slot `slot`, record index `rec` of that slot. Held until flush(), which emits the runs by slot
    // descending, record ascending (stable: production order for equal keys; an unknown slot / record = -1 sorts behind the known ones of the same band in production order).
    template <class Emit>
    void drawAt(DrawPacketWriter& w, int slot, int rec, Emit&& emit) {
        if (!enabled_) {
            emit();
            return;
        }
        const size_t at = w.recordMark();
        emit();
        runs_.push_back({0.0f, w.cutRecords(at), tag_, slot, rec});
        tag_.clear();
    }
    // diagnostics (DGF_OKI_KEYLOG): a text tag for the NEXT held draw, written by flush() with the run's key in emission order
    void setTag(const std::string& t) { tag_ = t; }
    template <class Emit>
    void draw(DrawPacketWriter& w, bool masked, Emit&& emit) {
        draw(w, masked, 0.0f, static_cast<Emit&&>(emit));
    }

    // Append the held masked draws at the end of the stream: in submission order, or far to near (stable) when sorting.
    void flush(DrawPacketWriter& w, std::FILE* log = nullptr, int swap = 0) {
        if (sort_) std::stable_sort(runs_.begin(), runs_.end(), [](const Run& a, const Run& b) { return a.key > b.key; });
        if (dispatch_)
            std::stable_sort(runs_.begin(), runs_.end(), [](const Run& a, const Run& b) {
                if (a.slot != b.slot) return a.slot > b.slot;
                return a.rec < b.rec;
            });
        if (log != nullptr) {
            std::fprintf(log, "F %d runs %zu\n", swap, runs_.size());
            for (size_t i = 0; i < runs_.size(); ++i) std::fprintf(log, "%zu %.9g slot=%d rec=%d %s\n", i, static_cast<double>(runs_[i].key), runs_[i].slot, runs_[i].rec, runs_[i].tag.c_str());
            std::fflush(log);
        }
        std::vector<uint8_t> all;
        for (const Run& r : runs_) all.insert(all.end(), r.bytes.begin(), r.bytes.end());
        if (!all.empty()) w.appendRecords(all);
        runs_.clear();
    }

private:
    struct Run {
        float key;
        std::vector<uint8_t> bytes;
        std::string tag;
        int slot = -1;
        int rec = -1;
    };
    std::string tag_;
    bool enabled_ = true;
    bool sort_ = false;
    bool dispatch_ = false;
    std::vector<Run> runs_;
};

// ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
// The draw order of the merged oki batches (2026-11-13, local/research/scene_leftovers_2026-11-13.md).
//
// Measured on the original's merged world draws (ring frame y01_3298 = the Osaki start: 6 DrawElements = 5 colour planes + the EC1A masked plane; the port's per-object draws are matched to them by the bit pattern
// of their first vertex, 120 objects with a masked mesh, 54 .. 101 per colour plane; tools/lane/oki_order_cmp.py): the original's order is reproduced EXACTLY (0 inverted pairs of 1 431 / 666 / 1 891 / 3 321 /
// 2 775 / 6 670 in the six draws) by
//    1. the class: nodes without a masked mesh first, nodes with one (the alpha band: ALDraw::UseAlpha 0x3bc560 moves a node with an alpha material to prio - length, drawn after the normal band by
//       ALScreenImp::DrawMain 0x26c564 walking the prio list from the highest prio) after them, in EVERY colour plane draw (a clean split, no exception: 28 + 26, 26 + 12, 44 + 27, 76 + 25, 61 + 21 objects);
//    2. inside a class the submission order of rend_map_0 0x20948c: OkiPtrTable slots from the high end DOWN, the records of a slot in OkiTable order (trRilRendOki 0x206ff4 walks the 0x18-byte OKI_TAG records of a
//       slot until the high-bit terminator). The port's list is slot-ascending and then reordered by its stage-flag / variant passes, so the record index (OkiPlacement::rec) is carried along.
// Inverted pairs of the other candidates (colour planes / masked plane): the port's loop order 69 .. 76 % / 96.6 %, view depth far first (the earlier DGF_OKI_MASK_SORT) 25 .. 31 % / 2.5 %, slots descending with
// the port's order inside a slot 0.5 .. 1.0 % (after the class split) / 2.0 %. Two independent runs of the original (2026-11-12 and 2026-11-13) have byte-identical merged draws: the order is deterministic.
// ALScreenImp::DrawSort 0x26c26c is NEVER armed (Set3DAlphaSortInterval 0x26ca80 / Set3DNormalSortInterval 0x26ca94 have no caller and are not in the ALScreenImp vtable at 0x4506f8; the interval bytes at +0x90 .. +0x93
// stay 0 and DrawMain skips the sort), so an equal-prio band is drawn in list order = submission order; ALNodeImp::SetScreen 0x250278 does nothing for a node that is on its screen already. The view depth order
// (DoCalcDrawSortPos 0x32c0c0) was a proxy for slots-descending (the track runs away from the camera), not the mechanism.
// A merged work (DrawBindDraw 0x387e10 drains the used-work array in the order the works were first used, FindAddBindWorkIndex 0x3882d4) holds its items in dispatch order. The port emits one draw per object
// and plane; this class holds them all (records are position independent, as OkiMaskOrder) and emits, per work (plane texture + mask), the draws in the dispatch order above, the works in the order of
// their first use with the masked works last (the original's draw 9 / 11 / 8 after the colour planes in every capture, see the header of OkiMaskOrder).
class OkiBatchOrder {
public:
    // The key that orders the draws of one class inside a work: 'S' = OkiPtrTable slot descending, then the OkiTable record index (the original's order, default), 'D' = view depth far first, 'M' = the masked draws
    // by depth and the colour draws by slot (DGF_OKI_ORDER_KEY=slot|depth|mixed, diagnostics: they reproduce the earlier depth order).
    explicit OkiBatchOrder(bool enabled = true, char key = 'S') : enabled_(enabled), key_(key) {}
    bool enabled() const { return enabled_; }
    size_t held() const { return runs_.size(); }

    // `obj` = the object's index in the render list, `slot` = its OkiPtrTable slot (-1: unknown, the production order decides), `rec` = the record's index in the OkiTable (the order of the records of a slot, -1 = unknown: the production order decides), `masked` = the draw samples the EC1A mask (a masked mesh puts the whole
    // object into the alpha band), `work` = the batch the draw belongs to (the plane texture and the mask plane).
    template <class Emit>
    void draw(DrawPacketWriter& w, int obj, int slot, int rec, bool masked, uint64_t work, float depth, Emit&& emit) {
        if (!enabled_) {
            emit();
            return;
        }
        const size_t at = w.recordMark();
        emit();
        runs_.push_back({obj, slot, rec, masked, work, depth, static_cast<uint32_t>(runs_.size()), w.cutRecords(at), tag_});
        tag_.clear();
    }
    void setTag(const std::string& t) { tag_ = t; }

    // The emission order of the held runs as indices into the order they were held (pure function of the keys: tested without a writer).
    std::vector<size_t> order() const {
        std::vector<char> alpha;   // per object index: has a masked draw
        int maxObj = -1;
        for (const Run& r : runs_) maxObj = std::max(maxObj, r.obj);
        alpha.assign(static_cast<size_t>(maxObj + 1), 0);
        for (const Run& r : runs_) if (r.masked && r.obj >= 0) alpha[static_cast<size_t>(r.obj)] = 1;
        auto cls = [&](const Run& r) { return (r.obj >= 0 && alpha[static_cast<size_t>(r.obj)]) ? 1 : 0; };
        std::vector<size_t> disp(runs_.size());
        for (size_t i = 0; i < disp.size(); ++i) disp[i] = i;
        // the dispatch order: normal band before alpha band, slots descending, production order inside a slot
        std::stable_sort(disp.begin(), disp.end(), [&](size_t a, size_t b) {
            const int ca = cls(runs_[a]), cb = cls(runs_[b]);
            if (ca != cb) return ca < cb;
            if (runs_[a].slot != runs_[b].slot) return runs_[a].slot > runs_[b].slot;
            return runs_[a].rec < runs_[b].rec;
        });
        // the works in the order of their first use in the dispatch order, the masked works after the colour ones
        std::vector<std::pair<uint64_t, bool>> works;   // (work key, masked) in first-use order
        auto workRank = [&](const Run& r) {
            for (size_t k = 0; k < works.size(); ++k)
                if (works[k].first == r.work && works[k].second == r.masked) return static_cast<int>(k);
            works.emplace_back(r.work, r.masked);
            return static_cast<int>(works.size()) - 1;
        };
        std::vector<int> rank(runs_.size());
        for (size_t i : disp) rank[i] = workRank(runs_[i]);
        std::vector<int> bucket(works.size());
        int next = 0;
        for (int pass = 0; pass < 2; ++pass)
            for (size_t k = 0; k < works.size(); ++k)
                if ((works[k].second ? 1 : 0) == pass) bucket[k] = next++;
        // inside a work: the class, then the key (slot descending / depth far first), production order for equal keys
        auto primary = [&](const Run& r) -> double {
            const bool byDepth = key_ == 'D' || (key_ == 'M' && r.masked);
            return byDepth ? static_cast<double>(r.depth) : static_cast<double>(r.slot);
        };
        std::vector<size_t> out(runs_.size());
        for (size_t i = 0; i < out.size(); ++i) out[i] = i;
        std::stable_sort(out.begin(), out.end(), [&](size_t a, size_t b) {
            const int ba = bucket[static_cast<size_t>(rank[a])], bb = bucket[static_cast<size_t>(rank[b])];
            if (ba != bb) return ba < bb;
            const int ca = cls(runs_[a]), cb = cls(runs_[b]);
            if (ca != cb) return ca < cb;
            const bool slotKey = !(key_ == 'D' || (key_ == 'M' && runs_[a].masked));
            if (slotKey) {
                if (runs_[a].slot != runs_[b].slot) return runs_[a].slot > runs_[b].slot;
                return runs_[a].rec < runs_[b].rec;
            }
            return primary(runs_[a]) > primary(runs_[b]);
        });
        return out;
    }

    void flush(DrawPacketWriter& w, std::FILE* log = nullptr, int swap = 0) {
        const std::vector<size_t> ord = order();
        if (log != nullptr) {
            std::fprintf(log, "F %d runs %zu\n", swap, ord.size());
            for (size_t i = 0; i < ord.size(); ++i) {
                const Run& r = runs_[ord[i]];
                std::fprintf(log, "%zu %d slot=%d masked=%d work=%llx %s\n", i, r.obj, r.slot, r.masked ? 1 : 0, static_cast<unsigned long long>(r.work), r.tag.c_str());
            }
            std::fflush(log);
        }
        std::vector<uint8_t> all;
        for (size_t i : ord) all.insert(all.end(), runs_[i].bytes.begin(), runs_[i].bytes.end());
        if (!all.empty()) w.appendRecords(all);
        runs_.clear();
    }

private:
    struct Run {
        int obj;
        int slot;
        int rec;
        bool masked;
        uint64_t work;
        float depth;
        uint32_t seq;
        std::vector<uint8_t> bytes;
        std::string tag;
    };
    std::string tag_;
    bool enabled_ = true;
    char key_ = 'S';
    std::vector<Run> runs_;
};

// DGF_OKI_ORDER_LEGACY=1 keeps the earlier order (the masked draws held and sorted by view depth, DGF_OKI_MASK_SORT; the colour draws in the port's object order); default: the batch order above.
inline bool okiBatchOrderEnabled(const char* legacyEnv) { return !(legacyEnv && legacyEnv[0] == '1'); }
// DGF_OKI_ORDER_KEY=slot|depth|mixed (see OkiBatchOrder).
inline char okiBatchOrderKey(const char* env) {
    if (env && env[0] == 'd') return 'D';
    if (env && env[0] == 'm') return 'M';
    return 'S';
}

}  // namespace dgf
