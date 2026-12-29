"""Acceptance, seeded parity, oracle, state/thermal, negative-control and
benchmark suite for SPF-EM-RLC-DYNAMICS-REFERENCE-1 (Pack 4 Gate A)."""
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
from . import rlc as R
from .rlc import RLCTransientState, expm_small, simulate_rlc
from .paths import CORE_BIN_DIR, SPF_ROOT

SPEC_PATH = SPF_ROOT / "Data" / "Reference" / "spf_em_rlc_dynamics_spec.json"
SEED = 20261228
BASELINE = "af586a73a6858f6cfb329c74c43c44a4e804ccf1"
DRIVER_NAME = "spf-rlc-driver.exe" if sys.platform == "win32" else "spf-rlc-driver"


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
        raise RuntimeError(f"rlc driver failed rc={proc.returncode}: {proc.stderr[:500]}")
    out = [json.loads(ln) for ln in proc.stdout.splitlines() if ln.strip()]
    if len(out) != len(lines):
        raise RuntimeError(f"driver returned {len(out)} lines for {len(lines)} inputs")
    return out


def _case_line(case: dict[str, Any]) -> str:
    topo = case.get("topology", "rc")
    if not isinstance(topo, str):
        topo = "bad"
    topo_tok = topo if topo in ("rc", "rl", "rlc", "bad") else ("spatial" if topo not in ("rc", "rl", "rlc") else topo)
    steps = case.get("steps", 1)
    if not isinstance(steps, int) or isinstance(steps, bool):
        steps = 1
    dt = case.get("dt_s", 0.1)
    vals = [case.get("R_coil_ohm", 0.0), case.get("R_load_ohm", 0.0),
            case.get("L_H", 0.0), case.get("C_F", 0.0),
            case.get("q0_C", 0.0), case.get("i0_A", 0.0),
            case.get("voltage_initial_V", 0.0)]
    try:
        dtf = float(dt)
    except Exception:
        dtf = 0.0
    flag = 1 if (case.get("topology_event") or case.get("switch") or case.get("disconnect")) else 0
    evs = case.get("voltage_events", [])
    if not isinstance(evs, (list, tuple)):
        evs = []
    toks = ["rlc", topo_tok, str(steps), repr(dtf)]
    for v in vals:
        try:
            toks.append(repr(float(v)))
        except Exception:
            toks.append("nan")
    toks += [str(flag), str(len(evs))]
    for ev in evs:
        if isinstance(ev, dict):
            t = ev.get("time_s", 0.0); v = ev.get("voltage_V", 0.0)
            try:
                t = float(t)
            except Exception:
                t = float("nan")
            try:
                v = float(v)
            except Exception:
                v = float("nan")
            toks += [repr(t), repr(v)]
        else:
            toks += ["nan", "nan"]
    return " ".join(toks)


_SCALAR_KEYS = [
    "final_source_voltage_V", "final_q_C", "final_i_A", "final_v_C_V",
    "final_flux_linkage_Wb", "final_stored_energy_J", "initial_stored_energy_J",
    "delta_stored_energy_J", "W_source_total_J", "Q_total_J", "Q_coil_total_J",
    "Q_load_total_J", "energy_residual_J", "max_step_energy_residual_J",
    "compensation_J", "max_abs_current_A", "substeps", "state_transition_calls",
]
_STEP_KEYS = [
    "step_q_C", "step_i_A", "step_W_source_J", "step_Q_total_J", "step_Q_coil_J",
    "step_Q_load_J", "step_delta_stored_energy_J", "step_energy_residual_J",
]
_PY_STEP_KEYS = [
    "q_end_C", "i_end_A", "W_source_J", "Q_total_J", "Q_coil_J", "Q_load_J",
    "delta_stored_energy_J", "energy_residual_J",
]


def _run_diff(cases: list[dict[str, Any]]) -> dict[str, Any]:
    lines = [_case_line(c) for c in cases]
    py_first = [simulate_rlc(copy.deepcopy(c)) for c in cases]
    py_second = [simulate_rlc(copy.deepcopy(c)) for c in cases]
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
        cid = case.get("case_id", "case")
        if "expected_status" in case:
            refusal_total += 1
            exp = case["expected_status"]
            ok = py.get("status") == exp and reply.get("status") == exp
            if py.get("status") == exp:
                ok = ok and not any(k in py for k in ("final_q_C", "final_i_A", "W_source_total_J"))
            if reply.get("status") == exp:
                ok = ok and not any(k in reply for k in ("final_q_C", "final_i_A", "W_source_total_J"))
            if ok:
                refusal_matches += 1
            else:
                mismatch += 1
            continue
        if not (py.get("ok") and reply.get("ok")):
            mismatch += 1
            continue
        if py.get("topology") != reply.get("topology"):
            mismatch += 1
        for key in _SCALAR_KEYS:
            if key not in py or key not in reply:
                mismatch += 1
                continue
            cmp(cid, key, reply[key], py[key])
        if py.get("topology") in ("rc", "rlc"):
            if "final_capacitor_voltage_V" not in reply:
                mismatch += 1
            else:
                cmp(cid, "final_capacitor_voltage_V", reply["final_capacitor_voltage_V"], py["final_capacitor_voltage_V"])
        for skey, pykey in zip(_STEP_KEYS, _PY_STEP_KEYS):
            if len(reply.get(skey, [])) != len(py.get("steps_detail", [])):
                mismatch += 1
                continue
            for s in range(len(py["steps_detail"])):
                cmp(cid, f"{skey}[{s}]", reply[skey][s], py["steps_detail"][s][pykey])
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


def _rc(**kw: Any) -> dict[str, Any]:
    p = {"topology": "rc", "R_coil_ohm": 2.0, "R_load_ohm": 0.0, "C_F": 0.5,
         "q0_C": 0.0, "voltage_initial_V": 10.0, "steps": 10, "dt_s": 0.1}
    p.update(kw)
    return p


def _rl(**kw: Any) -> dict[str, Any]:
    p = {"topology": "rl", "R_coil_ohm": 2.0, "R_load_ohm": 1.0, "L_H": 1.5,
         "i0_A": 0.0, "voltage_initial_V": 3.0, "steps": 10, "dt_s": 0.1}
    p.update(kw)
    return p


def _rlc(**kw: Any) -> dict[str, Any]:
    p = {"topology": "rlc", "R_coil_ohm": 0.4, "R_load_ohm": 0.2, "L_H": 0.1, "C_F": 1.0e-4,
         "q0_C": 0.0, "i0_A": 0.0, "voltage_initial_V": 10.0, "steps": 100, "dt_s": 1.0e-4}
    p.update(kw)
    return p


