#!/usr/bin/env python3
"""audio_timeline.py CONSOLE.LOG [AUDIO.WAV] [--csv OUT.csv] [--quiet-db -70]

Prints the sound timeline of one game run so a human can check it without ears.

  CONSOLE.LOG  the game's console output with DGF_AUDIO_LOG=1 (or DGF_AUDIO_RENDER=...): the "[audio] t=<s> f=<loop> <event> ..." lines
               (play / end / stop / cut, with voice, asset, gain, loop, length). t is the audio clock: with DGF_AUDIO_RENDER it is the
               rendered WAV time (the simulation clock), otherwise wall seconds since the mixer started.
  AUDIO.WAV    the DGF_AUDIO_RENDER file (or an OpenAL Soft 'wave' backend file): analysed for level, clipping, gaps and for the
               energy at every logged play onset.

Output: one row per event (time, loop iteration, event, voice, asset, gain, loop, length) with the WAV level of the 100 ms after a
play event ("rms dBFS"), a check mark when the onset is audible, then a summary (peak, RMS, clipped samples, non-silent segments,
digital-silence gaps while a looping voice is logged as playing, voices still open at the end, events per asset).
"""
import re
import struct
import sys
import wave
import collections

try:
    import numpy as np
except ImportError:  # the script still prints the event list without numpy
    np = None

LINE = re.compile(r"\[audio\] t=([0-9.]+) f=(-?\d+) (\w+)\s*(.*)")
KV = re.compile(r"(\w+)=(\S+)")


ALSPY = re.compile(r"t=([0-9.]+) (\w+)\s+(.*)")


def parse_alspy(path):
    """The ORIGINAL's log (tools/lane/alspy.c, LD_PRELOAD on the RPi5): `play` / `stop` lines per OpenAL source, converted to the same
    events as the implementation's log. A streaming source (queued buffers, no AL_BUFFER) is shown as loop=1 when it has a second queued
    buffer (the original streams its loops as [intro, body] queues, ALVoiceImpOAL::LoopUpdateFunc 0x395d64); t is wall seconds on the
    RPi5 (slow under load): compare the ORDER of events and the gains, not the times."""
    ev = []
    gain, pitch, name = {}, {}, {}
    with open(path, "r", errors="replace") as f:
        for ln in f:
            m = ALSPY.match(ln)
            if not m:
                continue
            t, kind, rest = float(m.group(1)), m.group(2), m.group(3)
            kv = dict(re.findall(r"(\w+)=(\S*)", rest))
            src = kv.get("src")
            if src is None:
                continue
            v = int(src)
            if kind == "gain":
                gain[v] = float(kv["v"])
            elif kind == "pitch":
                pitch[v] = float(kv["v"])
            elif kind == "queue":
                name[v] = kv.get("file", "")
            elif kind == "play":
                fn = kv.get("file") or name.get(v, "")
                name[v] = fn
                ev.append({"t": t, "f": 0, "kind": "play", "v": v, "file": fn, "gain": float(kv.get("gain", gain.get(v, 0.0))),
                           "loop": 1 if (kv.get("loop") == "1" or int(kv.get("queued", "0")) >= 2) else 0, "dur": None,
                           "raw": "pitch=%s" % kv.get("pitch", "")})
            elif kind == "stop":
                ev.append({"t": t, "f": 0, "kind": "stop", "v": v, "file": name.get(v, ""), "gain": None, "loop": None, "dur": None, "raw": ""})
    return ev


def parse_log(path):
    ev = []
    with open(path, "r", errors="replace") as f:
        head = f.read(4096)
    if "[audio]" not in head and re.search(r"t=[0-9.]+ (open|buf|play|stop)", head):
        return parse_alspy(path)
    with open(path, "r", errors="replace") as f:
        for ln in f:
            m = LINE.search(ln)
            if not m:
                continue
            t, fr, kind, rest = float(m.group(1)), int(m.group(2)), m.group(3), m.group(4)
            kv = dict(KV.findall(rest))
            try:
                ev.append({"t": t, "f": fr, "kind": kind, "v": int(kv["v"]) if "v" in kv else None, "file": kv.get("file", ""),
                           "gain": float(kv["gain"]) if "gain" in kv else None, "loop": int(kv["loop"]) if "loop" in kv else None,
                           "dur": float(kv["dur"]) if "dur" in kv else None, "raw": rest})
            except ValueError:   # a line torn by another thread's stderr output
                continue
    return ev


def read_wav(path):
    with wave.open(path, "rb") as w:
        n, ch, sw, rate = w.getnframes(), w.getnchannels(), w.getsampwidth(), w.getframerate()
        raw = w.readframes(n)
    if sw != 2:
        raise SystemExit("only 16-bit WAV is supported")
    a = np.frombuffer(raw, dtype="<i2").reshape(-1, ch).astype(np.float64) / 32768.0
    return a, rate


def db(x):
    return -200.0 if x <= 1e-10 else 20.0 * np.log10(x)


