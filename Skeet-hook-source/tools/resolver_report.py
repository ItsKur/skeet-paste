#!/usr/bin/env python3
"""Summarise skeet-resolver-shots.log (and optionally the main trace) into tables.

    python tools/resolver_report.py                       # ./skeet-resolver-shots.log*
    python tools/resolver_report.py "<game dir>"           # directory holding the logs
    python tools/resolver_report.py shots.log --last 3     # only the newest 3 sessions
    python tools/resolver_report.py <dir> --trace          # also read skeet-resolver.log* (forecast fits)
    python tools/resolver_report.py <dir> --command 123    # captured decision and subsequent shot events
    python tools/resolver_report.py <dir> --weapon-audit   # command stops and retained feedback

Standard library only. Rates exclude unconfirmed outcomes, deaths, and weapon
changes. Small buckets are marked with '*' (n < 15).
"""
import argparse
import collections
from dataclasses import dataclass
import glob
import itertools
import math
import os
import re
import statistics as st
import sys

KV = re.compile(r"(\w+)=([^\s]+)")
LINE = re.compile(r"\[resolver-v2\] (\w+) ")
SHOT_EVENTS = {"FIRE", "HIT", "HIT_INFERRED", "MISS", "UNCONFIRMED", "RETIRE"}
LEARNING_EVENTS = {"RESOLVER_LEARN", "RESOLVER_UNLEARN", "RESOLVER_NO_LEARN"}
DECISION_EVENTS = {"RAGE_NOFIRE", "RAGE_SCAN_REJECT", "SELECTION_REJECT", "FIRING_RESULT",
                   "FINAL_HC_RAW", "ATTACK_REQUEST", "COMMAND_COMMIT", "SHOT_LATENCY",
                   "LOCAL_DAMAGE_TAKEN", "RAGE_SHOT_POINT"}
AUDIT_SHOT_EVENTS = SHOT_EVENTS | {"COMMAND_REMAP", "WEAPON_FIRE", "RETIRE_CAUSE", "CLASSIFY",
                                  "RAY", "AIRBORNE_ROLLBACK_CANCEL"}
AUDIT_EVENTS = (AUDIT_SHOT_EVENTS | DECISION_EVENTS |
                {"HEALTH", "SESSION", "FINAL_HC_REJECT", "PUBLICATION_REJECT"}) - {"LOCAL_DAMAGE_TAKEN"}
UNKNOWN = "unknown"
# Ordinals from TargetFiringStatus in rage/targeting_pipeline.hpp.
HOLD_STATUS = {"0": "empty batch", "1": "batch rejected", "2": "target retained",
               "3": "readiness stopped", "4": "stopped after aiming", "5": "attack button only"}
NOISE_REASONS = ("death", "weapon_state_changed")
TICK_MS = 15.625
MIN_N = 15


def find_files(target, stem):
    if os.path.isdir(target):
        target = os.path.join(target, stem)
    return sorted(set(glob.glob(target) + glob.glob(target + ".*")))


def segment_order(path):
    suffix = os.path.splitext(path)[1][1:]
    rotation = int(suffix) if suffix.isascii() and suffix.isdecimal() else 0
    return os.stat(path).st_mtime_ns, -rotation, os.fspath(path)


def parse(files, stages, deduplicate=True, sessions=None):
    """Yield dicts for the requested stages, de-duplicated across segments."""
    if sessions is not None:
        files = sorted(files, key=segment_order)
    seen = set()
    for path in files:
        with open(path, errors="ignore") as handle:
            for line in handle:
                m = LINE.match(line)
                if not m or m.group(1) not in stages:
                    continue
                row = dict(KV.findall(line))
                if not all(row.get(k, "").isdigit() for k in ("session", "seq")):
                    continue
                row["_stage"] = m.group(1)
                if sessions is not None:
                    # Session IDs mix the clock with the process ID. Track capture order before deduplication.
                    sessions[row["session"]] = None
                    sessions.move_to_end(row["session"])
                key = (row.get("session"), row.get("seq"), m.group(1))
                if deduplicate:
                    if key in seen:
                        continue
                    seen.add(key)
                yield row


def pct(hit, total):
    return f"{100.0 * hit / total:5.1f}%" if total else "   n/a"


def table(title, rows, header):
    print(f"\n== {title}")
    if not rows:
        print("   (no data)")
        return
    widths = [max(len(str(r[i])) for r in rows + [header]) for i in range(len(header))]
    fmt = "  ".join("{:<%d}" % w if i == 0 else "{:>%d}" % w for i, w in enumerate(widths))
    print("   " + fmt.format(*header))
    for r in rows:
        print("   " + fmt.format(*r))


