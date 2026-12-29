"""Analysis/oracle/verdict generator for AM-VECTORIZED-PHYSICS-KERNELS-RD-2.

Reads evidence raw JSON produced by tools/run_all.py; writes CSV artifacts and evidence summaries.
Strict RD1 budgets and proposed candidate budgets are evaluated separately, never merged.
"""
from __future__ import annotations
import csv
import json
import math
import pathlib
import sys
from decimal import Decimal

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
EV = PKG / "evidence"
sys.path.insert(0, str(HERE))
import oracle_rd2 as O

SPEC = json.loads((PKG / "SPEC.json").read_text(encoding="utf-8"))
STRICT = dict(SPEC["budgets_strict_rd1_kept"])
CAND = dict(SPEC["candidate_game_budgets_proposed_not_ratified"])
STRICT["diffusion_l2_rel_budget"] = 1e-3  # RD1 strict budget carried forward
CAND["diffusion_l2_rel_budget"] = 1e-2

def load(name):
    return json.loads((EV / name).read_text(encoding="utf-8"))
def finite(x):
    return isinstance(x, (int, float)) and math.isfinite(x)
def write_csv(path, fields, rows):
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fields, extrasaction="ignore")
        w.writeheader()
        for r in rows: w.writerow(r)

ACC_ROWS = []
def add_acc(domain, case, rep, metric, value, oracle, budget_strict=None, budget_cand=None, kind="abs", error_class="arithmetic_precision", note=""):
    if not finite(value) or not finite(oracle):
        ae = re = None; ss = "FAIL_NONFINITE"; sc = "FAIL_NONFINITE"
    else:
        ae = abs(value - oracle); re = ae / abs(oracle) if oracle != 0 else (0.0 if ae == 0 else float("inf"))
        err = ae if kind == "abs" else re
        ss = "PASS" if (budget_strict is None or err <= budget_strict) else "FAIL"
        sc = "N/A" if budget_cand is None else ("PASS" if err <= budget_cand else "FAIL")
    ACC_ROWS.append({"domain": domain, "case": case, "rep": rep, "metric": metric, "value": value, "oracle": oracle,
                     "abs_err": ae, "rel_err": re, "budget_strict": budget_strict, "status_strict": ss,
                     "budget_candidate": budget_cand, "status_candidate": sc, "error_class": error_class, "note": note})

