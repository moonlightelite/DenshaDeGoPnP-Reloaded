#!/usr/bin/env python3
"""cond_pins.py TIMELINE.csv[.gz] [OUT] [--from-row N]

The PCM plays of an original capture as the port's pin file (DGF_PCM_PLAYS=<file>, src/sound/pcm_voice.h): one `code frames` line per play, in the order the plays started.
A play is a maximal run of rows with the PCM end flag (`bgmend`, _BgmEndFlag 0x6cdac0) 0; its code is `lastpcm` (_LastPcmCode 0x6cdafc, hex in the gate's CSV) of the run's first row;
`frames` = (the first row with the flag 1 again) - (the first row with it 0) + 1 = the number of logic ticks the voice kept the PCM machine busy in the capture (the port's model counts
ceil(samples * 60 / rate) at 60 Hz; the original's voices end in wall time, so a capture at N ticks per second has N / 60 of that). Also prints, per play, the wall time of the window (t_us) and
the lane's tick rate over it, so that the wall length can be checked against the file (Voice%04d.asn: samples / rate).
"""
import csv, gzip, sys


def open_any(p):
    return gzip.open(p, "rt", newline="") if p.endswith(".gz") else open(p, newline="")


def main():
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    rows = list(csv.DictReader(open_any(a[0])))
    out = open(a[1], "w") if len(a) > 1 else None
    plays = []
    i = 0
    n = len(rows)
    while i < n:
        if rows[i]["bgmend"] == "0" and (i == 0 or rows[i - 1]["bgmend"] != "0"):
            j = i
            while j < n and rows[j]["bgmend"] == "0":
                j += 1
            code = int(rows[i]["lastpcm"], 16)
            frames = (j - i) + 1 if j < n else (j - i)
            wall = (int(rows[min(j, n - 1)]["t_us"]) - int(rows[i]["t_us"])) / 1e6
            plays.append((code, frames, wall, rows[i]["sys"], rows[i].get("lectb4", rows[i].get("lectman", "?")), rows[i].get("sMode", "?")))
            i = j
        else:
            i += 1
    for code, frames, wall, sysn, lect, smode in plays:
        line = "0x%x %d" % (code, frames)
        print("%s   # sys %s wall %.2f s -> %.1f ticks/s, lecture id 0x%s, sMode %s" % (line, sysn, wall, (frames - 1) / wall if wall > 0 else 0, lect, smode))
        if out:
            out.write(line + "\n")
    print("%d plays" % len(plays))


main()
