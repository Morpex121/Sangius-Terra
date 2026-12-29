import random
import unittest

from tests import _bootstrap  # noqa: F401
from worldsim import economy as E


def rel_err_vs_oracle(result, oracle, net, total_source):
    err = 0.0
    for m in net.materials:
        err = max(err, abs(result["stocks"][m] - oracle["stocks"][m]))
        err = max(err, abs(result["ledger"][m]["source_in"] - oracle["ledger"][m]["source_in"]))
        err = max(err, abs(result["ledger"][m]["sink_out"] - oracle["ledger"][m]["sink_out"]))
        err = max(err, abs(result["ledger"][m]["process_in"] - oracle["ledger"][m]["process_in"]))
        err = max(err, abs(result["ledger"][m]["process_out"] - oracle["ledger"][m]["process_out"]))
    return err / max(1.0, total_source)


class EconomyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.net = E.make_default_network()
        cls.oracle = E.simulate_event_driven(cls.net)
        cls.total_source = sum(v["source_in"] for v in cls.oracle["ledger"].values())

    def _assert_conserved(self, result):
        res = result["ledger_residual"]
        self.assertLessEqual(res["worst_rel"], 1e-9)
        self.assertLessEqual(res["total_mass_residual_rel"], 1e-9)
        self.assertGreaterEqual(res["min_stock"], -1e-12)

    def test_single_tank_event_vs_analytic(self):
        cases = [(100.0, 2.0, 1.0, 50.0), (10.0, 0.5, 2.0, 30.0), (0.0, 1.0, 1.0, 100.0), (5.0, 1.0, 3.0, 2.0)]
        for initial, inflow, outflow, horizon in cases:
            net = E.single_tank_network(initial, inflow, outflow, horizon)
            res = E.simulate_event_driven(net)
            ana = E.single_tank_analytic(initial, inflow, outflow, horizon)
            scale = max(1.0, ana["cum_in"] + initial)
            self.assertLessEqual(abs(res["stocks"]["water"] - ana["stock"]) / scale, 1e-9)
            self.assertLessEqual(abs(res["ledger"]["water"]["sink_out"] - ana["cum_out"]) / scale, 1e-9)
            self.assertLessEqual(abs(res["ledger"]["water"]["source_in"] - ana["cum_in"]) / scale, 1e-9)

    def test_mass_conservation_event_driven(self):
        self._assert_conserved(self.oracle)
        self.assertEqual(self.oracle["steps"], 4)
        self.assertAlmostEqual(self.oracle["stocks"]["flour"], 43200.0, places=6)

    def test_full_tick_convergence_and_thresholds(self):
        thresholds = {3600: 1e-2, 600: 2e-3, 60: 3e-4, 10: 5e-5, 1: 1e-5}
        errors = {}
        for dt in (3600, 600, 60, 10, 1):
            r = E.simulate_full_tick(self.net, dt)
            self._assert_conserved(r)
            err = rel_err_vs_oracle(r, self.oracle, self.net, self.total_source)
            errors[dt] = err
            self.assertLessEqual(err, thresholds[dt], f"dt={dt} err={err} threshold={thresholds[dt]}")
            self.assertEqual(r["steps"], round(self.net.horizon_s / dt))
        self.assertGreater(errors[3600], errors[600])
        self.assertGreater(errors[600], errors[60])
        self.assertGreater(errors[60], errors[10])
        self.assertGreater(errors[10], errors[1])
        # Cost comparison against dt=1 full tick.
        full1_steps = round(self.net.horizon_s / 1.0)
        self.assertLessEqual(self.oracle["steps"], 100)
        self.assertGreaterEqual(full1_steps / self.oracle["steps"], 1000)
        for agg_dt in (3600, 21600, 86400):
            r = E.simulate_full_tick(self.net, agg_dt)
            self._assert_conserved(r)
            self.assertLessEqual(r["steps"], 1000)
            self.assertGreaterEqual(full1_steps / r["steps"], 100)
        agg = E.simulate_full_tick(self.net, 3600)
        self.assertLessEqual(rel_err_vs_oracle(agg, self.oracle, self.net, self.total_source), 1e-2)

    def test_causal_deficit_trace(self):
        trace = E.causal_trace(self.net, self.oracle)
        self.assertEqual(trace["root_cause"], "grain_field")
        self.assertEqual(trace["path"], ["bread_ration_sink", "bakery", "mill", "grain_field"])
        self.assertAlmostEqual(trace["sink_deficit_kg"], 32400.0, places=6)
        self.assertAlmostEqual(trace["converted_grain_kg"], 43200.0, places=6)
        self.assertAlmostEqual(trace["deficit_start_s"], 207360.0, places=6)
        self.assertTrue(trace["attribution_complete"])
        self.assertGreaterEqual(trace["observed_source_shortfall_kg"], trace["converted_grain_kg"])
        self.assertAlmostEqual(trace["converted_grain_kg"] * 0.75, trace["sink_deficit_kg"], places=6)

    def test_transition_no_double_count(self):
        horizon = 86400.0
        net = E.make_default_network(horizon_s=horizon)
        oracle = E.simulate_event_driven(net, horizon=horizon)
        total_source = sum(v["source_in"] for v in oracle["ledger"].values())
        rng = random.Random(424242)
        cuts = sorted(rng.uniform(0.0, horizon) for _ in range(19))
        bounds = [0.0] + cuts + [horizon]
        worst_err = 0.0
        for trial in range(20):
            sim = E.EconomySim(net)
            prev_t = 0.0
            for i in range(len(bounds) - 1):
                t1 = bounds[i + 1]
                self.assertGreaterEqual(t1, prev_t - 1e-12)
                mode = "active" if rng.random() < 0.35 else "event"
                if mode == "active":
                    sim.advance_active(t1, 1.0)
                else:
                    sim.advance_event(t1)
                prev_t = t1
                self.assertAlmostEqual(sim.time_s, t1, places=9)
            r = E.result_dict(sim)
            self.assertAlmostEqual(r["time_s"], horizon, places=9)
            self.assertLessEqual(abs(r["total_integrated_s"] - horizon), 1e-9)
            self._assert_conserved(r)
            worst_err = max(worst_err, rel_err_vs_oracle(r, oracle, net, total_source))
        self.assertLessEqual(worst_err, 1e-3, f"transition mixed error {worst_err}")


if __name__ == "__main__":
    unittest.main()
