// sprite_corner_quad_test - the per-vertex colour record of the 2D sprite batch (src/render/sprite_corner_quad.h).
//
// The station-result panel's two grade bars are drawn by the original as one 2D draw each: DALPrimDraw 0x19da24 primType 2 = AddTriangle(V0, V1, V3) with the colours
// {c0, c1, c3} and AddTriangle(V0, V2, V3) with {c0, c2, c3} (original frame gs3_f039 draw 127: 6 vertices (0,285) (295,285) (295,308) | (0,285) (0,308) (295,308), a
// colour per vertex, program `flat`, blend (SRC_ALPHA, ONE_MINUS_SRC_ALPHA), cull / depth off). This test replays the packet stream cornerquad::write makes through the
// real DrawPacketExecutor and checks that one draw with the per-vertex colour program carries exactly those 6 vertices and colours (the 9-float layout of
// writePrimPackets), that the draw is unculled, and that the sprite batch's own program and 5-float vertex layout are back for the next record.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "render/draw_packet.h"
#include "render/sprite_corner_quad.h"

using namespace dgf;

namespace {

int fails = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++fails;
}

struct AttrPtr { int size = 0, stride = 0, off = 0; };
struct DrawSnap {
    uint32_t program = 0, mode = 0, count = 0, tex = 0, vbo = 0;
    bool cull = true, attrOn[3] = {false, false, false};
    AttrPtr ptr[3];
    std::vector<float> data;
    float mvp[16] = {};
    int mvpLoc = -2;
};

struct Sink : public DrawCommandSink {
    uint32_t program = 0, tex = 0, vbo = 0;
    bool cull = true;
    bool attrOn[3] = {false, false, false};
    AttrPtr ptr[3];
    std::vector<float> buf;
    float mvp[16] = {};
    int mvpLoc = -2;
    std::vector<DrawSnap> draws;
    void onUseProgram(uint32_t p) override { program = p; }
    void onEnable(uint32_t cap) override { if (cap == cornerquad::kCullFace) cull = true; }
    void onDisable(uint32_t cap) override { if (cap == cornerquad::kCullFace) cull = false; }
    void onBindTexture(uint32_t, uint32_t t) override { tex = t; }
    void onBindBuffer(uint32_t, uint32_t b) override { vbo = b; }
    void onEnableVertexAttribArray(uint32_t i) override { if (i < 3) attrOn[i] = true; }
    void onDisableVertexAttribArray(uint32_t i) override { if (i < 3) attrOn[i] = false; }
    void onVertexAttribPointer(uint32_t i, int32_t size, uint32_t, int32_t stride, int32_t off) override { if (i < 3) ptr[i] = {size, stride, off}; }
    void onBufferData(uint32_t, size_t size, const void* data, uint32_t) override {
        buf.assign(static_cast<const float*>(data), static_cast<const float*>(data) + size / sizeof(float));
    }
    void onUniformMatrix4fv(int32_t loc, const float* m, int) override { mvpLoc = loc; std::memcpy(mvp, m, sizeof(mvp)); }
    void onDrawArrays(uint32_t mode, int32_t, uint32_t count) override {
        DrawSnap d;
        d.program = program; d.mode = mode; d.count = count; d.tex = tex; d.vbo = vbo; d.cull = cull;
        for (int i = 0; i < 3; ++i) { d.attrOn[i] = attrOn[i]; d.ptr[i] = ptr[i]; }
        d.data = buf;
        std::memcpy(d.mvp, mvp, sizeof(mvp));
        d.mvpLoc = mvpLoc;
        draws.push_back(d);
    }
};

constexpr uint32_t kProgVtx = 11, kProgSprite = 7, kWhite = 5, kVbo = 3;

}  // namespace

