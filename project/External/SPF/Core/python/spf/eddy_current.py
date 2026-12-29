"""SPF-EM-EDDY-CURRENT-1 standalone Python reference.

Bounded lumped magnetoquasistatic shorted passive loop:
  L*di/dt + R_total*i = e(t),  lambda_total = L*i + lambda_ext,
  R_total = R_coil + R_load, L>0, R_coil>=0, R_load>=0.
Time-flux mode: prescribed constant/ramp/sinusoid external flux lambda_ext(t).
Prescribed-motion mode: prescribed constant-speed translation/rotation q(t),
explicit lambda_ext(q), reciprocal force F_em=i*d(lambda_ext)/dq and motional
EMF e=-d(lambda_ext)/dq*qdot.  The per-step integrator is the exact analytical
solution for piecewise-constant EMF (midpoint EMF per interval); Q_coil,
Q_load, W_source and Delta Wmag use exact analytical step quadrature.  The
model is not a spatial eddy-current/FEM solver and never infers R,L from the
material catalog.  Thermal heat Q_coil is staged once to an existing verified
thermal sink; Q_load is recorded separately.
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
MIN_INDUCTANCE_H = 1.0e-12
MAX_ABS_INDUCTANCE_H = 1.0e6
MAX_ABS_RESISTANCE_OHM = 1.0e12
MAX_ABS_FLUX_WB = 1.0e9
MAX_ABS_CURRENT_A = 1.0e9
MAX_ABS_ENERGY_J = 1.0e12
MAX_ABS_OMEGA_RAD_S = 1.0e9
COORDINATE_STEP_MAX = 0.05
V_MAX_DEFAULT = 1000.0
SINUSOID_OMEGA_DT_MAX = 0.5
ENERGY_RESIDUAL_ABS_TOL_J = 1.0e-5
ENERGY_RESIDUAL_SCALE_REL_TOL = 1.0e-6
SPEC_PATH_REL = "Data/Reference/spf_em_eddy_current_spec.json"

# Threshold for stable small-x series; above it closed forms do not suffer
# catastrophic cancellation in double precision.
_SMALL_X = 0.05


def _refuse(code: str, reason: str) -> dict[str, Any]:
    return {"status": code, "ok": False, "reason": reason}


def _finite(x: Any) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(float(x))


def _series_phi_cavg(x: float) -> tuple[float, float]:
    """Return phi=(1-exp(-x))/x and Cavg=(x-(1-exp(-x)))/x^2 via series for small x."""
    # phi = sum_{n=0} (-1)^n x^n / (n+1)!
    # Cavg = sum_{n=0} (-1)^n x^n / (n+2)!
    fact = 1.0  # will hold n! progressively
    phi = 0.0
    cavg = 0.0
    sign = 1.0
    power = 1.0
    fact_n = 1.0
    for n in range(0, 14):
        if n > 0:
            fact_n *= n
            power *= x
            sign = -sign
        phi += sign * power / (fact_n * (n + 1))
        cavg += sign * power / (fact_n * (n + 1) * (n + 2))
    return phi, cavg


def _phi_cavg(x: float) -> tuple[float, float]:
    if x < _SMALL_X:
        return _series_phi_cavg(x)
    alpha = -math.expm1(-x)  # 1-exp(-x) robust even for tiny x; x>=0.05 path
    phi = alpha / x
    cavg = (x - alpha) / (x * x)
    return phi, cavg


def _series_q_integral(i0: float, h: float, x: float) -> float:
    """Stable small-x value of x*integral_0^1 i(v)^2 dv.

    i(v) = i0 + h*S(x,v), S=(1-exp(-x v))/x, h=f-x*i0 (O(x) for small x).
    """
    n_terms = 10
    # J1 = integral_0^1 S dv = sum_n (-1)^n x^n / ((n+1)! (n+2))
    # J2 = integral_0^1 S^2 dv
    fact = [1.0] * (n_terms + 2)
    for n in range(1, n_terms + 2):
        fact[n] = fact[n - 1] * n
    pw = [1.0] * (n_terms + 1)
    for n in range(1, n_terms + 1):
        pw[n] = pw[n - 1] * x
    sign = [1.0 if (n % 2 == 0) else -1.0 for n in range(n_terms + 1)]
    j1 = 0.0
    for n in range(n_terms + 1):
        j1 += sign[n] * pw[n] / (fact[n + 1] * (n + 2))
    j2 = 0.0
    for n in range(n_terms + 1):
        sn = sign[n] * pw[n] / fact[n + 1]
        for m in range(n_terms + 1):
            sm = sign[m] * pw[m] / fact[m + 1]
            j2 += sn * sm / (n + m + 3)
    return x * (i0 * i0 + 2.0 * i0 * h * j1 + h * h * j2)


def exact_constant_emf_step(L: float, R_total: float, i0: float, e: float, dt: float) -> dict[str, float]:
    """Exact analytic step for constant EMF e over dt with constant L,R_total>=0.

    Returns i1, average current, integral i dt, Q_total=integral R_total*i^2 dt,
    and x=R_total*dt/L.  R_total==0 uses the exact linear R=0 branch (no small-R
    substitution); small R*dt/L uses expm1/series, never divides by zero.
    """
    f = e * dt / L
    if R_total == 0.0:
        i1 = i0 + f
        avg_i = 0.5 * (i0 + i1)
        q_total = 0.0
        return {
            "i_after_A": i1,
            "average_i_A": avg_i,
            "integral_i_dt_A_s": avg_i * dt,
            "Q_total_J": q_total,
            "x_Rt_over_L": 0.0,
            "phi": 1.0,
            "cavg": 0.5,
        }
    x = R_total * dt / L
    exp_neg = math.exp(-x)
    phi, cavg = _phi_cavg(x)
    i1 = i0 * exp_neg + f * phi
    avg_i = i0 * phi + f * cavg
    if x < _SMALL_X:
        h = f - x * i0
        q_over_L = _series_q_integral(i0, h, x)
    else:
        alpha = -math.expm1(-x)
        beta = -math.expm1(-2.0 * x)
        i_inf = f / x
        g = i0 - i_inf
        q_over_L = i_inf * i_inf * x + 2.0 * i_inf * g * alpha + 0.5 * g * g * beta
    q_total = L * q_over_L
    return {
        "i_after_A": i1,
        "average_i_A": avg_i,
        "integral_i_dt_A_s": avg_i * dt,
        "Q_total_J": q_total,
        "x_Rt_over_L": x,
        "phi": phi,
        "cavg": cavg,
    }


def _flux_at(p: dict[str, Any], t: float) -> float:
    if p["lambda_mode"] == "constant":
        return p["lambda0"]
    if p["lambda_mode"] == "ramp":
        return p["lambda0"] + p["lambda_rate"] * t
    return p["lambda0"] + p["lambda_amp"] * math.sin(p["lambda_omega"] * t + p["lambda_phase"])


def _emf_mid(p: dict[str, Any], t_mid: float) -> float:
    if p["lambda_mode"] == "constant":
        return 0.0
    if p["lambda_mode"] == "ramp":
        return -p["lambda_rate"]
    return -p["lambda_amp"] * p["lambda_omega"] * math.cos(p["lambda_omega"] * t_mid + p["lambda_phase"])


def _lambda_motion(p: dict[str, Any], q: float) -> float:
    if p["motion_kind"] == "translation":
        return p["k_flux"] * q
    return p["lambda_pm"] * math.cos(q)


def _dlambda_dq_motion(p: dict[str, Any], q: float) -> float:
    if p["motion_kind"] == "translation":
        return p["k_flux"]
    return -p["lambda_pm"] * math.sin(q)


def _spatial_requested(protocol: dict[str, Any]) -> bool:
    mode = protocol.get("mode", protocol.get("eddy_mode", "time_flux"))
    if mode in ("spatial", "spatial_fem", "spatial_eddy", "spatial_fem_eddy"):
        return True
    geom = protocol.get("geometry_model", protocol.get("geometric_model"))
    if geom is not None and geom != "lumped_single_loop":
        return True
    if "geometry" in protocol and protocol.get("geometry") is not None:
        return True
    if protocol.get("model") not in (None, "lumped_single_loop", "lumped_shorted_loop"):
        return True
    return False


def _validate_protocol(protocol: Any) -> tuple[dict[str, Any] | None, dict[str, Any] | None]:
    if not isinstance(protocol, dict):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "protocol must be object")
    if _spatial_requested(protocol):
        return None, _refuse("REFUSED_UNSUPPORTED_SPATIAL_MODEL",
                             "spatial eddy-current/plate/FEM geometry is not modeled; single lumped shorted loop only")
    mode = protocol.get("mode", protocol.get("eddy_mode", "time_flux"))
    if mode not in ("time_flux", "prescribed_motion"):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "mode must be time_flux or prescribed_motion")
    steps = protocol.get("steps", 1)
    if not isinstance(steps, int) or isinstance(steps, bool) or steps < 1 or steps > MAX_STEPS_DEFAULT:
        return None, _refuse("REFUSED_BUDGET_EXCEEDED", "steps must be integer in [1, max_steps]")
    dt = protocol.get("dt_s")
    if not _finite(dt):
        return None, _refuse("REFUSED_NONFINITE", "dt_s must be finite")
    dt = float(dt)
    if dt < DT_MIN_S:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "dt_s below declared minimum")
    if dt > DT_MAX_S:
        return None, _refuse("REFUSED_DT_STABILITY_LIMIT", "dt_s exceeds declared maximum")
    t0 = protocol.get("t0_s", 0.0)
    if not _finite(t0):
        return None, _refuse("REFUSED_NONFINITE", "t0_s must be finite")
    t0 = float(t0)
    if "L_H" not in protocol:
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "missing L_H")
    L = protocol.get("L_H")
    if not _finite(L):
        return None, _refuse("REFUSED_NONFINITE", "L_H must be finite")
    L = float(L)
    if L < MIN_INDUCTANCE_H:
        return None, _refuse("REFUSED_INVALID_INDUCTANCE", "L_H must be >= min_inductance_H (near-zero/negative refused)")
    if L > MAX_ABS_INDUCTANCE_H:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "L_H exceeds declared max")
    Rc = protocol.get("R_coil_ohm", 0.0)
    Rl = protocol.get("R_load_ohm", 0.0)
    if not _finite(Rc) or not _finite(Rl):
        return None, _refuse("REFUSED_NONFINITE", "R_coil_ohm and R_load_ohm must be finite")
    Rc = float(Rc); Rl = float(Rl)
    if Rc < 0.0 or Rl < 0.0:
        return None, _refuse("REFUSED_NEGATIVE_RESISTANCE", "R_coil_ohm and R_load_ohm must be >= 0")
    if Rc > MAX_ABS_RESISTANCE_OHM or Rl > MAX_ABS_RESISTANCE_OHM or (Rc + Rl) > 2.0 * MAX_ABS_RESISTANCE_OHM:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "resistance exceeds declared bound")
    i0 = protocol.get("i0", 0.0)
    if not _finite(i0):
        return None, _refuse("REFUSED_NONFINITE", "i0 must be finite")
    i0 = float(i0)
    if abs(i0) > MAX_ABS_CURRENT_A:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "initial current exceeds declared bound")
    Wmag0 = 0.5 * L * i0 * i0
    if not math.isfinite(Wmag0) or Wmag0 > MAX_ABS_ENERGY_J:
        return None, _refuse("REFUSED_OVERFLOW", "initial magnetic energy overflow/out of bound")
    p: dict[str, Any] = {
        "mode": mode, "steps": int(steps), "dt_s": dt, "t0_s": t0,
        "L": L, "R_coil": Rc, "R_load": Rl, "R_total": Rc + Rl, "i0": i0,
    }
    if mode == "time_flux":
        lambda_mode = protocol.get("lambda_mode", "constant")
        if lambda_mode not in ("constant", "ramp", "sinusoid"):
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "lambda_mode must be constant/ramp/sinusoid")
        lambda0 = protocol.get("lambda0_Wb", 0.0)
        if not _finite(lambda0):
            return None, _refuse("REFUSED_NONFINITE", "lambda0_Wb must be finite")
        lambda0 = float(lambda0)
        if abs(lambda0) > MAX_ABS_FLUX_WB:
            return None, _refuse("REFUSED_NUMERIC_DOMAIN", "lambda0_Wb exceeds declared bound")
        lambda_rate = 0.0
        lambda_amp = 0.0
        lambda_omega = 0.0
        lambda_phase = 0.0
        if lambda_mode == "ramp":
            lambda_rate = protocol.get("lambda_rate_Wb_per_s", 0.0)
            if not _finite(lambda_rate):
                return None, _refuse("REFUSED_NONFINITE", "lambda_rate_Wb_per_s must be finite")
            lambda_rate = float(lambda_rate)
            if abs(lambda_rate) > MAX_ABS_FLUX_WB:
                return None, _refuse("REFUSED_NUMERIC_DOMAIN", "lambda_rate exceeds declared bound")
        elif lambda_mode == "sinusoid":
            lambda_amp = protocol.get("lambda_amp_Wb", 0.0)
            if not _finite(lambda_amp):
                return None, _refuse("REFUSED_NONFINITE", "lambda_amp_Wb must be finite")
            lambda_amp = float(lambda_amp)
            if abs(lambda_amp) > MAX_ABS_FLUX_WB:
                return None, _refuse("REFUSED_NUMERIC_DOMAIN", "lambda_amp exceeds declared bound")
            lambda_omega = protocol.get("lambda_omega_rad_s", 0.0)
            if not _finite(lambda_omega):
                return None, _refuse("REFUSED_NONFINITE", "lambda_omega_rad_s must be finite")
            lambda_omega = float(lambda_omega)
            if abs(lambda_omega) > MAX_ABS_OMEGA_RAD_S:
                return None, _refuse("REFUSED_NUMERIC_DOMAIN", "lambda_omega_rad_s exceeds declared bound")
            if dt * abs(lambda_omega) > SINUSOID_OMEGA_DT_MAX:
                return None, _refuse("REFUSED_DT_STABILITY_LIMIT",
                                     "dt_s*|omega| exceeds declared sinusoid time-resolution limit")
            lambda_phase = protocol.get("lambda_phase_rad", 0.0)
            if not _finite(lambda_phase):
                return None, _refuse("REFUSED_NONFINITE", "lambda_phase_rad must be finite")
            lambda_phase = float(lambda_phase)
        p.update({
            "lambda_mode": lambda_mode, "lambda0": lambda0, "lambda_rate": lambda_rate,
            "lambda_amp": lambda_amp, "lambda_omega": lambda_omega, "lambda_phase": lambda_phase,
            "q0": 0.0, "motion_kind": None, "v_prescribed": 0.0,
        })
        # Check external flux endpoints finite/bounded; both initial and final.
        t_end = t0 + steps * dt
        for tt in (t0, t_end):
            try:
                lam = _flux_at(p, tt)
            except (OverflowError, ValueError):
                return None, _refuse("REFUSED_OVERFLOW", "external flux waveform overflowed")
            if not math.isfinite(lam):
                return None, _refuse("REFUSED_OVERFLOW", "external flux waveform nonfinite")
            if abs(lam) > MAX_ABS_FLUX_WB:
                return None, _refuse("REFUSED_NUMERIC_DOMAIN", "external flux waveform exceeds declared bound")
    else:
        motion_kind = protocol.get("motion_kind", "translation")
        if motion_kind not in ("translation", "rotation"):
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "motion_kind must be translation/rotation")
        q0 = protocol.get("q0", 0.0)
        if not _finite(q0):
            return None, _refuse("REFUSED_NONFINITE", "q0 must be finite")
        q0 = float(q0)
        q_min = protocol.get("q_min", -1000.0)
        q_max = protocol.get("q_max", 1000.0)
        if not _finite(q_min) or not _finite(q_max) or q_min >= q_max:
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "q_min/q_max finite with q_min < q_max required")
        q_min = float(q_min); q_max = float(q_max)
        if q0 < q_min or q0 > q_max:
            return None, _refuse("REFUSED_OUT_OF_Q_BOUNDS", "initial q0 outside bounds")
        v_pres = protocol.get("v_prescribed", 0.0)
        if not _finite(v_pres):
            return None, _refuse("REFUSED_NONFINITE", "v_prescribed must be finite")
        v_pres = float(v_pres)
        v_max = protocol.get("v_max", V_MAX_DEFAULT)
        if not _finite(v_max) or v_max <= 0.0:
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "v_max must be finite > 0")
        v_max = float(v_max)
        if abs(v_pres) > v_max:
            return None, _refuse("REFUSED_SPEED_LIMIT", "prescribed speed exceeds v_max")
        if dt * abs(v_pres) > COORDINATE_STEP_MAX:
            return None, _refuse("REFUSED_DT_STABILITY_LIMIT", "dt*|v| exceeds coordinate step bound")
        q_final = q0 + v_pres * steps * dt
        if not math.isfinite(q_final) or q_final < q_min or q_final > q_max:
            return None, _refuse("REFUSED_OUT_OF_Q_BOUNDS", "trajectory leaves declared q bounds")
        if motion_kind == "translation":
            k_flux = protocol.get("k_flux_Wb_per_unit", 0.0)
            if not _finite(k_flux):
                return None, _refuse("REFUSED_NONFINITE", "k_flux_Wb_per_unit must be finite")
            k_flux = float(k_flux)
            if abs(k_flux) > MAX_ABS_FLUX_WB:
                return None, _refuse("REFUSED_NUMERIC_DOMAIN", "k_flux exceeds declared bound")
            lambda_pm = 0.0
        else:
            lambda_pm = protocol.get("lambda_pm_Wb", 0.0)
            if not _finite(lambda_pm):
                return None, _refuse("REFUSED_NONFINITE", "lambda_pm_Wb must be finite")
            lambda_pm = float(lambda_pm)
            if abs(lambda_pm) > MAX_ABS_FLUX_WB:
                return None, _refuse("REFUSED_NUMERIC_DOMAIN", "lambda_pm exceeds declared bound")
            k_flux = 0.0
        p.update({
            "motion_kind": motion_kind, "q0": q0, "q_min": q_min, "q_max": q_max,
            "v_prescribed": v_pres, "v_max": v_max, "k_flux": k_flux, "lambda_pm": lambda_pm,
            "lambda_mode": None, "lambda_rate": 0.0, "lambda_amp": 0.0,
            "lambda_omega": 0.0, "lambda_phase": 0.0, "lambda0": 0.0,
        })
        if abs(_lambda_motion(p, q0)) > MAX_ABS_FLUX_WB or abs(_lambda_motion(p, q_final)) > MAX_ABS_FLUX_WB:
            return None, _refuse("REFUSED_NUMERIC_DOMAIN", "external motion flux linkage exceeds declared bound")
    return p, None


def simulate_eddy_current(protocol: dict[str, Any]) -> dict[str, Any]:
    p, err = _validate_protocol(protocol)
    if err:
        return err
    assert p is not None
    mode = p["mode"]
    L = p["L"]; Rc = p["R_coil"]; Rl = p["R_load"]; Rt = p["R_total"]
    dt = p["dt_s"]; steps = p["steps"]
    i = p["i0"]
    q = p["q0"]
    tau = p["t0_s"]
    Wmag_prev = 0.5 * L * i * i
    Wmag0 = Wmag_prev
    cum_Qc = 0.0
    cum_Ql = 0.0
    cum_Wsrc = 0.0
    cum_Wmech = 0.0
    cum_dWmag = 0.0
    cum_imp = 0.0
    max_step_res = 0.0
    active_steps = 0
    idle_steps = 0
    steps_out: list[dict[str, Any]] = []
    for k in range(steps):
        t_start = tau
        t_end = tau + dt
        t_mid = tau + 0.5 * dt
        if mode == "time_flux":
            e = _emf_mid(p, t_mid)
            try:
                lam_before = _flux_at(p, t_start)
                lam_after = _flux_at(p, t_end)
            except (OverflowError, ValueError):
                return _refuse("REFUSED_OVERFLOW", "flux waveform evaluation overflowed")
            q_before = 0.0
            q_after = 0.0
            dlam_dq = 0.0
        else:
            q_before = q
            q_mid = q + 0.5 * p["v_prescribed"] * dt
            q_after = q + p["v_prescribed"] * dt
            if q_after < p["q_min"] or q_after > p["q_max"]:
                return _refuse("REFUSED_OUT_OF_Q_BOUNDS", "prescribed coordinate left declared bounds")
            dlam_dq = _dlambda_dq_motion(p, q_mid)
            e = -dlam_dq * p["v_prescribed"]
            lam_before = _lambda_motion(p, q_before)
            lam_after = _lambda_motion(p, q_after)
        if not all(math.isfinite(x) for x in (e, lam_before, lam_after)):
            return _refuse("REFUSED_OVERFLOW", "step excitation evaluation nonfinite")
        if abs(lam_before) > MAX_ABS_FLUX_WB or abs(lam_after) > MAX_ABS_FLUX_WB:
            return _refuse("REFUSED_NUMERIC_DOMAIN", "external flux exceeds declared bound")
        try:
            st = exact_constant_emf_step(L, Rt, i, e, dt)
        except (OverflowError, ValueError, ZeroDivisionError):
            return _refuse("REFUSED_OVERFLOW", "exact exponential step overflow")
        i_new = st["i_after_A"]
        avg_i = st["average_i_A"]
        integral_i_dt = st["integral_i_dt_A_s"]
        Q_total_step = st["Q_total_J"]
        if not all(math.isfinite(x) for x in (i_new, avg_i, integral_i_dt, Q_total_step)):
            return _refuse("REFUSED_OVERFLOW", "exact step state/energy nonfinite")
        if abs(i_new) > MAX_ABS_CURRENT_A:
            return _refuse("REFUSED_OVERFLOW", "current exceeded declared bound")
        if Q_total_step < 0.0:
            # No hidden clamp: a negative analytical heat indicates numerical domain failure.
            return _refuse("REFUSED_NUMERIC_DOMAIN", "exact Joule integral became negative")
        Wmag_new = 0.5 * L * i_new * i_new
        if not math.isfinite(Wmag_new) or abs(Wmag_new) > MAX_ABS_ENERGY_J:
            return _refuse("REFUSED_OVERFLOW", "magnetic energy overflow/out of bound")
        dWmag = Wmag_new - Wmag_prev
        if Rt == 0.0:
            Qc_step = 0.0
            Ql_step = 0.0
        else:
            Qc_step = Q_total_step * (Rc / Rt)
            Ql_step = Q_total_step * (Rl / Rt)
            if Rc == 0.0:
                Qc_step = 0.0
            if Rl == 0.0:
                Ql_step = 0.0
        W_ext_step = e * integral_i_dt
        if mode == "time_flux":
            Wsrc_step = W_ext_step
            Wmech_step = 0.0
            impulse_step = 0.0
            force_em = 0.0
        else:
            Wsrc_step = 0.0
            Wmech_step = W_ext_step
            force_em = dlam_dq * avg_i
            impulse_step = dlam_dq * integral_i_dt
        residual = Wsrc_step + Wmech_step - (dWmag + Qc_step + Ql_step)
        scale = max(1.0, abs(Wsrc_step), abs(Wmech_step), abs(dWmag), abs(Qc_step), abs(Ql_step))
        tol = ENERGY_RESIDUAL_ABS_TOL_J + ENERGY_RESIDUAL_SCALE_REL_TOL * scale
        if not all(math.isfinite(x) for x in (Qc_step, Ql_step, Wsrc_step, Wmech_step, residual, dWmag, impulse_step, force_em)):
            return _refuse("REFUSED_OVERFLOW", "energy ledger overflowed")
        if abs(residual) > tol:
            return _refuse("REFUSED_ENERGY_LEDGER_RESIDUAL", "per-step energy ledger residual exceeded tolerance")
        max_step_res = max(max_step_res, abs(residual))
        cum_Qc += Qc_step; cum_Ql += Ql_step; cum_Wsrc += Wsrc_step; cum_Wmech += Wmech_step
        cum_dWmag += dWmag; cum_imp += impulse_step
        for val in (cum_Qc, cum_Ql, cum_Wsrc, cum_Wmech, cum_dWmag):
            if not math.isfinite(val) or abs(val) > MAX_ABS_ENERGY_J:
                return _refuse("REFUSED_OVERFLOW", "cumulative ledger overflow/out of bound")
        if not math.isfinite(cum_imp):
            return _refuse("REFUSED_OVERFLOW", "cumulative impulse overflow")
        lam_total = L * i_new + lam_after
        if not math.isfinite(lam_total) or abs(lam_total) > MAX_ABS_FLUX_WB:
            return _refuse("REFUSED_NUMERIC_DOMAIN", "total flux linkage exceeds declared bound")
        is_active = bool(i != 0.0 or i_new != 0.0 or e != 0.0 or (mode == "prescribed_motion" and p["v_prescribed"] != 0.0 and dlam_dq != 0.0))
        if is_active:
            active_steps += 1
        else:
            idle_steps += 1
        steps_out.append({
            "step": k, "t_start_s": t_start, "t_end_s": t_end,
            "emf_used_V": e, "average_current_A": avg_i,
            "i_before_A": i, "i_after_A": i_new,
            "lambda_ext_before_Wb": lam_before, "lambda_ext_after_Wb": lam_after,
            "q_before": q_before, "q_after": q_after,
            "Wmag_before_J": Wmag_prev, "Wmag_after_J": Wmag_new,
            "delta_Wmag_J": dWmag,
            "Q_coil_J": Qc_step, "Q_load_J": Ql_step, "Q_total_J": Qc_step + Ql_step,
            "W_source_J": Wsrc_step, "external_mechanical_work_input_J": Wmech_step,
            "external_mechanical_work_output_J": -Wmech_step,
            "force_em_N_or_Nm": force_em, "impulse_em_Ns_or_Nms": impulse_step,
            "energy_residual_J": residual,
            "flux_linkage_total_Wb": lam_total,
            "active_event": is_active,
            "x_Rt_over_L": st["x_Rt_over_L"],
        })
        i = i_new
        if mode == "prescribed_motion":
            q = q_after
        Wmag_prev = Wmag_new
        tau = t_end
    delta_Wmag_tot = Wmag_prev - Wmag0
    Qc_tot = cum_Qc; Ql_tot = cum_Ql; Wsrc_tot = cum_Wsrc; Wmech_tot = cum_Wmech
    cum_residual = Wsrc_tot + Wmech_tot - (delta_Wmag_tot + Qc_tot + Ql_tot)
    scale_tot = max(1.0, abs(Wsrc_tot), abs(Wmech_tot), abs(delta_Wmag_tot), abs(Qc_tot), abs(Ql_tot))
    if abs(cum_residual) > ENERGY_RESIDUAL_ABS_TOL_J + ENERGY_RESIDUAL_SCALE_REL_TOL * scale_tot:
        return _refuse("REFUSED_ENERGY_LEDGER_RESIDUAL", "cumulative energy ledger residual exceeded tolerance")
    if mode == "time_flux":
        lam_ext_final = _flux_at(p, tau)
    else:
        lam_ext_final = _lambda_motion(p, q)
    lossless = (Rc == 0.0 and Rl == 0.0)
    return {
        "status": "OK", "ok": True,
        "mode": mode, "steps_completed": steps, "t_final_s": tau,
        "final_current_A": i, "final_q": q, "final_velocity": p.get("v_prescribed", 0.0) if mode == "prescribed_motion" else 0.0,
        "final_lambda_ext_Wb": lam_ext_final,
        "final_flux_linkage_total_Wb": L * i + lam_ext_final,
        "final_Wmag_J": Wmag_prev,
        "delta_Wmag_J": delta_Wmag_tot,
        "Q_coil_total_J": Qc_tot, "Q_load_total_J": Ql_tot, "Q_total_loss_J": Qc_tot + Ql_tot,
        "W_source_total_J": Wsrc_tot,
        "W_field_source_total_J": Wsrc_tot,
        "external_mechanical_work_input_J": Wmech_tot,
        "external_mechanical_work_output_J": -Wmech_tot,
        "W_mech_out_by_field_total_J": -Wmech_tot,
        "energy_residual_J": cum_residual,
        "max_step_energy_residual_J": max_step_res,
        "compensation_J": 0.0,
        "lossless_R0": lossless,
        "Q_coil_exact_zero_R0": (Rc == 0.0),
        "Q_load_exact_zero_R0": (Rl == 0.0),
        "impulse_em_total": cum_imp,
        "external_actuator_constraint_impulse": -cum_imp if mode == "prescribed_motion" else 0.0,
        "anchored_field_holder_reaction_impulse": -cum_imp if mode == "prescribed_motion" else 0.0,
        "closed_isolated_system": False,
        "closed_isolated_angular_momentum_claimed": False,
        "field_reservoir": "EXPLICIT_EXTERNAL_ANCHORED_FLUX_SOURCE_OR_ACTUATOR",
        "active_steps": active_steps, "idle_steps": idle_steps,
        "activation_conditions": "active when i!=0 or d(lambda_ext)/dt!=0 or motional flux rate!=0; static constant flux with i0=0 is idle; no distance/field culling and no stored-energy discard",
        "ledger_definition": "W_source + external_mechanical_work_input - (delta_Wmag + Q_coil + Q_load); Delta K=0 for prescribed coordinate",
        "numerical_scheme": "exact_exponential_piecewise_constant_emf_midpoint",
        "steps": steps_out,
        "parameters_used": {
            "mode": mode, "L_H": L, "R_coil_ohm": Rc, "R_load_ohm": Rl, "dt_s": dt, "steps": steps,
            "lambda_mode": p.get("lambda_mode"), "motion_kind": p.get("motion_kind"),
        },
    }


def analytic_sinusoid_response(L: float, R_total: float, amp_Wb: float, omega_rad_s: float,
                               phase_rad: float, i0: float, t_s: float) -> dict[str, float]:
    """Independent closed-form sinusoid-loop current for lambda=amp*sin(omega*t+phase), t0=0.

    e=-amp*omega*cos(omega*t+phase); phasor E=-amp*omega*e^{j*phase};
    I_ss=E/(R+j*omega*L); i(t)=Re[I_ss e^{j*omega*t}]+(i0-Re(I_ss))*exp(-R*t/L).
    For R=0 the transient exponent is 1 (constant).
    """
    e_phasor = complex(-amp_Wb * omega_rad_s * math.cos(phase_rad),
                       -amp_Wb * omega_rad_s * math.sin(phase_rad))
    z = complex(R_total, omega_rad_s * L)
    i_ss = e_phasor / z if abs(z) > 0.0 else 0j
    steady_t = (i_ss * complex(math.cos(omega_rad_s * t_s), math.sin(omega_rad_s * t_s))).real
    if R_total == 0.0:
        transient = 0.0
    else:
        transient = (i0 - i_ss.real) * math.exp(-R_total * t_s / L)
    return {
        "steady_amplitude_A": abs(i_ss),
        "steady_phase_rad": math.atan2(i_ss.imag, i_ss.real),
        "steady_current_at_t_A": steady_t,
        "current_at_t_A": steady_t + transient,
    }


class EddyCurrentState:
    """Mutable bounded eddy-current state with revision/journal, staged thermal sink and atomic rollback."""

    def __init__(self, thermal_sink: Any, L_H: float, R_coil_ohm: float = 0.0, R_load_ohm: float = 0.0,
                 initial_i: float = 0.0, initial_q: float = 0.0, time_s: float = 0.0) -> None:
        if not all(_finite(x) for x in (L_H, R_coil_ohm, R_load_ohm, initial_i, initial_q, time_s)):
            raise ValueError("REFUSED_NONFINITE: state constructor parameters must be finite")
        if float(L_H) < MIN_INDUCTANCE_H or float(L_H) > MAX_ABS_INDUCTANCE_H:
            raise ValueError("REFUSED_INVALID_INDUCTANCE: L_H out of declared positive range")
        if float(R_coil_ohm) < 0.0 or float(R_load_ohm) < 0.0:
            raise ValueError("REFUSED_NEGATIVE_RESISTANCE: resistances must be >= 0")
        if abs(float(initial_i)) > MAX_ABS_CURRENT_A:
            raise ValueError("REFUSED_NUMERIC_DOMAIN: initial current out of bound")
        self.thermal_sink = copy.deepcopy(thermal_sink)
        self.L_H = float(L_H)
        self.R_coil_ohm = float(R_coil_ohm)
        self.R_load_ohm = float(R_load_ohm)
        self.i = float(initial_i)
        self.q = float(initial_q)
        self.time_s = float(time_s)
        self.revision = 1
        self.journal: dict[str, dict[str, Any]] = {}
        self.cumulative_ledger = {
            "Q_coil_total_J": 0.0, "Q_load_total_J": 0.0, "W_source_total_J": 0.0,
            "external_mechanical_work_input_J": 0.0, "delta_Wmag_J": 0.0,
            "energy_residual_J": 0.0, "thermal_update_count": 0, "compensation_J": 0.0,
        }

    def state_dict(self) -> dict[str, Any]:
        return {
            "revision": self.revision, "time_s": self.time_s,
            "i_A": self.i, "q": self.q,
            "L_H": self.L_H, "R_coil_ohm": self.R_coil_ohm, "R_load_ohm": self.R_load_ohm,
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
        full["L_H"] = self.L_H
        full["R_coil_ohm"] = self.R_coil_ohm
        full["R_load_ohm"] = self.R_load_ohm
        full["i0"] = self.i
        full["t0_s"] = self.time_s
        mode = protocol.get("mode", protocol.get("eddy_mode", "time_flux"))
        if mode == "prescribed_motion":
            full["q0"] = self.q
        res = simulate_eddy_current(full)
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
        thermal_delta = float(candidate_sink.internal_energy_J) - float(
            thermal_before.get("internal_energy_J", candidate_sink.internal_energy_J))
        # Commit atomically after kernel and thermal candidate both succeeded.
        self.thermal_sink = candidate_sink
        self.i = float(res["final_current_A"])
        if mode == "prescribed_motion":
            self.q = float(res["final_q"])
        self.time_s = float(res["t_final_s"])
        self.revision += 1
        cum = self.cumulative_ledger
        for key in ("Q_coil_total_J", "Q_load_total_J", "W_source_total_J",
                    "external_mechanical_work_input_J", "delta_Wmag_J", "energy_residual_J"):
            cum[key] += res[key]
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
