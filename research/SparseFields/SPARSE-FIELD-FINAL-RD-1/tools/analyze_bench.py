#!/usr/bin/env python3
"""Aggregate SPARSE-FIELD-FINAL-RD-1 raw NDJSON into BENCHMARKS.json/csv."""
import csv, hashlib, json, os, math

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
    def get(e,s,v): return by.get(e,{}).get(s,{}).get(v,{})
    def rows(e): return [r for r in results if r["experiment"] == e]
    def rget(r,k,default=0.0): return r.get(k,default)

    muts_norm = [m for m in muts if m.get("category") != "control"]
    controls = [m for m in muts if m.get("category") == "control"]
    mutation_summary = {
        "mutants_total": len(muts_norm),
        "detected": sum(1 for m in muts_norm if m.get("detected")),
        "all_detected": all(m.get("detected") for m in muts_norm),
        "controls_total": len(controls),
        "controls_pass": all(m.get("control_pass") for m in controls),
    }
    checks = {}
    checks["S1_determinism_no_nan"] = {
        "pass": all(r.get("no_nan", True) and r.get("deterministic", True) for r in results),
        "result_rows": len(results),
    }
    # S2 sparse-vs-dense numerical equivalence on same operations.
    s2_items = {
        "E2": get("E2","local_source_N48x48","sparse_full_active_dt_base"),
        "E3": get("E3","hetero_conductivity_interface_N32x16","sparse_hetero_k1_k100"),
        "E4": get("E4","moving_source_block_crossing_N64x32","sparse_full_active"),
        "E8": get("E8","joint_phase_chem_sparse_N32x32","sparse_phase_chem"),
        "E12": get("E12","combined_offline_surrogate_N32x32","sparse_offline_event_snapshot"),
    }
    max_s2 = max((max(rget(r,"error_l2"),rget(r,"error_max")) for r in s2_items.values()), default=0)
    checks["S2_sparse_dense_equivalence"] = {
        "pass": all(rget(r,"parity",False) for r in s2_items.values()) and max_s2 <= 1e-9,
        "max_error_l2_or_max_abs": max_s2,
        "per_scenario": {k: {"error_l2": rget(v,"error_l2"), "error_max": rget(v,"error_max"), "parity": rget(v,"parity")} for k,v in s2_items.items()},
    }
    # S3 conservation.
    normal_rows = [r for r in results if r["experiment"] in ("E1","E2","E3","E4","E5","E8","E9","E10","E11","E12")]
    max_cons = max((rget(r,"conservation_rel") for r in normal_rows if "control" not in r["variant"]), default=0)
    max_flux = max((rget(r,"flux_residual") for r in results if r["experiment"] in ("E1","E2","E3","E4","E8","E12")), default=0)
    checks["S3_conservation"] = {"pass": max_cons <= 1e-10 and max_flux <= 1e-12,
        "max_conservation_rel": max_cons, "max_flux_residual": max_flux}
    # S4 sparse memory/time gain, crossover, fallback overhead, memory cap.
    dense0 = get("E10","fill_sweep_N64x64","dense_SoA_full")
    fills = []
    for f in (4,16,32,48,64):
        r = get("E10","fill_sweep_N64x64",f"sparse_fill_{f}_of_64")
        fills.append({"fill": f/64.0, "total_ms": rget(r,"total_ms_median"), "bytes_per_cell": rget(r,"bytes_per_cell"),
                      "bytes_per_active_cell": rget(r,"bytes_per_active_cell"), "active_blocks": rget(r,"active_blocks"),
                      "speedup_vs_dense": round(dense0["total_ms_median"]/r["total_ms_median"],4) if r.get("total_ms_median") else None})
    sparse_speed_rows = [f for f in fills if f["speedup_vs_dense"] and f["speedup_vs_dense"] > 1.0]
    crossover = None
    for f in fills:
        if dense0.get("total_ms_median") and f["total_ms"] > dense0["total_ms_median"]:
            crossover = f["fill"]; break
    fb = get("E10","rapid_level_churn_N64x64","sparse_churn_dense_fallback_at_2")
    dense_churn = get("E10","rapid_level_churn_N64x64","dense_fixed_reference")
    fb_overhead = (fb["total_ms_median"]/dense_churn["total_ms_median"] - 1.0) if fb.get("total_ms_median") and dense_churn.get("total_ms_median") else None
    mem = get("E10","memory_cap_blocks_4","memory_cap_rejects_extra_blocks")
    empty = get("E1","homogeneous_stable_N64x64","sparse_almost_empty_active")
    dense1 = get("E1","homogeneous_stable_N64x64","dense_SoA_full")
    sleep = get("E1","homogeneous_stable_N64x64","sparse_almost_empty_sleep")
    checks["S4_sparse_gain_fallback"] = {
        "pass": (empty["bytes_per_cell"] < 0.5*dense1["bytes_per_cell"]) and (empty["total_ms_median"] < 0.5*dense1["total_ms_median"])
                and (fb_overhead is not None and fb_overhead <= 0.10) and rget(mem,"active_blocks") == 4 and rget(mem,"aux1") == 8,
        "empty_fill": {"sparse_bytes_per_cell": empty["bytes_per_cell"], "dense_bytes_per_cell": dense1["bytes_per_cell"],
                       "sparse_ms": empty["total_ms_median"], "dense_ms": dense1["total_ms_median"],
                       "sleep_ms": sleep["total_ms_median"], "sleep_blocks_active": sleep["active_blocks"]},
        "fill_sweep": fills, "runtime_crossover_fill_gt": crossover,
        "churn_fallback_overhead": fb_overhead, "churn_fallback_transitions": rget(fb,"fallback_transitions"),
        "churn_no_fallback_ms": get("E10","rapid_level_churn_N64x64","sparse_churn_no_fallback").get("total_ms_median"),
        "memory_cap_rejected": rget(mem,"aux1"), "memory_cap_active_blocks": rget(mem,"active_blocks"),
    }
    # S5 adaptive invariants.
    e5c = get("E5","refine_coarsen_cycles","adaptive_150_cycles")
    e5k = get("E5","constant_preservation","refine_coarsen_all_constant")
    e5f = get("E5","refine_coarsen_cycles","fixed_fine_N128")
    checks["S5_adaptive"] = {
        "pass": e5k["constant_error"] <= 1e-14 and e5c["conservation_rel"] <= 1e-10 and e5c["positivity_min"] >= 0
                and rget(e5c,"parity",False),
        "constant_error": e5k["constant_error"], "conservation_rel": e5c["conservation_rel"],
        "positivity_min": e5c["positivity_min"], "nonlinear_closure_aux1": rget(e5c,"aux1"),
        "adaptive_ms": e5c["total_ms_median"], "fixed_fine_ms": e5f["total_ms_median"],
        "speedup_fixed_over_adaptive": round(e5f["total_ms_median"]/e5c["total_ms_median"],4) if e5c["total_ms_median"] else None,
        "refine_events": rget(e5c,"refine_events"), "coarsen_events": rget(e5c,"coarsen_events"),
    }
    # S6 elliptic correctness/order/gain.
    def getN(N): return [r for r in rows("E6") if r.get("N") == N*N and r["scenario"] == "manufactured_poisson"]
    r63 = getN(63)
    sg63 = {r["variant"]: r for r in r63}
    cg63 = sg63.get("CG_unpreconditioned",{}); mgpcg63 = sg63.get("CG_MG_preconditioned",{}); mg63 = sg63.get("MG_Vcycle_standalone",{})
    jac63 = sg63.get("Jacobi_weighted",{})
    # Jacobi-weighted is only emitted for N<=31; use N=31
    jac31 = {r["variant"]: r for r in getN(31)}.get("Jacobi_weighted",{})
    order_row = get("E6","manufactured_poisson_order","CG_Jacobi_15_31_63")
    checks["S6_elliptic"] = {
        "pass_correctness_order": all(rget(r,"residual_rel",1) <= 1e-10 for r in rows("E6") if r["variant"] != "Jacobi_weighted") and rget(order_row,"order_est") >= 1.7,
        "order_est": rget(order_row,"order_est"), "solution_error_N63": rget(cg63,"error_l2"),
        "cg63_iter": rget(cg63,"iterations"), "mgpcg63_iter": rget(mgpcg63,"iterations"),
        "mgpcg63_iter_gain": round(1 - rget(mgpcg63,"iterations")/max(1,rget(cg63,"iterations")),4),
        "cg63_ms": rget(cg63,"total_ms_median"), "mgpcg63_ms": rget(mgpcg63,"total_ms_median"),
        "mg63_ms": rget(mg63,"total_ms_median"), "jacobi31_iter": rget(jac31,"iterations"), "jacobi31_ms": rget(jac31,"total_ms_median"),
        "cg31_iter": {r["variant"]: r["iterations"] for r in getN(31)}.get("CG_unpreconditioned"),
        "mgpcg_time_gain_vs_cg": round(1 - rget(mgpcg63,"total_ms_median")/max(1e-12,rget(cg63,"total_ms_median")),4),
        "mg_iter_gain_vs_cg": round(1 - rget(mg63,"iterations")/max(1,rget(cg63,"iterations")),4),
        "note": "MGPCG reduces iterations vs CG but V-cycle setup/apply overhead makes wall time slightly worse at N=63 (offline 2D); MG standalone slower than CG; recorded.",
    }
    e7d = get("E7","contrast_dirichlet_neumann","contrast_1e-3_1e3_dirichlet_CG")
    e7n = get("E7","contrast_dirichlet_neumann","neumann_variable_k_CG")
    e7inc = get("E7","contrast_dirichlet_neumann","neumann_incompatible_rejected")
    e7ns = get("E7","contrast_dirichlet_neumann","nonspd_CG_guard_rejected")
    checks["S7_contrast_neumann"] = {
        "pass": e7d["residual_rel"] <= 1e-10 and e7n["residual_rel"] <= 1e-10 and rget(e7d,"error_l2") < 1e-6
                and rget(e7inc,"aux1") == 1 and rget(e7ns,"aux1") == 1 and rget(e7n,"aux1") < 1e-12,
        "contrast_dirichlet": {"residual": e7d["residual_rel"], "error_l2": e7d["error_l2"], "iterations": e7d["iterations"]},
        "neumann_variable_k": {"residual": e7n["residual_rel"], "error_l2": e7n["error_l2"], "iterations": e7n["iterations"], "nullspace_metric": rget(e7n,"aux1")},
        "incompatible_rejected": rget(e7inc,"aux1") == 1, "nonspd_guard_rejected": rget(e7ns,"aux1") == 1,
    }
    # S8 joint fields/phase + snapshot with time contracts.
    e8s = get("E8","joint_phase_chem_sparse_N32x32","sparse_phase_chem")
    e8d = get("E8","joint_phase_chem_sparse_N32x32","dense_phase_chem")
    e9v = get("E9","remote_sleep_event_snapshot_replay","valid_snapshot_reload_replay")
    e9rej = [get("E9","remote_sleep_event_snapshot_replay",v) for v in
             ("missing_pending_rejected","missing_event_tail_rejected","missing_remainder_rejected","stale_generation_rejected")]
    checks["S8_S9_joint_phase_snapshot"] = {
        "pass": e8s["conservation_rel"] <= 1e-10 and e8s["positivity_min"] >= 0 and e8s["parity"]
                and e9v["parity"] and e9v["conservation_rel"] <= 1e-10 and rget(e9v,"wake_events") >= 1
                and rget(e9v,"queue_processed") >= 1 and all(r.get("parity") for r in e9rej),
        "E8": {"conservation_rel": e8s["conservation_rel"], "positivity_min": e8s["positivity_min"],
               "peak_liquid_aux1": rget(e8s,"aux1"), "external_j_aux3": rget(e8s,"aux3"), "error_vs_dense": max(rget(e8s,"error_l2"),rget(e8s,"error_max"))},
        "E9_valid": {"conservation_rel": e9v["conservation_rel"], "wake_events": rget(e9v,"wake_events"),
                     "queue_processed": rget(e9v,"queue_processed"), "snapshot_bytes": rget(e9v,"snapshot_bytes"),
                     "serialize_ms": rget(e9v,"serialize_ms_median"), "parity": e9v["parity"]},
        "E9_rejections": {v: {"parity": r.get("parity"), "tail_rejected": rget(r,"tail_rejected"), "stale_rejected": rget(r,"stale_rejected"),
                              "aux_status": rget(r,"aux1")} for v,r in zip(("missing_pending","missing_event_tail","missing_remainder","stale_generation"), e9rej)},
    }
    e11 = get("E11","long_run_refine_coarsen_cycles","adaptive_300_cycles")
    checks["S10_E11_long_run"] = {
        "pass": e11["conservation_rel"] <= 1e-10 and e11["error_l2"] <= 2e-2 and e11["positivity_min"] >= 0 and rget(e11,"parity",False),
        "conservation_rel": e11["conservation_rel"], "error_l2": e11["error_l2"], "positivity_min": e11["positivity_min"],
        "refine_events": rget(e11,"refine_events"), "coarsen_events": rget(e11,"coarsen_events"),
        "ms": e11["total_ms_median"], "max_content_drift_aux1": rget(e11,"aux1"),
    }
    e12d = get("E12","combined_offline_surrogate_N32x32","dense_reference")
    e12s = get("E12","combined_offline_surrogate_N32x32","sparse_offline_event_snapshot")
    checks["S11_E12_combined_offline"] = {
        "pass": e12s["conservation_rel"] <= 1e-10 and e12s["positivity_min"] >= 0 and e12s["parity"]
                and rget(e12s,"aux5") <= rget(e12s,"aux4") and max(rget(e12s,"error_l2"),rget(e12s,"error_max")) <= 1e-9,
        "dense_ms": e12d["total_ms_median"], "sparse_ms": e12s["total_ms_median"],
        "conservation_rel": e12s["conservation_rel"], "positivity_min": e12s["positivity_min"],
        "error_vs_dense": max(rget(e12s,"error_l2"),rget(e12s,"error_max")),
        "budget_updates": rget(e12s,"aux4"), "used_updates": rget(e12s,"aux5"),
        "queue_processed": rget(e12s,"queue_processed"), "snapshot_bytes": rget(e12s,"snapshot_bytes"),
        "external_j_aux3": rget(e12s,"aux3"), "note": "offline surrogate, NOT UE/TerraLab runtime",
    }
    checks["S12_mutations"] = {"pass": mutation_summary["all_detected"] and mutation_summary["controls_pass"], **mutation_summary}

    out = {
        "schema": "SPARSE-FIELD-FINAL-RD-1-BENCHMARKS-1",
        "units": {"time": "ms", "memory": "bytes"},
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
            "setup_ms_median","solve_ms_median","transfer_ms_median","serialize_ms_median","control_ms_median",
            "residual_rel","solution_l2_rel","solution_max_rel","order_est","conservation_rel","flux_residual",
            "mass_rel","positivity_min","constant_error","error_l2","error_max","error_l2_rel","error_max_rel",
            "analytic_l2","analytic_max","bytes_per_cell","bytes_per_active_cell","peak_mem_bytes",
            "alloc_calls","alloc_bytes","active_blocks","total_blocks","cell_updates","face_fluxes","halo_bytes",
            "cross_level_faces","fallback_transitions","refine_events","coarsen_events","iterations",
            "solver_setup_calls","solver_resolve_calls","snapshot_calls","snapshot_bytes","stale_rejected",
            "alias_rejected","tail_rejected","queue_processed","queue_deferred","wake_events","external_events",
            "aux1","aux2","aux3","aux4","aux5","aux6","deterministic","parity","no_nan","hash","hash_ref"]
    with open(os.path.join(BASE,"BENCHMARKS.csv"),"w",newline="",encoding="utf-8") as f:
        w = csv.DictWriter(f,fieldnames=cols); w.writeheader()
        for r in results: w.writerow({k:r.get(k,"") for k in cols})
    print(json.dumps({"checks": {k: v.get("pass", v.get("pass_correctness_order")) for k,v in checks.items()},
                      "mutation": mutation_summary, "results": len(results)}, indent=2))

if __name__ == "__main__":
    main()
