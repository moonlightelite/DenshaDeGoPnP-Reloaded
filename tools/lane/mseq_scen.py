#!/usr/bin/env python3
"""mseq_scen.py - scenarios of the tick-exact MENU transition series (original: tools/lane/orig_gldt_menuseq.sh, port: tools/lane/impl_gldt_menu.sh) and the port-side words derived from them.

    mseq_scen.py gen NAME > scen_NAME.txt             the scenario file of the original driver (stops / keys, every number an ev = logic frame since the arming edge)
    mseq_scen.py port NAME --b0 SWAP [--lo -2 --hi 1]   the port's environment words: DGF_KEYSCRIPT (key at swap B0 + ev) and GLDT_RANGES (the recorder windows of every snapshot stop)
    mseq_scen.py port-log RUN_DIR --b0 SWAP           the same, from a finished original run's keys.jsonl (the keys that were actually pressed)

ev 0 = the arming edge (the title manager reaches state 8: the first title idle tick). B0 = the port swap of that tick (DGF_TITLE_SWAP_DBG `[ttsw]` line, first swap with tm=8).
The port presses a key at the main-loop iteration (swap) B0 + ev + KEY_DELTA and holds it the same number of ticks; the recorder windows cover B0 + ev + [lo, hi] of each snapshot stop
(the display lag of the two pipelines is a small constant shift, found by tools/lane/dsd2d_series.py over the series).
"""
import argparse
import json
import os
import sys

KEYMAP = {"Return": "enter", "Escape": "esc", "Up": "up", "Down": "down", "Left": "left", "Right": "right", "space": "space", "Tab": "space", "s": "s", "q": "q", "c": "c", "e": "e",
          "x": "x", "z": "z", "b": "b", "bracketright": "rbracket", "bracketleft": "lbracket"}


class Scen:
    def __init__(self, arm="arm tmgr 0x8"):
        self.lines = [arm]
        self.title_evs = set()   # evs of the keys the TITLE MANAGER reads (the original sees them one tick before the menus see theirs: K + 3 against K + 4)
        self.opt_evs = set()     # evs of cursor keys that an OPTIONS PAGE reads (optpage::mmenuMain through setOptionPageKey: its hub is __MM_menuselready, whose key latency is the one of Return / Escape, so no extra loop; the Default dialog's cursor keys keep the extra loop: a2 / b2 holds dI_ dL_ dR_ exact with it)
        self.page_evs = set()    # evs of Return / Escape keys that a PAGE reads itself (the route select page: procLootMenu getMenuKey(0)): the port's page needs the cursor keys' extra loop for them too
        self.pokes = []     # (ev, addr, value): the `poke` lines
        self.keys = []      # (ev, key, hold)
        self.stops = []     # (prefix, a, b, step)

    def stops_(self, prefix, a, b, step=1, shot=5):
        self.lines.append("stops %s %d %d %d %d" % (prefix, a, b, step, shot))
        self.stops.append((prefix, a, b, step))

    def key(self, ev, key, hold=3, title=False, page=False, opt=False):
        self.lines.append("key %d %s %d" % (ev, key, hold))
        self.keys.append((ev, key, hold))
        if title:
            self.title_evs.add(ev)
        if page:
            self.page_evs.add(ev)
        if opt:
            self.opt_evs.add(ev)

    def guard(self, ev, word, val):
        self.lines.append("guard %d %s %d" % (ev, word, val))

    def poke(self, ev, addr, val):
        """poke EV HEXADDR VALUE: the original driver writes the int32 VALUE at the stop of ev EV (the port has no counterpart: its words are environment knobs)"""
        self.lines.append("poke %d %s 0x%x" % (ev, addr, val))
        self.pokes.append((ev, addr, val))

    def comment(self, c):
        self.lines.append("# " + c)

    def text(self):
        return "\n".join(self.lines) + "\n"

    def snapshot_evs(self):
        evs = set()
        for _, a, b, st in self.stops:
            evs.update(range(a, b + 1, st))
        return sorted(evs)


def dense(s, prefix, k, pre=2, d1=24, d2=60, step2=3):
    """stops around a key at ev k: every tick from k-pre to k+d1, then every step2-th tick to k+d2"""
    s.stops_(prefix, k - pre, k + d1, 1)
    s.stops_(prefix, k + d1 + step2, k + d2, step2)


