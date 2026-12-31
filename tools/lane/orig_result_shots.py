#!/usr/bin/env python3
"""orig_result_shots.py - RUNS ON THE RPi5 (started by tools/lane/orig_result_capture2.sh, which owns Xvfb and the dgf process).

Drives the ORIGINAL game from the title to the live Osaki standstill of Yamanote diagram 01 (the same start sequence, retries and
key presses as tools/lane/orig_result_capture.sh), forces life = 0, waits for the GAME OVER "Continue?" prompt, selects "No" (Down, then
q = CONFIRM), and records the result ("Get Credit") screen frame-synchronously.

MODE
  gate   the LD_PRELOAD frame gate (tools/lane/result_gate.c) stops the whole process with SIGSTOP right after the eglSwapBuffers of
         the requested frame (rule list in plan.txt); this driver then reads the counters twice, takes the scrot, optionally copies
         the GL tracer ring files, and sends SIGCONT to exactly that pid. The labels are DRAW-TIME states (see result_gate.c).
  block  as gate, but the hook blocks in the game thread until $OUT/go appears (other threads keep running; no SIGSTOP)
  poll   no preload: this driver polls the counters (~1 ms) and SIGSTOPs the pid itself when (resultput, cnt) reaches a target; the
         picture may be one frame older than the counters (the swap is not observed): counters before/after are recorded
  watch  no stops, no scrot: only the timeline (answer to "does the original survive the No path", fps)
  yes    the game-over "Yes" (retry) sequence instead of the result screen: decide with the cursor on Yes, gate stops by the rules of
         ~/result_lane/yes_sched.txt (EV n = n-th logic frame since the decision; W <word> <v> = first frame with that counter value);
         YES_PROBE=1 only logs every logic frame after the decision (ev= columns of stamps.log) to plan the schedule
  smoke  title screen only: a few stops at fixed swap numbers (checks SIGSTOP/SIGCONT behaviour and the swap timing)

Seeds (menu_topneeds, see local/research/result_screen_original_evidence_2026-10-20.md):
  Z natural (no seeding)   A 5 stations, score 123456, [5]=1 [6]=1   B 11, 1234567, 0, 0   C 30, 4321, 0, 1   D 1, 99999, 1, 0

Environment (set by the shell wrapper): OUT DISP DGF_PID SEED MODE GL ORIG_TS RGATE_DIR GLDT_OUT; optional S2LIST S4LIST POSTLIST
PRE_STEP PRE_N DECIDE_CNT (comma lists) override the presets.
"""
import json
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
SEED = E.get("SEED", "Z").upper()
MODE = E.get("MODE", "gate")
GL = E.get("GL", "0") == "1"
GDIR = E.get("RGATE_DIR", OUT)
GLDT_OUT = E.get("GLDT_OUT", "")
GLDT_ARM = os.path.join(OUT, "gl_arm")
# SYNC1 (default on): the gate forces ONE update step per rendered frame (no frame limiter, no catch-up); see result_gate.c
SYNC1 = int(E.get("SYNC1", "1"))
# DRAIN (default on): lockstep, the logic thread waits until each frame is on screen before it starts the next (see result_gate.c)
DRAIN = int(E.get("DRAIN", "1"))
# FINISH (default off; the batch turns it on for a retry after a crash): glFinish() after every swap, so the llvmpipe rasteriser never lags behind (avoids the use-after-free crash, see result_gate.c)
FINISH = int(E.get("FINISH", "0"))
ENV = dict(os.environ, DISPLAY=DISP)
T0 = time.time()

SEEDS = {"Z": None, "A": (5, 123456, 1, 1), "B": (11, 1234567, 0, 0), "C": (30, 4321, 0, 1), "D": (1, 99999, 1, 0)}
S2_FULL = [0, 1, 2, 3, 5, 8, 12, 16, 20, 24, 32, 40, 48, 50, 52, 56, 60, 64, 72, 80, 88, 96, 104, 108, 112, 116, 120, 130, 140, 150, 154,
           158, 164, 180, 200]
S4_FULL = [0, 2, 4, 8, 10, 16, 20, 24, 32, 40, 48, 56, 64, 72, 80]
POST_FULL = [1, 11, 21, 31, 41, 51, 61]   # swaps after the "return" frame (S4 80): draw-time cnt 81, 91 .. 141
S2_RED = [0, 40, 100, 120, 160]
S4_RED = [0, 16, 40]
S2_GL = [0, 24, 60, 110, 160]
S4_GL = [10, 30]
POST_RED = [1, 21, 61]


