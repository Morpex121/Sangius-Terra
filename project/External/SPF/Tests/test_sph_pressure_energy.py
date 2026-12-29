from __future__ import annotations

import json
import math
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.experiments import run_allowlisted_test  # noqa: E402
from spf.integration_audits import sar_compatibility_audit, thermal_bridge_audit  # noqa: E402
from spf.knowledge import known_issues_data  # noqa: E402
from spf.sph_pressure_energy import (  # noqa: E402
    Particle,
    SphEos,
    SphRefusal,
    SphSystem,
    cfl_limit,
    evaluate_pressure_forces,
    finite_difference_energy_gradient,
    instantaneous_power_residual,
    integrate_cfl,
    poly6_grad,
    poly6_w,
    update_density_pressure,
)
from spf.sph_pressure_energy_suite import (  # noqa: E402
    load_pressure_energy_cases,
    run_sph_pressure_energy_suite,
)


def _norm(v: list[float]) -> float:
    return math.sqrt(sum(x * x for x in v))


class SphPressureEnergyMathTests(unittest.TestCase):
    def test_eos_barotropic_energy_derivative_and_sound_speed(self) -> None:
        eos = SphEos()
        self.assertEqual(eos.specific_internal_energy(eos.rho0_kg_m3), 0.0)
        self.assertEqual(eos.pressure(eos.rho0_kg_m3), 0.0)
        for rho in (900.0, 950.0, 1000.0, 1050.0, 1100.0):
            h = 1.0e-4
            du = (eos.specific_internal_energy(rho + h) - eos.specific_internal_energy(rho - h)) / (2.0 * h)
            expected = eos.pressure(rho) / (rho * rho)
            self.assertAlmostEqual(du, expected, delta=max(1.0e-12, abs(expected) * 1.0e-8))
            dp = (eos.pressure(rho + h) - eos.pressure(rho - h)) / (2.0 * h)
            self.assertAlmostEqual(eos.dp_drho(rho), dp, delta=max(1.0e-6, abs(dp) * 1.0e-8))
            self.assertAlmostEqual(eos.sound_speed(rho) ** 2, eos.dp_drho(rho), delta=1.0e-12)
        # Negative pressure is a valid diagnostic value, not clamped to zero.
        self.assertLess(eos.pressure(900.0), 0.0)

    def test_poly6_kernel_normalization_and_gradient(self) -> None:
        h = 0.04
        # Radial Simpson quadrature of 4*pi*int r^2 W(r,h) dr over [0,h].
        n = 4000
        dr = h / n
        total = 0.0
        prev = 0.0
        for i in range(1, n + 1):
            r = i * dr
            w = poly6_w(r if i < n else r, h) if i < n else 0.0
            val = 4.0 * math.pi * r * r * w
            total += (prev + val) * 0.5 * dr
            prev = val
        self.assertAlmostEqual(total, 1.0, delta=5.0e-3)
        # Analytic gradient matches central finite difference of W for r>0.
        r0 = 0.017
        eps = 1.0e-6
        d = [r0, 0.0, 0.0]
        g = poly6_grad(d, h)
        fd_x = (poly6_w(r0 + eps, h) - poly6_w(r0 - eps, h)) / (2.0 * eps)
        self.assertLessEqual(abs(g[0] - fd_x), 1.0e-6 * max(abs(g[0]), abs(fd_x), 1.0))
        self.assertAlmostEqual(g[1], 0.0, delta=1.0e-30)
        self.assertEqual(poly6_grad([0.0, 0.0, 0.0], h), [0.0, 0.0, 0.0])
        self.assertEqual(poly6_grad([h + 1.0e-6, 0.0, 0.0], h), [0.0, 0.0, 0.0])

    def test_pair_force_energy_identities_and_only_larger_support(self) -> None:
        # Mixed radius/mass pair: antisymmetry, centrality and instantaneous power identity.
        system = SphSystem([
            Particle(1, [0.0, 0.0, 0.0], [0.1, 0.02, 0.0], 0.008, 0.02),
            Particle(2, [0.02, 0.0, 0.0], [-0.05, 0.03, 0.0], 0.027, 0.03),
        ])
        f_c = evaluate_pressure_forces(system.clone(), "consistent")
        self.assertLessEqual(_norm([f_c[0][k] + f_c[1][k] for k in range(3)]), 1.0e-12)
        cross = [
            f_c[0][1] * 0.0 - f_c[0][2] * 0.0,
            f_c[0][2] * (-0.02) - f_c[0][0] * 0.0,
            f_c[0][0] * 0.0 - f_c[0][1] * (-0.02),
        ]
        self.assertLessEqual(_norm(cross), 1.0e-12)
        p_c = instantaneous_power_residual(system.clone(), "consistent")
        self.assertLessEqual(abs(p_c["instantaneous_power_residual_W"]), 1.0e-12)
        p_l = instantaneous_power_residual(system.clone(), "legacy")
        self.assertGreater(p_l["normalized_residual"], 1.0e-3)
        fd_c = finite_difference_energy_gradient(system.clone(), "consistent", 1.0e-6)
        fd_l = finite_difference_energy_gradient(system.clone(), "legacy", 1.0e-6)
        self.assertLessEqual(fd_c["max_relative_error"], 1.0e-6)
        self.assertGreaterEqual(fd_l["max_relative_error"], 0.05)

        # Only-larger-support pair: separation 0.03 in H1=0.04 support, outside H2=0.024.
        only = SphSystem([
            Particle(1, [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], 0.008, 0.02),
            Particle(2, [0.03, 0.0, 0.0], [0.0, 0.0, 0.0], 0.004, 0.012),
        ])
        update_density_pressure(only)
        p1, p2 = only.particles
        self.assertGreaterEqual(only.work["density_pair_hits"], 1)
        f_only = evaluate_pressure_forces(only.clone(), "consistent")
        d = [-0.03, 0.0, 0.0]
        g = poly6_grad(d, p1.h_m)
        manual = [-p1.mass_kg * p2.mass_kg * (p2.pressure_Pa / p2.density_kg_m3 ** 2) * g[k] for k in range(3)]
        self.assertLessEqual(_norm([f_only[0][k] - manual[k] for k in range(3)]), 1.0e-12)

    def test_deterministic_repeated_evaluation(self) -> None:
        system = SphSystem([
            Particle(1, [0.0, 0.0, 0.0], [0.01, 0.0, 0.0], 0.008, 0.02),
            Particle(2, [0.012, 0.0, 0.0], [0.0, 0.0, 0.0], 0.008, 0.02),
            Particle(3, [0.0, 0.013, 0.0], [-0.01, 0.02, 0.0], 0.011, 0.022),
        ])
        r1 = instantaneous_power_residual(system.clone(), "consistent")
        r2 = instantaneous_power_residual(system.clone(), "consistent")
        f1 = evaluate_pressure_forces(system.clone(), "consistent")
        f2 = evaluate_pressure_forces(system.clone(), "consistent")
        self.assertEqual(r1, r2)
        self.assertEqual(f1, f2)
        self.assertEqual(system.work["steps"], 0)

    def test_validity_domain_and_work_refusal(self) -> None:
        eos = SphEos()
        with self.assertRaises(SphRefusal) as ctx:
            eos.pressure(1.0e-9)
        self.assertEqual(ctx.exception.code, "DENSITY_OUT_OF_DOMAIN")
        with self.assertRaises(SphRefusal) as ctx2:
            update_density_pressure(SphSystem([
                Particle(1, [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], 0.008, 0.015),
                Particle(2, [1.0e-10, 0.0, 0.0], [0.0, 0.0, 0.0], 0.008, 0.015),
            ]))
        self.assertEqual(ctx2.exception.code, "REFUSED_NEAR_COINCIDENT_PARTICLES")
        with self.assertRaises(SphRefusal) as ctx3:
            update_density_pressure(SphSystem([
                Particle(1, [float("nan"), 0.0, 0.0], [0.0, 0.0, 0.0], 0.008, 0.015),
            ]))
        self.assertEqual(ctx3.exception.code, "INVALID_INPUT")
        # Explicit CFL work-budget refusal carries remaining time and counters.
        system = SphSystem([
            Particle(1, [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], eos.rho0_kg_m3 * 0.015 ** 3, 0.015),
            Particle(2, [0.014, 0.0, 0.0], [0.0, 0.0, 0.0], eos.rho0_kg_m3 * 0.015 ** 3, 0.015),
            Particle(3, [0.0, 0.014, 0.0], [0.0, 0.0, 0.0], eos.rho0_kg_m3 * 0.015 ** 3, 0.015),
        ])
        with self.assertRaises(SphRefusal) as ctx4:
            integrate_cfl(system, 0.01, max_substeps=100, max_pair_work=1)
        self.assertEqual(ctx4.exception.code, "CFL_WORK_EXHAUSTED")
        self.assertGreater(ctx4.exception.details.get("remaining_s", 0.0), 0.0)
        lim = cfl_limit(system, "consistent")
        self.assertGreater(lim["dt_limit_s"], 0.0)
        self.assertEqual(system.work["steps"], 0)

        # Wrapper keeps contract status BLOCKED while adding research-only reference contract.
        contracts = json.loads((ROOT / "Data" / "Knowledge" / "contracts.json").read_text(encoding="utf-8"))["contracts"]
        self.assertEqual(contracts["sph_pressure"]["status"], "HISTORICAL_RESEARCH_BLOCKED")
        self.assertEqual(contracts["sph_pressure"]["production_stepping"], "DISABLED")
        self.assertIn("sph_pressure_energy_reference", contracts)
        self.assertEqual(contracts["sph_pressure_energy_reference"]["classification"], "RESEARCH_ONLY")


class SphPressureEnergySuiteTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.result = run_sph_pressure_energy_suite()

    def test_corpus_declares_ten_cases_with_tolerances_and_failure_modes(self) -> None:
        corpus = load_pressure_energy_cases()
        self.assertEqual(corpus["gate"], "SPF-SPH-PRESSURE-ENERGY-REFERENCE-1")
        self.assertEqual(corpus["classification"], "RESEARCH_ONLY")
        self.assertEqual(corpus["production_sph_stepping"], "OFF")
        ids = [c["id"] for c in corpus["cases"]]
        self.assertEqual(len(ids), 10)
        self.assertEqual([cid[0] for cid in ids], list("ABCDEFGHIJ"))
        for case in corpus["cases"]:
            self.assertTrue(case.get("initial_state"), case["id"])
            self.assertTrue(case.get("tolerances"), case["id"])
            self.assertTrue(case.get("expected_failure_modes"), case["id"])
            self.assertTrue(case.get("rationale"), case["id"])

    def test_all_ten_cases_pass_and_preserve_blockers(self) -> None:
        r = self.result
        self.assertEqual(r["status"], "PASS", [c for c in r["cases"] if c["status"] != "PASS"])
        self.assertEqual(r["classification"], "RESEARCH_ONLY")
        self.assertEqual(r["case_count"], 10)
        self.assertEqual(r["passed"], 10)
        self.assertEqual(r["failed"], 0)
        self.assertEqual(r["production_sph_stepping"], "OFF")
        self.assertFalse(r["code_changes_to_production_sph"])
        self.assertEqual(r["clears_blockers"], [])
        for blocker in ("SPH-PRESSURE-SI-1", "SPH-PRESSURE-ENERGY-1", "SPH-CFL-INSUFFICIENT", "SPH-RESOLUTION-CONSISTENCY-1"):
            self.assertIn(blocker, r["blockers_preserved"])
        for case in r["cases"]:
            self.assertEqual(case["status"], "PASS", case["id"])
            self.assertTrue(all(case["checks"].values()), case["id"])
            self.assertTrue(case["research_only"])
            self.assertTrue(case["oracle"])
            self.assertTrue(case["scope"])
        # Strict JSON serialization (no NaN/Inf).
        json.dumps(r, allow_nan=False)

    def test_measured_highlights_not_claimed(self) -> None:
        by_id = {c["id"]: c for c in self.result["cases"]}
        a = by_id["A_two_particle_force_energy"]["metrics"]
        self.assertLessEqual(a["patch_fd_candidate_finest_rel"], 1.0e-6)
        self.assertGreaterEqual(a["patch_fd_candidate_convergence_ratio"], 2.5)
        self.assertGreaterEqual(a["patch_fd_legacy_finest_rel"], 0.05)
        self.assertGreater(a["mixed_fd_legacy_rel"], a["mixed_fd_consistent_rel"])

        c = by_id["C_compressed_acoustic_lattice"]["metrics"]
        self.assertGreaterEqual(c["candidate_convergence_ratio"], 2.5)
        self.assertLessEqual(c["candidate_finest_energy_error_J"], 1.0e-5)
        self.assertLessEqual(c["candidate_power_normalized_max"], 1.0e-10)
        self.assertGreaterEqual(c["legacy_power_normalized_min"], 1.0e-6)
        self.assertGreater(c["acoustic_pressure_range_Pa"], 100.0)

        d = by_id["D_mixed_resolution_interface"]["metrics"]
        self.assertGreater(d["interface_density_jump_over_rho0"], 0.10)
        self.assertGreater(d["interface_pressure_diff_over_B"], 1.0)
        self.assertIn("NOT achieved", d["note"])

        e = by_id["E_closed_free_expansion"]["metrics"]
        self.assertGreaterEqual(e["candidate_convergence_ratio"], 2.5)
        self.assertLessEqual(e["candidate_finest_energy_error_J"], 5.0e-6)
        self.assertGreaterEqual(e["legacy_finest_energy_error_J"], 1.0e-4)
        self.assertLessEqual(e["candidate_momentum_drift_max"], 1.0e-12)
        self.assertLessEqual(e["candidate_angular_drift_max"], 1.0e-12)

        f = by_id["F_hydrostatic_column_reduced"]["metrics"]
        self.assertLessEqual(f["ledger_relative_residual"], 0.01)
        self.assertGreater(f["bottom_pressure_avg_Pa"], f["top_pressure_avg_Pa"])
        self.assertGreater(f["bottom_density_avg_kg_m3"], f["top_density_avg_kg_m3"])

        g = by_id["G_dam_break_reduced_block"]["metrics"]
        self.assertGreaterEqual(g["convergence_ratio"], 2.5)
        self.assertLessEqual(g["finest_energy_error_J"], 5.0e-5)
        self.assertFalse(g["wall_plane_crossing_detected"])
        self.assertIn("NOT a quantitative", g["note"])

        h = by_id["H_solid_boundary_contact"]["metrics"]
        self.assertTrue(all(s["pass"] for s in h["scenarios"].values()))
        self.assertLessEqual(h["max_energy_ledger_abs_error_J"], 1.0e-12)
        self.assertLessEqual(h["max_dt_spread_abs"], 1.0e-12)

        i = by_id["I_cfl_scheduler"]["metrics"]
        self.assertLessEqual(i["local_vs_maxh_ratio"], 0.8)
        self.assertLessEqual(i["compressed_limit_ratio"], 0.7)
        self.assertEqual(i["refusal_pair_work"]["code"], "CFL_WORK_EXHAUSTED")
        self.assertGreater(i["refusal_remaining_s"], 0.0)

        j = by_id["J_validity_and_refusal"]["metrics"]
        self.assertGreater(j["expanded_negative_pressure_particles"], 0)
        self.assertEqual(j["expanded_pressure_formula_max_abs_error_Pa"], 0.0)
        self.assertEqual(j["near_coincident_code"], "REFUSED_NEAR_COINCIDENT_PARTICLES")
        self.assertEqual(j["tiny_mass_density_code"], "DENSITY_OUT_OF_DOMAIN")
        self.assertGreaterEqual(j["work_counter_total"], 1)

    def test_allowlisted_suite_is_research_only_and_mcp_enum_updated(self) -> None:
        res = run_allowlisted_test("sph_pressure_energy")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["case_count"], 10)
        self.assertEqual(check["passed_cases"], 10)
        self.assertEqual(check["classification"], "RESEARCH_ONLY")
        self.assertEqual(check["production_sph_stepping"], "OFF")
        self.assertEqual(check["clears_blockers"], [])
        self.assertIn("SPH-PRESSURE-SI-1", check["blockers_preserved"])
        server_text = (ROOT / "MCP" / "Server" / "server.py").read_text(encoding="utf-8")
        self.assertIn("sph_pressure_energy", server_text)
        self.assertEqual(server_text.count("sph_pressure_energy"), 2)