def scen_a():
    """hold A: title idle, title -> TOP, TOP idle + cursor, TOP -> Yamanote list, list idle, line change, cursor scroll, list -> route select"""
    s = Scen()
    s.comment("title idle / attract (the title manager state 8; stride 25)")
    s.stops_("ti", 25, 1000, 25)
    s.comment("title -> TOP: Return at ev 1040")
    s.key(1040, "Return", 3, title=True)
    s.stops_("tt", 1036, 1100, 1)
    s.stops_("tt", 1102, 1400, 3)
    s.comment("TOP idle")
    s.stops_("tp", 1403, 1700, 30)
    s.comment("TOP cursor: Down x3, Up x3 (60 ticks apart)")
    for i, (k, name) in enumerate([(1500, "Down"), (1560, "Down"), (1620, "Down"), (1680, "Up"), (1740, "Up"), (1800, "Up")]):
        s.key(k, name, 3)
        dense(s, "tc", k, 2, 20, 56, 4)
    s.guard(1495, "mgid", 0)
    s.comment("TOP -> Yamanote list: Return on row 0 (Driver's work)")
    s.key(1900, "Return", 3)
    s.stops_("lo", 1898, 1960, 1)
    s.stops_("lo", 1964, 2120, 4)
    s.stops_("li", 2160, 2360, 40)
    s.guard(2390, "mgid", 11)
    s.comment("line change: Right x3, Left x3 (70 ticks apart)")
    for k, name in [(2400, "Right"), (2470, "Right"), (2540, "Right"), (2610, "Left"), (2680, "Left"), (2750, "Left")]:
        s.key(k, name, 3)
        dense(s, "ln", k, 2, 28, 66, 4)
    s.guard(2835, "mgid", 11)
    s.comment("Yamanote list cursor: Down x10 (rows 0 -> 10, 36 ticks apart), then Up x8 (row 2)")
    k = 2840
    for i in range(10):
        s.key(k, "Down", 3)
        s.stops_("cu", k - 1, k + 33, 2)
        k += 36
    for i in range(8):
        s.key(k, "Up", 3)
        s.stops_("cu", k - 1, k + 33, 2)
        k += 36
    s.comment("list -> route select: Up to row 1, Return")
    s.key(k, "Up", 3)
    s.stops_("cu", k - 1, k + 33, 2)
    k += 40
    s.key(k, "Return", 3)
    s.stops_("rs", k - 2, k + 80, 1)
    s.stops_("rs", k + 84, k + 400, 4)
    s.stops_("ri", k + 420, k + 620, 40)
    return s


def scen_smoke():
    """a few seconds: title idle + the first ticks of the decide (checks the machinery and the key / swap calibration)"""
    s = Scen()
    s.stops_("ti", 25, 100, 25)
    s.key(110, "Return", 3, title=True)
    s.stops_("tt", 106, 130, 1)
    s.stops_("tt", 132, 160, 4)
    return s


def around(s, prefix, k, pre=1, d1=36, step=2):
    """stops at every STEP-th tick from k-pre to k+d1 around a key at ev k"""
    s.stops_(prefix, k - pre, k + d1, step)


def to_top(s, k=60):
    """title Return at ev k, sparse stops to the open TOP (the dense series is scenario a)"""
    s.key(k, "Return", 3, title=True)
    s.stops_("tt", k - 20, k + 360, 20)


def scen_b1():
    """hold B1: Museum: TOP -> Museum list -> gallery (Train introduction) -> card cursor -> photo ring (keys, zoom, exit) -> model ring (zoom, exit) -> gallery -> list -> Movie show page -> movie ring -> list -> TOP"""
    s = Scen()
    to_top(s)
    s.comment("TOP: Down x2 to Museum, Return = Museum list open")
    s.key(420, "Down", 3); around(s, "tc", 420, 1, 30, 3)
    s.key(480, "Down", 3); around(s, "tc", 480, 1, 30, 3)
    s.guard(550, "mgid", 0)
    s.key(560, "Return", 3)
    s.stops_("mL", 558, 620, 1); s.stops_("mL", 624, 760, 4)
    s.guard(790, "mgid", 1)
    s.comment("Museum list -> gallery (Train introduction)")
    s.key(800, "Return", 3)
    s.stops_("mG", 798, 860, 1); s.stops_("mG", 864, 1000, 4); s.stops_("mi", 1004, 1100, 32)
    s.comment("gallery card cursor Right, Down, Left, Up")
    for k, name in [(1120, "Right"), (1180, "Down"), (1240, "Left"), (1300, "Up")]:
        s.key(k, name, 3); around(s, "gc", k, 1, 36, 2)
    s.comment("decide -> photo ring")
    s.key(1380, "Return", 3)
    s.stops_("pr", 1378, 1520, 2); s.stops_("pi", 1524, 1700, 30)
    s.comment("photo ring: Return (next photo), Tab (zoom) x2")
    s.key(1720, "Return", 3); around(s, "pn", 1720, 1, 40, 2)
    s.key(1830, "Tab", 3); around(s, "pz", 1830, 1, 40, 2)
    s.key(1940, "Tab", 3); around(s, "pz", 1940, 1, 40, 2)
    s.comment("photo ring Escape -> gallery")
    s.key(2060, "Escape", 3); s.stops_("px", 2058, 2230, 2)
    s.stops_("gi", 2234, 2380, 40)
    s.comment("gallery: Return -> photo ring, c -> model ring (zoom Tab x2, Escape)")
    s.key(2400, "Return", 3); s.stops_("pr", 2398, 2480, 4)
    s.key(2650, "c", 3); s.stops_("pm", 2648, 2780, 2); s.stops_("mi2", 2784, 2890, 30)
    s.key(2900, "Tab", 3); around(s, "mz", 2900, 1, 40, 2)
    s.key(3010, "Tab", 3); around(s, "mz", 3010, 1, 40, 2)
    s.key(3150, "Escape", 3); s.stops_("mx", 3148, 3330, 2)
    s.comment("gallery Escape -> Museum list; Down = Movie show; Return = movie page")
    s.key(3400, "Escape", 3); s.stops_("ge", 3398, 3480, 2); s.stops_("mj", 3484, 3590, 30)
    s.key(3600, "Down", 3); around(s, "md", 3600, 1, 30, 3)
    s.key(3660, "Return", 3); s.stops_("mM", 3658, 3760, 2); s.stops_("mn", 3764, 3980, 36)
    s.comment("movie page: Return on card 0 = movie ring")
    s.key(4000, "Return", 3); s.stops_("mv", 3998, 4200, 3)
    s.comment("the movie ring ends by itself (the stub plays no movie): Escape = gallery -> Museum list, Escape = list -> TOP (the msb3 hold of 2026-11-12 pressed a third Escape here, which is TOP -> title, and derailed the Options part)")
    s.key(4350, "Escape", 3); s.stops_("me", 4348, 4440, 3)
    s.key(4550, "Escape", 3); s.stops_("mf", 4548, 4640, 3)
    s.stops_("cm", 4644, 4740, 6)
    return s


