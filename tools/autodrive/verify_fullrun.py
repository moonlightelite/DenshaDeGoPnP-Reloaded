import math
from math import sqrt
#!/usr/bin/env python3
"""verify_fullrun.py — drive a REAL binary run to the result screen on any
line, ignoring the tar autodrive policy's score-loss abort.

The unmodified prototype_autodrive.py terminates on the FIRST life drop
(its own `score-loss` terminal) — the game itself continues fine at life
80. This driver reuses the proven decide() policy / telemetry / xdotool
shim verbatim, but never aborts on life loss: it only terminates on the
real completion signal (scene_id == 15, the result screen) or genuine
failure (life <= 0 / game-over / hard stall).

Usage: verify_fullrun.py <line> <index> [max_seconds]
  line: yamanote | chuo | osaka | tokaido
Exit 0 = the game reached its result screen; 2 = failed; 124 = budget.
"""
import dataclasses
import os
import subprocess
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TAR = "$HOME/code/dgtyp3zzzz.tar"
LOG = "/tmp/dgf_fullrun.log"
STALL_FAIL_SECONDS = 120.0
STALL_NUDGE_SECONDS = 15.0
MIN_CONTROL_INTERVAL = 0.72

sys.path.insert(0, os.path.join(REPO, "tools", "autodrive"))
import prototype_autodrive as pa                       # noqa: E402
import prototype_autodrive_logic as pl                 # noqa: E402


# ── ATS-zone lookahead (tools/ats_zones_probe.cpp): the probe inventories
# each line's restrict zones (absolute rail meters, limit) in the game's own
# rail space. The harness boots the rail anchor from the first two limats
# switches (the run-local delta between them matches an adjacent probe pair),
# then pre-brakes every later zone to its limit BEFORE the boundary.
_ATS_ZONES = {}          # line -> sorted [(railMeters, limit)]
_ATS_Z = {'rail': None, 'idx': -1, 'prev_switch': None, 'prev_lim': 0}
_CUR_LINE = None

def _load_zones(line):
    if line in _ATS_ZONES:
        return _ATS_ZONES[line]
    try:
        probe = "/tmp/ats_probe"
        if not os.path.exists(probe):
            subprocess.run(["g++", "-std=c++17", "-O2", "-I", os.path.join(REPO, "src"),
                            "-o", probe, os.path.join(REPO, "tools", "ats_zones_probe.cpp")],
                           capture_output=True, check=True)
        dirs = {"yamanote": "yamanotea_d", "chuo": "chuoa_d",
                "osaka": "osakaa_d", "tokaido": "tokaido_d"}
        out = subprocess.run([probe, os.path.join(TAR, "Data", "cddata", "mapdata",
                                                  dirs.get(line, "chuoa_d"))],
                             capture_output=True, text=True).stdout
        zones = []
        for row in out.splitlines():
            parts = row.split()
            if len(parts) == 3 and parts[0].startswith("m="):
                zones.append((float(parts[0][2:]), int(parts[1][4:])))
        _ATS_ZONES[line] = zones
    except Exception:
        _ATS_ZONES[line] = []
    return _ATS_ZONES[line]



def decide_ignore_loss(state, snapshot):
    """One deviation from the tar policy: score-loss is not terminal."""
    st, dec = pl.decide(state, snapshot)
    if dec is not None and dec.mode == "score-loss":
        st = dataclasses.replace(st, terminal=None)
        return st, pl.Decision(3, 0, False, "salvage", "life drop — keep driving")
    return st, dec


def start_game() -> int:
    os.environ["PATH"] = (os.path.join(REPO, "tools", "autodrive") + ":" +
                          os.environ.get("PATH", ""))
    subprocess.run(["pkill", "-9", "-x", "dgf"], check=False, capture_output=True)
    time.sleep(1)
    make = subprocess.run(["make", "-C", os.path.join(REPO, "tools", "autodrive"),
                           "xdotool"], capture_output=True)
    if make.returncode != 0:
        raise RuntimeError("xdotool shim build failed")
    if subprocess.run(["pgrep", "-x", "Xvfb"], capture_output=True).returncode != 0:
        subprocess.Popen(["Xvfb", ":0", "-screen", "0", "1280x720x24"],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1.5)
    env = {**os.environ, "DISPLAY": ":0",
           "SDL_AUDIODRIVER": "dummy", "ALSOFT_DRIVERS": "null",
           "LP_NUM_THREADS": "0", "DGF_NO_RENDER": "1", "DGF_BG_DEBUG": "1"}
    logf = open(LOG, "w")
    subprocess.Popen(["stdbuf", "-oL", os.path.join(REPO, "build", "dgf"),
                      TAR + "/Data"], env=env, stdout=logf, stderr=subprocess.STDOUT)
    for _ in range(40):
        time.sleep(1)
        try:
            return pa.pid()
        except RuntimeError:
            continue
    raise RuntimeError("dgf did not start")


