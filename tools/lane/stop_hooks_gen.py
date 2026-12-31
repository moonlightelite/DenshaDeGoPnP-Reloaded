#!/usr/bin/env python3
"""stop_hooks_gen.py - generate tools/lane/stop_hooks.h for stop_gate.c (audio / sound call logging in the ORIGINAL game).

Reads the thumb-2 prologue of every target function from the original ELF (default /code/dgtyp3zzzz.tar/dgf, md5 055c64ec..., the file the
RPi5 runs) with capstone and emits, per function, the displaced prologue (the first whole instructions covering >= 8 bytes) plus an assembly
entry stub. stop_gate.c patches the first 8 bytes of the function with `ldr.w pc,[pc,#0]; .word stub|1`; the stub logs (id, r0-r3, lr, logic
frame) through rg_audio_log() and continues in a per-hook trampoline that executes the displaced instructions and jumps back to
function + N. Instructions that read the PC or branch cannot be displaced as they are:
  * a branch / PC-relative instruction anywhere in the displaced bytes -> the function is skipped (reported as SKIP)
  * a `bl` that is the LAST displaced instruction (its return address is function + N >= function + 8, i.e. outside the patched bytes) is
    re-created in the trampoline as `movw/movt lr, <return>; ldr.w pc, <target>` (StationAnnounce 0x1e47e8 needs this)
The generated header carries the expected bytes; stop_gate.c compares them with the live image before it patches anything.

Usage: python3 -I tools/lane/stop_hooks_gen.py [ELF] > tools/lane/stop_hooks.h
"""
import sys
import capstone

ELF = sys.argv[1] if len(sys.argv) > 1 else '/code/dgtyp3zzzz.tar/dgf'
data = open(ELF, 'rb').read()


def va2off(va):
    if 0x8000 <= va < 0x4c5ff8:
        return va - 0x8000
    if 0x4ce000 <= va < 0x4ce000 + 0x151958:
        return va - 0x4ce000 + 0x4be000
    raise ValueError(hex(va))


# name -> address (Ghidra and Binary Ninja symbol addresses; see the evidence note)
TARGETS = [
    ('PcmPlay', 0x1a8ce8), ('PcmPlay2', 0x1a8d2c), ('PcmStop', 0x1a8db0), ('PcmPlayList', 0x1a8f90), ('PcmPause', 0x1a9178),
    ('PcmResume', 0x1a918c), ('PcmChangeVolume', 0x1a91a0), ('PcmSetVol', 0x1a915c), ('PcmSetMVol', 0x1a914c), ('PlayPcmVoice', 0x1a5e30),
    ('SePlay', 0x20185c), ('MytrainPlay', 0x20186c), ('MytrainPlayVol', 0x20187c), ('MytrainPlayVolLR', 0x2018a0),
    ('VoicePlay', 0x2018e8), ('VoicePlay2', 0x201928), ('BgmPlay', 0x201964), ('BgmStop', 0x201a20),
    ('on_seKankyo', 0x1e122c), ('fadeout_seKankyo', 0x1e1334), ('off_seKankyo', 0x1e134c),
    ('s_replayRunSe', 0x1df838), ('s_replayRunSeStop', 0x1dfba0), ('DenOffLight', 0x1b5ebc), ('DenOffLED', 0x1b5f1c),
    ('StationAnnounce', 0x1e47e8),
    ('PlayKanko', 0x1de88c), ('PlayKanko_StationStart', 0x1de8a0), ('PlayKanko_StartSignal', 0x1de984), ('PlayKanko_HeisokuSignal', 0x1de9a0),
    ('PlayKanko_JonaiSignal', 0x1de9f4), ('PlayKanko_Station', 0x1deafc), ('PlayKanko_StationMini', 0x1deca8), ('PlayKanko_Atc', 0x1ded1c),
    ('PlayKanko_SpeedLimit', 0x1ded30), ('PlayKanko_LongStop', 0x1def98), ('PlayKanko_LongStopNoPro', 0x1defb8),
    ('PlayKanko_LateStation', 0x1defdc), ('PlayKanko_Etc', 0x1deffc), ('stopKanko', 0x1df22c), ('EntryKankoList', 0x1df054),
    ('SeManVoiceKeyOn', 0x20b6b0), ('SeManVoiceKeyOff', 0x20ccb8), ('ALVoiceImp_Play', 0x2b3fd8), ('ALVoiceImp_Play0', 0x2b4070),
    ('ALVoiceImp_Pause', 0x2b3aac), ('ALVoiceImp_FadeOut', 0x2b3ac4),
    # ORDER PROBES (event-system study 2026-11-12, item 5): entry hooks of the per-tick chain; stop_gate.c logs, for a name starting with `P_`, the condition / lever words at the entry
    # (gc gcbk mmm notch brake dnoch dbrake hardbrk) so the order of GameCondition's copy, setNochBrake, ReadControl and ttTrainGo inside one tick can be read from audio.log
    ('P_ReadControl', 0x1b633c), ('P_setNochBrake', 0x200630), ('P_replayProc', 0x1ec794), ('P_mainMap', 0x1e7aac), ('P_ttTrainGo', 0x1b9960),
    ('P_commonMapFunc', 0x1e777c), ('P_controlAts', 0x1bd220), ('P_RendMap', 0x209784), ('P_ttDelayTask', 0x198e1c), ('P_checkPause', 0x1eb3fc),
]