def scen_b3o():
    """the Museum part of the msb3 hold of 2026-11-12 (the original capture the `cm` series was taken from): scen_b1 up to the Museum list's Escape (ev 4550, the TOP opens) + a third Escape at
    ev 4750 = TOP -> title (SubProc 7 totitle_fadeout at ev 4774) and the `cm` stops 4748 .. 4850 (scen_b1 itself stops before that Escape)"""
    s = scen_b1()
    s.lines = [ln for ln in s.lines if not ln.startswith("stops cm ")]
    s.stops = [x for x in s.stops if x[0] != "cm"]
    s.key(4750, "Escape", 3)
    s.stops_("cm", 4748, 4850, 2)
    return s


def scen_b2():
    """hold B2: Options: TOP -> Options list -> page 0 (toggles) -> list -> page 1 / 2 / 3 -> row 4 (Default initialize dialog: Left / Right / Escape / No / Yes) -> TOP"""
    s = Scen()
    to_top(s)
    for k in (420, 480, 540):
        s.key(k, "Down", 3); around(s, "tc", k, 1, 30, 3)
    s.guard(610, "mgid", 0)
    s.key(620, "Return", 3)
    s.stops_("oO", 618, 700, 1); s.stops_("oO", 704, 800, 4); s.guard(850, "mgid", 2)
    s.comment("row 0 page (Display option): rows Down / Right / Left / Up, Escape")
    s.key(900, "Return", 3); s.stops_("o0", 898, 1000, 2); s.stops_("oi", 1004, 1090, 30)
    for k, name in [(1100, "Down"), (1160, "Right"), (1220, "Left"), (1280, "Up")]:
        s.key(k, name, 3, opt=True); around(s, "ot", k, 1, 40, 2)
    s.key(1360, "Escape", 3); s.stops_("o0x", 1358, 1500, 2)
    s.comment("rows 1 .. 3: pages (Sound volume, Controller, Save/Load)")
    k = 1600
    for row in (1, 2, 3):
        s.key(k, "Down", 3); around(s, "od", k, 1, 28, 3)
        s.key(k + 60, "Return", 3); s.stops_("op%d" % row, k + 58, k + 160, 2); s.stops_("opi%d" % row, k + 164, k + 280, 40)
        s.key(k + 300, "Right", 3, opt=True); around(s, "ov%d" % row, k + 300, 1, 36, 3)
        s.key(k + 380, "Escape", 3); s.stops_("opx%d" % row, k + 378, k + 480, 3)
        k += 580
    s.comment("row 4 (Default initialize): the dialog")
    s.key(k, "Down", 3); around(s, "od", k, 1, 28, 3)
    s.key(k + 60, "Return", 3); s.stops_("dI", k + 58, k + 140, 1); s.stops_("dI", k + 144, k + 280, 4)
    s.key(k + 300, "Left", 3); around(s, "dL", k + 300, 1, 20, 1)
    s.key(k + 360, "Right", 3); around(s, "dR", k + 360, 1, 20, 1)
    s.key(k + 420, "Escape", 3); s.stops_("dE", k + 418, k + 500, 2)
    s.key(k + 620, "Return", 3); s.stops_("dI2", k + 618, k + 700, 4)
    s.key(k + 760, "Return", 3); s.stops_("dN", k + 758, k + 830, 2)
    s.key(k + 940, "Return", 3); s.stops_("dI3", k + 938, k + 1020, 4)
    s.key(k + 1060, "Left", 3); around(s, "dL", k + 1060, 1, 16, 2)
    s.key(k + 1120, "Return", 3); s.stops_("dY", k + 1118, k + 1220, 2)
    s.key(k + 1400, "Escape", 3); s.stops_("cO", k + 1398, k + 1500, 2)
    return s


