"""Pure decision model for the throwaway full-map autodrive prototype.

Question: does the known controller, score, timetable, ATC/ATS, and station-state
telemetry suffice for a controller-only agent to complete normal maps cleanly?
"""
from dataclasses import dataclass, replace
import math


STOP_TARGET_M = 0.4
ARRIVAL_MIN_M = -0.5
ARRIVAL_MAX_M = 1.2
BONUS_TYPE_COUNT = 42
# The final low-speed roll consumes roughly 10-15 seconds beyond the idealised
# curve time. Diagram #02 lost 20 points at +15 seconds despite a 0.4 m stop.
# Chuo diagram 01 sub-routes 1/2 and diagram 03 all reproduce a tight-schedule
# miss on short (~1150-1550m) sections, always with curve_k already at this
# cap. Raising it (tried 1.30, then 1.00 in sequence on the same section)
# traded the lateness for an overshoot, then for a real speed-limit overspeed
# -- confirming the cap is genuinely binding on these routes, but a single
# constant can't resolve all three failure modes together; it needs proper
# time-budget modelling of the whole approach curve, not just a higher
# ceiling. Reverted to the validated 0.80: it costs schedule points on a few
# short Chuo sections, but never causes an overspeed or overshoot penalty
# anywhere, including on Yamanote/Osaka/Tokaido's many clean routes. Chuo
# diagram 01 sub-routes 1/2 and diagram 03 sub-route 0 remain deferred.
SCHEDULE_ARRIVAL_BUFFER_S = -40
MAX_STATION_CURVE_K = 0.80
ANNOUNCED_ONLY_STATION_CURVE_K = 0.95
OPEN_TRACK_TARGET_KMH = 100.0
# "Greedy" late-braking: v(d)=sqrt(k*d) [SI] is a constant-deceleration curve (k=0.80
# is a=0.40 m/s^2). The dynamic per-tick trigger below (see greedy_critical_distance)
# is the validated part of this design: live-tested on Chuo 01/1, it correctly held
# cruise at 90+ km/h until ~450 m out instead of the old fixed 600 m point, and
# GSensePower stayed at 39 (well clear of the 75 backoff line) throughout, confirming
# jerk was never the limiting factor for *when* to brake.
#
# GREEDY_STATION_CURVE_K=1.30 was also tried in that same live test (engaging via this
# new late trigger, not the old fixed-600m one) and still overshot by 23.2 m: the
# escalating brake levels the controller can select (capped at B5 in the final-10m
# branch, B6 in the general one) aren't strong enough to actually converge onto a
# curve this steep -- the train ran chronically ~8 km/h above curve for the whole
# approach, arriving at the final 10 m still doing 27 km/h with only 7.6 m left
# (needing ~3.7 m/s^2, far beyond what those brake levels deliver). This reproduces
# the exact overshoot the module header already documented for k=1.30 under the OLD
# architecture -- confirming the bottleneck is this train's achievable braking force
# via the current brake-level mapping, not the trigger timing. Reverted to 0.80 at
# that point (brake ceiling still B5/B6).
#
# Since then, station_target()'s brake ceiling was raised to B7 (still short of B8/9
# EB) after a *different* failure mode surfaced on the same short (~1150-1300 m)
# open-track sections: several runs at k=0.80 hit delta+15 with a genuinely clean,
# not-yet-overshot approach (e.g. +1.3 m, gsensor 42) -- a pure time-budget problem,
# not a braking-strength one. B7 alone doesn't fix that (it was never invoked in that
# failure), but it does remove the specific reason k=1.30 broke down. 1.00 was then
# live-tested and cleared 16 consecutive open-track sections on Chuo 01/1 (two full
# 8-section runs, worst delta +11, well clear of +15, gsensor never above 65) --
# genuinely validated, but only in the open-track context.
#
# Then reproduced a real overshoot on Chuo 02/0, a section governed by an *active*
# track limit (55 km/h), not open track: same train (formation 6, DC motor, ~460 kg),
# held brake=5 continuously through the final approach exactly as designed, but still
# carried 7.9 km/h across the marker and rolled 3.4 m past it (outside the -0.5 to
# +1.2 m window) -- delta was -5 (5 s early), so this was never a schedule problem,
# k=1.00 simply demands a lower speed-at-distance than the existing B5 tier can
# deliver under a real restriction. Reverted to 0.80, then added a live
# active_limit_seen circuit breaker (choose_station_curve_k, decide()) mirroring the
# G-sensor one: once any active track/ATC limit is observed during an approach, force
# the safe curve for the rest of it, regardless of when the greedy k was chosen.
# Raised back to 1.00 with that protection in place -- open-track sections keep the
# validated speedup, active-limit ones fall back automatically. Confirmed live on
# Chuo 02/0: no overshoot (dist -1.6m, within the game's real acceptance window),
# but the section still failed on lateness at delta+10 -- the SAME failure as the
# original pre-fix run, since the safe curve this context now correctly forces is
# exactly what was too slow in the first place. That original active-limit overshoot
# predated the B7 brake-ceiling fix (station_target was still capped at B5), so a
# live experiment (EXPERIMENT_TRUST_B7_UNDER_ACTIVE_LIMIT=True, bypassing
# active_limit_seen's downgrade) retested whether B7 alone now holds k=1.00 under an
# active limit. It does not: reproduced the identical -3.4 m overshoot again, byte
# for byte the same as the pre-B7 failure. Confirms active-limit approaches
# genuinely need the conservative curve regardless of brake strength -- this isn't a
# brake-ceiling gap, k=1.00's demanded speed-at-distance is fundamentally not
# achievable in this context. Set back to False; active_limit_seen's unconditional
# downgrade is the correct, permanent behavior, not a stopgap pending a stronger
# brake fix.
EXPERIMENT_TRUST_B7_UNDER_ACTIVE_LIMIT = False
GREEDY_STATION_CURVE_K = 1.00
GSENSOR_BACKOFF_THRESHOLD = 85.0
STATION_APPROACH_SAFETY_BUFFER_M = 40.0
UNDERSPEED_SAFETY_BUFFER_M = 15.0
# Every observed final result screen uses scene 15 (ordinary station transitions
# stay on scene 13). This is a reliable stand-alone signal and must not require
# `state.started`/`route_scene_id`, which are unset when the driving loop is
# resumed mid-route (e.g. after a script restart) and the very next sample is
# already the result screen -- that combination previously looped forever in
# "transition-wait" despite a real, clean completion already on screen.
RESULT_SCENE_ID = 15
GAME_OVER = frozenset((0x102, 0x205, 0x209, 0x20D))


