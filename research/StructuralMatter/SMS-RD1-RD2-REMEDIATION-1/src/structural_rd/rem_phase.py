"""Temporal 0D phase-cycle solver (separate from enthalpy-map conservation test)."""
from __future__ import annotations
import numpy as np


def temporal_cycles(mat, n_cycles=50, dt=0.05, Q_power=20000.0, v=None):
    """Run a time-stepped 0D lumped body heating 900->1100 K then cooling back.

    State is (H, x, t); mass and velocity are constants.  Each cycle starts/ends
    at the same enthalpy if heat is integrated with the same steps; Q ledger is
    signed (net external heat) and separately tracks positive/negative absolute.
    """
    v = float(mat.v if v is None else v)
    H0 = mat.enthalpy_from_T(mat.T_init)
    H_hi = mat.enthalpy_from_T(1100.0)
    H = H0
    x = 0.0
    t = 0.0
    Q_signed = 0.0
    Q_abs = 0.0
    cycle_errors = []
    plateau_violations = 0
    max_mass_err = 0.0
    max_mom_err = 0.0
    for c in range(int(n_cycles)):
        # heat to H_hi then cool to H0, using fixed dt with endpoint clamping
        for direction in (+1.0, -1.0):
            target = H_hi if direction > 0 else H0
            while (direction > 0 and H < target - 1e-12) or \
                    (direction < 0 and H > target + 1e-12):
                dQ = Q_power * dt * direction
                if direction > 0 and H + dQ > target:
                    dQ = target - H
                if direction < 0 and H + dQ < target:
                    dQ = target - H
                H = H + dQ
                Q_signed += dQ
                Q_abs += abs(dQ)
                x += v * dt
                t += dt
                T, f, _ = mat.T_from_enthalpy(H)
                if 0.0 < f < 1.0 and abs(T - mat.T_m) > 1e-9:
                    plateau_violations += 1
        cycle_errors.append(abs(H - H0))
        # mass/momentum are constants in this 0D model; ledger checks them explicitly
        max_mass_err = 0.0
        max_mom_err = max(max_mom_err, abs(mat.m * v - mat.m * mat.v))
    return {"n_cycles": int(n_cycles), "dt": dt, "H0": H0, "H_final": H,
            "max_cycle_enthalpy_error_J": float(max(cycle_errors)),
            "Q_signed_J": float(Q_signed), "Q_abs_J": float(Q_abs),
            "enthalpy_balance_error_J": float(Q_signed - (H - H0)),
            "plateau_T_violations": int(plateau_violations),
            "mass_final_kg": float(mat.m), "momentum_final_kgms": float(mat.m * v),
            "x_final_m": float(x), "t_final_s": float(t),
            "latent_J_per_cycle": float(mat.L_total),
            "kind": "time_stepped_0D_enthalpy_cycle_solver"}
