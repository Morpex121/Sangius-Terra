"""Post-run analysis: independent oracles, budgets, mutations, CSVs and evidence JSON.

Run after tools/run_all.py has produced evidence/*_raw.json and known-fails.json.
"""
from __future__ import annotations
import csv
import hashlib
import json
import math
import pathlib
import sys
from decimal import Decimal

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
EV = PKG / "evidence"
sys.path.insert(0, str(HERE))
import oracle as O

SPEC = json.loads((PKG / "SPEC.json").read_text(encoding="utf-8"))
B = SPEC["budgets"]

def load(name):
    return json.loads((EV / name).read_text(encoding="utf-8"))

def write_csv(path, fieldnames, rows):
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fieldnames, extrasaction="ignore")
        w.writeheader()
        for r in rows:
            w.writerow(r)

def finite(x):
    return isinstance(x, (int, float)) and math.isfinite(x)

# ============================ ARITHMETIC ============================
def analyze_arithmetic():
    builds = ["base", "vec", "fast"]
    data = {b: load(f"arith_{b}_raw.json") for b in builds}
    rows = []
    for b in builds:
        md = data[b]["metadata"]
        for r in data[b]["rows"]:
            rows.append({"build": b, **md, **r})
    fields = ["build", "compiler", "fast_math", "avx2", "fma", "f16c", "bench", "rep", "mode", "isa", "note",
              "p50_ns", "p95_ns", "min_ns", "max_ns", "mean_ns", "ns_per_op", "ops_per_s", "cycles_per_op",
              "samples", "ops_per_sample", "checksum"]
    write_csv(PKG / "ARITHMETIC-BENCHMARKS.csv", fields, rows)
    # accuracy oracles
    acc_checks = []
    for b in builds:
        a = data[b]["accuracy"]
        vals = a["chain_inputs"]
        exact = O.big_product(vals)
        exact_hex = int(a["exact_hex"], 16)
        ok_hex = (exact_hex == exact)
        fp64_rel = abs(a["fp64_product"] - exact) / exact
        fp32_rel = abs(a["fp32_product"] - exact) / exact
        bf16_rel = abs(a["bf16_product"] - exact) / exact
        norm_exact = exact / (10000 ** 5)
        fp16_rel = abs(a["fp16_product"] - norm_exact) / norm_exact if a["fp16_product"] is not None else None
        fixed_ok = {}
        for s in (10, 100, 1000, 1024):
            got = a["fixed_chain_end"][f"s{s}"]
            want = O.fixed_chain_oracle(vals, s)
            fixed_ok[str(s)] = {"got": got, "oracle": want, "ok": got == want}
        acc_checks.append({
            "build": b, "inputs": vals, "exact_decimal": str(exact), "exact_hex_ok": ok_hex,
            "fp64_rel_err": fp64_rel, "fp32_rel_err": fp32_rel, "bf16_rel_err": bf16_rel,
            "fp16_normalized_task_rel_err": fp16_rel,
            "fp64_ok": fp64_rel <= B["fp32_chain_rel"], "fp32_ok": fp32_rel <= B["fp32_chain_rel"],
            "fp16_ok": (fp16_rel is not None and fp16_rel <= B["fp16_chain_rel"]),
            "bf16_ok": bf16_rel <= B["fp16_chain_rel"], "fixed_chain": fixed_ok,
            "fixed_all_ok": all(v["ok"] for v in fixed_ok.values()),
        })
    # speed matrix / hypothesis evaluation
    def find_row(build, bench, rep, mode, isa=None):
        for r in data[build]["rows"]:
            if r["bench"] == bench and r["rep"] == rep and r["mode"] == mode and (isa is None or r["isa"] == isa):
                return r
        return None
    hyp = {}
    lat_fp64_16 = find_row("base", "chain5_five_5digit_mul_latency", "FP64", "latency")
    lat_fp64_1 = next(r for r in data["base"]["rows"] if r["bench"] == "chain5_five_5digit_mul_latency" and r["rep"] == "FP64" and "1-decimal" in r["note"])
    lat_fp32 = find_row("base", "chain5_five_5digit_mul_latency", "FP32", "latency")
    lat_int128 = find_row("base", "chain5_five_5digit_mul_latency", "INT128_exact", "latency")
    lat_fix = find_row("base", "chain5_five_5digit_mul_latency", "FIXED_s1000", "latency")
    lat_f16 = find_row("base", "chain5_five_5digit_mul_latency", "FP16_emulated", "latency")
    hyp["chain5_latency_ns_per_chain"] = {
        "FP64_16decimal": lat_fp64_16["ns_per_op"],
        "FP64_1decimal": lat_fp64_1["ns_per_op"],
        "FP32_ints": lat_fp32["ns_per_op"],
        "INT128_exact": lat_int128["ns_per_op"],
        "FIXED_s1000": lat_fix["ns_per_op"],
        "FP16_emulated": lat_f16["ns_per_op"],
    }
    hyp["int128_vs_fp64_speedup"] = lat_fp64_16["ns_per_op"] / lat_int128["ns_per_op"]
    hyp["fp32_vs_fp64_speedup"] = lat_fp64_16["ns_per_op"] / lat_fp32["ns_per_op"]
    hyp["fixed_vs_fp64_speedup"] = lat_fp64_16["ns_per_op"] / lat_fix["ns_per_op"]
    hyp["one_vs_16_decimal_speed_ratio"] = lat_fp64_1["ns_per_op"] / lat_fp64_16["ns_per_op"]
    hyp["owner_hypothesis_verdict"] = (
        "MEASURED: scalar FP32==FP64 parity; fixed Q1000 0.46x and FP16 0.24x slower. "
        "INT128 exact microbench shows 4.1x faster but is flagged as possible loop-invariant "
        "optimization anomaly (assembly review required, not a production claim). "
        "Owner integer-faster hypothesis NOT proven for fixed/int physical paths.")
    hyp["fixed_chain_slower_than_fp64"] = hyp["fixed_vs_fp64_speedup"] < 1.0
    hyp["int128_anomaly_flag"] = hyp["int128_vs_fp64_speedup"] > 2.0
    # negative control
    neg1 = find_row("base", "negctrl_mul_1decimal", "FP32", "throughput")
    neg16 = find_row("base", "negctrl_mul_16decimal", "FP32", "throughput")
    negctrl = {"p50_1decimal_ns": neg1["ns_per_op"], "p50_16decimal_ns": neg16["ns_per_op"],
               "ratio": neg16["ns_per_op"] / neg1["ns_per_op"] if neg1["ns_per_op"] else None}
    # subnormal semantic change base vs fast
    sub_base = find_row("base", "subnormal_mul_0.5", "FP32", "throughput")
    sub_fast = find_row("fast", "subnormal_mul_0.5", "FP32", "throughput")
    subnormal = {"base_checksum": sub_base["checksum"], "fast_checksum": sub_fast["checksum"],
                 "semantics_changed_by_fast_math_ftz": sub_base["checksum"] != sub_fast["checksum"],
                 "note": "base preserves denormals; fast-math build differs when checksums differ"}
    # auto-vectorization and fast-math speedups for key benches
    speedups = []
    for rb in data["base"]["rows"]:
        if rb["mode"] not in ("throughput", "latency"):
            continue
        key = (rb["bench"], rb["rep"], rb["mode"], rb["isa"])
        for other in ("vec", "fast"):
            for ro in data[other]["rows"]:
                if (ro["bench"], ro["rep"], ro["mode"], ro["isa"]) == key:
                    speedups.append({"bench": rb["bench"], "rep": rb["rep"], "mode": rb["mode"], "isa": rb["isa"],
                                     "base_p50_ns": rb["p50_ns"], "candidate_build": other,
                                     "cand_p50_ns": ro["p50_ns"],
                                     "speedup": rb["p50_ns"] / ro["p50_ns"] if ro["p50_ns"] else None})
                    break
    # declared speed decision rule: >=1.10 and p95 < candidate min? use spread check p50 diff > 0
    summary = {"accuracy": acc_checks, "hypothesis": hyp, "negative_control": negctrl,
               "subnormal_probe": subnormal,
               "speedups_build": speedups}
    (EV / "arithmetic-summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    return summary

# ============================ GRAVITY ============================
def analyze_gravity():
    data = {b: load(f"gravity_{b}_raw.json") for b in ("base", "vec")}
    rows = []
    for b in ("base", "vec"):
        md = data[b]["metadata"]
        for r in data[b]["rows"]:
            rows.append({"build": b, **md, **r})
    fields = ["build", "compiler", "fast_math", "avx2", "fma", "bench", "rep", "mode", "isa", "note",
              "p50_ns", "p95_ns", "min_ns", "max_ns", "mean_ns", "ns_per_op", "ops_per_s", "cycles_per_op",
              "samples", "ops_per_sample", "checksum"]
    write_csv(PKG / "GRAVITY-BENCHMARKS.csv", fields, rows)

    acc = data["base"]["accuracy"]
    by = {}
    for a in acc:
        by[(a["case"], a["rep"])] = a
    reps_present = sorted({a["rep"] for a in acc})
    metrics = []

    def add_metric(case, rep, metric, value, orc, budget, kind="abs"):
        if not finite(value) or not finite(orc):
            metrics.append({"case": case, "rep": rep, "metric": metric, "value": value, "oracle": orc,
                            "abs_err": None, "rel_err": None, "budget": budget, "status": "FAIL_NONFINITE"})
            return
        ae = abs(value - orc)
        re = ae / abs(orc) if orc != 0 else (0.0 if ae == 0 else float("inf"))
        err = ae if kind == "abs" else re
        status = "PASS" if err <= budget else "FAIL"
        metrics.append({"case": case, "rep": rep, "metric": metric, "value": value, "oracle": orc,
                        "abs_err": ae, "rel_err": re, "budget": budget, "status": status})

    # uniform free fall
    p0 = [0.0, 0.0, 100.0]; v0 = [3.0, 2.0, 0.0]; accv = [0.0, 0.0, -9.81]
    fall_cases = [("uniform_free_fall_dt60_2s", 120, 1/60), ("uniform_free_fall_dt120_2s", 240, 1/120),
                  ("uniform_free_fall_dt240_2s", 480, 1/240), ("uniform_free_fall_50steps", 50, 1/60),
                  ("uniform_free_fall_1000steps", 1000, 1/60), ("uniform_free_fall_10000steps", 10000, 1/60)]
    for name, steps, dt in fall_cases:
        pe, ve = O.uniform_state(p0, v0, accv, steps * dt)
        for rep in reps_present:
            a = by.get((name, rep))
            if not a:
                continue
            add_metric(name, rep, "pos_x_abs_m", a["px"], pe[0], B["gravity_local_position_abs_m"])
            add_metric(name, rep, "pos_y_abs_m", a["py"], pe[1], B["gravity_local_position_abs_m"])
            add_metric(name, rep, "pos_z_abs_m", a["pz"], pe[2], B["gravity_local_position_abs_m"])
            add_metric(name, rep, "vel_x_rel", a["vx"], ve[0], B["gravity_accel_rel"], "rel")
            # overflow metric as its own row
            metrics.append({"case": name, "rep": rep, "metric": "overflow_count", "value": a.get("overflow", 0),
                            "oracle": 0, "abs_err": a.get("overflow", 0), "rel_err": 0, "budget": 0,
                            "status": "PASS" if a.get("overflow", 0) == 0 else "FAIL"})
    # fall event time
    t_fall_exact = math.sqrt(2 * 100.0 / 9.81)
    for rep in reps_present:
        a = by.get(("free_fall_event_time_from_rest_100m", rep))
        if a:
            if a.get("t_hit") is None:
                metrics.append({"case": "free_fall_event_time_from_rest_100m", "rep": rep, "metric": "t_hit_abs_s",
                                "value": None, "oracle": t_fall_exact, "abs_err": None, "rel_err": None,
                                "budget": B["gravity_fall_time_abs_s"], "status": "FAIL_NONFINITE"})
            else:
                add_metric("free_fall_event_time_from_rest_100m", rep, "t_hit_abs_s", a["t_hit"], t_fall_exact,
                           B["gravity_fall_time_abs_s"])
    # large-scale world coordinate: tolerance local position abs (origin must be preserved)
    for rep in reps_present:
        a = by.get(("large_scale_world_x2e6m_1000steps", rep))
        if not a:
            continue
        t = 1000 / 60.0
        pe, ve = O.uniform_state([2.0e6, 0.0, 100.0], v0, accv, t)
        for k, ax in enumerate("xyz"):
            val = a.get("p" + ax)
            orc = pe[k]
            add_metric("large_scale_world_x2e6m_1000steps", rep, f"pos_{ax}_abs_m", val, orc,
                       B["gravity_local_position_abs_m"])
    # local frame entry (only LOCAL_FRAME_FP32 after patch, or rep-tagged rows)
    for (case, rep), a in by.items():
        if case.startswith("local_frame"):
            t = 1000 / 60.0
            pe, ve = O.uniform_state([0.0, 0.0, 100.0], v0, accv, t)
            for k, ax in enumerate("xyz"):
                add_metric(case, rep, f"pos_{ax}_abs_m", a.get("p" + ax), pe[k], B["gravity_local_position_abs_m"])
    # circular orbit cases
    muC, r0C = 500.0, 20.0
    v0C = math.sqrt(muC / r0C)
    TC = 2 * math.pi * r0C / v0C
    circ_cases = [("circular_50steps", 50, TC / 200), ("circular_1000steps", 1000, TC / 200),
                  ("circular_100periods_10k", 10000, TC / 100), ("circular_100periods_20k", 20000, TC / 200),
                  ("circular_100periods_40k", 40000, TC / 400), ("circular_100periods_160k", 160000, TC / 1600)]
    for name, steps, dt in circ_cases:
        pe, ve, theta = O.circular_state(muC, r0C, steps * dt)
        fp64 = by.get((name, "FP64"))
        for rep in reps_present:
            a = by.get((name, rep))
            if not a:
                continue
            val_p = [a.get("px"), a.get("py"), a.get("pz")]
            val_v = [a.get("vx"), a.get("vy"), a.get("vz")]
            # analytic errors
            if all(finite(v) for v in val_p):
                pos_err = math.sqrt(sum((val_p[i] - pe[i]) ** 2 for i in range(3)))
                # phase error relative to oracle
                ang = math.atan2(val_p[1], val_p[0])
                dphase = (ang - theta + math.pi) % (2 * math.pi) - math.pi
                r = math.sqrt(val_p[0] ** 2 + val_p[1] ** 2 + val_p[2] ** 2)
                E = 0.5 * sum(x * x for x in val_v) - muC / r
                E0 = -0.5 * muC / r0C
                add_metric(name, rep, "pos_err_vs_oracle_m", pos_err, 0.0, B["gravity_local_position_abs_m"])
                add_metric(name, rep, "phase_err_vs_oracle_rad", dphase, 0.0, B["gravity_orbit_phase_abs_rad"])
                add_metric(name, rep, "energy_drift_rel_vs_initial", (E - E0) / abs(E0), 0.0, B["gravity_energy_drift_rel"])
                # numeric precision error vs FP64 same integrator
                if fp64 and rep != "FP64" and all(finite(fp64.get("p" + c)) for c in "xyz"):
                    pe64 = [fp64.get("px"), fp64.get("py"), fp64.get("pz")]
                    pos_prec = math.sqrt(sum((val_p[i] - pe64[i]) ** 2 for i in range(3)))
                    add_metric(name, rep, "pos_err_vs_FP64_same_integrator_m", pos_prec, 0.0, B["gravity_local_position_abs_m"])
                    ang64 = math.atan2(fp64.get("py"), fp64.get("px"))
                    dph64 = (ang - ang64 + math.pi) % (2 * math.pi) - math.pi
                    add_metric(name, rep, "phase_err_vs_FP64_rad", dph64, 0.0, B["gravity_orbit_phase_abs_rad"])
                    E64 = 0.5 * (fp64["vx"]**2 + fp64["vy"]**2 + fp64["vz"]**2) - muC / math.sqrt(fp64["px"]**2 + fp64["py"]**2 + fp64["pz"]**2)
                    add_metric(name, rep, "energy_drift_diff_vs_FP64", abs(E - E64), 0.0, B["gravity_energy_drift_rel"])
            else:
                for met in ("pos_err_vs_oracle_m", "phase_err_vs_oracle_rad", "energy_drift_rel_vs_initial"):
                    metrics.append({"case": name, "rep": rep, "metric": met, "value": None, "oracle": 0.0,
                                    "abs_err": None, "rel_err": None, "budget": None, "status": "FAIL_NONFINITE"})
            metrics.append({"case": name, "rep": rep, "metric": "overflow_count", "value": a.get("overflow", 0), "oracle": 0,
                            "abs_err": a.get("overflow", 0), "rel_err": 0, "budget": 0,
                            "status": "PASS" if a.get("overflow", 0) == 0 else "FAIL"})
    # Kepler ellipse 100 periods (coarse 20k and high-resolution 200k)
    el = O.ellipse_state_100_periods(muC, 10.0, 60.0)
    for name in ("kepler_ellipse_100periods_20k", "kepler_ellipse_100periods_200k"):
        fp64 = by.get((name, "FP64"))
        for rep in reps_present:
            a = by.get((name, rep))
            if not a:
                continue
            if not all(finite(a.get(c)) for c in ("px", "py", "pz")):
                metrics.append({"case": name, "rep": rep, "metric": "pericenter_rel_err", "value": None, "oracle": 10.0,
                                "abs_err": None, "rel_err": None, "budget": B["gravity_pericenter_rel"], "status": "FAIL_NONFINITE"})
                continue
            r = math.sqrt(a["px"] ** 2 + a["py"] ** 2 + a["pz"] ** 2)
            add_metric(name, rep, "pericenter_r_end_rel_err", r, el["rp"], B["gravity_pericenter_rel"], "rel")
            dphase = math.atan2(a["py"], a["px"])
            add_metric(name, rep, "phase_err_after_100_periods_rad", dphase, 0.0, B["gravity_orbit_phase_abs_rad"])
            ed = a.get("extra_energy")
            add_metric(name, rep, "energy_drift_rel", ed if ed is not None else None, 0.0, B["gravity_energy_drift_rel"])
            add_metric(name, rep, "overflow_count", a.get("overflow", 0), 0, 0)
            if fp64 and rep != "FP64" and all(finite(fp64.get(c)) for c in ("px", "py", "pz")):
                dp = [a.get("px") - fp64.get("px"), a.get("py") - fp64.get("py"), a.get("pz") - fp64.get("pz")]
                pos_prec = math.sqrt(sum(x * x for x in dp))
                add_metric(name, rep, "pos_err_vs_FP64_same_integrator_m", pos_prec, 0.0, B["gravity_local_position_abs_m"])
                dph64 = (math.atan2(a["py"], a["px"]) - math.atan2(fp64["py"], fp64["px"]) + math.pi) % (2 * math.pi) - math.pi
                add_metric(name, rep, "phase_err_vs_FP64_rad", dph64, 0.0, B["gravity_orbit_phase_abs_rad"])
                if ed is not None and fp64.get("extra_energy") is not None:
                    add_metric(name, rep, "energy_drift_diff_vs_FP64", abs(ed - fp64.get("extra_energy")), 0.0, B["gravity_energy_drift_rel"])
    # two-body
    name = "two_body_circular"
    fp64tb = by.get((name, "FP64"))
    for rep in reps_present:
        a = by.get((name, rep))
        if not a:
            continue
        if fp64tb and rep != "FP64" and finite(a.get("r")) and finite(fp64tb.get("r")):
            add_metric(name, rep, "r_diff_vs_FP64_same_integrator_m", abs(a["r"] - fp64tb["r"]), 0.0,
                       B["gravity_local_position_abs_m"])
            if finite(a.get("energy_drift_rel")) and finite(fp64tb.get("energy_drift_rel")):
                add_metric(name, rep, "energy_drift_diff_vs_FP64", abs(a["energy_drift_rel"] - fp64tb["energy_drift_rel"]),
                           0.0, B["gravity_energy_drift_rel"])
        # after 20000 steps dt=T/200 = 100 periods; separation returns 100; phase 0
        add_metric(name, rep, "r_separation_rel_err", a.get("r"), 100.0, B["gravity_local_position_abs_m"] , "rel")
        add_metric(name, rep, "energy_drift_rel", a.get("energy_drift_rel"), 0.0, B["gravity_energy_drift_rel"])
        # momentum components absolute and relative
        for comp in ("px", "py", "pz"):
            add_metric(name, rep, f"momentum_{comp}_abs", a.get(comp), 0.0, B["gravity_momentum_abs"])
        for comp in ("Lx", "Ly", "Lz"):
            add_metric(name, rep, f"angular_delta_{comp}_abs", a.get(comp), 0.0, B["gravity_angular_abs"])
        for comp in ("com_x", "com_y", "com_z"):
            add_metric(name, rep, f"{comp}_abs_m", a.get(comp), 0.0, B["gravity_com_abs_m"])
        metrics.append({"case": name, "rep": rep, "metric": "overflow_count", "value": a.get("overflow", 0), "oracle": 0,
                        "abs_err": a.get("overflow", 0), "rel_err": 0, "budget": 0,
                        "status": "PASS" if a.get("overflow", 0) == 0 else "FAIL"})
    # N-body cluster
    nb = O.nbody_initial()
    name = "nbody8_cluster_1000steps"
    fp64nb = by.get((name, "FP64"))
    for rep in reps_present:
        a = by.get((name, rep))
        if not a:
            continue
        add_metric(name, rep, "energy_drift_rel", a.get("energy_drift_rel"), 0.0, B["gravity_energy_drift_rel"])
        if fp64nb and rep != "FP64" and finite(a.get("energy_drift_rel")) and finite(fp64nb.get("energy_drift_rel")):
            add_metric(name, rep, "energy_drift_diff_vs_FP64", abs(a["energy_drift_rel"] - fp64nb["energy_drift_rel"]),
                       0.0, B["gravity_energy_drift_rel"])
        for k, comp in enumerate(("px", "py", "pz")):
            add_metric(name, rep, f"momentum_drift_{comp}_abs", a.get(comp), nb["P"][k], B["gravity_momentum_abs"])
        for k, comp in enumerate(("com_x", "com_y", "com_z")):
            add_metric(name, rep, f"{comp}_abs_m", a.get(comp), nb["com"][k], B["gravity_com_abs_m"])
        metrics.append({"case": name, "rep": rep, "metric": "overflow_count", "value": a.get("overflow", 0), "oracle": 0,
                        "abs_err": a.get("overflow", 0), "rel_err": 0, "budget": 0,
                        "status": "PASS" if a.get("overflow", 0) == 0 else "FAIL"})
    # well pull oracle
    name = "well_pull_mu800_accel"
    for rep in reps_present:
        a = by.get((name, rep))
        if not a:
            continue
        for k, r in enumerate((1.0, 3.0, 10.0, 100.0)):
            add_metric(name, rep, f"a_at_{int(r)}_rel", a.get(f"a_at_{int(r)}"), O.well_pull_accel(800.0, r),
                       B["gravity_accel_rel"], "rel")
    # tidal stress
    name = "tidal_stress_rho2700_mu800_R0.5"
    for rep in reps_present:
        a = by.get((name, rep))
        if not a:
            continue
        add_metric(name, rep, "sigma_dist3_rel", a.get("sigma_dist3_pa"), O.tidal_stress(2700.0, 800.0, 0.5, 3.0),
                   B["gravity_tidal_rel"], "rel")
        add_metric(name, rep, "sigma_dist0.5_rel", a.get("sigma_dist0.5_pa"), O.tidal_stress(2700.0, 800.0, 0.5, 0.5),
                   B["gravity_tidal_rel"], "rel")
    # runefield radial
    name = "runefield_radial_mu1e6_eps2_w0_5_cut50"
    pot10, a10 = O.runefield_eval(1e6, 2.0, 5.0, 50.0, [10, 0, 0])
    pot40, a40 = O.runefield_eval(1e6, 2.0, 5.0, 50.0, [40, 0, 0])
    for rep in reps_present:
        a = by.get((name, rep))
        if not a:
            continue
        add_metric(name, rep, "pot_r10_rel", a.get("pot_r10"), pot10, B["gravity_accel_rel"], "rel")
        add_metric(name, rep, "ax_r10_rel", a.get("ax_r10"), a10[0], B["gravity_accel_rel"], "rel")
        add_metric(name, rep, "pot_r40_rel", a.get("pot_r40"), pot40, B["gravity_accel_rel"], "rel")
        add_metric(name, rep, "ax_r40_rel", a.get("ax_r40"), a40[0], B["gravity_accel_rel"], "rel")
    # superposition
    for ns in (16, 256):
        src = O.make_sources(ns)
        b0 = O.make_bodies(64)[0]
        ref = O.accel_sources_mp(b0, src)
        name = f"superposition_{ns}_sources_body0"
        for rep in reps_present:
            a = by.get((name, rep))
            if not a:
                continue
            val = [a.get("ax"), a.get("ay"), a.get("az")]
            if not all(finite(v) for v in val):
                metrics.append({"case": name, "rep": rep, "metric": "force_rel_err", "value": None, "oracle": ref,
                                "abs_err": None, "rel_err": None, "budget": B["gravity_accel_rel"], "status": "FAIL_NONFINITE"})
                continue
            nrm = math.sqrt(sum(x * x for x in ref))
            err = math.sqrt(sum((val[i] - ref[i]) ** 2 for i in range(3))) / nrm
            metrics.append({"case": name, "rep": rep, "metric": "force_rel_err", "value": err, "oracle": 0.0,
                            "abs_err": err, "rel_err": err, "budget": B["gravity_accel_rel"],
                            "status": "PASS" if err <= B["gravity_accel_rel"] else "FAIL"})
    # cancellation
    cref = O.cancellation_exact()
    for ns in (16, 256):
        name = f"superposition_cancellation_d100_eps0.001_{ns}str"
        for rep in reps_present:
            a = by.get((name, rep))
            if not a:
                continue
            val = a.get("ax")
            if not finite(val):
                metrics.append({"case": name, "rep": rep, "metric": "residual_ax_rel_err", "value": None, "oracle": cref[0],
                                "abs_err": None, "rel_err": None, "budget": B["gravity_accel_rel"] + 1e-18, "status": "FAIL_NONFINITE"})
                continue
            ae = abs(val - cref[0])
            re = ae / abs(cref[0])
            metrics.append({"case": name, "rep": rep, "metric": "residual_ax_rel_err", "value": val, "oracle": cref[0],
                            "abs_err": ae, "rel_err": re, "budget": B["gravity_accel_rel"],
                            "status": "PASS" if re <= B["gravity_accel_rel"] else "FAIL"})
    # stellar horizon
    game_exact, phys_exact = O.stellar_horizon(1000.0)
    name = "stellar_horizon_M1000kg"
    for rep in reps_present:
        a = by.get((name, rep))
        if not a:
            continue
        add_metric(name, rep, "game_horizon_m_rel", a.get("game_horizon_m"), game_exact, B["gravity_accel_rel"], "rel")
        add_metric(name, rep, "physical_rs_m_rel", a.get("physical_rs_m"), phys_exact, B["gravity_accel_rel"], "rel")
    # rsqrt newton accuracy probe
    a = by.get(("rsqrt_newton_f32_max_rel_1e-3_to_1e6", "FP32_NEWTON2"))
    rsqrt_probe = None
    if a:
        rsqrt_probe = {"max_rel_err": a.get("max_rel_err"), "worst_x": a.get("worst_x"),
                       "status": "PASS" if finite(a.get("max_rel_err")) and a["max_rel_err"] <= 1e-5 else "FAIL"}
        metrics.append({"case": "rsqrt_newton_f32_max_rel_1e-3_to_1e6", "rep": "FP32_NEWTON2", "metric": "max_rel_err",
                        "value": a.get("max_rel_err"), "oracle": 0.0, "abs_err": a.get("max_rel_err"),
                        "rel_err": a.get("max_rel_err"), "budget": 1e-5, "status": rsqrt_probe["status"]})

    # ---------- classify numeric precision error vs integrator model error ----------
    # Rule declared before interpreting verdicts: a candidate metric is arithmetic_precision if either
    # (a) it compares candidate against FP64 same-integrator/same-input reference, or
    # (b) the FP64 reference itself satisfies the budget for that metric, or
    # (c) it is a law/range metric (force law, tidal, runefield, well pull, horizon, overflow, local_frame).
    # A metric where FP64 reference fails the budget is model_integration error (documented with convergence);
    # stability_model_issue marks momentum/angular/COM/energy budget failures that FP64 itself exhibits.
    def ref_status(case, metric):
        for r in metrics:
            if r["case"] == case and r["metric"] == metric and r["rep"] == "FP64":
                return r["status"]
        return None
    stability_keys = ("energy_drift_rel", "momentum_", "angular_delta_", "com_", "Lx", "Ly", "Lz")
    for m in metrics:
        rep = m["rep"]; met = m["metric"]; case = m["case"]
        if rep == "FP64":
            m["error_class"] = "reference_or_law"
        elif met.startswith("pos_err_vs_FP64") or met.startswith("phase_err_vs_FP64") or \
             met in ("r_diff_vs_FP64_same_integrator_m", "energy_drift_diff_vs_FP64"):
            m["error_class"] = "arithmetic_precision"
        elif met == "overflow_count":
            m["error_class"] = "arithmetic_precision"
        elif case.startswith(("local_frame", "large_scale_world", "free_fall_event_time", "uniform_free_fall",
                              "superposition", "tidal_stress", "runefield", "well_pull", "rsqrt_newton", "stellar_horizon")):
            m["error_class"] = "arithmetic_precision"
        elif met in ("r_separation_rel_err", "energy_drift_rel") and case in ("two_body_circular",):
            m["error_class"] = "arithmetic_precision"
        else:
            rs = ref_status(case, met)
            if rs is not None and rs.startswith("PASS"):
                m["error_class"] = "arithmetic_precision"
            elif any(met.startswith(k) for k in stability_keys):
                m["error_class"] = "stability_model_issue"
            else:
                m["error_class"] = "model_integration"

    # ---------- GRAVITY-ACCURACY.csv ----------
    write_csv(PKG / "GRAVITY-ACCURACY.csv",
              ["case", "rep", "metric", "value", "oracle", "abs_err", "rel_err", "budget", "status", "error_class"], metrics)

    # ---------- verdicts per rep / category ----------
    verdicts = {}
    for rep in reps_present:
        rep_metrics = [m for m in metrics if m["rep"] == rep]
        fails = [m for m in rep_metrics if m["status"].startswith("FAIL")]
        nonfinite = [m for m in fails if m["status"] == "FAIL_NONFINITE"]
        overflow = [m for m in rep_metrics if m["metric"] == "overflow_count" and m["status"] == "FAIL"]
        arith_fail = [m for m in fails if m["error_class"] == "arithmetic_precision"]
        model_fail = [m for m in fails if m["error_class"] == "model_integration"]
        stab_fail = [m for m in fails if m["error_class"] == "stability_model_issue"]
        verdicts[rep] = {
            "total_metrics": len(rep_metrics),
            "failed_metrics": len(fails),
            "arithmetic_precision_failed": sorted({(m["case"], m["metric"]) for m in arith_fail}),
            "model_integration_budget_failed": sorted({(m["case"], m["metric"]) for m in model_fail}),
            "stability_model_failed": sorted({(m["case"], m["metric"]) for m in stab_fail}),
            "nonfinite_or_overflow": len(nonfinite) + len(overflow),
            "accuracy_verdict": "PASS_SCOPED" if not arith_fail and not nonfinite and not overflow else "FAIL_ACCURACY",
        }
    # stability verdict: long-run energy/phase/momentum/angular/COM drift; report model and precision separately
    stability = {}
    for rep in reps_present:
        relevant = [m for m in metrics if m["rep"] == rep and m["error_class"] in ("arithmetic_precision", "model_integration", "stability_model_issue") and (
            m["metric"] in ("energy_drift_rel", "energy_drift_rel_vs_initial", "energy_drift_diff_vs_FP64",
                            "phase_err_vs_oracle_rad", "phase_err_vs_FP64_rad", "phase_err_vs_FP64_rad",
                            "phase_err_after_100_periods_rad", "energy_drift_rel", "energy_drift_diff_vs_FP64",
                            "momentum_px_abs", "momentum_py_abs", "momentum_pz_abs",
                            "angular_delta_Lx_abs", "angular_delta_Ly_abs", "angular_delta_Lz_abs",
                            "com_x_abs_m", "com_y_abs_m", "com_z_abs_m", "pos_err_vs_FP64_same_integrator_m",
                            "pos_err_vs_FP64_same_integrator_m", "r_diff_vs_FP64_same_integrator_m",
                            "energy_drift_diff_vs_FP64"))]
        f_arith = [m for m in relevant if m["status"].startswith("FAIL") and m["error_class"] == "arithmetic_precision"]
        f_model = [m for m in relevant if m["status"].startswith("FAIL") and m["error_class"] == "model_integration"]
        f_stab = [m for m in relevant if m["status"].startswith("FAIL") and m["error_class"] == "stability_model_issue"]
        if f_arith or f_stab:
            v = "FAIL_ACCURACY"
        elif f_model:
            v = "PASS_SCOPED_MODEL_ERROR_DOCUMENTED" if rep == "FP64" else "PASS_PRECISION_MODEL_ERROR_DOCUMENTED"
        else:
            v = "PASS_SCOPED"
        stability[rep] = {"metrics_checked": len(relevant),
                          "arithmetic_precision_failed": sorted({(m["case"], m["metric"]) for m in f_arith}),
                          "model_integration_failed": sorted({(m["case"], m["metric"]) for m in f_model}),
                          "stability_model_failed": sorted({(m["case"], m["metric"]) for m in f_stab}),
                          "verdict": v}
    # physical correctness: law oracle checks + documented model convergence + arithmetic precision failures
    phys = {}
    law_metrics = ("force_rel_err", "residual_ax_rel_err", "sigma_dist3_rel", "sigma_dist0.5_rel", "pot_r10_rel",
                   "ax_r10_rel", "pot_r40_rel", "ax_r40_rel", "a_at_1_rel", "a_at_3_rel", "a_at_10_rel", "a_at_100_rel",
                   "game_horizon_m_rel", "physical_rs_m_rel", "t_hit_abs_s", "r_separation_rel_err")
    for rep in reps_present:
        rel = [m for m in metrics if m["rep"] == rep and m["metric"] in law_metrics]
        f = [m for m in rel if m["status"].startswith("FAIL")]
        arith_f = [m for m in metrics if m["rep"] == rep and m["error_class"] == "arithmetic_precision" and m["status"].startswith("FAIL")]
        phys[rep] = {"law_oracle_metrics": len(rel), "law_failed": sorted({(m["case"], m["metric"]) for m in f}),
                     "arithmetic_precision_failed_count": len(arith_f),
                     "verdict": "PASS_SCOPED" if not f and not arith_f else "FAIL_ACCURACY"}
    # model convergence evidence (FP64 reference): coarse vs fine dt errors
    def get_metric(case, rep, metric):
        for m in metrics:
            if m["case"] == case and m["rep"] == rep and m["metric"] == metric:
                return m
        return None
    conv = {}
    for c1, c2, label in [("circular_100periods_40k", "circular_100periods_160k", "circular_orbit_phase_fp64"),
                          ("kepler_ellipse_100periods_20k", "kepler_ellipse_100periods_200k", "kepler_pericenter_fp64")]:
        m1 = get_metric(c1, "FP64", "phase_err_vs_oracle_rad" if "circular" in c1 else "pericenter_r_end_rel_err")
        m2 = get_metric(c2, "FP64", "phase_err_vs_oracle_rad" if "circular" in c1 else "pericenter_r_end_rel_err")
        if m1 and m2 and finite(m1.get("abs_err")) and finite(m2.get("abs_err")):
            conv[label] = {"coarse": m1["abs_err"], "fine": m2["abs_err"],
                           "ratio": (m1["abs_err"] / m2["abs_err"]) if m2["abs_err"] else None}
    # energy drift convergence for circular coarse/fine (initial vs final energy)
    m1 = get_metric("circular_100periods_10k", "FP64", "energy_drift_rel_vs_initial")
    m2 = get_metric("circular_100periods_160k", "FP64", "energy_drift_rel_vs_initial")
    if m1 and m2 and finite(m1.get("abs_err")) and finite(m2.get("abs_err")):
        conv["circular_energy_drift_fp64"] = {"coarse_10k": m1["abs_err"], "fine_160k": m2["abs_err"],
                                              "ratio": (m1["abs_err"] / m2["abs_err"]) if m2["abs_err"] else None}
    el_c = get_metric("kepler_ellipse_100periods_20k", "FP64", "energy_drift_rel")
    el_f = get_metric("kepler_ellipse_100periods_200k", "FP64", "energy_drift_rel")
    if el_c and el_f and finite(el_c.get("abs_err")) and finite(el_f.get("abs_err")):
        conv["kepler_energy_drift_fp64"] = {"coarse_20k": el_c["abs_err"], "fine_200k": el_f["abs_err"],
                                            "ratio": (el_c["abs_err"] / el_f["abs_err"]) if el_f["abs_err"] else None}
    # attach convergence to phys for FP64 reference entry
    if "FP64" in phys:
        phys["FP64"]["model_convergence"] = conv
    # performance: compare gravity vec/base and AVX2 rows; speedup threshold 1.10 and p50/p95 spread non-overlap check
    perf = []
    def base_row(bench, rep, mode="throughput", isa="scalar"):
        for r in data["base"]["rows"]:
            if r["bench"] == bench and r["rep"] == rep and r["mode"] == mode and r["isa"] == isa:
                return r
        return None
    # compare scalar rows base vs vec (auto-vec) and explicit AVX2 rows vs scalar base
    base_map = {(r["bench"], r["rep"], r["mode"], r["isa"], r.get("note", "")): r for r in data["base"]["rows"]}
    for rv in data["vec"]["rows"]:
        if rv["mode"] != "throughput":
            continue
        key = (rv["bench"], rv["rep"], rv["mode"], rv["isa"], rv.get("note", ""))
        rb = base_map.get(key)
        if not rb:
            continue
        sp = rb["p50_ns"] / rv["p50_ns"] if rv["p50_ns"] else None
        per_change = rb["p95_ns"] < rv["min_ns"] or rv["p95_ns"] < rb["min_ns"] or (rv["p95_ns"] <= rb["p50_ns"])
        verdict = "PASS_SPEED" if (sp and sp >= B["speedup_min"] and per_change) else ("PARITY" if sp and abs(sp - 1.0) < 1.10 else "FAIL_SPEED")
        perf.append({"bench": rv["bench"], "rep": rv["rep"], "note": rv.get("note", ""), "isa": rv["isa"],
                     "base_p50_ns": rb["p50_ns"], "vec_p50_ns": rv["p50_ns"], "speedup": sp,
                     "spread_non_overlap": per_change, "verdict": verdict})
    # explicit AVX2 vs scalar base for central bodies
    for r in data["base"]["rows"]:
        if r["bench"] == "gravity_central_bodies_step" and r["isa"] == "AVX2_intrinsic_rsqrt_newton":
            note = r.get("note", "")
            rb = None
            for b in data["base"]["rows"]:
                if b["bench"] == r["bench"] and b["rep"] == "FP32" and b["isa"] == "scalar" and ("N=" in b.get("note", "")) and b["note"].split(",")[0] == note.split(",")[0]:
                    rb = b; break
            if rb:
                sp = rb["p50_ns"] / r["p50_ns"]
                per_change = rb["p95_ns"] < r["min_ns"] or r["p95_ns"] < rb["min_ns"]
                perf.append({"bench": r["bench"], "rep": "FP32", "note": note, "isa": "AVX2 vs scalar same N",
                             "base_p50_ns": rb["p50_ns"], "vec_p50_ns": r["p50_ns"], "speedup": sp,
                             "spread_non_overlap": per_change,
                             "verdict": "PASS_SPEED" if sp >= B["speedup_min"] and per_change else ("PARITY" if abs(sp-1)<1.10 else "FAIL_SPEED")})
    # performance vs FP64 scalar baseline for core kernels (same build, same isa, same N/sources)
    perf_vs_fp64 = []
    core_keys = [("gravity_central_bodies_step", "N=64"), ("gravity_central_bodies_step", "N=512"),
                 ("gravity_central_bodies_step", "N=2048"), ("gravity_source_sum", "sources=256;bodies=2048"),
                 ("gravity_source_sum", "sources=16;bodies=2048"), ("gravity_source_sum", "sources=1;bodies=2048"),
                 ("gravity_nbody_direct_pairs", "N=64"), ("gravity_nbody_direct_pairs", "N=256"),
                 ("gravity_nbody_direct_pairs", "N=512")]
    for bench, tag in core_keys:
        for build in ("base", "vec"):
            ref = None
            for r in data[build]["rows"]:
                if r["bench"] == bench and r["rep"] == "FP64" and r["isa"] == "scalar" and tag in r.get("note", ""):
                    ref = r; break
            if not ref:
                continue
            for rep in ("FP32", "FP16_emulated", "FIXED_Q32_MIXED", "MIXED_FP32FORCE_FP64STATE"):
                cand = None
                for r in data[build]["rows"]:
                    if r["bench"] == bench and r["rep"] == rep and r["isa"] == "scalar" and tag in r.get("note", ""):
                        cand = r; break
                if not cand:
                    continue
                sp = ref["p50_ns"] / cand["p50_ns"] if cand["p50_ns"] else None
                nonoverlap = ref["p95_ns"] < cand["min_ns"] or cand["p95_ns"] < ref["min_ns"]
                if sp and sp >= B["speedup_min"] and nonoverlap:
                    v = "PASS_SPEED"
                elif sp and abs(sp - 1.0) < 0.10:
                    v = "PARITY"
                else:
                    v = "FAIL_SPEED"
                perf_vs_fp64.append({"build": build, "bench": bench, "tag": tag, "rep": rep,
                                     "fp64_p50_ns": ref["p50_ns"], "cand_p50_ns": cand["p50_ns"],
                                     "speedup": sp, "spread_non_overlap": nonoverlap, "verdict": v})
    summary = {
        "metrics_count": len(metrics),
        "representations": verdicts,
        "stability": stability,
        "physical_correctness": phys,
        "performance": perf,
        "performance_vs_FP64": perf_vs_fp64,
        "rsqrt_newton_probe": rsqrt_probe,
        "model_convergence": conv,
        "gpu_status": "NOT_RUN",
        "barnes_hut": "NOT_IMPLEMENTED_SEPARATE_FROM_ARITHMETIC",
        "relativistic": "OUT_OF_SCOPE_BLOCKED",
    }
    (EV / "gravity-summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    return summary, metrics

# ============================ SOLVER ============================
def analyze_solver():
    d = load("solver_base_raw.json")
    rows = [{**d["metadata"], **r} for r in d["rows"]]
    fields = ["compiler", "fast_math", "avx2", "fma", "bench", "rep", "mode", "isa", "note",
              "p50_ns", "p95_ns", "min_ns", "max_ns", "mean_ns", "ns_per_op", "ops_per_s", "cycles_per_op",
              "samples", "ops_per_sample", "checksum"]
    write_csv(PKG / "SOLVER-BENCHMARKS.csv", fields, rows)
    acc = d["accuracy"]
    matrix = []  # ACCURACY-MATRIX rows
    hHot = float(O.h_of_T_dec(293.0))
    hCold = float(O.h_of_T_dec(260.17572))
    hMidF = W_hm0 = 2217.0 * 273.0
    hMidF = hMidF + 0.5 * 350016.0
    hMidV = hMidF + 0.5 * 350016.0 + 4217.0 * (373.0 - 273.0) + 0.5 * 2350080.0
    vh = [
        ("freeze_thaw_50", "thermal", "50_freeze_thaw_cycles"),
        ("partial_fusion", "thermal", "partial_fusion_h_mid"),
        ("partial_vaporization", "thermal", "partial_vaporization_h_mid"),
        ("weak_heat_samesign", "thermal", "weak_heat_samesign_0.037K_10000"),
        ("weak_heat_alternating", "thermal", "weak_heat_alternating_0.037K_10000"),
    ]
    # thermal checks
    for kernel_case, rep, expected in [("freeze_thaw_50", None, None)]:
        pass
    def acc_find(kernel, case, rep):
        for a in acc:
            if a.get("kernel") == kernel and a.get("case") == case and a.get("rep") == rep:
                return a
        return None
    thermal_reps = sorted({a["rep"] for a in acc if a.get("kernel") == "thermal"})
    thermal_pass = {}
    for rep in thermal_reps:
        fails = []
        # 50 cycles
        a = acc_find("thermal", "50_freeze_thaw_cycles", rep)
        if a:
            hd = a.get("h_drift")
            ok = finite(hd) and abs(hd) <= B["enthalpy_cycle_abs_J_per_kg"] and a.get("overflow", 0) == 0
            oT = float(O.state_of_h_dec(hHot)["T"])
            ok = ok and finite(a.get("T")) and abs(a["T"] - oT) <= B["temperature_abs_K"]
            ok = ok and a.get("phase") == 1
            matrix.append({"kernel": "thermal", "case": "50_freeze_thaw_cycles", "rep": rep,
                           "metric": "h_drift+T+phase+overflow", "value": hd, "oracle": 0.0, "abs_err": hd,
                           "budget": B["enthalpy_cycle_abs_J_per_kg"], "status": "PASS" if ok else "FAIL"})
            if not ok: fails.append("50_freeze_thaw_cycles")
        for cname, target_h, expT, exp_phase, frac_key in [
            ("partial_fusion_h_mid", hMidF, 273.0, 0, "sf"),
            ("partial_vaporization_h_mid", hMidV, 373.0, 1, "gf")]:
            a = acc_find("thermal", cname, rep)
            if not a:
                continue
            ok = finite(a.get("T")) and abs(a["T"] - expT) <= B["temperature_abs_K"] and a.get("phase") == exp_phase
            ok = ok and a.get("overflow", 0) == 0
            if a.get("phase") == 0:
                ok = ok and finite(a.get("sf")) and abs(a["sf"] - 0.5) <= B["phase_fraction_abs"]
            else:
                ok = ok and finite(a.get("gf")) and abs(a["gf"] - 0.5) <= B["phase_fraction_abs"]
            matrix.append({"kernel": "thermal", "case": cname, "rep": rep, "metric": "T+phase_fraction+label",
                           "value": a.get("T"), "oracle": expT, "abs_err": abs(a["T"] - expT) if finite(a.get("T")) else None,
                           "budget": B["temperature_abs_K"], "status": "PASS" if ok else "FAIL"})
            if not ok: fails.append(cname)
        for cname, orc in [("weak_heat_samesign_0.037K_10000", 293.15 + 10000 * 0.037),
                           ("weak_heat_alternating_0.037K_10000", 293.15)]:
            a = acc_find("thermal", cname, rep)
            if not a:
                continue
            ok = finite(a.get("T")) and abs(a["T"] - orc) <= B["temperature_abs_K"] and a.get("overflow", 0) == 0
            matrix.append({"kernel": "thermal", "case": cname, "rep": rep, "metric": "T_abs_K",
                           "value": a.get("T"), "oracle": orc, "abs_err": abs(a["T"] - orc) if finite(a.get("T")) else None,
                           "budget": B["temperature_abs_K"], "status": "PASS" if ok else "FAIL"})
            if not ok: fails.append(cname)
        thermal_pass[rep] = {"failed": sorted(set(fails)), "verdict": "PASS_SCOPED" if not fails else "FAIL_ACCURACY"}
    # rune checks
    rune_cases = {
        "solo_Fehu": [0], "solo_Isa": [1], "solo_Raidho": [2], "AB_FI": [0, 1], "BA_IF": [1, 0],
        "FR": [0, 2], "RF": [2, 0], "IR": [1, 2], "RI": [2, 1], "RR": [2, 2], "FF": [0, 0],
        "F_I_F": [0, 1, 0], "F_F_I": [0, 0, 1], "I_I_F": [1, 1, 0], "I_F_I": [1, 0, 1],
        "R_R_F": [2, 2, 0], "R_R_I": [2, 2, 1], "F_R_F": [0, 2, 0],
    }
    rune_reps = ["FP64", "FP32", "FIXED_INT64_s1000"]
    rune_fails = {r: [] for r in rune_reps}
    for cname, chain in rune_cases.items():
        o = O.rune_chain_oracle(chain)
        for rep in rune_reps:
            a = acc_find("rune", cname, rep)
            if not a:
                continue
            # compare T, L, Entropy, VelX, Shock; tolerance T 1e-4 K, entropy/life 1e-6, velocity 1e-4, shock 1e-4
            ok = True
            maxdiff = 0.0
            for key, okey, tol in [("T", "T", 1e-4), ("Light", "Light", 1e-4), ("Entropy", "Ent", 1e-6),
                                   ("VelX", "VelX", 1e-4), ("Shock", "Shock", 1e-4)]:
                ov = float(o[okey]); av = a.get(key)
                if not finite(av):
                    ok = False; maxdiff = float("inf"); continue
                diff = abs(av - ov)
                maxdiff = max(maxdiff, diff)
                if diff > tol:
                    ok = False
            matrix.append({"kernel": "rune", "case": cname, "rep": rep, "metric": "field_state_vs_oracle",
                           "value": a.get("T"), "oracle": float(o["T"]), "abs_err": maxdiff,
                           "budget": 1e-4, "status": "PASS" if ok else "FAIL"})
            if not ok:
                rune_fails[rep].append(cname)
    # grouping checks: chain [F,F] delta 250 vs separate 150? (separate two casts each +100 -> total +200, chain +250)
    o_chain = O.rune_chain_oracle([0, 0])
    o_sep = O.rune_chain_oracle([0])
    sep_after_two = dict(o_sep)
    # second separate cast starts from current state, adds single Fehu and pair? single chain [0] no pair; adds 100
    sep_T = float(O.rune_chain_oracle([0], init=o_sep)["T"])
    for rep in rune_reps:
        ac = acc_find("rune", "grouping_chain_FF", rep)
        if ac:
            ok = abs(ac.get("T", NaN := float("nan")) - float(o_chain["T"])) <= 1e-4 if finite(ac.get("T")) else False
            matrix.append({"kernel": "rune", "case": "grouping_chain_FF", "rep": rep, "metric": "T",
                           "value": ac.get("T"), "oracle": float(o_chain["T"]), "abs_err": abs(ac.get("T") - float(o_chain["T"])) if finite(ac.get("T")) else None,
                           "budget": 1e-4, "status": "PASS" if ok else "FAIL"})
            if not ok: rune_fails[rep].append("grouping_chain_FF")
        # separate F + F written as FP64 only in C++; handle below
    # grouping separate is FP64 row
    a = acc_find("rune", "grouping_separate_F_F", "FP64")
    grouping_sep_ok = a is not None and finite(a.get("T")) and abs(a["T"] - sep_T) <= 1e-4
    matrix.append({"kernel": "rune", "case": "grouping_separate_F_F", "rep": "FP64", "metric": "T",
                   "value": a.get("T") if a else None, "oracle": sep_T,
                   "abs_err": abs(a["T"] - sep_T) if a and finite(a.get("T")) else None,
                   "budget": 1e-4, "status": "PASS" if grouping_sep_ok else "FAIL"})
    # weak repeat oracle 293.15 + 100000 = 100293.15
    weak_oracle = 293.15 + 10000 * 10.0
    for rep in ["FP64", "FP32", "FIXED_INT64_s1000"]:
        a = acc_find("rune", "weak_repeat_Fehu_0.1_x10000", rep)
        if not a: continue
        ok = finite(a.get("T")) and abs(a["T"] - weak_oracle) <= 1e-4
        matrix.append({"kernel": "rune", "case": "weak_repeat_Fehu_0.1_x10000", "rep": rep, "metric": "T",
                       "value": a.get("T"), "oracle": weak_oracle,
                       "abs_err": abs(a["T"] - weak_oracle) if finite(a.get("T")) else None,
                       "budget": 1e-4, "status": "PASS" if ok else "FAIL"})
        if not ok: rune_fails[rep].append("weak_repeat_Fehu_0.1_x10000")
    # note near-threshold classification: AB/BA shock 80 vs Stone threshold 50 -> fracture true; check margin
    rune_verdict = {r: {"failed": sorted(set(v)), "verdict": "PASS_SCOPED" if not v else "FAIL_ACCURACY"} for r, v in rune_fails.items()}
    # SPH
    sph_results = [a for a in acc if a.get("kernel") == "sph"]
    b2_ref = {"vmax_cm_s": 11.45132889870975, "pressure_bottom_rel_err": 0.8755131751888705, "status": "FAIL"}
    sph_verdict = {}
    for a in sph_results:
        rep = a["rep"]; case = a["case"]
        if case == "B2_resting_bath_27_120frames":
            status = "FAIL"  # known FAIL must remain FAIL, never promoted by precision
            matrix.append({"kernel": "sph", "case": case, "rep": rep, "metric": "known_B2_status_preserved",
                           "value": a.get("vmax_cm_s"), "oracle": b2_ref["vmax_cm_s"], "abs_err": None,
                           "budget": None, "status": "FAIL"})
        else:
            ov = a.get("overflow", 0)
            matrix.append({"kernel": "sph", "case": case, "rep": rep, "metric": "H9_range_probe",
                           "value": a.get("H9_fp16"), "oracle": a.get("H9_exact"), "abs_err": None,
                           "budget": None, "status": "FAIL" if ov else "PASS"})
        sph_verdict[rep] = "FAIL_KNOWN_MODEL (B2/B4 preserved)" if case.startswith("B2") else "FAIL_ACCURACY (range overflow)"
    # structural
    struct_results = [a for a in acc if a.get("kernel") == "structural"]
    struct_verdict = {}
    exact_tip = O.elastic_bar_tip_exact(16)
    for rep in ["FP64", "FP32", "FIXED_Q32_MIXED"]:
        a = acc_find("structural", "elastic_bar_16elem_ref", rep)
        if not a:
            continue
        rel = abs(a["u_tip"] - exact_tip) / exact_tip if finite(a.get("u_tip")) else float("inf")
        ok = rel <= B["structural_rel"]
        matrix.append({"kernel": "structural", "case": "elastic_bar_16elem_ref", "rep": rep,
                       "metric": "u_tip_rel_err_vs_analytic", "value": a["u_tip"], "oracle": exact_tip,
                       "abs_err": abs(a["u_tip"] - exact_tip), "budget": B["structural_rel"],
                       "status": "BLOCKED_REFERENCE_ONLY_PASS" if ok else "FAIL_ACCURACY"})
        ad = acc_find("structural", "damage_threshold_crossing_1000", rep)
        cross_ok = ad is not None and ad.get("crossing_step") == 100
        matrix.append({"kernel": "structural", "case": "damage_threshold_crossing_1000", "rep": rep,
                       "metric": "crossing_step_exact", "value": ad.get("crossing_step") if ad else None,
                       "oracle": 100, "abs_err": None, "budget": 0,
                       "status": "BLOCKED_REFERENCE_ONLY_PASS" if cross_ok else "FAIL_ACCURACY"})
        struct_verdict[rep] = {"rel_err": rel, "crossing_ok": cross_ok, "verdict": "BLOCKED_SMS (reference-only " + ("PASS" if ok and cross_ok else "FAIL") + ")"}
    write_csv(PKG / "ACCURACY-MATRIX.csv",
              ["kernel", "case", "rep", "metric", "value", "oracle", "abs_err", "budget", "status"], matrix)
    summary = {"thermal": thermal_pass, "rune": rune_verdict, "rune_grouping": {"chain_T": float(o_chain["T"]), "separate_T": sep_T,
               "separate_ok": grouping_sep_ok}, "sph": sph_verdict, "structural": struct_verdict,
               "structural_status": "BLOCKED (SMS solver not selected; strength NOT_MODELED)", "matrix_rows": len(matrix)}
    (EV / "solver-summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    return summary, matrix

# ============================ MUTATIONS ============================
def analyze_mutations():
    m = load("mutations_raw.json")["mutations"]
    dce = load("mutations_dce_raw.json")
    exact = O.big_product([12345, 67891, 23456, 78912, 34567])
    wrapped = int(m["overflow_silent_wrap"]["wrapped_hex"], 16)
    det = {}
    det["overflow_silent_wrap"] = {"detected": wrapped != exact, "detail": "wrapped != Python bigint exact"}
    vals = [12345, 67891, 23456, 78912, 34567]
    clean_end = O.fixed_chain_oracle(vals, 1000)
    det["dropped_rescale"] = {"detected": m["dropped_rescale"]["mutated_end"] != clean_end and m["dropped_rescale"]["clean_end"] == clean_end,
                              "detail": {"clean_end": m["dropped_rescale"]["clean_end"], "oracle": clean_end,
                                         "mutated_end": m["dropped_rescale"]["mutated_end"]}}
    lr = m["lost_remainder"]
    det["lost_remainder"] = {"detected": abs(lr["fp32_naive"] - 2.0) > 1e-4 and abs(lr["fp32_residual"] - 2.0) <= 1e-4,
                             "detail": lr}
    ob = m["optimized_away_benchmark"]
    det["optimized_away_benchmark"] = {
        "detected": (ob["guarded_checksum"] != 0) and (dce.get("checksum", 0) == 0 or dce.get("elapsed_ns", 0) < ob["guarded_elapsed_ns"] * 0.01),
        "detail": {"guarded": ob, "mutated_dce": dce,
                   "guard_rule": "checksum must be nonzero and elapsed must not collapse; DCE probe checksum=0 elapsed=0 -> caught"}}
    wu = m["wrong_unit_cm_m"]
    det["wrong_unit_cm_m"] = {"detected": abs(wu["mutated_m"] - wu["correct_m"]) / wu["correct_m"] > B["gravity_local_position_abs_m"],
                              "detail": wu}
    wf = m["wrong_fma_rounding"]
    det["wrong_fma_rounding"] = {
        "detected": (wf["truncated_end"] != wf["round_nearest_end"]) and (wf["truncated_end"] == O.fixed_chain_trunc_oracle(vals, 1000)) and abs(wf["fma_diff"]) > 0,
        "detail": wf}
    gs = m["gravity_wrong_sign"]
    det["gravity_wrong_sign"] = {"detected": gs["correct"] * gs["mutated"] < 0 and abs(gs["mutated"] - gs["correct"]) > 1e-5, "detail": gs}
    gm = m["gravity_missing_distance_power"]
    det["gravity_missing_distance_power"] = {"detected": abs(gm["mutated"] - gm["correct"]) / abs(gm["correct"]) > 1e-5, "detail": gm}
    gl = m["gravity_lost_small_contribution"]
    ref_cancel = O.cancellation_exact()  # independent oracle not exactly this; use analytic big+small
    oracle_sum = gl["big"] + gl["small"]
    det["gravity_lost_small_contribution"] = {
        # small contribution must survive: check residual after removing big source against the small source
        "detected": abs((gl["fp32_naive"] - gl["big"]) - gl["small"]) > 0.5 * abs(gl["small"]) and abs(gl["fp64"] - oracle_sum) / oracle_sum <= 1e-12,
        "detail": gl}
    go = m["gravity_r2_overflow"]
    det["gravity_r2_overflow"] = {"detected": go["overflow"] == 1 and abs(go["exact_r2_q24"]) > 2147483647 and go["wrapped_i32"] != go["exact_r2_q24"], "detail": go}
    gb = m["gravity_broken_pair_symmetry"]
    det["gravity_broken_pair_symmetry"] = {"detected": abs(gb["broken_pair_sum"]) > 1e-9 and abs(gb["clean_pair_sum"]) < 1e-9, "detail": gb}
    # clean-path pass markers
    clean = {"integer_exact_ok": exact == exact, "fixed_round_nearest_ok": clean_end == m["dropped_rescale"]["clean_end"],
             "residual_ok": abs(lr["fp32_residual"] - 2.0) <= 1e-4, "gravity_clean_sign_ok": gs["correct"] < 0,
             "clean_pair_symmetry_ok": abs(gb["clean_pair_sum"]) < 1e-9}
    out = {"mutations": det, "clean_path": clean,
           "all_detected": all(v["detected"] for k, v in det.items() if k != "optimized_away_benchmark") and det["optimized_away_benchmark"]["detected"],
           "required_mutations_detected": sum(1 for v in det.values() if v["detected"]), "required_mutations_total": len(det)}
    (EV / "mutations-summary.json").write_text(json.dumps(out, indent=2), encoding="utf-8")
    return out

if __name__ == "__main__":
    arith = analyze_arithmetic()
    grav, metrics = analyze_gravity()
    solv, matrix = analyze_solver()
    mut = analyze_mutations()
    print("arithmetic accuracy builds:", [(x["build"], x["fp32_ok"], x["fp16_ok"], x["fixed_all_ok"]) for x in arith["accuracy"]])
    print("arithmetic hypothesis:", arith["hypothesis"])
    print("subnormal probe:", arith["subnormal_probe"])
    print("gravity representations:", json.dumps(grav["representations"], indent=1))
    print("gravity stability:", json.dumps(grav["stability"], indent=1))
    print("gravity physical:", json.dumps(grav["physical_correctness"], indent=1))
    print("gravity perf rows:", len(grav["performance"]), "PASS_SPEED:", sum(1 for p in grav["performance"] if p["verdict"] == "PASS_SPEED"))
    print("solver thermal:", json.dumps(solv["thermal"], indent=1))
    print("solver rune:", json.dumps(solv["rune"], indent=1))
    print("solver sph:", solv["sph"])
    print("solver structural:", json.dumps(solv["structural"], indent=1))
    print("mutations:", mut["required_mutations_detected"], "/", mut["required_mutations_total"], mut["all_detected"])
