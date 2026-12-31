// gfx_gles_compile_check.cpp — REAL GL compile smoke test for the ported
// ALDefaultShaderImpGLES (src/render/dgf_default_shader.h).
//
// Unlike the headless ctest (which verifies the GL call *sequence* with a
// recording stub), this tool opens a REAL GL context (SDL2 + Mesa, GL 3.1 on
// the RPI5 VideoCore VII) and actually compiles + links every one of the 576
// original shader variants, using the byte-exact GLES2 GLSL (decoded from
// shader_data.h) with the "#version 130" desktop shim. It proves the ported
// shader subsystem genuinely builds and links in the target desktop GL — the
// "works with the other subsystems" milestone that the headless box (no GL)
// cannot verify.
//
// Build (armhf, on the RPI5):
//   g++ -std=c++17 tools/gfx_gles_compile_check.cpp -lSDL2 -lGL -o /tmp/glsl_check
// Run:
//   DISPLAY=:0 /tmp/glsl_check
//
// Exit 0 = every variant compiled+linked; exit 1 = at least one failed;
// exit 2 = no GL context could be created.

#include <SDL2/SDL.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <cstdio>
#include <cstdint>
#include <vector>
#include <set>

#include "../src/render/dgf_default_shader.h"

using namespace dgf;

typedef const GLubyte* (APIENTRY *P_glGetString)(GLenum);
typedef GLuint (APIENTRY *P_glCreateProgram)(void);
typedef GLuint (APIENTRY *P_glCreateShader)(GLenum);
typedef void (APIENTRY *P_glShaderSource)(GLuint, GLsizei, const GLchar* const*, const GLint*);
typedef void (APIENTRY *P_glCompileShader)(GLuint);
typedef void (APIENTRY *P_glAttachShader)(GLuint, GLuint);
typedef void (APIENTRY *P_glLinkProgram)(GLuint);
typedef void (APIENTRY *P_glDeleteProgram)(GLuint);
typedef void (APIENTRY *P_glDeleteShader)(GLuint);
typedef void (APIENTRY *P_glGetProgramiv)(GLuint, GLenum, GLint*);
typedef GLchar* (APIENTRY *P_glGetProgramInfoLog)(GLuint, GLsizei, GLsizei*, GLchar*);
typedef GLchar* (APIENTRY *P_glGetShaderInfoLog)(GLuint, GLsizei, GLsizei*, GLchar*);
typedef void (APIENTRY *P_glGetShaderiv)(GLuint, GLenum, GLint*);
typedef GLuint (APIENTRY *P_glGetError)(void);