def simple_action(snapshot, last_action):
    """Time-budgeted simple driver: fast EB release, limit-following
    cruise, distance ladder at the platforms, brake-then-space ATS ack.
    Avoids the tar policy's failure modes on short city legs (slow start,
    early-arrival crawl) and the clean-room's own traps (no power within
    50 m — ReAccessNear; ack only with the brake applied)."""
    b, n, v, d = snapshot.brake, snapshot.notch, snapshot.speed, snapshot.distance_to_stop
    # 0b. Next-restriction lookahead: the ATS 45-zones and posted-limit
    # signs are MARKERS at the zone start — the train must be compliant
    # BEFORE the marker or every frame inside the zone re-arms/strikes.
    # The arena mirrors the closest next speed-limiting marker (dist +
    # posted km/h); brake on the braking-distance approach (~2.2 km/h/s
    # service brake + a 1-s reaction margin).
    nr_k = snapshot.next_restr_kmh
    nr_d = snapshot.next_restr_dist
    if nr_k > 20.0 and nr_d > 0.0 and v > nr_k + 1.0:
        # Decel with P5 still on is ~0.15 m/s^2, so power comes off
        # FIRST; the braking distance for the shed is small (B1-3 ~2.7
        # m/s^2: 62->45 in ~45 m), the real cost is the over-early brake
        # crawling the tail of the approach — 6.5 s/N keeps the train
        # 6.5 s/N shed + 20 m entry margin — the crossing lands at <=44
        # in a 45-zone, which keeps every frame inside under the
        # enforcement (46) so the ack window arms exactly once and the
        # driver's first brake+space sticks.
        need = (v - nr_k) * 7.5 + 40.0
        if nr_d < need:
            if n != 0:
                return "0"               # power off FIRST
            if b < 3:
                return "bracketright"    # then brake up to B3
            return "bracketleft" if v <= nr_k else None
    # back once a section runs over — when the schedule pressure is on
    # (remaining < 25 s) or already late, run closer to the posted limit.
    remaining_s = snapshot.scheduled_time - snapshot.current_time
    # 0a. ATS ceiling (limAts): the Osaka-->Noda ring runs under a
    # 25-km/h ATS restriction (atsTmp=1, 65/45/25 ladder) for the WHOLE
    # section -- cruising faster re-arms the ack window on every over-limit
    # frame and the second strike times out instantly (atsFrm never resets
    # within a signal session: observed atsH=2 with frm=300 immediately).
    # Hold the train just under the cap and there are no re-hits at all.
    limats = snapshot.lim_ats
    # 0a-pre. ATS-zone pre-brake (the D16 lookahead, tools/ats_zones_probe):
    # the probe's restrict-zone list + a bootstrapped rail anchor let the
    # driver brake a 65->25 crossing BEFORE the boundary — the harness's
    # next_restr mirrors scan track markers, not the ATS zones. Bootstrap:
    # the first two limats switches bracket an adjacent probe pair (the
    # run-local delta = the probe delta), which fixes the rail anchor.
    zz = _ATS_ZONES.get(_CUR_LINE) if _CUR_LINE else None
    if zz:
        rd = snapshot.run_distance
        if limats != _ATS_Z['prev_lim'] and limats > 0.0:
            if _ATS_Z['prev_switch'] is not None and _ATS_Z['rail'] is None:
                dloc = rd - _ATS_Z['prev_switch']
                best = None
                for _i in range(len(zz) - 1):
                    if zz[_i][1] == _ATS_Z['prev_lim'] and zz[_i + 1][1] == limats \
                            and abs((zz[_i + 1][0] - zz[_i][0]) - dloc) < 40.0:
                        best = (_i, abs((zz[_i + 1][0] - zz[_i][0]) - dloc))
                if best:
                    _ATS_Z['rail'] = zz[best[0]][0] - _ATS_Z['prev_switch']
                    _ATS_Z['idx'] = best[0] + 1
            _ATS_Z['prev_switch'], _ATS_Z['prev_lim'] = rd, limats
        if _ATS_Z['rail'] is not None:
            rnow = _ATS_Z['rail'] + rd
            while _ATS_Z['idx'] + 1 < len(zz) and zz[_ATS_Z['idx'] + 1][0] <= rnow:
                _ATS_Z['idx'] += 1
            if _ATS_Z['idx'] + 1 < len(zz):
                nxt = zz[_ATS_Z['idx'] + 1]
                ahead = nxt[0] - rnow
                nl = nxt[1]
                if 0.0 < ahead < (v - nl) * 7.5 + 40.0 and v > nl + 1.0 \
                        and (limats <= 0.0 or limats > nl):
                    if n != 0:
                        return "0"               # power off FIRST
                    if b < 2:
                        return "bracketright"    # then brake up to B2
    if limats > 10.0:
        # Never cross limAts+1 while the ATS is live: the ack window
        # re-arms on every over-limit frame and cannot stick until the
        # speed drops under the cap.  Cap far enough below to cover the
        # brake-response spring (P5 accel ~1 km/h/s at these speeds):
        # 41 km/h in a 45-zone, 62 km/h in a 65-zone.
        # The zone's real enforcement fires at limAts+1 (46 in a 45) —
        # riding 2 under is safe and the 0a-cap's old -10 margin cost
        # ~39 s per long zone (1.8 km at 33.5 vs 43 km/h), the whole
        # leg-5 schedule deficit.
        cap = limats - 4.0 if limats > 30.0 else limats - 0.5
        # The enforcement fires at limAts+1 (46 in a 45): the P5 saw
        # through the cap still brushed 46.0 at the zone exits and the
        # strike + ack window both penalized. Brake a belt earlier so
        # the v never crosses 45.9 in a 45.
        # The 25-zones need the cap even in the last metres (the
        # d>25 gate let a 26.8 km/h ride into the terminus 20 m out).
        if v >= cap - 1.0 and (d > 25.0 or limats <= 30.0):
            if b < 2:
                return "bracketright"    # brake first...
            if v >= cap + 1.0:
                return "0"               # ...then cut power
                                         # never shed a 38/45-zone cap
        if b > 0 and v < cap - 2.0 and d > 60.0:
            return "bracketleft"
    # 0. ATS ack window (the real contract — BLOCK_E step 4: ack = key
    # bit 0x100 + brake applied while atsHit==1).  Priority over everything:
    # brake first, then keep Space down until the window clears.  This is
    # the source of the old 3x AtsAckTimeout: the GC==3 heuristic never
    # fires on city lines, so the window was always missed (EB slam + 2s
    # of brake-shedding recovery per stop).
    if snapshot.ats_hit == 1:
        return "bracketright" if b == 0 else "space"
    # 1. Departure/EB release: shed brake fast (one detent per action).
    if b >= 8:
        return "bracketleft"
    # 2. ATS-ack (decision-driven, but enforce brake-then-space).
    # 3. Cruise: follow the limit; keep the decel ladder entering stops.
    # Effective posted limit: honor an approaching reduction (next_limit)
    # as well as the current sector's — the Chuo's station-zone 50 sits in
    # next_limit while track_limit is still 65.
    cands = [snapshot.track_limit, snapshot.next_limit]
    lim = min(c for c in cands if c > 20.0) if any(c > 20.0 for c in cands) else 35.0
    lim = max(lim, 35.0)
    # Zone-entry overshoot guard: when the ATS is dormant but the NEXT
    # sector drops below the current one, hold the upcoming limit now
    # (the Chuo 45-zones trip the judge the moment the train crosses at
    # cruise speed).
    if snapshot.lim_ats <= 0.0 and snapshot.next_limit > 20.0 and \
            snapshot.track_limit > snapshot.next_limit + 8.0 and \
            v > snapshot.next_limit:
        return "bracketright"
    # Late-push: with the schedule clock on (or over) the wire, lift the
    # comfort margin — the LateTime judge eats 10 life per game-second
    # while currentTime > scheduledTime + 15, so a section that slips
    # more than ~15 s needs the next legs run flat out to recover.
    late_by = remaining_s
    if late_by < 25.0:
        tgt = min(lim - 2.0, 62.0)
    else:
        tgt = min(lim - 2.0, 62.0)   # ride tight vs the schedule
    if d < 55.0 and n != 0:
        return "0"                       # neutral inside the ReAccessNear zone
    if d > 320.0:
        # Open-track cruise: hold notch 5, brake only when over the limit.
        if v > lim + 1.0 and b < 2:
            return "bracketright"
        if b > 0 and v < lim - 2.0:
            return "bracketleft"         # shed ALL brake in cruise
        if v > lim + 3.0:
            return "bracketright"
        # The lookahead caps the cruise target under an upcoming
        # restriction (the 45-zones: creep to 42, never re-power into
        # the marker the way tgt=59 did mid-approach).
        ttgt = min(tgt, nr_k - 3.0) if nr_k > 20.0 else tgt
        return "5" if v < ttgt + 0.5 and n != 5 else None
    # Approach ladder: braking profile matched to the clean-room's REAL
    # low-speed brake (B1-2 = ~1.9-2.7 m/s^2 at < 20 km/h — the live
    # traces: on-curve trains stopped 3.5-5 m short at the old a=0.7/1.35
    # profiles). v(d) = 8.4*sqrt(d - 5.0) with the B2 decel targets the
    # brake so the train coasts ~9-11 km/h into the last metres and the
    # final brake lands inside the 5-m latch (delivery ~3.6-4.5 m for
    # the decel swing 1.9-2.7). The brake stays capped at B2 (a 0->4
    # ramp inside ~0.5 s trips the GSensor judge) except the final stop.
    tv = max(min(8.4 * sqrt(max(d - 5.0, 0.0)), 48.0), 10.0)
    # Final stop: the low-speed B1 bites in ~0.3-0.5 m, so the brake
    # must start INSIDE the window — the d<4.5 gate stops ~3.7-4.5 m,
    # one detent only (0->3 ramps trip the GSensor judge).
    if d < 4.5:
        # Latch: do NOTHING until the train is nearly still (the shed at
        # v>0.5 rolled the chuo-1 terminus through at v~12; the hold-ramp
        # 2->3 at v>=4 trips the GSensor at every stop). The approach's
        # own brake inertia does the final stop.
        return "bracketleft" if v < 4.0 and b > 0 else None
    # Glide zone: shed any residual brake and coast into the window.
    if d < 6.0 and v < 8.0:
        return "bracketleft"
    # Curve tracking: brake 1 km/h above the target with the B2 cap;
    # shed the brake the moment the train drops 3+ under it (an
    # over-held low-speed brake squashes the train far short).
    if v > tv + 1.0:
        return "bracketright" if b < 2 else None
    if b > 0 and v <= tv - 3.0 and d > 7.0:
        return "bracketleft"
    # Propel up to the curve, never within 4 km/h of an upcoming
    # restriction (re-powering near a marker was the leg-2 overspeed
    # source) and never inside the ReAccessNear 50 m.
    if v < tv - 4.0 and b == 0 and n != 5 and d > 50.0 and \
            (nr_k <= 20.0 or v <= nr_k - 4.0):
        return "5"
    if d > 45.0 and v < tv - 4.0 and b > 0:
        return "bracketleft"
    if d < 50.0 and n != 0 and v > 3.0:
        return "0"                       # cut power inside the zone
    # Latch rescue: a too-short stop (5.0 < d < 9, v ~ 0) buys the last
    # half-metre with a notch-1 blip — one ReAccessNear (-20) beats the
    # LongStop drain (-10/s) and the arrival judge then fires.
    if 5.0 < d < 9.0 and v < 0.6 and n == 0:
        if b > 0:
            return "bracketleft"
        return "1"
    return None


