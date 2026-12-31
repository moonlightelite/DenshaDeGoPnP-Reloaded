#!/usr/bin/env python3
"""orig_leg_end.py - RUNS ON THE RPi5 (started by tools/lane/orig_leg_capture.sh, which owns Xvfb and the dgf process with the leg gate preloaded).

Drives the ORIGINAL game from the title through a CHIP slice of a diagram (the route-select page's chip, DIAGRAM_CHIP Right presses) stop by stop to
the END OF THE LEG and records what the original does there:
  stop 1 .. N-1  the judged stop, the station-result walk (cheap: natural pacing, only the hand-over frames synchronised), the next leg goes live;
  stop N         the last stop of the slice: the walk, then endMapFunc (0x1e7adc: setClearData / setEndManageInfo / setRsevProc), the EndingTask
                 (0x1b7e78: staff roll + end score), the MenuTask hand-over, the "Get Credit" result screen (getcredit_play 0x1f05dc) and the line menu.
Everything is read from the original's statics (tools/lane/leg_words.h + stop_gate.c WORDS) and written to timeline.csv (one row per logic frame),
audio.log (sound calls per logic frame), shots.jsonl + PNG per planned frame (SIGSTOP right after the presented frame, tools/lane/stop_gate.c) and
timed PNGs. The drive is a closed-loop stopping program (below) that works for any train; life is topped up when the late penalties would end the run.

Gate modes (tools/lane/stop_gate.c plan keywords) - the hand-over of the 3D map to the menu task is a real SIGSEGV of the original without `sync1`
(local/research/result_screen_original_evidence_2026-10-20.md, Q1), so every frame where the map data is freed or the task switches runs EXACT:
  DRIVE  sync1 0 drain 0 finish 0 timeline 0   the natural pacing (the engine's catch-up steps); the legs and the first minutes of the walks
  FAST   sync1 0 drain 0 finish 1 timeline 1   the standstill / replay / panel / staff roll: no map is freed, the catch-up steps are kept, one row per frame
  EXACT  sync1 1 drain 1 finish 1 timeline 1   exactly one update step per frame: the exit of the walk, endMapFunc, the proc switches, the result screen's start and end
Environment (set by the shell wrapper): OUT DISP DGF_PID ORIG_TS RGATE_DIR + DIAGRAM_LINE (Right presses on the line list) DIAGRAM_ROW (Down presses)
DIAGRAM_CHIP (Right presses on the route-select page) STOPS (judged stops of the slice; 0 = from the end-row word) EXPECT_DIA / EXPECT_CHIP (fail fast)
NEAR_M (80) END_WALL_S (14400) BRAKE_MARGIN_M (0 on the Yamanote, 12 elsewhere) A8 / A1 (the train's B8 / B1 deceleration in m/s^2, first guesses of the closed loop)
V_CRUISE (62) LIFE_TOP (65) LIFE_MIN (30) TIMED_S (45) NOLIFE=1 (no top-up).
"""
import csv
import json
import math
import os
import signal
import struct
import subprocess
import sys
import time

E = os.environ
TS = float(E.get("ORIG_TS", "2.0"))
OUT = E["OUT"]
DISP = E["DISP"]
PID = int(E["DGF_PID"])
GDIR = E.get("RGATE_DIR", OUT)
NEAR_M = float(E.get("NEAR_M", "80"))
END_WALL_S = float(E.get("END_WALL_S", "14400"))
DIAGRAM_LINE, DIAGRAM_ROW, DIAGRAM_CHIP = int(E.get("DIAGRAM_LINE", "0")), int(E.get("DIAGRAM_ROW", "1")), int(E.get("DIAGRAM_CHIP", "0"))
STOPS_ENV = int(E.get("STOPS", "0"))
EXPECT_DIA = int(E.get("EXPECT_DIA", "-1"))
EXPECT_CHIP = int(E.get("EXPECT_CHIP", "-2"))
BRAKE_MARGIN_M = float(E.get("BRAKE_MARGIN_M", "0" if DIAGRAM_LINE == 0 else "12"))
LIFE_TOP, LIFE_MIN = int(E.get("LIFE_TOP", "65")), int(E.get("LIFE_MIN", "30"))
NOLIFE = E.get("NOLIFE", "0") == "1"
TIMED_S = float(E.get("TIMED_S", "45"))
ENV = dict(os.environ, DISPLAY=DISP)
T0 = time.time()

