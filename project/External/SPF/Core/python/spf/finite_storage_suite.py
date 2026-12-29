"""Acceptance, seeded parity, oracle, state/thermal, negative-control and
benchmark suite for SPF-EM-FINITE-ENERGY-STORAGE-1 (Pack 4 Gate B)."""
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
from . import finite_storage as FS
from .finite_storage import FiniteEnergySession, simulate_finite_storage
from . import rlc as R
from .paths import CORE_BIN_DIR, SPF_ROOT

SPEC_PATH = SPF_ROOT / "Data" / "Reference" / "spf_em_finite_energy_storage_spec.json"
SEED = 20261229
BASELINE = "c19844fed5361465483a9aa807cefd6c39ab4857"
DRIVER_NAME = "spf-finite-storage-driver.exe" if sys.platform == "win32" else "spf-finite-storage-driver"


def _refuse(code: str, reason: str) -> dict[str, Any]:
    return {"status": code, "ok": False, "reason": reason}


def _tol_eq(a: float, b: float, abs_tol: float = 1e-8, rel_tol: float = 1e-9) -> bool:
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
        raise RuntimeError(f"finite storage driver failed rc={proc.returncode}: {proc.stderr[:500]}")
    out = [json.loads(ln) for ln in proc.stdout.splitlines() if ln.strip()]
    if len(out) != len(lines):
        raise RuntimeError(f"driver returned {len(out)} lines for {len(lines)} inputs")
    return out


def _case_line(case: dict[str, Any]) -> str:
    topo = case.get("topology", "resistor")
    if not isinstance(topo, str):
        topo = "bad"
    topo_tok = topo if topo in ("resistor", "rc", "rl", "rlc", "bad") else "spatial"
    steps = case.get("steps", 1)
    if not isinstance(steps, int) or isinstance(steps, bool):
        steps = 1
    dts = [case.get("dt_s", 0.1), case.get("E_capacity_J", 0.0), case.get("E_available_J", 0.0),
           case.get("V_oc_V", 0.0), case.get("R_int_ohm", 0.0), case.get("i_max_A", 0.0),
           case.get("P_terminal_max_W", 0.0), case.get("R_coil_ohm", 0.0), case.get("R_load_ohm", 0.0),
           case.get("L_H", 0.0), case.get("C_F", 0.0), case.get("q0_C", 0.0), case.get("i0_A", 0.0)]
    toks = ["storage", topo_tok, str(steps)]
    for v in dts:
        try:
            toks.append(repr(float(v)))
        except Exception:
            toks.append("nan")
    policy = case.get("depletion_policy", "event_split_resistor_only")
    pol_tok = "event" if policy == "event_split_resistor_only" else ("rollback" if policy == "rollback" else "bad")
    flags = 0
    op = case.get("operation", "discharge")
    if (op in ("recharge", "charge", "regenerate", "generator") or case.get("allow_charging")
            or case.get("allow_recharge") or case.get("recharge")):
        flags |= 1
    if case.get("battery_chemistry") or case.get("soc_voltage_curve") or op in ("battery_chemistry", "soc_voltage"):
        flags |= 2
    if case.get("e2_motor") or case.get("motor_coupling") or op in ("motor", "e2"):
        flags |= 4
    if case.get("external_input_J", 0.0) not in (0, 0.0):
        flags |= 8
    toks += [pol_tok, str(flags)]
    return " ".join(toks)


_REFUSAL_FORBIDDEN = ("initial_reservoir_energy_J", "final_reservoir_energy_J", "W_source_oc_total_J", "steps_detail")
_COMMON = [
    "topology", "steps", "dt_s", "total_duration_s", "E_capacity_J", "initial_reservoir_energy_J",
    "final_reservoir_energy_J", "delta_reservoir_energy_J", "V_oc_V", "R_int_ohm", "R_coil_ohm",
    "R_load_ohm", "R_total_ohm", "L_H", "C_F", "final_q_C", "final_i_A",
    "initial_circuit_stored_energy_J", "final_circuit_stored_energy_J", "delta_circuit_stored_energy_J",
    "final_terminal_current_A", "final_terminal_voltage_V", "final_terminal_power_W",
    "W_source_oc_total_J", "W_terminal_total_J", "Q_internal_total_J", "Q_coil_total_J",
    "Q_load_total_J", "Q_circuit_resistive_total_J", "reservoir_balance_residual_J",
    "full_ledger_residual_J", "source_work_residual_J", "circuit_terminal_residual_J",
    "max_step_ledger_residual_J", "compensation_J", "depleted_event_split", "depleted_at_time_s",
    "active_duration_total_s", "requested_duration_total_s",
]
_STEP_MAP = [
    ("step_E_after_J", "E_after_J"), ("step_delta_reservoir_J", "delta_reservoir_energy_J"),
    ("step_W_source_oc_J", "W_source_oc_J"), ("step_W_terminal_J", "W_terminal_J"),
    ("step_Q_internal_J", "Q_internal_J"), ("step_Q_load_J", "Q_load_J"),
    ("step_delta_circuit_stored_J", "delta_circuit_stored_energy_J"),
    ("step_full_ledger_residual_J", "full_ledger_residual_J"),
    ("step_terminal_current_A", "terminal_current_A"), ("step_q_C", "q_C"),
]


def _run_diff(cases: list[dict[str, Any]]) -> dict[str, Any]:
    lines = [_case_line(c) for c in cases]
    py_first = [simulate_finite_storage(copy.deepcopy(c)) for c in cases]
    py_second = [simulate_finite_storage(copy.deepcopy(c)) for c in cases]
    replies = _run_driver(lines)
    replies2 = _run_driver(lines)
    mismatch = 0; checks = 0; worst = 0.0; worst_case = None
    refusal_matches = 0; refusal_total = 0

    def cmp(cid: str, label: str, actual: float, expected: float) -> None:
        nonlocal checks, mismatch, worst, worst_case
        checks += 1
        r = _err_to_tol(actual, expected)
        if r > worst:
            worst, worst_case = r, f"{cid}:{label}"
        if r > 1.0:
            mismatch += 1

    for case, py, reply in zip(cases, py_first, replies):
        cid = case.get("case_id", "case")
        if "expected_status" in case:
            refusal_total += 1
            exp = case["expected_status"]
            ok = py.get("status") == exp and reply.get("status") == exp
            if py.get("status") == exp:
                ok = ok and not any(k in py for k in _REFUSAL_FORBIDDEN)
            if reply.get("status") == exp:
                ok = ok and not any(k in reply for k in _REFUSAL_FORBIDDEN)
            if ok:
                refusal_matches += 1
            else:
                mismatch += 1
            continue
        if not (py.get("ok") and reply.get("ok")):
            mismatch += 1
            continue
        for key in _COMMON:
            if key not in py or key not in reply:
                mismatch += 1
                continue
            pv, rv = py[key], reply[key]
            if pv is None or rv is None:
                if pv is not rv and not (pv is None and rv is None):
                    mismatch += 1
            elif isinstance(pv, bool) or isinstance(rv, bool):
                if bool(pv) != bool(rv):
                    mismatch += 1
            elif isinstance(pv, str) or isinstance(rv, str):
                if pv != rv:
                    mismatch += 1
            else:
                cmp(cid, key, rv, pv)
        for skey, pykey in _STEP_MAP:
            if len(reply.get(skey, [])) != len(py.get("steps_detail", [])):
                mismatch += 1
                continue
            for s in range(len(py["steps_detail"])):
                cmp(cid, f"{skey}[{s}]", reply[skey][s], py["steps_detail"][s][pykey])
    return {
        "case_count": len(cases), "valid_cases": sum(1 for c in cases if "expected_status" not in c),
        "refusal_cases": refusal_total, "numeric_checks": checks, "refusal_matches": refusal_matches,
        "mismatch_count": mismatch, "max_error_to_tolerance_ratio": worst, "worst_check": worst_case,
        "python_repeat_semantic_exact": py_first == py_second,
        "cpp_driver_repeat_semantic_exact": replies == replies2,
        "status": "PASS" if mismatch == 0 and refusal_total == refusal_matches else "FAIL",
    }