def ilist(name, default):
    v = E.get(name)
    return [int(x) for x in v.split(",") if x != ""] if v is not None else default


if MODE == "poll":
    S2L, S4L, POSTL, PRE_STEP, PRE_N = ilist("S2LIST", [0, 40, 100]), ilist("S4LIST", [0, 16]), [], 0, 0
elif GL:
    S2L, S4L, POSTL, PRE_STEP, PRE_N = ilist("S2LIST", S2_GL), ilist("S4LIST", S4_GL), [], 0, 0
elif SEED in ("C", "D"):
    S2L, S4L, POSTL, PRE_STEP, PRE_N = ilist("S2LIST", S2_RED), ilist("S4LIST", S4_RED), ilist("POSTLIST", POST_RED), 2, 12
else:
    S2L, S4L, POSTL, PRE_STEP, PRE_N = ilist("S2LIST", S2_FULL), ilist("S4LIST", S4_FULL), ilist("POSTLIST", POST_FULL), 1, 24
PRE_STEP = int(E.get("PRE_STEP", PRE_STEP))
PRE_N = int(E.get("PRE_N", PRE_N))
# the "decide" key of state 2: after the flag 0x6e1380 became 1 (state 2 cnt 154) and 40 more frames, but not before the last
# requested state-2 shot (+6 frames of margin for the key to reach the game)
DECIDE_CNT = int(E.get("DECIDE_CNT", max(154 + 40, (max(S2L) + 6) if S2L else 0)))

# ------------------------------------------------------------------------------------------------ memory
A = dict(
    rp=0x6e1378, cnt=0x6e137c, flag=0x6e1380, aw_st=0x6e1384, aw_score=0x6e1388, aw_nodmg=0x6e138c, aw_cond=0x6e1390, aw_total=0x6e1394,
    secret=0x6e1398, stations=0x6e139c,
    top0=0x6dcb2c, top1=0x6dcb30, top2=0x6dcb34, top3=0x6dcb38, top4=0x6dcb3c, top5=0x6dcb40, top6=0x6dcb44,
    credits=0x6e3d88,
    creditput=0x6ce4f8, cr_alpha=0x6ce4fc, cr_fade=0x6ce500, cr_stagger=0x6ce504, cr_disp=0x6ce510,
    titput=0x6e1698, tit_cnt=0x6e169c,
    explmsg=0x6ce548, ex_4c=0x6ce54c, ex_50=0x6ce550, ex_54=0x6ce554, ex_58=0x6ce558, ex_5c=0x6ce55c,
    menuinfo=0x6dca60, sp_fade=0x6dca64, sp_6c=0x6dca6c, sp_70=0x6dca70, subproc=0x6dcb64, mmm=0x6d74d4, loadcnt=0x6d67d4,
    # game over block (as orig_result_capture.sh) and the sim state
    gc=0x6d74cc, life=0x6d3300, go_sel=0x6d7430, go_mainSt=0x6d745c, go_contMde=0x6d744c, go_toneMode=0x6d7450, go_toneFrm=0x6d74bc,
    go_curSt=0x6d742c, go_contSt=0x6d7460, go_contFrm=0x6d7464, go_contCnt=0x6d74c0, stInt=0x6d5494, st14=0x6ec150,
    fo_mode=0x6d74f4, fo_frame=0x6d74f8, stIntMode=0x6d5498, mapCnt=0x6d54a8, openCnt=0x6d54ac, dispEnd=0x6d54b0, routeCnt=0x6d54b4,
    sCnt=0x6d7970, sWait=0x6d7974, sMode=0x6d7978, sDoor=0x6d7980, fi_mode=0x6d74ec, fi_frame=0x6d74f0, sm_state=0x6d4bf0, sm_fade=0x6d4bf8,
)
SIMPLE = ["gc", "mmm", "life", "go_sel", "go_mainSt", "go_contMde", "go_toneMode", "go_curSt", "go_toneFrm", "st14"]


class Mem:
    def __init__(self, pid):
        self.fd = os.open("/proc/%d/mem" % pid, os.O_RDWR)

    def rd(self, a, f="i"):
        return struct.unpack("<" + f, os.pread(self.fd, 4, a))[0]

    def wr(self, a, v, f="i"):
        os.pwrite(self.fd, struct.pack("<" + f, v), a)


M = None


def say(msg):
    line = "%8.2f %s" % (time.time() - T0, msg)
    print(line)
    sys.stdout.flush()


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


def core():
    return {k: M.rd(A[k]) for k in ("rp", "cnt", "flag", "top0")}