# ------------------------------------------------------------------------------------------------ memory (the probe's blocks + the leg words)
_MEM = [None, None]
_BLOCKS = [
    (0x6d2440, 0x60, [("bpbk", 0x6d2444, "f"), ("airbp", 0x6d2448, "f"), ("airbpbk", 0x6d244c, "f"), ("gsense", 0x6d245c, "f"),
                      ("prerun", 0x6d2464, "f"), ("form", 0x6d2468, "H"), ("speed", 0x6d2470, "f"), ("rc", 0x6d2478, "f"),
                      ("limcr", 0x6d2476, "h"), ("josy", 0x6d2480, "f"), ("weight", 0x6d248c, "f")]),
    (0x6d1a3c, 0x0c, [("brake", 0x6d1a3c, "I"), ("notch", 0x6d1a44, "I")]),
    (0x6f0450, 0x08, [("runmove", 0x6f0450, "f"), ("runDist", 0x6f0454, "f")]),
    (0x6d360c, 0x04, [("secs", 0x6d360c, "i")]),
    (0x6f03e0, 0x04, [("tcnt", 0x6f03e0, "i")]),
    (0x6d74cc, 0x10, [("gc", 0x6d74cc, "I"), ("gcbk", 0x6d74d0, "I"), ("mode", 0x6d74d4, "I"), ("modebk", 0x6d74d8, "I")]),
    (0x6d74dc, 0x04, [("endmode", 0x6d74dc, "i")]),
    (0x6ec1c4, 0x04, [("distStop", 0x6ec1c4, "f")]),
    (0x6d2e2c, 0x04, [("lim", 0x6d2e2c, "f")]),
    (0x6d2e48, 0x04, [("atc", 0x6d2e48, "f")]),
    (0x6d3300, 0x08, [("life", 0x6d3300, "i"), ("bonus", 0x6d3304, "i")]),
    (0x6d7960, 0x08, [("srframe", 0x6d7960, "i"), ("srmode", 0x6d7964, "i")]),
    (0x6d7970, 0x10, [("stcnt", 0x6d7970, "i"), ("stwait", 0x6d7974, "i"), ("stmode", 0x6d7978, "i")]),
    (0x6f03e8, 0x04, [("tcmode", 0x6f03e8, "i")]),
    (0x6d40f8, 0x08, [("gs_state", 0x6d40f8, "i"), ("gs_frame", 0x6d40fc, "i")]),
    (0x6f0408, 0x10, [("proc", 0x6f0408, "i"), ("procnx", 0x6f040c, "i"), ("procrsev", 0x6f0414, "i")]),
    (0x6d2370, 0x10, [("staffend", 0x6d2370, "i"), ("endmanage", 0x6d2374, "i"), ("staffn", 0x6d2378, "i")]),
    (0x6d23b4, 0x04, [("es_state", 0x6d23b4, "i")]),
    (0x6dca60, 0x10, [("menuinfo", 0x6dca60, "i"), ("mi6c", 0x6dca6c, "i")]),
    (0x6dcb64, 0x04, [("subp", 0x6dcb64, "i")]),
    (0x616910, 0x04, [("mgid", 0x616910, "I")]),
    (0x6dcba8, 0x04, [("tm", 0x6dcba8, "I")]),
    (0x6f2b1e, 0x02, [("cur", 0x6f2b1e, "h")]),
    (0x60b580, 0x14, [("ls", 0x60b580, "i"), ("lcnt", 0x60b584, "i"), ("lmax", 0x60b588, "i"), ("lchip", 0x60b58c, "i"), ("lconf", 0x60b590, "i")]),
    (0x6dcb2c, 0x1c, [("tn%d" % i, 0x6dcb2c + 4 * i, "i") for i in range(7)]),
    (0x6e1378, 0x08, [("resultput", 0x6e1378, "i"), ("rescnt", 0x6e137c, "i")]),
    (0x6ec144, 0x28, [("stn", 0x6ec144, "i"), ("st_first", 0x6ec148, "i"), ("st_end", 0x6ec14c, "i"), ("st_stop", 0x6ec150, "i"), ("st_route", 0x6ec164, "i")]),
    (0x6d3630, 0x10, [("gstrain", 0x6d3630, "i"), ("gsdia", 0x6d3634, "i"), ("gschip", 0x6d3638, "i")]),
]


def state():
    if _MEM[0] is None:
        _MEM[0] = os.open("/proc/%d/mem" % PID, os.O_RDONLY)
    fd = _MEM[0]
    out = {}
    for base, size, fields in _BLOCKS:
        buf = os.pread(fd, size, base)
        for name, addr, fmt in fields:
            out[name] = struct.unpack_from("<" + fmt, buf, addr - base)[0]
    return out


def poke_i32(addr, val):
    if _MEM[1] is None:
        _MEM[1] = os.open("/proc/%d/mem" % PID, os.O_RDWR)
    os.pwrite(_MEM[1], struct.pack("<i", val), addr)


LOG = open(os.path.join(OUT, "drive.log"), "w")


def say(msg):
    LOG.write("%8.2f %s\n" % (time.time() - T0, msg))
    LOG.flush()
    print("%8.2f %s" % (time.time() - T0, msg))
    sys.stdout.flush()


def fmt(s):
    return "gc=%d v=%.3f notch=%d brake=%d runDist=%.3f distStop=%.3f life=%d" % (s["gc"], s["speed"], s["notch"], s["brake"], s["runDist"], s["distStop"], s["life"])


def proc_state(pid=None):
    try:
        with open("/proc/%d/stat" % (pid or PID)) as f:
            s = f.read()
        return s[s.rindex(")") + 2]
    except Exception:
        return None


def alive():
    s = proc_state()
    return s is not None and s != "Z"


def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout


WIN = None


def key(k, hold=0.15):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold * TS)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)


def wait_for(pred, timeout, step=0.5):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if not alive():
            return False
        try:
            if pred():
                return True
        except Exception:
            pass
        time.sleep(step)
    return False


def scrot(path):
    t = time.time()
    subprocess.run(["scrot", "-o", path], env=ENV, capture_output=True, timeout=60)
    return time.time() - t


def scrot_stable(path, tries=4):
    """Grab until two consecutive grabs of the (frozen) game are byte-identical: the swap's PutImage may still be in flight to Xvfb."""
    t = time.time()
    tmp = path + ".b.png"
    scrot(path)
    n = 1
    while n < tries:
        time.sleep(0.04)
        scrot(tmp)
        n += 1
        try:
            same = open(path, "rb").read() == open(tmp, "rb").read()
        except Exception:
            same = False
        if same:
            break
        os.replace(tmp, path)
    try:
        os.remove(tmp)
    except OSError:
        pass
    return time.time() - t, n


SHOTS = open(os.path.join(OUT, "shots.jsonl"), "a")
TLOG = open(os.path.join(OUT, "timeline.log"), "a")


def tl(ev, **kw):
    TLOG.write("%.3f %s %s\n" % (time.time() - T0, ev, json.dumps(kw, sort_keys=True) if kw else ""))
    TLOG.flush()


def die(code, msg):
    say("FATAL: " + msg)
    tl("fatal", msg=msg)
    try:
        scrot(os.path.join(OUT, "fatal.png"))
    except Exception:
        pass
    sys.exit(code)


# ------------------------------------------------------------------------------------------------ the plan (rules + gate modes)
MODES = {
    "drive": ["sync1 0", "drain 0", "finish 0", "timeline 0"],
    "fast": ["sync1 0", "drain 0", "finish 1", "timeline 1"],
    "exact": ["sync1 1", "drain 1", "finish 1", "timeline 1"],
}
STOP_NO = [1]          # 1-based index of the stop being driven
IS_LAST = [False]
CUR_MODE = [None]
ARMED = [False]


