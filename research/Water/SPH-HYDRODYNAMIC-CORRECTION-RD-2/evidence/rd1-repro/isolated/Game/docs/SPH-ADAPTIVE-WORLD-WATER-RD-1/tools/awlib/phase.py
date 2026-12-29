"""Phase / thermal / rune-channel prototype (proposed adapter; catalog authority)."""
from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Dict, List, Optional

import numpy as np

from .catalog import WaterProps, load_water
from .config import G_STD, H2O_MOLAR_MASS, R_GAS


class EnthalpyWater:
    """Piecewise enthalpy model from catalog Water row (reference solid at 0 K)."""

    def __init__(self, wp: Optional[WaterProps] = None):
        self.wp = wp or load_water()
        w = self.wp
        self.Tm = w.t_melt
        self.Tb = w.t_boil
        self.cs = w.cp_solid
        self.cl = w.cp_liquid
        self.cg = w.cp_gas
        self.Lf = w.latent_fusion
        self.Lv = w.latent_vaporization
        self.rho_l = w.density
        self.rho_s = w.ice_density
        self.h_s_m = self.cs * self.Tm
        self.h_l_m = self.h_s_m + self.Lf
        self.h_l_b = self.h_l_m + self.cl * (self.Tb - self.Tm)
        self.h_g_b = self.h_l_b + self.Lv

    def h_solid(self, T: float) -> float:
        return self.cs * T

    def h_liquid(self, T: float) -> float:
        return self.h_l_m + self.cl * (T - self.Tm)

    def h_gas(self, T: float) -> float:
        return self.h_g_b + self.cg * (T - self.Tb)

    def h_of(self, T: float, phase: str) -> float:
        if phase == "ice":
            return self.h_solid(T)
        if phase == "liquid":
            return self.h_liquid(T)
        if phase == "vapor":
            return self.h_gas(T)
        raise ValueError(phase)

    def state_of_h(self, h: float) -> dict:
        if h < self.h_s_m:
            T = h / self.cs
            return dict(phase="ice", T=T, x_liquid=0.0, x_vapor=0.0)
        if h < self.h_l_m:
            x = (h - self.h_s_m) / self.Lf
            return dict(phase="melting", T=self.Tm, x_liquid=x, x_vapor=0.0)
        if h < self.h_l_b:
            T = self.Tm + (h - self.h_l_m) / self.cl
            return dict(phase="liquid", T=T, x_liquid=1.0, x_vapor=0.0)
        if h < self.h_g_b:
            x = (h - self.h_l_b) / self.Lv
            return dict(phase="boiling", T=self.Tb, x_liquid=1.0, x_vapor=x)
        T = self.Tb + (h - self.h_g_b) / self.cg
        return dict(phase="vapor", T=T, x_liquid=0.0, x_vapor=1.0)

    def latent_parts(self, h: float):
        xf = min(max((h - self.h_s_m) / self.Lf, 0.0), 1.0)
        xv = min(max((h - self.h_l_b) / self.Lv, 0.0), 1.0)
        return xf, xv

    def latent_used(self, h: float) -> float:
        xf, xv = self.latent_parts(h)
        return self.Lf * xf + self.Lv * xv


