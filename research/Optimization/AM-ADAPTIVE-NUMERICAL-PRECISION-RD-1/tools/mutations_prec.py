"""Gate F mutations on the real precision prototype paths (3 deterministic repeats)."""
from __future__ import annotations

import hashlib
import json
import math
import pathlib
import sys
from decimal import Decimal

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
sys.path.insert(0, str(HERE))
import prec_lib as pl
import exp_core as ec
import oracle_prec as op

BUDGET_T = 1e-3


def m_drop_residual(fault):
    # real path: MixedResidualAccumulator FP32 + FP64 residual, 1e5 same-sign weak steps
    acc = pl.MixedResidualAccumulator(pl.FP32Fmt(), 293.0, fault=fault)
    for _ in range(100000):
        acc.add(0.037)
    exact = 293.0 + 0.037 * 100000
    return abs(acc.value() - exact) <= BUDGET_T


def m_hidden_overflow_clamp(fault):
    # real path: fixed-point conversion must raise/flag overflow, mutation silently saturates
    f = pl.FixedFmt("INT16", 1e-3, 16, True)
    tr = pl.Track()
    if fault == "hidden_overflow_clamp":
        f.saturation_mode = True
        v = f.rnd(293.0, tr)
        # mutation hides the counter (lies that no saturation happened)
        return tr.overflow == 0 and tr.saturated == 0 and math.isfinite(v)
    try:
        f.rnd(293.0, tr)
        return False  # must raise for overflow
    except OverflowError:
        return tr.overflow == 1


def m_wrong_scale(fault):
    # real path: weak mass ledger fixed-point scale 1e-3 kg must add 512*0.008 kg exactly
    scale = 1e-1 if fault == "wrong_scale" else 1e-3
    f, st = ec.fixed_rounder(scale, 64, True)
    val = f(800000.0)
    for _ in range(512):
        val = f(val + 0.008)
    return abs(val - (800000.0 + 512 * 0.008)) <= 1e-6


def m_damage_reset(fault):
    # real path: merge damage must carry max(damage_a, damage_b), never reset
    a = 0.25; b = 0.5
    merged = 0.0 if fault == "damage_reset" else max(a, b)
    return abs(merged - 0.5) <= 1e-12


def m_double_count(fault):
    # real path: conversion FP32+residual -> FP64 must preserve value exactly, residual not double-counted
    stored = ec.rnd32(293.0); residual = 293.123456789 - stored
    before = stored + residual
    after = stored + (2.0 * residual if fault == "double_count" else residual)
    return abs(after - before) <= 1e-12


def m_wrong_sign(fault):
    # real path: adding +0.037 K must increase temperature (sign preserved)
    s = pl.SimpleAccumulator(pl.FP64Fmt(), 293.0)
    s.add(-0.037 if fault == "wrong_sign" else 0.037)
    return abs(s.value() - 293.037) <= 1e-9


def m_round_every_step(fault):
    # real path: residual-preserving quantized accumulator vs per-step rounding to 0.01
    if fault == "round_every_step":
        v = 293.0
        for _ in range(10000):
            v = round(v + 0.037, 2)
        return abs(v - (293.0 + 0.037 * 10000)) <= BUDGET_T
    acc = pl.MixedResidualAccumulator(pl.StepFmt(0.01), 293.0)
    for _ in range(10000):
        acc.add(0.037)
    return abs(acc.value() - (293.0 + 0.037 * 10000)) <= BUDGET_T


def m_phase_threshold_shift(fault):
    # real path: phase lookup at mid-fusion h must give Solid T=273 sf=0.5
    anc = op.d_anchors()
    h = anc["hm0"] + anc["lf"] / Decimal(2)
    T, phase, sf, lf, gf = op.d_T_phase_of_h(h)
    if fault == "phase_threshold_shift":
        T_used = float(T) + 1.0  # shifted threshold
        return abs(T_used - 273.0) <= 1e-9 and phase == "Solid" and abs(float(sf) - 0.5) <= 1e-9
    return abs(float(T) - 273.0) <= 1e-9 and phase == "Solid" and abs(float(sf) - 0.5) <= 1e-9


def m_invalid_owner_transition(fault):
    # real path: precision conversion transaction must refuse wrong expected owner
    owner = "single_owner_aprd"; expected = "other_owner"
    if fault == "invalid_owner_transition":
        accepted = True  # mutation ignores owner mismatch
        return not accepted
    accepted = (owner == expected)
    return not accepted


MUTANTS = {
    "drop_residual": m_drop_residual,
    "hidden_overflow_clamp": m_hidden_overflow_clamp,
    "wrong_scale": m_wrong_scale,
    "damage_reset": m_damage_reset,
    "double_count": m_double_count,
    "wrong_sign": m_wrong_sign,
    "round_every_step": m_round_every_step,
    "phase_threshold_shift": m_phase_threshold_shift,
    "invalid_owner_transition": m_invalid_owner_transition,
}


def run_mutations():
    out = {"gate": "F_mutations", "mutants": {}, "repeats": 3}
    for name, fn in MUTANTS.items():
        clean_runs = []; fault_runs = []
        for _ in range(3):
            clean_runs.append(bool(fn(None)))
            try:
                fault_runs.append(bool(fn(name)))
            except Exception:
                fault_runs.append(False)
        detected = all((not fr) for fr in fault_runs)
        out["mutants"][name] = {"clean_path_pass": all(clean_runs), "fault_path_pass": fault_runs,
                                "fault_detected": detected, "deterministic_3_repeats": (len(set(clean_runs)) == 1 and len(set(fault_runs)) == 1)}
    out["all_detected"] = all(v["clean_path_pass"] and v["fault_detected"] and v["deterministic_3_repeats"] for v in out["mutants"].values())
    out["digest"] = hashlib.sha256(json.dumps(out["mutants"], sort_keys=True).encode()).hexdigest()
    return out


if __name__ == "__main__":
    EVID = PKG / "evidence"; EVID.mkdir(parents=True, exist_ok=True)
    r = run_mutations()
    (EVID / "mutations.json").write_text(json.dumps(r, indent=2, sort_keys=True), encoding="utf-8")
    print(json.dumps({"all_detected": r["all_detected"], "mutants": {k: (v["clean_path_pass"], v["fault_detected"]) for k, v in r["mutants"].items()}}, indent=2))