def simple():
    return {k: M.rd(A[k]) for k in SIMPLE}


def snap_full():
    c = {}
    for k, a in A.items():
        try:
            c[k] = M.rd(a)
        except Exception:
            c[k] = None
    rows = []
    for r in range(5):
        row = {}
        try:
            mv = M.rd(0x6e1450 + 4 * r, "I")
            gp = M.rd(0x6e1464 + 4 * r, "I")
            row["mv_ptr"] = mv
            if mv:
                row["x"] = round(M.rd(mv, "f"), 3)
                row["y"] = round(M.rd(mv + 4, "f"), 3)
                row["tx"] = M.rd(mv + 0x24)
                row["ty"] = M.rd(mv + 0x28)
                row["done"] = M.rd(mv + 0x34)
            if gp:
                row["base_x"] = M.rd(gp)
                row["base_y"] = M.rd(gp + 4)
        except Exception as e:
            row["err"] = str(e)
        rows.append(row)
    return {"c": c, "rows": rows}


def xdo(*a):
    return subprocess.run(["xdotool", *a], env=ENV, capture_output=True, text=True, timeout=10).stdout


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


META = {"seed": SEED, "sync1": SYNC1, "drain": DRAIN, "finish": FINISH, "mode": MODE, "gl": GL, "orig_ts": TS, "s2": S2L, "s4": S4L, "post": POSTL, "pre_step": PRE_STEP, "pre_n": PRE_N,
        "decide_cnt": DECIDE_CNT, "top0_cleared": False, "top0_before": None, "topneeds_before": None}


def write_meta():
    try:
        with open(os.path.join(OUT, "meta.json"), "w") as f:
            json.dump(META, f, indent=1, sort_keys=True)
    except Exception:
        pass


def scrot_stable(path, tries=4):
    """Grab until two consecutive grabs of the (frozen) game are byte-identical: the swap's PutImage may still be in flight to Xvfb."""
    t = time.time()
    n = 0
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
def write_plan(prereset, rules, extra=()):
    lines = ["mode %s" % ("block" if MODE == "block" else "stop"), "prereset %d" % prereset, "sync1 %d" % SYNC1, "drain %d" % DRAIN, "finish %d" % FINISH]
    sd = SEEDS.get(SEED)
    if sd:
        st, sc, a5, a6 = sd
        lines.append("seed %x=%d %x=%d %x=%d %x=%d" % (A["top2"], st, A["top3"], sc, A["top5"], a5, A["top6"], a6))
    lines += list(extra)
    lines += ["rule %s %d %s" % (k, v, t) for (k, v, t) in rules]
    tmp = os.path.join(GDIR, "plan.tmp")
    with open(tmp, "w") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(tmp, os.path.join(GDIR, "plan.txt"))
    say("plan written: %d rules, seed %s" % (len(rules), SEED))


def build_rules():
    r = []
    for k in range(PRE_N):
        r.append(("PRE", k * PRE_STEP, "pre_%03d" % (k * PRE_STEP)))
    for c in S2L:
        r.append(("S2", c, "s2_c%03d" % c))
    for c in S4L:
        r.append(("S4", c, "s4_c%03d" % c))
    for c in POSTL:
        r.append(("POST", c, "post_%03d" % c))
    return r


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
    if MODE == "block":
        open(os.path.join(GDIR, "go"), "w").close()
        return
    os.kill(PID, signal.SIGCONT)
    t0 = time.time()
    while time.time() - t0 < 2 and proc_state() in ("T", "t"):
        time.sleep(0.001)


SHOT_N = [0]
LAST_SEQ = [0]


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
        # gldt's frame index counts the same eglSwapBuffers calls as the gate's swap index: a different newest frame means the tracer was not
        # recording the frame that the gate stopped on (armed too late)
        return {"err": "newest recorded GL frame %d is not the stopped swap %d" % (n, swapno), "frames_log": line}
    dst = os.path.join(OUT, "gl", tag)
    os.makedirs(dst, exist_ok=True)
    res = {"frame": n, "frames_log": line}
    for nm in ("fr_%d.jsonl" % n, "geo_%d.bin" % n, "shot_%d.ppm" % n):
        src = os.path.join(GLDT_OUT, nm)
        if os.path.exists(src):
            subprocess.run(["cp", src, dst], check=False)
            res[nm.split("_")[0] + ("_ppm" if nm.endswith(".ppm") else "")] = os.path.getsize(os.path.join(dst, nm))
    # the neighbouring frames' lines of frames.log (counter stamps) document the frame <-> counter mapping
    try:
        with open(os.path.join(GLDT_OUT, "frames.log")) as f:
            open(os.path.join(dst, "frames_tail.txt"), "w").write("".join(f.readlines()[-8:]))
    except Exception:
        pass
    return res


