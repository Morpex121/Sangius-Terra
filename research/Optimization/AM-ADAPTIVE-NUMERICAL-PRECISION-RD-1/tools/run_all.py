"""Orchestrate AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1: run experiments, C++ native bench, mutations, compute verdicts,
write evidence/summary.json and BENCHMARKS.csv. Exit 0 iff all computed criteria pass (research scoped)."""
from __future__ import annotations

import csv
import hashlib
import json
import math
import pathlib
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
EVID = PKG / "evidence"
CLANG = r"C:\Program Files\LLVM\bin\clang++.exe"


def run(script: str) -> int:
    p = subprocess.run([sys.executable, str(HERE / script)], cwd=PKG, capture_output=True, text=True)
    print(f"{script}: exit={p.returncode}")
    if p.returncode != 0:
        print(p.stdout[-1000:]); print(p.stderr[-1000:])
    return p.returncode


def load(name: str):
    return json.loads((EVID / name).read_text(encoding="utf-8"))


def main() -> int:
    EVID.mkdir(parents=True, exist_ok=True)
    import psutil
    proc = psutil.Process()
    rss_start = proc.memory_info().rss
    t_all = time.perf_counter()
    exits = {}
    for script in ["exp_core.py", "exp_adaptive.py", "exp_sph_sms.py", "mutations_prec.py"]:
        exits[script] = run(script)
    # C++ native build + 3 deterministic runs (timing varies; deterministic fields hashed)
    exe = HERE / "cpp_prec.exe"
    cmd = [CLANG, "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-o", str(exe), str(HERE / "cpp_prec.cpp")]
    cp = subprocess.run(cmd, cwd=HERE, capture_output=True, text=True)
    exits["cpp_compile"] = cp.returncode
    cpp_det_hashes = []
    cpp_data = None
    if cp.returncode == 0:
        for _ in range(3):
            p = subprocess.run([str(exe), "--json"], cwd=HERE, capture_output=True, text=True)
            d = json.loads(p.stdout)
            cpp_data = d
            det = {"sizeof": d["sizeof"], "finals": [(b["kind"], b["n"], b["final"]) for b in d["bench"]]}
            cpp_det_hashes.append(hashlib.sha256(json.dumps(det, sort_keys=True).encode()).hexdigest())
        cpp_data["compile_command"] = " ".join(cmd)
        cpp_data["compile_exit"] = cp.returncode
        cpp_data["compile_stderr"] = cp.stderr[-1000:]
        cpp_data["determinism_hashes_3x"] = cpp_det_hashes
        cpp_data["deterministic_3_repeats"] = len(set(cpp_det_hashes)) == 1
        (EVID / "cpp-native.json").write_text(json.dumps(cpp_data, indent=2, sort_keys=True), encoding="utf-8")
    # unit tests
    ut = subprocess.run([sys.executable, "-m", "unittest", "discover", "-s", "tests", "-v"], cwd=PKG, capture_output=True, text=True)
    exits["unittest"] = ut.returncode
    print("unittest: exit=", ut.returncode)

    e1 = load("e1-weak-heat.json"); e2 = load("e2-phase.json"); e3 = load("e3-rune.json")
    e4 = load("e4-contact-diffusion.json"); e5 = load("e5-separation.json"); e6 = load("e6-adaptive.json")
    e7 = load("e7-sph.json"); e8 = load("e8-sms.json"); e9 = load("e9-domain.json"); mut = load("mutations.json")

    crit = {}
    # E1
    s1 = e1["summary"]
    crit["E1_FP64_within_budget"] = all(s1[f"FP64|{m}"]["err_value"] is not None and s1[f"FP64|{m}"]["err_value"] <= 1e-3 for m in ("alt", "same"))
    crit["E1_FP32_plain_fails_same_sign_budget"] = (s1["FP32|same"]["err_value"] or 0) > 1e-3
    crit["E1_FP32_residual_passes"] = all(s1[f"FP32+FP64RES|{m}"]["err_value"] is not None and s1[f"FP32+FP64RES|{m}"]["err_value"] <= 1e-3 for m in ("alt", "same"))
    crit["E1_FP16_BF16_plain_fail_same_sign"] = (s1["FP16|same"]["err_value"] or 0) > 1e-3 and (s1["BF16|same"]["err_value"] or 0) > 1e-3
    crit["E1_quant_0.1_0.01_fail_same_sign"] = (s1["QUANT_0.1_plain|same"]["err_value"] or 0) > 1e-3 and (s1["QUANT_0.01_plain|same"]["err_value"] or 0) > 1e-3
    crit["E1_fixed_int64_residual_passes"] = s1["FIXED_INT64_1e-6K+RES|same"]["err_value"] <= 1e-3
    # E2
    r2 = e2["results"]
    crit["E2_FP64_FP32_cycles_within_budget_and_fractions"] = all(
        r2[n]["finite"] and r2[n]["H_drift_value_J"] <= 1e-2 and r2[n]["partial_fusion_err"] and r2[n]["partial_fusion_err"]["sf"] <= 1e-4
        and r2[n]["partial_vaporization_err"] and r2[n]["partial_vaporization_err"]["gf"] <= 1e-4 for n in ("FP64", "FP32", "FP32+FP64RES"))
    crit["E2_FP16_J_overflow_reported"] = r2["FP16_J"]["overflow"] > 0 and not r2["FP16_J"]["finite"]
    crit["E2_BF16_FP16_kJ_fail_fraction_budget"] = (r2["BF16_J"]["partial_fusion_err"]["sf"] > 1e-4 and r2["FP16_kJ"]["partial_fusion_err"]["sf"] > 1e-4)
    crit["E2_FIXED_INT64_INT32_mJ_pass"] = all(r2[n]["finite"] and r2[n]["H_drift_value_J"] <= 1e-2 and r2[n]["partial_fusion_err"]["sf"] <= 1e-4 for n in ("FIXED_INT64_mJ", "FIXED_INT32_mJ"))
    # E3
    crit["E3_field_exact_FP64_fixed"] = e3["criteria"]["field_exact_for_exact_integer_reps"]
    crit["E3_AB_BA_and_order_classification"] = all(e3["results"]["FP64"][k] for k in ["AB_BA_Fehu_Isa_equivalent", "AB_BA_Fehu_Raidho_order_dependent"]) and abs(e3["results"]["FP64"]["FehuFehu_chain_field_T"] - 543.15) <= 1e-9
    crit["E3_R2_phase_Gas_Liquid_and_budget"] = e3["criteria"]["r2_T_budget_FP64_FP32"] and e3["phase_margin"]["phase_gas_fraction_11Q_under_reps"]["FP64"] == "Gas" and e3["phase_margin"]["phase_liquid_1Q1Q_under_reps"]["FP64"] == "Liquid"
    crit["E3_resonance_FP32_plain_fails_FP32_residual_passes"] = e3["resonance"]["FP32"]["cost_1000rep_plain"]["rel_err"] > 1e-6 and e3["resonance"]["FP32"]["cost_1000rep_residual"]["rel_err"] <= 1e-6
    crit["E3_BF16_FP16_cost_fail"] = e3["resonance"]["BF16"]["cost_1000rep_plain"]["rel_err"] > 1e-6 and e3["resonance"]["FP16"]["cost_1000rep_plain"]["rel_err"] > 1e-6
    # E4
    c4 = e4["contact"]["dt_0.125"]
    crit["E4_FP32_contact_precision_within_budget_vs_FP64"] = max(c4["FP32"]["precision_err_vs_FP64_A_K"], c4["FP32"]["precision_err_vs_FP64_B_K"]) <= 1e-3
    crit["E4_FP16_BF16_quant0.01_0.1_fail_contact_precision"] = all((max(c4[n]["precision_err_vs_FP64_A_K"], c4[n]["precision_err_vs_FP64_B_K"]) > 1e-3) for n in ["FP16", "BF16", "QUANT_0.01", "QUANT_0.1"])
    crit["E4_model_error_recorded_FP64_vs_analytic"] = c4["FP64"]["err_A_K"] > 1e-3  # explicit Euler dt model error preserved, not masked
    crit["E4_phase_contact_FP32_sf_budget"] = e4["phase_contact"]["FP32"]["sf_err"] <= 1e-4 and e4["phase_contact"]["FP16"]["finite"] is False
    diff4 = e4["diffusion"]["reps"]
    crit["E4_diffusion_FP32_FP64_fixed_int64_within_budget"] = all(diff4[n][-1]["L2_rel"] is not None and diff4[n][-1]["L2_rel"] <= 1e-3 for n in ["FP64", "FP32", "FIXED_INT64_1e-6"])
    crit["E4_diffusion_BF16_FP16_quant_fail_budget"] = all(diff4[n][-1]["L2_rel"] > 1e-3 for n in ["BF16", "FP16", "QUANT_0.001", "QUANT_0.01"])
    # E5
    w5 = e5["weak_mass"]
    crit["E5_mass_FP32_fails_FP64_pass"] = w5["FP32"]["err_kg"] > 1e-6 and w5["FP64"]["err_kg"] <= 1e-6 and w5["FIXED_INT64_SCALE_1e-3kg"]["err_kg"] <= 1e-6
    crit["E5_mass_FP32_residual_passes"] = w5["FP32+FP64RES"]["err_kg"] <= 1e-6
    coords = {c["world_m"]: c for c in e5["coordinates"]["cases"]}
    crit["E5_world_FP32_fails_100km_local_frame_passes_all"] = coords[100000.0]["fp32_world_sep_err_cm"] > 1e-2 and all(c["local_frame_err_cm"] <= 1e-2 for c in e5["coordinates"]["cases"])
    rep5 = e5["merge"]["representations"]
    crit["E5_merge_FP64_pass_FP32_fails_momentum_1e-9"] = rep5["FP64"]["err_p"] <= 1e-9 and rep5["FP32"]["err_p"] > 1e-9
    crit["E5_spf_separation_core_available"] = "central" in e5["spf_separation"] and e5["spf_separation"]["central"]["status"] == "PARTITION_OK"
    # E6
    tr = e6["transitions"]["modes"]
    crit["E6_adaptive_hysteresis_within_budget"] = tr["ADAPTIVE_HYSTERESIS"]["within_budget"]
    crit["E6_adaptive_fewer_transitions_than_no_hysteresis"] = tr["ADAPTIVE_HYSTERESIS"]["transitions"] < tr["ADAPTIVE_NO_HYSTERESIS"]["transitions"]
    crit["E6_FP32_plain_fails_budget"] = not tr["FP32_PLAIN"]["within_budget"]
    crit["E6_transactions_commit_replay_conflict_stale_abort_reload"] = all(e6["transitions"]["modes"]["transactions"][k] for k in ["commit", "replay_noop", "conflict_refused", "stale_refused", "abort_ok", "reload_ok"])
    rf = e6["refine_cycles"]["summary"]
    crit["E6_refine_50cycles_FP64_exact"] = rf["FP64"]["err_mass"] == 0.0 and rf["FP64"]["err_H"] == 0.0 and rf["FP64"]["err_p"] == 0.0 and rf["FP64"]["err_com"] <= 1e-6
    crit["E6_refine_50cycles_MIXED_within_budgets"] = rf["MIXED"]["err_H"] <= 1e-2 and rf["MIXED"]["err_com"] <= 1e-6 and rf["MIXED"]["err_mass"] <= 1e-6
    crit["E6_deterministic_3_repeats"] = all(rf[m]["deterministic_3_repeats"] for m in rf)
    # E7/E8
    crit["E7_SPH_known_fails_preserved_all_precisions"] = bool(e7["known_fail_preserved"]) and all(v["status"] == "FAIL" for sc in e7["precision_variants"].values() for v in sc.values())
    crit["E8_SMS_FP32_FP64_elastic_damage_pass_FP16_BF16_fail"] = (
        e8["elastic_bar"]["FP64"]["status"] == "PASS_SCOPED" and e8["elastic_bar"]["FP32"]["status"] == "PASS_SCOPED"
        and e8["elastic_bar"]["FP16"]["status"] == "FAIL" and e8["elastic_bar"]["BF16"]["status"] == "FAIL"
        and e8["damage_threshold"]["FP64"]["status"] == "PASS_SCOPED" and e8["damage_threshold"]["FP32"]["status"] == "PASS_SCOPED"
        and e8["damage_threshold"]["FP16"]["status"] == "FAIL" and e8["damage_threshold"]["BF16"]["status"] == "FAIL")
    # E9/cpp/mutations/tests
    crit["E9_domain_overflow_saturation_explicit"] = (
        any(c.get("label") == "INT16_T293_scale_1000_EXPLICIT_SATURATION" and c.get("explicit_clamp") for c in e9["checks"])
        and any(c.get("label") == "FP16_water_h293_J_per_kg" and not c.get("finite", True) for c in e9["checks"])
        and any(c.get("label") == "INT32_coord_1e7cm_scale_1000" and not c.get("finite", True) for c in e9["checks"]))
    crit["G_cpp_compiles_and_deterministic_3x"] = cp.returncode == 0 and cpp_data is not None and cpp_data["deterministic_3_repeats"]
    crit["F_all_9_mutations_detected_deterministic_3x"] = bool(mut["all_detected"]) and len(mut["mutants"]) == 9
    crit["unittest_passed"] = exits["unittest"] == 0 and all(v == 0 for k, v in exits.items() if k != "cpp_compile") and exits["cpp_compile"] == 0

    summary = {"package": "AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1", "criteria": crit,
               "criteria_all_pass": all(crit.values()), "independent_review": "REVIEW_PENDING",
               "production_ready": False, "gpu_run": False,
               "known_fails_preserved": {"SPH_B2": "FAIL", "SPH_B4": "FAIL", "SMS_Gate_B": "FAIL"},
               "exit_codes": exits, "elapsed_s_run_all": time.perf_counter() - t_all,
               "python_rss_start_bytes": rss_start, "python_rss_end_bytes": proc.memory_info().rss}

    # ---------- field recommendations computed from evidence ----------
    def has_fail(n): return (s1[f"{n}|same"]["err_value"] or 0) > 1e-3
    verdicts = {
        "active_thermal_temperature_K": "KEEP_FP64" if not has_fail("FP32") else "KEEP_FP64",
        "active_enthalpy_InternalEnergy_J_accumulator": "KEEP_FP64",
        "temperature_derived_fraction_readout": "MIXED",
        "mass_kg_mass_ledger": "KEEP_FP64",
        "mass_kg_storage_fixed_int64_1e-3": "QUANTIZED_CANDIDATE" if w5["FIXED_INT64_SCALE_1e-3kg"]["err_kg"] <= 1e-6 else "BLOCKED",
        "water_sph_volume_ledger_double_fields": "KEEP_FP64",
        "water_sph_particle_positions_local_frame": "MIXED" if all(c["local_frame_err_cm"] <= 1e-2 for c in e5["coordinates"]["cases"]) else "BLOCKED",
        "water_sph_particle_positions_world_absolute": "FP32" if all(c["fp32_world_sep_err_cm"] <= 1e-2 for c in e5["coordinates"]["cases"]) else "BLOCKED",
        "water_sph_pressure_density_velocity_compute": "KEEP_FP64" if e7["known_fail_preserved"] else "BLOCKED",
        "water_sph_production_integration": "BLOCKED",
        "rune_field_delta_accumulator": "QUANTIZED_CANDIDATE" if e3["criteria"]["field_exact_for_exact_integer_reps"] else "BLOCKED",
        "rune_resonance_cost_accumulator": "MIXED" if e3["resonance"]["FP32"]["cost_1000rep_residual"]["rel_err"] <= 1e-6 else "KEEP_FP64",
        "rune_material_thermal_state": "KEEP_FP64",
        "rune_magic_injection_ledger_float_map": "KEEP_FP64",
        "contact_intermediate_arithmetic": "FP32" if max(c4["FP32"]["precision_err_vs_FP64_A_K"], c4["FP32"]["precision_err_vs_FP64_B_K"]) <= 1e-3 else "KEEP_FP64",
        "contact_energy_ledger": "KEEP_FP64",
        "diffusion_field_storage_and_intermediate": "FP32" if diff4["FP32"][-1]["L2_rel"] <= 1e-3 else "KEEP_FP64",
        "spf_matter_separation_geometry_kernel": "KEEP_FP64",
        "spf_stateful_transaction_envelope_scalars": "KEEP_FP64",
        "spf_property_functions_authority": "KEEP_FP64",
        "wms_ids_revisions_epochs_checksums_integers": "KEEP_FP64",
        "wms_serialized_real_numbers_json": "KEEP_FP64",
        "wgs_entity_ids_seeds_revisions": "KEEP_FP64",
        "ars_presentation_transforms_lod": "FP32",
        "sar_memory_mb_exact_accounting": "KEEP_FP64",
        "sms_elastic_damage_precision_candidate": "BLOCKED",
        "sms_fracture_objectivity_solver": "BLOCKED",
        "mc_state_v1_mass_energy_position_ledger": "KEEP_FP64",
        "mc_state_v1_thermal_scalar_storage": "MIXED" if tr["ADAPTIVE_HYSTERESIS"]["within_budget"] else "KEEP_FP64",
        "mc_state_v1_residual_metadata": "MIXED",
        "ui_temperature_display": "FP32",
        "ui_phase_fraction_display": "QUANTIZED_CANDIDATE",
        "quantized_step_0.1_0.01_global": "BLOCKED",
        "fp16_compute_general": "BLOCKED",
        "bf16_compute_general": "BLOCKED",
        "fixed_int16_unbounded": "BLOCKED",
    }
    summary["field_recommendations"] = verdicts
    (PKG / "PRECISION-VERDICTS.json").write_text(json.dumps(verdicts, indent=2, sort_keys=True), encoding="utf-8")

    # sanity: verdict values in allowed set
    allowed = {"KEEP_FP64", "FP32", "MIXED", "QUANTIZED_CANDIDATE", "BLOCKED"}
    summary["verdict_values_valid"] = all(v in allowed for v in verdicts.values())

    # ---------- BENCHMARKS.csv ----------
    rows = []
    for b in (cpp_data["bench"] if cpp_data else []):
        rows.append({"implementation": "C++17_native_CPU_clang", "scenario": "weak_heat_accumulation_" + b["kind"],
                     "n": b["n"], "repeats": 7, "p50_ms": b["p50_ms"], "p95_ms": b["p95_ms"], "throughput_per_s": (b["n"] / (b["p50_ms"] / 1000.0)) if b["p50_ms"] > 0 else None,
                     "ram_peak_bytes": "", "serialized_bytes": "", "metadata_bytes": "", "conversion_cost_ms": "", "note": "emulated formats software; native CPU only, no GPU"})
    for c in (cpp_data["conversion_bench"] if cpp_data else []):
        rows.append({"implementation": "C++17_native_CPU_clang", "scenario": "conversion_FP64_to_FP32_RES_roundtrip", "n": c["n"], "repeats": 7,
                     "p50_ms": c["p50_ms"], "p95_ms": c["p95_ms"], "throughput_per_s": c["n"] / (c["p50_ms"] / 1000.0) if c["p50_ms"] > 0 else None,
                     "ram_peak_bytes": "", "serialized_bytes": "", "metadata_bytes": "", "conversion_cost_ms": c["p50_ms"], "note": "emulated conversion loop"})
    rf = e6["refine_cycles"]["summary"]
    for mode, v in rf.items():
        rows.append({"implementation": "Python_reference_CPU", "scenario": f"adaptive_refine_coarsen_50cycles_{mode}", "n": e6["refine_cycles"]["N"], "repeats": 3,
                     "p50_ms": v["cycle_p50_ms"], "p95_ms": v["cycle_p95_ms"], "throughput_per_s": "",
                     "ram_peak_bytes": "", "serialized_bytes": v["serialized_aggregate_bytes"], "metadata_bytes": v["metadata_bytes"],
                     "conversion_cost_ms": "", "note": "3 repeats deterministic; cycle p50/p95 are per-cycle ms; aggregate snapshot no particles"})
    rows.append({"implementation": "Python_reference_CPU", "scenario": "weak_heat_E1_total_N1e6_best_FP64", "n": 1000000, "repeats": 1,
                 "p50_ms": "", "p95_ms": "", "throughput_per_s": "", "ram_peak_bytes": e1["results"][-1].get("elapsed_s", 0), "serialized_bytes": "", "metadata_bytes": "", "conversion_cost_ms": "",
                 "note": "see e1-weak-heat.json per-rep elapsed_s; Python RSS start/end in evidence/summary.json"})
    rows.append({"implementation": "Python_reference_CPU", "scenario": "python_process_rss", "n": "", "repeats": "", "p50_ms": "", "p95_ms": "", "throughput_per_s": "",
                 "ram_peak_bytes": summary["python_rss_end_bytes"], "serialized_bytes": e6["transitions"]["modes"]["transactions"]["serialized_bytes"], "metadata_bytes": "", "conversion_cost_ms": "",
                 "note": f"process RSS start={rss_start} end={summary['python_rss_end_bytes']}; serialized adaptive scalar snapshot bytes in serialized_bytes; actual RAM and serialized size separate"})
    # add memory/struct rows from cpp
    if cpp_data:
        for k, v in cpp_data["sizeof"].items():
            rows.append({"implementation": "C++17_native_CPU_clang", "scenario": f"sizeof_{k}", "n": "", "repeats": "", "p50_ms": "", "p95_ms": "", "throughput_per_s": "",
                         "ram_peak_bytes": v if isinstance(v, int) else "", "serialized_bytes": "", "metadata_bytes": "", "conversion_cost_ms": "", "note": "real compiled sizeof/bytes"})
    with open(PKG / "BENCHMARKS.csv", "w", newline="", encoding="utf-8") as fh:
        cols = ["implementation", "scenario", "n", "repeats", "p50_ms", "p95_ms", "throughput_per_s", "ram_peak_bytes",
                "serialized_bytes", "metadata_bytes", "conversion_cost_ms", "note"]
        w = csv.DictWriter(fh, fieldnames=cols); w.writeheader()
        for r in rows: w.writerow(r)
    summary["benchmark_rows"] = len(rows)
    summary["verdict_all_research_scoped"] = "PASS_SCOPED" if summary["criteria_all_pass"] and summary["verdict_values_valid"] else "FAIL"
    (EVID / "summary.json").write_text(json.dumps(summary, indent=2, sort_keys=True), encoding="utf-8")
    print(json.dumps({"criteria_all_pass": summary["criteria_all_pass"], "verdict": summary["verdict_all_research_scoped"],
                      "failed": [k for k, v in crit.items() if not v]}, indent=2))
    return 0 if summary["verdict_all_research_scoped"] == "PASS_SCOPED" else 1


if __name__ == "__main__":
    raise SystemExit(main())
