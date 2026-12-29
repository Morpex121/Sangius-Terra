"""Precision experiments E1-E5, E9 (core fields). Evidence JSON is raw; verdicts computed in run_all."""
from __future__ import annotations

import json
import math
import pathlib
import struct
import sys
import time
from decimal import Decimal

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
sys.path.insert(0, str(HERE))
import prec_lib as pl
import oracle_prec as op

PREV_TOOLS = PKG.parent / "SPF-AM-UNIFIED-MATTER-CORE-1" / "tools"
if PREV_TOOLS.exists():
    sys.path.insert(0, str(PREV_TOOLS))
    import matter_core as base_core
else:
    base_core = None

BUDGET_T = 1e-3
BUDGET_H_CYCLE = 1e-2
BUDGET_FRAC = 1e-4
BUDGET_MASS = 1e-6
BUDGET_LOCAL_CM = 1e-2
BUDGET_CONTACT_T = 1e-3


def rnd32(x):
    try:
        return struct.unpack("<f", struct.pack("<f", float(x)))[0]
    except OverflowError:
        return math.copysign(math.inf, float(x))


def rnd16(x):
    x = float(x)
    if math.isnan(x) or math.isinf(x):
        return x
    if abs(x) > pl.FP16_MAX:
        return math.copysign(math.inf, x)
    try:
        return struct.unpack("<e", struct.pack("<e", x))[0]
    except OverflowError:
        return math.copysign(math.inf, x)


def rnd_bf16(x):
    x = float(x)
    if math.isnan(x) or math.isinf(x):
        return x
    if abs(x) > pl.FP32_MAX:
        return math.copysign(math.inf, x)
    try:
        f = struct.unpack("<f", struct.pack("<f", x))[0]
    except OverflowError:
        return math.copysign(math.inf, x)
    b = struct.unpack("<I", struct.pack("<f", f))[0]
    if ((b >> 23) & 0xFF) == 0xFF:
        return f
    lsb = (b >> 16) & 1
    b = (b + 0x7FFF + lsb) & 0xFFFF0000
    return struct.unpack("<f", struct.pack("<I", b))[0]


def fixed_rounder(scale, bits, signed=True, saturate=False):
    if signed:
        lo, hi = -(1 << (bits - 1)), (1 << (bits - 1)) - 1
    else:
        lo, hi = 0, (1 << bits) - 1
    state = {"overflow": 0}
    def r(x):
        x = float(x)
        if not math.isfinite(x):
            return x
        q = int(round(x / scale))
        if q < lo or q > hi:
            state["overflow"] += 1
            if saturate:
                q = lo if q < lo else hi
            else:
                return math.copysign(math.inf, x)
        return q * scale
    return r, state


# ============================ E1 weak heat ============================
def _run_scalar_rep(name, initial, delta, n, alternating, mode, rnd, extra=None):
    """Tight loop for accumulation representations. mode: plain/residual/step_plain/step_res."""
    overflow = 0; nan = 0
    v = initial
    if mode in ("step_plain", "step_res"):
        stored = round(v, extra) if extra is not None else round(v)
    else:
        stored = rnd(v)
    res = v - stored
    max_abs = 0.0
    for i in range(n):
        d = delta if (not alternating or i % 2 == 0) else -delta
        if mode == "plain":
            if math.isinf(stored) or math.isnan(stored):
                if math.isnan(stored): nan += 1
                else: overflow += 1
                if i > 10:  # already nonfinite; record and stop loop
                    pass
            nv = rnd(stored + d)
            if math.isinf(nv) and math.isfinite(stored + d): overflow += 1
            if math.isnan(nv): nan += 1
            stored = nv
        elif mode == "residual":
            s = stored + res + d
            ns = rnd(s)
            if math.isinf(ns) and math.isfinite(s): overflow += 1
            if math.isnan(ns): nan += 1
            res = s - ns
            stored = ns
        elif mode == "step_plain":
            # round each step to a decimal step (stored itself lives on grid)
            nv = round(stored + d, extra) if extra is not None else round(stored + d)
            stored = nv
        elif mode == "step_res":
            s = stored + res + d
            ns = round(s, extra) if extra is not None else round(s)
            res = s - ns
            stored = ns
        if (i & 0x3FF) == 0:
            val = stored + (0.0 if mode in ("plain", "step_plain") else res)
            if math.isfinite(val):
                err = abs(val - (delta * (i + 1) if (not alternating or (i + 1) % 2 == 1) else 0.0))
                if err > max_abs: max_abs = err
        if math.isinf(stored) and mode in ("plain", "step_plain"):
            break
    val = stored + (0.0 if mode in ("plain", "step_plain") else res)
    # exact net from Decimal
    if alternating:
        net = Decimal("0") if n % 2 == 0 else Decimal(str(delta))
    else:
        net = Decimal(str(delta)) * n
    final_true = float(Decimal(str(initial)) + net)
    return {"rep": name, "n": n, "alternating": alternating, "final_stored": stored, "final_value": val,
            "final_true": final_true, "err_value": abs(val - final_true) if math.isfinite(val) else None,
            "err_stored": abs(stored - final_true) if math.isfinite(stored) else None,
            "overflow": overflow, "nan": nan, "finite": math.isfinite(val)}