def handle_stop(cur):
    """The process is (about to be) stopped at a gate rule. Record, then resume."""
    t_det = time.time()
    if MODE != "block":
        if not wait_stopped():
            say("stop %s: process did not stop (state %s)" % (cur.get("tag"), proc_state()))
            return False
    tag = cur["tag"]
    time.sleep(0.03)                      # let the X server finish the swap's PutImage before the grab
    a = snap_full()
    png = os.path.join(OUT, tag + ".png")
    dt_scrot, n_grabs = scrot_stable(png)
    b = snap_full()
    stable = a["c"] == b["c"] and a["rows"] == b["rows"]
    # the gate's snapshot of the LOGIC frame that was just presented (the logic thread is usually ahead of the draw thread: the live
    # memory read above is the state some frames later and is kept as c_live)
    snap = {k[2:]: v for k, v in cur.items() if k.startswith("w_")}
    rows = []
    for r in range(5):
        rows.append({"mv_ptr": cur.get("r%d_mv" % r), "x": cur.get("r%d_x" % r), "y": cur.get("r%d_y" % r), "tx": cur.get("r%d_tx" % r),
                     "ty": cur.get("r%d_ty" % r), "done": cur.get("r%d_done" % r), "base_x": cur.get("r%d_bx" % r), "base_y": cur.get("r%d_by" % r)})
    use_snap = bool(snap)
    rec = {"file": tag + ".png", "tag": tag, "mode": MODE, "seed": SEED, "stop": {k: v for k, v in cur.items() if not (k.startswith("w_") or k[:1] == "r" and k[1:2].isdigit())},
           "stable": stable, "label": {"rp": cur.get("dr_rp"), "cnt": cur.get("dr_cnt")}, "post": {"rp": cur.get("rp"), "cnt": cur.get("cnt")},
           "t_wall": round(time.time() - T0, 3), "scrot_s": round(dt_scrot, 3), "grabs": n_grabs,
           "c": snap if use_snap else b["c"], "rows": rows if use_snap else b["rows"], "c_live": b["c"], "rows_live": b["rows"],
           "snapshot": "gate" if use_snap else "live"}
    if not stable:
        rec["c_before_scrot"] = a["c"]
    if GL:
        rec["gl"] = gl_copy(tag, cur.get("swapno"))
    SHOTS.write(json.dumps(rec, sort_keys=True) + "\n")
    SHOTS.flush()
    cc = rec["c"]
    say("shot %-10s label=(%s,%s) post=(%s,%s) live=(%s,%s) lag=%s skip=%s flag=%s awards=%s credits=%s stable=%s scrot=%.2fs" % (
        tag, cur.get("dr_rp"), cur.get("dr_cnt"), cur.get("rp"), cur.get("cnt"), b["c"]["rp"], b["c"]["cnt"], cur.get("lag"), cur.get("skip"), cc["flag"],
        [cc[k] for k in ("aw_st", "aw_score", "aw_nodmg", "aw_cond", "aw_total")], cc["credits"], stable, dt_scrot))
    resume()
    return True


# ------------------------------------------------------------------------------------------------ the drive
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
    say("window %s" % WIN)


def drive_to_live():
    time.sleep(40 * TS)
    key("Return"); time.sleep(6 * TS)
    key("Return"); time.sleep(5 * TS)
    key("Down"); time.sleep(1.5 * TS)
    key("Return"); time.sleep(5 * TS)
    key("Return"); time.sleep(6 * TS)
    ok = False
    for attempt in range(6):
        key("0", 0.4); time.sleep(1.0 * TS)
        key("backslash", 0.4); time.sleep(1.0 * TS)
        for _ in range(9):
            key("bracketleft", 0.3); time.sleep(0.3 * TS)
        say("start check attempt %d: %s" % (attempt, simple()))
        if wait_for(lambda: M.rd(A["gc"]) in (260, 262, 1, 3), 20 * TS):
            ok = True
            break
    if not ok:
        scrot(os.path.join(OUT, "fail.png"))
        die(6, "the run did not reach the departure state")
    if M.rd(A["gc"]) in (260, 262):
        key("0"); time.sleep(0.5 * TS)
        key("backslash"); time.sleep(0.5 * TS)
        for _ in range(9):
            key("bracketleft", 0.12); time.sleep(0.1 * TS)
    t_live = time.time()
    while time.time() - t_live < 200 and alive():
        s = simple()
        if s["gc"] == 1 and s["mmm"] == 2:
            break
        key("Return"); time.sleep(1.5 * TS)
    time.sleep(3 * TS)
    s = simple()
    say("live: %s" % s)
    if s["gc"] == 3:
        key("Return"); time.sleep(2 * TS)
        s = simple()
    if s["gc"] != 1 or s["mmm"] != 2:
        scrot(os.path.join(OUT, "fail_notlive.png"))
        die(7, "not live (gc=%d mmm=%d)" % (s["gc"], s["mmm"]))
    tl("live", **s)


