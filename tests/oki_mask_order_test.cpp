// oki_mask_order_test - the draw order of the EC1A-masked oki batch (src/render/oki_mask_order.h).
//
// Audit finding (route_audit_tokaido_osaka_2026-11-05.md 4.3, Osaka 31 left mesh fence): the original draws the masked (alpha
// test + mask-alpha) plane batch AFTER every colour-only plane batch (orig_o31g f3349 draws 4..8 then 9; orig_t44s f3293 7..10
// then 11; orig_t48g f4512 4..7 then 8; osaki_bld f2796 4..8 then 9). The port builds its oki draws object by object; this test
// drives the REAL ordering code (OkiMaskOrder + DrawPacketWriter::recordMark / cutRecords / appendRecords) the way the oki
// object loop of gl_renderer.h does and replays the stream through the executor.
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "render/draw_packet.h"
#include "render/oki_mask_order.h"

using namespace dgf;

namespace {

// One oki draw as the renderer writes it: bind the plane texture (+ the mask on unit 1 for a masked draw), upload the
// vertices (the first float is the draw's id), draw. The id tells the replay order apart.
void emitDraw(DrawPacketWriter& w, int id, bool masked) {
    w.addBindTexture(0x0DE1u, 100u + static_cast<uint32_t>(id));
    if (masked) {
        w.addActiveTexture(0x84C1u);
        w.addBindTexture(0x0DE1u, 900u);
        w.addActiveTexture(0x84C0u);
    }
    const float verts[8] = {static_cast<float>(id), 0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f};
    w.addBufferData(0x8892u, sizeof verts, verts, 0x88E8u);
    w.addDrawArrays(4u, 0, 1u);
}

struct OrderSink : public DrawCommandSink {
    std::vector<int> drawIds;          // the id of every draw, in replay order
    std::vector<uint32_t> boundTex;    // texture bound at each draw's time (unit 0)
    std::vector<uint32_t> maskTex;     // texture bound on unit 1 at each draw's time
    int lastId = -1;
    uint32_t unit = 0x84C0u;
    uint32_t tex0 = 0, tex1 = 0;
    void onActiveTexture(uint32_t u) override { unit = u; }
    void onBindTexture(uint32_t, uint32_t t) override { (unit == 0x84C1u ? tex1 : tex0) = t; }
    void onBufferData(uint32_t, size_t size, const void* data, uint32_t) override {
        float f = -1.f;
        if (size >= 4) std::memcpy(&f, data, 4);
        lastId = static_cast<int>(f);
    }
    void onDrawArrays(uint32_t, int32_t, uint32_t) override {
        drawIds.push_back(lastId);
        boundTex.push_back(tex0);
        maskTex.push_back(tex1);
    }
};

std::vector<int> replay(const DrawPacketWriter& w, OrderSink* keep = nullptr) {
    OrderSink s;
    DrawPacketExecutor exec;
    exec.execPackets(w, s);
    if (keep) *keep = s;
    return s.drawIds;
}

std::string str(const std::vector<int>& v) {
    std::string s;
    for (int x : v) s += std::to_string(x) + " ";
    return s;
}

void expect(const std::vector<int>& got, const std::vector<int>& want, const char* what) {
    if (got != want) throw std::runtime_error(std::string(what) + ": got [" + str(got) + "] want [" + str(want) + "]");
}

// The object loop of gl_renderer.h: every object is built in order; `masked` objects write the EC1A draw.
struct Obj { int id; bool masked; };

std::vector<int> runLoop(const std::vector<Obj>& objs, bool enabled, OrderSink* keep = nullptr) {
    DrawPacketWriter w;
    OkiMaskOrder order(enabled);
    for (const Obj& o : objs) order.draw(w, o.masked, [&] { emitDraw(w, o.id, o.masked); });
    order.flush(w);
    return replay(w, keep);
}

}  // namespace