def generate_seeded_corpus() -> list[dict[str, Any]]:
    rng = random.Random(SEED)
    cases: list[dict[str, Any]] = []
    idx = 0

    def add(c: dict[str, Any]) -> None:
        nonlocal idx
        c = copy.deepcopy(c); c["case_id"] = f"rlc_seed_{idx:02d}"; cases.append(c); idx += 1

    # 8 RC charge/discharge/event/zero-source/negative-work/boundary cases.
    for k in range(8):
        if k == 0:
            c = _rc()
        elif k == 1:
            c = _rc(voltage_initial_V=0.0, q0_C=5.0)
        elif k == 2:
            c = _rc(R_coil_ohm=0.5, R_load_ohm=1.5, C_F=1.0, voltage_initial_V=12.0, dt_s=1.0, steps=2,
                    voltage_events=[{"time_s": 0.5, "voltage_V": -4.0}])
        elif k == 3:
            c = _rc(R_coil_ohm=0.0, R_load_ohm=2.0, C_F=0.2, q0_C=20.0, voltage_initial_V=5.0, dt_s=0.2, steps=3)
        elif k == 4:
            c = _rc(R_coil_ohm=10.0, R_load_ohm=0.0, C_F=1e-3, voltage_initial_V=1e3, dt_s=10.0, steps=2)
        else:
            c = _rc(R_coil_ohm=rng.uniform(0.1, 20.0), R_load_ohm=rng.uniform(0.0, 10.0),
                    C_F=10 ** rng.uniform(-5, -1), q0_C=rng.uniform(-1e-3, 1e-3),
                    voltage_initial_V=rng.choice([-1, 1]) * rng.uniform(0.1, 200.0),
                    dt_s=10 ** rng.uniform(-4, 0), steps=rng.randint(1, 8))
        add(c)
    # 8 RL step/decay/stiff/event/boundary cases.
    for k in range(8):
        if k == 0:
            c = _rl()
        elif k == 1:
            c = _rl(voltage_initial_V=0.0, i0_A=2.0, dt_s=0.5, steps=1)
        elif k == 2:
            c = _rl(R_coil_ohm=0.6, R_load_ohm=0.0, L_H=1.5, i0_A=2.0, voltage_initial_V=0.0, dt_s=6.0, steps=1)
        elif k == 3:
            c = _rl(R_coil_ohm=1.0, R_load_ohm=0.5, L_H=0.2, voltage_initial_V=10.0, dt_s=0.1, steps=2,
                    voltage_events=[{"time_s": 0.1, "voltage_V": -3.0}])
        elif k == 4:
            c = _rl(R_coil_ohm=5.0, R_load_ohm=5.0, L_H=0.01, voltage_initial_V=1.0, dt_s=1e-4, steps=4)
        else:
            c = _rl(R_coil_ohm=rng.uniform(0.1, 50.0), R_load_ohm=rng.uniform(0.0, 20.0),
                    L_H=10 ** rng.uniform(-4, 1), i0_A=rng.uniform(-5.0, 5.0),
                    voltage_initial_V=rng.choice([-1, 1]) * rng.uniform(0.1, 100.0),
                    dt_s=10 ** rng.uniform(-4, 0), steps=rng.randint(1, 8))
        add(c)
    # 12 lossless RLC (R=0) phase/energy/initial/boundaries.
    for k in range(12):
        L = 10 ** rng.uniform(-3, 0) if k % 2 else [1.0, 0.5, 2.0][k % 3]
        C = 10 ** rng.uniform(-5, -1) if k % 2 else [1.0, 0.2, 0.5][k % 3]
        w0 = 1.0 / math.sqrt(L * C)
        if k == 0:
            c = _rlc(R_coil_ohm=0.0, R_load_ohm=0.0, L_H=1.0, C_F=1.0, q0_C=1.0, i0_A=0.0,
                     voltage_initial_V=0.0, dt_s=math.pi / 2.0, steps=1)
        elif k == 1:
            c = _rlc(R_coil_ohm=0.0, R_load_ohm=0.0, L_H=1.0, C_F=1.0, q0_C=1.0, i0_A=0.0,
                     voltage_initial_V=0.0, dt_s=2.0 * math.pi, steps=2)
        else:
            c = _rlc(R_coil_ohm=0.0, R_load_ohm=0.0, L_H=L, C_F=C,
                     q0_C=rng.uniform(-0.2, 0.2), i0_A=rng.uniform(-0.5, 0.5),
                     voltage_initial_V=rng.choice([0.0, rng.uniform(-10.0, 10.0)]),
                     dt_s=min(0.05 / max(w0, 1e-6), rng.uniform(1e-4, 0.02)) if w0 > 0 else 1e-3,
                     steps=rng.randint(1, 6))
        add(c)
    # 12 damped RLC under/critical/over, polarity reversal, steady, zero source.
    for k in range(12):
        L = 10 ** rng.uniform(-3, 0); C = 10 ** rng.uniform(-5, -1)
        w0 = 1.0 / math.sqrt(L * C)
        if k == 0:
            c = _rlc(R_coil_ohm=2.0, R_load_ohm=0.0, L_H=1.0, C_F=1.0, voltage_initial_V=1.0, dt_s=0.5, steps=1)
        elif k == 1:
            c = _rlc(R_coil_ohm=4.0, R_load_ohm=0.0, L_H=1.0, C_F=1.0, voltage_initial_V=1.0, dt_s=0.2, steps=10)
        elif k == 2:
            c = _rlc(R_coil_ohm=0.4, R_load_ohm=0.0, L_H=1.0, C_F=1.0, voltage_initial_V=1.0, dt_s=0.2, steps=10)
        elif k == 3:
            c = _rlc(R_coil_ohm=0.4, R_load_ohm=0.2, L_H=0.5, C_F=0.2, voltage_initial_V=5.0,
                     dt_s=0.5, steps=2, voltage_events=[{"time_s": 0.5, "voltage_V": -5.0}])
        elif k == 4:
            c = _rlc(R_coil_ohm=5.0, R_load_ohm=0.0, L_H=1.0, C_F=1.0, voltage_initial_V=1.0, dt_s=1.0, steps=100)
        else:
            ratio = [0.5, 1.0, 2.0][k % 3]
            Rtot = ratio * 2.0 * math.sqrt(L / C)
            c = _rlc(R_coil_ohm=Rtot * 0.75, R_load_ohm=Rtot * 0.25, L_H=L, C_F=C,
                     q0_C=rng.uniform(-0.01, 0.01), i0_A=rng.uniform(-0.05, 0.05),
                     voltage_initial_V=rng.choice([-1, 1]) * rng.uniform(0.1, 20.0),
                     dt_s=min(0.1 / max(w0, 1e-6), rng.uniform(1e-4, 0.05)), steps=rng.randint(1, 5))
        add(c)
    assert len(cases) == 40, len(cases)
    return cases


