// tests/gfx_sprite_pipeline_test.cpp — the raw-pool pipeline lock:
// initSprPool -> entrySprite (the raw 0x78 fill + the sidecar handles) ->
// sortSprite (the wired stub: the drain -> DALSpriteAdd -> the GC) and the
// record-level byte flow (the color word, the crop, the scale).
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"

#include <cstdio>

static int g_checks = 0;
static int g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL: %s\n", what); }
}

using namespace dgf;
using namespace dgf::gfx::spritedrain;
using dgf::gfx::spritebatch::SpriteCommandList;
using dgf::gfx::spritebatch::SpriteDestroyItemList;
using dgf::gfx::spritebatch::SpriteDestroyIdxList;

int main() {
    static GameState gs;
    nativeGameSession() = &gs;
    auto* s = nativeGameSession();

    // ---- The setup: the pool + a fake TXM head. ----
    initSprPool(4);
    Check(s->spBuff != nullptr, "the pool allocated");
    uint16_t txm[8] = {};
    txm[1] = 64;   // width0  (+0x02)
    txm[2] = 32;   // height0 (+0x04)

    // ---- The entry: a RegSprite with a packed color word. ----
    RegSprite reg{};
    reg.flags = 0;         // entrySprite ORs bit0 -> the crop path
    reg.field04 = 0x200;   // the depth in
    reg.field08 = 300;     // posX (+ the crop[6] mirror)
    reg.field0c = 205;     // posY (+ the crop[7] mirror)
    reg.field10 = 0x3f7fff40;  // the color word A (R=0x3f G=0x7f B=0xff)
    reg.field14 = 0x00000080;  // the color word B (A byte = 0x80 -> clamps)
    reg.cropWidth = 16;
    reg.cropHeight = 8;
    reg.field20 = 0x1000;  // scaleX fixed -> 1.0
    reg.field24 = 0x1000;  // scaleY fixed -> 1.0
    reg.field28 = 0;       // rotation

    void* rec = entrySprite(nullptr, txm, &reg);
    Check(rec != nullptr, "the record allocated");

    // ---- The raw record fields. ----
    Check(recLoad(rec, 0x04) == 1, "active = 1");
    Check(recLoad(rec, 0x08) == 0x200, "depthIn = reg.field04");
    Check(recLoad(rec, 0x18) == 300 && recLoad(rec, 0x1c) == 205,
          "posX/posY = field08/field0c");
    Check(recLoad(rec, 0x20) == 64 && recLoad(rec, 0x24) == 32,
          "width/height from the TXM head");
    Check(recLoad(rec, 0x30) == 0x3f7fff40 && recLoad(rec, 0x34) == 0x80,
          "the corner pairs carry the color words");
    Check(recLoad(rec, 0x54) == 16 && recLoad(rec, 0x58) == 8,
          "cropW/cropH from the reg");
    Check(recLoad(rec, 0x5c) == 0x1000 && recLoad(rec, 0x60) == 0x1000,
          "the scale words");
    Check((recLoad(rec, 0x0c) & 0x30u) == 0x20u, "flags bit5 set (the crop path)");

    // ---- The drain: sortSprite (the wired stub). ----
    dgf::gfx::spritebatch::SpriteCommandList().clear();
    dgf::gfx::spritebatch::SpriteDestroyItemList().clear();
    dgf::gfx::spritebatch::SpriteDestroyIdxList().clear();
    sortSprite();

    auto& list = dgf::gfx::spritebatch::SpriteCommandList();
    Check(list.size() == 1, "one command drained");
    if (list.size() == 1) {
        const auto& c = list[0];
        const float f = 0.007843138f;
        Check(c.posX == 300.0f && c.posY == 205.0f, "the cmd position");
        Check(c.cropW == 16.0f && c.cropH == 8.0f, "the cmd crop");
        Check(c.width == 64 && c.height == 32, "the cmd size");
        Check(c.colorR == 0x40 * f && c.colorG == 1.0f &&
              c.colorB == 0x7f * f && c.colorA == 0x3f * f,
              "the cmd colors (G clamps from 0xff; the LSB-first byte order)");
        Check(c.depth == 0x200 * 0.00390625f, "the cmd depth = 0x200 * 2^-8");
        Check(c.scaleX == 1.0f && c.scaleY == 1.0f, "the cmd scale = One");
        Check(c.rotation == 0, "the cmd rotation");
        // The GC ran: the use map has the entry with the count reset to 0.
        Check(dgf::gfx::spritebatch::SpriteDestroyItemList().empty(),
              "the GC queues nothing (the frame used its node: count 1 of 1)");
    }

    // ---- The production frame pair with the unbound draw-family seams:
    // the safe no-op (the records drain, the commands clear, the nodes
    // stay 0, no crash) — the behavior lock for the pre-renderer state.
    {
        // The fresh record: armed, valid, textured.
        void* rec = entrySprite(nullptr, txm, &reg);
        Check(rec != nullptr, "the production pair: the record created");
        dgf::gfx::spritebatch::SpriteCommandList().clear();
        dgf::gfx::spritebatch::SpriteDestroyItemList().clear();
        dgf::gfx::spritebatch::SpriteDestroyIdxList().clear();
        // The seams: s_comMemUpload bound (the com_mem textures upload),
        // but the DRAW-family seams (s_createSprite/s_setTexture/
        // s_nodeDraw/flushSeams) NULL — the pre-renderer state.
        sortSprite();                       // the drain -> DALSpriteAdd
        dgf::gfx::spritebatch::DALSpriteExecCommand();  // the GC + the flush
        Check(dgf::gfx::spritebatch::SpriteCommandList().empty(),
              "the production pair: the batch cleared");
    }

    // ---- cancelSpriteAll: the active words cleared. ----
    cancelSpriteAll();
    Check(recLoad(rec, 0x04) == 0, "cancelSpriteAll clears the active word");

    // ---- cancelSprite: the +0x04 clear. ----
    void* holder = rec;
    recStore(rec, 0x04, 1);
    cancelSprite(&holder);
    Check(recLoad(rec, 0x04) == 0 && holder == nullptr,
          "cancelSprite clears +0x04 and nulls the holder");

    nativeGameSession() = nullptr;
    std::printf("gfx_sprite_pipeline_test: %d checks, %d failures\n",
                g_checks, g_fails);
    return g_fails != 0;
}
