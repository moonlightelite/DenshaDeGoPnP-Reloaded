// stop_hooktest_hooks.h - hand-made hook table for tools/lane/stop_hooktest.c (same stub/trampoline shapes as the generated stop_hooks.h)
typedef struct { unsigned addr; unsigned nbytes; int blspecial; unsigned bltarget; unsigned char code[16]; const char* name; } HookDef;
#define NH 3
static HookDef HOOKS[NH] = { {0, 10, 0, 0, {0}, "t_plain"}, {0, 8, 1, 0, {0}, "t_bl"}, {0, 8, 0, 0, {0}, "t_float"} };
unsigned rg_tramps[NH];
void rg_audio_log(unsigned* regs, int id);
#define HOOKSTUB(K, OFF) \
__asm__(".text\n.syntax unified\n.thumb\n.align 2\n.global rg_h" #K "\n.hidden rg_h" #K "\n.thumb_func\n.type rg_h" #K ", %function\n" \
    "rg_h" #K ":\n" \
    "    push {r0-r3, r12, lr}\n" \
    "    mov r0, sp\n" \
    "    vpush {d0-d7}\n" \
    "    movs r1, #" #K "\n" \
    "    bl rg_audio_log\n" \
    "    vpop {d0-d7}\n" \
    "    pop {r0-r3, r12, lr}\n" \
    "    ldr r12, 1f\n" \
    "2:  add r12, pc\n" \
    "    ldr r12, [r12]\n" \
    "    bx r12\n" \
    "    .align 2\n" \
    "1:  .word (rg_tramps + " #OFF ") - (2b + 4)\n");
HOOKSTUB(0, 0)
HOOKSTUB(1, 4)
HOOKSTUB(2, 8)
extern void rg_h0(void);
extern void rg_h1(void);
extern void rg_h2(void);
static void (*const rg_hook_entries[NH])(void) = { rg_h0, rg_h1, rg_h2 };