def wait_prompt():
    """life = 0, wait for the Continue? prompt (cursor on Yes)."""
    M.wr(A["life"], 0)
    say("life written 0: %s" % simple())
    tl("life0")
    t_over = time.time()
    seen = False
    while time.time() - t_over < 150 and alive():
        s = simple()
        if s["go_mainSt"] == 2 and s["go_contMde"] == 0 and s["go_curSt"] == 0:
            seen = True
            break
        time.sleep(0.2)
    tl("prompt", seen=seen, dt=round(time.time() - t_over, 2), **simple())
    if not seen:
        die(8, "game over prompt not seen")
    time.sleep(1.0 * TS)


def game_over_yes():
    wait_prompt()
    sel = M.rd(A["go_sel"])
    say("prompt, cursor: sel=%d (0 = Yes): %s" % (sel, simple()))
    if sel != 0:
        die(9, "the prompt does not open on Yes (sel=%d)" % sel)


def game_over_no():
    """life = 0, wait for the prompt, choose No (Down + q). Returns once the cursor is on No (q is sent by the caller)."""
    wait_prompt()
    for i in range(4):
        key("Down"); time.sleep(0.8 * TS)
        if M.rd(A["go_sel"]) == 1:
            break
    say("prompt, No selected: %s" % simple())
    if M.rd(A["go_sel"]) != 1:
        die(9, "could not select No (sel=%d)" % M.rd(A["go_sel"]))
    time.sleep(1.0 * TS)


def final_checks():
    top0 = M.rd(A["top0"])
    META["topneeds_before"] = [M.rd(A["top0"] + 4 * i) for i in range(7)]
    META["top0_before"] = top0
    say("menu_topneeds before the decision: %s" % META["topneeds_before"])
    if top0 != 0:
        say("note: menu_topneeds[0]=%d before the decision; clearing it so the PRE counter and the seed key on the real commit" % top0)
        META["top0_cleared"] = True
        M.wr(A["top0"], 0)
    write_meta()


