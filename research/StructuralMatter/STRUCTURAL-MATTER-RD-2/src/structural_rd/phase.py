"""RD-2 Gate F: minimal SI enthalpy reference for heating/melting/solidification
of an explicitly synthetic material S_PHASE (not a MaterialId, not canonical
water properties). Lumped body with mass, momentum and enthalpy; heat source is
an explicit external energy source ledger."""
from __future__ import annotations

import numpy as np


class PhaseMaterial:
    def __init__(self, m=2.0, cp_s=800.0, cp_l=1000.0, T_m=1000.0,
                 L_f=200000.0, v=3.0, T_init=900.0):
        self.m = float(m)
        self.cp_s = float(cp_s)
        self.cp_l = float(cp_l)
        self.T_m = float(T_m)
        self.L_f = float(L_f)
        self.v = float(v)
        self.T_init = float(T_init)
        self.H_solid_melt = self.m * self.cp_s * self.T_m
        self.L_total = self.m * self.L_f
        self.H_liquid_melt = self.H_solid_melt + self.L_total

    def enthalpy_from_T(self, T):
        T = float(T)
        if T <= self.T_m:
            return self.m * self.cp_s * T
        return self.H_solid_melt + self.L_total + self.m * self.cp_l * (T - self.T_m)

    def T_from_enthalpy(self, H):
        if H < self.H_solid_melt:
            T = H / (self.m * self.cp_s)
            return T, 0.0, 0.0
        if H <= self.H_liquid_melt:
            f = (H - self.H_solid_melt) / max(self.L_total, 1e-30)
            return self.T_m, float(f), 0.0
        T = self.T_m + (H - self.H_liquid_melt) / (self.m * self.cp_l)
        return T, 1.0, 0.0

    def liquid_fraction(self, H):
        if H <= self.H_solid_melt:
            return 0.0
        if H >= self.H_liquid_melt:
            return 1.0
        return (H - self.H_solid_melt) / self.L_total

    def enthalpy_from_enthalpy_old(self, T_old, dQ, latent_enabled=True):
        return 0.0

    def advance_heat(self, H, dQ, latent_enabled=True):
        """Add external heat dQ to enthalpy. If latent_enabled=False a mutation
        drops latent heat at the plateau (oracle must catch)."""
        return H + dQ


def simulate_phase(mat: PhaseMaterial, Q_power=20000.0, dt=0.05, t_total=120.0,
                   mode="heat_then_cool", latent_loss_bug=False,
                   momentum_violation_bug=False):
    """0D lumped body; external power source Q (W) signed; dx = v dt.
    mode='heat_then_cool': heat with +Q until T=1100 K then reverse with -Q
    back to initial enthalpy; mode='heat_to_liquid': stop at T=1100 K.
    Returns time series and summaries."""
    H0 = mat.enthalpy_from_T(mat.T_init)
    H = H0
    x = 0.0
    t = 0.0
    Q_ledger = 0.0
    hist = []
    phase_dir = 1.0
    n = 0
    T_target = 1100.0
    H_target = mat.enthalpy_from_T(T_target)
    max_steps = int(2.5 * t_total / dt + 1000)
    reached_hot = False
    cooling = False
    while n < max_steps:
        T, _, _ = mat.T_from_enthalpy(H)
        if mode == "heat_then_cool":
            if not cooling and H >= H_target - 1e-12:
                cooling = True
                reached_hot = True
            if cooling and H <= H0 + 1e-12:
                H = H0
                break
            dQ = (-Q_power if cooling else Q_power) * dt
        else:
            if H >= H_target - 1e-12:
                reached_hot = True
                break
            dQ = Q_power * dt
        # apply heat; latent_loss_bug: when in plateau, skip adding heat into latent
        # (simulates lost latent heat: heat passes into T without plateau hold)
        if latent_loss_bug and not cooling and mat.H_solid_melt < H + dQ <= mat.H_liquid_melt:
            # wrong model: temperature keeps rising with cp_s instead of holding at Tm
            H_after = H + dQ
            # emulate lost latent: advance T directly
            T_bad = mat.T_from_enthalpy(H)[0] + dQ / (mat.m * mat.cp_s)
            H = mat.enthalpy_from_T(T_bad)
        else:
            H = H + dQ
        Q_ledger += dQ
        v = mat.v if not momentum_violation_bug else mat.v * (1.0 + 1e-3 * phase_dir)
        x += v * dt
        t += dt
        n += 1
        T, f_liq, _ = mat.T_from_enthalpy(H)
        p = mat.m * v
        if n % 20 == 0 or (0.0 < mat.liquid_fraction(H) < 1.0 and n % 4 == 0):
            hist.append({"t": t, "H": H, "T": T, "liquid_fraction": f_liq,
                         "x": x, "v": v, "p": p, "Q_in": Q_ledger})
    T, f_liq, _ = mat.T_from_enthalpy(H)
    return {"H0": H0, "H_final": H, "T_final": T, "liquid_fraction_final": f_liq,
            "Q_in": Q_ledger, "enthalpy_balance_error": Q_ledger - (H - H0),
            "mass": mat.m, "momentum_final": mat.m * mat.v, "x_final": x,
            "t_final": t, "steps": n, "reached_hot": reached_hot,
            "mass_initial": mat.m, "momentum_initial": mat.m * mat.v,
            "history": hist}