int main() {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        printf("SDL_Init failed: %s\n", SDL_GetError());
        return 2;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_Window* win = SDL_CreateWindow("glsl-check",
                                       SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                                       320, 240,
                                       SDL_WINDOW_HIDDEN | SDL_WINDOW_OPENGL);
    SDL_GLContext ctx = win ? SDL_GL_CreateContext(win) : nullptr;
    if (!win || !ctx) {
        printf("GL context failed: %s\n", SDL_GetError());
        return 2;
    }
    SDL_GL_MakeCurrent(win, ctx);

    P_glGetString glGetString = (P_glGetString)SDL_GL_GetProcAddress("glGetString");
    P_glCreateProgram glCreateProgram = (P_glCreateProgram)SDL_GL_GetProcAddress("glCreateProgram");
    P_glCreateShader glCreateShader = (P_glCreateShader)SDL_GL_GetProcAddress("glCreateShader");
    P_glShaderSource glShaderSource = (P_glShaderSource)SDL_GL_GetProcAddress("glShaderSource");
    P_glCompileShader glCompileShader = (P_glCompileShader)SDL_GL_GetProcAddress("glCompileShader");
    P_glAttachShader glAttachShader = (P_glAttachShader)SDL_GL_GetProcAddress("glAttachShader");
    P_glLinkProgram glLinkProgram = (P_glLinkProgram)SDL_GL_GetProcAddress("glLinkProgram");
    P_glDeleteProgram glDeleteProgram = (P_glDeleteProgram)SDL_GL_GetProcAddress("glDeleteProgram");
    P_glDeleteShader glDeleteShader = (P_glDeleteShader)SDL_GL_GetProcAddress("glDeleteShader");
    P_glGetProgramiv glGetProgramiv = (P_glGetProgramiv)SDL_GL_GetProcAddress("glGetProgramiv");
    P_glGetProgramInfoLog glGetProgramInfoLog = (P_glGetProgramInfoLog)SDL_GL_GetProcAddress("glGetProgramInfoLog");
    P_glGetShaderInfoLog glGetShaderInfoLog = (P_glGetShaderInfoLog)SDL_GL_GetProcAddress("glGetShaderInfoLog");
    P_glGetShaderiv glGetShaderiv = (P_glGetShaderiv)SDL_GL_GetProcAddress("glGetShaderiv");
    P_glGetError glGetError = (P_glGetError)SDL_GL_GetProcAddress("glGetError");

    if (!glCreateProgram || !glCreateShader || !glCompileShader) {
        printf("failed to load GL entry points\n");
        return 2;
    }

    printf("GL_VERSION:                 %s\n", (const char*)glGetString(GL_VERSION));
    printf("GL_RENDERER:                %s\n", (const char*)glGetString(GL_RENDERER));
    printf("GL_SHADING_LANGUAGE_VERSION:%s\n", (const char*)glGetString(GL_SHADING_LANGUAGE_VERSION));

    // Fill the port's injected GL from the real loaded pointers.
    DGFShaderGL gl;
    gl.glCreateProgram = (uint32_t(*)())glCreateProgram;
    gl.glCreateShader = (uint32_t(*)(uint32_t))glCreateShader;
    gl.glShaderSource = (void(*)(uint32_t, int, const char* const*, const int*))glShaderSource;
    gl.glCompileShader = (void(*)(uint32_t))glCompileShader;
    gl.glAttachShader = (void(*)(uint32_t, uint32_t))glAttachShader;
    gl.glLinkProgram = (void(*)(uint32_t))glLinkProgram;
    gl.glGetError = (uint32_t(*)())glGetError;

    DGFDefaultShaderGLES sh;
    const uint32_t n = sh.vertCount();  // 576
    printf("Variant slots: %u  (decoding byte-exact GLSL from shader_data.h)\n", n);

    auto infoLog = [](P_glGetProgramInfoLog l, GLuint o, size_t cap) {
        GLsizei len = 0;
        l(o, 0, &len, nullptr);
        std::vector<char> buf(len + 1, 0);
        l(o, (GLsizei)cap, &len, buf.data());
        return std::string(buf.data());
    };

    // 1. Compile + link every variant slot (vert[i], frag[i]).
    int linkOk = 0, linkFail = 0;
    std::set<std::string> distinctFailReasons;
    for (uint32_t i = 0; i < n; ++i) {
        const char* vs = sh.GetVertShaderSource(i);
        const char* fs = sh.GetFragShaderSource(i);
        if (!vs || !fs) { linkFail++; continue; }
        GLuint prog = glCreateProgram();
        GLuint vsh = glCreateShader(GL_VERTEX_SHADER);
        const char* vsrc[2] = {DGFDefaultShaderGLES::kVersionPrefix, vs};
        glShaderSource(vsh, 2, vsrc, nullptr);
        glCompileShader(vsh);
        GLuint fsh = glCreateShader(GL_FRAGMENT_SHADER);
        const char* fsrc[2] = {DGFDefaultShaderGLES::kVersionPrefix, fs};
        glShaderSource(fsh, 2, fsrc, nullptr);
        glCompileShader(fsh);
        GLint vc = 0, fc = 0;
        glGetShaderiv(vsh, GL_COMPILE_STATUS, &vc);
        glGetShaderiv(fsh, GL_COMPILE_STATUS, &fc);
        glAttachShader(prog, vsh);
        glAttachShader(prog, fsh);
        glLinkProgram(prog);
        GLint linked = 0;
        glGetProgramiv(prog, GL_LINK_STATUS, &linked);
        if (vc && fc && linked) {
            linkOk++;
        } else {
            linkFail++;
            std::string why;
            if (!vc) why = "VS compile: " + infoLog(glGetShaderInfoLog, vsh, 400);
            else if (!fc) why = "FS compile: " + infoLog(glGetShaderInfoLog, fsh, 400);
            else why = "link: " + infoLog(glGetProgramInfoLog, prog, 400);
            distinctFailReasons.insert(why);
            if (linkFail <= 5) printf("[slot %u] FAIL: %s\n", i, why.c_str());
        }
        glDeleteShader(vsh);
        glDeleteShader(fsh);
        glDeleteProgram(prog);
    }

    printf("\n=== REAL GL COMPILE+LINK RESULT ===\n");
    printf("variant slots compiled+linked OK: %d / %u\n", linkOk, n);
    printf("variant slots failed:             %d\n", linkFail);
    if (!distinctFailReasons.empty()) {
        printf("distinct failure signatures:      %zu\n", distinctFailReasons.size());
        int shown = 0;
        for (const auto& s : distinctFailReasons) {
            if (shown++ >= 5) { printf("  ...\n"); break; }
            printf("  - %s\n", s.c_str());
        }
    }
    printf("RESULT: %s\n", linkFail == 0 ? "PASS (all variants build in real GL)" : "SEE FAILURES");
    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return linkFail == 0 ? 0 : 1;
}
