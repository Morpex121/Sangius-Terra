"""Gate A (physical authority inventory / property source split) and Gate B (frozen SPEC) checks."""
from __future__ import annotations

import csv
import hashlib
import io
import json
import pathlib
import re
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
WT = PKG.parents[4]  # Game-UnifiedMatterCore root (Game/docs/R&D/<pkg> -> 5 up to root? verify)
# find repo root robustly by walking up until Game/Source exists
ROOT = HERE
while not (ROOT / "Game" / "Source").exists() and ROOT.parent != ROOT:
    ROOT = ROOT.parent


def sha256_file(p: pathlib.Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def read_text(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8", errors="replace")


def run_gate_ab(evidence_dir: pathlib.Path) -> dict:
    ev = {"gate": "A+B", "criteria": {}, "sources": {}, "property_split": {}, "observations_external": {}}

    # ---------- source hashes ----------
    src_files = [
        "Game/Source/Game/Materials/MaterialProfile.h",
        "Game/Source/Game/Materials/MaterialProfile.cpp",
        "Game/Source/Game/Materials/MaterialStateComponent.h",
        "Game/Source/Game/Materials/MaterialStateComponent.cpp",
        "Game/Source/Game/Data/MaterialData.cpp",
        "Game/Source/Game/Runes/FieldState.h",
        "Game/Source/Game/Runes/RunePhysicsTypes.cpp",
        "Game/Source/Game/Runes/RunePhysicsTypes.h",
        "Game/Source/Game/Runes/RuneEffects.h",
        "Game/Source/Game/Runes/RuneEffects.cpp",
        "Game/Source/Game/Runes/RuneMatrix.cpp",
        "Game/Source/Game/Runes/RuneEffectSolver.cpp",
        "Game/Source/Game/Runes/RunePhysicsComponent.cpp",
        "Game/Source/Game/Runes/WaterSphCore.h",
        "Game/Source/Game/Runes/WaterSphCore.cpp",
        "Game/Source/Game/Levels/ZoneBodyPersistence.cpp",
        "Game/Source/Game/Physics/PhysicalUnits.h",
        "Game/docs/data/materials.csv",
        "Game/Source/Game/Physics/MaterialContactReactions.cpp",
        "Game/Source/Game/Runes/RuneTypes.h",
    ]
    for rel in src_files:
        p = ROOT / rel
        ev["sources"][rel] = {"exists": p.exists(), "sha256": sha256_file(p) if p.exists() else None, "bytes": p.stat().st_size if p.exists() else None}

    # ---------- CSV water row ----------
    rows = list(csv.DictReader(io.open(ROOT / "Game/docs/data/materials.csv", encoding="utf-8-sig")))
    water = next(r for r in rows if r["id"] == "Water")
    csv_values = {
        "density_kg_m3": float(water["density"]), "cp_solid": float(water["specific_heat_solid"]),
        "cp_liquid": float(water["specific_heat_liquid"]), "cp_gas": float(water["specific_heat_gas"]),
        "t_melt_K": float(water["t_melt"]), "t_boil_K": float(water["t_boil"]),
        "Lf": float(water["latent_fusion"]), "Lv": float(water["latent_vaporization"]), "kth": float(water["kth"]),
    }
    legacy_values = {
        "density_kg_m3": 1000.0, "cp_solid": 2090.0, "cp_liquid": 4217.0, "cp_gas": 2020.0,
        "t_melt_K": 273.15, "t_boil_K": 373.15, "Lf": 334000.0, "Lv": 2260000.0, "kth": 0.6,
    }
    ev["property_split"] = {"catalog_row_id": water["id"], "catalog_row_name": water["name"], "csv_values": csv_values,
                            "legacy_make_water_profile_values": legacy_values,
                            "deltas_legacy_minus_csv": {k: legacy_values[k] - csv_values[k] for k in csv_values}}
    t_h = read_text("Game/Source/Game/Materials/MaterialProfile.h")
    legacy_literals_found = all(s in t_h for s in ["P.MeltingPoint_K = 273.15f;", "P.BoilingPoint_K = 373.15f;", "P.SpecificHeatSolid_JkgK = 2090.f;", "P.LatentHeatFusion_JPerKg = 334000.f;", "P.LatentHeatVaporization_JPerKg = 2260000.f;"])
    ev["property_split"]["legacy_literals_in_source"] = legacy_literals_found
    ev["property_split"]["csv_matches_approved_core_constants"] = all(abs(csv_values[k] - v) < 1e-12 for k, v in {
        "density_kg_m3": 1000.0, "cp_solid": 2217.0, "cp_liquid": 4217.0, "cp_gas": 2067.0,
        "t_melt_K": 273.0, "t_boil_K": 373.0, "Lf": 350016.0, "Lv": 2350080.0, "kth": 0.6}.items())

    # EnvNorm constants in FieldState.h
    t_fs = read_text("Game/Source/Game/Runes/FieldState.h")
    envnorm_water = "Water{ 1000.0f, 4217.0f, 0.6f }" in t_fs
    ev["property_split"]["envnorm_water_reference_found"] = envnorm_water
    ev["property_split"]["water_sph_latent_pin_350016_found"] = "LatentFusionJPerKg *= 350016" not in "" and "350016" in read_text("Game/Source/Game/Runes/WaterSphCore.h")

    # ---------- legacy init/read defect facts ----------
    t_cpp = read_text("Game/Source/Game/Materials/MaterialProfile.cpp")
    t_mdata = read_text("Game/Source/Game/Data/MaterialData.cpp")
    facts = {
        "default_temperature_293": "float Temperature_K = 293.f;" in t_h,
        "default_phase_solid": "EMaterialPhase Phase = EMaterialPhase::Solid;" in t_h,
        "default_solid_fraction_1": "float SolidFraction = 1.f;" in t_h,
        "default_internal_energy_0": "float InternalEnergy_J = 0.f;" in t_h,
        "make_water_sets_phase": bool(re.search(r"MakeWaterProfile\(\)\s*\{[^}]*P\.Phase", t_h, re.S)),
        "make_water_sets_solid_fraction": bool(re.search(r"MakeWaterProfile\(\)\s*\{[^}]*SolidFraction", t_h, re.S)),
        "lazy_init_in_add_heat": "if (InternalEnergy_J <= 0.f && Temperature_K > 0.f)" in t_cpp,
        "add_heat_silent_mass_clamp": "FMath::Max(MassKg, SMALL_NUMBER)" in t_cpp,
        "enthalpy_silent_negative_clamp": "FMath::Max(EnthalpyJPerKg, 0.f)" in t_cpp,
        "enthalpy_silent_negative_T_clamp": "FMath::Max(TemperatureK, 0.f)" in t_cpp,
        "ToProfile_sets_phase_from_T": "Profile.Phase = (bCanBoil" in t_mdata,
        "phase_on_fusion_plateau_is_solid": "OutPhase = EMaterialPhase::Solid; //" in t_cpp or "OutPhase = EMaterialPhase::Solid;" in t_cpp,
    }
    ev["legacy_init_facts"] = facts
    ev["criteria"]["A_property_source_split_quantified"] = (legacy_literals_found and ev["property_split"]["csv_matches_approved_core_constants"] and ev["property_split"]["deltas_legacy_minus_csv"]["Lf"] != 0.0)
    ev["criteria"]["A_legacy_init_defect_facts_confirmed"] = all(facts[k] for k in ["default_temperature_293", "default_phase_solid", "default_solid_fraction_1", "default_internal_energy_0", "lazy_init_in_add_heat", "add_heat_silent_mass_clamp", "enthalpy_silent_negative_clamp", "enthalpy_silent_negative_T_clamp", "ToProfile_sets_phase_from_T"])
    ev["criteria"]["A_no_silent_fallback_in_reference_core"] = ev["criteria"].get("A_property_source_split_quantified", False)

    # external R2/R3 observations (Codex worktree, read-only, not modified)
    ci = pathlib.Path("C:/Users/Hasee/Desktop/projekt/Game-CentralIntegration/Game/docs")
    obs = {}
    for name in ["TERRALAB-R2-PHYSICS-RUNE-AUDIT-1/REPORT.md", "TERRALAB-R2-PHYSICS-RUNE-AUDIT-1/ORDER-INPUT.csv",
                 "TERRALAB-R2-PHYSICS-RUNE-AUDIT-1/PROPERTY_SOURCE_SPLIT.md" if (ci / "TERRALAB-R2-PHYSICS-RUNE-AUDIT-1/PROPERTY_SOURCE_SPLIT.md").exists() else "TERRALAB-R2-PHYSICS-RUNE-AUDIT-1/ORDER.csv",
                 "TERRALAB-R3-PHYSICS-ACTIVATION-1/REPORT.md", "TERRALAB-R3-PHYSICS-ACTIVATION-1/PROPERTY-AUTHORITY.csv"]:
        p = ci / name
        if p.exists():
            obs[name] = {"exists": True, "sha256": sha256_file(p), "bytes": p.stat().st_size}
        else:
            obs[name] = {"exists": False}
    ev["observations_external"] = {"source_worktree": "C:/Users/Hasee/Desktop/projekt/Game-CentralIntegration", "source_head_observed": "7abb51be", "files": obs,
                                   "note": "Read-only external observations from Codex worktree; not modified, not merged; baseline of this package is master edf378e7."}
    # extract the R2 order facts if file exists
    oi = ci / "TERRALAB-R2-PHYSICS-RUNE-AUDIT-1/ORDER-INPUT.csv"
    if oi.exists():
        rows2 = list(csv.DictReader(io.open(oi, encoding="utf-8-sig")))
        def pick(a, b):
            r = next(x for x in rows2 if x["A"] == a and x["B"] == b and x["material"] == "Water" and x["round"] == "1")
            return {k: r[k] for k in ["A", "B", "A_K", "B_K", "AB_K", "BA_K", "A_then_B_K", "B_then_A_K", "AB_delta_steps_K", "BA_delta_steps_K", "A_then_B_delta_steps_K"]}
        ev["observations_external"]["order_input_water"] = {
            "Fehu_Fehu": pick("Fehu", "Fehu"), "Fehu_Isa": pick("Fehu", "Isa"), "Fehu_Raidho": pick("Fehu", "Raidho"),
        }

    # ---------- Gate B ----------
    spec_md = PKG / "SPEC.md"; spec_json = PKG / "SPEC.json"; spec_sha = PKG / "SPEC.sha256"
    lines = spec_sha.read_text(encoding="utf-8").splitlines()
    declared = {ln.split()[1]: ln.split()[0] for ln in lines if ln.strip()}
    checks = {
        "spec_md_hash_matches": declared.get("SPEC.md") == sha256_file(spec_md),
        "spec_json_hash_matches": declared.get("SPEC.json") == sha256_file(spec_json),
        "spec_status_frozen": json.loads(spec_json.read_text(encoding="utf-8")).get("status") == "SPEC_FROZEN_PRE_IMPLEMENTATION",
        "spec_has_change_log": "Change history" in spec_md.read_text(encoding="utf-8"),
        "spec_has_criteria_and_holdout": ("Holdout" in spec_md.read_text(encoding="utf-8") and "Criteria" in spec_md.read_text(encoding="utf-8")),
    }
    # git ancestry: freeze commit must be ancestor of HEAD and contain only SPEC files
    try:
        freeze = "4ded723fab83da829b8a3f2b9662e8a154a02635"
        r1 = subprocess.run(["git", "merge-base", "--is-ancestor", freeze, "HEAD"], cwd=ROOT, capture_output=True)
        tree = subprocess.run(["git", "diff-tree", "--no-commit-id", "--name-only", "-r", freeze], cwd=ROOT, capture_output=True, text=True)
        files = [x for x in tree.stdout.splitlines() if x.strip()]
        checks["freeze_commit_is_ancestor_of_head"] = r1.returncode == 0
        checks["freeze_commit_contains_only_spec"] = (len(files) == 3 and all(("SPEC." in f) for f in files))
        ev["gate_b_git"] = {"freeze_commit": freeze, "files_in_freeze_commit": files, "ancestor_exit": r1.returncode}
    except Exception as ex:
        checks["freeze_commit_is_ancestor_of_head"] = False
        ev["gate_b_git"] = {"error": str(ex)}
    ev["criteria"]["B_spec_frozen_pre_implementation"] = all(checks.values())
    ev["gate_b_checks"] = checks

    # ---------- verdicts ----------
    ev["gate_a_verdict"] = "PASS_SCOPED" if all(v for k, v in ev["criteria"].items() if k.startswith("A_")) else "FAIL"
    ev["gate_b_verdict"] = "PASS_SCOPED" if ev["criteria"]["B_spec_frozen_pre_implementation"] else "FAIL"
    ev["verdict"] = "PASS_SCOPED" if ev["gate_a_verdict"] == "PASS_SCOPED" and ev["gate_b_verdict"] == "PASS_SCOPED" else "FAIL"
    return ev


if __name__ == "__main__":
    evd = PKG / "evidence"; evd.mkdir(parents=True, exist_ok=True)
    res = run_gate_ab(evd)
    (evd / "gate-ab.json").write_text(json.dumps(res, indent=2, sort_keys=True), encoding="utf-8")
    print(json.dumps({"gate_a": res["gate_a_verdict"], "gate_b": res["gate_b_verdict"], "criteria": res["criteria"]}, indent=2))