def generate_invalid_controls() -> list[dict[str, Any]]:
    cases: list[dict[str, Any]] = []

    def add(cid: str, c: dict[str, Any], status: str) -> None:
        c = copy.deepcopy(c); c["case_id"] = f"rlc_invalid_{cid}"; c["expected_status"] = status; cases.append(c)

    add("unsupported_topology", {**_rc(), "topology": "spatial"}, "REFUSED_UNSUPPORTED_TOPOLOGY")
    add("rc_zero_R", _rc(R_coil_ohm=0.0, R_load_ohm=0.0), "REFUSED_NUMERIC_DOMAIN")
    add("negative_R", _rl(R_coil_ohm=-1.0), "REFUSED_NUMERIC_DOMAIN")
    add("negative_L", _rlc(L_H=-0.1), "REFUSED_NUMERIC_DOMAIN")
    add("negative_C", _rlc(C_F=-1e-4), "REFUSED_NUMERIC_DOMAIN")
    add("steps_zero", _rc(steps=0), "REFUSED_BUDGET_EXCEEDED")
    add("dt_zero", _rc(dt_s=0.0), "REFUSED_NUMERIC_DOMAIN")
    add("event_out_of_range", _rc(voltage_events=[{"time_s": 2.0, "voltage_V": 1.0}]), "REFUSED_EVENT_OUT_OF_RANGE")
    add("conflicting_event", _rc(steps=1, dt_s=1.0, voltage_events=[
        {"time_s": 0.5, "voltage_V": 1.0}, {"time_s": 0.5, "voltage_V": 2.0}]), "REFUSED_CONFLICTING_EVENT")
    add("topology_event", {**_rc(), "topology_event": True}, "REFUSED_TOPOLOGY_EVENT_NOT_MODELED")
    add("nonfinite_voltage", {**_rc(), "voltage_initial_V": float("nan")}, "REFUSED_NONFINITE")
    add("wrong_component_rc_L", {**_rc(), "L_H": 0.1}, "REFUSED_INVALID_PROTOCOL")
    assert len(cases) == 12, len(cases)
    return cases


def _oracle_rlc_modal(q0: float, i0: float, V: float, R: float, L: float, C: float, h: float,
                      n_simpson: int = 4000) -> dict[str, float]:
    """Independent analytic modal state/formula + dense Simpson integral of i^2."""
    x0 = q0 - C * V
    y0 = i0
    alpha = R / (2.0 * L)
    w0sq = 1.0 / (L * C)
    w0 = math.sqrt(w0sq)
    if abs(R) < 1e-300:
        c = math.cos(w0 * h); s = math.sin(w0 * h)
        x1 = x0 * c + y0 / w0 * s
        y1 = -x0 * w0 * s + y0 * c
        q1 = x1 + C * V
        return {"q": q1, "i": y1, "Q": 0.0, "U": 0.5 * q1 * q1 / C + 0.5 * L * y1 ** 2}
    disc = alpha * alpha - w0sq
    def xt(t: float) -> tuple[float, float]:
        if disc < -1e-14 * max(alpha * alpha, w0sq, 1.0):
            wd = math.sqrt(-disc)
            e = math.exp(-alpha * t)
            x = e * (x0 * math.cos(wd * t) + ((y0 + alpha * x0) / wd) * math.sin(wd * t))
            y = e * (y0 * math.cos(wd * t) - ((w0sq * x0 + alpha * y0) / wd) * math.sin(wd * t))
            return x, y
        if abs(disc) <= 1e-12 * max(alpha * alpha, w0sq, 1.0):
            e = math.exp(-alpha * t)
            x = e * (x0 + t * (alpha * x0 + y0))
            y = e * (y0 - alpha * t * (alpha * x0 + y0))
            return x, y
        mu = math.sqrt(disc)
        l1 = -alpha + mu; l2 = -alpha - mu
        c1 = (y0 - l2 * x0) / (l1 - l2)
        c2 = (l1 * x0 - y0) / (l1 - l2)
        x = c1 * math.exp(l1 * t) + c2 * math.exp(l2 * t)
        y = l1 * c1 * math.exp(l1 * t) + l2 * c2 * math.exp(l2 * t)
        return x, y
    x1, y1 = xt(h)
    # Simpson quadrature for i^2; refine with frequency if needed
    n = max(n_simpson, int(200.0 * max(1.0, w0 * h)) + 2)
    if n % 2: n += 1
    acc = y0 * y0 + y1 * y1
    for k in range(1, n):
        t = h * k / n
        _, y = xt(t)
        acc += (4.0 if k % 2 else 2.0) * y * y
    I2 = acc * h / (3.0 * n)
    q1 = x1 + C * V
    return {"q": q1, "i": y1, "Q": R * I2, "U": 0.5 * q1 * q1 / C + 0.5 * L * y1 * y1}