int main() {
    // the left grade bar of the panel: (0,285)-(295,308) of the 600 x 420 canvas placed by the batch (scale 720 / 420, x offset (1280 - 600 * scale) / 2); the colours
    // are the record's: white -> green on both rows (c0 = c2 = white, c1 = c3 = green), alpha 0x30 * 2/255 = 0.3765 (original frame gs3_f039, record 36)
    const float scale = 720.0f * 0.00238095247f, offX = (1280.0f - 600.0f * scale) * 0.5f;
    const float x0 = 0.0f * scale + offX, y0 = 285.0f * scale, hw = 295.0f * scale, hh = 23.0f * scale;
    const float white[4] = {1.0f, 1.0f, 1.0f, 0.3764706f}, green[4] = {0.6431373f, 0.8784314f, 0.7450980f, 0.3764706f};
    float c[4][4];
    std::memcpy(c[0], white, sizeof(white)); std::memcpy(c[1], green, sizeof(green));
    std::memcpy(c[2], white, sizeof(white)); std::memcpy(c[3], green, sizeof(green));
    float ortho[16] = {};
    ortho[0] = 2.0f / 1280.0f; ortho[5] = -2.0f / 720.0f; ortho[10] = 1.0f; ortho[15] = 1.0f; ortho[12] = -1.0f; ortho[13] = 1.0f;

    // 1. the vertex order and colours (DALPrimDraw 0x19da24 primType 2)
    {
        float v[6 * cornerquad::kVtxFloats];
        cornerquad::vertices(x0, y0, hw, hh, c, v);
        const float ex[6] = {x0, x0 + hw, x0 + hw, x0, x0, x0 + hw};        // V0 V1 V3 | V0 V2 V3
        const float ey[6] = {y0, y0, y0 + hh, y0, y0 + hh, y0 + hh};
        const int ec[6] = {0, 1, 3, 0, 2, 3};                               // the colour of the vertex: {c0, c1, c3} | {c0, c2, c3}
        bool ok = true;
        for (int i = 0; i < 6; ++i) {
            const float* o = v + i * cornerquad::kVtxFloats;
            ok = ok && o[0] == ex[i] && o[1] == ey[i] && o[2] == 0.0f && o[3] == 0.0f && o[4] == 0.0f;
            for (int b = 0; b < 4; ++b) ok = ok && o[5 + b] == c[ec[i]][b];
        }
        check(ok, "vertices: T1 = (V0,V1,V3) {c0,c1,c3}, T2 = (V0,V2,V3) {c0,c2,c3}, z 0, uv 0, rgba per vertex");
        // the per-vertex colours of the two triangles at the shared diagonal are equal (V0 and V3 carry c0 / c3 in both)
        check(v[5] == v[3 * 9 + 5] && v[8] == v[3 * 9 + 8] && v[2 * 9 + 5] == v[5 * 9 + 5], "vertices: the shared corners V0 and V3 carry the same colour in both triangles");
    }

    // 2. the packet stream: one unculled draw with the per-vertex colour program, the sprite batch's state back afterwards
    {
        DrawPacketWriter w;
        // the batch's prologue state: sprite program, 5-float layout, cull on (the legacy / inherited case: the draw must switch it off by itself)
        w.addUseProgram(kProgSprite);
        w.addEnable(cornerquad::kCullFace);
        w.addBindBuffer(cornerquad::kArrayBuffer, kVbo);
        w.addEnableVertexAttribArray(0);
        w.addVertexAttribPointer(0, 3, cornerquad::kFloat, 20, 0);
        w.addEnableVertexAttribArray(1);
        w.addVertexAttribPointer(1, 2, cornerquad::kFloat, 20, 12);
        cornerquad::Handles h;
        h.programVtx = kProgVtx; h.uMvpVtx = 4; h.programSprite = kProgSprite; h.whiteTex = kWhite; h.vbo = kVbo;
        cornerquad::write(w, h, x0, y0, hw, hh, c, ortho);
        // a following sprite record's draw: it must find the sprite layout
        w.addDrawArrays(cornerquad::kTriangles, 0, 6);
        Sink s;
        DrawPacketExecutor exec;
        exec.execPackets(w, s);
        check(s.draws.size() == 2, "packets: the corner quad is ONE draw (plus the follower)");
        if (s.draws.size() == 2) {
            const DrawSnap& d = s.draws[0];
            check(d.program == kProgVtx, "draw: the per-vertex colour program");
            check(d.mode == cornerquad::kTriangles && d.count == 6, "draw: GL_TRIANGLES, 6 vertices");
            check(!d.cull, "draw: unculled (the two triangles have opposite windings)");
            check(d.tex == kWhite, "draw: the white texel is bound");
            check(d.attrOn[0] && d.attrOn[1] && d.attrOn[2], "draw: aPosition, aTexCoord and aColor arrays are on");
            check(d.ptr[0].size == 3 && d.ptr[0].stride == 36 && d.ptr[0].off == 0 && d.ptr[1].size == 2 && d.ptr[1].stride == 36 && d.ptr[1].off == 12 &&
                      d.ptr[2].size == 4 && d.ptr[2].stride == 36 && d.ptr[2].off == 20,
                  "draw: the 9-float interleaved layout xyz + uv + rgba (writePrimPackets)");
            check(d.mvpLoc == 4 && d.mvp[0] == ortho[0] && d.mvp[5] == ortho[5] && d.mvp[12] == ortho[12] && d.mvp[13] == ortho[13], "draw: the batch's projection");
            float v[6 * cornerquad::kVtxFloats];
            cornerquad::vertices(x0, y0, hw, hh, c, v);
            check(d.data.size() == sizeof(v) / sizeof(float) && std::memcmp(d.data.data(), v, sizeof(v)) == 0, "draw: the uploaded vertices are the six of the quad");
            const DrawSnap& n = s.draws[1];
            check(n.program == kProgSprite, "after: the sprite program is back");
            check(n.attrOn[0] && n.attrOn[1] && !n.attrOn[2], "after: aColor array off again");
            check(n.ptr[0].size == 3 && n.ptr[0].stride == 20 && n.ptr[0].off == 0 && n.ptr[1].size == 2 && n.ptr[1].stride == 20 && n.ptr[1].off == 12,
                  "after: the sprite batch's 5-float layout is back");
            check(n.vbo == kVbo, "after: the batch's buffer is still bound");
        }
    }
    std::printf("%s\n", fails ? "FAILED" : "PASS");
    return fails ? 1 : 0;
}