def scen_w():
    """hold W: the cursor wraps (Up on the first row, Down on the last: __MM_menuselready 0x21921c sets sel_index = field_8 - 1 / 0 and state_a = 2 / 1) of the TOP, the Yamanote list, the Museum list, the
    Options list and the Display page, and the value wrap of the page's first row (Left on the first value / Right on the last)"""
    s = Scen()
    to_top(s)
    s.comment("TOP: Up on row 0 = wrap to row 3, Down on row 3 = wrap to row 0")
    s.key(420, "Up", 3); around(s, "wt", 420, 1, 40, 1)
    s.key(500, "Down", 3); around(s, "wt", 500, 1, 40, 1)
    s.guard(580, "mgid", 0)
    s.comment("Yamanote list: Up on row 0 = wrap to the last row, Down on the last row = wrap to row 0")
    s.key(600, "Return", 3); s.stops_("wo", 598, 700, 4)
    s.guard(790, "mgid", 11)
    s.key(800, "Up", 3); around(s, "wl", 800, 1, 40, 1)
    s.key(880, "Down", 3); around(s, "wl", 880, 1, 40, 1)
    s.key(960, "Escape", 3); s.stops_("wx", 958, 1100, 6)
    s.guard(1130, "mgid", 0)
    s.comment("TOP: Down x2 = Museum, Return = Museum list; Up on row 0 = wrap to row 1, Down on row 1 = wrap to row 0")
    s.key(1140, "Down", 3); around(s, "tc", 1140, 1, 30, 3)
    s.key(1200, "Down", 3); around(s, "tc", 1200, 1, 30, 3)
    s.key(1280, "Return", 3); s.stops_("wm", 1278, 1360, 4)
    s.guard(1400, "mgid", 1)
    s.key(1420, "Up", 3); around(s, "wu", 1420, 1, 40, 1)
    s.key(1500, "Down", 3); around(s, "wu", 1500, 1, 40, 1)
    s.key(1580, "Escape", 3); s.stops_("wy", 1578, 1700, 6)
    s.comment("TOP: Down = Options, Return = Options list; Up on row 0 = wrap to row 4, Down on row 4 = wrap to row 0")
    s.key(1720, "Down", 3); around(s, "tc", 1720, 1, 30, 3)
    s.key(1800, "Return", 3); s.stops_("wp", 1798, 1900, 4)
    s.guard(1950, "mgid", 2)
    s.key(1960, "Up", 3); around(s, "wo2", 1960, 1, 40, 1)
    s.key(2040, "Down", 3); around(s, "wo2", 2040, 1, 40, 1)
    s.comment("Display page (row 0): Left on the first value, Right x3 (the wrap at the last value), Up on row 0, Down on the last row")
    s.key(2120, "Return", 3); s.stops_("wq", 2118, 2260, 4)
    for k, name in [(2300, "Left"), (2360, "Right"), (2420, "Right"), (2480, "Right")]:
        s.key(k, name, 3, opt=True); around(s, "wv", k, 1, 30, 2)
    s.key(2560, "Up", 3, opt=True); around(s, "wd", 2560, 1, 40, 1)
    s.key(2640, "Down", 3, opt=True); around(s, "wd", 2640, 1, 40, 1)
    s.key(2720, "Escape", 3); s.stops_("wz", 2718, 2800, 4)
    s.key(2820, "Escape", 3); s.stops_("wz", 2818, 2900, 6)
    return s


def scen_x():
    """hold X: the Start Check PASS and what follows (the exit fade, the loading display): the title -> TOP -> Yamanote list -> route select -> Start Check flow of scenario c1 with the controller type patched to 3
    (IsDencon 0x1b5cdc: `movs r0, #3`, the word 0x47702003: the pass of the shipped type 2 needs EB, which the lane's keys never produced inside the check; type 3 passes at N and B8 = eight `]` presses), then the pass,
    procExamMenu's state 6 (20 frames), the hand-over (state 8), MenuTask's exit fade (menuinfo 5, 121 frames) and GameTask's loading display"""
    s = Scen()
    to_top(s)
    s.key(420, "Return", 3); s.stops_("lo", 418, 480, 8)
    s.guard(690, "mgid", 11)
    s.key(780, "Return", 3); s.stops_("rs", 778, 860, 8); s.stops_("ri", 880, 1280, 80)
    s.poke(1300, "0x1b5cdc", 0x47702003)
    s.key(1400, "Return", 3)
    s.stops_("sk", 1398, 1480, 1); s.stops_("sk", 1488, 1700, 8)
    for i in range(8):
        k = 1720 + 12 * i
        s.key(k, "bracketright", 3); s.stops_("sb", k - 1, k + 8, 1)
    s.stops_("xp", 1818, 2030, 1)
    s.stops_("xf", 2034, 2400, 4)
    return s