class IntegrationAuditTests(unittest.TestCase):
    def test_thermal_bridge_audit_readonly_findings(self) -> None:
        audit = thermal_bridge_audit()
        self.assertEqual(audit["status"], "PASS", audit.get("checks"))
        self.assertTrue(audit["checks"]["seven_staged_entries_verified"])
        self.assertEqual(audit["staging"]["entry_count"], 7)
        self.assertTrue(all(e["match"] for e in audit["staging"]["verified_entries"]))
        self.assertEqual(audit["staging"]["sync_check_returncode"], 0)
        self.assertTrue(audit["drift_enforcement"]["wrapper_runs_sync_check"])
        self.assertTrue(audit["drift_enforcement"]["check_before_ubt"])
        self.assertFalse(audit["drift_enforcement"]["runtime_build_cs_has_prebuild_hash_check"])
        self.assertTrue(audit["drift_enforcement"]["direct_ubt_bypasses_check"])
        self.assertEqual(audit["material_revision_and_solver"]["checksum_algorithm"], "fnv1a64")
        self.assertEqual(audit["material_revision_and_solver"]["revision_format"], "source_commit:catalog_row")
        self.assertFalse(audit["material_revision_and_solver"]["revision_includes_catalog_content_hash"])
        self.assertFalse(audit["material_revision_and_solver"]["fnv1a64_is_cryptographic"])
        self.assertIn("THERMAL-BRIDGE-DIRECT-UBT-BYPASS", audit["known_issue_ids"])
        self.assertIn("THERMAL-REVISION-HASH-LIMITATION", audit["known_issue_ids"])

    def test_sar_compatibility_audit_readonly_invariants(self) -> None:
        audit = sar_compatibility_audit()
        self.assertEqual(audit["status"], "PASS", audit.get("checks"))
        self.assertFalse(audit["sar_modified"])
        self.assertTrue(all(audit["checks"].values()), audit["checks"])
        self.assertFalse(audit["sar_assessment_file"]["contract_match_claimed"])
        self.assertIn("NOT_RUNTIME_INTEGRATION", audit["sar_assessment_file"]["verdict"])
        errors = audit["spf_contract_read"]["fixture_schema_cost_errors"]
        self.assertEqual(len(errors), 2)
        for err in errors:
            self.assertEqual(err["value"], "NOT_MEASURED_UE")
            self.assertIn("measured_cost", err["path"])
        self.assertEqual(audit["spf_contract_read"]["invariants"]["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertIn("SAR-INTERFACE-FIXTURE-ENUM-DEFECT", audit["known_issue_ids"])

    def test_known_issue_ids_registered(self) -> None:
        ids = {i["id"]: i for i in known_issues_data()["issues"]}
        for key in (
            "THERMAL-BRIDGE-DIRECT-UBT-BYPASS",
            "THERMAL-REVISION-HASH-LIMITATION",
            "SAR-INTERFACE-FIXTURE-ENUM-DEFECT",
        ):
            self.assertIn(key, ids)
            self.assertTrue(ids[key].get("evidence"))
            self.assertTrue(ids[key].get("known_workarounds"))
        self.assertEqual(ids["SPH-PRESSURE-SI-1"]["status"], "BLOCKED")
        self.assertEqual(ids["SPH-PRESSURE-ENERGY-1"]["status"], "OPEN")
        self.assertEqual(ids["SPH-CFL-INSUFFICIENT"]["status"], "OPEN")


if __name__ == "__main__":
    unittest.main()