def run_e1():
    t0 = time.perf_counter()
    delta = 0.037
    initial = 293.0
    reps = [
        ("FP64", "plain", lambda x: float(x), None),
        ("FP32", "plain", rnd32, None),
        ("FP32+FP64RES", "residual", rnd32, None),
        ("FP16", "plain", rnd16, None),
        ("FP16+FP64RES", "residual", rnd16, None),
        ("BF16", "plain", rnd_bf16, None),
        ("BF16+FP64RES", "residual", rnd_bf16, None),
        ("QUANT_0.1_plain", "step_plain", None, 1),
        ("QUANT_0.01_plain", "step_plain", None, 2),
        ("QUANT_0.001_plain", "step_plain", None, 3),
        ("QUANT_0.001_res", "step_res", None, 3),
    ]
    # fixed int accumulators with residual: scale 1e-3 K int64; scale 1e-3 K int32; scale 1e-6 K int64
    f_i64_milli, st_i64 = fixed_rounder(1e-3, 64, True)
    f_i32_milli, st_i32 = fixed_rounder(1e-3, 32, True)
    f_i64_micro, st_i64u = fixed_rounder(1e-6, 64, True)
    reps += [("FIXED_INT64_1e-3K+RES", "residual", f_i64_milli, None),
             ("FIXED_INT32_1e-3K+RES", "residual", f_i32_milli, None),
             ("FIXED_INT64_1e-6K+RES", "residual", f_i64_micro, None)]
    results = []
    for n in [100, 1000, 10000, 100000, 1000000]:
        for alternating in [True, False]:
            for name, mode, fn, extra in reps:
                t1 = time.perf_counter()
                r = _run_scalar_rep(name, initial, delta, n, alternating, mode, fn, extra)
                r["elapsed_s"] = time.perf_counter() - t1
                results.append(r)
    # summarize per rep/sign: first failure N vs budget, final error at 1e6
    summary = {}
    for name, mode, fn, extra in reps:
        for alternating in [True, False]:
            rows = [r for r in results if r["rep"] == name and r["alternating"] == alternating]
            rows.sort(key=lambda r: r["n"])
            first_fail = next((r["n"] for r in rows if r["err_value"] is None or r["err_value"] > BUDGET_T), None)
            last = rows[-1]
            summary[f"{name}|{'alt' if alternating else 'same'}"] = {
                "first_fail_n_over_budget_T1e-3": first_fail,
                "final_n": last["n"], "err_value": last["err_value"], "err_stored": last["err_stored"],
                "overflow": sum(r["overflow"] for r in rows), "finite": last["finite"]}
    # domain note: FP32-only without residual; FP16 range
    return {"gate": "E1", "budget_T_abs_K": BUDGET_T, "delta_K_per_step": delta, "initial_K": initial,
            "elapsed_s": time.perf_counter() - t0, "results": results, "summary": summary,
            "fixed_overflow_counts": {"INT64_1e-3": st_i64["overflow"], "INT32_1e-3": st_i32["overflow"], "INT64_1e-6": st_i64u["overflow"]}}


# ============================ E2 thermal phase ============================
def _phase_eval_h(h_double, store_rnd, name):
    """Evaluate thermal state from stored enthalpy (after rounding to representation)."""
    stored = store_rnd(float(h_double))
    if not math.isfinite(stored):
        return {"rep": name, "stored_h": stored, "finite": False, "phase": None, "T": None, "sf": None, "lf": None, "gf": None}
    T, phase, sf, lf, gf = op.d_T_phase_of_h(Decimal(str(stored)))
    return {"rep": name, "stored_h": stored, "finite": True, "phase": phase, "T": float(T), "sf": float(sf), "lf": float(lf), "gf": float(gf)}


def run_e2():
    t0 = time.perf_counter()
    anc = op.d_anchors()
    h293 = op.d_h_of_T(293)
    h_cool = op.d_h_of_T(Decimal("260.17572"))
    Q_cool = h_cool - h293  # exact Decimal, J/kg for 1 kg
    Q_cool_f = float(Q_cool)
    h293_f = float(h293)
    reps = [
        ("FP64", float, 1.0),
        ("FP32", rnd32, 1.0),
        ("FP32+FP64RES", rnd32, 1.0),
        ("FP16_J", rnd16, 1.0),
        ("FP16_kJ", lambda x: rnd16(x) if abs(x) <= 1e6 else rnd16(x), 0.001),  # value in kJ (scale 1e-3 J)
        ("BF16_J", rnd_bf16, 1.0),
        ("BF16_kJ", rnd_bf16, 0.001),
    ]
    f_i64_mj, st64 = fixed_rounder(1e-3, 64, True)
    f_i32_mj, st32 = fixed_rounder(1e-3, 32, True)
    reps += [("FIXED_INT64_mJ", f_i64_mj, 1.0), ("FIXED_INT32_mJ", f_i32_mj, 1.0)]
    # representation where storage is kJ-scaled stored as float16 but residual in FP64 J
    reps += [("FP16_kJ+FP64RES", rnd16, 0.001)]
    results = {}
    for name, rnd, unit_scale in reps:
        # unit_scale: stored_value = round(h_J_per_kg * unit_scale) in representation; for J reps unit_scale=1
        # state h_J stored as value/unit_scale; residual kept in J (for +RES reps) in double
        init_stored = rnd(h293_f * unit_scale)
        overflow = 0; nan = 0
        if not math.isfinite(init_stored) or init_stored == 0.0 and h293_f != 0.0:
            overflow += 1
        stored = init_stored
        res_J = h293_f - (stored / unit_scale) if math.isfinite(stored) else 0.0
        has_res = "RES" in name
        if not has_res:
            res_J = 0.0
        wrong_phase = 0; max_frac_err = 0.0; phase_timeline_ok = True
        mid_values = []
        q_step = Q_cool_f * unit_scale
        for cyc in range(50):
            for step, dJ in ((0, Q_cool_f), (1, -Q_cool_f)):
                if not math.isfinite(stored):
                    overflow += 1
                    break
                if has_res:
                    s_J = stored / unit_scale + res_J + dJ
                    ns = rnd(s_J * unit_scale)
                    if not math.isfinite(ns):
                        overflow += 1
                        break
                    res_J = s_J - ns / unit_scale
                    stored = ns
                else:
                    stored = rnd(stored + dJ * unit_scale)
                    if not math.isfinite(stored):
                        overflow += 1
                        break
                # mid-cycle (after cooling) check phase/T against exact oracle at h_cool
                if step == 0:
                    h_now = (stored / unit_scale) + (res_J if has_res else 0.0)
                    if math.isfinite(h_now):
                        T, ph, sf, lf, gf = op.d_T_phase_of_h(Decimal(str(h_now)))
                        if ph != "Solid" or abs(float(T) - 260.17572) > 1.0:  # coarse phase/state event check
                            wrong_phase += 1
                else:
                    h_now = (stored / unit_scale) + (res_J if has_res else 0.0)
                    if math.isfinite(h_now):
                        T, ph, sf, lf, gf = op.d_T_phase_of_h(Decimal(str(h_now)))
                        if ph != "Liquid" or abs(float(T) - 293.0) > 1.0:
                            wrong_phase += 1
        h_end_value = (stored / unit_scale + (res_J if has_res else 0.0)) if math.isfinite(stored) else None
        h_end_stored = (stored / unit_scale) if math.isfinite(stored) else None
        drift_value = abs(h_end_value - h293_f) if h_end_value is not None else None
        drift_stored = abs(h_end_stored - h293_f) if h_end_stored is not None else None
        # partial phase tests at mid-fusion and mid-vaporization (exact Decimal anchors)
        h_mid_f = anc["hm0"] + anc["lf"] / Decimal(2)
        h_mid_v = anc["hb0"] + anc["lv"] / Decimal(2)
        def storage_only(hD):
            q = rnd(float(hD) * unit_scale)
            return (q / unit_scale) if math.isfinite(q) else q
        pf = _phase_eval_h(h_mid_f, storage_only, name)
        pv = _phase_eval_h(h_mid_v, storage_only, name)
        # errors vs exact decimal
        pf_err = None
        if pf["finite"]:
            pf_err = {"sf": abs(pf["sf"] - 0.5), "T": abs(pf["T"] - 273.0), "phase_ok": pf["phase"] == "Solid"}
        pv_err = None
        if pv["finite"]:
            pv_err = {"gf": abs(pv["gf"] - 0.5), "T": abs(pv["T"] - 373.0), "phase_ok": pv["phase"] == "Liquid"}
        results[name] = {
            "unit_scale": unit_scale, "has_residual": has_res, "overflow": overflow,
            "wrong_phase_count": wrong_phase, "H_drift_value_J": drift_value, "H_drift_stored_J": drift_stored,
            "h_end_value": h_end_value, "h_end_stored": h_end_stored, "finite": h_end_value is not None and math.isfinite(h_end_value),
            "partial_fusion": pf, "partial_fusion_err": pf_err, "partial_vaporization": pv, "partial_vaporization_err": pv_err,
        }
    # exact reference values
    ref = {"h293_J_per_kg": h293_f, "h_260.17572_J_per_kg": float(h_cool), "Q_cool_J_per_kg": Q_cool_f,
           "h_mid_fusion": float(anc["hm0"] + anc["lf"] / Decimal(2)), "h_mid_vaporization": float(anc["hb0"] + anc["lv"] / Decimal(2))}
    return {"gate": "E2", "budget_H_cycle_J_per_kg": BUDGET_H_CYCLE, "budget_fraction_abs": BUDGET_FRAC,
            "reference": ref, "elapsed_s": time.perf_counter() - t0, "results": results,
            "fixed_overflow": {"INT64": st64["overflow"], "INT32": st32["overflow"]}}


