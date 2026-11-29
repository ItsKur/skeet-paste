#!/usr/bin/env python3
"""Summarise skeet-resolver-shots.log (and optionally the main trace) into tables.

    python tools/resolver_report.py                       # ./skeet-resolver-shots.log*
    python tools/resolver_report.py "<game dir>"           # directory holding the logs
    python tools/resolver_report.py shots.log --last 3     # only the newest 3 sessions
    python tools/resolver_report.py <dir> --trace          # also read skeet-resolver.log* (forecast fits)

Standard library only. Rates exclude shots that say nothing about aim (target or
local death, weapon change). Small buckets are marked with '*' (n < 15).
"""
import argparse
import collections
import glob
import math
import os
import re
import statistics as st
import sys

KV = re.compile(r"(\w+)=([^\s]+)")
LINE = re.compile(r"\[resolver-v2\] (\w+) ")
OUTCOMES = ("HIT", "HIT_INFERRED", "MISS")
NOISE_REASONS = ("death", "weapon_state_changed")
TICK_MS = 15.625
MIN_N = 15


def find_files(target, stem):
    if os.path.isdir(target):
        target = os.path.join(target, stem)
    return sorted(set(glob.glob(target) + glob.glob(target + ".*")))


def parse(files, stages):
    """Yield dicts for the requested stages, de-duplicated across segments."""
    seen = set()
    for path in files:
        with open(path, errors="ignore") as handle:
            for line in handle:
                m = LINE.match(line)
                if not m or m.group(1) not in stages:
                    continue
                row = dict(KV.findall(line))
                row["_stage"] = m.group(1)
                key = (row.get("session"), row.get("seq"), m.group(1))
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


def report_shots(files, last):
    rows = list(parse(files, set(OUTCOMES) | {"SHOT_LATENCY", "CLASSIFY", "RESOLVER_LEARN", "RESOLVER_UNLEARN"}))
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
    outcomes = {}
    for r in rows:
        if r["_stage"] in OUTCOMES:
            outcomes[(r["session"], r.get("id"), r.get("orig_cmd"))] = r
    all_shots = list(outcomes.values())
    aim = [s for s in all_shots if s.get("reason") not in NOISE_REASONS]
    latency = [r for r in rows if r["_stage"] == "SHOT_LATENCY"]

    hits = sum(s["_stage"] != "MISS" for s in aim)
    print(f"sessions: {len(sessions)}   shots: {len(all_shots)}   "
          f"aim-relevant: {len(aim)}   hit rate: {pct(hits, len(aim)).strip()}")

    # -- why shots were missed ------------------------------------------------
    causes = collections.Counter(s.get("reason", "?") for s in all_shots if s["_stage"] == "MISS")
    branches = collections.Counter(r.get("branch", "?") for r in rows if r["_stage"] == "CLASSIFY")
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
    learn = collections.Counter(r["_stage"] + ":" + r.get("source", r.get("mode", "")) for r in rows
                                if r["_stage"] in ("RESOLVER_LEARN", "RESOLVER_UNLEARN"))
    if learn:
        table("resolver learning events", [[k, v] for k, v in learn.most_common()], ["event", "n"])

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


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("path", nargs="?", default=".", help="game directory, or a shots log")
    ap.add_argument("--last", type=int, default=0, metavar="N", help="only the newest N sessions")
    ap.add_argument("--trace", action="store_true", help="also summarise skeet-resolver.log* (forecast fits)")
    args = ap.parse_args()

    shots = find_files(args.path, "skeet-resolver-shots.log")
    if not shots:
        sys.exit(f"no skeet-resolver-shots.log* under {args.path}")
    # rotated segments are .1 (newest rotated) .. .N (oldest); read old -> new
    shots.sort(key=lambda f: (-int(f.rsplit(".", 1)[1]) if f.rsplit(".", 1)[-1].isdigit() else 0, f))
    print("shot logs: " + ", ".join(os.path.basename(f) for f in shots))
    report_shots(shots, args.last)
    if args.trace:
        base = args.path if os.path.isdir(args.path) else os.path.dirname(args.path) or "."
        trace = find_files(base, "skeet-resolver.log")
        trace.sort(key=lambda f: (-int(f.rsplit(".", 1)[1]) if f.rsplit(".", 1)[-1].isdigit() else 0, f))
        report_trace([f for f in trace if not f.endswith(".previous")], args.last)


if __name__ == "__main__":
    main()