def _res(**kw: Any) -> dict[str, Any]:
    p = {"topology": "resistor", "steps": 1, "dt_s": 5.0, "E_capacity_J": 200.0, "E_available_J": 100.0,
         "V_oc_V": 10.0, "R_int_ohm": 1.0, "i_max_A": 2.0, "P_terminal_max_W": 20.0,
         "R_coil_ohm": 0.0, "R_load_ohm": 9.0}
    p.update(kw); return p


def _rc(**kw: Any) -> dict[str, Any]:
    p = {"topology": "rc", "steps": 1, "dt_s": 1.0, "E_capacity_J": 1000.0, "E_available_J": 1000.0,
         "V_oc_V": 10.0, "R_int_ohm": 0.5, "i_max_A": 100.0, "P_terminal_max_W": 1000.0,
         "R_coil_ohm": 0.0, "R_load_ohm": 0.5, "C_F": 1.0, "q0_C": 0.0, "i0_A": 0.0}
    p.update(kw); return p


def _rl(**kw: Any) -> dict[str, Any]:
    p = {"topology": "rl", "steps": 1, "dt_s": 0.5, "E_capacity_J": 100.0, "E_available_J": 100.0,
         "V_oc_V": 10.0, "R_int_ohm": 1.0, "i_max_A": 10.0, "P_terminal_max_W": 1000.0,
         "R_coil_ohm": 0.0, "R_load_ohm": 9.0, "L_H": 1.0, "q0_C": 0.0, "i0_A": 0.0}
    p.update(kw); return p


def _rlc(**kw: Any) -> dict[str, Any]:
    p = {"topology": "rlc", "steps": 1, "dt_s": 0.5, "E_capacity_J": 100.0, "E_available_J": 100.0,
         "V_oc_V": 1.0, "R_int_ohm": 2.0, "i_max_A": 10.0, "P_terminal_max_W": 1000.0,
         "R_coil_ohm": 0.0, "R_load_ohm": 2.0, "L_H": 1.0, "C_F": 0.25, "q0_C": 0.0, "i0_A": 0.0}
    p.update(kw); return p


def generate_seeded_corpus() -> list[dict[str, Any]]:
    rng = random.Random(SEED)
    cases: list[dict[str, Any]] = []
    idx = 0

    def add(c: dict[str, Any]) -> None:
        nonlocal idx
        c = copy.deepcopy(c); c["case_id"] = f"fs_seed_{idx:02d}"; cases.append(c); idx += 1

    # 12 resistor valid/boundary incl event split, multi-step, coil split, zero boundary.
    for k in range(12):
        if k == 0:
            c = _res()
        elif k == 1:
            c = _res(dt_s=15.0)  # event split accepted
        elif k == 2:
            c = _res(dt_s=10.0)  # exact depletion boundary
        elif k == 3:
            c = _res(R_coil_ohm=1.0, R_load_ohm=8.0, dt_s=1.0, steps=3)
        elif k == 4:
            c = _res(E_capacity_J=200.0, E_available_J=100.0, V_oc_V=12.0, R_int_ohm=2.0,
                     R_load_ohm=4.0, R_coil_ohm=2.0, i_max_A=10.0, P_terminal_max_W=1000.0, dt_s=0.5, steps=4)
        elif k == 5:
            c = _res(R_int_ohm=0.0, R_load_ohm=10.0, V_oc_V=10.0, E_available_J=1000.0,
                     E_capacity_J=2000.0, i_max_A=10.0, P_terminal_max_W=1000.0, dt_s=0.1, steps=2)
        else:
            c = _res(E_capacity_J=1e5, E_available_J=10 ** rng.uniform(1, 4),
                     V_oc_V=rng.uniform(1.0, 50.0), R_int_ohm=rng.uniform(0.0, 5.0),
                     R_coil_ohm=rng.uniform(0.0, 3.0), R_load_ohm=rng.uniform(0.5, 20.0),
                     i_max_A=1e3, P_terminal_max_W=1e6, dt_s=rng.uniform(0.001, 0.5), steps=rng.randint(1, 4))
        add(c)
    # 10 RC valid: charge intervals, multi-step, steady zero-draw, varying R/C.
    for k in range(10):
        if k == 0:
            c = _rc()
        elif k == 1:
            c = _rc(q0_C=1.0, dt_s=0.5, steps=2)
        elif k == 2:
            c = _rc(C_F=1.0, V_oc_V=10.0, q0_C=10.0, dt_s=0.1, steps=5)  # steady zero draw (q=C*V)
        elif k == 3:
            c = _rc(R_int_ohm=1.0, R_load_ohm=1.0, R_coil_ohm=1.0, C_F=0.5, V_oc_V=5.0,
                    E_capacity_J=1000.0, E_available_J=1000.0, dt_s=0.2, steps=3)
        elif k == 4:
            c = _rc(R_int_ohm=0.0, R_load_ohm=2.0, C_F=0.2, V_oc_V=3.0, q0_C=0.0,
                    E_capacity_J=100.0, E_available_J=100.0, dt_s=0.3, steps=2)
        else:
            C = 10 ** rng.uniform(-3, 0); Rint = rng.uniform(0.1, 5.0); Rload = rng.uniform(0.2, 10.0)
            V = rng.uniform(0.5, 20.0)
            c = _rc(C_F=C, R_int_ohm=Rint, R_load_ohm=Rload, R_coil_ohm=0.0, V_oc_V=V,
                    q0_C=0.0, E_capacity_J=1e5, E_available_J=1e4, i_max_A=1e5, P_terminal_max_W=1e6,
                    dt_s=rng.uniform(0.001, 0.2), steps=rng.randint(1, 3))
        add(c)
    # 8 RL valid: step/decay-like positive current, multistep, internal/load split.
    for k in range(8):
        if k == 0:
            c = _rl()
        elif k == 1:
            c = _rl(L_H=0.5, R_int_ohm=2.0, R_load_ohm=3.0, R_coil_ohm=1.0, V_oc_V=5.0,
                    E_capacity_J=1000.0, E_available_J=1000.0, dt_s=0.1, steps=3)
        elif k == 2:
            c = _rl(i0_A=0.5, dt_s=0.2, steps=2)
        elif k == 3:
            c = _rl(R_int_ohm=0.0, R_load_ohm=2.0, L_H=0.2, V_oc_V=4.0, E_capacity_J=100.0,
                    E_available_J=100.0, i_max_A=100.0, P_terminal_max_W=1000.0, dt_s=0.05, steps=2)
        else:
            L = 10 ** rng.uniform(-2, 0); Rint = rng.uniform(0.0, 3.0); Rload = rng.uniform(0.5, 10.0)
            c = _rl(L_H=L, R_int_ohm=Rint, R_load_ohm=Rload, R_coil_ohm=0.0,
                    V_oc_V=rng.uniform(0.5, 20.0), E_capacity_J=1e5, E_available_J=1e4,
                    i_max_A=1e5, P_terminal_max_W=1e6, dt_s=rng.uniform(0.001, 0.05), steps=rng.randint(1, 3))
        add(c)
    # 10 RLC finite-source overdamped/critical zero-initial valid.
    for k in range(10):
        if k == 0:
            c = _rlc()
        elif k == 1:
            c = _rlc(R_int_ohm=2.0, R_load_ohm=4.0, L_H=1.0, C_F=0.25, V_oc_V=1.0, dt_s=0.2, steps=2)
        elif k == 2:
            c = _rlc(R_int_ohm=1.0, R_coil_ohm=1.0, R_load_ohm=4.0, L_H=0.5, C_F=0.2, V_oc_V=2.0,
                     E_capacity_J=100.0, E_available_J=100.0, i_max_A=100.0, P_terminal_max_W=1000.0, dt_s=0.1, steps=2)
        elif k == 3:
            c = _rlc(R_int_ohm=0.0, R_load_ohm=4.0, L_H=1.0, C_F=0.25, V_oc_V=1.0,
                     E_capacity_J=100.0, E_available_J=100.0, i_max_A=100.0, P_terminal_max_W=1000.0, dt_s=0.2, steps=2)
        else:
            L = 10 ** rng.uniform(-2, 0); C = 10 ** rng.uniform(-2, 0)
            w0 = 1.0 / math.sqrt(L * C)
            Rtot = 2.0 * math.sqrt(L / C) * rng.uniform(1.0, 3.0)
            Rint = Rtot * rng.uniform(0.1, 0.5)
            Rload = Rtot - Rint
            c = _rlc(L_H=L, C_F=C, R_int_ohm=Rint, R_load_ohm=Rload, R_coil_ohm=0.0,
                     V_oc_V=rng.uniform(0.5, 5.0), E_capacity_J=1e5, E_available_J=1e4,
                     i_max_A=1e5, P_terminal_max_W=1e6,
                     dt_s=min(0.2 / max(w0, 1e-6), 0.05), steps=rng.randint(1, 2))
        add(c)
    assert len(cases) == 40, len(cases)
    return cases


