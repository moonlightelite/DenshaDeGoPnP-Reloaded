#!/usr/bin/env python3
"""seq_pause_pair.py ORIGRUN PORT_CONSOLE [--kind pause|over] [--prefix pi_,po_] [--out PAIRS.json]

Pair the stops of tools/lane/orig_gldt_seq.sh MODE=pauseover (tags pi_<ev> = the pause menu opening counted from the rising edge of the menu key word mnkey & 0x800, po_<ev> = the resume,
stops.jsonl gate words p_pFunc / p_menuNo / p_selMenu / p_fadeW / p_fadeM / p_fadeWCnt / p_fadeMCnt / p_toneMode / p_toneFrm / p_curFrm / p_curReg) with the port's `[pause]` lines (DGF_PAUSE_DBG=1:
`swap=S loop=N pFunc= menuNo= sel= selBk= nextSel= fadeW=flg/cnt fadeM=flg/cnt tone=mode/frm cur=mbk/frm/reg`, one line per sim frame AFTER its update = the same instant as a stop's words) by the whole
state tuple; the state sequence of both machines is walked in order, so a tick whose tuple the port never has is reported as a STATE DIFFERENCE before any picture is compared.
Output: per phase the number of stops paired / unpaired, the first unpaired tags, and (--out) {tag: port swap}.

--kind over pairs the game-over overlay stops (tags go_<n>: the words of the original's title_flush()::frm block 0x6d7400 .. 0x6d74c0, gm_over.h's field map) with the port's `[gmover]`
lines (DGF_GAMEOVER_DBG=1: `swap= loop= main= title= cur= sel= contMde= contFrm= tone= toneFrm= in=mde/frm cnt=mde/frm end=mde/frm tIn= tFl= tOut= cIn= cOut=`) by the same tuple walk.
"""
import argparse
import json
import re
import sys

FIELDS_OVER = [("w_go5c", "main"), ("w_go24", "title"), ("w_go2c", "cur"), ("w_go30", "sel"), ("w_go4c", "contMde"), ("w_goc0", "contFrm"), ("w_go50", "toneM"), ("w_gobc", "toneF"),
               ("w_go68", "inM"), ("w_go6c", "inF"), ("w_go60", "cntM"), ("w_go64", "cntF"), ("w_go48", "endM"), ("w_go54", "endF"), ("w_go40", "tIn"), ("w_go00", "tFl"), ("w_go3c", "tOut"),
               ("w_go38", "cIn"), ("w_go28", "cOut")]
FIELDS = [("w_p_pFunc", "pFunc"), ("w_p_selMenu", "sel"), ("w_p_fadeW", "fadeWf"), ("w_p_fadeWCnt", "fadeWc"), ("w_p_fadeM", "fadeMf"), ("w_p_fadeMCnt", "fadeMc"),
          ("w_p_toneMode", "toneM"), ("w_p_toneFrm", "toneF"), ("w_p_curFrm", "curF"), ("w_p_curReg", "curR")]


def parse_port(path):
    """[pause] rows; the console of a loaded run can interleave another thread's line into a [pause] line (a split row): the cur=... tail is then missing and curM / curF / curR are None
    (wildcards in the pairing); a row cut before tone= is lost"""
    rows = []
    rx = re.compile(r"\[pause\] swap=(-?\d+) loop=(-?\d+) pFunc=(-?\d+) menuNo=(-?\d+) sel=(-?\d+) selBk=(-?\d+) nextSel=(-?\d+) fadeW=(-?\d+)/(-?\d+) fadeM=(-?\d+)/(-?\d+) tone=(-?\d+)/(-?\d+)(?: cur=(-?\d+)/(-?\d+)/(-?\d+))?")
    for ln in open(path, errors="replace"):
        m = rx.search(ln)
        if not m:
            continue
        v = [None if x is None else int(x) for x in m.groups()]
        rows.append(dict(swap=v[0], loop=v[1], pFunc=v[2], sel=v[4], fadeWf=v[7], fadeWc=v[8], fadeMf=v[9], fadeMc=v[10], toneM=v[11], toneF=v[12], curM=v[13], curF=v[14], curR=v[15]))
    return rows


def parse_over(path):
    rows = []
    rx = re.compile(r"\[gmover\] swap=(-?\d+) loop=(-?\d+) main=(-?\d+) title=(-?\d+) cur=(-?\d+) sel=(-?\d+) contMde=(-?\d+) contFrm=(-?\d+) tone=(-?\d+) toneFrm=(-?\d+) "
                    r"in=(-?\d+)/(-?\d+) cnt=(-?\d+)/(-?\d+) end=(-?\d+)/(-?\d+) tIn=(\d+) tFl=(\d+) tOut=(\d+) cIn=(\d+) cOut=(\d+)")
    names = ["swap", "loop"] + [n for _, n in FIELDS_OVER[:8]] + ["inM", "inF", "cntM", "cntF", "endM", "endF", "tIn", "tFl", "tOut", "cIn", "cOut"]
    for ln in open(path, errors="replace"):
        m = rx.search(ln)
        if m:
            rows.append(dict(zip(names, [int(x) for x in m.groups()])))
    return rows


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("run")
    ap.add_argument("console")
    ap.add_argument("--kind", default="pause", choices=["pause", "over"])
    ap.add_argument("--prefix", default=None)
    ap.add_argument("--out", default=None)
    ap.add_argument("--ignore-cur", action="store_true", help="do not pair on the cursor blink frame / region (a free-running wave whose phase depends on the key tick of the run)")
    a = ap.parse_args()
    over = a.kind == "over"
    fields = FIELDS_OVER if over else FIELDS
    port = parse_over(a.console) if over else parse_port(a.console)
    pfx = a.prefix or ("go_" if over else "pi_,po_")
    stops = []
    for ln in open(a.run + "/stops.jsonl"):
        r = json.loads(ln)
        if any(r["tag"].startswith(p) for p in pfx.split(",")):
            stops.append(r)
    out = {}
    pos = 0
    unpaired = []
    for r in stops:
        want = tuple(int(r[o]) for o, _ in fields)
        found = None
        for i in range(pos, len(port)):          # in order: both machines walk the same state sequence
            p = port[i]
            if all(p[n] is None or p[n] == w for (_, n), w in zip(fields[:8] if (a.ignore_cur and not over) else fields, want)):
                found = i
                break
        if found is None:
            unpaired.append(r["tag"])
            continue
        out[r["tag"]] = port[found]["swap"]
        pos = found
    print("stops %d, paired %d, unpaired %d" % (len(stops), len(out), len(unpaired)))
    if unpaired:
        print("unpaired (state tuple never seen in order in the port):", " ".join(unpaired[:40]))
    if a.out:
        json.dump(out, open(a.out, "w"))


if __name__ == "__main__":
    main()