def scen_t1():
    """hold T1: the title -> TOP release tick by tick: the decide (Return at ev 60, stops every 4 ticks), then EVERY tick of the title's counter 0x1e release (__tm_tomenu 0x1f14a8 frees the title sprites: a2 tt_ ev 1135 / 1138, a hold with a stop every third tick there, had the
    four parked title records (176x64, 336x210, 568x28 x2) at counter 31 and not at 34) and the TOP's first ticks"""
    s = Scen()
    s.key(60, "Return", 3, title=True)
    s.stops_("tt", 56, 140, 4)
    s.stops_("tt", 141, 175, 1)
    s.stops_("tt", 178, 260, 4)
    return s


def scen_c1():
    """hold C1: list -> route select page -> chip cursor / mode toggle -> cancel -> route select again -> Start Check (idle)"""
    s = Scen()
    to_top(s)
    s.key(420, "Return", 3); s.stops_("lo", 418, 480, 4)
    s.guard(690, "mgid", 11)
    s.key(700, "Down", 3); around(s, "cu", 700, 1, 30, 3)
    s.key(780, "Return", 3)
    s.stops_("rs", 778, 860, 1); s.stops_("rs", 864, 1060, 4); s.stops_("ri", 1064, 1360, 30)
    s.comment("chip cursor Right / Left, Enjoy toggle s twice")
    for k, name in [(1400, "Right"), (1500, "Left"), (1600, "s"), (1700, "s")]:
        s.key(k, name, 3); around(s, "rc", k, 1, 40, 2)
    s.key(1800, "Escape", 3, page=True); s.stops_("rx", 1798, 1960, 3)
    s.key(2100, "Return", 3); s.stops_("rs2", 2098, 2200, 4)
    s.comment("route select -> Start Check")
    s.key(2400, "Return", 3)
    s.stops_("sk", 2398, 2480, 1); s.stops_("sk", 2484, 2800, 4); s.stops_("ski", 2804, 3100, 30)
    return s



def part_c(s, t):
    """continuation of scenario a on the route select page (opened at ev t - 650, idle until t): chip cursor Right / Left, Enjoy toggle s twice, Escape = back to the list, Return = route select
    again, Return = Start Check (idle)"""
    for k, name in [(t + 50, "Right"), (t + 150, "Left"), (t + 250, "s"), (t + 350, "s")]:
        s.key(k, name, 3)
        around(s, "rc", k, 1, 40, 2)
    s.key(t + 450, "Escape", 3, page=True)
    s.stops_("rx", t + 448, t + 610, 3)
    s.guard(t + 740, "mgid", 11)
    s.key(t + 750, "Return", 3)
    s.stops_("rs2", t + 748, t + 850, 4)
    s.comment("route select -> Start Check")
    s.key(t + 1050, "Return", 3)
    s.stops_("sk", t + 1048, t + 1130, 1)
    s.stops_("sk", t + 1134, t + 1450, 4)
    s.stops_("ski", t + 1454, t + 1750, 30)


def scen_a2():
    """hold A2 = scenario a + part_c: title ... route select, chips, back to the list, route select, Start Check"""
    s = scen_a()
    k_rs = [ev for ev, key, hold in s.keys if key == "Return"][-1]
    part_c(s, k_rs + 650)
    return s


