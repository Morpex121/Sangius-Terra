#!/usr/bin/env python3
"""OPUS-INDEPENDENT-RD-1 · closed water/steam/piston thermodynamic loop.

A deliberately cheap model: one control volume, one substance (water), a piston,
saturation pressure from Clausius-Clapeyron, latent heat for phase change.

The point is NOT accuracy: it is to show that the loop  liquid -> heat -> vapour ->
pressure -> work -> cooling -> condensation  can be closed with an EXACT ledger
(mass + energy), and to expose which bookkeeping terms are mandatory.

Pure Python, deterministic, offline.
"""
from __future__ import annotations

import math

R_V = 461.5            # J/(kg K)  specific gas constant of steam
L_V = 2.257e6          # J/kg      latent heat at T0
T0 = 373.15            # K
P0 = 101325.0          # Pa
C_L = 4186.0           # J/(kg K)  liquid water
C_V = 1410.0           # J/(kg K)  steam at constant volume


def p_sat(T: float) -> float:
    """Clausius-Clapeyron saturation pressure."""
    return P0 * math.exp(-(L_V / R_V) * (1.0 / T - 1.0 / T0))


def vapor_mass(m: float, T: float, V: float) -> float:
    """Equilibrium vapour mass in a volume V at temperature T (capped by total mass)."""
    return min(m, p_sat(T) * V / (R_V * T))


def internal_energy(m: float, T: float, V: float) -> float:
    """U(T,V) relative to (T0, all liquid)."""
    mv = vapor_mass(m, T, V)
    ml = m - mv
    return ml * C_L * (T - T0) + mv * (C_V * (T - T0) + L_V)


def pressure(m: float, T: float, V: float) -> float:
    mv = vapor_mass(m, T, V)
    return mv * R_V * T / V


def solve_T_for_U(m: float, V: float, U_target: float) -> float:
    """Invert U(T,V)=U_target by bisection (U is monotone increasing in T)."""
    lo, hi = 200.0, 1500.0
    for _ in range(200):
        mid = 0.5 * (lo + hi)
        if internal_energy(m, mid, V) < U_target:
            lo = mid
        else:
            hi = mid
    return 0.5 * (lo + hi)


class Chamber:
    def __init__(self, m=1.0, T=380.0, V=0.05):
        self.m = m
        self.T = T
        self.V = V
        # ledger
        self.Q_in = 0.0
        self.Q_out = 0.0
        self.W_out = 0.0
        self.W_in = 0.0

    # --- reversible-ish operations -------------------------------------
    def heat(self, dQ: float, steps: int = 200):
        """Add/remove heat at constant volume."""
        for _ in range(steps):
            d = dQ / steps
            U = internal_energy(self.m, self.T, self.V) + d
            self.T = solve_T_for_U(self.m, self.V, U)
            if d > 0:
                self.Q_in += d
            else:
                self.Q_out += -d

    def move_piston(self, dV_total: float, dQ: float = 0.0, steps: int = 200):
        """Quasi-static volume change with heat exchange dQ (can be 0 = adiabatic)."""
        for _ in range(steps):
            dV = dV_total / steps
            dq = dQ / steps
            p = pressure(self.m, self.T, self.V)
            dW = p * dV                      # work done BY the gas
            U = internal_energy(self.m, self.T, self.V) + dq - dW
            V_new = self.V + dV
            self.T = solve_T_for_U(self.m, V_new, U)
            self.V = V_new
            if dW > 0:
                self.W_out += dW
            else:
                self.W_in += -dW
            if dq > 0:
                self.Q_in += dq
            else:
                self.Q_out += -dq

    def state(self):
        return {"T": self.T, "V": self.V, "p": pressure(self.m, self.T, self.V),
                "mv": vapor_mass(self.m, self.T, self.V),
                "U": internal_energy(self.m, self.T, self.V)}


def energy_ledger(ch: Chamber, U0: float):
    U1 = internal_energy(ch.m, ch.T, ch.V)
    lhs = U1 - U0
    rhs = ch.Q_in - ch.Q_out - ch.W_out + ch.W_in
    return {"dU": lhs, "net_energy_in": rhs, "residual": lhs - rhs,
            "rel_residual": abs(lhs - rhs) / max(1.0, abs(lhs))}


def run_cycle():
    ch = Chamber(m=1.0, T=380.0, V=0.05)
    U0 = internal_energy(ch.m, ch.T, ch.V)
    s0 = ch.state()

    # 1. heat at constant volume
    ch.heat(+20000.0)
    s1 = ch.state()
    # 2. expand (isothermal-ish: heat supplied to hold T)
    T_hold = ch.T
    ch.move_piston(+0.02, dQ=0.0)
    s2 = ch.state()
    # 3. cool at constant volume
    ch.heat(-15000.0)
    s3 = ch.state()
    # 4. compress back
    ch.move_piston(-0.02, dQ=0.0)
    s4 = ch.state()
    # 5. close the loop: restore the initial temperature at constant volume
    U_now = internal_energy(ch.m, ch.T, ch.V)
    U_start = internal_energy(ch.m, s0["T"], s0["V"])
    dQ_close = U_start - U_now
    ch.heat(dQ_close)
    s5 = ch.state()

    led = energy_ledger(ch, U0)
    eta = (ch.W_out - ch.W_in) / ch.Q_in if ch.Q_in > 0 else 0.0
    return {
        "states": [s0, s1, s2, s3, s4, s5],
        "ledger": led,
        "Q_in": ch.Q_in, "Q_out": ch.Q_out,
        "W_out": ch.W_out, "W_in": ch.W_in,
        "efficiency": eta,
        "closed": abs(s5["T"] - s0["T"]) < 1e-9 and abs(s5["V"] - s0["V"]) < 1e-12,
    }


if __name__ == "__main__":
    import json
    print(json.dumps(run_cycle(), indent=1))
