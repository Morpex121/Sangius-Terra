"""Mutation tests: every mutant must make its targeted invariant test fail (non-zero exit)."""
import os
import subprocess
import sys
import unittest

from tests import _bootstrap

ROOT = _bootstrap.ROOT
PROTO = _bootstrap.PROTO

MUTANTS = [
    ("worldgen_global_rng", "tests.test_worldgen.WorldgenTests.test_order_independence"),
    ("event_no_dedupe", "tests.test_events.EventsTests.test_duplicate_idempotent"),
    ("event_skip_hash_chain", "tests.test_events.EventsTests.test_tamper_detected"),
    ("migration_drop_id", "tests.test_events.EventsTests.test_schema_migration_preserves_ids"),
    ("region_cross_duplicate", "tests.test_region.RegionTests.test_moving_object_exactly_once_and_conserved"),
    ("transition_double_tick", "tests.test_economy.EconomyTests.test_transition_no_double_count"),
    ("economy_create_mass", "tests.test_economy.EconomyTests.test_mass_conservation_event_driven"),
    ("agents_ignore_budget", "tests.test_agents.AgentsTests.test_budget_and_frame_cap"),
    ("store_nonatomic_no_checksum", "tests.test_store.StoreTests.test_crash_points_recover_last_committed"),
    ("society_inject_grain", "tests.test_society.SocietyTests.test_ledger_closure_and_transfer_cap"),
    ("economy_mutate_causal_root", "tests.test_economy.EconomyTests.test_causal_deficit_trace"),
]


class MutationTests(unittest.TestCase):
    def test_all_mutants_break_targeted_invariants(self):
        env_base = dict(os.environ)
        env_base["PYTHONPATH"] = PROTO + os.pathsep + ROOT
        for mutant, target in MUTANTS:
            env = dict(env_base)
            env["WORLDSIM_FAULT"] = mutant
            proc = subprocess.run(
                [sys.executable, "-m", "unittest", target],
                cwd=ROOT, env=env, capture_output=True, text=True, timeout=120,
            )
            self.assertNotEqual(proc.returncode, 0,
                                f"mutant {mutant} did not break {target}; stdout={proc.stdout[-500:]} stderr={proc.stderr[-500:]}")


if __name__ == "__main__":
    unittest.main()