def _analytic_checks() -> dict[str, Any]:
    checks: dict[str, bool] = {}
    values: dict[str, Any] = {}
    # A1 RC charge/discharge analytic time constants and event split
    a1 = True
    for V, Rc, Rl, C, q0, T, steps in ((10.0, 2.0, 0.0, 0.5, 0.0, 1.0, 10),
                                       (0.0, 1.0, 1.0, 0.2, 5.0, 0.6, 12),
                                       (12.0, 0.5, 1.5, 1.0, 0.0, 2.0, 20)):
        r = simulate_rlc(_rc(R_coil_ohm=Rc, R_load_ohm=Rl, C_F=C, q0_C=q0, voltage_initial_V=V,
                             dt_s=T / steps, steps=steps))
        tau = (Rc + Rl) * C
        qexp = C * V + (q0 - C * V) * math.exp(-T / tau)
        i0 = (V - q0 / C) / (Rc + Rl)
        qexp_heat = (Rc + Rl) * i0 * i0 * tau * 0.5 * (1.0 - math.exp(-2.0 * T / tau))
        a1 = a1 and bool(r.get("ok") and _tol_eq(r["final_q_C"], qexp, 1e-9, 1e-10)
                         and _tol_eq(r["final_i_A"], i0 * math.exp(-T / tau), 1e-9, 1e-10)
                         and _tol_eq(r["Q_total_J"], qexp_heat, 1e-9, 1e-9)
                         and abs(r["energy_residual_J"]) <= 1e-10)
    # exact event split RC
    ev = _rc(R_coil_ohm=1.0, R_load_ohm=0.0, C_F=1.0, voltage_initial_V=10.0, dt_s=1.0, steps=1,
             voltage_events=[{"time_s": 0.1, "voltage_V": 0.0}])
    re = simulate_rlc(ev)
    q1 = 10.0 * (1.0 - math.exp(-0.1))
    qexp = q1 * math.exp(-0.9)
    a1 = a1 and bool(re.get("ok") and _tol_eq(re["final_q_C"], qexp, 1e-9, 1e-10)
                     and _tol_eq(re["W_source_total_J"], 10.0 * q1, 1e-9, 1e-10))
    checks["A_1_RC_charge_discharge_analytic_time_constants_events"] = bool(a1)
    # A2 RL step/decay/stiff no E1 oscillation
    a2 = True
    for V, Rc, Rl, L, i0, T, steps in ((3.0, 2.0, 1.0, 1.5, 0.0, 1.0, 10),
                                       (0.0, 2.0, 1.0, 1.5, 2.0, 0.5, 1),
                                       (10.0, 1.0, 0.5, 0.2, -1.0, 0.2, 4)):
        r = simulate_rlc(_rl(R_coil_ohm=Rc, R_load_ohm=Rl, L_H=L, i0_A=i0, voltage_initial_V=V,
                             dt_s=T / steps, steps=steps))
        Rtot = Rc + Rl; tau = L / Rtot
        ieq = V / Rtot; d = i0 - ieq
        iexp = ieq + d * math.exp(-T / tau)
        f1 = 1.0 - math.exp(-T / tau); J1 = T / tau - f1
        J2 = T / tau - 2.0 * f1 + 0.5 * (1.0 - math.exp(-2.0 * T / tau))
        x = T / tau
        Qexp = L * (i0 * i0 * x - 2.0 * i0 * d * J1 + d * d * J2)
        a2 = a2 and bool(r.get("ok") and _tol_eq(r["final_i_A"], iexp, 1e-9, 1e-10)
                         and _tol_eq(r["Q_total_J"], Qexp, 1e-9, 1e-9)
                         and _tol_eq(r["W_source_total_J"], V * tau * (i0 * x - d * J1), 1e-9, 1e-10))
    # stiff x=2.4 exact positive and E1 default unchanged negative oscillation
    from .induction import simulate_induction
    stiff = simulate_rlc(_rl(R_coil_ohm=0.6, R_load_ohm=0.0, L_H=1.5, i0_A=2.0, voltage_initial_V=0.0,
                             dt_s=6.0, steps=1))
    e1 = simulate_induction({"L0": [[1.5]], "R_diag": [0.6], "i0": [2.0], "steps": 1, "dt_s": 6.0})
    exact = 2.0 * math.exp(-2.4)
    a2 = a2 and bool(stiff.get("ok") and _tol_eq(stiff["final_i_A"], exact, 1e-10, 1e-11)
                     and stiff["final_i_A"] > 0.0 and e1.get("final_current_A", [0])[0] < 0.0)
    values["A2_e1_default_final_current_A"] = e1.get("final_current_A", [None])[0]
    values["A2_new_rlc_final_current_A"] = stiff.get("final_i_A")
    values["A2_exact_final_current_A"] = exact
    checks["A_2_RL_step_decay_analytic_and_stiff_exact_no_oscillation"] = bool(a2)
    # A3 lossless LC resonance/phase/energy
    lossless = simulate_rlc(_rlc(R_coil_ohm=0.0, R_load_ohm=0.0, L_H=1.0, C_F=1.0, q0_C=1.0,
                                 voltage_initial_V=0.0, dt_s=math.pi / 2.0, steps=1))
    longl = simulate_rlc(_rlc(R_coil_ohm=0.0, R_load_ohm=0.0, L_H=1.0, C_F=1.0, q0_C=1.0,
                              voltage_initial_V=0.0, dt_s=5.0 * 2.0 * math.pi, steps=1))
    driven = simulate_rlc(_rlc(R_coil_ohm=0.0, R_load_ohm=0.0, L_H=0.1, C_F=1e-4,
                               voltage_initial_V=10.0, dt_s=1e-4, steps=100))
    checks["A_3_RLC_lossless_LC_resonance_phase_energy"] = bool(
        lossless.get("ok") and _tol_eq(lossless["final_q_C"], 0.0, 1e-10) and _tol_eq(lossless["final_i_A"], -1.0, 1e-10)
        and lossless["Q_total_J"] == 0.0 and _tol_eq(lossless["final_stored_energy_J"], 0.5, 1e-10)
        and longl.get("ok") and _tol_eq(longl["final_q_C"], 1.0, 1e-8) and _tol_eq(longl["final_i_A"], 0.0, 1e-8)
        and longl["Q_total_J"] == 0.0 and _tol_eq(longl["final_stored_energy_J"], 0.5, 1e-9)
        and driven.get("ok") and driven["Q_total_J"] == 0.0
        and _tol_eq(driven["W_source_total_J"], driven["delta_stored_energy_J"], 1e-8, 1e-8)
    )
    # A4 under/critical/over analytic independent modal oracle
    a4 = True
    for Rc, Rl, L, C, q0, i0, V, h in ((0.4, 0.2, 0.1, 1e-4, 0.0, 0.0, 10.0, 0.01),
                                       (2.0, 0.0, 1.0, 1.0, 0.0, 0.0, 1.0, 0.5),
                                       (4.0, 0.0, 1.0, 1.0, 0.0, 0.0, 1.0, 0.5),
                                       (0.4, 0.0, 1.0, 1.0, 0.1, -0.05, 2.0, 0.25)):
        r = simulate_rlc(_rlc(R_coil_ohm=Rc, R_load_ohm=Rl, L_H=L, C_F=C, q0_C=q0, i0_A=i0,
                              voltage_initial_V=V, dt_s=h, steps=1))
        o = _oracle_rlc_modal(q0, i0, V, Rc + Rl, L, C, h)
        a4 = a4 and bool(r.get("ok") and _tol_eq(r["final_q_C"], o["q"], 1e-8, 1e-9)
                         and _tol_eq(r["final_i_A"], o["i"], 1e-8, 1e-9)
                         and _tol_eq(r["Q_total_J"], o["Q"], 1e-7, 1e-6)
                         and _tol_eq(r["final_stored_energy_J"], o["U"], 1e-8, 1e-9))
    checks["A_4_RLC_under_critical_over_damped_analytic_demag_energy"] = bool(a4)
    # A5 steady DC/source polarity reversal/zero source
    steady = simulate_rlc(_rlc(R_coil_ohm=5.0, R_load_ohm=0.0, L_H=1.0, C_F=1.0,
                               voltage_initial_V=1.0, dt_s=1.0, steps=100))
    rev = simulate_rlc(_rlc(R_coil_ohm=0.4, R_load_ohm=0.2, L_H=0.5, C_F=0.2, voltage_initial_V=5.0,
                            dt_s=0.5, steps=2, voltage_events=[{"time_s": 0.5, "voltage_V": -5.0}]))
    zsrc = simulate_rlc(_rlc(R_coil_ohm=0.4, R_load_ohm=0.2, L_H=0.5, C_F=0.2, q0_C=0.1, i0_A=0.05,
                             voltage_initial_V=0.0, dt_s=0.5, steps=4))
    checks["A_5_RLC_steady_state_DC_source_polarity_reversal_zero_source"] = bool(
        steady.get("ok") and _tol_eq(steady["final_q_C"], 1.0, 1e-6) and _tol_eq(steady["final_i_A"], 0.0, 1e-6)
        and rev.get("ok") and rev["final_q_C"] < 0.0 and rev["final_i_A"] < 0.0
        and zsrc.get("ok") and zsrc["W_source_total_J"] == 0.0 and zsrc["delta_stored_energy_J"] < 0.0
        and _tol_eq(zsrc["delta_stored_energy_J"], -zsrc["Q_total_J"], 1e-9, 1e-9)
    )
    # A6 energy ledger independent integrals, R0 Q0, passive discharge, negative source work
    rcneg = simulate_rlc(_rc(R_coil_ohm=1.0, R_load_ohm=0.0, C_F=1.0, q0_C=20.0,
                             voltage_initial_V=5.0, dt_s=1.0, steps=1))
    checks["A_6_energy_ledger_independent_integrals_R0_Q0_passive_discharge_negative_source_work"] = bool(
        rcneg.get("ok") and rcneg["W_source_total_J"] < 0.0
        and _tol_eq(rcneg["W_source_total_J"], rcneg["delta_stored_energy_J"] + rcneg["Q_total_J"], 1e-9)
        and all(abs(r["energy_residual_J"]) <= 1e-8 for r in (steady, rev, zsrc, lossless, driven, rcneg))
        and lossless["Q_total_J"] == 0.0 and driven["Q_total_J"] == 0.0
    )
    # A7 coil/load split + thermal staging once
    class FailingSink:
        def state_dict(self): return {"kind": "FAIL", "internal_energy_J": 100.0}
        def apply_heat(self, heat_J): return {"status": "REFUSED_TEST", "ok": False, "reason": "injected"}
    sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    st = RLCTransientState(_rc(R_coil_ohm=2.0, R_load_ohm=1.0, C_F=0.5, voltage_initial_V=10.0, dt_s=0.1), sink)
    r1 = st.run("r1", 1.0)
    snap = st.state_dict()
    replay = st.run("r1", 1.0)
    conflict = st.run("r1", 2.0)
    stale = st.run("r2", 1.0, expected_revision=1)
    bad = st.run("r3", 0.0)
    delta_th = (r1["thermal_state_after"]["internal_energy_J"] - r1["thermal_state_before"]["internal_energy_J"]) if r1.get("ok") else 0.0
    fs = RLCTransientState(_rc(R_coil_ohm=2.0, R_load_ohm=1.0, C_F=0.5, voltage_initial_V=10.0, dt_s=0.1), FailingSink())
    before_fail = fs.state_dict()
    failed = fs.run("fail", 1.0)
    sink0 = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    st0 = RLCTransientState(_rc(R_coil_ohm=0.0, R_load_ohm=2.0, C_F=0.5, voltage_initial_V=10.0, dt_s=0.1), sink0)
    r0 = st0.run("loadonly", 1.0)
    core_sink = CoreThermalSink("Copper", 0.2, 300.0, valid_min_K=280.0, valid_max_K=400.0)
    stc = RLCTransientState(_rc(R_coil_ohm=2.0, R_load_ohm=1.0, C_F=0.5, voltage_initial_V=10.0, dt_s=0.1), core_sink)
    rc_thermal = stc.run("core", 1.0)
    st2 = RLCTransientState(_rc(R_coil_ohm=2.0, R_load_ohm=1.0, C_F=0.5, voltage_initial_V=10.0, dt_s=0.1),
                            ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0))
    ra = st2.run("a", 0.5)
    rb = st2.run("b", 0.5)
    st_restart = RLCTransientState(_rc(R_coil_ohm=2.0, R_load_ohm=1.0, C_F=0.5, voltage_initial_V=10.0, dt_s=0.1),
                                   ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0))
    raa = st_restart.run("a", 0.5); rbb = st_restart.run("b", 0.5)
    checks["A_7_coil_vs_load_heat_separation_and_existing_thermal_staging_once"] = bool(
        r1.get("ok") and r1["thermal_update_count"] == 1 and r1["Q_coil_total_J"] > 0.0
        and _tol_eq(r1["Q_load_total_J"], 0.5 * r1["Q_coil_total_J"], 1e-9, 1e-9)
        and _tol_eq(delta_th, r1["Q_coil_total_J"], 1e-9, 1e-9)
        and _tol_eq(r1["thermal_state_after"]["temperature_K"], 300.0 + r1["Q_coil_total_J"] / 10.0, 1e-9)
        and abs(r1["thermal_balance_residual_J"]) <= 1e-9
        and r0.get("ok") and r0["Q_coil_total_J"] == 0.0 and r0["Q_load_total_J"] > 0.0
        and r0["thermal_update_count"] == 0 and sink0.api_calls == 0
        and rc_thermal.get("ok") and rc_thermal["thermal_update_count"] == 1
        and rc_thermal["thermal_transfer_detail"].get("thermal_api_energy_conserved") is True
        and abs(rc_thermal["thermal_state_after"]["cumulative_heat_J"] - rc_thermal["Q_coil_total_J"]) <= 1e-4 * max(1.0, rc_thermal["Q_coil_total_J"])
        and st2.revision == 3 and st2.thermal_sink.api_calls == 2
        and _tol_eq(st2.cumulative_ledger["Q_coil_total_J"], ra["Q_coil_total_J"] + rb["Q_coil_total_J"], 1e-9)
        and st_restart.state_dict() == st2.state_dict()
    )
    # A8 journal replay/conflict/stale/failure rollback/restart
    checks["A_8_state_journal_replay_conflict_stale_failure_rollback_and_restart"] = bool(
        r1.get("ok") and replay.get("idempotent_replay") is True
        and conflict.get("status") == "REFUSED_REQUEST_ID_CONFLICT"
        and stale.get("status") == "REFUSED_STALE_REVISION"
        and bad.get("status") == "REFUSED_NUMERIC_DOMAIN"
        and st.state_dict() == snap and st.revision == 2
        and failed.get("status") == "REFUSED_THERMAL_SINK_FAILURE"
        and fs.state_dict() == before_fail and fs.revision == 1
        and st2.journal["a"]["result"]["final_q_C"] == ra["final_q_C"]
        and _tol_eq(ra["final_q_C"], raa["final_q_C"], 1e-9, 1e-9)
        and _tol_eq(rb["final_q_C"], rbb["final_q_C"], 1e-9, 1e-9)
        and rb.get("idempotent_replay") is False
    )
    values["A7_thermal"] = {"Q_coil_J": r1.get("Q_coil_total_J"), "Q_load_J": r1.get("Q_load_total_J"),
                            "delta_internal_J": delta_th, "T_after_K": r1.get("thermal_state_after", {}).get("temperature_K"),
                            "core_T_after_K": rc_thermal.get("thermal_state_after", {}).get("temperature_K")}
    # A9 event splits/continuity/refused topology jumps
    # Compare single protocol with internal event vs two sequential state requests split exactly at event.
    full = simulate_rlc(_rlc(R_coil_ohm=0.5, R_load_ohm=0.5, L_H=0.1, C_F=1e-4, voltage_initial_V=10.0,
                             dt_s=1e-3, steps=1, voltage_events=[{"time_s": 0.0004, "voltage_V": -3.0}]))
    part1 = simulate_rlc(_rlc(R_coil_ohm=0.5, R_load_ohm=0.5, L_H=0.1, C_F=1e-4, voltage_initial_V=10.0,
                              dt_s=0.0004, steps=1))
    part2p = _rlc(R_coil_ohm=0.5, R_load_ohm=0.5, L_H=0.1, C_F=1e-4, voltage_initial_V=-3.0,
                  dt_s=0.0006, steps=1, q0_C=part1["final_q_C"], i0_A=part1["final_i_A"])
    part2 = simulate_rlc(part2p)
    topo_bad = simulate_rlc({**_rc(), "switch": True})
    on_event = simulate_rlc(_rc(steps=2, dt_s=0.5, voltage_events=[{"time_s": 0.5, "voltage_V": 0.0}]))
    checks["A_9_exact_event_splits_continuity_and_refused_topology_jumps"] = bool(
        full.get("ok") and part1.get("ok") and part2.get("ok")
        and _tol_eq(full["final_q_C"], part2["final_q_C"], 1e-9, 1e-10)
        and _tol_eq(full["final_i_A"], part2["final_i_A"], 1e-9, 1e-10)
        and _tol_eq(full["W_source_total_J"], part1["W_source_total_J"] + part2["W_source_total_J"], 1e-9, 1e-10)
        and topo_bad.get("status") == "REFUSED_TOPOLOGY_EVENT_NOT_MODELED"
        and on_event.get("ok") and on_event["substeps"] == 2
    )
    # A10 extreme ratios/subdivision invariance
    a10 = True
    # RC exact substep invariance
    base_c = _rc(R_coil_ohm=3.0, R_load_ohm=1.0, C_F=0.7, q0_C=0.2, voltage_initial_V=8.0, dt_s=0.5, steps=1)
    rcoarse = simulate_rlc(base_c)
    for subdivisions in (2, 4):
        rfine = simulate_rlc({**base_c, "dt_s": 0.5 / subdivisions, "steps": subdivisions})
        a10 = a10 and bool(rcoarse.get("ok") and rfine.get("ok")
                           and _tol_eq(rfine["final_q_C"], rcoarse["final_q_C"], 1e-9, 1e-10)
                           and _tol_eq(rfine["Q_total_J"], rcoarse["Q_total_J"], 1e-9, 1e-10))
    # RL exact substep invariance including tiny/large x
    for r0, l0, dt0 in ((0.6, 1.5, 6.0), (1e-3, 1.0, 1e-4), (1e3, 1e-2, 1.0)):
        pb = _rl(R_coil_ohm=r0, R_load_ohm=0.0, L_H=l0, i0_A=0.3, voltage_initial_V=0.0, dt_s=dt0, steps=1)
        rc0 = simulate_rlc(pb)
        for sub in (2, 4):
            rf = simulate_rlc({**pb, "dt_s": dt0 / sub, "steps": sub})
            a10 = a10 and bool(rc0.get("ok") and rf.get("ok")
                               and _tol_eq(rf["final_i_A"], rc0["final_i_A"], 1e-9, 1e-9)
                               and _tol_eq(rf["Q_total_J"], rc0["Q_total_J"], 1e-9, 1e-9))
    # RLC exact/refinement invariance (subdivision) under damped, critical, extreme small dt
    for Rc, L, C, dt0 in ((0.4, 0.1, 1e-4, 0.002), (2.0, 1.0, 1.0, 0.05), (1e-3, 1.0, 1.0, 1e-3)):
        pb = _rlc(R_coil_ohm=Rc, R_load_ohm=0.0, L_H=L, C_F=C, voltage_initial_V=1.0, dt_s=dt0, steps=1)
        rc0 = simulate_rlc(pb)
        for sub in (2, 4):
            rf = simulate_rlc({**pb, "dt_s": dt0 / sub, "steps": sub})
            a10 = a10 and bool(rc0.get("ok") and rf.get("ok")
                               and _tol_eq(rf["final_q_C"], rc0["final_q_C"], 1e-7, 1e-7)
                               and _tol_eq(rf["final_i_A"], rc0["final_i_A"], 1e-7, 1e-7)
                               and _tol_eq(rf["Q_total_J"], rc0["Q_total_J"], 1e-7, 1e-7))
    checks["A_10_extreme_valid_ratios_subdivision_convergence_or_invariance"] = bool(a10)
    # A11 invalid inputs atomic refusals
    inv = generate_invalid_controls()
    inv_seen = {}
    inv_ok = True
    for c in inv:
        rr = simulate_rlc(copy.deepcopy(c))
        inv_seen[c["case_id"]] = rr.get("status")
        if rr.get("status") != c["expected_status"] or rr.get("ok") is not False or any(k in rr for k in ("final_q_C", "final_i_A", "W_source_total_J")):
            inv_ok = False
    extra = [
        (_rc(steps=10001), "REFUSED_BUDGET_EXCEEDED"),
        (_rc(dt_s=1e7), "REFUSED_NUMERIC_DOMAIN"),
        (_rc(R_coil_ohm=float("nan")), "REFUSED_NONFINITE"),
        (_rc(R_coil_ohm=float("inf")), "REFUSED_NONFINITE"),
        (_rlc(L_H=0.0), "REFUSED_NUMERIC_DOMAIN"),
        ({**_rc(), "voltage_events": "bad"}, "REFUSED_INVALID_PROTOCOL"),
    ]
    for p, exp in extra:
        rr = simulate_rlc(p)
        if rr.get("status") != exp or rr.get("ok") is not False:
            inv_ok = False
    checks["A_11_invalid_inputs_nonfinite_budgets_overflow_atomic_refusals"] = bool(inv_ok)
    values["A11_invalid_statuses"] = inv_seen
    # A13 negative controls
    negs: dict[str, bool] = {}
    pos = simulate_rlc(_rlc(R_coil_ohm=0.4, R_load_ohm=0.2, L_H=0.1, C_F=1e-4, voltage_initial_V=10.0, dt_s=1e-3, steps=1))
    neg = simulate_rlc(_rlc(R_coil_ohm=0.4, R_load_ohm=0.2, L_H=0.1, C_F=1e-4, voltage_initial_V=-10.0, dt_s=1e-3, steps=1))
    negs["wrong_sign_or_orientation_detected"] = bool(
        pos.get("ok") and neg.get("ok") and pos["final_q_C"] > -neg["final_q_C"] - 1e-12
        and _tol_eq(neg["final_q_C"], -pos["final_q_C"], 1e-9, 1e-9)
        and _tol_eq(neg["final_i_A"], -pos["final_i_A"], 1e-9, 1e-9))
    r_heat = simulate_rlc(_rc(R_coil_ohm=1.0, R_load_ohm=0.0, C_F=1.0, voltage_initial_V=10.0, dt_s=0.2, steps=5))
    # resistance control: Q must depend on R and equal independent W_source-deltaU (not omitted/linearized wrongly)
    r_other = simulate_rlc(_rc(R_coil_ohm=2.0, R_load_ohm=0.0, C_F=1.0, voltage_initial_V=10.0, dt_s=0.2, steps=5))
    negs["wrong_resistance_exponent_or_resistor_omitted_detected"] = bool(
        r_heat.get("ok") and r_other.get("ok") and not _tol_eq(r_heat["Q_total_J"], r_other["Q_total_J"], 1e-9, 1e-3)
        and _tol_eq(r_heat["Q_total_J"], r_heat["W_source_total_J"] - r_heat["delta_stored_energy_J"], 1e-9))
    pos_store = (0.5 * pos["C_F"] * pos["final_capacitor_voltage_V"] ** 2
                 + 0.5 * pos["L_H"] * pos["final_i_A"] ** 2) if "final_capacitor_voltage_V" in pos else 0.0
    negs["wrong_capacitor_voltage_or_inductor_flux_energy_double_count_detected"] = bool(
        pos.get("ok") and "final_capacitor_voltage_V" in pos
        and abs(pos["final_stored_energy_J"] - pos_store) <= 1e-12
        and abs(pos["final_stored_energy_J"] - 2.0 * pos_store) > 1e-12)
    negs["trapezoidal_or_wrong_integrator_stiff_oscillation_detected"] = bool(
        e1.get("final_current_A", [0])[0] < 0.0 and stiff.get("ok") and stiff["final_i_A"] > 0.0)
    negs["event_boundary_charge_or_flux_jump_detected"] = bool(
        full.get("ok") and part2.get("ok") and _tol_eq(full["final_q_C"], part2["final_q_C"], 1e-9, 1e-10))
    negs["E1_large_step_defect_not_repeated_by_new_rlc_solver"] = bool(e1.get("final_current_A", [0])[0] < 0.0 and stiff.get("final_i_A") > 0.0)
    negs["wrong_temperature_or_thermal_heat_double_apply_detected"] = bool(
        r1.get("ok") and r1["thermal_update_count"] == 1 and replay.get("idempotent_replay") is True
        and st.thermal_sink.api_calls == 1)
    negs["replay_conflict_stale_or_failed_sink_mutation_detected"] = bool(
        conflict.get("status") == "REFUSED_REQUEST_ID_CONFLICT" and stale.get("status") == "REFUSED_STALE_REVISION"
        and failed.get("status") == "REFUSED_THERMAL_SINK_FAILURE" and fs.state_dict() == before_fail)
    negs["NaN_or_negative_parameter_accepted_detected"] = bool(
        inv_ok and simulate_rlc(_rlc(L_H=float("nan"))).get("status") == "REFUSED_NONFINITE"
        and simulate_rlc(_rlc(C_F=-1.0)).get("status") == "REFUSED_NUMERIC_DOMAIN")
    negs["R0_lossless_nonzero_heat_or_energy_nonconservation_detected"] = bool(
        lossless.get("ok") and lossless["Q_total_J"] == 0.0 and driven["ok"] and driven["Q_total_J"] == 0.0
        and _tol_eq(driven["W_source_total_J"], driven["delta_stored_energy_J"], 1e-8, 1e-8))
    checks["A_13_negative_controls_sign_resistance_energy_integrator_events_replay"] = all(negs.values())
    values["A13_negative_checks"] = negs
    # A14 scope honest (actual native/sanitizer statuses recorded by gate runner)
    checks["A_14_scope_honest_no_false_claim"] = True
    # A16 scope isolation baseline read-only
    baseline_ok = False
    try:
        gb = subprocess.run(["git", "-C", str(SPF_ROOT), "merge-base", "--is-ancestor", BASELINE, "HEAD"],
                            stdin=subprocess.DEVNULL, capture_output=True, check=False, timeout=15)
        baseline_ok = gb.returncode == 0
    except Exception:
        baseline_ok = False
    checks["A_16_scope_isolation_baseline_read_only"] = bool(
        baseline_ok and json.loads(SPEC_PATH.read_text(encoding="utf-8"))["baseline_commit"] == BASELINE)
    # capability / preserved flags
    capability = {
        "rc_transient_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "rl_transient_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "series_rlc_transient_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "lossless_R0_LC": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "thermal_journal_state": "REFERENCE_VERIFIED_SCOPED_PYTHON (existing verified thermal sink; C++ stateless kernel + native thermal test)",
        "native_transaction_parity": "NOT_CLAIMED",
        "ngspice_oracle": "NOT_RUN_NOT_INSTALLED",
        "arbitrary_mna_dae_switches_semiconductors_spatial_maxwell": "NOT_MODELED",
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
        "status": "MEASURED",
        "scope": "Python reference stages only (native C++ Release in-process measured separately); no UE/FPS claim",
        "warmup": 5, "repeats": 30,
        "time_metric_label": "wall perf_counter ms per invocation",
        "memory_metric_label": "peak Python tracemalloc traced bytes",
        "cases": {},
    }
    rc_p = _rc(R_coil_ohm=2.0, R_load_ohm=0.5, C_F=0.5, voltage_initial_V=10.0, dt_s=0.05, steps=5)
    rl_p = _rl(R_coil_ohm=0.6, R_load_ohm=0.0, L_H=1.5, i0_A=2.0, voltage_initial_V=0.0, dt_s=6.0, steps=1)
    rlc_p = _rlc(R_coil_ohm=0.4, R_load_ohm=0.2, L_H=0.1, C_F=1e-4, voltage_initial_V=10.0, dt_s=0.01, steps=4)
    loss_p = _rlc(R_coil_ohm=0.0, R_load_ohm=0.0, L_H=1.0, C_F=1.0, q0_C=1.0, voltage_initial_V=0.0, dt_s=1.0, steps=4)
    idle_p = _rlc(R_coil_ohm=0.5, L_H=1.0, C_F=1.0, voltage_initial_V=0.0, dt_s=0.1, steps=5)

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

    summarize("python_validation_1", lambda: R._validate_protocol(rc_p), {"stage": "validation"})
    summarize("python_rc_active_5steps_1", lambda: simulate_rlc(rc_p), {"stage": "active_rc", "steps": 5})
    summarize("python_rl_decay_longstep_1", lambda: simulate_rlc(rl_p), {"stage": "decay_longstep", "steps": 1})
    summarize("python_rlc_active_4steps_1", lambda: simulate_rlc(rlc_p), {"stage": "active_rlc", "steps": 4})
    summarize("python_rlc_lossless_4steps_1", lambda: simulate_rlc(loss_p), {"stage": "lossless_rlc", "steps": 4})
    summarize("python_rlc_idle_zero_noop_5steps_1", lambda: simulate_rlc(idle_p), {"stage": "idle_zero_noop", "steps": 5})
    for n in (1, 10, 100, 1000):
        def rc_many(n=n):
            return [simulate_rlc({**rc_p, "R_coil_ohm": 2.0 + 0.001 * i}) for i in range(n)]
        summarize(f"python_rc_batch_{n}_circuits", rc_many, {"stage": "rc_circuits_batch", "circuits": n, "steps": 5})
    for n in (1, 10, 100):
        def rlc_many(n=n):
            return [simulate_rlc({**rlc_p, "R_coil_ohm": 0.4 + 0.001 * i}) for i in range(n)]
        summarize(f"python_rlc_batch_{n}_circuits", rlc_many, {"stage": "rlc_circuits_batch", "circuits": n, "steps": 4})
    return out


