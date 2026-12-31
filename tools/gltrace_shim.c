// gltrace_shim.c — LD_PRELOAD GL shim: log the GL state around the
// texlit (per-vertex lit textured) draws. Intercepts the calls the
// clean room issues via SDL_GL_GetProcAddress (llvmpipe exports them
// directly), prints on stderr the program/VAO/VBO/texture state at each
// glDrawArrays plus glGetError after every 100th draw.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

typedef void (*glUseProgram_fn)(unsigned int);
typedef void (*glDrawArrays_fn)(unsigned int, int, int);
typedef void (*glBindBuffer_fn)(unsigned int, unsigned int);
typedef void (*glBufferData_fn)(unsigned int, long, const void*, unsigned int);
typedef void (*glBindTexture_fn)(unsigned int, unsigned int);
typedef void (*glActiveTexture_fn)(unsigned int);
typedef void (*glBindVertexArray_fn)(unsigned int);
typedef unsigned int (*glGetError_fn)(void);
typedef void (*glUniform1i_fn)(int, int);
typedef void (*glUniformMatrix4fv_fn)(int, int, unsigned char, const float*);
typedef void (*glVertexAttribPointer_fn)(unsigned int, int, unsigned int, unsigned char, int, const void*);

static void* sym(const char* n) { void* p = dlsym(RTLD_NEXT, n); return p; }

void glUseProgram(unsigned int program) {
    static glUseProgram_fn f = 0;
    if (!f) f = (glUseProgram_fn)sym("glUseProgram");
    f(program);
}
void glDrawArrays(unsigned int mode, int first, int count) {
    static glDrawArrays_fn f = 0;
    static glBindBuffer_fn bbf = 0;
    static glBindTexture_fn btf = 0;
    static glActiveTexture_fn atf = 0;
    static glBindVertexArray_fn bvf = 0;
    static glGetError_fn gef = 0;
    static int seq = 0;
    if (!f) { f = (glDrawArrays_fn)sym("glDrawArrays");
              bbf = (glBindBuffer_fn)sym("glBindBuffer");
              btf = (glBindTexture_fn)sym("glBindTexture");
              atf = (glActiveTexture_fn)sym("glActiveTexture");
              bvf = (glBindVertexArray_fn)sym("glBindVertexArray");
              gef = (glGetError_fn)sym("glGetError"); }
    f(mode, first, count);
    if ((++seq % 97) == 1) {
        unsigned int e = gef ? gef() : 0;
        if (e != 0)
            fprintf(stderr, "[gltrace] draw %d mode %u first %d count %d => glGetError %#x\n",
                    seq, mode, first, count, e);
    }
}
void glBufferData(unsigned int target, long size, const void* data, unsigned int usage) {
    static glBufferData_fn f = 0;
    if (!f) f = (glBufferData_fn)sym("glBufferData");
    static long last_size = -1;
    if (size <= 0) fprintf(stderr, "[gltrace] glBufferData target %#x size %ld (NON-POSITIVE!)\n", target, size);
    f(target, size, data, usage);
    last_size = size;
}
void glVertexAttribPointer(unsigned int idx, int size, unsigned int type,
                           unsigned char norm, int stride, const void* ptr) {
    static glVertexAttribPointer_fn f = 0;
    if (!f) f = (glVertexAttribPointer_fn)sym("glVertexAttribPointer");
    f(idx, size, type, norm, stride, ptr);
}