# ============================ E3 rune precision ============================
def run_e3():
    t0 = time.perf_counter()
    # source constants (same as SPF-AM-UNIFIED Gate E; source parity pinned there)
    RUNES = {"Fehu": {"T": 100.0}, "Isa": {"T": -100.0}, "Raidho": {"T": 0.0}}
    PAIRS = {("Fehu", "Fehu"): {"T": 50.0}, ("Isa", "Isa"): {"T": -50.0},
             ("Fehu", "Raidho"): {"T": 50.0}, ("Raidho", "Fehu"): {"T": 30.0},
             ("Isa", "Raidho"): {"T": -30.0}, ("Raidho", "Isa"): {"T": -20.0}}
    TRIPLES = {("Fehu", "Fehu", "Isa"): {"T": 200.0}, ("Isa", "Isa", "Fehu"): {"T": -200.0},
               ("Fehu", "Isa", "Fehu"): {"T": 150.0, "ShockMult": 1.5}, ("Isa", "Fehu", "Isa"): {"T": -150.0, "ShockMult": 1.5}}
    triggers = {("Fehu", "Isa"), ("Isa", "Fehu")}

    def run_field(chain, start, rnd):
        # scalar format applied to every addition to T (round each op), peak/trough compared in same fmt
        T = rnd(start)
        light = 0.0; vel = 0.0; entropy = 0.5
        peak = T; trough = T
        shock_req = False; shock_mult = 1.0
        raw_T = start
        for name, mag in chain:
            raw_T += RUNES[name]["T"] * mag
            T = rnd(T + rnd(RUNES[name]["T"] * mag))
            peak = max(peak, T); trough = min(trough, T)
        for i in range(len(chain) - 1):
            key = (chain[i][0], chain[i + 1][0])
            if key in triggers: shock_req = True
            eff = PAIRS.get(key)
            if eff:
                T = rnd(T + rnd(eff["T"]))
                raw_T += eff["T"]
                peak = max(peak, T); trough = min(trough, T)
        for i in range(len(chain) - 2):
            key3 = (chain[i][0], chain[i + 1][0], chain[i + 2][0])
            eff = TRIPLES.get(key3)
            if eff:
                T = rnd(T + rnd(eff["T"]))
                raw_T += eff["T"]
                if "ShockMult" in eff: shock_mult = eff["ShockMult"]
                peak = max(peak, T); trough = min(trough, T)
        shock = 0.0
        if shock_req:
            shock = rnd(rnd(peak - trough) * rnd(0.8) * shock_mult)
        return {"T_field": T, "shock": shock, "peak": peak, "trough": trough, "exact_raw_T": raw_T}

    reps = {
        "FP64": (lambda x: float(x), 1.0),
        "FP32": (rnd32, 4.0),
        "FP16": (rnd16, 2.0),
        "BF16": (rnd_bf16, 2.0),
        "QUANT_0.1": (lambda x: round(x, 1), 4.0),
        "QUANT_0.01": (lambda x: round(x, 2), 4.0),
        "FP32+FP64RES": (rnd32, 8.0),
    }
    f32fix, _ = fixed_rounder(1e-3, 32, True)
    reps["FIXED_INT32_1e-3K"] = (f32fix, 4.0)
    chains = {
        "Fehu": [("Fehu", 1.0)], "Isa": [("Isa", 1.0)], "Raidho": [("Raidho", 1.0)],
        "Fehu_Isa_AB": [("Fehu", 1.0), ("Isa", 1.0)], "Isa_Fehu_BA": [("Isa", 1.0), ("Fehu", 1.0)],
        "Fehu_Raidho_AB": [("Fehu", 1.0), ("Raidho", 1.0)], "Raidho_Fehu_BA": [("Raidho", 1.0), ("Fehu", 1.0)],
        "Isa_Raidho_AB": [("Isa", 1.0), ("Raidho", 1.0)], "Raidho_Isa_BA": [("Raidho", 1.0), ("Isa", 1.0)],
        "Fehu_Fehu_chain": [("Fehu", 1.0), ("Fehu", 1.0)],
        "Fehu_Isa_Fehu_triple": [("Fehu", 1.0), ("Isa", 1.0), ("Fehu", 1.0)],
        "Isa_Fehu_Isa_triple": [("Isa", 1.0), ("Fehu", 1.0), ("Isa", 1.0)],
    }
    results = {}
    for rname, (rnd, bytes_hint) in reps.items():
        res = {}
        for cname, chain in chains.items():
            res[cname] = run_field(chain, 293.15, rnd)
        # exact integer field delta vs source-exact raw T: check zero error for field deltas
        max_field_err = max(abs(v["T_field"] - v["exact_raw_T"]) for v in res.values())
        # classification checks
        ab_ba_eq_fehu_isa = abs(res["Fehu_Isa_AB"]["T_field"] - res["Isa_Fehu_BA"]["T_field"]) < 1e-12 and abs(res["Fehu_Isa_AB"]["shock"] - res["Isa_Fehu_BA"]["shock"]) < 1e-12
        order_dep_fr = abs(res["Fehu_Raidho_AB"]["T_field"] - res["Raidho_Fehu_BA"]["T_field"]) > 1e-9
        grouping = abs(res["Fehu_Fehu_chain"]["T_field"] - 375.0607) < 1.0
        # R2 cast mapping: field->T material with humidity 0.5; use exact Decimal oracle comparison for phase at 11Q/1Q1Q
        results[rname] = {"chains": res, "max_field_abs_err_vs_exact_raw": max_field_err,
                          "AB_BA_Fehu_Isa_equivalent": ab_ba_eq_fehu_isa, "AB_BA_Fehu_Raidho_order_dependent": order_dep_fr,
                          "FehuFehu_chain_field_T": res["Fehu_Fehu_chain"]["T_field"],
                          "Fehu_Isa_shock": res["Fehu_Isa_AB"]["shock"],
                          "FehuIsaFehu_shock": res["Fehu_Isa_Fehu_triple"]["shock"],
                          "storage_bytes_hint": bytes_hint}
    # resonance cost accumulation separate (sum M^1.2): 1000 repeats of chain magnitudes to create accumulation drift
    def cost_loop(chain_mags, repeats, rnd, mode="plain"):
        stored = rnd(0.0)
        resd = 0.0
        exact = sum(Decimal(str(m)) ** Decimal("1.2") for m in chain_mags) * repeats
        for r in range(repeats):
            for m in chain_mags:
                term = rnd(float(Decimal(str(m)) ** Decimal("1.2")))
                if mode == "res":
                    s = stored + resd + term
                    ns = rnd(s)
                    resd = s - ns; stored = ns
                else:
                    stored = rnd(stored + term)
        val = stored + (resd if mode == "res" else 0.0)
        rel = abs(float(val) - float(exact)) / float(exact) if float(exact) != 0 else 0.0
        return {"value": float(val), "exact": float(exact), "rel_err": rel, "finite": math.isfinite(float(val))}
    resonance = {}
    mags = [1.0, 1.5, 2.0, 3.0, 5.0, 10.0]
    for rname, (rnd, _) in reps.items():
        mode_res = "res" if "RES" in rname else "plain"
        resonance[rname] = {"cost_1000rep_plain": cost_loop(mags, 1000, rnd, mode_res)}
        if rname == "FP32":
            resonance[rname]["cost_1000rep_residual"] = cost_loop(mags, 1000, rnd, "res")
    # R2 cast mapping and phase threshold margins under precision: use Decimal exact mapping for material T from field T
    hc = Decimal("1000") * Decimal("4217") / (Decimal("2700") * Decimal("769"))
    eff_hc = hc * Decimal("1.5")  # fixture humidity 0.5
    r2 = {}
    for rname in ["FP64", "FP32", "FP16", "BF16", "QUANT_0.1", "QUANT_0.01", "FIXED_INT32_1e-3K"]:
        res = results[rname]["chains"]
        temp_map = {}
        for cid in ["Fehu", "Fehu_Isa_AB", "Fehu_Fehu_chain", "Fehu_Raidho_AB", "Raidho_Fehu_BA", "Fehu_Isa_Fehu_triple"]:
            cast_T_field = res[cid]["T_field"] - 293.15
            delta_mat = cast_T_field / float(eff_hc) if math.isfinite(cast_T_field) else math.inf
            T_target = 293.0 + delta_mat
            if math.isfinite(T_target):
                _, ph, sf, lf, gf = op.d_T_phase_of_h(op.d_h_of_T(T_target))
                temp_map[cid] = {"T_field": res[cid]["T_field"], "T_material": T_target, "phase": ph}
            else:
                temp_map[cid] = {"T_field": res[cid]["T_field"], "T_material": None, "phase": "NONFINITE"}
        # two separate Fehu casts = 2 * solo field delta
        two_delta_field = 2.0 * (res["Fehu"]["T_field"] - 293.15)
        two_target = 293.0 + two_delta_field / float(eff_hc) if math.isfinite(two_delta_field) else math.inf
        if math.isfinite(two_target):
            _, ph2, _, _, _ = op.d_T_phase_of_h(op.d_h_of_T(two_target))
            temp_map["Two_separate_Fehu"] = {"T_field": 293.15 + two_delta_field, "T_material": two_target, "phase": ph2}
        else:
            temp_map["Two_separate_Fehu"] = {"T_field": two_delta_field, "T_material": None, "phase": "NONFINITE"}
        r2[rname] = temp_map
    # reference values from exact model
    ref_T = {"Fehu_solo": 293.0 + 100.0 / float(eff_hc), "FehuFehu_chain": 293.0 + 250.0 / float(eff_hc),
             "two_separate_Fehu": 293.0 + 2 * (100.0 / float(eff_hc)),
             "FehuRaidho": 293.0 + 150.0 / float(eff_hc), "RaidhoFehu": 293.0 + 130.0 / float(eff_hc)}
    # budget check thresholds: exact field classification required for FP64 and fixed integer/quantized-grid reps where
    # the grid itself can represent the integer field sums; lower formats are evaluated against the 1e-9 exact budget too.
    crit_field_exact = all(results[r]["max_field_abs_err_vs_exact_raw"] <= 1e-9 for r in ["FP64", "FIXED_INT32_1e-3K"])
    out_field_exact_all = {r: results[r]["max_field_abs_err_vs_exact_raw"] <= 1e-9 for r in results}
    crit_r2 = all(abs(r2[r]["Fehu_Fehu_chain"]["T_material"] - ref_T["FehuFehu_chain"]) <= 1e-4 for r in ["FP64", "FP32"])
    phase_margin = {"observed_Gas_T": 375.0607, "boil_T": 373.0, "margin_over_boil_K": 375.0607 - 373.0,
                    "phase_gas_fraction_11Q_under_reps": {r: r2[r]["Fehu_Fehu_chain"]["phase"] for r in r2},
                    "phase_liquid_1Q1Q_under_reps": {r: r2[r]["Two_separate_Fehu"]["phase"] for r in r2}}
    return {"gate": "E3", "elapsed_s": time.perf_counter() - t0, "results": results, "resonance": resonance,
            "r2_reference_T": ref_T, "r2_under_reps": r2, "phase_margin": phase_margin,
            "field_exact_all_reps": out_field_exact_all,
            "criteria": {"field_exact_for_exact_integer_reps": crit_field_exact, "r2_T_budget_FP64_FP32": crit_r2}}


