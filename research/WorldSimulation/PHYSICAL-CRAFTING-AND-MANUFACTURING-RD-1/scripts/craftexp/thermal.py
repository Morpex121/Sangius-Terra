"""Enthalpy-based thermal experiments (SI). Analytical oracles are independent."""
from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Dict, List, Tuple


@dataclass
class ThermalMaterial:
    cp_solid: float
    cp_liquid: float
    t_melt: float
    latent_fusion: float
    t_ref: float = 0.0

    def enthalpy(self, T: float, solid_fraction: float = 1.0) -> float:
        """Specific enthalpy h(T, f_s) referenced to T_ref.

        For T < t_melt: solid. For T > t_melt: liquid. On the plateau T == t_melt
        the liquid fraction 1-f_s carries latent heat.
        """
        if T < self.t_melt - 1e-9:
            return self.cp_solid * (T - self.t_ref)
        if T > self.t_melt + 1e-9:
            return (self.cp_solid * (self.t_melt - self.t_ref)
                    + self.latent_fusion
                    + self.cp_liquid * (T - self.t_melt))
        return (self.cp_solid * (self.t_melt - self.t_ref)
                + (1.0 - solid_fraction) * self.latent_fusion)

    def state_from_enthalpy(self, h: float) -> Tuple[float, float]:
        """Return (T_K, solid_fraction). Explicit segments, never an else-gas."""
        if h < 0.0:
            raise ValueError("negative_enthalpy")
        h_solid_melt = self.cp_solid * (self.t_melt - self.t_ref)
        h_liquid_melt = h_solid_melt + self.latent_fusion
        if h < h_solid_melt:
            return self.t_ref + h / self.cp_solid, 1.0
        if h <= h_liquid_melt:
            f_s = 1.0 - (h - h_solid_melt) / self.latent_fusion if self.latent_fusion > 0 else 0.0
            return self.t_melt, max(0.0, min(1.0, f_s))
        return self.t_melt + (h - h_liquid_melt) / self.cp_liquid, 0.0


def lumped_cooling_analytic(T0: float, Tamb: float, tau: float, t: float) -> float:
    return Tamb + (T0 - Tamb) * math.exp(-t / tau)


def lumped_cooling_explicit(T0: float, Tamb: float, tau: float, t_end: float, steps: int) -> float:
    if steps <= 0:
        raise ValueError("invalid_steps")
    dt = t_end / steps
    T = T0
    for _ in range(steps):
        T += dt * (-(T - Tamb) / tau)
    return T


def lumped_cooling_implicit(T0: float, Tamb: float, tau: float, t_end: float, steps: int) -> float:
    if steps <= 0:
        raise ValueError("invalid_steps")
    dt = t_end / steps
    T = T0
    for _ in range(steps):
        T = (T + dt * Tamb / tau) / (1.0 + dt / tau)
    return T


def conduction_1d_analytic_sine(L: float, alpha: float, T0: float, x: float, t: float) -> float:
    """Dirichlet T(0)=T(L)=0, initial sin(pi x / L) * T0 -> T0 sin(pi x/L) exp(-alpha pi^2 t/L^2)."""
    return T0 * math.sin(math.pi * x / L) * math.exp(-alpha * math.pi ** 2 * t / (L * L))


def conduction_1d_crank_nicolson(L: float, alpha: float, T0: float, nx: int, t_end: float,
                                 nt: int) -> Dict[str, object]:
    """Crank-Nicolson tridiagonal solver, Dirichlet zero at ends."""
    if nx < 3 or nt < 1:
        raise ValueError("invalid_grid")
    dx = L / (nx - 1)
    dt = t_end / nt
    r = alpha * dt / (dx * dx) / 2.0
    T = [T0 * math.sin(math.pi * i * dx / L) for i in range(nx)]
    T[0] = T[-1] = 0.0
    for _ in range(nt):
        n = nx - 2
        a = [-r] * n
        b = [1.0 + 2.0 * r] * n
        c = [-r] * n
        d = [0.0] * n
        for i in range(n):
            gi = i + 1
            d[i] = r * T[gi - 1] + (1.0 - 2.0 * r) * T[gi] + r * T[gi + 1]
        # Thomas algorithm
        cp = [0.0] * n
        dp = [0.0] * n
        cp[0] = c[0] / b[0]
        dp[0] = d[0] / b[0]
        for i in range(1, n):
            denom = b[i] - a[i] * cp[i - 1]
            cp[i] = c[i] / denom
            dp[i] = (d[i] - a[i] * dp[i - 1]) / denom
        x = [0.0] * n
        x[-1] = dp[-1]
        for i in range(n - 2, -1, -1):
            x[i] = dp[i] - cp[i] * x[i + 1]
        T = [0.0] + x + [0.0]
    return {"T": T, "dx": dx, "dt": dt}


def heat_phase_cycle(material: ThermalMaterial, mass_kg: float, q_in: float, q_out: float,
                     steps: int) -> Dict[str, object]:
    """Lumped body: heat pulse then cooling pulse; tracks enthalpy ledger."""
    if mass_kg <= 0.0 or steps <= 0:
        raise ValueError("invalid_input")
    h0 = material.enthalpy(300.0)
    h = h0
    ledger = {"external_heat_J": 0.0, "removed_heat_J": 0.0}
    histories: List[Tuple[float, float, float]] = []
    for i in range(steps):
        # heating: constant power until q_in total spread over first half
        dh_in = (q_in / (mass_kg * steps * 0.5)) if i < steps // 2 else 0.0
        dh_out = (q_out / (mass_kg * (steps - steps // 2))) if i >= steps // 2 else 0.0
        h = h + dh_in - dh_out
        if h < material.enthalpy(250.0):
            raise AssertionError("enthalpy_below_allowed_floor")
        ledger["external_heat_J"] += dh_in * mass_kg
        ledger["removed_heat_J"] += dh_out * mass_kg
        T, fs = material.state_from_enthalpy(h)
        histories.append((T, fs, h))
    final_energy = mass_kg * (h - h0)
    ledger["net_enthalpy_J"] = final_energy
    ledger["residual_J"] = ledger["external_heat_J"] - ledger["removed_heat_J"] - final_energy
    return {"h_final": h, "T_final": histories[-1][0], "solid_fraction": histories[-1][1],
            "ledger": ledger, "history": histories}


def avrami_kinetics(fraction_limit: float, rate_k: float, n: float, t: float,
                    dt: float, internal: float = 0.0) -> Tuple[float, float]:
    """Synthetic reduced-order JMAK kinetics (ESTIMATE model, not calibrated hardness).

    dX/dt = n * k^n * t^(n-1) * (limit - X); integrated incrementally.
    """
    if dt <= 0.0 or rate_k <= 0.0 or n <= 0.0:
        raise ValueError("invalid_kinetics_parameters")
    x = internal
    steps = int(round(t / dt))
    for i in range(steps):
        ti = (i + 1) * dt
        dx = max(0.0, fraction_limit - x) * n * (rate_k ** n) * (ti ** (n - 1.0)) * dt
        x += dx
        if x < -1e-12 or x > fraction_limit + 1e-9:
            raise AssertionError("kinetics_bounds_violated")
    return x, x
