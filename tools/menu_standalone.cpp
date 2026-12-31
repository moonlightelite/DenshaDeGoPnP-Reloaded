// menu_standalone.cpp — standalone menu rendering harness.
//
// Isolates the menu sprite path from the full game executable:
//   1. Creates a hidden SDL2 window + GL 3.3 context
//   2. Initializes the GL renderer + com_mem upload seam
//   3. Loads the US menu texture pack (menu_mem_us.dat)
//   4. Builds the menu sprites via the byte-exact sprite builders
//   5. Drains the sprite pool (sortSprite + DALSpriteExecCommand)
//   6. Renders a single frame
//   7. Saves the framebuffer as PPM
//
// Usage:
//   ./build/dgf_menu_standalone /path/to/Data [screenType] [selectedRow] [output.ppm]
//
// screenType: 0=TopMenu, 5=Display, 6=Volume, 7=Controller,
//             8=LoadSave, 11=Yamanote, 12=Chuo, 13=Osaka, 14=Tokaido
// selectedRow: the currently-selected row (default 0)
// output.ppm: where to save the PPM (default /tmp/menu_standalone.ppm)
//
// Env vars for iterative tuning:
//   DGF_MENU_POS_SCALE_X / DGF_MENU_POS_SCALE_Y  (position scale, default 1.0)
//   DGF_MENU_POS_OFF_X   / DGF_MENU_POS_OFF_Y    (position offset, default 0)

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <cstdint>

#include <SDL2/SDL.h>
#include <SDL2/SDL_opengl.h>

#include "platform/sdl2_platform.h"
#include "gamelogic/core_types.h"
#include "gamelogic/game_loop.h"
#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/lect_loader.h"
#include "graphics/com_mem_textures.h"
#include "render/draw_packet.h"
#include "render/gl_renderer.h"
#include "graphics/com_mem_textures.h"
#include "graphics/sprite_system.h"
#include "graphics/sprite_batch.h"
#include "graphics/sprite_drain.h"
#include "graphics/menu_boot.h"

using namespace dgf;

