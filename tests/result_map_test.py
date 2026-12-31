#!/usr/bin/env python3
"""result_map_test.py - regression test of tools/lane/result_map.py (the state-keyed pairing of the original's dense station-result capture with the port's walk trace).

A free-run stretch of the original counts logic FRAMES, not ticks (several update steps per frame), so its stops are paired with the port's [walk] rows by the state counters
(srmode / srframe / fow mode + frame / gradestg state + frame / procFade mode + work), never by the gate's ev or by swap counts. Planted cases:
  A  a standstill stop (srmode 2, fow 0/40)                      -> the row with fo=0/40, mark = row swap + lag
  B  a grade-panel stop (srmode 5, gs 3/130)                     -> the row with gstate=3 gframe=130
  C  a fade stop (srmode 4, procFade 2 / 33)                     -> the row with dfade=2 dwork=33 (the replay fade-in), not the fade-out row that has the same work value
  D  a stop whose srframe differs only (relaxed key)             -> still paired, `relaxed` lists srframe
  E  a stop with a state the port never reaches                  -> unpaired
  F  a second walk (n restarts at 0) in the console log          -> ignored
Run: python3 tests/result_map_test.py
"""
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "tools", "lane", "result_map.py")


def row(n, swap, srmode, srframe, fm, ff, gs, gf, dfade, dwork):
    return ("12.0 [walk] n=%d swap=%d mmm=3 gc=100 bk=100 srmode=%d srframe=%d fo=%d/%d gstate=%d gframe=%d dfade=%d dwork=%d view=0 vtn=0 spec=0 rend=1 life=25\n"
            % (n, swap, srmode, srframe, fm, ff, gs, gf, dfade, dwork))


def shot(tag, ev, **w):
    base = dict(srmode=2, srframe=0, fow_mode=0, fow_frame=0, gs_state=0, gs_frame=0, pf_mode=0, pf_work=141)
    base.update(w)
    return json.dumps({"tag": tag, "ev_n": ev, "snapshot": base}) + "\n"


def main():
    d = tempfile.mkdtemp(prefix="result_map_test_")
    log, shots, out = (os.path.join(d, x) for x in ("console.log", "shots.jsonl", "marks.json"))
    with open(log, "w") as f:
        f.write(row(0, 100, 2, 0, 0, 2, 0, 0, 0, 141))
        f.write(row(1, 101, 2, 0, 0, 40, 0, 0, 0, 141))                    # A
        f.write(row(2, 103, 2, 0, 0, 41, 0, 0, 4, 33))                     # the fade-OUT row with work 33 (pf mode 4)
        f.write(row(3, 104, 4, 5, 0, 0, 0, 0, 2, 33))                      # C: the fade-IN row (pf mode 2)
        f.write(row(4, 105, 5, 0, 4, 0, 3, 130, 0, 141))                   # B
        f.write(row(5, 106, 5, 7, 4, 0, 3, 131, 0, 141))
        f.write(row(0, 900, 2, 0, 0, 2, 0, 0, 0, 141))                     # F: the second walk
        f.write(row(1, 901, 2, 0, 0, 40, 0, 0, 0, 141))
    with open(shots, "w") as f:
        f.write(shot("fw0_040", 40, fow_frame=40))
        f.write(shot("gs3_f130", 400, srmode=5, fow_mode=4, gs_state=3, gs_frame=130))
        f.write(shot("pfi_033", 300, srmode=4, srframe=5, pf_mode=2, pf_work=33))
        f.write(shot("gs3_f131", 401, srmode=5, srframe=99, fow_mode=4, gs_state=3, gs_frame=131))
        f.write(shot("nowhere", 999, srmode=6, srframe=77, fow_mode=4))
    r = subprocess.run([sys.executable, "-I", TOOL, shots, log, "--out", out, "--lag", "1"], capture_output=True, text=True)
    sys.stdout.write(r.stdout)
    assert r.returncode == 0, r.stderr
    res = {m["tag"]: m for m in json.load(open(out))}
    assert set(res) == {"fw0_040", "gs3_f130", "pfi_033", "gs3_f131"}, sorted(res)
    assert res["fw0_040"]["row"] == 1 and res["fw0_040"]["mark"] == 102, res["fw0_040"]          # A (the first walk's row, swap 101 + lag 1)
    assert res["gs3_f130"]["row"] == 4 and res["gs3_f130"]["mark"] == 106, res["gs3_f130"]       # B
    assert res["pfi_033"]["row"] == 3 and res["pfi_033"]["mark"] == 105, res["pfi_033"]          # C: not the fade-out row 2
    assert res["gs3_f131"]["relaxed"] == ["srframe"] and res["gs3_f131"]["row"] == 5, res["gs3_f131"]   # D
    assert "unpaired: nowhere" in r.stdout, r.stdout                                              # E
    print("result_map_test: OK")


if __name__ == "__main__":
    main()