@dataclass(frozen=True)
class Snapshot:
    game_condition: int
    station_start: int
    scene_id: int
    speed: float
    brake: int
    notch: int
    distance_to_stop: float
    run_distance: float
    track_limit: float
    atc_limit: float
    next_limit: float
    current_time: int
    scheduled_time: int
    life: int
    total_bonus: int
    bonus_types: tuple[int, ...]
    penalties: tuple[int, ...]
    horn_state: int
    horn_event_pointer: int
    train_weight: float
    train_formation: int
    train_axles: int
    train_motor_ac: bool
    in_tunnel: int
    gsensor: float
    weather: int
    accele_up: int
    curve_resist: float
    ats_tmp: int
    ats_hit: int
    ats_chk: int
    ats_frm: int
    lim_ats: float
    next_restr_dist: float
    next_restr_kmh: float


@dataclass(frozen=True)
class DriveState:
    initial_enter_sent: bool = False
    transition_enter_sent: bool = False
    awaiting_departure: bool = False
    boarding_confirm_sent: bool = False
    departure_confirm_sent: bool = False
    atc_ack_sent: bool = False
    station_curve_k: float | None = None
    gsensor_tripped: bool = False
    active_limit_seen: bool = False
    plateau_speed: float | None = None
    plateau_since_time: int | None = None
    last_speed_limit: float | None = None
    started: bool = False
    route_scene_id: int | None = None
    last_life: int | None = None
    last_total_bonus: int | None = None
    last_bonus_types: tuple[int, ...] | None = None
    last_penalties: tuple[int, ...] | None = None
    last_horn_event: tuple[int, int] | None = None
    last_bonus_event: str | None = None
    terminal: str | None = None


@dataclass(frozen=True)
class Decision:
    brake: int | None
    notch: int | None
    press_enter: bool
    mode: str
    reason: str
    press_space: bool = False
    horn_event: tuple[int, int] | None = None


def active_limit(snapshot: Snapshot) -> float:
    limits = [limit for limit in (snapshot.track_limit, snapshot.atc_limit) if limit > 0]
    return min(limits) if limits else 0.0


# The game's own lateness judgment (judgeLateTime, BLOCK_B_GAMELOOP.md/BLOCK_F_SCORE.md)
# is purely reactive: TimeCtl calls it once per simulated second with
# (currentTime - scheduledTime) and it penalizes once accumulated lateness crosses an
# onset threshold (15s on the observed profile). required_pace_kmh() expresses that
# exact same time budget proactively, as a "check speed" for the remaining distance --
# the average speed needed from right now to reach the next schedule point exactly on
# time. Comparing actual speed against it lets the cruise controller notice it's
# underspeed and close the gap before lateness has a chance to accrue, instead of only
# reacting after the fact via the schedule-delta-based curve_k selection already used
# for the station approach.
UNDERSPEED_MARGIN_KMH = 5.0


def required_pace_kmh(snapshot: Snapshot) -> float:
    """Minimum average speed over the remaining distance to reach the schedule on time."""
    time_remaining = snapshot.scheduled_time - snapshot.current_time
    if time_remaining <= 0:
        return float("inf")
    return 3.6 * max(snapshot.distance_to_stop, 0.0) / time_remaining


def is_underspeed(snapshot: Snapshot) -> bool:
    return snapshot.speed < required_pace_kmh(snapshot) - UNDERSPEED_MARGIN_KMH