# ============================ E4 contact + diffusion ============================
def run_e4():
    t0 = time.perf_counter()
    out = {"gate": "E4", "contact": {}, "diffusion": {}}
    # --- contact 2-body linear exact (Water 1kg 350K + Water 2kg 300K), k=100, t=50s ---
    Ca, Cb = 4217.0, 8434.0
    t_end = 50.0; k_contact = 100.0
    Ta0, Tb0 = 350.0, 300.0
    Ta_ex, Tb_ex = op.d_contact_linear_exact(Ta0, Tb0, Ca, Cb, k_contact, t_end)
    contact_reps = [
        ("FP64", float, 1.0), ("FP32", rnd32, 1.0), ("FP16", rnd16, 1.0), ("BF16", rnd_bf16, 1.0),
        ("QUANT_0.1", lambda x: round(x, 1), 1.0), ("QUANT_0.01", lambda x: round(x, 2), 1.0),
        ("QUANT_0.001", lambda x: round(x, 3), 1.0),
    ]
    f_i32, _ = fixed_rounder(1e-3, 32, True)
    contact_reps.append(("FIXED_INT32_1e-3K", f_i32, 1.0))
    # mixed residual contact: enthalpy-based FP32+residual better represented in E2; here temperature FP32+FP64 residual
    for dt in [0.5, 0.25, 0.125]:
        ckey = f"dt_{dt}"
        out["contact"][ckey] = {}
        nsteps = int(round(t_end / dt))
        for name, rnd, scale in contact_reps:
            Ta = rnd(Ta0 * scale); Tb = rnd(Tb0 * scale)
            overflow = 0; nan = 0
            for _ in range(nsteps):
                dT = rnd((Ta - Tb))
                Q = rnd(k_contact * dT * dt)  # J
                dTa = rnd(-Q / Ca) / scale
                dTb = rnd(Q / Cb) / scale
                nTa = rnd(Ta + dTa); nTb = rnd(Tb + dTb)
                if not (math.isfinite(nTa) and math.isfinite(nTb)):
                    nan += 1 if any(math.isnan(x) for x in (nTa, nTb)) else 0
                    overflow += 1
                    Ta, Tb = nTa, nTb
                    break
                Ta, Tb = nTa, nTb
            Ta_j = Ta / scale; Tb_j = Tb / scale
            eA = abs(Ta_j - float(Ta_ex)) if math.isfinite(Ta_j) else None
            eB = abs(Tb_j - float(Tb_ex)) if math.isfinite(Tb_j) else None
            out["contact"][ckey][name] = {"Ta": Ta_j, "Tb": Tb_j, "err_A_K": eA, "err_B_K": eB,
                                          "finite": math.isfinite(Ta_j) and math.isfinite(Tb_j), "overflow": overflow, "nan": nan}
    # precision component vs FP64 same-dt reference (separates integrator/model error from numeric precision)
    for dt in [0.5, 0.25, 0.125]:
        ckey = f"dt_{dt}"
        ref64 = out["contact"][ckey]["FP64"]
        for rname, rv in out["contact"][ckey].items():
            rv["precision_err_vs_FP64_A_K"] = abs(rv["Ta"] - ref64["Ta"]) if math.isfinite(rv["Ta"]) else None
            rv["precision_err_vs_FP64_B_K"] = abs(rv["Tb"] - ref64["Tb"]) if math.isfinite(rv["Tb"]) else None
    # residual variant for contact using FP32 storage + FP64 residual on temperature states
    for dt in [0.5, 0.25, 0.125]:
        nsteps = int(round(t_end / dt))
        # maintain stored T in FP32 and residual T in FP64; energy conservation check by implied C*T
        stA = rnd32(Ta0); rA = Ta0 - stA; stB = rnd32(Tb0); rB = Tb0 - stB
        for _ in range(nsteps):
            Ta = stA + rA; Tb = stB + rB
            Q = k_contact * (Ta - Tb) * dt
            nA = Ta - Q / Ca; nB = Tb + Q / Cb
            stA = rnd32(nA); rA = nA - stA
            stB = rnd32(nB); rB = nB - stB
        Ta = stA + rA; Tb = stB + rB
        ref64 = out["contact"][f"dt_{dt}"]["FP64"]
        out["contact"][f"dt_{dt}"]["FP32+FP64RES"] = {"Ta": Ta, "Tb": Tb, "err_A_K": abs(Ta - float(Ta_ex)),
                                                     "err_B_K": abs(Tb - float(Tb_ex)), "finite": True,
                                                     "overflow": 0, "nan": 0, "stored_err_A": abs(stA - float(Ta_ex)),
                                                     "precision_err_vs_FP64_A_K": abs(Ta - ref64["Ta"]),
                                                     "precision_err_vs_FP64_B_K": abs(Tb - ref64["Tb"])}
    out["contact"]["exact_t50"] = {"Ta": float(Ta_ex), "Tb": float(Tb_ex), "k": k_contact, "t_s": t_end}
    out["contact"]["budget_T_abs_K"] = BUDGET_CONTACT_T

    # --- Copper+Water phase contact enthalpy model with precision ---
    # Use Decimal exact oracle: total H = Cu(500)+Water(260.17572); equilibrium T=273 with water sf=0.504675...
    cu = {"cs": 889.0, "rho": 8960.0}
    def h_cu(T):
        # solid only up to 1358
        return 889.0 * T
    def h_water(T):
        if T <= 273.0: return 2217.0 * T
        if T <= 373.0: return 2217.0 * 273.0 + 350016.0 + 4217.0 * (T - 273.0)
        return 2217.0 * 273.0 + 350016.0 + 4217.0 * 100.0 + 2350080.0 + 2067.0 * (T - 373.0)
    def T_water(h):
        hm0 = 2217.0 * 273.0; hm1 = hm0 + 350016.0; hb0 = hm1 + 4217.0 * 100.0; hb1 = hb0 + 2350080.0
        if h < hm0: return h / 2217.0, "Solid", 1.0
        if h < hm1: return 273.0, "Solid", (hm1 - h) / 350016.0
        if h < hb0: return 273.0 + (h - hm1) / 4217.0, "Liquid", 0.0
        if h < hb1: return 373.0, "Liquid", 0.0
        return 373.0 + (h - hb1) / 2067.0, "Gas", 0.0
    H0_total = h_cu(500.0) + h_water(260.17572)
    # precision enthalpy integration for contact dt=1.0 t=1000 k=50 using representations of H per body
    phase_contact = {}
    for name, rnd in [("FP64", float), ("FP32", rnd32), ("FP16", rnd16), ("BF16", rnd_bf16), ("QUANT_0.01", lambda x: round(x, 2))]:
        hcu = rnd(h_cu(500.0)); hw = rnd(h_water(260.17572))
        overflow = 0; nan = 0
        nsteps = 1000; dt = 1.0; kk = 50.0
        for _ in range(nsteps):
            Tcu = hcu / 889.0 if math.isfinite(hcu) else math.nan
            Tw, _, _ = T_water(hw) if math.isfinite(hw) else (math.nan, "?", 0.0)
            if not (math.isfinite(Tcu) and math.isfinite(Tw)):
                overflow += 1; break
            Q = rnd(rnd(kk * (Tcu - Tw) * dt))
            hcu = rnd(hcu - Q)
            hw = rnd(hw + Q)
            if not (math.isfinite(hcu) and math.isfinite(hw)):
                nan += 1; overflow += 1; break
        if math.isfinite(hw):
            Tw, ph, sf = T_water(hw)
            Tcu = hcu / 889.0
            phase_contact[name] = {"T_copper": Tcu, "T_water": Tw, "water_phase": ph, "water_solid_fraction": sf,
                                   "finite": True, "overflow": overflow,
                                   "T_err_K": abs(Tw - 273.0), "sf_err": abs(sf - 0.5046752970149934)}
        else:
            phase_contact[name] = {"finite": False, "overflow": overflow, "nan": nan}
    out["phase_contact"] = phase_contact
    out["phase_contact_oracle"] = {"T_eq": 273.0, "water_solid_fraction": 0.5046752970149934, "total_H_J": H0_total}

    # --- diffusion 1D 3 grids ---
    alpha = 0.6 / (1000.0 * 4217.0)
    t_end = 5.0e4
    diff = {}
    reps_d = [("FP64", float), ("FP32", rnd32), ("FP16", rnd16), ("BF16", rnd_bf16),
              ("QUANT_0.001", lambda x: round(x, 3)), ("QUANT_0.01", lambda x: round(x, 2))]
    f_i64, st64 = fixed_rounder(1e-6, 64, True)
    f_i32, st32 = fixed_rounder(1e-5, 32, True)
    reps_d += [("FIXED_INT64_1e-6", f_i64), ("FIXED_INT32_1e-5", f_i32)]
    for name, rnd in reps_d:
        grids = []
        for N in [10, 20, 40]:
            dx = 1.0 / N
            dt = 0.2 * dx * dx / alpha
            steps = int(math.ceil(t_end / dt))
            u = [rnd(math.sin(math.pi * i * dx)) for i in range(N + 1)]
            u[0] = rnd(0.0); u[N] = rnd(0.0)
            overflow = 0; nan = 0
            for _ in range(steps):
                nxt = [rnd(0.0)] * (N + 1)
                # Format definition: FP32/FP16/BF16 compute the coefficient in their own format;
                # QUANT/FIXED candidates store state quantized with coefficient computed in FP64 (explicit in evidence).
                if name in ("FP32", "FP16", "BF16"):
                    term = rnd(rnd(dt * alpha) / rnd(dx * dx))
                else:
                    term = alpha * dt / (dx * dx)
                for i in range(1, N):
                    nxt[i] = rnd(u[i] + term * (u[i - 1] - 2 * u[i] + u[i + 1]))
                    if not math.isfinite(nxt[i]):
                        overflow += 1
                if any(not math.isfinite(x) for x in nxt):
                    nan += 1; u = nxt; break
                u = nxt
            amp = math.exp(-alpha * math.pi * math.pi * steps * dt)
            # use Decimal-exact exponential for reference? float amp error ~1e-16 negligible vs 1e-3 budget
            err2 = math.sqrt(sum((u[i] - amp * math.sin(math.pi * i * dx)) ** 2 for i in range(1, N)) * dx) if all(math.isfinite(x) for x in u) else None
            norm = math.sqrt(sum((amp * math.sin(math.pi * i * dx)) ** 2 for i in range(1, N)) * dx)
            grids.append({"N": N, "dx": dx, "dt": dt, "steps": steps, "L2_error": err2,
                          "L2_rel": (err2 / norm) if err2 is not None else None, "overflow": overflow, "nan": nan,
                          "finite": err2 is not None})
        diff[name] = grids
    out["diffusion"] = {"alpha_m2_s": alpha, "t_end_s": t_end, "reps": diff, "budget_rel": 1e-3}
    out["elapsed_s"] = time.perf_counter() - t0
    return out


