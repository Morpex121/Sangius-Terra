#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""TERRALAB-FIELD-MATTER-COUPLING-RD-2 offline analyses over the RD-1 parity model.

Layers (see SPEC.md):
  * rune_model.py — verbatim copy of RD-1 parity model (field + package). NOT UE.
  * collisions / env — research analyses over the parity model (deterministic).
  * feedback — HYPOTHETICAL reference model (inspired by source constants, NOT UE).
  * mutations — meta-tests: inject faults, verify the parity self-tests DETECT them.

Reproduce: python rd2_analysis.py --all   (or --collisions/--env/--feedback/--mutations)
Seed: none (deterministic). Perthro pinned 1.0. Results -> results/.
"""
import argparse
import contextlib
import io
import json
import os
import sys

import rune_model as rm

HERE = os.path.dirname(os.path.abspath(__file__))
RESULTS = os.path.join(HERE, "results")
TOL = 1e-6


def pkg_signature(pkg):
    if not pkg.get("bValid"):
        return ("INVALID",)
    keys = ["ThermalShock", "HealAmount", "TemperatureDelta", "ChargeDelta",
            "ResistanceGain", "DeathDamage", "SpaceBlinkDistanceCm",
            "ChaosIntensity", "TimeRateDelta", "MemoryDelta"]
    sig = tuple(round(pkg[k], 6) for k in keys)
    sig += tuple(round(x, 6) for x in pkg["VelocityDelta"])
    sig += tuple(round(x, 6) for x in pkg["GravityDelta"])
    sig += (pkg["bFractured"],)
    return sig


def field_signature(S):
    sig = tuple(round(S[c], 6) for c in rm.SCALAR_CHANNELS)
    sig += tuple(round(x, 6) for c in rm.VECTOR_CHANNELS for x in S[c])
    return sig


# --- Analysis 1: projection collisions ----------------------------------------
def collisions():
    # Candidate chains chosen to expose field->package information loss.
    candidates = [
        [("Fehu", 1.0)],
        [("Fehu", 1.0), ("Wunjo", 1.0)],
        [("Wunjo", 1.0), ("Fehu", 1.0)],
        [("Wyrd", 1.0)],
        [("Wyrd", 1.0), ("Wyrd", 1.0)],
        [("Sowilo", 1.0)],
        [("Sowilo", 1.0), ("Wunjo", 1.0)],
        [("Fehu", 1.0), ("Isa", 1.0)],
        [("Isa", 1.0), ("Fehu", 1.0)],
        [("Synthesis", 1.0)],
        [("Synthesis", 1.0), ("Cosmos", 1.0)],
        [("Cosmos", 1.0), ("Synthesis", 1.0)],
        [("Mannaz", 1.0)],
        [("Mannaz", 1.0), ("Sowilo", 1.0)],
        [("Jera", 1.0)],
        [("Jera", 1.0), ("Kairos", 1.0)],
        [("Kairos", 1.0), ("Jera", 1.0)],
    ]
    groups = {}
    detail = []
    for ch in candidates:
        S, _ = rm.apply_chain(ch)
        pkg = rm.build_package(ch)
        ps = pkg_signature(pkg)
        fs = field_signature(S)
        groups.setdefault(ps, []).append({"chain": [[r, m] for r, m in ch],
                                          "field_sig": fs, "field": S})
        detail.append({"chain": [[r, m] for r, m in ch],
                       "channels": rm.package_channels(pkg),
                       "pkg_sig": list(ps)})
    collisions_out = []
    true_equiv = []
    for ps, members in groups.items():
        if len(members) < 2:
            continue
        fields = {m["field_sig"] for m in members}
        chains = [m["chain"] for m in members]
        if len(fields) > 1:
            # same package, different field -> information loss
            lost = []
            base = members[0]["field"]
            for m in members[1:]:
                for c in rm.SCALAR_CHANNELS:
                    if abs(base[c] - m["field"][c]) > TOL and c not in lost:
                        lost.append(c)
                for c in rm.VECTOR_CHANNELS:
                    if any(abs(base[c][i] - m["field"][c][i]) > TOL for i in range(3)) and c not in lost:
                        lost.append(c)
            collisions_out.append({"chains": chains, "package_channels": rm.package_channels(rm.build_package(
                [(r, m) for r, m in members[0]["chain"]])), "lost_field_channels": lost,
                "classification": "intentional_projection"})
        else:
            true_equiv.append({"chains": chains, "note": "identical package AND field — true equivalence, no loss"})
    # Named counterexamples expected by SPEC
    named = {
        "C1_Fehu_vs_FehuWunjo": _compare([("Fehu", 1.0)], [("Fehu", 1.0), ("Wunjo", 1.0)]),
        "C2_Wyrd_vs_WyrdWyrd": _compare([("Wyrd", 1.0)], [("Wyrd", 1.0), ("Wyrd", 1.0)]),
        "C3_Sowilo_vs_SowiloWunjo": _compare([("Sowilo", 1.0)], [("Sowilo", 1.0), ("Wunjo", 1.0)]),
        "C4_FehuIsa_vs_IsaFehu": _compare([("Fehu", 1.0), ("Isa", 1.0)], [("Isa", 1.0), ("Fehu", 1.0)]),
    }
    return {"collision_groups_with_field_loss": collisions_out,
            "true_equivalences": true_equiv, "named_counterexamples": named,
            "candidates_evaluated": len(candidates)}


def _compare(chA, chB):
    SA, _ = rm.apply_chain(chA)
    SB, _ = rm.apply_chain(chB)
    pA, pB = rm.build_package(chA), rm.build_package(chB)
    same_pkg = pkg_signature(pA) == pkg_signature(pB)
    same_field = field_signature(SA) == field_signature(SB)
    lost = [c for c in rm.SCALAR_CHANNELS if abs(SA[c] - SB[c]) > TOL]
    lost += [c for c in rm.VECTOR_CHANNELS if any(abs(SA[c][i] - SB[c][i]) > TOL for i in range(3))]
    return {"same_package": same_pkg, "same_field": same_field,
            "field_channels_differing": lost,
            "interpretation": ("information_loss" if same_pkg and not same_field
                               else "true_equivalence" if same_pkg and same_field
                               else "distinct_packages")}


# --- Analysis 2: environment sensitivity --------------------------------------
def env_sensitivity():
    chain = [("Fehu", 1.0), ("Isa", 1.0), ("Fehu", 1.0)]
    rows = []
    for mat in ["Stone", "Metal", "Wood", "Water", "Crystal", "Air"]:
        for hum in [0.0, 1.0]:
            for mb in [0.0, 1.0]:
                env = rm.default_env(mat, humidity=hum, magic_background=mb)
                pkg = rm.build_package(chain, env=env)
                rows.append({"material": mat, "humidity": hum, "magic_background": mb,
                             "thermal_shock": round(pkg["ThermalShock"], 4),
                             "temperature_delta_K": round(pkg["TemperatureDelta"], 4),
                             "fractures": pkg["bFractured"],
                             "heat_capacity": round(rm.env_heat_capacity(mat), 5)})
    # single-variable sweeps for clarity
    base = rm.build_package(chain, env=rm.default_env("Stone"))
    summary = {
        "chain": [[r, m] for r, m in chain],
        "stone_baseline": {"shock": round(base["ThermalShock"], 4),
                           "dT": round(base["TemperatureDelta"], 4), "fractures": base["bFractured"]},
        "brittleness_effect": {m: round(rm.build_package(chain, env=rm.default_env(m))["ThermalShock"], 4)
                               for m in ["Stone", "Metal", "Wood", "Water"]},
        "humidity_halves_dT": round(rm.build_package(chain, env=rm.default_env("Stone", humidity=1.0))["TemperatureDelta"], 4),
        "magic_background_doubles_dT": round(rm.build_package(chain, env=rm.default_env("Stone", magic_background=1.0))["TemperatureDelta"], 4),
        "conclusion": "same cast, different environment -> different package; environment is part of the equation",
    }
    return {"summary": summary, "grid": rows}


# --- Analysis 3: HYPOTHETICAL reference feedback model -------------------------
def feedback_reference():
    """NOT UE. Discrete reference loops inspired by source constants:
    thermal relaxation tau=10 s (StepPassive), T clamp [0,3000],
    Balance relaxes LifeForce toward 0.5 (NOT temperature)."""
    dt = 1.0 / 60.0
    tau = 10.0
    ambient = 293.15
    # (a) on/off thermal regulator with hysteresis
    def thermal_loop(hysteresis, setpoint=320.0, heat_rate=8.0, steps=3600):
        T = ambient
        on = False
        switches = 0
        Tmin, Tmax = T, T
        for _ in range(steps):
            # actuator
            if on:
                T += heat_rate * dt
            # relaxation toward ambient (source StepPassive form)
            T += (ambient - T) * (1.0 - pow(2.718281828, -dt / tau))
            T = min(3000.0, max(0.0, T))
            # sensor + regulator with hysteresis
            if on and T > setpoint + hysteresis:
                on = False; switches += 1
            elif not on and T < setpoint - hysteresis:
                on = True; switches += 1
            Tmin, Tmax = min(Tmin, T), max(Tmax, T)
        return {"hysteresis": hysteresis, "switches": switches,
                "T_min": round(Tmin, 3), "T_max": round(Tmax, 3),
                "T_final": round(T, 3),
                "oscillation_amplitude": round(Tmax - Tmin, 3)}
    loops = [thermal_loop(h) for h in [0.0, 0.5, 2.0, 5.0]]
    # (b) Balance regulates LifeForce, NOT temperature
    LF = 0.9
    T = 400.0
    lf_trace = []
    for i in range(600):
        LF += (0.5 - LF) * 0.5 * 1.0 * dt * 60.0  # Balance M=1 per cast-equivalent step
        LF = min(1.0, max(0.0, LF))
        T += (ambient - T) * (1.0 - pow(2.718281828, -dt / tau))  # T relaxes independently
        if i % 100 == 0:
            lf_trace.append({"step": i, "LifeForce": round(LF, 4), "T": round(T, 3)})
    return {
        "status": "HYPOTHETICAL_REFERENCE_MODEL_NOT_UE",
        "dt": dt, "tau_relaxation_s": tau, "ambient_K": ambient,
        "thermal_on_off_loops": loops,
        "thermal_conclusion": "hysteresis>0 yields bounded oscillation; hysteresis=0 chatters (more switches)",
        "balance_loop": {"lf_trace": lf_trace,
                         "conclusion": "Balance converges LifeForce->0.5 but does NOT stabilize temperature; "
                                       "Balance is NOT a thermostat (regulates a normalized channel only)"},
        "sensor_delay_ticks": 1, "frequency_hz": 60, "saturation": "T clamp [0,3000]",
    }


# --- Analysis 4: mutation meta-tests ------------------------------------------
def _run_selftest_quiet():
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        failures = rm.selftest()
    return [f[0] for f in failures]


def mutations():
    results = []
    orig_solo = rm.apply_solo
    orig_pair = rm.apply_pair
    orig_bp = rm.build_package

    def record(name, desc, expected_checks):
        failed = _run_selftest_quiet()
        detected = len(failed) > 0
        hit = [c for c in expected_checks if c in failed]
        results.append({"mutation": name, "description": desc,
                        "detected": detected, "failed_checks": failed,
                        "expected_checks_hit": hit,
                        "oracle_gap": (not detected)})

    # baseline must be clean
    base_failed = _run_selftest_quiet()
    results.append({"mutation": "BASELINE", "description": "no mutation",
                    "detected": False, "failed_checks": base_failed,
                    "expected_checks_hit": [], "oracle_gap": False,
                    "note": "baseline must have 0 failures"})

    # M1: flip Gebo gravity sign (net += instead of -=)
    def solo_gebo_flip(S, rid, m, pf=1.0):
        orig_solo(S, rid, m, pf)
        if rid == "Gebo":
            gx, gy, gz = S["Gravity"]
            S["Gravity"] = (gx, gy, gz + 2 * rm.SOLO["Gebo"].get("GravityZ", 0.0) * m)
    rm.apply_solo = solo_gebo_flip
    record("M1_gebo_sign_flip", "Gebo gravity += instead of -=", ["gebo_gravity_down5", "gebo_package_down"])
    rm.apply_solo = orig_solo

    # M2: remove Fehu-Isa shock request
    def pair_no_shock(S, a, b):
        if (a, b) in rm.SHOCK_PAIRS:
            return
        orig_pair(S, a, b)
    rm.apply_pair = pair_no_shock
    record("M2_no_shock_request", "Fehu-Isa adjacency does not request shock",
           ["fehu_isa_shock80", "fehu_isa_fractures_stone", "isa_fehu_shock80"])
    rm.apply_pair = orig_pair

    # M3: disable velocity cap (recompute without 30 m/s cap)
    def bp_no_vel_cap(chain, env=None, cast_dir=(1.0, 0.0, 0.0), resistance=0.0, perthro_factor=1.0):
        pkg = orig_bp(chain, env, cast_dir, resistance, perthro_factor)
        if pkg.get("bValid"):
            S = pkg["_field"]; I = rm.default_field()
            factor = 1.0 - min(0.8, max(0.0, resistance))
            fwd, right, up = rm._cast_basis(cast_dir)
            v = tuple(S["Velocity"][i] - I["Velocity"][i] for i in range(3))
            wv = tuple((fwd[i] * v[0] + right[i] * v[1] + up[i] * v[2]) * factor for i in range(3))
            pkg["VelocityDelta"] = wv  # no cap
        return pkg
    rm.build_package = bp_no_vel_cap
    record("M3_no_velocity_cap", "velocity cap 30 m/s removed", ["velocity_cap30"])
    rm.build_package = orig_bp

    # M4: disable positive-part on ChaosIntensity
    def bp_no_positive_part(chain, env=None, cast_dir=(1.0, 0.0, 0.0), resistance=0.0, perthro_factor=1.0):
        pkg = orig_bp(chain, env, cast_dir, resistance, perthro_factor)
        if pkg.get("bValid"):
            S = pkg["_field"]; I = rm.default_field()
            factor = 1.0 - min(0.8, max(0.0, resistance))
            pkg["ChaosIntensity"] = (S["Entropy"] - I["Entropy"]) * factor  # no max(0,...)
        return pkg
    rm.build_package = bp_no_positive_part
    record("M4_no_positive_part", "ChaosIntensity uses signed entropy delta", ["negative_entropy_no_chaos"])
    rm.build_package = orig_bp

    # M5: disable humidity divide on temperature
    def bp_no_humidity(chain, env=None, cast_dir=(1.0, 0.0, 0.0), resistance=0.0, perthro_factor=1.0):
        pkg = orig_bp(chain, env, cast_dir, resistance, perthro_factor)
        if pkg.get("bValid"):
            env = env or rm.default_env()
            S = pkg["_field"]; I = rm.default_field()
            factor = 1.0 - min(0.8, max(0.0, resistance))
            mb = min(1.0, max(0.0, env["MagicBackground"]))
            mw = 1.0 / max(1.0 - 0.5 * mb, 0.25)
            hc = env["HeatCapacityOverride"]
            if hc < 0.0:
                hc = rm.env_heat_capacity(env["Material"])
            eff = max(0.1, hc)  # NO humidity factor
            pkg["TemperatureDelta"] = (S["Temperature"] - I["Temperature"]) * factor * mw / eff
        return pkg
    rm.build_package = bp_no_humidity
    record("M5_no_humidity_divide", "humidity no longer divides temperature delta", ["humidity_halves_heat"])
    rm.build_package = orig_bp

    # restore everything (safety)
    rm.apply_solo = orig_solo
    rm.apply_pair = orig_pair
    rm.build_package = orig_bp
    final_failed = _run_selftest_quiet()
    all_detected = all(r["detected"] for r in results if r["mutation"].startswith("M"))
    return {"mutations": results, "all_injected_faults_detected": all_detected,
            "post_restore_failures": final_failed,
            "note": "a mutation NOT detected would be an oracle gap (red result)"}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--collisions", action="store_true")
    ap.add_argument("--env", action="store_true")
    ap.add_argument("--feedback", action="store_true")
    ap.add_argument("--mutations", action="store_true")
    ap.add_argument("--all", action="store_true")
    args = ap.parse_args()
    os.makedirs(RESULTS, exist_ok=True)
    run_all = args.all

    def dump(name, obj):
        with open(os.path.join(RESULTS, name), "w", encoding="utf-8") as f:
            json.dump(obj, f, indent=2, ensure_ascii=False)

    if run_all or args.collisions:
        c = collisions()
        dump("collisions.json", c)
        print("collisions: %d groups with field loss, %d true equivalences"
              % (len(c["collision_groups_with_field_loss"]), len(c["true_equivalences"])))
    if run_all or args.env:
        e = env_sensitivity()
        dump("env_sensitivity.json", e)
        print("env: %d grid rows; brittleness effect %s" % (len(e["grid"]), e["summary"]["brittleness_effect"]))
    if run_all or args.feedback:
        f = feedback_reference()
        dump("feedback_reference.json", f)
        print("feedback: HYPOTHETICAL reference model; thermal loops %d" % len(f["thermal_on_off_loops"]))
    if run_all or args.mutations:
        m = mutations()
        dump("mutation_tests.json", m)
        print("mutations: all detected = %s; post-restore failures = %d"
              % (m["all_injected_faults_detected"], len(m["post_restore_failures"])))
    if not (run_all or args.collisions or args.env or args.feedback or args.mutations):
        ap.print_help()


if __name__ == "__main__":
    main()