def cruise_target(snapshot: Snapshot) -> float:
    """Choose a target below present and announced limits without wasting timetable."""
    current = active_limit(snapshot)
    if current <= 0:
        # Chuo can begin a scored section while both current limit fields are
        # transiently zero but the first positive limit is already announced.
        # Treating this as a literal stop command left the train motionless and
        # triggered penalty category 3.  The announced limit is the only usable
        # authority in this narrow startup state, with the normal safety margin.
        return max(10.0, snapshot.next_limit - 5.0) if snapshot.next_limit > 0 else 0.0
    # A lower announced limit may arrive with too little braking distance. Reserve a
    # five-km/h buffer for it; otherwise use the current limit more efficiently. This
    # buffer stays fixed regardless of schedule pressure -- it exists to avoid an
    # actual overspeed violation against an unknown activation point, not to optimize
    # average speed, so being underspeed doesn't make it safe to shrink.
    if 0 < snapshot.next_limit < current:
        return max(10.0, snapshot.next_limit - 5.0)
    # Chuo's short sections reproducibly ran late even at a clean, penalty-free
    # pace: cruising 2.5 km/h under an *already-active* (not merely announced)
    # limit gives up real average speed for no safety benefit -- unlike the
    # announced-limit case above, there is no unknown activation lead-distance
    # to guard against here, the limit is already in effect. Tightened to 1.0.
    # Tightened further to 0.3 specifically when underspeed against the check-speed
    # pace: giving up less margin below an already-active limit is the direct lever
    # for closing a real pace deficit before judgeLateTime's onset threshold hits.
    margin = 0.3 if is_underspeed(snapshot) else 1.0
    return max(10.0, current - margin)


def cruise_notch(speed: float, target: float, distance: float, accele_up: bool = False) -> int:
    """Power controller; it never powers inside the 50 m score-penalty boundary."""
    # A slightly negative stop distance is still the same station approach until
    # the game changes condition.  Treat it as inside the no-power window too.
    if target <= 0 or distance <= 50:
        return 0
    error = target - speed
    # Reproduced live, 100% repeatable on Chuo diagram 01: with the 85 km/h
    # open-track target, speed plateaued at 73.4-73.5 km/h (error ~11.6,
    # just under the old 12 threshold) and never climbed further -- notch 3
    # was only enough to *sustain* that speed against this train/section's
    # resistance, not to keep accelerating toward the target, so the route
    # ran consistently ~15s late and lost points every attempt. Widened so
    # max power is held longer when still meaningfully below a high target.
    #
    # ttTrainGo doubles motor force outright when AcceleUp is set (fVar17 +=
    # fVar17), so the same notch produces roughly double the acceleration --
    # one tier lower reaches the same target without a higher overspeed risk.
    # Not yet live-validated (AcceleUp has only ever been observed as 0 so
    # far); this is an RE-grounded default, not an empirically tuned one.
    if error > 8:
        return 3 if accele_up else 5
    if error > 4:
        return 2 if accele_up else 3
    # Any positive error (speed still below target, however slightly) gets a
    # gentle maintain notch instead of a full coast. The previous `error > 1`
    # threshold coasted (notch 0) as soon as speed came within 1 km/h of
    # target; against real train/section resistance that let speed keep
    # decaying below target for the whole cruise rather than holding it,
    # compounding into the same average-speed shortfall that caused Chuo's
    # short sections to run late. Coast (0) only once genuinely at or above
    # target (error <= 0), where added power would risk an overspeed instead.
    if error > 0:
        return 1
    return 0


PLATEAU_STALL_SECONDS = 4
PLATEAU_PROGRESS_KMH = 1.5


def apply_plateau_override(state: DriveState, snapshot: Snapshot, notch: int,
                           error: float) -> tuple[DriveState, int]:
    """Force max power if speed has stalled below target for several real seconds
    under a notch tier that isn't actually closing the gap.

    Reproduced live on Chuo 02/2: speed plateaued at 51.9-54.1 km/h under notch=3
    for 22 real seconds because the gap to target (error ~7.7) never crossed
    cruise_notch()'s fixed error>8 threshold for notch=5 -- the same class of
    plateau documented in cruise_notch() for a different train/section (error
    ~11.6 there), just landing under a different fixed threshold this time. A
    fixed numeric cutoff is inherently fragile across trains/sections (already
    widened once for that earlier case); this instead detects the actual
    physical symptom directly -- speed not increasing despite room to -- so it's
    robust regardless of where any specific train's plateau point falls.
    """
    speed = snapshot.speed
    if notch >= 5 or error <= 0:
        return replace(state, plateau_speed=speed, plateau_since_time=snapshot.current_time), notch
    if state.plateau_speed is None or speed >= state.plateau_speed + PLATEAU_PROGRESS_KMH:
        return replace(state, plateau_speed=speed, plateau_since_time=snapshot.current_time), notch
    stalled_for = snapshot.current_time - (state.plateau_since_time or snapshot.current_time)
    if stalled_for >= PLATEAU_STALL_SECONDS:
        return state, 5
    return state, notch


