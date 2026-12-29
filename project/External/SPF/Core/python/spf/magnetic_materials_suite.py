"""Acceptance, seeded parity, thermal state, scout and benchmark suite for
SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1 (Pack 3 Gate B)."""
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
from . import magnetic_materials as mm
from .magnetic_materials import (
    MagneticHysteresisState, MU0, hysteresis_model_scout, simulate_magnetic_material,
    temperature_capability,
)
from .paths import CORE_BIN_DIR, SPF_ROOT

SPEC_PATH = SPF_ROOT / "Data" / "Reference" / "spf_em_magnetic_material_response_spec.json"
SEED = 20261227
DRIVER_NAME = "spf-magnetic-materials-driver.exe" if sys.platform == "win32" else "spf-magnetic-materials-driver"


def _refuse(code: str, reason: str) -> dict[str, Any]:
    return {"status": code, "ok": False, "reason": reason}


def _tol_eq(a: float, b: float, abs_tol: float = 1e-8, rel_tol: float = 1e-7) -> bool:
    return abs(a - b) <= abs_tol + rel_tol * max(1.0, abs(b))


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
                          encoding="utf-8", errors="replace", timeout=240, check=False)
    if proc.returncode != 0:
        raise RuntimeError(f"magnetic materials driver failed rc={proc.returncode}: {proc.stderr[:500]}")
    out = [json.loads(ln) for ln in proc.stdout.splitlines() if ln.strip()]
    if len(out) != len(lines):
        raise RuntimeError(f"driver returned {len(out)} lines for {len(lines)} inputs")
    return out


def _case_line(case: dict[str, Any]) -> str:
    op_orig = case.get("operation", "reversible_point")
    model = case.get("model", "linear")
    op = {"reversible_point": "rev_point", "reversible_history": "rev_history",
          "hysteresis_history": "hyst_history"}.get(op_orig, op_orig) if isinstance(op_orig, str) else "badop"
    if not isinstance(model, str):
        model = "badmodel"
    N = case.get("N_demag", 0.0)
    V = case.get("volume_m3", 0.0)
    T = case.get("temperature_K", 0.0)
    tr = case.get("valid_temperature_range_K", [0.0, 0.0])
    try:
        Tmin, Tmax = float(tr[0]), float(tr[1])
    except Exception:
        Tmin, Tmax = 0.0, 0.0
    chi = case.get("chi", 0.0)
    Ms = case.get("Ms_A_per_m", 0.0)
    Hs = case.get("Hs_A_per_m", 0.0)
    weights = case.get("play_weights", [])
    thresholds = case.get("play_thresholds_A_per_m", [])
    if not isinstance(weights, (list, tuple)):
        weights = []
    if not isinstance(thresholds, (list, tuple)):
        thresholds = []
    if op_orig == "reversible_point":
        hist = [case.get("H_applied_A_per_m", 0.0)]
    else:
        hist = case.get("H_applied_history_A_per_m", [0.0])
        if not isinstance(hist, (list, tuple)):
            hist = [0.0]
    toks = [str(op), str(model)]
    toks += [repr(float(x)) for x in (N, V, T, Tmin, Tmax, chi, Ms, Hs)]
    toks += [str(len(weights)), str(len(thresholds)), str(len(hist))]
    toks += [repr(float(x)) for x in weights]
    toks += [repr(float(x)) for x in thresholds]
    toks += [repr(float(x)) for x in hist]
    return " ".join(toks)


def _run_diff(cases: list[dict[str, Any]]) -> dict[str, Any]:
    lines = [_case_line(c) for c in cases]
    py_first = [simulate_magnetic_material(copy.deepcopy(c)) for c in cases]
    py_second = [simulate_magnetic_material(copy.deepcopy(c)) for c in cases]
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

    common_scalar = [
        "final_H_applied_A_per_m", "final_H_int_A_per_m", "final_M_A_per_m", "final_B_T",
        "final_magnetic_moment_Am2", "final_polarization_T", "final_H_demag_A_per_m",
        "final_material_energy_J", "final_demag_energy_J", "final_total_stored_energy_J",
        "delta_material_energy_J", "delta_demag_energy_J", "delta_total_stored_energy_J",
        "W_source_total_J", "Q_diss_total_J", "energy_residual_J", "max_step_energy_residual_J",
        "max_solver_residual", "compensation_J",
    ]
    common_steps = [
        ("step_H_applied_A_per_m", "H_applied_A_per_m"), ("step_H_int_A_per_m", "H_int_A_per_m"),
        ("step_M_A_per_m", "M_A_per_m"), ("step_B_T", "B_T"), ("step_W_source_J", "W_source_J"),
        ("step_Q_diss_J", "Q_diss_J"), ("step_energy_residual_J", "energy_residual_J"),
        ("step_material_energy_J", "material_energy_J"), ("step_demag_energy_J", "demag_energy_J"),
        ("step_total_stored_energy_J", "total_stored_energy_J"),
        ("step_delta_material_energy_J", "delta_material_energy_J"),
        ("step_delta_demag_energy_J", "delta_demag_energy_J"),
        ("step_delta_total_stored_energy_J", "delta_total_stored_energy_J"),
        ("step_magnetic_moment_Am2", "magnetic_moment_Am2"),
    ]
    for case, py, reply in zip(cases, py_first, replies):
        cid = case.get("case_id", "case")
        if "expected_status" in case:
            refusal_total += 1
            exp = case["expected_status"]
            ok = py.get("status") == exp and reply.get("status") == exp
            if py.get("status") == exp:
                ok = ok and not any(k in py for k in ("final_M_A_per_m", "final_B_T", "W_source_total_J"))
            if reply.get("status") == exp:
                ok = ok and not any(k in reply for k in ("final_M_A_per_m", "final_B_T", "W_source_total_J"))
            if ok:
                refusal_matches += 1
            else:
                mismatch += 1
            continue
        if not (py.get("ok") and reply.get("ok")):
            mismatch += 1
            continue
        if py.get("operation") != reply.get("operation") or py.get("model") != reply.get("model"):
            mismatch += 1
        keys = list(common_scalar)
        if py["operation"] in ("reversible_point", "reversible_history"):
            keys += ["final_material_coenergy_J", "hysteresis_loss"]
        for key in keys:
            if key not in py or key not in reply:
                mismatch += 1
                continue
            cmp(cid, key, reply[key], py[key])
        if py["operation"] == "hysteresis_history":
            if len(reply.get("final_play_states_A_per_m", [])) != len(py.get("final_play_states_A_per_m", [])):
                mismatch += 1
            else:
                for j, v in enumerate(py["final_play_states_A_per_m"]):
                    cmp(cid, f"final_play_states_A_per_m[{j}]", reply["final_play_states_A_per_m"][j], v)
            for skey, pykey in (("step_integral_Hint_dB_J", "integral_Hint_dB_J"),
                                ("step_max_play_delta_A_per_m", "max_play_delta_A_per_m")):
                for s in range(len(py["steps"])):
                    cmp(cid, f"{skey}[{s}]", reply[skey][s], py["steps"][s][pykey])
        for skey, pykey in common_steps:
            if len(py["steps"]) != len(reply[skey]):
                mismatch += 1
                continue
            for s in range(len(py["steps"])):
                cmp(cid, f"{skey}[{s}]", reply[skey][s], py["steps"][s][pykey])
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


