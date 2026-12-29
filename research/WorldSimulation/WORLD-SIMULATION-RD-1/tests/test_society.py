import statistics
import time
import unittest

from tests import _bootstrap  # noqa: F401
from worldsim import society as S


class SocietyTests(unittest.TestCase):
    def test_deterministic(self):
        a = S.run_empire("life", 1000, horizon_days=730)
        b = S.run_empire("life", 1000, horizon_days=730)
        self.assertEqual(a["physical"]["physical_hash"], b["physical"]["physical_hash"])
        self.assertEqual(a["social_estimates"], b["social_estimates"])
        self.assertEqual(a["physical"]["transfer_count"], b["physical"]["transfer_count"])

    def test_ledger_closure_and_transfer_cap(self):
        for arch in ("life", "death"):
            r = S.run_empire(arch, 1000, horizon_days=S.HORIZON_DAYS)
            ph = r["physical"]
            self.assertGreater(ph["transfer_count"], 0)
            self.assertGreater(ph["transfer_total_kg"], 0.0)
            self.assertLessEqual(ph["ledger_residual_rel"], 1e-9)
            self.assertGreaterEqual(ph["min_stock"], -1e-9)
            est = r["social_estimates"]
            self.assertEqual(est["kind"], "ESTIMATE")
            self.assertGreaterEqual(est["min"], 0.0)
            self.assertLessEqual(est["max"], 1.0)
            recorded_total = sum(t["amount_kg"] for t in r["transfers"])
            self.assertAlmostEqual(recorded_total, ph["transfer_total_kg"], places=6)

    def test_physical_truth_separate_from_social_estimates(self):
        a = S.run_empire("life", 1000, horizon_days=730, policy_feedback=False, social_weight_scale=1.0)
        b = S.run_empire("life", 1000, horizon_days=730, policy_feedback=False, social_weight_scale=2.5)
        self.assertEqual(a["physical"]["physical_hash"], b["physical"]["physical_hash"])
        self.assertNotEqual(a["social_estimates"]["mean"], b["social_estimates"]["mean"])
        for r in (a, b):
            self.assertGreaterEqual(r["social_estimates"]["min"], 0.0)
            self.assertLessEqual(r["social_estimates"]["max"], 1.0)
        # With policy feedback, social estimates may change only explicit transfers; ledger stays closed.
        c = S.run_empire("life", 1000, horizon_days=730, policy_feedback=True, social_weight_scale=1.0)
        d = S.run_empire("life", 1000, horizon_days=730, policy_feedback=True, social_weight_scale=2.5)
        self.assertLessEqual(c["physical"]["ledger_residual_rel"], 1e-9)
        self.assertLessEqual(d["physical"]["ledger_residual_rel"], 1e-9)
        self.assertGreaterEqual(c["physical"]["min_stock"], -1e-9)
        self.assertGreaterEqual(d["physical"]["min_stock"], -1e-9)

    def test_ensemble_no_hardcoded_winner(self):
        ens = S.run_ensemble(S.ENSEMBLE_SEEDS, S.HORIZON_DAYS)
        outcome_classes = set()
        for arch in ("life", "death"):
            e = ens["empires"][arch]
            oc = e["outcomes"]
            self.assertGreaterEqual(oc["collapse"], 1, f"{arch}: {oc}")
            self.assertGreaterEqual(oc["thrive"], 1, f"{arch}: {oc}")
            self.assertEqual(sum(oc.values()), len(S.ENSEMBLE_SEEDS))
            outcome_classes.update(k for k, v in oc.items() if v > 0)
            pt = e["physical_truth"]
            self.assertLessEqual(pt["worst_ledger_residual_rel"], 1e-9)
            self.assertGreaterEqual(pt["min_stock"], -1e-9)
            for k, v in e["social_estimates"]["mean_across_seeds"].items():
                self.assertTrue(0.0 <= v <= 1.0)
                self.assertGreaterEqual(e["social_estimates"]["std_across_seeds"][k], 0.0)
        self.assertGreaterEqual(len(outcome_classes), 2)

    def test_cost_independent_of_population(self):
        def timed(pop, reps=3):
            S.cost_probe(pop, days=S.HORIZON_DAYS, seed=1000)  # warm-up
            times = []
            out = None
            for _ in range(reps):
                t0 = time.perf_counter()
                out = S.cost_probe(pop, days=S.HORIZON_DAYS, seed=1000)
                times.append(time.perf_counter() - t0)
            return out, statistics.median(times)

        out1, t1 = timed(100000.0)
        out2, t2 = timed(100000000.0)
        self.assertEqual(out1["op_count"], out2["op_count"])
        self.assertEqual(out1["op_count"], S.PROVINCES_PER_EMPIRE * S.HORIZON_DAYS)
        self.assertLessEqual(out1["ledger_residual_rel"], 1e-9)
        self.assertLessEqual(out2["ledger_residual_rel"], 1e-9)
        self.assertLessEqual(max(t1, t2) / max(1e-9, min(t1, t2)), 5.0)


if __name__ == "__main__":
    unittest.main()
