"""SPF-EM-ELECTROMECHANICAL-COUPLING-1 standalone Python reference.

Bounded one-electrical-loop / one-mechanical-coordinate reversible coupling:
rotation sinusoidal flux/reluctance or translation linear flux/inductance,
free dynamic rotor/slider or prescribed constant-speed trajectory, RK4 with
augmented energy/impulse quadrature, explicit external field reservoir/reaction,
bounds/refusals, staged thermal sink and request journal.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
from typing import Any

MAX_STEPS_DEFAULT = 10000
DT_MIN_S = 1.0e-9
DT_MAX_S = 0.05
ELECTRICAL_CFL_MAX = 0.2
COORDINATE_STEP_MAX = 0.05
V_MAX_DEFAULT = 1000.0
MIN_INDUCTANCE_H = 1.0e-12
MAX_ABS_INDUCTANCE_H = 1.0e6
MAX_ABS_RESISTANCE_OHM = 1.0e12
MAX_ABS_VOLTAGE_V = 1.0e9
MAX_ABS_FLUX_WB = 1.0e9
MAX_ABS_CURRENT_A = 1.0e9
MAX_ABS_ENERGY_J = 1.0e12
ENERGY_RESIDUAL_ABS_TOL_J = 1.0e-5
ENERGY_RESIDUAL_SCALE_REL_TOL = 1.0e-6
SPEC_PATH_REL = "Data/Reference/spf_em_electromechanical_coupling_spec.json"


def _refuse(code: str, reason: str) -> dict[str, Any]:
    return {"status": code, "ok": False, "reason": reason}


def _finite(x: Any) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(float(x))


def _L(coord_kind: str, p: dict[str, Any], q: float) -> float:
    if coord_kind == "rotation":
        return p["L0"] + p["L1"] * math.cos(q)
    return p["L0"] + p["Lq"] * q


def _dL_dq(coord_kind: str, p: dict[str, Any], q: float) -> float:
    if coord_kind == "rotation":
        return -p["L1"] * math.sin(q)
    return p["Lq"]


def _lambda_ext(coord_kind: str, p: dict[str, Any], q: float) -> float:
    if coord_kind == "rotation":
        return p["lambda_pm"] * math.cos(q)
    return p["k_flux"] * q


def _dlambda_dq(coord_kind: str, p: dict[str, Any], q: float) -> float:
    if coord_kind == "rotation":
        return -p["lambda_pm"] * math.sin(q)
    return p["k_flux"]


def _L_min(coord_kind: str, p: dict[str, Any]) -> float:
    if coord_kind == "rotation":
        return p["L0"] - abs(p["L1"])
    return min(_L(coord_kind, p, p["q_min"]), _L(coord_kind, p, p["q_max"]))


def _validate_protocol(protocol: Any) -> tuple[dict[str, Any] | None, dict[str, Any] | None]:
    if not isinstance(protocol, dict):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "protocol must be object")
    coord = protocol.get("coord_kind", "rotation")
    if coord not in ("rotation", "translation"):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "coord_kind must be rotation/translation")
    mode = protocol.get("mechanics_mode", "free")
    if mode not in ("free", "prescribed"):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "mechanics_mode must be free/prescribed")
    steps = protocol.get("steps", 1)
    if not isinstance(steps, int) or isinstance(steps, bool) or steps < 1 or steps > MAX_STEPS_DEFAULT:
        return None, _refuse("REFUSED_BUDGET_EXCEEDED", "steps must be integer in [1, max_steps]")
    dt = protocol.get("dt_s")
    if not _finite(dt):
        return None, _refuse("REFUSED_NONFINITE", "dt_s must be finite")
    if dt < DT_MIN_S:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "dt_s below minimum")
    if dt > DT_MAX_S:
        return None, _refuse("REFUSED_DT_STABILITY_LIMIT", "dt_s exceeds declared explicit-step stability limit")
    t0 = protocol.get("t0_s", 0.0)
    if not _finite(t0):
        return None, _refuse("REFUSED_NONFINITE", "t0_s must be finite")

    def getf(key: str, default: Any = None):
        v = protocol.get(key, default)
        return v

    names_required = ["q0", "mass_or_inertia", "L0_H", "R_coil_ohm", "R_load_ohm"]
    for k in names_required:
        if k not in protocol:
            return None, _refuse("REFUSED_INVALID_PROTOCOL", f"missing {k}")
    M = protocol.get("mass_or_inertia")
    if not _finite(M):
        return None, _refuse("REFUSED_NONFINITE", "mass_or_inertia must be finite")
    if M <= 0.0:
        return None, _refuse("REFUSED_INVALID_INERTIA_OR_MASS", "mass_or_inertia must be > 0")
    q0 = protocol.get("q0")
    if not _finite(q0):
        return None, _refuse("REFUSED_NONFINITE", "q0 must be finite")
    q_min = protocol.get("q_min", -1000.0)
    q_max = protocol.get("q_max", 1000.0)
    if not _finite(q_min) or not _finite(q_max) or q_min >= q_max:
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "q_min/q_max finite with q_min < q_max required")
    if q0 < q_min or q0 > q_max:
        return None, _refuse("REFUSED_OUT_OF_Q_BOUNDS", "initial q0 outside bounds")
    v_max = protocol.get("v_max", V_MAX_DEFAULT)
    if not _finite(v_max) or v_max <= 0.0:
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "v_max must be finite > 0")
    v_pres = protocol.get("v_prescribed", 0.0)
    if not _finite(v_pres):
        return None, _refuse("REFUSED_NONFINITE", "v_prescribed must be finite")
    v0 = protocol.get("v0", 0.0)
    if not _finite(v0):
        return None, _refuse("REFUSED_NONFINITE", "v0 must be finite")
    v_eff0 = v_pres if mode == "prescribed" else v0
    if abs(v_eff0) > v_max or (mode == "prescribed" and abs(v_pres) > v_max):
        return None, _refuse("REFUSED_SPEED_LIMIT", "initial/prescribed speed exceeds v_max")
    if dt * abs(v_eff0) > COORDINATE_STEP_MAX:
        return None, _refuse("REFUSED_DT_STABILITY_LIMIT", "initial coordinate step dt*|v| exceeds bounds")
    L0 = protocol.get("L0_H")
    if not _finite(L0):
        return None, _refuse("REFUSED_NONFINITE", "L0_H must be finite")
    L1 = protocol.get("L1_H", 0.0) if coord == "rotation" else 0.0
    Lq = protocol.get("Lq_H_per_unit", 0.0) if coord == "translation" else 0.0
    if not _finite(L1) or not _finite(Lq):
        return None, _refuse("REFUSED_NONFINITE", "inductance modulation parameters must be finite")
    if abs(L0) > MAX_ABS_INDUCTANCE_H or abs(L1) > MAX_ABS_INDUCTANCE_H or abs(Lq) > MAX_ABS_INDUCTANCE_H:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "inductance parameters exceed declared bound")
    p_tmp = {"L0": float(L0), "L1": float(L1), "Lq": float(Lq), "q_min": float(q_min), "q_max": float(q_max)}
    lmin = _L_min(coord, p_tmp)
    if coord == "rotation":
        if L0 - abs(L1) < MIN_INDUCTANCE_H:
            return None, _refuse("REFUSED_INVALID_INDUCTANCE", "rotation L(q) is not strictly positive on full angle range")
    else:
        lqmin, lqmax = _L(coord, p_tmp, q_min), _L(coord, p_tmp, q_max)
        if min(lqmin, lqmax) < MIN_INDUCTANCE_H or max(lqmin, lqmax) > MAX_ABS_INDUCTANCE_H:
            return None, _refuse("REFUSED_INVALID_INDUCTANCE", "translation L(q) outside positive/declared range on q bounds")
        lmin = min(lqmin, lqmax)
    lam_pm = protocol.get("lambda_pm_Wb", 0.0) if coord == "rotation" else 0.0
    k_flux = protocol.get("k_flux_Wb_per_unit", 0.0) if coord == "translation" else 0.0
    if not _finite(lam_pm) or not _finite(k_flux):
        return None, _refuse("REFUSED_NONFINITE", "flux coupling parameters must be finite")
    if abs(lam_pm) > MAX_ABS_FLUX_WB or abs(k_flux) > MAX_ABS_FLUX_WB:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "flux coupling parameter exceeds declared bound")
    Rc = protocol.get("R_coil_ohm")
    Rl = protocol.get("R_load_ohm")
    if not _finite(Rc) or not _finite(Rl):
        return None, _refuse("REFUSED_NONFINITE", "resistances must be finite")
    if Rc < 0.0 or Rl < 0.0:
        return None, _refuse("REFUSED_NEGATIVE_RESISTANCE", "R_coil_ohm and R_load_ohm must be >= 0")
    if Rc > MAX_ABS_RESISTANCE_OHM or Rl > MAX_ABS_RESISTANCE_OHM:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "resistance exceeds declared bound")
    Rtot = Rc + Rl
    if dt * Rtot / lmin > ELECTRICAL_CFL_MAX:
        return None, _refuse("REFUSED_DT_STABILITY_LIMIT", "dt*R_total/L_min exceeds declared explicit stability criterion")
    v_app = protocol.get("v_applied_V", 0.0)
    if not _finite(v_app):
        return None, _refuse("REFUSED_NONFINITE", "v_applied_V must be finite")
    if abs(v_app) > MAX_ABS_VOLTAGE_V:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "v_applied_V exceeds declared bound")
    F_const = protocol.get("external_force_const", 0.0)
    damp = protocol.get("damping_coeff", 0.0)
    if not _finite(F_const) or not _finite(damp):
        return None, _refuse("REFUSED_NONFINITE", "external force/damping must be finite")
    if damp < 0.0:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "damping_coeff must be >= 0")
    i0 = protocol.get("i0", 0.0)
    if not _finite(i0):
        return None, _refuse("REFUSED_NONFINITE", "i0 must be finite")
    if abs(i0) > MAX_ABS_CURRENT_A:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "initial current exceeds declared bound")
    p = {
        "coord_kind": coord, "mechanics_mode": mode, "steps": steps, "dt_s": float(dt), "t0_s": float(t0),
        "q0": float(q0), "v0": float(v0), "v_prescribed": float(v_pres), "v_eff0": float(v_eff0),
        "mass": float(M), "L0": float(L0), "L1": float(L1), "Lq": float(Lq),
        "lambda_pm": float(lam_pm), "k_flux": float(k_flux), "R_coil": float(Rc), "R_load": float(Rl),
        "v_applied": float(v_app), "F_const": float(F_const), "damp": float(damp),
        "q_min": float(q_min), "q_max": float(q_max), "v_max": float(v_max), "i0": float(i0),
        "L_min": float(lmin),
    }
    L_init = _L(coord, p, p["q0"])
    Wmag_init = 0.5 * L_init * p["i0"] * p["i0"]
    K_init = 0.5 * p["mass"] * p["v_eff0"] * p["v_eff0"]
    if not (math.isfinite(Wmag_init) and math.isfinite(K_init)) or Wmag_init > MAX_ABS_ENERGY_J or K_init > MAX_ABS_ENERGY_J:
        return None, _refuse("REFUSED_OVERFLOW", "initial magnetic/kinetic energy overflow/out of bound")
    return p, None


def _derivative(state: list[float], p: dict[str, Any], coord: str, mode: str) -> tuple[list[float] | None, str | None]:
    i, v, q, _Qc, _Ql, _Ws, _Wm, _Wem, _Iem, _Iext = state
    if q < p["q_min"] or q > p["q_max"]:
        return None, "REFUSED_OUT_OF_Q_BOUNDS"
    L = _L(coord, p, q)
    dL = _dL_dq(coord, p, q)
    lp = _dlambda_dq(coord, p, q)
    if L < MIN_INDUCTANCE_H or not math.isfinite(L):
        return None, "REFUSED_INVALID_INDUCTANCE"
    Rtot = p["R_coil"] + p["R_load"]
    F_em = 0.5 * i * i * dL + i * lp
    F_ext = p["F_const"] - p["damp"] * v
    idot = (p["v_applied"] - Rtot * i - (dL * i + lp) * v) / L
    if mode == "free":
        vdot = (F_em + F_ext) / p["mass"]
        qdot = v
        wmech_ext_dot = F_ext * v
        imp_ext_dot = F_ext
    else:
        vdot = 0.0
        qdot = p["v_prescribed"]
        wmech_ext_dot = 0.0
        imp_ext_dot = 0.0
    out = [
        idot, vdot, qdot,
        p["R_coil"] * i * i, p["R_load"] * i * i,
        p["v_applied"] * i, wmech_ext_dot,
        F_em * v, F_em, imp_ext_dot,
    ]
    if not all(math.isfinite(x) for x in out):
        return None, "REFUSED_OVERFLOW"
    return out, None


def simulate_electromechanical(protocol: dict[str, Any]) -> dict[str, Any]:
    p, err = _validate_protocol(protocol)
    if err:
        return err
    assert p is not None
    coord, mode, dt, steps = p["coord_kind"], p["mechanics_mode"], p["dt_s"], p["steps"]
    state = [p["i0"], p["v_eff0"], p["q0"], 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]
    tau = p["t0_s"]
    Wmag_prev = 0.5 * _L(coord, p, p["q0"]) * p["i0"] * p["i0"]
    K_prev = 0.5 * p["mass"] * p["v_eff0"] * p["v_eff0"]
    max_step_residual = 0.0
    step_records: list[dict[str, Any]] = []
    for k in range(steps):
        # RK4 stages with augmented quadrature/impulse states.
        k1, e1 = _derivative(state, p, coord, mode)
        if e1 or k1 is None:
            return _refuse(e1 or "REFUSED_OVERFLOW", "derivative failed at k1")
        s2 = [state[j] + 0.5 * dt * k1[j] for j in range(10)]
        k2, e2 = _derivative(s2, p, coord, mode)
        if e2 or k2 is None:
            return _refuse(e2 or "REFUSED_OVERFLOW", "derivative failed at k2")
        s3 = [state[j] + 0.5 * dt * k2[j] for j in range(10)]
        k3, e3 = _derivative(s3, p, coord, mode)
        if e3 or k3 is None:
            return _refuse(e3 or "REFUSED_OVERFLOW", "derivative failed at k3")
        s4 = [state[j] + dt * k3[j] for j in range(10)]
        k4, e4 = _derivative(s4, p, coord, mode)
        if e4 or k4 is None:
            return _refuse(e4 or "REFUSED_OVERFLOW", "derivative failed at k4")
        new = [state[j] + (dt / 6.0) * (k1[j] + 2.0 * k2[j] + 2.0 * k3[j] + k4[j]) for j in range(10)]
        if not all(math.isfinite(x) for x in new):
            return _refuse("REFUSED_OVERFLOW", "RK4 state overflowed")
        i_old, v_old, q_old = state[0], state[1], state[2]
        i_new, v_new, q_new = new[0], new[1], new[2]
        if mode == "prescribed":
            v_new = p["v_prescribed"]
            new[1] = v_new
        if q_new < p["q_min"] or q_new > p["q_max"]:
            return _refuse("REFUSED_OUT_OF_Q_BOUNDS", "mechanical coordinate left declared bounds")
        if abs(v_new) > p["v_max"]:
            return _refuse("REFUSED_SPEED_LIMIT", "speed exceeded v_max")
        if abs(i_new) > MAX_ABS_CURRENT_A:
            return _refuse("REFUSED_OVERFLOW", "current exceeded declared bound")
        if dt * max(abs(v_old), abs(v_new)) > COORDINATE_STEP_MAX:
            return _refuse("REFUSED_DT_STABILITY_LIMIT", "coordinate step dt*|v| exceeds declared bound")
        L_old, L_new = _L(coord, p, q_old), _L(coord, p, q_new)
        if L_new < MIN_INDUCTANCE_H:
            return _refuse("REFUSED_INVALID_INDUCTANCE", "inductance became nonpositive")
        Wmag_new = 0.5 * L_new * i_new * i_new
        K_new = 0.5 * p["mass"] * v_new * v_new
        if any(not math.isfinite(x) for x in (Wmag_new, K_new)) or abs(Wmag_new) > MAX_ABS_ENERGY_J or abs(K_new) > MAX_ABS_ENERGY_J:
            return _refuse("REFUSED_OVERFLOW", "magnetic/kinetic energy overflow")
        dWmag = Wmag_new - Wmag_prev
        dK = K_new - K_prev
        Qc_step = new[3] - state[3]
        Ql_step = new[4] - state[4]
        Wsrc_step = new[5] - state[5]
        Wmech_ext_step = new[6] - state[6]
        Wem_step = new[7] - state[7]
        imp_em_step = new[8] - state[8]
        imp_ext_step = new[9] - state[9]
        if mode == "free":
            ext_mech_input_step = Wmech_ext_step
        else:
            # actuator input = Delta K - W_em_mech; Delta K is zero for constant prescribed speed but kept general
            ext_mech_input_step = dK - Wem_step
        residual = Wsrc_step + ext_mech_input_step - (dWmag + dK + Qc_step + Ql_step)
        scale = max(1.0, abs(Wsrc_step), abs(ext_mech_input_step), abs(dWmag), abs(dK), abs(Qc_step), abs(Ql_step))
        tol = ENERGY_RESIDUAL_ABS_TOL_J + ENERGY_RESIDUAL_SCALE_REL_TOL * scale
        if any(not math.isfinite(x) for x in (Qc_step, Ql_step, Wsrc_step, Wmech_ext_step, Wem_step, residual, dWmag, dK)):
            return _refuse("REFUSED_OVERFLOW", "energy ledger overflowed")
        if abs(residual) > tol:
            return _refuse("REFUSED_LEDGER_RESIDUAL", "energy ledger residual exceeded tolerance")
        max_step_residual = max(max_step_residual, abs(residual))
        for idx in (3, 4, 5, 6, 7):
            if abs(new[idx]) > MAX_ABS_ENERGY_J:
                return _refuse("REFUSED_OVERFLOW", "cumulative energy/work overflow")
        lam_new = L_new * i_new + _lambda_ext(coord, p, q_new)
        step_records.append({
            "step": k, "t_start_s": tau, "t_end_s": tau + dt,
            "i_before_A": i_old, "i_after_A": i_new,
            "v_before": v_old, "v_after": v_new,
            "q_before": q_old, "q_after": q_new,
            "Wmag_before_J": Wmag_prev, "Wmag_after_J": Wmag_new,
            "K_before_J": K_prev, "K_after_J": K_new,
            "delta_Wmag_J": dWmag, "delta_K_J": dK,
            "Q_coil_J": Qc_step, "Q_load_J": Ql_step,
            "W_source_J": Wsrc_step,
            "external_mechanical_work_input_J": ext_mech_input_step,
            "W_mech_ext_free_J": Wmech_ext_step,
            "W_em_mech_J": Wem_step,
            "impulse_em_Nms_or_Ns": imp_em_step,
            "impulse_ext_Nms_or_Ns": imp_ext_step,
            "energy_residual_J": residual,
            "flux_linkage_after_Wb": lam_new,
        })
        state = new
        Wmag_prev = Wmag_new
        K_prev = K_new
        tau += dt
    i_f, v_f, q_f = state[0], state[1], state[2]
    Wmag_f = 0.5 * _L(coord, p, q_f) * i_f * i_f
    K_f = 0.5 * p["mass"] * v_f * v_f
    delta_Wmag = Wmag_f - (0.5 * _L(coord, p, p["q0"]) * p["i0"] * p["i0"])
    delta_K = K_f - (0.5 * p["mass"] * p["v_eff0"] * p["v_eff0"])
    Qc_tot = state[3]
    Ql_tot = state[4]
    Wsrc_tot = state[5]
    Wmech_ext_tot = state[6]
    Wem_tot = state[7]
    imp_em_tot = state[8]
    imp_ext_tot = state[9]
    ext_mech_input_tot = Wmech_ext_tot if mode == "free" else (delta_K - Wem_tot)
    cum_residual = Wsrc_tot + ext_mech_input_tot - (delta_Wmag + delta_K + Qc_tot + Ql_tot)
    scale_tot = max(1.0, abs(Wsrc_tot), abs(ext_mech_input_tot), abs(delta_Wmag), abs(delta_K), abs(Qc_tot), abs(Ql_tot))
    if abs(cum_residual) > ENERGY_RESIDUAL_ABS_TOL_J + ENERGY_RESIDUAL_SCALE_REL_TOL * scale_tot:
        return _refuse("REFUSED_LEDGER_RESIDUAL", "cumulative energy ledger residual exceeded tolerance")
    # Angular/generalized momentum ledger; anchored field holder reaction explicit external.
    p_init_mom = p["mass"] * p["v_eff0"]
    p_final_mom = p["mass"] * v_f
    momentum_change = p_final_mom - p_init_mom
    if mode == "free":
        actuator_constraint_impulse = 0.0
        momentum_balance_residual = momentum_change - (imp_em_tot + imp_ext_tot)
        external_holder_reaction_impulse = -imp_em_tot
    else:
        # Prescribed constant-speed trajectory: external constraint/actuator supplies -imp_em impulse.
        actuator_constraint_impulse = -imp_em_tot
        momentum_balance_residual = momentum_change - (imp_em_tot + actuator_constraint_impulse)
        external_holder_reaction_impulse = -imp_em_tot
    return {
        "status": "OK", "ok": True,
        "steps_completed": steps, "t_final_s": tau,
        "final_current_A": i_f, "final_velocity": v_f, "final_q": q_f,
        "final_flux_linkage_Wb": _L(coord, p, q_f) * i_f + _lambda_ext(coord, p, q_f),
        "final_Wmag_J": Wmag_f, "final_kinetic_energy_J": K_f,
        "delta_Wmag_J": delta_Wmag, "delta_K_J": delta_K,
        "Q_coil_total_J": Qc_tot, "Q_load_total_J": Ql_tot, "Q_total_loss_J": Qc_tot + Ql_tot,
        "W_source_total_J": Wsrc_tot,
        "W_em_mech_total_J": Wem_tot,
        "W_mech_ext_free_total_J": Wmech_ext_tot,
        "external_mechanical_work_input_J": ext_mech_input_tot,
        "external_mechanical_work_output_J": -ext_mech_input_tot,
        "mechanical_work_out_to_load_J": -Wmech_ext_tot if mode == "free" and Wmech_ext_tot < 0.0 else 0.0,
        "energy_residual_J": cum_residual,
        "max_step_energy_residual_J": max_step_residual,
        "compensation_J": 0.0,
        "impulse_em_total": imp_em_tot, "impulse_ext_total": imp_ext_tot,
        "generalized_momentum_initial": p_init_mom,
        "generalized_momentum_final": p_final_mom,
        "generalized_momentum_change": momentum_change,
        "momentum_balance_residual": momentum_balance_residual,
        "external_anchored_holder_reaction_impulse": external_holder_reaction_impulse,
        "external_actuator_constraint_impulse": actuator_constraint_impulse,
        "field_reservoir": "PRESCRIBED_STATIC_EXTERNAL_FIELD_ANCHORED_HOLDER_EXTERNAL_REACTION",
        "closed_isolated_system": False,
        "closed_isolated_angular_momentum_claimed": False,
        "lossless_electrical_R0": (p["R_coil"] == 0.0 and p["R_load"] == 0.0),
        "ledger_definition": "W_source + external_mechanical_work_input - (delta_Wmag + delta_K + Q_coil + Q_load)",
        "steps": step_records,
        "parameters_used": {
            "coord_kind": coord, "mechanics_mode": mode, "q_min": p["q_min"], "q_max": p["q_max"],
            "v_max": p["v_max"], "L_min": p["L_min"], "dt_s": dt, "steps": steps,
        },
    }


def open_circuit_emf(protocol: dict[str, Any], t_s: float = 0.0) -> dict[str, Any]:
    """Open circuit i=0: v_open=d(lambda_ext)/dt=-emf; no useful power."""
    if not isinstance(protocol, dict):
        return _refuse("REFUSED_INVALID_PROTOCOL", "protocol must be object")
    coord = protocol.get("coord_kind", "rotation")
    q0 = protocol.get("q0", 0.0)
    v_pres = protocol.get("v_prescribed", 0.0)
    lam_pm = protocol.get("lambda_pm_Wb", 0.0) if coord == "rotation" else 0.0
    k_flux = protocol.get("k_flux_Wb_per_unit", 0.0) if coord == "translation" else 0.0
    if coord not in ("rotation", "translation"):
        return _refuse("REFUSED_INVALID_PROTOCOL", "coord_kind invalid")
    if not all(_finite(x) for x in (q0, v_pres, t_s, lam_pm, k_flux)):
        return _refuse("REFUSED_NONFINITE", "open circuit parameters must be finite")
    q = float(q0) + float(v_pres) * float(t_s)
    if coord == "rotation":
        lam = float(lam_pm) * math.cos(q)
        dlam_dt = -float(lam_pm) * math.sin(q) * float(v_pres)
    else:
        lam = float(k_flux) * q
        dlam_dt = float(k_flux) * float(v_pres)
    emf = -dlam_dt
    return {
        "status": "OK", "ok": True,
        "q": q, "flux_linkage_Wb": lam, "dlambda_dt_Wb_per_s": dlam_dt,
        "emf_V": emf, "terminal_voltage_open_V": dlam_dt,
        "current_A": 0.0, "useful_power_W": 0.0,
        "sign_relation": "emf=-dlambda_ext/dt; open terminal v=dlambda_ext/dt=-emf",
        "note": "Open circuit produces no useful power; prescribed motion external work authority explicit.",
    }


class ElectromechanicalState:
    """Mutable bounded E2 state with revision/journal, staged thermal sink and atomic rollback."""

    def __init__(self, thermal_sink: Any, initial_i: float = 0.0, initial_q: float = 0.0,
                 initial_v: float = 0.0, time_s: float = 0.0) -> None:
        if not all(_finite(x) for x in (initial_i, initial_q, initial_v, time_s)):
            raise ValueError("REFUSED_NONFINITE: initial state must be finite")
        self.thermal_sink = copy.deepcopy(thermal_sink)
        self.i = float(initial_i)
        self.q = float(initial_q)
        self.v = float(initial_v)
        self.time_s = float(time_s)
        self.revision = 1
        self.journal: dict[str, dict[str, Any]] = {}
        self.cumulative_ledger = {
            "Q_coil_total_J": 0.0, "Q_load_total_J": 0.0, "W_source_total_J": 0.0,
            "external_mechanical_work_input_J": 0.0, "W_em_mech_total_J": 0.0,
            "delta_Wmag_J": 0.0, "delta_K_J": 0.0, "energy_residual_J": 0.0,
            "thermal_update_count": 0, "compensation_J": 0.0,
        }

    def state_dict(self) -> dict[str, Any]:
        L = None
        return {
            "revision": self.revision, "time_s": self.time_s,
            "i_A": self.i, "q": self.q, "v": self.v,
            "cumulative_ledger": copy.deepcopy(self.cumulative_ledger),
            "thermal_sink": self.thermal_sink.state_dict(),
            "journal_ids": sorted(self.journal.keys()),
        }

    def run(self, request_id: str, protocol: dict[str, Any], *, expected_revision: int | None = None) -> dict[str, Any]:
        if not isinstance(request_id, str) or not request_id.strip():
            return _refuse("REFUSED_INVALID_PROTOCOL", "request_id must be nonempty string")
        if not isinstance(protocol, dict):
            return _refuse("REFUSED_INVALID_PROTOCOL", "protocol must be object")
        payload = {"protocol": copy.deepcopy(protocol),
                   "expected_revision": None if expected_revision is None else int(expected_revision)}
        sig = hashlib.sha256(json.dumps(payload, sort_keys=True, separators=(",", ":"), default=str).encode("utf-8")).hexdigest()
        if request_id in self.journal:
            entry = self.journal[request_id]
            if entry["payload_signature"] != sig:
                return _refuse("REFUSED_REQUEST_ID_CONFLICT", "request_id already used with different payload")
            replay = copy.deepcopy(entry["result"])
            replay["idempotent_replay"] = True
            return replay
        if expected_revision is not None and expected_revision != self.revision:
            return _refuse("REFUSED_STALE_REVISION", f"expected revision {expected_revision}, state has {self.revision}")
        full = copy.deepcopy(protocol)
        full["i0"] = self.i
        full["q0"] = self.q
        full["t0_s"] = self.time_s
        if protocol.get("mechanics_mode", "free") == "free":
            full["v0"] = self.v
        res = simulate_electromechanical(full)
        if not res.get("ok"):
            return res
        Qc = float(res["Q_coil_total_J"])
        thermal_before = self.thermal_sink.state_dict()
        candidate_sink = copy.deepcopy(self.thermal_sink)
        thermal_detail = None
        thermal_update_count = 0
        if Qc > 0.0:
            heat = candidate_sink.apply_heat(Qc)
            if not heat.get("ok"):
                return _refuse("REFUSED_THERMAL_SINK_FAILURE",
                               f"{heat.get('status')}: {heat.get('reason', 'thermal sink rejected heat')}")
            thermal_update_count = 1
            thermal_detail = heat
        thermal_after = candidate_sink.state_dict()
        thermal_delta = float(candidate_sink.internal_energy_J) - float(thermal_before.get("internal_energy_J", candidate_sink.internal_energy_J))
        # Commit atomically.
        self.thermal_sink = candidate_sink
        self.i = float(res["final_current_A"])
        self.q = float(res["final_q"])
        self.v = float(res["final_velocity"])
        self.time_s = float(res["t_final_s"])
        self.revision += 1
        cum = self.cumulative_ledger
        for key, rkey in (
            ("Q_coil_total_J", "Q_coil_total_J"), ("Q_load_total_J", "Q_load_total_J"),
            ("W_source_total_J", "W_source_total_J"), ("external_mechanical_work_input_J", "external_mechanical_work_input_J"),
            ("W_em_mech_total_J", "W_em_mech_total_J"), ("delta_Wmag_J", "delta_Wmag_J"),
            ("delta_K_J", "delta_K_J"), ("energy_residual_J", "energy_residual_J"),
        ):
            cum[key] += res[rkey]
        cum["thermal_update_count"] += thermal_update_count
        out = copy.deepcopy(res)
        out.update({
            "idempotent_replay": False, "request_id": request_id,
            "state_revision_before": self.revision - 1, "state_revision_after": self.revision,
            "thermal_update_count": thermal_update_count,
            "thermal_state_before": thermal_before, "thermal_state_after": thermal_after,
            "thermal_transfer_detail": thermal_detail,
            "thermal_coil_heat_applied_J": Qc,
            "thermal_load_heat_NOT_applied_to_coil_sink_J": float(res["Q_load_total_J"]),
            "thermal_balance_residual_J": Qc - thermal_delta if thermal_update_count else 0.0,
            "cumulative_ledger": copy.deepcopy(self.cumulative_ledger),
        })
        self.journal[request_id] = {"payload": payload, "payload_signature": sig, "result": copy.deepcopy(out)}
        return out
