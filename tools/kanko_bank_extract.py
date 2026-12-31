#!/usr/bin/env python3
"""Analyse the shipped kanko chime bank (cddata/se/kankoN_{line}.dat).

The ALLZ-wrapped DAT holds one contiguous segment chain. After the
0x20-byte header the buffer is a run of 16-byte rows
{start u32, size u32, aux u32, 0x12FE54 u32} where every row's `start`
equals the previous row's start+size (a chain, not a table) and the 4th
word is the constant 0x12FE54 (the SE engine's heap anchor, same in
every kanko container). The chain ends at a 0xffffffff terminator.

Codec status (corrected 2026-08-13):
- Partition 0 (the first big row) contains the DAT header + the row
  table itself, NOT audio: its byte histogram recreates the table's own
  fields (aux 918, sizes 48, the 0x12FE54 anchor tail read as int16
  -428), which previously read as a "hard-quantized codec".
- The real partitions (1+) have H8 ~6.5, broadband spectra at any
  candidate rate (44.1/22.05/11.025 kHz), no adjacent-byte smoothing
  (<=16-byte diffs ~15%), no DPCM delta structure, no Ogg/VAG/RIFF
  magic. The codec is unknown and not recoverable from the corpus
  alone; audible chimes remain on the V6 Voice-path stand-in.

Usage: kanko_bank_extract.py <kankoN_line.dat> <outdir>
  writes segment_%03d.wav (44.1 kHz mono 16-bit raw-stream reads) for
  big rows, segment_%03d_TABLE.wav for partition 0, and kanko_bank.txt
  (the row census). The WAVs are analysis artifacts, not decoded audio.
"""
import os
import struct
import sys
import importlib.util

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
spec = importlib.util.spec_from_file_location(
    "allz", "$HOME/code/dgtyp3zzzz.tar/tools_allz_decode_prototype.py")
allz = importlib.util.module_from_spec(spec)
spec.loader.exec_module(allz)

RATE = 44100


def write_wav(path, pcm):
    import wave
    n = len(pcm) // 2
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(pcm[: n * 2])


def main():
    src, outdir = sys.argv[1], sys.argv[2]
    os.makedirs(outdir, exist_ok=True)
    raw = open(src, "rb").read()
    out, *_ = allz.allz_decompress(raw)
    assert out[:3] == b"DAT", "not a DAT container"
    rows = []
    i = 0x20
    expected = None
    while i + 16 <= len(out):
        a, b, c, e = struct.unpack("<4I", out[i : i + 16])
        if a == 0xFFFFFFFF and b == 0:
            # terminator row (the 0xffffffff tail; keep it as a sentinel)
            rows.append((a, b, c))
            break
        if e != 0x12FE54:
            break
        if expected is not None and a != expected:
            print(f"chain break at row {len(rows)}: {a:#x} != {expected:#x}")
            break
        rows.append((a, b, c))
        expected = a + b
        i += 16
    big = [r for r in rows if r[1] >= 64]
    table_parts = []
    audio_parts = []
    for idx, (a, b, c) in enumerate(big):
        pcm = out[a : a + b]
        if idx == 0 and b >= 0x200:
            table_parts.append((idx, a, b, pcm))
        else:
            audio_parts.append((idx, a, b, pcm))
    for idx, a, b, pcm in audio_parts:
        write_wav(os.path.join(outdir, f"segment_{idx:03d}.wav"), pcm)
    for idx, a, b, pcm in table_parts:
        write_wav(os.path.join(outdir, f"segment_{idx:03d}_TABLE.wav"), pcm)
    with open(os.path.join(outdir, "kanko_bank.txt"), "w") as f:
        f.write(f"# kanko bank: {src}\n")
        f.write(f"# rows {len(rows)}, big rows (>=64 B) {len(big)}, "
                f"audio rows {len(audio_parts)}, "
                f"raw-stream bytes {sum(r[1] for r in audio_parts)} "
                f"({sum(r[1] for r in audio_parts) / 2 / RATE * 1000:.0f} ms "
                f"at 44.1 kHz 16-bit)\n")
        f.write(f"# chain {rows[0][0]:#x}..{rows[0][0] + sum(r[1] for r in rows):#x}\n")
        for idx, (a, b, c) in enumerate(rows):
            f.write(f"{idx:3d} start={a:#7x} size={b:7d} aux={c:#x}\n")
    print(f"rows {len(rows)} (chain {rows[0][0]:#x}.."
          f"{rows[0][0] + sum(r[1] for r in rows):#x}); "
          f"big {len(big)} (table {len(table_parts)} + audio {len(audio_parts)}) "
          f"-> {outdir}")


if __name__ == "__main__":
    main()
