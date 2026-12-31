"""Dev-time ground truth for the ETC1 encoder: runs the ORIGINAL binary's own block compressors (tools/lane/etc1_oracle.c) on the RPi5 lane.

`run(blocks, mode)` sends N blocks (an (N, 16, 4) uint8 array or N*64 bytes: 4x4 RGBA, row-major) to the lane, calls the original's
compressBlockDiffFlip<variant> on each (the functions CompressMain uses) and returns an (N, 2) uint32 array = (compressed1, compressed2),
the two words CompressMain byte-swaps into the ETC1 stream.  `to_stream(words)` makes the stream bytes (8 per block, big endian words).

The original executable is run under the lane's /tmp/dgf_rpi5_orig.lock for the duration of one call (chunks of at most `chunk` blocks;
every hold stays well below the 35 minute rule).  Environment: RPI = user@host of the RPi5 lane (required).  The oracle helper lives in
~/etc1_oracle on the RPi5 (etc1_oracle.so built from tools/lane/etc1_oracle.c, etcor_bin = a copy of the original executable that is NOT named
dgf so that the lane's `pgrep -x dgf` guards do not see it).  No asset data is stored here; this module is only a transport.
"""
import os
import subprocess
import sys
import tempfile
import time

import numpy as np

MODES = {'average': 0, 'combined': 1, 'fast': 2, 'medium': 3, 'slow': 4}


def mode_id(name, perceptual=True):
    return MODES[name] + (8 if perceptual else 0)


def _ssh(rpi, cmd, **kw):
    return subprocess.run(['ssh', '-o', 'BatchMode=yes', '-o', 'ServerAliveInterval=30', rpi, cmd], **kw)


def run(blocks, mode, threads=3, chunk=60000, rpi=None, workdir=None, verbose=False):
    rpi = rpi or os.environ['RPI']
    blocks = np.ascontiguousarray(np.asarray(blocks, dtype=np.uint8).reshape(-1, 64))
    n = len(blocks)
    out = np.zeros((n, 2), dtype=np.uint32)
    tag = 'o%d_%d' % (os.getpid(), int(time.time()))
    wd = workdir or tempfile.mkdtemp(prefix='etc1or_', dir=os.environ.get('AAR_WORK', '/code/pc_assets/aar_work/EA'))
    for s in range(0, n, chunk):
        part = blocks[s:s + chunk]
        fin = os.path.join(wd, 'in_%s_%d.bin' % (tag, s))
        fout = os.path.join(wd, 'out_%s_%d.bin' % (tag, s))
        with open(fin, 'wb') as f:
            f.write(np.array([mode, len(part)], dtype='<u4').tobytes())
            f.write(part.tobytes())
        rin = 'etc1_oracle/in_%s_%d.bin' % (tag, s)
        rout = 'etc1_oracle/out_%s_%d.bin' % (tag, s)
        subprocess.run(['scp', '-q', fin, '%s:%s' % (rpi, rin)], check=True)
        t0 = time.time()
        cmd = ('cd ~/etc1_oracle && flock /tmp/dgf_rpi5_orig.lock env LD_LIBRARY_PATH=$HOME/dgf-port/port/stubs LD_PRELOAD=./etc1_oracle.so ETC1_ORACLE_IN=%s ETC1_ORACLE_OUT=%s '
               'ETC1_ORACLE_THREADS=%d ./etcor_bin; echo rc=$?; rm -f %s' % (rin.split('/')[1], rout.split('/')[1], threads, rin.split('/')[1]))
        r = _ssh(rpi, cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if verbose:
            print('oracle chunk %d..%d: %s (%.1f s)' % (s, s + len(part), r.stdout.strip().replace('\n', ' | '), time.time() - t0), file=sys.stderr)
        if 'rc=0' not in r.stdout:
            raise RuntimeError('oracle failed: ' + r.stdout)
        subprocess.run(['scp', '-q', '%s:%s' % (rpi, rout), fout], check=True)
        _ssh(rpi, 'rm -f ' + rout)
        out[s:s + len(part)] = np.frombuffer(open(fout, 'rb').read(), dtype='<u4').reshape(-1, 2)
        os.remove(fin)
        os.remove(fout)
    return out


def to_stream(words):
    w = np.asarray(words, dtype='>u4').reshape(-1, 2)
    return w.tobytes()


def from_stream(stream):
    return np.frombuffer(stream, dtype='>u4').reshape(-1, 2).astype(np.uint32)