def limit_brake(speed: float, target: float) -> int:
    """Brake decisively enough to be below a newly announced lower limit.

    The game changes an announced restriction to active over a short, undisclosed
    distance.  A B1 response lost 10 points to ATC at 79 km/h for a 75 km/h
    restriction, so this intentionally targets five km/h below the new value.

    Reproduced live on Chuo 02/0: the announced-to-active transition can happen with
    essentially zero lead time (one 0.72s control tick) rather than the gradual
    approach this was originally tuned against. B3 (error 6.7 against the 5 km/h
    buffer target) shed only 0.3 km/h in that single tick and the restriction went
    active with the train still 1.4 km/h over, drawing an overspeed penalty --
    correct mode, insufficient strength. Escalated one tier across the board: since
    the actual remaining distance to activation is unknown, react to *any* positive
    error immediately rather than easing in gradually.
    """
    error = speed - target
    if error > 14:
        return 6
    if error > 9:
        return 5
    if error > 5:
        return 4
    if error > 2:
        return 3
    if error > 0:
        return 2
    return 1


def greedy_critical_distance(speed_kmh: float, curve_k: float) -> float:
    """Invert station_speed_target's own curve (v = sqrt(k*d) in SI units) to find the
    distance at which the current speed exactly meets a curve this steep. Used to
    trigger the station approach as late as physically justified instead of at a fixed
    distance, so cruise keeps full speed/power right up to the point braking is
    actually needed."""
    speed_ms = max(speed_kmh, 0.0) / 3.6
    return (speed_ms * speed_ms) / max(curve_k, 1e-6) + STOP_TARGET_M


def choose_station_curve_k(snapshot: Snapshot, gsensor_tripped: bool = False,
                           active_limit_seen: bool = False) -> float:
    """Choose one stop-curve rate at the beginning of a station approach.

    Recomputing a schedule curve every sample would make it get steeper as time
    passes, holding a high speed until too near the station.  Latching the rate
    once the greedy approach begins gives one smooth, physically brakeable curve
    all the way to zero.
    """
    distance = max(snapshot.distance_to_stop, 0.0)
    allowance = snapshot.scheduled_time - snapshot.current_time + SCHEDULE_ARRIVAL_BUFFER_S
    # Chuo sections expose an announced limit while both active-limit fields are
    # zero at the point the approach is latched.  Its first observed run
    # reached the marker at +15 s and still moving.  Permit a slightly faster
    # envelope for this identifiable physics/profile state; final braking below
    # is correspondingly stronger.
    greedy_cap = MAX_STATION_CURVE_K if gsensor_tripped else GREEDY_STATION_CURVE_K
    # See the module header for EXPERIMENT_TRUST_B7_UNDER_ACTIVE_LIMIT's rationale:
    # gates whether active_limit_seen still forces the safe curve, or whether B7 is
    # now trusted to hold k=1.00 under an active limit on its own. active_limit_seen
    # itself is a one-way trip flag (like gsensor_tripped) rather than a check only
    # at the latch moment, since it isn't yet confirmed whether the limit was already
    # active before latching or appeared mid-approach in the original failure. Takes
    # priority over the announced-only case below: once a real active limit has been
    # seen, that narrow "both current fields transiently zero" scenario no longer
    # applies.
    if active_limit_seen and not EXPERIMENT_TRUST_B7_UNDER_ACTIVE_LIMIT:
        curve_cap = MAX_STATION_CURVE_K
    elif active_limit(snapshot) <= 0 < snapshot.next_limit:
        curve_cap = ANNOUNCED_ONLY_STATION_CURVE_K
    else:
        curve_cap = greedy_cap
    if distance <= 0 or allowance <= 1:
        return curve_cap
    # Timetable pressure must never make the stopping envelope steeper than the
    # train can physically follow.  The former max() selected k=3+ on a late
    # approach and still allowed 59 km/h at 130 m; even emergency braking then
    # overshot by 32 m.  Diagram #02 showed that 0.82 still crossed the hard
    # +15-second penalty threshold 19 m before the marker.  1.20 remains well
    # below that unsafe value while targeting enough time margin for final roll.
    return min(curve_cap, 4.0 * distance / (allowance * allowance))


def station_speed_target(snapshot: Snapshot, distance: float, curve_k: float) -> float:
    """Apply a latched schedule-feasible square-root stopping envelope."""
    curve = 3.6 * math.sqrt(curve_k * max(distance - STOP_TARGET_M, 0.0))
    limit_target = cruise_target(snapshot)
    # cruise_target() returns 0.0 both when a real restriction requires a
    # stop AND when there is simply no limit data at all (current and next
    # both zero -- genuinely open track). Capping the curve to that 0 in
    # the second case forced a full stop far from the real marker.
    # Reproduced live on Chuo diagram 01 sub-route 1: the train stopped
    # completely at 248m from the station (limits all zero at that exact
    # position) and never resumed, since the recovery branch below also
    # compares against this same erroneously-zeroed curve. Only clamp to
    # the limit when a real restriction is actually known.
    if limit_target <= 0 and active_limit(snapshot) <= 0 and snapshot.next_limit <= 0:
        return curve
    return min(limit_target, curve)