def result_phase():
    """Gate/block/poll: record the result screen after q."""
    final_checks()
    rules = build_rules() if MODE in ("gate", "block") else []
    if MODE in ("gate", "block"):
        write_plan(int(time.time()) & 0x7fffffff, rules)
        time.sleep(0.2)
    # GL runs: the tracer ring is armed when the result is wanted (menu_topneeds[0] == 1, about a dozen frames before the screen starts)
    # and disarmed at the end, so the heavy 3D frames of the game over are not recorded
    gl_armed = False
    t_q = time.time()
    tl("q_sent", **simple())
    key("q", 0.15)
    say("q sent (No decided): %s" % simple())
    handled = set()
    phase_t = {}
    prev = None
    decided = False
    t_end_wait = None
    last_post = None
    deadline = time.time() + 900
    seed_done = SEED == "Z"
    sd = SEEDS.get(SEED)
    poll_targets = [("S2", c) for c in S2L] + [("S4", c) for c in S4L]
    poll_next = 0
    n_expected = len(rules)
    while time.time() < deadline:
        s = proc_state()
        if s is None or s == "Z":
            break
        if MODE in ("gate", "block"):
            cur = read_stop() if (s in ("T", "t") or MODE == "block") else None
            if cur and cur.get("seq", 0) > LAST_SEQ[0]:
                LAST_SEQ[0] = cur["seq"]
                if handle_stop(cur):
                    handled.add(cur["tag"])
                    for rp_ in (cur.get("dr_rp"), cur.get("rp")):
                        if rp_ in (2, 4) and rp_ not in phase_t:
                            phase_t[rp_] = time.time()
                    if cur["tag"].startswith("post_"):
                        last_post = time.time()
                continue
            if s in ("T", "t"):
                time.sleep(0.002)
                continue
        try:
            c = core()
        except Exception:
            time.sleep(0.01)
            continue
        if GL and not gl_armed and c["top0"] == 1:
            open(GLDT_ARM, "w").close()
            gl_armed = True
        key_t = (c["rp"], c["top0"] == 1)
        if key_t != prev:
            tl("change", rp=c["rp"], cnt=c["cnt"], flag=c["flag"], top0=c["top0"], mmm=M.rd(A["mmm"]), loadcnt=M.rd(A["loadcnt"]))
            if c["rp"] not in phase_t:
                phase_t[c["rp"]] = time.time()
            prev = key_t
        if MODE == "poll":
            if sd and not seed_done and c["top0"] == 1 and c["rp"] == 0:
                for a_, v_ in zip((A["top2"], A["top3"], A["top5"], A["top6"]), sd):
                    M.wr(a_, v_)
                seed_done = True
                tl("seed_written_by_poll")
            if poll_next < len(poll_targets):
                kind, tc = poll_targets[poll_next]
                want_rp = 2 if kind == "S2" else 4
                if c["rp"] == want_rp and c["cnt"] >= tc + 1:
                    before = dict(c)
                    os.kill(PID, signal.SIGSTOP)
                    wait_stopped()
                    cur = {"tag": "%s_c%03d" % (kind.lower(), tc), "dr_rp": want_rp, "dr_cnt": tc, "rp": None, "cnt": None,
                           "seq": poll_next + 1, "poll_before": before}
                    c2 = core()
                    cur["rp"], cur["cnt"] = c2["rp"], c2["cnt"]
                    a = snap_full()
                    dt = scrot(os.path.join(OUT, cur["tag"] + ".png"))
                    b = snap_full()
                    rec = {"file": cur["tag"] + ".png", "tag": cur["tag"], "mode": "poll", "seed": SEED, "stop": cur,
                           "stable": a["c"] == b["c"], "label": {"rp": want_rp, "cnt": tc, "approx": True},
                           "post": {"rp": c2["rp"], "cnt": c2["cnt"]}, "t_wall": round(time.time() - T0, 3),
                           "scrot_s": round(dt, 3), "c": b["c"], "rows": b["rows"]}
                    SHOTS.write(json.dumps(rec, sort_keys=True) + "\n"); SHOTS.flush()
                    say("poll shot %s before=%s stopped=%s stable=%s" % (cur["tag"], before, c2, rec["stable"]))
                    os.kill(PID, signal.SIGCONT)
                    poll_next += 1
                elif c["rp"] == want_rp and c["cnt"] > tc + 1:
                    poll_next += 1
                    say("poll target %s %d missed (cnt=%d)" % (kind, tc, c["cnt"]))
        # the state-2 decision key, a configurable number of frames after the highlight of the last row finished
        if (not decided) and c["rp"] == 2 and c["flag"] == 1 and c["cnt"] >= DECIDE_CNT:
            decided = True
            tl("decide_key", cnt=c["cnt"])
            key("q", 0.15)
            say("decide key q sent at cnt=%d" % c["cnt"])
        if c["rp"] == 0 and 4 in phase_t:
            if t_end_wait is None:
                t_end_wait = time.time()
            done_posts = all(("post_%03d" % p) in handled for p in POSTL) if MODE in ("gate", "block") else True
            if done_posts and time.time() - t_end_wait > (3 * TS if MODE in ("gate", "block") else 8 * TS):
                break
            if time.time() - t_end_wait > 40 * TS:
                say("post phase timeout")
                break
        time.sleep(0.001 if MODE == "poll" else 0.003)
    say("result phase ended: state=%s handled=%d/%d" % (proc_state(), len(handled), n_expected))
    tl("result_end", handled=len(handled), expected=n_expected, state=str(proc_state()))
    if MODE in ("gate", "block"):
        missing = [t for (_, _, t) in rules if t not in handled]
        say("rules not fired: %s" % missing)
        tl("rules_not_fired", tags=missing)
    if alive():
        scrot(os.path.join(OUT, "final.png"))
    try:
        os.remove(GLDT_ARM)
    except OSError:
        pass
    return alive()


def stamps_ev():
    """Newest ev= value (logic frames since the decision) of the gate's stamps.log, or None."""
    try:
        with open(os.path.join(GDIR, "stamps.log"), "rb") as f:
            f.seek(0, 2)
            n = f.tell()
            f.seek(max(0, n - 6000))
            lines = f.read().decode("latin1").splitlines()
        for ln in reversed(lines):
            if ln.startswith("L ") and " ev=" in ln:
                return int(ln.split(" ev=")[1].split()[0])
    except Exception:
        pass
    return None


