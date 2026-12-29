from __future__ import annotations

import copy
import json
import math
import subprocess
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.experiments import (  # noqa: E402
    core_binary,
    replay_thermal_snapshot,
    restore_thermal_snapshot,
    run_thermal,
    snapshot_canonical,
    thermal_snapshot,
    verify_snapshot_checksum,
    _fnv1a64,
)
from spf.knowledge import SpfError  # noqa: E402


class ThermalContractTests(unittest.TestCase):
    def test_input_validation_edges(self) -> None:
        bad_cases = [
            ("Water", 0, 300, 0),
            ("Water", -1, 300, 0),
            ("Water", float("nan"), 300, 0),
            ("Water", float("inf"), 300, 0),
            ("Water", 1, -1, 0),
            ("Water", 1, float("nan"), 0),
            ("Water", 1, 300, float("inf")),
            ("Water", 1, 300, 1e39),
            ("Water", 1, 300, float("nan")),
        ]
        for material, mass, t0, heat in bad_cases:
            with self.subTest(material=material, mass=mass, t0=t0, heat=heat):
                with self.assertRaises(SpfError) as ctx:
                    run_thermal(material, mass, t0, heat)
                self.assertIn(ctx.exception.code, {"INVALID_INPUT", "MATERIAL_NOT_FOUND", "NUMERIC_OVERFLOW"})
        with self.assertRaises(SpfError) as ctx:
            run_thermal("DefinitelyNotAMaterial", 1, 300, 0)
        self.assertEqual(ctx.exception.code, "MATERIAL_NOT_FOUND")

    def test_cli_malformed_numbers_are_structured_errors(self) -> None:
        core = core_binary()
        for bad in ["1abc", "nan", "inf", "1e39"]:
            proc = subprocess.run(
                [str(core), "experiment", "--material", "Water", "--mass", "1", "--t0", "300",
                 "--heat", bad, "--csv", str(ROOT / "Data" / "Materials" / "materials.csv")],
                cwd=str(ROOT), capture_output=True, text=True, encoding="utf-8", timeout=30,
            )
            self.assertEqual(proc.returncode, 2, bad)
            self.assertIn('"status":"ERROR"', proc.stdout, bad)
            self.assertIn('"code":', proc.stdout, bad)

    def test_phase_semantics_and_mass_completeness(self) -> None:
        # Partial fusion plateau: phase follows source semantics Solid while solid fraction decreases.
        partial = run_thermal("Water", 2.0, 270.0, 20000.0)["result"]
        self.assertAlmostEqual(partial["state_after"]["temperature_K"], 273.0, delta=0.01)
        self.assertEqual(partial["state_after"]["phase"], "Solid")
        self.assertGreater(partial["state_after"]["solid_fraction"], 0.0)
        self.assertLess(partial["state_after"]["solid_fraction"], 1.0)
        self.assertTrue(partial["energy_balance"]["energy_conserved"])
        self.assertTrue(partial["energy_balance"]["requested_energy_conserved"])
        self.assertFalse(partial["energy_balance"]["clamped"])

        # Full fusion: liquid, solid fraction 0.
        full = run_thermal("Water", 1.0, 270.0, 3.0 * 350016.0)["result"]
        self.assertEqual(full["state_after"]["phase"], "Liquid")
        self.assertEqual(full["state_after"]["solid_fraction"], 0.0)

        # Boiling plateau stays Liquid with solid fraction 0; full vaporization becomes Gas.
        boil_partial = run_thermal("Water", 1.0, 373.0, 0.5 * 2350080.0)["result"]
        self.assertAlmostEqual(boil_partial["state_after"]["temperature_K"], 373.0, delta=0.01)
        self.assertEqual(boil_partial["state_after"]["phase"], "Liquid")
        self.assertEqual(boil_partial["state_after"]["solid_fraction"], 0.0)
        boil_full = run_thermal("Water", 1.0, 373.0, 2350080.0 + 2067.0 * 5.0)["result"]
        self.assertEqual(boil_full["state_after"]["phase"], "Gas")
        self.assertAlmostEqual(boil_full["state_after"]["temperature_K"], 378.0, delta=0.1)

        # Copper has no boiling point in source catalog: boil plateau omitted, warning kept.
        copper = run_thermal("Copper", 1.0, 1358.0, 0.5 * run_profile_latent("Copper"))["result"]
        self.assertTrue(any("missing_t_boil" in w for w in copper["warnings"]))
        self.assertEqual(copper["profile"]["t_boil_K"], 0.0)
        self.assertAlmostEqual(copper["state_after"]["temperature_K"], 1358.0, delta=0.05)

    def test_cooling_clamp_is_reported_honestly(self) -> None:
        res = run_thermal("Water", 1.0, 300.0, -1.0e12)["result"]
        ledger = res["energy_balance"]
        self.assertEqual(res["state_after"]["temperature_K"], 0.0)
        self.assertEqual(res["state_after"]["internal_energy_J"], 0.0)
        self.assertTrue(ledger["energy_conserved"])
        self.assertFalse(ledger["requested_energy_conserved"])
        self.assertTrue(ledger["clamped"])
        self.assertEqual(ledger["ledger_status"], "CLAMPED_AT_ZERO_ENERGY")
        self.assertEqual(ledger["rejection_reason"], "CLAMPED_AT_ZERO_ENERGY")
        self.assertEqual(ledger["signed_energy_input_J"], -1.0e12)
        self.assertAlmostEqual(ledger["unapplied_energy_J"], -1.0e12 - ledger["applied_heat_J"], places=6)
        self.assertAlmostEqual(ledger["rejected_energy_J"], ledger["unapplied_energy_J"], places=6)
        self.assertLess(ledger["requested_residual_J"], 0.0)

    def test_heating_cooling_roundtrip_copper(self) -> None:
        start = run_thermal("Copper", 1.0, 300.0, 0.0)["result"]
        heated = run_thermal("Copper", 1.0, 300.0, 44450.0)["result"]
        cooled = run_thermal("Copper", 1.0, heated["state_after"]["temperature_K"], -44450.0)["result"]
        self.assertAlmostEqual(start["state_before"]["temperature_K"], 300.0, places=4)
        self.assertAlmostEqual(heated["state_after"]["temperature_K"], 350.0, delta=0.05)
        self.assertAlmostEqual(cooled["state_after"]["temperature_K"], 300.0, delta=0.05)
        self.assertLessEqual(
            abs(cooled["state_after"]["internal_energy_J"] - start["state_before"]["internal_energy_J"]),
            1e-3 * max(abs(start["state_before"]["internal_energy_J"]), 1.0),
        )

    def test_snapshot_contract_checksum_and_replay(self) -> None:
        snap_res = thermal_snapshot("Water", 1.0, 300.0, 42170.0)
        self.assertEqual(snap_res["status"], "OK")
        self.assertTrue(snap_res["verified"], snap_res)
        snap = snap_res["result"]["snapshot"]
        self.assertEqual(snap["schema_version"], "1.0")
        self.assertEqual(snap["model"]["model_id"], "lumped_material_state")
        self.assertEqual(snap["model"]["material_id"], "Water")
        self.assertEqual(snap["model"]["material_revision"]["source_commit"], "de595b56cc575e41d6549271fbfd3178204b9417")
        self.assertEqual(snap["solver"]["solver_id"], "adapted_material_profile_enthalpy")
        self.assertEqual(snap["solver"]["solver_version"], "0.1.0")
        self.assertIn("before", snap["state"])
        self.assertIn("after", snap["state"])
        self.assertIn("energy_ledger", snap)
        self.assertEqual(snap["checksum"]["algorithm"], "fnv1a64")
        self.assertEqual(snap["replay"]["policy"], "deterministic_recompute_compare_checksum")
        chk = verify_snapshot_checksum(snap)
        self.assertTrue(chk["pass"], chk)
        # Any state tampering must invalidate the checksum.
        tampered = copy.deepcopy(snap)
        tampered["state"]["after"]["temperature_K"] = 311.0
        self.assertFalse(verify_snapshot_checksum(tampered)["pass"])
        # Canonicalization is deterministic.
        self.assertEqual(snapshot_canonical(snap), snapshot_canonical(copy.deepcopy(snap)))

        replay = replay_thermal_snapshot("Water", 1.0, 300.0, 42170.0, runs=2)
        self.assertTrue(replay["deterministic"])
        self.assertTrue(replay["verified"])
        self.assertEqual(len(set(replay["checksums"])), 1)

    def test_snapshot_units_canonicalization_and_real_restore_apply_replay(self) -> None:
        snap_res = thermal_snapshot("Water", 1.0, 270.0, 10000.0)
        self.assertTrue(snap_res["verified"])
        snap = snap_res["result"]["snapshot"]
        self.assertEqual(snap["schema_version"], "1.0")
        self.assertEqual(snap["units"]["mass"], "kg")
        self.assertEqual(snap["units"]["temperature"], "K")
        self.assertEqual(snap["units"]["energy"], "J")
        self.assertEqual(snap["canonicalization"]["format"], "spf-thermal-snapshot-v1")
        self.assertEqual(
            snap["canonicalization"]["field_order"],
            [
                "model", "material", "row", "solver", "solver_version", "source_commit",
                "mass", "t0", "heat", "t_before", "e_before", "phase_before", "solid_before",
                "applied", "t_after", "e_after", "phase_after", "solid_after",
            ],
        )
        self.assertEqual(
            snap["model"]["material_revision"]["revision_id"],
            "de595b56cc575e41d6549271fbfd3178204b9417:3400",
        )
        self.assertEqual(snap["energy_ledger"]["signed_energy_input_J"], 10000.0)
        self.assertEqual(snap["energy_ledger"]["unapplied_energy_J"], 0.0)
        self.assertEqual(snap["energy_ledger"]["rejected_energy_J"], 0.0)
        # Real restore + continuation (not just checksum reproduction):
        restored = restore_thermal_snapshot(snap, delta_energy_J=10000.0, replay=True)
        self.assertTrue(restored["verified"], restored["oracle_check"])
        self.assertEqual(restored["result"]["restored_state"]["phase"], "Solid")
        self.assertGreater(restored["result"]["restored_state"]["solid_fraction"], 0.0)
        self.assertLess(restored["result"]["restored_state"]["solid_fraction"], 1.0)
        self.assertLess(
            restored["result"]["final_state"]["solid_fraction"],
            restored["result"]["restored_state"]["solid_fraction"],
        )
        self.assertTrue(restored["result"]["replay"]["verified"])
        # Two-step from restored partial plateau matches fresh one-step to the same enthalpy.
        two_step = restore_thermal_snapshot(snap, delta_energy_J=10000.0, replay=False)
        fresh = run_thermal("Water", 1.0, 270.0, 20000.0)["result"]
        self.assertAlmostEqual(
            two_step["result"]["final_state"]["temperature_K"],
            fresh["state_after"]["temperature_K"],
            delta=0.05,
        )
        self.assertAlmostEqual(
            two_step["result"]["final_state"]["solid_fraction"],
            fresh["state_after"]["solid_fraction"],
            delta=1e-3,
        )
        self.assertAlmostEqual(
            two_step["result"]["final_state"]["internal_energy_J"],
            fresh["state_after"]["internal_energy_J"],
            delta=1e-4 * max(1.0, abs(fresh["state_after"]["internal_energy_J"])),
        )

    def test_snapshot_restore_rejects_tamper_and_stale_revision(self) -> None:
        snap = thermal_snapshot("Copper", 1.0, 300.0, 44450.0)["result"]["snapshot"]
        tampered = copy.deepcopy(snap)
        tampered["state"]["after"]["temperature_K"] = 351.0
        with self.assertRaises(SpfError) as ctx:
            restore_thermal_snapshot(tampered)
        self.assertEqual(ctx.exception.code, "CHECKSUM_MISMATCH")
        stale = copy.deepcopy(snap)
        stale["model"]["material_revision"]["catalog_row"] = 999
        stale["model"]["material_revision"]["revision_id"] = "de595b56cc575e41d6549271fbfd3178204b9417:999"
        stale["checksum"]["value"] = _fnv1a64(snapshot_canonical(stale))
        self.assertTrue(verify_snapshot_checksum(stale)["pass"])
        with self.assertRaises(SpfError) as ctx:
            restore_thermal_snapshot(stale)
        self.assertEqual(ctx.exception.code, "STALE_MATERIAL_REVISION")
        # Snapshot state inconsistent with canonical enthalpy inversion is rejected.
        inconsistent = copy.deepcopy(snap)
        inconsistent["state"]["after"]["temperature_K"] = 340.0
        inconsistent["checksum"]["value"] = _fnv1a64(snapshot_canonical(inconsistent))
        with self.assertRaises(SpfError) as ctx:
            restore_thermal_snapshot(inconsistent)
        self.assertEqual(ctx.exception.code, "SNAPSHOT_STATE_INCONSISTENT")

    def test_python_cli_and_mcp_snapshot_restore_parity(self) -> None:
        snap = thermal_snapshot("Copper", 1.0, 300.0, 44450.0)["result"]["snapshot"]
        # Write temp file only for the CLI invocation; keep it in repo-local Evidence temporarily and remove it.
        tmp = ROOT / "Evidence" / "_tmp_test_snapshot.json"
        tmp.write_text(json.dumps(snap), encoding="utf-8")
        try:
            cli_proc = subprocess.run(
                [
                    sys.executable, str(ROOT / "CLI" / "spf.py"), "--compact", "snapshot-restore",
                    "--snapshot-file", str(tmp), "--delta-energy", "44450",
                ],
                cwd=str(ROOT), capture_output=True, text=True, encoding="utf-8", timeout=30,
            )
        finally:
            tmp.unlink(missing_ok=True)
        self.assertEqual(cli_proc.returncode, 0, cli_proc.stderr)
        cli_payload = json.loads(cli_proc.stdout)
        self.assertTrue(cli_payload["verified"], cli_payload)
        api_payload = restore_thermal_snapshot(snap, delta_energy_J=44450.0, replay=True)
        self.assertEqual(cli_payload["result"]["final_state"], api_payload["result"]["final_state"])
        self.assertEqual(cli_payload["result"]["replay"]["checksum"], api_payload["result"]["replay"]["checksum"])

    def test_unavailable_backend_is_structured(self) -> None:
        with mock.patch("spf.experiments.core_backend_status", return_value={"ready": False, "reason": "simulated unavailable backend"}):
            with self.assertRaises(SpfError) as ctx:
                run_thermal("Water", 1.0, 300.0, 42170.0)
        self.assertEqual(ctx.exception.code, "BACKEND_NOT_AVAILABLE")


def run_profile_latent(material: str) -> float:
    # Read latent heat from catalog through the compiled core's inspect output.
    proc = subprocess.run(
        [str(core_binary()), "inspect", "--material", material,
         "--csv", str(ROOT / "Data" / "Materials" / "materials.csv")],
        cwd=str(ROOT), capture_output=True, text=True, encoding="utf-8", timeout=30,
    )
    import json

    return float(json.loads(proc.stdout)["profile"]["latent_fusion_J_per_kg"])


if __name__ == "__main__":
    unittest.main()
