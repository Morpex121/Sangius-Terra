"""SPF-EM-INDUCTION-REFERENCE-1 standalone Python reference.

Scope: lumped linear quasistatic magnetic circuits with SPD inductance matrix L(t),
diagonal passive resistance R>=0, prescribed external flux linkage lambda_ext(t),
terminal voltage v; implicit flux-linkage trapezoidal integrator; energy ledger;
state revision/idempotency/replay and staged Joule heat to existing thermal sinks.
No spatial Maxwell solver, no free mechanical dynamics (E2), no material inference.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
from typing import Any

MAX_COILS_DEFAULT = 16
MAX_STEPS_DEFAULT = 10000
DT_MIN_S = 1.0e-9
DT_MAX_S = 1.0e6
MIN_INDUCTANCE_H = 1.0e-12
MAX_ABS_INDUCTANCE_H = 1.0e6
MAX_ABS_RESISTANCE_OHM = 1.0e12
MAX_ABS_VOLTAGE_V = 1.0e9
MAX_ABS_FLUX_WB = 1.0e9
MAX_ABS_CURRENT_A = 1.0e9
MAX_ABS_ENERGY_J = 1.0e12
SYMMETRY_ABS_TOL_REL = 1.0e-12
INDEFINITE_EIGEN_REL_TOL = 1.0e-12
SINGULAR_EIGEN_REL_TOL = 1.0e-12
NEAR_SINGULAR_RELATIVE_EIG_MIN = 1.0e-10
MAX_CONDITION_NUMBER = 1.0e9
STEP_MATRIX_PIVOT_REL_TOL = 1.0e-12
SOLVER_RESIDUAL_REL_TOL = 1.0e-9
ENERGY_RESIDUAL_ABS_TOL_J = 1.0e-9
ENERGY_RESIDUAL_SCALE_REL_TOL = 1.0e-9
SPEC_PATH_REL = "Data/Reference/spf_em_induction_reference_spec.json"


def _refuse(code: str, reason: str) -> dict[str, Any]:
    return {"status": code, "ok": False, "reason": reason}


def _finite(x: Any) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(float(x))


def _vec(v: Any, n: int, label: str) -> tuple[list[float] | None, str | None]:
    if not isinstance(v, (list, tuple)) or len(v) != n:
        return None, f"{label} must be length {n}"
    if not all(_finite(x) for x in v):
        return None, f"{label} must be finite"
    return [float(x) for x in v], None


def _mat(v: Any, n: int, label: str) -> tuple[list[list[float]] | None, str | None]:
    if not isinstance(v, (list, tuple)) or len(v) != n:
        return None, f"{label} must be {n}x{n}"
    rows: list[list[float]] = []
    for r in v:
        if not isinstance(r, (list, tuple)) or len(r) != n:
            return None, f"{label} must be {n}x{n}"
        if not all(_finite(x) for x in r):
            return None, f"{label} must be finite"
        rows.append([float(x) for x in r])
    return rows, None


def _dot(a: list[float], b: list[float]) -> float:
    return sum(x * y for x, y in zip(a, b))


def _mat_vec(A: list[list[float]], x: list[float]) -> list[float]:
    return [sum(A[i][j] * x[j] for j in range(len(x))) for i in range(len(x))]


def _mat_sub(A: list[list[float]], B: list[list[float]]) -> list[list[float]]:
    return [[A[i][j] - B[i][j] for j in range(len(A))] for i in range(len(A))]


def _mat_add(A: list[list[float]], B: list[list[float]]) -> list[list[float]]:
    return [[A[i][j] + B[i][j] for j in range(len(A))] for i in range(len(A))]


def _mat_scale(A: list[list[float]], s: float) -> list[list[float]]:
    return [[A[i][j] * s for j in range(len(A))] for i in range(len(A))]


def _mat_diag_add(A: list[list[float]], d: list[float]) -> list[list[float]]:
    return [[A[i][j] + (d[i] if i == j else 0.0) for j in range(len(A))] for i in range(len(A))]


def symmetric_eigenvalues(A: list[list[float]], max_sweeps: int = 100) -> list[float]:
    """Jacobi eigenvalues of a real symmetric matrix, sorted descending."""
    n = len(A)
    M = [row[:] for row in A]
    scale = max((abs(M[i][j]) for i in range(n) for j in range(n)), default=0.0)
    if scale == 0.0:
        return [0.0] * n
    for _ in range(max_sweeps):
        # Find largest off-diagonal element.
        p, q, max_off = 0, 1, 0.0
        for i in range(n):
            for j in range(i + 1, n):
                if abs(M[i][j]) > max_off:
                    max_off, p, q = abs(M[i][j]), i, j
        if n == 1 or max_off <= 1.0e-15 * scale:
            break
        app, aqq, apq = M[p][p], M[q][q], M[p][q]
        if not all(math.isfinite(x) for x in (app, aqq, apq)):
            return [float("nan")] * n
        tau = (aqq - app) / (2.0 * apq)
        t = (1.0 if tau >= 0.0 else -1.0) / (abs(tau) + math.sqrt(1.0 + tau * tau)) if tau != 0.0 else 1.0
        c = 1.0 / math.sqrt(1.0 + t * t)
        s = t * c
        for k in range(n):
            if k != p and k != q:
                mkp, mkq = M[k][p], M[k][q]
                M[k][p] = M[p][k] = c * mkp - s * mkq
                M[k][q] = M[q][k] = s * mkp + c * mkq
        M[p][p] = c * c * app - 2.0 * s * c * apq + s * s * aqq
        M[q][q] = s * s * app + 2.0 * s * c * apq + c * c * aqq
        M[p][q] = M[q][p] = 0.0
        if not all(math.isfinite(M[i][i]) for i in range(n)):
            return [float("nan")] * n
    return sorted([M[i][i] for i in range(n)], reverse=True)


def validate_inductance_matrix(
    L: Any,
    *,
    max_coils: int = MAX_COILS_DEFAULT,
    min_eigen_relative: float = NEAR_SINGULAR_RELATIVE_EIG_MIN,
    max_condition: float = MAX_CONDITION_NUMBER,
) -> dict[str, Any]:
    if not isinstance(L, (list, tuple)) or len(L) == 0:
        return _refuse("REFUSED_INVALID_PROTOCOL", "inductance matrix must be nonempty square matrix")
    n = len(L)
    if n > max_coils:
        return _refuse("REFUSED_BUDGET_EXCEEDED", "coil count exceeds max_coils")
    A, err = _mat(L, n, "L")
    if err or A is None:
        return _refuse("REFUSED_NONFINITE" if (err and "finite" in err) else "REFUSED_INVALID_PROTOCOL",
                       err or "invalid matrix shape")
    if not all(math.isfinite(x) for row in A for x in row):
        return _refuse("REFUSED_NONFINITE", "inductance matrix entries must be finite")
    max_abs = max(abs(x) for row in A for x in row)
    if max_abs > MAX_ABS_INDUCTANCE_H:
        return _refuse("REFUSED_NUMERIC_DOMAIN", "inductance entry exceeds declared max_abs_inductance_H")
    sym_tol = SYMMETRY_ABS_TOL_REL * max(1.0, max_abs)
    for i in range(n):
        for j in range(i + 1, n):
            if abs(A[i][j] - A[j][i]) > sym_tol:
                return _refuse("REFUSED_NONSYMMETRIC_INDUCTANCE", "inductance matrix is not symmetric")
    eigs = symmetric_eigenvalues(A)
    if not all(math.isfinite(x) for x in eigs):
        return _refuse("REFUSED_OVERFLOW", "eigenvalue computation overflowed")
    max_eig = max(abs(x) for x in eigs)
    min_eig = min(eigs)
    scale_eig = max(1.0, max_eig)
    if min_eig < -INDEFINITE_EIGEN_REL_TOL * scale_eig:
        return _refuse("REFUSED_INDEFINITE_INDUCTANCE", "inductance matrix has a negative eigenvalue")
    if min_eig <= SINGULAR_EIGEN_REL_TOL * scale_eig:
        return _refuse("REFUSED_SINGULAR_INDUCTANCE", "inductance matrix is positive semidefinite/singular")
    if min_eig / max_eig <= min_eigen_relative:
        return _refuse("REFUSED_NEAR_SINGULAR_INDUCTANCE", "inductance matrix is near-singular for bounded time stepping")
    cond = max_eig / min_eig
    if cond > max_condition:
        return _refuse("REFUSED_ILL_CONDITIONED_INDUCTANCE", "inductance matrix condition number exceeds limit")
    return {
        "status": "OK", "ok": True, "n": n, "eigenvalues": eigs,
        "min_eigenvalue": min_eig, "max_eigenvalue": max_eig, "condition_number": cond,
        "symmetric": True, "spd": True, "symmetry_tol": sym_tol,
        "pairwise_only_psd_check": False,
    }


def _solve_linear(A: list[list[float]], b: list[float], pivot_tol_rel: float = STEP_MATRIX_PIVOT_REL_TOL) -> tuple[list[float] | None, float, str | None]:
    n = len(b)
    M = [A[i][:] + [b[i]] for i in range(n)]
    max_a = max((abs(A[i][j]) for i in range(n) for j in range(n)), default=0.0)
    pivot_tol = pivot_tol_rel * max(1.0, max_a)
    max_rhs = max((abs(x) for x in b), default=0.0)
    for col in range(n):
        piv = max(range(col, n), key=lambda r: abs(M[r][col]))
        best = abs(M[piv][col])
        if best <= pivot_tol:
            return None, 0.0, "REFUSED_SINGULAR_STEP_MATRIX"
        if piv != col:
            M[col], M[piv] = M[piv], M[col]
        pv = M[col][col]
        for r in range(col + 1, n):
            factor = M[r][col] / pv
            if factor == 0.0:
                continue
            for c in range(col, n + 1):
                M[r][c] -= factor * M[col][c]
    x = [0.0] * n
    for r in range(n - 1, -1, -1):
        s = M[r][n] - sum(M[r][c] * x[c] for c in range(r + 1, n))
        x[r] = s / M[r][r]
        if not math.isfinite(x[r]):
            return None, 0.0, "REFUSED_OVERFLOW"
    residual = 0.0
    for r in range(n):
        s = sum(A[r][c] * x[c] for c in range(n))
        residual = max(residual, abs(s - b[r]))
    scale = max(1.0, max_rhs, max_a * max((abs(v) for v in x), default=0.0))
    if residual > SOLVER_RESIDUAL_REL_TOL * scale:
        return None, residual, "REFUSED_NUMERICAL_RESIDUAL"
    return x, residual, None


def _validate_protocol(protocol: Any) -> tuple[dict[str, Any] | None, dict[str, Any] | None]:
    if not isinstance(protocol, dict):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "protocol must be object")
    # Coil count from L0 or i0; require consistent.
    L0_raw = protocol.get("L0")
    if isinstance(L0_raw, (list, tuple)) and len(L0_raw) > 0:
        n = len(L0_raw)
    else:
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "L0 matrix required")
    if n > MAX_COILS_DEFAULT:
        return None, _refuse("REFUSED_BUDGET_EXCEEDED", "coil count exceeds max_coils")
    steps = protocol.get("steps", 1)
    if not isinstance(steps, int) or isinstance(steps, bool) or steps < 1 or steps > MAX_STEPS_DEFAULT:
        return None, _refuse("REFUSED_BUDGET_EXCEEDED", "steps must be integer in [1, max_steps]")
    dt = protocol.get("dt_s")
    if not _finite(dt):
        return None, _refuse("REFUSED_NONFINITE", "dt_s must be finite")
    if dt < DT_MIN_S or dt > DT_MAX_S:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "dt_s outside declared range")
    t0 = protocol.get("t0_s", 0.0)
    if not _finite(t0):
        return None, _refuse("REFUSED_NONFINITE", "t0_s must be finite")
    Lval = validate_inductance_matrix(L0_raw)
    if not Lval.get("ok"):
        return None, Lval
    L0 = [[float(x) for x in row] for row in L0_raw]
    dLdt_raw = protocol.get("dLdt", [[0.0] * n for _ in range(n)])
    dLdt, derr = _mat(dLdt_raw, n, "dLdt")
    if derr or dLdt is None:
        return None, _refuse("REFUSED_NONFINITE" if (derr and "finite" in derr) else "REFUSED_INVALID_PROTOCOL",
                             derr or "invalid dLdt")
    if not all(math.isfinite(x) for row in dLdt for x in row):
        return None, _refuse("REFUSED_NONFINITE", "dLdt must be finite")
    max_dl = max((abs(x) for row in dLdt for x in row), default=0.0)
    if max_dl > MAX_ABS_INDUCTANCE_H:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "dLdt entry exceeds declared bound")
    sym_tol_dl = SYMMETRY_ABS_TOL_REL * max(1.0, max_dl)
    for i in range(n):
        for j in range(i + 1, n):
            if abs(dLdt[i][j] - dLdt[j][i]) > sym_tol_dl:
                return None, _refuse("REFUSED_NONSYMMETRIC_INDUCTANCE", "dLdt matrix is not symmetric")
    if max_dl > 0.0:
        T_end = float(steps) * float(dt)
        L_end = _mat_add(L0, _mat_scale(dLdt, T_end))
        end_check = validate_inductance_matrix(L_end)
        if not end_check.get("ok"):
            return None, end_check
    R_diag, rerr = _vec(protocol.get("R_diag"), n, "R_diag")
    if rerr or R_diag is None:
        return None, _refuse("REFUSED_NONFINITE" if (rerr and "finite" in rerr) else "REFUSED_INVALID_PROTOCOL",
                             rerr or "invalid R_diag")
    if any(r < 0.0 for r in R_diag):
        return None, _refuse("REFUSED_NEGATIVE_RESISTANCE", "R_diag entries must be >= 0")
    if any(r > MAX_ABS_RESISTANCE_OHM for r in R_diag):
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "R_diag exceeds declared max")
    i0, ierr = _vec(protocol.get("i0"), n, "i0")
    if ierr or i0 is None:
        return None, _refuse("REFUSED_NONFINITE" if (ierr and "finite" in ierr) else "REFUSED_INVALID_PROTOCOL",
                             ierr or "invalid i0")
    if any(abs(x) > MAX_ABS_CURRENT_A for x in i0):
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "initial current exceeds declared bound")
    v_const, verr = _vec(protocol.get("v_const", [0.0] * n), n, "v_const")
    if verr or v_const is None:
        return None, _refuse("REFUSED_NONFINITE" if (verr and "finite" in verr) else "REFUSED_INVALID_PROTOCOL",
                             verr or "invalid v_const")
    if any(abs(x) > MAX_ABS_VOLTAGE_V for x in v_const):
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "voltage exceeds declared bound")
    lam0, lerr = _vec(protocol.get("lambda0", [0.0] * n), n, "lambda0")
    if lerr or lam0 is None:
        return None, _refuse("REFUSED_NONFINITE" if (lerr and "finite" in lerr) else "REFUSED_INVALID_PROTOCOL",
                             lerr or "invalid lambda0")
    if any(abs(x) > MAX_ABS_FLUX_WB for x in lam0):
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "lambda0 exceeds declared bound")
    lambda_mode = protocol.get("lambda_mode", "constant")
    if lambda_mode not in ("constant", "ramp", "sinusoid"):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "lambda_mode must be constant/ramp/sinusoid")
    lambda_rate = [0.0] * n
    lambda_amp = [0.0] * n
    lambda_omega = 0.0
    lambda_phase = [0.0] * n
    if lambda_mode == "ramp":
        lambda_rate, rerr = _vec(protocol.get("lambda_rate", [0.0] * n), n, "lambda_rate")
        if rerr or lambda_rate is None:
            return None, _refuse("REFUSED_NONFINITE" if (rerr and "finite" in rerr) else "REFUSED_INVALID_PROTOCOL",
                                 rerr or "invalid lambda_rate")
        if any(not math.isfinite(x) or abs(x) > MAX_ABS_FLUX_WB for x in lambda_rate):
            return None, _refuse("REFUSED_NONFINITE" if any(not math.isfinite(x) for x in lambda_rate) else "REFUSED_NUMERIC_DOMAIN",
                                 "lambda_rate invalid/out of bound")
    elif lambda_mode == "sinusoid":
        lambda_amp, aerr = _vec(protocol.get("lambda_amp"), n, "lambda_amp")
        if aerr or lambda_amp is None:
            return None, _refuse("REFUSED_NONFINITE" if (aerr and "finite" in aerr) else "REFUSED_INVALID_PROTOCOL",
                                 aerr or "invalid lambda_amp")
        lambda_omega = protocol.get("lambda_omega_rad_s", 0.0)
        if not _finite(lambda_omega):
            return None, _refuse("REFUSED_NONFINITE", "lambda_omega_rad_s must be finite")
        lambda_phase, pherr = _vec(protocol.get("lambda_phase", [0.0] * n), n, "lambda_phase")
        if pherr or lambda_phase is None:
            return None, _refuse("REFUSED_NONFINITE" if (pherr and "finite" in pherr) else "REFUSED_INVALID_PROTOCOL",
                                 pherr or "invalid lambda_phase")
        if any(abs(x) > MAX_ABS_FLUX_WB for x in lambda_amp) or any(not _finite(x) for x in lambda_phase):
            return None, _refuse("REFUSED_NUMERIC_DOMAIN" if any(abs(x) > MAX_ABS_FLUX_WB for x in lambda_amp) else "REFUSED_NONFINITE",
                                 "sinusoid amplitude/phase invalid")
    origin = protocol.get("lambda_origin", "EXTERNAL_TIME_FIELD")
    if origin not in ("EXTERNAL_TIME_FIELD", "PRESCRIBED_MOTION"):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "lambda_origin must be EXTERNAL_TIME_FIELD/PRESCRIBED_MOTION")
    return {
        "n": n, "steps": steps, "dt_s": float(dt), "t0_s": float(t0), "L0": L0, "dLdt": dLdt,
        "R_diag": R_diag, "i0": i0, "v_const": v_const, "lambda0": lam0,
        "lambda_mode": lambda_mode, "lambda_rate": lambda_rate, "lambda_amp": lambda_amp,
        "lambda_omega_rad_s": float(lambda_omega), "lambda_phase": lambda_phase,
        "lambda_origin": origin,
    }, None


def _lambda_at(p: dict[str, Any], tau: float) -> list[float]:
    n = p["n"]
    if p["lambda_mode"] == "constant":
        return list(p["lambda0"])
    if p["lambda_mode"] == "ramp":
        return [p["lambda0"][i] + p["lambda_rate"][i] * tau for i in range(n)]
    omega = p["lambda_omega_rad_s"]
    return [p["lambda0"][i] + p["lambda_amp"][i] * math.sin(omega * tau + p["lambda_phase"][i]) for i in range(n)]


def _eval_lambda_rate_analytic(p: dict[str, Any], tau: float) -> list[float]:
    n = p["n"]
    if p["lambda_mode"] == "constant":
        return [0.0] * n
    if p["lambda_mode"] == "ramp":
        return list(p["lambda_rate"])
    omega = p["lambda_omega_rad_s"]
    return [p["lambda_amp"][i] * omega * math.cos(omega * tau + p["lambda_phase"][i]) for i in range(n)]


def simulate_induction(protocol: dict[str, Any]) -> dict[str, Any]:
    p, err = _validate_protocol(protocol)
    if err:
        return err
    assert p is not None
    n, dt, steps = p["n"], p["dt_s"], p["steps"]
    L0, dLdt, R = p["L0"], p["dLdt"], p["R_diag"]
    i = list(p["i0"])
    tau = p["t0_s"]
    t_start = tau
    Wmag_prev = 0.5 * _dot(i, _mat_vec(L0, i))
    if not math.isfinite(Wmag_prev) or Wmag_prev > MAX_ABS_ENERGY_J:
        return _refuse("REFUSED_OVERFLOW", "initial magnetic energy overflow/out of bound")
    cum_Q = 0.0
    cum_Wport = 0.0
    cum_Wext = 0.0
    cum_Wmech = 0.0
    cum_dWmag = 0.0
    max_solver_res = 0.0
    max_step_res = 0.0
    step_records: list[dict[str, Any]] = []
    for k in range(steps):
        L_n = _mat_add(L0, _mat_scale(dLdt, tau - p["t0_s"]))
        L_np1 = _mat_add(L0, _mat_scale(dLdt, tau - p["t0_s"] + dt))
        lam_n = _lambda_at(p, tau - p["t0_s"])
        lam_np1 = _lambda_at(p, tau - p["t0_s"] + dt)
        if not (all(math.isfinite(x) for row in L_np1 for x in row)
                and all(math.isfinite(x) for x in lam_np1)):
            return _refuse("REFUSED_OVERFLOW", "step waveform evaluation overflowed")
        Rdt2 = [0.5 * dt * r for r in R]
        A = _mat_diag_add(L_np1, Rdt2)
        b = _mat_vec(_mat_diag_add(L_n, [-x for x in Rdt2]), i)
        b = [b[j] + dt * p["v_const"][j] - (lam_np1[j] - lam_n[j]) for j in range(n)]
        i_new, sres, serr = _solve_linear(A, b)
        if serr or i_new is None:
            return _refuse(serr or "REFUSED_SINGULAR_STEP_MATRIX", "step matrix solve failed")
        max_solver_res = max(max_solver_res, sres)
        if not all(math.isfinite(x) for x in i_new) or any(abs(x) > MAX_ABS_CURRENT_A for x in i_new):
            return _refuse("REFUSED_OVERFLOW", "current overflowed declared bound")
        avg_i = [0.5 * (i[j] + i_new[j]) for j in range(n)]
        Wmag_new = 0.5 * _dot(i_new, _mat_vec(L_np1, i_new))
        if not math.isfinite(Wmag_new) or abs(Wmag_new) > MAX_ABS_ENERGY_J:
            return _refuse("REFUSED_OVERFLOW", "magnetic energy overflow/out of bound")
        dWmag = Wmag_new - Wmag_prev
        Q_step = dt * sum(R[j] * avg_i[j] * avg_i[j] for j in range(n))
        W_port = dt * _dot(p["v_const"], avg_i)
        Ldam = _mat_sub(L_np1, L_n)
        # i_new^T (L_{n+1}-L_n) i_n term
        Lterm = 0.5 * sum(i_new[a] * Ldam[a][b] * i[b] for a in range(n) for b in range(n))
        dlam = [lam_np1[j] - lam_n[j] for j in range(n)]
        if p["lambda_origin"] == "EXTERNAL_TIME_FIELD":
            W_ext = -_dot(dlam, avg_i)
            W_mech = Lterm
        else:
            W_ext = 0.0
            W_mech = Lterm + _dot(dlam, avg_i)
        residual = W_port + W_ext - dWmag - Q_step - W_mech
        scale = max(1.0, abs(W_port), abs(W_ext), abs(dWmag), abs(Q_step), abs(W_mech))
        res_tol = ENERGY_RESIDUAL_ABS_TOL_J + ENERGY_RESIDUAL_SCALE_REL_TOL * scale
        if not all(math.isfinite(x) for x in (Q_step, W_port, W_ext, W_mech, residual, dWmag)):
            return _refuse("REFUSED_OVERFLOW", "energy ledger overflowed")
        if abs(residual) > res_tol:
            return _refuse("REFUSED_ENERGY_LEDGER_RESIDUAL", "per-step energy identity residual exceeds tolerance")
        max_step_res = max(max_step_res, abs(residual))
        cum_Q += Q_step
        cum_Wport += W_port
        cum_Wext += W_ext
        cum_Wmech += W_mech
        cum_dWmag += dWmag
        if any(abs(x) > MAX_ABS_ENERGY_J for x in (cum_Q, cum_Wport, cum_Wext, cum_Wmech, cum_dWmag)):
            return _refuse("REFUSED_OVERFLOW", "cumulative energy overflow/out of bound")
        lam_i_after = _mat_vec(L_np1, i_new)
        lam_after = [lam_i_after[j] + lam_np1[j] for j in range(n)]
        step_records.append({
            "step": k, "t_start_s": tau, "t_end_s": tau + dt,
            "i_before_A": list(i), "i_after_A": list(i_new),
            "lambda_after_Wb": lam_after,
            "Wmag_before_J": Wmag_prev, "Wmag_after_J": Wmag_new,
            "delta_Wmag_J": dWmag, "Q_Joule_J": Q_step,
            "W_port_J": W_port, "W_ext_field_source_into_J": W_ext,
            "W_mech_out_by_field_J": W_mech,
            "external_mechanical_input_J": -W_mech,
            "energy_residual_J": residual,
            "solver_residual": sres,
        })
        i = i_new
        Wmag_prev = Wmag_new
        tau += dt
    dW_total = cum_dWmag
    cum_residual = cum_Wport + cum_Wext - dW_total - cum_Q - cum_Wmech
    scale_tot = max(1.0, abs(cum_Wport), abs(cum_Wext), abs(dW_total), abs(cum_Q), abs(cum_Wmech))
    if abs(cum_residual) > ENERGY_RESIDUAL_ABS_TOL_J + ENERGY_RESIDUAL_SCALE_REL_TOL * scale_tot:
        return _refuse("REFUSED_ENERGY_LEDGER_RESIDUAL", "cumulative energy identity residual exceeds tolerance")
    L_final = _mat_add(L0, _mat_scale(dLdt, tau - p["t0_s"]))
    lam_final_ext = _lambda_at(p, tau - p["t0_s"])
    flux_final = [x + y for x, y in zip(_mat_vec(L_final, i), lam_final_ext)]
    return {
        "status": "OK", "ok": True,
        "steps_completed": steps,
        "t_final_s": tau,
        "final_current_A": i,
        "final_flux_linkage_Wb": flux_final,
        "final_Wmag_J": Wmag_prev,
        "delta_Wmag_J": dW_total,
        "Q_Joule_total_J": cum_Q,
        "W_port_source_total_J": cum_Wport,
        "W_ext_field_source_into_total_J": cum_Wext,
        "W_mech_out_by_field_total_J": cum_Wmech,
        "external_mechanical_input_total_J": -cum_Wmech,
        "energy_residual_J": cum_residual,
        "max_step_energy_residual_J": max_step_res,
        "max_solver_residual": max_solver_res,
        "compensation_J": 0.0,
        "numerical_dissipation_J": 0.0 if all(r == 0.0 for r in R) else None,
        "lossless_R0_confirmed": all(r == 0.0 for r in R),
        "ledger_residual_definition": "W_port + W_ext_field_source_into - delta_Wmag - Q_Joule - W_mech_out_by_field",
        "validation": {
            "L_spd": True, "eigenvalues": validate_inductance_matrix(L0)["eigenvalues"],
            "condition_number": validate_inductance_matrix(L0)["condition_number"],
        },
        "steps": step_records,
    }


# ---------------- Faraday-Lenz / open-circuit helpers ----------------

def open_circuit_from_flux_rate(dlambda_ext_dt: float) -> dict[str, Any]:
    if not _finite(dlambda_ext_dt):
        return _refuse("REFUSED_NONFINITE", "dlambda_ext_dt must be finite")
    emf = -float(dlambda_ext_dt)
    return {
        "status": "OK", "ok": True,
        "dlambda_ext_dt_Wb_per_s": float(dlambda_ext_dt),
        "emf_V": emf,
        "terminal_voltage_open_V": float(dlambda_ext_dt),
        "sign_relation": "emf = -dlambda_ext/dt; open terminal voltage v_open = dlambda_ext/dt = -emf",
        "current_A": 0.0,
        "useful_power_open_circuit_W": 0.0,
        "note": "Open circuit delivers no useful power; prescribed motion still requires external work if mechanical coupling exists.",
    }


def rotating_loop_open_circuit(
    area_m2: float, B_T: float, turns: int, theta_rad: float, omega_rad_s: float
) -> dict[str, Any]:
    if not all(_finite(x) for x in (area_m2, B_T, theta_rad, omega_rad_s)) or not isinstance(turns, int) or isinstance(turns, bool):
        return _refuse("REFUSED_NONFINITE", "rotating loop parameters must be finite and turns integer")
    if area_m2 <= 0.0:
        return _refuse("REFUSED_NUMERIC_DOMAIN", "area_m2 must be > 0")
    lam = float(turns) * float(B_T) * float(area_m2) * math.cos(float(theta_rad))
    dlam = -float(turns) * float(B_T) * float(area_m2) * math.sin(float(theta_rad)) * float(omega_rad_s)
    out = open_circuit_from_flux_rate(dlam)
    out.update({
        "flux_linkage_Wb": lam,
        "theta_rad": float(theta_rad),
        "omega_rad_s": float(omega_rad_s),
        "formula": "lambda = N*B*A*cos(theta); theta=theta0+omega*t; emf=-dlambda/dt=N*B*A*sin(theta)*omega",
    })
    return out


def sliding_contour_open_circuit(B_T: float, length_m: float, velocity_m_s: float, orientation_sign: float = 1.0) -> dict[str, Any]:
    if not all(_finite(x) for x in (B_T, length_m, velocity_m_s, orientation_sign)):
        return _refuse("REFUSED_NONFINITE", "sliding contour parameters must be finite")
    if length_m < 0.0:
        return _refuse("REFUSED_NUMERIC_DOMAIN", "length_m must be >= 0")
    dlam = float(orientation_sign) * float(B_T) * float(length_m) * float(velocity_m_s)
    out = open_circuit_from_flux_rate(dlam)
    out.update({
        "formula": "lambda = sign*B*L*x; dlambda/dt=sign*B*L*v; emf=-sign*B*L*v",
        "mot_emf_motional_V": out["emf_V"],
    })
    return out


class InductionState:
    """Mutable bounded induction state with revision, request journal, staged thermal sink."""

    def __init__(
        self, L0: list[list[float]], R_diag: list[float], initial_i: list[float],
        thermal_sink: Any, time_s: float = 0.0,
    ) -> None:
        Lv = validate_inductance_matrix(L0)
        if not Lv.get("ok"):
            raise ValueError(f"{Lv['status']}: {Lv.get('reason')}")
        n = len(L0)
        R, rerr = _vec(R_diag, n, "R_diag")
        if rerr or R is None or any(x < 0.0 for x in R):
            raise ValueError("REFUSED_NEGATIVE_RESISTANCE: invalid R_diag")
        i0, ierr = _vec(initial_i, n, "initial_i")
        if ierr or i0 is None:
            raise ValueError("REFUSED_NONFINITE: invalid initial_i")
        if not _finite(time_s):
            raise ValueError("REFUSED_NONFINITE: invalid time_s")
        self.L0 = [[float(x) for x in row] for row in L0]
        self.R_diag = R
        self.i = i0
        self.time_s = float(time_s)
        self.thermal_sink = copy.deepcopy(thermal_sink)
        self.revision = 1
        self.journal: dict[str, dict[str, Any]] = {}
        self.cumulative_ledger = {
            "Q_Joule_total_J": 0.0, "W_port_source_total_J": 0.0,
            "W_ext_field_source_into_total_J": 0.0, "W_mech_out_by_field_total_J": 0.0,
            "external_mechanical_input_total_J": 0.0, "delta_Wmag_J": 0.0,
            "energy_residual_J": 0.0, "thermal_update_count": 0, "compensation_J": 0.0,
        }
        self._initial_Wmag = 0.5 * _dot(self.i, _mat_vec(self.L0, self.i))

    def state_dict(self) -> dict[str, Any]:
        Wmag = 0.5 * _dot(self.i, _mat_vec(self.L0, self.i))
        return {
            "revision": self.revision,
            "time_s": self.time_s,
            "i_A": list(self.i),
            "Wmag_J": Wmag,
            "cumulative_ledger": copy.deepcopy(self.cumulative_ledger),
            "thermal_sink": self.thermal_sink.state_dict(),
            "journal_ids": sorted(self.journal.keys()),
            "L0": copy.deepcopy(self.L0),
            "R_diag": list(self.R_diag),
        }

    def run(self, request_id: str, protocol: dict[str, Any], *, expected_revision: int | None = None) -> dict[str, Any]:
        if not isinstance(request_id, str) or not request_id.strip():
            return _refuse("REFUSED_INVALID_PROTOCOL", "request_id must be nonempty string")
        if not isinstance(protocol, dict):
            return _refuse("REFUSED_INVALID_PROTOCOL", "protocol must be object")
        payload = {
            "protocol": copy.deepcopy(protocol),
            "expected_revision": None if expected_revision is None else int(expected_revision),
        }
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
        # Build full protocol from current state; protocol may not override i0/L0.
        full = copy.deepcopy(protocol)
        full["L0"] = copy.deepcopy(self.L0)
        full["R_diag"] = list(self.R_diag)
        full["i0"] = list(self.i)
        full["t0_s"] = self.time_s
        if "dLdt" in protocol and protocol["dLdt"] is not None:
            # dLdt is per-request local derivative; L0 is current L at start.
            pass
        res = simulate_induction(full)
        if not res.get("ok"):
            return res
        Q_total = float(res["Q_Joule_total_J"])
        thermal_update_count = 0
        thermal_before = self.thermal_sink.state_dict()
        candidate_sink = copy.deepcopy(self.thermal_sink)
        thermal_detail = None
        if Q_total > 0.0:
            heat = candidate_sink.apply_heat(Q_total)
            if not heat.get("ok"):
                return _refuse("REFUSED_THERMAL_SINK_FAILURE",
                               f"{heat.get('status')}: {heat.get('reason', 'thermal sink rejected heat')}")
            thermal_update_count = 1
            thermal_detail = heat
        thermal_after = candidate_sink.state_dict()
        # Commit atomic state after electrical and thermal candidates succeeded.
        self.thermal_sink = candidate_sink
        self.i = list(res["final_current_A"])
        self.time_s = float(res["t_final_s"])
        if "dLdt" in protocol and protocol["dLdt"] is not None:
            dL = [[float(x) for x in row] for row in protocol["dLdt"]]
            self.L0 = _mat_add(self.L0, _mat_scale(dL, float(protocol.get("steps", 1)) * float(protocol["dt_s"])))
        cum = self.cumulative_ledger
        cum["Q_Joule_total_J"] += res["Q_Joule_total_J"]
        cum["W_port_source_total_J"] += res["W_port_source_total_J"]
        cum["W_ext_field_source_into_total_J"] += res["W_ext_field_source_into_total_J"]
        cum["W_mech_out_by_field_total_J"] += res["W_mech_out_by_field_total_J"]
        cum["external_mechanical_input_total_J"] += res["external_mechanical_input_total_J"]
        cum["delta_Wmag_J"] += res["delta_Wmag_J"]
        cum["energy_residual_J"] += res["energy_residual_J"]
        cum["thermal_update_count"] += thermal_update_count
        self.revision += 1
        out = copy.deepcopy(res)
        out.update({
            "idempotent_replay": False,
            "request_id": request_id,
            "state_revision_before": self.revision - 1,
            "state_revision_after": self.revision,
            "thermal_update_count": thermal_update_count,
            "thermal_state_before": thermal_before,
            "thermal_state_after": thermal_after,
            "thermal_transfer_detail": thermal_detail,
            "thermal_losses_declared_J": 0.0,
            "thermal_balance_residual_J": Q_total - (float(candidate_sink.internal_energy_J) - float(thermal_before.get("internal_energy_J", candidate_sink.internal_energy_J))) if thermal_update_count else 0.0,
            "cumulative_ledger": copy.deepcopy(self.cumulative_ledger),
        })
        self.journal[request_id] = {"payload": payload, "payload_signature": sig, "result": copy.deepcopy(out)}
        return out
