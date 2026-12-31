#include "gamelogic/game_loop.h"
#include "assets/lect_loader.h"
#include "assets/menu_texture.h"
#include "graphics/com_mem_textures.h"
#include "render/gl_renderer.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

static unsigned char sprites[64][0x78];
static int allocations = 0;
static int failAllocation = -1;
static int drained = 0;
static void* sprite(void*, void* tex, const void* reg) {
    ++allocations;
    if (allocations == failAllocation) return nullptr;
    for (auto& record : sprites) {
        if (dgf::gfx::spritedrain::recLoad(record, 4) == 0) {
            dgf::gfx::spritedrain::recStore(record, 4, 1);
            dgf::gfx::spritedrain::recStore(record, 0x0c, 0x8021);
            dgf::gfx::spritedrain::recStore(record, 0x20, 16);
            dgf::gfx::spritedrain::recStore(record, 0x24, 8);
            dgf::gfx::spritedrain::recStore(record, 0x50, 1);
            const auto* words = static_cast<const uint32_t*>(reg);
            dgf::gfx::spritedrain::recStore(record, 0x08, words[1]);
            dgf::gfx::spritedrain::recStore(record, 0x30, words[4]);
            dgf::gfx::spritedrain::recStore(record, 0x54, words[6]);
            dgf::gfx::spritedrain::recStore(record, 0x58, words[7]);
            dgf::gfx::spritedrain::recStore(record, 0x5c, words[8]);
            dgf::gfx::spritedrain::recStore(record, 0x60, words[9]);
            if (tex) dgf::gfx::spritedrain::recStore(record, 0x50, dgf::spRegisterHandle(tex));
            return record;
        }
    }
    return nullptr;
}
#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); return 1; \
} } while (0)
// the same with the two numbers in the failure line (the armhf lane showed a failure of the rotated projection checks that the plain macro could not explain)
#define CHECK_NEAR(value, expected, tolerance) do { const float v_ = (value), e_ = (expected); if (!(std::abs(v_ - e_) < (tolerance))) { \
    std::fprintf(stderr, "FAIL line %d: %s = %.9g, expected %.9g (tolerance %g)\n", __LINE__, #value, v_, e_, double(tolerance)); return 1; \
} } while (0)

