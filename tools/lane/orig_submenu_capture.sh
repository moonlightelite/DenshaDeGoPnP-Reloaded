#!/bin/bash
# orig_submenu_capture.sh TAG [LINE=0] [ROW=1] [MODE=full] [CHIP=0] [TARGETS=line:row,...] [GATE=0] [TRACE=1]
#
# Record the ORIGINAL's screens between the diagram confirm (Enter on a row of the line list) and the first gameplay frame
# (RPi5, native armhf, private Xvfb :97; never the tutorial diagram 00): the "Normal Mode / Route select" page (inLootMenu 0x1f7cf0,
# per frame procLootMenu 0x1f9214, loot_play 0x1f0bc8 = SubProc 5), its chip cursor, the Start Check (exam_play), the load and the
# intro.  A poll thread (2 ms) logs every change of the loot / menu / game-state words with a wall-clock stamp ("POLL" lines of
# poll.log), ffmpeg records the display (vid.mp4, 10 fps, the start stamp in poll.log) so every video frame can be tied to the loot counter,
# scrot takes PNG shots of the settled states ("SHOT" lines), and the GL command stream is traced (glxtrace_v.so, armed windows
# "TRACE name n0 n1") around the open, idle, move and confirm.
#
#   LINE  = Right presses on the line list before the Down presses (0 Yamanote, 1 Chuo, 2 Osaka, 3 Tokaido)
#   ROW   = Down presses (1 = diagram 01; 0 is the tutorial and is refused)
#   MODE  = full   : confirm -> loot page idle -> chips Right/Left walk -> back to CHIP -> confirm -> Start Check -> N+EB -> load -> intro
#           cancel : confirm -> loot page idle -> Escape (back to the list) -> confirm again -> idle -> Escape
#           keys   : like full but also probes Down/Up/q/c/space at the loot page (no confirm; ends with Escape)
#           pages  : the TOP menu pages: Museum (+ its two sub pages) and Options (+ the sub pages of rows 0..3), one PNG each (the black pillar
#                    boxes MaskL / MaskR of MenuFree 0x1ef7c0 / __init_fj 0x1ef4d0 on every page); LINE / ROW / CHIP are ignored (pass 0 1 0)
#           survey : visit every TARGETS entry (line:row, never row 0 = the tutorial): open the page, step the chip cursor through every chip
#                    with a memory dump of the loot/name-flag/attach words and a PNG per chip, Escape back; finishes by confirming LINE ROW
#                    when MODE is survey+go (the Start Check -> N+EB -> load -> intro path as in full)
#           gallery: the MUSEUM gallery pages (inIntroMenu 0x1f5088 / procIntroMenu 0x1f5354, SubProc 8 introduction_train 0x1f06a4): TOP -> Museum row
#                    ROW-1 (1 = "Train introduction", 2 = "Movie show"), the card cursor walked with Right / Down / Left / Up with a memory dump of
#                    the page (intro block 0x6dce30, the 44 card attach blocks, their groups and sprite records, the ring) and a PNG after every
#                    move (use with GATE=1 TRACE=0 for the per-tick intro words of menu_words.h); tab 0 ends with the decide (photo ring, SubProc 9),
#                    the aux key c (model ring, SubProc 10) and the cancel; tab 1 with the denied-card jiggle and the cancel. LINE / CHIP ignored.
#           viewers: the MUSEUM viewers behind the gallery page, FRAME-EXACT: ROW 1 = Train introduction (decide -> photo ring SubProc 9 with
#                    its keys, c -> model ring SubProc 10 with held keys / three models), ROW 2 = Movie show (the movie ring SubProc 14).  Uses the
#                    frame gate in blocking mode (GATE=1 TRACE=0 required): the plan arms on the rising edge of the menu key word mnkey 0x6d5580
#                    (the pressed key's bit), `rule EV n` stops the process after the presented frame n ticks later, the driver scrots the stopped
#                    frame (v_<tag>.png) and releases it with the `go` file; timeline.csv has every word (menu_words.h) of every logic frame.  Every key
#                    edge is logged with _SysCount ("KEYT").  Held keys (model camera: the level word) are held for an explicit number of ticks.
#           options: the OPTIONS list transitions and the "Default initialize" dialog, FRAME-EXACT (same blocking-gate machinery as `viewers`, GATE=1
#                    TRACE=0): list row 0 -> page -> list (stops every 2nd tick after the Enter and after the Escape), the list on row 4, the Enter on
#                    row 4 (list decide / close, then the dialog of default_choice 0x1eff08 / mn_inCircleMenu 0x1f2150: a stop on every tick 40..80
#                    after the key, the cirmenu words 0x6dcc04.. dumped at every dialog stop), Left / Right in the dialog, Escape and Enter on the
#                    second item, Enter on the first item (optiondata 0x6e180c dumped before and after: it resets the options of THIS game run).
#           title  : the TITLE -> TOP transition and the CANCEL transitions, FRAME-EXACT (GATE=1 TRACE=0 required, the blocking gate as in `viewers`):
#                    a stop after EVERY tick 0..229 from the first tick of the title's decide state (the plan arms on the rising edge of bit 0 of the
#                    title state 0x6dcba8: 8 -> 9), v_tt_<n>.png + the title record (state / S / counter / S3 / done), the two BgPic slots, the BG colour,
#                    target colour and TitleBGFadeoutEnable (VMEM tmrec / bgslots / bgcol) + the whole sprite pool (pool_dump: POOLV / POOL / SHADE /
#                    ATT / ATTSUB lines); then the Museum list Escape -> TOP (cMus_n, every 2nd tick 0..60), the Yamanote line list Escape -> TOP
#                    (cLine_n) and the TOP Escape -> title (cTop_n, every 2nd tick 0..238), the title left through its Enter again.  analysis:
#                    tools/lane/tt_analyze.py poll.log.  `optionsT` runs the same first and then the `options` capture (the pool dump is also taken at
#                    the Options dialog stops dlgIn_40..80 and dlgEsc_*).
#           museum : the REAL Museum list -> gallery flow per tick (blocking gate, GATE=1 TRACE=0): TOP row 2 Return (stops mL_n), the list idle, ONE Return on
#                    Train introduction (mG_n), the gallery idle, Escape (mE_n), then the Movie show row (mM_n, Escape mE2_n); each stop has the PNG, the pool
#                    dump, the title put block (0x6e1698) and the title circle block (0x6e1600), rand_cursor; the timeline rows have the same blocks per tick.
#           hold   : KEY REPEAT measurement (no video, no GL trace, no confirm): holds Right / Left / Down / Up for HT logic ticks on the
#                    title wait, the top menu, the line list and the route-select page.  A logic tick is one motherTask loop (_SysCount
#                    0x6f05a8, ttDelayTask(1) per loop), the unit of the pad layer (ttReadPad / ReadControl / setGameKey) and of MenuTask
#                    (MMenu_Main once per loop), so the repeat delay and period are counted in ticks, not in milliseconds.  The record is the
#                    frame gate's timeline.csv (tools/lane/hold_deploy.sh builds ~/hold_lane/hold_gate.so from stop_gate.c + hold_words.h:
#                    one row per logic frame with mnkey 0x6d5580, the pad records, keyinfo / keybuffercnt, the cursor and chip words; the
#                    plan `sync1 1` gives exactly one update step per frame, so no tick is missed); poll.log is a coarse cross-check and
#                    carries the HOLD / PHASE / KEY lines (the _SysCount of every key edge).  game.log carries the shim's getMenuKey
#                    injections and the X key events (DGF_INPUT_DEBUG).  Phase A: X autorepeat off (xset r off), xdotool --window
#                    (XSendEvent: one KeyPress per hold = a true level); phase B: xset r on, XTEST fake input (the server autorepeats it, like a
#                    user holding a key; held at least tmin seconds, the X delay being wall-clock).  TARGETS = option string
#                    ht=N (hold ticks, default 90), phases=AB|A|B, tmin=SEC (phase B, default 3), pages=title+top+list+loot.
#                    tools/lane/hold_deploy.sh && tools/lane/rpi5_orig.sh tools/lane/orig_submenu_capture.sh kr1 0 1 hold 0 ht=90
#                    analysis: tools/lane/keyrepeat_analyze.py timeline kr1/timeline.csv.gz kr1/poll.log
#   CHIP  = number of Right presses before the final confirm (default 0)
#   GATE  = 1: preload the per-logic-frame menu gate (tools/lane/menu_gate_deploy.sh, ~/menu_lane/menu_gate.so; tools/lane/stop_gate.c with the
#           menu words of tools/lane/menu_words.h): $OUT/timeline.csv gets one row per LOGIC frame (L, t_us, every word), so counters and
#           frame gaps are exact (the 2 ms poll thread aliases under load). Pass TRACE 0 with it (the GL tracer perturbs the frame rate).
#
#   tools/lane/rpi5_orig.sh tools/lane/orig_submenu_capture.sh sm1 0 1 full 0
#   scp -r <user>@<lan-host-1>:$HOME/submenu_runs/sm1 <dest>/        (delete it on the RPi5 afterwards)
# Own processes only: one Xvfb (DISP, default :97), one dgf, one ffmpeg, stopped by pid at the end.
set -u
TAG=${1:-sm1}
LINE=${2:-0}
ROW=${3:-1}
MODE=${4:-full}
CHIP=${5:-0}
TARGETS=${6:-}
GATE=${7:-0}
[ "$ROW" -ge 1 ] || { echo "error: ROW 0 is the tutorial diagram (never used)" >&2; exit 2; }
if { [ "$MODE" = gallery ] || [ "$MODE" = viewers ]; } && [ "$ROW" -gt 2 ]; then echo "error: gallery / viewers ROW is 1 (Train introduction) or 2 (Movie show)" >&2; exit 2; fi
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/submenu_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
if [ "$MODE" = museum ] && [ -x "$HOME/zoom_lane/port/libdgf_shim.so" ]; then PORT_DIR=$HOME/zoom_lane/port; fi   # + XK_Tab = KEY_SPACE (zoom), XK_s = KEY_S
TRACE=${8:-${TRACE:-1}}
VIDEO=${VIDEO:-1}
TRACER=${TRACER:-$HOME/menus_b/glxtrace_v.so}
OUT=$OUT_ROOT/$TAG
SL=${SL:-$HOME/hold_lane}
case "$MODE" in
    hold*) TRACE=0; VIDEO=0; HOLD_DEBUG=1 ;;     # key repeat measurement: no video / GL trace, the shim logs its getMenuKey injections
    *) HOLD_DEBUG=0 ;;