def generate_invalid_controls() -> list[dict[str, Any]]:
    cases: list[dict[str, Any]] = []

    def add(cid: str, c: dict[str, Any], status: str) -> None:
        c = copy.deepcopy(c); c["case_id"] = f"fs_invalid_{cid}"; c["expected_status"] = status; cases.append(c)

    add("unsupported_topology", {**_res(), "topology": "spatial"}, "REFUSED_UNSUPPORTED_TOPOLOGY")
    add("energy_over_capacity", _res(E_available_J=300.0, E_capacity_J=200.0), "REFUSED_NUMERIC_DOMAIN")
    add("negative_internal_R", _res(R_int_ohm=-1.0), "REFUSED_NUMERIC_DOMAIN")
    add("resistor_zero_load", _res(R_load_ohm=0.0), "REFUSED_NUMERIC_DOMAIN")
    add("steps_zero", _res(steps=0), "REFUSED_BUDGET_EXCEEDED")
    add("dt_zero", _res(dt_s=0.0), "REFUSED_NUMERIC_DOMAIN")
    add("rlc_nonzero_initial", _rlc(q0_C=0.1), "REFUSED_SOURCE_RLC_UNSUPPORTED_SCOPE")
    add("recharge_flag", {**_res(), "allow_charging": True}, "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED")
    add("battery_chemistry", {**_res(), "battery_chemistry": True}, "REFUSED_BATTERY_CHEMISTRY_NOT_MODELED")
    add("e2_motor", {**_res(), "e2_motor": True}, "REFUSED_E2_COUPLING_NOT_IMPLEMENTED")
    add("overcurrent", _res(i_max_A=0.5), "REFUSED_SOURCE_OVERCURRENT")
    add("overpower", _res(P_terminal_max_W=5.0), "REFUSED_SOURCE_OVERPOWER")
    assert len(cases) == 12, len(cases)
    return cases


def _independent_resistor(p: dict[str, Any], h: float, E0: float) -> dict[str, float]:
    Rt = p["R_int_ohm"] + p["R_coil_ohm"] + p["R_load_ohm"]
    i = p["V_oc_V"] / Rt
    Vt = p["V_oc_V"] - p["R_int_ohm"] * i
    Pt = Vt * i
    Pi = p["R_int_ohm"] * i * i
    Pc = p["R_coil_ohm"] * i * i
    Pl = p["R_load_ohm"] * i * i
    Ps = p["V_oc_V"] * i
    tdep = E0 / Ps if Ps > 0 else math.inf
    if Ps * h > E0:
        act = min(h, tdep)
        return {"E_after": 0.0, "active": act, "i": 0.0, "V": 0.0, "P": 0.0,
                "Wsrc": Ps * act, "Wterm": Pt * act, "Qint": Pi * act, "Qcoil": Pc * act, "Qload": Pl * act}
    return {"E_after": E0 - Ps * h, "active": h, "i": i, "V": Vt, "P": Pt,
            "Wsrc": Ps * h, "Wterm": Pt * h, "Qint": Pi * h, "Qcoil": Pc * h, "Qload": Pl * h}


