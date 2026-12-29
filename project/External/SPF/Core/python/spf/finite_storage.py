"""SPF-EM-FINITE-ENERGY-STORAGE-1 Pack 4 Gate B Python reference.

Finite discharge-only electrical energy reservoir (E_available [J], E_capacity [J])
with explicit constant EMF V_oc, internal resistance R_int, current and terminal
power limits, coupled to supported resistive/RC/RL/RLC circuit from Gate A.
Stateless numeric reference + Python-only stateful transaction/journal/thermal
staging over existing verified thermal sink; no battery chemistry/SoC/recharge.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
from typing import Any

from . import rlc as R

DT_MIN_S = R.DT_MIN_S
DT_MAX_S = R.DT_MAX_S
STEPS_MAX = R.STEPS_MAX
ENERGY_MAX_J = 1.0e12
E_CAP_MIN_J = 1.0e-12
V_MAX = R.V_MAX
R_MAX_OHM = R.R_MAX_OHM
I_MAX = R.I_MAX
P_MAX_W = 1.0e12
L_MIN_H = R.L_MIN_H
L_MAX_H = R.L_MAX_H
C_MIN_F = R.C_MIN_F
C_MAX_F = R.C_MAX_F
RESIDUAL_ABS_TOL_J = 1.0e-8
RESIDUAL_SCALE_REL_TOL = 1.0e-7
ENERGY_TOL_REL = 1.0e-12


def _refuse(code: str, reason: str, admissible: float | None = None) -> dict[str, Any]:
    out: dict[str, Any] = {"status": code, "ok": False, "reason": reason}
    if admissible is not None:
        out["admissible_interval_s"] = admissible
    return out


def _finite(x: Any) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(float(x))


def _validate_protocol(protocol: Any) -> tuple[dict[str, Any] | None, dict[str, Any] | None]:
    if not isinstance(protocol, dict):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "protocol must be object")
    op = protocol.get("operation", "discharge")
    if protocol.get("e2_motor") or protocol.get("motor_coupling") or op in ("motor", "e2", "motor_coupling"):
        return None, _refuse("REFUSED_E2_COUPLING_NOT_IMPLEMENTED",
                             "E2 motor coupling under finite reservoir is NOT_RUN/NOT_IMPLEMENTED in this gate")
    if protocol.get("battery_chemistry") or protocol.get("soc_voltage_curve") or protocol.get("temperature_capacity_dependence") or protocol.get("aging") or op in ("battery_chemistry", "soc_voltage"):
        return None, _refuse("REFUSED_BATTERY_CHEMISTRY_NOT_MODELED",
                             "battery chemistry/SoC-voltage/aging/temperature-capacity not modeled; reduced electrical energy reservoir only")
    if op in ("recharge", "charge", "regenerate", "generator") or protocol.get("allow_charging") or protocol.get("allow_recharge") or protocol.get("source_mode") in ("bidirectional", "rechargeable"):
        return None, _refuse("REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED",
                             "discharge-only finite reservoir; recharge/regeneration/generator charging is not implemented")
    if protocol.get("external_input_J", 0.0) not in (0, 0.0):
        return None, _refuse("REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED",
                             "external input into discharge-only reservoir is not permitted")
    if op != "discharge":
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "operation must be discharge")
    topo = protocol.get("topology")
    if not isinstance(topo, str):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "topology must be resistor/rc/rl/rlc")
    if topo not in ("resistor", "rc", "rl", "rlc"):
        return None, _refuse("REFUSED_UNSUPPORTED_TOPOLOGY", "only resistor/rc/rl/rlc loads are supported")
    steps = protocol.get("steps", 1)
    if not isinstance(steps, int) or isinstance(steps, bool) or steps < 1 or steps > STEPS_MAX:
        return None, _refuse("REFUSED_BUDGET_EXCEEDED", "steps must be integer in [1,10000]")
    dt = protocol.get("dt_s")
    if not _finite(dt):
        return None, _refuse("REFUSED_NONFINITE", "dt_s must be finite")
    dt = float(dt)
    if dt < DT_MIN_S or dt > DT_MAX_S:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "dt_s outside declared range")
    Ecap = protocol.get("E_capacity_J")
    Eav = protocol.get("E_available_J")
    if not _finite(Ecap) or not _finite(Eav):
        return None, _refuse("REFUSED_NONFINITE", "E_capacity_J and E_available_J must be finite")
    Ecap, Eav = float(Ecap), float(Eav)
    if Ecap <= 0.0 or Ecap < E_CAP_MIN_J or Ecap > ENERGY_MAX_J:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "E_capacity_J must be >0 within declared bounds")
    if Eav < 0.0 or Eav > Ecap:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "E_available_J must satisfy 0<=E<=E_capacity_J")
    Voc = protocol.get("V_oc_V")
    if not _finite(Voc):
        return None, _refuse("REFUSED_NONFINITE", "V_oc_V must be finite")
    Voc = float(Voc)
    if Voc <= 0.0 or Voc > V_MAX:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "V_oc_V must be >0 within declared bounds")
    Rint = protocol.get("R_int_ohm", 0.0)
    if not _finite(Rint):
        return None, _refuse("REFUSED_NONFINITE", "R_int_ohm must be finite")
    Rint = float(Rint)
    if Rint < 0.0 or Rint > R_MAX_OHM:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "R_int_ohm must be nonnegative within declared bounds")
    imax = protocol.get("i_max_A")
    Pmax = protocol.get("P_terminal_max_W")
    if not _finite(imax) or not _finite(Pmax):
        return None, _refuse("REFUSED_NONFINITE", "i_max_A and P_terminal_max_W must be finite")
    imax, Pmax = float(imax), float(Pmax)
    if imax <= 0.0 or imax > I_MAX or Pmax <= 0.0 or Pmax > P_MAX_W:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "i_max_A and P_terminal_max_W must be >0 within bounds")
    Rc = protocol.get("R_coil_ohm", 0.0)
    Rl = protocol.get("R_load_ohm", 0.0)
    if not _finite(Rc) or not _finite(Rl):
        return None, _refuse("REFUSED_NONFINITE", "circuit resistances must be finite")
    Rc, Rl = float(Rc), float(Rl)
    if Rc < 0.0 or Rl < 0.0 or Rc > R_MAX_OHM or Rl > R_MAX_OHM:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "circuit resistances must be nonnegative within bounds")
    if topo == "resistor" and Rl <= 0.0:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "resistor topology requires external R_load_ohm > 0")
    Rtot = Rint + Rc + Rl
    if not math.isfinite(Rtot) or Rtot > R_MAX_OHM:
        return None, _refuse("REFUSED_OVERFLOW", "total resistance overflow")
    if topo in ("rc", "rl", "rlc") and Rtot <= 0.0:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "rc/rl/rlc finite-source coupling requires R_int+R_coil+R_load>0")
    L = protocol.get("L_H", 0.0)
    C = protocol.get("C_F", 0.0)
    if topo in ("rl", "rlc"):
        if not _finite(L):
            return None, _refuse("REFUSED_NONFINITE", "L_H must be finite")
        L = float(L)
        if L <= 0.0 or L < L_MIN_H or L > L_MAX_H:
            return None, _refuse("REFUSED_NUMERIC_DOMAIN", "L_H must be >0 within bounds")
    else:
        if not _finite(L):
            return None, _refuse("REFUSED_NONFINITE", "L_H must be finite")
        if float(L) != 0.0:
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "L_H must be absent/0 for this topology")
        L = 0.0
    if topo in ("rc", "rlc"):
        if not _finite(C):
            return None, _refuse("REFUSED_NONFINITE", "C_F must be finite")
        C = float(C)
        if C <= 0.0 or C < C_MIN_F or C > C_MAX_F:
            return None, _refuse("REFUSED_NUMERIC_DOMAIN", "C_F must be >0 within bounds")
    else:
        if not _finite(C):
            return None, _refuse("REFUSED_NONFINITE", "C_F must be finite")
        if float(C) != 0.0:
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "C_F must be absent/0 for this topology")
        C = 0.0
    q0 = protocol.get("q0_C", 0.0) if topo in ("rc", "rlc") else 0.0
    i0 = protocol.get("i0_A", 0.0) if topo in ("rl", "rlc") else 0.0
    if not _finite(q0) or not _finite(i0):
        return None, _refuse("REFUSED_NONFINITE", "initial circuit state must be finite")
    q0, i0 = float(q0), float(i0)
    if abs(q0) > R.Q_MAX or abs(i0) > I_MAX:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "initial circuit state outside bounds")
    if topo == "resistor" and (q0 != 0.0 or i0 != 0.0):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "resistor topology has no q0/i0 storage")
    if topo == "rlc":
        if q0 != 0.0 or i0 != 0.0:
            return None, _refuse("REFUSED_SOURCE_RLC_UNSUPPORTED_SCOPE",
                                 "finite-source RLC supported only zero initial state (q0=0,i0=0)")
        if Rtot * Rtot < 4.0 * L / C * (1.0 - 1.0e-14):
            return None, _refuse("REFUSED_SOURCE_RLC_UNSUPPORTED_SCOPE",
                                 "finite-source RLC supported only non-oscillatory overdamped/critical R_total^2 >= 4L/C")
    policy = protocol.get("depletion_policy", "event_split_resistor_only")
    if policy not in ("event_split_resistor_only", "rollback"):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "depletion_policy must be event_split_resistor_only/rollback")
    rid = protocol.get("reservoir_id", "reservoir")
    if not isinstance(rid, str) or not rid.strip():
        return None, _refuse("REFUSED_INVALID_SOURCE_ID", "reservoir_id must be nonempty string")
    p = {"topology": topo, "steps": steps, "dt_s": dt, "T_end_s": dt * steps,
         "reservoir_id": rid, "E_capacity_J": Ecap, "E_available_J": Eav,
         "V_oc_V": Voc, "R_int_ohm": Rint, "i_max_A": imax, "P_terminal_max_W": Pmax,
         "R_coil_ohm": Rc, "R_load_ohm": Rl, "R_total_ohm": Rtot,
         "L_H": L, "C_F": C, "q0_C": q0, "i0_A": i0, "depletion_policy": policy}
    return p, None


def _u(topo: str, q: float, i: float, L: float, C: float) -> float:
    e = 0.0
    if topo in ("rc", "rlc"):
        e += 0.5 * q * q / C
    if topo in ("rl", "rlc"):
        e += 0.5 * L * i * i
    return e


def _power_range(V: float, Rint: float, imin: float, imax: float) -> tuple[float, float]:
    def f(y: float) -> float:
        return y * (V - Rint * y)
    vals = [f(imin), f(imax)]
    if Rint > 0.0:
        ystar = V / (2.0 * Rint)
        if imin <= ystar <= imax:
            vals.append(f(ystar))
    return min(vals), max(vals)


def _trial_interval(p: dict[str, Any], state: dict[str, float], h: float) -> dict[str, Any]:
    topo = p["topology"]
    V = p["V_oc_V"]; Rint = p["R_int_ohm"]; Rc = p["R_coil_ohm"]; Rl = p["R_load_ohm"]; Rt = p["R_total_ohm"]
    L = p["L_H"]; C = p["C_F"]
    E_start = float(state["E_available_J"]); q = float(state["q_C"]); i = float(state["i_A"])
    if E_start <= 0.0:
        return _refuse("REFUSED_SOURCE_DEPLETED", "reservoir has no available energy", 0.0)
    U0 = _u(topo, q, i, L, C)
    if topo == "resistor":
        ic = V / Rt
        Vterm = V - Rint * ic
        Pterm = Vterm * ic
        Pint = Rint * ic * ic
        Pcoil = Rc * ic * ic
        Pload = Rl * ic * ic
        Psrc = V * ic
        if ic < 0.0:
            return _refuse("REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "negative terminal current/recharge not supported", 0.0)
        if Pterm < 0.0:
            return _refuse("REFUSED_SOURCE_NEGATIVE_TERMINAL_POWER", "negative terminal power not supported", 0.0)
        if ic > p["i_max_A"]:
            return _refuse("REFUSED_SOURCE_OVERCURRENT", "constant load current exceeds i_max_A", 0.0)
        if Pterm > p["P_terminal_max_W"]:
            return _refuse("REFUSED_SOURCE_OVERPOWER", "terminal power exceeds P_terminal_max_W", 0.0)
        t_dep = E_start / Psrc if Psrc > 0.0 else math.inf
        Wfull = Psrc * h
        split = False
        active = h
        if Wfull > E_start:
            if p["depletion_policy"] != "event_split_resistor_only":
                return _refuse("REFUSED_INSUFFICIENT_SOURCE_ENERGY",
                               "reservoir energy insufficient for requested interval; rollback policy", t_dep)
            split = True
            active = min(h, t_dep)
        if split:
            Wsrc = Psrc * active
            Qint = Pint * active; Qcoil = Pcoil * active; Qload = Pload * active
            Wterm = Pterm * active
            dU = 0.0
            E_after = 0.0  # explicit terminal depletion event state
            q1 = 0.0; i1 = 0.0; term_i = 0.0; term_v = 0.0; term_p = 0.0
            dep_time = active
        else:
            Wsrc = Wfull
            Qint = Pint * h; Qcoil = Pcoil * h; Qload = Pload * h
            Wterm = Pterm * h
            dU = 0.0
            E_after = E_start - Wsrc
            q1 = 0.0; i1 = 0.0; term_i = ic; term_v = Vterm; term_p = Pterm
            dep_time = None
        Qtotal = Qint + Qcoil + Qload
        out = {
            "ok": True, "status": "OK", "topology": topo, "requested_duration_s": h,
            "active_duration_s": active, "depleted_event_split": split, "depleted_at_time_s": dep_time,
            "E_before_J": E_start, "E_after_J": E_after, "delta_reservoir_energy_J": E_after - E_start,
            "q_C": q1, "i_A": i1, "terminal_current_A": term_i, "terminal_voltage_V": term_v,
            "terminal_power_W": term_p, "W_source_oc_J": Wsrc, "W_terminal_J": Wterm,
            "Q_internal_J": Qint, "Q_coil_J": Qcoil, "Q_load_J": Qload, "Q_total_J": Qtotal,
            "stored_circuit_before_J": 0.0, "stored_circuit_after_J": 0.0, "delta_circuit_stored_energy_J": dU,
        }
    else:
        proto = {"topology": topo, "steps": 1, "dt_s": h,
                 "R_coil_ohm": Rt, "R_load_ohm": 0.0, "L_H": L, "C_F": C,
                 "q0_C": q, "i0_A": i, "voltage_initial_V": V}
        rr = R.simulate_rlc(proto)
        if not rr.get("ok"):
            return {"status": rr.get("status", "REFUSED_INVALID_PROTOCOL"), "ok": False,
                    "reason": rr.get("reason", "Gate A circuit kernel failed")}
        q1 = float(rr["final_q_C"]); i1 = float(rr["final_i_A"])
        Wsrc = float(rr["W_source_total_J"]); Qtotal = float(rr["Q_total_J"])
        dU = float(rr["delta_stored_energy_J"]); U1 = float(rr["final_stored_energy_J"])
        if topo == "rc":
            i0 = (V - q / C) / Rt
            tau = Rt * C
            x = h / tau
            i_end = i0 * math.exp(-x) if x < 745.0 else 0.0
            if i0 < 0.0 or i_end < 0.0:
                return _refuse("REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "RC current negative/recharge attempt", 0.0)
            imin, imax = min(i0, i_end), max(i0, i_end)
        elif topo == "rl":
            ieq = V / Rt
            tau = L / Rt
            x = h / tau
            i_end = ieq + (i - ieq) * (math.exp(-x) if x < 745.0 else 0.0)
            if i < 0.0 or i_end < 0.0:
                return _refuse("REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "RL current negative/recharge attempt", 0.0)
            imin, imax = min(i, i_end), max(i, i_end)
        else:
            # RLC validated zero initial overdamped/critical; current nonnegative unimodal
            if i1 < -1.0e-12 * max(1.0, abs(V) / max(Rt, 1e-300)):
                return _refuse("REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "RLC current became negative", 0.0)
            alpha = Rt / (2.0 * L)
            w0sq = 1.0 / (L * C)
            disc = alpha * alpha - w0sq
            if disc <= 1.0e-14 * max(alpha * alpha, w0sq, 1.0):
                t_peak = 1.0 / alpha
                y_peak = V / (L * alpha * math.e)
            else:
                mu = math.sqrt(disc)
                l1 = -alpha + mu; l2 = -alpha - mu
                t_peak = math.log(l2 / l1) / (l1 - l2)
                y_peak = V / (L * (l1 - l2)) * (math.exp(l1 * t_peak) - math.exp(l2 * t_peak))
            ymax_interval = max(i1, 0.0, y_peak if h >= t_peak * (1.0 - 1.0e-12) else 0.0)
            if h < t_peak * (1.0 - 1.0e-12):
                ymax_interval = max(i1, 0.0)
            imin, imax = 0.0, ymax_interval
        pmin, pmax = _power_range(V, Rint, imin, imax)
        if pmin < 0.0:
            return _refuse("REFUSED_SOURCE_NEGATIVE_TERMINAL_POWER", "negative terminal power over interval", 0.0)
        if imax > p["i_max_A"]:
            return _refuse("REFUSED_SOURCE_OVERCURRENT", "terminal current exceeds i_max_A", 0.0)
        if pmax > p["P_terminal_max_W"]:
            return _refuse("REFUSED_SOURCE_OVERPOWER", "terminal power exceeds P_terminal_max_W", 0.0)
        if Wsrc < -RESIDUAL_ABS_TOL_J or Wsrc > E_start:
            if Wsrc < -RESIDUAL_ABS_TOL_J:
                return _refuse("REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "negative source work/recharge", 0.0)
            return _refuse("REFUSED_INSUFFICIENT_SOURCE_ENERGY",
                           "reservoir energy insufficient; safe switching/depletion transition not modeled", 0.0)
        Qint = (Rint / Rt) * Qtotal if Rt > 0.0 else 0.0
        Qcoil = (Rc / Rt) * Qtotal if Rt > 0.0 else 0.0
        Qload = (Rl / Rt) * Qtotal if Rt > 0.0 else 0.0
        Wterm = Wsrc - Qint
        E_after = E_start - Wsrc
        term_i = i1
        term_v = V - Rint * term_i
        term_p = term_v * term_i
        out = {
            "ok": True, "status": "OK", "topology": topo, "requested_duration_s": h,
            "active_duration_s": h, "depleted_event_split": False, "depleted_at_time_s": None,
            "E_before_J": E_start, "E_after_J": E_after, "delta_reservoir_energy_J": E_after - E_start,
            "q_C": q1, "i_A": i1, "terminal_current_A": term_i, "terminal_voltage_V": term_v,
            "terminal_power_W": term_p, "W_source_oc_J": Wsrc, "W_terminal_J": Wterm,
            "Q_internal_J": Qint, "Q_coil_J": Qcoil, "Q_load_J": Qload, "Q_total_J": Qtotal,
            "stored_circuit_before_J": U0, "stored_circuit_after_J": U1, "delta_circuit_stored_energy_J": dU,
        }
    # independent ledger residuals
    res_local = out["delta_reservoir_energy_J"] + out["W_terminal_J"] + out["Q_internal_J"]
    res_full = (out["delta_reservoir_energy_J"] + out["delta_circuit_stored_energy_J"]
                + out["Q_internal_J"] + out["Q_coil_J"] + out["Q_load_J"])
    res_src = out["W_source_oc_J"] - (out["W_terminal_J"] + out["Q_internal_J"])
    res_term = out["W_terminal_J"] - (out["delta_circuit_stored_energy_J"] + out["Q_coil_J"] + out["Q_load_J"])
    out["reservoir_balance_residual_J"] = res_local
    out["full_ledger_residual_J"] = res_full
    out["source_work_residual_J"] = res_src
    out["circuit_terminal_residual_J"] = res_term
    scale = max(1.0, abs(out["W_source_oc_J"]), abs(out["E_before_J"]), abs(out["E_after_J"]),
                abs(out["Q_internal_J"]), abs(out["Q_coil_J"]), abs(out["Q_load_J"]), abs(out["delta_circuit_stored_energy_J"]))
    tol = RESIDUAL_ABS_TOL_J + RESIDUAL_SCALE_REL_TOL * scale
    if max(abs(res_local), abs(res_full), abs(res_src), abs(res_term)) > tol:
        return _refuse("REFUSED_ENERGY_LEDGER_RESIDUAL", "energy ledger residual exceeds tolerance", 0.0)
    return out


def _admissible_bound(p: dict[str, Any], state: dict[str, float], h: float) -> float:
    # Conservative lower bound found by bisection on accepted-prefix predicate.
    if p["topology"] == "resistor":
        ic = p["V_oc_V"] / p["R_total_ohm"]
        Psrc = p["V_oc_V"] * ic
        return min(h, state["E_available_J"] / Psrc) if Psrc > 0.0 else h
    lo = 0.0
    probe = max(DT_MIN_S, min(h, DT_MIN_S))
    if probe > h:
        probe = h
    if probe > 0.0 and not _trial_interval(p, state, probe).get("ok"):
        return 0.0
    hi = h
    for _ in range(55):
        mid = 0.5 * (lo + hi)
        if mid < DT_MIN_S:
            lo = max(lo, 0.0)
            hi = mid
            continue
        if _trial_interval(p, state, mid).get("ok"):
            lo = mid
        else:
            hi = mid
    return lo


def _step_interval(p: dict[str, Any], state: dict[str, float], h: float) -> dict[str, Any]:
    trial = _trial_interval(p, state, h)
    if trial.get("ok"):
        return trial
    if p["topology"] == "resistor":
        if trial.get("status") == "REFUSED_INSUFFICIENT_SOURCE_ENERGY":
            trial["admissible_interval_s"] = _admissible_bound(p, state, h)
        elif "admissible_interval_s" not in trial:
            trial["admissible_interval_s"] = 0.0
    else:
        if "admissible_interval_s" not in trial or trial.get("admissible_interval_s") == 0.0:
            trial["admissible_interval_s"] = _admissible_bound(p, state, h)
    return trial


def simulate_finite_storage(protocol: Any) -> dict[str, Any]:
    p, err = _validate_protocol(protocol)
    if err:
        return err
    assert p is not None
    state = {"E_available_J": p["E_available_J"], "q_C": p["q0_C"], "i_A": p["i0_A"]}
    E0 = state["E_available_J"]
    q0 = state["q_C"]; i0 = state["i_A"]
    U0 = _u(p["topology"], q0, i0, p["L_H"], p["C_F"])
    totals = {"W_source_oc_J": 0.0, "W_terminal_J": 0.0, "Q_internal_J": 0.0,
              "Q_coil_J": 0.0, "Q_load_J": 0.0, "Q_total_J": 0.0, "delta_circuit_stored_energy_J": 0.0}
    step_records: list[dict[str, Any]] = []
    max_res = 0.0
    depleted_split_any = False
    depleted_at: float | None = None
    active_total = 0.0
    time_accum = 0.0
    for k in range(p["steps"]):
        r = _step_interval(p, state, p["dt_s"])
        if not r.get("ok"):
            r = copy.deepcopy(r)
            r["failed_step"] = k
            return r
        for key in totals:
            totals[key] += float(r[key])
        rec = {
            "step": k, "t_start_s": time_accum, "t_end_s": time_accum + p["dt_s"],
            "requested_duration_s": r["requested_duration_s"], "active_duration_s": r["active_duration_s"],
            "depleted_event_split": r["depleted_event_split"],
            "E_before_J": r["E_before_J"], "E_after_J": r["E_after_J"],
            "delta_reservoir_energy_J": r["delta_reservoir_energy_J"],
            "W_source_oc_J": r["W_source_oc_J"], "W_terminal_J": r["W_terminal_J"],
            "Q_internal_J": r["Q_internal_J"], "Q_coil_J": r["Q_coil_J"], "Q_load_J": r["Q_load_J"],
            "delta_circuit_stored_energy_J": r["delta_circuit_stored_energy_J"],
            "reservoir_balance_residual_J": r["reservoir_balance_residual_J"],
            "full_ledger_residual_J": r["full_ledger_residual_J"],
            "terminal_current_A": r["terminal_current_A"], "terminal_voltage_V": r["terminal_voltage_V"],
            "terminal_power_W": r["terminal_power_W"], "q_C": r["q_C"], "i_A": r["i_A"],
        }
        step_records.append(rec)
        max_res = max(max_res, abs(r["reservoir_balance_residual_J"]), abs(r["full_ledger_residual_J"]),
                      abs(r["source_work_residual_J"]), abs(r["circuit_terminal_residual_J"]))
        if r["depleted_event_split"]:
            depleted_split_any = True
            if depleted_at is None:
                depleted_at = time_accum + float(r["depleted_at_time_s"] or 0.0)
        active_total += float(r["active_duration_s"])
        state["E_available_J"] = float(r["E_after_J"])
        state["q_C"] = float(r["q_C"])
        state["i_A"] = float(r["i_A"])
        time_accum += p["dt_s"]
    E_final = state["E_available_J"]
    U_final = _u(p["topology"], state["q_C"], state["i_A"], p["L_H"], p["C_F"])
    dE_res = E_final - E0
    dU = U_final - U0
    res_local = dE_res + totals["W_terminal_J"] + totals["Q_internal_J"]
    res_full = dE_res + dU + totals["Q_internal_J"] + totals["Q_coil_J"] + totals["Q_load_J"]
    res_src = totals["W_source_oc_J"] - (totals["W_terminal_J"] + totals["Q_internal_J"])
    res_term = totals["W_terminal_J"] - (dU + totals["Q_coil_J"] + totals["Q_load_J"])
    scale = max(1.0, abs(E0), abs(E_final), abs(totals["W_source_oc_J"]), abs(totals["Q_internal_J"]),
                abs(totals["Q_coil_J"]), abs(totals["Q_load_J"]), abs(dU))
    tol = RESIDUAL_ABS_TOL_J + RESIDUAL_SCALE_REL_TOL * scale
    if max(abs(res_local), abs(res_full), abs(res_src), abs(res_term)) > tol:
        return _refuse("REFUSED_ENERGY_LEDGER_RESIDUAL", "aggregate energy ledger residual exceeds tolerance", 0.0)
    final_ic = step_records[-1]["terminal_current_A"] if step_records else 0.0
    final_v = step_records[-1]["terminal_voltage_V"] if step_records else 0.0
    final_pw = step_records[-1]["terminal_power_W"] if step_records else 0.0
    return {
        "status": "OK", "ok": True, "topology": p["topology"], "steps": p["steps"],
        "dt_s": p["dt_s"], "total_duration_s": p["T_end_s"],
        "reservoir_id": p["reservoir_id"], "depletion_policy": p["depletion_policy"],
        "E_capacity_J": p["E_capacity_J"], "initial_reservoir_energy_J": E0,
        "final_reservoir_energy_J": E_final, "delta_reservoir_energy_J": dE_res,
        "V_oc_V": p["V_oc_V"], "R_int_ohm": p["R_int_ohm"], "R_coil_ohm": p["R_coil_ohm"],
        "R_load_ohm": p["R_load_ohm"], "R_total_ohm": p["R_total_ohm"],
        "L_H": p["L_H"], "C_F": p["C_F"],
        "final_q_C": state["q_C"], "final_i_A": state["i_A"],
        "final_circuit_stored_energy_J": U_final,
        "initial_circuit_stored_energy_J": U0,
        "delta_circuit_stored_energy_J": dU,
        "final_terminal_current_A": final_ic, "final_terminal_voltage_V": final_v,
        "final_terminal_power_W": final_pw,
        "W_source_oc_total_J": totals["W_source_oc_J"],
        "W_terminal_total_J": totals["W_terminal_J"],
        "Q_internal_total_J": totals["Q_internal_J"],
        "Q_coil_total_J": totals["Q_coil_J"],
        "Q_load_total_J": totals["Q_load_J"],
        "Q_circuit_resistive_total_J": totals["Q_coil_J"] + totals["Q_load_J"],
        "reservoir_balance_residual_J": res_local,
        "full_ledger_residual_J": res_full,
        "source_work_residual_J": res_src,
        "circuit_terminal_residual_J": res_term,
        "max_step_ledger_residual_J": max_res,
        "compensation_J": 0.0,
        "depleted_event_split": depleted_split_any,
        "depleted_at_time_s": depleted_at,
        "active_duration_total_s": active_total,
        "requested_duration_total_s": p["T_end_s"],
        "steps_detail": step_records,
    }


class FiniteEnergySession:
    """Python-only stateful finite reservoir transaction with replay/journal/thermal sink."""

    def __init__(self, base_protocol: dict[str, Any], thermal_sink: Any = None) -> None:
        if not isinstance(base_protocol, dict):
            raise ValueError("base_protocol must be dict")
        probe = copy.deepcopy(base_protocol)
        probe.update({"steps": 1, "dt_s": 1.0e-6})
        p, err = _validate_protocol(probe)
        if err:
            raise ValueError(f"{err['status']}: {err.get('reason')}")
        assert p is not None
        self.params = p
        self.reservoir_id = p["reservoir_id"]
        self.E_capacity = p["E_capacity_J"]
        self.E_available = p["E_available_J"]
        self.q = p["q0_C"]
        self.i = p["i0_A"]
        self.time_s = 0.0
        self.revision = 1
        self.step_count = 0
        self.journal: dict[str, dict[str, Any]] = {}
        self.thermal_sink = copy.deepcopy(thermal_sink) if thermal_sink is not None else None
        self.cumulative_ledger = {
            "delta_reservoir_energy_J": 0.0, "W_source_oc_total_J": 0.0, "W_terminal_total_J": 0.0,
            "Q_internal_total_J": 0.0, "Q_coil_total_J": 0.0, "Q_load_total_J": 0.0,
            "delta_circuit_stored_energy_J": 0.0, "full_ledger_residual_J": 0.0,
            "thermal_update_count": 0, "compensation_J": 0.0,
        }

    def state_dict(self) -> dict[str, Any]:
        return {
            "reservoir_id": self.reservoir_id, "revision": self.revision, "time_s": self.time_s,
            "step_count": self.step_count, "E_available_J": self.E_available,
            "E_capacity_J": self.E_capacity, "q_C": self.q, "i_A": self.i,
            "depleted": self.E_available <= 0.0,
            "cumulative_ledger": copy.deepcopy(self.cumulative_ledger),
            "journal_ids": sorted(self.journal.keys()),
            "thermal_sink": copy.deepcopy(self.thermal_sink.state_dict()) if self.thermal_sink is not None else None,
        }

    def run(self, request_id: str, duration_s: float, *, expected_revision: int | None = None) -> dict[str, Any]:
        if not isinstance(request_id, str) or not request_id.strip():
            return _refuse("REFUSED_INVALID_SOURCE_ID", "request_id must be nonempty string")
        if not _finite(duration_s):
            return _refuse("REFUSED_NONFINITE", "duration_s must be finite")
        duration = float(duration_s)
        payload = {"duration_s": duration,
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
        if duration < DT_MIN_S or duration > DT_MAX_S:
            return _refuse("REFUSED_NUMERIC_DOMAIN", "duration_s outside declared range")
        state = {"E_available_J": self.E_available, "q_C": self.q, "i_A": self.i}
        r = _step_interval(self.params, state, duration)
        if not r.get("ok"):
            out = copy.deepcopy(r)
            out.update({"state_revision_before": self.revision, "state_revision_after": self.revision,
                        "state_unchanged": True})
            return out
        Qint = float(r["Q_internal_J"])
        thermal_before = copy.deepcopy(self.thermal_sink.state_dict()) if self.thermal_sink is not None else None
        candidate_sink = copy.deepcopy(self.thermal_sink) if self.thermal_sink is not None else None
        thermal_detail = None
        thermal_update_count = 0
        if Qint > 0.0 and candidate_sink is not None:
            heat = candidate_sink.apply_heat(Qint)
            if not heat.get("ok"):
                return {"status": "REFUSED_THERMAL_SINK_FAILURE", "ok": False,
                        "reason": f"{heat.get('status')}: {heat.get('reason', 'thermal sink rejected heat')}",
                        "state_revision_before": self.revision, "state_revision_after": self.revision,
                        "state_unchanged": True}
            thermal_update_count = 1
            thermal_detail = heat
        thermal_after = candidate_sink.state_dict() if candidate_sink is not None else None
        thermal_delta = 0.0
        if candidate_sink is not None and thermal_before is not None:
            thermal_delta = float(candidate_sink.internal_energy_J) - float(thermal_before.get("internal_energy_J", candidate_sink.internal_energy_J))
        # atomic commit
        self.thermal_sink = candidate_sink
        self.E_available = float(r["E_after_J"])
        self.q = float(r["q_C"])
        self.i = float(r["i_A"])
        self.time_s += duration
        self.step_count += 1
        self.revision += 1
        cum = self.cumulative_ledger
        cum["delta_reservoir_energy_J"] += float(r["delta_reservoir_energy_J"])
        cum["W_source_oc_total_J"] += float(r["W_source_oc_J"])
        cum["W_terminal_total_J"] += float(r["W_terminal_J"])
        cum["Q_internal_total_J"] += float(r["Q_internal_J"])
        cum["Q_coil_total_J"] += float(r["Q_coil_J"])
        cum["Q_load_total_J"] += float(r["Q_load_J"])
        cum["delta_circuit_stored_energy_J"] += float(r["delta_circuit_stored_energy_J"])
        cum["full_ledger_residual_J"] += float(r["full_ledger_residual_J"])
        cum["thermal_update_count"] += thermal_update_count
        out = copy.deepcopy(r)
        out.update({
            "idempotent_replay": False, "request_id": request_id,
            "state_revision_before": self.revision - 1, "state_revision_after": self.revision,
            "state_unchanged": False,
            "thermal_update_count": thermal_update_count,
            "thermal_state_before": thermal_before, "thermal_state_after": thermal_after,
            "thermal_transfer_detail": thermal_detail,
            "thermal_heat_applied_J": Qint if thermal_update_count else 0.0,
            "thermal_balance_residual_J": (Qint - thermal_delta) if thermal_update_count else 0.0,
            "cumulative_ledger": copy.deepcopy(self.cumulative_ledger),
        })
        self.journal[request_id] = {"payload_signature": sig, "result": copy.deepcopy(out)}
        return out