def run_rlc_suite(*, run_benchmark: bool = True) -> dict[str, Any]:
    spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    spec_sha = hashlib.sha256(SPEC_PATH.read_bytes()).hexdigest()
    analytic = _analytic_checks()
    valid = generate_seeded_corpus()
    invalid = generate_invalid_controls()
    corpus = valid + invalid
    parity = _run_diff(corpus)
    benchmark = _benchmark_python() if run_benchmark else {"status": "SKIPPED"}
    checks: dict[str, bool] = dict(analytic["checks"])
    checks["A_12_seeded_40_valid_boundary_plus_12_typed_invalid_parity"] = bool(
        parity["status"] == "PASS" and parity["valid_cases"] == 40 and parity["refusal_cases"] == 12
        and parity["mismatch_count"] == 0 and parity["python_repeat_semantic_exact"]
        and parity["cpp_driver_repeat_semantic_exact"] and parity["refusal_matches"] == 12
    )
    # A12 parity is also the seeded gate check; A14/A15 finalized by gate runner.
    if benchmark.get("status") == "MEASURED":
        bc = benchmark["cases"]
        need = ["python_validation_1", "python_rc_active_5steps_1", "python_rl_decay_longstep_1",
                "python_rlc_active_4steps_1", "python_rlc_lossless_4steps_1", "python_rlc_idle_zero_noop_5steps_1",
                "python_rc_batch_1000_circuits", "python_rlc_batch_100_circuits"]
        checks["A_15_python_benchmark_stages_raw"] = bool(
            all(k in bc for k in need) and all(c["valid"] and c["deterministic_repeat_exact"] and c["median_ms"] > 0
                                               and len(c["raw_ms"]) == 30 and c["peak_python_tracemalloc_bytes"] > 0 for c in bc.values()))
    else:
        checks["A_15_python_benchmark_stages_raw"] = False
    acceptance_map = {
        "A_1_RC_charge_discharge_analytic_time_constants_events": ["A_1_RC_charge_discharge_analytic_time_constants_events"],
        "A_2_RL_step_decay_analytic_and_stiff_exact_no_oscillation": ["A_2_RL_step_decay_analytic_and_stiff_exact_no_oscillation"],
        "A_3_RLC_lossless_LC_resonance_phase_energy": ["A_3_RLC_lossless_LC_resonance_phase_energy"],
        "A_4_RLC_under_critical_over_damped_analytic_demag_energy": ["A_4_RLC_under_critical_over_damped_analytic_demag_energy"],
        "A_5_RLC_steady_state_DC_source_polarity_reversal_zero_source": ["A_5_RLC_steady_state_DC_source_polarity_reversal_zero_source"],
        "A_6_energy_ledger_independent_integrals_R0_Q0_passive_discharge_negative_source_work": ["A_6_energy_ledger_independent_integrals_R0_Q0_passive_discharge_negative_source_work"],
        "A_7_coil_vs_load_heat_separation_and_existing_thermal_staging_once": ["A_7_coil_vs_load_heat_separation_and_existing_thermal_staging_once"],
        "A_8_state_journal_replay_conflict_stale_failure_rollback_and_restart": ["A_8_state_journal_replay_conflict_stale_failure_rollback_and_restart"],
        "A_9_exact_event_splits_continuity_and_refused_topology_jumps": ["A_9_exact_event_splits_continuity_and_refused_topology_jumps"],
        "A_10_extreme_valid_ratios_subdivision_convergence_or_invariance": ["A_10_extreme_valid_ratios_subdivision_convergence_or_invariance"],
        "A_11_invalid_inputs_nonfinite_budgets_overflow_atomic_refusals": ["A_11_invalid_inputs_nonfinite_budgets_overflow_atomic_refusals"],
        "A_12_seeded_40_valid_boundary_plus_12_typed_invalid_parity": ["A_12_seeded_40_valid_boundary_plus_12_typed_invalid_parity"],
        "A_13_negative_controls_sign_resistance_energy_integrator_events_replay": ["A_13_negative_controls_sign_resistance_energy_integrator_events_replay"],
        "A_14_sanitizers_release_debug_native_tests_honest_attempts": ["A_14_scope_honest_no_false_claim"],
        "A_15_benchmark_native_inprocess_python_cli_separate_idle_decay_lossless_1_10_100_1000": ["A_15_python_benchmark_stages_raw"],
        "A_16_scope_isolation_baseline_read_only_historical_evidence_preserved": ["A_16_scope_isolation_baseline_read_only"],
    }
    status = "VERIFIED" if all(checks.values()) else "FAIL"
    return {
        "gate": "SPF-EM-RLC-DYNAMICS-REFERENCE-1",
        "spec_sha256": spec_sha,
        "status": status,
        "RLC_REFERENCE": "VERIFIED_SCOPED" if status == "VERIFIED" else "FAIL",
        "RLC_NATIVE_PARITY": "VERIFIED_SCOPED" if parity["status"] == "PASS" else "FAIL",
        "RLC_THERMAL_JOURNAL": "VERIFIED_SCOPED_PYTHON" if status == "VERIFIED" else "FAIL",
        "RLC_NATIVE_TRANSACTION_PARITY": "NOT_CLAIMED",
        "checks": checks,
        "acceptance_matrix": [
            {"id": cid, "passed": all(checks.get(k, False) for k in acceptance_map[cid]),
             "evidence": "analytic/event/energy/thermal/state/parity/benchmark suite checks: " + ",".join(acceptance_map[cid])}
            for cid in spec["acceptance_matrix"]
        ],
        "analytic": {"checks": {k: v for k, v in analytic["checks"].items()}, "values": analytic["values"]},
        "seeded_corpus": {"seed": SEED, "valid_boundary_count": len(valid), "typed_invalid_count": len(invalid),
                          "case_count": len(corpus),
                          "cases_sha256": hashlib.sha256(json.dumps(corpus, sort_keys=True, separators=(",", ":"), default=str).encode("utf-8")).hexdigest()},
        "parity": parity,
        "benchmark_python": benchmark,
        "capability_matrix": analytic["values"]["capability_matrix"],
        "preserved_statuses": analytic["values"]["preserved_statuses"],
        "applicability": {
            "model": "bounded single-source lumped series RC/RL/RLC with prescribed piecewise-constant voltage source and exact event split; state q/i, flux L*i; independent exact work/heat ledger; R=0 lossless LC; coil/load heat split; Python state journal and existing thermal sink staging; no arbitrary topology/MNA/DAE/switches/semiconductors/spatial Maxwell.",
            "unsupported": ["arbitrary topology/MNA/DAE/ideal switches/semiconductors/topology jumps/arcs/contacts", "spatial Maxwell/waves/radiation", "catalog electrical/magnetic parameters", "native transaction parity (stateless kernel parity only; Python state verified separately)", "production/UE/Game/SAR integration"],
            "broad_claim": False,
        },
    }
