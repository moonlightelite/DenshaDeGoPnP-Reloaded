// mac_hello.cpp - toolchain smoke test for the Mac lane: C++17 + SDL2 + OpenGL framework + OpenAL-soft link, and a
// GL 3.3 core context probe (hidden window, so no window opens on the console user's screen).
//   mac_hello            link/run check only (no window)
//   mac_hello gl         also create a hidden 3.3 core context, print the strings and read a cleared pixel back
#define GL_SILENCE_DEPRECATION 1
#include <SDL2/SDL.h>
#include <OpenGL/gl3.h>
#include <AL/al.h>
#include <AL/alc.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    std::vector<std::string> v{"c++17", "ok"};
    std::printf("hello %s %s, SDL %d.%d.%d\n", v[0].c_str(), v[1].c_str(), SDL_MAJOR_VERSION, SDL_MINOR_VERSION,
                SDL_PATCHLEVEL);
    ALCdevice* ad = alcOpenDevice(nullptr);
    std::printf("OpenAL default device: %s\n", ad ? "opened" : "none (expected on a headless ssh session)");
    if (ad) alcCloseDevice(ad);
    if (argc < 2 || std::strcmp(argv[1], "gl") != 0) return 0;
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { std::printf("SDL_Init failed: %s\n", SDL_GetError()); return 2; }
    std::printf("SDL video driver: %s\n", SDL_GetCurrentVideoDriver());
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    SDL_Window* w = SDL_CreateWindow("hello", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!w) { std::printf("SDL_CreateWindow failed: %s\n", SDL_GetError()); return 3; }
    SDL_GLContext c = SDL_GL_CreateContext(w);
    if (!c) { std::printf("SDL_GL_CreateContext failed: %s\n", SDL_GetError()); return 4; }
    std::printf("GL_VERSION  %s\nGL_RENDERER %s\nGL_VENDOR   %s\nGLSL        %s\n", (const char*)glGetString(GL_VERSION),
                (const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VENDOR),
                (const char*)glGetString(GL_SHADING_LANGUAGE_VERSION));
    glClearColor(0.25f, 0.5f, 0.75f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    unsigned char px[4] = {0, 0, 0, 0};
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    std::printf("cleared pixel %d %d %d %d (expect 64 128 191 255)\n", px[0], px[1], px[2], px[3]);
    SDL_GL_DeleteContext(c);
    SDL_DestroyWindow(w);
    SDL_Quit();
    return 0;
}
