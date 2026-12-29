"""SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1 Pack 3 Gate B Python reference.

Bounded scalar/collinear magnetic material response with explicit demagnetizing
factor N, volume V, H_int = H_applied - N*M, B = mu0*(H_int + M):
- reversible linear M = chi*H_int
- reversible saturating tanh M = Ms*tanh(H_int/Hs) (finite Ms, positive slope)
- passive Prandtl-Ishlinskii stop/play ensemble M = sum w_i y_i with r_i >= 0,
  w_i > 0; exact stored-energy/dissipation identity and implicit demag solve.
Fixed explicit temperature fixture range only; no catalog-derived parameters,
no Curie/temperature-dependent free energy, no arbitrary geometry N, no cutting/
state transfer, no vector/domain/FEM; Python-only state/thermal staging over
existing verified thermal sinks; C++ stateless kernel parity mirrors calculations.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
from typing import Any

MU0 = 4.0e-7 * math.pi
MAX_PLAY_ELEMENTS = 32
MAX_HISTORY_KNOTS = 10000
MAX_ABS_H = 1.0e9
MAX_ABS_M = 1.0e9
MAX_ABS_B = 1.0e9
MAX_ABS_ENERGY_J = 1.0e12
MAX_VOLUME_M3 = 1.0e12
MAX_CHI = 1.0e6
MAX_WEIGHT = 1.0e6
SOLVER_TOL_REL = 1.0e-12
SOLVER_MAX_ITER = 120
ENERGY_RESIDUAL_ABS_TOL_J = 1.0e-8
ENERGY_RESIDUAL_SCALE_REL_TOL = 1.0e-6
SPEC_PATH_REL = "Data/Reference/spf_em_magnetic_material_response_spec.json"


def _refuse(code: str, reason: str) -> dict[str, Any]:
    return {"status": code, "ok": False, "reason": reason}


def _finite(x: Any) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(float(x))


def _validate_common(protocol: Any) -> tuple[dict[str, Any] | None, dict[str, Any] | None]:
    if not isinstance(protocol, dict):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "protocol must be object")
    op = protocol.get("operation", "reversible_point")
    if protocol.get("cut") or protocol.get("slice") or protocol.get("state_transfer") or op in ("cut", "slice", "state_transfer"):
        return None, _refuse("REFUSED_MAGNETIC_STATE_TRANSFER_ON_CUT_NOT_SUPPORTED",
                             "magnetic state transfer on cut/slice is not supported")
    if op == "catalog" or protocol.get("use_catalog_properties") or (
        protocol.get("material_id") is not None and not protocol.get("explicit_fixture", False)
    ):
        return None, _refuse("REFUSED_CATALOG_MAGNETIC_PROPERTY_UNKNOWN",
                             "catalog tags/classes are not SI magnetic parameters; explicit fixture parameters required")
    if protocol.get("temperature_dependence") or protocol.get("curie_temperature_K") is not None or op == "temperature_dependence":
        return None, _refuse("REFUSED_TEMPERATURE_DEPENDENCE_NOT_MODELED",
                             "Curie/temperature-dependent magnetic free energy/magnetocaloric behavior is not modeled")
    if protocol.get("coupled_finite_magnet") or op == "couple_finite_magnet":
        return None, _refuse("REFUSED_FINITE_MAGNET_COUPLING_NOT_SUPPORTED",
                             "coupling to finite-magnet response is not proved in this gate")
    if op not in ("reversible_point", "reversible_history", "hysteresis_history"):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "operation must be reversible_point/reversible_history/hysteresis_history")
    model = protocol.get("model")
    if not isinstance(model, str) or model not in ("linear", "tanh", "play"):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "model must be linear/tanh/play")
    if op in ("reversible_point", "reversible_history") and model not in ("linear", "tanh"):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "reversible operations require model linear/tanh")
    if op == "hysteresis_history" and model != "play":
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "hysteresis_history requires model play")
    N = protocol.get("N_demag", 0.0)
    if not _finite(N):
        return None, _refuse("REFUSED_NONFINITE", "N_demag must be finite")
    N = float(N)
    if N < 0.0 or N > 1.0:
        return None, _refuse("REFUSED_N_INVALID", "N_demag must be in [0,1]")
    if "volume_m3" not in protocol:
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "missing volume_m3")
    V = protocol.get("volume_m3")
    if not _finite(V):
        return None, _refuse("REFUSED_NONFINITE", "volume_m3 must be finite")
    V = float(V)
    if V <= 0.0 or V > MAX_VOLUME_M3:
        return None, _refuse("REFUSED_VOLUME_INVALID", "volume_m3 must be >0 and within bound")
    if "temperature_K" not in protocol or "valid_temperature_range_K" not in protocol:
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "temperature_K and explicit valid_temperature_range_K required")
    T = protocol.get("temperature_K")
    tr = protocol.get("valid_temperature_range_K")
    if not _finite(T):
        return None, _refuse("REFUSED_NONFINITE", "temperature_K must be finite")
    if not isinstance(tr, (list, tuple)) or len(tr) != 2 or not all(_finite(x) for x in tr):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "valid_temperature_range_K must be [min,max] finite")
    Tmin, Tmax = float(tr[0]), float(tr[1])
    if Tmin < 0.0 or Tmin > Tmax or float(T) < Tmin or float(T) > Tmax:
        return None, _refuse("REFUSED_TEMPERATURE_OUT_OF_RANGE", "temperature_K outside explicit valid_temperature_range_K")
    p: dict[str, Any] = {"operation": op, "model": model, "N": N, "V": V, "temperature_K": float(T),
                         "temperature_range_K": [Tmin, Tmax], "explicit_fixture": bool(protocol.get("explicit_fixture", False))}
    if model == "linear":
        chi = protocol.get("chi")
        if not _finite(chi):
            return None, _refuse("REFUSED_NONFINITE", "chi must be finite")
        chi = float(chi)
        if chi <= 0.0 or chi > MAX_CHI:
            return None, _refuse("REFUSED_NEGATIVE_OR_INVALID_PARAMETER", "chi must be >0 and <= max")
        p.update({"chi": chi})
    elif model == "tanh":
        Ms = protocol.get("Ms_A_per_m")
        Hs = protocol.get("Hs_A_per_m")
        if not _finite(Ms):
            return None, _refuse("REFUSED_NONFINITE", "Ms_A_per_m must be finite")
        if not _finite(Hs):
            return None, _refuse("REFUSED_NONFINITE", "Hs_A_per_m must be finite")
        Ms, Hs = float(Ms), float(Hs)
        if Ms <= 0.0 or Hs <= 0.0 or Ms > MAX_ABS_M or Hs > MAX_ABS_H:
            return None, _refuse("REFUSED_NEGATIVE_OR_INVALID_PARAMETER", "Ms and Hs must be >0 within declared bounds")
        chi0 = Ms / Hs
        if not math.isfinite(chi0) or chi0 <= 0.0:
            return None, _refuse("REFUSED_OVERFLOW", "linear susceptibility Ms/Hs nonfinite")
        p.update({"Ms": Ms, "Hs": Hs, "chi0": chi0})
    else:
        weights = protocol.get("play_weights")
        thresholds = protocol.get("play_thresholds_A_per_m")
        if not isinstance(weights, (list, tuple)) or not isinstance(thresholds, (list, tuple)):
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "play_weights and play_thresholds_A_per_m arrays required")
        if len(weights) != len(thresholds) or len(weights) == 0:
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "play weights/thresholds must be same nonempty length")
        if len(weights) > MAX_PLAY_ELEMENTS:
            return None, _refuse("REFUSED_BUDGET_EXCEEDED", "play element count exceeds max")
        W: list[float] = []
        RR: list[float] = []
        for w in weights:
            if not _finite(w):
                return None, _refuse("REFUSED_NONFINITE", "play weights must be finite")
            w = float(w)
            if w <= 0.0 or w > MAX_WEIGHT:
                return None, _refuse("REFUSED_NEGATIVE_OR_INVALID_PARAMETER", "play weights must be >0 within bound")
            W.append(w)
        for rr in thresholds:
            if not _finite(rr):
                return None, _refuse("REFUSED_NONFINITE", "play thresholds must be finite")
            rr = float(rr)
            if rr < 0.0 or rr > MAX_ABS_H:
                return None, _refuse("REFUSED_NEGATIVE_OR_INVALID_PARAMETER", "play thresholds must be >=0 within bound")
            RR.append(rr)
        wsum = sum(W)
        if not math.isfinite(wsum) or wsum <= 0.0:
            return None, _refuse("REFUSED_OVERFLOW", "play weight sum nonfinite")
        p.update({"weights": W, "thresholds": RR, "weight_sum": wsum})
    if op == "reversible_point":
        H = protocol.get("H_applied_A_per_m")
        if not _finite(H):
            return None, _refuse("REFUSED_NONFINITE", "H_applied_A_per_m must be finite")
        H = float(H)
        if abs(H) > MAX_ABS_H:
            return None, _refuse("REFUSED_OVERFLOW", "H_applied exceeds declared bound")
        p["history"] = [H]
    else:
        hist = protocol.get("H_applied_history_A_per_m")
        if not isinstance(hist, (list, tuple)) or len(hist) == 0:
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "H_applied_history_A_per_m must be nonempty list")
        if len(hist) > MAX_HISTORY_KNOTS:
            return None, _refuse("REFUSED_BUDGET_EXCEEDED", "history knots exceed max")
        HH: list[float] = []
        for h in hist:
            if not _finite(h):
                return None, _refuse("REFUSED_NONFINITE", "history fields must be finite")
            h = float(h)
            if abs(h) > MAX_ABS_H:
                return None, _refuse("REFUSED_OVERFLOW", "history field exceeds declared bound")
            HH.append(h)
        p["history"] = HH
    return p, None


def _G_linear(M: float, chi: float) -> float:
    return M * M / (2.0 * chi)


def _G_tanh(M: float, Ms: float, Hs: float, Hint: float) -> float:
    u = M / Ms
    if abs(u) > 1.0 + 1.0e-9:
        raise OverflowError("tanh magnetization outside [-Ms,Ms]")
    if abs(u) < 1.0e-4:
        u2 = u * u
        val = 0.0
        p = u2
        for k in range(0, 9):
            val += p / ((2 * k + 1) * (2 * k + 2))
            p *= u2
    else:
        # stable equivalent of u*atanh(u)+0.5*ln(1-u^2) using H_int:
        # G/(Hs*Ms) = u*(Hint/Hs) - ln(cosh(Hint/Hs))
        x = Hint / Hs
        ax = abs(x)
        log_cosh = ax - math.log(2.0) + math.log1p(math.exp(-2.0 * ax))
        val = u * x - log_cosh
    return Hs * Ms * val


def _solve_linear(chi: float, N: float, Happ: float) -> tuple[float, float, float]:
    M = chi * Happ / (1.0 + N * chi)
    Hint = Happ - N * M
    B = MU0 * (Hint + M)
    return M, Hint, B


def _solve_tanh(N: float, Ms: float, Hs: float, Happ: float) -> tuple[float, float, float]:
    if N == 0.0:
        M = Ms * math.tanh(Happ / Hs)
        Hint = Happ
    else:
        def f(m: float) -> float:
            return m - Ms * math.tanh((Happ - N * m) / Hs)
        lo, hi = -Ms, Ms
        flo, fhi = f(lo), f(hi)
        if not (math.isfinite(flo) and math.isfinite(fhi)) or flo > 0.0 or fhi < 0.0:
            raise RuntimeError("tanh bracket invalid")
        tol = SOLVER_TOL_REL * max(1.0, Ms, abs(Happ))
        for _ in range(SOLVER_MAX_ITER):
            mid = 0.5 * (lo + hi)
            fm = f(mid)
            if not math.isfinite(fm):
                raise OverflowError("tanh solve nonfinite")
            if abs(fm) <= tol or (hi - lo) <= tol:
                lo = hi = mid
                break
            if fm < 0.0:
                lo = mid
            else:
                hi = mid
        else:
            raise RuntimeError("tanh solve not converged")
        M = 0.5 * (lo + hi)
        Hint = Happ - N * M
    B = MU0 * (Hint + M)
    return M, Hint, B


def _reversible_energy(model: str, p: dict[str, Any], M: float, Hint: float) -> dict[str, float]:
    if model == "linear":
        G = _G_linear(M, p["chi"])
        dM_dHint = p["chi"]
    else:
        G = _G_tanh(M, p["Ms"], p["Hs"], Hint)
        ax = abs(Hint / p["Hs"])
        e2 = math.exp(-2.0 * ax)
        sech2 = 4.0 * e2 / ((1.0 + e2) ** 2)
        dM_dHint = (p["Ms"] / p["Hs"]) * sech2
    u_mat_d = MU0 * G
    u_demag_d = 0.5 * MU0 * p["N"] * M * M
    u_tot_d = u_mat_d + u_demag_d
    coenergy_d = MU0 * (Hint * M - G)
    V = p["V"]
    return {
        "material_energy_density_J_per_m3": u_mat_d,
        "demag_energy_density_J_per_m3": u_demag_d,
        "total_stored_energy_density_J_per_m3": u_tot_d,
        "material_coenergy_density_J_per_m3": coenergy_d,
        "material_energy_J": V * u_mat_d,
        "demag_energy_J": V * u_demag_d,
        "total_stored_energy_J": V * u_tot_d,
        "material_coenergy_J": V * coenergy_d,
        "dM_dHint": dM_dHint,
        "differential_relative_permeability": 1.0 + dM_dHint,
    }


def _bound_check(M: float, Hint: float, B: float, energies: dict[str, float]) -> dict[str, Any] | None:
    if not all(math.isfinite(x) for x in (M, Hint, B)):
        return _refuse("REFUSED_OVERFLOW", "material state nonfinite/overflow")
    if abs(M) > MAX_ABS_M or abs(Hint) > MAX_ABS_H or abs(B) > MAX_ABS_B:
        return _refuse("REFUSED_OVERFLOW", "material M/H/B exceeds declared bounds")
    for key in ("material_energy_J", "demag_energy_J", "total_stored_energy_J"):
        if not math.isfinite(energies[key]) or abs(energies[key]) > MAX_ABS_ENERGY_J:
            return _refuse("REFUSED_OVERFLOW", "material energy exceeds declared bound")
    return None


def _simulate_reversible(p: dict[str, Any]) -> dict[str, Any]:
    model, N, V = p["model"], p["N"], p["V"]
    hist = p["history"]
    steps: list[dict[str, Any]] = []
    H_app_prev = 0.0
    M_prev = 0.0
    Hint_prev = 0.0
    en_prev = None
    cum_work = 0.0
    max_res = 0.0
    max_solver_res = 0.0
    for k, H_app in enumerate(hist):
        try:
            if model == "linear":
                M, Hint, B = _solve_linear(p["chi"], N, H_app)
            else:
                M, Hint, B = _solve_tanh(N, p["Ms"], p["Hs"], H_app)
            en = _reversible_energy(model, p, M, Hint)
        except (OverflowError, ValueError, ZeroDivisionError) as exc:
            return _refuse("REFUSED_OVERFLOW", f"reversible energy/solve overflow: {exc}")
        except RuntimeError as exc:
            return _refuse("REFUSED_SOLVER_NOT_CONVERGED", str(exc))
        err = _bound_check(M, Hint, B, en)
        if err:
            return err
        res = abs(Hint + N * M - H_app) / max(1.0, abs(H_app), abs(Hint))
        max_solver_res = max(max_solver_res, res)
        if res > 1.0e-9:
            return _refuse("REFUSED_SOLVER_NOT_CONVERGED", "reversible constitutive residual too large")
        if en_prev is None:
            # path from demagnetized zero state to first knot
            du_mat = en["material_energy_J"]
            du_demag = en["demag_energy_J"]
            du_tot = en["total_stored_energy_J"]
            w_step = du_tot
            q_step = 0.0
        else:
            du_mat = en["material_energy_J"] - en_prev["material_energy_J"]
            du_demag = en["demag_energy_J"] - en_prev["demag_energy_J"]
            du_tot = en["total_stored_energy_J"] - en_prev["total_stored_energy_J"]
            w_step = du_tot
            q_step = 0.0
        residual = w_step - (du_mat + du_demag + q_step)
        scale = max(1.0, abs(w_step), abs(du_mat), abs(du_demag), abs(q_step))
        if abs(residual) > ENERGY_RESIDUAL_ABS_TOL_J + ENERGY_RESIDUAL_SCALE_REL_TOL * scale:
            return _refuse("REFUSED_ENERGY_LEDGER_RESIDUAL", "reversible energy ledger residual exceeded")
        max_res = max(max_res, abs(residual))
        cum_work += w_step
        step = {
            "step": k, "H_applied_A_per_m": H_app, "H_int_A_per_m": Hint, "M_A_per_m": M, "B_T": B,
            "magnetic_moment_Am2": M * V, "polarization_T": MU0 * M,
            "H_demag_A_per_m": N * M,
            "material_energy_J": en["material_energy_J"], "demag_energy_J": en["demag_energy_J"],
            "total_stored_energy_J": en["total_stored_energy_J"], "material_coenergy_J": en["material_coenergy_J"],
            "W_source_J": w_step, "Q_diss_J": q_step, "delta_material_energy_J": du_mat,
            "delta_demag_energy_J": du_demag, "delta_total_stored_energy_J": du_tot,
            "energy_residual_J": residual, "dM_dHint": en["dM_dHint"],
            "differential_relative_permeability": en["differential_relative_permeability"],
            "solver_residual": res,
        }
        steps.append(step)
        en_prev = en
        H_app_prev, M_prev, Hint_prev = H_app, M, Hint
    final_en = en_prev
    assert final_en is not None
    initial_en = {"material_energy_J": 0.0, "demag_energy_J": 0.0, "total_stored_energy_J": 0.0, "material_coenergy_J": MU0 * 0.0}
    delta_mat = final_en["material_energy_J"]
    delta_demag = final_en["demag_energy_J"]
    delta_tot = final_en["total_stored_energy_J"]
    cum_res = cum_work - (delta_mat + delta_demag)
    scale_tot = max(1.0, abs(cum_work), abs(delta_mat), abs(delta_demag))
    if abs(cum_res) > ENERGY_RESIDUAL_ABS_TOL_J + ENERGY_RESIDUAL_SCALE_REL_TOL * scale_tot:
        return _refuse("REFUSED_ENERGY_LEDGER_RESIDUAL", "reversible cumulative ledger residual exceeded")
    last = steps[-1]
    return {
        "status": "OK", "ok": True, "operation": p["operation"], "model": model,
        "N_demag": N, "volume_m3": V, "temperature_K": p["temperature_K"],
        "final_H_applied_A_per_m": last["H_applied_A_per_m"], "final_H_int_A_per_m": last["H_int_A_per_m"],
        "final_M_A_per_m": last["M_A_per_m"], "final_B_T": last["B_T"],
        "final_magnetic_moment_Am2": last["magnetic_moment_Am2"],
        "final_polarization_T": last["polarization_T"], "final_H_demag_A_per_m": last["H_demag_A_per_m"],
        "final_material_energy_J": last["material_energy_J"], "final_demag_energy_J": last["demag_energy_J"],
        "final_total_stored_energy_J": last["total_stored_energy_J"],
        "final_material_coenergy_J": last["material_coenergy_J"],
        "delta_material_energy_J": delta_mat, "delta_demag_energy_J": delta_demag,
        "delta_total_stored_energy_J": delta_tot, "W_source_total_J": cum_work,
        "Q_diss_total_J": 0.0, "energy_residual_J": cum_res,
        "max_step_energy_residual_J": max_res, "max_solver_residual": max_solver_res,
        "compensation_J": 0.0, "hysteresis_loss": 0.0, "steps": steps,
    }


def _stop_value(x: float, y_prev: float, r: float) -> float:
    return min(x + r, max(y_prev, x - r))


def _stop_derivative(x: float, y_prev: float, r: float) -> float:
    if x > y_prev + r or x < y_prev - r:
        return 1.0
    return 0.0


def _solve_hysteresis_x(p: dict[str, Any], y_prev: list[float], H_app: float) -> tuple[float, int]:
    N = p["N"]; weights = p["weights"]; thresholds = p["thresholds"]
    def f(x: float) -> float:
        s = 0.0
        for w, yp, r in zip(weights, y_prev, thresholds):
            s += w * _stop_value(x, yp, r)
        return x + N * s - H_app
    wsum = p["weight_sum"]
    x0 = H_app / (1.0 + N * wsum)
    lo = hi = x0
    step = max(1.0, abs(H_app) * 1e-3, max(thresholds) if thresholds else 1.0)
    flo = f(lo); fhi = f(hi)
    expansions = 0
    while flo > 0.0:
        lo -= step; step *= 2.0; expansions += 1
        flo = f(lo)
        if not math.isfinite(flo) or expansions > 200:
            raise OverflowError("hysteresis lower bracket failed")
    step = max(1.0, abs(H_app) * 1e-3, max(thresholds) if thresholds else 1.0)
    while fhi < 0.0:
        hi += step; step *= 2.0; expansions += 1
        fhi = f(hi)
        if not math.isfinite(fhi) or expansions > 200:
            raise OverflowError("hysteresis upper bracket failed")
    if flo > 0.0 or fhi < 0.0:
        raise RuntimeError("hysteresis bracket invalid")
    tol_x = SOLVER_TOL_REL * max(1.0, abs(H_app), abs(lo), abs(hi), max(thresholds) if thresholds else 1.0)
    tol_f = SOLVER_TOL_REL * max(1.0, abs(H_app), wsum)
    iters = 0
    for it in range(SOLVER_MAX_ITER):
        iters = it + 1
        mid = 0.5 * (lo + hi)
        fm = f(mid)
        if not math.isfinite(fm):
            raise OverflowError("hysteresis solve nonfinite")
        if abs(fm) <= tol_f or (hi - lo) <= tol_x:
            return mid, iters
        if fm < 0.0:
            lo = mid
        else:
            hi = mid
    raise RuntimeError("hysteresis solve not converged")


def _simulate_hysteresis(p: dict[str, Any], initial_y: list[float] | None = None,
                         initial_H_app: float = 0.0) -> dict[str, Any]:
    model = p["model"]; N = p["N"]; V = p["V"]
    weights = p["weights"]; thresholds = p["thresholds"]
    y = [0.0] * len(weights) if initial_y is None else list(initial_y)
    if len(y) != len(weights) or not all(_finite(v) for v in y):
        return _refuse("REFUSED_INVALID_PROTOCOL", "initial play state invalid")
    y0 = list(y)
    M_prev = sum(w * yy for w, yy in zip(weights, y))
    Hint_prev = initial_H_app - N * M_prev
    B_prev = MU0 * (Hint_prev + M_prev)
    u_mat_prev = 0.5 * MU0 * sum(w * yy * yy for w, yy in zip(weights, y))
    u_demag_prev = 0.5 * MU0 * N * M_prev * M_prev
    u_tot_prev = u_mat_prev + u_demag_prev
    cum_work = 0.0; cum_q = 0.0; cum_res = 0.0; max_res = 0.0; max_solver_res = 0.0; max_iters = 0
    steps: list[dict[str, Any]] = []
    H_app_prev = initial_H_app
    for k, H_app in enumerate(p["history"]):
        try:
            x, iters = _solve_hysteresis_x(p, y, H_app)
        except OverflowError as exc:
            return _refuse("REFUSED_OVERFLOW", str(exc))
        except RuntimeError as exc:
            return _refuse("REFUSED_SOLVER_NOT_CONVERGED", str(exc))
        max_iters = max(max_iters, iters)
        y_new = [_stop_value(x, yp, r) for yp, r in zip(y, thresholds)]
        M_new = sum(w * yy for w, yy in zip(weights, y_new))
        Hint_new = x
        B_new = MU0 * (Hint_new + M_new)
        # enforce constitutive relation x + N*M = H_app and bound checks
        res = abs(Hint_new + N * M_new - H_app) / max(1.0, abs(H_app), abs(Hint_new), abs(M_new))
        max_solver_res = max(max_solver_res, res)
        if not all(math.isfinite(v) for v in (x, M_new, Hint_new, B_new)):
            return _refuse("REFUSED_OVERFLOW", "hysteresis state nonfinite/overflow")
        if res > 1.0e-8:
            return _refuse("REFUSED_SOLVER_NOT_CONVERGED", "hysteresis implicit residual too large")
        if abs(M_new) > MAX_ABS_M or abs(Hint_new) > MAX_ABS_H or abs(B_new) > MAX_ABS_B:
            return _refuse("REFUSED_OVERFLOW", "hysteresis M/H/B exceeds declared bounds")
        dy = [yn - yo for yn, yo in zip(y_new, y)]
        q_dens = MU0 * sum(w * r * abs(d) for w, r, d in zip(weights, thresholds, dy))
        u_mat_new = 0.5 * MU0 * sum(w * yy * yy for w, yy in zip(weights, y_new))
        u_demag_new = 0.5 * MU0 * N * M_new * M_new
        u_tot_new = u_mat_new + u_demag_new
        w_mat_dens = MU0 * sum(w * (0.5 * (yn * yn - yo * yo) + r * abs(d)) for w, yn, yo, r, d in zip(weights, y_new, y, thresholds, dy))
        w_src_dens = w_mat_dens + 0.5 * MU0 * N * (M_new * M_new - M_prev * M_prev)
        q_J = V * q_dens
        w_src_J = V * w_src_dens
        d_mat_J = V * (u_mat_new - u_mat_prev)
        d_demag_J = V * (u_demag_new - u_demag_prev)
        d_tot_J = d_mat_J + d_demag_J
        residual = w_src_J - (d_mat_J + d_demag_J + q_J)
        scale = max(1.0, abs(w_src_J), abs(d_mat_J), abs(d_demag_J), abs(q_J))
        if q_J < 0.0:
            # analytical diss identity must be >=0; no silent clamp
            return _refuse("REFUSED_ENERGY_LEDGER_RESIDUAL", "negative dissipative increment")
        if abs(residual) > ENERGY_RESIDUAL_ABS_TOL_J + ENERGY_RESIDUAL_SCALE_REL_TOL * scale:
            return _refuse("REFUSED_ENERGY_LEDGER_RESIDUAL", "hysteresis energy ledger residual exceeded")
        max_res = max(max_res, abs(residual))
        cum_work += w_src_J; cum_q += q_J; cum_res += residual
        for val in (u_mat_new, u_demag_new, u_tot_new, cum_work, cum_q):
            if abs(val * V) > MAX_ABS_ENERGY_J and val == val:  # density*V magnitude guard below uses totals
                pass
        for total_val in (V * u_mat_new, V * u_demag_new, V * u_tot_new, cum_work, cum_q):
            if not math.isfinite(total_val) or abs(total_val) > MAX_ABS_ENERGY_J:
                return _refuse("REFUSED_OVERFLOW", "hysteresis cumulative/stored energy exceeds bound")
        hint_dB_dens = MU0 * (0.5 * (Hint_new * Hint_new - Hint_prev * Hint_prev) + sum(
            w * (0.5 * (yn * yn - yo * yo) + r * abs(d)) for w, yn, yo, r, d in zip(weights, y_new, y, thresholds, dy)))
        hint_dB_J = V * hint_dB_dens
        steps.append({
            "step": k, "H_applied_A_per_m": H_app, "H_int_A_per_m": Hint_new,
            "M_A_per_m": M_new, "B_T": B_new, "magnetic_moment_Am2": M_new * V,
            "polarization_T": MU0 * M_new, "H_demag_A_per_m": N * M_new,
            "material_energy_J": V * u_mat_new, "demag_energy_J": V * u_demag_new,
            "total_stored_energy_J": V * u_tot_new,
            "delta_material_energy_J": d_mat_J, "delta_demag_energy_J": d_demag_J,
            "delta_total_stored_energy_J": d_tot_J, "W_source_J": w_src_J, "Q_diss_J": q_J,
            "energy_residual_J": residual, "integral_Hint_dB_J": hint_dB_J,
            "max_play_delta_A_per_m": max(abs(d) for d in dy) if dy else 0.0,
            "play_states_after_A_per_m": list(y_new), "solver_iterations": iters,
        })
        y = y_new; M_prev = M_new; Hint_prev = Hint_new; B_prev = B_new
        u_mat_prev = u_mat_new; u_demag_prev = u_demag_new; u_tot_prev = u_tot_new
        H_app_prev = H_app
    final_state = {
        "y": y, "H_applied": H_app_prev, "H_int": Hint_prev, "M": M_prev, "B": B_prev,
        "material_energy_J": V * u_mat_prev, "demag_energy_J": V * u_demag_prev,
        "total_stored_energy_J": V * u_tot_prev,
    }
    return {
        "status": "OK", "ok": True, "operation": p["operation"], "model": "play",
        "N_demag": N, "volume_m3": V, "temperature_K": p["temperature_K"],
        "initial_play_states_A_per_m": y0, "initial_H_applied_A_per_m": initial_H_app,
        "final_H_applied_A_per_m": final_state["H_applied"], "final_H_int_A_per_m": final_state["H_int"],
        "final_M_A_per_m": final_state["M"], "final_B_T": final_state["B"],
        "final_magnetic_moment_Am2": final_state["M"] * V,
        "final_polarization_T": MU0 * final_state["M"],
        "final_H_demag_A_per_m": N * final_state["M"],
        "final_play_states_A_per_m": final_state["y"],
        "final_material_energy_J": final_state["material_energy_J"],
        "final_demag_energy_J": final_state["demag_energy_J"],
        "final_total_stored_energy_J": final_state["total_stored_energy_J"],
        "initial_material_energy_J": V * 0.5 * MU0 * sum(w * yy * yy for w, yy in zip(weights, y0)),
        "initial_demag_energy_J": V * 0.5 * MU0 * N * (sum(w * yy for w, yy in zip(weights, y0))) ** 2,
        "delta_material_energy_J": V * (u_mat_prev - 0.5 * MU0 * sum(w * yy * yy for w, yy in zip(weights, y0))),
        "delta_demag_energy_J": V * (u_demag_prev - 0.5 * MU0 * N * (sum(w * yy for w, yy in zip(weights, y0))) ** 2),
        "delta_total_stored_energy_J": V * (u_tot_prev - (0.5 * MU0 * sum(w * yy * yy for w, yy in zip(weights, y0)) + 0.5 * MU0 * N * (sum(w * yy for w, yy in zip(weights, y0))) ** 2)),
        "W_source_total_J": cum_work, "Q_diss_total_J": cum_q,
        "energy_residual_J": cum_res, "max_step_energy_residual_J": max_res,
        "max_solver_residual": max_solver_res, "max_solver_iterations": max_iters,
        "compensation_J": 0.0, "steps": steps,
        "internal_state": final_state,
    }


def simulate_magnetic_material(protocol: dict[str, Any]) -> dict[str, Any]:
    p, err = _validate_common(protocol)
    if err:
        return err
    assert p is not None
    if p["operation"] in ("reversible_point", "reversible_history"):
        return _simulate_reversible(p)
    return _simulate_hysteresis(p)


def temperature_capability() -> dict[str, Any]:
    return {
        "status": "FIXED_T_EXPLICIT_PARAMETER_RANGE_ONLY",
        "fixed_t_minimum_mandatory": True,
        "temperature_dependent_parameters": "NOT_MODELED",
        "curie_behavior": "NOT_MODELED",
        "magnetocaloric_effect": "NOT_MODELED",
        "no_abrupt_M_reset_with_lost_energy": True,
        "valid_range": "explicit valid_temperature_range_K supplied per fixture; outside typed REFUSED_TEMPERATURE_OUT_OF_RANGE",
        "catalog_curie_guess": "REFUSED_CATALOG_MAGNETIC_PROPERTY_UNKNOWN",
    }


def hysteresis_model_scout() -> dict[str, Any]:
    return {
        "selected": "PASSIVE_PLAY_STOP_ENSEMBLE",
        "candidates": [
            {"name": "passive Prandtl-Ishlinskii stop/play ensemble", "status": "SELECTED_AND_VERIFIED",
             "reason": "positive weights/thresholds give explicit stored energy 0.5 mu0 sum w y^2 and nonnegative dissipation mu0 sum w r |dy|; exact demag implicit monotone solve; zero-loss limit r=0; no fitted curve, no external dependency"},
            {"name": "Jiles-Atherton", "status": "NOT_ADOPTED", "reason": "requires fitted parameters/differential equations and passivity/energy proof in bounded solver; not needed for bounded passive scalar gate"},
            {"name": "Preisach distribution fitting", "status": "NOT_ADOPTED", "reason": "needs fitted density/identification data and passivity proof; stop/play ensemble is simpler independently verifiable"},
        ],
        "references_researched_only": [
            "https://www.mdpi.com/1996-1073/16/9/3908",
            "https://www.sciencedirect.com/science/article/pii/0304885386900661",
        ],
        "no_source_copied": True,
        "no_new_dependency": True,
    }


class MagneticHysteresisState:
    """Python-only stateful hysteresis orchestration with revisions, replay and staged thermal heat."""

    def __init__(self, thermal_sink: Any, N_demag: float, volume_m3: float,
                 play_weights: list[float], play_thresholds_A_per_m: list[float],
                 temperature_K: float, valid_temperature_range_K: list[float]) -> None:
        cfg = {
            "operation": "hysteresis_history", "model": "play",
            "N_demag": N_demag, "volume_m3": volume_m3,
            "play_weights": play_weights, "play_thresholds_A_per_m": play_thresholds_A_per_m,
            "temperature_K": temperature_K, "valid_temperature_range_K": valid_temperature_range_K,
            "explicit_fixture": True, "H_applied_history_A_per_m": [0.0],
        }
        p, err = _validate_common(cfg)
        if err:
            raise ValueError(f"{err['status']}: {err.get('reason', 'invalid state config')}")
        assert p is not None
        self.params = p
        self.thermal_sink = copy.deepcopy(thermal_sink)
        self.y = [0.0] * len(p["weights"])
        self.H_applied = 0.0
        self.H_int = 0.0
        self.M = 0.0
        self.B = 0.0
        self.revision = 1
        self.journal: dict[str, dict[str, Any]] = {}
        self.cumulative_ledger = {
            "W_source_total_J": 0.0, "Q_diss_total_J": 0.0, "delta_material_energy_J": 0.0,
            "delta_demag_energy_J": 0.0, "delta_total_stored_energy_J": 0.0,
            "energy_residual_J": 0.0, "thermal_update_count": 0, "compensation_J": 0.0,
        }

    def state_dict(self) -> dict[str, Any]:
        return {
            "revision": self.revision, "play_states_A_per_m": list(self.y),
            "H_applied_A_per_m": self.H_applied, "H_int_A_per_m": self.H_int,
            "M_A_per_m": self.M, "B_T": self.B,
            "cumulative_ledger": copy.deepcopy(self.cumulative_ledger),
            "thermal_sink": self.thermal_sink.state_dict(), "journal_ids": sorted(self.journal.keys()),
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
        full.update({
            "operation": "hysteresis_history", "model": "play",
            "N_demag": self.params["N"], "volume_m3": self.params["V"],
            "play_weights": list(self.params["weights"]), "play_thresholds_A_per_m": list(self.params["thresholds"]),
            "temperature_K": self.params["temperature_K"],
            "valid_temperature_range_K": list(self.params["temperature_range_K"]),
            "explicit_fixture": True, "material_id": None, "use_catalog_properties": False,
        })
        p, err = _validate_common(full)
        if err:
            return err
        assert p is not None
        res = _simulate_hysteresis(p, initial_y=self.y, initial_H_app=self.H_applied)
        if not res.get("ok"):
            return res
        Q = float(res["Q_diss_total_J"])
        thermal_before = self.thermal_sink.state_dict()
        candidate = copy.deepcopy(self.thermal_sink)
        thermal_detail = None
        thermal_update_count = 0
        if Q > 0.0:
            heat = candidate.apply_heat(Q)
            if not heat.get("ok"):
                return _refuse("REFUSED_THERMAL_SINK_FAILURE",
                               f"{heat.get('status')}: {heat.get('reason', 'thermal sink rejected heat')}")
            thermal_update_count = 1
            thermal_detail = heat
        thermal_after = candidate.state_dict()
        thermal_delta = float(candidate.internal_energy_J) - float(thermal_before.get("internal_energy_J", candidate.internal_energy_J))
        # commit atomically
        self.thermal_sink = candidate
        fs = res["internal_state"]
        self.y = list(fs["y"]); self.H_applied = fs["H_applied"]; self.H_int = fs["H_int"]
        self.M = fs["M"]; self.B = fs["B"]
        self.revision += 1
        cum = self.cumulative_ledger
        for key in ("W_source_total_J", "Q_diss_total_J", "delta_material_energy_J",
                    "delta_demag_energy_J", "delta_total_stored_energy_J", "energy_residual_J"):
            cum[key] += res[key]
        cum["thermal_update_count"] += thermal_update_count
        out = copy.deepcopy(res)
        out.update({
            "idempotent_replay": False, "request_id": request_id,
            "state_revision_before": self.revision - 1, "state_revision_after": self.revision,
            "thermal_update_count": thermal_update_count,
            "thermal_state_before": thermal_before, "thermal_state_after": thermal_after,
            "thermal_transfer_detail": thermal_detail,
            "thermal_heat_applied_J": Q,
            "thermal_balance_residual_J": Q - thermal_delta if thermal_update_count else 0.0,
            "cumulative_ledger": copy.deepcopy(self.cumulative_ledger),
            "compensation_J": 0.0,
        })
        self.journal[request_id] = {"payload": payload, "payload_signature": sig, "result": copy.deepcopy(out)}
        return out
