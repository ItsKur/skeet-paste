import contextlib
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

TOOLS = Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(TOOLS))
import resolver_report as report


def event(stage, cmd="50", shot="0", epoch="1", **extra):
    return dict(_stage=stage, session="123", epoch=epoch, orig_cmd=cmd, id=shot, **extra)


class ReportTests(unittest.TestCase):
    def test_last_session_uses_capture_order_for_both_command_reports(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            old = "[resolver-v2] FIRE session=900 epoch=1 seq=2 orig_cmd=50 cmd=50 id=0\n"
            new = "[resolver-v2] FIRE session=100 epoch=1 seq=2 orig_cmd=50 cmd=50 id=0\n"
            hit = "[resolver-v2] HIT session=100 epoch=1 seq=3 orig_cmd=50 cmd=50 id=0\n"
            rotated = root / "skeet-resolver.log.1"
            mirror = root / "skeet-resolver-shots.log"
            trace = root / "skeet-resolver.log"
            for path, contents, timestamp in ((rotated, old, 1000), (mirror, old + new + hit, 1001),
                                              (trace, new + hit, 1002)):
                path.write_text(contents)
                os.utime(path, (timestamp, timestamp))
            for extra in ([], ["--weapon-audit"]):
                with self.subTest(extra=extra):
                    result = subprocess.run([sys.executable, "-B", str(TOOLS / "resolver_report.py"),
                                             directory, "--command", "50", "--last", "1", *extra],
                                            capture_output=True, text=True, check=True)
                    self.assertEqual(result.stdout.count("HIT"), 1)
                    self.assertEqual(result.stdout.count("FIRE"), 1)
                    self.assertNotIn("900", result.stdout)

    def test_weapon_audit_joins_rotations_remaps_and_delayed_feedback(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            fire = "[resolver-v2] FIRE session=1 epoch=1 seq=4 orig_cmd=20 cmd=20 id=0\n"
            (root / "skeet-resolver-shots.log.1").write_text(fire)
            (root / "skeet-resolver-shots.log").write_text(
                "[resolver-v2] HIT session=1 epoch=1 seq=11 cmd=24 id=0\n"
                "[resolver-v2] FIRE session=1 epoch=2 seq=13 orig_cmd=20 cmd=20 id=0\n"
                "[resolver-v2] MISS session=1 epoch=2 seq=14 orig_cmd=20 id=0 reason=death source=death_event impacts=0\n")
            (root / "skeet-resolver.log").write_text(
                "[resolver-v2] HEALTH session=1 seq=15 build=abc\n" + fire +
                "[resolver-v2] RAGE_SHOT_POINT session=1 epoch=1 seq=5 orig_cmd=20 weapon_id=9\n"
                "[resolver-v2] COMMAND_REMAP session=1 epoch=1 seq=6 id=0 orig_cmd=20 old_cmd=20 cmd=22\n"
                "[resolver-v2] COMMAND_REMAP session=1 epoch=1 seq=7 id=0 old_cmd=22 cmd=24\n"
                "[resolver-v2] HIT_INFERRED session=1 epoch=1 seq=8 orig_cmd=20 id=0\n"
                "[resolver-v2] RAGE_NOFIRE session=1 epoch=1 seq=9 cmd=24 status=3 weapon_id=7\n"
                "[resolver-v2] MISS session=1 epoch=1 seq=10 cmd=24 id=0 reason=unconfirmed\n"
                "[resolver-v2] FIRE session=2 epoch=1 seq=4 orig_cmd=20 cmd=20 id=0\n")
            files = list(root.iterdir())
            commands, _ = report.weapon_audit(files)
            self.assertEqual([(c.build, c.session, c.epoch, c.command, c.weapon, c.stop, c.outcome)
                              for c in commands],
                             [("abc", "1", "1", 20, "9", "published with game feedback", "hit"),
                              ("abc", "1", "1", 24, "7", "weapon readiness", "unknown"),
                              ("abc", "1", "2", 20, "unknown", "published without matched game feedback", "unknown"),
                              ("unknown", "2", "1", 20, "unknown", "published without matched game feedback", "unknown")])
            self.assertEqual([r["_stage"] for r in commands[0].rows].count("FIRE"), 1)
            output = subprocess.run([sys.executable, "-B", str(TOOLS / "resolver_report.py"),
                                     str(root / "skeet-resolver-shots.log.1"), "--weapon-audit",
                                     "--command", "20"], capture_output=True, text=True, check=True)
            self.assertIn("published with game feedback", output.stdout)
            self.assertIn("published without matched game feedback", output.stdout)
            self.assertIn("old_cmd=22", output.stdout)

    def test_weapon_audit_does_not_join_conflicting_builds_or_non_game_events(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory, "skeet-resolver.log")
            log.write_text(
                "[resolver-v2] FIRE session=1 epoch=1 seq=3 build=a orig_cmd=20 id=0\n"
                "[resolver-v2] FIRE session=1 epoch=1 seq=3 build=b orig_cmd=20 id=0\n"
                "[resolver-v2] MISS session=1 epoch=1 seq=4 build=a orig_cmd=20 id=0 reason=unconfirmed source=impact_missing\n"
                "[resolver-v2] HIT_INFERRED session=1 epoch=1 seq=4 build=b orig_cmd=20 id=0\n"
                "[resolver-v2] HIT session=1 epoch=1 seq=5 orig_cmd=20 id=0\n")
            commands, _ = report.weapon_audit([log])
            self.assertEqual([(c.build, c.stop, c.outcome) for c in commands],
                             [("a", "published with game feedback", "unknown"),
                              ("b", "published without matched game feedback", "unknown"),
                              ("unknown", "game feedback with publication unknown", "hit")])

    def test_weapon_audit_counts_commands_separately_from_points_and_keeps_unknowns(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory, "skeet-resolver.log")
            scan = ("[resolver-v2] RAGE_SCAN_REJECT session=1 epoch=3 seq=1 "
                    "ctx_cmd=20 ent=5 traces=33 zero_damage=17 below_min=16\n")
            rotated = log.with_suffix(".log.2")
            rotated.write_text(scan)
            log.write_text(
                "[resolver-v2] HEALTH session=1 seq=0 build=abc\n" + scan +
                "[resolver-v2] RAGE_NOFIRE session=1 epoch=3 seq=2 cmd=20 ent=5 status=0\n"
                "[resolver-v2] FINAL_HC_RAW session=1 epoch=3 seq=3 raw_hits=16 raw_votes=38 required=45 failure_budget=20\n"
                "[resolver-v2] FINAL_HC_REJECT session=1 epoch=3 seq=4 ent=5 path=votes hits=0\n"
                "[resolver-v2] RAGE_NOFIRE session=1 epoch=3 seq=5 cmd=21 ent=5 status=1 weapon_id=9\n"
                "[resolver-v2] FINAL_HC_RAW session=1 epoch=3 seq=6 raw_hits=0 raw_votes=16 required=45\n"
                "[resolver-v2] RAGE_NOFIRE session=1 epoch=3 seq=7 cmd=22 ent=5 status=1 weapon_id=9\n"
                "[resolver-v2] RAGE_SCAN_REJECT session=1 epoch=3 seq=8 ent=5 traces=24 zero_damage=24\n"
                "[resolver-v2] RAGE_NOFIRE session=1 epoch=3 seq=9 cmd=23 status=0\n")
            commands, coverage = report.weapon_audit([rotated, log])
            self.assertEqual([c.stop for c in commands],
                             ["damage below minimum", "final hitchance", "final selection", "scan cause unknown"])
            self.assertEqual([c.weapon for c in commands], ["unknown", "9", "9", "unknown"])
            self.assertEqual([c.traces for c in commands], [33, 0, 0, 0])
            self.assertEqual([c.final_points for c in commands], [0, 1, 0, 0])
            self.assertEqual(commands[1].rows[0]["raw_hits"], "16")
            self.assertEqual(coverage[("abc", "1")]["unlinked"], 2)
            self.assertEqual(list(report.audit_rejection_runs(commands)),
                             [(1, "3", 20, 20), (2, "3", 21, 22), (1, "3", 23, 23)])

    def test_hold_duration_counts_contiguous_commands_and_reason_changes(self):
        observations = {10: {"empty batch"}, 11: {"empty batch"}, 12: {"readiness stopped"},
                        13: None, 14: {"empty batch"}, 16: {"empty batch"}}
        expected = [[10, 11, 2, "empty batch", "reason or status changed"],
                    [12, 12, 1, "readiness stopped", "fired on 13"]]
        for command in (10, 11, 12, 13):
            self.assertEqual(list(report.hold_spans(observations, command)), expected)
        self.assertEqual(list(report.hold_spans(observations, 14)),
                         [[14, 14, 1, "empty batch", "end of contiguous evidence"]])
        self.assertEqual(list(report.hold_spans(observations, 15)), [])

    def test_hold_summary_keeps_targets_and_resets_separate(self):
        with tempfile.TemporaryDirectory() as directory:
            trace = Path(directory, "skeet-resolver.log")
            trace.write_text(
                "[resolver-v2] FIRE session=1 epoch=1 seq=6 orig_cmd=21 cmd=22 target=4 id=1\n"
                "[resolver-v2] RAGE_NOFIRE session=1 epoch=1 seq=1 cmd=20 ent=4 status=3\n"
                "[resolver-v2] RAGE_NOFIRE session=1 epoch=1 seq=2 cmd=20 ent=4 status=3\n"
                "[resolver-v2] RAGE_NOFIRE session=1 epoch=1 seq=3 cmd=20 ent=5 status=0\n"
                "[resolver-v2] RAGE_NOFIRE session=1 epoch=1 seq=4 cmd=21 ent=4 status=3\n"
                "[resolver-v2] RAGE_NOFIRE session=1 epoch=2 seq=7 cmd=19 ent=4 status=3\n")
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                report.report_command([trace], "20", 0)
            summary = output.getvalue().split("== consecutive no-fire observations")[1]
            self.assertRegex(summary, r"1\s+1\s+4\s+20\s+20\s+1\s+readiness stopped\s+fired on 21")
            self.assertRegex(summary, r"1\s+1\s+5\s+20\s+20\s+1\s+empty batch\s+end of contiguous evidence")
            self.assertNotIn("19", summary)

    def test_delayed_evidence_and_reused_ids(self):
        events = [event("HIT"), event("FIRE", "51"), event("HIT_INFERRED"),
                  event("FIRE"), event("RETIRE", "51", cause="timeout"),
                  event("MISS", epoch="2", reason="death"), event("HIT_INFERRED", "52")]
        results = report.shot_outcomes(events)
        self.assertEqual([(s["orig_cmd"], s["_stage"], s.get("reason")) for s in results],
                         [("50", "HIT", None), ("51", "UNCONFIRMED", "timeout"),
                          ("50", "MISS", "death"), ("52", "UNCONFIRMED", "health_change_without_hurt")])

    def test_missing_and_conflicting_evidence(self):
        for stages, reason in [(["FIRE"], "missing_outcome"),
                               (["HIT", "MISS"], "conflicting_outcomes"),
                               (["MISS", "HIT"], "conflicting_outcomes")]:
            with self.subTest(stages=stages):
                result, = report.shot_outcomes([event(stage) for stage in stages])
                self.assertEqual((result["_stage"], result["reason"]), ("UNCONFIRMED", reason))

    def test_legacy_unconfirmed_misses_do_not_count_as_resolved_outcomes(self):
        events = [event("FIRE"), event("MISS", reason="unconfirmed", source="impact_missing"),
                  event("RETIRE", cause="erase_shot"),
                  event("MISS", "51", reason="unconfirmed"), event("HIT", "51"),
                  event("MISS", "52", reason="spread")]
        results = report.shot_outcomes(events)
        self.assertEqual([(r["orig_cmd"], r["_stage"], r.get("reason")) for r in results],
                         [("50", "UNCONFIRMED", "unconfirmed"), ("51", "HIT", None),
                          ("52", "MISS", "spread")])
        self.assertEqual(results[0]["unconfirmed_source"], "impact_missing")

    def test_command_query_joins_mirrors_and_excludes_remapped_neighbour(self):
        with tempfile.TemporaryDirectory() as directory:
            shots = Path(directory, "skeet-resolver-shots.log")
            trace = Path(directory, "skeet-resolver.log")
            fire = "[resolver-v2] FIRE session=123 seq=2 orig_cmd=50 cmd=50 id=0\n"
            shots.write_text(fire +
                             "[resolver-v2] HIT session=123 seq=4 orig_cmd=50 cmd=51 id=0\n" +
                             "[resolver-v2] MISS session=123 seq=5 orig_cmd=49 cmd=50 id=1\n" +
                             "[resolver-v2] LOCAL_DAMAGE_TAKEN session=123 seq=7 ctx_cmd=50 attacker=3 damage=92\n" +
                             "[resolver-v2] RESOLVER_NO_LEARN session=123 seq=8 cmd=50 id=0 resolver_mode=0\n")
            trace.write_text(fire +
                             "[resolver-v2] RAGE_NOFIRE session=123 seq=1 cmd=50 ent=3 dmg=0\n" +
                             "[resolver-v2] RAGE_SCAN_REJECT session=123 seq=3 ctx_cmd=0 ent=3\n" +
                             "[resolver-v2] RAGE_SCAN_REJECT session=123 seq=6 ctx_cmd=50 ent=3 "
                             "failed_point=120,0,90 failed_end=100,0,75 zero_damage=26\n")
            with contextlib.redirect_stdout(io.StringIO()):
                evidence = report.report_command([shots, trace], "50", 0)
            self.assertEqual([r["_stage"] for r in evidence],
                             ["RAGE_NOFIRE", "FIRE", "HIT", "RAGE_SCAN_REJECT", "LOCAL_DAMAGE_TAKEN",
                              "RESOLVER_NO_LEARN"])
            result = subprocess.run([sys.executable, "-B", str(TOOLS / "resolver_report.py"),
                                     directory, "--command", "50"], capture_output=True,
                                    text=True, check=True)
            self.assertIn("dmg=0", result.stdout)
            self.assertIn("failed_point=120,0,90 failed_end=100,0,75", result.stdout)
            self.assertIn("attacker=3 damage=92", result.stdout)
            self.assertIn("resolver_mode=0", result.stdout)
            self.assertNotIn("MISS", result.stdout)
            with contextlib.redirect_stdout(io.StringIO()) as summary:
                report.report_shots([shots], 1)
            self.assertRegex(summary.getvalue(), r"RESOLVER_NO_LEARN\s+0\s+1")


if __name__ == "__main__":
    unittest.main()
