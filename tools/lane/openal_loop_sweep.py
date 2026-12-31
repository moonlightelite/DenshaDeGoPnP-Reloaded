#!/usr/bin/env python3
import itertools, os, random, subprocess, sys

# usage: openal_loop_sweep.py LIBDIR INCDIR [equal|sweep|both]   LIBDIR holds libopenal.so (a native OpenAL Soft build, e.g. 1.24.3),
# INCDIR the AL/ headers. Native Linux only: it renders through ALC_SOFT_loopback, no game and no audio device.
B = sys.argv[1]
INC = sys.argv[2]
env = dict(os.environ, ALSOFT_DRIVERS='null', LD_LIBRARY_PATH=B)
S = os.path.dirname(os.path.abspath(__file__))
subprocess.check_call(['g++', '-O1', '-g', '-I' + INC, '-o', B + '/loopq', S + '/openal_loop_check.cpp', '-L' + B, '-lopenal', '-Wl,-rpath,' + B])

def run(mode, ls, le, sr, dr, pitch, chunk, renders, frames=None):
    a = [B + '/loopq', mode, str(ls), str(le), str(sr), str(dr), '%.4f' % pitch, str(chunk), str(renders)]
    if frames: a.append(str(frames))
    try:
        p = subprocess.run(a, env=env, capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired:
        return 'TIMEOUT'
    if p.returncode != 0:
        return 'CRASH rc=%d' % p.returncode
    return p.stdout.strip()

# real loop regions (ALSN headers): (name, loopStart, loopEnd, rate)
real = [('Se0031', 476, 17500, 7993), ('Se0030', 140, 6132, 12994), ('Se0036', 420, 10304, 12993), ('SeTrain06143', 3000, 22320, 44012),
        ('SeTrain06153', 2500, 34543, 44100), ('SeTrain06135', 1800, 27969, 44100)]
mode = sys.argv[3] if len(sys.argv) > 3 else 'both'
if mode in ('equal', 'both'):
    # 1. equivalence at a safe (single pass) pitch: the queue scheme must be bit-identical to the static loop-point scheme
    bad = 0
    for (n, ls, le, sr) in real:
        for pitch in (0.7, 0.9, 1.0):
            for chunk in (970, 617, 441):
                a = run('static', ls, le, sr, 44100, pitch, chunk, 700)
                b = run('queue', ls, le, sr, 44100, pitch, chunk, 700)
                same = a.split()[1:2] == b.split()[1:2] and a.startswith('ok')
                if not same:
                    bad += 1
                    print('DIFF', n, pitch, chunk, a, b)
    print('equivalence mismatches:', bad)
if mode in ('sweep', 'both'):
    random.seed(7)
    stats = {'static': [0, 0], 'queue': [0, 0], 'qloop': [0, 0]}
    cfgs = []
    for (n, ls, le, sr) in real:
        for pitch in (1.3, 1.6, 2.0, 2.2, 2.46):
            cfgs.append((ls, le, sr, 44100, pitch, 970))
            cfgs.append((0, le, sr, 44100, pitch, 970))
    for i in range(60):
        le = random.randint(2000, 30000)
        ls = random.randint(0, le // 4)
        cfgs.append((ls, le, random.choice((7993, 12994, 22050, 44012, 44100, 48000)), random.choice((44100, 48000)), random.uniform(1.0, 2.6), random.choice((970, 1024, 617, 441))))
    for (ls, le, sr, dr, pitch, chunk) in cfgs:
        for m in ('static', 'queue', 'qloop'):
            if m == 'qloop' and ls != 0:
                continue
            r = run(m, ls, le, sr, dr, pitch, chunk, 2500)
            stats[m][0] += 1
            if not r.startswith('ok') or (m != 'static' and not r.endswith('0x1012')):
                stats[m][1] += 1
                if m != 'static':
                    print('FAIL', m, ls, le, sr, dr, '%.3f' % pitch, chunk, r)
    print('runs/failures per mode:', stats)