def prefix():
    return "s%d_" % STOP_NO[0] if not IS_LAST[0] else "e_"


RULES_ON = [False]     # the rules only go into the plan once the stop's arming edge is awaited (a stale arming would fire them in the leg)


def rules():
    r = []
    if not RULES_ON[0]:
        return r
    p = prefix()

    def add(txt, tag):
        r.append("rule " + txt + " " + p + tag)

    if not IS_LAST[0]:
        for n in (0, 1, 300, 1300):
            add("EV %d" % n, "ev%04d" % n)
        for m in (7, 9, 10):
            add("W srmode %d" % m, "sr%d" % m)
        for m in (4, 0, 1):
            add("W mmm %d" % m, "mmm%d" % m)
        add("W2 mmm 2 gcbk 1", "leg_run")
        return r
    # the last stop: the known walk sparsely, then every frame of the hand-over, the ending and the result screen
    for n in (0, 1, 2, 178, 179, 180, 289, 290, 291, 300, 340, 700, 1012, 1013, 1312, 1313, 1339, 1340, 1341, 1389, 1390):
        add("EV %d" % n, "ev%04d" % n)
    for n in range(1391, 1400):
        add("EV %d" % n, "ev%04d" % n)
    for n in range(1400, 1700, 20):
        add("EV %d" % n, "ev%04d" % n)
    for n in range(1700, 14000, 150):
        add("EV %d" % n, "ev%05d" % n)
    for m in (6, 7, 8, 9, 10, 11):
        add("W srmode %d" % m, "sr%d" % m)
    for m in (4, 0, 1, 5, 6):
        add("W mmm %d" % m, "mmm%d" % m)
    for m in (3, 4):
        add("W proc %d" % m, "proc%d" % m)
    for v in (1, 2):
        add("W endmanage %d" % v, "endmanage%d" % v)
    for v in (-99, -50, 0, 1, 2, 5, 10, 20, 40, 100, 200, 400, 700, 1000, 1500, 2000, 2500, 3000, 3300, 3400, 3450, 3469, 3470, 3471, 3472, 3475, 3480, 3500, 3520,
              3540, 3560, 3569, 3570, 3571, 3572):
        add("W staffn %d" % v, "staffn%04d" % (v + 100))
    for v in (1, 2, 3, 4):
        add("W es_state %d" % v, "endscore%d" % v)
    for v in (3, 4, 5):
        add("W menuinfo %d" % v, "menuinfo%d" % v)
    for v in (1, 2, 4):
        add("W resultput %d" % v, "result%d" % v)
    for v in (1, 2, 5, 20, 60, 100, 150, 154, 200, 300, 500, 800, 1000, 1001):
        add("W2 resultput 2 rescnt %d" % v, "rescnt%04d" % v)
    for v in (15, 16, 13):
        add("W subp %d" % v, "subp%d" % v)
    for v in (11, 12, 13, 14, 15):
        add("W2 proc 3 mgid %d" % v, "mgid%d" % v)
    return r


def write_plan(mode, arm_token=None):
    lines = ["mode stop"] + MODES[mode]
    if arm_token is not None:
        lines.append("arm gcbk 0x100 %d" % arm_token)
    lines += rules()
    tmp = os.path.join(GDIR, "plan.tmp")
    with open(tmp, "w") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(tmp, os.path.join(GDIR, "plan.txt"))
    CUR_MODE[0] = mode
    tl("plan", mode=mode, stop=STOP_NO[0], last=IS_LAST[0], arm=arm_token)


ARM_TOKEN = [1]


def set_mode(mode):
    if CUR_MODE[0] != mode:
        say("gate mode %s -> %s" % (CUR_MODE[0], mode))
        write_plan(mode, ARM_TOKEN[0] if ARMED[0] else None)


def want_mode(s):
    """The gate mode for the state after the judgement (see the header)."""
    m = s["mode"]
    if s["proc"] == 4:                       # EndingTask: exact throughout (the movie, when it plays, ends at an unpredictable counter; the task switch frees its sprites)
        return "exact"
    if s["proc"] == 3:                       # MenuTask: the result screen's start (load, build), the slide-out and the line menu
        return "exact" if (s["resultput"] in (0, 1, 4) or s["rescnt"] < 30 or s["menuinfo"] == 5) else "fast"
    if m == 3:                               # the walk: only its exit (sr mode 7: the grade stage slides out, 9: mapFade, clearCameraLib, RendMapOFF) is synchronised
        return "exact" if s["srmode"] >= 7 else "fast"
    if m in (4, 0, 5):                       # endMapFunc / startMapFunc init / the wait for the proc switch: the map data is freed and the next one is loaded
        return "exact"
    if m == 1:                               # startMapFunc: the first frames after the load
        return "exact" if s["stcnt"] < 60 else "fast"
    return "fast"


# ------------------------------------------------------------------------------------------------ stop handling (the gate's SIGSTOP frames)
def read_stop():
    try:
        with open(os.path.join(GDIR, "stop.cur")) as f:
            line = f.read().strip()
    except Exception:
        return None
    d = {}
    for kv in line.split():
        if "=" in kv:
            k, v = kv.split("=", 1)
            d[k] = v
    for k in d:
        if k != "tag":
            try:
                d[k] = int(d[k])
            except ValueError:
                try:
                    d[k] = float(d[k])
                except ValueError:
                    pass
    return d


def threads_stopped():
    try:
        tids = os.listdir("/proc/%d/task" % PID)
    except Exception:
        return False
    for t in tids:
        s = proc_state(int(t))
        if s not in ("T", "t", "Z", None):
            return False
    return True