def rate_table(title, shots, key, order=None, min_rows=1):
    buckets = collections.defaultdict(lambda: [0, 0])
    for s in shots:
        buckets[key(s)][0 if s["_stage"] != "MISS" else 1] += 1
    keys = order(buckets) if order else sorted(buckets, key=str)
    rows = []
    for k in keys:
        hit, miss = buckets[k]
        n = hit + miss
        rows.append([str(k) + ("*" if n < MIN_N else ""), n, hit, miss, pct(hit, n)])
    if len(rows) >= min_rows:
        table(title, rows, ["", "shots", "hit", "miss", "rate"])


def speed(shot):
    try:
        v = [float(x) for x in shot["vel"].split(",")]
        return math.hypot(v[0], v[1])
    except (KeyError, ValueError, IndexError):
        return 0.0


def flag(shot, name):
    try:
        return int(shot[name], 16)
    except (KeyError, ValueError):
        return 0


def percentile(values, q):
    values = sorted(values)
    return values[min(len(values) - 1, int(len(values) * q))] if values else 0


def shot_outcomes(rows):
    shots = collections.defaultdict(list)
    for row in rows:
        if row["_stage"] not in SHOT_EVENTS or not all(row.get(k) for k in ("session", "orig_cmd", "id")):
            continue
        if row["_stage"] == "MISS" and row.get("reason") == "unconfirmed":
            row = dict(row, _stage="UNCONFIRMED")
        shots[row["session"], row.get("epoch"), row["orig_cmd"], row["id"]].append(row)
    results = []
    for events in shots.values():
        terminal = {r["_stage"]: r for r in events if r["_stage"] in ("HIT", "MISS")}
        if len(terminal) == 1:
            results.append(next(iter(terminal.values())))
            continue
        stages = {r["_stage"]: r for r in events}
        if len(terminal) > 1:
            reason = "conflicting_outcomes"
        elif "UNCONFIRMED" in stages:
            reason = stages["UNCONFIRMED"].get("reason", "unconfirmed")
        elif "HIT_INFERRED" in stages:
            reason = "health_change_without_hurt"
        else:
            reason = stages.get("RETIRE", {}).get("cause", "missing_outcome")
        evidence = stages.get("UNCONFIRMED", {}) if not terminal else {}
        results.append(dict(stages.get("FIRE", events[0]), _stage="UNCONFIRMED", reason=reason,
                            unconfirmed_source=evidence.get("source", "-")))
    return results


def hold_spans(observations, command):
    """Describe contiguous runs touching a command, including the run before a recorded fire."""
    if command not in observations:
        return
    start = command
    while observations.get(start - 1):
        start -= 1
    stop = command
    while observations.get(stop):
        stop += 1
    first = start
    for reasons, commands in itertools.groupby(range(start, stop), key=observations.__getitem__):
        count = sum(1 for _ in commands)
        following = first + count
        if following < stop:
            ending = "reason or status changed"
        elif stop in observations:
            ending = f"fired on {stop}"
        else:
            ending = "end of contiguous evidence"
        yield [first, following - 1, count, ", ".join(sorted(reasons)), ending]
        first = following