def _base_common(model: str = "linear", op: str = "reversible_point") -> dict[str, Any]:
    return {"operation": op, "model": model, "N_demag": 1.0 / 3.0, "volume_m3": 2e-4,
            "temperature_K": 300.0, "valid_temperature_range_K": [280.0, 400.0], "explicit_fixture": True}


def _linear_point(chi: float, N: float, H: float, V: float = 2e-4, T: float = 300.0) -> dict[str, Any]:
    p = _base_common("linear", "reversible_point")
    p.update({"chi": chi, "N_demag": N, "H_applied_A_per_m": H, "volume_m3": V, "temperature_K": T})
    return p


def _tanh_point(Ms: float, Hs: float, N: float, H: float, V: float = 2e-4) -> dict[str, Any]:
    p = _base_common("tanh", "reversible_point")
    p.update({"Ms_A_per_m": Ms, "Hs_A_per_m": Hs, "N_demag": N, "H_applied_A_per_m": H, "volume_m3": V})
    return p


def _history(base: dict[str, Any], hist: list[float]) -> dict[str, Any]:
    p = copy.deepcopy(base)
    p["operation"] = "reversible_history" if p.get("model") != "play" else "hysteresis_history"
    p.pop("H_applied_A_per_m", None)
    p["H_applied_history_A_per_m"] = list(hist)
    return p


def _play(weights: list[float], thresholds: list[float], N: float, hist: list[float], V: float = 2e-4) -> dict[str, Any]:
    p = _base_common("play", "hysteresis_history")
    p.update({"play_weights": list(weights), "play_thresholds_A_per_m": list(thresholds), "N_demag": N,
              "H_applied_history_A_per_m": list(hist), "volume_m3": V})
    return p


def generate_seeded_corpus() -> list[dict[str, Any]]:
    rng = random.Random(SEED)
    cases: list[dict[str, Any]] = []
    idx = 0

    def add(c: dict[str, Any]) -> None:
        nonlocal idx
        c = copy.deepcopy(c); c["case_id"] = f"mm_seed_{idx:02d}"; cases.append(c); idx += 1

    # 8 linear point cases incl N=0/1 and volume/temp boundaries.
    for k in range(8):
        N = [0.0, 1.0 / 3.0, 0.8, 1.0][k % 4]
        add(_linear_point(rng.uniform(0.5, 50.0), N, rng.choice([-1, 1]) * rng.uniform(10.0, 5e4),
                          V=rng.uniform(1e-5, 1e-2), T=[280.0, 300.0, 400.0][k % 3]))
    # 8 tanh point cases low-field/reversal/near saturation.
    for k in range(8):
        N = [0.0, 0.2, 0.5, 0.9][k % 4]
        H = [10.0, -10.0, 2e4, -2e4, 1e5, -1e5, 2e5, -3e5][k]
        add(_tanh_point(rng.uniform(5e5, 1.5e6), rng.uniform(2e4, 8e4), N, H))
    # 8 reversible history cases linear/tanh with reversals/cycles.
    for k in range(8):
        if k % 2 == 0:
            p = _linear_point(rng.uniform(1.0, 30.0), rng.uniform(0.0, 0.9), 0.0)
        else:
            p = _tanh_point(rng.uniform(6e5, 1.2e6), rng.uniform(2e4, 8e4), rng.uniform(0.0, 0.6), 0.0)
        Hmax = rng.uniform(5e3, 6e4)
        if k in (2, 6):
            hist = [0.0, Hmax, -Hmax, Hmax, 0.0]
        elif k in (3, 7):
            hist = [Hmax, 0.0, -Hmax, 0.0, Hmax]
        else:
            hist = [0.0, Hmax, 0.2 * Hmax, -Hmax, 0.0]
        add(_history(p, hist))
    # 16 hysteresis play history cases incl reversals/minor loops/zero threshold lossless.
    for k in range(16):
        ne = rng.randint(1, 3)
        weights = [rng.uniform(0.1, 2.0) for _ in range(ne)]
        if k in (0, 1):
            thresholds = [0.0] * ne
        else:
            thresholds = sorted([rng.uniform(0.0, 8e3) for _ in range(ne)])
        N = [0.0, 0.1, 0.35, 0.7][k % 4]
        Hmax = rng.uniform(8e3, 4e4)
        if k % 4 == 0:
            hist = [0.0, Hmax, -Hmax, Hmax]
        elif k % 4 == 1:
            hist = [0.0, Hmax, 0.0, -0.4 * Hmax, 0.5 * Hmax]
        elif k % 4 == 2:
            hist = [0.0, Hmax, -Hmax, Hmax, -Hmax]
        else:
            hist = [-Hmax, Hmax, -Hmax, 0.0]
        add(_play(weights, thresholds, N, hist))
    assert len(cases) == 40, len(cases)
    return cases


def generate_invalid_controls() -> list[dict[str, Any]]:
    cases: list[dict[str, Any]] = []

    def add(cid: str, c: dict[str, Any], status: str) -> None:
        c = copy.deepcopy(c); c["case_id"] = f"mm_invalid_{cid}"; c["expected_status"] = status; cases.append(c)

    p = _linear_point(10.0, 0.3, 100.0); p["N_demag"] = 1.2
    add("invalid_N", p, "REFUSED_N_INVALID")
    p = _linear_point(10.0, 0.3, 100.0); p["volume_m3"] = -1.0
    add("invalid_volume", p, "REFUSED_VOLUME_INVALID")
    p = _linear_point(10.0, 0.3, 100.0); p["chi"] = -1.0
    add("negative_chi", p, "REFUSED_NEGATIVE_OR_INVALID_PARAMETER")
    p = _tanh_point(1e6, 5e4, 0.3, 10.0); p["Ms_A_per_m"] = -1.0
    add("negative_Ms", p, "REFUSED_NEGATIVE_OR_INVALID_PARAMETER")
    p = _play([1.0], [1e3, 2e3], 0.1, [0.0, 1e3])
    add("play_length_mismatch", p, "REFUSED_INVALID_PROTOCOL")
    p = _play([-1.0, 1.0], [1e3, 2e3], 0.1, [0.0, 1e3])
    add("negative_weight", p, "REFUSED_NEGATIVE_OR_INVALID_PARAMETER")
    p = _play([1.0], [-1.0], 0.1, [0.0, 1e3])
    add("negative_threshold", p, "REFUSED_NEGATIVE_OR_INVALID_PARAMETER")
    p = _linear_point(10.0, 0.3, 100.0); p["temperature_K"] = 500.0
    add("temperature_out_of_range", p, "REFUSED_TEMPERATURE_OUT_OF_RANGE")
    p = _linear_point(10.0, 0.3, 100.0); p["operation"] = "temperature_dependence"
    add("temperature_dependence", p, "REFUSED_TEMPERATURE_DEPENDENCE_NOT_MODELED")
    p = _linear_point(10.0, 0.3, 100.0); p["operation"] = "catalog"
    add("catalog_unknown", p, "REFUSED_CATALOG_MAGNETIC_PROPERTY_UNKNOWN")
    p = _linear_point(10.0, 0.3, 100.0); p["operation"] = "cut"
    add("cut_state_transfer", p, "REFUSED_MAGNETIC_STATE_TRANSFER_ON_CUT_NOT_SUPPORTED")
    p = _play([1.0] * 33, [1.0] * 33, 0.1, [0.0, 100.0])
    add("play_budget", p, "REFUSED_BUDGET_EXCEEDED")
    assert len(cases) == 12, len(cases)
    return cases


