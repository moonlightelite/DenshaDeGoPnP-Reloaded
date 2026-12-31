#!/usr/bin/env python3
"""orig_stop_shots.py - RUNS ON THE RPi5 (started by tools/lane/orig_stop_capture.sh, which owns Xvfb and the dgf process with stop_gate.so preloaded).

Drives the ORIGINAL game from the title to a judged station stop (Yamanote diagram 01 from Osaki, first stop Shinagawa, tier 0) with the
`stopsta:fast` program of tools/lane/orig_physics_probe.sh (P5 to 62 km/h, coast, B8, B1 below 14.8 km/h, release when the predicted roll-out
ends 0.8 m short, roll to the exact-zero judged frame; 2026-10-20 stopsta4: judged at DistStop 2.509), and records the whole chain from the judged
frame to the first running frames of the next leg FRAME-SYNCHRONOUSLY with the frame gate (tools/lane/stop_gate.c):
  * the gate stops the whole process (SIGSTOP right after the eglSwapBuffers of the requested frame; rules EV n / W word v / W2 ... in plan.txt,
    armed on the judged frame = GameConditionBk bit 0x100 rising edge); this driver reads the counters (the gate's snapshot of the logic frame that
    was presented, plus the live memory), takes the scrot, copies the GL tracer ring frame (GL=1) and sends SIGCONT;
  * the gate writes timeline.csv (every word of every logic frame from the near phase on) and audio.log (sound / announcement calls per logic frame);
  * NO key is pressed after the judgement: the walk's natural lengths are what is measured.
Phases of the plan (written by this driver):
  drive  mode stop, sync1 0, drain 0, finish 0                       (natural pacing for the ~25 minute drive)
  near   as soon as DistStop < NEAR_M: sync1 1 (one update step per frame), drain 1, finish 1, timeline 1, arm gcbk 0x100
GL: the tracer ring (gldt_result.so, GLDT_ARM file) is armed when the train is nearly at rest inside the window (speed < GL_SPEED km/h).
Environment (set by the shell wrapper): OUT DISP DGF_PID GL ORIG_TS RGATE_DIR GLDT_OUT NEAR_M GL_SPEED EV_LIST (comma list of EV frames) END_WALL_S.
FREE_RUN=1 (result-sequence lane, 2026-11-11): after the judged frame the plan toggles between `near` (sync1 + drain + finish: one update step per frame, the picture and the registers
of the stop belong to ONE logic frame) and `free` (natural pacing, about twice the ticks per wall second on the loaded lane) inside the two long stretches of the walk whose stops are
keyed to a state counter (the replay behind the grade panel: gs3_f rules; the panel's hold: sr6_f rules): `free` while the next pending stop is more than FREE_GAP (120) ticks away,
`near` from FREE_PRE (60) ticks before it. END_TAG=<tag> (or END_ON_LAST_EV=1 = the last EV stop) ends the chain phase at that stop instead of the next leg's live state (rule leg_run). EXTRA_RULES: ';'-separated extra gate rule lines.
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
GL = E.get("GL", "0") == "1"
GDIR = E.get("RGATE_DIR", OUT)
GLDT_OUT = E.get("GLDT_OUT", "")
GLDT_ARM = os.path.join(OUT, "gl_arm")
NEAR_M = float(E.get("NEAR_M", "80"))
GL_SPEED = float(E.get("GL_SPEED", "0.08"))
FREE_RUN = E.get("FREE_RUN", "0") == "1"
FREE_GAP = int(E.get("FREE_GAP", "120"))
FREE_PRE = int(E.get("FREE_PRE", "60"))
END_WALL_S = float(E.get("END_WALL_S", "7200"))      # wall-clock cap for the whole chain after the judgement
PROGRESS_M, DIAGRAM_ROW, DIAGRAM_LINE = 1, int(E.get("DIAGRAM_ROW", "1")), int(E.get("DIAGRAM_LINE", "0"))
ENV = dict(os.environ, DISPLAY=DISP)
T0 = time.time()

# ------------------------------------------------------------------------------------------------ memory (the probe's blocks)
_MEM = [None]
_BLOCKS = [
    (0x6d2440, 0x60, [("bpbk", 0x6d2444, "f"), ("airbp", 0x6d2448, "f"), ("airbpbk", 0x6d244c, "f"), ("gsense", 0x6d245c, "f"),
                      ("prerun", 0x6d2464, "f"), ("form", 0x6d2468, "H"), ("speed", 0x6d2470, "f"), ("rc", 0x6d2478, "f"),
                      ("limcr", 0x6d2476, "h"), ("josy", 0x6d2480, "f"), ("weight", 0x6d248c, "f")]),
    (0x6d1a3c, 0x0c, [("brake", 0x6d1a3c, "I"), ("notch", 0x6d1a44, "I")]),
    (0x6f0450, 0x08, [("runmove", 0x6f0450, "f"), ("runDist", 0x6f0454, "f")]),
    (0x6d360c, 0x04, [("secs", 0x6d360c, "i")]),
    (0x6f03e0, 0x04, [("tcnt", 0x6f03e0, "i")]),
    (0x6d74cc, 0x10, [("gc", 0x6d74cc, "I"), ("gcbk", 0x6d74d0, "I"), ("mode", 0x6d74d4, "I"), ("modebk", 0x6d74d8, "I")]),
    (0x6ec1c4, 0x04, [("distStop", 0x6ec1c4, "f")]),
    (0x6d2e2c, 0x04, [("lim", 0x6d2e2c, "f")]),
    (0x6d2e48, 0x04, [("atc", 0x6d2e48, "f")]),
    (0x6d557c, 0x04, [("dencon", 0x6d557c, "I")]),
    (0x6d3300, 0x08, [("life", 0x6d3300, "i"), ("bonus", 0x6d3304, "i")]),
    (0x6d33e8, 0x04, [("reacc", 0x6d33e8, "i")]),
    (0x6d7960, 0x08, [("srframe", 0x6d7960, "i"), ("srmode", 0x6d7964, "i")]),
    (0x6d7970, 0x10, [("stcnt", 0x6d7970, "i"), ("stwait", 0x6d7974, "i"), ("stmode", 0x6d7978, "i")]),
    (0x6f03e8, 0x04, [("tcmode", 0x6f03e8, "i")]),
    (0x6d40f8, 0x08, [("gs_state", 0x6d40f8, "i"), ("gs_frame", 0x6d40fc, "i")]),
    (0x6d74fc, 0x08, [("fow_mode", 0x6d74fc, "i"), ("fow_frame", 0x6d7500, "i")]),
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


LOG = open(os.path.join(OUT, "drive.log"), "w")


def say(msg):
    LOG.write("%8.2f %s\n" % (time.time() - T0, msg))
    LOG.flush()
    print("%8.2f %s" % (time.time() - T0, msg))
    sys.stdout.flush()


def fmt(s):
    return "gc=%d v=%.3f notch=%d brake=%d runDist=%.3f distStop=%.3f" % (s["gc"], s["speed"], s["notch"], s["brake"], s["runDist"], s["distStop"])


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
    sys.exit(code)


# ------------------------------------------------------------------------------------------------ plan
def ilist(name, default):
    v = E.get(name)
    return [int(x) for x in v.split(",") if x != ""] if v else default


# EV n = n-th logic frame since the judged frame (0 = the judged frame itself)
EV_LIST = ilist("EV_LIST", [0, 1, 2, 3, 5, 10, 20, 30, 45, 60, 90, 120, 150, 170, 175, 178, 179, 180, 181, 182, 183, 185, 190, 200, 220, 240, 270,
                            300, 330, 360, 420, 480, 540, 600, 660, 720, 780, 840, 900, 960, 1020, 1080, 1140, 1200, 1260, 1320, 1380, 1440, 1500,
                            1560, 1620, 1680, 1740, 1800, 1900, 2000, 2100, 2200, 2400, 2700])
GS_FRAMES = [1, 13, 19, 20, 21, 22, 30, 39, 48, 57, 66, 75, 84, 92, 93, 100, 112, 120, 150, 200, 300, 400, 500, 600, 700, 704, 705, 706]
GS_EXIT = [28, 27, 20, 14, 7, 1]
SR6 = [1, 2, 150, 299, 300]


GL_EV = set(ilist("GL_EV_LIST", [0, 1, 2, 10, 30, 60, 120, 170, 178, 179, 180, 181, 182, 183, 185, 190, 240, 300, 420, 600, 720, 900, 1020, 1140, 1260,
                                1380, 1500, 1620, 1740, 1900, 2100]))
GL_GS = set(ilist("GL_GS_LIST", [19, 20, 21, 22, 30, 39, 48, 57, 66, 75, 84, 93, 112, 150, 300, 500, 700]))
GL_GS_EXIT = set(ilist("GL_GSX_LIST", [28, 20, 14, 7, 1]))
GL_SR6 = set(ilist("GL_SR6_LIST", [1, 150, 299]))
GL_TAGS = set()
# PLAN_MIN=1: the minimal plan for a multi-stop run (the cab at the judgement, the standstill's end, the replay's first frames, three replay frames with the GL ring,
# the exit): EV_LIST / GL_EV_LIST still override. STOPS=2 drives the second leg to its stop and records the same plan again, tags prefixed s2_.
PLAN_MIN = E.get("PLAN_MIN", "0") == "1"
if PLAN_MIN:
    EV_LIST = ilist("EV_LIST", [0, 1, 178, 300, 350, 700, 1300, 1390])
    GL_EV = set(ilist("GL_EV_LIST", [0, 350, 700]))
    GS_FRAMES, GS_EXIT, SR6 = ilist("GS_FRAMES", []), ilist("GS_EXIT", []), ilist("SR6", [])
    GL_GS, GL_GS_EXIT, GL_SR6 = set(ilist("GL_GS_LIST", [])), set(ilist("GL_GSX_LIST", [])), set(ilist("GL_SR6_LIST", []))
TAG_PREFIX = [""]
ARM_TOKEN = [1]     # the gate re-arms its ev counter when this token changes (stop 2: 2)


def rules():
    r = []
    GL_TAGS.clear()

    def add(txt, tag, gl):
        # the rule text ends in the tag: prefix it (stop 2 of a STOPS=2 run)
        txt = txt[:txt.rindex(" ") + 1] + TAG_PREFIX[0] + txt[txt.rindex(" ") + 1:]
        tag = TAG_PREFIX[0] + tag
        r.append(txt + (" gl" if gl and GL else ""))
        if gl:
            GL_TAGS.add(tag)

    for n in EV_LIST:
        add("rule EV %d ev%04d" % (n, n), "ev%04d" % n, n in GL_EV)
    if TAG_PREFIX[0]:
        return r      # stop 2: the EV rules only (the state rules below are level-triggered: srmode 10, fow_mode 4, mmm 2 / gcbk 1 are still set from stop 1)
    for m in (3, 4, 5, 6, 7, 8, 9, 10):
        add("rule W srmode %d sr%d" % (m, m), "sr%d" % m, False)
    for m in (1, 2, 3, 4):
        add("rule W fow_mode %d fow%d" % (m, m), "fow%d" % m, False)
    W2_PLAN.clear()
    for k in GS_FRAMES:
        add("rule W2 gs_state 3 gs_frame %d gs3_f%03d" % (k, k), "gs3_f%03d" % k, k in GL_GS)
        W2_PLAN.append(("gs_state", 3, "gs_frame", k, "gs3_f%03d" % k))
    for k in GS_EXIT:
        add("rule W2 gs_state 1 gs_frame %d gs1_f%03d" % (k, k), "gs1_f%03d" % k, k in GL_GS_EXIT)
    for k in SR6:
        add("rule W2 srmode 6 srframe %d sr6_f%03d" % (k, k), "sr6_f%03d" % k, k in GL_SR6)
        W2_PLAN.append(("srmode", 6, "srframe", k, "sr6_f%03d" % k))
    # EXTRA_RULES (result-sequence lane): ';'-separated full rule lines (state-keyed stops the lists above do not generate, e.g. the exit fade: `rule W2 srmode 9 pf_work 33 pf9_033 gl`);
    # a trailing `gl` arms the GL ring around the rule (only when GL=1)
    for ln in E.get("EXTRA_RULES", "").split(";"):
        ln = ln.strip()
        if ln:
            gl = ln.endswith(" gl")
            tag = ln.split()[-2 if gl else -1]
            r.append(ln if (GL or not gl) else ln[:-3])
            if gl:
                GL_TAGS.add(tag)
            t = ln.split()
            if len(t) >= 7 and t[0] == "rule" and t[1] == "W2":
                W2_PLAN.append((t[2], int(t[3]), t[4], int(t[5]), t[6]))
    add("rule W2 srmode 7 gs_state 0 sr7_gsdone", "sr7_gsdone", False)
    for m in (4, 0, 1):
        add("rule W mmm %d mmm%d" % (m, m), "mmm%d" % m, False)
    add("rule W2 mmm 2 gcbk 1 leg_run", "leg_run", False)
    return r


def write_plan(phase):
    lines = ["mode stop"]
    if phase == "near":
        lines += ["sync1 1", "drain 1", "finish 1", "timeline 1", "glarm %s" % E.get("GLARM_K", "4"), "arm gcbk 0x100 %d" % ARM_TOKEN[0]]
    elif phase == "free":   # FREE_RUN: natural pacing between the planned stops; the arm token is unchanged (the ev counter keeps counting), the timeline keeps its rows
        lines += ["sync1 0", "drain 0", "finish 0", "timeline 1", "glarm %s" % E.get("GLARM_K", "4"), "arm gcbk 0x100 %d" % ARM_TOKEN[0]]
    else:
        lines += ["sync1 0", "drain 0", "finish 0", "timeline 0"]
    lines += rules()
    tmp = os.path.join(GDIR, "plan.tmp")
    with open(tmp, "w") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(tmp, os.path.join(GDIR, "plan.txt"))
    say("plan written (%s): %d rules" % (phase, len(rules())))
    tl("plan", phase=phase)


# ------------------------------------------------------------------------------------------------ stop handling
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


def gl_newest():
    """(frame index, frames.log line) of the newest recorded GL frame in the ring."""
    fl = os.path.join(GLDT_OUT, "frames.log")
    best = None
    try:
        with open(fl) as f:
            lines = f.readlines()[-12:]
        for ln in lines:
            if " rec=1" in ln:
                best = ln.strip()
    except Exception:
        return None, None
    if not best:
        return None, None
    return int(best.split()[0]), best


def gl_copy(tag, swapno=None):
    n, line = gl_newest()
    if n is None:
        return {"err": "no recorded frame"}
    if swapno is not None and n != swapno:
        return {"err": "newest recorded GL frame %d is not the stopped swap %d" % (n, swapno), "frames_log": line}
    dst = os.path.join(OUT, "gl", tag)
    os.makedirs(dst, exist_ok=True)
    res = {"frame": n, "frames_log": line}
    for nm in ("fr_%d.jsonl" % n, "geo_%d.bin" % n, "shot_%d.ppm" % n):
        src = os.path.join(GLDT_OUT, nm)
        if os.path.exists(src):
            subprocess.run(["cp", src, dst], check=False)
            res[nm.split("_")[0] + ("_ppm" if nm.endswith(".ppm") else "")] = os.path.getsize(os.path.join(dst, nm))
    ppm = os.path.join(dst, "shot_%d.ppm" % n)
    if os.path.exists(ppm):
        try:
            from PIL import Image, ImageChops
            a = Image.open(os.path.join(OUT, tag + ".png")).convert("RGB")
            b = Image.open(ppm).convert("RGB")
            d = ImageChops.difference(a, b).convert("L")
            res["scrot_vs_backbuffer"] = {"diff_px": d.point(lambda v: 255 if v else 0).histogram()[255], "max": d.getextrema()[1]}
        except Exception as ex:
            res["scrot_vs_backbuffer"] = {"err": str(ex)}
        os.remove(ppm)
    try:
        with open(os.path.join(GLDT_OUT, "frames.log")) as f:
            open(os.path.join(dst, "frames_tail.txt"), "w").write("".join(f.readlines()[-8:]))
    except Exception:
        pass
    subprocess.run("gzip -1 -f %s/fr_%d.jsonl %s/geo_%d.bin 2>/dev/null" % (dst, n, dst, n), shell=True, check=False)
    return res



SYNC_ON = [True]      # FREE_RUN: the current plan is the sync one (`near`)
FREE_T = [0.0]
_TLH = [None]


def last_row():
    """The newest row of the gate's timeline.csv as a dict of ints (the snapshot of the newest logic frame), or None."""
    try:
        with open(os.path.join(GDIR, "timeline.csv"), "rb") as f:
            if _TLH[0] is None:
                _TLH[0] = f.readline().decode("latin-1").strip().split(",")
            f.seek(0, 2)
            n = f.tell()
            f.seek(max(0, n - 4096))
            rows = f.read().decode("latin-1").splitlines()
        for ln in reversed(rows):
            c = ln.split(",")
            if len(c) == len(_TLH[0]) and c[0].isdigit():
                return {k: v for k, v in zip(_TLH[0], c)}
    except Exception:
        return None
    return None


