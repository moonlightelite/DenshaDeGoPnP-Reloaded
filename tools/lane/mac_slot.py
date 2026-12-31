#!/usr/bin/env python3
"""mac_slot.py NAME COUNT CMD... - run CMD while holding one of COUNT flock slots called NAME.

The Mac has no flock(1) (and slot.sh needs it), so the Mac lane uses this tiny Python equivalent, run by the conda env's
python. Slot files live in $DGF_LAB/locks. The slot index is exported to CMD as LANE_SLOT. Exit status is CMD's.
"""
import fcntl
import os
import subprocess
import sys
import time

name, count = sys.argv[1], int(sys.argv[2])
cmd = sys.argv[3:]
lab = os.environ["DGF_LAB"]
d = os.path.join(lab, "locks")
os.makedirs(d, exist_ok=True)
told = False
while True:
    for i in range(count):
        f = open(os.path.join(d, "%s.%d" % (name, i)), "w")
        try:
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            f.close()
            continue
        env = dict(os.environ, LANE_SLOT=str(i))
        sys.exit(subprocess.call(cmd, env=env))
    if not told:
        print("[slot] waiting for a free '%s' slot (of %d)..." % (name, count), file=sys.stderr, flush=True)
        told = True
    time.sleep(5)