def wait_stopped(timeout=3.0):
    t0 = time.time()
    while time.time() - t0 < timeout:
        s = proc_state()
        if s in ("T", "t"):
            t1 = time.time()
            while time.time() - t1 < 0.5 and not threads_stopped():
                time.sleep(0.001)
            return True
        if s is None or s == "Z":
            return False
        time.sleep(0.0005)
    return False


def resume():
    os.kill(PID, signal.SIGCONT)
    t0 = time.time()
    while time.time() - t0 < 2 and proc_state() in ("T", "t"):
        time.sleep(0.001)


LAST_SEQ = [0]
TAGS_DONE = set()
LABELS = ["srmode", "srframe", "gs_state", "gs_frame", "mmm", "gcbk", "proc", "endmanage", "staffn", "es_state", "menuinfo", "subp", "resultput", "rescnt", "mgid"]


def handle_stop(cur):
    """The process is (about to be) stopped at a gate rule. Record, then resume."""
    if not wait_stopped():
        say("stop %s: process did not stop (state %s)" % (cur.get("tag"), proc_state()))
        return False
    tag = cur["tag"]
    time.sleep(0.03)                      # let the X server finish the swap's PutImage before the grab
    png = os.path.join(OUT, tag + ".png")
    dt_scrot, n_grabs = scrot_stable(png)
    snap = {k[2:]: v for k, v in cur.items() if k.startswith("w_")}
    rec_ = {"file": tag + ".png", "tag": tag, "seq": cur.get("seq"), "swapno": cur.get("swapno"), "frame": cur.get("frame"), "ev_n": cur.get("ev_n"), "lag": cur.get("lag"),
            "label": {k: snap.get(k) for k in LABELS}, "snapshot": snap, "t_wall": round(time.time() - T0, 3), "scrot_s": round(dt_scrot, 3), "grabs": n_grabs,
            "mode": CUR_MODE[0]}
    SHOTS.write(json.dumps(rec_, sort_keys=True) + "\n")
    SHOTS.flush()
    TAGS_DONE.add(tag)
    sn = snap
    say("shot %-16s ev=%s sr=%s/%s mmm=%s gcbk=%x proc=%s em=%s staff=%s es=%s menu=%s result=%s/%s mgid=%s lag=%s" % (
        tag, cur.get("ev_n"), sn.get("srmode"), sn.get("srframe"), sn.get("mmm"), sn.get("gcbk") & 0xffffffff, sn.get("proc"), sn.get("endmanage"), sn.get("staffn"),
        sn.get("es_state"), sn.get("menuinfo"), sn.get("resultput"), sn.get("rescnt"), sn.get("mgid"), cur.get("lag")))
    resume()
    return True


def service_stop():
    if not ARMED[0]:
        return False
    if proc_state() in ("T", "t"):
        cur = read_stop()
        if cur and cur.get("seq") != LAST_SEQ[0]:
            LAST_SEQ[0] = cur.get("seq")
            handle_stop(cur)
            return True
        time.sleep(0.005)
    return False


# ------------------------------------------------------------------------------------------------ the probe machinery
COLS = ["wall", "frame", "speed", "runDist", "distStop", "notch", "brake", "gc", "gsense", "airbp", "airbpbk", "bpbk", "runmove", "rc", "lim", "event", "gcbk", "mode",
        "srmode", "srframe", "stmode", "stcnt", "tcmode", "life", "stn"]
CSVF = open(os.path.join(OUT, "probe.csv"), "w", newline="")
W = csv.writer(CSVF)
W.writerow(COLS)
_last = [None]
_event = [""]
NEAR = [False]
JUDGED = [None]
LIFE_POKES = [0]
LAST_TIMED = [time.time()]
TIMED_N = [0]
CHAIN_ON = [False]          # after the judgement: rec() switches the gate mode and takes the timed shots


def life_guard(s):
    if NOLIFE or s["gc"] not in (1, 9) or s["life"] >= LIFE_MIN or s["life"] < 0:
        return
    try:
        poke_i32(0x6d3300, LIFE_TOP)
        LIFE_POKES[0] += 1
        say("LIFE top-up: %d -> %d (poke %d)" % (s["life"], LIFE_TOP, LIFE_POKES[0]))
        tl("life_poke", before=s["life"], after=LIFE_TOP, n=LIFE_POKES[0])
    except Exception as ex:
        say("life poke failed: %s" % ex)


def rec():
    service_stop()
    s = state()
    k = (s["secs"], s["tcnt"])
    if k != _last[0] and JUDGED[0] is None:
        _last[0] = k
        W.writerow(["%.3f" % (time.time() - T0), s["secs"] * 60 + s["tcnt"], "%.6f" % s["speed"], "%.4f" % s["runDist"], "%.3f" % s["distStop"], s["notch"], s["brake"], s["gc"],
                    "%.4f" % s["gsense"], "%.2f" % s["airbp"], "%.2f" % s["airbpbk"], "%.2f" % s["bpbk"], "%.6f" % s["runmove"], "%.4f" % s["rc"], "%.1f" % s["lim"],
                    _event[0], s["gcbk"], s["mode"], s["srmode"], s["srframe"], s["stmode"], s["stcnt"], s["tcmode"], s["life"], s["stn"]])
        _event[0] = ""
        CSVF.flush()
    life_guard(s)
    if not NEAR[0] and s["gc"] == 1 and s["mode"] == 2 and 0 < s["distStop"] < NEAR_M and s["speed"] > 0.0 and s["gs_state"] == 0 and s["srmode"] != 99:
        NEAR[0] = True
        ARMED[0] = True
        RULES_ON[0] = True
        write_plan("drive", ARM_TOKEN[0])
        tl("near", **{k2: s[k2] for k2 in ("speed", "distStop", "life", "secs", "tcnt", "stn", "st_end")})
    if JUDGED[0] is None and (s["gcbk"] & 0x100) != 0 and s["mode"] in (2, 3) and NEAR[0]:
        JUDGED[0] = time.time()
        CHAIN_ON[0] = True
        write_plan("fast", ARM_TOKEN[0])
        tl("judged", **{k2: s[k2] for k2 in ("speed", "runmove", "distStop", "gc", "gcbk", "mode", "life", "secs", "tcnt", "stn", "st_end", "gsdia", "gschip")})
        say("JUDGED: speed %.6f runmove %.6f distStop %.3f gc %d gcbk %x mode %d life %d stn %d end %d" % (
            s["speed"], s["runmove"], s["distStop"], s["gc"], s["gcbk"], s["mode"], s["life"], s["stn"], s["st_end"]))
    if CHAIN_ON[0]:
        wm = want_mode(s)
        if wm != CUR_MODE[0]:
            set_mode(wm)
        if TIMED_S > 0 and time.time() - LAST_TIMED[0] > TIMED_S and proc_state() not in ("T", "t"):
            LAST_TIMED[0] = time.time()
            TIMED_N[0] += 1
            tag = "%st%03d" % (prefix(), TIMED_N[0])
            scrot(os.path.join(OUT, tag + ".png"))
            s2 = state()
            SHOTS.write(json.dumps({"file": tag + ".png", "tag": tag, "timed": True, "t_wall": round(time.time() - T0, 3), "mode": CUR_MODE[0],
                                    "label": {k2: s2.get(k2) for k2 in LABELS}, "before": {k2: s.get(k2) for k2 in LABELS}}, sort_keys=True) + "\n")
            SHOTS.flush()
    return s