# FREE_RUN: the state stretches whose length in ticks is known from a counter of the stretch (predicate on a timeline row, counter word, counter value at the stretch's end);
# a stretch not listed here is never run free (the gate's ev counter counts logic FRAMES, which hold several update steps in a free run)
FREE_STRETCHES = [
    (lambda r: r["srmode"] == 2 and r["fow_mode"] == 0, "fow_frame", 179, 1),       # the standstill (fadeOutMap_wait mode 0, frame 0 .. 179)
    (lambda r: r["srmode"] == 2 and r["fow_mode"] == 2, "fow_frame", 60, 1),        # fadeOutMap_wait mode 2 (the HUD slides out, ev 180 .. 239)
    (lambda r: r["srmode"] == 5 and r["gs_state"] == 3, "gs_frame", 702, 1),        # the replay behind the grade panel (gradestg state 3, frame 29 .. 702)
    (lambda r: r["srmode"] == 6, "srframe", 300, 1),                                # the panel's hold (shortReplayMapFunc mode 6: 300 frames or the decide key)
]
W2_PLAN = []          # (word1, value1, word2, value2, tag) of every W2 rule of the plan (filled by rules())


def ticks_to_next(row):
    """Logic TICKS until the next pending state-keyed stop, or None (unknown: stay in sync mode). In a `free` run (natural pacing) a logic FRAME can hold several update steps, so the
    gate's ev counter no longer counts ticks: every stop after the first free stretch is keyed to a state counter (W2 rules), never to ev. The distance is the smaller of the next pending
    W2 rule whose first condition holds now and the end of the current stretch (FREE_STRETCHES)."""
    try:
        r = {k: int(v) for k, v in row.items() if k not in ("t_us",)}
    except ValueError:
        return None
    for pred, word, end, stride in FREE_STRETCHES:
        try:
            if not pred(r):
                continue
        except KeyError:
            return None
        cur = r.get(word)
        if cur is None:
            return None
        best = (end - cur) / stride
        for w1, v1, w2, k, tag in W2_PLAN:
            if w2 == word and r.get(w1) == v1 and (TAG_PREFIX[0] + tag) not in TAGS_DONE and k > cur:
                best = min(best, (k - cur) / stride)
        return max(0, best)
    return None