md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
md.detail = True
BRANCH = ('b', 'bl', 'blx', 'bx', 'cbz', 'cbnz', 'tbb', 'tbh', 'adr')
CONDS = ('eq', 'ne', 'cs', 'cc', 'mi', 'pl', 'vs', 'vc', 'hi', 'ls', 'ge', 'lt', 'gt', 'le', 'hs', 'lo')


def unsafe(i):
    m = i.mnemonic.split('.')[0]
    if m in BRANCH or (m.startswith('b') and m[1:] in CONDS):
        return True
    ops = [o.strip() for o in i.op_str.replace('{', ',').replace('}', ',').replace('[', ',').replace(']', ',').split(',')]
    if 'pc' in ops and m not in ('push', 'pop'):
        return True
    if m.startswith('it'):
        return True
    return False


hooks = []
for name, addr in TARGETS:
    code = data[va2off(addr):va2off(addr) + 24]
    tot = 0
    ins = []
    for i in md.disasm(code, addr):
        ins.append(i)
        tot += i.size
        if tot >= 8:
            break
    n = tot
    last = ins[-1]
    blspecial = 0
    bltarget = 0
    lastm = last.mnemonic.split('.')[0]
    body = ins
    if lastm == 'bl' and len(ins) >= 1:
        # the bl is displaced by re-creating it; the return address is addr + n (>= addr + 8 since the loop stopped at tot >= 8)
        blspecial = 1
        bltarget = int(last.op_str.lstrip('#'), 0)
        body = ins[:-1]
    bad = [i for i in body if unsafe(i)]
    if bad:
        sys.stderr.write('SKIP %-26s %06x: %s\n' % (name, addr, '; '.join('%s %s' % (i.mnemonic, i.op_str) for i in bad)))
        continue
    sys.stderr.write('HOOK %-26s %06x N=%d%s: %s\n' % (name, addr, n, ' (bl re-created -> %x)' % bltarget if blspecial else '',
                                                        '; '.join('%s %s' % (i.mnemonic, i.op_str) for i in ins)))
    hooks.append((name, addr, n, blspecial, bltarget, data[va2off(addr):va2off(addr) + n]))

out = []
out.append('// stop_hooks.h - GENERATED by tools/lane/stop_hooks_gen.py from %s (do not edit)' % ELF)
out.append('// %d sound / announcement entry points of the original; see stop_gate.c for the patch/trampoline mechanism.' % len(hooks))
out.append('typedef struct { unsigned addr; unsigned nbytes; int blspecial; unsigned bltarget; unsigned char code[16]; const char* name; } HookDef;')
out.append('#define NH %d' % len(hooks))
out.append('static const HookDef HOOKS[NH] = {')
for name, addr, n, bs, bt, code in hooks:
    out.append('    {0x%x, %d, %d, 0x%x, {%s}, "%s"},' % (addr, n, bs, bt, ', '.join('0x%02x' % b for b in code + b'\0' * (16 - len(code))), name))
out.append('};')
out.append('unsigned rg_tramps[NH];')
out.append('void rg_audio_log(unsigned* regs, int id);')
for k in range(len(hooks)):
    out.append('__asm__(".text\\n.syntax unified\\n.thumb\\n.align 2\\n.global rg_h%d\\n.hidden rg_h%d\\n.thumb_func\\n.type rg_h%d, %%function\\n"' % (k, k, k))
    out.append('    "rg_h%d:\\n"' % k)
    out.append('    "    push {r0-r3, r12, lr}\\n"')
    out.append('    "    mov r0, sp\\n"')
    out.append('    "    vpush {d0-d7}\\n"')
    out.append('    "    movs r1, #%d\\n"' % k)
    out.append('    "    bl rg_audio_log\\n"')
    out.append('    "    vpop {d0-d7}\\n"')
    out.append('    "    pop {r0-r3, r12, lr}\\n"')
    out.append('    "    ldr r12, 1f\\n"')
    out.append('    "2:  add r12, pc\\n"')
    out.append('    "    ldr r12, [r12]\\n"')
    out.append('    "    bx r12\\n"')
    out.append('    "    .align 2\\n"')
    out.append('    "1:  .word (rg_tramps + %d) - (2b + 4)\\n");' % (4 * k))
out.append('extern void rg_h0(void);')
for k in range(1, len(hooks)):
    out.append('extern void rg_h%d(void);' % k)
out.append('static void (*const rg_hook_entries[NH])(void) = {')
for k in range(len(hooks)):
    out.append('    rg_h%d,' % k)
out.append('};')
print('\n'.join(out))
