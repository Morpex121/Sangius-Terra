from __future__ import annotations

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.catalog import get_catalog  # noqa: E402
from spf.experiments import (  # noqa: E402
    benchmark_thermal,
    replay_thermal,
    run_allowlisted_test,
    run_registered_experiment,
)
from spf.knowledge import experiments_data  # noqa: E402
from spf.oracle import simulate_thermal  # noqa: E402


class ExperimentOracleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.catalog = get_catalog()
        cls.exps = experiments_data()["experiments"]

    def test_all_registered_experiments_run_and_match_oracle(self) -> None:
        self.assertGreaterEqual(len(self.exps), 5)
        materials = set()
        processes = set()
        for exp in self.exps:
            with self.subTest(experiment=exp["id"]):
                run = run_registered_experiment(exp["id"])
                self.assertEqual(run["status"], "OK")
                v = run["verification"]
                self.assertTrue(v["oracle_pass"], run["run"]["oracle_check"])
                self.assertTrue(v["energy_conserved"])
                self.assertTrue(v["verified"])
                res = run["run"]["result"]
                self.assertEqual(res["status"], "OK")
                self.assertEqual(res["algorithm"], "adapted_material_profile_enthalpy")
                self.assertEqual(res["provenance"]["source_commit"], "de595b56cc575e41d6549271fbfd3178204b9417")
                self.assertTrue(res["energy_balance"]["energy_conserved"])
                materials.add(exp["material_id"])
                processes.add(exp["process"])
        # multiple materials with differing parameters and both single-phase vs phase transitions
        self.assertGreaterEqual(len(materials), 3)
        self.assertIn("thermal_single_phase_heating", processes)
        self.assertIn("thermal_phase_transition_fusion", processes)

    def test_single_phase_materials_expected_temperatures(self) -> None:
        cases = {
            "thermal_copper_single_phase": ("Copper", 350.0),
            "thermal_granite_single_phase": ("Granite", 400.0),
            "thermal_quartz_single_phase": ("Quartz", 400.0),
            "thermal_water_single_phase": ("Water", 310.0),
        }
        for exp_id, (mid, expected) in cases.items():
            with self.subTest(experiment=exp_id):
                run = run_registered_experiment(exp_id)
                after = run["run"]["result"]["state_after"]
                self.assertAlmostEqual(after["temperature_K"], expected, delta=0.05)
                self.assertFalse(run["run"]["result"]["transition"]["crossed_phase_boundary"])
                self.assertEqual(run["experiment"]["material_id"], mid)

    def test_fusion_plateau_reported_honestly(self) -> None:
        run = run_registered_experiment("thermal_water_fusion_partial")
        after = run["run"]["result"]["state_after"]
        self.assertAlmostEqual(after["temperature_K"], 273.0, delta=0.01)
        self.assertEqual(after["phase"], "Solid")  # source semantics on fusion plateau
        self.assertGreater(after["solid_fraction"], 0.0)
        self.assertLess(after["solid_fraction"], 1.0)
        self.assertTrue(run["run"]["result"]["transition"]["solid_fraction_changed"])
        self.assertFalse(run["run"]["result"]["transition"]["phase_changed"])
        full = run_registered_experiment("thermal_water_melt_full")
        self.assertEqual(full["run"]["result"]["state_after"]["phase"], "Liquid")
        self.assertGreater(full["run"]["result"]["state_after"]["temperature_K"], 273.0)

    def test_boiling_plateau_reported_honestly(self) -> None:
        run = run_registered_experiment("thermal_water_boiling_plateau")
        after = run["run"]["result"]["state_after"]
        self.assertAlmostEqual(after["temperature_K"], 373.0, delta=0.01)
        self.assertEqual(after["phase"], "Liquid")
        self.assertAlmostEqual(
            run["run"]["result"]["energy_balance"]["applied_heat_J"], 1175040.0, delta=2.0
        )

    def test_copper_missing_boil_omitted_not_invented(self) -> None:
        run = run_registered_experiment("thermal_copper_fusion_partial")
        res = run["run"]["result"]
        self.assertTrue(any("missing_t_boil" in w for w in res["warnings"]))
        self.assertEqual(res["profile"]["t_boil_K"], 0.0)
        self.assertAlmostEqual(res["state_after"]["temperature_K"], 1358.0, delta=0.05)
        self.assertAlmostEqual(res["state_after"]["solid_fraction"], 0.5, delta=0.001)
        full = run_registered_experiment("thermal_copper_melt_full")
        after_full = full["run"]["result"]["state_after"]
        self.assertEqual(after_full["phase"], "Liquid")
        self.assertAlmostEqual(after_full["temperature_K"], 1358.0 + 1000.0 / 1153.0, delta=0.05)

    def test_independent_oracle_hand_calculation(self) -> None:
        # Oracle is closed-form double arithmetic independent from C++.
        copper = self.catalog.get("Copper")
        w = simulate_thermal(copper, 1.0, 300.0, 44450.0)
        self.assertEqual(w["state_before"]["phase"], "Solid")
        self.assertAlmostEqual(w["state_after"]["temperature_K"], 350.0, places=9)
        water = self.catalog.get("Water")
        w2 = simulate_thermal(water, 2.0, 300.0, 42170.0)
        self.assertAlmostEqual(w2["state_after"]["temperature_K"], 305.0, places=9)
        w3 = simulate_thermal(water, 1.0, 270.0, 10000.0)
        self.assertAlmostEqual(w3["state_after"]["temperature_K"], 273.0, places=9)
        self.assertGreater(w3["state_after"]["solid_fraction"], 0.0)
        self.assertLess(w3["state_after"]["solid_fraction"], 1.0)
        self.assertAlmostEqual(w3["energy_balance"]["residual_J"], 0.0, places=9)

    def test_single_phase_validation_rejects_phase_crossing(self) -> None:
        from spf.capabilities import validate_operation

        res = validate_operation(
            material_id="Water",
            process="thermal_single_phase_heating",
            initial_state={"mass_kg": 1, "temperature_K": 270, "heat_energy_J": 10000},
        )
        self.assertEqual(res["status"], "CONDITIONAL")
        self.assertFalse(res["valid"])

    def test_cli_replay_deterministic_and_benchmark_real(self) -> None:
        rep = replay_thermal("Copper", 1.0, 300.0, 44450.0, runs=2)
        self.assertTrue(rep["deterministic"])
        self.assertTrue(rep["oracle_pass_all"])
        self.assertTrue(rep["verified"])
        bench = benchmark_thermal("Water", 1.0, 300.0, 42170.0, iterations=3)
        self.assertEqual(bench["status"], "OK")
        self.assertEqual(bench["iterations"], 3)
        self.assertGreater(bench["wall_ms"]["median"], 0.0)
        self.assertGreaterEqual(bench["wall_ms"]["max"], bench["wall_ms"]["min"])

    def test_cpp_test_suite_and_selftest(self) -> None:
        cpp = run_allowlisted_test("core_cpp")
        self.assertTrue(cpp["passed"], cpp)
        selftest = run_allowlisted_test("core_selftest")
        self.assertTrue(selftest["passed"], selftest)


if __name__ == "__main__":
    unittest.main()