def free_run_update():
    """FREE_RUN: `free` (natural pacing, ~2x the ticks per wall second of sync1 on the loaded lane) while the next pending state-keyed stop is more than FREE_GAP ticks away,
    `near` (sync1 + drain + finish) from FREE_PRE ticks before it (the pipeline lag of a free run is up to 8 .. 10 frames of several steps each)."""
    if not FREE_RUN or not ARMED[0] or JUDGED[0] is None:
        return
    now = time.time()
    if now - FREE_T[0] < 0.2:
        return
    FREE_T[0] = now
    row = last_row()
    if row is None:
        return
    d = ticks_to_next(row)
    want_sync = d is None or d <= (FREE_PRE if not SYNC_ON[0] else FREE_GAP)
    if want_sync != SYNC_ON[0]:
        SYNC_ON[0] = want_sync
        write_plan("near" if want_sync else "free")
        tl("free_run", sync=want_sync, ticks_to_next=d, sr=row.get("srmode"), gs=row.get("gs_state"), gf=row.get("gs_frame"))


LAST_SEQ = [0]
ARMED = [False]
STOPS = []
KEYW = ["srmode", "srframe", "srkey", "gs_state", "gs_frame", "mmm", "gcbk", "gc", "fow_mode", "fow_frame", "pf_mode", "pf_work", "rp_mode", "rp_play", "tcmode", "life", "bonus",
        "speed", "diststop", "secs", "tcnt"]
