"""Unit/contract tests for spacetime_core.py (pure unittest, no global dependencies).

Run from package root:
  python -m unittest discover -s tests -p "test_*.py" -v
"""
import math
import sys
import unittest
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
import spacetime_core as sc  # noqa: E402


class TestValidation(unittest.TestCase):
    def test_dt_rejects_nonpositive_and_nonfinite(self):
        for bad in (0.0, -1.0, float("nan"), float("inf")):
            with self.assertRaises(sc.ValidationError):
                sc.validate_dt(bad)
        self.assertEqual(sc.validate_dt(0.5), 0.5)

    def test_rate_rejects_negative_and_nonfinite(self):
        for bad in (-0.001, float("nan"), float("inf")):
            with self.assertRaises(sc.ValidationError):
                sc.validate_rate(bad)
        self.assertEqual(sc.validate_rate(0.0), 0.0)

    def test_point_field_requires_positive_softening(self):
        for eps in (0.0, -0.1, float("nan")):
            with self.assertRaises(sc.ValidationError):
                sc.point_field(1.0, [0, 0, 0], eps)


class TestGravity(unittest.TestCase):
    def test_softened_potential_finite_at_origin(self):
        self.assertTrue(math.isfinite(float(sc.point_potential(1.0, 0.1, np.zeros(3)))))
        self.assertEqual(sc.point_accel(1.0, 0.1, np.zeros(3)).tolist(), [0.0, 0.0, 0.0])

    def test_tidal_tensor_matches_accel_jacobian(self):
        mu, eps = 1.0, 0.05
        x = np.array([0.6, 0.8, 0.0])
        T = sc.point_tidal_tensor(mu, eps, x)
        h = 1e-6
        T_fd = np.zeros((3, 3))
        for j in range(3):
            e = np.zeros(3)
            e[j] = h
            T_fd[:, j] = (sc.point_accel(mu, eps, x + e) - sc.point_accel(mu, eps, x - e)) / (2 * h)
        self.assertLess(np.linalg.norm(T - T_fd) / np.linalg.norm(T), 1e-6)

    def test_uniform_field_ballistic_exact_verlet(self):
        a = np.array([2.4, -3.1, 1.7])
        x0 = np.array([1.0, -2.0, 0.5])
        v0 = np.array([3.0, -1.5, 2.0])
        x, v = x0.copy(), v0.copy()
        dt = 0.01
        for _ in range(100):
            x, v = sc.step_verlet(lambda p: a, x, v, dt)
        T = 1.0
        self.assertLess(np.linalg.norm(x - (x0 + v0 * T + 0.5 * a * T * T)), 1e-12)

    def test_field_superposition(self):
        p1 = sc.point_field(1.0, [1, 0, 0], 0.1)
        p2 = sc.point_field(2.0, [-1, 0.5, 0.2], 0.2)
        u = sc.uniform_field([0.3, -0.7, 1.1])
        q = np.array([0.4, -0.2, 0.7])
        comp = sc.eval_field([p1, p2, u], q)
        sep = (np.array(sc.eval_field([p1], q)["a"]) + np.array(sc.eval_field([p2], q)["a"])
               + np.array(u["a"]))
        self.assertTrue(comp["valid"])
        self.assertTrue(np.allclose(comp["a"], sep, rtol=1e-14, atol=1e-15))

    def test_eval_field_rejects_bad_primitive(self):
        res = sc.eval_field([{"type": "unknown"}], [0, 0, 0])
        self.assertFalse(res["valid"])


class TestNBody(unittest.TestCase):
    def test_pair_symmetry_and_momentum(self):
        rng = np.random.default_rng(7)
        pos = rng.uniform(-5, 5, size=(12, 3))
        m = rng.uniform(1, 5, size=12)
        a = sc.pair_accelerations(pos, m, 1.0)
        a_ind = sc.direct_accel_independent(pos, m, 1.0)
        self.assertLess(np.max(np.linalg.norm(a - a_ind, axis=1) /
                               np.maximum(np.linalg.norm(a, axis=1), 1e-30)), 1e-12)
        # sum m_i a_i == 0 by Newton's third law
        self.assertLess(np.linalg.norm((m[:, None] * a).sum(axis=0)), 1e-11)

    def test_barnes_hut_deterministic_and_finite(self):
        rng = np.random.default_rng(3)
        pos = rng.uniform(-5, 5, size=(32, 3))
        m = rng.uniform(1, 5, size=32)
        a1 = sc.barnes_hut_accel(pos, m, theta=0.5, G=1.0)
        a2 = sc.barnes_hut_accel(pos, m, theta=0.5, G=1.0)
        self.assertTrue(np.array_equal(a1, a2))
        self.assertTrue(np.all(np.isfinite(a1)))


