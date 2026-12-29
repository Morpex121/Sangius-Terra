"""SPF-EM-RLC-DYNAMICS-REFERENCE-1 Pack 4 Gate A Python reference.

Bounded single-source lumped series RC, RL and RLC transients with exact
piecewise-constant source event splitting, analytic/exact matrix-transition
stepping, independent source-work/Joule-heat integrals, explicit coil/load
heat split, zero-loss R=0 branch, typed atomic refusals and Python-only
stateful thermal/journal orchestration over existing verified thermal sinks.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
from typing import Any

DT_MIN_S = 1.0e-9
DT_MAX_S = 1.0e6
STEPS_MAX = 10000
EVENTS_MAX = 1000
R_MAX_OHM = 1.0e12
L_MIN_H = 1.0e-12
L_MAX_H = 1.0e6
C_MIN_F = 1.0e-12
C_MAX_F = 1.0e6
V_MAX = 1.0e9
Q_MAX = 1.0e6
I_MAX = 1.0e9
ENERGY_MAX_J = 1.0e12
MAX_EXPM_SQUARINGS = 80
EXPM_TERMS = 32
STATE_ABS_TOL = 1.0e-8
STATE_REL_TOL = 1.0e-9
ENERGY_ABS_TOL_J = 1.0e-9
ENERGY_REL_TOL = 1.0e-8
RESIDUAL_ABS_TOL_J = 1.0e-8
RESIDUAL_SCALE_REL_TOL = 1.0e-7


def _refuse(code: str, reason: str) -> dict[str, Any]:
    return {"status": code, "ok": False, "reason": reason}


def _finite(x: Any) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(float(x))


def _matmul(A: list[list[float]], B: list[list[float]]) -> list[list[float]]:
    n = len(A)
    C = [[0.0] * n for _ in range(n)]
    for i in range(n):
        Ai = A[i]
        Ci = C[i]
        for k in range(n):
            aik = Ai[k]
            if aik == 0.0:
                continue
            Bk = B[k]
            for j in range(n):
                Ci[j] += aik * Bk[j]
    return C


def expm_small(A: list[list[float]]) -> list[list[float]] | None:
    """Scaling-and-squaring Taylor exponential for small n x n matrices."""
    n = len(A)
    if n == 0 or any(len(row) != n for row in A):
        return None
    for row in A:
        for x in row:
            if not math.isfinite(x):
                return None
    norm = 0.0
    for row in A:
        s = 0.0
        for x in row:
            s += abs(x)
        if s > norm:
            norm = s
    I = [[1.0 if i == j else 0.0 for j in range(n)] for i in range(n)]
    if norm == 0.0:
        return I
    s = 0
    scaled_norm = norm
    while scaled_norm > 0.5 and s < MAX_EXPM_SQUARINGS:
        scaled_norm *= 0.5
        s += 1
    if s >= MAX_EXPM_SQUARINGS and scaled_norm > 0.5:
        return None
    factor = math.ldexp(1.0, -s)
    B = [[A[i][j] * factor for j in range(n)] for i in range(n)]
    P = [row[:] for row in I]
    T = [row[:] for row in I]
    for k in range(1, EXPM_TERMS + 1):
        T = _matmul(T, B)
        inv_k = 1.0 / float(k)
        max_t = 0.0
        for i in range(n):
            for j in range(n):
                T[i][j] *= inv_k
                P[i][j] += T[i][j]
                if abs(T[i][j]) > max_t:
                    max_t = abs(T[i][j])
        max_p = 0.0
        for i in range(n):
            for j in range(n):
                if abs(P[i][j]) > max_p:
                    max_p = abs(P[i][j])
        if max_t <= 1.0e-18 * max(1.0, max_p):
            break
    for _ in range(s):
        P = _matmul(P, P)
    for row in P:
        for x in row:
            if not math.isfinite(x):
                return None
    return P


def _f1_series_parts(x: float) -> tuple[float, float, float]:
    """Return f1=1-exp(-x), J1=int_0^x f1, J2=int_0^x f1^2 stably."""
    if x < 1.0e-3:
        x2 = x * x; x3 = x2 * x; x4 = x3 * x; x5 = x4 * x; x6 = x5 * x; x7 = x6 * x
        f1 = x - x2 / 2.0 + x3 / 6.0 - x4 / 24.0 + x5 / 120.0 - x6 / 720.0 + x7 / 5040.0
        J1 = x2 / 2.0 - x3 / 6.0 + x4 / 24.0 - x5 / 120.0 + x6 / 720.0 - x7 / 5040.0
        J2 = x3 / 3.0 - x4 / 4.0 + 7.0 * x5 / 60.0 - x6 / 24.0 + 31.0 * x7 / 2520.0
        return f1, J1, J2
    e = math.exp(-x) if x < 745.0 else 0.0
    e2 = math.exp(-2.0 * x) if x < 372.0 else 0.0
    f1 = 1.0 - e
    J1 = x - f1
    g2 = 0.5 * (1.0 - e2)
    J2 = x - 2.0 * f1 + g2
    return f1, J1, J2


def _rc_segment(q: float, V: float, R: float, C: float, h: float) -> dict[str, Any]:
    tau = R * C
    x = h / tau
    if x == 0.0:
        return {"ok": True, "q": q, "i": 0.0, "W_source_J": 0.0, "Q_total_J": 0.0}
    e = math.exp(-x) if x < 745.0 else 0.0
    q_eq = C * V
    i0 = (V - q / C) / R
    q1 = q_eq + (q - q_eq) * e
    i1 = i0 * e
    g2 = -0.5 * math.expm1(-2.0 * x) if x < 372.0 else 0.5
    I2 = i0 * i0 * tau * g2
    Q = R * I2
    W = V * (q1 - q)
    return {"ok": True, "q": q1, "i": i1, "W_source_J": W, "Q_total_J": Q}


def _rl_segment(i: float, V: float, R: float, L: float, h: float) -> dict[str, Any]:
    tau = L / R
    x = h / tau
    if x == 0.0:
        return {"ok": True, "i": i, "W_source_J": 0.0, "Q_total_J": 0.0}
    f1, J1, J2 = _f1_series_parts(x)
    e = math.exp(-x) if x < 745.0 else 0.0
    i_eq = V / R
    d = i - i_eq
    i1 = i - d * f1
    int_i = tau * (i * x - d * J1)
    W = V * int_i
    bracket = i * i * x - 2.0 * i * d * J1 + d * d * J2
    Q = L * bracket
    return {"ok": True, "i": i1, "W_source_J": W, "Q_total_J": Q}


def _rlc_segment(q: float, i: float, V: float, R: float, L: float, C: float, h: float) -> dict[str, Any]:
    x = q - C * V
    y = i
    if x == 0.0 and y == 0.0 and V == 0.0:
        return {"ok": True, "q": q, "i": i, "W_source_J": 0.0, "Q_total_J": 0.0, "noop_zero_state": True}
    w0sq = 1.0 / (L * C)
    w0 = math.sqrt(w0sq)
    alpha = R / (2.0 * L)
    if R == 0.0:
        arg = w0 * h
        if not math.isfinite(arg):
            return {"ok": False, "status": "REFUSED_OVERFLOW", "reason": "lossless phase argument overflow"}
        c = math.cos(arg)
        s = math.sin(arg)
        x1 = x * c + (y / w0) * s
        y1 = -x * w0 * s + y * c
        q1 = x1 + C * V
        W = V * (q1 - q)
        return {"ok": True, "q": q1, "i": y1, "W_source_J": W, "Q_total_J": 0.0}
    A2 = [[0.0, h], [-w0sq * h, -2.0 * alpha * h]]
    E2 = expm_small(A2)
    if E2 is None:
        return {"ok": False, "status": "REFUSED_OVERFLOW", "reason": "state transition matrix exponential failed"}
    x1 = E2[0][0] * x + E2[0][1] * y
    y1 = E2[1][0] * x + E2[1][1] * y
    q1 = x1 + C * V
    B4 = [
        [0.0, 2.0 * h, 0.0, 0.0],
        [-w0sq * h, -2.0 * alpha * h, h, 0.0],
        [0.0, -2.0 * w0sq * h, -4.0 * alpha * h, 0.0],
        [0.0, 0.0, h, 0.0],
    ]
    M4 = expm_small(B4)
    if M4 is None:
        return {"ok": False, "status": "REFUSED_OVERFLOW", "reason": "energy integral matrix exponential failed"}
    I2 = M4[3][0] * x * x + M4[3][1] * x * y + M4[3][2] * y * y
    if not math.isfinite(I2):
        return {"ok": False, "status": "REFUSED_OVERFLOW", "reason": "dissipation integral nonfinite"}
    if I2 < 0.0 and abs(I2) <= 1.0e-14 * max(1.0, h * (abs(y) + abs(x) * w0) ** 2):
        I2 = 0.0
    if I2 < 0.0:
        return {"ok": False, "status": "REFUSED_ENERGY_LEDGER_RESIDUAL", "reason": "negative Joule integral"}
    Q = R * I2
    W = V * (q1 - q)
    return {"ok": True, "q": q1, "i": y1, "W_source_J": W, "Q_total_J": Q}


def _validate_protocol(protocol: Any) -> tuple[dict[str, Any] | None, dict[str, Any] | None]:
    if not isinstance(protocol, dict):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "protocol must be object")
    if protocol.get("topology_event") or protocol.get("topology_events") or protocol.get("switch") or protocol.get("disconnect") or protocol.get("ideal_switch") or protocol.get("impulse"):
        return None, _refuse("REFUSED_TOPOLOGY_EVENT_NOT_MODELED", "switching/topology jumps/disconnect/impulse are not modeled")
    topo = protocol.get("topology")
    if not isinstance(topo, str):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "topology must be rc/rl/rlc")
    if topo not in ("rc", "rl", "rlc"):
        return None, _refuse("REFUSED_UNSUPPORTED_TOPOLOGY", "only series rc/rl/rlc passive topologies are supported")
    steps = protocol.get("steps", 1)
    if not isinstance(steps, int) or isinstance(steps, bool) or steps < 1 or steps > STEPS_MAX:
        return None, _refuse("REFUSED_BUDGET_EXCEEDED", "steps must be integer in [1,10000]")
    dt = protocol.get("dt_s")
    if not _finite(dt):
        return None, _refuse("REFUSED_NONFINITE", "dt_s must be finite")
    dt = float(dt)
    if dt < DT_MIN_S or dt > DT_MAX_S:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "dt_s outside declared range")
    Rcoil = protocol.get("R_coil_ohm", 0.0)
    Rload = protocol.get("R_load_ohm", 0.0)
    if not _finite(Rcoil) or not _finite(Rload):
        return None, _refuse("REFUSED_NONFINITE", "resistance parameters must be finite")
    Rcoil, Rload = float(Rcoil), float(Rload)
    if Rcoil < 0.0 or Rload < 0.0 or Rcoil > R_MAX_OHM or Rload > R_MAX_OHM:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "resistances must be nonnegative within declared bounds")
    Rtot = Rcoil + Rload
    if not math.isfinite(Rtot) or Rtot > R_MAX_OHM:
        return None, _refuse("REFUSED_OVERFLOW", "total resistance overflow")
    L = protocol.get("L_H", 0.0)
    C = protocol.get("C_F", 0.0)
    if topo in ("rl", "rlc"):
        if not _finite(L):
            return None, _refuse("REFUSED_NONFINITE", "L_H must be finite")
        L = float(L)
        if L <= 0.0 or L < L_MIN_H or L > L_MAX_H:
            return None, _refuse("REFUSED_NUMERIC_DOMAIN", "L_H must be >0 within declared bounds")
    else:
        if L not in (None, 0, 0.0) and L != 0.0:
            if not _finite(L):
                return None, _refuse("REFUSED_NONFINITE", "L_H must be finite")
            if float(L) != 0.0:
                return None, _refuse("REFUSED_INVALID_PROTOCOL", "L_H must be absent/0 for rc topology")
        L = 0.0
    if topo in ("rc", "rlc"):
        if not _finite(C):
            return None, _refuse("REFUSED_NONFINITE", "C_F must be finite")
        C = float(C)
        if C <= 0.0 or C < C_MIN_F or C > C_MAX_F:
            return None, _refuse("REFUSED_NUMERIC_DOMAIN", "C_F must be >0 within declared bounds")
    else:
        if C not in (None, 0, 0.0) and C != 0.0:
            if not _finite(C):
                return None, _refuse("REFUSED_NONFINITE", "C_F must be finite")
            if float(C) != 0.0:
                return None, _refuse("REFUSED_INVALID_PROTOCOL", "C_F must be absent/0 for rl topology")
        C = 0.0
    if topo in ("rc", "rl") and Rtot <= 0.0:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "rc/rl reduction requires R_total>0; R=0 impulse/algebraic case not modeled")
    q0 = protocol.get("q0_C", 0.0) if topo in ("rc", "rlc") else 0.0
    i0 = protocol.get("i0_A", 0.0) if topo in ("rl", "rlc") else 0.0
    if not _finite(q0) or not _finite(i0):
        return None, _refuse("REFUSED_NONFINITE", "initial state must be finite")
    q0, i0 = float(q0), float(i0)
    if abs(q0) > Q_MAX or abs(i0) > I_MAX:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "initial state outside declared bounds")
    V0 = protocol.get("voltage_initial_V", 0.0)
    if not _finite(V0):
        return None, _refuse("REFUSED_NONFINITE", "voltage_initial_V must be finite")
    V0 = float(V0)
    if abs(V0) > V_MAX:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "voltage_initial_V outside declared bounds")
    T_end = dt * float(steps)
    if not math.isfinite(T_end) or T_end > 1.0e10:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "total duration outside declared bounds")
    events_raw = protocol.get("voltage_events", [])
    if events_raw is None:
        events_raw = []
    if not isinstance(events_raw, (list, tuple)):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "voltage_events must be list")
    if len(events_raw) > EVENTS_MAX:
        return None, _refuse("REFUSED_BUDGET_EXCEEDED", "voltage_events exceeds max")
    evs: list[tuple[float, float]] = []
    for ev in events_raw:
        if not isinstance(ev, dict) or "time_s" not in ev or "voltage_V" not in ev:
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "event requires time_s and voltage_V")
        t = ev.get("time_s"); v = ev.get("voltage_V")
        if not _finite(t) or not _finite(v):
            return None, _refuse("REFUSED_NONFINITE", "event time/voltage must be finite")
        t, v = float(t), float(v)
        if t < 0.0 or t > T_end:
            return None, _refuse("REFUSED_EVENT_OUT_OF_RANGE", "event time outside [0,total_duration]")
        if abs(v) > V_MAX:
            return None, _refuse("REFUSED_NUMERIC_DOMAIN", "event voltage outside declared bounds")
        evs.append((t, v))
    evs.sort(key=lambda z: z[0])
    tol_t = 1.0e-12 * max(1.0, T_end)
    merged: list[tuple[float, float]] = []
    for t, v in evs:
        if merged and abs(t - merged[-1][0]) <= tol_t:
            if abs(v - merged[-1][1]) > 1.0e-12 * max(1.0, abs(v), abs(merged[-1][1])):
                return None, _refuse("REFUSED_CONFLICTING_EVENT", "conflicting voltage events at same time")
        else:
            merged.append((t, v))
    q: dict[str, Any] = {
        "topology": topo, "steps": steps, "dt_s": dt, "T_end_s": T_end,
        "R_coil_ohm": Rcoil, "R_load_ohm": Rload, "R_total_ohm": Rtot,
        "L_H": L, "C_F": C, "q0_C": q0, "i0_A": i0,
        "voltage_initial_V": V0, "events": merged,
    }
    return q, None


def _simulate_normalized(p: dict[str, Any], q_start: float | None = None, i_start: float | None = None,
                         voltage_start: float | None = None) -> dict[str, Any]:
    topo = p["topology"]
    dt = p["dt_s"]; steps = p["steps"]; T_end = p["T_end_s"]
    Rc = p["R_coil_ohm"]; Rl = p["R_load_ohm"]; Rt = p["R_total_ohm"]
    L = p["L_H"]; C = p["C_F"]
    q = p["q0_C"] if q_start is None else float(q_start)
    i = p["i0_A"] if i_start is None else float(i_start)
    Vcur = p["voltage_initial_V"] if voltage_start is None else float(voltage_start)
    events = p["events"]
    ev_idx = 0
    tol_t = 1.0e-12 * max(1.0, T_end)
    while ev_idx < len(events) and events[ev_idx][0] <= tol_t:
        Vcur = events[ev_idx][1]
        ev_idx += 1
    # energy helpers
    def stored(qv: float, iv: float) -> float:
        e = 0.0
        if topo in ("rc", "rlc"):
            e += qv * qv / (2.0 * C)
        if topo in ("rl", "rlc"):
            e += 0.5 * L * iv * iv
        return e
    U0 = stored(q, i)
    Wtot = 0.0; Qtot_tot = 0.0; Qcoil_tot = 0.0; Qload_tot = 0.0
    max_res = 0.0; max_abs_i = abs(i); substeps_total = 0; transition_calls = 0
    step_records: list[dict[str, Any]] = []
    for k in range(steps):
        t0 = k * dt; t1 = (k + 1) * dt
        q_step = q; i_step = i
        U_step0 = stored(q, i)
        step_sub: list[tuple[float, float, float]] = []  # (h, V, Qseg)
        cur_t = t0
        # events at start time are applied at start
        while ev_idx < len(events) and abs(events[ev_idx][0] - t0) <= tol_t:
            Vcur = events[ev_idx][1]
            ev_idx += 1
        internal_times: list[tuple[float, float]] = []
        while ev_idx < len(events) and events[ev_idx][0] < t1 - tol_t:
            internal_times.append(events[ev_idx]); ev_idx += 1
        pts = [cur_t] + [et for et, _ in internal_times] + [t1]
        Vseg = Vcur
        step_W = 0.0; step_Q = 0.0
        for idx in range(len(pts) - 1):
            a = pts[idx]; b = pts[idx + 1]
            h = b - a
            if h <= 0.0:
                continue
            substeps_total += 1
            transition_calls += 1
            if topo == "rc":
                seg = _rc_segment(q, Vseg, Rt, C, h)
                if not seg.get("ok"):
                    return seg
                q = seg["q"]; i = seg["i"]
            elif topo == "rl":
                seg = _rl_segment(i, Vseg, Rt, L, h)
                if not seg.get("ok"):
                    return seg
                i = seg["i"]
            else:
                seg = _rlc_segment(q, i, Vseg, Rt, L, C, h)
                if not seg.get("ok"):
                    return seg
                q = seg["q"]; i = seg["i"]
            if not (math.isfinite(q) and math.isfinite(i)):
                return {"status": "REFUSED_OVERFLOW", "ok": False, "reason": "nonfinite state during stepping"}
            max_abs_i = max(max_abs_i, abs(i))
            step_W += seg["W_source_J"]; step_Q += seg["Q_total_J"]
            if abs(seg["W_source_J"]) > ENERGY_MAX_J * 10.0 or seg["Q_total_J"] > ENERGY_MAX_J * 10.0:
                return {"status": "REFUSED_OVERFLOW", "ok": False, "reason": "energy exceeds declared bound"}
            if idx < len(internal_times):
                Vseg = internal_times[idx][1]
                Vcur = Vseg
        # event exactly at t1 belongs to next start; leave ev_idx pointing to it
        U_step1 = stored(q, i)
        dU_step = U_step1 - U_step0
        Qcoil_step = (Rc / Rt) * step_Q if Rt > 0.0 else 0.0
        Qload_step = (Rl / Rt) * step_Q if Rt > 0.0 else 0.0
        res = step_W - (dU_step + step_Q)
        max_res = max(max_res, abs(res))
        Wtot += step_W; Qtot_tot += step_Q; Qcoil_tot += Qcoil_step; Qload_tot += Qload_step
        rec: dict[str, Any] = {
            "step": k, "t_start_s": t0, "t_end_s": t1,
            "W_source_J": step_W, "Q_total_J": step_Q, "Q_coil_J": Qcoil_step, "Q_load_J": Qload_step,
            "stored_energy_before_J": U_step0, "stored_energy_after_J": U_step1,
            "delta_stored_energy_J": dU_step, "energy_residual_J": res,
            "q_end_C": q, "i_end_A": i,
        }
        if topo in ("rc", "rlc"):
            rec["v_C_end_V"] = q / C
        if topo in ("rl", "rlc"):
            rec["flux_linkage_end_Wb"] = L * i
        step_records.append(rec)
        q_step = q; i_step = i
    Uf = stored(q, i)
    dU = Uf - U0
    total_res = Wtot - (dU + Qtot_tot)
    if max(abs(Wtot), abs(Qtot_tot), abs(Uf), abs(U0)) > ENERGY_MAX_J:
        return {"status": "REFUSED_OVERFLOW", "ok": False, "reason": "cumulative energy exceeds declared bound"}
    scale = max(1.0, abs(Wtot), abs(Uf), abs(U0), abs(Qtot_tot))
    tol = RESIDUAL_ABS_TOL_J + RESIDUAL_SCALE_REL_TOL * scale
    if abs(total_res) > tol or max_res > tol * 10.0:
        return {"status": "REFUSED_ENERGY_LEDGER_RESIDUAL", "ok": False,
                "reason": f"energy residual {total_res:.6g} exceeds tolerance {tol:.6g}"}
    if abs(q) > Q_MAX * 10.0 or abs(i) > I_MAX * 10.0:
        return {"status": "REFUSED_OVERFLOW", "ok": False, "reason": "final state exceeds declared bound"}
    out: dict[str, Any] = {
        "status": "OK", "ok": True, "topology": topo, "steps": steps, "dt_s": dt, "total_duration_s": T_end,
        "R_coil_ohm": Rc, "R_load_ohm": Rl, "R_total_ohm": Rt, "L_H": L, "C_F": C,
        "final_source_voltage_V": events[-1][1] if events and events[-1][0] <= T_end + tol_t else Vcur,
        "final_q_C": q, "final_i_A": i,
        "final_v_C_V": q / C if topo in ("rc", "rlc") else 0.0,
        "final_flux_linkage_Wb": L * i if topo in ("rl", "rlc") else 0.0,
        "final_stored_energy_J": Uf, "initial_stored_energy_J": U0, "delta_stored_energy_J": dU,
        "W_source_total_J": Wtot, "Q_total_J": Qtot_tot,
        "Q_coil_total_J": Qcoil_tot, "Q_load_total_J": Qload_tot,
        "energy_residual_J": total_res, "max_step_energy_residual_J": max_res,
        "compensation_J": 0.0, "max_abs_current_A": max_abs_i,
        "substeps": substeps_total, "state_transition_calls": transition_calls,
        "steps_detail": step_records,
    }
    if topo in ("rc", "rlc"):
        out["final_capacitor_voltage_V"] = q / C
    return out


def simulate_rlc(protocol: Any) -> dict[str, Any]:
    p, err = _validate_protocol(protocol)
    if err:
        return err
    assert p is not None
    return _simulate_normalized(p)


class RLCTransientState:
    """Python-only stateful RLC orchestration with thermal staging and request journal."""

    def __init__(self, base_protocol: dict[str, Any], thermal_sink: Any = None) -> None:
        if not isinstance(base_protocol, dict):
            raise ValueError("base_protocol must be dict")
        probe = copy.deepcopy(base_protocol)
        probe.update({"steps": 1, "dt_s": 1.0e-6, "voltage_events": []})
        p, err = _validate_protocol(probe)
        if err:
            raise ValueError(f"{err['status']}: {err.get('reason')}")
        assert p is not None
        self.params = p
        self.topology = p["topology"]
        self.q = p["q0_C"]
        self.i = p["i0_A"]
        self.voltage_V = p["voltage_initial_V"]
        self.time_s = 0.0
        self.revision = 1
        self.step_count = 0
        self.journal: dict[str, dict[str, Any]] = {}
        self.thermal_sink = copy.deepcopy(thermal_sink) if thermal_sink is not None else None
        self.cumulative_ledger = {
            "W_source_total_J": 0.0, "Q_total_J": 0.0, "Q_coil_total_J": 0.0,
            "Q_load_total_J": 0.0, "delta_stored_energy_J": 0.0, "energy_residual_J": 0.0,
            "thermal_update_count": 0, "compensation_J": 0.0,
        }

    def state_dict(self) -> dict[str, Any]:
        return {
            "revision": self.revision, "time_s": self.time_s, "step_count": self.step_count,
            "topology": self.topology, "q_C": self.q, "i_A": self.i,
            "source_voltage_V": self.voltage_V,
            "cumulative_ledger": copy.deepcopy(self.cumulative_ledger),
            "journal_ids": sorted(self.journal.keys()),
            "thermal_sink": copy.deepcopy(self.thermal_sink.state_dict()) if self.thermal_sink is not None else None,
        }

    def run(self, request_id: str, duration_s: float, *, voltage_events: list[dict[str, Any]] | None = None,
            expected_revision: int | None = None) -> dict[str, Any]:
        if not isinstance(request_id, str) or not request_id.strip():
            return _refuse("REFUSED_INVALID_SOURCE_ID", "request_id must be nonempty string")
        if not _finite(duration_s):
            return _refuse("REFUSED_NONFINITE", "duration_s must be finite")
        duration = float(duration_s)
        evs = [] if voltage_events is None else voltage_events
        payload = {"duration_s": duration, "voltage_events": copy.deepcopy(evs),
                   "expected_revision": None if expected_revision is None else int(expected_revision)}
        sig = hashlib.sha256(json.dumps(payload, sort_keys=True, separators=(",", ":")).encode("utf-8")).hexdigest()
        if request_id in self.journal:
            ent = self.journal[request_id]
            if ent["payload_signature"] != sig:
                return _refuse("REFUSED_REQUEST_ID_CONFLICT", "request_id reused with different payload")
            rep = copy.deepcopy(ent["result"])
            rep["idempotent_replay"] = True
            return rep
        if expected_revision is not None and expected_revision != self.revision:
            return _refuse("REFUSED_STALE_REVISION", f"expected revision {expected_revision}, state has {self.revision}")
        proto = {
            "topology": self.topology, "steps": 1, "dt_s": duration,
            "R_coil_ohm": self.params["R_coil_ohm"], "R_load_ohm": self.params["R_load_ohm"],
            "L_H": self.params["L_H"], "C_F": self.params["C_F"],
            "q0_C": self.q, "i0_A": self.i,
            "voltage_initial_V": self.voltage_V,
            "voltage_events": copy.deepcopy(evs),
        }
        # validate/simulate; keep refusal atomic
        p, err = _validate_protocol(proto)
        if err:
            return err
        assert p is not None
        res = _simulate_normalized(p, q_start=self.q, i_start=self.i, voltage_start=self.voltage_V)
        if not res.get("ok") and res.get("status") != "OK":
            return res
        Qcoil = float(res["Q_coil_total_J"])
        thermal_before = copy.deepcopy(self.thermal_sink.state_dict()) if self.thermal_sink is not None else None
        thermal_detail = None
        thermal_update_count = 0
        candidate_sink = copy.deepcopy(self.thermal_sink) if self.thermal_sink is not None else None
        if Qcoil > 0.0 and candidate_sink is not None:
            heat = candidate_sink.apply_heat(Qcoil)
            if not heat.get("ok"):
                return _refuse("REFUSED_THERMAL_SINK_FAILURE",
                               f"{heat.get('status')}: {heat.get('reason', 'thermal sink rejected heat')}")
            thermal_update_count = 1
            thermal_detail = heat
        thermal_after = candidate_sink.state_dict() if candidate_sink is not None else None
        thermal_delta = 0.0
        if candidate_sink is not None and thermal_before is not None:
            thermal_delta = float(candidate_sink.internal_energy_J) - float(thermal_before.get("internal_energy_J", candidate_sink.internal_energy_J))
        # commit atomically
        self.thermal_sink = candidate_sink
        self.q = float(res["final_q_C"]); self.i = float(res["final_i_A"])
        self.voltage_V = float(res["final_source_voltage_V"])
        self.time_s += duration
        self.step_count += 1
        self.revision += 1
        cum = self.cumulative_ledger
        for key in ("W_source_total_J", "Q_total_J", "Q_coil_total_J", "Q_load_total_J", "delta_stored_energy_J", "energy_residual_J"):
            cum[key] += float(res[key])
        cum["thermal_update_count"] += thermal_update_count
        out = copy.deepcopy(res)
        out.update({
            "idempotent_replay": False, "request_id": request_id,
            "state_revision_before": self.revision - 1, "state_revision_after": self.revision,
            "thermal_update_count": thermal_update_count,
            "thermal_state_before": thermal_before, "thermal_state_after": thermal_after,
            "thermal_transfer_detail": thermal_detail,
            "thermal_heat_applied_J": Qcoil if thermal_update_count else 0.0,
            "thermal_balance_residual_J": (Qcoil - thermal_delta) if thermal_update_count else 0.0,
            "cumulative_ledger": copy.deepcopy(self.cumulative_ledger),
        })
        self.journal[request_id] = {"payload_signature": sig, "result": copy.deepcopy(out)}
        return out
