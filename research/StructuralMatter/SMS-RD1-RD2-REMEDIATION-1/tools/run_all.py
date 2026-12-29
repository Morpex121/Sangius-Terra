"""SMS-RD1-RD2-REMEDIATION-1 runner: CPU-only, validates mandatory results, computes verdicts."""
from __future__ import annotations
import csv, json, math, platform, subprocess, sys, time
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "src"))
from structural_rd import rem_b, rem_c, rem_d, rem_hybrid, rem_oracles  # noqa: E402

ALLOWED = {"PASS", "PASS_SCOPED", "FAIL", "FAIL_SCOPED", "NOT_REACHED",
           "BLOCKED", "NOT_RUN", "MEASURED", "INFO", "CAUGHT", "HARNESS_ERROR"}
LOG = []


def log(*a):
    s = " ".join(str(x) for x in a)
    LOG.append(s); print(s, flush=True)


def check_json_finite(o, path="root"):
    if isinstance(o, dict):
        for k, v in o.items():
            check_json_finite(v, f"{path}.{k}")
    elif isinstance(o, list):
        for i, v in enumerate(o):
            check_json_finite(v, f"{path}[{i}]")
    elif isinstance(o, float):
        if not math.isfinite(o):
            raise ValueError(f"non-finite float at {path}: {o}")


def dump(name, obj):
    check_json_finite(obj, name)
    p = ROOT / "results" / name
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(json.dumps(obj, indent=1, ensure_ascii=False, allow_nan=False),
                 encoding="utf-8")


def row(gate, rid, status, criterion, measured=None, evidence=None):
    if status not in ALLOWED:
        raise ValueError(f"invalid status {status}")
    if status == "PASS" and not criterion:
        raise ValueError(f"PASS without criterion: {rid}")
    return {"gate": gate, "id": rid, "status": status, "criterion": criterion,
            "measured": measured, "evidence": evidence}


