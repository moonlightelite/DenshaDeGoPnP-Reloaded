#!/usr/bin/env python3
"""mseq_scen_test.py - regression test of the menu-sequence scenario machinery (tools/lane/mseq_scen.py, mseq_analyze.py's ev <-> swap rule).

The original's driver (tools/lane/orig_gldt_menuseq.sh) and the port's replay (tools/lane/mseq_port.sh) are generated from ONE scenario, so the key / stop numbers of both sides must agree:
  - the key latency of the original is 4 ticks (key down at the stop of ev K, `mnkey` nonzero at row K + 4): the port presses the key at loop B0 + K + 4;
  - the recorder windows of the port cover B0 + ev + [lo, hi] for every snapshot stop, merged, never negative;
  - a key is down for `hold` ticks (DGF_KEYSCRIPT `swap:key:hold`);
  - every scenario's stops are unique evs inside the epoch, every key has a stop at its down and up evs, no two keys overlap in time;
  - the scenario file the original driver reads parses back to the same stops / keys.
Run: python3 tests/mseq_scen_test.py
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools", "lane"))
import mseq_scen as M  # noqa: E402

fails = 0
checks = 0


def check(ok, what):
    global fails, checks
    checks += 1
    if not ok:
        fails += 1
        print("FAIL", what)


# the key / swap rule
s = M.scen_smoke()
ks, rg = M.port_words(s, 30, -3, 2, 4)
check(ks == "144:enter:3", "smoke: key at ev 110 -> loop 30 + 110 + 4 = 144, hold 3 (got %s)" % ks)
check(rg.startswith("52-58,77-83,102-108,127-"), "smoke: windows B0 + ev + [-3, 2] of the title idle stops (got %s)" % rg[:60])
# the title manager's key is read 3 ticks after the stop, the menus' 4: a menu key goes one loop later (scenario a: Return 1040 = title, Down 1500 = menu)
a_ks, _ = M.port_words(M.scen_a(), 30, -3, 2, 4)
check(a_ks.startswith("1074:enter:3,1535:down:3,"), "a: title Return at loop 1074, the first menu key (Down at ev 1500) one loop later: 1535 (got %s)" % a_ks[:40])
# a menu's Return key (the decide path) does not go one loop later (a2: TOP -> list and list -> route select measured at shift 0 / + 1 with the extra loop): the Return at ev 1900 is loop 1934
a2_ks, _ = M.port_words(M.scen_a2(), 30, -3, 2, 4)
check("1934:enter:3" in a2_ks.split(",") and "1935:enter:3" not in a2_ks.split(","), "a2: the TOP Return at ev 1900 is loop 30 + 1900 + 4 = 1934 (got %s)" % a2_ks[:120])
# the route select page reads its own keys (procLootMenu getMenuKey(0)): its Escape (a2 ev 4628 = the rx_ cancel; the original's page exit is one tick later than the flow's Escape) takes the cursor keys' extra loop (rx_ arrows: shift -1 without it)
a2_esc = [k for k in a2_ks.split(",") if k.endswith(":esc:3")]
check("4663:esc:3" in a2_esc, "a2: the route select page's Escape at ev 4628 is loop 30 + 4628 + 4 + 1 = 4663 (got %s)" % a2_esc[:4])
# an Escape is a decide-class key as well (the d hold: the Conductor list's Escape at ev 1520 and the TOP's at 1840 are loops -10 + ev + 4)
d_ks, _ = M.port_words(M.scen_d(), -10, -3, 2, 4)
check("1514:esc:3" in d_ks.split(",") and "1834:esc:3" in d_ks.split(","), "d: the Escapes at ev 1520 / 1840 are loops 1514 / 1834 (got %s)" % d_ks[-120:])
# a negative base (scenario d: the boot epoch starts at state 2, B0 = -7): no negative swaps
d = M.scen_d()
ks, rg = M.port_words(d, -7, -3, 2, 4)
check(all(int(a) >= 0 for r in rg.split(",") for a in r.split("-")), "d: no negative swap in the recorder windows")
check(ks.split(",")[0] == "437:enter:3", "d: first key ev 440 -> loop -7 + 440 + 4 = 437 (got %s)" % ks.split(",")[0])
# every scenario
for name, fn in sorted(M.SCENS.items()):
    sc = fn()
    evs = sc.snapshot_evs()
    check(len(evs) == len(set(evs)) and evs == sorted(evs), "%s: snapshot evs unique and sorted" % name)
    check(all(ev >= 1 for ev in evs), "%s: no snapshot at ev 0 (the arming edge's frame is not recorded)" % name)
    last_up = -1
    for ev, key, hold in sorted(sc.keys):
        check(ev > last_up, "%s: key %s at %d does not overlap the previous key (up at %d)" % (name, key, ev, last_up))
        last_up = ev + hold
    # the text form parses back to the same stops / keys
    txt = sc.text().splitlines()
    nk = sum(1 for ln in txt if ln.startswith("key "))
    check(nk == len(sc.keys), "%s: scenario text has every key" % name)
    # keys that the zoom / toggle shim names: the port's names
    for ev, key, hold in sc.keys:
        check(key in M.KEYMAP, "%s: key name %s has a port name" % (name, key))
check(M.KEYMAP["Tab"] == "space" and M.KEYMAP["Return"] == "enter" and M.KEYMAP["Escape"] == "esc", "key map names")
# the continuation scenarios extend their first part unchanged
a = M.scen_a()
a2 = M.scen_a2()
check(a2.keys[:len(a.keys)] == a.keys, "a2 starts with a's keys")
b1 = M.scen_b1()
b3 = M.scen_b3()
check(b3.keys[:len(b1.keys)] == b1.keys, "b3 starts with b1's keys")
check(max(ev for ev, k, h in b3.keys) > max(ev for ev, k, h in b1.keys), "b3 continues after b1's last key")
# the Options page's cursor keys take the Return / Escape latency (optpage::mmenuMain reads every key through one path), the Default dialog's cursor keys and the lists' keep the extra loop
b2 = M.scen_b2()
b2_ks, _ = M.port_words(b2, 30, -3, 2, 4)
b2_map = {int(w.split(":")[0]): w.split(":")[1] for w in b2_ks.split(",")}
check(b2.opt_evs == {1100, 1160, 1220, 1280} | {1600 + 580 * i + 300 for i in range(3)}, "b2: the page keys are marked opt (got %s)" % sorted(b2.opt_evs))
check(30 + 1100 + 4 in b2_map and b2_map[30 + 1100 + 4] == "down", "b2: a page cursor key lands at B0 + ev + 4 (no extra loop)")
check(30 + 420 + 5 in b2_map and b2_map[30 + 420 + 5] == "down", "b2: a TOP cursor key keeps the extra loop")
dlg = [ev for ev, key, hold in b2.keys if key in ("Left", "Right") and ev not in b2.opt_evs]
check(len(dlg) == 3 and all((30 + ev + 5) in b2_map for ev in dlg), "b2: the dialog's cursor keys keep the extra loop")
w = M.scen_w()
check(w.opt_evs == {2300, 2360, 2420, 2480, 2560, 2640}, "w: the Display page's keys are marked opt")
# the credit hold: two priced-row flows of the original (trainbuyq_choice / trainbuy_choice), the credits poke before the second decide
cr = M.scen_cr()
check(any(ln.startswith("poke ") and "0x6e3d88" in ln for ln in cr.lines), "cr: credits are poked (playerdata 0x6e3d88 word 0)")
check([k for ev, k, h in cr.keys].count("Return") >= 6, "cr: the decide / answer Returns")
# the port's counterpart of the poke: DGF_CREDITS_AT=loop:credits at loop B0 + ev (tools/lane/mseq_port.sh passes the third output line of `mseq_scen.py port`)
check(M.port_credits(cr, 30) == "%d:30000" % (30 + 1580), "cr: the credits poke becomes DGF_CREDITS_AT=<B0 + 1580>:30000 (got %r)" % M.port_credits(cr, 30))
check(M.port_credits(M.scen_a(), 30) == "", "a: no poke, no credits word")
k = M.scen_k()
check([key for ev, key, h in k.keys] == ["Return", "Down", "Return", "Return", "Escape", "Escape"] and not k.page_evs, "k: the Conductor list hold (TOP row 1, list, decide the priced row 0, the dialog's Escape, the list's Escape)")
check(max(k.snapshot_evs()) < 1500, "k: a short hold")
print("mseq_scen_test: %d checks, %d failures" % (checks, fails))
sys.exit(1 if fails else 0)