class TestClock(unittest.TestCase):
    def test_piecewise_tau_and_freeze(self):
        segs = [(0, 1, 0.0), (1, 2, 0.1), (2, 3, 1.0), (3, 4, 5.0)]

        def r(T):
            for a, b, rr in segs:
                if a <= T < b:
                    return rr
            return segs[-1][2]
        tau = sc.integrate_rate(r, 0.0, 4.0, breakpoints=[0, 1, 2, 3, 4])
        self.assertAlmostEqual(tau, 6.1, places=9)

    def test_scheduler_equal_timestamp_order_and_snapshot(self):
        def build():
            s = sc.ClockScheduler(["A", "B"])
            s.set_rate("A", 1.0)
            s.set_rate("B", 0.5)
            s.schedule_event("A", 1.0, "a")
            s.schedule_event("B", 0.5, "b")
            return s
        s = build()
        for _ in range(100):
            s.advance(0.01)
        self.assertEqual([e["domain"] for e in s.fired], ["A", "B"])
        s2 = sc.ClockScheduler.from_snapshot(s.snapshot())
        self.assertEqual(sc.state_hash(s.snapshot()), sc.state_hash(s2.snapshot()))

    def test_frozen_domain_does_not_advance(self):
        s = sc.ClockScheduler(["F"])
        s.set_rate("F", 0.0)
        s.schedule_event("F", 0.0, "never")
        for _ in range(10):
            s.advance(0.1)
        self.assertEqual(s.domains["F"].tau, 0.0)
        self.assertEqual(s.fired, [])

    def test_advance_rejects_negative_dt_atomically(self):
        s = sc.ClockScheduler(["A"])
        h = sc.state_hash(s.snapshot())
        with self.assertRaises(sc.ValidationError):
            s.advance(-1.0)
        self.assertEqual(h, sc.state_hash(s.snapshot()))


class TestSpatial(unittest.TestCase):
    def test_portal_roundtrip_and_mirror_rejected(self):
        R = np.array([[0.0, -1.0, 0.0], [1.0, 0.0, 0.0], [0.0, 0.0, 1.0]])
        P = sc.PortalTransform(R, [5.0, 2.0, -1.0])
        x = np.array([1.2, -0.7, 2.3])
        v = np.array([3.0, -1.5, 2.0])
        self.assertTrue(np.allclose(P.inverse_position(P.map_position(x)), x, atol=1e-12))
        self.assertTrue(np.allclose(P.inverse_velocity(P.map_velocity(v)), v, atol=1e-12))
        with self.assertRaises(sc.ValidationError):
            sc.PortalTransform(np.diag([-1.0, 1.0, 1.0]) @ R, [0, 0, 0])
        with self.assertRaises(sc.ValidationError):
            sc.PortalTransform(R * 2.0, [0, 0, 0])

    def test_affine_chart_volume_and_degenerate(self):
        A = np.array([[2.0, 0.3, 0.0], [0.0, 1.5, 0.0], [0.0, 0.0, 0.5]])
        c = sc.AffineChart(A, [1.0, -2.0, 0.5])
        self.assertAlmostEqual(c.volume_scale, 1.5, places=12)
        self.assertAlmostEqual(c.map_density(2.7) * (1.5 * 1.0), 2.7, places=12)
        with self.assertRaises(sc.ValidationError):
            sc.AffineChart(np.array([[1.0, 2.0, 0.0], [2.0, 4.0, 0.0], [0.0, 0.0, 1.0]]), [0, 0, 0])

    def test_topology_transaction_atomic_and_stale(self):
        g = sc.TopologyGraph({"A": {"mass": 10.0}, "B": {"mass": 5.0}}, [("A", "B")])
        h = sc.state_hash(g.snapshot())
        with self.assertRaises(sc.ValidationError):
            g.apply_transaction([{"op": "cut", "edge": ["A", "B"]},
                                 {"op": "transfer", "from": "B", "to": "A", "mass": 99.0}],
                                expected_generation=1)
        self.assertEqual(h, sc.state_hash(g.snapshot()))
        g.apply_transaction([{"op": "cut", "edge": ["A", "B"]}], expected_generation=1)
        with self.assertRaises(sc.ValidationError):
            g.apply_transaction([{"op": "connect", "edge": ["A", "B"]}], expected_generation=1)


class TestLedger(unittest.TestCase):
    def test_deposit_ledger_exactly_once(self):
        led = sc.DepositLedger()
        self.assertTrue(led.deposit("e1", 1.0))
        self.assertFalse(led.deposit("e1", 1.0))
        self.assertEqual(led.double_deposits, 0)

    def test_capture_transfers_mass_and_energy(self):
        res = {"mass": 0.0, "energy_j": 0.0, "captured_count": 0}
        res2 = sc.capture_to_reservoir(2.0, 10.0, res)
        self.assertEqual(res2["mass"], 2.0)
        self.assertEqual(res2["energy_j"], 10.0)
        self.assertEqual(res2["captured_count"], 1)
        self.assertEqual(res["mass"], 0.0)  # original untouched (atomic)


if __name__ == "__main__":
    unittest.main()