def part_b2(s, t0, from_top=True):
    """Options (scenario b2) starting with the Return on the TOP's Options row at ev t0 (the cursor is on the Options row)"""
    d = t0 - 620
    s.guard(t0 - 10, "mgid", 0)
    s.key(t0, "Return", 3)
    s.stops_("oO", t0 - 2, t0 + 80, 1); s.stops_("oO", t0 + 84, t0 + 180, 4); s.guard(t0 + 230, "mgid", 2)
    s.comment("row 0 page (Display option): rows Down / Right / Left / Up, Escape")
    s.key(900 + d, "Return", 3); s.stops_("o0", 898 + d, 1000 + d, 2); s.stops_("oi", 1004 + d, 1090 + d, 30)
    for k, name in [(1100, "Down"), (1160, "Right"), (1220, "Left"), (1280, "Up")]:
        s.key(k + d, name, 3); around(s, "ot", k + d, 1, 40, 2)
    s.key(1360 + d, "Escape", 3); s.stops_("o0x", 1358 + d, 1500 + d, 2)
    s.comment("rows 1 .. 3: pages (Sound volume, Controller, Save/Load)")
    k = 1600 + d
    for row in (1, 2, 3):
        s.key(k, "Down", 3); around(s, "od", k, 1, 28, 3)
        s.key(k + 60, "Return", 3); s.stops_("op%d" % row, k + 58, k + 160, 2); s.stops_("opi%d" % row, k + 164, k + 280, 40)
        s.key(k + 300, "Right", 3, opt=True); around(s, "ov%d" % row, k + 300, 1, 36, 3)
        s.key(k + 380, "Escape", 3); s.stops_("opx%d" % row, k + 378, k + 480, 3)
        k += 580
    s.comment("row 4 (Default initialize): the dialog")
    s.key(k, "Down", 3); around(s, "od", k, 1, 28, 3)
    s.key(k + 60, "Return", 3); s.stops_("dI", k + 58, k + 140, 1); s.stops_("dI", k + 144, k + 280, 4)
    s.key(k + 300, "Left", 3); around(s, "dL", k + 300, 1, 20, 1)
    s.key(k + 360, "Right", 3); around(s, "dR", k + 360, 1, 20, 1)
    s.key(k + 420, "Escape", 3); s.stops_("dE", k + 418, k + 500, 2)
    s.key(k + 620, "Return", 3); s.stops_("dI2", k + 618, k + 700, 4)
    s.key(k + 760, "Return", 3); s.stops_("dN", k + 758, k + 830, 2)
    s.key(k + 940, "Return", 3); s.stops_("dI3", k + 938, k + 1020, 4)
    s.key(k + 1060, "Left", 3); around(s, "dL", k + 1060, 1, 16, 2)
    s.key(k + 1120, "Return", 3); s.stops_("dY", k + 1118, k + 1220, 2)
    s.key(k + 1400, "Escape", 3); s.stops_("cO", k + 1398, k + 1500, 2)


def scen_b3():
    """hold B3 = scenario b1 (Museum) + the Options part (the TOP's cursor stays on the Museum row after the Museum list's Escape: one Down = Options)"""
    s = scen_b1()
    last = max(ev for ev, key, hold in s.keys)
    t = last + 250
    s.key(t, "Down", 3); around(s, "tc", t, 1, 30, 3)
    part_b2(s, t + 100)
    return s


def scen_d():
    """hold D: the boot (title manager state 2 .. the title idle), title -> TOP, the Conductor's work list (TOP row 1), TOP Escape = back to the title (the restart), title idle, title -> TOP again.
    The arming edge is the title manager reaching state 2 (ev 0), the title idle (state 8) starts at ev 37: the port's B0 is 30 - 37 = -7."""
    s = Scen("arm tmgr 0x2")
    s.comment("boot: the title manager states 2, 3, 6, 7 (the title's fade-in) and the first idle ticks")
    s.stops_("bt", 1, 130, 1)
    s.stops_("ti", 131, 400, 30)
    s.comment("title -> TOP (sparse: the dense series is scenario a)")
    s.key(440, "Return", 3, title=True)
    s.stops_("tt", 436, 476, 4)
    s.stops_("tt", 480, 800, 20)
    s.comment("TOP row 1 (Conductor's work): Down, Return = the list (mgid 15)")
    s.key(860, "Down", 3); around(s, "tc", 860, 1, 30, 3)
    s.guard(920, "mgid", 0)
    s.key(980, "Return", 3)
    s.stops_("co", 978, 1040, 1); s.stops_("co", 1044, 1180, 4); s.stops_("ci", 1184, 1320, 40)
    s.key(1360, "Down", 3); around(s, "cc", 1360, 1, 36, 2)
    s.key(1440, "Up", 3); around(s, "cc", 1440, 1, 36, 2)
    s.key(1520, "Escape", 3); s.stops_("cx", 1518, 1640, 2)
    s.stops_("tp", 1644, 1800, 40)
    s.comment("TOP Escape = back to the title (totitle_fadeout), the title restart, Return = TOP again")
    s.key(1840, "Escape", 3)
    s.stops_("ct", 1838, 1940, 1); s.stops_("ct", 1944, 2200, 3)
    s.stops_("ti2", 2204, 2500, 30)
    s.key(2540, "Return", 3, title=True)
    s.stops_("tt2", 2536, 2600, 2); s.stops_("tt2", 2604, 2900, 6)
    s.stops_("tp2", 2904, 3100, 40)
    return s


