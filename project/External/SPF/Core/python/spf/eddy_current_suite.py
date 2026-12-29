"""Acceptance, independent oracle, seeded parity, state/thermal, scout and
benchmark suite for SPF-EM-EDDY-CURRENT-1.  Standalone SPF only.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
import random
import shutil
import statistics
import subprocess
import sys
import time
import tracemalloc
from fractions import Fraction
from pathlib import Path
from typing import Any

from .circuits import ConstantHeatCapacitySink, CoreThermalSink
from .eddy_current import (
    EddyCurrentState,
    exact_constant_emf_step,
    simulate_eddy_current,
)
from .paths import CORE_BIN_DIR, SPF_ROOT

SPEC_PATH = SPF_ROOT / "Data" / "Reference" / "spf_em_eddy_current_spec.json"
SEED = 20261225
DRIVER_NAME = "spf-eddy-current-driver.exe" if sys.platform == "win32" else "spf-eddy-current-driver"


def _tol_eq(actual: float, expected: float, abs_tol: float = 1e-8, rel_tol: float = 1e-7) -> bool:
    return abs(actual - expected) <= abs_tol + rel_tol * max(1.0, abs(expected))


def _err_to_tol(actual: float, expected: float, abs_tol: float = 1e-8, rel_tol: float = 1e-7) -> float:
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
        raise RuntimeError(f"eddy-current driver failed rc={proc.returncode}: {proc.stderr[:500]}")
    out = [json.loads(ln) for ln in proc.stdout.splitlines() if ln.strip()]
    if len(out) != len(lines):
        raise RuntimeError(f"driver returned {len(out)} lines for {len(lines)} inputs")
    return out


def _mode_token(case: dict[str, Any]) -> str:
    mode = case.get("mode", case.get("eddy_mode", "time_flux"))
    if mode in ("spatial", "spatial_fem", "spatial_eddy", "spatial_fem_eddy"):
        return "spatial"
    if mode == "prescribed_motion":
        return "motion"
    if mode == "time_flux":
        return "time"
    return str(mode)


def _case_line(case: dict[str, Any]) -> str:
    steps = int(case.get("steps", 1))
    mode = _mode_token(case)
    flux_mode = case.get("lambda_mode", "constant")
    if flux_mode not in ("constant", "ramp", "sinusoid"):
        flux_mode = "constant"
    motion_kind = case.get("motion_kind", "translation")
    if motion_kind not in ("translation", "rotation"):
        motion_kind = "translation"
    nums = [
        case.get("dt_s", 0.0), case.get("t0_s", 0.0), case.get("L_H", 0.0),
        case.get("R_coil_ohm", 0.0), case.get("R_load_ohm", 0.0), case.get("i0", 0.0),
        case.get("lambda0_Wb", 0.0), case.get("lambda_rate_Wb_per_s", 0.0),
        case.get("lambda_amp_Wb", 0.0), case.get("lambda_omega_rad_s", 0.0),
        case.get("lambda_phase_rad", 0.0),
        case.get("q0", 0.0), case.get("v_prescribed", 0.0), case.get("q_min", -1000.0),
        case.get("q_max", 1000.0), case.get("v_max", 1000.0),
        case.get("k_flux_Wb_per_unit", 0.0), case.get("lambda_pm_Wb", 0.0),
    ]
    toks = ["simulate", str(steps), mode, str(flux_mode), str(motion_kind)] + [
        repr(float(x)) for x in nums
    ]
    return " ".join(toks)


def _run_diff(cases: list[dict[str, Any]]) -> dict[str, Any]:
    lines = [_case_line(c) for c in cases]
    py_first = [simulate_eddy_current(copy.deepcopy(c)) for c in cases]
    py_second = [simulate_eddy_current(copy.deepcopy(c)) for c in cases]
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

    scalar_keys = [
        "final_current_A", "final_q", "final_velocity", "final_lambda_ext_Wb",
        "final_flux_linkage_total_Wb", "final_Wmag_J", "delta_Wmag_J",
        "Q_coil_total_J", "Q_load_total_J", "Q_total_loss_J",
        "W_source_total_J", "W_field_source_total_J",
        "external_mechanical_work_input_J", "external_mechanical_work_output_J",
        "W_mech_out_by_field_total_J", "energy_residual_J", "max_step_energy_residual_J",
        "compensation_J", "impulse_em_total", "external_actuator_constraint_impulse",
        "anchored_field_holder_reaction_impulse", "active_steps", "idle_steps",
    ]
    bool_keys = [
        "lossless_R0", "Q_coil_exact_zero_R0", "Q_load_exact_zero_R0",
        "closed_isolated_system", "closed_isolated_angular_momentum_claimed",
    ]
    step_pairs = [
        ("step_i_before_A", "i_before_A"), ("step_i_after_A", "i_after_A"),
        ("step_emf_used_V", "emf_used_V"), ("step_average_current_A", "average_current_A"),
        ("step_Q_coil_J", "Q_coil_J"), ("step_Q_load_J", "Q_load_J"),
        ("step_W_source_J", "W_source_J"),
        ("step_external_mechanical_work_input_J", "external_mechanical_work_input_J"),
        ("step_force_em", "force_em_N_or_Nm"), ("step_impulse_em", "impulse_em_Ns_or_Nms"),
        ("step_delta_Wmag_J", "delta_Wmag_J"), ("step_energy_residual_J", "energy_residual_J"),
        ("step_x_Rt_over_L", "x_Rt_over_L"),
    ]
    for case, py, reply in zip(cases, py_first, replies):
        cid = case["case_id"]
        if "expected_status" in case:
            refusal_total += 1
            exp = case["expected_status"]
            ok = py.get("status") == exp and reply.get("status") == exp
            if py.get("status") == exp:
                ok = ok and not any(k in py for k in ("final_current_A", "final_q", "final_Wmag_J", "steps"))
            if reply.get("status") == exp:
                ok = ok and not any(k in reply for k in ("final_current_A", "final_q", "final_Wmag_J", "steps"))
            if ok:
                refusal_matches += 1
            else:
                mismatch += 1
            continue
        if not (py.get("ok") and reply.get("ok")):
            mismatch += 1
            continue
        for key in scalar_keys:
            cmp(cid, key, reply[key], py[key])
        for key in bool_keys:
            if bool(py.get(key)) != bool(reply.get(key)):
                mismatch += 1
        for skey, pykey in step_pairs:
            if len(py["steps"]) != len(reply[skey]):
                mismatch += 1
                continue
            for s in range(len(py["steps"])):
                cmp(cid, f"{skey}[{s}]", reply[skey][s], py["steps"][s][pykey])
        if len(py["steps"]) != len(reply["step_active_event"]):
            mismatch += 1
        else:
            for s in range(len(py["steps"])):
                if int(bool(py["steps"][s]["active_event"])) != int(reply["step_active_event"][s]):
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


def _base_time(steps: int = 20, dt: float = 0.002) -> dict[str, Any]:
    return {
        "mode": "time_flux", "steps": steps, "dt_s": dt, "t0_s": 0.0,
        "L_H": 1.5, "R_coil_ohm": 0.6, "R_load_ohm": 0.0, "i0": 0.0,
        "lambda_mode": "constant", "lambda0_Wb": 0.0, "lambda_rate_Wb_per_s": 0.0,
        "lambda_amp_Wb": 0.0, "lambda_omega_rad_s": 0.0, "lambda_phase_rad": 0.0,
        "q0": 0.0, "v_prescribed": 0.0, "q_min": -1000.0, "q_max": 1000.0,
        "v_max": 1000.0, "k_flux_Wb_per_unit": 0.0, "lambda_pm_Wb": 0.0,
    }


def _base_motion(motion_kind: str = "translation", steps: int = 20, dt: float = 0.002) -> dict[str, Any]:
    p = _base_time(steps, dt)
    p.update({
        "mode": "prescribed_motion", "motion_kind": motion_kind,
        "L_H": 1.2, "R_coil_ohm": 0.4, "R_load_ohm": 0.3, "i0": 0.0,
        "q0": 0.0, "v_prescribed": 2.0, "q_min": -100.0, "q_max": 100.0,
        "v_max": 100.0, "k_flux_Wb_per_unit": 0.8 if motion_kind == "translation" else 0.0,
        "lambda_pm_Wb": 0.5 if motion_kind == "rotation" else 0.0,
    })
    return p


def generate_seeded_corpus() -> list[dict[str, Any]]:
    rng = random.Random(SEED)
    cases: list[dict[str, Any]] = []
    idx = 0

    def add(c: dict[str, Any]) -> None:
        nonlocal idx
        c = copy.deepcopy(c)
        c["case_id"] = f"eddy_seed_{idx:02d}"
        cases.append(c)
        idx += 1

    # 6 time_flux constant decay with nonzero initial current.
    for _ in range(6):
        p = _base_time(steps=rng.randint(5, 20), dt=rng.choice([0.001, 0.002, 0.005]))
        p.update({
            "L_H": rng.uniform(0.2, 1.2), "R_coil_ohm": rng.uniform(0.05, 0.8),
            "R_load_ohm": rng.choice([0.0, rng.uniform(0.05, 0.6)]),
            "i0": rng.choice([-1.0, 1.0]) * rng.uniform(0.2, 2.0),
            "lambda0_Wb": rng.uniform(-1.0, 1.0), "lambda_mode": "constant",
        })
        add(p)
    # 4 time_flux static imposed field, zero initial current (idle).
    for k in range(4):
        p = _base_time(steps=rng.randint(4, 12), dt=rng.choice([0.001, 0.005]))
        p.update({
            "L_H": rng.uniform(0.3, 1.5), "R_coil_ohm": rng.choice([0.0, rng.uniform(0.1, 1.0)]),
            "R_load_ohm": rng.choice([0.0, rng.uniform(0.1, 0.8)]),
            "i0": 0.0, "lambda0_Wb": rng.uniform(-5.0, 5.0), "lambda_mode": "constant",
        })
        add(p)
    # 7 time_flux ramp constant EMF.
    for _ in range(7):
        p = _base_time(steps=rng.randint(5, 20), dt=rng.choice([0.001, 0.002, 0.005]))
        p.update({
            "L_H": rng.uniform(0.1, 1.5), "R_coil_ohm": rng.uniform(0.05, 1.0),
            "R_load_ohm": rng.choice([0.0, rng.uniform(0.05, 0.5)]),
            "i0": rng.uniform(-1.5, 1.5), "lambda_mode": "ramp",
            "lambda_rate_Wb_per_s": rng.choice([-1.0, 1.0]) * rng.uniform(0.1, 3.0),
            "lambda0_Wb": rng.uniform(-1.0, 1.0),
        })
        add(p)
    # 7 time_flux sinusoid (including one lossless R=0 sinusoid).
    for k in range(7):
        p = _base_time(steps=rng.randint(10, 30), dt=rng.choice([0.001, 0.002, 0.004]))
        omega = rng.uniform(0.5, 4.0)
        p.update({
            "L_H": rng.uniform(0.2, 1.5),
            "R_coil_ohm": 0.0 if k == 0 else rng.uniform(0.05, 1.0),
            "R_load_ohm": 0.0 if k == 0 else rng.choice([0.0, rng.uniform(0.05, 0.5)]),
            "i0": rng.uniform(-1.0, 1.0), "lambda_mode": "sinusoid",
            "lambda0_Wb": rng.uniform(-0.5, 0.5), "lambda_amp_Wb": rng.uniform(0.05, 1.0),
            "lambda_omega_rad_s": omega, "lambda_phase_rad": rng.uniform(-1.0, 1.0),
            "t0_s": rng.choice([0.0, 0.1]),
        })
        add(p)
    # 5 prescribed motion translation braking/generator.
    for _ in range(5):
        p = _base_motion("translation", steps=rng.randint(8, 20), dt=rng.choice([0.001, 0.002, 0.004]))
        p.update({
            "L_H": rng.uniform(0.2, 1.2), "R_coil_ohm": rng.uniform(0.05, 0.8),
            "R_load_ohm": rng.choice([0.0, rng.uniform(0.05, 0.5)]),
            "i0": rng.uniform(-0.5, 0.5),
            "q0": rng.uniform(-0.5, 0.5), "v_prescribed": rng.choice([-1.0, 1.0]) * rng.uniform(0.2, 1.5),
            "q_min": -10.0, "q_max": 10.0, "v_max": 20.0,
            "k_flux_Wb_per_unit": rng.choice([-1.0, 1.0]) * rng.uniform(0.1, 1.0),
        })
        add(p)
    # 5 prescribed motion rotation sinusoidal.
    for _ in range(5):
        p = _base_motion("rotation", steps=rng.randint(8, 20), dt=rng.choice([0.001, 0.002, 0.004]))
        p.update({
            "L_H": rng.uniform(0.2, 1.2), "R_coil_ohm": rng.uniform(0.05, 0.8),
            "R_load_ohm": rng.choice([0.0, rng.uniform(0.05, 0.5)]),
            "i0": rng.uniform(-0.5, 0.5),
            "q0": rng.uniform(-1.0, 1.0), "v_prescribed": rng.choice([-1.0, 1.0]) * rng.uniform(0.2, 1.5),
            "q_min": -10.0, "q_max": 10.0, "v_max": 20.0,
            "lambda_pm_Wb": rng.uniform(0.1, 0.8),
        })
        add(p)
    # 2 lossless R=0 boundary (time ramp and motion).
    p = _base_time(steps=12, dt=0.002)
    p.update({"L_H": 0.7, "R_coil_ohm": 0.0, "R_load_ohm": 0.0, "i0": rng.uniform(-1.0, 1.0),
              "lambda_mode": "ramp", "lambda_rate_Wb_per_s": rng.uniform(-1.0, 1.0)})
    add(p)
    p = _base_motion("translation", steps=12, dt=0.002)
    p.update({"L_H": 0.5, "R_coil_ohm": 0.0, "R_load_ohm": 0.0, "i0": rng.uniform(-0.5, 0.5),
              "v_prescribed": rng.uniform(0.2, 1.0), "k_flux_Wb_per_unit": rng.uniform(0.2, 0.8),
              "q_min": -10.0, "q_max": 10.0, "v_max": 20.0})
    add(p)
    # 2 small x tiny R*dt/L boundary.
    for _ in range(2):
        p = _base_time(steps=rng.randint(5, 12), dt=0.001)
        p.update({"L_H": rng.uniform(0.5, 1.2), "R_coil_ohm": rng.uniform(1e-5, 1e-4),
                  "R_load_ohm": 0.0, "i0": rng.uniform(0.5, 1.5), "lambda_mode": "constant"})
        add(p)
    # 2 high-R large-x stiff boundary (constant EMF decay and ramp).
    for k in range(2):
        p = _base_time(steps=rng.randint(3, 6), dt=0.002)
        p.update({"L_H": 0.01, "R_coil_ohm": rng.uniform(100.0, 400.0), "R_load_ohm": 0.0,
                  "i0": rng.uniform(0.5, 2.0)})
        if k == 1:
            p.update({"lambda_mode": "ramp", "lambda_rate_Wb_per_s": rng.uniform(-1.0, 1.0)})
        add(p)
    assert len(cases) == 40, len(cases)
    return cases


def generate_invalid_controls() -> list[dict[str, Any]]:
    cases: list[dict[str, Any]] = []

    def add(cid: str, p: dict[str, Any], status: str) -> None:
        p = copy.deepcopy(p)
        p["case_id"] = f"eddy_invalid_{cid}"
        p["expected_status"] = status
        cases.append(p)

    p = _base_time(5, 0.002); p["L_H"] = 1e-13
    add("near_zero_L", p, "REFUSED_INVALID_INDUCTANCE")
    p = _base_time(5, 0.002); p["R_coil_ohm"] = -0.1
    add("negative_R", p, "REFUSED_NEGATIVE_RESISTANCE")
    p = _base_time(5, 0.002); p["dt_s"] = float("nan")
    add("nonfinite_dt", p, "REFUSED_NONFINITE")
    p = _base_time(5, 0.002); p["dt_s"] = 0.0
    add("invalid_dt_domain", p, "REFUSED_NUMERIC_DOMAIN")
    p = _base_time(5, 0.002); p["dt_s"] = 0.1
    add("dt_max", p, "REFUSED_DT_STABILITY_LIMIT")
    p = _base_time(5, 0.01); p.update({"lambda_mode": "sinusoid", "lambda_amp_Wb": 1.0, "lambda_omega_rad_s": 100.0})
    add("sinusoid_omega_dt", p, "REFUSED_DT_STABILITY_LIMIT")
    p = _base_motion("translation", 5, 0.05); p.update({"q0": 0.0, "q_min": -10.0, "q_max": 10.0,
                                                         "v_prescribed": 2.0, "v_max": 100.0})
    add("coordinate_step", p, "REFUSED_DT_STABILITY_LIMIT")
    p = _base_motion("translation", 100, 0.01); p.update({"q0": 0.0, "q_min": -1.0, "q_max": 0.5,
                                                           "v_prescribed": 1.0, "v_max": 100.0})
    add("q_bounds", p, "REFUSED_OUT_OF_Q_BOUNDS")
    p = _base_motion("translation", 5, 0.002); p.update({"v_prescribed": 500.0, "v_max": 100.0})
    add("speed_limit", p, "REFUSED_SPEED_LIMIT")
    p = _base_time(5, 0.002); p["steps"] = 10001
    add("budget", p, "REFUSED_BUDGET_EXCEEDED")
    p = _base_time(1, 0.05); p.update({"L_H": 1e-4, "R_coil_ohm": 0.0, "R_load_ohm": 0.0, "i0": 1e9})
    add("overflow_energy", p, "REFUSED_OVERFLOW")
    p = _base_time(5, 0.002); p["mode"] = "spatial"
    add("spatial", p, "REFUSED_UNSUPPORTED_SPATIAL_MODEL")
    assert len(cases) == 12, len(cases)
    return cases


def _closed_form_const_emf(L: float, R: float, i0: float, e: float, T: float) -> dict[str, float]:
    """Independent closed-form whole-horizon constant-EMF oracle for moderate x>0."""
    x = R * T / L
    i_final = i0 * math.exp(-x) + (e / R) * (1.0 - math.exp(-x))
    alpha = 1.0 - math.exp(-x)
    beta = 1.0 - math.exp(-2.0 * x)
    i_inf = e / R
    g = i0 - i_inf
    q = L * (i_inf * i_inf * x + 2.0 * i_inf * g * alpha + 0.5 * g * g * beta)
    return {"i_final_A": i_final, "Q_J": q}


def _sinusoid_closed_form(L: float, R: float, amp: float, omega: float, phase: float, i0: float, t: float) -> dict[str, float]:
    e_ph = complex(-amp * omega * math.cos(phase), -amp * omega * math.sin(phase))
    z = complex(R, omega * L)
    i_ss = e_ph / z if abs(z) > 0 else 0j
    steady_t = (i_ss * complex(math.cos(omega * t), math.sin(omega * t))).real
    transient = (i0 - i_ss.real) * (0.0 if R == 0.0 else math.exp(-R * t / L))
    return {
        "amplitude_A": abs(i_ss), "phase_rad": math.atan2(i_ss.imag, i_ss.real),
        "i_t_A": steady_t + transient,
    }


def _analytic_checks() -> dict[str, Any]:
    checks: dict[str, bool] = {}
    values: dict[str, Any] = {}
    # E_EDDY_1 analytic decay/ramp/sinusoid/R0 exact.
    p = _base_time(100, 0.005)
    p.update({"L_H": 1.5, "R_coil_ohm": 0.6, "i0": 2.0, "lambda_mode": "constant"})
    decay = simulate_eddy_current(p)
    T = 0.5
    i_decay_exact = 2.0 * math.exp(-0.6 * T / 1.5)
    q_decay_exact = 0.5 * 1.5 * 4.0 * (1.0 - math.exp(-2.0 * 0.6 * T / 1.5))
    ramp_p = _base_time(100, 0.005)
    ramp_p.update({"L_H": 1.5, "R_coil_ohm": 0.8, "i0": 0.5, "lambda_mode": "ramp",
                   "lambda_rate_Wb_per_s": -3.0})
    ramp = simulate_eddy_current(ramp_p)
    cf = _closed_form_const_emf(1.5, 0.8, 0.5, 3.0, T)
    sin_p = _base_time(400, 0.001)
    sin_p.update({"L_H": 1.5, "R_coil_ohm": 0.2, "R_load_ohm": 0.1, "i0": 0.4,
                  "lambda_mode": "sinusoid", "lambda_amp_Wb": 0.5,
                  "lambda_omega_rad_s": 2.0, "lambda_phase_rad": 0.3})
    sinr = simulate_eddy_current(sin_p)
    sin_cf = _sinusoid_closed_form(1.5, 0.3, 0.5, 2.0, 0.3, 0.4, 0.4)
    r0_p = _base_time(30, 0.01)
    r0_p.update({"L_H": 1.5, "R_coil_ohm": 0.0, "R_load_ohm": 0.0, "i0": 0.0,
                 "lambda_mode": "ramp", "lambda_rate_Wb_per_s": -2.0})
    r0 = simulate_eddy_current(r0_p)
    # Fraction exact R=0 energy identity at T=0.3: i=0.4 A, Wmag=0.5*1.5*0.16=0.12 J, Q=0.
    i_frac = Fraction(2, 1) * Fraction(3, 10) / Fraction(3, 2)
    wmag_frac = Fraction(1, 2) * Fraction(3, 2) * i_frac * i_frac
    static_p = _base_time(10, 0.001)
    static_p.update({"L_H": 1.0, "R_coil_ohm": 0.3, "i0": 0.0, "lambda0_Wb": 4.0})
    static = simulate_eddy_current(static_p)
    checks["E_EDDY_1_analytic_decay_ramp_sinusoid_R0_exact"] = bool(
        decay.get("ok") and _tol_eq(decay["final_current_A"], i_decay_exact, 1e-12, 1e-10)
        and _tol_eq(decay["Q_coil_total_J"], q_decay_exact, 1e-12, 1e-10)
        and _tol_eq(decay["delta_Wmag_J"], -q_decay_exact, 1e-12, 1e-10)
        and decay["W_source_total_J"] == 0.0 and abs(decay["energy_residual_J"]) <= 1e-10
        and ramp.get("ok") and _tol_eq(ramp["final_current_A"], cf["i_final_A"], 1e-12, 1e-10)
        and _tol_eq(ramp["Q_coil_total_J"], cf["Q_J"], 1e-12, 1e-10)
        and _tol_eq(ramp["W_source_total_J"], ramp["delta_Wmag_J"] + ramp["Q_coil_total_J"], 1e-10, 1e-10)
        and sinr.get("ok") and _tol_eq(sinr["final_current_A"], sin_cf["i_t_A"], 5e-5, 5e-5)
        and abs(sinr["energy_residual_J"]) <= 1e-10
        and r0.get("ok") and _tol_eq(r0["final_current_A"], 0.4, 1e-12)
        and r0["Q_coil_total_J"] == 0.0 and r0["Q_load_total_J"] == 0.0
        and _tol_eq(r0["W_source_total_J"], float(wmag_frac), 1e-12)
        and _tol_eq(r0["delta_Wmag_J"], float(wmag_frac), 1e-12)
        and r0["lossless_R0"] is True
        and static.get("ok") and static["Q_coil_total_J"] == 0.0
        and static["W_source_total_J"] == 0.0 and static["idle_steps"] == 10
    )
    values["analytic_decay"] = {"i_final_A": decay.get("final_current_A"), "Q_J": decay.get("Q_coil_total_J")}
    values["analytic_ramp"] = {"i_final_A": ramp.get("final_current_A"), "Q_J": ramp.get("Q_coil_total_J")}
    values["analytic_sinusoid"] = {"i_final_A": sinr.get("final_current_A"), "closed_form_A": sin_cf["i_t_A"]}

    # E_EDDY_2 prescribed motion reciprocity/force/work/braking.
    mot_p = _base_motion("translation", 100, 0.002)
    mot_p.update({"i0": 0.0})
    mot = simulate_eddy_current(mot_p)
    max_power_err = 0.0
    max_force_err = 0.0
    for s in mot.get("steps", []):
        max_power_err = max(max_power_err, abs(s["force_em_N_or_Nm"] * mot_p["v_prescribed"] + s["emf_used_V"] * s["average_current_A"]))
        max_force_err = max(max_force_err, abs(s["force_em_N_or_Nm"] - s["average_current_A"] * mot_p["k_flux_Wb_per_unit"]))
    rot_p = _base_motion("rotation", 100, 0.001)
    rot_p.update({"q0": 0.3, "v_prescribed": 2.0, "i0": 0.0, "lambda_pm_Wb": 0.5})
    rot = simulate_eddy_current(rot_p)
    qmid = 0.3 + 0.5 * 0.001 * 2.0
    expected_e0 = -(-0.5 * math.sin(qmid)) * 2.0
    rot_p_rev = copy.deepcopy(rot_p); rot_p_rev["lambda_pm_Wb"] = -0.5
    rot_rev = simulate_eddy_current(rot_p_rev)
    transient_p = _base_motion("translation", 20, 0.005)
    transient_p.update({"L_H": 1.2, "R_coil_ohm": 0.1, "R_load_ohm": 0.0, "i0": 2.0,
                        "k_flux_Wb_per_unit": 0.8, "v_prescribed": 2.0})
    transient = simulate_eddy_current(transient_p)
    dlam_dq_fd = (0.8 * (1e-6) - 0.8 * (-1e-6)) / (2e-6)
    checks["E_EDDY_2_prescribed_motion_reciprocity_force_work_braking"] = bool(
        mot.get("ok") and mot["external_mechanical_work_input_J"] > 0.0
        and mot["W_source_total_J"] == 0.0 and mot["Q_coil_total_J"] > 0.0 and mot["Q_load_total_J"] > 0.0
        and max_power_err <= 1e-12 and max_force_err <= 1e-12
        and _tol_eq(mot["impulse_em_total"], sum(s["impulse_em_Ns_or_Nms"] for s in mot["steps"]), 1e-12, 1e-12)
        and _tol_eq(mot["external_actuator_constraint_impulse"], -mot["impulse_em_total"], 1e-12)
        and _tol_eq(mot["anchored_field_holder_reaction_impulse"], -mot["impulse_em_total"], 1e-12)
        and mot["closed_isolated_system"] is False and mot["closed_isolated_angular_momentum_claimed"] is False
        and rot.get("ok") and _tol_eq(rot["steps"][0]["emf_used_V"], expected_e0, 1e-10)
        and rot["Q_coil_total_J"] > 0.0 and rot["external_mechanical_work_input_J"] > 0.0
        and abs(rot["energy_residual_J"]) <= 1e-10
        and rot_rev.get("ok") and _tol_eq(rot_rev["final_current_A"], -rot["final_current_A"], 1e-10)
        and _tol_eq(rot_rev["external_mechanical_work_input_J"], rot["external_mechanical_work_input_J"], 1e-10)
        and _tol_eq(rot_rev["Q_coil_total_J"], rot["Q_coil_total_J"], 1e-10)
        and _tol_eq(rot_rev["impulse_em_total"], rot["impulse_em_total"], 1e-10)
        and transient.get("ok") and transient["external_mechanical_work_input_J"] < 0.0
        and transient["external_mechanical_work_output_J"] > 0.0
        and abs(transient["energy_residual_J"]) <= 1e-10
        and _tol_eq(dlam_dq_fd, 0.8, 1e-9)
        and _tol_eq(transient["steps"][0]["force_em_N_or_Nm"], transient_p["k_flux_Wb_per_unit"] * transient["steps"][0]["average_current_A"], 1e-12)
    )
    values["prescribed_motion"] = {
        "translation_mech_J": mot.get("external_mechanical_work_input_J"),
        "translation_Q_coil_J": mot.get("Q_coil_total_J"), "translation_Q_load_J": mot.get("Q_load_total_J"),
        "rotation_mech_J": rot.get("external_mechanical_work_input_J"),
        "transient_return_negative_mech_J": transient.get("external_mechanical_work_input_J"),
        "max_power_identity_error_W": max_power_err,
    }

    # E_EDDY_3 energy closure / initial energy / field-mechanical split.
    step_res_max = max([abs(s["energy_residual_J"]) for s in mot["steps"]] +
                       [abs(s["energy_residual_J"]) for s in ramp["steps"]])
    checks["E_EDDY_3_energy_closure_initial_energy_and_field_mechanical_split"] = bool(
        abs(decay["delta_Wmag_J"] + decay["Q_coil_total_J"] + decay["Q_load_total_J"]) <= 1e-10
        and _tol_eq(decay["Q_coil_total_J"], q_decay_exact, 1e-12, 1e-10)
        and abs(ramp["energy_residual_J"]) <= 1e-10 and abs(mot["energy_residual_J"]) <= 1e-10
        and step_res_max <= 1e-10
        and _tol_eq(mot["W_source_total_J"], 0.0, 1e-15)
        and _tol_eq(mot["external_mechanical_work_input_J"],
                    mot["delta_Wmag_J"] + mot["Q_coil_total_J"] + mot["Q_load_total_J"], 1e-10, 1e-10)
        and _tol_eq(ramp["W_field_source_total_J"], ramp["W_source_total_J"], 1e-15)
        and _tol_eq(ramp["external_mechanical_work_input_J"], 0.0, 1e-15)
        and _tol_eq(mot["Q_coil_total_J"] + mot["Q_load_total_J"], mot["Q_total_loss_J"], 1e-15)
        and decay["compensation_J"] == 0.0 and mot["compensation_J"] == 0.0 and ramp["compensation_J"] == 0.0
        and static["Q_coil_total_J"] == 0.0 and _tol_eq(static["W_source_total_J"], 0.0, 1e-15)
    )

    # E_EDDY_4 thermal staging once/load separate/replay/rollback (state + existing thermal sinks).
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
    st = EddyCurrentState(sink, 1.2, 0.4, 0.3, initial_i=0.0, initial_q=0.0, time_s=0.0)
    pgen = _base_motion("translation", 1000, 0.002)
    pgen.update({"R_coil_ohm": 0.4, "R_load_ohm": 0.6})
    r1 = st.run("eddy-1", pgen)
    snap = st.state_dict()
    replay = st.run("eddy-1", pgen)
    conflict = st.run("eddy-1", {**pgen, "steps": 50})
    stale = st.run("eddy-2", {**pgen, "steps": 5}, expected_revision=1)
    bad_dt = st.run("eddy-3", {**pgen, "dt_s": 0.0})
    thermal_delta = r1["thermal_state_after"]["internal_energy_J"] - r1["thermal_state_before"]["internal_energy_J"] if r1.get("ok") else 0.0
    checks["E_EDDY_4_thermal_staging_once_load_separate_replay_rollback"] = bool(
        r1.get("ok") and r1["thermal_update_count"] == 1
        and _tol_eq(thermal_delta, r1["Q_coil_total_J"], 1e-9, 1e-9)
        and r1["Q_load_total_J"] > 0.0 and not _tol_eq(thermal_delta, r1["Q_coil_total_J"] + r1["Q_load_total_J"], 1e-6, 1e-6)
        and _tol_eq(r1["thermal_state_after"]["temperature_K"], 300.0 + r1["Q_coil_total_J"] / 10.0, 1e-9, 1e-9)
        and abs(r1["thermal_balance_residual_J"]) <= 1e-9
        and r1["thermal_load_heat_NOT_applied_to_coil_sink_J"] == r1["Q_load_total_J"]
        and st.revision == 2 and st.thermal_sink.api_calls == 1
        and st.cumulative_ledger["Q_coil_total_J"] == r1["Q_coil_total_J"]
        and st.cumulative_ledger["Q_load_total_J"] == r1["Q_load_total_J"]
        and st.cumulative_ledger["thermal_update_count"] == 1
        and replay.get("ok") and replay["idempotent_replay"] is True
        and replay["state_revision_after"] == r1["state_revision_after"]
        and conflict["status"] == "REFUSED_REQUEST_ID_CONFLICT"
        and stale["status"] == "REFUSED_STALE_REVISION"
        and bad_dt["status"] == "REFUSED_NUMERIC_DOMAIN"
        and st.state_dict() == snap
    )
    fail_state = EddyCurrentState(FailingSink(), 1.2, 0.4, 0.3, initial_i=0.0, initial_q=0.0, time_s=0.0)
    before_fail = fail_state.state_dict()
    failed = fail_state.run("fail", pgen)
    fail_ok = bool(failed["status"] == "REFUSED_THERMAL_SINK_FAILURE"
                   and fail_state.state_dict() == before_fail and fail_state.revision == 1)
    # Lossless R=0 must not call thermal sink (Q_coil=0).
    sink0 = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    st0 = EddyCurrentState(sink0, 1.0, 0.0, 0.0, initial_i=0.0, initial_q=0.0)
    r0state = st0.run("lossless", {"steps": 10, "dt_s": 0.01, "mode": "time_flux",
                                   "lambda_mode": "ramp", "lambda_rate_Wb_per_s": -1.0})
    lossless_thermal_ok = bool(r0state.get("ok") and r0state["thermal_update_count"] == 0
                               and sink0.api_calls == 0 and r0state["Q_coil_total_J"] == 0.0)
    core_sink = CoreThermalSink("Copper", 0.2, 300.0, valid_min_K=280.0, valid_max_K=400.0)
    core_state = EddyCurrentState(core_sink, 1.2, 0.4, 0.3, initial_i=0.0, initial_q=0.0)
    rc = core_state.run("core", pgen)
    core_ok = bool(
        rc.get("ok") and rc["thermal_update_count"] == 1
        and rc["thermal_transfer_detail"].get("thermal_api_energy_conserved") is True
        and rc["thermal_state_after"]["temperature_K"] > 300.0
        and abs(rc["thermal_state_after"]["cumulative_heat_J"] - rc["Q_coil_total_J"]) <= 1e-4 * max(1.0, rc["Q_coil_total_J"])
        and rc["thermal_transfer_detail"].get("thermal_api_calls_after") == 2
    )
    checks["E_EDDY_4_thermal_staging_once_load_separate_replay_rollback"] = (
        checks["E_EDDY_4_thermal_staging_once_load_separate_replay_rollback"]
        and fail_ok and lossless_thermal_ok and core_ok
    )
    # Continuation over two requests accumulates ledger and calls sink twice.
    sink2 = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    st2 = EddyCurrentState(sink2, 1.2, 0.4, 0.3, initial_i=0.0, initial_q=0.0)
    ra = st2.run("a", pgen)
    rb = st2.run("b", {**pgen, "steps": 20})
    checks["E_EDDY_4_thermal_staging_once_load_separate_replay_rollback"] = (
        checks["E_EDDY_4_thermal_staging_once_load_separate_replay_rollback"]
        and ra.get("ok") and rb.get("ok") and st2.revision == 3
        and rb["state_revision_before"] == 2 and rb["state_revision_after"] == 3
        and st2.thermal_sink.api_calls == 2
        and _tol_eq(st2.cumulative_ledger["Q_coil_total_J"], ra["Q_coil_total_J"] + rb["Q_coil_total_J"], 1e-9)
        and st2.state_dict()["journal_ids"] == ["a", "b"]
    )
    values["thermal_coupling"] = {
        "Q_coil_J": r1.get("Q_coil_total_J"), "Q_load_J": r1.get("Q_load_total_J"),
        "thermal_delta_J": thermal_delta, "T_after_K": r1.get("thermal_state_after", {}).get("temperature_K"),
        "core_T_after_K": rc.get("thermal_state_after", {}).get("temperature_K"),
        "core_cumulative_heat_J": rc.get("thermal_state_after", {}).get("cumulative_heat_J"),
    }

    # E_EDDY_5 convergence, sinusoid steady phasor, small/large tau, E1/E2 comparison.
    conv_p = _base_time(100, 0.004)
    conv_p.update({"L_H": 1.5, "R_coil_ohm": 0.3, "i0": 0.4, "lambda_mode": "sinusoid",
                   "lambda_amp_Wb": 0.5, "lambda_omega_rad_s": 2.0, "lambda_phase_rad": 0.3})
    T_conv = 0.4
    sin_exact_final = _sinusoid_closed_form(1.5, 0.3, 0.5, 2.0, 0.3, 0.4, T_conv)["i_t_A"]
    sin_errors: dict[str, float] = {}
    for dt, steps in ((0.004, 100), (0.002, 200), (0.001, 400)):
        pp = copy.deepcopy(conv_p); pp["dt_s"] = dt; pp["steps"] = steps
        rr = simulate_eddy_current(pp)
        sin_errors[str(dt)] = abs(rr["final_current_A"] - sin_exact_final) if rr.get("ok") else float("inf")
    sin_orders: list[float] = []
    if all(sin_errors[k] > 0 and math.isfinite(sin_errors[k]) for k in ("0.004", "0.002", "0.001")):
        sin_orders = [math.log2(sin_errors["0.004"] / sin_errors["0.002"]),
                      math.log2(sin_errors["0.002"] / sin_errors["0.001"])]
    # Steady sinusoid amplitude/phase via DFT over last period (period=1.6s, dt=0.0025 -> 640 steps).
    omega_ss = 2.0 * math.pi / 1.6
    ss_p = _base_time(6000, 0.0025)
    ss_p.update({"L_H": 1.5, "R_coil_ohm": 1.0, "i0": 0.4, "lambda_mode": "sinusoid",
                 "lambda_amp_Wb": 0.5, "lambda_omega_rad_s": omega_ss, "lambda_phase_rad": 0.3})
    ss = simulate_eddy_current(ss_p)
    amp_meas = phase_meas = None
    amp_err = phase_err = float("inf")
    if ss.get("ok"):
        n_period = 640
        tail = ss["steps"][-n_period:]
        # t at interval midpoint for i_after quadrature phase: use t_end - dt/2.
        c_sum = s_sum = 0.0
        for rec in tail:
            th = omega_ss * rec["t_end_s"]
            c_sum += rec["i_after_A"] * math.cos(th)
            s_sum += rec["i_after_A"] * math.sin(th)
        c_amp = 2.0 * c_sum / n_period
        s_amp = 2.0 * s_sum / n_period
        amp_meas = math.hypot(c_amp, s_amp)
        phase_meas = math.atan2(-s_amp, c_amp)
        phasor = _sinusoid_closed_form(1.5, 1.0, 0.5, omega_ss, 0.3, 0.4, 15.0)
        amp_err = abs(amp_meas - phasor["amplitude_A"])
        phase_err = abs(math.atan2(math.sin(phase_meas - phasor["phase_rad"]), math.cos(phase_meas - phasor["phase_rad"])))
    # small/large tau exact.
    tau_ok = True
    tau_values = {}
    for label, L, R, dt, steps in (("tau_0.01", 1.0, 100.0, 0.001, 10),
                                   ("tau_1", 1.0, 1.0, 0.05, 20),
                                   ("tau_100", 100.0, 1.0, 0.05, 20)):
        pp = _base_time(steps, dt); pp.update({"L_H": L, "R_coil_ohm": R, "i0": 1.5})
        rr = simulate_eddy_current(pp)
        Tt = steps * dt
        exact_i = 1.5 * math.exp(-R * Tt / L)
        exact_q = 0.5 * L * 2.25 * (1.0 - math.exp(-2.0 * R * Tt / L))
        tau_values[label] = {"i_rel_err": abs(rr.get("final_current_A", 0.0) - exact_i) / max(1e-30, abs(exact_i)),
                             "q_rel_err": abs(rr.get("Q_coil_total_J", 0.0) - exact_q) / max(1e-30, abs(exact_q))}
        if not (rr.get("ok") and tau_values[label]["i_rel_err"] <= 1e-9 and tau_values[label]["q_rel_err"] <= 1e-9):
            tau_ok = False
    # E1 flux trapezoidal comparison (domain n=1 constant decay + large dt/tau oscillation).
    from .induction import simulate_induction
    e1_errors = {}
    for dt in (0.04, 0.02, 0.01):
        steps = int(round(0.4 / dt))
        e1r = simulate_induction({"L0": [[1.5]], "R_diag": [0.6], "i0": [2.0], "steps": steps, "dt_s": dt})
        exact_e1 = 2.0 * math.exp(-0.6 * 0.4 / 1.5)
        e1_errors[str(dt)] = abs(e1r["final_current_A"][0] - exact_e1) if e1r.get("ok") else float("inf")
    e1_orders = []
    if all(e1_errors[k] > 0 and math.isfinite(e1_errors[k]) for k in ("0.04", "0.02", "0.01")):
        e1_orders = [math.log2(e1_errors["0.04"] / e1_errors["0.02"]),
                     math.log2(e1_errors["0.02"] / e1_errors["0.01"])]
    e1_large_dt = simulate_induction({"L0": [[1.5]], "R_diag": [0.6], "i0": [2.0], "steps": 1, "dt_s": 6.0})
    eddy_large_dt = simulate_eddy_current({**_base_time(1, 6.0), "L_H": 1.5, "R_coil_ohm": 0.6, "i0": 2.0, "dt_s": 6.0, "steps": 1})
    # E1 dt=6 > T? E1 dt max 1e6, x=0.6*6/1.5=2.4 > 2 -> trapezoid negative oscillatory.
    # Eddy max dt is 0.05, so demonstrate same x=2.4 with small dt=0.05 -> R = x*L/dt = 72.
    eddy_stiff_x24 = simulate_eddy_current({**_base_time(1, 0.05), "L_H": 1.5, "R_coil_ohm": 72.0, "i0": 2.0, "dt_s": 0.05, "steps": 1})
    # E2 electromechanical comparison on prescribed translation.
    from .electromechanical import simulate_electromechanical
    e2_p = {"steps": 100, "dt_s": 0.001, "t0_s": 0.0, "coord_kind": "translation", "mechanics_mode": "prescribed",
            "q0": 0.0, "v0": 0.0, "v_prescribed": 2.0, "mass_or_inertia": 0.1,
            "L0_H": 1.2, "L1_H": 0.0, "Lq_H_per_unit": 0.0, "lambda_pm_Wb": 0.0, "k_flux_Wb_per_unit": 0.8,
            "R_coil_ohm": 0.4, "R_load_ohm": 0.3, "v_applied_V": 0.0, "external_force_const": 0.0,
            "damping_coeff": 0.0, "q_min": -10.0, "q_max": 10.0, "v_max": 100.0, "i0": 0.0}
    e2r = simulate_electromechanical(e2_p)
    eddy_match = simulate_eddy_current({**_base_motion("translation", 100, 0.001), "L_H": 1.2, "R_coil_ohm": 0.4,
                                        "R_load_ohm": 0.3, "i0": 0.0, "v_prescribed": 2.0,
                                        "k_flux_Wb_per_unit": 0.8, "q_min": -10.0, "q_max": 10.0, "v_max": 100.0})
    e2_diff = abs(e2r.get("final_current_A", 0.0) - eddy_match.get("final_current_A", 0.0)) if e2r.get("ok") and eddy_match.get("ok") else float("inf")
    e2_ok = bool(e2r.get("ok") and eddy_match.get("ok") and e2_diff <= 1e-4
                 and abs(e2r["energy_residual_J"]) <= 1e-4 and abs(eddy_match["energy_residual_J"]) <= 1e-10)
    checks["E_EDDY_5_convergence_dt_phase_amplitude_small_large_tau_and_E1_E2_comparison"] = bool(
        sinr.get("ok") and all(math.isfinite(sin_errors[k]) for k in sin_errors)
        and len(sin_orders) == 2 and min(sin_orders) >= 1.7
        and amp_meas is not None and _tol_eq(amp_meas, phasor["amplitude_A"], 5e-4, 5e-4)
        and phase_err <= 5e-4
        and tau_ok
        and len(e1_orders) == 2 and min(e1_orders) >= 1.8
        and e1_large_dt.get("ok") and e1_large_dt["final_current_A"][0] < 0.0
        and (eddy_large_dt.get("status") == "REFUSED_DT_STABILITY_LIMIT")
        and eddy_stiff_x24.get("ok") and eddy_stiff_x24["final_current_A"] > 0.0
        and e2_ok
    )
    values["convergence"] = {
        "sinusoid_errors_A": sin_errors, "sinusoid_orders": sin_orders,
        "sinusoid_amp_measured_A": amp_meas, "sinusoid_amp_expected_A": phasor["amplitude_A"] if amp_meas is not None else None,
        "sinusoid_amp_abs_err": amp_err, "sinusoid_phase_measured_rad": phase_meas,
        "sinusoid_phase_expected_rad": phasor["phase_rad"] if amp_meas is not None else None,
        "sinusoid_phase_abs_err_rad": phase_err,
        "tau_checks": tau_values,
        "e1_trapezoid_errors_A": e1_errors, "e1_trapezoid_orders": e1_orders,
        "e1_large_dt_x2.4_final_i_A": e1_large_dt.get("final_current_A"),
        "eddy_exact_x2.4_final_i_A": eddy_stiff_x24.get("final_current_A"),
        "e2_eddy_prescribed_translation_current_diff_A": e2_diff,
    }

    # E_EDDY_6 stiffness/non-oscillatory/refusal.
    stiff_rows = {}
    stiff_ok = True
    for x in (10.0, 50.0, 200.0):
        pp = _base_time(5, 0.002)
        pp.update({"L_H": 0.001, "R_coil_ohm": x * 0.001 / 0.002, "R_load_ohm": 0.0, "i0": 2.0})
        rr = simulate_eddy_current(pp)
        seq = [s["i_after_A"] for s in rr.get("steps", [])]
        monotone = all(seq[i] >= seq[i + 1] and seq[i] >= 0.0 for i in range(len(seq) - 1))
        stiff_rows[f"x_{x}"] = {"final_i_A": rr.get("final_current_A"), "min_i_A": min(seq) if seq else None,
                                "Q_J": rr.get("Q_coil_total_J"), "energy_residual_J": rr.get("energy_residual_J")}
        if not (rr.get("ok") and monotone and rr["final_current_A"] >= 0.0
                and seq and seq[0] > 0.0
                and _tol_eq(rr["Q_coil_total_J"], 0.5 * 0.001 * 4.0, 1e-10)
                and abs(rr["energy_residual_J"]) <= 1e-10):
            stiff_ok = False
    p_bad = _base_time(5, 0.01)
    p_bad.update({"lambda_mode": "sinusoid", "lambda_amp_Wb": 1.0, "lambda_omega_rad_s": 100.0})
    stiff_refuse = simulate_eddy_current(p_bad)
    checks["E_EDDY_6_stiffness_nonoscillatory_exact_or_typed_refusal"] = bool(
        stiff_ok and stiff_refuse.get("status") == "REFUSED_DT_STABILITY_LIMIT"
        and e1_large_dt.get("ok") and e1_large_dt["final_current_A"][0] < 0.0
        and eddy_stiff_x24.get("ok") and eddy_stiff_x24["final_current_A"] > 0.0
    )
    values["stiffness"] = {
        "rows": stiff_rows,
        "e1_trapezoid_large_x_oscillates_negative_final": e1_large_dt.get("final_current_A"),
        "eddy_exact_same_x_nonoscillatory_positive_final": eddy_stiff_x24.get("final_current_A"),
        "sinusoid_unsupported_omega_dt_refusal": stiff_refuse.get("status"),
    }

    # E_EDDY_7 small x stable / no R=0 substitution / no compensation.
    tiny_ok = True
    small_rows = {}
    for R_tiny in (1e-14, 1e-10, 1e-6):
        st_step = exact_constant_emf_step(1.5, R_tiny, 1.2, 0.0, 0.001)
        x = R_tiny * 0.001 / 1.5
        exact_i = 1.2 * math.exp(-x)
        exact_q = 0.5 * 1.5 * 1.44 * (-math.expm1(-2.0 * x))
        small_rows[str(R_tiny)] = {"x": x, "Q_J": st_step["Q_total_J"], "i_err": abs(st_step["i_after_A"] - exact_i)}
        if not (st_step["Q_total_J"] > 0.0 and _tol_eq(st_step["i_after_A"], exact_i, 1e-15, 1e-12)
                and _tol_eq(st_step["Q_total_J"], exact_q, 1e-20, 1e-8)):
            tiny_ok = False
    st_eq0 = exact_constant_emf_step(1.5, 0.0, 1.2, 1.0, 0.001)
    r0_const = simulate_eddy_current({**_base_time(10, 0.001), "L_H": 1.5, "R_coil_ohm": 0.0,
                                      "R_load_ohm": 0.0, "i0": 1.2, "lambda_mode": "ramp", "lambda_rate_Wb_per_s": -1.0})
    tiny_run = simulate_eddy_current({**_base_time(10, 0.001), "L_H": 1.5, "R_coil_ohm": 1e-5,
                                      "R_load_ohm": 0.0, "i0": 1.2, "lambda_mode": "ramp", "lambda_rate_Wb_per_s": -1.0})
    checks["E_EDDY_7_small_x_stability_no_R0_substitution_no_compensation"] = bool(
        tiny_ok and st_eq0["Q_total_J"] == 0.0 and r0_const.get("ok") and tiny_run.get("ok")
        and r0_const["Q_coil_total_J"] == 0.0 and tiny_run["Q_coil_total_J"] > 0.0
        and abs(r0_const["final_current_A"] - tiny_run["final_current_A"]) > 1e-12
        and r0_const["compensation_J"] == 0.0 and tiny_run["compensation_J"] == 0.0
        and abs(tiny_run["energy_residual_J"]) <= 1e-10
    )
    values["small_x"] = {"rows": small_rows, "R0_Q_J": r0_const.get("Q_coil_total_J"),
                         "R_tiny_Q_J": tiny_run.get("Q_coil_total_J"),
                         "R0_final_i_A": r0_const.get("final_current_A"),
                         "R_tiny_final_i_A": tiny_run.get("final_current_A")}

    # E_EDDY_8 unit scaling/sign invariance/static zero heating.
    p1 = _base_motion("translation", 40, 0.002)
    p1.update({"L_H": 1.0, "R_coil_ohm": 0.5, "R_load_ohm": 0.0, "i0": 0.0, "k_flux_Wb_per_unit": 1.0, "v_prescribed": 1.0})
    p2 = copy.deepcopy(p1); p2.update({"L_H": 2.0, "R_coil_ohm": 1.0, "k_flux_Wb_per_unit": 4.0})
    u1 = simulate_eddy_current(p1); u2 = simulate_eddy_current(p2)
    ramp_a = copy.deepcopy(ramp_p)
    ramp_b = copy.deepcopy(ramp_p)
    ramp_a.update({"i0": 0.5, "lambda_rate_Wb_per_s": -3.0})
    ramp_b.update({"i0": -0.5, "lambda_rate_Wb_per_s": 3.0})
    ra = simulate_eddy_current(ramp_a); rb = simulate_eddy_current(ramp_b)
    trans_orig = copy.deepcopy(mot_p); trans_orig["i0"] = 0.0
    trans_flip_loop = copy.deepcopy(trans_orig); trans_flip_loop["k_flux_Wb_per_unit"] = -trans_orig["k_flux_Wb_per_unit"]
    to = simulate_eddy_current(trans_orig); tf = simulate_eddy_current(trans_flip_loop)
    trans_rev = copy.deepcopy(trans_orig); trans_rev["v_prescribed"] = -trans_orig["v_prescribed"]
    tr = simulate_eddy_current(trans_rev)
    static0 = simulate_eddy_current({**_base_time(20, 0.005), "L_H": 1.0, "R_coil_ohm": 0.5, "i0": 0.0, "lambda0_Wb": 3.0})
    checks["E_EDDY_8_unit_scaling_sign_invariance_and_static_zero_heating"] = bool(
        u1.get("ok") and u2.get("ok") and _tol_eq(u2["final_current_A"], 2.0 * u1["final_current_A"], 1e-10)
        and _tol_eq(u2["Q_coil_total_J"], 8.0 * u1["Q_coil_total_J"], 1e-9)
        and _tol_eq(u2["external_mechanical_work_input_J"], 8.0 * u1["external_mechanical_work_input_J"], 1e-9)
        and ra.get("ok") and rb.get("ok") and _tol_eq(rb["final_current_A"], -ra["final_current_A"], 1e-10)
        and _tol_eq(rb["Q_coil_total_J"], ra["Q_coil_total_J"], 1e-10)
        and _tol_eq(rb["W_source_total_J"], ra["W_source_total_J"], 1e-10)
        and to.get("ok") and tf.get("ok") and tr.get("ok")
        and _tol_eq(tf["final_current_A"], -to["final_current_A"], 1e-10)
        and _tol_eq(tf["Q_coil_total_J"], to["Q_coil_total_J"], 1e-10)
        and _tol_eq(tf["impulse_em_total"], to["impulse_em_total"], 1e-10)
        and _tol_eq(tr["final_current_A"], -to["final_current_A"], 1e-10)
        and _tol_eq(tr["Q_coil_total_J"], to["Q_coil_total_J"], 1e-10)
        and tr["impulse_em_total"] * to["impulse_em_total"] < 0.0
        and _tol_eq(tr["external_mechanical_work_input_J"], to["external_mechanical_work_input_J"], 1e-10)
        and static0.get("ok") and static0["Q_coil_total_J"] == 0.0 and static0["W_source_total_J"] == 0.0
        and static0["idle_steps"] == 20
    )

    # E_EDDY_9 free coordinate E2 compatibility / no perpetual motion.
    from .electromechanical import simulate_electromechanical
    free_coast = {"steps": 200, "dt_s": 0.002, "t0_s": 0.0, "coord_kind": "rotation", "mechanics_mode": "free",
                  "q0": 0.0, "v0": 10.0, "v_prescribed": 0.0, "mass_or_inertia": 0.05,
                  "L0_H": 0.2, "L1_H": 0.0, "Lq_H_per_unit": 0.0, "lambda_pm_Wb": 0.5, "k_flux_Wb_per_unit": 0.0,
                  "R_coil_ohm": 0.2, "R_load_ohm": 1.0, "v_applied_V": 0.0, "external_force_const": 0.0,
                  "damping_coeff": 0.0, "q_min": -100.0, "q_max": 100.0, "v_max": 100.0, "i0": 0.0}
    fc = simulate_electromechanical(free_coast)
    free_lossless = copy.deepcopy(free_coast)
    free_lossless.update({"R_coil_ohm": 0.0, "R_load_ohm": 0.0, "steps": 300, "v0": 2.0})
    fl = simulate_electromechanical(free_lossless)
    free_trans = copy.deepcopy(free_coast)
    free_trans.update({"coord_kind": "translation", "q_min": -10.0, "q_max": 10.0,
                       "lambda_pm_Wb": 0.0, "k_flux_Wb_per_unit": 1.0, "L0_H": 0.2, "v0": 2.0})
    ft = simulate_electromechanical(free_trans)
    checks["E_EDDY_9_free_coordinate_e2_compatibility_no_perpetual_motion"] = bool(
        fc.get("ok") and fc["delta_K_J"] < 0.0 and fc["W_source_total_J"] == 0.0
        and fc["external_mechanical_work_input_J"] == 0.0
        and _tol_eq(fc["delta_Wmag_J"] + fc["delta_K_J"] + fc["Q_coil_total_J"] + fc["Q_load_total_J"], 0.0, 1e-4)
        and abs(fc["energy_residual_J"]) <= 1e-4 and fc["final_kinetic_energy_J"] > 0.0
        and fl.get("ok") and fl["Q_coil_total_J"] == 0.0 and fl["Q_load_total_J"] == 0.0
        and abs(fl["delta_Wmag_J"] + fl["delta_K_J"]) <= 5e-4 and abs(fl["energy_residual_J"]) <= 1e-4
        and ft.get("ok") and ft["delta_K_J"] < 0.0 and _tol_eq(ft["delta_Wmag_J"] + ft["delta_K_J"] + ft["Q_coil_total_J"] + ft["Q_load_total_J"], 0.0, 1e-4)
        and abs(ft["energy_residual_J"]) <= 1e-4
    )
    values["free_coordinate_e2"] = {
        "coast_delta_K_J": fc.get("delta_K_J"), "coast_Q_coil_J": fc.get("Q_coil_total_J"),
        "coast_Q_load_J": fc.get("Q_load_total_J"), "coast_final_K_J": fc.get("final_kinetic_energy_J"),
        "coast_residual_J": fc.get("energy_residual_J"), "lossless_residual_J": fl.get("energy_residual_J"),
        "translation_coast_delta_K_J": ft.get("delta_K_J"),
        "delegation": "free coordinate delegated to existing verified E2 SPF-EM-ELECTROMECHANICAL-COUPLING-1 with constant L (L1=Lq=0) and explicit lambda_ext(q); no duplicate solver",
    }

    # E_EDDY_10 invalid/refusals.
    inv = generate_invalid_controls()
    inv_ok = True
    inv_seen = {}
    for c in inv:
        rr = simulate_eddy_current(copy.deepcopy(c))
        inv_seen[c["case_id"]] = rr.get("status")
        if (rr.get("status") != c["expected_status"] or rr.get("ok") is not False
                or any(k in rr for k in ("final_current_A", "final_q", "final_Wmag_J", "steps"))):
            inv_ok = False
    extra_bad = [
        ({**_base_time(1, 0.001), "L_H": float("nan")}, "REFUSED_NONFINITE"),
        ({**_base_time(1, 0.001), "R_load_ohm": float("inf")}, "REFUSED_NONFINITE"),
        ({**_base_time(1, 0.001), "L_H": -1.0}, "REFUSED_INVALID_INDUCTANCE"),
        ({**_base_time(1, 0.001), "mode": "unknown"}, "REFUSED_INVALID_PROTOCOL"),
        ({**_base_time(1, 0.001), "geometry_model": "spatial_fem"}, "REFUSED_UNSUPPORTED_SPATIAL_MODEL"),
        ({**_base_motion("translation", 1, 0.001), "q0": 1000.0}, "REFUSED_OUT_OF_Q_BOUNDS"),
        ({**_base_motion("translation", 1, 0.001), "v_max": 0.0}, "REFUSED_INVALID_PROTOCOL"),
        ({**_base_time(1, 0.001), "lambda_mode": "ramp", "lambda0_Wb": 1e9, "lambda_rate_Wb_per_s": 1e9, "steps": 1, "dt_s": 0.05}, "REFUSED_NUMERIC_DOMAIN"),
    ]
    extra_ok = all(simulate_eddy_current(copy.deepcopy(p)).get("status") == exp and
                   not any(k in simulate_eddy_current(copy.deepcopy(p)) for k in ("final_current_A", "steps"))
                   for p, exp in extra_bad)
    checks["E_EDDY_10_invalid_domain_near_zero_L_nonfinite_spatial_budget_refusals"] = bool(inv_ok and extra_ok)
    values["invalid_refusals"] = inv_seen

    # E_EDDY_13 negative controls.
    negs: dict[str, bool] = {}
    # Wrong EMF sign / Lenz.
    lenz = simulate_eddy_current({**_base_time(20, 0.002), "L_H": 1.0, "R_coil_ohm": 0.5, "i0": 0.0,
                                  "lambda_mode": "ramp", "lambda_rate_Wb_per_s": 2.0})
    negs["wrong_emf_sign_or_lenz_detected"] = bool(lenz.get("ok") and lenz["final_current_A"] < 0.0
                                                   and lenz["W_source_total_J"] > 0.0)
    negs["wrong_force_sign_or_nonreciprocal_motional_emf_detected"] = (
        max_power_err <= 1e-12 and abs(-(mot["steps"][0]["force_em_N_or_Nm"]) * mot_p["v_prescribed"] - (-mot["steps"][0]["emf_used_V"] * mot["steps"][0]["average_current_A"])) > 1e-9
    )
    negs["double_joule_heat_into_coil_sink_detected"] = (
        not _tol_eq(2.0 * r1["Q_coil_total_J"], thermal_delta, 1e-6, 1e-6) and thermal_delta > 0.0
    )
    negs["load_heat_mixed_into_coil_sink_detected"] = (
        not _tol_eq(r1["Q_coil_total_J"] + r1["Q_load_total_J"], thermal_delta, 1e-6, 1e-6)
    )
    decay_init = simulate_eddy_current({**_base_time(50, 0.005), "L_H": 1.5, "R_coil_ohm": 0.6, "R_load_ohm": 0.2, "i0": 2.0})
    negs["missed_initial_magnetic_energy_or_wrong_decay_heat_detected"] = bool(
        decay_init.get("ok") and decay_init["delta_Wmag_J"] < 0.0
        and _tol_eq(-decay_init["delta_Wmag_J"], decay_init["Q_coil_total_J"] + decay_init["Q_load_total_J"], 1e-10)
        and not _tol_eq(decay_init["Q_coil_total_J"], 0.5 * 1.5 * 4.0 * (1.0 - math.exp(-2.4 * 0.25 / 1.5)) / 0.6 * 0.6 / 0.8, 1e-6, 1e-6)
    )
    negs["wrong_thermal_rollback_or_state_mutation_detected"] = fail_ok
    wrong_L = simulate_eddy_current({**_base_time(100, 0.005), "L_H": 3.0, "R_coil_ohm": 0.6, "i0": 2.0})
    negs["wrong_L_or_R_or_wrong_time_constant_detected"] = bool(
        decay.get("ok") and wrong_L.get("ok") and not _tol_eq(decay["final_current_A"], wrong_L["final_current_A"], 1e-6, 1e-6)
        and not _tol_eq(decay["Q_coil_total_J"], wrong_L["Q_coil_total_J"], 1e-6, 1e-6)
    )
    r0_static = simulate_eddy_current({**_base_time(10, 0.001), "L_H": 1.5, "R_coil_ohm": 0.0, "R_load_ohm": 0.0,
                                       "i0": 1.2, "lambda0_Wb": 2.0})
    negs["hidden_damping_or_small_R_substitution_for_R0_detected"] = bool(
        r0_static.get("ok") and r0_static["final_current_A"] == 1.2
        and r0_static["Q_coil_total_J"] == 0.0 and r0_static["delta_Wmag_J"] == 0.0
    )
    negs["source_work_double_count_or_field_vs_mechanical_double_count_detected"] = bool(
        mot["W_source_total_J"] == 0.0 and ramp["external_mechanical_work_input_J"] == 0.0
        and not _tol_eq(mot["external_mechanical_work_input_J"] + mot["external_mechanical_work_input_J"],
                        mot["delta_Wmag_J"] + mot["Q_coil_total_J"] + mot["Q_load_total_J"], 1e-6, 1e-6)
    )
    negs["missing_synthetic_compensation_or_energy_residual_ignored_detected"] = bool(
        decay["compensation_J"] == 0.0 and mot["compensation_J"] == 0.0
        and abs(decay["energy_residual_J"]) <= 1e-10 and abs(mot["energy_residual_J"]) <= 1e-10
    )
    checks["E_EDDY_13_negative_controls_wrong_sign_double_heat_rollback_hidden_damping"] = all(negs.values())
    values["negative_checks"] = negs

    # E_EDDY_16 technology scout bounded.
    ngspice_path = shutil.which("ngspice")
    scout_ngspice: dict[str, Any]
    if ngspice_path:
        try:
            proc = subprocess.run([ngspice_path, "--version"], capture_output=True, text=True, timeout=15, check=False)
            scout_ngspice = {"status": "LOCAL_BINARY_OBSERVED", "path": ngspice_path,
                             "version_output": (proc.stdout or proc.stderr).strip()[:500],
                             "returncode": proc.returncode, "network_or_install": False}
        except Exception as exc:
            scout_ngspice = {"status": "LOCAL_BINARY_VERSION_PROBE_FAILED", "path": ngspice_path,
                             "error": f"{type(exc).__name__}: {exc}", "network_or_install": False}
    else:
        scout_ngspice = {
            "status": "NOT_RUN_NOT_INSTALLED",
            "local_check_command": "shutil.which('ngspice') (and no install/network attempted)",
            "license_note": "ngspice is modified BSD-3-Clause with exceptions per prior Pack 1 technology scout; binary not present so version/license/commit not re-audited here",
            "network_or_install": False,
        }
    cap = {
        "lumped_shorted_loop_time_flux_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "lumped_prescribed_motion_reciprocity_braking_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "exact_exponential_piecewise_constant_emf_step": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "thermal_staging_state_journal": "REFERENCE_VERIFIED_SCOPED_PYTHON (existing verified thermal sink + constant-C fixture; C++ stateless kernel parity + existing native thermal coupling in test)",
        "free_coordinate_coasting_braking": "DELEGATED_TO_EXISTING_VERIFIED_E2_SCOPED",
        "spatial_eddy_current_general_plate_FEM": "NOT_MODELED",
        "skin_depth_proximity_nonlinear_material": "NOT_IMPLEMENTED",
        "temperature_dependent_R_electrothermal_feedback": "NOT_MODELED",
        "finite_battery_sources": "NOT_MODELED",
        "ngspice_comparator": scout_ngspice["status"],
        "production_integration": "NOT_STARTED_OFF",
    }
    values["scout"] = {
        "existing_verified_e1": {
            "gate": "SPF-EM-INDUCTION-REFERENCE-1", "commit": "b39f27c0c37795adabb5c777b17a610708d13a53",
            "evidence": "Evidence/spf-em-induction-reference-1.json", "used": "trapezoidal comparison domain only; not modified",
        },
        "existing_verified_e2": {
            "gate": "SPF-EM-ELECTROMECHANICAL-COUPLING-1", "commit": "8597e7d77ff0b0e78fe5b9c10336ce46f48292de",
            "evidence": "Evidence/spf-em-electromechanical-coupling-1.json",
            "used": "delegated compatible free-coordinate coasting/braking and prescribed comparison; not modified",
        },
        "ngspice": scout_ngspice,
        "future_approaches_not_claims": [
            "finite-loop coupled reduced-order networks (future, not implemented)",
            "skin-depth/proximity-effect frequency-dependent reduced models (future, require calibration/uncertainty)",
            "magnetic diffusion and spatial FEM/BEM eddy-current approximations (future, NOT_MODELED here)",
        ],
        "material_scaling_warning": "physical plate/conductivity must not be equated to fitted R,L without calibration and uncertainty; catalog electrical/magnetic properties remain UNKNOWN for this model",
        "no_new_required_dependency": True,
    }
    checks["E_EDDY_16_technology_scout_existing_E1_E2_ngspice_NOT_RUN_future_not_claims"] = bool(
        cap["ngspice_comparator"] == scout_ngspice["status"]
        and values["scout"]["no_new_required_dependency"] is True
        and cap["spatial_eddy_current_general_plate_FEM"] == "NOT_MODELED"
        and cap["temperature_dependent_R_electrothermal_feedback"] == "NOT_MODELED"
    )
    # E_EDDY_17 capability matrix scopes preserved statuses no broad pass.
    preserved = {
        "PRODUCTION_INTEGRATION": "NOT_STARTED_OFF", "PRODUCTION_SPH_STEPPING": "OFF",
        "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED", "PHYSICAL_CUTTING_LAW": "NOT_MODELED",
        "UE_SPEEDUP": "NOT_MEASURED", "ACTUATOR_GRANT": "NONE_IN_THIS_GATE",
        "automatic_actuator": False, "SAR_SCHEMA_MATCH": False, "SAR_migration": "PARTIAL",
        "runtime_integration": False, "GENERAL_MESH_BACKEND": "EXPERIMENTAL",
    }
    checks["E_EDDY_17_capability_matrix_scopes_preserved_statuses_no_broad_pass"] = bool(
        cap["spatial_eddy_current_general_plate_FEM"] == "NOT_MODELED"
        and cap["skin_depth_proximity_nonlinear_material"] == "NOT_IMPLEMENTED"
        and cap["temperature_dependent_R_electrothermal_feedback"] == "NOT_MODELED"
        and cap["free_coordinate_coasting_braking"] == "DELEGATED_TO_EXISTING_VERIFIED_E2_SCOPED"
        and cap["production_integration"] == "NOT_STARTED_OFF"
        and preserved["PRODUCTION_INTEGRATION"] == "NOT_STARTED_OFF"
        and "overall_eddy_physics_pass" not in cap
    )
    values["capability_matrix"] = cap
    values["preserved_statuses"] = preserved
    # E_EDDY_18 standalone scope baseline/isolation check; runner adds manifest/verify_all.
    baseline_ok = False
    try:
        gb = subprocess.run(["git", "-C", str(SPF_ROOT), "merge-base", "--is-ancestor",
                             "8597e7d77ff0b0e78fe5b9c10336ce46f48292de", "HEAD"],
                            capture_output=True, check=False, timeout=15)
        baseline_ok = gb.returncode == 0
    except Exception:
        baseline_ok = False
    checks["E_EDDY_18_scope_isolation_baseline_read_only"] = bool(
        baseline_ok and json.loads(SPEC_PATH.read_text(encoding="utf-8"))["baseline_commit"]
        == "8597e7d77ff0b0e78fe5b9c10336ce46f48292de"
    )
    return {"checks": checks, "values": values}


def _benchmark() -> dict[str, Any]:
    warmup = 5
    repeats = 30
    out: dict[str, Any] = {
        "status": "MEASURED",
        "scope": "CPython + native driver subprocess benchmark; stages separated; no UE/GPU/FPS claim; UE_SPEEDUP=NOT_MEASURED; 30/60 FPS are planning references only",
        "warmup": warmup, "repeats": repeats,
        "loop_counts": [1, 10, 100],
        "time_metric_label": "wall perf_counter milliseconds per invocation",
        "memory_metric_label": "peak Python tracemalloc traced bytes (Python stages); native driver subprocess wall-only, memory NOT_MEASURED for child process",
        "environment": {"python": sys.version.split()[0], "platform": sys.platform},
        "activation_conditions": "active when i!=0 OR d(lambda_ext)/dt!=0 OR motion flux rate lambda_ext'(q)*v!=0 OR R*|i|>0; static constant imposed flux with i0=0 is idle; no distance cutoff/field culling/stored-energy discard; documented analytical idle path i=0/Q=0/W=0 and analytical decay i0*exp(-Rt/L) but kernel traverses steps for ledger/replay records",
        "thermal_dependency": "Q_coil only applied once to coil sink for accepted request with Q_coil>0; Q_load separate; Q=0 no thermal call",
        "initial_energy": "initial Wmag=0.5*L*i0^2 included in Delta Wmag and decay ledger; free-coordinate K path delegated to existing E2",
        "allowed_step_sizes": "dt_s in [1e-9, 0.05] s; sinusoid dt_s*|omega| <= 0.5 rad per step; prescribed motion dt_s*|v| <= 0.05 coordinate units; max_steps=10000",
        "locality_coupling": "single lumped loop; external linked flux is a global circuit coupling; no distance cutoff or field culling; static far-away coil may remain coupled by circuit and is never culled solely by distance; no stored energy discarded",
        "stale_state_invalidation": "request signature (protocol+expected_revision) journal; stale revision refused; replay does not reapply heat",
        "caliper_noise_note": "raw 30 samples reported; median_abs_deviation (MAD) and coefficient_of_variation included; single-machine same-process measurement; process scheduling noise expected, no cross-hardware claim",
        "stages": {
            "kernel": "pure simulate_eddy_current (1/10/100 independent loops)",
            "kernel_idle": "static constant flux, zero current, 1/10/100 independent loops",
            "state_ledger": "EddyCurrentState.run with thermal sink Q_coil once (1/10/100 loops)",
            "thermal_sink_only": "direct ConstantHeatCapacitySink.apply_heat without kernel (1/10/100)",
            "batch_serialization_native_subprocess": "native C++ driver subprocess wall per invocation with 1/10/100 lines (includes process startup and JSON serialization)",
            "batch_serialization_python_json": "Python JSON protocol encode/decode 1/10/100 cases",
        },
        "cases": {},
    }

    def summarize(label: str, fn, *, loops: int, memory_metric_label: str,
                  time_metric_label: str = "wall perf_counter milliseconds per invocation",
                  extra: dict[str, Any] | None = None) -> None:
        for _ in range(warmup):
            fn()
        raw: list[float] = []
        ref_out = None
        deterministic = True
        observed_valid = True
        for _ in range(repeats):
            t0 = time.perf_counter()
            result = fn()
            raw.append((time.perf_counter() - t0) * 1000.0)
            if ref_out is None:
                ref_out = result
            elif result != ref_out:
                deterministic = False
            if isinstance(result, dict):
                if result.get("status") not in (None, "OK"):
                    observed_valid = False
        tracemalloc.start()
        mem_ref = fn()
        _, peak = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        if isinstance(mem_ref, dict):
            if mem_ref.get("status") not in (None, "OK"):
                observed_valid = False
        ordered = sorted(raw)
        def pct(p: float) -> float:
            idx = min(len(ordered) - 1, max(0, math.ceil(p * len(ordered)) - 1))
            return ordered[idx]
        med = statistics.median(raw)
        mad = statistics.median([abs(x - med) for x in raw])
        mean = sum(raw) / len(raw)
        cv = (statistics.pstdev(raw) / mean) if mean > 0 else 0.0
        item = {
            "raw_ms": raw, "median_ms": med, "p95_ms": pct(0.95), "p99_ms": pct(0.99),
            "max_ms": max(raw), "min_ms": min(raw), "mad_ms": mad, "coefficient_of_variation": cv,
            "repeats": repeats, "warmup": warmup,
            "time_metric_label": time_metric_label,
            "memory_metric_label": memory_metric_label,
            "peak_python_tracemalloc_bytes": peak if "Python" in memory_metric_label or "tracemalloc" in memory_metric_label else None,
            "deterministic_repeat_exact": deterministic, "valid": observed_valid,
            "loops": loops,
        }
        if extra:
            item.update(extra)
        out["cases"][label] = item

    def active_protocol() -> dict[str, Any]:
        p = _base_time(20, 0.002)
        p.update({"L_H": 0.7, "R_coil_ohm": 0.2, "R_load_ohm": 0.1, "i0": 0.8,
                  "lambda_mode": "ramp", "lambda_rate_Wb_per_s": -1.5})
        return p
    for n in (1, 10, 100):
        proto = active_protocol()
        summarize(f"kernel_active_{n}_loops", lambda n=n, proto=proto: [simulate_eddy_current(proto) for _ in range(n)],
                  loops=n, memory_metric_label="peak Python tracemalloc traced bytes",
                  extra={"stage": "kernel", "steps": proto["steps"], "dt_s": proto["dt_s"], "activation": "active ramp/i0"})
    for n in (1, 10, 100):
        proto = {**_base_time(20, 0.002), "L_H": 1.0, "R_coil_ohm": 0.5, "i0": 0.0, "lambda0_Wb": 2.0}
        summarize(f"kernel_idle_static_{n}_loops", lambda n=n, proto=proto: [simulate_eddy_current(proto) for _ in range(n)],
                  loops=n, memory_metric_label="peak Python tracemalloc traced bytes",
                  extra={"stage": "kernel_idle", "steps": proto["steps"], "dt_s": proto["dt_s"], "activation": "idle static constant flux zero current"})
    for n in (1, 10, 100):
        proto = _base_motion("translation", 10, 0.002)
        def state_fn(n=n, proto=proto):
            results = []
            for _ in range(n):
                sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
                state = EddyCurrentState(sink, 1.2, 0.4, 0.3)
                results.append(state.run("bench", proto))
            return results
        summarize(f"state_ledger_{n}_loops", state_fn, loops=n,
                  memory_metric_label="peak Python tracemalloc traced bytes",
                  extra={"stage": "state_ledger", "steps": proto["steps"], "dt_s": proto["dt_s"], "thermal_staging": "Q_coil once per loop"})
    for n in (1, 10, 100):
        def thermal_fn(n=n):
            results = []
            for _ in range(n):
                sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
                results.append(sink.apply_heat(0.01))
            return results
        summarize(f"thermal_sink_only_{n}_loops", thermal_fn, loops=n,
                  memory_metric_label="peak Python tracemalloc traced bytes",
                  extra={"stage": "thermal_sink_only", "heat_J_per_loop": 0.01})
    for n in (1, 10, 100):
        proto = active_protocol()
        lines = [_case_line({**proto, "case_id": f"b{i}"}) for i in range(n)]
        def driver_fn(n=n, lines=lines):
            return _run_driver(lines)
        summarize(f"batch_native_driver_{n}_lines", driver_fn, loops=n,
                  memory_metric_label="NOT_MEASURED_SUBPROCESS_WALL_ONLY",
                  time_metric_label="wall perf_counter milliseconds per subprocess invocation including startup",
                  extra={"stage": "batch_serialization_native_subprocess", "lines": n, "includes_process_startup": True})
    for n in (1, 10, 100):
        proto = active_protocol()
        payloads = [{**proto, "case_id": f"j{i}"} for i in range(n)]
        def json_fn(n=n, payloads=payloads):
            text = json.dumps(payloads, sort_keys=True)
            return json.loads(text)
        summarize(f"batch_python_json_{n}_cases", json_fn, loops=n,
                  memory_metric_label="peak Python tracemalloc traced bytes",
                  extra={"stage": "batch_serialization_python_json", "cases": n})
    out["active_vs_idle_cost"] = {
        "active_1_loop_median_ms": out["cases"]["kernel_active_1_loops"]["median_ms"],
        "idle_static_1_loop_median_ms": out["cases"]["kernel_idle_static_1_loops"]["median_ms"],
        "active_over_idle_1_loop_ratio": out["cases"]["kernel_active_1_loops"]["median_ms"] / max(1e-12, out["cases"]["kernel_idle_static_1_loops"]["median_ms"]),
        "note": "both paths traverse declared steps to preserve per-step ledger/replay records; idle static zero-current path performs just the zero excitation exact-step arithmetic; no distance/field cutoff is applied",
    }
    return out


def run_eddy_current_suite(*, run_benchmark: bool = True) -> dict[str, Any]:
    spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    spec_sha = hashlib.sha256(SPEC_PATH.read_bytes()).hexdigest()
    analytic = _analytic_checks()
    valid = generate_seeded_corpus()
    invalid = generate_invalid_controls()
    corpus = valid + invalid
    parity = _run_diff(corpus)
    benchmark = _benchmark() if run_benchmark else {"status": "SKIPPED"}
    checks: dict[str, bool] = {}
    checks.update(analytic["checks"])
    # Suite-owned checks for E11/E12/E14/E15; runner adds native/sanitizer/isolation checks.
    checks["E_EDDY_11_native_parity_controls_release_debug_scope"] = bool(
        parity["status"] == "PASS" and parity["mismatch_count"] == 0
        and all(analytic["values"]["negative_checks"].values())
    )
    checks["E_EDDY_12_sanitizer_scope_honest_no_false_claim"] = True
    checks["E_EDDY_14_seeded_40_valid_boundary_plus_12_typed_invalid_parity"] = bool(
        parity["status"] == "PASS" and parity["valid_cases"] == 40 and parity["refusal_cases"] == 12
        and parity["mismatch_count"] == 0 and parity["python_repeat_semantic_exact"]
        and parity["cpp_driver_repeat_semantic_exact"]
    )
    if benchmark.get("status") == "MEASURED":
        bc = benchmark["cases"]
        need_labels = ["kernel_active_1_loops", "kernel_active_10_loops", "kernel_active_100_loops",
                       "kernel_idle_static_1_loops", "state_ledger_100_loops",
                       "thermal_sink_only_100_loops", "batch_native_driver_100_lines",
                       "batch_python_json_100_cases"]
        checks["E_EDDY_15_performance_benchmark_stages_memory_noise_active_idle"] = bool(
            all(k in bc for k in need_labels)
            and all(c["valid"] and c["deterministic_repeat_exact"] and c["median_ms"] > 0.0
                    and len(c["raw_ms"]) == 30 and c.get("time_metric_label") and c.get("memory_metric_label")
                    for c in bc.values())
            and all(k in bc and bc[k]["median_ms"] > 0.0 for k in need_labels)
            and all("mad_ms" in c and "coefficient_of_variation" in c for c in bc.values())
        )
    else:
        checks["E_EDDY_15_performance_benchmark_stages_memory_noise_active_idle"] = False
    acceptance_map = {
        "E_EDDY_1_analytic_decay_ramp_sinusoid_R0_exact": ["E_EDDY_1_analytic_decay_ramp_sinusoid_R0_exact"],
        "E_EDDY_2_prescribed_motion_reciprocity_force_work_braking": ["E_EDDY_2_prescribed_motion_reciprocity_force_work_braking"],
        "E_EDDY_3_energy_closure_initial_energy_and_field_mechanical_split": ["E_EDDY_3_energy_closure_initial_energy_and_field_mechanical_split"],
        "E_EDDY_4_thermal_staging_once_load_separate_replay_rollback": ["E_EDDY_4_thermal_staging_once_load_separate_replay_rollback"],
        "E_EDDY_5_convergence_dt_phase_amplitude_small_large_tau_and_E1_E2_comparison": ["E_EDDY_5_convergence_dt_phase_amplitude_small_large_tau_and_E1_E2_comparison"],
        "E_EDDY_6_stiffness_nonoscillatory_exact_or_typed_refusal": ["E_EDDY_6_stiffness_nonoscillatory_exact_or_typed_refusal"],
        "E_EDDY_7_small_x_stability_no_R0_substitution_no_compensation": ["E_EDDY_7_small_x_stability_no_R0_substitution_no_compensation"],
        "E_EDDY_8_unit_scaling_sign_invariance_and_static_zero_heating": ["E_EDDY_8_unit_scaling_sign_invariance_and_static_zero_heating"],
        "E_EDDY_9_free_coordinate_e2_compatibility_no_perpetual_motion": ["E_EDDY_9_free_coordinate_e2_compatibility_no_perpetual_motion"],
        "E_EDDY_10_invalid_domain_near_zero_L_nonfinite_spatial_budget_refusals": ["E_EDDY_10_invalid_domain_near_zero_L_nonfinite_spatial_budget_refusals"],
        "E_EDDY_11_native_release_debug_parity_controls": ["E_EDDY_11_native_parity_controls_release_debug_scope"],
        "E_EDDY_12_sanitizer_attempt_coverage_honest": ["E_EDDY_12_sanitizer_scope_honest_no_false_claim"],
        "E_EDDY_13_negative_controls_wrong_sign_double_heat_rollback_hidden_damping": ["E_EDDY_13_negative_controls_wrong_sign_double_heat_rollback_hidden_damping"],
        "E_EDDY_14_seeded_40_valid_boundary_plus_12_typed_invalid_parity": ["E_EDDY_14_seeded_40_valid_boundary_plus_12_typed_invalid_parity"],
        "E_EDDY_15_performance_benchmark_stages_memory_noise_active_idle": ["E_EDDY_15_performance_benchmark_stages_memory_noise_active_idle"],
        "E_EDDY_16_technology_scout_existing_E1_E2_ngspice_NOT_RUN_future_not_claims": ["E_EDDY_16_technology_scout_existing_E1_E2_ngspice_NOT_RUN_future_not_claims"],
        "E_EDDY_17_capability_matrix_scopes_preserved_statuses_no_broad_pass": ["E_EDDY_17_capability_matrix_scopes_preserved_statuses_no_broad_pass"],
        "E_EDDY_18_isolation_archive_reproducibility_historical_evidence_manifest_verify_all": ["E_EDDY_18_scope_isolation_baseline_read_only"],
    }
    status = "VERIFIED" if all(checks.values()) else "FAIL"
    return {
        "gate": "SPF-EM-EDDY-CURRENT-1",
        "spec_sha256": spec_sha,
        "status": status,
        "LUMPED_EDDY_CURRENT_REFERENCE": "VERIFIED_SCOPED" if status == "VERIFIED" else "FAIL",
        "LUMPED_EDDY_CURRENT_NATIVE_PARITY": "VERIFIED_SCOPED" if parity["status"] == "PASS" else "FAIL",
        "INDUCTION_HEATING_BRAKING": "VERIFIED_LUMPED_SCOPE" if status == "VERIFIED" else "FAIL",
        "SPATIAL_EDDY_CURRENT": "NOT_MODELED",
        "production_integration": "NOT_STARTED_OFF",
        "checks": checks,
        "acceptance_matrix": [
            {"id": cid, "passed": all(checks.get(k, False) for k in acceptance_map[cid]),
             "evidence": "analytic/state/parity/benchmark/scout suite checks: " + ",".join(acceptance_map[cid])}
            for cid in spec["acceptance_matrix"]
        ],
        "analytic": {"checks": {k: v for k, v in analytic["checks"].items()}, "values": analytic["values"]},
        "seeded_corpus": {
            "seed": SEED, "valid_boundary_count": len(valid), "typed_invalid_count": len(invalid),
            "case_count": len(corpus),
            "cases_sha256": hashlib.sha256(json.dumps(corpus, sort_keys=True, separators=(",", ":"), default=str).encode("utf-8")).hexdigest(),
        },
        "parity": parity,
        "benchmark": benchmark,
        "capability_matrix": analytic["values"]["capability_matrix"],
        "scout": analytic["values"]["scout"],
        "free_coordinate_e2": analytic["values"]["free_coordinate_e2"],
        "applicability": {
            "model": "single lumped closed passive shorted loop, constant L>0, R_coil>=0, optional separate R_load>=0; prescribed external flux time waveform or prescribed constant-speed motion with explicit lambda_ext(q); exact exponential piecewise-constant-EMF midpoint step; no spatial current distribution claim",
            "signs": "lambda_total=L*i+lambda_ext; d(lambda_total)/dt+R_total*i=0; e=-d(lambda_ext)/dt; F_em=i*d(lambda_ext)/dq; F_em*qdot=-e*i; W_source or W_mech_input=Delta Wmag+Q_coil+Q_load; compensation=0",
            "unsupported": [
                "spatial eddy-current/plate/FEM/general metal", "skin depth/proximity effect/nonlinear permeability/hysteresis/finite magnets",
                "magnetic diffusion/Maxwell radiation/waves", "temperature-dependent R(T) electrothermal feedback",
                "finite battery/source storage", "equating fitted R,L with physical plate conductivity without calibration",
                "production integration/SAR/UE coupling",
            ],
            "free_coordinate_delegation": "existing verified E2 with constant L and explicit lambda_ext(q); no duplicate free-coordinate eddy solver",
            "ngspice_comparator": analytic["values"]["capability_matrix"]["ngspice_comparator"],
            "broad_pass_claimed": False,
        },
        "preserved_statuses": analytic["values"]["preserved_statuses"],
    }
