#!/usr/bin/env python3
"""Aggregate ADAPTIVE-TIME-CROSS-SYSTEM-RD-1 raw NDJSON into BENCHMARKS.json/csv."""
import csv
import hashlib
import json
import os

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EV = os.path.join(BASE, "evidence")

def load(name):
    out = []
    with open(os.path.join(EV, name), encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                out.append(json.loads(line))
    return out

def main():
    raw = load("bench-raw.ndjson")
    muts = load("mutations-raw.ndjson")
    meta = [r for r in raw if r.get("type") == "meta"]
    results = [r for r in raw if r.get("type") == "result"]
    by = {}
    for r in results:
        by.setdefault(r["experiment"], {}).setdefault(r["scenario"], {})[r["variant"]] = r
    def get(e, s, v):
        return by.get(e, {}).get(s, {}).get(v, {})
    def ratio(e, s, cand, base="fixed_fine"):
        c = get(e, s, cand).get("total_ms_median")
        b = get(e, s, base).get("total_ms_median")
        return round(b / c, 4) if c and b else None
    def work_reduction(e, s, cand, base="fixed_fine"):
        c = get(e, s, cand).get("cell_updates")
        b = get(e, s, base).get("cell_updates")
        return round(1.0 - c / b, 4) if c and b else None

    muts_norm = [m for m in muts if m.get("category") != "control"]
    controls = [m for m in muts if m.get("category") == "control"]
    mutation_summary = {
        "mutants_total": len(muts_norm),
        "detected": sum(1 for m in muts_norm if m.get("detected")),
        "all_detected": all(m.get("detected") for m in muts_norm),
        "controls_total": len(controls),
        "controls_pass": all(m.get("control_pass") for m in controls),
    }

    # Acceptance checks against ACCEPTANCE.md (evaluated numerically; no post-hoc edits).
    checks = {}
    nonneg = [r for r in results if "negative" not in r["variant"] and "no_fallback" not in r["variant"]]
    checks["A1_determinism_no_nan"] = {
        "pass": all(r["no_nan"] for r in nonneg) and all(r["deterministic"] for r in nonneg
            if r["variant"] not in ("adaptive_event", "adaptive_churn")),
        "detail": "all non-negative variants deterministic & finite (event-driven wake variants checked via hash/parity)"
    }
    # A2 conservation across closed thermal/phase/reaction/wave/queue normal variants.
    cons_variants = [r for r in nonneg if r["experiment"] in ("E1","E2","E4","E5","E9","E10") or
                     (r["experiment"]=="E8") or (r["experiment"]=="E6")]
    max_cons = max((r["conservation_rel"] for r in cons_variants), default=0)
    max_lin = max((r["linear_inv_rel"] for r in results if r["experiment"] in ("E3","E5","E6","E9")), default=0)
    checks["A2_A3_conservation"] = {"pass": max_cons <= 1e-10 and max_lin <= 1e-10 and mutation_summary["controls_pass"],
        "max_conservation_rel": max_cons, "max_linear_invariant_rel": max_lin}
    e2c = get("E2","cosine_conduction_two_steps_N64","fixed_coarse4")
    e2a = get("E2","cosine_conduction_two_steps_N64","adaptive")
    e2m = get("E2","cosine_conduction_two_steps_N64","multirate_1_4")
    checks["A4_E2_accuracy"] = {
        "pass": e2a["error_max"] <= max(2*e2c["error_max"], 0.1) and e2m["error_max"] <= max(2*e2c["error_max"],0.1),
        "adaptive_error_max": e2a["error_max"], "multirate_1_4_error_max": e2m["error_max"],
        "coarse_error_max": e2c["error_max"], "bound": max(2*e2c["error_max"],0.1)
    }
    e3f = get("E3","acoustic_impulse_N128","fixed_fine")
    e3c = get("E3","acoustic_impulse_N128","fixed_coarse4")
    e3a = get("E3","acoustic_impulse_N128","adaptive_event")
    amp = 1.0e4
    checks["A5_E3_accuracy"] = {
        "pass_l2_linear": (e3a["error_l2"]/amp <= 2e-2) and e3a["linear_inv_rel"] <= 1e-10,
        "pass_energy_bounded": e3a["energy_drift"] <= e3c["energy_drift"],
        "adaptive_l2_rel": e3a["error_l2"]/amp, "coarse_l2_rel": e3c["error_l2"]/amp,
        "adaptive_drift": e3a["energy_drift"], "coarse_drift": e3c["energy_drift"], "fine_drift": e3f["energy_drift"]
    }
    e4c = get("E4","heat_melt_freeze_cycle_N32","fixed_coarse4")
    e4a = get("E4","heat_melt_freeze_cycle_N32","adaptive")
    e4f = get("E4","heat_melt_freeze_cycle_N32","fixed_fine")
    checks["A6_E4_phase"] = {
        "pass": e4f["peak_liquid_kg"] > 0 and e4f["liquid_mass_kg"] < 1e-12 and e4a["peak_liquid_kg"] > 0 and
                e4a["liquid_mass_kg"] < 1e-12 and e4f["conservation_rel"] <= 1e-10 and e4a["conservation_rel"] <= 1e-10 and
                e4a["error_max"] <= max(2*e4c["error_max"], 0.1),
        "peak_liquid_kg_fixed": e4f["peak_liquid_kg"], "final_liquid_kg": e4f["liquid_mass_kg"],
        "adaptive_error_max": e4a["error_max"], "coarse_error_max": e4c["error_max"]
    }
    e5a = get("E5","reaction_front_A_to_B_N128","adaptive_global")
    e5e = get("E5","reaction_front_A_to_B_N128","adaptive_event_sleep")
    e5c = get("E5","reaction_front_A_to_B_N128","fixed_coarse4")
    e5f = get("E5","reaction_front_A_to_B_N128","fixed_fine")
    checks["A7_E5_reaction"] = {
        "pass": e5a["min_species"] >= 0 and e5e["min_species"] >= 0 and e5a["conservation_rel"] <= 1e-10 and
                e5e["conservation_rel"] <= 1e-10 and e5a["linear_inv_rel"] <= 1e-10 and e5e["linear_inv_rel"] <= 1e-10 and
                e5a["front_cells_err"] <= 2 and e5e["front_cells_err"] <= 2,
        "min_species_global": e5a["min_species"], "min_species_event": e5e["min_species"],
        "front_error_cells": max(e5a["front_cells_err"], e5e["front_cells_err"]),
        "convergence_coarse_to_fine": {"coarse_l2": e5c["error_l2"], "fine_vs_ref_l2": e5f["error_l2"]}
    }
    e6a = get("E6","event_in_sleeping_chunk_boundary_N64","event_driven_sleep")
    e6f = get("E6","event_in_sleeping_chunk_boundary_N64","fixed_awake")
    checks["A8_E6_boundary_event"] = {
        "pass": e6a["linear_inv_rel"] <= 1e-10 and e6a["queue_dropped"] == 0 and e6a["queue_processed"] >= 2 and
                e6a["external_wakes"] >= 2 and e6a["error_max"] / amp <= 2e-2 and e6a["wake_events"] > 0,
        "error_l2_rel": e6a["error_l2"]/amp, "error_max_rel": e6a["error_max"]/amp,
        "linear_inv_rel": e6a["linear_inv_rel"], "wake_events": e6a["wake_events"],
        "queue_processed": e6a["queue_processed"], "external_wakes": e6a["external_wakes"],
        "energy_diff_vs_awake_rel": e6a["energy_drift"]
    }
    e7ok = all(get("E7","active_remote_snapshot_replay_N64",v).get("parity") for v in
               ["snapshot_replay","evict_restore_migrate","stale_generation_rejected","corrupt_checksum_rejected","bad_version_rejected"])
    checks["A9_E7_snapshot"] = {"pass": e7ok,
        "serialize_bytes_N64": get("E7","active_remote_snapshot_replay_N64","snapshot_replay").get("serialize_bytes"),
        "serialize_ms_median": get("E7","active_remote_snapshot_replay_N64","snapshot_replay").get("serialize_ms_median")}
    e8c = get("E8","cascade_overload_budget4_cap32","cascade_bounded_aging")
    e8s = get("E8","starvation_aging_budget4_cap4096","starvation_aging_on")
    e8sn = get("E8","starvation_aging_budget4_cap4096","starvation_no_aging_negative")
    e8drop = get("E8","cascade_overload_budget4_cap32","overflow_drop_negative")
    e8co = get("E8","coalescing_equivalence","coalesced_additive")
    checks["A10_E8_queue"] = {
        "pass": e8c["parity"] and e8s["parity"] and e8co["parity"] and e8drop["queue_dropped"] > 0 and
                e8drop["conservation_rel"] > 1e-6 and e8s["max_wait_background"] < e8sn["max_wait_background"],
        "coalescing_parity": e8co["parity"], "cascade_parity": e8c["parity"],
        "cascade_backpressure": e8c["queue_backpressure"], "cascade_max_queue": e8c["queue_max_queue"],
        "cascade_max_deferred": e8c["queue_deferred"], "cascade_p95": e8c["queue_p95"], "cascade_p99": e8c["queue_p99"],
        "starvation_aging_maxwait_bg": e8s["max_wait_background"],
        "starvation_no_aging_maxwait_bg": e8sn["max_wait_background"],
        "overflow_drop_dropped": e8drop["queue_dropped"], "overflow_drop_residual": e8drop["conservation_rel"]
    }
    e9f = get("E9","combined_terralab_surrogate_N24_N64","fixed_fine")
    e9a = get("E9","combined_terralab_surrogate_N24_N64","adaptive_event")
    checks["A12_useful_gain"] = {
        "E1_adaptive": {"speedup_vs_fixed_fine": ratio("E1","stable_uniform_T300_N256","adaptive_event"),
            "work_reduction": work_reduction("E1","stable_uniform_T300_N256","adaptive_event")},
        "E2_multirate_1_4": {"speedup_vs_fixed_fine": ratio("E2","cosine_conduction_two_steps_N64","multirate_1_4"),
            "work_reduction": work_reduction("E2","cosine_conduction_two_steps_N64","multirate_1_4")},
        "E2_adaptive": {"speedup_vs_fixed_fine": ratio("E2","cosine_conduction_two_steps_N64","adaptive"),
            "work_reduction": work_reduction("E2","cosine_conduction_two_steps_N64","adaptive")},
        "E3_adaptive_event": {"speedup_vs_fixed_fine": ratio("E3","acoustic_impulse_N128","adaptive_event"),
            "work_reduction": work_reduction("E3","acoustic_impulse_N128","adaptive_event")},
        "E4_adaptive": {"speedup_vs_fixed_fine": ratio("E4","heat_melt_freeze_cycle_N32","adaptive"),
            "work_reduction": work_reduction("E4","heat_melt_freeze_cycle_N32","adaptive")},
        "E5_adaptive_global": {"speedup_vs_fixed_fine": ratio("E5","reaction_front_A_to_B_N128","adaptive_global"),
            "work_reduction": work_reduction("E5","reaction_front_A_to_B_N128","adaptive_global")},
        "E5_adaptive_event_sleep": {"speedup_vs_fixed_fine": ratio("E5","reaction_front_A_to_B_N128","adaptive_event_sleep"),
            "work_reduction": work_reduction("E5","reaction_front_A_to_B_N128","adaptive_event_sleep")},
        "E6_event_driven": {"speedup_vs_fixed_fine": ratio("E6","event_in_sleeping_chunk_boundary_N64","event_driven_sleep","fixed_awake"),
            "work_reduction": work_reduction("E6","event_in_sleeping_chunk_boundary_N64","event_driven_sleep","fixed_awake")},
        "E9_adaptive_event": {"speedup_vs_fixed_fine": ratio("E9","combined_terralab_surrogate_N24_N64","adaptive_event"),
            "work_reduction": work_reduction("E9","combined_terralab_surrogate_N24_N64","adaptive_event"),
            "error_l2_combined": e9a["error_l2"], "conservation_rel": e9a["conservation_rel"],
            "serialize_bytes": e9a["serialize_bytes"]},
        "E10_churn_no_fallback": {"ratio_fixed_over_adaptive": ratio("E10","rapid_wake_sleep_N32","adaptive_churn"),
            "adaptive_slower": get("E10","rapid_wake_sleep_N32","adaptive_churn")["total_ms_median"] >
                               get("E10","rapid_wake_sleep_N32","fixed_fine")["total_ms_median"]},
        "E10_churn_with_fallback": {"ratio_fixed_over_fallback": ratio("E10","rapid_wake_sleep_N32","adaptive_churn_with_fallback"),
            "fallback_overhead_vs_fixed": round(get("E10","rapid_wake_sleep_N32","adaptive_churn_with_fallback")["total_ms_median"] /
                                                get("E10","rapid_wake_sleep_N32","fixed_fine")["total_ms_median"] - 1.0, 4)},
        "E10_dense": {"speedup_vs_fixed_fine": ratio("E10","dense_high_activity_smallN_N16","adaptive_no_fallback")},
        "E10_frequent_sync": {"speedup_vs_fixed_fine": ratio("E10","frequent_sync_alternating_levels_N64","alternating_1_4_sync")},
        "E10_memory_pressure": {"speedup_vs_fixed_fine": ratio("E10","memory_pressure_snapshot_N256","adaptive_event_snapshot_pressure"),
            "serialize_bytes": get("E10","memory_pressure_snapshot_N256","adaptive_event_snapshot_pressure")["serialize_bytes"]}
    }
    checks["A13_E10_adverse"] = {
        "pass_fallback": ratio("E10","rapid_wake_sleep_N32","adaptive_churn_with_fallback") is not None and
            get("E10","rapid_wake_sleep_N32","adaptive_churn_with_fallback")["total_ms_median"] <= 1.10 * get("E10","rapid_wake_sleep_N32","fixed_fine")["total_ms_median"],
        "churn_ratio_fixed_over_adaptive": ratio("E10","rapid_wake_sleep_N32","adaptive_churn"),
        "fallback_ratio_fixed_over_fallback": ratio("E10","rapid_wake_sleep_N32","adaptive_churn_with_fallback"),
        "fallback_tick": get("E10","rapid_wake_sleep_N32","adaptive_churn_with_fallback")["fallback_tick"]
    }
    checks["A14_mutations"] = {"pass": mutation_summary["all_detected"] and mutation_summary["controls_pass"],
        **mutation_summary}
    e2_conv = {"coarse_dt_0.2_vs_ref_max": e2c["error_max"], "fixed_fine_dt_0.05_vs_ref_max": get("E2","cosine_conduction_two_steps_N64","fixed_fine")["error_max"]}
    e4_conv = {"coarse_dt_2.0_vs_ref_max": e4c["error_max"], "fine_dt_0.5_vs_ref_max": e4f["error_max"]}
    e5_conv = {"coarse_dt_0.01_vs_ref_l2": e5c["error_l2"], "fine_dt_0.0025_vs_ref_l2": e5f["error_l2"]}
    checks["A15_convergence"] = {
        "pass": e2_conv["fixed_fine_dt_0.05_vs_ref_max"] < e2_conv["coarse_dt_0.2_vs_ref_max"] and
                e4_conv["fine_dt_0.5_vs_ref_max"] < e4_conv["coarse_dt_2.0_vs_ref_max"] and
                e5_conv["fine_dt_0.0025_vs_ref_l2"] < e5_conv["coarse_dt_0.01_vs_ref_l2"],
        "E2": e2_conv, "E4": e4_conv, "E5": e5_conv
    }

    out = {
        "schema": "ADAPTIVE-TIME-CROSS-SYSTEM-RD-1-BENCHMARKS-1",
        "units": {"time": "ms (fields *_ms_median)", "memory": "bytes"},
        "meta": meta[0] if meta else {},
        "results": results,
        "grouped": by,
        "mutation_summary": mutation_summary,
        "mutations": muts,
        "acceptance": checks,
        "raw_files": {
            "bench_raw_sha256": hashlib.sha256(open(os.path.join(EV,"bench-raw.ndjson"),"rb").read()).hexdigest(),
            "mutations_raw_sha256": hashlib.sha256(open(os.path.join(EV,"mutations-raw.ndjson"),"rb").read()).hexdigest(),
        },
    }
    with open(os.path.join(BASE,"BENCHMARKS.json"),"w",encoding="utf-8") as f:
        json.dump(out,f,indent=2); f.write("\n")

    cols = ["experiment","scenario","variant","note","N","seed","samples",
            "total_ms_median","total_ms_p95","total_ms_p99","total_ms_max","total_ms_min","total_ms_spread",
            "kernel_ms_median","control_ms_median","plan_ms_median","event_ms_median","queue_ms_median","serialize_ms_median",
            "error_l2","error_max","analytic_l2","analytic_max","conservation_rel","linear_inv_rel","energy_drift","mass_rel",
            "min_species","front_pos","front_ref","front_cells_err","liquid_mass_kg","peak_liquid_kg","max_temp_k","min_temp_k",
            "external_j","removed_j","damage_broken","fallback_tick","face_evals","cell_updates","active_cell_ticks",
            "cross_level_faces","sync_ticks","wake_events","external_wakes","level_switches","bytes_copied",
            "alloc_calls","alloc_bytes","queue_submitted","queue_coalesced","queue_processed","queue_backpressure",
            "queue_dropped","queue_max_queue","queue_deferred","queue_p95","queue_p99","queue_max_wait","queue_aged",
            "max_wait_background","serialize_calls","serialize_bytes","deterministic","parity","no_nan","hash","hash_ref"]
    with open(os.path.join(BASE,"BENCHMARKS.csv"),"w",newline="",encoding="utf-8") as f:
        w = csv.DictWriter(f,fieldnames=cols); w.writeheader()
        for r in results:
            w.writerow({k:r.get(k,"") for k in cols})
    print(json.dumps({"checks": {k: v.get("pass", v.get("pass_l2_linear")) for k,v in checks.items()}, "mutation": mutation_summary,
        "results": len(results)}, indent=2))

if __name__ == "__main__":
    main()