def mark(msg):
    _event[0] = (_event[0] + "|" if _event[0] else "") + msg
    say("MARK " + msg)


def gframe(s):
    return s["secs"] * 60 + s["tcnt"]


def until(pred, timeout, label):
    """Wait for pred(state); `timeout` is GAME seconds (and 4000 s of wall time)."""
    s = rec()
    f0 = gframe(s)
    t0 = time.time()
    while gframe(s) - f0 < timeout * 60 and time.time() - t0 < 4000 and alive():
        s = rec()
        if pred(s):
            return s
        time.sleep(0.002)
    say("TIMEOUT %s" % label)
    return rec()


def press(k, hold=0.12, minhold=0.5):
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    t0 = time.time()
    while time.time() - t0 < max(hold * TS, minhold):
        rec()
        time.sleep(0.002)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)


def settle(sec):
    s = rec()
    f0 = gframe(s)
    t0 = time.time()
    while gframe(s) - f0 < sec * 60 and time.time() - t0 < 600 and alive():
        s = rec()
        time.sleep(0.002)


def set_brake(n):
    """Brake lever to exactly step n (0 = release, 9 = EB) with single taps."""
    for _ in range(40):
        s = rec()
        b = s["brake"]
        if b == n:
            return s
        k = "bracketright" if b < n else "bracketleft"
        subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
        t0 = time.time()
        while time.time() - t0 < 3.0:
            s = rec()
            if s["brake"] != b:
                break
        subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
        settle(0.3)
    return rec()


def set_notch(n):
    for _ in range(6):
        s = rec()
        if s["notch"] == n:
            return s
        press(str(n), 0.12)
        settle(0.15)
    return rec()


# ------------------------------------------------------------------------------------------------ the stopping program (any train)
# Constants of the Yamanote E231 (the proven `stopsta:fast` program of orig_stop_shots.py): B8 1.65 m/s^2, B1 about 1 km/h/s, lever lag 0.65 s.
# (the lane build of dgf_physics_trace gives the constant-step decelerations of any formation: formation 23 B1 0.27 / B8 1.67, formation 8 (Yamanote 02) 0.25 / 1.59,
#  formation 0 (Osaka 30..38) 0.22 / 1.39 m/s^2; A1 / A8 override the first guesses, the closed loop measures the B1 deceleration itself)
A8_0, A1_0, LAG_S, SWITCH_V, TAIL_M = float(E.get("A8", "1.65")), float(E.get("A1", "0.278")), 0.65, 14.8, 14.8
V_CRUISE_MAX = float(E.get("V_CRUISE", "62.0"))


def roll_dist(v):
    """Distance (m) a released train rolls from v km/h to a standstill under the rolling resistance alone (probe copy, see orig_physics_probe.sh)."""
    if v > 3.5:
        return 999.0
    n = 200
    acc = 0.0
    for k in range(n):
        vm = (k + 0.5) * v / n
        acc += vm * (v / n) / (0.00054042 * (5.32 - 1.127 * vm))
    return acc / 216.0


R_STAR = 0.8 + roll_dist(3.5)


def t8(sp, margin):
    v0 = sp / 3.6
    return 1.1 * ((v0 * v0 - (SWITCH_V / 3.6) ** 2) / (2 * A8_0) + v0 * LAG_S) + TAIL_M + R_STAR + margin


def lim_now(s):
    c = [x for x in (s["lim"], s["atc"]) if 5.0 <= x <= 200.0]
    return min(c) if c else 65.0


def done(s):
    # gc 9 = RUNNING | ATC_FORCE: the ATC/ATS is braking the train (an overspeed on a downhill); the leg goes on and the closed loop takes over afterwards
    return s["gc"] not in (1, 9) or (s["gcbk"] & 0x100) != 0 or not alive()


class A1Est:
    """The B1 deceleration (m/s^2) measured from the speed series while B1 is held and the notch is off."""

    def __init__(self):
        self.a = A1_0
        self.hist = []
        self.since = None

    def feed(self, s):
        if s["brake"] == 1 and s["notch"] == 0:
            f = gframe(s)
            if self.since is None:
                self.since = f
            self.hist.append((f, s["speed"]))
            self.hist = [h for h in self.hist if f - h[0] <= 150]
            if f - self.since >= 150 and len(self.hist) > 10:
                f0, v0 = self.hist[0]
                if f - f0 >= 120 and v0 - s["speed"] > 0.5:
                    meas = (v0 - s["speed"]) / 3.6 / ((f - f0) / 60.0)
                    if 0.08 < meas < 1.2:
                        self.a = 0.7 * self.a + 0.3 * meas
        else:
            self.since = None
            self.hist = []


