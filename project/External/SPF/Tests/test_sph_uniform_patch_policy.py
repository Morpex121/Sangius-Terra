from __future__ import annotations

import copy
import json
import math
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.experiments import run_allowlisted_test  # noqa: E402
from spf.sph_uniform_patch_policy import (  # noqa: E402
    INVALID,
    INDETERMINATE,
    MIXED,
    NO_CONFLICT,
    PREDICTED,
    SEPARATE,
    SPEC_PATH,
    SUPPORTED,
    TRANSITION_ALLOWED,
    TRANSITION_INVARIANT,
    TRANSITION_MIXED,
    UNSUPPORTED_TRAJECTORY,
    brute_force_state_oracle,
    evaluate_interval,
    evaluate_state,
    evaluate_transition,
    resolution_class_of,
    run_uniform_patch_policy_suite,
)


def _particle(pid, pos, vel, H, mass=None, **extra):
    d = {"id": pid, "pos_m": pos, "vel_m_s": vel, "H_m": H}
    if mass is not None:
        d["mass_kg"] = mass
    d.update(extra)
    return d


def _independent_state_oracle(state):
    """Simple independent nested-pair brute-force oracle (no policy helper calls)."""
    parts = state["particles"]
    pairs = []
    for i in range(len(parts)):
        for j in range(i + 1, len(parts)):
            a, b = parts[i], parts[j]
            hi, hj = float(a["H_m"]), float(b["H_m"])
            if abs(hi - hj) <= 1e-9 * max(hi, hj):
                continue
            d = math.dist(a["pos_m"], b["pos_m"])
            if d < max(hi, hj):
                ids = sorted([a["id"], b["id"]], key=lambda x: (0, x) if isinstance(x, int) else (1, str(x)))
                pairs.append(ids)
    pairs.sort(key=lambda p: (str(p[0]), str(p[1])))
    if pairs:
        return "MIXED_RESOLUTION_UNSUPPORTED", pairs
    classes = []
    for p in parts:
        h = float(p["H_m"])
        if not any(abs(h - c) <= 1e-9 * max(h, c) for c in classes):
            classes.append(h)
    return ("SEPARATE_RESOLUTIONS_NO_OVERLAP" if len(classes) > 1 else "UNIFORM_INTERACTION_SUPPORTED"), []


def _independent_interval_min_distance(a, b, T):
    """Independent dense-grid + exact vertex minimization for constant velocities."""
    rx0 = a["pos_m"][0] - b["pos_m"][0]
    ry0 = a["pos_m"][1] - b["pos_m"][1]
    rz0 = a["pos_m"][2] - b["pos_m"][2]
    rvx = a["vel_m_s"][0] - b["vel_m_s"][0]
    rvy = a["vel_m_s"][1] - b["vel_m_s"][1]
    rvz = a["vel_m_s"][2] - b["vel_m_s"][2]
    vv = rvx * rvx + rvy * rvy + rvz * rvz
    if vv <= 1e-30:
        return math.sqrt(rx0 * rx0 + ry0 * ry0 + rz0 * rz0), 0.0
    tstar = -(rx0 * rvx + ry0 * rvy + rz0 * rvz) / vv
    t = min(max(tstar, 0.0), T)
    r = [rx0 + rvx * t, ry0 + rvy * t, rz0 + rvz * t]
    return math.sqrt(sum(x * x for x in r)), t


class SphUniformPatchPolicyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
        cls.result = run_uniform_patch_policy_suite()

    def test_spec_and_acceptance_matrix_predeclared(self) -> None:
        self.assertEqual(self.spec["gate"], "SPF-SPH-UNIFORM-PATCH-POLICY-1")
        self.assertTrue(self.spec["created_before_implementation"])
        self.assertEqual(self.spec["change_log"], [])
        ids = [x["id"] for x in self.spec["acceptance_matrix"]]
        expected = [
            "A_uniform_environment", "B_separate_resolutions_gap", "C_overlap_refused",
            "D_boundary_epsilon_order", "E_dynamic_approach", "F_crossing_inside_interval",
            "G_support_change_bounds", "H_patch_id_chain_centers", "I_transition_third_party_conflict",
            "J_allowed_split_merge_accounting", "K_determinism_permutation", "L_invalid_inputs_fail_closed",
            "M_sar_boundary", "N_regressions_preserved",
        ]
        self.assertEqual(ids, expected)
        self.assertEqual(self.spec["physical_model"]["support_convention"].count("NOT particle radius"), 1)
        self.assertEqual(self.spec["tolerances"]["support_boundary_abs_tol_m"], 0.0)
        self.assertEqual(self.spec["preserved_previous_results"]["CANDIDATE_ACCEPTANCE"], "NONE_ACCEPTED")
        self.assertEqual(self.spec["preserved_previous_results"]["MIXED_RESOLUTION_SUPPORT"], "MIXED_RESOLUTION_UNSUPPORTED")
        self.assertIn("NOT added to canonical SPF-SAR-2.0 enum", self.spec["local_statuses"]["note"])

    def test_full_suite_verified_statuses_and_oracles(self) -> None:
        r = self.result
        self.assertEqual(r["status"], "UNIFORM_PATCH_REFERENCE_POLICY_VERIFIED")
        self.assertEqual(r["UNIFORM_PATCH_REFERENCE_POLICY"], "VERIFIED")
        self.assertEqual(r["MIXED_RESOLUTION_SUPPORT"], "MIXED_RESOLUTION_UNSUPPORTED")
        self.assertEqual(r["CANDIDATE_ACCEPTANCE"], "NONE_ACCEPTED")
        self.assertEqual(r["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(r["PRODUCTION_SPH_STEPPING"], "OFF")
        self.assertEqual(r["ACTUATOR_GRANT"], "NONE_IN_THIS_GATE")
        self.assertFalse(r["automatic_actuator"])
        self.assertEqual(r["SAR_migration"], "PARTIAL")
        self.assertFalse(r["SAR_SCHEMA_MATCH"])
        self.assertTrue(all(r["checks"].values()), [k for k, v in r["checks"].items() if not v])
        self.assertTrue(all(r["oracle_checks"].values()), r["oracle_checks"])
        self.assertEqual(len(r["acceptance_matrix"]), 14)
        self.assertTrue(all(x["passed"] for x in r["acceptance_matrix"]))
        self.assertEqual(r["spec_sha256"], __import__("hashlib").sha256(SPEC_PATH.read_bytes()).hexdigest())
        audit = r["workspace_read_only_audit"]
        self.assertTrue(audit["Game"]["read_only"] and audit["SAR"]["read_only"])
        self.assertFalse(audit["Game"]["spf_modified"] or audit["SAR"]["spf_modified"])
        self.assertTrue(audit["Game"]["head"])
        self.assertTrue(audit["SAR"]["head"])
        json.dumps(r, allow_nan=False)

    def test_state_semantics_boundaries_and_independent_oracle(self) -> None:
        # resolution class derived from physical H, not patch/LOD
        cls_a = resolution_class_of(_particle("a", [0, 0, 0], [0, 0, 0], 0.03, patch_id="P1"))
        cls_b = resolution_class_of(_particle("b", [0, 0, 0], [0, 0, 0], 0.03, patch_id="P999", visual_lod=0))
        self.assertEqual(cls_a["class_id"], cls_b["class_id"])
        self.assertNotEqual(cls_a["class_id"], resolution_class_of(_particle("c", [0, 0, 0], [0, 0, 0], 0.06))["class_id"])
        # boundary exact / -eps / +eps / unequal H / argument order
        for d, expected in ((0.06, SEPARATE), (0.06 - 1e-9, MIXED), (0.06 + 1e-9, SEPARATE)):
            st = {"particles": [_particle("a", [0, 0, 0], [0, 0, 0], 0.03), _particle("b", [d, 0, 0], [0, 0, 0], 0.06)]}
            r1 = evaluate_state(st)
            r2 = evaluate_state({"particles": list(reversed(st["particles"]))})
            self.assertEqual(r1["status"], expected)
            self.assertEqual(r2["status"], expected)
        # same class overlapping allowed, mass/density difference does not change class
        same = {
            "particles": [
                _particle("a", [0, 0, 0], [0, 0, 0], 0.03, mass=0.001, density=500.0),
                _particle("b", [0.01, 0, 0], [0, 0, 0], 0.03, mass=0.027, density=1500.0),
            ]
        }
        self.assertEqual(evaluate_state(same)["status"], SUPPORTED)
        # overlap refusal contains no mixed physics values
        overlap = {"particles": [_particle("a", [0, 0, 0], [0, 0, 0], 0.03), _particle("b", [0.02, 0, 0], [0, 0, 0], 0.06)]}
        ro = evaluate_state(overlap)
        self.assertEqual(ro["status"], MIXED)
        self.assertIsNone(ro["physics_values"])
        self.assertEqual(ro["safe_for_automatic_adaptation"], False)
        # multi-conflict deterministic set vs independent oracle
        multi = {
            "particles": [
                _particle("A", [0.0, 0, 0], [0, 0, 0], 0.03, patch_id="patch_far_center"),
                _particle("B", [0.02, 0, 0], [0, 0, 0], 0.06, patch_id="patch_far_center"),
                _particle("C", [0.01, 0, 0], [0, 0, 0], 0.03, patch_id="other"),
                _particle("D", [5.0, 0, 0], [0, 0, 0], 0.06, patch_id="patch_far_center"),
            ]
        }
        rm = evaluate_state(multi)
        ind_status, ind_pairs = _independent_state_oracle(multi)
        self.assertEqual(rm["status"], ind_status)
        self.assertEqual([c["particles"] for c in rm["conflicts"]], ind_pairs)
        self.assertEqual(rm["affected_ids"], ["A", "B", "C"])
        self.assertEqual(rm["status"], evaluate_state({"particles": list(reversed(multi["particles"]))})["status"])

    def test_interval_forecast_exact_crossing_and_fail_closed(self) -> None:
        # safe start, invalid end
        st = {"particles": [_particle("a", [0, 0, 0], [1, 0, 0], 0.03), _particle("b", [0.1, 0, 0], [0, 0, 0], 0.06)]}
        long = evaluate_interval(st, 0.1)
        short = evaluate_interval(st, 0.02)
        self.assertEqual(long["status"], PREDICTED)
        self.assertEqual(short["status"], NO_CONFLICT)
        self.assertAlmostEqual(long["conflicts"][0]["first_conflict_time_s"], 0.04, places=6)
        # crossing with safe endpoints: start d=0.4, end d=0.1, min 0 inside; H=0.06 enters at t=0.34
        cross = {"particles": [_particle("a", [-0.2, 0, 0], [1, 0, 0], 0.03), _particle("b", [0.2, 0, 0], [0, 0, 0], 0.06)]}
        rc = evaluate_interval(cross, 0.5)
        self.assertEqual(rc["status"], PREDICTED)
        self.assertAlmostEqual(rc["conflicts"][0]["first_conflict_time_s"], 0.34, places=6)
        # independent minimum distance & non-crossing control
        dmin, tmin = _independent_interval_min_distance(cross["particles"][0], cross["particles"][1], 0.5)
        self.assertLess(dmin, 0.06)
        self.assertAlmostEqual(tmin, 0.4, places=9)
        control = {"particles": [_particle("a", [-0.2, 0, 0], [1, 0, 0], 0.03), _particle("b", [0.2, 0.1, 0], [0, 0, 0], 0.06)]}
        self.assertEqual(evaluate_interval(control, 0.5)["status"], NO_CONFLICT)
        zero_rel = {"particles": [_particle("a", [0, 0, 0], [0.5, 0, 0], 0.03), _particle("b", [0.1, 0, 0], [0.5, 0, 0], 0.06)]}
        self.assertEqual(evaluate_interval(zero_rel, 1.0)["status"], NO_CONFLICT)
        # H changes: no motion and joint motion (conservative upper bound)
        h_change = {"particles": [_particle("a", [0, 0, 0], [0, 0, 0], 0.02, H_end_m=0.08), _particle("b", [0.05, 0, 0], [0, 0, 0], 0.03)]}
        self.assertEqual(evaluate_interval(h_change, 0.1)["status"], PREDICTED)
        h_joint = {"particles": [_particle("a", [0, 0, 0], [1, 0, 0], 0.02, H_end_m=0.08), _particle("b", [0.15, 0, 0], [0, 0, 0], 0.03)]}
        self.assertEqual(evaluate_interval(h_joint, 0.1)["status"], PREDICTED)
        # insufficient bounds / missing velocity / unsupported acceleration/trajectory -> fail closed
        unknown_h = {"particles": [_particle("a", [0, 0, 0], [0, 0, 0], 0.03, H_change_may_occur=True), _particle("b", [0.1, 0, 0], [0, 0, 0], 0.06)]}
        self.assertEqual(evaluate_interval(unknown_h, 0.1)["status"], INDETERMINATE)
        no_vel = {"particles": [_particle("a", [0, 0, 0], None, 0.03), _particle("b", [0.1, 0, 0], None, 0.06)]}
        for p in no_vel["particles"]:
            p.pop("vel_m_s")
        self.assertEqual(evaluate_interval(no_vel, 0.1)["status"], INDETERMINATE)
        accel = {"particles": [_particle("a", [0, 0, 0], [0, 0, 0], 0.03, acceleration_m_s2=[1, 0, 0]), _particle("b", [0.1, 0, 0], [0, 0, 0], 0.06)]}
        self.assertEqual(evaluate_interval(accel, 0.1)["status"], UNSUPPORTED_TRAJECTORY)
        bad_traj = {"particles": [_particle("a", [0, 0, 0], [0, 0, 0], 0.03, trajectory_model="ballistic"), _particle("b", [0.1, 0, 0], [0, 0, 0], 0.06)]}
        self.assertEqual(evaluate_interval(bad_traj, 0.1)["status"], UNSUPPORTED_TRAJECTORY)

    def test_transition_atomic_invariants_split_merge_and_determinism(self) -> None:
        # third-party conflict refusal atomic and original unchanged
        state_i = {"particles": [_particle("p1", [0, 0, 0], [0, 0, 0], 0.03, 0.027), _particle("p3", [0.05, 0, 0], [0, 0, 0], 0.03, 0.008)]}
        before_i = copy.deepcopy(state_i)
        prop_i = {"operation_id": "op_i", "operations": [{"kind": "CHANGE_SUPPORT", "particle_id": "p1", "new_H_m": 0.06}]}
        res_i = evaluate_transition(state_i, prop_i)
        self.assertEqual(res_i["status"], TRANSITION_MIXED)
        self.assertEqual(res_i["conflicts"][0]["particles"], ["p1", "p3"])
        self.assertFalse(res_i["input_mutated"])
        self.assertEqual(state_i, before_i)
        # simultaneous multiple changes conflicting with each other refused atomically
        state_sim = {"particles": [_particle("p1", [0, 0, 0], [0, 0, 0], 0.03, 0.027), _particle("p2", [0.05, 0, 0], [0, 0, 0], 0.03, 0.027)]}
        before_sim = copy.deepcopy(state_sim)
        prop_sim = {"operation_id": "op_sim", "operations": [
            {"kind": "CHANGE_SUPPORT", "particle_id": "p1", "new_H_m": 0.06},
            {"kind": "CHANGE_SUPPORT", "particle_id": "p2", "new_H_m": 0.09},
        ]}
        res_sim = evaluate_transition(state_sim, prop_sim)
        self.assertEqual(res_sim["status"], TRANSITION_MIXED)
        self.assertEqual(state_sim, before_sim)
        # invariant violation refusal atomic
        bad_split = {"operation_id": "bad", "operations": [{"kind": "SPLIT", "source_id": "p1", "children": [
            _particle("c1", [0, 0, 0], [0, 0, 0], 0.03, 0.010)
        ]}]}
        state_bad = {"particles": [_particle("p1", [0, 0, 0], [0, 0, 0], 0.06, 0.027)]}
        before_bad = copy.deepcopy(state_bad)
        res_bad = evaluate_transition(state_bad, bad_split)
        self.assertEqual(res_bad["status"], TRANSITION_INVARIANT)
        self.assertEqual(state_bad, before_bad)
        # allowed split/merge exact M/P/L, separate energy/pressure jump, compensation 0, no safe-adaptation label
        x0 = [0.5, -0.3, 0.8]
        v0 = [0.2, -0.1, 0.3]
        coarse = _particle("coarse", x0, v0, 0.06, 0.027)
        offsets = [[sx * 0.0075, sy * 0.0075, sz * 0.0075] for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)]
        children = [_particle(f"f{k}", [x0[0] + o[0], x0[1] + o[1], x0[2] + o[2]], v0, 0.03, 0.003375) for k, o in enumerate(offsets)]
        state_j = {"particles": [coarse], "origin_m": [0.0, 0.0, 0.0]}
        before_j = copy.deepcopy(state_j)
        res_j = evaluate_transition(state_j, {"operation_id": "split_j", "operations": [{"kind": "SPLIT", "source_id": "coarse", "children": children}]})
        self.assertEqual(res_j["status"], TRANSITION_ALLOWED)
        self.assertEqual(res_j["operation_invariants"]["status"], "PRESERVED")
        for key in ("mass_error_kg", "linear_momentum_error_kg_m_s", "angular_momentum_error_kg_m2_s"):
            self.assertLessEqual(res_j["operation_invariants"]["global"][key], 1e-12)
        en = res_j["energy_accounting"]
        self.assertEqual(en["compensation_J"], 0.0)
        self.assertLessEqual(en["energy_ledger_error_J"], 1e-12)
        self.assertNotEqual(en["delta_U_J"], 0.0)
        self.assertNotEqual(en["pressure_energy_jump_Pa"], 0.0)
        self.assertEqual(en["thermal_energy"], "NOT_MODELED")
        self.assertEqual(en["physical_cutting_work"], "NOT_MODELED")
        self.assertFalse(res_j["safe_for_automatic_adaptation"])
        self.assertEqual(res_j["physical_acceptability"], "NOT_ESTABLISHED_BY_MECHANICAL_REFERENCE_SCOPE")
        self.assertFalse(res_j["canonical_sar_payload_created"])
        self.assertEqual(state_j, before_j)
        res_merge = evaluate_transition(
            {"particles": children, "origin_m": [0.0, 0.0, 0.0]},
            {"operation_id": "merge_j", "operations": [{"kind": "MERGE", "source_ids": [c["id"] for c in children], "child": coarse}]},
        )
        self.assertEqual(res_merge["status"], TRANSITION_ALLOWED)
        self.assertFalse(res_merge["safe_for_automatic_adaptation"])
        # repeated runs deterministic and input permutations give same conflict set order
        multi = {"particles": [
            _particle("A", [0, 0, 0], [0, 0, 0], 0.03),
            _particle("B", [0.02, 0, 0], [0, 0, 0], 0.06),
            _particle("C", [0.01, 0, 0], [0, 0, 0], 0.03),
        ]}
        r1 = evaluate_state(multi)
        r2 = evaluate_state(multi)
        r3 = evaluate_state({"particles": list(reversed(multi["particles"]))})
        self.assertEqual(r1, r2)
        self.assertEqual([c["particles"] for c in r1["conflicts"]], [c["particles"] for c in r3["conflicts"]])
        self.assertEqual([c["particles"] for c in r1["conflicts"]], [["A", "B"], ["B", "C"]])

    def test_invalid_inputs_fail_closed_never_pass(self) -> None:
        cases = [
            {"particles": [_particle("a", [0, 0, 0], [0, 0, 0], 0.0)]},
            {"particles": [_particle("a", [0, 0, 0], [0, 0, 0], -0.03)]},
            {"particles": [_particle("a", [0, 0, 0], [0, 0, 0], float("nan"))]},
            {"particles": [_particle("a", [0, 0, 0], [0, 0, 0], float("inf"))]},
            {"particles": [_particle("a", [0, 0, 0], [0, 0, 0], 0.03), _particle("a", [0.1, 0, 0], [0, 0, 0], 0.03)]},
            {"particles": [_particle("", [0, 0, 0], [0, 0, 0], 0.03)]},
            {"particles": [_particle("a", [float("nan"), 0, 0], [0, 0, 0], 0.03)]},
            {"particles": [_particle("a", [0, 0, 0], [0, 0, 0], 0.03, kernel_model="unknown_kernel")]},
            {"particles": [_particle("a", [0, 0, 0], [0, 0, 0], 0.03, mass_kg=-1)]},
            {"particles": []},
        ]
        for st in cases:
            r = evaluate_state(st)
            self.assertEqual(r["status"], INVALID)
            self.assertNotEqual(r["status"], SUPPORTED)
        self.assertEqual(evaluate_interval({"particles": [_particle("a", [0, 0, 0], [0, 0, 0], 0.03)]}, -1.0)["status"], INVALID)
        self.assertEqual(evaluate_interval({"particles": [_particle("a", [0, 0, 0], [0, 0, 0], 0.03)]}, float("nan"))["status"], INVALID)

    def test_sar_boundary_and_regressions(self) -> None:
        packet = json.loads((ROOT / "Integration/SAR/spf-sar-migration-packet.json").read_text(encoding="utf-8"))
        schema_path = ROOT / "Integration/SAR/spf-sar-contract.v2.schema.json"
        import hashlib
        self.assertEqual(packet["spf_artifacts"]["v2_schema"]["sha256"], hashlib.sha256(schema_path.read_bytes()).hexdigest())
        self.assertEqual(packet["status"], "PARTIAL")
        self.assertFalse(packet["sar_schema_match"])
        self.assertFalse(packet["runtime_integration"])
        self.assertEqual(packet["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(packet["automatic_actuator"])
        schema_text = schema_path.read_text(encoding="utf-8")
        for status in (SUPPORTED, SEPARATE, PREDICTED, INDETERMINATE, UNSUPPORTED_TRAJECTORY, TRANSITION_ALLOWED):
            self.assertNotIn(status, schema_text)
        # local result is not a canonical SAR payload; cost NOT_MEASURED is null/UNKNOWN
        r = evaluate_state({"particles": [_particle("a", [0, 0, 0], [0, 0, 0], 0.03)]})
        self.assertFalse(r["canonical_sar_payload_created"])
        self.assertEqual(r["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(r["automatic_actuator"])
        self.assertEqual(r["cost_measurement"]["status"], "NOT_MEASURED")
        self.assertIsNone(r["cost_measurement"]["value"])
        self.assertEqual(r["cost_measurement"]["environment"], "UNKNOWN")
        # prior mixed-resolution statuses preserved, C1 remains FAIL, production off, known-red preserved
        mixed_ev = json.loads((ROOT / "Evidence/sph-mixed-resolution.json").read_text(encoding="utf-8"))
        self.assertEqual(mixed_ev["mixed_resolution_support"], "MIXED_RESOLUTION_UNSUPPORTED")
        self.assertEqual(mixed_ev["production_integration"], "NOT_STARTED_OFF")
        self.assertIsNone(mixed_ev["candidate_acceptance"]["selected_candidate"])
        self.assertEqual(mixed_ev["candidate_quality_status"]["C1_symmetric_pair_support_conservative"]["quality_status"], "FAIL")
        self.assertEqual(mixed_ev["candidate_quality_status"]["C2_uniform_patch_policy_fixed_h"]["quality_status"], "PASS_UNIFORM_SCOPE_ONLY_MIXED_REFUSED")
        known = json.loads((ROOT / "Data/Knowledge/known_issues.json").read_text(encoding="utf-8"))
        issues = {i["id"]: i for i in known["issues"]}
        self.assertEqual(issues["SPH-PRESSURE-SI-1"]["status"], "BLOCKED")
        self.assertEqual(issues["SPH-SLEEP-CRITERION"]["status"], "KNOWN_RED")
        self.assertEqual(issues["SPH-RESOLUTION-CONSISTENCY-1"]["status"], "OPEN")

    def test_allowlisted_suite_and_mcp_enum_additive(self) -> None:
        res = run_allowlisted_test("sph_uniform_patch_policy")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["UNIFORM_PATCH_REFERENCE_POLICY"], "VERIFIED")
        self.assertEqual(check["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(check["PRODUCTION_SPH_STEPPING"], "OFF")
        self.assertEqual(check["ACTUATOR_GRANT"], "NONE_IN_THIS_GATE")
        self.assertFalse(check["automatic_actuator"])
        server_text = (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8")
        self.assertIn("sph_uniform_patch_policy", server_text)
        self.assertEqual(server_text.count("sph_uniform_patch_policy"), 2)
        oracle = brute_force_state_oracle({"particles": [
            _particle("A", [0, 0, 0], [0, 0, 0], 0.03),
            _particle("B", [0.02, 0, 0], [0, 0, 0], 0.06),
        ]})
        self.assertEqual(oracle["status"], MIXED)


if __name__ == "__main__":
    unittest.main()