def yes_phase():
    """The game-over Yes (retry) sequence. YES_PROBE=1: no stops, the gate only logs every logic frame after the decision (ev_n,
    mmm, gc, fadeOutMap mode/frame, ...) so a schedule can be planned; otherwise the rules of the schedule file (plan 'rule' lines,
    default ~/result_lane/yes_sched.txt) are fired and a scrot is taken at each."""
    probe = E.get("YES_PROBE", "0") == "1"
    ev_max = int(E.get("EV_MAX", "700"))
    sched = []
    sp = E.get("YES_SCHED", os.path.expanduser("~/result_lane/yes_sched.txt"))
    if not probe and os.path.exists(sp):
        sched = [ln.strip() for ln in open(sp) if ln.strip().startswith("rule ")]
    META["yes_probe"] = probe
    META["yes_rules"] = len(sched)
    token = int(time.time()) & 0x7fffffff
    lines = ["mode %s" % ("block" if MODE == "block" else "stop"), "prereset %d" % token, "sync1 %d" % SYNC1, "drain %d" % DRAIN, "finish %d" % FINISH, "evmark %d" % token] + sched
    tmp = os.path.join(GDIR, "plan.tmp")
    with open(tmp, "w") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(tmp, os.path.join(GDIR, "plan.txt"))
    say("yes plan written: %d rules, probe=%s" % (len(sched), probe))
    time.sleep(0.3)
    tl("q_sent", **simple())
    key("q", 0.15)
    say("q sent (Yes decided): %s" % simple())
    tags = [ln.split()[-1] for ln in sched]
    handled = set()
    deadline = time.time() + (600 if probe else 1500)
    t_done = None
    phase2 = not (E.get("YES_HUD_N", "100") != "0" and not probe)      # phase 2 = press Return when the retried intro waits, then sample the HUD slide-in
    hud_n = int(E.get("YES_HUD_N", "100"))
    hud_step = int(E.get("YES_HUD_STEP", "3"))
    hud_tags = []
    while time.time() < deadline:
        s = proc_state()
        if s is None or s == "Z":
            break
        if s in ("T", "t"):
            cur = read_stop()
            if cur and cur.get("seq", 0) > LAST_SEQ[0]:
                LAST_SEQ[0] = cur["seq"]
                if handle_stop(cur):
                    handled.add(cur["tag"])
                continue
            time.sleep(0.002)
            continue
        ev = stamps_ev()
        if probe and ev is not None and ev >= ev_max:
            break
        if not probe and all(tg in handled for tg in tags):
            if not phase2:
                # the retried intro stops at the route-map panel (startMapFunc cnt 52 in the probe) until Return is pressed (the drive scripts
                # do the same): wait for it to wait, press Return, sample the following frames (door close, HUD slide-in, live run)
                try:
                    scnt, smode = M.rd(A["sCnt"]), M.rd(A["sMode"])
                except Exception:
                    scnt, smode = 0, 0
                if scnt >= 52 and smode == 2:
                    token2 = (int(time.time()) + 1) & 0x7fffffff
                    hud_tags = ["hud_ev%03d" % (k * hud_step) for k in range(hud_n)]
                    lines2 = lines + ["evnow %d" % token2] + ["rule EV %d %s" % (k * hud_step, hud_tags[k]) for k in range(hud_n)]
                    tmp2 = os.path.join(GDIR, "plan.tmp")
                    with open(tmp2, "w") as f:
                        f.write("\n".join(lines2) + "\n")
                    os.replace(tmp2, os.path.join(GDIR, "plan.txt"))
                    time.sleep(0.3)
                    tl("return_pressed", sCnt=scnt, sMode=smode, **simple())
                    key("Return", 0.15)
                    say("phase 2: Return pressed at the waiting intro (sCnt=%d sMode=%d), %d HUD frames scheduled" % (scnt, smode, hud_n))
                    phase2 = True
                    tags = tags + hud_tags
            else:
                t_done = t_done or time.time()
                if time.time() - t_done > 4:
                    break
        time.sleep(0.01)
    missing = [tg for tg in tags if tg not in handled]
    say("yes phase ended: state=%s handled=%d/%d ev=%s" % (proc_state(), len(handled), len(tags), stamps_ev()))
    tl("yes_end", handled=len(handled), expected=len(tags), missing=missing[:50], state=str(proc_state()))
    if alive():
        scrot(os.path.join(OUT, "final.png"))
    return alive()