TAGS_DONE = set()


def handle_stop(cur):
    """The process is (about to be) stopped at a gate rule. Record, then resume."""
    if not wait_stopped():
        say("stop %s: process did not stop (state %s)" % (cur.get("tag"), proc_state()))
        return False
    tag = cur["tag"]
    time.sleep(0.03)                      # let the X server finish the swap's PutImage before the grab
    a = state()
    png = os.path.join(OUT, tag + ".png")
    dt_scrot, n_grabs = scrot_stable(png)
    b = state()
    snap = {k[2:]: v for k, v in cur.items() if k.startswith("w_")}
    rec = {"file": tag + ".png", "tag": tag, "seq": cur.get("seq"), "swapno": cur.get("swapno"), "frame": cur.get("frame"), "ev_n": cur.get("ev_n"), "lag": cur.get("lag"),
           "label": {k: snap.get(k) for k in ("srmode", "srframe", "gs_state", "gs_frame", "mmm", "gcbk", "fow_mode", "fow_frame")},
           "snapshot": snap, "live": {k: b.get(k) for k in ("srmode", "srframe", "gs_state", "gs_frame", "mode", "gcbk", "fow_mode", "fow_frame", "gc", "life")},
           "stable": {k: a[k] for k in ("srmode", "srframe", "gs_state", "gs_frame", "mode", "gcbk")} == {k: b[k] for k in ("srmode", "srframe", "gs_state", "gs_frame", "mode", "gcbk")},
           "t_wall": round(time.time() - T0, 3), "scrot_s": round(dt_scrot, 3), "grabs": n_grabs}
    if GL and tag in GL_TAGS:
        rec["gl"] = gl_copy(tag, cur.get("swapno"))
    SHOTS.write(json.dumps(rec, sort_keys=True) + "\n")
    SHOTS.flush()
    TAGS_DONE.add(tag)
    sn = snap
    say("shot %-14s ev=%s swap=%s sr=%s/%s gs=%s/%s mmm=%s gcbk=%x fow=%s/%s lag=%s gl=%s" % (
        tag, cur.get("ev_n"), cur.get("swapno"), sn.get("srmode"), sn.get("srframe"), sn.get("gs_state"), sn.get("gs_frame"), sn.get("mmm"), sn.get("gcbk") & 0xffffffff,
        sn.get("fow_mode"), sn.get("fow_frame"), cur.get("lag"), (rec.get("gl") or {}).get("frame", (rec.get("gl") or {}).get("err", "-")) if GL else "-"))
    resume()
    return True