def stop_program(label):
    """One leg: accelerate towards min(62, limit - 3), coast, B8 at the brake point, then the closed loop B8 -> B1 / release until the exact-zero judged frame.
    Every decision reads DistStop (the distance to the stop line) and Speed (km/h); nothing is time- or distance-scripted per line."""
    margin = BRAKE_MARGIN_M
    s = rec()
    mark("%s from %.1f km/h distStop %.1f life %d" % (label, s["speed"], s["distStop"], s["life"]))
    if s["brake"] != 0 and s["speed"] < 1.0:      # the lever stays where the last stop left it (B1): only the first leg's start check releases it
        mark("release the brake lever (B%d) at the start of the leg" % s["brake"])
        set_brake(0)
    # 1. accelerate / cruise until the brake point
    while True:
        s = rec()
        if done(s):
            return s
        v, d = s["speed"], s["distStop"]
        if v > 20.0 and d <= t8(v, margin):
            break
        if v <= 20.0 and d <= TAIL_M + R_STAR + margin + 25.0:
            break
        lim = lim_now(s)
        vt = min(V_CRUISE_MAX, lim - 3.0)
        n = s["notch"]
        b = s["brake"]
        if b != 0:
            # B1 holds the speed on a downhill (the first capture's last leg coasted from 62 to 66 km/h under a 65 limit: the ATC took over and the leg ended unjudged)
            if n != 0:
                set_notch(0)
            elif v < vt - 1.0 and s["gc"] == 1:
                mark("cruise: release B%d at %.2f km/h (limit %.0f)" % (b, v, lim))
                set_brake(0)
        elif v > lim - 1.5:
            if n != 0:
                set_notch(0)
            mark("cruise: B1 at %.2f km/h (limit %.0f), the coast is gaining speed" % (v, lim))
            set_brake(1)
        elif v > lim - 0.5 and n != 0:
            set_notch(0)
        elif v < vt - 2.0 and n != 5:
            set_notch(5)
        elif v >= vt - 0.3 and n != 0:
            set_notch(0)
        time.sleep(0.002)
    set_notch(0)
    s = rec()
    mark("brake point at %.2f km/h distStop %.3f life %d" % (s["speed"], s["distStop"], s["life"]))
    # 2. the closed loop
    est = A1Est()
    t_start = time.time()
    last_note = 0.0
    while time.time() - t_start < 3000:
        s = rec()
        if done(s):
            return s
        est.feed(s)
        v, d, b = s["speed"], s["distStop"], s["brake"]
        vm = v / 3.6
        e1 = d - (vm * vm / (2.0 * est.a) + vm * LAG_S)
        if time.time() - last_note > 20:
            last_note = time.time()
            say("approach: v=%.2f d=%.2f brake=%d notch=%d a1=%.3f e1=%.2f life=%d" % (v, d, b, s["notch"], est.a, e1, s["life"]))
        if v < 0.05 and s["gc"] == 1 and d > 4.7:
            mark("stopped short at distStop %.2f: creep" % d)
            set_brake(0)
            set_notch(1)
            until(lambda x: x["speed"] >= 2.5 or x["distStop"] <= 3.0 or done(x), 40, "creep")
            set_notch(0)
            continue
        low = v <= 3.5
        if b == 0:
            if v > 20.0 and e1 < -4.0:
                set_brake(8)
            elif v > 30.0 and e1 < 1.5:
                set_brake(8)
            elif 0.2 < v <= 30.0 and (e1 < 1.5 or (low and d <= 4.5)):
                # (a released train at <= 3.5 km/h would roll 10-20 m, then creep for ~10 s inside the window: B1 finishes it at once)
                mark("B1 at %.2f km/h distStop %.3f e1 %.2f" % (v, d, e1))
                set_brake(1)
        elif b >= 2:
            if (e1 >= -4.0 and v <= 30.0) or v <= 4.0:
                mark("B%d -> B1 at %.2f km/h distStop %.3f e1 %.2f" % (b, v, d, e1))
                set_brake(1)
        elif b == 1:
            if e1 < -3.0 and v > 3.0:
                mark("B1 -> B8 at %.2f km/h distStop %.3f e1 %.2f (overshoot)" % (v, d, e1))
                set_brake(8)
            elif low and v > 0.5 and d > 4.7 and d - roll_dist(v) >= 0.8:
                # the proven endgame of stopsta:fast: release below 3.5 km/h when the roll-out (rolling resistance alone) ends at least 0.8 m short of the line
                mark("release B1 at %.3f km/h distStop %.3f (predicted roll-out %.2f m)" % (v, d, roll_dist(v)))
                set_brake(0)
            elif e1 > 4.5 and v > 12.0:
                mark("release B1 at %.2f km/h distStop %.3f e1 %.2f" % (v, d, e1))
                set_brake(0)
        time.sleep(0.002)
    return rec()


# ------------------------------------------------------------------------------------------------ navigation (state-checked, no fixed sleeps)
def find_window():
    global WIN
    t0 = time.time()
    while WIN is None and time.time() - t0 < 90:
        ids = xdo("search", "--name", "Densha").split()
        if ids:
            WIN = ids[0]
        else:
            time.sleep(1)
    if WIN is None:
        die(5, "game window not found")
    geo = subprocess.run(["xwininfo", "-id", WIN], env=ENV, capture_output=True, text=True).stdout
    say("window %s geometry: %s" % (WIN, " ".join(l.strip() for l in geo.splitlines() if "Width" in l or "Height" in l)))


def settle_title():
    t = time.time()
    while time.time() - t < 400:
        if state()["tm"] == 8:
            break
        time.sleep(0.5)
    say("title wait: tm==%d (%.0f s)" % (state()["tm"], time.time() - t))
    time.sleep(3)