def main():
    t_start = time.perf_counter()
    rdir = ROOT / "results"
    logdir = rdir / "logs"; logdir.mkdir(parents=True, exist_ok=True)
    summary = []
    env = {"platform": platform.platform(), "processor": platform.processor(),
           "python": sys.version, "seed": 20261219,
           "numpy": __import__("numpy").__version__,
           "scipy": __import__("scipy").__version__,
           "matplotlib": __import__("matplotlib").__version__,
           "psutil": __import__("psutil").__version__,
           "gpu_ue_rhi": "NOT_RUN"}
    dump("environment.json", env)
    # Gate A: provenance + baseline reproduction produced by separate proven tools
    prov = json.loads((rdir / "A_provenance.json").read_text(encoding="utf-8"))
    base = json.loads((rdir / "A_baseline_reproduction.json").read_text(encoding="utf-8"))
    adv_ok = all(v in ("PASS", "MISMATCH", "MISSING", "WRONG_SHA") for a in
                 (prov["rd1"], prov["rd2"]) for d in a["adversarial"].values()
                 for v in d.values())
    # exact expected adversarial outcomes
    def adv_exact(a):
        ad = a["adversarial"]
        return (all(x == "PASS" for x in ad["clean_LF"].values()) and
                all(x == "PASS" for x in ad["clean_CRLF_normalized"].values()) and
                all(x == "MISMATCH" for x in ad["one_byte_corruption"].values()) and
                all(x == "MISSING" for x in ad["missing_file"].values()) and
                all(x in ("MISMATCH", "WRONG_SHA") for x in ad["wrong_sha"].values()) and
                all(x == "MISMATCH" for x in ad["binary_byte_corruption"].values()))
    a_ok = (base.get("status") == "PASS" and prov["rd1"]["counts"]["raw_match_manifest"] == 22 and
            prov["rd1"]["counts"]["worktree_match_manifest"] == 69 and
            prov["rd2"]["counts"]["raw_match_manifest"] == 27 and
            prov["rd2"]["counts"]["worktree_match_manifest"] == 75 and
            adv_exact(prov["rd1"]) and adv_exact(prov["rd2"]))
    dump("A_summary.json", {"status": "PASS" if a_ok else "FAIL",
                            "rd1_counts": prov["rd1"]["counts"],
                            "rd2_counts": prov["rd2"]["counts"],
                            "adversarial_ok": bool(adv_exact(prov["rd1"]) and adv_exact(prov["rd2"])),
                            "baseline_status": base.get("status"),
                            "baseline_det_diffs": base.get("deterministic_diff_count"),
                            "baseline_timing_diffs": base.get("timing_diff_count"),
                            "mixed_fem_note": "RD1 fem.py mixed EOL special; semantic fallback not PASS"})
    summary.append(row("A", "A_provenance_baseline", "PASS" if a_ok else "FAIL",
                       "committed raw counts 22/69 & 27/75; worktree 69/69 & 75/75; "
                       "adversarial checks exact; baseline det diffs 0",
                       evidence="results/A_provenance.json; results/A_baseline_reproduction.json"))
    # Gate B physical (preserve historical values by reading RD2 worktree read-only)
    hist = ROOT.parents[2] / "Game/docs/STRUCTURAL-MATTER-RD-2/results/all_results.json"
    b = rem_b.run_b_physical(historical_path=hist, log=log)
    dump("B_physical.json", b)
    summary.append(row("B", "B_pd_primary", b["pd_primary_R"]["status"],
                       "through-crack required; G_f_cut=E_frac_cut/A_nominal(0.15); "
                       "spread<=10% and |mean-300|/300<=10%",
                       measured=b["pd_primary_R"], evidence="results/B_physical.json"))
    summary.append(row("B", "B_fem_exact_epsc", b["fem_new"]["status"],
                       "exact energy-consistent eps_c; h-series spread<=10% and "
                       "|mean-300|/300<=10%",
                       measured=b["fem_new"]["primary_stats"], evidence="results/B_physical.json"))
    summary.append(row("B", "B_gate_objective", b["gate_B_objective"]["status"],
                       "both PD primary and FEM primary must pass predeclared goal",
                       measured=b["gate_B_objective"], evidence="results/B_physical.json"))
    summary.append(row("B", "B_fem_unit_oracles",
                       "PASS" if (all(abs(r["ratio_to_target"] - 1.0) <= 1e-6 for r in
                                      b["fem_unit_oracles"]["scalar_integrals"] if r["variant"] == "new_exact")
                                  and b["fem_unit_oracles"]["class_damage_monotone"]
                                  and b["fem_unit_oracles"]["unloading_damage_not_decreased"])
                       else "FAIL",
                       "one-element integral ratio=1 for new exact ec; damage monotone/irreversible",
                       measured={"n_rows": len(b["fem_unit_oracles"]["scalar_integrals"])},
                       evidence="results/B_physical.json"))
    summary.append(row("B", "B_lattice_independent_oracle", "MEASURED",
                       "independent bond enumeration (each undirected bond once, shifts/angles)",
                       measured={"max_rel_diff": max(x["rel_diff"] for g in b["lattice_oracle"]
                                                     for x in g["angles"])},
                       evidence="results/B_physical.json"))
    # Gate C/D experiments
    log("Gate C velocity ledger")
    cv = rem_c.run_c_velocity_ledger()
    dump("C_velocity_ledger.json", cv)
    summary.append(row("C", "C_initial_velocity_ledger", "NOT_REACHED",
                       "W_ext=0 normalized on E0; threshold not reached -> NOT_REACHED",
                       measured=cv, evidence="results/C_velocity_ledger.json"))
    log("Gate C load sweep")
    cs = rem_c.run_c_load_sweep()
    dump("C_load_sweep.json", cs)
    summary.append(row("C", "C_cavity_load_sweep", cs["status"],
                       "first 5 breaks within 1.5dx of hole boundary at 300MPa; "
                       "no-hole controls reported at 300/350MPa",
                       measured=cs["nohole_controls"], evidence="results/C_load_sweep.json"))
    log("Gate C state-based patch")
    sb = rem_c.run_state_based_checks()
    dump("C_state_based.json", sb)
    summary.append(row("C", "C_state_based_affine", sb["status"],
                       "own-virial affine patch u_err<=1e-3 and |sxx/(Eeps)-1|<=0.05",
                       measured={"u_rel_err": sb["u_rel_err_vs_affine"],
                                 "sxx_virial": sb["sxx_over_Eeps_virial_from_forces"]},
                       evidence="results/C_state_based.json"))
    c4e = rem_c.run_c4e_fixed()
    dump("C_c4e_fixed.json", c4e)
    summary.append(row("C", "C4e_temperature_erfc", c4e["temperature_erfc_status"],
                       "1D implicit temperature back node matches RD1 erfc result",
                       measured=c4e["fem_thermoelastic"]["T_back_K"],
                       evidence="results/C_c4e_fixed.json"))
    summary.append(row("C", "C4e_fem_thermoelastic_stress", "MEASURED",
                       "independent FEM thermoelastic stress with explicit BC; "
                       "no self-comparison",
                       measured={"first_element_rel_err": c4e["fem_thermoelastic"]["first_element_rel_err"],
                                 "surface_extrap_rel_err": c4e["fem_thermoelastic"]["surface_extrap_rel_err"]},
                       evidence="results/C_c4e_fixed.json"))
    cph = rem_c.run_phase_temporal_50()
    dump("C_phase_temporal.json", cph)
    summary.append(row("C", "F2_phase_temporal_50", cph["status"],
                       "temporal 0D cycle solver 50 cycles: cycle enthalpy error<=1e-9 J, "
                       "plateau violations=0, enthalpy balance<=1e-6 J; map test separated",
                       measured=cph["temporal_cycles_50"]["max_cycle_enthalpy_error_J"],
                       evidence="results/C_phase_temporal.json"))
    # Gate D adaptive + hybrid
    log("Gate D adaptive study")
    adr = rem_d.run_adaptive_study()
    dump("D_adaptive.json", adr)
    summary.append(row("D", "D_adaptation_study", adr["status"],
                       "all listed invariants in verdict; observed errors not bounds; "
                       "crack info preserved; external storage readback",
                       measured=adr["invariant_verdict"], evidence="results/D_adaptive.json"))
    hs = rem_hybrid.uniform_static_check()
    dump("D_hybrid_static.json", hs)
    hs_ok = (hs["uniform_force_rel_err"] <= 1e-9 and hs["reaction_balance_rel_err"] <= 1e-9 and
             hs["energy_rel_err"] <= 1e-9 and hs["interface_u_rel_err"] <= 1e-6 and
             hs["mass_rel_err"] <= 1e-12)
    summary.append(row("D", "E1_hybrid_static_uniform", "PASS" if hs_ok else "FAIL",
                       "force constant/reaction/energy/mass/interface mass and u checks",
                       measured={"uniform_force_rel_err": hs["uniform_force_rel_err"],
                                 "reaction_balance_rel_err": hs["reaction_balance_rel_err"],
                                 "energy_rel_err": hs["energy_rel_err"]},
                       evidence="results/D_hybrid_static.json"))
    hw = rem_hybrid.wave_reflection_check()
    dump("D_hybrid_wave_reflection.json", hw)
    refl_ok = (hw["hybrid_mid"]["T_fraction"] - hw["hybrid_end"]["T_fraction"] > 0.5 and
               hw["fine_mid"]["T_fraction"] - hw["fine_end"]["T_fraction"] > 0.5 and
               hw["hybrid_end"]["energy_drift_rel"] <= 1e-4 and
               hw["fine_end"]["energy_drift_rel"] <= 1e-4 and
               hw["hybrid_end"]["momentum_abs_change"] <= 1e-9)
    summary.append(row("D", "E1_hybrid_wave_reflection", "PASS" if refl_ok else "FAIL",
                       "free-end reflection observed: T_mid-T_end>0.5 for hybrid and fine; "
                       "final energy drift<=1e-4; momentum<=1e-9",
                       measured={"hybrid_T_mid": hw["hybrid_mid"]["T_fraction"],
                                 "hybrid_T_end": hw["hybrid_end"]["T_fraction"],
                                 "fine_T_mid": hw["fine_mid"]["T_fraction"],
                                 "fine_T_end": hw["fine_end"]["T_fraction"]},
                       evidence="results/D_hybrid_wave_reflection.json"))
    e4 = rem_hybrid.double_count_oracle(rem_hybrid.hybrid.HybridRod1D())
    e4b = rem_hybrid.double_count_oracle(rem_hybrid.hybrid.HybridRod1D(interface_mass_bug=True))
    dump("D_hybrid_double_count.json", {"baseline": e4, "mutant_interface_mass_bug": e4b,
                                        "baseline_pass": e4["pass"], "mutant_pass": e4b["pass"]})
    summary.append(row("D", "E4_double_count_oracle", "PASS" if (e4["pass"] and not e4b["pass"]) else "FAIL",
                       "executable oracle passes baseline and rejects interface mass double-count",
                       measured={"baseline": e4["pass"], "mutant": e4b["pass"]},
                       evidence="results/D_hybrid_double_count.json"))
    summary.append(row("D", "D3_ghost_dynamic", "BLOCKED",
                       "dynamic ghost layer not implemented; static ghost only in RD2",
                       measured={"gap": "time-dependent affine ghost dynamics not implemented"},
                       evidence="RD2 OPEN-BLOCKERS SM2-D1 preserved"))
    summary.append(row("E", "E2_crack_through_interface", "BLOCKED",
                       "1D hybrid has elastic FEM side; 2D damage hybrid not implemented",
                       measured={"gap": "no 2D damage-capable FEM/PD crack crossing"},
                       evidence="results/D_hybrid_static.json; RD2 SM2-E1 preserved"))
    summary.append(row("F", "F3_am_sph_integration", "BLOCKED",
                       "canonical water/phase contract + PROPERTY_SOURCE_SPLIT unresolved",
                       measured={"gap": "AM/SPH bridge requires owner contract"},
                       evidence="results/F_contracts.json"))
    # Gate E mutations result (produced by tools/run_mutations.py)
    mpath = rdir / "E_mutations.json"
    if mpath.exists():
        mut = json.loads(mpath.read_text(encoding="utf-8"))
        all_ok = mut.get("all_baseline_pass") and mut.get("all_mutants_caught") and \
            all(m.get("changed_path_executed") for m in mut.get("mutations", []))
        summary.append(row("E", "E_real_code_mutations", "PASS" if all_ok else "FAIL",
                           "baseline passes and each mutant changed execution path + oracle catches",
                           measured={"n_mutations": len(mut.get("mutations", []))},
                           evidence="results/E_mutations.json"))
    else:
        summary.append(row("E", "E_real_code_mutations", "NOT_RUN",
                           "tools/run_mutations.py not executed", evidence="results/E_mutations.json"))
    # Gate F contracts result (produced by tools/contracts_check.py)
    fpath = rdir / "F_contracts.json"
    if fpath.exists():
        fc = json.loads(fpath.read_text(encoding="utf-8"))
        f_ok = fc.get("status") in ("PASS", "PASS_SCOPED")
        summary.append(row("F", "F_contracts_scope", fc.get("status", "MEASURED"),
                           "read-only contract scope/ownership/wording checks; no new contracts",
                           measured=fc.get("checks", {}), evidence="results/F_contracts.json"))
    else:
        summary.append(row("F", "F_contracts_scope", "NOT_RUN",
                           "tools/contracts_check.py not executed", evidence="results/F_contracts.json"))
    summary.append(row("G", "RD3_impact_handoff", "INFO",
                       "RD3 read-only impact map; RD3 not edited and not accepted",
                       measured={"observed_head": "51b708d01fa02fc25f1c6ddbb5b1da6b23342b49"},
                       evidence="RD3-IMPACT.md"))
    # compatibility gate summary + validation
    gate_status = {}
    for g in ["A", "B", "C", "D", "E", "F", "G"]:
        sts = [r["status"] for r in summary if r["gate"] == g]
        gate_status[g] = ("HARNESS_ERROR" if "HARNESS_ERROR" in sts else
                          "FAIL" if "FAIL" in sts or "FAIL_SCOPED" in sts else
                          "PARTIAL" if ("NOT_REACHED" in sts or "BLOCKED" in sts or "PARTIAL" in sts) else
                          "NOT_RUN" if all(x == "NOT_RUN" for x in sts) else
                          "PASS_SCOPED" if all(x in ("PASS", "PASS_SCOPED", "MEASURED", "CAUGHT", "INFO") for x in sts)
                          else "PARTIAL")
    gate_status["G"] = "REVIEW_PENDING"
    summary_obj = {"schema": "sms-remediation-summary.v1",
                   "status": "REMEDIATION_CANDIDATE_LOCAL",
                   "gate_status": gate_status,
                   "review": "REVIEW_PENDING",
                   "summary": summary,
                   "wall_s": time.perf_counter() - t_start}
    # validate all statuses and required kinds
    bad = [r for r in summary if r["status"] not in ALLOWED]
    if bad:
        raise RuntimeError(f"invalid status rows: {bad}")
    dump("summary.json", summary_obj)
    with open(rdir / "summary.csv", "w", encoding="utf-8", newline="") as f:
        w = csv.writer(f); w.writerow(["gate", "id", "status", "criterion"])
        for r in summary:
            w.writerow([r["gate"], r["id"], r["status"], r["criterion"]])
    (logdir / "run_all.log").write_text("\n".join(LOG) + "\n", encoding="utf-8")
    log("SUMMARY", gate_status, "wall", round(summary_obj["wall_s"], 1))


if __name__ == "__main__":
    main()