@dataclass
class PhaseState:
    wm: EnthalpyWater
    mass_kg: float
    h_total_j: float
    momentum: np.ndarray = field(default_factory=lambda: np.zeros(3))  # kg*m/s
    com: np.ndarray = field(default_factory=lambda: np.zeros(3))       # m
    pressure_pa: float = 101325.0
    label: str = "water"
    ledger: List[Dict] = field(default_factory=list)

    @property
    def h_specific(self) -> float:
        return self.h_total_j / self.mass_kg if self.mass_kg > 0 else 0.0

    def info(self) -> dict:
        st = self.wm.state_of_h(self.h_specific)
        st["h_specific"] = self.h_specific
        st["h_total_j"] = self.h_total_j
        st["phase"] = st["phase"]
        return st

    def temperature(self) -> float:
        return self.wm.state_of_h(self.h_specific)["T"]

    def volume(self) -> float:
        st = self.wm.state_of_h(self.h_specific)
        m = self.mass_kg
        if st["phase"] == "ice":
            return m / self.wm.rho_s
        if st["phase"] == "liquid":
            return m / self.wm.rho_l
        if st["phase"] == "melting":
            x = st["x_liquid"]
            return m * ((1 - x) / self.wm.rho_s + x / self.wm.rho_l)
        if st["phase"] == "boiling":
            x = st["x_vapor"]
            vg = m * R_GAS / H2O_MOLAR_MASS * st["T"] / self.pressure_pa
            return (1 - x) * m / self.wm.rho_l + x * vg
        if st["phase"] == "vapor":
            return m * R_GAS / H2O_MOLAR_MASS * st["T"] / self.pressure_pa
        raise RuntimeError(st["phase"])

    def density(self) -> float:
        v = self.volume()
        return self.mass_kg / v if v > 0 else 0.0

    def kinetic_energy(self) -> float:
        return float(np.dot(self.momentum, self.momentum)) / (2.0 * self.mass_kg) if self.mass_kg > 0 else 0.0

    def add_heat(self, q_j: float, reason: str = "heat") -> dict:
        h_old = self.h_specific
        lat_old = self.wm.latent_used(h_old)
        self.h_total_j += q_j
        h_new = self.h_specific
        lat_new = self.wm.latent_used(h_new)
        lat_absorbed = self.mass_kg * (lat_new - lat_old)
        sensible = q_j - lat_absorbed
        st = self.wm.state_of_h(h_new)
        rec = dict(event=reason, q_j=q_j, sensible_j=sensible,
                   latent_absorbed_j=lat_absorbed, phase=st["phase"], T=st["T"])
        self.ledger.append(rec)
        return rec

    def add_impulse(self, impulse_vec) -> dict:
        J = np.asarray(impulse_vec, dtype=float)
        p0 = self.momentum.copy()
        ke0 = self.kinetic_energy()
        self.momentum = p0 + J
        ke1 = self.kinetic_energy()
        rec = dict(event="impulse", impulse=J.tolist(), dke_j=ke1 - ke0)
        self.ledger.append(rec)
        return rec

    def apply_gravity(self, dt_s: float, g: float = G_STD) -> None:
        self.momentum[2] -= self.mass_kg * g * dt_s

    def advance_position(self, dt_s: float) -> None:
        if self.mass_kg > 0:
            self.com = self.com + self.momentum / self.mass_kg * dt_s

    # representation transitions preserving m, p, KE, COM, enthalpy
    def freeze_to_ice(self, t_ice: float) -> dict:
        h_ice = self.wm.h_of(t_ice, "ice")
        q = self.mass_kg * (h_ice - self.h_specific)
        rec = self.add_heat(q, reason="freeze")
        rec["latent_released_j"] = -rec["latent_absorbed_j"]
        return rec

    def thaw_to_liquid(self, t_liq: float) -> dict:
        h_liq = self.wm.h_of(t_liq, "liquid")
        q = self.mass_kg * (h_liq - self.h_specific)
        rec = self.add_heat(q, reason="thaw")
        return rec


class GasPiston:
    """0-D ideal gas model comparison; explicitly NOT SPH liquid water."""

    def __init__(self, moles: float, temperature_k: float, volume_m3: float,
                 gamma: float = 1.4):
        self.n = moles
        self.T = temperature_k
        self.V = volume_m3
        self.gamma = gamma
        self.Cv = R_GAS / (gamma - 1.0)
        self.Cp = self.Cv + R_GAS
        self.ledger: List[Dict] = []

    def pressure(self) -> float:
        return self.n * R_GAS * self.T / self.V

    def internal_energy(self) -> float:
        return self.n * self.Cv * self.T

    def isothermal_to(self, v2: float) -> Dict:
        W = self.n * R_GAS * self.T * math.log(v2 / self.V)
        Q = W
        self.V = v2
        rec = dict(mode="isothermal", Q=Q, W=W, dU=0.0, T=self.T, V=self.V)
        self.ledger.append(rec)
        return rec

    def adiabatic_to(self, v2: float) -> Dict:
        T1, V1 = self.T, self.V
        T2 = T1 * (V1 / v2) ** (self.gamma - 1.0)
        W = self.n * R_GAS * (T1 - T2) / (self.gamma - 1.0)
        U1 = self.internal_energy_of(self.n, T1, self.gamma)
        self.T, self.V = T2, v2
        U2 = self.internal_energy()
        rec = dict(mode="adiabatic", Q=0.0, W=W, dU=U2 - U1, T=T2, V=v2)
        self.ledger.append(rec)
        return rec

    @staticmethod
    def internal_energy_of(n: float, T: float, gamma: float = 1.4) -> float:
        return n * R_GAS / (gamma - 1.0) * T

    def internal_energy(self) -> float:
        return self.internal_energy_of(self.n, self.T, self.gamma)