int main(int argc, char** argv) {
    using namespace dgf;
    // Original table 12 @0x61b8b8 and table 13 @0x61b278.
    CHECK(menu::kChuoGlyphs[0][4] == 595);
    CHECK(menu::kOsakaGlyphs[0][4] == 581);
    CHECK(menu::kChuoGlyphs[5][5] == 561);
    CHECK(menu::kOsakaGlyphs[12][6] == 460);
    {
        GameState ticker;
        GameLoop loop(ticker);
        initExplainMsg(75);
        CHECK(ticker.explmsg == 1);
        entryExplainMsg(0);
        CHECK(ticker.explmsg == 2 && ticker.explmsgX == 580 && ticker.explmsgY == 120);
        for (int i = 0; i < 17; ++i) procExplainMsg();
        CHECK(ticker.explmsg == 3);
        CHECK(ticker.explmsgX == 580 && ticker.explmsgY == 120);
        for (int i = 0; i < 120; ++i) procExplainMsg();
        CHECK(ticker.explmsgX == 580 && ticker.explmsgY == 0);
        procExplainMsg();
        CHECK(ticker.explmsgX == 581);
        auto& footer = menuExplainState();
        CHECK(footer.frame.visible && footer.frame.boxAlpha == 96 && footer.frame.textAlpha == 128);
        CHECK(footer.frame.count == 5);
        CHECK(footer.frame.strips[0].glyph == 0x4c && footer.frame.strips[0].x == 10);
        CHECK(footer.frame.strips[4].x == 522 && footer.frame.strips[4].width == 68);
        procExplainMsg();
        CHECK(footer.frame.strips[0].sourceX == 1 && footer.frame.strips[0].width == 127);
        ticker.explmsgX = 7 * 128 + 579;
        procExplainMsg();
        CHECK(ticker.explmsgX == 0 && footer.textAlpha == 0);
        procExplainMsg();
        CHECK(footer.frame.count == 0); // starts outside right edge after wrap
        entryExplainMsg(1);
        CHECK(static_cast<ExplainMsgData*>(ticker.explmsgDataBase)->first == 0x56);
        CHECK(footer.alpha == 128 && footer.textAlpha == 0); // entry retains box fade
        procExplainMsg();
        CHECK(ticker.explmsg == 3);
        CHECK(footer.frame.strips[4].glyph == 0x5a && footer.frame.strips[4].width == 48);
        cancelExplainMsg();
        for (int i = 0; i < 17; ++i) procExplainMsg();
        CHECK(ticker.explmsg == 1);
        freeExplainMsg();
        CHECK(ticker.explmsg == 0);
        procExplainMsg();
        CHECK(!footer.frame.visible);
        nativeGameSession() = nullptr;
    }
    // Replay the real sprite packet producer without a GL context. Increasing
    // native menu Y must move a row down the display, not up it.
    struct ProjectionSink : DrawCommandSink {
        float matrix[16]{};
        std::vector<float> topY;
        std::vector<float> topV;
        std::vector<float> leftX;
        std::vector<float> widthNdc;
        std::vector<float> minU, maxU, maxV;
        bool frontFacing = true;
        void onUniformMatrix4fv(int32_t, const float* m, int) override {
            std::memcpy(matrix, m, sizeof(matrix));
        }
        void onBufferData(uint32_t, size_t size, const void* data, uint32_t) override {
            if (size != 30 * sizeof(float)) return;
            const auto* v = static_cast<const float*>(data);
            float lo = v[3], hi = v[3], bottom = v[4];
            for (int i = 1; i < 6; ++i) {
                lo = std::min(lo, v[i * 5 + 3]);
                hi = std::max(hi, v[i * 5 + 3]);
                bottom = std::max(bottom, v[i * 5 + 4]);
            }
            minU.push_back(lo); maxU.push_back(hi); maxV.push_back(bottom);
            topY.push_back(v[1] * matrix[5] + matrix[13]);
            topV.push_back(v[4]);
            leftX.push_back(v[0] * matrix[0] + matrix[12]);
            widthNdc.push_back((std::max(v[5], v[10]) - v[0]) * matrix[0]);
            const float area = (v[5] - v[0]) * (v[11] - v[1]) -
                               (v[6] - v[1]) * (v[10] - v[0]);
            frontFacing &= area * matrix[0] * matrix[5] > 0;
        }
    } projection;
    GLRenderer packetRenderer;
    packetRenderer.menuSpriteScreen_ = 0;
    packetRenderer.uMvpTex3d_ = 0;
    packetRenderer.spriteBatchNodes_[1].tex = 1;
    std::vector<gfx::spritebatch::SpriteDrawRec> rows(4);
    for (int row = 0; row < 4; ++row) {
        rows[row].node = 1;
        rows[row].cmd.posX = 250 - 60 * row;
        rows[row].cmd.posY = 120 + 66 * row;
        rows[row].cmd.width = 280;
        rows[row].cmd.height = 56;
        rows[row].cmd.scaleX = rows[row].cmd.scaleY = 1;
    }
    DrawPacketWriter packets;
    packetRenderer.writeSpriteBatchPackets(packets, rows);
    DrawPacketExecutor executor;
    executor.execPackets(packets, projection);
    CHECK(projection.topY.size() == 4);
    CHECK(projection.topY[0] > projection.topY[1]);
    CHECK(projection.topV[0] == 0.0f);
    CHECK(projection.frontFacing);
    auto layered = rows;
    layered.resize(2);
    layered[0].cmd.depth = 60.0f / 256;
    layered[1].cmd.depth = 70.0f / 256;
    DrawPacketWriter layeredPackets;
    ProjectionSink layeredProjection;
    packetRenderer.writeSpriteBatchPackets(layeredPackets, layered);
    executor.execPackets(layeredPackets, layeredProjection);
    CHECK(layeredProjection.topY[0] == projection.topY[1]);
    CHECK(layeredProjection.topY[1] == projection.topY[0]);
    // Original DALSpriteExecCommand: scale=H/420, xOffset=(W-600*scale)/2.
    const float scale = 720.0f * 0.00238095247f;
    const float offset = (1280.0f - 600.0f * scale) * .5f;
    CHECK(std::abs(projection.leftX[0] - ((offset + 250 * scale) / 640 - 1)) < 1e-6f);
    CHECK(std::abs(projection.topY[0] - (1 - 120 * scale / 360)) < 1e-6f);
    CHECK(std::abs(projection.widthNdc[0] - 280 * scale / 640) < 1e-6f);
    // A credit digit uses one cell of a sheet, not the whole texture.
    static int sheetKey;
    auto& sheet = gfx::comMemTexRegistry()[&sheetKey];
    sheet.gl = 1; sheet.w = 160; sheet.h = 32;
    auto digit = rows;
    digit.resize(1);
    digit[0].cmd.field08 = 112; digit[0].cmd.field0a = 8;
    digit[0].cmd.width = 16; digit[0].cmd.height = 16;
    DrawPacketWriter digitPackets;
    ProjectionSink digitProjection;
    packetRenderer.writeSpriteBatchPackets(digitPackets, digit);
    executor.execPackets(digitPackets, digitProjection);
    // The sprite UV source-bounds offset is -0.5 texel: ALMain (0x198ccc) sets ALTextureImp::UVOffset =
    // 0xbf000000 (-0.5f) and ALSpriteDrawGLES::Draw (0x389010) adds it to the source bounds before the inverse
    // size. The gdb capture of 300 sprite draws (decompile address 0x38924a, inside 0x389010) shows (x - 0.5) / W.
    // DGF_SPRITE_UV_HALFTEXEL=0 restores the +0.1 texel offset for measurement.
    CHECK(std::abs(digitProjection.minU[0] - 111.5f / 160) < 1e-6f);
    CHECK(std::abs(digitProjection.maxU[0] - 127.5f / 160) < 1e-6f);
    CHECK(std::abs(digitProjection.topV[0] - 7.5f / 32) < 1e-6f);
    CHECK(std::abs(digitProjection.maxV[0] - 23.5f / 32) < 1e-6f);
    CHECK(std::abs(digitProjection.widthNdc[0] - 16 * scale / 640) < 1e-6f);
    gfx::comMemTexRegistry().erase(&sheetKey);
    // The not-yet-traced non-TOP consumers retain their existing mapping.
    packetRenderer.menuSpriteScreen_ = -1;
    DrawPacketWriter legacyPackets;
    ProjectionSink legacyProjection;
    packetRenderer.writeSpriteBatchPackets(legacyPackets, rows);
    executor.execPackets(legacyPackets, legacyProjection);
    CHECK(legacyProjection.topY.size() == 4);
    CHECK(legacyProjection.topY[0] < legacyProjection.topY[1]);
    CHECK(legacyProjection.topV[0] == 1.0f);
    CHECK(legacyProjection.frontFacing);
    // DALSpriteExecCommand forwards +0x18/+0x1c as center adjustments,
    // not replacement dimensions. A centered 280-wide panel stays 280 wide.
    packetRenderer.menuSpriteScreen_ = 0;
    rows.resize(1);
    rows[0].cmd.cropW = 140;
    rows[0].cmd.cropH = 28;
    DrawPacketWriter centeredPackets;
    ProjectionSink centeredProjection;
    packetRenderer.writeSpriteBatchPackets(centeredPackets, rows);
    executor.execPackets(centeredPackets, centeredProjection);
    CHECK(centeredProjection.widthNdc.size() == 1);
    CHECK(std::abs(centeredProjection.widthNdc[0] - 280 * scale / 640) < 1e-6f);
    CHECK(std::abs(centeredProjection.leftX[0] - ((offset + (250 - 140) * scale) / 640 - 1)) < 1e-6f);
    CHECK(std::abs(centeredProjection.topY[0] - (1 - (120 - 28) * scale / 360)) < 1e-6f);
    rows[0].cmd.scaleX = 2;
    rows[0].cmd.scaleY = .5f;
    rows[0].cmd.rotation = 16384; // quarter turn about the supplied center
    DrawPacketWriter rotatedPackets;
    ProjectionSink rotatedProjection;
    packetRenderer.writeSpriteBatchPackets(rotatedPackets, rows);
    executor.execPackets(rotatedPackets, rotatedProjection);
    CHECK_NEAR(rotatedProjection.leftX[0], (offset + (250 + 14) * scale) / 640 - 1, 1e-6f);
    CHECK_NEAR(rotatedProjection.topY[0], 1 - (120 - 280) * scale / 360, 1e-6f);
    CHECK(rotatedProjection.frontFacing);
    rows[0].cmd.rotation = 0;
    // The sticky-rotation rule (DALSpriteExecCommand 0x19d244: SetRot fires
    // only for a non-zero command rotation, the pooled node keeps its last
    // angle — the credit coin's slide-in) means the node still carries the
    // quarter turn after the command's rotation returns to 0. Reset the
    // pooled node so this block tests the plain scaled-center path with a
    // fresh node (fresh clones start at rotation 0).
    packetRenderer.spriteBatchNodes_[1].rot = 0;
    DrawPacketWriter scaledCenterPackets;
    ProjectionSink scaledCenterProjection;
    packetRenderer.writeSpriteBatchPackets(scaledCenterPackets, rows);
    executor.execPackets(scaledCenterPackets, scaledCenterProjection);
    CHECK(std::abs(scaledCenterProjection.widthNdc[0] - 560 * scale / 640) < 1e-6f);
    CHECK(std::abs(scaledCenterProjection.leftX[0] - ((offset + (250 - 280) * scale) / 640 - 1)) < 1e-6f);
    CHECK(std::abs(scaledCenterProjection.topY[0] - (1 - (120 - 14) * scale / 360)) < 1e-6f);
    // Real US-menu format: a 4bpp TXM has two pixels per byte. The lecture
    // decoder used by the old call site decoded only half its height.
    std::vector<uint8_t> txm(16 + 64 + 4, 0);
    txm[0] = txm[1] = 0x14;
    txm[2] = 4;
    txm[4] = 2;
    txm[10] = 8;
    txm[12] = 2;
    txm[20] = 10; txm[21] = 20; txm[22] = 30; txm[23] = 128;
    txm[80] = 0x10; txm[81] = 0x01;
    txm[82] = 0x11; txm[83] = 0x00;
    LectPage menuPage;
    CHECK(decodeMenuTexture(txm.data(), txm.size(), menuPage));
    CHECK(menuPage.width == 4 && menuPage.height == 2 && menuPage.rows == 2);
    CHECK(menuPage.rgba.size() == 8);
    CHECK(menuPage.rgba[0] == 0 && menuPage.rgba[1] == 0xff0a141eu);
    CHECK(menuPage.rgba[2] == 0xff0a141eu && menuPage.rgba[3] == 0);
    CHECK(txm[23] == 128); // decode never mutates the archive
    CHECK(!decodeMenuTexture(txm.data(), txm.size() - 1, menuPage));
    CHECK(menuPage.rows == 2); // failed decode preserves previous result
    std::vector<uint8_t> txm8(16 + 1024 + 4, 0);
    txm8[0] = txm8[1] = 0x13;
    txm8[2] = 4; txm8[4] = 1;
    txm8[10] = txm8[12] = 16;
    for (int index = 0; index < 256; ++index) {
        txm8[16 + index * 4] = static_cast<uint8_t>(index);
        txm8[16 + index * 4 + 3] = 64;
    }
    txm8[1040] = 8; txm8[1041] = 16;
    txm8[1042] = 24; txm8[1043] = 32;
    CHECK(decodeMenuTexture(txm8.data(), txm8.size(), menuPage));
    CHECK(menuPage.rgba[0] == 0x80100000u && menuPage.rgba[1] == 0x80080000u);
    CHECK(menuPage.rgba[2] == 0x80180000u && menuPage.rgba[3] == 0x80200000u);
    if (argc > 1) {
        std::ifstream input(argv[1], std::ios::binary);
        CHECK(input.good());
        const std::vector<uint8_t> packed((std::istreambuf_iterator<char>(input)), {});
        auto unpacked = allzDecompress(packed.data(), packed.size());
        auto archive = parseDat(unpacked.data(), unpacked.size());
        CHECK(archive.entryCount == 706);
        auto pages = decodeMenuTextureArchive(packed.data(), packed.size());
        CHECK(pages.size() == archive.entryCount);
        int decodedCount = 0;
        for (uint32_t index = 0; index < archive.entryCount; ++index) {
            const auto bytes = archive.getEntryData(index);
            auto& page = pages[index];
            // Alias destinations can contain stubs rather than image data.
            if (page.rgba.empty()) continue;
            ++decodedCount;
            const auto head = parseTxmHeader(bytes.data(), bytes.size());
            CHECK(page.width == head.imageWidth && page.rows == head.imageHeight);
            CHECK(page.rgba.size() == size_t(page.width) * page.rows);
        }
        GLRenderer archiveRenderer;
        archiveRenderer.setMenuUsMem(std::move(pages));
        for (uint32_t index = 0; index < archive.entryCount; ++index) {
            if (!archiveRenderer.menuUsMemReady(index)) {
                std::fprintf(stderr, "FAIL: unresolved menu TXM index %u\n", index);
                return 1;
            }
        }
        std::printf("PASS: %d US menu images retain TXM dimensions; all 706 slots resolve after aliases\n", decodedCount);
    }
    if (argc > 2) {
        std::ifstream input(argv[2], std::ios::binary);
        CHECK(input.good());
        const std::vector<uint8_t> packed((std::istreambuf_iterator<char>(input)), {});
        auto pages = decodeMenuTextureArchive(packed.data(), packed.size());
        auto body = allzDecompress(packed.data(), packed.size());
        auto archive = parseDat(body.data(), body.size());
        CHECK(pages.size() == archive.entryCount);
        int decodedCount = 0;
        for (size_t index = 0; index < pages.size(); ++index) {
            if (pages[index].rgba.empty()) continue;
            const auto bytes = archive.getEntryData(index);
            const auto head = parseTxmHeader(bytes.data(), bytes.size());
            CHECK(pages[index].width == head.imageWidth && pages[index].rows == head.imageHeight);
            CHECK(pages[index].rgba.size() == size_t(head.imageWidth) * head.imageHeight);
            ++decodedCount;
        }
        CHECK(decodedCount > 0);
        for (unsigned index : {0x3au, 0x47u, 0x25u, 0x26u, 0x27u, 0x28u, 0x29u}) {
            CHECK(index < pages.size());
            const auto bytes = archive.getEntryData(index);
            const auto head = parseTxmHeader(bytes.data(), bytes.size());
            const auto& page = pages[index];
            std::printf("FJ title glyph %u: decoded %dx%d, declared %dx%d\n",
                        index, page.width, page.rows, head.imageWidth, head.imageHeight);
            CHECK(page.width == head.imageWidth && page.rows == head.imageHeight);
            CHECK(page.rgba.size() == size_t(page.width) * page.rows);
        }
        std::printf("PASS: %d FJ images retain TXM dimensions; all seven initial title glyphs decode\n", decodedCount);
    }
    unsetenv("DGF_MENU_SPRITE_PATH"); // ordinary launches must use repaired TOP
    GameState state{};
    nativeGameSession() = &state;
    initSprAttach(8, 8);
    initSprMove(8);
    auto* other = static_cast<gfx::SprAttachGroup*>(entrySprAttachID(-1, 17, 29, 1));
    int x = 3, y = 4;
    auto* otherMove = static_cast<SprMoveEntry*>(entrySprMoveSlowdown(&x, &y, 10, 20, .5f));
    CHECK(other && otherMove);
    GLRenderer renderer;
    renderer.bindMenuSpritePath();
    entry_detail::s_entrySprite = sprite;
    for (int visit = 0; visit < 20; ++visit) {
        state.menuFlow.screen = GameScreen::TopMenu;
        state.menuFlow.topCursor = 0;
        const int before = allocations;
        CHECK(renderer.maybeBuildMenuSprites(state));
        // The live menu frame runs the menu-task chain after the build
        // (main.cpp: maybeBuildMenuSprites -> advanceTopMenuTitle ->
        // procSprMove); advanceListOpen is its open-state member and the
        // one this walk's pins read. The first call after the build only
        // consumes the build tick's listOpenBuiltNow_ latch.
        renderer.advanceListOpen();
        CHECK(allocations == before + 22);
        void* firstAttach = menuAttachShadow(0).attach;
        void* firstMove = menuAttachShadow(0).move;
        CHECK(firstAttach && firstMove);
        auto* selected = static_cast<gfx::SprAttachSub*>(
            static_cast<gfx::SprAttachGroup*>(firstAttach)->sub_ptr);
        auto* unselected = static_cast<gfx::SprAttachSub*>(
            static_cast<gfx::SprAttachGroup*>(menuAttachShadow(0x94).attach)->sub_ptr);
        if (visit == 0) {
            // The TOP takes the open state of _putmenuopen0 (0x21ed78,
            // DGF_LIST_OPEN_MASK bit 0, the 01ea7ad4 default): the build
            // tick's first Command_Color_0 call (0x21b6bc) writes the 5 %
            // fade step (field_28 == 1, 0x14 - field_28 = 0x13), NOT the
            // settled colours — measured against the original's tt_n /
            // oLine_n captures (01ea7ad4: mean frame MAE 1.05 with the open
            // state, 5.74/10.3 without). The settled words return at
            // field_28 == 0x14 (the fade's 100 % step) below.
            CHECK(gfx::spritedrain::recLoad(selected[0].obj, 0x30) == 0x80050504u);
            CHECK(gfx::spritedrain::recLoad(selected[1].obj, 0x38) == 0x202a2e1eu);
            CHECK(gfx::spritedrain::recLoad(unselected[0].obj, 0x30) == 0x80030302u);
            CHECK(gfx::spritedrain::recLoad(unselected[1].obj, 0x38) == 0x202a2e1eu);
            // Drive the fade out (one step per call after the build tick's
            // latch; the 0x15th step ends the open state) and pin the settled
            // words: the fade's last colour step (field_28 == 0x14) IS the
            // static ready-state law, 100 % / 55 %.
            while (dgf::listopen::st().active) renderer.advanceListOpen();
            CHECK(gfx::spritedrain::recLoad(selected[0].obj, 0x30) == 0x8070715cu);
            CHECK(gfx::spritedrain::recLoad(selected[1].obj, 0x38) == 0x402a2e1eu);
            CHECK(gfx::spritedrain::recLoad(unselected[0].obj, 0x30) == 0x803d3e32u);
            CHECK(gfx::spritedrain::recLoad(unselected[1].obj, 0x38) == 0x232a2e1eu);
        }
        for (int frame = 0; frame < 500; ++frame) {
            state.menuFlow.topCursor = frame % 4;
            CHECK(renderer.maybeBuildMenuSprites(state));
            renderer.advanceListOpen();
            CHECK(allocations == before + 22);
            CHECK(menuAttachShadow(0).attach == firstAttach);
            CHECK(menuAttachShadow(0).move == firstMove);
            gfx::procSprMove();
            // The open state owns the row colours while it runs (the fade's
            // tick law is list_open_test's); the ready state's static law is
            // the settled 100 % / 55 % pair. The walk's cursor cycling can
            // re-enter the open state (a rebuild), so pin the settled law
            // only when the open state is not active.
            if (!dgf::listopen::st().active)
                CHECK(gfx::spritedrain::recLoad(selected[0].obj, 0x30) ==
                      (frame % 4 == 0 ? 0x8070715cu : 0x803d3e32u));
            gfx::spritedrain::DrainSeams seams;
            seams.add = [](const gfx::spritedrain::SpriteCommand&) { ++drained; };
            drained = 0;
            gfx::spritedrain::sortSpriteImpl(sprites, sprites + 64, seams);
            CHECK(drained == 22);
        }
        // Settle the final selection and verify the real attachment update
        // places both retained arrow records beside that row.
        for (int frame = 0; frame < 60; ++frame) {
            CHECK(renderer.maybeBuildMenuSprites(state));
            gfx::procSprMove();
            gfx::procSprAttach();
        }
        for (int arrow = 0; arrow < 2; ++arrow) {
            auto* group = static_cast<gfx::SprAttachGroup*>(menuAttachShadow((4 + arrow) * 0x94).attach);
            auto* move = static_cast<SprMoveEntry*>(menuAttachShadow((4 + arrow) * 0x94).move);
            CHECK(group && move && move->active == 1);
            // last cursor = row 3 (x 70, y 318). The cursor key's move gate (_putmenunomove0 0x21bffc / _putmenumove0 0x21c1e4) retargets the arrows every one of its nine calls:
            // off = -(y * y / 0x32) with the static y of the previous call (y = -0x48 + 8 * n), left x + off, right x - off; the ninth call (field_28 == 8) has y = -16 before its
            // own increment: off = -5 (the settle loop above ran the whole gate, the ready state's glide (advanceLineMenuIdle) is not part of this walk)
            CHECK(move->tgtX == (arrow == 0 ? 65 : 75) && move->tgtY == 318);
            auto* child = static_cast<gfx::SprAttachSub*>(group->sub_ptr);
            CHECK(child && child[0].obj);
            // The record settles at the SWUNG base, not the pre-key rest: the
            // arrow's move entry points its position words at the attach
            // group's base words (entrySprMoveSlowdown(piVar2, piVar2+1) of
            // Entry_MenuArrowSprite 0x21e510), the ninth gate call retargets
            // the moves to 65/75 (off = -5), the 0.2 glide lerps the bases
            // there, and procSprAttach (0x20d988) places the record at
            // base + dx (dx -20 / +292): 65-20 = 45, 75+292 = 367. The
            // original's arrows settle off-rest the same way (the trace of
            // updateTopMenuArrows: after a Down key the heads run
            // 518 -> .. -> 415, not back to the pre-key slot). The old
            // expectation (50 / 362, the unswung rest) predates the swing
            // port (e805661d7) and was never exercised — the test aborted at
            // the rotated-projection check before reaching this walk.
            CHECK(gfx::spritedrain::recLoad(child[0].obj, 0x18) == uint32_t(arrow == 0 ? 45 : 367));
            CHECK(gfx::spritedrain::recLoad(child[0].obj, 0x1c) == 340);
        }
        for (int row = 0; row < 4; ++row) {
            auto* group = static_cast<gfx::SprAttachGroup*>(menuAttachShadow(row * 0x94).attach);
            CHECK(group->base_x == 250 - 60 * row);
            CHECK(group->base_y == 120 + 66 * row);
        }
        state.menuFlow.screen = GameScreen::Playing;
        CHECK(!renderer.maybeBuildMenuSprites(state));
        for (auto& record : sprites) CHECK(gfx::spritedrain::recLoad(record, 4) == 0);
        for (int row = 0; row < 6; ++row) {
            CHECK(menuAttachShadow(row * 0x94).attach == nullptr);
            CHECK(menuAttachShadow(row * 0x94).move == nullptr);
        }
        CHECK(other->count == 1 && other->base_x == 17 && other->base_y == 29);
        CHECK(otherMove->active == 1);
    }
    // Failure to allocate the second arrow must clean up all owned rows
    // and preserve the unrelated live attachment/move.
    failAllocation = allocations + 22;
    state.menuFlow.screen = GameScreen::TopMenu;
    CHECK(!renderer.maybeBuildMenuSprites(state));
    for (auto& record : sprites) CHECK(gfx::spritedrain::recLoad(record, 4) == 0);
    CHECK(other->count == 1 && otherMove->active == 1);
    failAllocation = -1;
    CHECK(renderer.maybeBuildMenuSprites(state));
    renderer.clearMenuSpritePath();
    if (argc > 2) {
        std::ifstream input(argv[2], std::ios::binary);
        const std::vector<uint8_t> packed((std::istreambuf_iterator<char>(input)), {});
        renderer.setMenuMem(decodeMenuTextureArchive(packed.data(), packed.size()));
        // Headless packet fixture: model successful uploads with distinct
        // names so the production registry/UV path is exercised without GL.
        gfx::s_comMemUpload = [](const uint8_t*, int, int) -> uintptr_t {
            static uintptr_t texture = 1000;
            return ++texture;
        };
        renderer.registerMenuUsTextures();
        const int before = allocations;
        CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(allocations == before + 32); // 22 row/arrow + seven title + three ring
        state.menuFlow.topCursor = 0;
        CHECK(renderer.maybeBuildMenuSprites(state));
        for (int i = 0; i < 40; ++i) procExplainMsg();
        const auto footerDraws = renderer.topMenuFooterDraws();
        CHECK(footerDraws.size() == 6); // one box and five clipped strips
        CHECK(footerDraws[0].cmd.depth == 76.f / 256);
        CHECK(footerDraws[0].cmd.scaleX == 580 && footerDraws[0].cmd.scaleY == 18);
        CHECK(footerDraws[1].cmd.posX == 10 && footerDraws[1].cmd.posY == 396);
        CHECK(footerDraws[1].cmd.height == 18 && footerDraws[1].cmd.width == 128);
        CHECK(footerDraws[5].cmd.width == 68);
        const auto beforeReplayX = state.explmsgX;
        DrawPacketWriter footerPackets;
        renderer.writeSpriteBatchPackets(footerPackets, {});
        renderer.writeSpriteBatchPackets(footerPackets, {});
        CHECK(state.explmsgX == beforeReplayX);
        state.menuFlow.topCursor = 3;
        CHECK(renderer.maybeBuildMenuSprites(state));
        for (int i = 0; i < 18; ++i) procExplainMsg();
        CHECK(renderer.topMenuFooterDraws().empty());
        state.menuFlow.topCursor = 0;
        CHECK(renderer.maybeBuildMenuSprites(state));
        namespace sd = gfx::spritedrain;
        auto* title = renderer.menuTitleSprites_[0];
        auto* pointer = renderer.menuTitleSprites_[1];
        CHECK(title && pointer);
        CHECK(sd::recLoad(title, 0x30) == 0x002c7070);
        const auto* titleTexture = spResolveHandle(sd::recLoad(title, 0x50));
        CHECK(titleTexture == &renderer.menuFjTxmHeads_[0x3a]);
        CHECK(gfx::comMemTexRegistry().at(titleTexture).w == 360);
        CHECK(gfx::comMemTexRegistry().at(titleTexture).h == 62);
        for (int frame = 0; frame <= 96; ++frame) {
            CHECK(renderer.maybeBuildMenuSprites(state));
            CHECK(allocations == before + 32);
            renderer.advanceTopMenuTitle();
            if (frame == 0) {
                for (auto* ring : renderer.menuRingSprites_)
                    CHECK(sd::recLoad(ring, 0x30) == 0x04040404);
            }
            if (frame == 24) {
                for (auto* ring : renderer.menuRingSprites_) {
                    CHECK(sd::recLoad(ring, 0x18) == 60 && sd::recLoad(ring, 0x1c) == 55);
                    CHECK(sd::recLoad(ring, 0x30) == 0x30646450);
                }
            }
            if (frame == 1) {
                CHECK(sd::recLoad(title, 0x30) == 0x082c7070);
                CHECK(sd::recLoad(title, 0x18) == 100);
            }
            if (frame == 16) {
                CHECK(sd::recLoad(title, 0x30) == 0x802c7070);
                CHECK(sd::recLoad(title, 0x18) == 40);
            }
            if (frame == 17) {
                CHECK(sd::recLoad(renderer.menuTitleSprites_[2], 0x5c) == 0);
                CHECK(sd::recLoad(pointer, 0x18) == 8);
            }
        }
        CHECK(sd::recLoad(pointer, 0x30) == 0x802c7070);
        CHECK(sd::recLoad(pointer, 0x18) == 40 && sd::recLoad(pointer, 0x1c) == 108);
        for (int i = 2; i < 6; ++i) {
            CHECK(sd::recLoad(renderer.menuTitleSprites_[i], 0x5c) == 4096);
            CHECK(sd::recLoad(renderer.menuTitleSprites_[i], 0x30) == 0x802c7070);
            CHECK(sd::recLoad(renderer.menuTitleSprites_[i], 0x58) == 6);
        }
        CHECK(sd::recLoad(renderer.menuTitleSprites_[6], 0x30) == 0x002c7070);
        for (int i = 0; i < 3; ++i) {
            auto* ring = renderer.menuRingSprites_[i];
            CHECK(ring);
            CHECK(spResolveHandle(sd::recLoad(ring, 0x50)) == &renderer.menuFjTxmHeads_[0x46]);
            CHECK(sd::recLoad(ring, 0x18) == 60 && sd::recLoad(ring, 0x1c) == 55);
            CHECK(sd::recLoad(ring, 0x64) == uint32_t(i * 4096 / 3));
            CHECK(sd::recLoad(ring, 0x30) == 0x306e7350);
        }
        renderer.clearMenuSpritePath();
        for (auto& record : sprites) CHECK(gfx::spritedrain::recLoad(record, 4) == 0);
        for (int i = 0; i < 10; ++i) {
            failAllocation = allocations + 23 + i;
            CHECK(!renderer.maybeBuildMenuSprites(state));
            for (auto& record : sprites) CHECK(sd::recLoad(record, 4) == 0);
            CHECK(other->count == 1 && otherMove->active == 1);
            for (auto* owned : renderer.menuTitleSprites_) CHECK(!owned);
            for (auto* owned : renderer.menuRingSprites_) CHECK(!owned);
        }
        failAllocation = -1;
        CHECK(renderer.maybeBuildMenuSprites(state));
        renderer.clearMenuSpritePath();
        std::puts("PASS: TOP title creation, FJ handles, opening keyframes and allocation-failure cleanup");
    }
    if (argc > 3) {
        g_comMemPath = argv[3];
        readCommonTextureDecode();
        CHECK(!g_comMem.image.empty());
        renderer.registerMenuUsTextures();
        const int before = allocations;
        CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(allocations == before + 42); // existing TOP plus ten credit sprites
        auto& credit = menuCreditState();
        CHECK(credit.targetPtr == &state.save.credits && state.creditput == 2);
        for (int frame = 0; frame < 80; ++frame) {
            procCredit(state, credit);
            gfx::procSprMove(); gfx::procSprAttach();
            CHECK(renderer.maybeBuildMenuSprites(state));
            CHECK(allocations == before + 42);
        }
        namespace sd = gfx::spritedrain;
        CHECK(state.creditput == 3 && credit.alpha == 128);
        CHECK(sd::recLoad(credit.mainManage, 0x18) == 464);
        CHECK(sd::recLoad(credit.mainManage, 0x1c) == 371);
        CHECK(sd::recLoad(credit.secondManage, 0x30) == 0x60202020);
        CHECK(sd::recLoad(credit.digit[0], 0x18) == 576);
        for (int value : {12345678, -1, 100000000}) {
            state.save.credits = value;
            for (int frame = 0; frame < 40; ++frame) procCredit(state, credit);
            int expected = std::clamp(value, 0, 99999999);
            CHECK(credit.displayed == expected);
            for (int i = 0; i < 8; ++i) {
                const bool visible = i == 0 || expected != 0;
                CHECK(sd::recLoad(credit.digit[i], 0x20) == (visible ? 16u : 0u));
                if (visible) {
                    CHECK(sd::recLoad(credit.digit[i], 0x28) == uint32_t(expected % 10 * 16));
                    CHECK(sd::recLoad(credit.digit[i], 0x5c) == 4096);
                    CHECK(sd::recLoad(credit.digit[i], 0x60) == 4096);
                }
                expected /= 10;
            }
        }
        renderer.clearMenuSpritePath();
        CHECK(state.creditput == 0 && !credit.mainManage && !credit.targetPtr);
        for (auto& record : sprites) CHECK(sd::recLoad(record, 4) == 0);
        for (int i = 0; i < 10; ++i) {
            failAllocation = allocations + 33 + i;
            CHECK(!renderer.maybeBuildMenuSprites(state));
            CHECK(state.creditput == 0 && !renderer.menuCreditAttach_ && !renderer.menuCreditMove_);
            for (auto& record : sprites) CHECK(sd::recLoad(record, 4) == 0);
            CHECK(other->count == 1 && otherMove->active == 1);
        }
        failAllocation = -1;
        CHECK(renderer.maybeBuildMenuSprites(state));
        renderer.clearMenuSpritePath();
        std::printf("PASS: credit pack coin %dx%d, digits %dx%d; live tally, clamps, ownership and failure cleanup\n",
            renderer.menuCreditPages_[0].width, renderer.menuCreditPages_[0].rows,
            renderer.menuCreditPages_[1].width, renderer.menuCreditPages_[1].rows);
    }
    // The pillar boxes (MaskL / MaskR, __init_fj 0x1ef4d0 .. MenuFree 0x1ef7c0) end every frame of the menu task's pages: TOP, Museum,
    // Options, the line lists, the route-select page, the Start Check and the Get Credit result; not the title or the game.
    for (int screen : {0, 1, 2, 11, 12, 13, 14, 15, GLRenderer::kLootScreen, GLRenderer::kResultScreen, -6})
        CHECK(GLRenderer::pillarScreen(screen));
    for (int screen : {-1, -2, 3, 4, 10, 16})
        CHECK(!GLRenderer::pillarScreen(screen));
    // Runtime fallback switch must release owned objects, retain unrelated
    // owners, and allow a clean retry. Explicit 1 remains compatible.
    state.menuFlow.screen = GameScreen::TopMenu;
    CHECK(renderer.maybeBuildMenuSprites(state));
    setenv("DGF_MENU_SPRITE_PATH", "0", 1);
    CHECK(!renderer.maybeBuildMenuSprites(state));
    CHECK(renderer.menuSpriteScreen_ == -1);
    for (auto& record : sprites) CHECK(gfx::spritedrain::recLoad(record, 4) == 0);
    CHECK(other->count == 1 && otherMove->active == 1);
    setenv("DGF_MENU_SPRITE_PATH", "1", 1);
    CHECK(renderer.maybeBuildMenuSprites(state));
    state.menuFlow.screen = GameScreen::Playing;
    CHECK(!renderer.maybeBuildMenuSprites(state));
    unsetenv("DGF_MENU_SPRITE_PATH");
    if (argc > 1) {
        std::ifstream input(argv[1], std::ios::binary);
        CHECK(input.good());
        const std::vector<uint8_t> packed((std::istreambuf_iterator<char>(input)), {});
        renderer.setMenuUsMem(decodeMenuTextureArchive(packed.data(), packed.size()));
        gfx::s_comMemUpload = [](const uint8_t*, int, int) -> uintptr_t {
            static uintptr_t texture = 10000;
            return ++texture;
        };
        renderer.registerMenuUsTextures();
        renderer.bindMenuSpritePath();
        entry_detail::s_entrySprite = sprite;
        const auto savedPlayerGetter = menu_cmd_detail::s_getPlayerData;
        CHECK(renderer.menuLineGlyphs_[1][4][13] == 343);
        state.menuFlow.screen = GameScreen::LineSelect;
        state.save.credits = 12345;
        state.save.diagrams[13].availability_state = 3;
        state.save.diagrams[13].new_notice = 1;
        // The line list's sprite path is the default (maybeBuildMenuSprites binds the route glyph tables first, then builds the list),
        // so the first LineSelect frame builds; the checks below read the tables it prepared, on a clean slate.
        CHECK(renderer.maybeBuildMenuSprites(state));
        renderer.clearMenuSpritePath();
        CHECK(renderer.menuRoutePlayer_[0] == 12345);
        CHECK(renderer.menuRouteFlags_[1][1] == -1); // Chuo row 1 -> diagram 13
        CHECK(renderer.menuLineGlyphs_[1][1][2] == 425);
        CHECK(renderer.menuLineGlyphs_[1][1][12] == 343);
        state.save.diagrams[13].availability_state = 2;
        state.save.diagrams[13].new_notice = 0;
        renderer.prepareRouteMenuTables(state);
        CHECK(renderer.menuRouteFlags_[1][1] == -2);
        CHECK(renderer.menuLineGlyphs_[1][1][2] != 425);
        CHECK(renderer.menuLineGlyphs_[1][1][12] == 645);
        CHECK(menu_cmd_detail::gameDataCost(menu_cmd_detail::s_getGameDataDirect(13)) ==
              route_menu_data::kMetadata[13][14]);
        for (int rank = 0; rank <= 4; ++rank) {
         for (int availability : {0, 2, 3}) {
          for (auto& diagram : state.save.diagrams) {
              diagram.clear_rank = rank;
              diagram.availability_state = availability;
              diagram.new_notice = 0;
          }
          renderer.prepareRouteMenuTables(state);
        for (int type = 11; type <= 15; ++type) {
          for (int row = 1; row < menu::kMenuRowCount[type]; ++row) {
            void* context = renderer.prepareRouteMenuContext(type, row);
            const auto descriptor = renderer.routeMenuRows(type);
            CHECK(descriptor.size == size_t(menu::kMenuRowCount[type]));
            const int top = std::clamp(row - 1, 0, menu::kMenuRowCount[type] - 4);
            CHECK(menu_cmd_detail::commandPageTop(context) == top);
            Entry_MenuCommandSprite_0(row, context, descriptor);
            auto& owned = menuAttachShadow(row * 0x94);
            auto* group = static_cast<gfx::SprAttachGroup*>(owned.attach);
            const int extraCount = availability == 2 ? 6 : availability == 3 ? 1 : descriptor.extras[row];
            CHECK(group && group->count == 13 + extraCount);
            CHECK(group->base_y == 120 + (row - top) * 66);
            auto* subs = static_cast<gfx::SprAttachSub*>(group->sub_ptr);
            CHECK(subs);
            for (int selected : {row, -1}) {
                renderer.applyRouteMenuOpenColors(type, row, selected, group);
                const int bank = availability == 3 ? 2 : availability == 2 ? 3 : 0;
                for (int slot = 0; slot < group->count; ++slot) {
                    if (slot == 12) continue; // original opening pass leaves non-notice badge alone
                    const float factor = selected == row && !(availability == 2 && slot >= 13) ? 1.0f : .55f;
                    for (int corner = 0; corner < 4; ++corner) {
                        const int* c = renderer.menuRouteColors_[bank * 20 + slot] + corner * 4;
                        const uint32_t value = gfx::spritedrain::recLoad(subs[slot].obj, 0x30 + corner * 8);
                        CHECK((value & 255) == uint32_t(slot == 0 ? float(c[0]) * factor : c[0]));
                        CHECK(((value >> 8) & 255) == uint32_t(slot == 0 ? float(c[1]) * factor : c[1]));
                        CHECK(((value >> 16) & 255) == uint32_t(slot == 0 ? float(c[2]) * factor : c[2]));
                        const int alpha = int(c[3] * factor);
                        CHECK((value >> 24) == uint32_t(slot == 0 ? 128 : alpha < 32 ? 0 : alpha));
                    }
                }
                if (availability == 0)
                    CHECK(gfx::spritedrain::recLoad(subs[0].obj, 0x30) ==
                          (selected == row ? 0x8070715cu : 0x803d3e32u));
            }
            for (int i = 0; i < 13; ++i) {
                CHECK(subs[i].obj);
                CHECK(subs[i].dx == menu::kXyzTrainSelection[i].x + (i == 12 && rank ? 340 : 0));
                CHECK(subs[i].dy == menu::kXyzTrainSelection[i].y - (i == 12 && rank ? 30 : 0));
                CHECK(gfx::spritedrain::recLoad(subs[i].obj, 8) ==
                      uint32_t(menu::kXyzTrainSelection[i].depth));
                const auto glyph = renderer.menuLineGlyphs_[type - 11][row][i];
                if (i == 12) CHECK(glyph == uint32_t(rank ? 346 + rank : 645));
                CHECK(spResolveHandle(gfx::spritedrain::recLoad(subs[i].obj, 0x50)) ==
                      &renderer.menuTxmHeads_[renderer.usAlias_[glyph]]);
                cancelSprite(&subs[i].obj);
            }
            for (int i = 13; i < group->count; ++i) {
                CHECK(subs[i].obj);
                int extraGlyph = availability == 3 ? 645 : 646;
                if (availability == 2) {
                    const int diagram = menu::kChuoAndRouteIndices[type + 5] +
                        (type == 12 ? menu::kChuoAndRouteIndices[row] : row);
                    int cost = route_menu_data::kMetadata[diagram][14];
                    for (int digit = 13; digit < i; ++digit) cost /= 10;
                    extraGlyph = 332 + (i == 18 ? cost : cost % 10);
                    for (int corner = 0; corner < 4; ++corner) {
                        CHECK(renderer.menuRouteColors_[60 + i][corner * 4 + 3] ==
                              (i == 13 || cost != 0 ? 128 : 0));
                        CHECK((gfx::spritedrain::recLoad(subs[i].obj, 0x30 + corner * 8) >> 24) ==
                              (i == 13 || cost != 0 ? 70u : 0u));
                    }
                }
                CHECK(spResolveHandle(gfx::spritedrain::recLoad(subs[i].obj, 0x50)) ==
                      &renderer.menuTxmHeads_[renderer.usAlias_[extraGlyph]]);
                cancelSprite(&subs[i].obj);
            }
            cancelSprMove(&owned.move);
            std::free(group->sub_ptr);
            group->sub_ptr = nullptr;
            cancelSprAttach(&owned.attach);
            owned = {};
            CHECK(other->count == 1 && otherMove->active == 1);
          }
        }
        }
        }
        menu_cmd_detail::s_getPlayerData = savedPlayerGetter;
        std::puts("PASS: live save locks/notices and ranks 0..4 reach every nonzero route row's US glyphs, XYZ and depth");
    }
    freeSprMove();
    freeSprAttach();
    nativeGameSession() = nullptr;
    std::puts("PASS: TOP projection, center offsets, UVs, winding, legacy mapping, indexed TXM decoding; 20 visits, 10000 stable visible frames, cursor colors, owned-only cleanup");
}
