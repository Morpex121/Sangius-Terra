"""Conservative REST volume reservoir proxy (proposed adapter, no particle copy)."""
from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Dict, List

from .config import G_STD, RHO0


@dataclass
class Reservoir:
    area: float                      # tank cross-section area m^2
    density: float = RHO0
    mass_kg: float = 0.0
    temperature_k: float = 293.15
    enthalpy_j: float = 0.0          # total enthalpy relative to reference (J)
    g: float = G_STD
    # identification / ownership (prototype)
    volume_id: str = "res-0"
    revision: int = 0
    ledger: List[Dict] = field(default_factory=list)

    @property
    def height(self) -> float:
        return self.mass_kg / (self.density * self.area) if self.area > 0 else 0.0

    @property
    def volume_m3(self) -> float:
        return self.mass_kg / self.density

    @property
    def bottom_pressure(self) -> float:
        return hydrostatic(self.density, self.g, self.height, 0.0)

    def pressure_at(self, z_from_bottom: float) -> float:
        return hydrostatic(self.density, self.g, self.height, z_from_bottom)

    def potential_energy(self) -> float:
        # uniform liquid, COM at h/2
        return self.mass_kg * self.g * self.height * 0.5

    def uniform_metrics(self) -> dict:
        # REST has no velocity/surface perturbation by construction
        return dict(surface_std=0.0, max_speed=0.0, hydrostatic_rel_error=0.0)

    def remove_mass(self, m: float) -> dict:
        if m < 0 or m > self.mass_kg + 1e-12:
            raise ValueError("remove_mass out of range")
        m = min(m, self.mass_kg)
        frac = m / self.mass_kg if self.mass_kg > 0 else 0.0
        h_before = self.enthalpy_j
        self.mass_kg -= m
        self.enthalpy_j -= frac * h_before
        self.revision += 1
        rec = dict(event="RemoveMass", mass=m, volume=m / self.density,
                   enthalpy=frac * h_before, temperature_k=self.temperature_k)
        self.ledger.append(rec)
        return rec

    def add_mass(self, m: float, enthalpy_j: float = 0.0, temperature_k: float | None = None) -> None:
        if m < 0:
            raise ValueError("add_mass negative")
        if temperature_k is not None:
            self.temperature_k = temperature_k
        self.mass_kg += m
        self.enthalpy_j += enthalpy_j
        self.revision += 1
        self.ledger.append(dict(event="AddMass", mass=m, volume=m / self.density,
                                enthalpy=enthalpy_j, temperature_k=self.temperature_k))

    def drain_step(self, dt: float, cd: float, hole_area: float,
                   nsub: int = 200) -> dict:
        """Integrate Torricelli ODE with RK4 substeps, tracking energy flux ledger.

        dh/dt = -(Cd*A_h/A) * sqrt(2*g*h), clamped at h=0.
        Specific outflow energy = g*h (Bernoulli: pressure work + jet KE).
        """
        if dt <= 0 or cd <= 0 or hole_area <= 0 or self.mass_kg <= 0:
            return dict(mass_out=0.0, energy_out_j=0.0, steps=0)
        h = self.height
        k = cd * hole_area / self.area
        mass_out = 0.0
        energy_out = 0.0
        sub_dt = dt / nsub
        for _ in range(nsub):
            h0 = h
            if h0 <= 0.0:
                break
            def f(hh):
                return -k * math.sqrt(max(2.0 * self.g * max(hh, 0.0), 0.0))
            k1 = f(h0)
            k2 = f(max(h0 + 0.5 * sub_dt * k1, 0.0))
            k3 = f(max(h0 + 0.5 * sub_dt * k2, 0.0))
            k4 = f(max(h0 + sub_dt * k3, 0.0))
            hn = h0 + sub_dt * (k1 + 2 * k2 + 2 * k3 + k4) / 6.0
            if hn < 0.0:
                # time to empty in this substep: linear approximation on h (ODE
                # integrable analytically; use exact within remaining time)
                # dh/dt=-C sqrt(h): sqrt(hn)=sqrt(h0)-0.5*C*dt
                c = k * math.sqrt(2.0 * self.g)
                t_rem = 2.0 * math.sqrt(h0) / c if c > 0 else sub_dt
                dm = self.density * self.area * h0
                hn = 0.0
                # energy out for complete drain over this tiny interval
                # integral g h dm = g * rho*A * h0^2/2
                energy_out += self.g * self.density * self.area * 0.5 * h0 * h0
                mass_out += dm
                h = 0.0
                break
            dm = self.density * self.area * (h0 - hn)
            # exact integration of g*h over the removed mass in this substep:
            # average h weighted linearly -> (h0+hn)/2 (tiny step)
            energy_out += self.g * 0.5 * (h0 + hn) * dm
            mass_out += dm
            h = hn
        self.mass_kg = self.density * self.area * h
        self.revision += 1
        rec = dict(event="DrainStep", dt=dt, mass_out=mass_out, energy_out_j=energy_out,
                   height=h)
        self.ledger.append(rec)
        return rec


def hydrostatic(rho: float, g: float, h: float, z: float = 0.0) -> float:
    return rho * g * (h - z)


def pressure_integral_buoyancy(depth_top: float, depth_bottom: float, width: float,
                               rho: float, g: float) -> float:
    """Vertical buoyancy on a rectangular 2-D body spanning depth [depth_top,
    depth_bottom] below free surface, per unit y-depth: (p_bottom-p_top)*width."""
    p_bottom = rho * g * depth_bottom
    p_top = rho * g * depth_top
    return (p_bottom - p_top) * width