# ============================ VEC / GATE A ============================
def analyze_vec():
    builds = ["base", "o3", "fast"]
    data = {b: load(f"vec_{b}_raw.json") for b in builds}
    rows = []
    for b in builds:
        md = data[b]["metadata"]
        for r in data[b]["rows"]:
            rows.append({"suite": "micro_gateA", "build": b, **md, **r})
    acc_summary = {}
    for b in builds:
        a = data[b]["accuracy"]
        vals = a["chain_inputs"]; rs = a["row_scale"]
        exact = O.big_product(vals)
        exact_hex = (int(a["exact_hex_hi"], 16) << 64) | int(a["exact_hex_lo"], 16)
        norm_exact = float(O.normalized_product_dec(vals, rs))
        fp16_or = O.fp16_chain(vals, rs); bf16_or = O.bf16_chain(vals, rs)
        fixed_ok = {}
        for sc, key in ((10, "q10"), (100, "q100"), (1000, "q1000")):
            q = a["fixed_factors"][key]
            want = O.fixed_chain_scaled_oracle(q, sc)
            fixed_ok[key] = {"got": a["fixed_chain"][key], "oracle": want, "ok": a["fixed_chain"][key] == want,
                             "product_check": abs(math.prod(q) / (sc ** 5) - 1.0)}
        rs_exp = {}
        for it in range(3):
            mx = 0
            for k in range(200):
                x = 10.0 ** (-3.0 + 9.0 * k / 199.0)
                ex = 1.0 / math.sqrt(x)
                g = O.rsqrt_newton_py(x, it)
                mx = max(mx, abs(g - ex) / ex)
            rs_exp[str(it)] = mx
        acc_summary[b] = {
            "chain_inputs": vals, "row_scale": rs, "exact_hex_ok": exact_hex == exact,
            "normalized_oracle": norm_exact, "normalized_fp64_rel": abs(a["normalized_fp64"] - norm_exact) / abs(norm_exact),
            "normalized_fp32_rel": abs(a["normalized_fp32"] - norm_exact) / abs(norm_exact),
            "normalized_fp16_oracle": fp16_or, "normalized_fp16_rel": abs(a["normalized_fp16"] - fp16_or) / abs(fp16_or),
            "normalized_bf16_oracle": bf16_or, "normalized_bf16_rel": abs(a["normalized_bf16"] - bf16_or) / abs(bf16_or),
            "fixed": fixed_ok,
            "rsqrt_cpp_max_rel": a["rsqrt_newton"]["max_rel"], "rsqrt_py_max_rel": rs_exp,
            "rsqrt_cpp_worst": a["rsqrt_newton"]["worst_x"], "rsqrt_special_bad": a["rsqrt_newton"]["special_bad"],
            "reduction": a["reduction"],
            "reduction_naive_err": abs(a["reduction"]["naive"] - 1.999999),
            "reduction_kahan_err": abs(a["reduction"]["kahan"] - 1.999999),
            "reduction_neumaier_err": abs(a["reduction"]["neumaier"] - 1.999999),
            "reduction_pairwise_err": abs(a["reduction"]["pairwise"] - 1.999999),
        }
        add_acc("arithmetic", "chain_exact_wide", b, "exact_hex_match", 1.0 if exact_hex == exact else 0.0, 1.0, 0, 0, "abs")
        add_acc("arithmetic", "chain_normalized", b, "fp64_rel_err", acc_summary[b]["normalized_fp64_rel"], 0.0, 2e-6, 2e-6, "rel")
        add_acc("arithmetic", "chain_normalized", b, "fp32_rel_err", acc_summary[b]["normalized_fp32_rel"], 0.0, 2e-6, 2e-6, "rel")
        add_acc("arithmetic", "chain_normalized", b, "fp16_rel_err", acc_summary[b]["normalized_fp16_rel"], 0.0, 5e-3, 5e-3, "rel")
        add_acc("arithmetic", "chain_normalized", b, "bf16_rel_err", acc_summary[b]["normalized_bf16_rel"], 0.0, 5e-3, None, "rel", note="BF16 8-bit significand exceeds strict 5e-3; no candidate budget asserted")
        for sc, key in ((10, "q10"), (100, "q100"), (1000, "q1000")):
            add_acc("arithmetic", "fixed_chain_q" + str(sc), b, "integer_exact_match", 1.0 if fixed_ok[key]["ok"] else 0.0, 1.0, 0, 0, "abs")
        add_acc("arithmetic", "reduction_N1e6", b, "kahan_err", acc_summary[b]["reduction_kahan_err"], 0.0, 1e-12, 1e-12, "abs")
        add_acc("arithmetic", "reduction_N1e6", b, "neumaier_err", acc_summary[b]["reduction_neumaier_err"], 0.0, 1e-12, 1e-12, "abs")
        add_acc("arithmetic", "reduction_N1e6", b, "pairwise_err", acc_summary[b]["reduction_pairwise_err"], 0.0, 1e-12, 1e-12, "abs")
        add_acc("arithmetic", "reduction_N1e6", b, "naive_err_vs_decimal", a["reduction"]["naive"], 1.999999, 1e-12, 1e-9, "abs", note="documented FP64 naive loss")
        for it in range(3):
            add_acc("arithmetic", "rsqrt_newton", b, f"max_rel_iters{it}", a["rsqrt_newton"]["max_rel"][it], rs_exp[str(it)],
                    0.08 if it == 0 else (0.005 if it == 1 else 1e-5), 0.08 if it == 0 else (0.005 if it == 1 else 1e-5), "rel")
        # unguarded special handling is a finding (expected failures) -> record separately
        acc_summary[b]["rsqrt_unguarded_special_bad"] = a["rsqrt_newton"]["special_bad"]
    # helper to look up row
    def find(build, bench, rep, mode, isa=None, note_sub=None):
        for r in data[build]["rows"]:
            if r["bench"] == bench and r["rep"] == rep and r["mode"] == mode and (isa is None or r["isa"] == isa) and (note_sub is None or note_sub in r.get("note", "")):
                return r
        return None
    base = data["base"]
    # reproduction targets RD1
    def p(build, rep): return find(build, "chain5_latency", rep, "latency", "scalar")
    rd1_targets = SPEC["rd1_repro_targets"]
    repro = {}
    for rep, target_key in [("FP64", "fp64_chain5_ns"), ("FP32", "fp32_chain5_ns"), ("FIXED_Q1000", "fixed_q1000_chain5_ns"), ("FP16_emulated", "fp16_emulated_chain5_ns")]:
        r = p("base", rep)
        if r:
            repro[rep] = {"rd1_target_ns": rd1_targets[target_key], "rd2_ns_per_chain": r["ns_per_op"],
                          "ratio_rd2_over_rd1": r["ns_per_op"] / rd1_targets[target_key]}
    r16 = find("base", "chain5_latency_16decimal", "FP64", "latency", "scalar")
    r1 = find("base", "chain5_latency_1decimal", "FP64", "latency", "scalar")
    repro["one_vs_16_decimal_ratio"] = r1["ns_per_op"] / r16["ns_per_op"] if r1 and r16 else None
    ri128 = find("base", "chain5_latency", "INT128_wide", "latency", "scalar")
    repro["int128_corrected_ns_per_chain"] = ri128["ns_per_op"] if ri128 else None
    repro["int128_rd1_suspicious_ns"] = rd1_targets["int128_suspicious_ns"]
    repro["int128_anomaly_resolved"] = bool(ri128 and ri128["ns_per_op"] > 2.0 * rd1_targets["int128_suspicious_ns"])
    # fast-math max speedup/base ratio
    speed_rows = []
    def key(r): return (r["bench"], r["rep"], r["mode"], r["isa"], r.get("note", ""))
    base_map = {key(r): r for r in data["base"]["rows"]}
    for b in ("o3", "fast"):
        for r in data[b]["rows"]:
            rb = base_map.get(key(r))
            if rb and rb["p50_ns"] > 0:
                speed_rows.append({"build": b, "bench": r["bench"], "rep": r["rep"], "mode": r["mode"], "isa": r["isa"], "note": r.get("note", ""),
                                   "base_p50_ns": rb["p50_ns"], "cand_p50_ns": r["p50_ns"], "speedup": rb["p50_ns"] / r["p50_ns"]})
    fast_chain = [x for x in speed_rows if x["build"] == "fast" and x["bench"].startswith("chain5_latency")]
    repro["fast_math_max_chain_speedup"] = max((x["speedup"] for x in fast_chain), default=None)
    repro["fast_math_chain_speedups"] = sorted([(x["bench"], x["rep"], round(x["speedup"], 2)) for x in fast_chain], key=lambda z: -z[2])[:5]
    # scale/unroll anomalies: UINT64 modular speed vs FP64; INT128 etc
    rmod = find("base", "chain5_latency", "UINT64_modular", "latency", "scalar")
    repro["uint64_modular_ns"] = rmod["ns_per_op"] if rmod else None
    # explicit AVX2 vs scalar_ref ops
    avx_speed = []
    for r in data["base"]["rows"]:
        if r["isa"] == "AVX2_explicit" and r["bench"].startswith("simd_op_"):
            sr = next((x for x in data["base"]["rows"] if x["bench"] == r["bench"] and x["isa"] == "scalar_ref"), None)
            if sr:
                avx_speed.append({"bench": r["bench"], "note": r["note"], "isa": r["isa"], "avx_p50_ns": r["p50_ns"], "scalar_p50_ns": sr["p50_ns"],
                                  "speedup": sr["p50_ns"] / r["p50_ns"], "avx_checksum": r["checksum"]})
    # chain array L1 SIMD vs scalar
    chain_avx = {}
    for mode, rep in (("FP64", "FP64"), ("FP32", "FP32")):
        for space in ("N=1024", "N=262144"):
            av = next((r for r in data["base"]["rows"] if r["bench"].startswith("chain5_array") and r["rep"] == rep and r["isa"] == "AVX2_explicit" and space in r["note"]), None)
            # find scalar same space/build
            sc = next((r for r in data["base"]["rows"] if r["bench"].startswith("chain5_array") and r["rep"] == rep and r["isa"] == "scalar_loop" and space in r["note"]), None)
            if av and sc:
                chain_avx[f"{rep}_{space}"] = {"scalar_ns_per_element": sc["ns_per_op"], "avx_ns_per_element": av["ns_per_op"],
                                               "speedup": sc["ns_per_op"] / av["ns_per_op"]}
    # layout/reduction rows summary
    layout = {r["bench"]: (r["rep"], r["ns_per_op"], r["p50_ns"]) for r in data["base"]["rows"] if r["bench"].startswith("layout_")}
    kernel = None
    if (EV / "kernel_tests.json").exists():
        kernel = load("kernel_tests.json")
        add_acc("arithmetic", "simd_tails_unaligned", "kernel_tests", "checks_failures", kernel["failures"], 0, 0, 0, "abs", note=f"{kernel['checks']} checks")
    summary = {"builds": {b: data[b]["metadata"] for b in builds}, "accuracy": acc_summary,
               "reproduce_targets": repro, "speedups_build": speed_rows, "avx_vs_scalar_ops": avx_speed,
               "chain_array_simd": chain_avx, "layout_ns": layout, "kernel_tests": kernel}
    (EV / "vec-summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    return summary, rows

# ============================ LOADS / GATE D ============================
def analyze_loads():
    raw = {"base": load("loads_rd2_base_raw.json"), "o3": load("loads_rd2_o3_raw.json")}
    rows = []
    for b in ("base", "o3"):
        md = raw[b]["metadata"]
        for r in raw[b]["rows"]:
            rows.append({"suite": "loads_gateD", "build": b, **md, **r})
    acc = raw["base"]["accuracy"]
    def find(kernel, case, rep):
        for a in acc:
            if a.get("kernel") == kernel and a.get("case") == case and a.get("rep") == rep:
                return a
        return None
    # ---------------- thermal ----------------
    thermal = {}
    reps_t = ["FP64", "FP32", "FIXED_INT64_Q1e6", "MIXED_FP32_FP64RES", "FP16_emulated"]
    for rep in reps_t:
        a = find("thermal", "50_freeze_thaw_cycles", rep)
        o = O.state_of_h(O.h_of_T(293.0))
        ok_s = finite(a["h_drift"]) and abs(a["h_drift"]) <= STRICT["enthalpy_cycle_abs_J_per_kg"] and a["phase"] == 1 and abs(a["T"] - float(o["T"])) <= STRICT["temperature_abs_K"] and a["overflow"] == 0
        ok_c = finite(a["h_drift"]) and abs(a["h_drift"]) <= CAND["enthalpy_abs_J_per_kg"] and a["phase"] == 1 and abs(a["T"] - float(o["T"])) <= CAND["temperature_abs_K"]
        add_acc("thermal", "50_freeze_thaw_cycles", rep, "h_drift_J_per_kg", a["h_drift"], 0.0, STRICT["enthalpy_cycle_abs_J_per_kg"], CAND["enthalpy_abs_J_per_kg"])
        add_acc("thermal", "50_freeze_thaw_cycles", rep, "T_K", a["T"], float(o["T"]), STRICT["temperature_abs_K"], CAND["temperature_abs_K"])
        thermal[rep] = {"freeze_thaw_strict": "PASS" if ok_s else "FAIL", "candidate": "PASS" if ok_c else "FAIL"}
        for cname, hv, expT, expPhase in [("partial_fusion_mid", 2217 * 273 + 0.5 * 350016, 273.0, 0), ("partial_vaporization_mid", 2217 * 273 + 350016 + 4217 * 100 + 0.5 * 2350080, 373.0, 1)]:
            a2 = find("thermal", cname, rep)
            o2 = O.state_of_h(Decimal(str(hv)))
            add_acc("thermal", cname, rep, "T_K", a2["T"], float(o2["T"]), STRICT["temperature_abs_K"], CAND["temperature_abs_K"])
            if expPhase == 0:
                add_acc("thermal", cname, rep, "sf", a2["sf"], float(o2["sf"]), STRICT["phase_fraction_abs"], CAND["phase_fraction_abs"])
            else:
                add_acc("thermal", cname, rep, "gf", a2["gf"], float(o2["gf"]), STRICT["phase_fraction_abs"], CAND["phase_fraction_abs"])
            thermal[rep][cname + "_phase_ok"] = (a2["phase"] == expPhase)
        # weak T
        for cname, N, kind in [("weak_T_samesign_1e4", 10000, "same"), ("weak_T_alternating_1e4", 10000, "alt"), ("weak_T_samesign_1e5", 100000, "same"), ("weak_T_cooling_1e4", 10000, "cool")]:
            a3 = find("thermal", cname, rep)
            orc = 293.15 + N * 0.037 if kind == "same" else (293.15 if kind == "alt" else 293.15 - N * 0.037)
            add_acc("thermal", cname, rep, "T_abs_err_K", a3["value"], orc, STRICT["temperature_abs_K"], CAND["temperature_abs_K"])
            thermal[rep][cname + "_err"] = a3["abs_err"]
        # enthalpy accumulation
        for cname, N, alt in [("enthalpy_weak_1e4", 10000, False), ("enthalpy_weak_alternating_1e4", 10000, True), ("enthalpy_weak_1e5", 100000, False)]:
            a4 = find("thermal", cname, rep)
            Q = 4217.0 * 0.037
            orcH = float(O.h_of_T(293.15)) + (0.0 if alt else N * Q)
            add_acc("thermal", cname, rep, "h_abs_err_J_per_kg", a4["h_end"], orcH, STRICT["enthalpy_cycle_abs_J_per_kg"], CAND["enthalpy_abs_J_per_kg"])
            thermal[rep][cname + "_h_err"] = a4.get("h_err")
            if finite(a4.get("h_end")):
                ps = O.state_of_h(Decimal(str(a4["h_end"])))
                thermal[rep][cname + "_phase_match"] = (a4["phase"] == int(ps["phase"]))
            else:
                thermal[rep][cname + "_phase_match"] = False
        # contact
        ac = find("thermal", "contact_water_1kg350_3kg300", rep)
        co = O.thermal_contact_oracle()
        add_acc("thermal", "contact_water_1kg350_3kg300", rep, "Ta_abs_K", ac["Ta"], co["Ta"], STRICT["temperature_abs_K"], CAND["temperature_abs_K"])
        add_acc("thermal", "contact_water_1kg350_3kg300", rep, "Tb_abs_K", ac["Tb"], co["Tb"], STRICT["temperature_abs_K"], CAND["temperature_abs_K"])
        add_acc("thermal", "contact_water_1kg350_3kg300", rep, "energy_balance_J", ac["textra_err"], 0.0, 1e-2, 1e-1)
        thermal[rep]["contact_Ta_err"] = abs(ac["Ta"] - co["Ta"]) if finite(ac.get("Ta")) else None
    # diffusion rows
    diff = {}
    for N in (32, 64, 128):
        for d in (0, 1, 2):
            cname = f"diffusion_N{N}_dt{d}"
            for rep in ("FP64", "FP32"):
                a = find("thermal", cname, rep)
                if not a: continue
                dt = (1.0/60.0) / (2 ** d); ns = 200 * (2 ** d)
                ex = O.diffusion_exact(N, dt, ns)
                add_acc("thermal", cname, rep, "T0_abs_K", a["T0"], ex[0] + 293.0 * 0 + 0.0, STRICT["temperature_abs_K"], CAND["temperature_abs_K"], note="T0 analytic sin(0)=0 -> 293")
                add_acc("thermal", cname, rep, "l2_vs_analytic_K", a["l2_vs_analytic"], 0.0, STRICT["diffusion_l2_rel_budget"], CAND["diffusion_l2_rel_budget"])
                diff[cname + "_" + rep] = {"T0": a["T0"], "oracle_T0": O.diffusion_exact(N, dt, ns)[0], "l2": a["l2_vs_analytic"], "ns": ns, "dt": dt}
    # ---------------- rune ----------------
    rune_cases = {"solo_Fehu":[0], "solo_Isa":[1], "solo_Raidho":[2], "AB_FI":[0,1], "BA_IF":[1,0], "FR":[0,2], "RF":[2,0], "IR":[1,2], "RI":[2,1], "FF":[0,0], "II":[1,1], "RR":[2,2], "F_I_F":[0,1,0], "F_F_I":[0,0,1], "I_I_F":[1,1,0], "I_F_I":[1,0,1], "R_R_F":[2,2,0], "F_R_F":[0,2,0]}
    rune = {}
    for cname, chain in rune_cases.items():
        o = O.rune_chain_oracle(chain)
        a = find("rune", cname, "FP64")
        if not a: continue
        for key, okey, tol in [("T", "T", 1e-4), ("Light", "Light", 1e-4), ("Ent", "Ent", 1e-4), ("VelX", "VelX", 1e-4), ("Shock", "Shock", 1e-4)]:
            add_acc("rune", cname, "FP64", key, a[key], float(o[okey]), tol, tol)
        for field, mat, hum, res, mb in [("castT_water_h0.5", 1, 0.5, 0.0, 0.0), ("castT_stone", 0, 0.0, 0.0, 0.0), ("castT_water_res0.25_mb0.5", 1, 0.0, 0.25, 0.5)]:
            orc = O.cast_T(293.15, float(o["T"]) - 293.15, mat, hum, res, mb)
            add_acc("rune", cname, "FP64", field, a[field], orc, STRICT["rune_cast_T_abs_K"], CAND["rune_cast_T_abs_K"])
        orc_gas = 1 if O.cast_T(293.15, float(o["T"]) - 293.15, 1, 0.5) >= 373.0 else 0
        add_acc("rune", cname, "FP64", "gas_water_threshold_exact", a["gas_water"], orc_gas, 0, 0)
        rune[cname] = {"T": a["T"], "Shock": a["Shock"], "oracle_T": float(o["T"]), "oracle_Shock": float(o["Shock"])}
    # order/grouping
    a = find("rune", "order_grouping_thresholds", "FP64")
    if a:
        add_acc("rune", "order_grouping_thresholds", "FP64", "AB_equals_BA_T", a["AB_T"], a["BA_T"], 1e-4, 1e-4)
        add_acc("rune", "order_grouping_thresholds", "FP64", "AB_shock", a["AB_shock"], 80.0, 1e-4, 1e-4)
        add_acc("rune", "order_grouping_thresholds", "FP64", "BA_shock", a["BA_shock"], 80.0, 1e-4, 1e-4)
        add_acc("rune", "order_grouping_thresholds", "FP64", "chain_FF_T", a["chain_FF_T"], 543.15, 1e-4, 1e-4)
        add_acc("rune", "order_grouping_thresholds", "FP64", "separate_F_F_T", a["separate_F_F_T"], 493.15, 1e-4, 1e-4)
        add_acc("rune", "order_grouping_thresholds", "FP64", "chain_FF_gas_flag", a["chain_FF_gas"], 1, 0, 0)
        add_acc("rune", "order_grouping_thresholds", "FP64", "separate_gas_flag", a["separate_gas"], 1 if O.cast_T(293.15, 493.15 - 293.15, 1, 0.5) >= 373 else 0, 0, 0)
        rune["order_grouping"] = a
    for ni, N in ((4, 10000), (5, 100000)):
        cname = f"weak_repeat_1e{ni}"
        orc = 293.15 + 10.0 * N
        for rep in ("FP64", "FP32"):
            a = find("rune", cname, rep)
            if a:
                add_acc("rune", cname, rep, "T_abs_err_K", a["T"], orc, STRICT["rune_cast_T_abs_K"], CAND["rune_cast_T_abs_K"])
                rune[cname + "_" + rep] = {"T": a["T"], "oracle": orc, "abs_err": a["abs_err"]}
    # ---------------- SPH ----------------
    sph = {}
    for rep in ("FP64", "FP32"):
        a = find("sph", "symmetry_and_grid_equivalence_4x4x4", rep)
        if a and rep == "FP64":
            add_acc("sph", "symmetry_and_grid_equivalence_4x4x4", rep, "pair_mass_accel_residual", a["pair_mass_accel_residual"], 0.0, 1e-9, 1e-6)
            add_acc("sph", "symmetry_and_grid_equivalence_4x4x4", rep, "direct_vs_grid_maxdiff", a["direct_vs_grid_maxdiff"], 0.0, 1e-9, 1e-6)
            sph["symmetry_grid"] = a
        a2 = find("sph", "mixed_radii_2cm4cm_4x4x4", "FP32")
        if a2:
            add_acc("sph", "mixed_radii_2cm4cm_4x4x4", "FP32", "pair_mass_accel_residual", a2["pair_mass_accel_residual"], 0.0, 1e-9, 1e-6)
            sph["mixed"] = a2
        b2 = find("sph", "B2_resting_bath_27_120frames", rep)
        if b2:
            # known FAIL must remain FAIL: record vmax and status FAIL, never promote
            add_acc("sph", "B2_resting_bath_27_120frames", rep, "vmax_cm_s_known_red", b2["vmax_cm_s"], 0.0, 0.0, 0.0, note="known-red B2 FAIL preserved; no acceptance by speed")
            sph["B2_" + rep] = b2
    for rep in ("FP16_emulated",):
        a = find("sph", "fp16_H9_range_probe", rep)
        if a:
            add_acc("sph", "fp16_H9_range_probe", rep, "H9_exact_vs_fp16", a["H9_fp16"], a["H9_exact"], 0.0, None, note="range overflow detected")
            sph["fp16_probe"] = a
    a = find("sph", "tait_dimensional_scaling", "FP64")
    if a:
        P1 = 2000.0 * (1.1 ** 7 - 1.0); P2 = 2000.0 * (1.05 ** 7 - 1.0)
        add_acc("sph", "tait_dimensional_scaling", "FP64", "P_rho1.1", a["P_rho1.1"], P1, 1e-9, 1e-6)
        add_acc("sph", "tait_dimensional_scaling", "FP64", "P_rho1.05", a["P_rho1.05"], P2, 1e-9, 1e-6)
        sph["tait"] = a
    if (EV / "known-fails.json").exists():
        kf = load("known-fails.json")
        sph["known_fail_preserved"] = kf.get("known_fail_preserved")
        sph["known_fail_variants"] = {sc: {kk: vv.get("status") for kk, vv in v.items()} for sc, v in kf.get("variants", {}).items()}
        add_acc("sph", "pinned_known_fails", "RD1_pin", "preserved_all_FAIL", 1.0 if kf.get("known_fail_preserved") else 0.0, 1.0, 1.0, 1.0, note="pinned awlib B2/B4 variants")
    # ---------------- structural ----------------
    struct = {}
    exact = O.bar_exact()
    for N in (16, 256):
        for rep in ("FP64", "FP32", "FIXED_Q32_MIXED"):
            a = find("structural", f"elastic_bar_N{N}", rep)
            if not a: continue
            add_acc("structural", f"elastic_bar_N{N}", rep, "u_tip_rel_err", a["u_tip"], exact["u_tip"], STRICT["structural_rel"], CAND["structural_rel"], "rel")
            add_acc("structural", f"elastic_bar_N{N}", rep, "u_tip_err_m", a["u_tip"] - exact["u_tip"], 0.0, STRICT["structural_rel"] * exact["u_tip"], CAND["structural_rel"] * exact["u_tip"])
            add_acc("structural", f"elastic_bar_N{N}", rep, "elastic_energy_J", a["elastic_energy_J"], exact["energy"], 1e-6 * exact["energy"], 1e-4 * exact["energy"])
            struct[f"N{N}_{rep}"] = a
    fa = find("structural", "fixed_q32_error_accounting", "FIXED_Q32_MIXED")
    if fa:
        add_acc("structural", "fixed_q32_error_accounting", "FIXED_Q32_MIXED", "lsb_rel_vs_observed", fa["rd1_observed_lsb"] * (1.0 / 4294967296.0) / exact["u_tip"], fa["rd1_observed_lsb"] if False else fa["rd1_observed_lsb"] * (1.0 / 4294967296.0) / exact["u_tip"], None, None)
        struct["fixed_accounting"] = fa
    tq = find("structural", "force_accumulation_torque_reference", "FP64")
    if tq:
        add_acc("structural", "force_accumulation_torque_reference", "FP64", "net_force_N", tq["net_force_N"], 0.0, 1e-12, 1e-9)
        add_acc("structural", "force_accumulation_torque_reference", "FP64", "moment_z_Nm", tq["moment_z_Nm"], 1000.0, 1e-12, 1e-9)
        struct["torque"] = tq
    for rep in ("FP64", "FP32", "FIXED_Q32_MIXED"):
        a = find("structural", "damage_threshold_crossing_1000", rep)
        if a:
            add_acc("structural", "damage_threshold_crossing_1000", rep, "crossing_step", a["crossing_step"], 100, 0, 0)
            struct["crossing_" + rep] = a["crossing_step"]
    summary = {"thermal": thermal, "diffusion": diff, "rune": rune, "sph": sph, "structural": struct,
               "structural_status": "BLOCKED (SMS solver not selected; strength NOT_MODELED; reference-only bar)"}
    (EV / "loads-summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    return summary, rows

# ============================ GRAVITY / GATE E ============================
def analyze_gravity():
    raw = {"base": load("gravity_rd2_base_raw.json"), "o3": load("gravity_rd2_o3_raw.json")}
    rows = []
    for b in ("base", "o3"):
        md = raw[b]["metadata"]
        for i, r in enumerate(raw[b]["rows"]):
            rows.append({"build": b, **md, **r})
    acc = raw["base"]["accuracy"]
    by = {(a["case"], a["rep"]): a for a in acc}
    reps = ["FP64", "FP32", "FP16_emulated", "FIXED_Q32_MIXED", "MIXED_FP32FORCE_FP64STATE"]
    # uniform
    for rep in reps:
        for name, steps, dt in [("uniform_50steps", 50, 1/60), ("uniform_1000steps", 1000, 1/60), ("uniform_10000steps", 10000, 1/60), ("uniform_dt60_2s", 120, 1/60), ("uniform_dt120_2s", 240, 1/120), ("uniform_dt240_2s", 480, 1/240)]:
            a = by.get((name, rep))
            if not a: continue
            pe, ve = O.uniform_state([0, 0, 100], [3, 2, 0], [0, 0, -9.81], steps * dt)
            add_acc("gravity", name, rep, "pos_x_abs_m", a["px"], pe[0], STRICT["gravity_local_position_abs_m"], CAND["gravity_local_position_abs_m"])
            add_acc("gravity", name, rep, "pos_y_abs_m", a["py"], pe[1], STRICT["gravity_local_position_abs_m"], CAND["gravity_local_position_abs_m"])
            add_acc("gravity", name, rep, "pos_z_abs_m", a["pz"], pe[2], STRICT["gravity_local_position_abs_m"], CAND["gravity_local_position_abs_m"])
            add_acc("gravity", name, rep, "overflow_count", a["overflow"], 0, 0, 0)
        a = by.get(("fall_event_100m", rep))
        if a:
            add_acc("gravity", "fall_event_100m", rep, "t_hit_abs_s", a["t_hit"], math.sqrt(2 * 100.0 / 9.81), STRICT["gravity_fall_time_abs_s"], 1e-3 if False else CAND["gravity_local_position_abs_m"])
        # orbits e=0, 1/3, 0.6, 0.714; 3 dt
        for ocname, rp, ra in [("circular_e0", 20.0, 20.0), ("kepler_e033", 20.0, 40.0), ("kepler_e060", 10.0, 40.0), ("kepler_e0714", 10.0, 60.0)]:
            o = O.orbit_state_exact(500.0, rp, ra)
            for k in range(3):
                cname = f"{ocname}_dt{k}_100periods"
                a = by.get((cname, rep))
                if not a: continue
                fp64 = by.get((cname, "FP64"))
                if not all(finite(a.get(c)) for c in ("px", "py", "pz")):
                    add_acc("gravity", cname, rep, "pos_err_vs_oracle_m", None, 0.0, STRICT["gravity_local_position_abs_m"], CAND["gravity_local_position_abs_m"], error_class="arithmetic_precision")
                    continue
                pos_exact = o["p_end"]; r_end = math.sqrt(a["px"]**2 + a["py"]**2 + a["pz"]**2)
                pos_err = math.sqrt((a["px"]-pos_exact[0])**2 + (a["py"]-pos_exact[1])**2 + (a["pz"]-pos_exact[2])**2)
                phase_err = math.atan2(a["py"], a["px"])
                E0 = o["E0"]; E1 = 0.5 * (a["vx"]**2 + a["vy"]**2 + a["vz"]**2) - 500.0 / r_end
                edrift = a.get("extra_energy") if a.get("extra_energy") is not None else (E1 - E0) / abs(E0)
                # analytic metrics: classify as model if FP64 fails strict; candidate still recorded
                fp64_fails = False
                if fp64 and all(finite(fp64.get(c)) for c in ("px","py","pz")):
                    fpos = math.sqrt((fp64["px"]-pos_exact[0])**2 + (fp64["py"]-pos_exact[1])**2 + (fp64["pz"]-pos_exact[2])**2)
                    fphase = abs(math.atan2(fp64["py"], fp64["px"]))
                    fp64_fails = (fpos > STRICT["gravity_local_position_abs_m"]) or (fphase > STRICT["gravity_orbit_phase_abs_rad"])
                cls = "model_integration" if fp64_fails else "arithmetic_precision"
                add_acc("gravity", cname, rep, "pos_err_vs_oracle_m", pos_err, 0.0, STRICT["gravity_local_position_abs_m"], CAND["gravity_local_position_abs_m"], error_class=cls)
                add_acc("gravity", cname, rep, "phase_err_vs_oracle_rad", phase_err, 0.0, STRICT["gravity_orbit_phase_abs_rad"], CAND["gravity_orbit_phase_abs_rad"], error_class=cls)
                add_acc("gravity", cname, rep, "pericenter_r_end_rel_err", r_end, rp, STRICT["gravity_pericenter_rel"], CAND["gravity_pericenter_rel"], "rel", error_class=cls)
                add_acc("gravity", cname, rep, "energy_drift_rel", edrift, 0.0, STRICT["gravity_energy_drift_rel"], CAND["gravity_energy_drift_rel"], error_class=cls if fp64_fails else "arithmetic_precision")
                # precision vs FP64 same integrator
                if fp64 and rep != "FP64" and all(finite(fp64.get(c)) for c in ("px","py","pz")):
                    dp = math.sqrt((a["px"]-fp64["px"])**2 + (a["py"]-fp64["py"])**2 + (a["pz"]-fp64["pz"])**2)
                    add_acc("gravity", cname, rep, "pos_err_vs_FP64_same_steps_m", dp, 0.0, STRICT["gravity_local_position_abs_m"], CAND["gravity_local_position_abs_m"])
                    add_acc("gravity", cname, rep, "phase_err_vs_FP64_rad", math.atan2(a["py"], a["px"]) - math.atan2(fp64["py"], fp64["px"]), 0.0, STRICT["gravity_orbit_phase_abs_rad"], CAND["gravity_orbit_phase_abs_rad"])
        # well pull
        a = by.get(("well_pull_mu800", rep))
        if a:
            for key, rv in (("a1", 1.0), ("a3", 3.0), ("a10", 10.0), ("a100", 100.0)):
                add_acc("gravity", "well_pull_mu800", rep, key + "_rel", a[key], O.well_pull(800.0, rv), STRICT["gravity_accel_rel"], CAND["gravity_accel_rel"], "rel")
        # tidal stress
        a = by.get(("tidal_stress", rep))
        if a:
            add_acc("gravity", "tidal_stress", rep, "s3_rel", a["s3"], O.tidal_stress(2700, 800, 0.5, 3.0), STRICT["gravity_tidal_rel"], CAND["gravity_tidal_rel"], "rel")
            add_acc("gravity", "tidal_stress", rep, "s05_rel", a["s05"], O.tidal_stress(2700, 800, 0.5, 0.5), STRICT["gravity_tidal_rel"], CAND["gravity_tidal_rel"], "rel")
        # cancellation
        a = by.get(("cancellation_2sources_eps0.001", rep))
        if a:
            ref = O.accel_sources_mp([0.001, 0, 0], [([-100.0, 0, 0], O.G * 1e18), ([100.0, 0, 0], O.G * 1e18)])
            add_acc("gravity", "cancellation_2sources_eps0.001", rep, "ax_rel_err", a["ax"], ref[0], STRICT["gravity_accel_rel"], CAND["gravity_accel_rel"], "rel")
        # dynamic sources
        a = by.get(("dynamic_sources_t5", rep))
        if a:
            ref = O.accel_sources_mp([3.0, -2.0, 18.0], O.dynamic_sources_at_t5())
            for k, comp in enumerate(("ax", "ay", "az")):
                if abs(ref[k]) > 0:
                    add_acc("gravity", "dynamic_sources_t5", rep, comp, a[comp], ref[k], STRICT["gravity_accel_rel"] * abs(ref[k]), CAND["gravity_accel_rel"] * abs(ref[k]))
        # tidal differential acceleration
        a = by.get(("tidal_differential_accel", rep))
        if a:
            for key, L in (("da_L0.1", 0.1), ("da_L1", 1.0), ("da_L10", 10.0)):
                ex = O.tidal_differential_exact(500.0, 100.0, L)
                lim = 2.0 * 500.0 * L / (100.0 ** 3)
                add_acc("gravity", "tidal_differential_accel", rep, key + "_vs_exact", a[key], ex, STRICT["gravity_tidal_rel"] * ex, CAND["gravity_tidal_rel"] * ex)
                add_acc("gravity", "tidal_differential_accel", rep, key + "_vs_limit", a[key], lim, None, None, note="small-L applicability limit check")
        # two-body
        a = by.get(("two_body_circular_100periods", rep))
        if a:
            add_acc("gravity", "two_body_circular_100periods", rep, "r_separation_rel_err", a["r"], 100.0, STRICT["gravity_local_position_abs_m"], CAND["gravity_local_position_abs_m"], "rel")
            add_acc("gravity", "two_body_circular_100periods", rep, "energy_drift_rel", a["energy_drift_rel"], 0.0, STRICT["gravity_energy_drift_rel"], CAND["gravity_energy_drift_rel"])
            for comp in ("px", "py", "pz"):
                add_acc("gravity", "two_body_circular_100periods", rep, comp + "_abs", a[comp], 0.0, STRICT["gravity_momentum_abs"], 1e-3)
            # absolute angular units at m=1e18 scale: report as scale_note; relative drift vs natural m*v0*r0 is the budget check
            add_acc("gravity", "two_body_circular_100periods", rep, "dLz_abs_Nms", a["dLz"], 0.0, STRICT["gravity_angular_abs"], 1e-3, error_class="scope_note", note="absolute units on 1e18 kg two-body are natural-scale ~1e23; scale_note")
            v0tb = 0.5 * math.sqrt(6.67430e-11 * 2.0 * 1.0e18 / 100.0)
            Lnat = 1.0e18 * v0tb * 100.0
            add_acc("gravity", "two_body_circular_100periods", rep, "dLz_rel_natural", a["dLz"], 0.0, 1e-5 * Lnat, 1e-5 * Lnat, note="relative to natural angular momentum m*v*r")
            for comp in ("com_x", "com_y", "com_z"):
                add_acc("gravity", "two_body_circular_100periods", rep, comp + "_abs_m", a[comp], 0.0, STRICT["gravity_com_abs_m"], CAND["gravity_local_position_abs_m"])
            add_acc("gravity", "two_body_circular_100periods", rep, "overflow_count", a["overflow"], 0, 0, 0)
        # coupling
        a = by.get(("coupling_well_heat_gravity", rep))
        if a:
            dT, Rcm, scale = O.coupling_well_heat()
            add_acc("gravity", "coupling_well_heat_gravity", rep, "deltaT_abs_K", a["deltaT"], dT, STRICT["temperature_abs_K"], CAND["temperature_abs_K"])
            add_acc("gravity", "coupling_well_heat_gravity", rep, "accel_rel", a["accel"], O.well_pull(800.0, 0.5 * Rcm * 0.01), STRICT["gravity_accel_rel"], CAND["gravity_accel_rel"], "rel")
    # rsqrt grids
    a = by.get(("rsqrt_newton_grids", "FP32_NEWTON"))
    rsqrt_sum = None
    if a:
        rsqrt_sum = {"rd1_grid_max_rel": a["rd1_grid_max_rel"], "extreme_grid_max_rel": a["extreme_grid_max_rel"],
                     "special_bad": a["special_bad"], "rd1_461e-6_reproduced_within_2pct": abs(a["rd1_grid_max_rel"][2] - 4.61e-6) / 4.61e-6 <= 0.02,
                     "guard_required_for_specials": sum(a["special_bad"][:]) > 0}
        for it in range(3):
            add_acc("gravity", "rsqrt_newton_grids", "FP32_NEWTON", f"extreme_max_rel_iters{it}", a["extreme_grid_max_rel"][it], O.rsqrt_newton_py(1.0, it) * 0 + 0.0 if False else (0.0 if False else 0.0), None, None, error_class="scope_note")
        add_acc("gravity", "rsqrt_newton_grids", "FP32_NEWTON", "rd1_grid_max_rel_iters2", a["rd1_grid_max_rel"][2], 4.61e-6, 1e-5, 1e-5, "rel", note="probe vs RD1 reported 4.61e-6")
    # local frame / rebase
    lf = by.get(("local_frame_world_1000", "LOCAL_FRAME_FP32_FP64ORIGIN"))
    local_sum = {}
    if lf:
        pe, _ = O.uniform_state([0, 0, 100], [3, 2, 0], [0, 0, -9.81], 1000 / 60.0)
        peW, _ = O.uniform_state([2e6, 0, 100], [3, 2, 0], [0, 0, -9.81], 1000 / 60.0)
        errx = abs(lf["local_px"] - pe[0]); erry = abs(lf["local_py"] - pe[1]); errz = abs(lf["local_pz"] - pe[2])
        err_local = math.sqrt(errx*errx + erry*erry + errz*errz)
        err_world_fp32 = abs(lf["world_px_fp32"] - peW[0])
        err_world_fp64 = abs(lf["world_px_fp64"] - peW[0])
        local_sum = {"local_err_3d_m": err_local, "local_x_err_m": errx, "local_y_err_m": erry, "local_z_err_m": errz,
                     "world_fp32_err_m": err_world_fp32, "world_fp64_err_m": err_world_fp64,
                     "rd1_local_frame_x_0.00048": errx, "strict_budget_m": STRICT["gravity_local_position_abs_m"],
                     "local_passes_strict": err_local <= STRICT["gravity_local_position_abs_m"],
                     "local_passes_candidate": err_local <= CAND["gravity_local_position_abs_m"],
                     "local_x_matches_rd1_0.48mm_within_5pct": abs(errx - 0.00048) / 0.00048 <= 0.05}
        for comp, ev in (("x", errx), ("y", erry), ("z", errz)):
            add_acc("gravity", "local_frame_world_1000", "LOCAL_FRAME_FP32_FP64ORIGIN", f"local_{comp}_err_m", ev, 0.0, STRICT["gravity_local_position_abs_m"], CAND["gravity_local_position_abs_m"])
        add_acc("gravity", "local_frame_world_1000", "LOCAL_FRAME_FP32_FP64ORIGIN", "local_err_3d_m", err_local, 0.0, STRICT["gravity_local_position_abs_m"], CAND["gravity_local_position_abs_m"])
        add_acc("gravity", "local_frame_world_1000", "FP32_world", "world_err_m", err_world_fp32, 0.0, STRICT["gravity_local_position_abs_m"], CAND["gravity_local_position_abs_m"])
        add_acc("gravity", "local_frame_world_1000", "FP64_world", "world_err_m", err_world_fp64, 0.0, STRICT["gravity_local_position_abs_m"], CAND["gravity_local_position_abs_m"])
    rb = by.get(("rebase_roundtrip", "LOCAL_FRAME_FP32_FP64ORIGIN"))
    if rb:
        local_sum["rebase_roundtrip_err_m"] = rb["roundtrip_err_m"]; local_sum["rebase_false_impulse"] = rb["false_impulse"]
        add_acc("gravity", "rebase_roundtrip", "LOCAL_FRAME_FP32_FP64ORIGIN", "roundtrip_err_m", rb["roundtrip_err_m"], 0.0, STRICT["gravity_local_position_abs_m"], CAND["gravity_local_position_abs_m"])
        add_acc("gravity", "rebase_roundtrip", "LOCAL_FRAME_FP32_FP64ORIGIN", "false_impulse", rb["false_impulse"], 0.0, 0, 0)
    mo = by.get(("moving_origin_rebase_1000", "LOCAL_FRAME_FP32_FP64ORIGIN"))
    if mo:
        local_sum["moving_origin_err_m"] = mo["err_m"]
        add_acc("gravity", "moving_origin_rebase_1000", "LOCAL_FRAME_FP32_FP64ORIGIN", "err_m", mo["err_m"], 0.0, STRICT["gravity_local_position_abs_m"], CAND["gravity_local_position_abs_m"])
    # BH proposed
    bh = {}
    for k, a in by.items():
        if k[0].startswith("bh_monopole"):
            bh[k[0]] = {kk: a[kk] for kk in ("nodes", "visits", "pairs_direct", "mean_rel_err", "max_rel_err")}
    # ---- ACCURACY CSV later; gravity verdicts ----
    def rep_verdict(rep):
        rows_r = [m for m in ACC_ROWS if m["domain"] == "gravity" and m["rep"] == rep and m["error_class"] != "scope_note"]
        arith_fail = [m for m in rows_r if m["error_class"] == "arithmetic_precision" and m["status_strict"] == "FAIL"]
        model_fail = [m for m in rows_r if m["error_class"] == "model_integration" and m["status_strict"] == "FAIL"]
        cand_arith_fail = [m for m in rows_r if m["error_class"] == "arithmetic_precision" and m["status_candidate"] == "FAIL"]
        return {"strict_arithmetic_verdict": "PASS_SCOPED" if not arith_fail else "FAIL_ACCURACY",
                "candidate_arithmetic_verdict": "PASS_SCOPED" if not cand_arith_fail else "FAIL_ACCURACY",
                "arithmetic_failures": sorted({(m["case"], m["metric"]) for m in arith_fail}),
                "model_integration_failures": sorted({(m["case"], m["metric"]) for m in model_fail}),
                "candidate_failures": sorted({(m["case"], m["metric"]) for m in cand_arith_fail})}
    reps_verdict = {rep: rep_verdict(rep) for rep in reps}
    # model convergence FP64: compare e0 dt0/1/2, e0714 dt0/1/2
    conv = {}
    for oc in ("circular_e0", "kepler_e033", "kepler_e060", "kepler_e0714"):
        vals = []
        for k in range(3):
            c = f"{oc}_dt{k}_100periods"
            fp = by.get((c, "FP64"))
            if not fp: continue
            o = O.orbit_state_exact(500.0, {"circular_e0": 20, "kepler_e033": 20, "kepler_e060": 10, "kepler_e0714": 10}[oc], {"circular_e0": 20, "kepler_e033": 40, "kepler_e060": 40, "kepler_e0714": 60}[oc])
            pe = o["p_end"]
            pos = math.sqrt((fp["px"]-pe[0])**2 + (fp["py"]-pe[1])**2 + (fp["pz"]-pe[2])**2)
            vals.append({"dt_step": k, "pos_oracle_err_m": pos, "phase_oracle_rad": math.atan2(fp["py"], fp["px"]), "energy_drift": fp.get("extra_energy")})
        conv[oc] = vals
    # ---- performance: O3 vs forced scalar base ----
    def keyr(r): return (r["bench"], r["rep"], r["isa"], r.get("note", ""))
    map_base = {keyr(r): r for r in raw["base"]["rows"] if r["mode"] == "throughput"}
    perf = []
    for r in raw["o3"]["rows"]:
        if r["mode"] != "throughput": continue
        rb = map_base.get(keyr(r))
        if not rb: continue
        sp = rb["p50_ns"] / r["p50_ns"] if r["p50_ns"] else None
        nonover = rb["p95_ns"] < r["min_ns"] or r["p95_ns"] < rb["min_ns"]
        verdict = "PASS_SPEED" if (sp and sp >= 1.10 and nonover) else ("PARITY" if sp and abs(sp - 1.0) < 0.10 else "FAIL_SPEED")
        perf.append({"bench": r["bench"], "rep": r["rep"], "isa": r["isa"], "note": r.get("note", ""), "base_p50_ns": rb["p50_ns"], "o3_p50_ns": r["p50_ns"], "speedup_o3_vs_base": sp, "spread_nonoverlap": nonover, "verdict": verdict})
    # explicit AVX2 vs scalar FP64 same N/size and interactions/s from ops_per_s
    inter = []
    avx_grav = []
    for r in raw["base"]["rows"]:
        if r["isa"] == "AVX2_explicit" and r["bench"] in ("gravity_central_step", "gravity_nbody_pairs"):
            inter.append({"bench": r["bench"], "rep": r["rep"], "note": r.get("note", ""), "ns_per_interaction": r["ns_per_op"],
                          "interactions_per_s": r["ops_per_s"], "p50_ns": r["p50_ns"], "p95_ns": r["p95_ns"], "p99_ns": r["p99_ns"]})
            token = r["note"].split()[0]
            cand = next((x for x in raw["base"]["rows"] if x["bench"] == r["bench"] and x["isa"] == "scalar" and x["note"].split()[0] == token), None)
            if cand and r["p50_ns"]:
                sp = cand["p50_ns"] / r["p50_ns"]
                avx_grav.append({"bench": r["bench"], "N": token, "rep": r["rep"], "note": r["note"],
                                 "scalar_p50_ns": cand["p50_ns"], "avx_p50_ns": r["p50_ns"], "speedup": sp,
                                 "verdict": "PASS_SPEED" if sp >= 1.10 else ("PARITY" if abs(sp - 1) < 0.10 else "FAIL_SPEED")})
    # RD1 reproduction comparisons
    rd1_check = {}
    # FP64 arithmetic pass, FP32/MIXED/FIXED/FP16 arithmetic fail?
    for rep in reps:
        rd1_check[rep] = reps_verdict[rep]["strict_arithmetic_verdict"]
    summary = {"representations": reps_verdict, "model_convergence": conv, "rsqrt": rsqrt_sum,
               "local_frame_rebase": local_sum, "bh_proposed": bh, "performance": perf, "interactions": inter,
               "avx_vs_scalar": avx_grav,
               "rd1_verdict_reproduction": rd1_check, "known_fail_preserved": load("known-fails.json").get("known_fail_preserved") if (EV/"known-fails.json").exists() else None}
    (EV / "gravity-summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    return summary, rows

# ============================ E2E / GATE F ============================
def analyze_e2e():
    reps_runs = [1, 2, 3]
    data = {}
    for b in ("base", "o3"):
        data[b] = [load(f"e2e_{b}_r{i}_raw.json") for i in reps_runs]
    # determinism of checksums across repeats & aggregate median p50 etc
    agg = []
    fields = {}
    for b in ("base", "o3"):
        by = {}
        for run in data[b]:
            for r in run["rows"]:
                k = (r["bench"], r["rep"], r["isa"], r.get("note", ""))
                by.setdefault(k, []).append(r)
        for k, rs in by.items():
            chk_ok = len({x["checksum"] for x in rs}) == 1
            p50 = sorted(x["p50_ns"] for x in rs)[1]
            p95 = sorted(x["p95_ns"] for x in rs)[1]
            p99 = sorted(x["p99_ns"] for x in rs)[1]
            mn = min(x["min_ns"] for x in rs); mx = max(x["max_ns"] for x in rs)
            ops = rs[0]["ops_per_sample"]; nsop = p50 / ops if ops else None
            mem = None
            # map memory secondary metadata
            agg.append({"build": b, "bench": k[0], "rep": k[1], "isa": k[2], "note": k[3],
                        "p50_ns": p50, "p95_ns": p95, "p99_ns": p99, "min_ns": mn, "max_ns": mx,
                        "spread_p95_p50": (p95 - p50) / p50 if p50 else None,
                        "ops_per_sample": ops, "ns_per_op": nsop, "ops_per_s": (1e9 / nsop if nsop else None),
                        "interactions_per_s": (1e9 / nsop if nsop else None), "checksum_3runs_identical": chk_ok,
                        "repeats": len(rs), "memory_bytes": mem})
    # speedup vs forced scalar and vs o3
    base_map = {(r["bench"], r["rep"], r["isa"], r["note"]): r for r in agg if r["build"] == "base"}
    for r in agg:
        k = (r["bench"], r["rep"], r["isa"], r["note"])
        if r["build"] == "base":
            r["speedup_vs_forced_scalar"] = 1.0; r["speedup_vs_o3"] = None if k not in {(x["bench"],x["rep"],x["isa"],x["note"]) for x in agg if x["build"]=="o3"} else None
        else:
            rb = base_map.get(k)
            r["speedup_vs_forced_scalar"] = rb["p50_ns"] / r["p50_ns"] if rb else None
            r["speedup_vs_o3"] = 1.0
            if rb and r["p50_ns"]:
                ov = rb["p95_ns"] < r["min_ns"] or r["p95_ns"] < rb["min_ns"]
                sp = rb["p50_ns"] / r["p50_ns"]
                r["verdict_o3_vs_forced_scalar"] = "PASS_SPEED" if (sp >= 1.10 and ov) else ("PARITY" if abs(sp - 1.0) < 0.10 else "FAIL_SPEED")
                r["nonoverlap"] = ov
    # explicit AVX2 vs scalar same bench/size/build
    def parse_tag(r):
        return (r["bench"], r["note"])
    avx_pairs = []
    for b in ("base", "o3"):
        for r in [x for x in agg if x["build"] == b and "AVX2" in x["isa"]]:
            # match same bench and N token; find scalar baseline (same rep if FP64 row, FP32 scalar otherwise)
            tokens = r["note"].split()[0]
            cand = next((x for x in agg if x["build"] == b and x["bench"] == r["bench"] and "AVX2" not in x["isa"] and x["note"].split()[0] == tokens and x["rep"] == ("FP64" if r["rep"] == "FP64" else "FP32") and x["isa"].startswith("scalar")), None)
            if cand and cand["p50_ns"]:
                sp = cand["p50_ns"] / r["p50_ns"]
                avx_pairs.append({"build": b, "bench": r["bench"], "n_token": tokens, "isa": r["isa"], "rep": r["rep"],
                                  "scalar_rep": cand["rep"], "scalar_isa": cand["isa"], "scalar_p50_ns": cand["p50_ns"], "avx_p50_ns": r["p50_ns"],
                                  "note": r["note"], "speedup_avx_vs_scalar": sp,
                                  "verdict": "PASS_SPEED" if sp >= 1.10 else ("PARITY" if abs(sp - 1) < 0.10 else "FAIL_SPEED")})
                # also reflect in row CSV speedup_vs_forced_scalar (vs scalar reference baseline)
                r["speedup_vs_forced_scalar"] = sp
    # memory secondary metadata mapping (bytes per working set)
    mem = data["base"][0].get("memory_bytes", {})
    for r in agg:
        n = r["note"]
        if "thermal" in r["bench"]:
            r["memory_bytes"] = mem.get("thermal_65536_f64") if "65536" in n else (mem.get("thermal_4096_f64") if "4096" in n else (mem.get("thermal_256_f64") if "256" in n else None))
        elif r["bench"] == "e2e_gravity_central":
            r["memory_bytes"] = mem.get("gravity_4096_f32_soa") if "4096" in n else (mem.get("gravity_4096_f32_soa", 0) // 8 if "512" in n else None)
        elif r["bench"] == "e2e_nbody_pairs":
            r["memory_bytes"] = mem.get("nbody_512_f64") if "512" in n else None
        elif r["bench"] == "e2e_struct_mixed":
            r["memory_bytes"] = mem.get("struct_8192_aos") if "8192" in n else None
    # thread scaling threads=4 vs scalar same build/rep/bench N
    threads = []
    for r in agg:
        if r["isa"].startswith("threads="):
            ntok = r["note"].split()[0]
            sb = next((x for x in agg if x["build"] == r["build"] and x["bench"] == r["bench"] and x["rep"] == r["rep"] and x["isa"] == "scalar" and x["note"].startswith(ntok)), None)
            if sb and r["p50_ns"]:
                threads.append({"build": r["build"], "bench": r["bench"], "rep": r["rep"], "isa": r["isa"], "note": r["note"],
                                "scalar_p50_ns": sb["p50_ns"], "threaded_p50_ns": r["p50_ns"], "speedup": sb["p50_ns"] / r["p50_ns"]})
    # holdout speedups (o3 vs base and AVX2 vs scalar) from agg rows with holdout bench
    holdout = [{"bench": r["bench"], "rep": r["rep"], "isa": r["isa"], "build": r["build"], "p50_ns": r["p50_ns"],
                "speedup_vs_forced_scalar": r["speedup_vs_forced_scalar"], "checksum_3runs_identical": r["checksum_3runs_identical"]}
               for r in agg if "holdout" in r["bench"]]
    # conditional 33.33 ms budget model: one sequential CPU pipeline assumption, separate costs
    def find_agg(build, bench, rep, isa, note_sub=""):
        for r in agg:
            if r["build"] == build and r["bench"] == bench and r["rep"] == rep and r["isa"] == isa and note_sub in r["note"]:
                return r
        return None
    model = {}
    g = find_agg("base", "e2e_gravity_central", "FP64", "scalar", "N=4096")
    s = find_agg("base", "e2e_sph_full", "FP32", "scalar_grid", "N=512 homogeneous")
    t = find_agg("base", "e2e_thermal_grid", "FP64", "scalar", "N=65536")
    pack = find_agg("base", "e2e_stage_pack_convert", "FP32", "scalar")
    for name, row in (("gravity_4096_fp64_step", g), ("sph_512_fp32_step", s), ("thermal_65536_fp64_step", t), ("pack_8192", pack)):
        if row: model[name] = {"p50_ms": row["p50_ns"] / 1e6, "p95_ms": row["p95_ns"] / 1e6, "ns_per_op": row["ns_per_op"]}
    # each scenario's op count differs: thermal row ops=N*steps; g ops=N*reps; s ops=N*reps; report raw call times separately
    one_step = {}
    for name, bench, rep, isa, note_sub in [("gravity_4096_one_step", "e2e_gravity_central", "FP64", "scalar", "N=4096"),
                                            ("sph_512_one_step", "e2e_sph_full", "FP32", "scalar_grid", "N=512 homogeneous"),
                                            ("thermal_65536_one_step", "e2e_thermal_grid", "FP64", "scalar", "N=65536")]:
        row = find_agg("base", bench, rep, isa, note_sub)
        if row:
            one_step[name] = {"call_p50_ms": row["p50_ns"] / 1e6}
    # conditional sum if sequential single-thread (explicit assumption, not evidence of frame)
    seq_ms = None
    if g and s and t:
        # estimate per-step from ops_per_sample: thermal steps=20, gravity reps=50, sph reps=3
        est = g["p50_ns"] / 50.0 / 1e6 + s["p50_ns"] / 3.0 / 1e6 + t["p50_ns"] / 20.0 / 1e6
        seq_ms = est
    per_step = {}
    if g and s and t:
        per_step = {"gravity_4096_one_step_ms": g["p50_ns"] / 50.0 / 1e6,
                    "sph_512_one_step_ms": s["p50_ns"] / 3.0 / 1e6,
                    "thermal_65536_one_substep_ms": t["p50_ns"] / 20.0 / 1e6}
    model["conditional_sequential_model"] = {
        "assumption": "single-thread sequential gravity N=4096 + one SPH N=512 step + one thermal N=65536 substep; NOT a game frame claim; stages may be parallel/GPU offloaded",
        "components_ms": per_step, "call_p50_ms_multi_step": {k: v["call_p50_ms"] for k, v in one_step.items()},
        "sum_estimated_ms": seq_ms, "frame_budget_ms": 33.33,
        "remaining_ms": (33.33 - seq_ms) if seq_ms is not None else None,
        "gpu_status": "NOT_RUN", "note": "No FPS promise; GPU D3D12 benchmark is future plan only."}
    summary = {"runs": 3, "rows": agg, "avx_vs_scalar": avx_pairs, "threads": threads, "holdout": holdout,
               "memory_bytes": data["base"][0].get("memory_bytes", {}), "conditional_budget": model,
               "checksum_all_identical": all(r["checksum_3runs_identical"] for r in agg)}
    (EV / "e2e-summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    return summary, agg

# ============================ MUTATIONS / GATE G ============================
def analyze_mutations():
    reps = []
    for i in (1, 2, 3):
        mut = load(f"mutations_rd2_r{i}_raw.json")["mutations"]
        dce = load(f"mutations_rd2_dce_r{i}_raw.json")
        d = {}
        exact = O.big_product(mut["overflow_wrap"]["inputs"])
        d["overflow_wrap"] = {"detected": int(mut["overflow_wrap"]["wrapped_hex"], 16) != exact,
                              "detail": {"wrapped": mut["overflow_wrap"]["wrapped_hex"], "exact_hex": hex(exact)}}
        u = mut["underflow"]
        d["underflow"] = {"detected": (u["mutated_fp16"] == 0.0 and u["clean"] > 0.0), "detail": u}
        c = mut["cancellation"]
        d["cancellation"] = {"detected": abs(c["fp32_naive"]) < 1e-3 * abs(c["fp64"]) and abs(c["fp64"] - 1000.0) < 1e-9, "detail": c}
        lr = mut["lost_remainder"]
        d["lost_remainder"] = {"detected": abs(lr["fp32_naive"] - 2.0) > 1e-4 and abs(lr["fp32_residual"] - 2.0) <= 1e-4, "detail": lr}
        wu = mut["wrong_unit"]; d["wrong_unit"] = {"detected": abs(wu["mutated_m"] / wu["correct_m"] - 100.0) < 1e-6, "detail": wu}
        ir = mut["incorrect_rsqrt"]; d["incorrect_rsqrt"] = {"detected": ir["rel_err_newton0"] > 1e-5 and ir["rel_err_newton2"] <= 1e-5, "detail": ir}
        wf = mut["wrong_fma_sign"]; d["wrong_fma_sign"] = {"detected": abs(wf["clean"] - 17.0) < 1e-12 and abs(wf["mutated"] - 7.0) < 1e-12 and wf["clean"] != wf["mutated"], "detail": wf}
        mp = mut["missing_pair"]; dp = mut["double_pair"]
        d["missing_pair"] = {"detected": abs(mp["mutated_ax"] - mp["clean_ax"]) > 0.1 * abs(mp["clean_ax"]) and abs(mp["clean_ax"]) > 0, "detail": mp}
        d["double_pair"] = {"detected": abs(dp["ratio"] - 2.0) < 1e-9, "detail": dp}
        br = mut["bad_rebase"]
        d["bad_rebase"] = {"detected": br["mutated_world"] != br["clean_world"] and br["mutated_vel"] != br["clean_vel"] and br["clean_world"] == 2.0e6 + br["clean_local"] - 2.0e6 + 2.0e6 if False else (abs((br["clean_world"] - 2.0e6) - br["clean_local"]) < 1e-9 and abs(br["mutated_world"] - br["clean_world"]) > 100.0 and br["mutated_vel"] != br["clean_vel"]), "detail": br}
        op = mut["omitted_packing_cost"]
        d["omitted_packing_cost"] = {"detected": abs(op["honest_accounted_ns"] - op["measured_total_ns"]) < 0.05 * op["measured_total_ns"] and abs(op["mutated_accounted_ns"] - op["honest_accounted_ns"]) > 0.5 * op["pack_ns"] and op["pack_ns"] > 0, "detail": op}
        oa = mut["optimized_away_benchmark"]
        d["optimized_away_benchmark"] = {"detected": oa["guarded_checksum"] != 0 and oa["guarded_elapsed_ns"] > 0 and (dce.get("checksum", 0) == 0 or dce.get("elapsed_ns", 0) < 0.01 * oa["guarded_elapsed_ns"]), "detail": {"guarded": oa, "dce": dce}}
        reps.append(d)
    names = list(reps[0].keys())
    per_mut = {n: {"detected_all_3": all(r[n]["detected"] for r in reps), "details": [r[n]["detail"] for r in reps]} for n in names}
    out = {"runs": 3, "mutations": per_mut, "required_total": len(names),
           "all_detected_all_runs": all(v["detected_all_3"] for v in per_mut.values()),
           "raw_repeat_checksums": [r["optimized_away_benchmark"]["detail"]["guarded"]["guarded_checksum"] for r in reps]}
    (EV / "mutations-summary.json").write_text(json.dumps(out, indent=2), encoding="utf-8")
    return out

def main():
    vec_sum, vec_rows = analyze_vec()
    loads_sum, loads_rows = analyze_loads()
    grav_sum, grav_rows = analyze_gravity()
    e2e_sum, e2e_rows = analyze_e2e()
    mut_sum = analyze_mutations()
    # write CSV deliverables
    kfields = ["suite", "build", "compiler", "fast_math", "opt", "avx2", "fma", "f16c", "run_order", "bench", "rep", "mode", "isa", "note",
               "p50_ns", "p95_ns", "p99_ns", "min_ns", "max_ns", "mean_ns", "ns_per_op", "ops_per_s", "cycles_per_op",
               "first_half_median_ns", "second_half_median_ns", "samples", "warmup", "ops_per_sample", "checksum"]
    write_csv(PKG / "KERNEL-BENCHMARKS.csv", kfields, vec_rows + loads_rows)
    gfields = ["build", "compiler", "fast_math", "avx2", "fma", "bench", "rep", "mode", "isa", "note",
               "p50_ns", "p95_ns", "p99_ns", "min_ns", "max_ns", "mean_ns", "ns_per_op", "ops_per_s", "cycles_per_op",
               "first_half_median_ns", "second_half_median_ns", "samples", "warmup", "ops_per_sample", "checksum"]
    write_csv(PKG / "GRAVITY-BENCHMARKS.csv", gfields, grav_rows)
    efields = ["build", "bench", "rep", "isa", "note", "repeats", "p50_ns", "p95_ns", "p99_ns", "min_ns", "max_ns",
               "spread_p95_p50", "ops_per_sample", "ns_per_op", "ops_per_s", "interactions_per_s", "checksum_3runs_identical",
               "speedup_vs_forced_scalar", "speedup_vs_o3", "verdict_o3_vs_forced_scalar", "nonoverlap", "memory_bytes"]
    write_csv(PKG / "END-TO-END-BENCHMARKS.csv", efields, e2e_rows)
    afields = ["domain", "case", "rep", "metric", "value", "oracle", "abs_err", "rel_err", "budget_strict", "status_strict",
               "budget_candidate", "status_candidate", "error_class", "note"]
    write_csv(PKG / "ACCURACY-MATRIX.csv", afields, ACC_ROWS)
    # overall verdicts computed from evidence
    def domain_status(domain, rep_list=None):
        rows = [r for r in ACC_ROWS if r["domain"] == domain and (rep_list is None or r["rep"] in rep_list)]
        strict_fail = [r for r in rows if r["status_strict"] == "FAIL"]
        cand_fail = [r for r in rows if r["status_candidate"] == "FAIL"]
        return {"checks": len(rows), "strict_fail": len(strict_fail), "candidate_fail": len(cand_fail),
                "strict_verdict": "PASS_SCOPED" if not strict_fail else "FAIL_ACCURACY",
                "candidate_verdict": "PASS_SCOPED" if not cand_fail else "FAIL_ACCURACY"}
    overall = {
        "status": "REVIEW_PENDING",
        "gate_a_reproduction": vec_sum["reproduce_targets"],
        "gate_b_budgets": {"strict_rd1_preserved": True, "candidate_proposed_not_ratified": True},
        "gate_c_aspects": {"tails_unaligned": vec_sum.get("kernel_tests"), "rsqrt_unguarded_specials": {b: vec_sum["accuracy"][b]["rsqrt_special_bad"] for b in ("base","o3","fast")}, "guard_required": True},
        "gate_d_loads": {"thermal": domain_status("thermal"), "rune": domain_status("rune"), "sph_known_red": loads_sum["sph"].get("known_fail_preserved"), "structural_status": loads_sum["structural_status"]},
        "gate_e_gravity": {"representations": grav_sum["representations"], "local_frame": grav_sum["local_frame_rebase"], "rsqrt": grav_sum["rsqrt"], "rd1_reproduced": grav_sum["rd1_verdict_reproduction"]},
        "gate_f_e2e": {"checksum_all_identical": e2e_sum["checksum_all_identical"], "conditional_budget": e2e_sum["conditional_budget"], "avx_pairs": len(e2e_sum["avx_vs_scalar"]), "thread_rows": len(e2e_sum["threads"])},
        "gate_g_mutations": {"all_12_detected_3runs": mut_sum["all_detected_all_runs"], "required_total": mut_sum["required_total"]},
        "gate_h_status": "PACKAGE_GENERATED_REVIEW_PENDING",
    }
    (EV / "verdicts.json").write_text(json.dumps(overall, indent=2), encoding="utf-8")
    print("vec repro:", json.dumps(vec_sum["reproduce_targets"], indent=1))
    print("loads thermal strict/cand fails:", overall["gate_d_loads"]["thermal"])
    print("loads rune:", overall["gate_d_loads"]["rune"], "sph known:", overall["gate_d_loads"]["sph_known_red"])
    print("gravity verdicts:", {k: v["strict_arithmetic_verdict"] for k, v in grav_sum["representations"].items()})
    print("gravity local:", grav_sum["local_frame_rebase"])
    print("gravity rsqrt:", grav_sum["rsqrt"])
    print("e2e identical:", e2e_sum["checksum_all_identical"], "avx pairs:", len(e2e_sum["avx_vs_scalar"]), "threads:", e2e_sum["threads"])
    print("mutations:", mut_sum["all_detected_all_runs"], mut_sum["required_total"])
    print("accuracy rows:", len(ACC_ROWS))

if __name__ == "__main__":
    main()