def scen_cr():
    """hold CR: the priced rows of the Yamanote list on a fresh card (Yamanote 03 costs 25 000 credits, availability_state 2 = the row item -2): MenuTask 0x1ef81c cases 0xb .. 0xe dispatch -2 to SubProc 3 trainbuyq_choice
    0x1f0118 (inCredit + mn_inCircleMenu(2, cost, credits) = the not-enough-credits message, outCredit at its decide), and with the credits poked above the price (playerdata 0x6e3d88 word 0 = credits) to
    mn_inCircleMenu(0, cost, credits) (buy?), then trainbuy_choice 0x1f0064 (SubProc 4: mn_inCircleMenu(1, 0, 0), outCredit when it is answered) and loot_play(1) = the route select page. Two of outCredit's seven callers
    (0x1f023e, 0x1f00a0) are these."""
    s = Scen()
    to_top(s)
    s.comment("TOP -> Yamanote list, Down x3 to the priced row")
    s.key(420, "Return", 3); s.stops_("lo", 418, 480, 8)
    s.guard(690, "mgid", 11)
    for k in (700, 760, 820):
        s.key(k, "Down", 3); around(s, "cu", k, 1, 12, 4)
    s.comment("decide on the priced row with 0 credits: the list closes, trainbuyq_choice(1) builds the credit panel and the circle message")
    s.key(900, "Return", 3)
    s.stops_("qb", 898, 1100, 1); s.stops_("qi", 1104, 1260, 12)
    s.comment("answer it (decide): outCredit, MMenu_Open(11) = the list again")
    s.key(1280, "Return", 3)
    s.stops_("qc", 1278, 1440, 1); s.stops_("qj", 1444, 1560, 20)
    s.comment("credits poked to 30 000, decide on the same row again: the buy question")
    s.poke(1580, "0x6e3d88", 30000)
    s.key(1600, "Return", 3)
    s.stops_("qy", 1598, 1800, 1); s.stops_("qk", 1804, 1920, 20)
    s.comment("Yes: the price is taken, trainbuy_choice(1) asks to start the route")
    s.key(1940, "Return", 3)
    s.stops_("qs", 1938, 2140, 1); s.stops_("ql", 2144, 2260, 20)
    s.comment("Yes: outCredit, mn_outCircleMenu, loot_play(1) = the route select page")
    s.key(2280, "Return", 3)
    s.stops_("qr", 2278, 2420, 2)
    s.comment("the Enjoy item screens from the same page (SubProc 11 item_choice, 18 item_choice2: square menus; the page's S key = Enjoy, PORT_DIR=~/zoom_lane/port for the key)")
    s.key(2560, "s", 3); around(s, "rc", 2560, 1, 40, 4)
    s.key(2700, "Return", 3)
    s.stops_("ei", 2698, 2900, 1); s.stops_("ej", 2904, 3000, 16)
    s.key(3020, "Right", 3); around(s, "ec", 3020, 1, 60, 2)
    s.key(3160, "Return", 3)
    s.stops_("ek", 3158, 3330, 1); s.stops_("el", 3334, 3420, 14)
    s.key(3440, "Escape", 3); s.stops_("em", 3438, 3560, 2)
    return s


def scen_en():
    """the PORT's counterpart of the Enjoy part of hold CR (same absolute evs from the route select page's opening at ev 2280 on; the original reached that page through the priced-row flows of cr, the port needs
    `-unlockall` for Yamanote 03 and sees the credits as they are: the credit digits differ): TOP -> Yamanote list, Down x3, Return = the route select page, S, Return = item_choice, Right, Return = item_choice2, Escape"""
    s = Scen()
    to_top(s)
    s.key(420, "Return", 3)
    for k in (700, 760, 820):
        s.key(k, "Down", 3)
    s.key(2280, "Return", 3)
    s.key(2560, "s", 3); around(s, "rc", 2560, 1, 40, 4)
    s.key(2700, "Return", 3)
    s.stops_("ei", 2698, 2900, 1); s.stops_("ej", 2904, 3000, 16)
    s.key(3020, "Right", 3); around(s, "ec", 3020, 1, 60, 2)
    s.key(3160, "Return", 3)
    s.stops_("ek", 3158, 3330, 1); s.stops_("el", 3334, 3420, 14)
    s.key(3440, "Escape", 3); s.stops_("em", 3438, 3560, 2)
    return s


def scen_k():
    """hold K: the Conductor's work list (TOP row 1, MenuTask type 0xf) and its priced row: on a fresh card row 0 is a price row (item -2), so the decide closes the list and MenuTask's case 0xf sets SubProc 3 (DAT_006dca6c
    = -3, Set_TrainNo, loot_states+0x28 = 1): trainbuyq_choice's not-enough-credits message (mn_inCircleMenu(2, cost, 0)); its Escape (the cancel key jumps to the item, decide) = outCredit, MMenu_Open(menuwk)
    = the list again; the list's Escape = the TOP. (The first plan, the route-select page of the conductor, is not reachable on a fresh card; hold mcrdk, 279 stops.)"""
    s = Scen()
    to_top(s)
    s.key(420, "Down", 3); around(s, "tc", 420, 1, 30, 3)
    s.guard(490, "mgid", 0)
    s.key(520, "Return", 3)
    s.stops_("ko", 518, 580, 2); s.stops_("ko", 584, 700, 8)
    s.guard(740, "mgid", 15)
    s.key(800, "Return", 3)
    s.stops_("kd", 798, 960, 2); s.stops_("kp", 964, 1100, 12)
    s.key(1140, "Escape", 3)
    s.stops_("kx", 1138, 1300, 3)
    s.key(1360, "Escape", 3)
    s.stops_("ke", 1358, 1480, 3)
    return s