def service_stop():
    """Called from the recorder loop: if the gate stopped the process, handle it."""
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


# ------------------------------------------------------------------------------------------------ the probe machinery (copied from orig_physics_probe.sh)
COLS = ["wall", "frame", "speed", "runDist", "distStop", "notch", "brake", "gc", "gsense", "airbp", "airbpbk", "bpbk", "runmove", "rc", "lim", "event", "gcbk", "mode",
        "srmode", "srframe", "stmode", "stcnt", "tcmode", "life", "reacc"]
CSVF = open(os.path.join(OUT, "probe.csv"), "w", newline="")
W = csv.writer(CSVF)
W.writerow(COLS)
_last = [None]
_event = [""]
NEAR = [False]
JUDGED = [None]
GLARMED = [False]


def rec():
    if service_stop():
        pass
    free_run_update()
    s = state()
    k = (s["secs"], s["tcnt"])
    if k != _last[0] and JUDGED[0] is None:
        _last[0] = k
        W.writerow(["%.3f" % (time.time() - T0), s["secs"] * 60 + s["tcnt"], "%.6f" % s["speed"], "%.4f" % s["runDist"], "%.3f" % s["distStop"], s["notch"], s["brake"], s["gc"],
                    "%.4f" % s["gsense"], "%.2f" % s["airbp"], "%.2f" % s["airbpbk"], "%.2f" % s["bpbk"], "%.6f" % s["runmove"], "%.4f" % s["rc"], "%.1f" % s["lim"],
                    _event[0], s["gcbk"], s["mode"], s["srmode"], s["srframe"], s["stmode"], s["stcnt"], s["tcmode"], s["life"], s["reacc"]])
        _event[0] = ""
        CSVF.flush()
    # phase switches
    if not NEAR[0] and s["gc"] == 1 and s["mode"] == 2 and 0 < s["distStop"] < NEAR_M and s["speed"] > 0.0 and s["gs_state"] == 0 and s["srmode"] != 99:
        NEAR[0] = True
        write_plan("near")
        ARMED[0] = True
        tl("near", **{k2: s[k2] for k2 in ("speed", "distStop", "life", "secs", "tcnt")})
    if GL and NEAR[0] and not GLARMED[0] and s["distStop"] < 6.0 and 0.0 <= s["speed"] < GL_SPEED:
        open(GLDT_ARM, "w").close()
        GLARMED[0] = True
        say("GL ring armed: speed %.5f distStop %.3f" % (s["speed"], s["distStop"]))
        tl("gl_armed", speed=s["speed"], distStop=s["distStop"])
    if JUDGED[0] is None and (s["gcbk"] & 0x100) != 0 and s["mode"] in (2, 3) and NEAR[0]:
        JUDGED[0] = time.time()
        tl("judged", **{k2: s[k2] for k2 in ("speed", "runmove", "distStop", "gc", "gcbk", "mode", "life", "secs", "tcnt")})
        say("JUDGED: speed %.6f runmove %.6f distStop %.3f gc %d gcbk %x mode %d life %d" % (s["speed"], s["runmove"], s["distStop"], s["gc"], s["gcbk"], s["mode"], s["life"]))
    return s