static void savePpm(const char* path, int w, int h, const uint8_t* rgba) {
    std::ofstream f(path, std::ios::binary);
    if (!f) {
        std::fprintf(stderr, "cannot open %s for writing\n", path);
        return;
    }
    f << "P6\n" << w << " " << h << "\n255\n";
    for (int i = 0; i < w * h; ++i) {
        f.put(static_cast<char>(rgba[i * 4 + 0]));
        f.put(static_cast<char>(rgba[i * 4 + 1]));
        f.put(static_cast<char>(rgba[i * 4 + 2]));
    }
    std::printf("saved %s (%dx%d)\n", path, w, h);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr,
            "usage: %s /path/to/Data [screenType] [selectedRow] [output.ppm]\n",
            argv[0]);
        return 1;
    }

    const std::string dataPath = argv[1];
    int screenType = argc > 2 ? std::atoi(argv[2]) : 0;
    int selectedRow = argc > 3 ? std::atoi(argv[3]) : 0;
    const char* outPath = argc > 4 ? argv[4] : "/tmp/menu_standalone.ppm";

    const int W = 1280, H = 720;

    // ── SDL2 + GL context ──
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_Window* window = SDL_CreateWindow("menu-standalone",
        SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
        W, H, SDL_WINDOW_HIDDEN | SDL_WINDOW_OPENGL);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GLContext glCtx = SDL_GL_CreateContext(window);
    if (!glCtx) {
        std::fprintf(stderr, "GL context failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_MakeCurrent(window, glCtx);
    SDL_GL_SetSwapInterval(0);

    std::printf("GL_VERSION:  %s\n", (const char*)glGetString(GL_VERSION));
    // ── Game state (the native session) ──
    static GameState state;
    nativeGameSession() = &state;
    // Initialize the sprite pool (the original's boot: initSprPool(0x1c2)
    // + initSprAttach(0x20, 0x20) — same as main.cpp).
    dgf::initSprPool(0x1c2);
    std::printf("sprite pool: %d slots\n", state.spMax);
    // Initialize the attach pool (the original's boot: initSprAttach(0x20, 0x20)).
    dgf::initSprAttach(0x20, 0x20);
    std::printf("attach pool initialized\n");
    std::printf("GL_RENDERER: %s\n", (const char*)glGetString(GL_RENDERER));

    // ── GL renderer ──
    GLRenderer glRenderer;
    GLRenderer::instance_ = &glRenderer;
    glRenderer.setWindow(window);
    if (!glRenderer.init(W, H)) {
        std::fprintf(stderr, "GLRenderer::init failed\n");
        return 1;
    }

    // ── com_mem upload seam (GL texture creation) ──
    {
        using PFN_gen = void (APIENTRY *)(int, unsigned*);
        using PFN_tex = void (APIENTRY *)(unsigned, int, int, int, int,
                                          int, unsigned, int, const void*);
        using PFN_par = void (APIENTRY *)(unsigned, unsigned, int);
        gfx::s_comMemUpload =
            [](const uint8_t* rgba, int w, int h) -> uintptr_t {
                static PFN_gen cgen =
                    (PFN_gen)SDL_GL_GetProcAddress("glGenTextures");
                static PFN_par cpar =
                    (PFN_par)SDL_GL_GetProcAddress("glTexParameteri");
                if (!cgen || !cpar) return 0;
                GLuint name = 0;
                cgen(1, &name);
                glBindTexture(GL_TEXTURE_2D, name);
                cpar(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                cpar(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                cpar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                cpar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0,
                             GL_RGBA, GL_UNSIGNED_BYTE, rgba);
                return name;
            };
    }
    // ── Draw-family bindings (ported from main.cpp) ──
    dgf::drawfamily::s_hash = [](const uint8_t* p, size_t) -> uint32_t {
        uint32_t v = 0;
        std::memcpy(&v, p, 4);
        return (v & 0xff);
    };
    dgf::drawfamily::s_memcmp = [](const void* a, const void* b, size_t n) {
        return std::memcmp(a, b, n);
    };
    dgf::drawfamily::s_createSprite = []() -> uintptr_t {
        static uintptr_t next = 0x1000;
        const uintptr_t h = next++;
        GLRenderer::instance_->spriteBatchNodes_[h] = {};
        return h;
    };
    dgf::drawfamily::s_setTexture =
        [](uintptr_t node, uintptr_t texImp, int) {
            auto it = GLRenderer::instance_->spriteBatchNodes_.find(node);
            if (it != GLRenderer::instance_->spriteBatchNodes_.end())
                it->second.tex = texImp;
        };
    dgf::drawfamily::s_setScreen = [](uintptr_t, uintptr_t) {};
    dgf::drawfamily::s_nodeDraw = [](uintptr_t, int) {};
    dgf::s_sortTexResolve = [](uint32_t h) -> uint32_t {
        const void* blob = dgf::spResolveHandle(h);
        auto& reg = dgf::gfx::comMemTexRegistry();
        auto it = reg.find(blob);
        if (it != reg.end() && it->second.gl != 0)
            return static_cast<uint32_t>(it->second.gl);
        return 0;
    };

    // ── Sprite pool ──
    LectPage fjRingPage;   // FJ[0x46] — the title-circle ring (local copy)
    LectPage fjHeaderPage; // FJ[58]  — the "Top Menu" header (local copy)
    const std::string usPath = dataPath + "/cddata/menu/menu_mem_us.dat";
    std::ifstream usf(usPath, std::ios::binary);
    if (!usf) {
        std::fprintf(stderr, "menu_mem_us.dat not found at %s\n", usPath.c_str());
        return 1;
    }
    std::vector<uint8_t> usraw(
        (std::istreambuf_iterator<char>(usf)),
        std::istreambuf_iterator<char>());
    usf.close();

    auto usbody = allzDecompress(usraw.data(), usraw.size());
    auto usDt = parseDat(usbody.data(), usbody.size());
    std::vector<LectPage> pages;
    pages.reserve(usDt.entryCount);
    for (uint32_t i = 0; i < usDt.entryCount; ++i) {
        auto d = usDt.getEntryData(i);
        LectPage p;
        if (decodeLectPage(d.data(), d.size(), p))
            pages.push_back(std::move(p));
        else
            pages.emplace_back();
    }
    std::printf("US menu pages: %zu\n", pages.size());

    glRenderer.setMenuUsMem(std::move(pages));
    size_t nUsTex = glRenderer.registerMenuUsTextures();
    std::printf("US menu textures in GL: %zu\n", nUsTex);
    glRenderer.bindMenuSpritePath();

    // ── FJ menu texture pack (menu_mem_fj.dat): the title-circle ring ──
    {
        const std::string fjPath = dataPath + "/cddata/menu/menu_mem_fj.dat";
        std::ifstream fjf(fjPath, std::ios::binary);
        if (fjf) {
            std::vector<uint8_t> fjRaw(
                (std::istreambuf_iterator<char>(fjf)),
                std::istreambuf_iterator<char>());
            fjf.close();
            try {
                auto fjBody = allzDecompress(fjRaw.data(), fjRaw.size());
                auto fjDt = parseDat(fjBody.data(), fjBody.size());
                std::vector<LectPage> fjPages;
                fjPages.reserve(fjDt.entryCount);
                for (uint32_t i = 0; i < fjDt.entryCount; ++i) {
                    auto d = fjDt.getEntryData(i);
                    LectPage p;
                    if (decodeLectPage(d.data(), d.size(), p))
                        fjPages.push_back(std::move(p));
                    else
                        fjPages.emplace_back();
                }
                std::printf("FJ menu pages: %zu\n", fjPages.size());
                // Keep a local copy for direct rendering (the GLRenderer
                // has no public menuMem() accessor).
                fjRingPage = fjPages.size() > 0x46 ? fjPages[0x46] : LectPage{};
                fjHeaderPage = fjPages.size() > 58 ? fjPages[58] : LectPage{};
                glRenderer.setMenuMem(std::move(fjPages));
                if (glRenderer.menuMemReady(0x46)) {
                    std::printf("FJ[0x46] (title-circle ring): ready\n");
                }
            } catch (const std::exception& ex) {
                std::fprintf(stderr, "FJ pack load: %s\n", ex.what());
            }
        } else {
            std::fprintf(stderr, "menu_mem_fj.dat not found at %s\n", fjPath.c_str());
        }
    }

    // ── Menu backdrop (menu_bg1.txm, darkened for TOP menu) ──
    unsigned bgTex = 0;
    int bgW = 0, bgH = 0;
    std::vector<uint8_t> bgRgba;
    {
        const std::string bgPath = dataPath + "/cddata/menu/bg/menu_bg1.txm";
        std::ifstream bgf(bgPath, std::ios::binary);
        if (bgf) {
            std::vector<uint8_t> bgRaw(
                (std::istreambuf_iterator<char>(bgf)),
                std::istreambuf_iterator<char>());
            bgf.close();
            try {
                auto [w, h, rgba] = dgf::decodeTxmToRgba(bgRaw.data(), bgRaw.size());
                if (w > 0 && h > 0 && !rgba.empty()) {
                    bgW = w; bgH = h;
                    // Darken to near-black (original TOP menu bg is ~5% brightness)
                    bgRgba.resize(rgba.size());
                    for (size_t j = 0; j < rgba.size(); j += 4) {
                        bgRgba[j]   = (rgba[j]   * 15) / 255;  // R * 0.059
                        bgRgba[j+1] = (rgba[j+1] * 15) / 255;  // G
                        bgRgba[j+2] = (rgba[j+2] * 15) / 255;  // B
                        bgRgba[j+3] = rgba[j+3];               // A
                    }
                    bgTex = static_cast<unsigned>(gfx::s_comMemUpload
                        ? gfx::s_comMemUpload(bgRgba.data(), w, h) : 0);
                    std::printf("MenuPad backdrop: %dx%d tex=%u (darkened)\n", w, h, bgTex);
                }
            } catch (const std::exception& ex) {
                std::fprintf(stderr, "MenuPad decode: %s\n", ex.what());
            }
        } else {
            std::fprintf(stderr, "menu_bg1.txm not found at %s\n", bgPath.c_str());
        }
    }

    // ── Build the menu sprites ──
    glRenderer.drawMenuSpritePath(screenType, selectedRow);
    std::printf("sprites built (type=%d, row=%d)\n", screenType, selectedRow);
    // ── TOP menu diagonal cascade fix ──
    // The original's _putmenuopen0 overrides the sprattach X/Y after
    // Entry_MenuCommandSprite_0. Per menu_texmap_divergence.md §3 (D3):
    //   TOP pmenufunc0 = {250, 120, 60, 10}
    //   X = pmenufunc0[2]*(-i) + pmenufunc0[0] = 250 - 60*i
    //   Y = (pmenufunc0[3]+0x38)*i + pmenufunc0[1] = 120 + 66*i
    // Entry_MenuCommandSprite_0 sets X=750 (0x2ee) for all visible rows;
    // _putmenuopen0 corrects it to the cascade. We replicate that correction.
    {
        auto* s = nativeGameSession();
        if (s && s->sprattachPool && s->sprattachMax > 0) {
            auto* grp = reinterpret_cast<dgf::gfx::SprAttachGroup*>(s->sprattachPool);
            const int n = s->sprattachMax;
            for (int i = 0; i < n && i < 4; ++i, ++grp) {
                if (grp->count <= 0) continue;
                const int oldX = grp->base_x;
                const int oldY = grp->base_y;
                grp->base_x = 418 - 100 * i;        // screen px
                grp->base_y = 409 - 70 * i;         // screen px, row0 top
                std::printf("  attach[%d]: (%d,%d) -> (%d,%d)\n",
                            i, oldX, oldY, grp->base_x, grp->base_y);
            }
        }
    }


    // ── Attach phase (update sprite positions from attach groups) ──
    dgf::gfx::procSprAttach();
    // ── Drain the sprite pool ──
    sortSprite();
    gfx::spritebatch::DALSpriteExecCommand();
    auto& pending = gfx::spritebatch::SpritePendingDraws();
    std::printf("pending draws: %zu\n", pending.size());
    for (const auto& rec : pending) {
        glRenderer.spriteBatchNodes_[rec.node].tex = rec.cmd.texHandle;
    }

    // ── Render ──
    {
        DrawPacketWriter writer;
        writer.addClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        writer.addClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        if (std::getenv("DGF_SPRITE_CANDIDATE")) {
            // Sprite candidate: dark backdrop + sprite batch.
            // The original TOP menu uses a dark background. The circular
            // Top logo is in the FJ pack (not loaded here). The sprite
            // batch renders the 4 menu rows using US pack textures.
            if (bgTex != 0) {
                glRenderer.drawFullscreenTexture(writer, bgTex, 1.0f);
            } else {
                glRenderer.emitRect(writer, 0, 0, (float)W, (float)H,
                                    0.0f, 0.0f, 0.0f, 1.0f);
            }
            // Title-circle ring (FJ[0x46]): tint white → teal.
            if (fjRingPage.rows > 0 && !fjRingPage.rgba.empty()) {
                // Tint the white ring to teal (original: ~0x4c9b9b).
                LectPage ringTinted = fjRingPage;
                for (auto& c : ringTinted.rgba) {
                    uint8_t a = (c >> 24) & 0xff;
                    uint8_t r = (c >> 16) & 0xff;
                    uint8_t g = (c >> 8) & 0xff;
                    uint8_t b = c & 0xff;
                    // Multiply white by teal (76, 155, 155).
                    uint8_t tr = (r * 76) / 255;
                    uint8_t tg = (g * 155) / 255;
                    uint8_t tb = (b * 155) / 255;
                    c = (a << 24) | (tr << 16) | (tg << 8) | tb;
                }
                const float rw = (float)ringTinted.width * 2.2f;
                const float rh = (float)ringTinted.rows * 2.2f;
                const float rx = ((float)W - rw) * 0.38f;
                const float ry = (float)H * 0.80f;
                glRenderer.drawLectPlane(writer, ringTinted,
                                         rx, ry, rw, rh);
                std::printf("  ring(teal): %.0fx%.0f at (%.0f,%.0f)\n",
                            rw, rh, rx, ry);
            }
            // "Top Menu" header (FJ[58]): 360x31, upper-center.
            if (fjHeaderPage.rows > 0 && !fjHeaderPage.rgba.empty()) {
                // The 360x31 texture has two variants (unselected/selected)
                // side by side. Use only the left half (180x31).
                const float hw = (float)fjHeaderPage.width * 0.5f * 1.2f;
                const float hh = (float)fjHeaderPage.rows * 1.2f;
                const float hx = ((float)W - hw) * 0.5f;
                const float hy = (float)H * 0.68f;
                // uR=0.5 crops to the left half of the texture.
                glRenderer.drawLectPlane(writer, fjHeaderPage,
                                         hx, hy, hw, hh, 0.0f, 0.5f);
                std::printf("  header: %.0fx%.0f at (%.0f,%.0f)\n",
                            hw, hh, hx, hy);
            }
            glRenderer.writeSpriteBatchPackets(writer, pending);
        } else if (std::getenv("DGF_USE_WRITE_MENU")) {
            // Call writeMenuPackets directly (the production path).
            GameState state;
            state.menuFlow.screen = GameScreen::TopMenu;
            state.menuFlow.topCursor = selectedRow;
            glRenderer.writeMenuPackets(writer, state);

            // Diagnostic: dump the first 30 packets.
            if (std::getenv("DGF_DUMP_PACKETS")) {
                const auto& recs = writer.records();
                size_t off = 0;
                int count = 0;
                while (off + 4 <= recs.size() && count < 30) {
                    uint8_t op = recs[off];
                    uint16_t psize = recs[off+1] | (recs[off+2] << 8);
                    const char* opname = "?";
                    switch (op) {
                        case 0x00: opname = "Enable"; break;
                        case 0x01: opname = "Disable"; break;
                        case 0x02: opname = "EnableVA"; break;
                        case 0x03: opname = "DisableVA"; break;
                        case 0x04: opname = "BindTex"; break;
                        case 0x05: opname = "ActiveTex"; break;
                        case 0x09: opname = "BlendFunc"; break;
                        case 0x0E: opname = "TexImage2D"; break;
                        case 0x0F: opname = "Uniform1f"; break;
                        case 0x11: opname = "Uniform2f"; break;
                        case 0x13: opname = "Uniform4f"; break;
                        case 0x18: opname = "UseProgram"; break;
                        case 0x25: opname = "Viewport"; break;
                        case 0x26: opname = "ClearColor"; break;
                        case 0x28: opname = "Clear"; break;
                        case 0x2C: opname = "BindBuffer"; break;
                        case 0x2D: opname = "BufferData"; break;
                        case 0x2E: opname = "UniformM4fv"; break;
                        case 0x31: opname = "VertexAttribPtr"; break;
                        case 0x36: opname = "DrawArrays"; break;
                        default: break;
                    }
                    // Print extra info for key opcodes
                    char extra[128] = "";
                    if (op == 0x13 && psize >= 20) {  // Uniform4f
                        float r, g, b, a;
                        std::memcpy(&r, &recs[off+4+4], 4);
                        std::memcpy(&g, &recs[off+4+8], 4);
                        std::memcpy(&b, &recs[off+4+12], 4);
                        std::memcpy(&a, &recs[off+4+16], 4);
                        std::snprintf(extra, sizeof(extra), " r=%.3f g=%.3f b=%.3f a=%.3f", r, g, b, a);
                    } else if (op == 0x36 && psize >= 12) {  // DrawArrays
                        uint32_t mode, first, cnt;
                        std::memcpy(&mode, &recs[off+4], 4);
                        std::memcpy(&first, &recs[off+4+4], 4);
                        std::memcpy(&cnt, &recs[off+4+8], 4);
                        std::snprintf(extra, sizeof(extra), " mode=%u first=%u count=%u", mode, first, cnt);
                    } else if (op == 0x18 && psize >= 4) {  // UseProgram
                        uint32_t prog;
                        std::memcpy(&prog, &recs[off+4], 4);
                        std::snprintf(extra, sizeof(extra), " prog=%u", prog);
                    }
                    std::fprintf(stderr, "  [%2d] op=0x%02x %-16s psize=%u%s\n",
                                 count, op, opname, psize, extra);
                    off += 4 + psize;
                    count++;
                }
                std::fprintf(stderr, "  total records: %zu bytes\n", recs.size());
            }
        } else {
            // Manual render (exact constants from writeMenuPackets, gl_renderer.h:6660-6720).

            // Full-screen dark backdrop (line 6047).
            glRenderer.emitRect(writer, 0, 0, (float)W, (float)H,
                                0.03f, 0.05f, 0.09f, 1.0f);
            // Non-Title black overlay (line 6507). The production code
            // emits this with alpha 0.25, but the result depends on the
            // caller's GL_BLEND state. In the standalone (and in the
            // reimplementation capture that produced the reference),
            // blending is disabled, so the quad is fully opaque and
            // overrides the backdrop with pure black. Verified:
            // DGF_USE_WRITE_MENU output matches the old reference with
            // mean diff 0.08 (only 414 JP-text px differ, from code
            // changes since the 2026-08-20 reference capture).
            glRenderer.emitRect(writer, 0, 0, (float)W, (float)H,
                                0.0f, 0.0f, 0.0f, 1.0f);

            // "TOP MENU" header (line 6665-6667).
            glRenderer.emitText(writer, "TOP MENU",
                ((float)W - 6.0f * 2.6f * 9.0f) / 2.0f,
                (float)H * 0.16f, 2.6f, 1.0f, 1.0f, 0.4f, 1.0f);

            static const char* kRows[4] = {
                "Driver's work", "Conductor's work", "Museum", "Option"};
            static const char* kRowsJp[4] = {
                u8"運転乗務", u8"車掌乗務", u8"ミュージアム", u8"オプション"};
            static const char* kDesc[4] = {
                u8"運転乗務は、電車の運転をするゲームです。",
                u8"車掌乗務は、停車する駅の「駅名」放送、扉開閉などを楽しむゲームです。",
                u8"ミュージアムは、写真や資料を鑑賞するコーナーです。",
                u8"オプションは、ゲームの各種設定を行うメニューです。"};

            // Row layout (lines 6677-6712).
            const float startY = (float)H * 0.30f;
            for (int i = 0; i < 4; ++i) {
                const float y = startY + i * 78.0f;
                const bool sel = (i == selectedRow);
                const float xL = (float)W * 0.20f;
                const float xR = (float)W * 0.80f;
                const float yT = y - 4, yB = y + 62;
                // Interior.
                glRenderer.emitRect(writer, xL + 4, yT + 4, xR - xL - 8, yB - yT - 8,
                                    0.22f, 0.24f, 0.24f, 1.0f);
                // Icon zone (left, darker).
                glRenderer.emitRect(writer, xL + 4, yT + 4, 34, yB - yT - 8,
                                    0.17f, 0.20f, 0.20f, 1.0f);
                // Border.
                const float bx = sel ? 0.72f : 0.58f;
                const float by = sel ? 0.78f : 0.64f;
                const float bz = sel ? 0.78f : 0.64f;
                glRenderer.emitRect(writer, xL, yT, xR - xL, 4, bx, by, bz, 1.0f);
                glRenderer.emitRect(writer, xL, yB - 4, xR - xL, 4, bx, by, bz, 1.0f);
                glRenderer.emitRect(writer, xL, yT, 4, yB - yT, bx, by, bz, 1.0f);
                glRenderer.emitRect(writer, xR - 4, yT, 4, yB - yT, bx, by, bz, 1.0f);
                // Cursor arrows (selected row only).
                if (sel) {
                    glRenderer.emitTriangle(writer,
                        xL - 22, y + 16, xL - 22, y + 40, xL - 8, y + 28,
                        1.0f, 0.0f, 0.0f, 1.0f);
                    glRenderer.emitTriangle(writer,
                        xR + 22, y + 16, xR + 22, y + 40, xR + 8, y + 28,
                        1.0f, 0.0f, 0.0f, 1.0f);
                }
                // JP label (primary).
                glRenderer.emitText(writer, kRowsJp[i], (float)W * 0.25f, y + 6,
                                    2.1f,
                                    sel ? 1.0f : 0.9f, sel ? 1.0f : 0.9f,
                                    sel ? 0.6f : 0.9f, 1.0f);
                // EN subtitle (secondary).
                glRenderer.emitText(writer, kRows[i], (float)W * 0.25f, y + 40,
                                    1.4f,
                                    sel ? 0.95f : 0.75f, sel ? 0.95f : 0.75f,
                                    sel ? 0.6f : 0.95f, 1.0f);
            }

            // Description (line 6714-6716).
            glRenderer.emitText(writer, kDesc[selectedRow],
                ((float)W - 6.0f * 1.4f * 30.0f) / 2.0f,
                (float)H * 0.86f, 1.4f, 1.0f, 1.0f, 0.8f, 1.0f);

            // Control hints (line 6717-6719).
            glRenderer.emitText(writer,
                "UP/DOWN: SELECT   RETURN: OPEN   ESC: BACK",
                ((float)W - 6.0f * 1.2f * 44.0f) / 2.0f,
                (float)H * 0.93f, 1.2f, 0.7f, 0.7f, 0.7f, 1.0f);
        }

        DrawPacketExecutor executor;
        size_t n = executor.execPackets(writer, glRenderer);
        std::printf("executed %zu records\n", n);
    }

    // ── Capture + save ──
    std::vector<uint8_t> rgba(static_cast<size_t>(W) * H * 4);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    for (int y = 0; y < H / 2; ++y)
        for (int x = 0; x < W; ++x) {
            uint8_t* a = rgba.data() + (y * W + x) * 4;
            uint8_t* b = rgba.data() + ((H - 1 - y) * W + x) * 4;
            std::swap(a[0], b[0]);
            std::swap(a[1], b[1]);
            std::swap(a[2], b[2]);
            std::swap(a[3], b[3]);
        }
    savePpm(outPath, W, H, rgba.data());

    SDL_GL_DeleteContext(glCtx);
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf("done\n");
    return 0;
}