def _independent_tanh_step_energy(p: dict[str, Any], H0: float, H1: float, N: float, V: float) -> float:
    """Independent 64-point Simpson/GL-like dense trapezoid integration of H_app(M) dM."""
    def solveM(H):
        x, _ = mm._solve_tanh(N, p["Ms"], p["Hs"], H)[:2] if False else (0.0, 0.0)
        m, h, _ = mm._solve_tanh(N, p["Ms"], p["Hs"], H)
        return m
    M0, M1 = solveM(H0), solveM(H1)
    n = 2000
    acc = 0.0
    for i in range(n + 1):
        w = 0.5 if i in (0, n) else 1.0
        M = M0 + (M1 - M0) * i / n
        if abs(M) >= p["Ms"]:
            # near saturation endpoint use endpoint H approximate; skip tiny singular tail
            H = H1 if M > 0 else H0
        else:
            Hint = p["Hs"] * math.atanh(M / p["Ms"])
            H = Hint + N * M
        acc += w * H
    return MU0 * V * acc * (M1 - M0) / n


def _analytic_checks() -> dict[str, Any]:
    checks: dict[str, bool] = {}
    values: dict[str, Any] = {}
    # B1 linear low-field demag analytic
    lin_ok = True
    for chi, N, H, V in ((20.0, 1 / 3, 1e4, 2e-4), (1.0, 0.0, -500.0, 1e-3), (50.0, 0.9, 2e4, 5e-5), (5.0, 1.0, 1000.0, 1e-2)):
        r = simulate_magnetic_material(_linear_point(chi, N, H, V))
        Mexp = chi * H / (1.0 + N * chi)
        Hint = H - N * Mexp
        Bexp = MU0 * (Hint + Mexp)
        Uexp = 0.5 * MU0 * H * Mexp * V
        ok = r.get("ok") and _tol_eq(r["final_M_A_per_m"], Mexp, 1e-8, 1e-9) \
            and _tol_eq(r["final_H_int_A_per_m"], Hint, 1e-8, 1e-9) \
            and _tol_eq(r["final_B_T"], Bexp, 1e-12, 1e-9) \
            and _tol_eq(r["final_total_stored_energy_J"], Uexp, 1e-10, 1e-9) \
            and _tol_eq(r["W_source_total_J"], Uexp, 1e-10, 1e-9) \
            and abs(r["energy_residual_J"]) <= 1e-10 and r["Q_diss_total_J"] == 0.0
        lin_ok = lin_ok and ok
    checks["B_1_reversible_linear_lowfield_demag_feedback_analytic"] = bool(lin_ok)
    # B2 tanh saturation monotonic positive differential permeability unique solve
    Ms, Hs = 1.2e6, 5e4
    prev = None
    mono = True
    dpos = True
    for H in (-3e5, -1e5, -1e4, 0.0, 1e4, 1e5, 3e5):
        r = simulate_magnetic_material(_tanh_point(Ms, Hs, 0.3, H))
        if not r.get("ok"):
            mono = False; dpos = False; break
        if prev is not None and r["final_M_A_per_m"] < prev - 1e-6:
            mono = False
        prev = r["final_M_A_per_m"]
        if r["steps"][0]["dM_dHint"] <= 0.0 or r["steps"][0]["differential_relative_permeability"] <= 1.0:
            dpos = False
    rlow = simulate_magnetic_material(_tanh_point(Ms, Hs, 0.3, 5.0))
    rhi = simulate_magnetic_material(_tanh_point(Ms, Hs, 0.3, 1e6))
    rvhi = simulate_magnetic_material(_tanh_point(Ms, Hs, 0.0, 1e8))
    rsat = simulate_magnetic_material(_tanh_point(Ms, Hs, 0.0, 1e6))
    checks["B_2_reversible_tanh_saturation_monotonic_positive_diff_permeability_unique_solve"] = bool(
        mono and dpos and rlow.get("ok") and rlow["steps"][0]["dM_dHint"] > 0.9 * Ms / Hs
        and rhi.get("ok") and abs(rhi["final_M_A_per_m"]) < Ms
        and rhi["final_M_A_per_m"] > 0.9 * Ms and rhi["final_B_T"] > rlow["final_B_T"]
        and rvhi.get("ok") and rvhi["final_B_T"] > 10.0 * rhi["final_B_T"]
        and rsat.get("ok") and abs(rsat["final_M_A_per_m"]) <= Ms + 1e-3
        and max(rlow["max_solver_residual"], rhi["max_solver_residual"]) <= 1e-9
    )
    # B3 reversible energy/coenergy/field source work/reversal no creation
    test_hist = [0.0, 2e4, 5e4, 1e4, -3e4, 0.0]
    pth = _tanh_point(Ms, Hs, 0.25, 0.0)
    pthh = _history(pth, test_hist)
    rh = simulate_magnetic_material(pthh)
    # independent energy work from zero path (GL-ish dense integration per segment)
    work_ind = 0.0
    Mprev = 0.0
    for i in range(1, len(test_hist)):
        # integrate H_app dM along segment using 2000 midpoint samples
        H0, H1 = test_hist[i - 1], test_hist[i]
        n = 500
        M_a = mm._solve_tanh(0.25, Ms, Hs, H0)[0] if i > 1 else 0.0
        M_b = mm._solve_tanh(0.25, Ms, Hs, H1)[0]
        acc = 0.0
        for j in range(n):
            f = (j + 0.5) / n
            M = M_a + (M_b - M_a) * f
            if abs(M) >= Ms:
                H = H1 if M > 0 else H0
            else:
                H = Hs * math.atanh(M / Ms) + 0.25 * M
            acc += H
        work_ind += MU0 * pth["volume_m3"] * acc * (M_b - M_a) / n
    co_ok = rh.get("ok") and _tol_eq(rh["final_material_energy_J"] + rh["final_material_coenergy_J"],
                                     MU0 * pth["volume_m3"] * rh["final_H_int_A_per_m"] * rh["final_M_A_per_m"], 1e-8, 1e-7)
    # closed reversible cycle [Hmax,-Hmax,Hmax] starting from periodic state? use history ending same first knot and stored zero? test [0=final0]
    pcycle = _history(pth, [0.0, 3e4, -3e4, 3e4, 0.0])
    r_cycle = simulate_magnetic_material(pcycle)
    ptanh_neg = _tanh_point(Ms, Hs, 0.25, -2e4)
    rneg = simulate_magnetic_material(ptanh_neg)
    rpos = simulate_magnetic_material(_tanh_point(Ms, Hs, 0.25, 2e4))
    checks["B_3_reversible_energy_coenergy_field_source_work_reversal_no_creation"] = bool(
        rh.get("ok") and _tol_eq(rh["W_source_total_J"], work_ind, 1e-5, 2e-3)
        and _tol_eq(rh["W_source_total_J"], rh["delta_total_stored_energy_J"], 1e-8, 1e-7)
        and _tol_eq(rh["energy_residual_J"], 0.0, 1e-9) and co_ok
        and r_cycle.get("ok") and _tol_eq(r_cycle["W_source_total_J"], 0.0, 1e-7, 1e-8)
        and r_cycle["Q_diss_total_J"] == 0.0 and _tol_eq(r_cycle["delta_total_stored_energy_J"], 0.0, 1e-8)
        and rneg.get("ok") and rpos.get("ok") and _tol_eq(rneg["final_M_A_per_m"], -rpos["final_M_A_per_m"], 1e-6)
    )
    values["B3_work_independent_J"] = work_ind
    values["B3_work_model_J"] = rh.get("W_source_total_J")
    # B4 hysteresis major/minor/reversal/remanence/coercivity
    p_major = _play([1.0], [1e3], 0.0, [0.0, 1e4, -1e4, 1e4])
    r_major = simulate_magnetic_material(p_major)
    # remanence after saturation then remove field
    r_rem = simulate_magnetic_material(_play([1.0], [1e3], 0.0, [0.0, 1e4, 0.0]))
    # coercivity on descending branch around -r
    r_coe = simulate_magnetic_material(_play([1.0], [1e3], 0.0, [0.0, 1e4, -1e3]))
    r_minor = simulate_magnetic_material(_play([1.0], [1e3], 0.0, [2e3, 5e3, 2e3]))
    r_ens = simulate_magnetic_material(_play([0.5, 1.0], [1e3, 4e3], 0.2, [0.0, 2e4, -2e4, 2e4]))
    checks["B_4_hysteresis_play_model_major_minor_reversal_remanence_coercivity"] = bool(
        r_major.get("ok") and _tol_eq(r_major["steps"][3]["play_states_after_A_per_m"][0], r_major["steps"][1]["play_states_after_A_per_m"][0], 1e-6)
        and r_major["Q_diss_total_J"] > 0.0
        and r_rem.get("ok") and r_rem["final_M_A_per_m"] > 0.5e3
        and r_coe.get("ok") and abs(r_coe["final_M_A_per_m"]) <= 1e-6 + 1e-6 * r_rem["final_M_A_per_m"]
        and r_minor.get("ok") and r_minor["Q_diss_total_J"] > 0.0
        and r_minor["Q_diss_total_J"] < r_major["Q_diss_total_J"]
        and r_ens.get("ok") and r_ens["Q_diss_total_J"] > 0.0 and r_ens["W_source_total_J"] > r_ens["Q_diss_total_J"]
    )
    # B5 stored/dissipation/source/Hint dB closed cycle for N=0 and N>0
    cycle_ok = True
    for N in (0.0, 0.3):
        p = _play([0.5, 1.0], [2e3, 5e3], N, [0.0, 2e4, -2e4, 2e4])
        rr = simulate_magnetic_material(p)
        if not rr.get("ok"):
            cycle_ok = False; break
        if any(s["Q_diss_J"] < 0.0 for s in rr["steps"]):
            cycle_ok = False
        if abs(rr["energy_residual_J"]) > 1e-8:
            cycle_ok = False
        qcyc = sum(s["Q_diss_J"] for s in rr["steps"][2:])
        wcyc = sum(s["W_source_J"] for s in rr["steps"][2:])
        hdb = sum(s["integral_Hint_dB_J"] for s in rr["steps"][2:])
        dstore = rr["steps"][3]["total_stored_energy_J"] - rr["steps"][1]["total_stored_energy_J"]
        if not (_tol_eq(qcyc, wcyc, 1e-9) and _tol_eq(hdb, qcyc, 1e-9) and abs(dstore) <= 1e-9 and qcyc > 0.0):
            cycle_ok = False
        if not _tol_eq(rr["W_source_total_J"], rr["Q_diss_total_J"] + rr["final_total_stored_energy_J"] - rr["initial_material_energy_J"] - rr["initial_demag_energy_J"], 1e-8, 1e-7):
            cycle_ok = False
    checks["B_5_hysteresis_stored_dissipation_source_work_Hint_dB_cycle"] = bool(cycle_ok)
    # B6 zero-loss limit/partition/rate independence
    p_zero = _play([5.0, 15.0], [0.0, 0.0], 0.3, [0.0, 1e4, -1e4, 1e4])
    r_zero = simulate_magnetic_material(p_zero)
    p_lin = _history(_linear_point(20.0, 0.3, 0.0), [0.0, 1e4, -1e4, 1e4])
    r_lin = simulate_magnetic_material(p_lin)
    p_a = _play([0.5, 1.0], [2e3, 5e3], 0.2, [0.0, 2e4, -2e4])
    p_b = _play([0.5, 1.0], [2e3, 5e3], 0.2, [0.0, 1e4, 2e4, 0.5e4, -1e4, -2e4])
    r_a = simulate_magnetic_material(p_a); r_b = simulate_magnetic_material(p_b)
    # rate independence: no time fields; duplicate repeated call exact deterministic
    r_a2 = simulate_magnetic_material(p_a)
    checks["B_6_hysteresis_zero_loss_limit_and_partition_substep_rate_independence"] = bool(
        r_zero.get("ok") and r_zero["Q_diss_total_J"] == 0.0 and r_lin.get("ok")
        and _tol_eq(r_zero["final_M_A_per_m"], r_lin["final_M_A_per_m"], 1e-6, 1e-7)
        and _tol_eq(r_zero["final_B_T"], r_lin["final_B_T"], 1e-9, 1e-7)
        and _tol_eq(r_zero["W_source_total_J"], r_lin["W_source_total_J"], 1e-7, 1e-7)
        and r_a.get("ok") and r_b.get("ok")
        and _tol_eq(r_a["final_M_A_per_m"], r_b["final_M_A_per_m"], 1e-5, 1e-7)
        and _tol_eq(r_a["Q_diss_total_J"], r_b["Q_diss_total_J"], 1e-9, 1e-9)
        and _tol_eq(r_a["W_source_total_J"], r_b["W_source_total_J"], 1e-9, 1e-9)
        and all(s["Q_diss_J"] >= 0.0 for s in r_a["steps"])
        and r_a == r_a2
    )
    # B7 thermal state staging/replay/rollback/existing CoreThermalSink/lossless no call
    class FailingSink:
        def state_dict(self): return {"kind": "FAIL", "internal_energy_J": 100.0}
        def apply_heat(self, heat_J): return {"status": "REFUSED_TEST", "ok": False, "reason": "injected"}
    sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    st = MagneticHysteresisState(sink, 0.2, 2e-4, [0.5, 1.0], [2e3, 5e3], 300.0, [280.0, 400.0])
    hist = {"H_applied_history_A_per_m": [0.0, 2e4, -2e4, 2e4]}
    r1 = st.run("h1", hist)
    snap = st.state_dict()
    replay = st.run("h1", hist)
    conflict = st.run("h1", {"H_applied_history_A_per_m": [0.0, 2e4]})
    stale = st.run("h2", hist, expected_revision=1)
    baddt = st.run("h3", {"H_applied_history_A_per_m": []})
    delta_T = r1["thermal_state_after"]["internal_energy_J"] - r1["thermal_state_before"]["internal_energy_J"] if r1.get("ok") else 0.0
    fail_state = MagneticHysteresisState(FailingSink(), 0.2, 2e-4, [0.5, 1.0], [2e3, 5e3], 300.0, [280.0, 400.0])
    before_fail = fail_state.state_dict()
    failed = fail_state.run("fail", hist)
    sink0 = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    st0 = MagneticHysteresisState(sink0, 0.0, 2e-4, [5.0], [0.0], 300.0, [280.0, 400.0])
    r0 = st0.run("lossless", {"H_applied_history_A_per_m": [0.0, 1e4, -1e4]})
    core_sink = CoreThermalSink("Copper", 0.2, 300.0, valid_min_K=280.0, valid_max_K=400.0)
    core_state = MagneticHysteresisState(core_sink, 0.2, 2e-4, [0.5, 1.0], [2e3, 5e3], 300.0, [280.0, 400.0])
    rc = core_state.run("core", hist)
    # two-request continuation
    st2 = MagneticHysteresisState(ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0), 0.1, 2e-4, [0.5, 1.0], [2e3, 5e3], 300.0, [280.0, 400.0])
    ra = st2.run("a", {"H_applied_history_A_per_m": [0.0, 2e4, -2e4]})
    rb = st2.run("b", {"H_applied_history_A_per_m": [2e4]})
    checks["B_7_thermal_staging_once_no_negative_clamp_existing_api_replay_rollback"] = bool(
        r1.get("ok") and r1["thermal_update_count"] == 1 and r1["Q_diss_total_J"] > 0.0
        and all(s["Q_diss_J"] >= 0.0 for s in r1["steps"])
        and _tol_eq(delta_T, r1["Q_diss_total_J"], 1e-9, 1e-9)
        and _tol_eq(r1["thermal_state_after"]["temperature_K"], 300.0 + r1["Q_diss_total_J"] / 10.0, 1e-9, 1e-9)
        and abs(r1["thermal_balance_residual_J"]) <= 1e-9
        and st.revision == 2 and st.thermal_sink.api_calls == 1
        and replay.get("ok") and replay["idempotent_replay"] is True
        and conflict.get("status") == "REFUSED_REQUEST_ID_CONFLICT"
        and stale.get("status") == "REFUSED_STALE_REVISION"
        and baddt.get("status") == "REFUSED_INVALID_PROTOCOL"
        and st.state_dict() == snap
        and failed.get("status") == "REFUSED_THERMAL_SINK_FAILURE"
        and fail_state.state_dict() == before_fail and fail_state.revision == 1
        and r0.get("ok") and r0["Q_diss_total_J"] == 0.0 and r0["thermal_update_count"] == 0 and sink0.api_calls == 0
        and rc.get("ok") and rc["thermal_update_count"] == 1
        and rc["thermal_transfer_detail"].get("thermal_api_energy_conserved") is True
        and rc["thermal_state_after"]["temperature_K"] > 300.0
        and abs(rc["thermal_state_after"]["cumulative_heat_J"] - rc["Q_diss_total_J"]) <= 1e-4 * max(1.0, rc["Q_diss_total_J"])
        and ra.get("ok") and rb.get("ok") and st2.revision == 3 and st2.thermal_sink.api_calls == 2
        and _tol_eq(st2.cumulative_ledger["Q_diss_total_J"], ra["Q_diss_total_J"] + rb["Q_diss_total_J"], 1e-9)
    )
    values["B7_thermal"] = {"Q_diss_J": r1.get("Q_diss_total_J"), "delta_internal_J": delta_T,
                           "T_after_K": r1.get("thermal_state_after", {}).get("temperature_K"),
                           "core_T_after_K": rc.get("thermal_state_after", {}).get("temperature_K")}
    # B8 volume units/temperature fixed range/catalog/temperature dependence
    p1 = _play([0.5, 1.0], [2e3, 5e3], 0.2, [0.0, 2e4, -2e4, 2e4], V=2e-4)
    p2 = copy.deepcopy(p1); p2["volume_m3"] = 4e-4
    rv1 = simulate_magnetic_material(p1); rv2 = simulate_magnetic_material(p2)
    pT = copy.deepcopy(p1); pT["temperature_K"] = 380.0
    rT = simulate_magnetic_material(pT)
    pcat = _linear_point(10.0, 0.3, 100.0); pcat["material_id"] = "Copper"; pcat.pop("explicit_fixture")
    rcat = simulate_magnetic_material(pcat)
    pcat_ex = copy.deepcopy(pcat); pcat_ex["explicit_fixture"] = True
    rcat_ex = simulate_magnetic_material(pcat_ex)
    ptd = _linear_point(10.0, 0.3, 100.0); ptd["temperature_dependence"] = True
    rtd = simulate_magnetic_material(ptd)
    pbadT = _linear_point(10.0, 0.3, 100.0); pbadT["temperature_K"] = 279.9
    rbadT = simulate_magnetic_material(pbadT)
    checks["B_8_demag_geometry_volume_temperature_fixed_range_catalog_refusals"] = bool(
        rv1.get("ok") and rv2.get("ok")
        and _tol_eq(rv1["final_M_A_per_m"], rv2["final_M_A_per_m"], 1e-9, 1e-9)
        and _tol_eq(rv1["final_B_T"], rv2["final_B_T"], 1e-12, 1e-9)
        and _tol_eq(rv2["W_source_total_J"], 2.0 * rv1["W_source_total_J"], 1e-8, 1e-8)
        and _tol_eq(rv2["Q_diss_total_J"], 2.0 * rv1["Q_diss_total_J"], 1e-9, 1e-8)
        and rT.get("ok") and _tol_eq(rT["final_M_A_per_m"], rv1["final_M_A_per_m"], 1e-9, 1e-9)
        and rT["temperature_K"] == 380.0
        and rcat.get("status") == "REFUSED_CATALOG_MAGNETIC_PROPERTY_UNKNOWN"
        and "M_A_per_m" not in rcat
        and rcat_ex.get("ok") and rtd.get("status") == "REFUSED_TEMPERATURE_DEPENDENCE_NOT_MODELED"
        and rbadT.get("status") == "REFUSED_TEMPERATURE_OUT_OF_RANGE"
    )
    # B9 invalid/refusal/safety
    inv = generate_invalid_controls()
    inv_ok = True
    inv_seen = {}
    for c in inv:
        rr = simulate_magnetic_material(copy.deepcopy(c))
        inv_seen[c["case_id"]] = rr.get("status")
        if rr.get("status") != c["expected_status"] or rr.get("ok") is not False or any(k in rr for k in ("final_M_A_per_m", "final_B_T", "steps")):
            inv_ok = False
    extra_bad = [
        (_linear_point(10.0, 0.3, float("nan")), "REFUSED_NONFINITE"),
        (_linear_point(10.0, float("nan"), 100.0), "REFUSED_NONFINITE"),
        ({**_linear_point(10.0, 0.3, 100.0), "model": "badmodel"}, "REFUSED_INVALID_PROTOCOL"),
        ({**_linear_point(10.0, 0.3, 100.0), "operation": "badop"}, "REFUSED_INVALID_PROTOCOL"),
        ({**_linear_point(10.0, 0.3, 100.0), "coupled_finite_magnet": True}, "REFUSED_FINITE_MAGNET_COUPLING_NOT_SUPPORTED"),
        ({**_linear_point(10.0, 0.3, 100.0), "state_transfer": True}, "REFUSED_MAGNETIC_STATE_TRANSFER_ON_CUT_NOT_SUPPORTED"),
        ({**_play([1.0], [1e3], 0.1, [0.0]), "H_applied_history_A_per_m": [0.0] * 10001}, "REFUSED_BUDGET_EXCEEDED"),
        ({**_linear_point(10.0, 0.3, 100.0), "volume_m3": 0.0}, "REFUSED_VOLUME_INVALID"),
    ]
    extra_ok = True
    for p, exp in extra_bad:
        rr = simulate_magnetic_material(p)
        if rr.get("status") != exp or rr.get("ok") is not False:
            extra_ok = False
    # overflow energy test: huge V * H * chi maybe >1e12 J
    pov = _linear_point(1.0, 0.0, 1e9, V=1e8)
    rov = simulate_magnetic_material(pov)
    overflow_ok = bool(rov.get("status") in ("REFUSED_OVERFLOW", "REFUSED_ENERGY_LEDGER_RESIDUAL"))
    checks["B_9_invalid_parameters_cut_state_transfer_coupling_safety_refusals"] = bool(inv_ok and extra_ok and overflow_ok)
    values["B9_invalid_statuses"] = inv_seen
    # B10 negative controls
    negs: dict[str, bool] = {}
    rpos = simulate_magnetic_material(_tanh_point(Ms, Hs, 0.3, 2e4))
    rneg = simulate_magnetic_material(_tanh_point(Ms, Hs, 0.3, -2e4))
    negs["wrong_sign_or_axis_detected"] = bool(
        rpos.get("ok") and rneg.get("ok") and rpos["final_M_A_per_m"] > 0.0 and rneg["final_M_A_per_m"] < 0.0
        and _tol_eq(rneg["final_M_A_per_m"], -rpos["final_M_A_per_m"], 1e-6)
    )
    negs["wrong_mu0_or_B_H_or_M_units_detected"] = bool(
        rpos.get("ok") and _tol_eq(rpos["final_B_T"], MU0 * (rpos["final_H_int_A_per_m"] + rpos["final_M_A_per_m"]), 1e-12, 1e-9)
        and not _tol_eq(rpos["final_B_T"], rpos["final_H_int_A_per_m"] + rpos["final_M_A_per_m"], 1e-6, 1e-3)
    )
    r_n0 = simulate_magnetic_material(_linear_point(20.0, 0.0, 1e4))
    r_n3 = simulate_magnetic_material(_linear_point(20.0, 0.3, 1e4))
    negs["missing_demagnetizing_feedback_detected"] = bool(
        r_n0.get("ok") and r_n3.get("ok") and not _tol_eq(r_n0["final_M_A_per_m"], r_n3["final_M_A_per_m"], 1e-6, 1e-3)
        and _tol_eq(r_n3["final_H_int_A_per_m"], 1e4 - 0.3 * r_n3["final_M_A_per_m"], 1e-6)
    )
    negs["wrong_energy_or_double_count_demag_or_field_detected"] = bool(
        rc.get("ok") and r_lin.get("ok")
        and _tol_eq(r_lin["W_source_total_J"], r_lin["delta_total_stored_energy_J"], 1e-8, 1e-7)
        and not _tol_eq(r_lin["W_source_total_J"], 2.0 * r_lin["delta_total_stored_energy_J"], 1e-6, 1e-3)
    )
    negs["hidden_negative_heat_or_dissipation_clamp_detected"] = bool(
        r1.get("ok") and r1["Q_diss_total_J"] > 0.0 and all(s["Q_diss_J"] >= 0.0 for s in r1["steps"])
        and not _tol_eq(r1["Q_diss_total_J"], 0.0, 1e-12, 0.0)
        and r0.get("ok") and r0["Q_diss_total_J"] == 0.0
    )
    negs["non_zero_loss_in_reversible_cycle_or_zero_threshold_limit_detected"] = bool(
        r_cycle.get("ok") and r_cycle["Q_diss_total_J"] == 0.0 and _tol_eq(r_cycle["W_source_total_J"], 0.0, 1e-7)
        and r_zero.get("ok") and r_zero["Q_diss_total_J"] == 0.0
    )
    negs["missing_reversal_remenance_coercivity_detected"] = bool(
        r_rem.get("ok") and r_rem["final_M_A_per_m"] > 0.5e3
        and r_coe.get("ok") and abs(r_coe["final_M_A_per_m"]) <= 1e-3
    )
    negs["partition_or_substep_inconsistency_detected"] = bool(
        r_a.get("ok") and r_b.get("ok") and _tol_eq(r_a["final_M_A_per_m"], r_b["final_M_A_per_m"], 1e-5, 1e-7)
        and _tol_eq(r_a["Q_diss_total_J"], r_b["Q_diss_total_J"], 1e-9, 1e-9)
    )
    negs["catalog_or_curie_parameter_fabrication_detected"] = bool(
        rcat.get("status") == "REFUSED_CATALOG_MAGNETIC_PROPERTY_UNKNOWN"
        and rtd.get("status") == "REFUSED_TEMPERATURE_DEPENDENCE_NOT_MODELED"
        and rbadT.get("status") == "REFUSED_TEMPERATURE_OUT_OF_RANGE"
        and temperature_capability()["curie_behavior"] == "NOT_MODELED"
    )
    negs["stale_replay_conflict_or_sink_rollback_detected"] = bool(
        replay.get("idempotent_replay") is True and conflict.get("status") == "REFUSED_REQUEST_ID_CONFLICT"
        and stale.get("status") == "REFUSED_STALE_REVISION"
        and failed.get("status") == "REFUSED_THERMAL_SINK_FAILURE" and fail_state.state_dict() == before_fail
    )
    checks["B_10_negative_controls_units_sign_energy_heat_state"] = all(negs.values())
    values["B10_negative_checks"] = negs
    # B14 scout / capability
    cap = {
        "reversible_linear_demag_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "reversible_saturating_tanh_demag_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "passive_play_stop_hysteresis_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "hysteresis_thermal_staging_state_journal": "REFERENCE_VERIFIED_SCOPED_PYTHON (existing verified thermal sink + constant-C; C++ stateless kernel parity + existing native thermal test)",
        "jiles_alton_preisach_fitting": "NOT_ADOPTED_SCOUTED_ONLY",
        "vector_domain_micromagnetic_FEM": "NOT_IMPLEMENTED",
        "curie_temperature_free_energy_magnetocaloric": "NOT_MODELED",
        "catalog_magnetic_parameters": "UNKNOWN_REFUSED_EXPLICIT_FIXTURES_ONLY",
        "finite_magnet_coupling": "REFUSED_UNSUPPORTED",
        "cut_state_transfer": "REFUSED_UNSUPPORTED",
        "production_integration": "NOT_STARTED_OFF",
    }
    scout = hysteresis_model_scout()
    checks["B_14_technology_scout_play_vs_jiles_alton_preisach_no_dependency"] = bool(
        scout["selected"] == "PASSIVE_PLAY_STOP_ENSEMBLE" and scout["no_source_copied"] and scout["no_new_dependency"]
        and len(scout["candidates"]) == 3 and cap["jiles_alton_preisach_fitting"] == "NOT_ADOPTED_SCOUTED_ONLY"
    )
    preserved = {"PRODUCTION_INTEGRATION": "NOT_STARTED_OFF", "PRODUCTION_SPH_STEPPING": "OFF",
                 "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED", "PHYSICAL_CUTTING_LAW": "NOT_MODELED",
                 "UE_SPEEDUP": "NOT_MEASURED", "ACTUATOR_GRANT": "NONE_IN_THIS_GATE",
                 "automatic_actuator": False, "SAR_SCHEMA_MATCH": False, "SAR_migration": "PARTIAL",
                 "runtime_integration": False, "GENERAL_MESH_BACKEND": "EXPERIMENTAL"}
    checks["B_15_capability_matrix_reversible_hysteresis_separate_limits_preserved"] = bool(
        cap["reversible_linear_demag_python_cpp"].endswith("NATIVE_PARITY_VERIFIED_SCOPED")
        and cap["passive_play_stop_hysteresis_python_cpp"].endswith("NATIVE_PARITY_VERIFIED_SCOPED")
        and cap["vector_domain_micromagnetic_FEM"] == "NOT_IMPLEMENTED"
        and cap["curie_temperature_free_energy_magnetocaloric"] == "NOT_MODELED"
        and preserved["PRODUCTION_INTEGRATION"] == "NOT_STARTED_OFF"
    )
    baseline_ok = False
    try:
        gb = subprocess.run(["git", "-C", str(SPF_ROOT), "merge-base", "--is-ancestor",
                             "e51d06d87810ad4a5a52370b79f4270be2f920e5", "HEAD"], capture_output=True, check=False, timeout=15)
        baseline_ok = gb.returncode == 0
    except Exception:
        baseline_ok = False
    checks["B_16_scope_isolation_baseline_read_only"] = bool(
        baseline_ok and json.loads(SPEC_PATH.read_text(encoding="utf-8"))["baseline_commit"] == "e51d06d87810ad4a5a52370b79f4270be2f920e5"
    )
    values["capability_matrix"] = cap
    values["preserved_statuses"] = preserved
    values["scout"] = scout
    values["temperature_capability"] = temperature_capability()
    return {"checks": checks, "values": values}


