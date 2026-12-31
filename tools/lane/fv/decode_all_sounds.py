import io, os, struct, subprocess, sys, wave
root = sys.argv[1]
n = ok = 0
bad = []
oggs = []
for f in sorted(os.listdir(root)):
    if not (f.endswith('.asn') or f.endswith('.wav')):
        continue
    n += 1
    b = open(os.path.join(root, f), 'rb').read()
    try:
        if b[:4] == b'ALSN':
            ver, flags, ch, bits, rate, pcm, l0, l1, poff = struct.unpack_from('<BBBBIIIII', b, 4)
            pay = b[0x20:]
            if pay[:4] == b'RIFF':
                w = wave.open(io.BytesIO(pay))
                assert w.getnchannels() == ch and w.getframerate() == rate and w.getsampwidth() * 8 == bits, 'header/payload format mismatch'
                assert w.getnframes() * ch * (bits // 8) == pcm, 'declared PCM size != payload size (%d vs %d)' % (pcm, w.getnframes() * ch * (bits // 8))
                w.readframes(w.getnframes())
            elif pay[:4] == b'OggS':
                oggs.append(f)
            else:
                raise AssertionError('payload is neither RIFF nor Ogg')
        else:
            w = wave.open(io.BytesIO(b))
            w.readframes(w.getnframes())
        ok += 1
    except Exception as e:
        bad.append((f, str(e)[:100]))
for f in oggs:
    b = open(os.path.join(root, f), 'rb').read()[0x20:]
    r = subprocess.run(['ffmpeg', '-v', 'error', '-i', 'pipe:0', '-f', 'null', '-'], input=b, capture_output=True)
    if r.returncode != 0 or r.stderr.strip():
        bad.append((f, 'ffmpeg: ' + r.stderr.decode()[:100]))
    else:
        ok += 1
print('%s: %d sound files, %d decode and match their ALSN header (%d Ogg payloads checked with ffmpeg), %d failures' % (root, n, ok, len(oggs), len(bad)))
for x in bad[:10]:
    print('  FAIL', x)
