// stop_hooktest.c - self-test of the audio hook mechanism of stop_gate.c (stub, trampoline, displaced prologue, bl re-creation, VFP registers).
// Builds stop_gate.c into a plain executable (RG_TEST) with three synthetic target functions whose prologues have the shapes of the real targets
//   t_plain  push {r4,r5,lr}; movw r4; movt r4 (10 bytes, like PcmPlay)       t_bl  push {r3-r7,lr}; mov r7,r0; bl helper (8 bytes incl. bl, like StationAnnounce)
//   t_float  movw r3; movt r3 (8 bytes, a float argument in s0)
// and checks the results and the audio.log lines. Run on the RPi5 (armhf), from a directory that holds stop_gate.c, stop_hooks.h and this file:
//   gcc -O1 -Wall -march=armv7-a+fp -mthumb -no-pie -DRG_TEST -DSTOP_HOOKS_H='"stop_hooktest_hooks.h"' -o hooktest stop_hooktest.c -ldl
//   mkdir -p /dev/shm/ht && RGATE_DIR=/dev/shm/ht ./hooktest && cat /dev/shm/ht/audio.log
#include "stop_gate.c"

__asm__(
    ".text\n.syntax unified\n.thumb\n.align 2\n.global t_plain\n.thumb_func\n.type t_plain, %function\n"
    "t_plain:\n"
    "    push {r4, r5, lr}\n"
    "    movw r4, #0x1234\n"
    "    movt r4, #0x1\n"
    "    add r0, r0, r1\n"
    "    add r0, r0, r2\n"
    "    add r0, r0, r3\n"
    "    add r0, r0, r4\n"
    "    pop {r4, r5, pc}\n"
    ".align 2\n.global t_helper\n.thumb_func\n.type t_helper, %function\n"
    "t_helper:\n"
    "    add r0, r0, r0\n"
    "    bx lr\n"
    ".align 2\n.global t_bl\n.thumb_func\n.type t_bl, %function\n"
    "t_bl:\n"
    "    push {r3, r4, r5, r6, r7, lr}\n"
    "    mov r7, r0\n"
    "    bl t_helper\n"
    "    add r0, r0, r7\n"
    "    pop {r3, r4, r5, r6, r7, pc}\n"
    ".align 2\n.global t_float\n.thumb_func\n.type t_float, %function\n"
    "t_float:\n"
    "    movw r3, #0xabcd\n"
    "    movt r3, #0x0\n"
    "    vadd.f32 s0, s0, s0\n"
    "    vmov s1, r3\n"
    "    bx lr\n"
    ".align 4\n");
extern unsigned t_plain(unsigned, unsigned, unsigned, unsigned);
extern unsigned t_bl(unsigned);
extern float t_float(float);
extern void t_helper(void);

int main(void) {
    init_once();
    printf("g_off=%d audio_fd=%d\n", g_off, g_audio_fd);
    HOOKS[0].addr = (unsigned)(uintptr_t)t_plain & ~1u;
    HOOKS[1].addr = (unsigned)(uintptr_t)t_bl & ~1u;
    HOOKS[1].bltarget = (unsigned)(uintptr_t)t_helper & ~1u;
    HOOKS[2].addr = (unsigned)(uintptr_t)t_float & ~1u;
    for (int i = 0; i < NH; ++i) memcpy(HOOKS[i].code, (void*)(uintptr_t)HOOKS[i].addr, HOOKS[i].nbytes);
    unsigned a = t_plain(1, 2, 3, 4), b = t_bl(5);
    float c = t_float(1.5f);
    printf("before: plain %x (want %x) bl %u (want 15) float %g (want 3)\n", a, 10u + 0x11234u, b, c);
    install_audio_hooks();
    g_L = 7;
    a = t_plain(1, 2, 3, 4); b = t_bl(5); c = t_float(1.5f);
    printf("after:  plain %x (want %x) bl %u (want 15) float %g (want 3)\n", a, 10u + 0x11234u, b, c);
    int ok = a == 10u + 0x11234u && b == 15 && c == 3.0f;
    printf("%s\n", ok ? "HOOKTEST OK" : "HOOKTEST FAIL");
    return ok ? 0 : 1;
}