esac
if [ "$HOLD_DEBUG" = 1 ] && [ ! -f "$SL/hold_gate.so" ]; then echo "error: $SL/hold_gate.so missing - run tools/lane/hold_deploy.sh first" >&2; exit 3; fi

for i in $(seq 1 180); do
    if ! pgrep -x dgf >/dev/null && [ ! -e "/tmp/.X11-unix/X${DISP#:}" ]; then break; fi
    [ $i = 1 ] && echo "waiting for a running dgf / display $DISP to go away (not touching them)" >&2
    sleep 10
done
if pgrep -x dgf >/dev/null; then echo "error: a dgf is still running (pid $(pgrep -x dgf | head -1)) - not touching it" >&2; exit 3; fi
if [ -e "/tmp/.X11-unix/X${DISP#:}" ]; then echo "error: display $DISP is in use" >&2; exit 3; fi
mkdir -p "$OUT" || exit 4
cd "$GAME_DIR" || exit 4

cleanup() {
    [ -s "$OUT/ffmpeg.pid" ] && F=$(cat "$OUT/ffmpeg.pid") && [ -d "/proc/$F" ] && kill -INT "$F" 2>/dev/null
    sleep 2
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill "$P" 2>/dev/null
    sleep 2
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
    [ -s "$OUT/xvfb.pid" ] && X=$(cat "$OUT/xvfb.pid") && [ -d "/proc/$X" ] && kill "$X" 2>/dev/null
    rm -f "$OUT/arm"
}
trap cleanup EXIT

started=0
: > "$OUT/xvfb_attempts.log"
for attempt in 1 2 3; do
    setsid Xvfb "$DISP" -screen 0 1280x720x24 -nolisten tcp > "$OUT/xvfb.log" 2>&1 < /dev/null &
    for i in $(seq 1 30); do
        DISPLAY=$DISP xdpyinfo >/dev/null 2>&1 && break
        sleep 0.5
    done
    if DISPLAY=$DISP xdpyinfo >/dev/null 2>&1; then started=1; break; fi
    { echo "attempt $attempt failed:"; cat "$OUT/xvfb.log"; } >> "$OUT/xvfb_attempts.log"
    sleep 3
done
[ "$started" = 1 ] || { echo "error: Xvfb $DISP did not start" >&2; exit 4; }
pgrep -f "^Xvfb $DISP " | head -1 > "$OUT/xvfb.pid"
# key repeat measurement: the private server's autorepeat (xset r) is part of the experiment: phase A runs with it off (the python driver switches
# it on for phase B); the driver records `xset q` in each phase
if [ "$HOLD_DEBUG" = 1 ]; then
    DISPLAY=$DISP xset r off
    DISPLAY=$DISP xset q > "$OUT/xset_q_start.txt" 2>&1
fi

if [ "$TRACE" = 1 ] && [ -f "$TRACER" ]; then
    export LD_PRELOAD="$TRACER" GLXTRACE_OUT="$OUT/trace.txt" GLXTRACE_ARM="$OUT/arm" \
           GLXTRACE_SAMPLED=1 GLXTRACE_VERTS=1
    echo "tracer on: $TRACER (armed by $OUT/arm)"
fi
if [ "$GATE" = 1 ]; then
    # the frame gate FIRST in the preload list (it must wrap the tracer's swap hook), then the tracer when TRACE=1
    echo "timeline 1" > "$OUT/plan.txt"
    export RGATE_DIR="$OUT"
    LD_PRELOAD="$HOME/menu_lane/menu_gate.so${LD_PRELOAD:+:$LD_PRELOAD}"
    export LD_PRELOAD
    echo "menu gate on: $LD_PRELOAD"
fi
if [ "$HOLD_DEBUG" = 1 ]; then
    # the frame gate (stop_gate.c with hold_words.h): one CSV row per logic frame in $OUT/timeline.csv while the plan says `timeline 1` (the driver
    # switches it on around each hold; `sync1 1` = no frame limiter and exactly one update step per frame, so a one-tick pulse can not fall between
    # two samples); no audio hooks.  The game log (the shim prints every getMenuKey call) is filtered on the fly to the key lines.
    printf 'timeline 0\nsync1 1\n' > "$OUT/plan.txt"
    export LD_PRELOAD="$SL/hold_gate.so" RGATE_DIR="$OUT" RGATE_NOAUDIO=1 DGF_INPUT_DEBUG=1
    KEYPAT='key event|forwarded key|inject=|hold=[1-9]|stop-gate|input-shim\] virtual|controller input uses'
    DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
        setsid bash -c '"$0" 2>&1 | grep --line-buffered -E "$1" > "$2"' "$PORT_DIR/run-dgf.sh" "$KEYPAT" "$OUT/game_keys.log" < /dev/null > /dev/null 2>&1 &
else
    DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
        setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
fi
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
unset LD_PRELOAD RGATE_DIR RGATE_NOAUDIO
echo "xvfb pid $(cat "$OUT/xvfb.pid") display $DISP; dgf pid $(cat "$OUT/dgf.pid")"

DISP=$DISP OUT=$OUT LINE=$LINE ROW=$ROW MODE=$MODE CHIP=$CHIP TARGETS=$TARGETS TRACE=$TRACE VIDEO=$VIDEO TAIL=${TAIL:-90} DGF_PID=$(cat "$OUT/dgf.pid") \
    python3 - <<'PY'
import os, sys, re, time, struct, subprocess, threading

DISP = os.environ["DISP"]; OUT = os.environ["OUT"]; PID = int(os.environ["DGF_PID"])
LINE = int(os.environ["LINE"]); ROW = int(os.environ["ROW"]); MODE = os.environ["MODE"]; CHIP = int(os.environ["CHIP"])
HOLD = MODE.startswith("hold")
OPTS = dict(kv.split("=", 1) for kv in os.environ.get("TARGETS", "").split(",") if "=" in kv) if HOLD else {}
TARGETS = [] if HOLD else [tuple(int(v) for v in t.split(":")) for t in os.environ.get("TARGETS", "").split(",") if t]
TRACE = os.environ["TRACE"] == "1"; VIDEO = os.environ["VIDEO"] == "1"
TS = float(os.environ.get("ORIG_TS", "2.0"))   # key-hold scale: the original runs slowly under RPi5 load
# Words read from the ELF (Ghidra + Binary Ninja):
#   loot_states 0x60b580 (+4 counter 0x60b584, +8 chip max 0x60b588, +0xc chip 0x60b58c, +0x10 confirm 0x60b590 (1 ok, 2 cancel),
#   +0x14 0x60b594 credits shown, +0x18 route-info flag 0x60b598, +0x1c 0x60b59c, +0x20 0x60b5a0, +0x24 0x60b5a4 sel, +0x28 0x60b5a8 conductor,
#   +0x2c 0x60b5ac jiggle), menuinfo 0x6dca60 / 0x6dca64 / 0x6dca6c / 0x6dca70, SubProc 0x6dcb64, MENUGID 0x616910, menuwk type 0x6f2b10
#   (+0xa sel 0x6f2b1a?) -> sel/cur as in orig_menus_capture.sh, game_status (0x6d32f8) +0x338 train / +0x33c dia / +0x340 chip / +0x358 route info flag.
ADDR = {"ls": (0x60b580, "i"), "cnt": (0x60b584, "i"), "cmax": (0x60b588, "i"), "chip": (0x60b58c, "i"), "conf": (0x60b590, "i"),
        "rinfo": (0x60b598, "i"), "jig": (0x60b5ac, "i"), "mi": (0x6dca60, "i"), "mi4": (0x6dca64, "i"), "mi6c": (0x6dca6c, "i"),
        "mi70": (0x6dca70, "i"), "subp": (0x6dcb64, "i"), "mgid": (0x616910, "I"), "cur": (0x6f2b1e, "h"), "sel": (0x6f2b12, "h"),
        "gc": (0x6d74cc, "I"), "mmm": (0x6d74d4, "i"), "proc": (0x6f0408, "i"),
        "gsTrain": (0x6d3630, "i"), "gsDia": (0x6d3634, "i"), "gsChip": (0x6d3638, "i"), "gsMode": (0x6d32f8, "i"), "gsRinfo": (0x6d3650, "i"),
        "mnkey": (0x6d5580, "I")}
# the menuwk block (the original's menu work, MMenu_Main): words 0x6f2b00 .. 0x6f2b4c as w<offset>. The decide / close counters live here
# (field_28 at menuwk + 0x1c; type, state_b, sel_index, field_22 .. field_28 in the first 0x20 bytes; state_fn at +0x40).
# the game clock (current / scheduled, 0x6d360c / 0x6d3610, seconds of the day) once the run has started: the start time of a route run
ADDR["ctime"] = (0x6d360c, "i")
ADDR["stime"] = (0x6d3610, "i")
for _off in range(0x00, 0x50, 4):
    ADDR["w%02x" % _off] = (0x6f2b00 + _off, "I")
# the museum gallery block (intro_states 0x6dce30 .. 0x6dce74, mn_intromenu.cpp): state, tab, scroll row, column, row, selected card, exit reason,
# the denied-card jiggle counter
ADDR.update({"ph_state": (0x6df3c8, "i"), "ph_ptime": (0x6df3e0, "i"), "md_state": (0x6df304, "i"), "md_ptime": (0x6df31c, "i"), "ts0_load": (0x6d0f7c, "i"),
             "ts0_cars": (0x6d0cf0, "i"), "mv_state": (0x6df320, "i")})
ADDR.update({"i_st": (0x6dce30, "i"), "i_tab": (0x6dce48, "i"), "i_scr": (0x6dce4c, "i"), "i_col": (0x6dce54, "i"), "i_row": (0x6dce58, "i"),
             "i_sel": (0x6dce5c, "i"), "i_exit": (0x6dce6c, "i"), "i_jig": (0x6dce74, "i")})