def station_target(snapshot: Snapshot, curve_k: float, gsensor_tripped: bool = False) -> Decision:
    """Follow the validated 0.15 m square-root stop curve without powered creeping."""
    distance = snapshot.distance_to_stop
    speed = max(0.0, snapshot.speed)
    curve = station_speed_target(snapshot, distance, curve_k)
    # Live safety net for the greedy curve: once GSensePower has crossed the backoff
    # threshold this approach, cap brake escalation regardless of what the curve
    # error calls for -- curve_k itself already fell back to the safe value at the
    # trip moment (see decide()), but that only affects *new* latches, not a curve
    # already in progress, so this clamp is the part that reacts immediately.
    # Reproduced live on Chuo 01/1's short open-track sections: B5 (the old ceiling
    # here) was insufficient to recover from a large curve error inside the final
    # 10 m, and B6 was the old general-branch ceiling for the same reason. Both
    # raised to B7 -- one step short of B8/9 (EB), which stays reserved for genuine
    # emergencies elsewhere in the code (ATS-forced stops, inspection) rather than
    # routine schedule recovery. The G-sensor trip above is the actual safety net
    # for this, not a fixed ceiling chosen in advance.
    brake_ceiling = 4 if gsensor_tripped else 7

    # The route accepts near-zero stops. B8 is safe only after movement has ended.
    if ARRIVAL_MIN_M <= distance <= ARRIVAL_MAX_M and speed < 0.5:
        return Decision(8, 0, False, "arrival-hold", "near-zero stop confirmed")

    # The final 10 m must be brake-only: power increases here receive category 10.
    if distance <= 10.0:
        if speed > curve + 15:
            brake = 7
        elif speed > curve + 10:
            brake = 6
        elif speed > curve + 5:
            brake = 5
        elif speed > curve + 2:
            brake = 4
        elif speed > curve + 0.5:
            brake = 3
        else:
            # B2 held below the curve stopped a normal run 5.4 m short.  B1 is
            # already genuine deceleration and lets a train which is on the
            # envelope roll to the marker without powered creeping.
            brake = 1
        return Decision(min(brake, brake_ceiling), 0, False, "stop-final",
                        "brake-only final approach")

    error = speed - curve
    # Recover timetable only while safely outside the 50 m no-power boundary.
    if distance > 50 and error < -2:
        return Decision(0, cruise_notch(speed, curve, distance, bool(snapshot.accele_up)), False,
                        "station-recover", "schedule-feasible station envelope")
    if error > 30:
        brake = 7
    elif error > 22:
        brake = 6
    elif error > 14:
        brake = 5
    elif error > 8:
        brake = 4
    elif error > 4:
        brake = 3
    elif error > 1:
        brake = 2
    elif error > -1:
        brake = 1
    else:
        # B1 is genuine deceleration. Coast while below the curve, then reassess.
        brake = 0
    return Decision(min(brake, brake_ceiling), 0, False, "station-brake",
                    "near-zero square-root stop curve")


def score_changed(state: DriveState, snapshot: Snapshot) -> bool:
    if state.last_life is not None and snapshot.life < state.last_life:
        return True
    if state.last_penalties is not None:
        return any(now < before for before, now in zip(state.last_penalties, snapshot.penalties))
    return False


def bonus_event(state: DriveState, snapshot: Snapshot) -> str | None:
    """Report observed awards without guessing that a horn prompt is present."""
    if state.last_total_bonus is None or snapshot.total_bonus <= state.last_total_bonus:
        return None
    changed = []
    if state.last_bonus_types is not None:
        changed = [str(i) for i, (before, now) in enumerate(
            zip(state.last_bonus_types, snapshot.bonus_types)) if now > before]
    subject = ",".join(changed) if changed else "unknown"
    return f"+{snapshot.total_bonus - state.last_total_bonus} (type {subject})"


def remember(state: DriveState, snapshot: Snapshot, **changes: object) -> DriveState:
    return replace(state, last_life=snapshot.life, last_total_bonus=snapshot.total_bonus,
                   last_bonus_types=snapshot.bonus_types,
                   last_penalties=snapshot.penalties, **changes)


def action_applied(state: DriveState, decision: Decision, action: str | None) -> DriveState:
    """Persist only an acknowledgement which the controller actually emitted."""
    if action == "KP_Enter" and decision.mode == "initial-inspection":
        return replace(state, initial_enter_sent=True)
    if action == "KP_Enter" and decision.mode == "boarding":
        return replace(state, boarding_confirm_sent=True)
    if action == "KP_Enter" and decision.mode == "door-depart-ready":
        return replace(state, departure_confirm_sent=True)
    if action == "KP_Enter" and decision.mode == "transition":
        return replace(state, transition_enter_sent=True)
    if action == "space" and decision.mode == "atc-ack":
        return replace(state, atc_ack_sent=True)
    if action == "x" and decision.mode == "horn" and decision.horn_event is not None:
        return replace(state, last_horn_event=decision.horn_event)
    return state