def mark(msg):
    _event[0] = (_event[0] + "|" if _event[0] else "") + msg
    say("MARK " + msg)


def gframe(s):
    return s["secs"] * 60 + s["tcnt"]


def until(pred, timeout, label):
    """Wait for pred(state); `timeout` is GAME seconds."""
    s = rec()
    f0 = gframe(s)
    t0 = time.time()
    while gframe(s) - f0 < timeout * 60 and time.time() - t0 < float(E.get("UNTIL_WALL_S", "1500")) and alive():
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
        rec(); time.sleep(0.002)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)


def settle(sec):
    s = rec()
    f0 = gframe(s)
    t0 = time.time()
    while gframe(s) - f0 < sec * 60 and time.time() - t0 < 600 and alive():
        s = rec(); time.sleep(0.002)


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
        press(str(n), 0.12); settle(0.15)
    return rec()


def guard(s):
    return s["gc"] != 1 or s["distStop"] < 250.0


def finish_stop(why):
    mark("final stop (%s)" % why)
    set_notch(0)
    set_brake(1)
    until(lambda s: s["speed"] < 25.0, 90, "final stop B1")
    set_brake(8)
    until(lambda s: s["speed"] < 0.02, 60, "final stop standstill")
    settle(3)
    die(10, "the stop program failed before the judgement: " + why)


def accel_to(notch, vmax, label, timeout=120):
    mark("%s from %.1f" % (label, rec()["speed"]))
    set_notch(notch)
    s = until(lambda s: s["speed"] >= vmax or guard(s), timeout, "%s to %.0f" % (label, vmax))
    if guard(s):
        finish_stop("guard " + label)
    return s


# B1 steady stopping distance (m) from a speed (km/h): the original's own B1 run of phys7 (probe copy)
B1_TBL = [(0.0, 0.0), (0.5, 0.03), (1.0, 0.13), (1.5, 0.32), (2.0, 0.57), (2.5, 0.92), (3.0, 1.32), (4.0, 2.43), (5.0, 3.80),
          (6.0, 5.60), (8.0, 9.89), (10.0, 15.70), (15.0, 35.41), (20.0, 63.01), (25.0, 98.20), (30.0, 140.81), (35.0, 191.16),
          (40.0, 248.77), (45.0, 313.28), (49.76, 383.5), (55.0, 468.5), (60.0, 559.5)]
B1_LAG_S = 0.65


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


def drive_to_departure():
    """The probe's navigation: title -> Yamanote diagram 01 -> start check -> departure with P5."""
    time.sleep(40 * TS)
    say("title: Return")
    key("Return"); time.sleep(6 * TS)
    key("Return"); time.sleep(5 * TS)
    for _ in range(DIAGRAM_LINE):
        key("Right"); time.sleep(1.5 * TS)
    for _ in range(DIAGRAM_ROW):
        key("Down"); time.sleep(1.5 * TS)
    say("diagram row %02d selected: %s" % (DIAGRAM_ROW, fmt(state())))
    key("Return"); time.sleep(5 * TS)
    key("Return"); time.sleep(6 * TS)
    ok = False
    for attempt in range(6):
        key("0", 0.4); time.sleep(1.0 * TS)
        key("backslash", 0.4); time.sleep(1.0 * TS)
        for _ in range(9):
            key("bracketleft", 0.3); time.sleep(0.3 * TS)
        say("start check attempt %d: %s" % (attempt, fmt(state())))
        if wait_for(lambda: state()["gc"] in (260, 262, 1, 3), 20 * TS):
            ok = True
            break
    s = state()
    say("after start check: " + fmt(s))
    # EXPECT_LEG (default off): the first leg length in metres the chosen diagram must show (Chuo 13 = 1181.944); a wrong diagram (the line keys are not verified) aborts at once
    if E.get("EXPECT_LEG") and abs(s["distStop"] - float(E["EXPECT_LEG"])) > 5.0:
        scrot(os.path.join(OUT, "wrong_diagram.png"))
        die(8, "wrong diagram: distStop %.3f, expected %s" % (s["distStop"], E["EXPECT_LEG"]))
    if not ok:
        scrot(os.path.join(OUT, "fail.png"))
        die(6, "the run did not reach the departure state")
    if s["gc"] in (260, 262):
        key("0"); time.sleep(0.5 * TS)
        key("backslash"); time.sleep(0.5 * TS)
        for _ in range(9):
            key("bracketleft", 0.12); time.sleep(0.1 * TS)
        key("5"); time.sleep(0.5 * TS)
    last_ret = 0.0
    t0w = time.time()
    while time.time() - t0w < 900:
        s = rec()
        if s["gc"] == 1:
            break
        if time.time() - last_ret > 1.5 * TS:
            last_ret = time.time()
            press("Return", 0.15, minhold=0.0)      # gc 0: starts the run; gc 3 (pause menu): resumes it
        time.sleep(0.002)
    s = state()
    say("departure: " + fmt(s))
    s = rec()
    say("PROBE static: weight=%.4f josyaritsu=%.1f formation=%d limCr=%d lim=%.1f atc=%.1f speed=%.3f program=stopsta:fast" % (
        s["weight"], s["josy"], s["form"], s["limcr"], s["lim"], s["atc"], s["speed"]))
    if s["gc"] != 1:
        die(7, "not live (gc=%d)" % s["gc"])
    mark("live")
    tl("live", **{k: s[k] for k in ("gc", "life", "distStop", "speed")})