if HOLD:
    # key repeat measurement: the pad pipeline of one logic tick (motherTask: WinSwapDB -> DenCopyPadData, ttReadPad, ReadControl, setGameKey,
    # DenTouchJustState) and the consumers (MenuTask: MMenu_Main, procLootMenu).  Addresses from Ghidra + Binary Ninja:
    #   _SysCount 0x6f05a8 (motherTask loop counter), ALSystemImp::UpdateFrame 0x61e4f0, mnkey 0x6d5580 (+4 player 2), keyinfo 0x6f2b64,
    #   keybuffercnt 0x6f2b68, menuwk state_fn 0x6f2b54, menuwk field_28 0x6f2b30, titleman state 0x6dcba8,
    #   live pad record (ttReadPad, inkeyP_just[0] = 0x6cbe90): +0x28 raw 0x6cbeb8, +0x2c level 0x6cbebc, +0x34 edge 0x6cbec4, +0x38 repeat|edge 0x6cbec8,
    #   dencon_key_bufF 0x6d1f68: +0x2c level 0x6d1f94, +0x30 old 0x6d1f98, +0x34 edge 0x6d1f9c, +0x38 repeat 0x6d1fa0, counters +0x3c+4*bit
    #   (bit 12 up 0x6d1fd4, 13 right 0x6d1fd8, 14 down 0x6d1fdc, 15 left 0x6d1fe0), dencon_key_copy_bufF 0x6d1e00: +0x2c 0x6d1e2c, +0x34 0x6d1e34
    #   (df_just after DenCopyPadData), +0x38 0x6d1e38 (what setGameKey reads through denkeyF[0])
    # The per-tick record is the frame gate's timeline.csv (tools/lane/hold_words.h: every one of these words for EVERY logic frame, no gaps); this
    # poll only serves the helpers that check the state (cursor, page) and a coarse cross-check, so it reads few words.
    ADDR = {"sys": (0x6f05a8, "i"), "mnkey": (0x6d5580, "I"), "kinfo": (0x6f2b64, "I"), "kbc": (0x6f2b68, "i"), "tm": (0x6dcba8, "i"),
            "mgid": (0x616910, "I"), "cur": (0x6f2b1e, "h"), "sel": (0x6f2b12, "h"),
            "ls": (0x60b580, "i"), "cnt": (0x60b584, "i"), "cmax": (0x60b588, "i"), "chip": (0x60b58c, "i"), "conf": (0x60b590, "i"), "jig": (0x60b5ac, "i")}
ENV = dict(os.environ, DISPLAY=DISP)
LOG = open(os.path.join(OUT, "poll.log"), "a")
SLOG = open(os.path.join(OUT, "shots.log"), "a")
T0 = time.time()
LOCK = threading.Lock()
def say(msg):
    with LOCK:
        SLOG.write("%8.3f %s\n" % (time.time() - T0, msg)); SLOG.flush()
    print("%8.3f %s" % (time.time() - T0, msg)); sys.stdout.flush()
def state():
    out = {}
    try:
        with open("/proc/%d/mem" % PID, "rb") as f:
            for k, (a, t) in ADDR.items():
                f.seek(a)
                out[k] = struct.unpack("<" + t, f.read(struct.calcsize(t)))[0]
    except Exception as e:
        out["err"] = str(e)
    return out
def fmt(s):
    return " ".join("%s=%s" % (k, ("0x%x" % v) if k in ("mgid", "mnkey", "gc") and isinstance(v, int) else v) for k, v in s.items())
def alive():
    return os.path.isdir("/proc/%d" % PID)
# raw memory dumps (hex words) at the loot page: loot_states + 0x30 words, loot_attach_max, loot_test, name_flg, nameen_flg, arrow_flg,
# lootrain_states, the whole _T_loot_spentry image (13 x 400 bytes), the attach blocks (loot_map 0x6de9ec .. mappoint2 0x6defe0 + 0x54)
DUMPS = [("ls", 0x60b580, 0x34), ("lootmax", 0x60b5b0, 4), ("spentry", 0x60b5b8, 13 * 400), ("loot_test", 0x6df168, 0x18),
         ("name_flg", 0x6df188, 200), ("nameen_flg", 0x6df038, 208), ("arrow_flg", 0x6defd8, 8), ("lootrain", 0x6df108, 40),
         ("attach", 0x6de9ec, 0x6df034 - 0x6de9ec), ("shade", 0x6df148, 0x20), ("alpha_dis", 0x6de9e8, 4), ("srcctr", 0x6df264, 4)]
def dump_mem(tag):
    try:
        with open("/proc/%d/mem" % PID, "rb") as f:
            for name, a, n in DUMPS:
                f.seek(a); b = f.read(n)
                with LOCK:
                    LOG.write("%9.3f DUMP %s %s %x %s\n" % (time.time(), tag, name, a, b.hex())); LOG.flush()
    except Exception as e:
        say("dump failed: %s" % e)
def xdo(*args):
    return subprocess.run(["xdotool", *args], env=ENV, capture_output=True, text=True, timeout=10).stdout
POLL_STOP = [False]
MEMFD = [None]
def memread(addr, n):
    """n bytes of the game's memory at addr: one pread on an unbuffered descriptor (a buffered file object keeps an 8 KB block and returns the SAME stale
    bytes for every seek inside it: the first version of the hold mode read _SysCount that way and never saw a tick, and the poll below was stale as well)"""
    if MEMFD[0] is None:
        MEMFD[0] = os.open("/proc/%d/mem" % PID, os.O_RDONLY)
    return os.pread(MEMFD[0], n, addr)
def poll_thread():
    last = None
    while not POLL_STOP[0] and alive():
        try:
            cur = []
            for k, (a, t) in ADDR.items():
                cur.append(struct.unpack("<" + t, memread(a, struct.calcsize(t)))[0])
            cur = tuple(cur)
        except Exception:
            time.sleep(0.01); continue
        if cur != last:
            last = cur
            with LOCK:
                LOG.write("%9.3f POLL %s\n" % (time.time(), " ".join("%s=%s" % (k, v) for k, v in zip(ADDR, cur)))); LOG.flush()
        time.sleep(0.002)