# ============================ E5 separation / merge / weak mass / coordinates ============================
def run_e5():
    t0 = time.perf_counter()
    out = {"gate": "E5", "weak_mass": {}, "coordinates": {}, "merge": {}, "spf_separation": {}}
    # --- weak mass ledger 800000 kg + 512 grains * 0.008 kg ---
    base = 800000.0; grain = 0.008; count = 512
    exact = Decimal(str(base)) + Decimal(str(grain)) * count
    reps = [("FP64", float), ("FP32", rnd32), ("FP32+FP64RES", rnd32), ("BF16", rnd_bf16),
            ("QUANT_0.1", lambda x: round(x, 1)), ("QUANT_0.01", lambda x: round(x, 2))]
    f_i64_mg, st1 = fixed_rounder(1e-3, 64, True)  # scale in kg? use scale=1e-3 kg? 0.008 kg needs 1e-3 -> 8 LSB yes
    f_i32_mg, st2 = fixed_rounder(1e-3, 32, True)
    f_i64_g, st3 = fixed_rounder(1.0, 64, True)
    reps += [("FIXED_INT64_SCALE_1e-3kg", f_i64_mg), ("FIXED_INT32_SCALE_1e-3kg", f_i32_mg), ("FIXED_INT64_SCALE_1kg", f_i64_g)]
    for name, rnd in reps:
        has_res = "RES" in name
        stored = rnd(base)
        res = base - stored if has_res else 0.0
        overflow = 0
        for i in range(count):
            if has_res:
                s = stored + res + grain
                ns = rnd(s)
                if not math.isfinite(ns):
                    overflow += 1; stored = ns; break
                res = s - ns; stored = ns
            else:
                stored = rnd(stored + grain)
                if not math.isfinite(stored):
                    overflow += 1; break
        val = stored + (res if has_res else 0.0)
        out["weak_mass"][name] = {"final": val, "final_stored": stored, "exact": float(exact),
                                  "err_kg": abs(val - float(exact)) if math.isfinite(val) else None,
                                  "stored_grain_gain_kg": (stored - rnd(base)) if math.isfinite(stored) else None,
                                  "overflow": overflow, "finite": math.isfinite(val)}
    out["weak_mass_budget_kg"] = BUDGET_MASS

    # --- coordinates: world vs local frame, FP32/FP64/fixed, separations ---
    coord_cases = []
    for world_x in [0.0, 512.0, 2000.0, 100000.0]:  # meters (1km disk ~512m, 2km map ~2000m, 100km extreme)
        x1 = world_x
        x2 = world_x + 1.0e-3  # 1 mm separation = 0.1 cm
        exact_sep = Decimal("0.001")
        fp64_sep = float((Decimal(str(x2)) - Decimal(str(x1))))
        w32_1 = rnd32(x1); w32_2 = rnd32(x2)
        fp32_world_sep = rnd32(w32_2 - w32_1)
        org = float(x1)
        loc1 = rnd32(0.0); loc2 = rnd32(x2 - org)
        local_sep = loc1 + loc2
        # fixed int32/64 at 0.001 cm scale? work in cm: world_cm = world_x*100; scale=0.001 cm -> threshold
        world_cm = world_x * 100.0; sep_cm = 0.1  # 0.1 cm
        f_i32_cm, s32 = fixed_rounder(0.001, 32, True) if False else (None, None)
        # explicit int checks
        def fixed_try(scale, bits, value):
            lo, hi = -(1 << (bits - 1)), (1 << (bits - 1)) - 1
            q = int(round(value / scale))
            if q < lo or q > hi:
                return None, True
            return q * scale, False
        i32_val, i32_ov = fixed_try(0.001, 32, world_cm + sep_cm)
        i64_val, i64_ov = fixed_try(0.001, 64, world_cm + sep_cm)
        coord_cases.append({"world_m": world_x, "sep_m": 1.0e-3,
                            "fp64_sep_err_m": abs(fp64_sep - float(exact_sep)),
                            "fp32_world_sep_m": fp32_world_sep,
                            "fp32_world_sep_err_cm": abs(fp32_world_sep - float(exact_sep)) * 100.0,
                            "local_frame_sep_m": local_sep,
                            "local_frame_err_cm": abs(local_sep - float(exact_sep)) * 100.0,
                            "int32_at_0.001cm_overflow": i32_ov, "int64_at_0.001cm_overflow": i64_ov})
    out["coordinates"] = {"cases": coord_cases, "budget_local_cm": BUDGET_LOCAL_CM}

    # --- merge inelastic precision ---
    masses = [1.3, 2.7]; pos = [(-0.37, 0.0, 0.0), (1.13, 0.0, 0.0)]
    vel = [(3.1, 0.0, 0.0), (-1.7, 0.0, 0.0)]
    ex = op.d_merge_energy(masses, pos, vel)
    merge_res = {}
    for name, rnd in [("FP64", float), ("FP32", rnd32), ("FP16", rnd16), ("BF16", rnd_bf16)]:
        m1, m2 = rnd(1.3), rnd(2.7)
        m = rnd(m1 + m2)
        com = rnd(rnd(m1 * rnd(-0.37) + m2 * rnd(1.13)) / m)
        p = rnd(rnd(m1 * rnd(3.1) + m2 * rnd(-1.7)))
        v = rnd(p / m)
        kb = rnd(rnd(0.5 * m1 * rnd(rnd(3.1) * rnd(3.1))) + rnd(0.5 * m2 * rnd(rnd(-1.7) * rnd(-1.7))))
        ka = rnd(0.5 * m * rnd(v * v))
        kd = rnd(kb - ka)
        merge_res[name] = {"mass": m, "com_x": com, "p_x": p, "v_x": v, "K_before": kb, "K_after": ka, "K_loss": kd,
                           "err_mass": abs(m - float(ex["mass"])), "err_com": abs(com - float(ex["com"])),
                           "err_p": abs(p - float(ex["p"])), "err_K_loss": abs(kd - float(ex["K_loss"]))}
    out["merge"]["decimal_oracle"] = {k: float(v) for k, v in ex.items()}
    out["merge"]["representations"] = merge_res
    out["merge"]["budget"] = {"momentum_abs": 1e-9, "kinetic_abs_J": 1e-6, "com_abs_m": 1e-6}

    # --- SPF separation reuse (read-only external core) ---
    spf_root = pathlib.Path("C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework/Core/python")
    if spf_root.exists():
        sys.path.insert(0, str(spf_root))
        try:
            from spf import matter_separation as ms
            cube = ms.make_box(0.0, 1.0, 0.0, 1.0, 0.0, 1.0)
            snap = ms._make_snapshot("cube", "s-cube", cube, ms._homog_state("Water", "Liquid", 1000.0, 293.0, 100.0),
                                     vel=(0.2, -0.1, 0.05), omega=(0.1, 0.2, -0.15))
            prop = ms.compute_cut(snap, {"operation_id": "central", "plane": {"point_m": [0.5, 0.0, 0.0], "normal": [1.0, 0.0, 0.0]}})
            off_prop = ms.compute_cut(snap, {"operation_id": "off", "plane": {"point_m": [float(rnd32(1.0 / 3.0)), 0.0, 0.0], "normal": [1.0, 0.0, 0.0]}})
            # quantized geometry candidate: vertices rounded to 0.001 m grid at plane x=1/3
            def quant_cube(dx_grid):
                verts = [[round(x / dx_grid) * dx_grid for x in v] for v in cube["vertices_m"]]
                # ensure exact cube still convex closed; use make_box with snapped coords
                return ms.make_box(round(0.0 / dx_grid) * dx_grid, round(1.0 / dx_grid) * dx_grid,
                                   round(0.0 / dx_grid) * dx_grid, round(1.0 / dx_grid) * dx_grid,
                                   round(0.0 / dx_grid) * dx_grid, round(1.0 / dx_grid) * dx_grid)
            q_res = {}
            for grid, label in [(1e-3, "0.001m"), (1e-6, "1e-6m")]:
                cq = quant_cube(grid)
                sq = ms._make_snapshot("cube-q", "s-q", cq, ms._homog_state("Water", "Liquid", 1000.0, 293.0, 100.0),
                                       vel=(0.2, -0.1, 0.05), omega=(0.1, 0.2, -0.15))
                pq = ms.compute_cut(sq, {"operation_id": "off-q", "plane": {"point_m": [round((1.0 / 3.0) / grid) * grid, 0.0, 0.0], "normal": [1.0, 0.0, 0.0]}})
                q_res[label] = {"status": pq.get("status"), "volumes": sorted(p.get("volume_m3") for p in pq.get("parts", [])),
                                "expected_exact": [1.0 / 3.0, 2.0 / 3.0]}
            out["spf_separation"] = {
                "spf_module": str(spf_root / "spf" / "matter_separation.py").replace("\\", "/"),
                "central": {"status": prop.get("status"), "volumes": sorted(round(p["volume_m3"], 12) for p in prop.get("parts", [])),
                            "masses": sorted(round(p["mass_kg"], 9) for p in prop.get("parts", []))},
                "off_third_fp32_plane": {"status": off_prop.get("status"), "volumes": sorted(p.get("volume_m3") for p in off_prop.get("parts", []))},
                "quantized_geometry": q_res,
                "note": "SPF separation core arithmetic is FP64 double; here only inputs are quantized to show sensitivity; core itself not modified.",
            }
        except Exception as ex2:
            out["spf_separation"] = {"error": f"{type(ex2).__name__}: {ex2}"}
    else:
        out["spf_separation"] = {"status": "BLOCKED_NO_SPF"}
    out["elapsed_s"] = time.perf_counter() - t0
    return out