def main() -> int:
    global _CUR_LINE
    line = sys.argv[1] if len(sys.argv) > 1 else "osaka"
    index = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    max_seconds = int(sys.argv[3]) if len(sys.argv) > 3 else 1200
    simple = "--simple" in sys.argv
    _CUR_LINE = line
    _load_zones(line)
    print(f"full-run: line={line} index={index} budget={max_seconds}s "
          f"driver={'simple' if simple else 'tar'}", flush=True)
    start_game()
    pa.select_map(line, index, 0)
    pa.press("backslash")                        # N + EB latch
    time.sleep(0.5)
    record = open("/tmp/dgf_fullrun.jsonl", "w")
    state = pl.DriveState()
    started_at = time.monotonic()
    ack_freeze_until = 0.0
    last_control = 0.0
    stall_since = None
    nudge_at = 0.0
    stall_sig = None
    try:
        while time.monotonic() - started_at < max_seconds:
            now = time.monotonic()
            snapshot = pa.read_snapshot(pa.pid())
            state, decision = decide_ignore_loss(state, snapshot)
            if simple:
                # Own time-budget policy; ATS-ack routed through the real
                # window (atsHit==1): assert the brake, then hold Space long
                # enough to cover several 60-Hz samples.
                if snapshot.ats_hit == 1:
                    if snapshot.brake == 0:
                        action = "backslash" if False else "bracketright"
                    else:
                        action = "KP_Enter"
                        ack_freeze_until = now + 0.9    # hold, no other control
                else:
                    action = simple_action(snapshot, None)
                urgent = True                    # fast control cadence
                if now < ack_freeze_until:
                    continue                     # keep Space held; skip the ladder
            else:
                action = pa.next_action(snapshot, decision)
                # Tar lane: only the stop discipline (never strand short of
                # the 5 m window — 1800-frame LongStop); the policy's own
                # limit tracking and ack sequence stay untouched.
                if decision.mode == "stop-final" and snapshot.brake > 3:
                    action = "bracketleft"
                elif snapshot.speed < 1.5 and snapshot.distance_to_stop < 3.0:
                    action = "bracketleft"
                urgent = decision.mode in ("atc-ack", "boarding", "transition",
                                           "section-ready", "door-depart-ready",
                                           "horn")
            sig = (snapshot.distance_to_stop, snapshot.speed,
                   snapshot.station_start, snapshot.game_condition)
            if not stall_sig or sig != stall_sig:
                stall_sig = sig
                stall_since = now
            elif stall_since and now - stall_since >= STALL_FAIL_SECONDS and \
                    now - nudge_at >= STALL_NUDGE_SECONDS:
                if subprocess.run(["pgrep", "-x", "dgf"],
                                  capture_output=True).returncode != 0:
                    raise RuntimeError("game process died")
                print(f"[stall] {now - stall_since:.0f}s unchanged at "
                      f"gc=0x{snapshot.game_condition:x} sta={snapshot.station_start} "
                      f"d={snapshot.distance_to_stop:.0f} v={snapshot.speed:.0f}",
                      flush=True)
                pa.press("backslash")
                nudge_at = now
            if not simple:
                urgent = decision.mode in ("atc-ack", "boarding", "transition",
                                           "section-ready", "door-depart-ready",
                                           "horn")
            if action and (urgent or now - last_control >= MIN_CONTROL_INTERVAL):
                pa.press(action)
                last_control = now
                if not simple:
                    state = pl.action_applied(state, decision, action)
            if state.terminal:
                record.write("TERM\n")
                record.close()
                print(f"terminal: {state.terminal} "
                      f"(gc=0x{snapshot.game_condition:x} life={snapshot.life} "
                      f"scene={snapshot.scene_id})", flush=True)
                return 0 if state.terminal == "complete" else 2
            if snapshot.scene_id == 15:
                print("RESULT SCENE REACHED (scene_id 15)", flush=True)
                record.close()
                return 0
            record.write(
                f"{time.monotonic() - started_at:6.1f} gm={snapshot.game_condition} "
                f"sta={snapshot.station_start} d={snapshot.distance_to_stop:6.1f} "
                f"v={snapshot.speed:5.1f} b={snapshot.brake} n={snapshot.notch} "
                f"life={snapshot.life} lim={snapshot.track_limit:.0f} "
                f"cur={snapshot.current_time} sched={snapshot.scheduled_time} "
                f"ats={snapshot.ats_hit}/{snapshot.ats_tmp}/{snapshot.ats_chk}/{snapshot.ats_frm} alt={snapshot.lim_ats:.0f} "
                f"nx={snapshot.next_restr_kmh:.0f}@{snapshot.next_restr_dist:.0f} "
                f"pen={snapshot.penalties} mode={decision.mode}\n")

            record.flush()
            time.sleep(0.12)
    finally:
        record.close()
        subprocess.run(["pkill", "-9", "-x", "dgf"], check=False)
    return 124


if __name__ == "__main__":
    sys.exit(main())