SCENS = {"k": scen_k, "a": scen_a, "smoke": scen_smoke, "b1": scen_b1, "b2": scen_b2, "c1": scen_c1, "a2": scen_a2, "b3": scen_b3, "b3o": scen_b3o, "d": scen_d, "w": scen_w, "x": scen_x, "t1": scen_t1, "cr": scen_cr, "en": scen_en}


def port_words(s, b0, lo, hi, key_delta=0):
    """DGF_KEYSCRIPT: the port presses a key at loop B0 + ev + key_delta (title keys, Return keys) / + 1 more (the cursor keys of the menus): the original's title manager sees a key 3 ticks after the stop, its menus 4.
    Measured on the a2 hold (2026-11-12, mseq_report best shift per segment): the cursor keys of the TOP / lists need + 1 (tc, ln, cu: shift 0 with it), the Return keys of the menus do not (TOP -> list: the close
    slide starts at ev 1935 in the original, 1936 in the port with + 1; line list -> route select: shift + 1 with it), nor does an Escape (the d hold: Escape from the Conductor list and from the TOP: shift + 1 with the extra loop, exact at 0 without):
    the port's decide / cancel paths read a Return or an Escape one tick after its cursor path reads a cursor key."""
    ks = ",".join("%d:%s:%d" % (b0 + ev + key_delta + (0 if (ev in s.title_evs or ev in getattr(s, "opt_evs", ()) or (key in ("Return", "Escape") and ev not in s.page_evs)) else 1), KEYMAP.get(key, key.lower()), hold) for ev, key, hold in s.keys)
    return ks, ranges(s.snapshot_evs(), b0, lo, hi)


def port_credits(s, b0):
    """DGF_CREDITS_AT: the port counterpart of the `poke` lines that write the credits (playerdata 0x6e3d88, word 0): the port writes them at loop B0 + ev (hold cr: 30 000 at ev 1580)"""
    return ",".join("%d:%d" % (b0 + ev, val) for ev, addr, val in getattr(s, "pokes", []) if addr.lower() in ("0x6e3d88", "6e3d88"))


def ranges(evs, b0, lo, hi):
    rr = []
    for ev in evs:
        a, b = max(0, b0 + ev + lo), b0 + ev + hi + 1
        if b <= 0:
            continue
        if rr and a <= rr[-1][1]:
            rr[-1][1] = max(rr[-1][1], b)
        else:
            rr.append([a, b])
    return ",".join("%d-%d" % (a, b) for a, b in rr)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=["gen", "port", "port-log"])
    ap.add_argument("name")
    ap.add_argument("--b0", type=int, default=0)
    ap.add_argument("--lo", type=int, default=-2)
    ap.add_argument("--hi", type=int, default=1)
    ap.add_argument("--key-delta", type=int, default=0)
    a = ap.parse_args()
    if a.cmd == "port-log":
        keys = []
        evs = []
        for ln in open(os.path.join(a.name, "keys.jsonl")):
            r = json.loads(ln)
            keys.append(r)
        down = {}
        out = []
        for r in keys:
            if r["op"] == "down":
                down[r["key"]] = r["ev"]
            else:
                d = down.pop(r["key"], None)
                if d is not None:
                    out.append((d, r["key"], r["ev"] - d))
        for ln in open(os.path.join(a.name, "stops.jsonl")):
            r = json.loads(ln)
            if r["ring"] != -1 and r["ev_n"] is not None:
                evs.append(int(r["ev_n"]))
        ks = ",".join("%d:%s:%d" % (a.b0 + ev + a.key_delta, KEYMAP.get(k, k.lower()), h) for ev, k, h in out)
        print("DGF_KEYSCRIPT=%s" % ks)
        print("GLDT_RANGES=%s" % ranges(sorted(evs), a.b0, a.lo, a.hi))
        return
    s = SCENS[a.name]()
    if a.cmd == "gen":
        sys.stdout.write(s.text())
    else:
        ks, rg = port_words(s, a.b0, a.lo, a.hi, a.key_delta)
        print("DGF_KEYSCRIPT=%s" % ks)
        print("GLDT_RANGES=%s" % rg)
        cr = port_credits(s, a.b0)
        if cr:
            print("DGF_CREDITS_AT=%s" % cr)


if __name__ == "__main__":
    main()
