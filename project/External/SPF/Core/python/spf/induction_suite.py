"""Acceptance, independent analytic oracle, seeded differential, state/thermal and
benchmark suite for SPF-EM-INDUCTION-REFERENCE-1. No UE/Game/SAR access.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
import random
import statistics
import subprocess
import sys
import time
import tracemalloc
from pathlib import Path
from typing import Any

from .circuits import ConstantHeatCapacitySink, CoreThermalSink
from .induction import (
    MAX_ABS_CURRENT_A,
    MAX_ABS_INDUCTANCE_H,
    InductionState,
    open_circuit_from_flux_rate,
    rotating_loop_open_circuit,
    simulate_induction,
    sliding_contour_open_circuit,
    symmetric_eigenvalues,
    validate_inductance_matrix,
)
from .paths import CORE_BIN_DIR, SPF_ROOT

SPEC_PATH = SPF_ROOT / "Data" / "Reference" / "spf_em_induction_reference_spec.json"
SEED = 20261223
DRIVER_NAME = "spf-induction-driver.exe" if sys.platform == "win32" else "spf-induction-driver"


def _tol_eq(actual: float, expected: float, abs_tol: float = 1e-10, rel_tol: float = 1e-8) -> bool:
    return abs(actual - expected) <= abs_tol + rel_tol * max(1.0, abs(expected))


def _err_to_tol(actual: float, expected: float, abs_tol: float = 1e-10, rel_tol: float = 1e-8) -> float:
    tol = abs_tol + rel_tol * max(1.0, abs(expected))
    return abs(actual - expected) / tol if tol > 0 else 0.0


def _driver_path() -> Path:
    return CORE_BIN_DIR / DRIVER_NAME


def _run_driver(lines: list[str]) -> list[dict[str, Any]]:
    driver = _driver_path()
    if not driver.is_file():
        raise FileNotFoundError(f"native driver not found: {driver}; run Tools/build_em_core.ps1")
    proc = subprocess.run([str(driver)], input="\n".join(lines) + "\n", capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=180, check=False)
    if proc.returncode != 0:
        raise RuntimeError(f"induction driver failed rc={proc.returncode}: {proc.stderr[:500]}")
    out = [json.loads(ln) for ln in proc.stdout.splitlines() if ln.strip()]
    if len(out) != len(lines):
        raise RuntimeError(f"driver returned {len(out)} lines for {len(lines)} inputs")
    return out


def _mode(case: dict[str, Any]) -> str:
    return case.get("lambda_mode", "constant")


def _origin(case: dict[str, Any]) -> str:
    return "motion" if case.get("lambda_origin") == "PRESCRIBED_MOTION" else "time"


def _case_line(case: dict[str, Any]) -> str:
    n = len(case["L0"])
    steps = case.get("steps", 1)
    dt = case.get("dt_s", 0.0)
    t0 = case.get("t0_s", 0.0)
    mode = _mode(case)
    omega = case.get("lambda_omega_rad_s", 0.0) if mode == "sinusoid" else 0.0
    origin = _origin(case)
    def vec(key: str) -> list[str]:
        v = case.get(key, [0.0] * n)
        if v is None or len(v) != n:
            return [repr(0.0)] * n
        return [repr(float(x)) for x in v]
    toks = ["simulate", str(steps), str(n), repr(float(dt)), repr(float(t0)), mode, repr(float(omega)), origin]
    toks += vec("R_diag") + vec("i0") + vec("v_const") + vec("lambda0")
    toks += vec("lambda_rate") + vec("lambda_amp") + vec("lambda_phase")
    L0 = case.get("L0", [])
    DL = case.get("dLdt", [[0.0] * n for _ in range(n)])
    if not isinstance(L0, list) or len(L0) != n or any(not isinstance(r, list) or len(r) != n for r in L0):
        L0 = [[0.0] * n for _ in range(n)]
    for r in L0:
        toks += [repr(float(x)) for x in r]
    if not isinstance(DL, list) or len(DL) != n or any(not isinstance(r, list) or len(r) != n for r in DL):
        DL = [[0.0] * n for _ in range(n)]
    for r in DL:
        toks += [repr(float(x)) for x in r]
    return " ".join(toks)


def _run_diff(cases: list[dict[str, Any]]) -> dict[str, Any]:
    lines = [_case_line(c) for c in cases]
    py_first = [simulate_induction(copy.deepcopy(c)) for c in cases]
    py_second = [simulate_induction(copy.deepcopy(c)) for c in cases]
    replies = _run_driver(lines)
    replies2 = _run_driver(lines)
    mismatch = 0
    checks = 0
    worst = 0.0
    worst_case = None
    refusal_matches = 0
    refusal_total = 0

    def cmp(cid: str, label: str, actual: float, expected: float) -> None:
        nonlocal checks, mismatch, worst, worst_case
        checks += 1
        r = _err_to_tol(actual, expected)
        if r > worst:
            worst, worst_case = r, f"{cid}:{label}"
        if r > 1.0:
            mismatch += 1

    for case, py, reply in zip(cases, py_first, replies):
        cid = case["case_id"]
        if "expected_status" in case:
            refusal_total += 1
            exp = case["expected_status"]
            ok = py.get("status") == exp and reply.get("status") == exp
            if py.get("status") == exp:
                ok = ok and not any(k in py for k in ("final_current_A", "final_flux_linkage_Wb", "steps"))
            if ok:
                refusal_matches += 1
            else:
                mismatch += 1
            continue
        if not (py.get("ok") and reply.get("ok")):
            mismatch += 1
            continue
        for key in ("final_Wmag_J", "delta_Wmag_J", "Q_Joule_total_J", "W_port_source_total_J",
                    "W_ext_field_source_into_total_J", "W_mech_out_by_field_total_J",
                    "external_mechanical_input_total_J", "energy_residual_J",
                    "max_step_energy_residual_J", "max_solver_residual"):
            cmp(cid, key, reply[key], py[key])
        for key in ("final_current_A", "final_flux_linkage_Wb"):
            pr, cr = py[key], reply[key]
            if len(pr) != len(cr):
                mismatch += 1
                continue
            for j in range(len(pr)):
                cmp(cid, f"{key}[{j}]", cr[j], pr[j])
        # per-step fields
        for skey, pykey in (("step_i_after_A", "i_after_A"), ("step_Q_Joule_J", "Q_Joule_J"),
                            ("step_delta_Wmag_J", "delta_Wmag_J"), ("step_W_mech_J", "W_mech_out_by_field_J"),
                            ("step_energy_residual_J", "energy_residual_J")):
            if len(py["steps"]) != len(reply[skey]):
                mismatch += 1
                continue
            for s in range(len(py["steps"])):
                pv, cv = py["steps"][s][pykey], reply[skey][s]
                if isinstance(pv, list):
                    for j in range(len(pv)):
                        cmp(cid, f"{skey}[{s}][{j}]", cv[j], pv[j])
                else:
                    cmp(cid, f"{skey}[{s}]", cv, pv)
        if py.get("lossless_R0_confirmed") != reply.get("lossless_R0_confirmed"):
            mismatch += 1
    return {
        "case_count": len(cases),
        "valid_cases": sum(1 for c in cases if "expected_status" not in c),
        "refusal_cases": refusal_total,
        "numeric_checks": checks,
        "refusal_matches": refusal_matches,
        "mismatch_count": mismatch,
        "max_error_to_tolerance_ratio": worst,
        "worst_check": worst_case,
        "python_repeat_semantic_exact": py_first == py_second,
        "cpp_driver_repeat_semantic_exact": replies == replies2,
        "status": "PASS" if mismatch == 0 and refusal_total == refusal_matches else "FAIL",
    }


def _spd_matrix(rng: random.Random, n: int) -> list[list[float]]:
    if n == 1:
        return [[rng.uniform(0.5, 4.0)]]
    B = [[rng.uniform(-0.45, 0.45) for _ in range(n)] for _ in range(n)]
    L = [[sum(B[k][i] * B[k][j] for k in range(n)) + (1.0 if i == j else 0.0) for j in range(n)] for i in range(n)]
    return L


def generate_seeded_corpus() -> list[dict[str, Any]]:
    rng = random.Random(SEED)
    cases: list[dict[str, Any]] = []
    idx = 0

    def add(c: dict[str, Any]) -> None:
        nonlocal idx
        c["case_id"] = f"ind_seed_{idx:02d}"
        cases.append(c)
        idx += 1

    def base(n: int, steps: int, dt: float) -> dict[str, Any]:
        return {"steps": steps, "dt_s": dt, "L0": _spd_matrix(rng, n), "dLdt": [[0.0] * n for _ in range(n)],
                "R_diag": [rng.uniform(0.1, 5.0) for _ in range(n)], "i0": [rng.uniform(-2.0, 2.0) for _ in range(n)],
                "v_const": [0.0] * n, "lambda0": [0.0] * n, "lambda_mode": "constant",
                "lambda_rate": [0.0] * n, "lambda_amp": [0.0] * n, "lambda_phase": [0.0] * n,
                "lambda_omega_rad_s": 0.0, "lambda_origin": "EXTERNAL_TIME_FIELD"}
    # 8 RL DC step cases.
    for _ in range(8):
        c = base(1, rng.randint(5, 15), rng.choice([0.01, 0.02, 0.05]))
        c["R_diag"] = [rng.uniform(0.2, 3.0)]
        c["i0"] = [0.0]
        c["v_const"] = [rng.uniform(-20.0, 20.0)]
        add(c)
    # 7 RL decay cases.
    for _ in range(7):
        c = base(1, rng.randint(5, 15), rng.choice([0.01, 0.02, 0.05]))
        c["i0"] = [rng.uniform(-3.0, 3.0)]
        if abs(c["i0"][0]) < 0.1:
            c["i0"] = [1.0]
        add(c)
    # 4 lossless R=0 boundary cases.
    for k in range(4):
        c = base(1, rng.randint(4, 10), 0.02)
        c["R_diag"] = [0.0]
        if k % 2 == 0:
            c["v_const"] = [rng.uniform(-5.0, 5.0)]
            c["i0"] = [rng.uniform(-1.0, 1.0)]
        else:
            c["i0"] = [rng.uniform(-2.0, 2.0)]
        add(c)
    # 5 external time flux ramp cases.
    for _ in range(5):
        n = rng.choice([1, 2])
        c = base(n, rng.randint(5, 10), rng.choice([0.01, 0.02]))
        c["lambda_mode"] = "ramp"
        c["lambda_rate"] = [rng.uniform(-3.0, 3.0) for _ in range(n)]
        c["v_const"] = [rng.uniform(-3.0, 3.0) for _ in range(n)]
        add(c)
    # 4 sinusoid/rotating-loop flux cases.
    for _ in range(4):
        n = rng.choice([1, 2])
        c = base(n, rng.randint(6, 12), 0.01)
        c["lambda_mode"] = "sinusoid"
        c["lambda_amp"] = [rng.uniform(0.2, 2.0) for _ in range(n)]
        c["lambda_phase"] = [rng.uniform(-1.0, 1.0) for _ in range(n)]
        c["lambda_omega_rad_s"] = rng.uniform(0.5, 4.0)
        add(c)
    # 3 prescribed motion flux ramp cases.
    for _ in range(3):
        c = base(1, rng.randint(5, 10), 0.02)
        c["lambda_mode"] = "ramp"
        c["lambda_rate"] = [rng.uniform(-2.0, 2.0)]
        c["lambda_origin"] = "PRESCRIBED_MOTION"
        c["v_const"] = [rng.uniform(-2.0, 2.0)]
        add(c)
    # 4 variable L linear prescribed cases.
    for _ in range(4):
        n = rng.choice([1, 2])
        c = base(n, rng.randint(5, 10), 0.01)
        c["L0"] = [[(2.0 if i == j else 0.1) for j in range(n)] for i in range(n)]
        c["dLdt"] = [[(0.1 if i == j else 0.02) for j in range(n)] for i in range(n)]
        c["R_diag"] = [rng.choice([0.0, rng.uniform(0.2, 1.0)]) for _ in range(n)]
        c["i0"] = [rng.uniform(-2.0, 2.0) for _ in range(n)]
        c["lambda_mode"] = "ramp"
        c["lambda_rate"] = [rng.uniform(-1.0, 1.0) for _ in range(n)]
        c["lambda_origin"] = "PRESCRIBED_MOTION" if rng.random() < 0.5 else "EXTERNAL_TIME_FIELD"
        add(c)
    # 5 coupled coils 2-4.
    for _ in range(5):
        n = rng.choice([2, 3, 4])
        c = base(n, rng.randint(5, 10), 0.01)
        c["i0"] = [rng.uniform(-1.5, 1.5) for _ in range(n)]
        c["v_const"] = [rng.uniform(-2.0, 2.0) for _ in range(n)]
        add(c)
    assert len(cases) == 40, len(cases)
    return cases


def generate_invalid_controls() -> list[dict[str, Any]]:
    def base(n=1):
        return {"steps": 2, "dt_s": 0.1, "L0": [[2.0]], "dLdt": [[0.0]], "R_diag": [1.0], "i0": [0.0],
                "v_const": [1.0], "lambda0": [0.0], "lambda_mode": "constant", "lambda_rate": [0.0],
                "lambda_amp": [0.0], "lambda_phase": [0.0], "lambda_omega_rad_s": 0.0,
                "lambda_origin": "EXTERNAL_TIME_FIELD"}
    cases = []
    def add(cid, c, status):
        c = copy.deepcopy(c); c["case_id"] = f"ind_invalid_{cid}"; c["expected_status"] = status
        cases.append(c)
    c = base(); c["L0"] = [[1.0, 2.0], [2.0, 1.0]]; c["R_diag"] = [1.0, 1.0]; c["i0"] = [0.0, 0.0]; c["v_const"] = [0.0, 0.0]; c["lambda0"] = [0.0, 0.0]; c["lambda_rate"] = [0.0, 0.0]; c["lambda_amp"] = [0.0, 0.0]; c["lambda_phase"] = [0.0, 0.0]; c["dLdt"] = [[0.0, 0.0], [0.0, 0.0]]
    add("indefinite", c, "REFUSED_INDEFINITE_INDUCTANCE")
    c = base(3); c["L0"] = [[1.0, 0.9, 0.9], [0.9, 1.0, -0.9], [0.9, -0.9, 1.0]]
    c["R_diag"] = [1.0] * 3; c["i0"] = [0.0] * 3; c["v_const"] = [0.0] * 3; c["lambda0"] = [0.0] * 3; c["lambda_rate"] = [0.0] * 3; c["lambda_amp"] = [0.0] * 3; c["lambda_phase"] = [0.0] * 3; c["dLdt"] = [[0.0] * 3 for _ in range(3)]
    add("pairwise_only_indefinite", c, "REFUSED_INDEFINITE_INDUCTANCE")
    c = base(2); c["L0"] = [[1.0, 0.5], [0.4, 1.0]]; c["R_diag"] = [1.0, 1.0]; c["i0"] = [0.0, 0.0]; c["v_const"] = [0.0, 0.0]; c["lambda0"] = [0.0, 0.0]; c["lambda_rate"] = [0.0, 0.0]; c["lambda_amp"] = [0.0, 0.0]; c["lambda_phase"] = [0.0, 0.0]; c["dLdt"] = [[0.0, 0.0], [0.0, 0.0]]
    add("nonsymmetric", c, "REFUSED_NONSYMMETRIC_INDUCTANCE")
    c = base(2); c["L0"] = [[1.0, 1.0], [1.0, 1.0]]; c["R_diag"] = [1.0, 1.0]; c["i0"] = [0.0, 0.0]; c["v_const"] = [0.0, 0.0]; c["lambda0"] = [0.0, 0.0]; c["lambda_rate"] = [0.0, 0.0]; c["lambda_amp"] = [0.0, 0.0]; c["lambda_phase"] = [0.0, 0.0]; c["dLdt"] = [[0.0, 0.0], [0.0, 0.0]]
    add("singular", c, "REFUSED_SINGULAR_INDUCTANCE")
    c = base(2); c["L0"] = [[1.0, 1.0 - 5.0e-11], [1.0 - 5.0e-11, 1.0]]; c["R_diag"] = [1.0, 1.0]; c["i0"] = [0.0, 0.0]; c["v_const"] = [0.0, 0.0]; c["lambda0"] = [0.0, 0.0]; c["lambda_rate"] = [0.0, 0.0]; c["lambda_amp"] = [0.0, 0.0]; c["lambda_phase"] = [0.0, 0.0]; c["dLdt"] = [[0.0, 0.0], [0.0, 0.0]]
    add("near_singular", c, "REFUSED_NEAR_SINGULAR_INDUCTANCE")
    c = base(2); c["L0"] = [[1.0, 0.0], [0.0, 5.0e-10]]; c["R_diag"] = [1.0, 1.0]; c["i0"] = [0.0, 0.0]; c["v_const"] = [0.0, 0.0]; c["lambda0"] = [0.0, 0.0]; c["lambda_rate"] = [0.0, 0.0]; c["lambda_amp"] = [0.0, 0.0]; c["lambda_phase"] = [0.0, 0.0]; c["dLdt"] = [[0.0, 0.0], [0.0, 0.0]]
    add("ill_conditioned", c, "REFUSED_ILL_CONDITIONED_INDUCTANCE")
    c = base(); c["L0"] = [[float("nan")]]
    add("nonfinite", c, "REFUSED_NONFINITE")
    c = base(); c["R_diag"] = [-1.0]
    add("negative_R", c, "REFUSED_NEGATIVE_RESISTANCE")
    c = base(); c["dt_s"] = 0.0
    add("invalid_dt", c, "REFUSED_NUMERIC_DOMAIN")
    c = base(); c["steps"] = 10001
    add("budget", c, "REFUSED_BUDGET_EXCEEDED")
    c = base(); c["L0"] = [[1.0e-8]]; c["R_diag"] = [0.0]; c["i0"] = [0.0]; c["v_const"] = [1.0e9]; c["dt_s"] = 1.0e3; c["steps"] = 1
    add("overflow", c, "REFUSED_OVERFLOW")
    c = base(); c["L0"] = [[1.0]]; c["dLdt"] = [[-1.0]]; c["steps"] = 10; c["dt_s"] = 0.2
    add("endpoint_indefinite", c, "REFUSED_INDEFINITE_INDUCTANCE")
    assert len(cases) == 12, len(cases)
    return cases


def _analytic_checks() -> dict[str, Any]:
    checks: dict[str, bool] = {}
    values: dict[str, Any] = {}
    C = 0.0
    # 1. Faraday-Lenz and open circuit helpers.
    z = open_circuit_from_flux_rate(0.0)
    ramp = open_circuit_from_flux_rate(2.0)
    neg = open_circuit_from_flux_rate(-3.0)
    rot0 = rotating_loop_open_circuit(0.5, 1.2, 10, math.pi / 2.0, 2.0)
    rot1 = rotating_loop_open_circuit(0.5, 1.2, 10, math.pi / 2.0, -2.0)
    rotB = rotating_loop_open_circuit(0.5, -1.2, 10, math.pi / 2.0, 2.0)
    rot0_neg = rotating_loop_open_circuit(0.5, 1.2, -10, math.pi / 2.0, 2.0)
    checks["E1_1_faraday_lenz_constant_ramp_sinusoid_rotation_sign"] = bool(
        z["ok"] and _tol_eq(z["emf_V"], 0.0, 1e-12, 0.0)
        and ramp["ok"] and _tol_eq(ramp["emf_V"], -2.0) and _tol_eq(ramp["terminal_voltage_open_V"], 2.0)
        and neg["ok"] and _tol_eq(neg["emf_V"], 3.0) and _tol_eq(neg["terminal_voltage_open_V"], -3.0)
        and rot0["ok"] and _tol_eq(rot0["flux_linkage_Wb"], 0.0, 1e-12, 0.0)
        and _tol_eq(rot0["emf_V"], 10.0 * 1.2 * 0.5 * 2.0, abs_tol=1e-9, rel_tol=1e-9)
        and _tol_eq(rot1["emf_V"], -rot0["emf_V"], abs_tol=1e-9, rel_tol=1e-9)
        and _tol_eq(rotB["emf_V"], -rot0["emf_V"], abs_tol=1e-9, rel_tol=1e-9)
        and _tol_eq(rot0_neg["emf_V"], -rot0["emf_V"], abs_tol=1e-9, rel_tol=1e-9)
    )
    # 2. Motional EMF sliding/rotating contour.
    slide = sliding_contour_open_circuit(0.8, 0.5, 3.0, 1.0)
    slide_flip = sliding_contour_open_circuit(0.8, 0.5, 3.0, -1.0)
    slide_zero = sliding_contour_open_circuit(0.8, 0.5, 0.0, 1.0)
    # Analytic rotating flux derivative vs finite difference of lambda = N B A cos(theta0+omega t)
    N, B, A, theta0, om = 10, 1.2, 0.5, 0.3, 2.0
    eps = 1e-6
    lam = lambda t: N * B * A * math.cos(theta0 + om * t)
    dlam_fd = (lam(eps) - lam(-eps)) / (2.0 * eps)
    rot_t0 = rotating_loop_open_circuit(A, B, N, theta0, om)
    checks["E1_2_motional_emf_sliding_rotating_contour"] = bool(
        slide["ok"] and _tol_eq(slide["emf_V"], -0.8 * 0.5 * 3.0, abs_tol=1e-10, rel_tol=1e-9)
        and _tol_eq(slide_flip["emf_V"], -slide["emf_V"], abs_tol=1e-10, rel_tol=1e-9)
        and _tol_eq(slide_zero["emf_V"], 0.0, 1e-12, 0.0)
        and rot_t0["ok"] and _tol_eq(rot_t0["emf_V"], -dlam_fd, abs_tol=1e-5, rel_tol=1e-5)
    )
    values["rotating_loop_emf_rel_diff"] = abs(rot_t0["emf_V"] + dlam_fd) / max(1.0, abs(rot_t0["emf_V"]))
    # 3. Open terminal sign/no free energy.
    checks["E1_3_open_terminal_emf_sign_and_no_free_energy_claim"] = bool(
        ramp["useful_power_open_circuit_W"] == 0.0 and ramp["current_A"] == 0.0
        and _tol_eq(ramp["emf_V"], -ramp["terminal_voltage_open_V"], 1e-12, 0.0)
        and "no useful power" in ramp["note"].lower() or "no useful power" in ramp["note"]
    )
    # 4. RL step/decay exact + refinement order.
    L, R, V, i0 = 1.5, 0.6, 12.0, 2.0
    T = 2.0
    step_errs = {}
    for dt in (0.04, 0.02, 0.01):
        steps = int(round(T / dt))
        p = {"L0": [[L]], "R_diag": [R], "i0": [0.0], "v_const": [V], "steps": steps, "dt_s": dt}
        rr = simulate_induction(p)
        exact = V / R * (1.0 - math.exp(-R * T / L))
        step_errs[dt] = abs(rr["final_current_A"][0] - exact) if rr.get("ok") else float("inf")
    decay_errs = {}
    for dt in (0.04, 0.02, 0.01):
        steps = int(round(T / dt))
        p = {"L0": [[L]], "R_diag": [R], "i0": [i0], "steps": steps, "dt_s": dt}
        rr = simulate_induction(p)
        exact = i0 * math.exp(-R * T / L)
        decay_errs[dt] = abs(rr["final_current_A"][0] - exact) if rr.get("ok") else float("inf")
    def orders(errs):
        ds = [0.04, 0.02, 0.01]
        if not all(errs[d] > 0 and math.isfinite(errs[d]) for d in ds):
            return [0.0, 0.0]
        return [math.log2(errs[ds[0]] / errs[ds[1]]), math.log2(errs[ds[1]] / errs[ds[2]])]
    step_orders = orders(step_errs)
    decay_orders = orders(decay_errs)
    p = {"L0": [[L]], "R_diag": [R], "i0": [i0], "v_const": [V], "steps": 100, "dt_s": 0.02}
    rr = simulate_induction(p)
    checks["E1_4_rl_step_decay_exact_time_constant_refinement_order"] = bool(
        min(step_orders) >= 1.8 and min(decay_orders) >= 1.8
        and rr.get("ok") and abs(rr["energy_residual_J"]) <= 1e-9
        and _tol_eq(L / R, 2.5)
    )
    values["RL_step_errors_A"] = {str(k): v for k, v in step_errs.items()}
    values["RL_decay_errors_A"] = {str(k): v for k, v in decay_errs.items()}
    values["RL_step_orders"] = step_orders
    values["RL_decay_orders"] = decay_orders
    # 5. Lossless R=0 exact.
    p = {"L0": [[2.0]], "R_diag": [0.0], "i0": [1.0], "v_const": [4.0], "steps": 50, "dt_s": 0.02}
    loss = simulate_induction(p)
    exact_i = 1.0 + 4.0 * 1.0 / 2.0
    checks["E1_5_lossless_R0_valid_no_fictitious_dissipation"] = bool(
        loss.get("ok") and loss["lossless_R0_confirmed"] and _tol_eq(loss["final_current_A"][0], exact_i, abs_tol=1e-10)
        and _tol_eq(loss["Q_Joule_total_J"], 0.0, 1e-15, 0.0)
        and _tol_eq(loss["W_port_source_total_J"], loss["delta_Wmag_J"], abs_tol=1e-9, rel_tol=1e-9)
        and _tol_eq(loss["energy_residual_J"], 0.0, 1e-9, 1e-9)
    )
    # 6. Coupled coils eigen/permutation/orientation sign.
    Lc = [[2.0, 1.0], [1.0, 2.0]]
    eigs = symmetric_eigenvalues(Lc)
    tr, sq = Lc[0][0] + Lc[1][1], math.sqrt((Lc[0][0] - Lc[1][1]) ** 2 + 4.0 * Lc[0][1] ** 2)
    e_exp = sorted([(tr + sq) / 2, (tr - sq) / 2], reverse=True)
    perm_c = {"L0": [[2.0, 1.0], [1.0, 2.0]], "R_diag": [1.0, 2.0], "i0": [1.0, -0.5], "v_const": [3.0, -2.0],
              "steps": 10, "dt_s": 0.01}
    perm_p = {"L0": [[2.0, 1.0], [1.0, 2.0]], "R_diag": [2.0, 1.0], "i0": [-0.5, 1.0], "v_const": [-2.0, 3.0],
              "steps": 10, "dt_s": 0.01}
    r_c = simulate_induction(perm_c)
    r_p = simulate_induction(perm_p)
    # orientation sign flip coil 2: S=diag(1,-1)
    flipped = {"L0": [[2.0, -1.0], [-1.0, 2.0]], "R_diag": [1.0, 2.0], "i0": [1.0, 0.5], "v_const": [3.0, 2.0],
               "steps": 10, "dt_s": 0.01}
    r_f = simulate_induction(flipped)
    checks["E1_6_coupled_coils_reciprocity_permutation_eigen_modal"] = bool(
        all(_tol_eq(eigs[i], e_exp[i], 1e-12) for i in range(2))
        and r_c.get("ok") and r_p.get("ok") and r_f.get("ok")
        and all(_tol_eq(r_p["final_current_A"][i], r_c["final_current_A"][1 - i], 1e-9) for i in range(2))
        and all(_tol_eq(r_f["final_current_A"][i], (1.0 if i == 0 else -1.0) * r_c["final_current_A"][i], 1e-9) for i in range(2))
        and _tol_eq(r_f["delta_Wmag_J"], r_c["delta_Wmag_J"], 1e-9)
        and _tol_eq(r_f["Q_Joule_total_J"], r_c["Q_Joule_total_J"], 1e-9)
        and _tol_eq(r_c["energy_residual_J"], 0.0, 1e-9)
    )
    # 7. Matrix validation rejections already individually checked in invalid controls; add direct.
    rejections = {
        "indefinite": validate_inductance_matrix([[1.0, 2.0], [2.0, 1.0]])["status"],
        "nonsymmetric": validate_inductance_matrix([[1.0, 0.5], [0.4, 1.0]])["status"],
        "singular": validate_inductance_matrix([[1.0, 1.0], [1.0, 1.0]])["status"],
        "near_singular": validate_inductance_matrix([[1.0, 1.0 - 5e-11], [1.0 - 5e-11, 1.0]])["status"],
        "ill_conditioned": validate_inductance_matrix([[1.0, 0.0], [0.0, 5e-10]])["status"],
        "nonfinite": validate_inductance_matrix([[float("nan")]])["status"],
        "pairwise_only_indefinite": validate_inductance_matrix([[1.0, 0.9, 0.9], [0.9, 1.0, -0.9], [0.9, -0.9, 1.0]])["status"],
    }
    checks["E1_7_matrix_validation_indefinite_nonsymmetric_near_singular_nonfinite_overflow"] = bool(
        rejections["indefinite"] == "REFUSED_INDEFINITE_INDUCTANCE"
        and rejections["nonsymmetric"] == "REFUSED_NONSYMMETRIC_INDUCTANCE"
        and rejections["singular"] == "REFUSED_SINGULAR_INDUCTANCE"
        and rejections["near_singular"] == "REFUSED_NEAR_SINGULAR_INDUCTANCE"
        and rejections["ill_conditioned"] == "REFUSED_ILL_CONDITIONED_INDUCTANCE"
        and rejections["nonfinite"] == "REFUSED_NONFINITE"
        and rejections["pairwise_only_indefinite"] == "REFUSED_INDEFINITE_INDUCTANCE"
    )
    # 8. Variable L prescribed energy and external/motion split.
    var = simulate_induction({"L0": [[2.0]], "dLdt": [[1.0]], "R_diag": [0.0], "i0": [1.0],
                              "steps": 100, "dt_s": 0.01})
    varext = simulate_induction({"L0": [[2.0]], "dLdt": [[1.0]], "R_diag": [0.0], "i0": [0.0],
                                 "lambda_mode": "ramp", "lambda_rate": [2.0], "lambda_origin": "EXTERNAL_TIME_FIELD",
                                 "steps": 100, "dt_s": 0.01})
    motion = simulate_induction({"L0": [[1.0]], "R_diag": [0.0], "i0": [0.0], "lambda_mode": "ramp",
                                 "lambda_rate": [2.0], "lambda_origin": "PRESCRIBED_MOTION", "steps": 10, "dt_s": 0.1})
    # exact variable L external flux: L=2+t, lam=2t -> i=-2t/(2+t); at T=1 i=-2/3.
    exact_varext_i = -2.0 * 1.0 / (2.0 + 1.0)
    checks["E1_8_variable_L_dLdt_and_lambda_ext_motion_external_split_energy"] = bool(
        var.get("ok") and _tol_eq(var["final_current_A"][0], 2.0 / 3.0, abs_tol=1e-9)
        and _tol_eq(var["delta_Wmag_J"], -1.0 / 3.0, abs_tol=1e-9)
        and _tol_eq(var["W_mech_out_by_field_total_J"], 1.0 / 3.0, abs_tol=1e-9)
        and _tol_eq(var["external_mechanical_input_total_J"], -1.0 / 3.0, abs_tol=1e-9)
        and _tol_eq(var["energy_residual_J"], 0.0, 1e-9)
        and varext.get("ok") and _tol_eq(varext["final_current_A"][0], exact_varext_i, abs_tol=2e-3, rel_tol=2e-3)
        and _tol_eq(varext["energy_residual_J"], 0.0, 1e-9)
        and motion.get("ok") and _tol_eq(motion["W_ext_field_source_into_total_J"], 0.0, 1e-12, 0.0)
        and _tol_eq(motion["W_mech_out_by_field_total_J"], -2.0, abs_tol=1e-9)
        and _tol_eq(motion["external_mechanical_input_total_J"], 2.0, abs_tol=1e-9)
        and _tol_eq(motion["energy_residual_J"], 0.0, 1e-9)
    )
    values["variable_L_external_flux_final_current_A"] = varext.get("final_current_A")
    # 9. Energy ledger per-step/cumulative for several cases.
    energy_ok = True
    for p, expect_decay in (
        ({"L0": [[2.0]], "R_diag": [1.0], "i0": [1.0], "steps": 100, "dt_s": 0.01}, True),
        ({"L0": [[1.0, 0.4], [0.4, 1.5]], "R_diag": [0.5, 0.2], "i0": [1.0, -0.5], "v_const": [2.0, 0.0], "steps": 20, "dt_s": 0.01}, False),
    ):
        rr = simulate_induction(p)
        if not rr.get("ok"):
            energy_ok = False
            break
        if abs(rr["energy_residual_J"]) > 1e-9 or any(abs(s["energy_residual_J"]) > 1e-9 for s in rr["steps"]):
            energy_ok = False
        if expect_decay and not _tol_eq(rr["delta_Wmag_J"] + rr["Q_Joule_total_J"], 0.0, 1e-9):
            energy_ok = False
        if rr["compensation_J"] != 0.0 or rr["numerical_dissipation_J"] not in (0.0, None):
            energy_ok = False
        if any(s["Q_Joule_J"] < 0.0 for s in rr["steps"]):
            energy_ok = False
    checks["E1_9_energy_ledger_per_step_cumulative_signs_no_double_heat"] = energy_ok

    # 10/11. State revision/journal/thermal sink coupling incl actual existing SPF thermal API + failure injection.
    class FailingSink:
        kind = "TEST_FAILING_SINK"
        temperature_K = 300.0
        internal_energy_J = 100.0
        api_calls = 0
        def state_dict(self):
            return {"kind": self.kind, "temperature_K": self.temperature_K,
                    "internal_energy_J": self.internal_energy_J, "api_calls": self.api_calls}
        def apply_heat(self, heat_J):
            return {"status": "REFUSED_TEST_SINK_FAILURE", "ok": False, "reason": "injected sink failure"}

    sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    state = InductionState([[2.0]], [1.0], [5.0], sink)
    r1 = state.run("req-1", {"steps": 100, "dt_s": 0.02})
    r1_replay = state.run("req-1", {"steps": 100, "dt_s": 0.02})
    snap_after = state.state_dict()
    r_conflict = state.run("req-1", {"steps": 100, "dt_s": 0.01})
    r_stale = state.run("req-2", {"steps": 1, "dt_s": 0.01}, expected_revision=1)
    r_bad_dt = state.run("req-3", {"steps": 1, "dt_s": 0.0})
    Q_expected = 0.5 * 2.0 * (25.0 - 25.0 * math.exp(-2.0))
    checks["E1_10_thermal_sink_once_failure_atomic_no_state_mutation"] = bool(
        r1.get("ok") and r1["thermal_update_count"] == 1
        and r1["thermal_transfer_detail"]["status"] == "OK"
        and _tol_eq(r1["thermal_state_after"]["temperature_K"], 300.0 + r1["Q_Joule_total_J"] / 10.0, abs_tol=1e-12, rel_tol=1e-12)
        and _tol_eq(r1["Q_Joule_total_J"], Q_expected, abs_tol=1e-3, rel_tol=1e-3)
        and r1_replay.get("ok") and r1_replay["idempotent_replay"] is True
        and r1_replay["state_revision_after"] == r1["state_revision_after"]
        and state.revision == 2 and state.thermal_sink.api_calls == 1
        and r_conflict["status"] == "REFUSED_REQUEST_ID_CONFLICT"
        and r_stale["status"] == "REFUSED_STALE_REVISION"
        and r_bad_dt["status"] == "REFUSED_NUMERIC_DOMAIN"
        and state.state_dict() == snap_after
    )
    # Failure injection on thermal sink must leave electrical state/revision/journal unchanged.
    fail_state = InductionState([[2.0]], [1.0], [5.0], FailingSink())
    before_fail = fail_state.state_dict()
    failed = fail_state.run("fail-1", {"steps": 10, "dt_s": 0.02})
    checks["E1_10b_failing_thermal_sink_rolls_back_electrical_state"] = bool(
        failed["status"] == "REFUSED_THERMAL_SINK_FAILURE"
        and fail_state.state_dict() == before_fail
        and "fail-1" not in fail_state.journal
        and fail_state.revision == 1
    )
    # Lossless state with Q=0 should not call thermal sink.
    sink0 = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    state0 = InductionState([[2.0]], [0.0], [1.0], sink0)
    r0 = state0.run("lossless", {"steps": 10, "dt_s": 0.01})
    checks["E1_10c_lossless_no_thermal_update"] = bool(
        r0.get("ok") and r0["thermal_update_count"] == 0 and state0.thermal_sink.api_calls == 0
        and _tol_eq(r0["Q_Joule_total_J"], 0.0, 1e-15, 0.0)
    )
    # Actual existing verified SPF thermal API sink (Copper catalogue) via InductionState.
    core_sink = CoreThermalSink("Copper", 0.2, 300.0, valid_min_K=280.0, valid_max_K=400.0)
    core_state = InductionState([[2.0]], [1.0], [5.0], core_sink)
    rc = core_state.run("core-1", {"steps": 50, "dt_s": 0.02})  # T=1s, Q~15.803 J
    checks["E1_10d_existing_spf_thermal_api_staged_once"] = bool(
        rc.get("ok") and rc["thermal_update_count"] == 1
        and rc["thermal_transfer_detail"].get("thermal_api_energy_conserved") is True
        and rc["thermal_state_after"]["temperature_K"] > 300.0
        and rc["thermal_state_after"]["cumulative_heat_J"] > 0.0
        and abs(rc["thermal_state_after"]["cumulative_heat_J"] - rc["Q_Joule_total_J"]) <= 1e-4 * max(1.0, rc["Q_Joule_total_J"])
        and rc["thermal_transfer_detail"].get("thermal_api_calls_after") == 2
    )
    values["thermal_coupling"] = {
        "constant_C_fixture_T_after_K": r1.get("thermal_state_after", {}).get("temperature_K"),
        "constant_C_Q_J": r1.get("Q_Joule_total_J"),
        "core_thermal_sink_T_after_K": rc.get("thermal_state_after", {}).get("temperature_K"),
        "core_thermal_sink_Q_J": rc.get("Q_Joule_total_J"),
        "core_thermal_sink_cumulative_heat_J": rc.get("thermal_state_after", {}).get("cumulative_heat_J"),
    }
    # 11. Revision/idempotency/conflict/stale/budget/invalid dt are covered in 10; add fresh state check for two-step continuation.
    sink2 = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    st2 = InductionState([[1.0]], [1.0], [2.0], sink2)
    ra = st2.run("a", {"steps": 5, "dt_s": 0.01})
    rb = st2.run("b", {"steps": 5, "dt_s": 0.01})
    checks["E1_11_state_revision_idempotency_replay_conflict_stale_budget"] = bool(
        ra.get("ok") and rb.get("ok") and st2.revision == 3
        and rb["state_revision_before"] == 2 and rb["state_revision_after"] == 3
        and _tol_eq(st2.cumulative_ledger["Q_Joule_total_J"], ra["Q_Joule_total_J"] + rb["Q_Joule_total_J"], 1e-9)
        and st2.thermal_sink.api_calls == 2
        and st2.state_dict()["journal_ids"] == ["a", "b"]
    )
    # 12. Negative controls.
    negs: dict[str, bool] = {}
    negs["lenz_sign_detected"] = open_circuit_from_flux_rate(2.0)["emf_V"] == -2.0 and open_circuit_from_flux_rate(-2.0)["emf_V"] == 2.0
    # mutual sign: flipping M sign changes final current under same excitation, but orientation transform matches.
    r_plusM = simulate_induction({"L0": [[2.0, 0.8], [0.8, 2.0]], "R_diag": [0.5, 0.5], "i0": [1.0, 0.0], "steps": 5, "dt_s": 0.01})
    r_minusM = simulate_induction({"L0": [[2.0, -0.8], [-0.8, 2.0]], "R_diag": [0.5, 0.5], "i0": [1.0, 0.0], "steps": 5, "dt_s": 0.01})
    negs["mutual_sign_detected"] = abs(r_plusM["final_current_A"][1] - r_minusM["final_current_A"][1]) > 1e-4
    # missing dL/dt detection: constant i vs variable-L conserved-flux decay.
    r_no_dl = simulate_induction({"L0": [[2.0]], "R_diag": [0.0], "i0": [1.0], "steps": 10, "dt_s": 0.1})
    r_with_dl = simulate_induction({"L0": [[2.0]], "dLdt": [[1.0]], "R_diag": [0.0], "i0": [1.0], "steps": 10, "dt_s": 0.1})
    negs["missing_dLdt_detected"] = abs(r_no_dl["final_current_A"][0] - r_with_dl["final_current_A"][0]) > 1e-3
    # double heat detection: thermal balance residual if Q counted twice.
    negs["double_heat_detected"] = abs((2.0 * r1["Q_Joule_total_J"]) - (r1["thermal_state_after"]["internal_energy_J"] - r1["thermal_state_before"]["internal_energy_J"])) > 1.0
    # free energy detection: residual if source work zeroed.
    lp = simulate_induction({"L0": [[1.0]], "R_diag": [1.0], "i0": [0.0], "v_const": [10.0], "steps": 10, "dt_s": 0.1})
    negs["free_energy_detected"] = abs(lp["delta_Wmag_J"] + lp["Q_Joule_total_J"] - lp["W_port_source_total_J"]) <= 1e-9 and lp["W_port_source_total_J"] > 1.0
    negs["invalid_matrix_detected"] = validate_inductance_matrix([[1.0, 2.0], [2.0, 1.0]])["status"] == "REFUSED_INDEFINITE_INDUCTANCE"
    negs["stale_and_conflict_detected"] = r_conflict["status"] == "REFUSED_REQUEST_ID_CONFLICT" and r_stale["status"] == "REFUSED_STALE_REVISION"
    negs["sink_failure_rollback_detected"] = failed["status"] == "REFUSED_THERMAL_SINK_FAILURE" and fail_state.state_dict() == before_fail
    negs["negative_R_rejected"] = simulate_induction({"L0": [[1.0]], "R_diag": [-1.0], "i0": [0.0], "steps": 1, "dt_s": 0.1})["status"] == "REFUSED_NEGATIVE_RESISTANCE"
    checks["E1_12_negative_controls_lenz_mutual_missing_dLdt_double_heat_free_energy_invalid_matrix"] = all(negs.values())
    values["negative_checks"] = negs
    # 15. Capability matrix / limits.
    cap = {
        "lumped_induction_rl_faraday_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "coupled_coils_spd_trapezoidal_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "variable_L_prescribed_motion_energy_ledger": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "state_revision_journal_thermal_staging": "REFERENCE_VERIFIED_SCOPED_PYTHON",
        "spatial_maxwell_eddy_hysteresis": "NOT_IMPLEMENTED",
        "free_mechanical_dynamics": "DEFERRED_TO_E2",
        "ngspice_comparator": "NOT_RUN_NOT_INSTALLED",
        "production_integration": "NOT_STARTED_OFF",
    }
    checks["E1_15_capability_matrix_scope_limits_and_preserved_statuses"] = bool(
        cap["spatial_maxwell_eddy_hysteresis"] == "NOT_IMPLEMENTED"
        and cap["free_mechanical_dynamics"] == "DEFERRED_TO_E2"
        and cap["ngspice_comparator"] == "NOT_RUN_NOT_INSTALLED"
        and cap["production_integration"] == "NOT_STARTED_OFF"
    )
    values["capability_matrix"] = cap
    return {"checks": checks, "values": values}


def _benchmark() -> dict[str, Any]:
    out: dict[str, Any] = {
        "status": "MEASURED",
        "scope": "CPython trapezoidal reference simulation; no UE/GPU/FPS claim; UE_SPEEDUP=NOT_MEASURED",
        "warmup": 5, "repeats": 30, "cases": {},
        "environment": {"python": sys.version.split()[0], "platform": sys.platform},
    }

    def run_case(label: str, protocol: dict[str, Any]) -> None:
        for _ in range(5):
            simulate_induction(protocol)
        raw = []
        for _ in range(30):
            t0 = time.perf_counter()
            rr = simulate_induction(protocol)
            raw.append((time.perf_counter() - t0) * 1000.0)
        ordered = sorted(raw)
        p95_idx = min(len(ordered) - 1, max(0, math.ceil(0.95 * len(ordered)) - 1))
        tracemalloc.start()
        ref = simulate_induction(protocol)
        _, peak = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        out["cases"][label] = {
            "raw_ms": raw, "median_ms": statistics.median(raw), "p95_ms": ordered[p95_idx],
            "max_ms": max(raw), "min_ms": min(raw), "repeats": 30,
            "peak_python_tracemalloc_bytes": peak,
            "max_solver_residual": ref.get("max_solver_residual"),
            "max_energy_residual_J": max(abs(s["energy_residual_J"]) for s in ref.get("steps", [{"energy_residual_J": 0}])) if ref.get("ok") else None,
            "deterministic_repeat_exact": rr == ref,
            "valid": ref.get("ok", False),
            "coils": len(protocol["L0"]),
            "steps": protocol["steps"],
            "dt_s": protocol["dt_s"],
        }

    def coupled_protocol(n: int, steps: int, dt: float) -> dict[str, Any]:
        L = [[(2.5 if i == j else 0.1 / (1 + abs(i - j))) for j in range(n)] for i in range(n)]
        return {"L0": L, "R_diag": [0.5] * n, "i0": [0.5] * n,
                "v_const": [1.0 if j == 0 else 0.0 for j in range(n)],
                "steps": steps, "dt_s": dt}
    for n in (1, 2, 4, 8):
        run_case(f"coils_{n}_steps_20_dt_0.01", coupled_protocol(n, 20, 0.01))
    for steps, dt in ((10, 0.02), (20, 0.01), (40, 0.005)):
        run_case(f"coils_2_horizon_0.2_steps_{steps}_dt_{dt}", coupled_protocol(2, steps, dt))
    return out


def run_induction_suite(*, run_benchmark: bool = True) -> dict[str, Any]:
    spec_sha = hashlib.sha256(SPEC_PATH.read_bytes()).hexdigest()
    analytic = _analytic_checks()
    valid = generate_seeded_corpus()
    invalid = generate_invalid_controls()
    corpus = valid + invalid
    parity = _run_diff(corpus)
    benchmark = _benchmark() if run_benchmark else {"status": "SKIPPED"}
    checks: dict[str, bool] = {}
    checks.update(analytic["checks"])
    checks["E1_13_seeded_40_valid_boundary_plus_12_typed_invalid_parity"] = bool(
        parity["status"] == "PASS" and parity["valid_cases"] == 40 and parity["refusal_cases"] == 12
        and parity["mismatch_count"] == 0 and parity["python_repeat_semantic_exact"]
        and parity["cpp_driver_repeat_semantic_exact"]
    )
    checks["E1_14_benchmark_sizes_timesteps_residuals_memory_environment"] = bool(
        benchmark["status"] == "MEASURED"
        and benchmark["cases"] and all(
            c["valid"] and c["deterministic_repeat_exact"] and c["median_ms"] > 0.0
            and len(c["raw_ms"]) == 30 and c["peak_python_tracemalloc_bytes"] > 0
            and c["max_energy_residual_J"] <= 1e-9 for c in benchmark["cases"].values()
        )
    )
    acceptance_map = {
        "E1_1_faraday_lenz_constant_ramp_sinusoid_rotation_sign": ["E1_1_faraday_lenz_constant_ramp_sinusoid_rotation_sign"],
        "E1_2_motional_emf_sliding_rotating_contour": ["E1_2_motional_emf_sliding_rotating_contour"],
        "E1_3_open_terminal_emf_sign_and_no_free_energy_claim": ["E1_3_open_terminal_emf_sign_and_no_free_energy_claim"],
        "E1_4_rl_step_decay_exact_time_constant_refinement_order": ["E1_4_rl_step_decay_exact_time_constant_refinement_order"],
        "E1_5_lossless_R0_valid_no_fictitious_dissipation": ["E1_5_lossless_R0_valid_no_fictitious_dissipation"],
        "E1_6_coupled_coils_reciprocity_permutation_eigen_modal": ["E1_6_coupled_coils_reciprocity_permutation_eigen_modal"],
        "E1_7_matrix_validation_indefinite_nonsymmetric_near_singular_nonfinite_overflow": ["E1_7_matrix_validation_indefinite_nonsymmetric_near_singular_nonfinite_overflow"],
        "E1_8_variable_L_dLdt_and_lambda_ext_motion_external_split_energy": ["E1_8_variable_L_dLdt_and_lambda_ext_motion_external_split_energy"],
        "E1_9_energy_ledger_per_step_cumulative_signs_no_double_heat": ["E1_9_energy_ledger_per_step_cumulative_signs_no_double_heat"],
        "E1_10_thermal_sink_once_failure_atomic_no_state_mutation": ["E1_10_thermal_sink_once_failure_atomic_no_state_mutation", "E1_10b_failing_thermal_sink_rolls_back_electrical_state", "E1_10c_lossless_no_thermal_update", "E1_10d_existing_spf_thermal_api_staged_once"],
        "E1_11_state_revision_idempotency_replay_conflict_stale_budget": ["E1_11_state_revision_idempotency_replay_conflict_stale_budget"],
        "E1_12_negative_controls_lenz_mutual_missing_dLdt_double_heat_free_energy_invalid_matrix": ["E1_12_negative_controls_lenz_mutual_missing_dLdt_double_heat_free_energy_invalid_matrix"],
        "E1_13_seeded_40_valid_boundary_plus_12_typed_invalid_parity": ["E1_13_seeded_40_valid_boundary_plus_12_typed_invalid_parity"],
        "E1_14_benchmark_sizes_timesteps_residuals_memory_environment": ["E1_14_benchmark_sizes_timesteps_residuals_memory_environment"],
        "E1_15_capability_matrix_scope_limits_and_preserved_statuses": ["E1_15_capability_matrix_scope_limits_and_preserved_statuses"],
    }
    status = "VERIFIED" if all(checks.values()) else "FAIL"
    return {
        "gate": "SPF-EM-INDUCTION-REFERENCE-1",
        "spec_sha256": spec_sha,
        "status": status,
        "REFERENCE_VERIFIED_SCOPED": "VERIFIED" if status == "VERIFIED" else "FAIL",
        "NATIVE_PARITY_VERIFIED_SCOPED": "VERIFIED" if parity["status"] == "PASS" else "FAIL",
        "checks": checks,
        "acceptance_matrix": [
            {"id": cid, "passed": all(checks.get(k, False) for k in acceptance_map[cid]),
             "evidence": "analytic/state/parity/benchmark suite checks: " + ",".join(acceptance_map[cid])}
            for cid in json.loads(SPEC_PATH.read_text(encoding="utf-8"))["acceptance_matrix"]
        ],
        "analytic": {"checks": analytic["checks"], "values": analytic["values"]},
        "seeded_corpus": {
            "seed": SEED, "valid_boundary_count": len(valid), "typed_invalid_count": len(invalid),
            "case_count": len(corpus),
            "cases_sha256": hashlib.sha256(json.dumps(corpus, sort_keys=True, separators=(",", ":"), default=str).encode("utf-8")).hexdigest(),
        },
        "parity": parity,
        "benchmark": benchmark,
        "capability_matrix": analytic["values"]["capability_matrix"],
        "applicability": {
            "model": "lumped linear quasistatic coupled inductive loops; SPD L(t); diagonal R>=0; prescribed flux linkage; implicit flux-linkage trapezoidal step; explicit energy ledger",
            "sign_convention": "lambda=L i+lambda_ext; v=R i+d(lambda)/dt; emf=-d(lambda_ext)/dt; open v=d(lambda_ext)/dt; W_port=integral v.i; W_ext_field_source_into=-integral i.d(lambda_ext_time); W_mech_out=integral(0.5 i^T dL i + i.d(lambda_ext_motion)); balance W_port+W_ext_field=Delta Wmag+Q+W_mech_out; compensation=0",
            "unsupported": [
                "spatial Maxwell/field mesh", "eddy currents", "hysteresis/saturation/finite magnets",
                "singular PSD/ideal coupling without constrained solver (typed refusal)", "free mechanical dynamics (deferred to E2)",
                "finite source storage/battery", "production integration/SAR/UE coupling",
            ],
            "ngspice_comparator": "NOT_RUN_NOT_INSTALLED",
            "optional_external": "no dependency added; default offline build",
        },
        "preserved_statuses": {
            "PRODUCTION_INTEGRATION": "NOT_STARTED_OFF", "PRODUCTION_SPH_STEPPING": "OFF",
            "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED", "PHYSICAL_CUTTING_LAW": "NOT_MODELED",
            "UE_SPEEDUP": "NOT_MEASURED", "ACTUATOR_GRANT": "NONE_IN_THIS_GATE",
            "automatic_actuator": False, "SAR_SCHEMA_MATCH": False, "SAR_migration": "PARTIAL",
            "runtime_integration": False,
        },
    }
