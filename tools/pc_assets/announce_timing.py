#!/usr/bin/env python3
"""announce_timing.py - what a sound-length difference does to the reimplementation's announcement timing.

    announce_timing.py TREE ARM_DATA [--src REPO] [--csv OUT.csv]

The reimplementation's PCM machine (src/gamelogic/pcm_playlist.h, src/sound/pcm_voice.h) runs a station announcement as a playlist of
{Voice code, gap frames}; a voice is busy for ceil(samples * 60 / rate) frames of its decoded file (a chime code: BellCountFunc's count + 2, independent of the
file; src/sound/pcm_chime_tbl.h), the next entry starts 1 tick after the end flag, and the departure intro / door close wait for the list.  So the window of
a playlist is sum(voice frames) + sum(gaps) + one tick per hand-over.  This script computes that window for every playlist of src/gamelogic/announce_playlists.h
with the sounds of TREE and of the ARM Data, and lists the playlists (and the diagram / key records that use them) whose window differs.
Also: every Voice code that any playlist or chime table names and that is missing from either tree.
"""
import argparse
import csv
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sound_compare as S  # noqa: E402


def parse_playlists(path):
    txt = open(path, errors='replace').read()
    pls = {}
    for m in re.finditer(r'kAnnPl(\d+)\[\]\s*=\s*\{(.*?)\};', txt, re.S):
        pls[int(m.group(1))] = [(int(a), int(b)) for a, b in re.findall(r'\{\s*(-?\d+)\s*,\s*(-?\d+)\s*\}', m.group(2))]
    order = [int(x) for x in re.findall(r'\{kAnnPl(\d+),\s*\d+\}', txt)]
    recs = []
    for li in range(4):
        m = re.search(r'kAnnLine%d\[\]\s*=\s*\{(.*?)\};' % li, txt, re.S)
        if not m:
            continue
        for a in re.findall(r'\{\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*\{\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*\}\s*\}', m.group(1)):
            recs.append((li,) + tuple(int(x) for x in a))
    return pls, order, recs


def parse_chimes(path):
    ch = {}
    for m in re.finditer(r'\{(\d+),\s*(-?\d+),\s*"([^"]*)"\}', open(path).read()):
        ch[int(m.group(1))] = (int(m.group(2)), m.group(3))
    return ch