# ---------------------------------------------------------------------------
# 1-D enthalpy conduction with phase change vs Neumann one-phase Stefan
# Synthetic material explicitly marked: NOT water game numbers.
# ---------------------------------------------------------------------------
@dataclass
class StefanSynthetic:
    rho: float = 1000.0       # kg/m3
    cp: float = 2000.0        # J/kgK (both phases)
    k: float = 10.0           # W/mK
    L: float = 1.0e5          # J/kg
    Tm: float = 273.15        # K

    @property
    def alpha(self) -> float:
        return self.k / (self.rho * self.cp)


def stefan_enthaply_1d(mat: StefanSynthetic, nx: int, dx: float,
                       tw_offset: float, t_end: float, dt_frac: float = 0.3):
    """Explicit enthalpy finite-volume on [0, nx*dx]; Dirichlet Tw at x=0,
    insulated at right; initial solid at Tm (H=0). Returns front position (m)."""
    rho, cp, k, L, Tm = mat.rho, mat.cp, mat.k, mat.L, mat.Tm
    Tw = Tm + tw_offset
    H = np.zeros(nx)  # J/m3, reference 0 at solid Tm
    rhoL = rho * L
    alpha = mat.alpha
    dt = dt_frac * dx * dx / alpha
    nsteps = int(math.ceil(t_end / dt))
    dt = t_end / nsteps
    def temp(Harr):
        return np.where(Harr <= 0.0, Tm + Harr / (rho * cp),
                        np.where(Harr < rhoL, Tm,
                                 Tm + (Harr - rhoL) / (rho * cp)))
    # initial flux spike layer: let solver evolve from zero liquid at Tm
    for _ in range(nsteps):
        T = temp(H)
        # interface fluxes q = -k dT/dx (positive to +x)
        q = np.empty(nx + 1)
        q[0] = k * (Tw - T[0]) / (dx * 0.5)       # boundary -> cell 0
        q[1:nx] = -k * (T[1:] - T[:-1]) / dx
        q[nx] = 0.0                                 # insulated right
        H = H + dt / dx * (q[:-1] - q[1:])
    frac = np.clip(H / rhoL, 0.0, 1.0)
    centers = (np.arange(nx) + 0.5) * dx
    # front at liquid fraction 0.5 crossing, interpolate
    idx = np.where(frac >= 0.5)[0]
    if idx.size == 0:
        front = 0.0
    elif idx[-1] == nx - 1:
        front = centers[-1]
    else:
        i = idx[-1]
        f0 = frac[i]; f1 = frac[i + 1]
        t = (0.5 - f0) / (f1 - f0) if f1 != f0 else 0.5
        front = centers[i] + t * dx
    return dict(front_m=float(front), steps=nsteps, dt=dt, dx=dx,
                H=H, frac=frac, centers=centers,
                front_neumann_m=stefan_front_neumann(t_end, alpha, cp * tw_offset / L))


def stefan_front_neumann(t: float, alpha: float, ste: float) -> float:
    from .oracles import stefan_front
    return stefan_front(t, alpha, ste)


# ---------------------------------------------------------------------------
# Rune channels adapter (only heat, impulse, gravity, time; resonance fixed 1)
# ---------------------------------------------------------------------------
def apply_rune_heat(state: PhaseState, q_j: float, resonance: float = 1.0) -> dict:
    return state.add_heat(q_j * resonance, reason="rune_heat")


def apply_rune_impulse(state: PhaseState, impulse_vec, resonance: float = 1.0) -> dict:
    return state.add_impulse(np.asarray(impulse_vec, dtype=float) * resonance)


def apply_rune_gravity(state: PhaseState, dt_s: float, g: float = G_STD,
                       resonance: float = 1.0) -> None:
    state.apply_gravity(dt_s * resonance, g)


def advance_time(state: PhaseState, dt_s: float | None = None) -> None:
    if dt_s is not None:
        state.advance_position(dt_s)
