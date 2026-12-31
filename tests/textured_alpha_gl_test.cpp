// Run on the implementation host with DISPLAY=:0; never on the dev host.
#define GL_GLEXT_PROTOTYPES
#include <SDL2/SDL.h>
#include <SDL2/SDL_opengl.h>
#include "../src/render/textured_fragment_shader.h"
#include <cmath>
#include <cstdio>

static GLuint compile(GLenum kind, const char* body) {
    GLuint shader = glCreateShader(kind);
    const char* parts[] = {"#version 330 core\n", body};
    glShaderSource(shader, 2, parts, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        std::fprintf(stderr, "%s\n", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

int main() {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) return 2;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_Window* window = SDL_CreateWindow("texture-alpha-regression", 0, 0, 16, 16,
                                          SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    SDL_GLContext context = window ? SDL_GL_CreateContext(window) : nullptr;
    if (!context) {
        std::fprintf(stderr, "No GL context: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 2;
    }
    GLuint vs = compile(GL_VERTEX_SHADER, R"GLSL(
out vec2 vTexCoord;
out float vFog;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
    vTexCoord = vec2(0.5);
    vFog = 0.0;
})GLSL");
    GLuint fs = compile(GL_FRAGMENT_SHADER, dgf::kTexturedFragmentShader);
    GLuint program = glCreateProgram();
    if (vs) glAttachShader(program, vs);
    if (fs) glAttachShader(program, fs);
    glLinkProgram(program);
    GLint linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    int failures = 0;
    if (!vs || !fs || !linked) {
        std::fprintf(stderr, "Shader program did not link\n");
        failures = 1;
    } else {
        glUseProgram(program);
        glUniform1i(glGetUniformLocation(program, "uTex"), 0);
        // The world-mask threshold and mask-as-alpha switch (GLSL ES has no
        // uniform initialisers): the renderer's defaults.
        glUniform1f(glGetUniformLocation(program, "uAlphaRef"), 0.5f);
        glUniform1f(glGetUniformLocation(program, "uMaskAlpha"), 0.0f);
        GLuint vao, texture;
        glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glViewport(0, 0, 16, 16);
        glDisable(GL_DITHER);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        struct Case { const char* name; unsigned char alpha; float tint; };
        const Case cases[] = {{"transparent texture", 0, 1},
                              {"transparent tint", 255, 0},
                              {"texture and tint product", 128, 0.5f},
                              {"opaque texture", 255, 1}};
        for (const auto& test : cases) {
            const unsigned char texel[] = {255, 0, 0, test.alpha};
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA,
                         GL_UNSIGNED_BYTE, texel);
            glClearColor(0, 0, 1, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            glUniform4f(glGetUniformLocation(program, "uColor"), 1, 1, 1, test.tint);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            unsigned char pixel[4] = {};
            glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
            const float red = test.alpha * test.tint;
            const bool pass = std::abs(pixel[0] - red) <= 2 && pixel[1] <= 2 &&
                              std::abs(pixel[2] - (255 - red)) <= 2;
            std::printf("%s: %s pixel=(%u,%u,%u)\n", pass ? "PASS" : "FAIL",
                        test.name, pixel[0], pixel[1], pixel[2]);
            if (!pass) ++failures;
        }
        if (glGetError() != GL_NO_ERROR) ++failures;
        glDeleteTextures(1, &texture);
        glDeleteVertexArrays(1, &vao);
    }
    glDeleteProgram(program);
    if (vs) glDeleteShader(vs);
    if (fs) glDeleteShader(fs);
    SDL_GL_DeleteContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return failures ? 1 : 0;
}