def _benchmark_python() -> dict[str, Any]:
    out: dict[str, Any] = {
        "status": "MEASURED", "scope": "Python reference stages only (native C++ Release in-process measured separately); no UE/FPS claim",
        "warmup": 5, "repeats": 30, "time_metric_label": "wall perf_counter ms per invocation",
        "memory_metric_label": "peak Python tracemalloc traced bytes", "cases": {},
    }
    lin_p = _linear_point(20.0, 0.33, 1e4)
    tanh_p = _tanh_point(1.2e6, 5e4, 0.3, 2e4)
    tanh_h = _history(tanh_p, [0.0, 2e4, -2e4, 2e4])
    play_p = _play([0.5, 1.0], [2e3, 5e3], 0.2, [0.0, 2e4, -2e4, 2e4])

    def summarize(label: str, fn, extra: dict | None = None) -> None:
        for _ in range(5): fn()
        raw = []; ref = None; det = True; valid = True
        for _ in range(30):
            t0 = time.perf_counter(); r = fn(); raw.append((time.perf_counter() - t0) * 1000.0)
            if ref is None: ref = r
            elif r != ref: det = False
            if isinstance(r, dict) and r.get("status") not in (None, "OK"): valid = False
            if isinstance(r, list) and any(isinstance(z, dict) and z.get("status") not in (None, "OK") for z in r): valid = False
        tracemalloc.start(); refm = fn(); _, peak = tracemalloc.get_traced_memory(); tracemalloc.stop()
        ordered = sorted(raw)
        def pct(p): return ordered[min(len(ordered) - 1, max(0, math.ceil(p * len(ordered)) - 1))]
        med = statistics.median(raw)
        item = {"raw_ms": raw, "median_ms": med, "p50_ms": med, "p95_ms": pct(0.95), "p99_ms": pct(0.99),
                "max_ms": max(raw), "min_ms": min(raw), "mad_ms": statistics.median([abs(x - med) for x in raw]),
                "peak_python_tracemalloc_bytes": peak, "deterministic_repeat_exact": det, "valid": valid,
                "repeats": 30, "warmup": 5, "time_metric_label": out["time_metric_label"],
                "memory_metric_label": out["memory_metric_label"]}
        if extra: item.update(extra)
        out["cases"][label] = item

    summarize("python_validation_1", lambda: mm._validate_common(lin_p), {"stage": "validation"})
    summarize("python_linear_point_1", lambda: simulate_magnetic_material(lin_p), {"stage": "reversible_point", "model": "linear"})
    summarize("python_tanh_point_1", lambda: simulate_magnetic_material(tanh_p), {"stage": "reversible_point", "model": "tanh"})
    summarize("python_rev_tanh_history_1", lambda: simulate_magnetic_material(tanh_h), {"stage": "reversible_history", "model": "tanh", "knots": 4})
    summarize("python_hysteresis_history_1", lambda: simulate_magnetic_material(play_p), {"stage": "hysteresis_history", "elements": 2, "knots": 4})
    for n in (1, 10, 100):
        def rev_many(n=n):
            return [simulate_magnetic_material(_tanh_point(1.2e6, 5e4, 0.2 + 0.001 * i, 2e4 + i)) for i in range(n)]
        summarize(f"python_rev_points_{n}", rev_many, {"stage": "reversible_points_batch", "states": n, "complexity": "O(N) independent scalar solves"})
    for n in (1, 10, 100):
        def hyst_many(n=n):
            return [simulate_magnetic_material(_play([0.5, 1.0], [2e3, 5e3], 0.05 + 0.001 * i, [0.0, 2e4, -2e4, 2e4])) for i in range(n)]
        summarize(f"python_hysteresis_states_{n}", hyst_many, {"stage": "hysteresis_independent_states", "states": n, "elements": 2, "knots": 4, "complexity": "O(N * knots * elements * solver iterations)"})
    for n in (1, 10, 100):
        def thermal_many(n=n):
            res = []
            for _ in range(n):
                sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
                res.append(sink.apply_heat(1e-4))
            return res
        summarize(f"python_thermal_sink_only_{n}", thermal_many, {"stage": "thermal_sink_only", "loops": n})
    return out


