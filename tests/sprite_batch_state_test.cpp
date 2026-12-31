// sprite_batch_state_test - the packet-stream prologue of a 2D sprite batch (src/render/sprite_batch_state.h).
//
// The original draws every sprite with GL_CULL_FACE disabled (ALMaterialImpGLES::ApplyEtc 0x386620: material cull bits 0 -> glDisable(0xb44); recorded:
// the 2D draw-stream diff's `cull` state field is 0 on every HUD / pause / game-over sprite of the original). The port's 3D scene job leaves the cull test
// ENABLED in the packet stream, so a sprite batch that does not switch it off draws with the inherited state (the pause menu's frame did: tools/lane/
// draw_stream_diff_2d.py pause_a vs the port: state `cull` differed on 106 of 106 matched records). This test replays a scene prologue (cull on) followed
// by the batch prologue through the real DrawPacketExecutor and checks the state at the batch's draw.
#include <cstdint>
#include <cstdio>

#include "render/draw_packet.h"
#include "render/sprite_batch_state.h"

using namespace dgf;

namespace {

struct StateSink : public DrawCommandSink {
    bool cull = false, depth = false, blend = false;
    int draws = 0;
    bool cullAtDraw = false, depthAtDraw = true, blendAtDraw = false;
    uint32_t sfactor = 0, dfactor = 0;
    void onEnable(uint32_t cap) override { set(cap, true); }
    void onDisable(uint32_t cap) override { set(cap, false); }
    void set(uint32_t cap, bool on) {
        if (cap == kGlCullFace) cull = on;
        else if (cap == kGlDepthTest) depth = on;
        else if (cap == kGlBlend) blend = on;
    }
    void onBlendFunc(uint32_t s, uint32_t d) override { sfactor = s; dfactor = d; }
    void onDrawArrays(uint32_t, int32_t, uint32_t) override {
        ++draws;
        cullAtDraw = cull; depthAtDraw = depth; blendAtDraw = blend;
    }
};

StateSink replay(bool cullOff) {
    DrawPacketWriter w;
    // the 3D scene job: depth test and cull ON (the packet stream keeps them for the 2D batch that follows)
    w.addEnable(kGlDepthTest);
    w.addEnable(kGlCullFace);
    w.addDrawArrays(4u, 0, 3u);
    writeSpriteBatchGlState(w, cullOff);
    w.addDrawArrays(4u, 0, 6u);
    StateSink s;
    DrawPacketExecutor exec;
    exec.execPackets(w, s);
    return s;
}

int fails = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++fails;
}

}  // namespace

int main() {
    const StateSink d = replay(true);
    check(d.draws == 2, "both draws replayed");
    check(!d.cullAtDraw, "sprite batch: GL_CULL_FACE is off at the sprite draw (original ApplyEtc 0x386620)");
    check(!d.depthAtDraw, "sprite batch: depth test off");
    check(d.blendAtDraw && d.sfactor == kGlSrcAlpha && d.dfactor == kGlOneMinusSrcAlpha, "sprite batch: blend (SRC_ALPHA, ONE_MINUS_SRC_ALPHA)");
    const StateSink l = replay(false);
    check(l.cullAtDraw, "legacy (DGF_SPRITE_CULL_LEGACY=1): the scene's cull state is inherited");
    std::printf("%s\n", fails ? "FAILED" : "PASS");
    return fails ? 1 : 0;
}
