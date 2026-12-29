"""Independent unit/invariant tests for CHARACTER-PHYSICS-RD-1 offline models.

Run: python -B -m unittest discover -s tests -v
These tests assert analytic identities and negative mutations; they are not production tests.
"""

from __future__ import annotations

import math
import sys
import unittest
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent
if str(PKG / "tools") not in sys.path:
    sys.path.insert(0, str(PKG / "tools"))

import cp_model as M  # noqa: E402


class TestAnalyticOracles(unittest.TestCase):
    def test_pendulum_small_angle_matches_analytic(self):
        L, m = 0.8, 1.5
        th0, dt, T = 0.02, 1e-3, 5.0
        traj = M.simulate_pendulum(th0, 0.0, L, m, dt, T)
        w = math.sqrt(M.G0 / L)
        err = max(abs(th - th0 * math.cos(w * t)) for t, th, _ in traj)
        self.assertLess(err, 5e-4)

    def test_pendulum_energy_conserved(self):
        L, m = 0.8, 1.5
        traj = M.simulate_pendulum(1.2, 0.0, L, m, 1e-3, 5.0)
        e0 = M.pendulum_energy(1.2, 0.0, m, L)
        drift = max(abs(M.pendulum_energy(th, om, m, L) - e0) for _, th, om in traj)
        self.assertLess(drift / abs(e0), 1e-5)

    def test_double_pendulum_two_formulations_agree(self):
        p = {"m1": 1.2, "m2": 0.8, "l1": 0.45, "l2": 0.35, "g": M.G0}
        y0 = (1.1, 0.0, 0.4, 0.0)
        a = M.simulate_double(M.double_pendulum_rhs_closed, y0, p, 1e-3, 1.0)
        b = M.simulate_double(M.double_pendulum_rhs_lagrangian, y0, p, 1e-3, 1.0)
        err = max(max(abs(x[i] - y[i]) for i in range(4)) for x, y in zip(a, b))
        self.assertLess(err, 1e-9)

    def test_two_link_ik_reachable_and_clamped(self):
        l1, l2 = 0.4, 0.35
        for x, y in [(0.3, 0.2), (-0.2, 0.4), (0.6, 0.3), (0.1, -0.3)]:
            r = M.analytic_ik_2link(x, y, l1, l2)
            self.assertAlmostEqual(r["x_eff"], x, places=10)
            self.assertAlmostEqual(r["y_eff"], y, places=10)
        far = M.analytic_ik_2link(2.0, 0.0, l1, l2)
        self.assertTrue(far["clamped"])
        self.assertAlmostEqual(math.hypot(far["x_eff"], far["y_eff"]), l1 + l2, places=10)
        near = M.analytic_ik_2link(0.01, 0.0, l1, l2)
        self.assertTrue(near["clamped"])
        self.assertAlmostEqual(math.hypot(near["x_eff"], near["y_eff"]), abs(l1 - l2), places=10)

    def test_static_limb_gravity_torque(self):
        m1, m2, l1, l2 = 2.0, 1.5, 0.4, 0.35
        t1, t2 = -0.35, 0.6
        res = M.simulate_static_limb(t1, t2, m1, m2, l1, l2)
        ta1, ta2 = M.static_limb_torques(t1, t2, m1, m2, l1, l2)
        self.assertAlmostEqual(res["tau1_final"], ta1, places=6)
        self.assertAlmostEqual(res["tau2_final"], ta2, places=6)