def go_to(line, row):
    """line list navigation by state-checked key presses (Left/Right = the line, Up/Down = the row)"""
    for attempt in range(60):
        st = state()
        cl = st["mgid"] - 11
        cr = st["cur"]
        if cl == line and cr == row:
            break
        if cl != line:
            key("Right" if cl < line else "Left")
            time.sleep(2.0 * TS)
        elif cr != row:
            key("Down" if cr < row else "Up")
            time.sleep(1.5 * TS)
    ok = wait_for(lambda: state()["mgid"] == 11 + line and state()["cur"] == row, 30 * TS)
    say("go_to %d:%d -> %s mgid=%x cur=%d" % (line, row, ok, state()["mgid"], state()["cur"]))
    if not ok:
        die(6, "navigation to the list row failed")
    time.sleep(2.5 * TS)


def navigate_to_departure():
    """title -> top menu -> line list -> row -> route-select page -> chip -> start check -> departure"""
    settle_title()
    say("title: Return")
    key("Return")
    say("top menu open: %s" % wait_for(lambda: state()["mgid"] == 0, 60))
    time.sleep(4 * TS)
    key("Return")
    say("line list open: %s" % wait_for(lambda: state()["mgid"] == 11, 60))
    time.sleep(6 * TS)
    go_to(DIAGRAM_LINE, DIAGRAM_ROW)
    key("Return")
    ok = wait_for(lambda: state()["ls"] in (2, 3), 30 * TS, 0.05)
    say("route-select page opened: %s" % ok)
    ok = wait_for(lambda: state()["ls"] == 3, 60 * TS, 0.05)
    time.sleep(1.0 * TS)
    s = state()
    say("page idle: %s lmax=%d lchip=%d" % (ok, s["lmax"], s["lchip"]))
    if not ok or DIAGRAM_CHIP > s["lmax"]:
        die(6, "the route-select page is not idle or the chip %d does not exist (max %d)" % (DIAGRAM_CHIP, s["lmax"]))
    for i in range(DIAGRAM_CHIP):
        key("Right")
        if not wait_for(lambda: state()["lchip"] == i + 1, 12 * TS, 0.05):
            die(6, "the chip cursor did not move to %d" % (i + 1))
        time.sleep(1.5 * TS)
    say("confirming chip %d" % state()["lchip"])
    key("Return")
    # (a master controller opens the start check, SubProc 13; with the keyboard (getIsDencon() 0) the page goes straight to the exit fade and the game task)
    ok = wait_for(lambda: state()["subp"] == 13 or state()["proc"] == 2, 120 * TS, 0.05)
    s = state()
    say("after the confirm: subp %d proc %d (%s)" % (s["subp"], s["proc"], ok))
    time.sleep(4 * TS)
    got = False
    for attempt in range(6):
        key("0", 0.4)
        time.sleep(1.0 * TS)
        key("backslash", 0.4)
        time.sleep(1.0 * TS)
        for _ in range(9):
            key("bracketleft", 0.3)
            time.sleep(0.3 * TS)
        say("start check attempt %d: %s" % (attempt, fmt(state())))
        if wait_for(lambda: state()["gc"] in (260, 262, 1, 3), 20 * TS):
            got = True
            break
    s = state()
    say("after start check: %s dia=%d chip=%d end=%d stn=%d first=%d route=%d" % (fmt(s), s["gsdia"], s["gschip"], s["st_end"], s["stn"], s["st_first"], s["st_route"]))
    if not got:
        die(6, "the run did not reach the departure state")
    if (EXPECT_DIA >= 0 and s["gsdia"] != EXPECT_DIA) or (EXPECT_CHIP > -2 and s["gschip"] != EXPECT_CHIP):
        die(8, "wrong slice: dia %d chip %d (expected dia %d chip %d)" % (s["gsdia"], s["gschip"], EXPECT_DIA, EXPECT_CHIP))
    if s["gc"] in (260, 262):
        key("0")
        time.sleep(0.5 * TS)
        key("backslash")
        time.sleep(0.5 * TS)
        for _ in range(9):
            key("bracketleft", 0.12)
            time.sleep(0.1 * TS)
        key("5")
        time.sleep(0.5 * TS)
    last_ret = 0.0
    t0w = time.time()
    while time.time() - t0w < 1200:
        s = rec()
        if s["gc"] == 1:
            break
        if time.time() - last_ret > 1.5 * TS:
            last_ret = time.time()
            press("Return", 0.15, minhold=0.0)      # gc 0: starts the run; gc 3 (pause menu): resumes it
        time.sleep(0.002)
    s = state()
    say("departure: %s dia=%d chip=%d end=%d stn=%d first=%d route=%d" % (fmt(s), s["gsdia"], s["gschip"], s["st_end"], s["stn"], s["st_first"], s["st_route"]))
    if s["gc"] != 1:
        die(7, "not live (gc=%d)" % s["gc"])
    if (EXPECT_DIA >= 0 and s["gsdia"] != EXPECT_DIA) or (EXPECT_CHIP > -2 and s["gschip"] != EXPECT_CHIP):
        die(8, "wrong slice at departure: dia %d chip %d" % (s["gsdia"], s["gschip"]))
    mark("live")
    tl("live", **{k: s[k] for k in ("gc", "life", "distStop", "speed", "stn", "st_first", "st_end", "st_route", "gsdia", "gschip", "gstrain", "weight", "josy", "form")})


# ------------------------------------------------------------------------------------------------ the chains
def judge_wait():
    if JUDGED[0] is None:
        # the exact-zero frame is read between ttTrainGo (Speed floored to 0) and eventStopLine of the same logic frame: give the frame loop 30 s to judge
        t_wait = time.time()
        while JUDGED[0] is None and time.time() - t_wait < 30 and alive():
            rec()
            time.sleep(0.002)
        s = rec()
        if JUDGED[0] is None and (s["gcbk"] & 0x100) == 0:
            tl("not_judged", **{k2: s[k2] for k2 in ("speed", "distStop", "gc", "gcbk", "mode", "life")})
            die(11, "no judgement at stop %d: distStop %.3f speed %.3f gc %d gcbk %x mode %d" % (STOP_NO[0], s["distStop"], s["speed"], s["gc"], s["gcbk"], s["mode"]))