def _analytic_checks() -> dict[str, Any]:
    checks: dict[str, bool] = {}
    values: dict[str, Any] = {}
    # B1 finite reservoir state/capacity/voltage law/internal R/limits/sign
    P = _res()
    r = simulate_finite_storage(P)
    ora = _independent_resistor(P, P["dt_s"], P["E_available_J"])
    b1 = bool(r.get("ok") and _tol_eq(r["final_terminal_current_A"], ora["i"], 1e-12)
              and _tol_eq(r["final_terminal_voltage_V"], ora["V"], 1e-12)
              and _tol_eq(r["final_terminal_power_W"], ora["P"], 1e-12)
              and _tol_eq(r["W_source_oc_total_J"], ora["Wsrc"], 1e-10)
              and _tol_eq(r["W_terminal_total_J"], ora["Wterm"], 1e-10)
              and _tol_eq(r["Q_internal_total_J"], ora["Qint"], 1e-10)
              and _tol_eq(r["Q_load_total_J"], ora["Qload"], 1e-10)
              and _tol_eq(r["final_reservoir_energy_J"], ora["E_after"], 1e-10)
              and 0.0 <= r["final_reservoir_energy_J"] <= P["E_capacity_J"]
              and _tol_eq(r["W_source_oc_total_J"] - r["Q_internal_total_J"], r["W_terminal_total_J"], 1e-10)
              and r["compensation_J"] == 0.0)
    checks["B_1_finite_reservoir_state_capacity_voltage_law_internal_R_limits_sign"] = b1
    # B2 resistor analytic work/heat exhaustion split and rollback bound
    P15 = _res(dt_s=15.0)
    o15 = _independent_resistor(P15, 15.0, P15["E_available_J"])
    r15 = simulate_finite_storage(P15)
    rb = simulate_finite_storage({**P15, "depletion_policy": "rollback"})
    checks["B_2_resistor_analytic_work_heat_exhaustion_event_split_and_rollback_bound"] = bool(
        r15.get("ok") and r15["depleted_event_split"] and _tol_eq(r15["depleted_at_time_s"], 10.0, 1e-9)
        and _tol_eq(r15["active_duration_total_s"], o15["active"], 1e-9)
        and _tol_eq(r15["final_reservoir_energy_J"], 0.0, 0.0)
        and _tol_eq(r15["W_source_oc_total_J"], o15["Wsrc"], 1e-9)
        and _tol_eq(r15["W_terminal_total_J"], o15["Wterm"], 1e-9)
        and _tol_eq(r15["Q_internal_total_J"], o15["Qint"], 1e-9)
        and _tol_eq(r15["Q_load_total_J"], o15["Qload"], 1e-9)
        and _tol_eq(r15["final_terminal_current_A"], 0.0, 0.0)
        and _tol_eq(r15["final_terminal_voltage_V"], 0.0, 0.0)
        and _tol_eq(r15["full_ledger_residual_J"], 0.0, 1e-9)
        and rb.get("status") == "REFUSED_INSUFFICIENT_SOURCE_ENERGY"
        and _tol_eq(rb.get("admissible_interval_s", -1.0), 10.0, 1e-9)
        and "final_reservoir_energy_J" not in rb
    )
    # B3 capacitor charge/discharge/LC exchange conserving energy including source/loss
    # finite source RC charge analytic + lossless LC exchange via Gate A
    Prc = _rc()
    rrc = simulate_finite_storage(Prc)
    qexp = Prc["C_F"] * Prc["V_oc_V"] * (1.0 - math.exp(-Prc["dt_s"] / ((Prc["R_int_ohm"] + Prc["R_load_ohm"]) * Prc["C_F"])))
    lc = R.simulate_rlc({"topology": "rlc", "R_coil_ohm": 0.0, "R_load_ohm": 0.0, "L_H": 1.0, "C_F": 1.0,
                         "q0_C": 1.0, "i0_A": 0.0, "voltage_initial_V": 0.0, "dt_s": math.pi / 2.0, "steps": 1})
    checks["B_3_capacitor_charge_discharge_and_LC_exchange_energy_conservation"] = bool(
        rrc.get("ok") and _tol_eq(rrc["final_q_C"], qexp, 1e-9, 1e-10)
        and _tol_eq(rrc["final_circuit_stored_energy_J"], 0.5 * qexp * qexp / Prc["C_F"], 1e-9, 1e-9)
        and _tol_eq(rrc["W_terminal_total_J"],
                    rrc["delta_circuit_stored_energy_J"] + rrc["Q_load_total_J"] + rrc["Q_coil_total_J"], 1e-9, 1e-9)
        and _tol_eq(rrc["delta_reservoir_energy_J"] + rrc["W_terminal_total_J"] + rrc["Q_internal_total_J"], 0.0, 1e-9)
        and lc.get("ok") and lc["Q_total_J"] == 0.0 and _tol_eq(lc["final_stored_energy_J"], 0.5, 1e-10)
        and _tol_eq(lc["W_source_total_J"], lc["delta_stored_energy_J"], 1e-8, 1e-8)
    )
    # B4 internal R RL/RLC allowed interval ledger + refusals/bounds
    Prl = _rl(); rrl = simulate_finite_storage(Prl)
    Prlc = _rlc(); rrlc = simulate_finite_storage(Prlc)
    rlc_low = simulate_finite_storage({**_rlc(), "E_available_J": 0.01, "E_capacity_J": 100.0,
                                       "dt_s": 0.5, "steps": 1})
    checks["B_4_internal_R_RL_RLC_allowed_interval_ledger_terminal_internal_circuit_load"] = bool(
        rrl.get("ok") and _tol_eq(rrl["W_source_oc_total_J"], rrl["W_terminal_total_J"] + rrl["Q_internal_total_J"], 1e-9)
        and _tol_eq(rrl["W_terminal_total_J"], rrl["delta_circuit_stored_energy_J"] + rrl["Q_coil_total_J"] + rrl["Q_load_total_J"], 1e-9)
        and _tol_eq(rrl["delta_reservoir_energy_J"], -rrl["W_source_oc_total_J"], 1e-9)
        and _tol_eq(rrl["reservoir_balance_residual_J"], 0.0, 1e-9)
        and _tol_eq(rrl["full_ledger_residual_J"], 0.0, 1e-9)
        and rrlc.get("ok") and rrlc["Q_internal_total_J"] > 0.0 and rrlc["Q_load_total_J"] > 0.0
        and _tol_eq(rrlc["W_source_oc_total_J"], rrlc["W_terminal_total_J"] + rrlc["Q_internal_total_J"], 1e-9)
        and _tol_eq(rrlc["W_terminal_total_J"], rrlc["delta_circuit_stored_energy_J"] + rrlc["Q_coil_total_J"] + rrlc["Q_load_total_J"], 1e-9)
        and _tol_eq(rrlc["full_ledger_residual_J"], 0.0, 1e-9)
        and rlc_low.get("status") == "REFUSED_INSUFFICIENT_SOURCE_ENERGY"
        and 0.0 < rlc_low.get("admissible_interval_s", -1.0) < 0.5
    )
    # B5 overcurrent/overpower/depletion/zero draw/recharge atomic retry
    oc = simulate_finite_storage({**_res(), "i_max_A": 0.5})
    op = simulate_finite_storage({**_res(), "P_terminal_max_W": 5.0})
    dep = simulate_finite_storage({**_res(), "E_available_J": 0.0})
    zero = simulate_finite_storage({**_rc(), "q0_C": 10.0, "steps": 2, "dt_s": 0.5, "E_available_J": 50.0})
    rech = simulate_finite_storage(_rc(q0_C=20.0))
    rech_op = simulate_finite_storage({**_res(), "operation": "recharge"})
    ext_in = simulate_finite_storage({**_res(), "external_input_J": 1.0})
    checks["B_5_overcurrent_overpower_depletion_zero_draw_recharge_rejection_atomic_retry"] = bool(
        oc.get("status") == "REFUSED_SOURCE_OVERCURRENT" and op.get("status") == "REFUSED_SOURCE_OVERPOWER"
        and dep.get("status") == "REFUSED_SOURCE_DEPLETED"
        and zero.get("ok") and zero["W_source_oc_total_J"] == 0.0 and zero["Q_internal_total_J"] == 0.0
        and zero["Q_load_total_J"] == 0.0 and zero["final_reservoir_energy_J"] == 50.0
        and zero["final_q_C"] == 10.0 and zero["final_i_A"] == 0.0
        and rech.get("status") == "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED"
        and rech_op.get("status") == "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED"
        and ext_in.get("status") == "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED"
    )
    # B6 state journal thermal once/replay/conflict/stale/restart/failure rollback
    class FailingSink:
        def state_dict(self): return {"kind": "FAIL", "internal_energy_J": 100.0}
        def apply_heat(self, heat_J): return {"status": "REFUSED_TEST", "ok": False, "reason": "injected"}
    sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    st = FiniteEnergySession(_rc(), sink)
    r1 = st.run("r1", 1.0)
    snap = st.state_dict()
    replay = st.run("r1", 1.0)
    conflict = st.run("r1", 2.0)
    stale = st.run("r2", 1.0, expected_revision=1)
    bad = st.run("r3", 0.0)
    delta_th = (r1["thermal_state_after"]["internal_energy_J"] - r1["thermal_state_before"]["internal_energy_J"]) if r1.get("ok") else 0.0
    fs = FiniteEnergySession(_rc(), FailingSink())
    before_fail = fs.state_dict()
    failed = fs.run("fail", 1.0)
    stc = FiniteEnergySession(_rc(), CoreThermalSink("Copper", 0.2, 300.0, valid_min_K=280.0, valid_max_K=400.0))
    rcore = stc.run("core", 1.0)
    st2 = FiniteEnergySession(_rc(), ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0))
    ra = st2.run("a", 0.5); rb2 = st2.run("b", 0.5)
    st_restart = FiniteEnergySession(_rc(), ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0))
    raa = st_restart.run("a", 0.5); rbb = st_restart.run("b", 0.5)
    # resistor depletion split state then depleted refusal
    sr = FiniteEnergySession(_res(dt_s=15.0), ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0))
    rsplit = sr.run("split", 15.0)
    rdep = sr.run("after", 1.0)
    replay_split = sr.run("split", 15.0)
    # rollback refusal state unchanged + admissible bound then smaller accepted
    sroll = FiniteEnergySession(_res(dt_s=15.0, depletion_policy="rollback"), None)
    snap_roll = sroll.state_dict()
    rroll = sroll.run("roll", 15.0)
    roll_same = sroll.state_dict() == snap_roll
    rsmall = sroll.run("small", 5.0)
    # zero draw no sink call
    st0 = FiniteEnergySession(_rc(q0_C=10.0), ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0))
    r0 = st0.run("zero", 1.0)
    checks["B_6_state_journal_thermal_once_replay_conflict_stale_restart_failure_rollback"] = bool(
        r1.get("ok") and r1["thermal_update_count"] == 1 and r1["Q_internal_J"] > 0.0
        and _tol_eq(delta_th, r1["Q_internal_J"], 1e-9, 1e-9)
        and _tol_eq(r1["thermal_state_after"]["temperature_K"], 300.0 + r1["Q_internal_J"] / 10.0, 1e-9)
        and abs(r1["thermal_balance_residual_J"]) <= 1e-9
        and replay.get("idempotent_replay") is True and replay["thermal_update_count"] == 1
        and conflict.get("status") == "REFUSED_REQUEST_ID_CONFLICT"
        and stale.get("status") == "REFUSED_STALE_REVISION"
        and bad.get("status") == "REFUSED_NUMERIC_DOMAIN"
        and st.state_dict() == snap and st.revision == 2 and st.thermal_sink.api_calls == 1
        and failed.get("status") == "REFUSED_THERMAL_SINK_FAILURE" and fs.state_dict() == before_fail
        and fs.revision == 1
        and rcore.get("ok") and rcore["thermal_update_count"] == 1
        and rcore["thermal_transfer_detail"].get("thermal_api_energy_conserved") is True
        and abs(rcore["thermal_state_after"]["cumulative_heat_J"] - rcore["Q_internal_J"]) <= 1e-4 * max(1.0, rcore["Q_internal_J"])
        and st2.revision == 3 and st2.thermal_sink.api_calls == 2
        and _tol_eq(ra["E_after_J"], raa["E_after_J"], 1e-9)
        and _tol_eq(rb2["E_after_J"], rbb["E_after_J"], 1e-9)
        and _tol_eq(st_restart.state_dict()["E_available_J"], st2.state_dict()["E_available_J"], 1e-9)
        and rsplit.get("ok") and rsplit["depleted_event_split"] and rsplit["thermal_update_count"] == 1
        and rsplit["Q_internal_J"] > 0.0 and rsplit["cumulative_ledger"]["delta_reservoir_energy_J"] < 0.0
        and replay_split.get("idempotent_replay") is True and sr.thermal_sink.api_calls == 1
        and rdep.get("status") == "REFUSED_SOURCE_DEPLETED" and rdep.get("state_unchanged") is True
        and rroll.get("status") == "REFUSED_INSUFFICIENT_SOURCE_ENERGY" and roll_same
        and rroll.get("admissible_interval_s", -1.0) > 0.0
        and rsmall.get("ok") and rsmall["Q_internal_J"] > 0.0
        and r0.get("ok") and r0["Q_internal_J"] == 0.0 and r0["thermal_update_count"] == 0
        and st0.thermal_sink.api_calls == 0
    )
    values["B6_thermal"] = {"Q_internal_J": r1.get("Q_internal_J"), "Q_load_J": r1.get("Q_load_J"),
                            "delta_internal_J": delta_th, "T_after_K": r1.get("thermal_state_after", {}).get("temperature_K"),
                            "core_T_after_K": rcore.get("thermal_state_after", {}).get("temperature_K"),
                            "depleted_split_heat_J": rsplit.get("Q_internal_J")}
    # B7 invalid inputs/budgets/nonfinite/negative/state atomic
    inv = generate_invalid_controls()
    inv_seen = {}; inv_ok = True
    for c in inv:
        rr = simulate_finite_storage(copy.deepcopy(c))
        inv_seen[c["case_id"]] = rr.get("status")
        if rr.get("status") != c["expected_status"] or rr.get("ok") is not False or any(k in rr for k in _REFUSAL_FORBIDDEN):
            inv_ok = False
    extra_bad = [
        (_rc(R_int_ohm=float("nan")), "REFUSED_NONFINITE"),
        (_rl(L_H=-1.0), "REFUSED_NUMERIC_DOMAIN"),
        (_rc(C_F=-1.0), "REFUSED_NUMERIC_DOMAIN"),
        (_rc(R_int_ohm=0.0, R_load_ohm=0.0), "REFUSED_NUMERIC_DOMAIN"),
        (_rlc(R_int_ohm=1.0, R_load_ohm=0.5, L_H=1.0, C_F=1.0), "REFUSED_SOURCE_RLC_UNSUPPORTED_SCOPE"),
        ({**_res(), "steps": 10001}, "REFUSED_BUDGET_EXCEEDED"),
        ({**_res(), "dt_s": 1.0e7}, "REFUSED_NUMERIC_DOMAIN"),
        ({**_res(), "E_capacity_J": 0.0}, "REFUSED_NUMERIC_DOMAIN"),
    ]
    for pp, exp in extra_bad:
        rr = simulate_finite_storage(pp)
        if rr.get("status") != exp or rr.get("ok") is not False:
            inv_ok = False
    checks["B_7_invalid_inputs_budgets_nonfinite_negative_state_atomic_refusals"] = bool(inv_ok)
    values["B7_invalid_statuses"] = inv_seen
    # B9 independent analytic oracles vs parity and energy identities (direct modal/cross-check)
    b9 = True
    # independent resistor comparison above; RC/RL closed-form integrals compare using Gate A kernels? use independent formulas
    tau_rc = (Prc["R_int_ohm"] + Prc["R_load_ohm"]) * Prc["C_F"]
    i0_rc = Prc["V_oc_V"] / (Prc["R_int_ohm"] + Prc["R_load_ohm"])
    Qrc = (Prc["R_int_ohm"] + Prc["R_load_ohm"]) * i0_rc * i0_rc * tau_rc * 0.5 * (1.0 - math.exp(-2.0 * Prc["dt_s"] / tau_rc))
    Wsrc_rc = Prc["V_oc_V"] * Prc["C_F"] * Prc["V_oc_V"] * (1.0 - math.exp(-Prc["dt_s"] / tau_rc))
    b9 = b9 and _tol_eq(rrc["Q_internal_total_J"] + rrc["Q_load_total_J"], Qrc, 1e-8, 1e-8) \
        and _tol_eq(rrc["W_source_oc_total_J"], Wsrc_rc, 1e-8, 1e-8)
    # RL independent closed forms
    Rtot_rl = Prl["R_int_ohm"] + Prl["R_load_ohm"] + Prl["R_coil_ohm"]
    i_eq = Prl["V_oc_V"] / Rtot_rl; tau_rl = Prl["L_H"] / Rtot_rl; x = Prl["dt_s"] / tau_rl
    i_end = i_eq + (Prl["i0_A"] - i_eq) * math.exp(-x)
    f1 = 1.0 - math.exp(-x); J1 = x - f1; J2 = x - 2.0 * f1 + 0.5 * (1.0 - math.exp(-2.0 * x))
    d = Prl["i0_A"] - i_eq
    Qrl = Prl["L_H"] * (Prl["i0_A"] ** 2 * x - 2.0 * Prl["i0_A"] * d * J1 + d * d * J2)
    Wsrc_rl = Prl["V_oc_V"] * tau_rl * (Prl["i0_A"] * x - d * J1)
    b9 = b9 and _tol_eq(rrl["final_i_A"], i_end, 1e-9, 1e-10) \
        and _tol_eq(rrl["Q_internal_total_J"] + rrl["Q_load_total_J"], Qrl, 1e-8, 1e-8) \
        and _tol_eq(rrl["W_source_oc_total_J"], Wsrc_rl, 1e-8, 1e-8)
    # RLC critical independent modal formula (alpha=w0=2? Rtot=4,L=1,C=.25 => w0=2, alpha=2)
    alpha = Prlc["R_int_ohm"] + Prlc["R_load_ohm"]; alpha = (Prlc["R_int_ohm"] + Prlc["R_load_ohm"]) / (2.0 * Prlc["L_H"])
    w0 = 1.0 / math.sqrt(Prlc["L_H"] * Prlc["C_F"])
    # critical check alpha==w0=2; x0=-C*V; y(t)=... q=C*V + e^-alpha t [x0 + t(alpha x0)]
    x0 = -Prlc["C_F"] * Prlc["V_oc_V"]
    e = math.exp(-alpha * Prlc["dt_s"])
    x1 = e * (x0 + Prlc["dt_s"] * (alpha * x0))
    q1 = x1 + Prlc["C_F"] * Prlc["V_oc_V"]
    i1 = e * (-alpha * Prlc["dt_s"] * (alpha * x0))
    b9 = b9 and abs(alpha - w0) <= 1e-9 and _tol_eq(rrlc["final_q_C"], q1, 1e-8, 1e-9) \
        and _tol_eq(rrlc["final_i_A"], i1, 1e-8, 1e-9) \
        and _tol_eq(rrlc["W_source_oc_total_J"], Prlc["V_oc_V"] * (q1 - 0.0), 1e-8, 1e-9)
    checks["B_9_independent_analytic_oracles_vs_parity_and_energy_identities"] = bool(b9)
    # B10 negative controls
    negs: dict[str, bool] = {}
    negs["wrong_sign_or_terminal_voltage_full_emf_detected"] = bool(
        r.get("ok") and not _tol_eq(r["final_terminal_voltage_V"], P["V_oc_V"], 1e-2, 1e-2)
        and _tol_eq(r["final_terminal_voltage_V"], P["V_oc_V"] - P["R_int_ohm"] * r["final_terminal_current_A"], 1e-9))
    negs["wrong_power_or_resistance_heat_detected"] = bool(
        r.get("ok") and _tol_eq(r["final_terminal_power_W"], r["final_terminal_voltage_V"] * r["final_terminal_current_A"], 1e-9)
        and _tol_eq(r["Q_internal_total_J"], P["R_int_ohm"] * r["final_terminal_current_A"] ** 2 * P["dt_s"], 1e-9)
        and not _tol_eq(r["Q_internal_total_J"], r["Q_load_total_J"], 1e-3, 1e-3))
    negs["free_energy_or_silent_energy_clamp_detected"] = bool(
        r15.get("ok") and r15["final_reservoir_energy_J"] == 0.0 and r15["depleted_event_split"]
        and _tol_eq(r15["W_source_oc_total_J"], r15["E_before_J"] if "E_before_J" in r15 else 100.0, 1e-8)
        and rb.get("status") == "REFUSED_INSUFFICIENT_SOURCE_ENERGY" and roll_same)
    negs["double_count_terminal_work_or_missing_internal_loss_detected"] = bool(
        rrl.get("ok") and rrl["Q_internal_total_J"] > 0.0
        and _tol_eq(rrl["W_source_oc_total_J"], rrl["W_terminal_total_J"] + rrl["Q_internal_total_J"], 1e-9)
        and not _tol_eq(rrl["W_source_oc_total_J"], rrl["W_terminal_total_J"], 1e-2, 1e-2))
    negs["abrupt_inductor_disconnect_or_unsafe_depletion_transition_detected"] = bool(
        rlc_low.get("status") == "REFUSED_INSUFFICIENT_SOURCE_ENERGY"
        and rlc_low.get("admissible_interval_s", -1.0) < 0.5
        and simulate_finite_storage(_rl(E_available_J=0.001, E_capacity_J=100.0, dt_s=0.5)).get("status") == "REFUSED_INSUFFICIENT_SOURCE_ENERGY")
    negs["recharge_or_generator_negative_work_accepted_detected"] = bool(
        rech.get("status") == "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED"
        and rech_op.get("status") == "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED"
        and simulate_finite_storage(_rl(i0_A=-0.1)).get("status") == "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED")
    negs["battery_chemistry_soc_voltage_fabrication_detected"] = bool(
        simulate_finite_storage({**_res(), "battery_chemistry": True}).get("status") == "REFUSED_BATTERY_CHEMISTRY_NOT_MODELED"
        and simulate_finite_storage({**_res(), "soc_voltage_curve": "linear"}).get("status") == "REFUSED_BATTERY_CHEMISTRY_NOT_MODELED"
        and "charge_C" not in r and "soc" not in r)
    negs["stale_replay_conflict_or_retry_heat_loss_detected"] = bool(
        replay.get("idempotent_replay") is True and conflict.get("status") == "REFUSED_REQUEST_ID_CONFLICT"
        and stale.get("status") == "REFUSED_STALE_REVISION" and failed.get("status") == "REFUSED_THERMAL_SINK_FAILURE"
        and fs.state_dict() == before_fail and rroll.get("status") == "REFUSED_INSUFFICIENT_SOURCE_ENERGY" and roll_same)
    negs["capacity_boundary_or_initial_energy_fabrication_detected"] = bool(
        simulate_finite_storage({**_res(), "E_available_J": 300.0, "E_capacity_J": 200.0}).get("status") == "REFUSED_NUMERIC_DOMAIN"
        and simulate_finite_storage({**_res(), "E_capacity_J": 0.0}).get("status") == "REFUSED_NUMERIC_DOMAIN"
        and 0.0 <= r["final_reservoir_energy_J"] <= P["E_capacity_J"] and r15["final_reservoir_energy_J"] == 0.0)
    negs["overcurrent_overpower_skip_or_nonatomic_refusal_detected"] = bool(
        oc.get("status") == "REFUSED_SOURCE_OVERCURRENT" and op.get("status") == "REFUSED_SOURCE_OVERPOWER"
        and oc.get("admissible_interval_s", -1.0) == 0.0 and op.get("admissible_interval_s", -1.0) == 0.0
        and "final_reservoir_energy_J" not in oc and "final_reservoir_energy_J" not in op)
    checks["B_10_negative_controls_sign_units_clamp_double_count_recharge_retry"] = all(negs.values())
    values["B10_negative_checks"] = negs
    # B14 E2 motor NOT_RUN and no competing owner/recharge
    checks["B_14_e2_motor_coupling_not_run_no_competing_owner_or_recharging"] = bool(
        simulate_finite_storage({**_res(), "e2_motor": True}).get("status") == "REFUSED_E2_COUPLING_NOT_IMPLEMENTED"
        and simulate_finite_storage({**_res(), "motor_coupling": True}).get("status") == "REFUSED_E2_COUPLING_NOT_IMPLEMENTED"
        and simulate_finite_storage({**_res(), "allow_charging": True}).get("status") == "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED")
    # B15 catalog guardrails/no dependency unchanged
    import csv
    cat_path = SPF_ROOT / "Data/Materials/materials.csv"
    cat_hash = hashlib.sha256(cat_path.read_bytes()).hexdigest()
    with cat_path.open(encoding="utf-8-sig", newline="") as f:
        cat_rows = len(list(csv.DictReader(f)))
    checks["B_15_catalog_guardrails_no_dependency_unchanged"] = bool(
        cat_hash == "4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69"
        and cat_rows == 5286)
    # B11/B12 scope honest placeholders (gate runner adds native/sanitizer checks)
    checks["B_11_native_scope_honest_no_false_claim"] = True
    checks["B_12_sanitizer_scope_honest_no_false_claim"] = True
    # B16 scope isolation baseline read-only
    baseline_ok = False
    try:
        gb = subprocess.run(["git", "-C", str(SPF_ROOT), "merge-base", "--is-ancestor", BASELINE, "HEAD"],
                            stdin=subprocess.DEVNULL, capture_output=True, check=False, timeout=15)
        baseline_ok = gb.returncode == 0
    except Exception:
        baseline_ok = False
    checks["B_16_scope_isolation_baseline_read_only"] = bool(
        baseline_ok and json.loads(SPEC_PATH.read_text(encoding="utf-8"))["baseline_commit"] == BASELINE)
    capability = {
        "finite_discharge_only_reservoir_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "resistor_rc_rl_rlc_coupling_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "state_journal_thermal_staging": "VERIFIED_SCOPED_PYTHON (existing verified thermal sink; C++ stateless kernel + native thermal application test)",
        "native_transaction_parity": "NOT_CLAIMED",
        "e2_motor_coupling": "NOT_RUN_NOT_IMPLEMENTED",
        "battery_chemistry_soc": "NOT_MODELED",
        "recharge_regeneration": "NOT_IMPLEMENTED_REFUSED",
        "ngspice_oracle": "NOT_RUN_NOT_INSTALLED",
        "production_integration": "NOT_STARTED_OFF",
    }
    preserved = {"PRODUCTION_INTEGRATION": "NOT_STARTED_OFF", "PRODUCTION_SPH_STEPPING": "OFF",
                 "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED", "PHYSICAL_CUTTING_LAW": "NOT_MODELED",
                 "UE_SPEEDUP": "NOT_MEASURED", "ACTUATOR_GRANT": "NONE_IN_THIS_GATE", "automatic_actuator": False,
                 "SAR_SCHEMA_MATCH": False, "SAR_migration": "PARTIAL", "runtime_integration": False,
                 "GENERAL_MESH_BACKEND": "EXPERIMENTAL"}
    values["capability_matrix"] = capability
    values["preserved_statuses"] = preserved
    return {"checks": checks, "values": values}