def decide(state: DriveState, snapshot: Snapshot) -> tuple[DriveState, Decision]:
    """Return controller targets without performing I/O or mutating game memory."""
    # Lecture driving (StationStart 7) records instructional deductions without
    # reducing life; manual lesson prompts also consume schedule time.  Keep
    # strict score-loss termination for normal scored routes only.
    #
    # Also require state.started: before the route has ever been observed
    # running, life/penalties reflect whatever transient or leftover data is
    # in game memory, not real in-route deductions. Diagram 02's baseline life
    # is 90 (not a penalty) but the field briefly still reads the *previous*
    # route's ending life (100) for a few samples right after select_map
    # returns and before the new route's data has actually loaded -- without
    # this guard, that 100 got latched as the tracked baseline and the
    # legitimate 100->90 baseline switch was misread as an instant loss,
    # aborting the route before it ever started. See ROUTE_PLAYTEST.md's
    # note that diagram 02's life 90 is a baseline, not a deduction.
    if snapshot.station_start != 7 and state.started and score_changed(state, snapshot):
        stopped = remember(state, snapshot, terminal="score-loss")
        return stopped, Decision(3, 0, False, "score-loss", "life or penalty accumulator decreased")
    # Title/menu state uses zeroed score fields.  Treat zero life as a failure only
    # after the controller has entered a recognised driving scene; explicit game-over
    # conditions remain terminal at every stage.
    if (state.started and snapshot.life <= 0) or snapshot.game_condition in GAME_OVER:
        stopped = remember(state, snapshot, terminal="failed")
        return stopped, Decision(3, 0, False, "failed", "mission failed")

    observed_bonus = bonus_event(state, snapshot)
    state = remember(state, snapshot,
                     last_bonus_event=observed_bonus or state.last_bonus_event)

    # Scene 15 is exclusively the final result screen (confirmed across every
    # observed completion so far); ordinary station transitions stay on
    # scene 13. Check this independently of game_condition: it had been
    # nested inside the `game_condition == 0x100` branch below, but Osaka
    # diagram 01 sub-route 0's result screen reported game_condition=0x4
    # instead -- confirmed live: life 100, all penalties zero, bonus 3020,
    # scene_id=15, sitting there indefinitely in "wait" mode because the
    # 0x100 gate was never satisfied, with the game already showing its
    # result and having returned to the menu system underneath.
    if snapshot.scene_id == RESULT_SCENE_ID:
        return replace(state, terminal="complete"), Decision(None, None, False,
                                                               "complete", "result scene reached")
    # 0x100 can be an instantaneous station/result transition as well as the final
    # return screen.  A final result is distinguished by its scene ID changing away
    # from the one used throughout the route (13 -> 15 on Yamanote diagram 01).
    if snapshot.game_condition == 0x100:
        if state.started and state.route_scene_id is not None and \
                snapshot.scene_id != state.route_scene_id:
            return replace(state, terminal="complete"), Decision(None, None, False,
                                                                   "complete", "result scene reached")
        return state, Decision(None, None, False, "transition-wait", "waiting for station/result transition")

    # Type-2 controller inspection is neutral plus emergency brake (B9).  It is
    # accepted directly by the game; no artificial game-memory state is used.
    if not state.initial_enter_sent and snapshot.station_start == 0:
        if snapshot.brake < 9:
            return state, Decision(9, 0, False, "initial-inspection", "set N + EB")
        return state, Decision(9, 0, True, "initial-inspection", "confirm completed N + EB inspection")

    if snapshot.game_condition in (0x104, 0x106):
        return replace(state, atc_ack_sent=False, departure_confirm_sent=False,
                       station_curve_k=None, gsensor_tripped=False, active_limit_seen=False,
                       plateau_speed=None, plateau_since_time=None), Decision(
            None, 0, not state.boarding_confirm_sent, "boarding", "acknowledge boarding/door-close prompt")

    if snapshot.game_condition == 0x500:
        if state.transition_enter_sent:
            return state, Decision(None, None, False, "transition", "waiting for next section")
        return state, Decision(None, None, True, "transition", "load next section")

    # After a section has run, Chuo can sit at GC=0/StationStart=0 during its
    # route-card/controller-ready transition while the timetable clock advances.
    # A normal Confirm advances this native state.  Leaving it untouched cost
    # about 22 simulated seconds and guaranteed the next +15 s time-check loss.
    if state.started and snapshot.game_condition == 0 and snapshot.station_start == 0:
        return state, Decision(None, 0, True, "section-ready",
                               "advance between-section ready/inspection state")

    # The initial departure has a distinct ready state: after the boarding
    # acknowledgement the game reports GC=0/StationStart=7 with B1 selected.
    # Release that interlock with low power immediately; waiting here consumed
    # 58 schedule seconds on Yamanote 01.  The next sample enters GC=1 and the
    # normal controller can raise power safely.
    if snapshot.game_condition == 0 and snapshot.station_start == 7:
        return replace(state, transition_enter_sent=False, awaiting_departure=False,
                       atc_ack_sent=False, boarding_confirm_sent=False,
                       station_curve_k=None, gsensor_tripped=False, active_limit_seen=False,
                       plateau_speed=None, plateau_since_time=None), Decision(
                           0, 1, False, "initial-departure",
                           "door-closed initial departure: release B1 with P1")

    # Door closed but no running permission between sections: precharge P5
    # safely behind B1.
    if snapshot.game_condition == 0 and snapshot.station_start == 3:
        ready = (snapshot.brake == 1 and snapshot.notch == 5 and
                 not state.departure_confirm_sent)
        return replace(state, transition_enter_sent=False, awaiting_departure=True,
                       atc_ack_sent=False, boarding_confirm_sent=False, station_curve_k=None, gsensor_tripped=False, active_limit_seen=False,
                       plateau_speed=None, plateau_since_time=None), Decision(1, 5, ready,
                                                                            "door-interlock" if not ready else "door-depart-ready",
                                                                            "hold B1 with P5 precharged" if not ready
                                                                            else "confirm departure with B1/P5 prepared")

    # GC=3 is an ATC/ATS time-stop: neutral, apply service brake, then Space (0x100).
    if snapshot.game_condition == 3:
        return state, Decision(1, 0, False, "atc-ack", "N + brake + Space acknowledgement", press_space=not state.atc_ack_sent)

    if snapshot.game_condition == 9:
        return replace(state, atc_ack_sent=False), Decision(None, 0, False, "atc-emergency", "allow emergency brake to reduce speed")

    # StationStart 7 is the lecture route's live-driving phase.  Its physics,
    # limits, schedule, and stop distance use the same controller model as a
    # normal StationStart 4 section.
    running = snapshot.game_condition == 1 and snapshot.station_start in (4, 7)
    if not running:
        return replace(state, atc_ack_sent=False), Decision(None, 0, False, "wait", "waiting for recognised driving state")

    state = replace(state, started=True, route_scene_id=snapshot.scene_id,
                    transition_enter_sent=False, atc_ack_sent=False, boarding_confirm_sent=False)
    # Live G-sensor circuit breaker for the greedy late-braking curve below: once
    # GSensePower crosses this line during a station approach, fall back to the safe
    # curve and clamp brake escalation for the rest of *this* approach (reset at the
    # next section boundary above). This is the actual safety mechanism for
    # GREEDY_STATION_CURVE_K, not the chosen k value itself.
    if snapshot.gsensor >= GSENSOR_BACKOFF_THRESHOLD and not state.gsensor_tripped:
        state = replace(state, gsensor_tripped=True)
    # Live active-limit circuit breaker for the greedy curve: see choose_station_curve_k.
    if active_limit(snapshot) > 0 and not state.active_limit_seen:
        state = replace(state, active_limit_seen=True)
    if state.awaiting_departure:
        return replace(state, awaiting_departure=False), Decision(0, 5, False, "departure", "release brake into precharged power")

    # `controlHorn` has already identified a currently valid horn event.  Press
    # only once per (event pointer, event kind): state 1 is an announced/visible
    # prompt (including rail workers), while state 2 is a hidden prompt.  This
    # is intentionally event-driven; blind or held horn input is penalised.
    horn_event = (snapshot.horn_event_pointer, snapshot.horn_state)
    if (snapshot.horn_state in (1, 2) and snapshot.horn_event_pointer and
            state.last_horn_event != horn_event):
        kind = "visible" if snapshot.horn_state == 1 else "hidden"
        return state, Decision(None, None, False, "horn", f"one-shot {kind} horn bonus",
                               horn_event=horn_event)

    current = active_limit(snapshot)
    target = cruise_target(snapshot)
    observed_authority = current if current > 0 else snapshot.next_limit
    if observed_authority > 0:
        state = replace(state, last_speed_limit=observed_authority)
    elif target <= 0:
        # Chuo explicitly clears all limit fields after a restricted segment.
        # This is open track, not a continuation of the preceding restriction:
        # holding 60 km/h missed the following time check. A newly announced
        # positive restriction below takes priority as soon as it appears.
        #
        # Also applies when no limit has ever been observed yet in this
        # state (last_speed_limit is still None) -- confirmed live on Osaka
        # diagram 01: the route starts with all three limit fields genuinely
        # zero from the very first "running" sample, so cruise_target()
        # returns 0 and the train never received power at all, standing
        # still from run=0m until the idle-standing penalty (category 3)
        # fired. The previous guard only treated this as open track once a
        # real limit had first been seen and then cleared; requiring that
        # history is not meaningful -- current==0 and next_limit==0 mean
        # exactly the same "no restriction known" thing whether or not a
        # limit happened to be observed earlier.
        target = OPEN_TRACK_TARGET_KMH
    # A lower announced limit has no exposed distance marker.  Its short lead time
    # takes priority even during a station approach: be safely below it before the
    # restriction becomes active rather than reacting to an ATC emergency.
    #
    # Chuo can report both current-limit fields as transiently zero while
    # next_limit already carries the real, imminent restriction (the same
    # quirk cruise_target() already special-cases). Gating this check on
    # `current` alone left it silently inactive whenever that happened,
    # since `0 < next_limit < current(0)` is never true -- confirmed live,
    # twice reproduced identically: speed 71.5-71.6 km/h against limits
    # (0,0,60) one sample before an overspeed penalty fired the instant the
    # 60 km/h limit became the *active* one (60,0,0). No braking was ever
    # commanded in between despite the restriction being fully announced.
    if 0 < snapshot.next_limit < (current if current > 0 else float("inf")) and \
            snapshot.speed > snapshot.next_limit - 5.0:
        return state, Decision(limit_brake(snapshot.speed, snapshot.next_limit - 5.0), 0,
                               False, "limit-brake", "announced lower speed limit")
    # Tightened in step with cruise_target()'s current-limit margin (2.5->1.0):
    # this is a currently-active, already-known limit, not a newly-announced
    # one with an unknown activation lead-distance, so the same larger safety
    # margin used for announced limits above isn't needed here.
    #
    # Chuo diagram 01 sub-route 1's station-4 approach measured the whole
    # cruise-to-stop budget directly: schedule delta was -50 s at 1024 m out,
    # the real in-game late penalty fires at +15 s, so the true time budget
    # for that final stretch was exactly 65 s -- and the run consumed exactly
    # 65 s, missing by a hair at the marker itself (dist 0.9 m, already
    # inside the safe MAX_STATION_CURVE_K=0.80 stop curve the whole time).
    # This is a cruise-phase timing gap, not a stop-curve steepness one --
    # raising the stop curve's cap has already been tried three times
    # (1.30, then 1.00) and each time traded this lateness for an overshoot
    # or an overspeed instead (see module header). This margin is untouched
    # by that history: shaving another 0.5 km/h here banks a couple of
    # seconds during cruise, before the mandatory stop curve ever engages,
    # without changing how the stop curve itself behaves.
    # This reactive trigger must stay in step with cruise_target()'s own margin
    # (0.3/1.0 km/h depending on is_underspeed()) -- otherwise tightening only
    # cruise_target()'s aim has no real effect, since this check would brake the
    # train back down to the wider margin the moment it gets close anyway.
    reactive_margin = 0.8 if is_underspeed(snapshot) else 1.0
    if current > 0 and snapshot.speed > current - reactive_margin:
        return state, Decision(limit_brake(snapshot.speed, current - reactive_margin - 0.5), 0,
                               False, "limit-brake", "current speed-limit safety margin")

    # Greedy: stay at full cruise speed/power for as long as physically possible.
    # Rather than a fixed distance, evaluate the schedule-based candidate curve (the
    # same choose_station_curve_k() formula used for the actual latch, now ceilinged
    # by GREEDY_STATION_CURVE_K instead of the safe MAX_STATION_CURVE_K) every tick
    # while still cruising, and only enter station control once current speed
    # naturally reaches it -- using the SAME candidate for both the trigger check and
    # the latched value keeps them consistent; an earlier draft computed the trigger
    # from an assumed greedy k while the actual latch could pick something gentler
    # from the schedule formula, risking triggering too late for whichever curve
    # actually got applied. A hard safety backstop (critical distance under the
    # always-safe MAX_STATION_CURVE_K) guarantees entry no later than the
    # previously-validated approach would have, even if the candidate curve stays
    # implausibly high for some reason. Remain in stop control across the zero
    # crossing once entered; otherwise a tiny numerical overshoot would fall through
    # to cruise and command P5 inside the 50 m zone.
    candidate_k = choose_station_curve_k(snapshot, state.gsensor_tripped, state.active_limit_seen)
    natural_curve = station_speed_target(snapshot, snapshot.distance_to_stop, candidate_k)
    # Reproduced live on Chuo 01/1's short (~1150 m) open-track section: the fixed
    # 40 m buffer handed off from full power to a gentle "maintain" notch about
    # 24-40 m before the true physical crossing point (buffer put entry at 676 m,
    # natural crossing was ~636 m) -- a real but small loss (~1-2 s), nowhere near
    # enough alone to close the ~15 s deficit that section still ran (the dominant
    # cost is the deceleration curve's own inherent time, not this buffer). Shrunk
    # when underspeed since the buffer is pure safety margin, not a physics limit --
    # still uses the same validated MAX_STATION_CURVE_K backstop, just less padding
    # around it.
    safety_buffer = UNDERSPEED_SAFETY_BUFFER_M if is_underspeed(snapshot) else STATION_APPROACH_SAFETY_BUFFER_M
    safety_critical_distance = (greedy_critical_distance(snapshot.speed, MAX_STATION_CURVE_K) +
                                safety_buffer)
    should_enter = (snapshot.speed >= natural_curve or
                    snapshot.distance_to_stop <= safety_critical_distance)
    if state.station_curve_k is not None or should_enter:
        if state.station_curve_k is None:
            state = replace(state, station_curve_k=candidate_k)
        return state, station_target(snapshot, state.station_curve_k, state.gsensor_tripped)

    cruise_notch_value = cruise_notch(snapshot.speed, target, snapshot.distance_to_stop,
                                      bool(snapshot.accele_up))
    state, cruise_notch_value = apply_plateau_override(state, snapshot, cruise_notch_value,
                                                        target - snapshot.speed)
    return state, Decision(0, cruise_notch_value, False, "cruise",
                           "current/announced limit cruise")