def stopsta_fast():
    V_REL, SWITCH_V, TAIL_M = 3.5, 14.8, 14.8
    # STOP_AIM_M (default 0.8) = how many metres short of the stop the roll-out model aims; the original's roll-out ends about 1.7 m further short than the model
    # on Yamanote 01 (st2: aim 0.8, judged at 2.470), so a smaller or negative aim gives a nearer stop (grade audit, item 4). STOP_VMAX (default 62) caps the cruise
    # speed (Chuo 13 posts 60 km/h at the start).
    AIM = float(E.get("STOP_AIM_M", "0.8"))
    VMAX = float(E.get("STOP_VMAX", "62.0"))
    R_STAR = AIM + roll_dist(V_REL)
    say("program stopsta:fast: P5 to %.0f, coast, B8, B1 below %.1f km/h, release at <= %.1f km/h when the predicted roll-out ends %.2f m short" % (VMAX, SWITCH_V, V_REL, AIM))
    accel_to(5, VMAX, "P5")
    set_notch(0)

    def t8(sp):
        v0 = sp / 3.6
        return 1.1 * ((v0 * v0 - (SWITCH_V / 3.6) ** 2) / (2 * 1.65) + v0 * 0.65) + TAIL_M + R_STAR

    s = until(lambda s: s["distStop"] <= t8(s["speed"]) or s["gc"] != 1, 400, "coast to the B8 point")
    mark("B8 from %.2f km/h, distStop %.3f life %d" % (s["speed"], s["distStop"], s["life"]))
    set_brake(8)
    s = until(lambda s: s["speed"] <= SWITCH_V or s["gc"] != 1, 100, "B8 to the switch speed")
    mark("B8 -> B1 at %.2f km/h distStop %.3f life %d" % (s["speed"], s["distStop"], s["life"]))
    set_brake(1)
    s = until(lambda s: (s["speed"] <= V_REL and s["distStop"] - roll_dist(s["speed"]) >= AIM) or s["speed"] == 0.0 or s["gc"] != 1, 150, "B1 to the release")
    mark("release B1 at %.3f km/h distStop %.3f (predicted stop %.2f) gc %d life %d" % (s["speed"], s["distStop"], s["distStop"] - roll_dist(min(s["speed"], V_REL)), s["gc"], s["life"]))
    if s["speed"] != 0.0:
        set_brake(0)
    s = until(lambda s: s["speed"] == 0.0 or s["gc"] != 1 or (s["gcbk"] & 0x100) != 0, 400, "roll to standstill")
    mark("rolled to standstill: distStop %.3f gc %d gcbk %x mode %d life %d" % (s["distStop"], s["gc"], s["gcbk"], s["mode"], s["life"]))


def chain_phase():
    """After the judgement: no key at all. Service the gate's stops until the next leg runs (rule leg_run) or the wall cap."""
    t0w = time.time()
    t_end = None
    last_report = 0.0
    while time.time() - t0w < END_WALL_S and alive():
        s = rec()
        end_tag = E.get("END_TAG") or ((TAG_PREFIX[0] + "ev%04d" % max(EV_LIST)) if (TAG_PREFIX[0] or E.get("END_ON_LAST_EV", "0") == "1") else "leg_run")
        if end_tag in TAGS_DONE and t_end is None:
            t_end = time.time() + (float(E.get("AFTER_LEG_S", "60")) if E.get("STOPS", "1") == "1" else 0.0)
            say("leg_run reached; recording %s more wall seconds" % E.get("AFTER_LEG_S", "60"))
        if t_end is not None and time.time() > t_end:
            break
        if time.time() - last_report > 60:
            last_report = time.time()
            say("chain: ev stops %d sr=%s/%s gs=%s/%s mmm=%s gcbk=%x life=%d" % (len(TAGS_DONE), s["srmode"], s["srframe"], s["gs_state"], s["gs_frame"], s["mode"], s["gcbk"], s["life"]))
        time.sleep(0.002)
    tl("chain_end", alive=alive(), stops=len(TAGS_DONE))


# ------------------------------------------------------------------------------------------------ MODE=pause / MODE=over: per-logic-frame phases at the live start
# PHASES = "name=TRIGGER@ARMWORD/MASK@EVSPEC;name2=..." (one phase after the other at the live standstill, the process frozen at every requested logic frame of the phase):
#   TRIGGER  a key name (xdotool, e.g. Return / q / Down / Escape), "poke:0xADDR:VALUE" (a 32-bit write into the game, e.g. life 0 at 0x6d3300) or "none"
#   ARMWORD/MASK  the gate word whose rising edge (word & mask) starts the frame counter (pause_words.h: mnkey 0x800 = the menu key's decide bit; gc 0x200 = game over)
#   EVSPEC   logic frames since that edge, "a-b" ranges with an optional "/step", comma separated ("0-79,80-160/2")
# Needs the gate with the pause words (GATE_SO=~/hudres_lane/pause_gate.so, tools/lane/pause_gate_deploy.sh). Tags are <name>_ev<NNNN>; a final shot "<name>_end" is taken after the phase.
def parse_evspec(spec):
    out = []
    for part in spec.split(","):
        step = 1
        if "/" in part:
            part, st = part.split("/")
            step = int(st)
        if "-" in part:
            a, b = part.split("-")
            out += list(range(int(a), int(b) + 1, step))
        elif part:
            out.append(int(part))
    return out