def report_command(files, command, last):
    evidence = []
    sessions = collections.OrderedDict() if last else None
    by_target = collections.defaultdict(dict)
    stages = SHOT_EVENTS | DECISION_EVENTS | LEARNING_EVENTS | {"CLASSIFY", "RAY", "COMMAND_REMAP"}
    for row in parse(files, stages | {"HEALTH", "SESSION"}, sessions=sessions):
        if row["_stage"] not in stages:
            continue
        original = row.get("orig_cmd", row.get("cmd", row.get("ctx_cmd", "")))
        if original == command:
            evidence.append(row)
        if row["_stage"] not in ("RAGE_NOFIRE", "FIRE") or not original.isdigit():
            continue
        target = row.get("ent") if row["_stage"] == "RAGE_NOFIRE" else row.get("target")
        if not target or target == "0":
            continue
        observations = by_target[(row["session"], row.get("epoch", "-"), target)]
        cmd = int(original)
        # A published shot takes precedence over individual rejected evaluations
        # for that same target and command, regardless of file rotation order.
        if row["_stage"] == "FIRE":
            observations[cmd] = None
        elif cmd not in observations or observations[cmd] is not None:
            status = row.get("status", "?")
            reason = row.get("reason") or HOLD_STATUS.get(status, f"status {status}")
            observations.setdefault(cmd, set()).add(reason)
    if last:
        keep = set(list(sessions)[-last:])
        evidence = [r for r in evidence if r["session"] in keep]
    evidence.sort(key=lambda r: (int(r["session"]), int(r["seq"])))
    columns = ("session", "epoch", "seq", "event", "shot", "event cmd", "target", "evidence")
    visible = ("reason", "cause", "status", "dmg", "min_dmg", "chance", "min_chance",
               "req_tick", "record_tick", "recv_tick", "shot_tick", "extrap", "extrap_ticks",
               "raw_hits", "raw_votes", "required", "verified", "branch", "damage_override",
               "weapon_id")
    display = []
    for r in evidence:
        fields = visible
        if r["_stage"] == "HIT":
            fields += ("damage", "hitgroup")
        if r["_stage"] == "LOCAL_DAMAGE_TAKEN":
            fields += ("attacker", "victim", "damage", "hitgroup", "weapon")
        if r["_stage"] == "RAGE_SHOT_POINT":
            fields += ("hitbox", "hitgroup", "safe", "prefer_body", "unshifted")
        if r["_stage"] == "RAGE_SCAN_REJECT":
            fields += ("rec_sim", "rec_recv", "eye", "target", "live_origin", "max_dmg",
                       "traces", "zero_damage", "failed_point", "failed_end", "failed_group",
                       "failed_flags", "failed_surface")
        if r["_stage"] == "CLASSIFY":
            fields += ("reason_id",)
        if r["_stage"] in LEARNING_EVENTS:
            fields += ("resolver_mode", "attempt", "extrapolated", "source")
        detail = " ".join(f"{k}={r[k]}" for k in fields if k in r and r[k] != "none")
        event_cmd = r.get("cmd", r.get("ctx_cmd", "-"))
        display.append([r["session"], r.get("epoch", "-"), r["seq"], r["_stage"], r.get("id", "-"),
                        "-" if event_cmd == "0" else event_cmd,
                        r.get("ent", r.get("target", r.get("attacker", "-"))), detail])
    table(f"captured events for original command {command}", display, columns)
    hold_rows = []
    for (session, epoch, target), observations in sorted(by_target.items()):
        if last and session not in keep:
            continue
        for span in hold_spans(observations, int(command)):
            hold_rows.append([session, epoch, target, *span])
    if hold_rows:
        table("consecutive no-fire observations",
              hold_rows, ["session", "epoch", "target", "first cmd", "last cmd", "commands", "reason or status", "end"])
    return evidence