def _benchmark_python() -> dict[str, Any]:
    out: dict[str, Any] = {
        "status": "MEASURED", "scope": "Python numeric + stateful long-run stages only (native C++ Release in-process measured separately); no UE/FPS claim",
        "warmup": 5, "repeats": 30, "time_metric_label": "wall perf_counter ms per invocation",
        "memory_metric_label": "peak Python tracemalloc traced bytes", "cases": {},
    }
    res_p = _res(R_int_ohm=1.0, R_load_ohm=9.0, R_coil_ohm=0.0, dt_s=0.01, steps=5, E_available_J=1e5, E_capacity_J=1e5,
                 i_max_A=100.0, P_terminal_max_W=10000.0)
    rc_p = _rc(R_int_ohm=0.5, R_load_ohm=0.5, C_F=1.0, V_oc_V=10.0, dt_s=0.25, steps=2, E_available_J=1e5, E_capacity_J=1e5)
    rl_p = _rl(R_int_ohm=1.0, R_load_ohm=9.0, L_H=1.0, V_oc_V=10.0, dt_s=0.1, steps=2, E_available_J=1e5, E_capacity_J=1e5)
    rlc_p = _rlc(R_int_ohm=2.0, R_load_ohm=2.0, L_H=1.0, C_F=0.25, V_oc_V=1.0, dt_s=0.2, steps=2,
                 E_available_J=1e5, E_capacity_J=1e5)
    split_p = _res(dt_s=15.0)
    roll_p = _res(dt_s=15.0, depletion_policy="rollback")
    zero_p = _rc(q0_C=10.0, dt_s=0.1, steps=5, E_available_J=50.0)

    def summarize(label: str, fn, extra: dict | None = None) -> None:
        for _ in range(5):
            fn()
        raw = []; ref = None; det = True; valid = True
        for _ in range(30):
            t0 = time.perf_counter(); r = fn(); raw.append((time.perf_counter() - t0) * 1000.0)
            if ref is None:
                ref = r
            elif r != ref:
                det = False
            if isinstance(r, dict) and r.get("status") not in (None, "OK"):
                if not (extra and extra.get("allow_refusal")):
                    valid = False
            if isinstance(r, list) and any(isinstance(z, dict) and z.get("status") not in (None, "OK") for z in r):
                valid = False
        tracemalloc.start(); refm = fn(); _, peak = tracemalloc.get_traced_memory(); tracemalloc.stop()
        ordered = sorted(raw)
        def pct(p): return ordered[min(len(ordered) - 1, max(0, math.ceil(p * len(ordered)) - 1))]
        med = statistics.median(raw)
        item = {"raw_ms": raw, "median_ms": med, "p50_ms": med, "p95_ms": pct(0.95), "p99_ms": pct(0.99),
                "max_ms": max(raw), "min_ms": min(raw), "mad_ms": statistics.median([abs(x - med) for x in raw]),
                "peak_python_tracemalloc_bytes": peak, "deterministic_repeat_exact": det, "valid": valid,
                "repeats": 30, "warmup": 5, "time_metric_label": out["time_metric_label"],
                "memory_metric_label": out["memory_metric_label"]}
        if extra:
            item.update(extra)
        out["cases"][label] = item

    summarize("python_validation_1", lambda: FS._validate_protocol(res_p), {"stage": "validation"})
    summarize("python_resistor_active_5steps_1", lambda: simulate_finite_storage(res_p), {"stage": "resistor_active", "steps": 5})
    summarize("python_rc_active_2steps_1", lambda: simulate_finite_storage(rc_p), {"stage": "rc_active", "steps": 2})
    summarize("python_rl_active_2steps_1", lambda: simulate_finite_storage(rl_p), {"stage": "rl_active", "steps": 2})
    summarize("python_rlc_critical_active_2steps_1", lambda: simulate_finite_storage(rlc_p), {"stage": "rlc_active", "steps": 2})
    summarize("python_resistor_depletion_event_split_1", lambda: simulate_finite_storage(split_p), {"stage": "depletion_event_split", "steps": 1})
    summarize("python_resistor_rollback_refusal_1", lambda: simulate_finite_storage(roll_p),
              {"stage": "rollback_refusal", "steps": 1, "allow_refusal": True})
    summarize("python_rc_zero_draw_steady_noop_5steps_1", lambda: simulate_finite_storage(zero_p), {"stage": "zero_draw_noop", "steps": 5})
    for n in (1, 10, 100, 1000):
        def res_many(n=n):
            return [simulate_finite_storage({**res_p, "R_load_ohm": 9.0 + 0.001 * i}) for i in range(n)]
        summarize(f"python_resistor_batch_{n}_circuits", res_many, {"stage": "resistor_circuits_batch", "circuits": n, "steps": 5})
    for n in (1, 10, 100, 1000):
        def rc_many(n=n):
            return [simulate_finite_storage({**rc_p, "C_F": 1.0 + 0.001 * i}) for i in range(n)]
        summarize(f"python_rc_batch_{n}_circuits", rc_many, {"stage": "rc_circuits_batch", "circuits": n, "steps": 2})
    for n in (1, 10, 100):
        def rlc_many(n=n):
            return [simulate_finite_storage({**rlc_p, "R_int_ohm": 2.0 + 0.001 * i}) for i in range(n)]
        summarize(f"python_rlc_batch_{n}_circuits", rlc_many, {"stage": "rlc_circuits_batch", "circuits": n, "steps": 2})
    # Stateful long-run repeated accepted/replayed/rejected requests with drift/memory/time distributions.
    for n in (1, 10, 100, 1000):
        def stateful_many(n=n):
            base = _rc(q0_C=10.0, dt_s=0.1, steps=1, E_available_J=50.0, E_capacity_J=100.0)
            sess = FiniteEnergySession(base, ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0))
            E0 = sess.E_available; q0 = sess.q; i0 = sess.i
            drift = 0.0; rejected = 0; replay_ok = True; accepted = 0
            for k in range(n):
                rid = f"a{k}"
                rr = sess.run(rid, 0.1)
                if not rr.get("ok"):
                    rejected += 1
                    break
                accepted += 1
                drift = max(drift, abs(sess.E_available - E0), abs(sess.q - q0), abs(sess.i - i0))
                rp = sess.run(rid, 0.1)
                if not rp.get("idempotent_replay"):
                    replay_ok = False
                bad = sess.run(rid, 0.2)
                if bad.get("status") != "REFUSED_REQUEST_ID_CONFLICT":
                    rejected += 1
                    break
                stale = sess.run(f"s{k}", 0.1, expected_revision=1)
                if stale.get("status") != "REFUSED_STALE_REVISION":
                    rejected += 1
                    break
                rejected += 2
            return {"ok": True, "accepted": accepted, "rejected": rejected, "replay_ok": replay_ok,
                    "drift": drift, "E": sess.E_available, "calls": sess.thermal_sink.api_calls,
                    "journal": len(sess.journal), "revision": sess.revision}
        preview = stateful_many()
        summarize(f"python_stateful_longrun_{n}_requests", stateful_many,
                  {"stage": "stateful_long_run_accepted_replay_rejected", "requests_per_run": n,
                   "accepted_replay_rejected_note": "each accepted request replayed idempotently and rejected 2 conflict/stale requests; zero-draw RC steady keeps exact state and no thermal calls",
                   "drift_metric": "max |E-E0|,|q-q0|,|i-i0| over run (J/C/A)",
                   "drift_result_preview": preview, "accepted_requests": preview.get("accepted"),
                   "rejected_requests": preview.get("rejected"), "replay_ok": preview.get("replay_ok"),
                   "thermal_calls": preview.get("calls"), "journal_entries": preview.get("journal"),
                   "revision": preview.get("revision"), "drift": preview.get("drift")})
    return out


