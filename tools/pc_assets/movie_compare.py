#!/usr/bin/env python3
"""movie_compare.py - ffprobe every *.mp4 of a built Data tree against the ARM Data: codec, resolution, frame rate, frame count, duration, audio tracks.

    movie_compare.py TREE ARM_DATA [--csv OUT.csv] [--count-frames]

Per movie name: video codec / profile / size / fps / nb_frames (container value; --count-frames decodes the packets of the video stream with ffprobe -count_packets)
and duration, the audio streams (codec, rate, channels), file size, and the md5 equality of the two files.  Needs ffprobe on PATH.
"""
import argparse
import csv
import hashlib
import json
import os
import subprocess
import sys


def probe(path, count):
    cmd = ['ffprobe', '-v', 'error', '-print_format', 'json', '-show_streams', '-show_format']
    if count:
        cmd += ['-count_packets']
    r = subprocess.run(cmd + [path], capture_output=True, text=True)
    if r.returncode != 0:
        return {'error': r.stderr.strip()[:200]}
    j = json.loads(r.stdout)
    v = [s for s in j.get('streams', []) if s.get('codec_type') == 'video']
    au = [s for s in j.get('streams', []) if s.get('codec_type') == 'audio']
    o = {'size': int(j['format'].get('size', 0)), 'dur': float(j['format'].get('duration', 0) or 0), 'nstreams': len(j.get('streams', []))}
    if v:
        s = v[0]
        o.update(vcodec=s.get('codec_name'), profile=s.get('profile'), w=s.get('width'), h=s.get('height'), fps=s.get('avg_frame_rate'), pix=s.get('pix_fmt'),
                 nb=s.get('nb_frames'), vdur=s.get('duration'), packets=s.get('nb_read_packets'))
    o['audio'] = ';'.join('%s/%s/%s' % (s.get('codec_name'), s.get('sample_rate'), s.get('channels')) for s in au)
    return o


def md5(p):
    h = hashlib.md5()
    with open(p, 'rb') as f:
        for c in iter(lambda: f.read(1 << 22), b''):
            h.update(c)
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('tree')
    ap.add_argument('arm')
    ap.add_argument('--csv')
    ap.add_argument('--count-frames', action='store_true')
    a = ap.parse_args()
    names = lambda r: {f for f in os.listdir(r) if f.endswith('.mp4')}
    T, A = names(a.tree), names(a.arm)
    print('mp4: tree %d, ARM %d, only tree %s, only ARM %s' % (len(T), len(A), sorted(T - A), sorted(A - T)))
    rows = []
    for n in sorted(T & A):
        pt, pa = probe(os.path.join(a.tree, n), a.count_frames), probe(os.path.join(a.arm, n), a.count_frames)
        same = md5(os.path.join(a.tree, n)) == md5(os.path.join(a.arm, n))
        keys = ('vcodec', 'profile', 'w', 'h', 'fps', 'pix', 'nb', 'packets', 'audio')
        diff = [k for k in keys if pt.get(k) != pa.get(k)]
        ddur = (pt.get('dur', 0) - pa.get('dur', 0))
        rows.append({'name': n, 'identical': same, 'diff_fields': ','.join(diff), 'dur_t': pt.get('dur'), 'dur_a': pa.get('dur'), 'ddur': round(ddur, 3),
                     **{'t_' + k: pt.get(k) for k in ('vcodec', 'profile', 'w', 'h', 'fps', 'nb', 'packets', 'audio', 'size')},
                     **{'a_' + k: pa.get(k) for k in ('vcodec', 'profile', 'w', 'h', 'fps', 'nb', 'packets', 'audio', 'size')}})
        print('%-26s %s  tree %s %sx%s %s fps nb=%s pk=%s dur=%.2f [%s] | ARM %s %sx%s %s fps nb=%s pk=%s dur=%.2f [%s]  diff: %s' % (
            n, 'IDENT' if same else 'differs', pt.get('vcodec'), pt.get('w'), pt.get('h'), pt.get('fps'), pt.get('nb'), pt.get('packets'), pt.get('dur', 0), pt.get('audio'),
            pa.get('vcodec'), pa.get('w'), pa.get('h'), pa.get('fps'), pa.get('nb'), pa.get('packets'), pa.get('dur', 0), pa.get('audio'), ','.join(diff) or '-'))
    if a.csv and rows:
        with open(a.csv, 'w', newline='') as f:
            w = csv.DictWriter(f, list(rows[0].keys()))
            w.writeheader()
            w.writerows(rows)
    print('identical files: %d of %d; with a differing field: %d' % (sum(r['identical'] for r in rows), len(rows), sum(1 for r in rows if r['diff_fields'])))
    return 0


if __name__ == '__main__':
    sys.exit(main())