def parse_lectures(path):
    """The 151 lecture records (20 x int32): (id, pcm voice code, pcm timeout frames) of those that play a voice (src/gamelogic/lect_dat.h, rec[14] / rec[15])."""
    t = open(path).read()
    m = re.search(r'kLectDat\[kLectRecCount \* 20\] = \{(.*?)\n\};', t, re.S)
    vals = [int(x, 0) for x in re.findall(r'-?0x[0-9a-fA-F]+|-?\d+', re.sub(r'/\*.*?\*/|//[^\n]*', '', m.group(1)))]
    recs = [vals[i * 20:(i + 1) * 20] for i in range(len(vals) // 20)]
    return [(r[0], r[14], r[15]) for r in recs if r[14] >= 0]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('tree')
    ap.add_argument('arm')
    ap.add_argument('--src', default=os.path.join(HERE, '..', '..'))
    ap.add_argument('--csv')
    a = ap.parse_args()
    pls, order, recs = parse_playlists(os.path.join(a.src, 'src/gamelogic/announce_playlists.h'))
    chimes = parse_chimes(os.path.join(a.src, 'src/sound/pcm_chime_tbl.h'))
    cache = {}

    def frames(root, code):
        key = (root, code)
        if key in cache:
            return cache[key]
        if code in chimes:
            bell, f = chimes[code]
            if bell > 0:
                v = bell + 2
            else:
                p = os.path.join(root, f) if f else None
                r = S.analyse(p) if p and os.path.exists(p) else None
                v = S.frames(r['actual'], r['rate']) if r else 0
        else:
            p = os.path.join(root, 'Voice%04d.asn' % code)
            r = S.analyse(p) if os.path.exists(p) else None
            v = S.frames(r['actual'], r['rate']) if r and r['actual'] else 0
        cache[key] = v
        return v

    def window(root, pl):
        tot = 0
        for code, gap in pl:
            tot += frames(root, code) + max(gap, 0) + 1
        return tot

    rows = []
    for i, pl in sorted(pls.items()):
        wt, wa = window(a.tree, pl), window(a.arm, pl)
        miss_t = [c for c, _ in pl if c not in chimes and not os.path.exists(os.path.join(a.tree, 'Voice%04d.asn' % c))]
        miss_a = [c for c, _ in pl if c not in chimes and not os.path.exists(os.path.join(a.arm, 'Voice%04d.asn' % c))]
        per = [(c, frames(a.tree, c) - frames(a.arm, c)) for c, _ in pl]
        rows.append({'playlist': i, 'n': len(pl), 'win_tree': wt, 'win_arm': wa, 'diff': wt - wa, 'missing_tree': miss_t, 'missing_arm': miss_a, 'codes': ' '.join(str(c) for c, _ in pl),
                     'per_voice_diff': ' '.join('%d:%+d' % x for x in per if x[1])})
    used = {}
    for rec in recs:
        li, diag, key, p0, p1, p2 = rec
        for v, p in enumerate((p0, p1, p2)):
            if p >= 0 and p < len(order):
                used.setdefault(order[p], []).append((li, diag, key, v))
    nz = [r for r in rows if r['diff']]
    print('playlists: %d; window differs: %d; differs by more than 1 frame: %d; by more than 5: %d; largest %s'
          % (len(rows), len(nz), sum(1 for r in nz if abs(r['diff']) > 1), sum(1 for r in nz if abs(r['diff']) > 5),
             max((abs(r['diff']) for r in rows), default=0)))
    print('playlist entries naming a Voice file missing from the tree: %d; from the ARM Data: %d'
          % (sum(1 for r in rows if r['missing_tree']), sum(1 for r in rows if r['missing_arm'])))
    print('sum of per-playlist |diff| (frames): %d; mean |diff| %.2f frames' % (sum(abs(r['diff']) for r in rows), sum(abs(r['diff']) for r in rows) / max(1, len(rows))))
    print('\nplaylists with a window difference > 1 frame (playlist: window ARM -> tree, codes, per-voice differences; users = (line, diagram, key, variant 0/1/2)):')
    for r in sorted(nz, key=lambda r: -abs(r['diff'])):
        if abs(r['diff']) > 1:
            u = used.get(r['playlist'], [])
            print('  pl%-4d %5d -> %5d (%+d)  codes %s  [%s]  users %d: %s' % (r['playlist'], r['win_arm'], r['win_tree'], r['diff'], r['codes'], r['per_voice_diff'], len(u), u[:4]))
    # every other voice the simulation waits for: the lecture records (the voice plus pcm_timeout frames), the exact-stop voice 0x8a4, TITLE_CALL (0x81b)
    lec = parse_lectures(os.path.join(a.src, 'src/gamelogic/lect_dat.h'))
    print('\nlecture records with a voice: %d (distinct codes %d); the lecture window = voice frames + pcm_timeout' % (len(lec), len({c for _, c, _ in lec})))
    nlec = 0
    for rid, code, tmo in lec:
        d = frames(a.tree, code) - frames(a.arm, code)
        if d:
            nlec += 1
            print('  lecture %3d voice %d: ARM %d frames -> tree %d frames (%+d), timeout %d' % (rid, code, frames(a.arm, code), frames(a.tree, code), d, tmo))
        if not frames(a.tree, code) or not frames(a.arm, code):
            print('  lecture %3d voice %d: NO PLAYABLE FILE (tree %d, ARM %d frames)' % (rid, code, frames(a.tree, code), frames(a.arm, code)))
    print('  lecture voices whose frame count differs: %d' % nlec)
    used = {c for pl in pls.values() for c, _ in pl} | {c for _, c, _ in lec} | {0x8a4, 0x81b}
    alld = []
    for f in sorted(os.listdir(a.arm)):
        m = re.fullmatch(r'Voice(\d{4})\.asn', f)
        if m:
            c = int(m.group(1))
            d = frames(a.tree, c) - frames(a.arm, c)
            if d:
                alld.append((c, d, c in used))
    print('\nall Voice files whose 60 Hz frame count differs: %d (referenced by a playlist / lecture / fixed code: %d); differing by more than 1 frame: %s'
          % (len(alld), sum(1 for x in alld if x[2]), [(c, d, 'USED' if u else 'unreferenced by the tables') for c, d, u in alld if abs(d) > 1]))
    print('differing voices that a table references: %s' % [(c, d) for c, d, u in alld if u])
    if a.csv:
        with open(a.csv, 'w', newline='') as f:
            w = csv.DictWriter(f, list(rows[0].keys()))
            w.writeheader()
            w.writerows(rows)
    return 0


if __name__ == '__main__':
    sys.exit(main())