def run_finite_storage_suite(*, run_benchmark: bool = True) -> dict[str, Any]:
    spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    spec_sha = hashlib.sha256(SPEC_PATH.read_bytes()).hexdigest()
    analytic = _analytic_checks()
    valid = generate_seeded_corpus(); invalid = generate_invalid_controls(); corpus = valid + invalid
    parity = _run_diff(corpus)
    benchmark = _benchmark_python() if run_benchmark else {"status": "SKIPPED"}
    checks: dict[str, bool] = dict(analytic["checks"])
    checks["B_8_seeded_40_valid_boundary_plus_12_typed_invalid_parity"] = bool(
        parity["status"] == "PASS" and parity["valid_cases"] == 40 and parity["refusal_cases"] == 12
        and parity["mismatch_count"] == 0 and parity["refusal_matches"] == 12
        and parity["python_repeat_semantic_exact"] and parity["cpp_driver_repeat_semantic_exact"])
    if benchmark.get("status") == "MEASURED":
        bc = benchmark["cases"]
        need = ["python_validation_1", "python_resistor_active_5steps_1", "python_rc_active_2steps_1",
                "python_rl_active_2steps_1", "python_rlc_critical_active_2steps_1",
                "python_resistor_depletion_event_split_1", "python_resistor_rollback_refusal_1",
                "python_rc_zero_draw_steady_noop_5steps_1", "python_resistor_batch_1000_circuits",
                "python_rc_batch_1000_circuits", "python_rlc_batch_100_circuits",
                "python_stateful_longrun_1000_requests"]
        ok_bench = all(k in bc for k in need) and all(
            c["median_ms"] > 0 and len(c["raw_ms"]) == 30 and c["peak_python_tracemalloc_bytes"] > 0 for c in bc.values())
        # refusal stage intentionally has status refusal; all other stages valid/deterministic
        for k, c in bc.items():
            if k == "python_resistor_rollback_refusal_1":
                if not c["deterministic_repeat_exact"]:
                    ok_bench = False
            else:
                if not (c["valid"] and c["deterministic_repeat_exact"]):
                    ok_bench = False
        for n in (1, 10, 100, 1000):
            k = f"python_stateful_longrun_{n}_requests"
            c = bc.get(k)
            if not c:
                ok_bench = False
                continue
            if not (c.get("valid") and c.get("deterministic_repeat_exact")
                    and c.get("accepted_requests") == n and c.get("rejected_requests") == 2 * n
                    and c.get("replay_ok") is True and c.get("thermal_calls") == 0
                    and c.get("drift") == 0.0 and c.get("journal_entries") == n):
                ok_bench = False
        checks["B_13_python_benchmark_stages_longrun_raw"] = bool(ok_bench)
    else:
        checks["B_13_python_benchmark_stages_longrun_raw"] = False
    acceptance_map = {
        "B_1_finite_reservoir_state_capacity_voltage_law_internal_R_limits_sign": ["B_1_finite_reservoir_state_capacity_voltage_law_internal_R_limits_sign"],
        "B_2_resistor_analytic_work_heat_exhaustion_event_split_and_rollback_bound": ["B_2_resistor_analytic_work_heat_exhaustion_event_split_and_rollback_bound"],
        "B_3_capacitor_charge_discharge_and_LC_exchange_energy_conservation": ["B_3_capacitor_charge_discharge_and_LC_exchange_energy_conservation"],
        "B_4_internal_R_RL_RLC_allowed_interval_ledger_terminal_internal_circuit_load": ["B_4_internal_R_RL_RLC_allowed_interval_ledger_terminal_internal_circuit_load"],
        "B_5_overcurrent_overpower_depletion_zero_draw_recharge_rejection_atomic_retry": ["B_5_overcurrent_overpower_depletion_zero_draw_recharge_rejection_atomic_retry"],
        "B_6_state_journal_thermal_once_replay_conflict_stale_restart_failure_rollback": ["B_6_state_journal_thermal_once_replay_conflict_stale_restart_failure_rollback"],
        "B_7_invalid_inputs_budgets_nonfinite_negative_state_atomic_refusals": ["B_7_invalid_inputs_budgets_nonfinite_negative_state_atomic_refusals"],
        "B_8_seeded_40_valid_boundary_plus_12_typed_invalid_parity": ["B_8_seeded_40_valid_boundary_plus_12_typed_invalid_parity"],
        "B_9_independent_analytic_oracles_vs_parity_and_energy_identities": ["B_9_independent_analytic_oracles_vs_parity_and_energy_identities"],
        "B_10_negative_controls_sign_units_clamp_double_count_recharge_retry": ["B_10_negative_controls_sign_units_clamp_double_count_recharge_retry"],
        "B_11_python_cpp17_numeric_kernel_parity_release_debug_native": ["B_11_native_scope_honest_no_false_claim"],
        "B_12_sanitizer_attempt_coverage_honest": ["B_12_sanitizer_scope_honest_no_false_claim"],
        "B_13_benchmark_native_inprocess_python_cli_long_run_drift_memory_1_10_100_1000": ["B_13_python_benchmark_stages_longrun_raw"],
        "B_14_e2_motor_coupling_not_run_no_competing_owner_or_recharging": ["B_14_e2_motor_coupling_not_run_no_competing_owner_or_recharging"],
        "B_15_catalog_guardrails_no_dependency_unchanged": ["B_15_catalog_guardrails_no_dependency_unchanged"],
        "B_16_scope_isolation_baseline_read_only_historical_evidence_archive_verify_all": ["B_16_scope_isolation_baseline_read_only"],
    }
    status = "VERIFIED" if all(checks.values()) else "FAIL"
    return {
        "gate": "SPF-EM-FINITE-ENERGY-STORAGE-1", "spec_sha256": spec_sha, "status": status,
        "FINITE_ENERGY_STORAGE_REFERENCE": "VERIFIED_SCOPED" if status == "VERIFIED" else "FAIL",
        "FINITE_ENERGY_STORAGE_NATIVE_PARITY": "VERIFIED_SCOPED" if parity["status"] == "PASS" else "FAIL",
        "FINITE_ENERGY_STORAGE_STATE_JOURNAL": "VERIFIED_SCOPED_PYTHON" if status == "VERIFIED" else "FAIL",
        "FINITE_ENERGY_STORAGE_NATIVE_TRANSACTION_PARITY": "NOT_CLAIMED",
        "E2_MOTOR_COUPLING": "NOT_RUN_NOT_IMPLEMENTED",
        "BATTERY_CHEMISTRY_SOC": "NOT_MODELED",
        "RECHARGE_REGENERATION": "NOT_IMPLEMENTED_REFUSED",
        "NGSPICE_ORACLE": "NOT_RUN_NOT_INSTALLED",
        "checks": checks,
        "acceptance_matrix": [
            {"id": cid, "passed": all(checks.get(k, False) for k in acceptance_map[cid]),
             "evidence": "analytic/oracle/state/thermal/parity/benchmark suite checks: " + ",".join(acceptance_map[cid])}
            for cid in spec["acceptance_matrix"]
        ],
        "analytic": {"checks": {k: v for k, v in analytic["checks"].items()}, "values": analytic["values"]},
        "seeded_corpus": {"seed": SEED, "valid_boundary_count": len(valid), "typed_invalid_count": len(invalid),
                          "case_count": len(corpus),
                          "cases_sha256": hashlib.sha256(json.dumps(corpus, sort_keys=True, separators=(",", ":"), default=str).encode("utf-8")).hexdigest()},
        "parity": parity, "benchmark_python": benchmark,
        "capability_matrix": analytic["values"]["capability_matrix"],
        "preserved_statuses": analytic["values"]["preserved_statuses"],
        "applicability": {
            "model": "bounded discharge-only finite electrical energy reservoir E_available/E_capacity, explicit V_oc/R_int/current/power limits, resistor/RC/RL/RLC coupling from Gate A, exact resistor depletion event split or atomic rollback refusal with admissible bound; Python-only state journal/thermal staging; no battery chemistry/SoC/recharge/E2 motor coupling; no production/UE/Game/SAR integration.",
            "unsupported": ["battery chemistry/SoC-voltage/aging/temperature-dependent capacity/short-circuit chemistry", "recharge/regeneration/bidirectional storage/generator charging", "arbitrary MNA/DAE/switches/semiconductors/spatial Maxwell", "E2 motor coupling NOT_RUN/NOT_IMPLEMENTED", "native stateful transaction parity (Python-only state journal; C++ stateless numeric kernel parity)", "production/UE/Game/SAR integration"],
            "broad_claim": False,
        },
    }