WIN = None
def key(k, hold=0.15, after=0.0):
    t = time.time()
    subprocess.run(["xdotool", "keydown", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    time.sleep(hold * TS)
    subprocess.run(["xdotool", "keyup", "--window", WIN, k], env=ENV, capture_output=True, timeout=5)
    with LOCK:
        LOG.write("%9.3f KEY %s down=%.3f up=%.3f\n" % (time.time(), k, t, time.time())); LOG.flush()
    if after:
        time.sleep(after)
KM = "send"      # send: xdotool --window (XSendEvent: exactly one KeyPress, the server never autorepeats it); xtest: XTEST fake input (autorepeated by the X server)
TMIN = [0.0]     # minimum wall time of a hold (the X server's autorepeat delay is wall-clock: 660 ms by default)
def sysw():
    """_SysCount (0x6f05a8): the motherTask loop counter = the logic tick of the pad layer and of MenuTask"""
    return struct.unpack("<i", memread(0x6f05a8, 4))[0]
def key_ev(down, k):
    cmd = ["xdotool", "keydown" if down else "keyup"]
    if KM != "xtest":
        cmd += ["--window", WIN]
    subprocess.run(cmd + [k], env=ENV, capture_output=True, timeout=5)
def wait_ticks(n, tmax=120.0):
    """wait n logic ticks (or tmax seconds); returns the ticks elapsed"""
    s0 = sysw(); t = time.time()
    while alive() and time.time() - t < tmax and sysw() - s0 < n:
        time.sleep(0.005)
    return sysw() - s0
def tl(on):
    """switch the gate's timeline.csv rows on / off (the plan is re-read by the gate after a swap; replaced atomically)"""
    tmp = os.path.join(OUT, "plan.tmp")
    with open(tmp, "w") as f:
        f.write("timeline %d\nsync1 1\n" % (1 if on else 0))
    os.replace(tmp, os.path.join(OUT, "plan.txt"))
def hold_ticks(k, n, tmax=120.0, tmin=None, tail=40):
    """hold the key for n logic ticks (and at least tmin seconds): keydown, wait on _SysCount, keyup, then the response to the release for `tail`
    ticks; the gate records every tick meanwhile.  The HOLD lines carry the _SysCount of both key edges."""
    tl(True)
    wait_ticks(6)
    s0 = sysw(); t0 = time.time()
    if KM == "xtest":
        subprocess.run(["xdotool", "windowfocus", WIN], env=ENV, capture_output=True, timeout=5)
    key_ev(True, k)
    with LOCK:
        LOG.write("%9.3f HOLD down %s sys=%d\n" % (time.time(), k, s0)); LOG.flush()
    wait_ticks(n, tmax)
    tm = TMIN[0] if tmin is None else tmin
    while alive() and time.time() - t0 < tm:
        time.sleep(0.01)
    got = sysw() - s0
    key_ev(False, k)
    with LOCK:
        LOG.write("%9.3f HOLD up %s sys=%d ticks=%d\n" % (time.time(), k, sysw(), got)); LOG.flush()
    say("hold %s: %d ticks in %.1f s: %s" % (k, got, time.time() - t0, fmt(state())))
    wait_ticks(tail)
    tl(False)
def tm_now():
    return struct.unpack("<I", memread(0x6dcba8, 4))[0]
def title_ready():
    """the push-start wait of the attract cycle (titleman state 8, 0x6dcba8) a few ticks after it began (the cycle is counted in ticks, the game runs
    without a frame limiter here, so a wall-clock sleep could overshoot it)"""
    t = time.time()
    while alive() and time.time() - t < 240:
        if tm_now() == 8:
            wait_ticks(12, 20)
            if tm_now() == 8:
                say("title ready (state 8)")
                return True
        time.sleep(0.02)
    say("title wait: timeout (tm %d)" % tm_now())
    return False
def shot(name, trace_s=0.0):
    pos = ""
    if TRACE and trace_s > 0:
        tf = os.path.join(OUT, "trace.txt")
        n0 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
        open(os.path.join(OUT, "arm"), "w").close()
        time.sleep(trace_s)
        try:
            os.remove(os.path.join(OUT, "arm"))
        except OSError:
            pass
        time.sleep(0.3)
        n1 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
        with open(os.path.join(OUT, "windows.txt"), "a") as w:
            w.write("%s %d %d\n" % (name, n0, n1))
        pos = " trace=%d-%d" % (n0, n1)
    png = os.path.join(OUT, name + ".png")
    ta = time.time()
    subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=30)
    with LOCK:
        LOG.write("%9.3f SHOT %s t0=%.3f t1=%.3f\n" % (time.time(), name, ta, time.time())); LOG.flush()
    say("shot %s %s%s" % (name, fmt(state()), pos))
def wait_for(pred, timeout, step=0.1):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if not alive():
            return False
        if pred():
            return True
        time.sleep(step)
    return False
def arm_for(name, secs):
    """a GL trace window without a scrot (the call returns after the window)"""
    if not TRACE:
        time.sleep(secs); return
    tf = os.path.join(OUT, "trace.txt")
    n0 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
    open(os.path.join(OUT, "arm"), "w").close()
    time.sleep(secs)
    try:
        os.remove(os.path.join(OUT, "arm"))
    except OSError:
        pass
    time.sleep(0.3)
    n1 = sum(1 for _ in open(tf)) if os.path.exists(tf) else 0
    with open(os.path.join(OUT, "windows.txt"), "a") as w:
        w.write("%s %d %d\n" % (name, n0, n1))
    say("trace %s %d-%d" % (name, n0, n1))

t0 = time.time()
while WIN is None and time.time() - t0 < 90:
    ids = xdo("search", "--name", "Densha").split()
    if ids:
        WIN = ids[0]
    else:
        time.sleep(1)
if WIN is None:
    say("error: game window not found"); sys.exit(5)
say("window %s" % WIN)
threading.Thread(target=poll_thread, daemon=True).start()

FF = [None]
def video_start():
    if not VIDEO:
        return
    ts = time.time()
    FF[0] = subprocess.Popen(["nice", "-n", "5", "ffmpeg", "-y", "-loglevel", "error", "-f", "x11grab", "-framerate", "10", "-video_size", "1280x720",
                              "-i", DISP, "-c:v", "libx264", "-preset", "ultrafast", "-crf", "30", "-pix_fmt", "yuv420p",
                              os.path.join(OUT, "vid.mp4")], env=ENV, stdin=subprocess.DEVNULL)
    open(os.path.join(OUT, "ffmpeg.pid"), "w").write(str(FF[0].pid))
    with LOCK:
        LOG.write("%9.3f VIDEO start (launch)\n" % ts); LOG.flush()
def video_stop():
    if FF[0] is not None:
        FF[0].send_signal(2)
        try:
            FF[0].wait(timeout=20)
        except Exception:
            FF[0].kill()
        FF[0] = None
        with LOCK:
            LOG.write("%9.3f VIDEO stop\n" % time.time()); LOG.flush()

def settle_title():
    # the title manager state (0x6dcba8) is not in ADDR: read it directly (tm == 8: the push-start wait of the attract cycle)
    t = time.time()
    while time.time() - t < 200:
        with open("/proc/%d/mem" % PID, "rb") as f:
            f.seek(0x6dcba8)
            tm = struct.unpack("<I", f.read(4))[0]
        if tm == 8:
            break
        time.sleep(0.5)
    say("title wait: tm==%d" % tm)
    time.sleep(3)

def list_open():
    settle_title()
    key("Return", 0.15)
    say("top menu open: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    time.sleep(4 * TS)
    key("Return", 0.15)                               # Driver's work -> Yamanote line list (row 00)
    say("line list open: %s" % wait_for(lambda: state().get("mgid") == 11, 60))
    time.sleep(6 * TS)

def go_to(line, row):
    """line list navigation by state-checked key presses (Left/Right = the line, Up/Down = the row)"""
    for attempt in range(40):
        st = state()
        cl = st.get("mgid", 0) - 11
        cr = st.get("cur", 0)
        if cl == line and cr == row:
            break
        if cl != line:
            key("Right" if cl < line else "Left"); time.sleep(2.0 * TS)
        elif cr != row:
            key("Down" if cr < row else "Up"); time.sleep(1.5 * TS)
    ok = wait_for(lambda: state().get("mgid") == 11 + line and state().get("cur") == row, 30 * TS)
    say("go_to %d:%d -> %s" % (line, row, fmt(state())))
    assert ok, "navigation to %d:%d failed" % (line, row)
    time.sleep(2.5 * TS)

def main_path():
    list_open()
    go_to(LINE, ROW)
    shot("list_%d_%02d" % (LINE, ROW))

def open_loot(tag):
    """Return on the diagram row and record the loot page opening (state 2 -> 3)"""
    key("Return", 0.15)
    ok = wait_for(lambda: state().get("ls") in (2, 3), 30 * TS, 0.02)
    say("%s loot opened: %s" % (tag, ok))
    return ok

def loot_idle(tag):
    ok = wait_for(lambda: state().get("ls") == 3, 60 * TS, 0.02)
    say("%s loot idle: %s" % (tag, ok))
    time.sleep(1.0 * TS)
    return ok

def survey_target(line, row):
    go_to(line, row)
    tag = "t%d_%02d" % (line, row)
    shot("list_" + tag)
    if not open_loot(tag):
        say("%s: the page did not open (a dialog or a locked row?): %s" % (tag, fmt(state())))
        key("Escape"); time.sleep(3 * TS)
        return
    arm_for(tag + "_open", 2.0 * TS)
    loot_idle(tag)
    dump_mem(tag + "_c0")
    shot(tag + "_c0")
    cmax = state().get("cmax", 0)
    say("%s: chip max %s rinfo %s" % (tag, cmax, state().get("rinfo")))
    for i in range(cmax):
        key("Right"); time.sleep(1.5 * TS)
        wait_for(lambda: state().get("cnt") != 0, 10 * TS)
        time.sleep(1.5 * TS)
        dump_mem("%s_c%d" % (tag, i + 1))
        shot("%s_c%d" % (tag, i + 1))
        say("%s: chip now %s" % (tag, state().get("chip")))
    for i in range(cmax):
        key("Left"); time.sleep(1.2 * TS)
    key("Escape"); time.sleep(0.5)
    ok = wait_for(lambda: state().get("mgid") == 11 + line and state().get("ls") in (0, 5), 40 * TS)
    say("%s: back at the list: %s %s" % (tag, ok, fmt(state())))
    time.sleep(4 * TS)

def run_confirm_path():
    cmax = state().get("cmax", 0)
    for i in range(CHIP):
        key("Right"); time.sleep(1.5 * TS)
    say("confirming chip %s: %s" % (state().get("chip"), fmt(state())))
    key("Return", 0.15)
    arm_for("confirm", 2.5 * TS)
    shot("after_confirm_a")
    ok = wait_for(lambda: state().get("subp") == 13, 60 * TS, 0.05)
    say("start check (SubProc 13): %s: %s" % (ok, fmt(state())))
    time.sleep(4 * TS)
    shot("startcheck", trace_s=1.6)
    for attempt in range(6):
        key("0", 0.4); time.sleep(1.0 * TS)
        key("backslash", 0.4); time.sleep(1.0 * TS)
        shot("sc_eb_%d" % attempt)
        for _ in range(9):
            key("bracketleft", 0.3); time.sleep(0.3 * TS)
        say("start check attempt %d: %s" % (attempt, fmt(state())))
        t = time.time()
        got = False
        while time.time() - t < 20 * TS and alive():
            st = state()
            if st.get("gc") in (260, 262, 1, 3) or st.get("proc") == 2:
                got = True; break
            time.sleep(0.05)
        if got:
            break
    say("departure reached: " + fmt(state()))
    t_base = time.time()
    for d in (0.3, 1.0, 2.0, 3.5, 5.0, 8.0, 12.0):
        time.sleep(max(0.0, t_base + d - time.time()))
        shot("after_start_%04.1f" % d)
    time.sleep(float(os.environ.get("TAIL", "15")))

def top_to(row):
    """TOP menu cursor (menuwk cur word) to a row by state-checked Down/Up presses"""
    for attempt in range(20):
        cr = state().get("cur", 0)
        if cr == row:
            break
        key("Down" if cr < row else "Up"); time.sleep(1.6 * TS)
    time.sleep(1.5 * TS)

def pages_walk():
    """MODE pages: the TOP menu pages (Museum, Options and their sub pages): one PNG per distinct screen, for the black pillar boxes (MaskL / MaskR) and
    page-by-page comparisons. Never presses Enter on Options row 4 (Default initialize) or confirms a save; row 3 (Save/Load) is only opened and left."""
    video_start()
    settle_title()
    key("Return", 0.15)
    say("top menu open: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    time.sleep(5 * TS)
    shot("pg_top")
    top_to(2)
    shot("pg_top_row2")
    key("Return"); time.sleep(5 * TS)
    say("museum menu: " + fmt(state())); shot("pg_museum")
    key("Return"); time.sleep(6 * TS)
    say("museum row 0: " + fmt(state())); shot("pg_museum_r0_a")
    time.sleep(3 * TS); shot("pg_museum_r0_b")
    key("Right"); time.sleep(3 * TS); shot("pg_museum_r0_right")
    key("Escape"); time.sleep(5 * TS); shot("pg_museum_r0_back")
    key("Down"); time.sleep(2 * TS); shot("pg_museum_row1")
    key("Return"); time.sleep(6 * TS)
    say("museum row 1: " + fmt(state())); shot("pg_museum_r1_a")
    key("Escape"); time.sleep(5 * TS); shot("pg_museum_r1_back")
    key("Escape"); time.sleep(5 * TS); shot("pg_top_again")
    top_to(3)
    key("Return"); time.sleep(5 * TS)
    say("options: " + fmt(state())); shot("pg_options")
    for r in range(0, 4):
        # the options list cursor: Down presses from the top row (the cursor word is the same menuwk cursor)
        for attempt in range(8):
            cr = state().get("cur", 0)
            if cr == r:
                break
            key("Down" if cr < r else "Up"); time.sleep(1.6 * TS)
        time.sleep(1.5 * TS); shot("pg_options_row%d" % r)
        key("Return"); time.sleep(5 * TS)
        say("options row %d opened: %s" % (r, fmt(state()))); shot("pg_options_r%d_sub" % r)
        if r in (0, 1, 2):
            key("Down"); time.sleep(2 * TS); shot("pg_options_r%d_sub_down" % r)
            key("Right"); time.sleep(2 * TS); shot("pg_options_r%d_sub_right" % r)
        key("Escape"); time.sleep(5 * TS); shot("pg_options_r%d_back" % r)
    key("Down"); time.sleep(2 * TS); shot("pg_options_row4")
    key("Escape"); time.sleep(5 * TS); shot("pg_top_final")
    time.sleep(2)

def intro_dump(tag):
    """memory dump of the gallery page: the 0x6dce30 block (+0x4c), intro_nor_attach (44 blocks of 0x94 bytes) with every card's attach group (+8: x, y)
    and sprite records (+0x10..: 0x78 bytes each), intro_arr_attach (0x6de874) with its group and the two ring sprites, the shades"""
    try:
        MEMFD[0] = MEMFD[0] or os.open("/proc/%d/mem" % PID, os.O_RDONLY)
        def rd(a, n):
            return os.pread(MEMFD[0], n, a)
        out = [("block", 0x6dce30, rd(0x6dce30, 0x4c)), ("pt", 0x6de910, rd(0x6de910, 12)), ("nor", 0x6dce7c, rd(0x6dce7c, 44 * 0x94)),
               ("arr", 0x6de874, rd(0x6de874, 0x94)), ("shade", 0x6de908, rd(0x6de908, 8))]
        nor = out[2][2]
        for i in range(44):
            blk = nor[i * 0x94:(i + 1) * 0x94]
            ah = struct.unpack_from("<I", blk, 8)[0]
            if ah:
                out.append(("grp%d" % i, ah, rd(ah, 16)))
            for j in range(3):
                sp = struct.unpack_from("<I", blk, 0x10 + 4 * j)[0]
                if sp:
                    out.append(("spr%d_%d" % (i, j), sp, rd(sp, 0x78)))
        arr = out[3][2]
        ah = struct.unpack_from("<I", arr, 8)[0]
        if ah:
            out.append(("agrp", ah, rd(ah, 16)))
        for j in range(2):
            sp = struct.unpack_from("<I", arr, 0x10 + 4 * j)[0]
            if sp:
                out.append(("aspr%d" % j, sp, rd(sp, 0x78)))
        with LOCK:
            for name, a, b in out:
                LOG.write("%9.3f IDUMP %s %s %x %s\n" % (time.time(), tag, name, a, b.hex()))
            LOG.flush()
    except Exception as e:
        say("intro dump failed: %s" % e)
def gallery_run():
    """MODE gallery: TOP -> Museum -> row ROW-1 -> the card cursor walk, then the viewers (see the header)"""
    tab = ROW - 1
    video_start()
    settle_title()
    key("Return", 0.15)
    say("top menu open: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    time.sleep(5 * TS)
    top_to(2)
    key("Return"); time.sleep(5 * TS)
    say("museum menu: " + fmt(state())); shot("g_museum")
    if tab == 1:
        key("Down"); time.sleep(2 * TS)
    arm_for("open", 0.3 * TS)
    key("Return")
    say("page opening: " + fmt(state()))
    wait_for(lambda: state().get("i_st") == 3, 60)
    time.sleep(1.0 * TS)
    say("gallery idle: " + fmt(state())); intro_dump("idle"); shot("g_idle", trace_s=1.0)
    def step(k, name, wait=3.0):
        key(k); time.sleep(0.4 * TS)
        wait_for(lambda: state().get("i_st") == 3, 30)
        time.sleep(wait * TS / 3)
        intro_dump(name); shot("g_" + name)
        say("%s: %s" % (name, fmt(state())))
    if tab == 0:
        for k, n in (("Right", "r1"), ("Right", "r2"), ("Right", "r3"), ("Right", "r4wrap"), ("Down", "d1"), ("Down", "d2"), ("Down", "d3scroll"),
                     ("Down", "d4"), ("Up", "u1"), ("Up", "u2"), ("Up", "u3"), ("Left", "l1wrap"), ("Left", "l2")):
            step(k, n)
        step("Up", "u_to_top"); step("Up", "u_top2"); step("Up", "u_top3"); step("Up", "u_top4")
        for _ in range(4):
            key("Left"); time.sleep(0.5 * TS)
        wait_for(lambda: state().get("i_st") == 3, 30); time.sleep(1.5 * TS)
        key("Return"); time.sleep(0.5 * TS)                       # the decide: the photo ring (SubProc 9)
        say("decide: " + fmt(state()))
        wait_for(lambda: state().get("mi70") == 9 or state().get("subp") == 9, 90)
        time.sleep(4 * TS); say("photo ring: " + fmt(state())); shot("g_photo_a", trace_s=1.0)
        time.sleep(3 * TS); shot("g_photo_b")
        key("Right"); time.sleep(3 * TS); shot("g_photo_right")
        key("Return"); time.sleep(3 * TS); shot("g_photo_decide")
        key("Escape"); time.sleep(0.5 * TS)
        wait_for(lambda: state().get("i_st") == 3, 90); time.sleep(2 * TS); say("back in the gallery: " + fmt(state())); shot("g_back_from_photo")
        key("c"); time.sleep(0.5 * TS)                            # the aux key: the model ring (SubProc 10)
        wait_for(lambda: state().get("mi70") == 10 or state().get("subp") == 10, 90)
        time.sleep(5 * TS); say("model ring: " + fmt(state())); shot("g_model_a", trace_s=1.0)
        key("Right"); time.sleep(3 * TS); shot("g_model_right")
        key("Down"); time.sleep(3 * TS); shot("g_model_down")
        key("Escape"); time.sleep(0.5 * TS)
        wait_for(lambda: state().get("i_st") == 3, 90); time.sleep(2 * TS); say("back in the gallery: " + fmt(state())); shot("g_back_from_model")
    else:
        step("Right", "r1"); step("Right", "r2")
        key("Return"); time.sleep(0.3 * TS)                        # a card that is not unlocked: the jiggle
        for i in range(6):
            time.sleep(0.4 * TS); shot("g_jiggle%d" % i)
        say("jiggle: " + fmt(state()))
        wait_for(lambda: state().get("i_st") == 3, 30); time.sleep(1.5 * TS)
        step("Down", "d1"); step("Down", "d2"); step("Down", "d3scroll"); step("Up", "u1")
        key("Left"); time.sleep(1 * TS); key("Left"); time.sleep(1 * TS); key("Up"); time.sleep(2 * TS)
        wait_for(lambda: state().get("i_st") == 3, 30); time.sleep(1.5 * TS)
        key("Return"); time.sleep(0.5 * TS)                        # the first movie: the movie ring (SubProc 14); the shim's player returns at once
        say("movie decide: " + fmt(state()))
        time.sleep(8 * TS); shot("g_movie_a"); say("after the movie: " + fmt(state()))
        wait_for(lambda: state().get("i_st") == 3, 120); time.sleep(2 * TS); shot("g_back_from_movie")
    key("Escape"); time.sleep(0.5 * TS)
    wait_for(lambda: state().get("mgid") == 1, 60)
    time.sleep(4 * TS); shot("g_museum_back"); say("back to the museum list: " + fmt(state()))
    if tab == 0:
        # the cancel targets of the lists (the flow graph of the menu task): Museum list -> TOP, TOP -> Driver's work (Return) -> Escape: where to?
        key("Escape"); time.sleep(0.4 * TS); shot("g_museum_cancel_a"); time.sleep(5 * TS); shot("g_top_back"); say("museum list escape: " + fmt(state()))
        top_to(0)
        key("Return"); time.sleep(8 * TS); shot("g_line_list"); say("line list: " + fmt(state()))
        key("Escape"); time.sleep(0.4 * TS); shot("g_line_cancel_a"); time.sleep(7 * TS); shot("g_line_escape"); say("line list escape: " + fmt(state()))
        if state().get("mgid") == 0:
            key("Escape"); time.sleep(0.4 * TS); shot("g_top_cancel_a"); time.sleep(9 * TS); shot("g_top_escape"); say("top menu escape: " + fmt(state()))
    time.sleep(2)

GDIR = os.environ.get("RGATE_DIR", OUT)
GSTATE = {"seq": 0, "tok": 100}
def gplan(rules=(), arm=None, block=True):
    """write the gate plan atomically: blocking stops (the game waits for $OUT/go), one update step per frame, pipeline drained, timeline rows; arm = (word,
    mask): arm on the rising edge of (word & mask) != 0 (a new token each call); rules = ('EV n tag', ...) counted from that edge"""
    lines = ["mode block" if block else "mode stop", "sync1 1", "drain 1", "finish 1", "timeline 1"]
    if arm:
        GSTATE["tok"] += 1
        lines.append("arm %s 0x%x %d" % (arm[0], arm[1], GSTATE["tok"]))
    lines += ["rule " + r for r in rules]
    tmp = os.path.join(GDIR, "plan.tmp")
    with open(tmp, "w") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(tmp, os.path.join(GDIR, "plan.txt"))
def read_stop():
    try:
        line = open(os.path.join(GDIR, "stop.cur")).read().strip()
    except Exception:
        return None
    d = {}
    for kv in line.split():
        if "=" in kv:
            k, v = kv.split("=", 1)
            d[k] = v
    return d if "seq" in d else None
STOPS = {"n": 0}
STOP_DUMP_PREFIX = ("dlg",)
STOP_DUMPS = [("cirmenu", 0x6dcc04, 0xa0)]
# the title -> TOP capture (MODE title / optionsT): the title manager record (state 0x6dcba8, +8 S, +0xc counter, +0x10 S3, +0x14 done, the seven title sprite
# pointers 0x6dcbc4..0x6dcbe0), the two BgPic slots (0x6cdb80, stride 0xb8, entryBgPicFunc table), the BG colour / target colour / TitleBGFadeoutEnable 0x6ce1dc
TT_DUMPS = [("tmrec", 0x6dcba8, 0x48), ("bgslots", 0x6cdb80, 0x170), ("bgcol", 0x6ce1c0, 0x24)]
# stops that also dump the whole sprite pool (the active records), the shade groups and the attach groups: every tick of the title capture and the Options dialog
# open / close ticks (agent aa73be2c: the doubled panel copies of the Default dialog)
# the title put (procTitPut: titput 0x6e1698, counter 0x6e169c, lastentry 0x6e16a0, data pointer 0x6e16a4, the title sprite pointers 0x6e16a8..0x6e16c0) and the
# title circle block (initTitCircle / changeTitCircle / procTitCircle state 0x6e1600 .. 0x6e1660) at the stops of MODE museum
TIT_DUMPS = [("titput", 0x6e1698, 0x30), ("titcirc", 0x6e1600, 0x60)]
POOL_TAGS = re.compile(r"^(z[A-Za-z]+_\d+|m[LGEM]2?_\d+|ti_\d+|tt_\d+|cMus_\d+|cLine_\d+|cTop_\d+|oMus_\d+|oLine_\d+|oOpt_\d+|dlgIn_(4\d|5\d|6\d|7\d|80)|dlgEsc_\d+)$")
def pool_dump(tag):
    """POOLV: the pool pointer variables (spBuff 0x6cf62c, sp_search 0x6cf630, sp_end 0x6cf634, sprshade 0x6ec12c, sprshade_end 0x6ec130, sprattach 0x6ec11c,
    sprattachmax 0x6ec118, attach1max 0x6ec120); POOL: every ACTIVE sprite record (+0x04 != 0) of spBuff .. sp_end (0x78 bytes: pool index, address, bytes);
    SHADE: the shade groups sprshade .. sprshade_end (0xe8 bytes) with a head (+0x78) or a clone count (+0xdc); ATT / ATTSUB: the attach groups (+8 != 0) and their sub arrays"""
    try:
        def ptr(a):
            return struct.unpack("<I", memread(a, 4))[0]
        spb, sps, spe = ptr(0x6cf62c), ptr(0x6cf630), ptr(0x6cf634)
        ssh, sse = ptr(0x6ec12c), ptr(0x6ec130)
        sat, satm, at1 = ptr(0x6ec11c), ptr(0x6ec118), ptr(0x6ec120)
        lines = ["POOLV %s spBuff=%x sp_search=%x sp_end=%x sprshade=%x sprshade_end=%x sprattach=%x sprattachmax=%d attach1max=%d" %
                 (tag, spb, sps, spe, ssh, sse, sat, satm, at1)]
        if spb and spe > spb and spe - spb < 0x1000000:
            pool = memread(spb, spe - spb)
            for i in range(len(pool) // 0x78):
                rec = pool[i * 0x78:(i + 1) * 0x78]
                if struct.unpack_from("<I", rec, 4)[0]:
                    lines.append("POOL %s %d %x %s" % (tag, i, spb + i * 0x78, rec.hex()))
        if ssh and sse > ssh and sse - ssh < 0x400000:
            sh = memread(ssh, sse - ssh)
            for i in range(len(sh) // 0xe8):
                g = sh[i * 0xe8:(i + 1) * 0xe8]
                if struct.unpack_from("<I", g, 0x78)[0] or struct.unpack_from("<I", g, 0xdc)[0]:
                    lines.append("SHADE %s %d %x %s" % (tag, i, ssh + i * 0xe8, g.hex()))
        if sat and 0 < satm < 0x10000:
            at = memread(sat, satm * 0x10)
            for i in range(satm):
                g = at[i * 0x10:(i + 1) * 0x10]
                cnt = struct.unpack_from("<I", g, 8)[0]
                sub = struct.unpack_from("<I", g, 12)[0]
                if cnt:
                    lines.append("ATT %s %d %x %s" % (tag, i, sat + i * 0x10, g.hex()))
                    if sub and 0 < cnt <= max(at1, 1) + 64:
                        lines.append("ATTSUB %s %d %x %d %s" % (tag, i, sub, cnt, memread(sub, cnt * 0x10).hex()))
        with LOCK:
            LOG.write("\n".join("%9.3f %s" % (time.time(), ln) for ln in lines) + "\n"); LOG.flush()
    except Exception as e:
        say("pool dump failed: %s" % e)
def stop_server():
    """serves every blocking stop of the gate (in a thread: the game is held in the gate while the stop is served, so the driver's own tick waits must
    not depend on it): scrot the frame that was just presented, log VSTOP with the _SysCount, release the process with the go file"""
    while not POLL_STOP[0] and alive():
        cur = read_stop()
        if cur and int(cur["seq"]) != GSTATE["seq"]:
            GSTATE["seq"] = int(cur["seq"])
            tag = cur.get("tag", "stop%s" % cur["seq"])
            png = os.path.join(OUT, "v_" + tag + ".png")
            ta = time.time()
            subprocess.run(["scrot", "-o", png], env=ENV, capture_output=True, timeout=30)
            with LOCK:
                LOG.write("%9.3f VSTOP %s seq=%s frame=%s ev_n=%s swapno=%s t0=%.3f t1=%.3f\n" % (time.time(), tag, cur["seq"], cur.get("frame"), cur.get("ev_n"),
                          cur.get("swapno"), ta, time.time()))
                # rand_cursor 0x6f59f0 (two words, written by _putmenuopen0 and Allmenu_Arrow_Inmove from libc rand()): at EVERY stop
                LOG.write("%9.3f VMEM %s rand_cursor 6f59f0 %s\n" % (time.time(), tag, memread(0x6f59f0, 8).hex()))
                if tag.startswith(STOP_DUMP_PREFIX):
                    for name, a, n in STOP_DUMPS:
                        LOG.write("%9.3f VMEM %s %s %x %s\n" % (time.time(), tag, name, a, memread(a, n).hex()))
                if re.match(r"^m[LGEM]2?_", tag):
                    for name, a, n in TIT_DUMPS:
                        LOG.write("%9.3f VMEM %s %s %x %s\n" % (time.time(), tag, name, a, memread(a, n).hex()))
                if tag.startswith(("tt_", "ti_", "cTop_")):
                    for name, a, n in TT_DUMPS:
                        LOG.write("%9.3f VMEM %s %s %x %s\n" % (time.time(), tag, name, a, memread(a, n).hex()))
                LOG.flush()
            if POOL_TAGS.match(tag):
                pool_dump(tag)
            open(os.path.join(GDIR, "go"), "w").close()
            STOPS["n"] += 1
        else:
            time.sleep(0.002)
def serve_stops(base, n, timeout=150.0):
    """wait until the stop server has served n stops since the count `base`"""
    t0 = time.time()
    while STOPS["n"] < base + n and alive() and time.time() - t0 < timeout:
        time.sleep(0.02)
    if STOPS["n"] < base + n:
        say("serve_stops: %d of %d stops (timeout / dead)" % (STOPS["n"] - base, n))
    return STOPS["n"] - base
def keyt(down, k):
    """a key edge with the _SysCount of the edge (KEYT lines: the press / release tick of every key)"""
    key_ev(down, k)
    with LOCK:
        LOG.write("%9.3f KEYT %s %s sys=%d\n" % (time.time(), "down" if down else "up", k, sysw())); LOG.flush()
def press(keys, ticks):
    """press the keys together, hold them for `ticks` logic ticks, release"""
    for k in keys:
        keyt(True, k)
    wait_ticks(ticks, 120.0)
    for k in keys:
        keyt(False, k)
KBIT = {"Tab": 0x100, "Return": 0x20, "Escape": 0x40, "c": 0x80, "space": 0x100, "Right": 0x2000, "Left": 0x8000, "Up": 0x1000, "Down": 0x4000, "s": 0x10}
def framed(keys, hold, evs, tag, timeout=150.0):
    """arm on the key word of `keys`, press them for `hold` ticks, serve the stops at ticks `evs` after the key tick"""
    mask = 0
    for k in keys:
        mask |= KBIT[k]
    base = STOPS["n"]
    gplan(["EV %d %s_%d" % (e, tag, e) for e in evs], arm=("mnkey", mask))
    time.sleep(0.2)
    press(keys, hold)
    return serve_stops(base, len(evs), timeout)
def idle_shot(tag, ticks=30):
    gplan([])
    wait_ticks(ticks, 60.0)
    shot("v_" + tag)
def wait_word(name, val, timeout=90):
    return wait_for(lambda: state().get(name) == val, timeout)
def viewers_run():
    """MODE viewers (see the header)"""
    tab = ROW - 1
    threading.Thread(target=stop_server, daemon=True).start()
    video_start()
    settle_title()
    key("Return", 0.15)
    say("top menu open: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    time.sleep(5 * TS)
    top_to(2)
    key("Return"); time.sleep(5 * TS)
    if tab == 1:
        key("Down"); time.sleep(2 * TS)
    gplan([])
    key("Return")
    wait_for(lambda: state().get("i_st") == 3, 90)
    wait_ticks(40, 60.0)
    say("gallery idle: " + fmt(state())); intro_dump("idle"); shot("v_gallery_idle")
    if tab == 1:
        # E: the movie ring from the first (unlocked) card
        n = framed(["Return"], 3, [1, 10, 30, 45, 60, 80, 100], "movie")
        say("movie ring: %d stops: %s" % (n, fmt(state())))
        wait_ticks(150, 120.0)
        idle_shot("movie_idle"); say("after the movie: " + fmt(state()))
        wait_for(lambda: state().get("i_st") == 3, 120)
        wait_ticks(60, 60.0); shot("v_back_from_movie")
        key("Escape"); time.sleep(4 * TS); shot("v_museum_back")
        return
    # A: the photo ring from card 0
    n = framed(["Return"], 3, [1, 20, 40, 45, 62, 75, 90, 110, 150], "photoA")
    say("photo ring A: %d stops: %s" % (n, fmt(state())))
    wait_ticks(60, 60.0); idle_shot("photo_idle", 20); intro_dump("photo_idle")
    # B: the photo ring keys
    framed(["Return"], 3, [1, 10, 21], "photoNext")
    wait_ticks(80, 60.0)
    base2 = STOPS["n"]
    gplan(["EV %d %s_%d" % (e, "photo2x", e) for e in (1, 5, 10, 21, 40)], arm=("mnkey", 0x20))
    time.sleep(0.2)
    press(["Return"], 2); wait_ticks(3, 10.0); press(["Return"], 2)
    serve_stops(base2, 5, 120)
    wait_ticks(80, 60.0)
    framed(["space"], 3, [1, 10, 21], "photoZoom1")
    wait_ticks(40, 60.0)
    framed(["space"], 3, [1, 10, 21], "photoZoom2")
    wait_ticks(40, 60.0)
    n = framed(["Escape"], 3, [1, 30, 60, 100, 101, 110, 130], "photoEsc")
    say("photo escape: %d stops: %s" % (n, fmt(state())))
    wait_for(lambda: state().get("i_st") == 3, 90); wait_ticks(50, 60.0); intro_dump("gallery_after_photo"); shot("v_gallery_after_photo")
    # C: photo -> model via c (decide first, then c in the photo ring)
    framed(["Return"], 3, [60], "photoB")
    wait_ticks(60, 60.0)
    n = framed(["c"], 3, [1, 10, 20, 30, 40, 50, 60], "photo2model")
    say("photo -> model: %d stops: %s" % (n, fmt(state())))
    wait_word("ts0_load", 2, 120); wait_ticks(60, 60.0); idle_shot("model_idle0", 30); intro_dump("model_idle0")
    # D: the model ring: held keys (the camera reads the level word), the page keys
    for name, keys, ticks in (("Right", ["Right"], 30), ("Left", ["Left"], 30), ("Up", ["Up"], 30), ("Down", ["Down"], 30),
                              ("RetUp", ["Return", "Up"], 20), ("RetDown", ["Return", "Down"], 20)):
        framed(keys, ticks, [ticks - 2, ticks + 15], "model" + name)
        wait_ticks(30, 60.0)
    framed(["s"], 3, [1, 10, 21], "modelS")
    wait_ticks(40, 60.0)
    framed(["space"], 3, [1, 10, 21], "modelZoom1")
    wait_ticks(40, 60.0)
    framed(["space"], 3, [1, 10, 21], "modelZoom2")
    wait_ticks(40, 60.0)
    framed(["Return"], 3, [1, 10, 21, 40], "modelNext")
    wait_ticks(60, 60.0); idle_shot("model_idle1", 30)
    framed(["Escape"], 3, [1, 20, 40, 60, 100], "modelEsc")
    wait_for(lambda: state().get("i_st") == 3, 90); wait_ticks(60, 60.0); shot("v_gallery_after_model"); intro_dump("gallery_after_model")
    # three models: card 5 (Down, Right), card 12 (more Downs), c each time
    for tagm, moves in (("card5", ["Down", "Right"]), ("card12", ["Down", "Down", "Right", "Right"])):
        for k in moves:
            key(k); wait_ticks(12, 20.0)
        wait_word("i_st", 3, 30); wait_ticks(30, 30.0)
        press(["c"], 3)
        wait_word("ts0_load", 2, 120); wait_ticks(80, 60.0); idle_shot("model_" + tagm, 30); intro_dump("model_" + tagm)
        press(["Escape"], 3)
        wait_for(lambda: state().get("i_st") == 3, 90); wait_ticks(60, 60.0)
    key("Escape"); time.sleep(4 * TS); shot("v_museum_back")

def vmem(tag, name, addr, n):
    with LOCK:
        LOG.write("%9.3f VMEM %s %s %x %s\n" % (time.time(), tag, name, addr, memread(addr, n).hex())); LOG.flush()
def title_intro_phase(n=120):
    """the title scene's own start, FRAME-EXACT: the plan arms on the rising edge of bit 1 of the title state (tmgr 0x6dcba8: 0 -> 2, the title task starts), a stop
    after every tick 0..n-1 (ti_<n>.png, tm / BG-colour words in timeline.csv, the sprite pool and the BgPic slots at each stop): the BG tint ramp (col 0 -> 0x80),
    the __in_0 alpha ramp (60 ticks), the states 7 / 8, the prompt"""
    base = STOPS["n"]
    evs = list(range(n))
    gplan(["EV %d ti_%d" % (e, e) for e in evs], arm=("tmgr", 2))
    got = serve_stops(base, len(evs), 1500.0)
    say("title intro: %d of %d stops: %s" % (got, n, fmt(state())))

def title_phase(n=230):
    """the title -> TOP transition, FRAME-EXACT: the plan arms on the rising edge of bit 0 of the title state (tmgr 0x6dcba8: 8 -> 9, the first tick of
    __tm_pushstart_decide 0x1f0ec0) and stops after EVERY tick 0..n-1 (decide 60 ticks, __tm_tomenu 0x1f14a8 until its done, the TOP open): v_tt_<n>.png, a
    VMEM tmrec / bgslots / bgcol line and the sprite pool dump (POOL / POOLV / SHADE / ATT lines) at every stop"""
    base = STOPS["n"]
    evs = list(range(n))
    gplan(["EV %d tt_%d" % (e, e) for e in evs], arm=("tmgr", 1))
    time.sleep(0.2)
    key("Return", 0.15)
    got = serve_stops(base, len(evs), 1500.0)
    say("title phase: %d of %d stops: %s" % (got, n, fmt(state())))

OPEN_EVS = list(range(46, 64)) + [66, 70, 76, 90]   # the list / page opens after the decide (31 calls) and close (20 calls) of the TOP row: stops around and after it
def cancel_phase():
    """the cancel transitions, FRAME-EXACT (a stop every 2nd tick after the Escape): the Museum list -> TOP (cMus_n, 0..60), the Yamanote line list -> TOP
    (cLine_n, 0..60), the TOP -> title (cTop_n, 0..238: the TOP's close, the title scene built again); each stop has a PNG and the pool dump (the TOP -> title stops
    also the title record / BgPic slots).  Ends with the title left through its Enter again (the TOP is open)"""
    top_to(2)
    framed(["Return"], 3, OPEN_EVS, "oMus")
    say("museum list open: %s" % wait_for(lambda: state().get("mgid") == 1, 60))
    wait_ticks(120, 60.0)
    shot("v_cancel_museum_list")
    framed(["Escape"], 3, list(range(0, 61, 2)), "cMus")
    say("top after the museum cancel: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    wait_ticks(120, 60.0)
    top_to(0)
    framed(["Return"], 3, OPEN_EVS, "oLine")
    say("line list open: %s" % wait_for(lambda: state().get("mgid") == 11, 60))
    wait_ticks(120, 60.0)
    shot("v_cancel_line_list")
    framed(["Escape"], 3, list(range(0, 61, 2)), "cLine")
    say("top after the line cancel: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    wait_ticks(120, 60.0)
    shot("v_cancel_top_before")
    framed(["Escape"], 3, list(range(0, 240, 2)), "cTop")
    title_ready()
    gplan([])
    shot("v_cancel_title_again")
    key("Return", 0.15)
    say("top menu open again: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    wait_ticks(120, 60.0)

def museum_flow():
    """MODE museum (agent ad3b2460): the REAL Museum list -> gallery flow per tick (procTitPut's same-title path: title + circle stay): a stop dump (POOL / SHADE, titput /
    titcirc blocks, rand_cursor) at the listed ticks after each key, the timeline rows (every word of menu_words.h, per tick) in between.
      mL_n : TOP row 2 (Museum) Return: n = 1 10 17 20 30 40 52 53 55 60 70 80 100 (the list opens at about +52: its title circle fly-in)
      mG_n : Museum list idle (>= 100 ticks), ONE Return on row 0 (Train introduction): n = 1 5 10 16 17 18 20 25 30 40 50 52 53 55 60 80 100
      mE_n : gallery idle (>= 100 ticks), Escape (gallery reason 0 -> MMenu_Open(1)): n = 1 10 20 30 40 60 80 100
      mM_n : the same with the Movie show row (Down before the Return, tab 1): n = 10 30 53 60, then the Escape"""
    threading.Thread(target=stop_server, daemon=True).start()
    video_start()
    settle_title()
    key("Return", 0.15)
    say("top menu open: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    wait_ticks(120, 60.0)
    top_to(2)
    framed(["Return"], 3, [1, 10, 17, 20, 30, 40, 52, 53, 55, 60, 70, 80, 100], "mL")
    say("museum list open: %s" % wait_for(lambda: state().get("mgid") == 1, 60))
    wait_ticks(130, 90.0)
    framed(["Return"], 3, [1, 5, 10, 16, 17, 18, 20, 25, 30, 40, 50, 52, 53, 55, 60, 80, 100], "mG")
    say("gallery open: %s" % fmt(state()))
    wait_ticks(110, 90.0)
    framed(["Escape"], 3, [1, 10, 20, 30, 40, 60, 80, 100], "mE")
    say("museum list again: %s" % wait_for(lambda: state().get("mgid") == 1, 60))
    wait_ticks(130, 90.0)
    key("Down"); wait_ticks(20, 30.0)
    framed(["Return"], 3, [10, 30, 53, 60], "mM")
    say("movie gallery open: %s" % fmt(state()))
    wait_ticks(110, 90.0)
    framed(["Escape"], 3, [1, 30, 60, 100], "mE2")
    wait_ticks(130, 90.0)
    # the zoom key of the photo and model rings: KEY_SPACE (ALPad 0x200 -> game mask 0x100, ReadControl 0x1b633c bit 9) through the PRIVATE shim ~/zoom_lane/port
    # (XK_Tab -> KEY_SPACE; the shared shim has space = decide only): a tap of 3 ticks = one rising edge of 0x100
    key("Up"); wait_ticks(20, 30.0)
    gplan([])
    key("Return")
    wait_for(lambda: state().get("i_st") == 3, 90)
    wait_ticks(40, 60.0)
    framed(["Return"], 3, [60], "zP")                      # the photo ring from card 0
    wait_ticks(60, 60.0)
    framed(["Tab"], 3, [1, 5, 10, 20, 30], "zPa")
    wait_ticks(60, 60.0)
    framed(["Tab"], 3, [1, 5, 10, 20, 30], "zPb")
    wait_ticks(60, 60.0)
    framed(["c"], 3, [60], "zMd")                          # photo -> model ring
    wait_word("ts0_load", 2, 120)
    wait_ticks(60, 60.0)
    framed(["Tab"], 3, [1, 5, 10, 20, 30], "zMa")
    wait_ticks(60, 60.0)
    framed(["Tab"], 3, [1, 5, 10, 20, 30], "zMb")
    wait_ticks(40, 60.0)
    shot("v_museum_flow_end")

def title_run():
    """MODE title (see the header)"""
    threading.Thread(target=stop_server, daemon=True).start()
    video_start()
    title_intro_phase()
    settle_title()
    title_phase()
    say("top menu open: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    wait_ticks(60, 60.0)
    shot("v_top_after_title")
    cancel_phase()

def options_run(with_title=False):
    """MODE options (see the header); MODE optionsT runs the frame-exact title phase first"""
    threading.Thread(target=stop_server, daemon=True).start()
    video_start()
    if with_title:
        title_intro_phase()
    settle_title()
    if with_title:
        title_phase()
        say("top menu open: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
        wait_ticks(60, 60.0)
        cancel_phase()
    else:
        key("Return", 0.15)
    say("top menu open: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
    time.sleep(5 * TS)
    top_to(3)
    framed(["Return"], 3, OPEN_EVS, "oOpt")
    say("options list open: %s" % wait_for(lambda: state().get("mgid") == 2, 60))
    wait_ticks(120, 60.0)
    shot("v_options_row0")
    # 6: list -> page -> list for row 0 (every 2nd tick for 40 ticks after the Enter and after the Escape)
    ev2 = list(range(1, 41, 2))
    framed(["Return"], 3, ev2, "optR0in")
    say("page row 0: " + fmt(state()))
    wait_ticks(120, 60.0); shot("v_options_page0")
    framed(["Escape"], 3, ev2, "optR0out")
    say("back to the list: " + fmt(state()))
    wait_ticks(120, 60.0)
    # 1: the list on row 4
    for _ in range(4):
        key("Down"); wait_ticks(14, 20.0)
    wait_ticks(60, 30.0)
    say("row 4: " + fmt(state())); shot("v_options_row4")
    # 2: Enter on row 4: the list decide / close, then the dialog (a stop on every tick 40..80, then steady)
    vmem("before", "optiondata", 0x6e180c, 0x4c)
    n = framed(["Return"], 3, list(range(40, 81)) + [100, 130, 160], "dlgIn")
    say("dialog in: %d stops: %s" % (n, fmt(state())))
    wait_ticks(60, 60.0); shot("v_dialog_idle")
    # 3: Left, Right (the cursor starts on the second item)
    framed(["Left"], 3, [0, 2, 5, 10], "dlgL")
    wait_ticks(40, 60.0)
    framed(["Right"], 3, [0, 2, 5, 10], "dlgR")
    wait_ticks(40, 60.0)
    # 4: Escape on the second item (and the reopened list), then Enter on the second item
    framed(["Escape"], 3, list(range(0, 31)) + [40, 60], "dlgEsc")
    say("after escape: " + fmt(state()))
    wait_ticks(100, 60.0); shot("v_options_after_esc")
    framed(["Return"], 3, [60, 100], "optRe1")                   # row 4 again: the dialog
    wait_ticks(80, 60.0)
    framed(["Return"], 3, list(range(0, 31)) + [40, 60], "dlgNo")
    say("after no: " + fmt(state()))
    wait_ticks(100, 60.0); shot("v_options_after_no")
    # 5: Enter on the first item: the reset (optiondata before / after)
    framed(["Return"], 3, [60, 100], "optRe2")
    wait_ticks(80, 60.0)
    framed(["Left"], 3, [20], "dlgL2")
    wait_ticks(30, 30.0)
    vmem("yes_before", "optiondata", 0x6e180c, 0x4c)
    framed(["Return"], 3, list(range(0, 31)) + [40, 60, 100], "dlgYes")
    say("after yes: " + fmt(state()))
    wait_ticks(100, 60.0)
    vmem("yes_after", "optiondata", 0x6e180c, 0x4c)
    shot("v_options_after_yes")
    key("Escape"); time.sleep(4 * TS); shot("v_top_back")

def hold_run():
    """KEY REPEAT measurement: hold Right / Left / Down / Up for HT logic ticks on each page (the poll log carries every pad / menu word per tick)"""
    HT = int(OPTS.get("ht", "90"))
    phases = OPTS.get("phases", "AB")
    pages = OPTS.get("pages", "title+top+list+loot").split("+")
    say("hold run: HT=%d phases=%s pages=%s" % (HT, phases, pages))

    def phase(name):
        """A: X autorepeat off + XSendEvent (one KeyPress per hold, a true level); B: autorepeat on + XTEST fake input (what a user holding a key gives)"""
        xr = name == "B"
        KM = "xtest" if xr else "send"
        globals()["KM"] = KM
        TMIN[0] = float(OPTS.get("tmin", "3.0")) if xr else 0.0
        subprocess.run(["xset", "r", "on" if xr else "off"], env=ENV, capture_output=True, timeout=10)
        if xr:                               # XTEST events go to the focus window: the pointer inside the game window, the focus on it
            subprocess.run(["xdotool", "mousemove", "100", "100"], env=ENV, capture_output=True, timeout=10)
            subprocess.run(["xdotool", "windowfocus", WIN], env=ENV, capture_output=True, timeout=10)
        q = subprocess.run(["xset", "q"], env=ENV, capture_output=True, text=True, timeout=10).stdout
        with open(os.path.join(OUT, "xset_q_%s.txt" % name), "w") as f:
            f.write(q)
        with LOCK:
            LOG.write("%9.3f PHASE %s xr=%s km=%s sys=%d\n" % (time.time(), name, "on" if xr else "off", KM, sysw())); LOG.flush()
        say("phase %s: xset r %s, keys by %s" % (name, "on" if xr else "off", KM))

    def holds(keys):
        for k in keys:
            hold_ticks(k, HT)                # the long hold: the repeat, if there is one
            hold_ticks(k, 3, tmin=0.0)       # and a tap of 3 ticks: moves per press (the shim's key injection next to the pad's own pulse)

    def to_list():                           # title -> top menu (-> its rows) -> the Yamanote line list
        title_ready()
        key("Return", 0.15)
        say("top menu open: %s" % wait_for(lambda: state().get("mgid") == 0, 60))
        time.sleep(4 * TS)
        if "top" in pages:
            holds(("Down", "Up"))
            for attempt in range(20):        # back to the first row (Driver's work), state checked
                if state().get("cur") == 0:
                    break
                key("Down"); time.sleep(1.5 * TS)
        key("Return", 0.15)                  # Driver's work -> the Yamanote line list
        say("line list open: %s" % wait_for(lambda: state().get("mgid") == 11, 60))
        time.sleep(6 * TS)

    def list_and_loot():
        if "list" in pages:
            holds(("Right", "Left"))
            go_to(0, ROW)
            holds(("Down", "Up"))
        go_to(LINE, ROW)                     # ROW >= 1: never the tutorial row
        if "loot" in pages and open_loot("hold"):
            loot_idle("hold")
            holds(("Right", "Left", "Right"))
            key("Escape"); time.sleep(0.5)
            wait_for(lambda: state().get("mgid") == 11 + LINE and state().get("ls") in (0, 5), 40 * TS)

    first = phases[0]
    phase(first)
    if first == "A" and "title" in pages:
        title_ready()                        # the push-start wait of the attract cycle: no menu is open, the shim injects no direction key
        holds(("Right", "Left", "Down", "Up"))
        time.sleep(1.0)
    to_list()
    list_and_loot()
    if len(phases) > 1:
        phase(phases[1])
        list_and_loot()
    time.sleep(2)

try:
    if MODE == "pages":
        pages_walk()
        raise SystemExit(0)
    if MODE == "gallery":
        gallery_run()
        raise SystemExit(0)
    if MODE == "viewers":
        viewers_run()
        raise SystemExit(0)
    if MODE == "options":
        options_run()
        raise SystemExit(0)
    if MODE == "optionsT":
        options_run(True)
        raise SystemExit(0)
    if MODE == "museum":
        museum_flow()
        raise SystemExit(0)
    if MODE == "title":
        title_run()
        raise SystemExit(0)
    if HOLD:
        hold_run()
        raise SystemExit(0)
    if MODE.startswith("survey"):
        list_open()
        for (l, r) in TARGETS:
            assert r >= 1, "never the tutorial row"
            survey_target(l, r)
        if MODE == "survey+go":
            go_to(LINE, ROW)
            open_loot("go"); loot_idle("go")
            shot("go_idle")
            run_confirm_path()
        time.sleep(2)
        raise SystemExit(0)
    video_start()           # before the navigation: ffmpeg needs seconds to start on a loaded RPi5 and the decide / close frames come first
    main_path()
    time.sleep(1.0)
    shot("pre_confirm")
    open_loot("c1")
    arm_for("open", 2.0 * TS)
    loot_idle("c1")
    dump_mem("c1_idle")
    shot("loot_idle", trace_s=1.6)
    if MODE == "cancel":
        key("Escape"); time.sleep(0.5)
        say("escape: " + fmt(state()))
        wait_for(lambda: state().get("mgid") == 11 + LINE and state().get("ls") in (0, 5), 40 * TS)
        time.sleep(3 * TS)
        shot("back_to_list", trace_s=1.6)
        open_loot("c2"); loot_idle("c2"); shot("loot_idle2")
        key("Escape"); time.sleep(3 * TS); shot("back_to_list2")
    elif MODE in ("full", "keys"):
        if MODE == "keys":
            for k in ("Down", "Up", "q", "c", "space"):
                key(k); time.sleep(1.5 * TS); shot("probe_" + k); say("after %s: %s" % (k, fmt(state())))
        cmax = state().get("cmax", 0)
        say("chip max %s" % cmax)
        for i in range(cmax):
            key("Right"); time.sleep(0.4)
            arm_for("move_r%d" % (i + 1), 1.0 * TS)
            time.sleep(0.8 * TS)
            dump_mem("c1_chip%d" % (i + 1))
            shot("chip_%d" % (i + 1))
            say("chip now %s" % state().get("chip"))
        key("Right"); time.sleep(1.0 * TS); say("extra Right at the end: chip=%s" % state().get("chip"))
        for i in range(cmax + 1):
            key("Left"); time.sleep(1.2 * TS)
        say("back at chip %s" % state().get("chip"))
        shot("chip_back")
        if MODE == "keys":
            key("Escape"); time.sleep(3 * TS); shot("probe_escape")
        else:
            run_confirm_path()
    time.sleep(2)
except SystemExit:
    pass
except Exception as e:
    import traceback
    say("EXCEPTION %s" % traceback.format_exc())
finally:
    video_stop()
    POLL_STOP[0] = True
say("done")
PY
RC=$?
if [ "$HOLD_DEBUG" = 1 ]; then
    cleanup; trap - EXIT                      # stop dgf first: the gate still appends to timeline.csv
    # keep the outputs small: the per-tick CSV and the filtered game log (X key events, the shim's injections, the calls with a pending key) compressed
    [ -f "$OUT/timeline.csv" ] && gzip -f "$OUT/timeline.csv"
    [ -f "$OUT/game_keys.log" ] && gzip -f "$OUT/game_keys.log"
    du -sh "$OUT" | cat
fi
echo "done (python exit $RC); outputs in $OUT"
exit $RC