def write_phase_plan(token, prefix, armword, armmask, evs):
    lines = ["mode stop", "sync1 1", "drain 1", "finish 1", "timeline 1", "arm %s %s %d" % (armword, armmask, token)]
    lines += ["rule EV %d %sev%04d" % (n, prefix, n) for n in evs]
    tmp = os.path.join(GDIR, "plan.tmp")
    with open(tmp, "w") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(tmp, os.path.join(GDIR, "plan.txt"))
    say("plan written (phase %s, arm %s & %s, token %d): %d EV rules" % (prefix, armword, armmask, token, len(evs)))


def poke32(addr, val):
    fd = os.open("/proc/%d/mem" % PID, os.O_RDWR)
    try:
        os.pwrite(fd, struct.pack("<i", val), addr)
    finally:
        os.close(fd)


def main_phases():
    find_window()
    write_plan("drive")
    NEAR[0] = True                      # rec() must not write the stop plan
    drive_to_departure()
    if E.get("LIVE_NOTCH0", "1") == "1":
        set_notch(0)
    settle(float(E.get("LIVE_SETTLE_S", "2")))
    say("live standstill: " + fmt(state()))
    tok = 0
    for ph in E["PHASES"].split(";"):
        name, rest = ph.split("=", 1)
        trig, armspec, evspec = rest.split("@")
        armword, armmask = armspec.split("/")
        evs = parse_evspec(evspec)
        tok += 1
        TAG_PREFIX[0] = name + "_"
        ARM_TOKEN[0] = tok
        write_phase_plan(tok, TAG_PREFIX[0], armword, armmask, evs)
        ARMED[0] = True
        expected = set(TAG_PREFIX[0] + "ev%04d" % n for n in evs)
        tl("phase_start", name=name, trigger=trig)
        if trig.startswith("poke:"):
            _, a, v = trig.split(":")
            poke32(int(a, 0), int(v, 0))
            say("phase %s: poked %s = %s" % (name, a, v))
        elif trig != "none":
            say("phase %s: key %s at %s" % (name, trig, fmt(state())))
            press(trig, 0.3, minhold=0.5)
        t0w = time.time()
        while time.time() - t0w < float(E.get("PHASE_WALL_S", "1500")) and alive() and not expected <= TAGS_DONE:
            rec()
            time.sleep(0.002)
        say("phase %s done: %d / %d stops, %.0f s wall" % (name, len(expected & TAGS_DONE), len(expected), time.time() - t0w))
        ARMED[0] = True
        p = os.path.join(OUT, name + "_end.png")
        scrot(p)
        gap = float(E.get("PHASE_GAP_S", "3"))
        t1 = time.time()
        while time.time() - t1 < gap * TS and alive():
            rec()
            time.sleep(0.002)
    say("done: %d stops" % len(TAGS_DONE))
    return 0


def main():
    if E.get("MODE", "stop") in ("pause", "over"):
        return main_phases()
    find_window()
    write_plan("drive")
    drive_to_departure()
    stopsta_fast()
    if JUDGED[0] is None:
        # The exact-zero frame is read between ttTrainGo (Speed floored to 0) and eventStopLine of the same logic frame (the first run, st1, died
        # here with "no judgement" one read after Speed became 0): give the frame loop up to 30 s of wall time to judge, then report.
        t_wait = time.time()
        while JUDGED[0] is None and time.time() - t_wait < 30 and alive():
            rec()
            time.sleep(0.002)
        s = rec()
        if JUDGED[0] is None and (s["gcbk"] & 0x100) == 0:
            tl("not_judged", **{k: s[k] for k in ("speed", "distStop", "gc", "gcbk", "mode", "life")})
            die(11, "no judgement: distStop %.3f gc %d gcbk %x mode %d" % (s["distStop"], s["gc"], s["gcbk"], s["mode"]))
    chain_phase()
    if E.get("STOPS", "1") == "2" and alive():
        # leg 2 runs by itself after the walk (mmm 1 -> 2); drive it to its stop with the same program and record the chain again
        TAG_PREFIX[0] = "s2_"
        ARM_TOKEN[0] = 2
        JUDGED[0] = None
        NEAR[0] = False          # rec() writes the "near" plan again (the new arm token, the s2_ rules) when DistStop < NEAR_M
        GLARMED[0] = False
        say("second stop: leg 2 is live: %s" % fmt(state()))
        write_plan("drive")
        stopsta_fast()
        if JUDGED[0] is None:
            t_wait = time.time()
            while JUDGED[0] is None and time.time() - t_wait < 30 and alive():
                rec()
                time.sleep(0.002)
            s = rec()
            if JUDGED[0] is None and (s["gcbk"] & 0x100) == 0:
                die(12, "no judgement at the second stop: distStop %.3f gc %d gcbk %x mode %d" % (s["distStop"], s["gc"], s["gcbk"], s["mode"]))
        chain_phase()
    say("done: %d stops" % len(TAGS_DONE))
    try:
        os.remove(GLDT_ARM)
    except OSError:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
