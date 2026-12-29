from __future__ import annotations

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.capabilities import material_capabilities, validate_operation  # noqa: E402


def combo_for(res: dict, env: str = "spf_core_cpp") -> dict:
    proc = res["processes"][0]
    return next(c for c in proc["combinations"] if c["execution_environment"] == env)


class CapabilityHonestyTests(unittest.TestCase):
    def test_water_thermal_available_sph_blocked(self) -> None:
        res = material_capabilities("Water", process="thermal_single_phase_heating", execution_environment="spf_core_cpp")
        c = combo_for(res)
        self.assertEqual(c["data_status"], "DATA_PRESENT")
        self.assertEqual(c["implementation_status"], "IMPLEMENTED")
        self.assertEqual(c["verification_status"], "CORE_VERIFIED")
        self.assertEqual(c["availability"], "AVAILABLE")
        sph = material_capabilities("Water", process="sph_fluid_stepping", execution_environment="spf_core_cpp")
        sc = combo_for(sph)
        self.assertEqual(sc["implementation_status"], "NOT_IMPLEMENTED")
        self.assertEqual(sc["verification_status"], "NOT_PROVEN")
        self.assertEqual(sc["availability"], "BLOCKED")
        self.assertTrue(any(b["id"] == "SPH-PRESSURE-SI-1" for b in sc["blockers"]))

    def test_copper_single_phase_available_boiling_blocked_by_missing_t_boil(self) -> None:
        single = material_capabilities("Copper", process="thermal_single_phase_heating", execution_environment="spf_core_cpp")
        self.assertEqual(combo_for(single)["availability"], "AVAILABLE")
        boil = material_capabilities("Copper", process="thermal_phase_transition_boiling", execution_environment="spf_core_cpp")
        proc = boil["processes"][0]
        self.assertEqual(proc["data_status"], "DATA_MISSING")
        self.assertIn("t_boil", proc["missing_fields"])
        self.assertEqual(combo_for(boil)["availability"], "BLOCKED")
        # ensure the required status vocabulary is present
        legends = boil["status_dimensions"]
        self.assertIn("DATA_MISSING", legends["data_status"])
        self.assertIn("CONDITIONALLY_AVAILABLE", legends["availability"])
        self.assertIn("NOT_PROVEN", legends["verification_status"])

    def test_nonmetal_granite_capability_matrix_is_honest(self) -> None:
        res = material_capabilities("Granite")
        procs = {p["process_id"]: p for p in res["processes"]}
        self.assertEqual(combo_for({"processes": [procs["thermal_single_phase_heating"]]})["availability"], "AVAILABLE")
        cut = procs["slice_plane_cut"]
        self.assertEqual(combo_for({"processes": [cut]})["availability"], "BLOCKED")
        self.assertEqual(combo_for({"processes": [cut]})["implementation_status"], "NOT_IMPLEMENTED")
        # UE runtime is now separately RUNTIME_VERIFIED for the canonical thermal bridge native API;
        # scope explicitly records the Water/Copper parity corpus and same-canonical-path bounds.
        ue = material_capabilities("Granite", process="thermal_single_phase_heating", execution_environment="unreal_runtime")
        ue_combo = combo_for(ue, "unreal_runtime")
        self.assertEqual(ue_combo["implementation_status"], "IMPLEMENTED")
        self.assertEqual(ue_combo["verification_status"], "RUNTIME_VERIFIED")
        self.assertEqual(ue_combo["availability"], "AVAILABLE")
        self.assertIn("Copper/Water", ue_combo["verification_scope"])
        # CORE_VERIFIED and UE_RUNTIME_VERIFIED remain independent per environment/process.
        core = material_capabilities("Granite", process="thermal_single_phase_heating", execution_environment="spf_core_cpp")
        self.assertEqual(combo_for(core, "spf_core_cpp")["verification_status"], "CORE_VERIFIED")
        self.assertIn("SPF-THERMAL-BRIDGE-UE", ue_combo["evidence_ids"])
        # MCP validate_operation must not substitute local core execution for unreal_runtime validation.
        v_ue = validate_operation(
            material_id="Water",
            process="thermal_single_phase_heating",
            initial_state={"mass_kg": 1, "temperature_K": 300, "heat_energy_J": 42170},
            execution_environment="unreal_runtime",
        )
        self.assertEqual(v_ue["status"], "NOT_IMPLEMENTED")
        self.assertFalse(v_ue["valid"])
        self.assertTrue(any("VALIDATION_BACKEND_NOT_AVAILABLE_FROM_MCP_FOR_UNREAL_RUNTIME" in r for r in v_ue["reasons"]))

    def test_decomposes_material_is_conditional_for_fusion(self) -> None:
        # Acacia has flags chars|decomposes; fusion plateau is decomposition, not liquid melting
        res = material_capabilities("Acacia", process="thermal_phase_transition_fusion", execution_environment="spf_core_cpp")
        c = combo_for(res)
        self.assertEqual(c["data_status"], "DATA_PRESENT")
        self.assertEqual(c["availability"], "CONDITIONALLY_AVAILABLE")
        self.assertTrue(any("decomposes" in r for r in c["reasons"]))

    def test_validate_valid_real_thermal(self) -> None:
        res = validate_operation(
            material_id="Copper",
            process="thermal_single_phase_heating",
            initial_state={"mass_kg": 1, "temperature_K": 300, "heat_energy_J": 44450},
            representation="lumped_material_state",
            execution_environment="spf_core_cpp",
        )
        self.assertEqual(res["status"], "VALID")
        self.assertTrue(res["valid"])
        self.assertAlmostEqual(res["predicted_state"]["after"]["temperature_K"], 350.0, places=2)
        self.assertTrue(res["oracle_check"]["pass"])
        self.assertTrue(res["energy_balance"]["energy_conserved"])
        self.assertTrue(all(c["pass"] for c in res["checks"]))

    def test_validate_conditional_when_energy_crosses_phase(self) -> None:
        # Asking single-phase process for energy that reaches melting plateau
        res = validate_operation(
            material_id="Water",
            process="thermal_single_phase_heating",
            initial_state={"mass_kg": 1, "temperature_K": 270, "heat_energy_J": 10000},
        )
        self.assertEqual(res["status"], "CONDITIONAL")
        self.assertFalse(res["valid"])
        self.assertTrue(any("PHASE_BOUNDARY_CROSSED" in r for r in res["reasons"]))

    def test_validate_phase_transition_valid_for_plateau(self) -> None:
        res = validate_operation(
            material_id="Water",
            process="thermal_phase_transition_fusion",
            initial_state={"mass_kg": 1, "temperature_K": 270, "heat_energy_J": 10000},
        )
        self.assertEqual(res["status"], "VALID")
        self.assertTrue(res["valid"])

    def test_validate_refuses_not_implemented_sph(self) -> None:
        res = validate_operation(
            material_id="Water",
            process="sph_fluid_stepping",
            initial_state={"mass_kg": 1, "temperature_K": 300, "heat_energy_J": 1000},
            representation="active_sph_patch",
        )
        self.assertNotEqual(res["status"], "VALID")
        self.assertFalse(res["valid"])
        self.assertIn(res["status"], {"NOT_IMPLEMENTED", "BLOCKED"})
        reasons = " ".join(res["reasons"])
        self.assertIn("SPH-PRESSURE-SI-1", reasons)

    def test_validate_unknown_process_not_implemented_and_unknown_material_invalid(self) -> None:
        r1 = validate_operation(material_id="Water", process="teleportation", initial_state={})
        self.assertEqual(r1["status"], "NOT_IMPLEMENTED")
        self.assertFalse(r1["valid"])
        r2 = validate_operation(material_id="NoSuchMaterial", process="thermal_single_phase_heating", initial_state={})
        self.assertEqual(r2["status"], "INVALID_INPUT")
        self.assertFalse(r2["valid"])

    def test_validate_without_energy_is_conditional_not_fake_pass(self) -> None:
        res = validate_operation(
            material_id="Copper",
            process="thermal_single_phase_heating",
            initial_state={"mass_kg": 1, "temperature_K": 300},
        )
        self.assertEqual(res["status"], "CONDITIONAL")
        self.assertFalse(res["valid"])
        self.assertTrue(any("INSUFFICIENT_INITIAL_STATE" in r for r in res["reasons"]))

    def test_boiling_plateau_validation(self) -> None:
        res = validate_operation(
            material_id="Water",
            process="thermal_phase_transition_boiling",
            initial_state={"mass_kg": 1, "temperature_K": 373, "heat_energy_J": 1175040},
        )
        self.assertEqual(res["status"], "VALID")
        self.assertTrue(res["valid"])


if __name__ == "__main__":
    unittest.main()