def chain_mid():
    """An intermediate stop: the walk until the next leg is live (mmm 2, running, after the walk's modes 3 / 4 / 0 / 1)."""
    t0w = time.time()
    last_report = 0.0
    seen_walk = False
    while time.time() - t0w < END_WALL_S and alive():
        s = rec()
        if s["mode"] in (3, 4, 0, 1):
            seen_walk = True
        if seen_walk and s["mode"] == 2 and s["gc"] == 1 and (s["gcbk"] & 0x100) == 0:
            break
        if s["gc"] != 1 and (s["gc"] & 0x200):
            die(13, "game over during the walk of stop %d: gc %x" % (STOP_NO[0], s["gc"]))
        if time.time() - last_report > 60:
            last_report = time.time()
            say("chain: tags %d sr=%s/%s mmm=%s gcbk=%x life=%d mode=%s" % (len(TAGS_DONE), s["srmode"], s["srframe"], s["mode"], s["gcbk"], s["life"], CUR_MODE[0]))
        time.sleep(0.002)
    s = rec()
    tl("leg_live", **{k2: s[k2] for k2 in ("gc", "gcbk", "mode", "life", "secs", "tcnt", "stn", "distStop", "gsdia", "gschip")})
    say("next leg live: %s stn=%d end=%d" % (fmt(s), s["stn"], s["st_end"]))
    CHAIN_ON[0] = False
    RULES_ON[0] = False


def chain_last():
    """The last stop: the walk, endMapFunc, the EndingTask, the MenuTask hand-over, the result screen and the line menu. Returns 0, or 12 (not the last stop)."""
    t0w = time.time()
    last_report = 0.0
    seen = {"proc4": False, "proc3": False, "result": False}
    quiet_since = None
    last_key = None
    last_change = time.time()
    while time.time() - t0w < END_WALL_S and alive():
        s = rec()
        if s["proc"] == 4:
            seen["proc4"] = True
        if s["proc"] == 3 and s["tn0"] == 1:
            seen["proc3"] = True
        if s["resultput"] in (2, 4):
            seen["result"] = True
        if s["mode"] in (3, 4, 0, 1, 5):
            seen["walk"] = True
        if seen.get("walk") and s["proc"] == 2 and s["mode"] == 2 and s["gc"] == 1 and (s["gcbk"] & 0x100) == 0:
            say("the next leg is live: stop %d was not the last stop of the slice" % STOP_NO[0])
            tl("not_last", stn=s["stn"], end=s["st_end"])
            return 12
        k = (s["proc"], s["mode"], s["srmode"], s["endmanage"], s["staffn"] // 100, s["es_state"], s["menuinfo"], s["resultput"], s["rescnt"] // 100, s["mgid"], s["subp"])
        if k != last_key:
            last_key = k
            last_change = time.time()
        if time.time() - last_report > 60:
            last_report = time.time()
            say("chain: stops %d sr=%s/%s mmm=%s gcbk=%x proc=%d em=%d staff=%d es=%d menu=%d/%d result=%d/%d mgid=%x subp=%d life=%d mode=%s" % (
                len(TAGS_DONE), s["srmode"], s["srframe"], s["mode"], s["gcbk"], s["proc"], s["endmanage"], s["staffn"], s["es_state"], s["menuinfo"], s["mi6c"],
                s["resultput"], s["rescnt"], s["mgid"], s["subp"], s["life"], CUR_MODE[0]))
        # done: the result screen was shown and the line menu is back (MENUGID 11..15, menuinfo 3), or nothing changes for 15 minutes
        if seen["result"] and s["proc"] == 3 and s["resultput"] == 0 and 11 <= s["mgid"] <= 15 and s["menuinfo"] == 3:
            if quiet_since is None:
                quiet_since = time.time()
                say("back at the line menu: mgid %x" % s["mgid"])
            elif time.time() - quiet_since > 40:
                break
        if time.time() - last_change > 900:
            say("no change for 900 s: ending the chain")
            break
        time.sleep(0.002)
    s = rec()
    scrot(os.path.join(OUT, "final.png"))
    tl("chain_end", alive=alive(), seen=seen, **{k2: s[k2] for k2 in ("proc", "mode", "menuinfo", "resultput", "mgid", "staffn", "life")})
    return 0


def main():
    find_window()
    ARM_TOKEN[0] = 1
    write_plan("drive")
    navigate_to_departure()
    s0 = state()
    if STOPS_ENV:
        n_stops = STOPS_ENV
    elif s0["st_end"] >= 0:
        n_stops = max(1, s0["st_end"] - 1 - s0["stn"])
    else:
        die(9, "the end row is -1 (a whole-diagram run): pass STOPS")
    say("stops to drive: %d (stn %d, end %d, STOPS env %d)" % (n_stops, s0["stn"], s0["st_end"], STOPS_ENV))
    rc = 0
    for k in range(1, n_stops + 1):
        STOP_NO[0] = k
        ARM_TOKEN[0] = k
        NEAR[0] = False
        JUDGED[0] = None
        CHAIN_ON[0] = False
        RULES_ON[0] = False
        s = state()
        last = (k == n_stops)
        IS_LAST[0] = last
        say("stop %d of %d: %s stn=%d end=%d (last %s)" % (k, n_stops, fmt(s), s["stn"], s["st_end"], last))
        write_plan("drive")
        stop_program("leg%d" % k)
        judge_wait()
        if last:
            rc = chain_last()
        else:
            chain_mid()
            write_plan("drive")
    say("done: %d stop tags, %d life pokes, rc %d" % (len(TAGS_DONE), LIFE_POKES[0], rc))
    return rc


if __name__ == "__main__":
    try:
        sys.exit(main())
    except SystemExit:
        raise
    except BaseException:
        import traceback
        say("EXCEPTION " + traceback.format_exc())
        tl("exception", tb=traceback.format_exc())
        try:
            scrot(os.path.join(OUT, "exception.png"))
        except Exception:
            pass
        sys.exit(99)