int main() {
    try {
        // The fence case: the fence object (masked) comes BEFORE the wall (colour-only) in the object order. With the original's
        // order the wall is drawn first, so the fence's partly transparent survivors blend onto the wall.
        const std::vector<Obj> objs = {{1, true}, {2, false}, {3, true}, {4, false}, {5, false}, {6, true}};
        expect(runLoop(objs, true), {2, 4, 5, 1, 3, 6}, "masked batch after the colour-only objects (submission order kept)");
        expect(runLoop(objs, false), {1, 2, 3, 4, 5, 6}, "knob off = object order");

        // No masked draw at all, and only masked draws: the stream is unchanged / complete.
        expect(runLoop({{1, false}, {2, false}}, true), {1, 2}, "no masked draw");
        expect(runLoop({{1, true}, {2, true}}, true), {1, 2}, "only masked draws");
        expect(runLoop({}, true), {}, "empty loop");

        // The held records are whole draws: the texture state a masked draw set (plane colour on unit 0, mask on unit 1) is the
        // state it replays with, whatever ran in between.
        OrderSink s;
        runLoop(objs, true, &s);
        const std::vector<uint32_t> wantTex = {102, 104, 105, 101, 103, 106};
        const std::vector<uint32_t> wantMask = {0, 0, 0, 900, 900, 900};
        if (s.boundTex != wantTex) throw std::runtime_error("plane texture of a replayed draw");
        if (s.maskTex != wantMask) throw std::runtime_error("mask texture of a replayed draw");

        // A flat-quad run that is still pending when a masked draw starts is written BEFORE it (and not into the cut run).
        {
            DrawPacketWriter w;
            OkiMaskOrder order(true);
            const float quad[12] = {0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1};
            w.addFlatQuad(1u, 2u, 3, 4, 1280, 720, true, quad, 1.f, 1.f, 1.f, 1.f);
            order.draw(w, true, [&] { emitDraw(w, 7, true); });
            emitDraw(w, 8, false);
            order.flush(w);
            OrderSink ks;
            DrawPacketExecutor exec;
            exec.execPackets(w, ks);
            // quad draw (id -1 = no buffer id read: the quad's own upload), then the colour-only 8, then the held 7
            if (ks.drawIds.size() != 3 || ks.drawIds[1] != 8 || ks.drawIds[2] != 7)
                throw std::runtime_error("flat-quad run order: got [" + str(ks.drawIds) + "]");
        }

        // Flushing twice does not repeat the draws; the order object is reusable for the next pass.
        {
            DrawPacketWriter w;
            OkiMaskOrder order(true);
            order.draw(w, true, [&] { emitDraw(w, 1, true); });
            order.draw(w, false, [&] { emitDraw(w, 2, false); });
            order.flush(w);
            order.flush(w);
            expect(replay(w), {2, 1}, "double flush");
            order.draw(w, true, [&] { emitDraw(w, 3, true); });
            order.flush(w);
            expect(replay(w), {2, 1, 3}, "reuse after flush");
        }

        // The default knob state and the env parse.
        if (okiMaskLastEnabled("0")) throw std::runtime_error("env 0 must disable");
        if (!okiMaskLastEnabled("1")) throw std::runtime_error("env 1 must enable");
        if (okiMaskLastEnabled(nullptr) != kOkiMaskLastDefault) throw std::runtime_error("unset = default");

        // DGF_OKI_MASK_SORT: the held masked draws go out FAR TO NEAR (larger view depth first), stable for equal keys; the colour-only draws keep their place before them.
        {
            DrawPacketWriter w;
            OkiMaskOrder order(true, true);
            struct K { int id; bool masked; float key; };
            const K ks[] = {{1, true, 10.f}, {2, false, 0.f}, {3, true, 5.f}, {4, true, 30.f}, {5, true, 10.f}, {6, false, 0.f}};
            for (const K& k : ks) order.draw(w, k.masked, k.key, [&] { emitDraw(w, k.id, k.masked); });
            order.flush(w);
            expect(replay(w), {2, 6, 4, 1, 5, 3}, "far-to-near masked batch (stable for equal depth)");
            // sort off: the keys are ignored, submission order
            DrawPacketWriter w2;
            OkiMaskOrder plain(true, false);
            for (const K& k : ks) plain.draw(w2, k.masked, k.key, [&] { emitDraw(w2, k.id, k.masked); });
            plain.flush(w2);
            expect(replay(w2), {2, 6, 1, 3, 4, 5}, "sort off keeps the submission order");
        }
        // The depth key: the centre of the AABB through the column-major matrix' fourth row (clip w).
        {
            const std::vector<float> buf = {0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f,  2.f, 4.f, 6.f, 0.f, 0.f, 1.f, 1.f, 1.f};
            float m[16] = {};
            m[3] = 1.f; m[7] = 10.f; m[11] = 100.f; m[15] = 1000.f;          // w = x + 10 y + 100 z + 1000
            const float k = okiRunDepthKey(buf, 8, m);
            if (k != 1.f * 1.f + 10.f * 2.f + 100.f * 3.f + 1000.f) throw std::runtime_error("depth key of the AABB centre");
            if (okiPointDepthKey(1.f, 2.f, 3.f, m) != k) throw std::runtime_error("depth key of a point (node translation + bound centre)");
        }
        if (!okiMaskSortEnabled(nullptr) || okiMaskSortEnabled("0") || !okiMaskSortEnabled("1")) throw std::runtime_error("DGF_OKI_MASK_SORT parse (default on, =0 off)");

        // OkiBatchOrder (2026-11-13): the original's merged-work order. Objects A (slot 5), B (slot 7), C (slot 6, one opaque + one masked draw: an alpha-band object), D (slot 7); works X, Y (colour planes) and M
        // (the EC1A plane). Production order: A.X B.X C.X C.M D.Y = 0 1 2 3 4. Dispatch: the normal band first, slots descending, production order in a slot: B(7) D(7) A(5), then the alpha band C. The works in first-use
        // order X Y M with the masked work last; inside a work the dispatch order: X: B A C, Y: D, M: C.
        {
            DrawPacketWriter w;
            OkiBatchOrder bo(true);
            struct D { int obj, slot; bool masked; uint64_t work; int id; };
            const D ds[] = {{0, 5, false, 1, 0}, {1, 7, false, 1, 1}, {2, 6, false, 1, 2}, {2, 6, true, 9, 3}, {3, 7, false, 2, 4}};
            for (const D& d : ds) bo.draw(w, d.obj, d.slot, d.obj, d.masked, d.work, 0.0f, [&] { emitDraw(w, d.id, d.masked); });
            const std::vector<size_t> ord = bo.order();
            const std::vector<size_t> want = {1, 0, 2, 4, 3};
            if (ord != want) throw std::runtime_error("OkiBatchOrder order()");
            bo.flush(w);
            expect(replay(w), {1, 0, 2, 4, 3}, "OkiBatchOrder emission");
            if (bo.held() != 0) throw std::runtime_error("OkiBatchOrder flush clears");
            // disabled: draws go straight into the stream
            DrawPacketWriter w2;
            OkiBatchOrder off(false);
            for (const D& d : ds) off.draw(w2, d.obj, d.slot, d.obj, d.masked, d.work, 0.0f, [&] { emitDraw(w2, d.id, d.masked); });
            off.flush(w2);
            expect(replay(w2), {0, 1, 2, 3, 4}, "OkiBatchOrder disabled keeps the production order");
            // an unknown slot (-1 for every object) keeps the production order inside a class; the masked work is still last
            DrawPacketWriter w3;
            OkiBatchOrder noslot(true);
            for (const D& d : ds) noslot.draw(w3, d.obj, -1, -1, d.masked, d.work, 0.0f, [&] { emitDraw(w3, d.id, d.masked); });
            noslot.flush(w3);
            expect(replay(w3), {0, 1, 2, 4, 3}, "OkiBatchOrder without slots");
            if (!okiBatchOrderEnabled(nullptr) || okiBatchOrderEnabled("1") || !okiBatchOrderEnabled("0")) throw std::runtime_error("DGF_OKI_ORDER_LEGACY parse (default on, =1 off)");
            // the records of one slot go out in OkiTable order, whatever the production order was; slots descending; the alpha class (masked mesh) after the normal one
            DrawPacketWriter w4;
            OkiBatchOrder rec(true);
            struct R { int obj, slot, rec; bool masked; int id; };
            const R rs[] = {{0, 5, 30, false, 0}, {1, 5, 10, false, 1}, {2, 5, 20, false, 2}, {3, 6, 99, false, 3}, {4, 5, 5, true, 4}};
            for (const R& r : rs) rec.draw(w4, r.obj, r.slot, r.rec, r.masked, 7, 0.0f, [&] { emitDraw(w4, r.id, r.masked); });
            rec.flush(w4);
            // normal band: slot 6 (id 3), then slot 5 by record 10, 20, 30 (ids 1, 2, 0); the alpha band last (id 4: one work of its own would come last, here the same work key keeps the class order)
            expect(replay(w4), {3, 1, 2, 0, 4}, "OkiBatchOrder record order inside a slot");
            if (okiBatchOrderKey(nullptr) != 'S' || okiBatchOrderKey("depth") != 'D' || okiBatchOrderKey("mixed") != 'M' || okiBatchOrderKey("slot") != 'S') throw std::runtime_error("DGF_OKI_ORDER_KEY parse");
        }

        // The rail planes inside the works (2026-11-14, scene_leftovers2_2026-11-14.md): trRilRendRail is the first submission of rend_map_0, so every plane work OPENS with its rail triangles and the works come in the
        // order the rails met their planes first. Production order (the renderer holds the rail planes first, obj -1, slot INT_MAX, record = the plane's first-use rank): rail planes P (work 2) then Q (work 1), then
        // the objects A (slot 5, work 1), B (slot 7, work 2), C (slot 6, work 1 + masked work 9), D (slot 7, work 3). Dispatch: rails P Q, then B D (slot 7), C-colour (6), A (5), the alpha band is C. Works in first use:
        // 2 (rail P), 1 (rail Q), 3 (D), 9 masked last. Inside work 2: rail P, B. Inside work 1: rail Q, A, C. Work 3: D. Work 9: C.
        {
            DrawPacketWriter w;
            OkiBatchOrder bo(true);
            struct D { int obj, slot, rec; bool masked; uint64_t work; int id; };
            const D ds[] = {{-1, INT_MAX, 0, false, 2, 0}, {-1, INT_MAX, 1, false, 1, 1}, {0, 5, 0, false, 1, 2}, {1, 7, 0, false, 2, 3}, {2, 6, 0, false, 1, 4}, {2, 6, 0, true, 9, 5}, {3, 7, 1, false, 3, 6}};
            for (const D& d : ds) bo.draw(w, d.obj, d.slot, d.rec, d.masked, d.work, 0.0f, [&] { emitDraw(w, d.id, d.masked); });
            bo.flush(w);
            // work 2: rail P (0), B (3); work 1: rail Q (1), A (2), then C-colour (4: a masked mesh puts the object into the alpha class, after A); work 3: D (6); work 9: C-masked (5)
            expect(replay(w), {0, 3, 1, 2, 4, 6, 5}, "OkiBatchOrder rails open their works");
            // without the held rails (the knob off) the works are those of the objects alone: the first use is B (work 2), A (work 1), D (work 3): the same works here, no rail triangle in them
            DrawPacketWriter w2;
            OkiBatchOrder bo2(true);
            for (const D& d : ds)
                if (d.obj >= 0) bo2.draw(w2, d.obj, d.slot, d.rec, d.masked, d.work, 0.0f, [&] { emitDraw(w2, d.id, d.masked); });
            bo2.flush(w2);
            expect(replay(w2), {3, 6, 2, 4, 5}, "OkiBatchOrder without rails");
        }

        // The sub-rails (trRilRendRailSub, submitted by trRilRendSight after the last oki slot, slot INT_MIN): the second rail segment of a work, behind the normal-band objects and in front of the alpha band
        // (the original's merged draw 7 of ring frame y01_3298: rail * 54, normal oki objects, rail * 198, alpha-class oki objects). Work 2 holds: main rail, object A (slot 5), sub-rail, object C (alpha class: its
        // colour draw in work 2 behind the sub-rail, its masked draw in work 9).
        {
            DrawPacketWriter w;
            OkiBatchOrder bo(true);
            struct D { int obj, slot, rec; bool masked; uint64_t work; int id; };
            const D ds[] = {{-1, INT_MIN, 0, false, 2, 0}, {0, 5, 0, false, 2, 1}, {1, 6, 0, false, 2, 2}, {1, 6, 0, true, 9, 3}, {-1, INT_MAX, 0, false, 2, 4}};
            for (const D& d : ds) bo.draw(w, d.obj, d.slot, d.rec, d.masked, d.work, 0.0f, [&] { emitDraw(w, d.id, d.masked); });
            bo.flush(w);
            expect(replay(w), {4, 1, 0, 2, 3}, "OkiBatchOrder sub-rails behind the normal band, in front of the alpha band");
        }

        // The distance-faded objects' direct draws (OkiMaskOrder dispatch variant, drawAt): the alpha band's nodes go out in the submission order of the original: slots descending, the records of a slot ascending, production
        // order for equal keys; every draw is held until flush(). Production order: A (slot 5 rec 2), B (slot 7 rec 9), C (slot 7 rec 1), D (slot 5 rec 2, after A), E (slot 6 rec 0).
        {
            DrawPacketWriter w;
            OkiMaskOrder dir(true, false, true);
            struct D { int slot, rec, id; };
            const D ds[] = {{5, 2, 0}, {7, 9, 1}, {7, 1, 2}, {5, 2, 3}, {6, 0, 4}};
            for (const D& d : ds) dir.drawAt(w, d.slot, d.rec, [&] { emitDraw(w, d.id, false); });
            dir.flush(w);
            expect(replay(w), {2, 1, 4, 0, 3}, "direct draws in dispatch order");
            // disabled: straight into the stream
            DrawPacketWriter w2;
            OkiMaskOrder off(false, false, true);
            for (const D& d : ds) off.drawAt(w2, d.slot, d.rec, [&] { emitDraw(w2, d.id, false); });
            off.flush(w2);
            expect(replay(w2), {0, 1, 2, 3, 4}, "direct draws, disabled keeps the production order");
            // the default variant keeps the list order
            DrawPacketWriter w3;
            OkiMaskOrder plain(true);
            for (const D& d : ds) plain.draw(w3, true, [&] { emitDraw(w3, d.id, false); });
            plain.flush(w3);
            expect(replay(w3), {0, 1, 2, 3, 4}, "direct draws, list order");
        }

        std::printf("oki_mask_order_test: all checks passed\n");
        return 0;
    } catch (const std::exception& e) {
        std::printf("FAIL: %s\n", e.what());
        return 1;
    }
}