class TestDynamicsInvariants(unittest.TestCase):
    def test_pd_impedance_scaling_is_mass_independent(self):
        L, wn, zeta, dt = 0.3, 20.0, 0.7, 1.0 / 60.0
        ref = None
        for m in [0.2, 1.0, 5.0, 20.0]:
            J = m * L * L
            r = M.simulate_pd_joint(0.5, 0.0, J, J * wn * wn, 2 * zeta * J * wn, dt, 2.0)
            self.assertFalse(r["diverged"])
            if ref is None:
                ref = r
            else:
                self.assertAlmostEqual(r["theta"], ref["theta"], places=9)
                self.assertAlmostEqual(r["omega"], ref["omega"], places=9)

    def test_pd_too_large_dt_unstable(self):
        J = 1.0 * 0.3 * 0.3
        r = M.simulate_pd_joint(0.5, 0.0, J, J * 400.0, 2 * 0.7 * J * 20.0, 0.25, 2.0)
        self.assertTrue(r["diverged"])

    def test_impact_momentum_energy_ledger(self):
        for e in [0.0, 0.2, 0.5, 1.0]:
            r = M.collision_1d(70.0, 15.0, 6.0, 0.0, e)
            self.assertLess(r["momentum_error"], 1e-9)
            self.assertLess(r["energy_change_error"], 1e-9)
        eq = M.collision_1d(70.0, 70.0, 6.0, 0.0, 1.0)
        self.assertAlmostEqual(eq["v1"], 0.0, places=12)
        self.assertAlmostEqual(eq["v2"], 6.0, places=12)

    def test_offcenter_impulse_momentum_energy(self):
        r = M.offcenter_impulse_ledger(70.0, 2.5, 0.6, 0.2, 50.0, 10.0, 1.2, -0.4, 0.5)
        self.assertLess(r["linear_momentum_error"], 1e-9)
        self.assertLess(r["angular_momentum_error"], 1e-9)
        self.assertLess(r["energy_ledger_error"], 1e-9)

    def test_transition_velocity_jump(self):
        good = M.transition_handoff(70.0, 0.37, 1.0 / 240.0, 0.1, naive_zero=False)
        naive = M.transition_handoff(70.0, 0.37, 1.0 / 240.0, 0.1, naive_zero=True)
        bad_pose = M.transition_handoff(70.0, 0.37, 1.0 / 240.0, 0.1, pose_capture_offset=0.1)
        self.assertLess(good["velocity_jump"], 1e-9)
        self.assertGreater(naive["velocity_jump"], 1.0)
        self.assertTrue(bad_pose["mutation_position_jump_detected"])
        rev = M.reverse_transition_handoff(70.0, 0.25, 1.0, 0.25, 0.4)
        self.assertLess(rev["visual_position_jump"], 1e-9)
        self.assertLess(rev["authoritative_momentum_change"], 1e-9)
        bad_rev_pose = M.reverse_transition_handoff(70.0, 0.25, 1.0, 0.4, 0.4, missing_pose_capture=True)
        bad_rev_imp = M.reverse_transition_handoff(70.0, 0.25, 1.0, 0.25, 0.4, inject_visual_impulse=5.0)
        self.assertTrue(bad_rev_pose["mutation_jump_detected"])
        self.assertTrue(bad_rev_imp["mutation_impulse_detected"])

    def test_missing_dash_source_and_kinematic_push_mutations(self):
        m10 = M.dash_without_source_ledger()
        self.assertGreater(m10["momentum_ledger_error"], 1e-9)
        kin = M.simulate_kinematic_push(20.0)
        self.assertGreater(kin["momentum_ledger_error"], 1.0)

    def test_local_gravity_and_dash_ledger(self):
        ug = M.verlet_uniform_gravity(70.0, M.G0, 1e-3, 2.0, 0.0, 10.0)
        self.assertLess(ug["momentum_error"], 1e-6)
        self.assertLess(ug["energy_relative_error"], 1e-6)
        tb = M.verlet_two_body_gravity(70.0, 50.0, 10.0, 1e-3, 2.0)
        self.assertLess(tb["com_momentum_drift"], 1e-9)
        self.assertLess(tb["relative_accel_error"], 1e-12)
        dash = M.dash_double_jump_ledger()
        self.assertEqual(dash["dashes_allowed"], 2)
        self.assertEqual(dash["air_jumps_allowed"], 2)
        self.assertEqual(dash["third_refused_count"], 2)
        self.assertEqual(dash["dash_momentum_error"], 0.0)
        self.assertFalse(dash["stamina_resource_present"])


class TestContactAndMutations(unittest.TestCase):
    def test_contact_rest_is_stable(self):
        for dt in [1.0 / 60.0, 1.0 / 120.0, 1.0 / 240.0]:
            c = M.simulate_contact_1d_tracked(dt=dt)
            self.assertLessEqual(c["max_penetration"], 1e-9)
            self.assertLess(c["resting_normal_relative_error"], 1e-6)
            self.assertLess(c["resting_speed_rms"], 1e-9)

    def test_swept_ccd_vs_naive_tunneling(self):
        speeds = [1.0 + 2.5 * i for i in range(40)]
        r = M.tunneling_run(speeds)
        self.assertEqual(r["swept_missed"], 0)
        self.assertGreaterEqual(r["naive_missed"], 10)

    def test_joint_limit_clamps_negative_mutation_does_not(self):
        lim = M.joint_limit_run(clamp=True)
        mut = M.joint_limit_run(clamp=False)
        self.assertLessEqual(lim["max_abs_theta"], math.pi / 2.0 + 1e-9)
        self.assertGreater(lim["limit_impulse"], 0.0)
        self.assertGreater(mut["max_abs_theta"], math.pi / 2.0 + 1e-3)

    def test_balance_recovers_negative_passive_falls(self):
        m, h = 75.0, 0.95
        I = m * h * h
        active = M.simulate_balance(m, h, M.G0, 25 * I, 9 * I, 300.0, 20.0, 1 / 240.0, 4.0)
        passive = M.simulate_balance(m, h, M.G0, 25 * I, 9 * I, 300.0, 20.0, 1 / 240.0, 4.0, passive=True)
        self.assertLess(active["final_abs_theta"], 0.01)
        self.assertGreater(passive["final_abs_theta"], 0.5)
        self.assertGreaterEqual(active["min_N"], 0.0)

    def test_wall_recovery(self):
        wall = M.wall_run()
        self.assertLessEqual(wall["max_penetration"], 1e-4)
        self.assertTrue(wall["contact_normal_positive"])
        self.assertTrue(wall["contact_threshold_ok"])
        self.assertLessEqual(wall["friction_ratio_max"], 0.9)
        self.assertGreaterEqual(wall["height_gain"], 0.2)
        self.assertLess(wall["preprojection_violation"], 1e-3)
        for th0 in [1.2, 1.4, math.pi / 2.0]:
            r = M.recovery_run(th0, 0.0)
            self.assertTrue(r["reached_standing"], r)
            self.assertEqual(r["max_penetration"], 0.0)
            p = M.recovery_run(th0, 0.0, passive=True)
            self.assertTrue(p["stays_lying"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
