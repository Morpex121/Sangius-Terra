import unittest

from tests import _bootstrap  # noqa: F401
from worldsim import agents as A


class AgentsTests(unittest.TestCase):
    def test_deterministic_event_driven(self):
        a = A.run_event_driven(40, 11)
        b = A.run_event_driven(40, 11)
        self.assertEqual(a, b)
        self.assertGreater(a["total_actions"], 0)
        self.assertGreater(a["eat_count"], 0)

    def test_budget_and_frame_cap(self):
        a = A.run_event_driven(40, 11)
        self.assertLessEqual(a["max_ap_spent_in_a_day"], A.BUDGET_AP_PER_DAY)
        self.assertLessEqual(a["max_decisions_in_frame"], A.MAX_DECISIONS_PER_FRAME)
        self.assertGreaterEqual(a["needs_min"], 0.0)
        self.assertLessEqual(a["needs_max"], 1.0)
        self.assertLessEqual(a["food_ledger_residual_rel"], 1e-9)
        self.assertAlmostEqual(a["food_consumed_kg"], a["eat_count"] * 0.5, places=9)

    def test_full_tick_convergence_and_thresholds(self):
        ev = A.run_event_driven(40, 11)
        thresholds = {60: 0.10, 10: 0.03, 1: 0.01}
        errs = {}
        for dt in (60, 10, 1):
            r = A.run_full_tick(40, 11, dt)
            self.assertLessEqual(r["max_ap_spent_in_a_day"], A.BUDGET_AP_PER_DAY)
            self.assertLessEqual(r["food_ledger_residual_rel"], 1e-9)
            ea = abs(r["total_actions"] - ev["total_actions"]) / max(1, ev["total_actions"])
            ew = abs(r["work_s"] - ev["work_s"]) / max(1.0, ev["work_s"])
            errs[dt] = max(ea, ew)
            self.assertLessEqual(errs[dt], thresholds[dt], f"dt={dt} err={errs[dt]}")
            self.assertEqual(r["step_checks"], 40 * round(A.DAY_S / dt))
        self.assertLessEqual(errs[10], errs[60])
        self.assertLessEqual(errs[1], errs[10])

    def test_scaling_and_event_budget_ratio(self):
        s100 = A.run_event_driven(100, 12)
        s400 = A.run_event_driven(400, 12)
        s1600 = A.run_event_driven(1600, 12)
        self.assertLess(s100["steps"], s400["steps"])
        self.assertLess(s400["steps"], s1600["steps"])
        full_checks_1600_dt10 = 1600 * round(A.DAY_S / 10.0)
        self.assertLessEqual(s1600["steps"], 0.05 * full_checks_1600_dt10)
        for s in (s100, s400, s1600):
            self.assertLessEqual(s["max_ap_spent_in_a_day"], A.BUDGET_AP_PER_DAY)
            self.assertLessEqual(s["max_decisions_in_frame"], A.MAX_DECISIONS_PER_FRAME)
            self.assertLessEqual(s["food_ledger_residual_rel"], 1e-9)


if __name__ == "__main__":
    unittest.main()
