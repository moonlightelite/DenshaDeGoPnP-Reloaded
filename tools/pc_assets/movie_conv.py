"""Movies: PC `.pss` (MPEG-1 video + MP2 audio, PS2 resolution) -> ARM `.mp4` (+ `.asn` audio track).

The ARM build ships each movie as a video-only H.264 mp4 plus a separate `.asn`
(ALSN, 48 kHz stereo) holding the sound.  The PC release has the same movies as
MPEG program streams (320x448 fields at 59.94 Hz, 48 kHz MP2).  The conversion
needs `ffmpeg` (MPEG-1/MP2 decoding and H.264 encoding are not available in the
standard library); without it the movie classes are reported as missing so that
`--fallback-arm-data` can fill them.

The picture is the PC movie scaled to the ARM file's size (640x480 for the
ending movies; pillar-boxed 4:3 in 1280x720 for the two opening movies), at
29.97 fps; it cannot be bit-identical to the ARM files, which were mastered
separately.  The sound tracks (`asn.movie`) are made by audio_conv.
"""

import functools
import hashlib
import os
import shutil
import subprocess
import tempfile

CLASSES = {
    'video.mp4': 'movies (ARM: H.264 mp4, no audio track)',
}

# ARM file stem -> (PC pss stem, width, height)   (sizes read from the ARM files' stream headers)
MOVIES = {
    'East_OP_Take2_1280': ('East_OP', 1280, 720),
    'WestOP_Take2_1280': ('West_OP', 1280, 720),
    'ED_103_1': ('ED_103_1', 640, 480), 'ED_103_2': ('ED_103_2', 640, 480),
    'ED_103E': ('ED_103E', 640, 480), 'ED_201205': ('ED_201205', 640, 480),
    'ED_201E': ('ED_201E', 640, 480), 'ED_205E': ('ED_205E', 640, 480),
    'ED_221': ('ED_221', 640, 480), 'ED_221loop': ('ED_221loop', 640, 480),
    'ED_223_0': ('ED_223_0', 640, 480), 'ED_223_2000': ('ED_223_2000', 640, 480),
    'ED_485': ('ED_485', 640, 480), 'ED_583': ('ED_583', 640, 480),
    'ED_681683': ('ED_681683', 640, 480), 'ED_DC181': ('ED_DC181', 640, 480),
    'ED_E231_500_2': ('ED_E231_500', 640, 480), 'ED_E257': ('ED_E257', 640, 480),
    'ED_E351': ('ED_E351', 640, 480), 'ED_eastexp': ('ED_EASTEXP', 640, 480),
    'ED_eastlocal': ('ED_eastlocal', 640, 480), 'ED_EF66': ('ED_EF66', 640, 480),
    'ED_EF81': ('ED_EF81', 640, 480),
}


def _ffmpeg():
    return shutil.which('ffmpeg')


def _pss_path(ctx, stem):
    rel = 'cddata/dengo/Movie/%s.pss' % stem
    return rel if ctx.pc_has(rel) else None


def _video(stem, w, h, ctx, out_rel=None):
    rel = _pss_path(ctx, MOVIES[stem][0])
    src = ctx.pc_path(rel)
    tmpdir = tempfile.mkdtemp(prefix='pcmov_', dir=getattr(ctx, 'work', None))
    dst = os.path.join(tmpdir, 'o.mp4')
    try:
        if w * 9 == h * 16:      # 16:9 target: the 4:3 picture pillar-boxed
            inner = int(h * 4 / 3) // 2 * 2
            vf = 'scale=%d:%d:flags=lanczos,pad=%d:%d:(ow-iw)/2:0:black,setsar=1' % (inner, h, w, h)
        else:
            vf = 'scale=%d:%d:flags=lanczos,setsar=1' % (w, h)
        cmd = [_ffmpeg(), '-v', 'error', '-nostdin', '-y', '-i', src, '-an', '-vf', vf,
               '-r', '30000/1001', '-c:v', 'libx264', '-preset', 'medium', '-crf', '20',
               '-pix_fmt', 'yuv420p', '-profile:v', 'high', '-threads', '1',
               '-map_metadata', '-1', '-fflags', '+bitexact', '-flags:v', '+bitexact',
               '-movflags', '+faststart', dst]
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if p.returncode != 0:
            raise RuntimeError('ffmpeg: ' + p.stderr.decode('utf-8', 'replace')[:300])
        with open(dst, 'rb') as f:
            data = f.read()
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)
    return data, {'note': 'x264 from the PC MPEG-1 movie, scaled %dx%d' % (w, h)}


def build_jobs(ctx):
    from jobs import Job
    jobs = []
    if not _ffmpeg():
        ctx.log('note: ffmpeg not found - the movie classes (video.mp4, asn.movie) are not converted')
        return jobs
    for stem, (pss, w, h) in sorted(MOVIES.items()):
        if _pss_path(ctx, pss) is None:
            continue
        src = ['cddata/dengo/Movie/%s.pss' % pss]
        out = stem + '.mp4'
        if out in ctx.arm_manifest:
            jobs.append(Job(out, 'video.mp4', src, functools.partial(_video, stem, w, h), exact=False))
    return jobs