def main():
    import argparse
    ap = argparse.ArgumentParser(description="sound timeline of one game run")
    ap.add_argument("log")
    ap.add_argument("wav", nargs="?")
    ap.add_argument("--csv")
    ap.add_argument("--quiet-db", type=float, default=-70.0)
    ns = ap.parse_args()
    args = [ns.log] + ([ns.wav] if ns.wav else [])
    csv_out = ns.csv
    quiet_db = ns.quiet_db
    events = parse_log(args[0])
    wav = None
    rate = 44100
    if len(args) > 1 and np is not None:
        wav, rate = read_wav(args[1])
    mono = wav.mean(axis=1) if wav is not None else None

    rows = []
    open_voices = {}
    print("%8s %6s %-6s %3s %-22s %6s %4s %7s  %s" % ("t[s]", "loop", "event", "v", "asset", "gain", "loop", "len[s]", "wav rms dBFS 0-100ms"))
    for e in events:
        lvl = ""
        if e["kind"] == "play" and mono is not None:
            i0, i1 = int(e["t"] * rate), int((e["t"] + 0.1) * rate)
            seg = mono[i0:i1]
            if len(seg) > 0:
                r = float(np.sqrt(np.mean(seg ** 2)))
                lvl = "%7.1f %s" % (db(r), "ok" if db(r) > quiet_db else "SILENT")
        if e["kind"] == "play":
            open_voices[e["v"]] = e
        elif e["kind"] in ("end", "stop", "cut"):
            open_voices.pop(e["v"], None)
        if e["kind"] in ("play", "end", "stop", "cut"):
            print("%8.3f %6d %-6s %3s %-22s %6s %4s %7s  %s" % (
                e["t"], e["f"], e["kind"], e["v"], e["file"],
                "%.3f" % e["gain"] if e["gain"] is not None else "", e["loop"] if e["loop"] is not None else "",
                "%.3f" % e["dur"] if e["dur"] is not None else "", lvl))
            rows.append((e["t"], e["f"], e["kind"], e["v"], e["file"], e["gain"], e["loop"], e["dur"], lvl))
        elif e["kind"] in ("device", "alerror", "render"):
            print("%8.3f %6d %-6s %s" % (e["t"], e["f"], e["kind"], e["raw"]))

    print("\n== summary")
    plays = [e for e in events if e["kind"] == "play"]
    per = collections.Counter(e["file"] for e in plays)
    print("play events: %d, distinct assets: %d" % (len(plays), len(per)))
    for k, n in per.most_common():
        print("  %-24s x%d" % (k, n))
    if open_voices:
        print("voices still open at the end: " + ", ".join("v%d %s%s" % (v, e["file"], " (loop)" if e["loop"] else "") for v, e in sorted(open_voices.items())))
    if mono is not None:
        dur = len(mono) / rate
        peak = float(np.max(np.abs(wav))) if len(wav) else 0.0
        clipped = int(np.sum(np.abs(wav) >= 0.99997))
        print("wav: %.3f s, %d Hz, %d ch; peak %.1f dBFS, rms %.1f dBFS, clipped samples %d" % (
            dur, rate, wav.shape[1], db(peak), db(float(np.sqrt(np.mean(mono ** 2)))) if len(mono) else -200, clipped))
        win = int(0.01 * rate)
        nwin = len(mono) // win
        if nwin:
            rms = np.sqrt(np.mean(mono[:nwin * win].reshape(nwin, win) ** 2, axis=1))
            loud = rms > 10 ** (quiet_db / 20.0)
            segs = []
            i = 0
            while i < nwin:
                if loud[i]:
                    j = i
                    while j < nwin and loud[j]:
                        j += 1
                    segs.append((i * 0.01, j * 0.01, float(np.max(rms[i:j]))))
                    i = j
                else:
                    i += 1
            print("non-silent segments (> %.0f dBFS rms in 10 ms windows): %d" % (quiet_db, len(segs)))
            for a, b, p in segs[:60]:
                print("  %8.2f - %8.2f s  (%.2f s)  peak window %.1f dBFS" % (a, b, b - a, db(p)))
            if len(segs) > 60:
                print("  ... %d more" % (len(segs) - 60))
            # gaps: exact digital silence >= 50 ms inside a span where a looping voice is logged as playing
            loops = []
            st = {}
            for e in events:
                if e["kind"] == "play" and e["loop"]:
                    st[e["v"]] = e["t"]
                elif e["kind"] in ("end", "stop", "cut") and e["v"] in st:
                    loops.append((st.pop(e["v"]), e["t"], e["file"]))
            for v, t0 in st.items():
                loops.append((t0, dur, "v%d" % v))
            bad = 0
            for t0, t1, name in loops:
                a, b = int(t0 / 0.01), min(nwin, int(t1 / 0.01))
                run = 0
                for k in range(a, b):
                    run = run + 1 if rms[k] < 1e-6 else 0
                    if run == 5:
                        print("GAP: digital silence >= 50 ms at %.2f s inside the loop of %s (%.2f-%.2f s)" % (k * 0.01, name, t0, t1))
                        bad += 1
                        break
            print("looping voices checked for gaps: %d, gaps found: %d" % (len(loops), bad))
            silent = [e for e in plays if e["gain"] and e["gain"] > 0.001 and mono is not None]
            nsil = 0
            for e in silent:
                i0, i1 = int(e["t"] * rate), int((e["t"] + 0.1) * rate)
                seg = mono[i0:i1]
                if len(seg) and db(float(np.sqrt(np.mean(seg ** 2)))) <= quiet_db:
                    nsil += 1
            print("play events whose first 100 ms is silent in the wav: %d of %d" % (nsil, len(silent)))
    if csv_out:
        with open(csv_out, "w") as f:
            f.write("t,loop,event,voice,asset,gain,loop_flag,len,level\n")
            for r in rows:
                f.write(",".join("" if x is None else str(x) for x in r) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