def report_shots(files, last):
    rows = list(parse(files, SHOT_EVENTS | LEARNING_EVENTS | {"SHOT_LATENCY", "CLASSIFY"}))
    if not rows:
        print("no shot events found")
        return
    sessions = []
    for r in rows:  # first-seen order == chronological, files are read old -> new
        if r["session"] not in sessions:
            sessions.append(r["session"])
    if last:
        keep = set(sessions[-last:])
        rows = [r for r in rows if r["session"] in keep]
        sessions = sessions[-last:]
    all_shots = shot_outcomes(rows)
    aim = [s for s in all_shots if s["_stage"] != "UNCONFIRMED" and s.get("reason") not in NOISE_REASONS]
    latency = [r for r in rows if r["_stage"] == "SHOT_LATENCY"]

    hits = sum(s["_stage"] != "MISS" for s in aim)
    print(f"sessions: {len(sessions)}   shots: {len(all_shots)}   "
          f"aim-relevant: {len(aim)}   hit rate: {pct(hits, len(aim)).strip()}")
    unknown = collections.Counter((s["reason"], s["unconfirmed_source"])
                                  for s in all_shots if s["_stage"] == "UNCONFIRMED")
    if unknown:
        table("unconfirmed outcomes", [[*key, n] for key, n in unknown.most_common()],
              ["reason", "evidence", "shots"])

    # -- why shots were missed ------------------------------------------------
    causes = collections.Counter(s.get("reason", "?") for s in all_shots if s["_stage"] == "MISS")
    branches = collections.Counter(r["branch"] for r in rows if r["_stage"] == "CLASSIFY" and "branch" in r)
    total_miss = sum(causes.values())
    table("miss causes", [[k, v, pct(v, total_miss)] for k, v in causes.most_common()],
          ["reason", "n", "of misses"])
    table("resolver ray classification (unknown_or_resolver means this branch decided it)",
          [[k, v] for k, v in branches.most_common()], ["branch", "n"])

    # -- per session ----------------------------------------------------------
    per = collections.defaultdict(lambda: [0, 0])
    for s in aim:
        per[s["session"]][0 if s["_stage"] != "MISS" else 1] += 1
    table("per session (oldest first)",
          [[i + 1, sum(per[x]), per[x][0], per[x][1], pct(per[x][0], sum(per[x]))]
           for i, x in enumerate(sessions) if x in per],
          ["#", "shots", "hit", "miss", "rate"])

    # -- resolver -------------------------------------------------------------
    mode = lambda s: s.get("resolver", "?/?").split("/")[0]
    rate_table("resolver mode (0 = resolver not engaged)", aim, mode)
    attempt_mod = lambda s: mode(s) + "/" + str(int(s.get("resolver", "0/0").split("/")[1]) % 3)
    rate_table("resolver mode / attempt%3 (hypothesis side)", [s for s in aim if mode(s) in ("1", "2")], attempt_mod)

    by_target = collections.defaultdict(list)
    for s in aim:
        by_target[(s["session"], s.get("target"))].append(s)
    trans = collections.Counter()
    streaks = collections.Counter()
    for seq in by_target.values():
        seq.sort(key=lambda s: float(s.get("shot_time", 0)))
        run = 0
        for a, b in zip(seq, seq[1:]):
            if float(b.get("shot_time", 0)) - float(a.get("shot_time", 0)) <= 6.0:
                trans[(a["_stage"] != "MISS", b["_stage"] != "MISS")] += 1
        for s in seq:
            if s["_stage"] == "MISS":
                run += 1
            else:
                if run:
                    streaks[run] += 1
                run = 0
        if run:
            streaks[run] += 1
    rows_t = []
    for label, prev in (("after a hit", True), ("after a miss", False)):
        n = trans[(prev, True)] + trans[(prev, False)]
        rows_t.append([label, n, trans[(prev, True)], pct(trans[(prev, True)], n)])
    table("next-shot hit rate on the same target (convergence)", rows_t, ["", "pairs", "hit", "rate"])
    table("miss streaks before the next hit",
          [[k, v] for k, v in sorted(streaks.items())], ["misses in a row", "streaks"])
    learn = collections.Counter((r["_stage"], r.get("source", r.get("resolver_mode", r.get("mode", "-"))))
                                for r in rows if r["_stage"] in LEARNING_EVENTS)
    if learn:
        table("resolver learning events", [[*key, count] for key, count in learn.most_common()],
              ["event", "source or mode", "n"])

    # -- conditions -----------------------------------------------------------
    rate_table("target speed (u/s)", aim, lambda s: min(int(speed(s) // 50), 5) * 50)
    rate_table("record age (ticks between shot and targeted record)", aim,
               lambda s: min((int(s.get("shot_tick", 0)) - int(s.get("record_tick", 0))) // 5 * 5, 30))
    rate_table("targeted record was extrapolated (record flag 0x20)", aim,
               lambda s: "forecast" if flag(s, "record_flags") & 0x20 else "recorded")
    rate_table("minimum hit chance reached at fire (0.1 buckets)", aim,
               lambda s: round(float(s.get("chance", 0)), 1))

    # -- fire latency ---------------------------------------------------------
    if latency:
        def num(r, k):
            try:
                return int(r[k])
            except (KeyError, ValueError):
                return 0
        by_weapon = collections.defaultdict(list)
        for r in latency:
            by_weapon[r.get("weapon", "?")].append(r)
        rows_l = []
        for w, rs in sorted(by_weapon.items(), key=lambda x: -len(x[1])):
            seen = [num(r, "first_seen") for r in rs]
            rows_l.append([w, len(rs), f"{st.median(seen) * TICK_MS:.0f}", f"{st.mean(seen) * TICK_MS:.0f}",
                           f"{percentile(seen, .9) * TICK_MS:.0f}",
                           f"{st.mean(num(r, 'hitchance') for r in rs):.1f}",
                           f"{st.mean(num(r, 'forecast') for r in rs):.1f}",
                           f"{st.mean(num(r, 'low_damage') for r in rs):.1f}"])
        table("time from target first seen to shot (ms) and what blocked it (mean ticks)",
              rows_l, ["weapon", "shots", "median", "mean", "p90", "hitchance", "forecast", "low_dmg"])
        blocked = {k: sum(num(r, k) for r in latency) for k in ("hitchance", "forecast", "low_damage", "gate")}
        waited = sum(num(r, "first_seen") for r in latency) or 1
        print("   share of waiting ticks: " + ", ".join(f"{k} {100 * v / waited:.0f}%" for k, v in blocked.items()))
        slow = sum(1 for r in latency if num(r, "first_seen") * TICK_MS >= 250)
        print(f"   shots that waited 250 ms or more: {slow} of {len(latency)}")


def report_trace(files, last):
    stages = {"HORIZON", "FIT_OUTPUT", "SELECTION_REJECT", "SESSION"}
    rows = list(parse(files, stages))
    if last:
        sessions = []
        for r in rows:
            if r.get("session") not in sessions:
                sessions.append(r.get("session"))
        keep = set(sessions[-last:])
        rows = [r for r in rows if r.get("session") in keep]
    horizons = [r for r in rows if r["_stage"] == "HORIZON"]
    fits = [r for r in rows if r["_stage"] == "FIT_OUTPUT" and "observed_pairs" in r]
    rejects = collections.Counter(r.get("cause", "?") for r in rows if r["_stage"] == "SELECTION_REJECT")
    print("\n" + "=" * 70 + "\nforecast / extrapolation (main trace)")
    if not horizons:
        print("   no HORIZON events in the retained trace")
        return
    state = collections.Counter(("accepted" if r["accepted"] == "1" else "valid, horizon too long"
                                 if r["valid"] == "1" else "fit invalid") for r in horizons)
    table("forecast outcomes", [[k, v, pct(v, len(horizons))] for k, v in state.most_common()],
          ["outcome", "n", "share"])
    table("selection rejects", [[k, v] for k, v in rejects.most_common()], ["cause", "n"])
    invalid = [r for r in fits if r["valid"] == "0" and r["observed_pairs"] not in ("0", "?")]
    if invalid:
        def why(r):
            p, v = float(r["pos_error"]), float(r["vel_error"])
            if p == 0 and v == 0:
                return "no evaluation (holdout or history)"
            return "position error" if p > 4 else "velocity error" if v > 40 else "other"
        table("why evaluated fits were invalid (caps: pos 4, vel 40)",
              [[k, v] for k, v in collections.Counter(why(r) for r in invalid).most_common()], ["cause", "n"])


def audit_number(row, field):
    value = row.get(field, "")
    return int(value) if value.isascii() and value.isdecimal() else 0


def audit_command(row):
    for field in ("orig_cmd", "cmd", "ctx_cmd"):
        if number := audit_number(row, field):
            return number
    return 0


def audit_feedback(rows):
    stages = {row["_stage"] for row in rows}
    hits = "HIT" in stages
    misses = {row.get("reason", UNKNOWN) for row in rows if row["_stage"] == "MISS" and
              row.get("reason") not in (None, "unconfirmed", *NOISE_REASONS) and
              (audit_number(row, "impacts") or row.get("source") == "observed_impact")}
    matched = (hits or "WEAPON_FIRE" in stages or
               any(audit_number(row, "impacts") or row.get("source") in {"impact_missing", "observed_impact"}
                   for row in rows if row["_stage"] in {"MISS", "UNCONFIRMED", "RAY"}))
    if hits and not misses:
        return matched, "hit"
    if not hits and len(misses) == 1:
        return matched, "miss (" + next(iter(misses)) + ")"
    return matched, UNKNOWN


def audit_stop(rows, publications):
    stages = {row["_stage"] for row in rows}
    if publications:
        if any(matched for matched, _ in publications):
            return "published with game feedback"
        if "AIRBORNE_ROLLBACK_CANCEL" in stages or any(
                row["_stage"] == "RETIRE" and row.get("cause") == "airborne_rollback" for row in rows):
            return "published then cancelled"
        return "published without matched game feedback"
    if stages & {"COMMAND_COMMIT", "PUBLICATION_REJECT", "RAGE_SHOT_POINT"}:
        return "commit without retained publication"
    nofire = [row for row in rows if row["_stage"] in {"RAGE_NOFIRE", "FIRING_RESULT"}]
    status = nofire[-1].get("status") if nofire else None
    if status in ("2", "3", "4", "5"):
        reason = nofire[-1].get("reason")
        if reason in {"record_timing", "stale_forecast"}:
            return "record timing"
        if reason in {"send_timing", "on_shot_timing", "delay_shot"}:
            return "firing timing"
        if reason == "weapon_timing":
            return "weapon readiness"
        return {"2": "target retained", "3": "weapon readiness",
                "4": "after aiming", "5": "attack button only"}[status]
    if status == "1" or "SELECTION_REJECT" in stages:
        if any(r["_stage"] == "FINAL_HC_REJECT" and r.get("path") == "votes" for r in rows):
            return "final hitchance"
        if any(r["_stage"] == "FINAL_HC_RAW" and audit_number(r, "failure_budget") and
               audit_number(r, "raw_votes") - audit_number(r, "raw_hits") >= audit_number(r, "failure_budget")
               and r.get("raw_hits", "").isascii() and r["raw_hits"].isdecimal()
               for r in rows):
            return "final hitchance"
        return "final selection"
    if status == "0" or "RAGE_SCAN_REJECT" in stages:
        scans = [r for r in rows if r["_stage"] == "RAGE_SCAN_REJECT"]
        if any(audit_number(r, "below_min") for r in scans):
            return "damage below minimum"
        if any(audit_number(r, "traces") == audit_number(r, "zero_damage") > 0 for r in scans):
            return "zero-damage traces"
        if scans and all(r.get("reason") in {"no_usable_record", "record_validation",
                                            "forecast_rejected"} for r in scans):
            return "unusable records"
        return "scan cause unknown"
    return UNKNOWN


@dataclass
class AuditCommand:
    build: str
    session: str
    epoch: str
    command: int
    weapon: str
    stop: str
    outcome: str
    traces: int
    final_points: int
    rows: list


def weapon_audit(files, last=0):
    sessions = collections.OrderedDict() if last else None
    rows = list(parse(files, AUDIT_EVENTS, deduplicate=False, sessions=sessions))
    if last:
        keep = set(list(sessions)[-last:])
        rows = [row for row in rows if row["session"] in keep]
    builds = collections.defaultdict(set)
    labels = collections.defaultdict(set)
    for row in rows:
        if row.get("build"):
            (labels if row["_stage"] == "SESSION" else builds)[row["session"]].add(row["build"])
    groups = collections.defaultdict(dict)
    for row in rows:
        session = row["session"]
        candidates = builds[session] or labels[session]
        build = row.get("build") if row["_stage"] != "SESSION" else None
        if not build:
            build = next(iter(candidates)) if len(candidates) == 1 else UNKNOWN
        groups[build, session].setdefault((int(row["seq"]), row.get("epoch", UNKNOWN), row["_stage"]), row)

    commands = []
    coverage = {}
    for (build, session), unique in sorted(groups.items(), key=lambda item: (int(item[0][1]), item[0][0])):
        counter = coverage[build, session] = collections.Counter()
        epochs = collections.defaultdict(list)
        for (_, epoch, stage), row in sorted(unique.items()):
            if stage not in {"HEALTH", "SESSION"}:
                epochs[epoch].append(row)
        for epoch, events in epochs.items():
            by_command = collections.defaultdict(list)
            by_shot = collections.defaultdict(list)
            aliases = collections.defaultdict(set)
            # The effective command can also be a different command's original
            # number. Only linked shot events follow the alias.
            for row in events:
                stage = row["_stage"]
                if stage not in {"FIRE", "COMMAND_REMAP"} or not row.get("id"):
                    continue
                original = audit_number(row, "orig_cmd")
                old = audit_number(row, "old_cmd")
                if stage == "FIRE" and not original:
                    original = audit_command(row)
                for number in (original, old, audit_number(row, "cmd")):
                    if number and original:
                        aliases[row["id"], number].add(original)
            for row in events:
                if row["_stage"] != "COMMAND_REMAP" or not row.get("id"):
                    continue
                old_origins = aliases.get((row["id"], audit_number(row, "old_cmd")), set())
                new = audit_number(row, "cmd")
                if new and len(old_origins) == 1 and not audit_number(row, "orig_cmd"):
                    aliases[row["id"], new].update(old_origins)

            # Older final diagnostics omit the command. Link only an unbroken
            # same-target rejection immediately before a final-reject summary.
            seq_rows = {int(row["seq"]): row for row in events}
            final_commands = {}
            for row in events:
                if row["_stage"] != "RAGE_NOFIRE" or row.get("status") != "1" or not row.get("ent"):
                    continue
                seq = int(row["seq"]) - 1
                while (reject := seq_rows.get(seq)) and reject["_stage"] == "FINAL_HC_REJECT":
                    if reject.get("ent") != row["ent"] or audit_command(reject) not in (0, audit_command(row)):
                        break
                    final_commands[seq] = audit_command(row)
                    raw = seq_rows.get(seq - 1, {})
                    if (raw.get("_stage") == "FINAL_HC_RAW" and
                            raw.get("hitgroup") == reject.get("hitgroup") and
                            audit_command(raw) in (0, audit_command(row))):
                        final_commands[seq - 1] = audit_command(row)
                        seq -= 1
                    seq -= 1

            for row in events:
                stage = row["_stage"]
                command = audit_command(row) or final_commands.get(int(row["seq"]), 0)
                if stage in AUDIT_SHOT_EVENTS and stage not in {"FIRE", "AIRBORNE_ROLLBACK_CANCEL"}:
                    command = audit_number(row, "orig_cmd")
                    if not command:
                        field = "old_cmd" if stage == "COMMAND_REMAP" else "cmd"
                        origins = aliases.get((row.get("id"), audit_number(row, field)), set())
                        if len(origins) == 1:
                            command, = origins
                if not command:
                    counter["unlinked"] += 1
                    counter["unlinked " + stage] += 1
                    continue
                by_command[command].append(row)
                if stage in AUDIT_SHOT_EVENTS and row.get("id"):
                    by_shot[command, row["id"]].append(row)

            publications = collections.defaultdict(list)
            feedback_only = collections.defaultdict(set)
            for (command, _), shot in by_shot.items():
                matched, outcome = audit_feedback(shot)
                if any(r["_stage"] == "FIRE" for r in shot):
                    publications[command].append((matched, outcome))
                elif matched:
                    feedback_only[command].add(outcome)
            for command, evidence in sorted(by_command.items()):
                published = publications[command]
                if any(r["_stage"] == "FIRE" and not r.get("id") for r in evidence):
                    published.append((False, UNKNOWN))
                outcomes = {outcome for _, outcome in published} if published else feedback_only[command]
                stop = audit_stop(evidence, published)
                if stop == UNKNOWN and outcomes:
                    stop = "game feedback with publication unknown"
                weapons = {str(audit_number(r, "weapon_id")) for r in evidence
                           if audit_number(r, "weapon_id")}
                reject_seqs = {int(r["seq"]) for r in evidence if r["_stage"] == "FINAL_HC_REJECT"}
                scans = sum(audit_number(r, "traces") for r in evidence if r["_stage"] == "RAGE_SCAN_REJECT")
                final_points = len(reject_seqs) + sum(r["_stage"] == "FINAL_HC_RAW" and
                    int(r["seq"]) + 1 not in reject_seqs for r in evidence)
                counter["commands"] += 1
                commands.append(AuditCommand(build, session, epoch, command,
                    next(iter(weapons)) if len(weapons) == 1 else UNKNOWN,
                    stop,
                    next(iter(outcomes)) if len(outcomes) == 1 else UNKNOWN,
                    scans, final_points, evidence))
    return commands, coverage


def audit_rejection_runs(commands):
    start = prev = None
    for current in commands:
        rejected = (current.stop not in {UNKNOWN, "game feedback with publication unknown"} and
                    not current.stop.startswith("published"))
        if prev and ((current.build, current.session, current.epoch, current.weapon) !=
                     (prev.build, prev.session, prev.epoch, prev.weapon) or
                     current.command != prev.command + 1 or not rejected):
            yield prev.command - start.command + 1, start.epoch, start.command, prev.command
            start = prev = None
        if rejected:
            start = start or current
            prev = current
    if prev:
        yield prev.command - start.command + 1, start.epoch, start.command, prev.command


def report_weapon_audit(files, last, command):
    commands, coverage = weapon_audit(files, last)
    if command is not None:
        details = []
        for c in commands:
            if c.command == command:
                details.append([c.build, c.session, c.epoch, c.command, c.weapon, c.stop,
                                c.outcome, c.traces, c.final_points])
        table("weapon audit for original command " + str(command), details,
              ["build", "session", "epoch", "cmd", "weapon ID", "stop", "outcome", "scan traces", "final points"])
        detail_fields = ("cmd", "ctx_cmd", "old_cmd", "id", "target", "ent", "reason", "cause", "path",
                         "status", "dmg", "min_dmg", "max_dmg", "hitgroup", "chance", "min_chance",
                         "damage_override", "zero_damage", "below_min", "raw_hits", "raw_votes",
                         "required", "failure_budget", "impacts", "source")
        table("linked events",
              [[c.session, c.epoch, r["seq"], r["_stage"],
                " ".join(f"{k}={r[k]}" for k in detail_fields if k in r)]
               for c in commands if c.command == command for r in c.rows],
              ["session", "epoch", "seq", "event", "evidence"])
        return
    sessions = {session for _, session in coverage}
    print(f"weapon audit: {len(files)} log segments, {len(sessions)} sessions")
    table("retained coverage", [[build, session, values["commands"], values["unlinked"]]
                               for (build, session), values in coverage.items()],
          ["build", "session", "commands", "unlinked events"])
    by_weapon = collections.defaultdict(list)
    for c in commands:
        by_weapon[c.build, c.session, c.weapon].append(c)
    stops = []
    runs = []
    for key, history in by_weapon.items():
        longest = max(audit_rejection_runs(history), default=(0, "-", "-", "-"))
        runs.append([*key, *longest])
        by_stop = collections.defaultdict(list)
        for c in history:
            by_stop[c.stop].append(c)
        for stop, observed in sorted(by_stop.items(), key=lambda pair: (-len(pair[1]), pair[0])):
            longest = max(audit_rejection_runs(observed), default=(0, "-", "-", "-"))
            example = ", ".join(f"{c.epoch}:{c.command}" for c in observed[:3])
            stops.append([*key, stop, len(observed), sum(c.traces for c in observed),
                          sum(c.final_points for c in observed), *longest, example])
    table("command stops by weapon", stops,
          ["build", "session", "weapon ID", "stop", "commands", "scan traces", "final points",
           "longest", "epoch", "first cmd", "last cmd", "example epoch:cmd"])
    table("longest observed rejection runs across stops", runs,
          ["build", "session", "weapon ID", "commands", "epoch", "first cmd", "last cmd"])
    outcomes = collections.Counter((c.build, c.session, c.weapon, c.outcome) for c in commands
                                   if c.stop in {"published with game feedback",
                                                 "game feedback with publication unknown"})
    table("outcomes with matched game feedback", [[*key, n] for key, n in outcomes.items()],
          ["build", "session", "weapon ID", "outcome", "commands"])
    unlinked = [[build, session, stage.removeprefix("unlinked "), n]
                for (build, session), values in coverage.items()
                for stage, n in values.items() if stage.startswith("unlinked ")]
    table("events without an original command link", unlinked, ["build", "session", "event", "rows"])
    print("   Point counts cover linked diagnostics only. Gaps and epoch changes break runs.")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("path", nargs="*", help="game directory or shots log (multiple paths for weapon audit)")
    ap.add_argument("--last", type=int, default=0, metavar="N", help="only the newest N sessions")
    ap.add_argument("--trace", action="store_true", help="also summarise skeet-resolver.log* (forecast fits)")
    ap.add_argument("--command", type=int, help="show events explicitly tied to this original command")
    ap.add_argument("--weapon-audit", action="store_true", help="audit command stops and matched game feedback")
    args = ap.parse_args()
    if args.last < 0:
        ap.error("--last must be nonnegative")
    if args.command is not None and args.command <= 0:
        ap.error("--command must be positive")
    paths = args.path or ["."]
    if args.weapon_audit:
        files = set()
        for path in paths:
            base = path if os.path.isdir(path) else os.path.dirname(path) or "."
            if os.path.basename(path).startswith(("skeet-resolver-shots.log", "skeet-resolver.log")):
                path = base
            files.update(os.path.abspath(f) for f in
                         find_files(path, "skeet-resolver-shots.log") + find_files(base, "skeet-resolver.log")
                         if os.path.isfile(f))
        if not files:
            sys.exit("no resolver log segments found")
        report_weapon_audit(sorted(files), args.last, args.command)
        return
    if len(paths) != 1:
        ap.error("multiple paths require --weapon-audit")
    path, = paths

    shots = find_files(path, "skeet-resolver-shots.log")
    if not shots and args.command is None:
        sys.exit(f"no skeet-resolver-shots.log* under {path}")
    # rotated segments are .1 (newest rotated) .. .N (oldest); read old -> new
    shots.sort(key=lambda f: (-int(f.rsplit(".", 1)[1]) if f.rsplit(".", 1)[-1].isdigit() else 0, f))
    if args.command is None:
        print("shot logs: " + ", ".join(os.path.basename(f) for f in shots))
        report_shots(shots, args.last)
    if args.trace or args.command is not None:
        base = path if os.path.isdir(path) else os.path.dirname(path) or "."
        trace = find_files(base, "skeet-resolver.log")
        trace.sort(key=lambda f: (-int(f.rsplit(".", 1)[1]) if f.rsplit(".", 1)[-1].isdigit() else 0, f))
        trace = [f for f in trace if not f.endswith(".previous")]
        if args.command is not None:
            report_command(shots + trace, str(args.command), args.last)
        if args.trace:
            report_trace(trace, args.last)


if __name__ == "__main__":
    main()
