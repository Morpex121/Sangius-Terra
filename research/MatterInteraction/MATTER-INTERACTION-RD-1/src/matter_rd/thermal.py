"""Thermal control-volume models: phase enthalpy, 1D Crank-Nicolson, open boundary."""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Callable

from .common import Refused, require_finite, require_nonnegative


@dataclass(frozen=True)
class EnthalpyMaterial:
    cp_s: float
    cp_l: float
    cp_g: float
    Tm: float
    Tb: float
    Lf: float
    Lv: float

    @property
    def h_melt_start(self) -> float:
        return self.cp_s * self.Tm

    @property
    def h_melt_end(self) -> float:
        return self.h_melt_start + self.Lf

    @property
    def h_boil_start(self) -> float:
        return self.h_melt_end + self.cp_l * (self.Tb - self.Tm)

    @property
    def h_boil_end(self) -> float:
        return self.h_boil_start + self.Lv

    def state_from_h(self, h_per_kg: float) -> tuple[float, str, float]:
        h = require_nonnegative(h_per_kg, "enthalpy_per_kg")
        if h < self.h_melt_start:
            return h / self.cp_s, "Solid", 1.0
        if h < self.h_melt_end:
            frac = (self.h_melt_end - h) / self.Lf if self.Lf > 0 else 0.0
            return self.Tm, "Solid", max(0.0, min(1.0, frac))
        if h < self.h_boil_start:
            return self.Tm + (h - self.h_melt_end) / self.cp_l, "Liquid", 0.0
        if h < self.h_boil_end:
            return self.Tb, "Liquid", 0.0
        return self.Tb + (h - self.h_boil_end) / self.cp_g, "Gas", 0.0

    def latent_moved(self, h0_per_kg: float, h1_per_kg: float) -> tuple[float, float]:
        """Exact latent J/kg moved across fusion/vaporization intervals in [h0,h1]."""
        def overlap(a: float, b: float, lo: float, hi: float) -> float:
            x, y = max(a, lo), min(b, hi)
            return max(0.0, y - x)
        lo, hi = min(h0_per_kg, h1_per_kg), max(h0_per_kg, h1_per_kg)
        return overlap(lo, hi, self.h_melt_start, self.h_melt_end), overlap(lo, hi, self.h_boil_start, self.h_boil_end)


@dataclass
class PhaseCV:
    mass_kg: float
    material: EnthalpyMaterial
    H_J: float = 0.0
    heat_in_J: float = 0.0
    latent_fusion_J: float = 0.0
    latent_vapor_J: float = 0.0
    phase_history: list[str] = field(default_factory=list)

    def state(self) -> tuple[float, str, float]:
        return self.material.state_from_h(self.H_J / self.mass_kg)

    def add_heat(self, dq_j: float) -> tuple[float, str, float]:
        dq = require_finite(dq_j, "heat_j")
        h0 = self.H_J / self.mass_kg
        h1 = (self.H_J + dq) / self.mass_kg
        if h1 < 0.0:
            raise Refused("NEGATIVE_ENTHALPY", "heat removal below 0 K reference")
        lf, lv = self.material.latent_moved(h0, h1)
        self.latent_fusion_J += lf * self.mass_kg
        self.latent_vapor_J += lv * self.mass_kg
        self.H_J += dq
        if dq > 0:
            self.heat_in_J += dq
        st = self.state()
        self.phase_history.append(st[1])
        return st


def _thomas(a: list[float], b: list[float], c: list[float], d: list[float]) -> list[float]:
    n = len(d)
    cp = [0.0] * n
    dp = [0.0] * n
    cp[0] = c[0] / b[0]
    dp[0] = d[0] / b[0]
    for i in range(1, n):
        denom = b[i] - a[i] * cp[i - 1]
        cp[i] = c[i] / denom if i < n - 1 else 0.0
        dp[i] = (d[i] - a[i] * dp[i - 1]) / denom
    x = [0.0] * n
    x[-1] = dp[-1]
    for i in range(n - 2, -1, -1):
        x[i] = dp[i] - cp[i] * x[i + 1]
    return x


def conduction_1d_cn(
    n: int, length_m: float, area_m2: float, rho: float, cp: float, k: float,
    t0: Callable[[float], float], t_end: float, steps: int,
) -> list[float]:
    """1D insulated finite-volume Crank-Nicolson; returns cell-center temperatures."""
    if n < 2 or steps < 1 or length_m <= 0 or area_m2 <= 0 or rho <= 0 or cp <= 0 or k < 0:
        raise Refused("INVALID_THERMAL_GRAPH", "n>=2, positive geometry/capacity, k>=0")
    dx = length_m / n
    cap = rho * cp * area_m2 * dx
    g = k * area_m2 / dx
    dt = t_end / steps
    x = [(i + 0.5) * dx for i in range(n)]
    t = [require_finite(t0(xi), "T0") for xi in x]
    inv_dt_c = cap / dt
    diag = [inv_dt_c + g for _ in range(n)]
    diag[0] = inv_dt_c + 0.5 * g
    diag[-1] = inv_dt_c + 0.5 * g
    for i in range(1, n - 1):
        diag[i] = inv_dt_c + g
    off = [-0.5 * g] * (n - 1)
    lower = [0.0] + [-0.5 * g] * (n - 1)
    for _ in range(steps):
        rhs = [0.0] * n
        for i in range(n):
            s = (inv_dt_c - (0.5 * g if i in (0, n - 1) else g)) * t[i]
            if i > 0:
                s += 0.5 * g * t[i - 1]
            if i < n - 1:
                s += 0.5 * g * t[i + 1]
            rhs[i] = s
        t = _thomas(lower, diag, off, rhs)
    return t


def analytic_cosine(x_m: float, length_m: float, t_s: float, alpha: float, t0: float = 300.0, amp: float = 50.0) -> float:
    return t0 + amp * math.cos(math.pi * x_m / length_m) * math.exp(-alpha * (math.pi / length_m) ** 2 * t_s)


@dataclass
class OpenThermalBoundary:
    """One control volume with one boundary edge to a fixed-temperature reservoir."""
    capacity_J_K: float
    temperature_K: float
    reservoir_K: float
    conductance_W_K: float
    boundary_energy_J: float = 0.0

    def step(self, dt_s: float) -> None:
        require_nonnegative(self.conductance_W_K, "conductance")
        require_nonnegative(dt_s, "dt")
        if self.capacity_J_K <= 0:
            raise Refused("INVALID_CAPACITY", "capacity <= 0")
        q = self.conductance_W_K * (self.reservoir_K - self.temperature_K) * dt_s
        self.temperature_K += q / self.capacity_J_K
        self.boundary_energy_J += q