def smoke_phase():
    time.sleep(20 * TS)
    # stamps.log is written every 16th swap while nothing is going on: use its newest swap index
    def newest_swap():
        try:
            with open(os.path.join(GDIR, "stamps.log")) as f:
                lines = [ln for ln in f.readlines()[-40:] if ln.startswith("D ")]
            return int(lines[-1].split()[2])
        except Exception:
            return None
    n = newest_swap()
    say("smoke: newest swap in stamps %s" % n)
    if n is None:
        die(10, "no stamps (the gate library is not loaded?)")
    base = n + 120
    rules = [("SW", base + d, "sw_%d" % d) for d in (0, 1, 2, 3, 30, 31, 90)]
    write_plan(1, rules)
    t0 = time.time()
    handled = 0
    while time.time() - t0 < 60 and alive() and handled < len(rules):
        s = proc_state()
        cur = read_stop() if (s in ("T", "t") or MODE == "block") else None
        if cur and cur.get("seq", 0) > LAST_SEQ[0]:
            LAST_SEQ[0] = cur["seq"]
            if handle_stop(cur):
                handled += 1
            continue
        time.sleep(0.002)
    say("smoke: %d/%d stops handled" % (handled, len(rules)))
    time.sleep(3)
    return alive()


def watch_only():
    """Natural run without any stop or scrot: the timeline only (counter changes with wall-clock stamps)."""
    final_checks()
    tl("q_sent", **simple())
    key("q", 0.15)
    say("q sent (No decided): %s" % simple())
    prev = None
    t_end = None
    seen4 = False
    deadline = time.time() + 420
    last_cnt = None
    scrot_every = float(E.get("SCROT_EVERY", "0"))      # >0: also take a scrot this often (the load of the old go3 harness)
    last_scrot = 0.0
    while time.time() < deadline and alive():
        if scrot_every > 0 and time.time() - last_scrot > scrot_every:
            scrot(os.path.join(OUT, "watch.png"))
            last_scrot = time.time()
        try:
            c = core()
            extra = (M.rd(A["mmm"]), M.rd(A["go_mainSt"]))
        except Exception:
            time.sleep(0.01)
            continue
        key_t = (c["rp"], c["top0"], extra)
        if key_t != prev:
            tl("change", rp=c["rp"], cnt=c["cnt"], flag=c["flag"], top0=c["top0"], mmm=extra[0], go_mainSt=extra[1], loadcnt=M.rd(A["loadcnt"]))
            prev = key_t
        if c["rp"] in (2, 4) and c["cnt"] != last_cnt:
            last_cnt = c["cnt"]
            tl("cnt", rp=c["rp"], cnt=c["cnt"])
        if c["rp"] == 4:
            seen4 = True
        if c["rp"] == 0 and seen4:
            if t_end is None:
                t_end = time.time()
            if time.time() - t_end > 12 * TS:
                break
        time.sleep(0.001)
    say("watch ended: state=%s" % proc_state())
    return alive()


def main():
    global M
    say("mode=%s seed=%s gl=%s ORIG_TS=%.1f pid=%d S2=%s S4=%s POST=%s PRE=%dx%d decide_cnt=%d" % (
        MODE, SEED, GL, TS, PID, S2L, S4L, POSTL, PRE_N, PRE_STEP, DECIDE_CNT))
    M = Mem(PID)
    find_window()
    if MODE == "smoke":
        smoke_phase()
        return 0
    drive_to_live()
    scrot(os.path.join(OUT, "live.png"))
    if MODE == "yes":
        game_over_yes()
        survived = yes_phase()
        META["game_alive_at_end"] = bool(survived)
        write_meta()
        say("done (game %s)" % ("alive" if survived else "DEAD"))
        return 0 if survived else 20
    game_over_no()
    if MODE == "watch":
        survived = watch_only()
    else:
        survived = result_phase()
    META["game_alive_at_end"] = bool(survived)
    META["proc_state_at_end"] = str(proc_state())
    write_meta()
    say("done (game %s)" % ("alive" if survived else "DEAD: it died during the result lane"))
    # rc 20 = the game process died (SIGSEGV is a known timing-dependent crash of the original at the menu open after the "No"
    # decision, see the evidence note); the batch script retries such runs
    return 0 if (survived or MODE == "watch") else 20     # a watch run reports a death through meta.json / exit.txt, it is data, not a failure


if __name__ == "__main__":
    try:
        rc = main()
    except SystemExit:
        raise
    except Exception as ex:
        import traceback
        traceback.print_exc()
        tl("exception", e=repr(ex), state=str(proc_state()))
        rc = 11
    sys.exit(rc)