# ============================ E9 extreme domain ============================
def run_e9():
    t0 = time.perf_counter()
    out = {"gate": "E9", "checks": [], "format_table": pl.format_table()}
    def check(label, rep, value, expect_finite, note=""):
        out["checks"].append({"label": label, "rep": rep, "value_repr": value if isinstance(value, (str, int, float)) and (not isinstance(value, float) or math.isfinite(value)) else str(value),
                              "finite": isinstance(value, float) and math.isfinite(value), "expected_finite": expect_finite, "note": note})
    # storage/overflow tests
    for label, val, fmt, expect in [
        ("FP16_water_h293_J_per_kg", 1039597.0, "FP16", False),
        ("FP16_temp_375K", 375.0, "FP16", True),
        ("FP16_position_100000m", 100000.0, "FP16", False),
        ("FP32_position_100000m", 100000.0, "FP32", True),
        ("BF16_h293", 1039597.0, "BF16", True),
    ]:
        r = {"FP16": rnd16, "FP32": rnd32, "BF16": rnd_bf16}[fmt]
        v = r(val)
        check(label, fmt, v, expect)
    # fixed overflow / saturation explicit
    for label, val, scale, bits, sat, expect_finite in [
        ("INT16_T293_scale_1000", 293.0, 1e-3, 16, False, False),
        ("INT32_T293_scale_1000", 293.0, 1e-3, 32, False, True),
        ("INT32_coord_1e7cm_scale_1000", 1e7, 1e-3, 32, False, False),
        ("INT64_coord_1e7cm_scale_1000", 1e7, 1e-3, 64, False, True),
    ]:
        r, st = fixed_rounder(scale, bits, True, saturate=sat)
        v = r(val)
        check(label, f"INT{bits}_scale_{scale:g}", v, expect_finite, note=f"overflow_counter={st['overflow']} saturate={sat}")
    # saturation mode explicit count
    r_sat, st_sat = fixed_rounder(1e-3, 16, True, saturate=True)
    v_sat = r_sat(293.0)
    out["checks"].append({"label": "INT16_T293_scale_1000_EXPLICIT_SATURATION", "rep": "INT16_sat", "value": v_sat,
                          "overflow": st_sat["overflow"], "explicit_clamp": True, "note": "saturation counted and reported; never hidden"})
    # NaN and sign
    out["checks"].append({"label": "NaN_propagate_FP32", "rep": "FP32", "value_is_nan": math.isnan(rnd32(float("nan")))})
    out["checks"].append({"label": "negative_temperature_format_accepts_but_domain_refuses", "rep": "FP32", "value": rnd32(-5.0),
                          "domain_valid": False})
    # unit conversion cm->m precision
    vals = [12345.6789, 51200.0, 123.456]
    conv = []
    for v in vals:
        exact = Decimal(str(v)) / Decimal(100)
        f32m = rnd32(rnd32(v) * 0.01)
        conv.append({"cm": v, "exact_m": float(exact), "fp32_m": f32m, "abs_err_m": abs(f32m - float(exact))})
    out["unit_conversion"] = conv
    out["elapsed_s"] = time.perf_counter() - t0
    return out


if __name__ == "__main__":
    EVID = PKG / "evidence"; EVID.mkdir(parents=True, exist_ok=True)
    for name, fn in [("e1-weak-heat", run_e1), ("e2-phase", run_e2), ("e3-rune", run_e3), ("e4-contact-diffusion", run_e4),
                     ("e5-separation", run_e5), ("e9-domain", run_e9)]:
        t = time.perf_counter()
        res = fn()
        res["elapsed_s"] = time.perf_counter() - t
        (EVID / f"{name}.json").write_text(json.dumps(res, indent=2, sort_keys=True), encoding="utf-8")
        print(name, "elapsed_s=%.3f" % res["elapsed_s"])