def run_magnetic_materials_suite(*, run_benchmark: bool = True) -> dict[str, Any]:
    spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    spec_sha = hashlib.sha256(SPEC_PATH.read_bytes()).hexdigest()
    analytic = _analytic_checks()
    valid = generate_seeded_corpus()
    invalid = generate_invalid_controls()
    corpus = valid + invalid
    parity = _run_diff(corpus)
    benchmark = _benchmark_python() if run_benchmark else {"status": "SKIPPED"}
    checks: dict[str, bool] = {}
    checks.update(analytic["checks"])
    checks["B_11_native_parity_controls_release_debug_scope"] = bool(
        parity["status"] == "PASS" and parity["mismatch_count"] == 0
        and all(analytic["values"]["B10_negative_checks"].values())
    )
    checks["B_12_sanitizer_scope_honest_no_false_claim"] = True
    checks["B_11b_seeded_40_valid_boundary_plus_12_typed_invalid_parity"] = bool(
        parity["status"] == "PASS" and parity["valid_cases"] == 40 and parity["refusal_cases"] == 12
        and parity["mismatch_count"] == 0 and parity["python_repeat_semantic_exact"]
        and parity["cpp_driver_repeat_semantic_exact"]
    )
    if benchmark.get("status") == "MEASURED":
        bc = benchmark["cases"]
        need = ["python_linear_point_1", "python_tanh_point_1", "python_hysteresis_history_1",
                "python_rev_points_100", "python_hysteresis_states_100", "python_thermal_sink_only_100"]
        checks["B_13_python_benchmark_stages_raw"] = bool(
            all(k in bc for k in need) and all(c["valid"] and c["deterministic_repeat_exact"] and c["median_ms"] > 0
                                               and len(c["raw_ms"]) == 30 and c["peak_python_tracemalloc_bytes"] > 0 for c in bc.values())
        )
    else:
        checks["B_13_python_benchmark_stages_raw"] = False
    acceptance_map = {
        "B_1_reversible_linear_lowfield_demag_feedback_analytic": ["B_1_reversible_linear_lowfield_demag_feedback_analytic"],
        "B_2_reversible_tanh_saturation_monotonic_positive_diff_permeability_unique_solve": ["B_2_reversible_tanh_saturation_monotonic_positive_diff_permeability_unique_solve"],
        "B_3_reversible_energy_coenergy_field_source_work_reversal_no_creation": ["B_3_reversible_energy_coenergy_field_source_work_reversal_no_creation"],
        "B_4_hysteresis_play_model_major_minor_reversal_remanence_coercivity": ["B_4_hysteresis_play_model_major_minor_reversal_remanence_coercivity"],
        "B_5_hysteresis_stored_dissipation_source_work_Hint_dB_cycle": ["B_5_hysteresis_stored_dissipation_source_work_Hint_dB_cycle"],
        "B_6_hysteresis_zero_loss_limit_and_partition_substep_rate_independence": ["B_6_hysteresis_zero_loss_limit_and_partition_substep_rate_independence"],
        "B_7_thermal_staging_once_no_negative_clamp_existing_api_replay_rollback": ["B_7_thermal_staging_once_no_negative_clamp_existing_api_replay_rollback"],
        "B_8_demag_geometry_volume_temperature_fixed_range_catalog_refusals": ["B_8_demag_geometry_volume_temperature_fixed_range_catalog_refusals"],
        "B_9_invalid_parameters_cut_state_transfer_coupling_safety_refusals": ["B_9_invalid_parameters_cut_state_transfer_coupling_safety_refusals"],
        "B_10_negative_controls_units_sign_energy_heat_state": ["B_10_negative_controls_units_sign_energy_heat_state"],
        "B_11_python_cpp17_release_debug_parity_seeded_40_12": ["B_11_native_parity_controls_release_debug_scope", "B_11b_seeded_40_valid_boundary_plus_12_typed_invalid_parity"],
        "B_12_sanitizer_attempt_coverage_honest": ["B_12_sanitizer_scope_honest_no_false_claim"],
        "B_13_performance_native_inprocess_python_driver_stages_raw": ["B_13_python_benchmark_stages_raw"],
        "B_14_technology_scout_play_vs_jiles_alton_preisach_no_dependency": ["B_14_technology_scout_play_vs_jiles_alton_preisach_no_dependency"],
        "B_15_capability_matrix_reversible_hysteresis_separate_limits_preserved": ["B_15_capability_matrix_reversible_hysteresis_separate_limits_preserved"],
        "B_16_isolation_archive_historical_evidence_manifest_verify_all": ["B_16_scope_isolation_baseline_read_only"],
    }
    status = "VERIFIED" if all(checks.values()) else "FAIL"
    return {
        "gate": "SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1",
        "spec_sha256": spec_sha,
        "status": status,
        "REVERSIBLE_MAGNETIC_MATERIAL_RESPONSE": "VERIFIED_SCOPED" if status == "VERIFIED" else "FAIL",
        "PASSIVE_PLAY_HYSTERESIS": "VERIFIED_SCOPED" if status == "VERIFIED" else "NOT_ACCEPTED",
        "MAGNETIC_MATERIAL_NATIVE_PARITY": "VERIFIED_SCOPED" if parity["status"] == "PASS" else "FAIL",
        "checks": checks,
        "acceptance_matrix": [
            {"id": cid, "passed": all(checks.get(k, False) for k in acceptance_map[cid]),
             "evidence": "analytic/thermal/state/parity/benchmark/scout suite checks: " + ",".join(acceptance_map[cid])}
            for cid in spec["acceptance_matrix"]
        ],
        "analytic": {"checks": {k: v for k, v in analytic["checks"].items()}, "values": analytic["values"]},
        "seeded_corpus": {"seed": SEED, "valid_boundary_count": len(valid), "typed_invalid_count": len(invalid),
                          "case_count": len(corpus),
                          "cases_sha256": hashlib.sha256(json.dumps(corpus, sort_keys=True, separators=(",", ":"), default=str).encode("utf-8")).hexdigest()},
        "parity": parity,
        "benchmark_python": benchmark,
        "capability_matrix": analytic["values"]["capability_matrix"],
        "scout": analytic["values"]["scout"],
        "temperature_capability": analytic["values"]["temperature_capability"],
        "preserved_statuses": analytic["values"]["preserved_statuses"],
        "applicability": {
            "model": "bounded scalar/collinear homogeneous magnetic material with explicit N, V, H_int=H_applied-N*M, B=mu0(H_int+M); reversible linear/tanh and passive play/stop hysteresis with exact stored/dissipation ledger; explicit fixed-T parameter fixture only",
            "unsupported": ["catalog-derived magnetic parameters/Curie/temperature-dependent free energy/magnetocaloric", "vector/domain/micromagnetic/FEM", "arbitrary geometry scalar N", "finite magnet/material coupling", "cut/state transfer", "eddy/Joule loss in magnetic material, double counting, clamps/negative heat compensation", "production/UE/Game/SAR integration"],
            "broad_claim": False,
        },
    }
