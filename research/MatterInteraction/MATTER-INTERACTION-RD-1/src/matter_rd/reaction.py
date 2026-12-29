"""Element-conserving reaction fixture and safe abstract fire/heat cascade."""

from __future__ import annotations

import math
from dataclasses import dataclass, field

from .common import Refused, digest, require_finite, require_nonnegative

ATOMS = {
    "CH4": {"C": 1, "H": 4},
    "O2": {"O": 2},
    "CO2": {"C": 1, "O": 2},
    "H2O": {"H": 2, "O": 1},
    "N2": {},
}
ATOMIC_MASS_G = {"C": 12.011, "H": 1.008, "O": 15.999, "N": 14.007}
# Element-consistent fixture masses (CL-03): sum of atomic masses in ATOMS.
MOLAR_MASS_G = {
    sp: (sum(count * ATOMIC_MASS_G[el] for el, count in atoms.items()) if atoms else 2.0 * ATOMIC_MASS_G["N"])
    for sp, atoms in ATOMS.items()
}
Q_CH4 = 802300.0
CP_MOLAR = {"CH4": 35.7, "O2": 29.4, "N2": 29.1, "CO2": 37.1, "H2O": 33.6}


def element_totals(moles: dict[str, float]) -> dict[str, float]:
    totals: dict[str, float] = {}
    for sp, n in moles.items():
        for el, count in ATOMS[sp].items():
            totals[el] = totals.get(el, 0.0) + n * count
    return {el: totals.get(el, 0.0) for el in ("C", "H", "O")}


def mass_kg(moles: dict[str, float]) -> float:
    return sum(n * MOLAR_MASS_G[sp] * 1e-3 for sp, n in moles.items())


@dataclass
class Reactor:
    moles: dict[str, float]
    generation: int = 1
    applied_events: set[str] = field(default_factory=set)
    heat_total_J: float = 0.0
    total_extent_mol: float = 0.0
    mutation: str | None = None

    def __post_init__(self) -> None:
        for sp, n in self.moles.items():
            if sp not in ATOMS:
                raise Refused("UNKNOWN_SPECIES", sp)
            require_nonnegative(n, sp)

    def state_dict(self) -> dict:
        return {
            "generation": self.generation,
            "moles": {sp: self.moles.get(sp, 0.0) for sp in sorted(ATOMS)},
            "heat_total_J": self.heat_total_J,
            "total_extent_mol": self.total_extent_mol,
        }

    def state_hash(self) -> str:
        return digest(self.state_dict())

    def _validate(self, event_id: str, generation: int, max_extent: float) -> None:
        if generation != self.generation and self.mutation != "stale_event_apply":
            raise Refused("STALE_EVENT", f"event generation {generation} != {self.generation}")
        if event_id in self.applied_events:
            raise Refused("DUPLICATE_EVENT", event_id)
        require_nonnegative(max_extent, "max_extent")

    def apply_methane(self, max_extent: float, event_id: str, generation: int) -> float:
        self._validate(event_id, generation, max_extent)
        n_ch4 = self.moles.get("CH4", 0.0)
        n_o2 = self.moles.get("O2", 0.0)
        extent = min(float(max_extent), n_ch4, n_o2 / 2.0)
        extent = max(0.0, extent)
        if extent > 0.0:
            self.moles["CH4"] = n_ch4 - extent
            self.moles["O2"] = n_o2 - 2.0 * extent
            self.moles["CO2"] = self.moles.get("CO2", 0.0) + extent
            if self.mutation != "reaction_without_elements":
                self.moles["H2O"] = self.moles.get("H2O", 0.0) + 2.0 * extent
            q = extent * Q_CH4
            if self.mutation == "double_heat":
                self.heat_total_J += 2.0 * q
            else:
                self.heat_total_J += q
            self.total_extent_mol += extent
        self.applied_events.add(event_id)
        return extent

    def add_heat_direct(self, q_j: float, event_id: str, generation: int) -> None:
        """Typed event path used for duplicate/stale/negative negative tests."""
        if generation != self.generation and self.mutation != "stale_event_apply":
            raise Refused("STALE_EVENT", f"event generation {generation} != {self.generation}")
        if event_id in self.applied_events:
            raise Refused("DUPLICATE_EVENT", event_id)
        q = require_finite(q_j, "heat_j")
        if q < 0.0:
            raise Refused("NEGATIVE_INPUT", "heat_j")
        self.heat_total_J += q
        self.applied_events.add(event_id)


@dataclass
class GasCell:
    volume_m3: float
    moles: dict[str, float]
    U_J: float
    temperature_K: float = 300.0

    def heat_capacity(self) -> float:
        c = sum(n * CP_MOLAR[sp] for sp, n in self.moles.items())
        return max(c, 1e-12)

    def recompute_temperature(self) -> None:
        self.temperature_K = self.U_J / self.heat_capacity()

    def chemical_energy(self) -> float:
        return self.moles.get("CH4", 0.0) * Q_CH4

    def total_energy(self) -> float:
        return self.U_J + self.chemical_energy()


@dataclass
class FireCascade:
    cells: list[GasCell]
    edge_G_W_K: float
    dt_s: float
    t_ign_K: float = 600.0
    rate_cap_per_s: float = 5.0
    mutation: str | None = None
    initial_elements: dict[str, float] = field(default_factory=dict)
    initial_mass_kg: float = 0.0
    initial_total_energy: float = 0.0

    def __post_init__(self) -> None:
        agg: dict[str, float] = {sp: 0.0 for sp in ATOMS}
        total_m = 0.0
        total_e = 0.0
        for c in self.cells:
            for sp in ATOMS:
                agg[sp] += c.moles.get(sp, 0.0)
            total_m += mass_kg(c.moles)
            total_e += c.total_energy()
        self.initial_elements = element_totals(agg)
        self.initial_mass_kg = total_m
        self.initial_total_energy = total_e

    def step(self) -> None:
        n = len(self.cells)
        extents = [0.0] * n
        for i, c in enumerate(self.cells):
            if c.temperature_K >= self.t_ign_K:
                n_ch4 = c.moles.get("CH4", 0.0)
                n_o2 = c.moles.get("O2", 0.0)
                cap = min(n_ch4, n_o2 / 2.0, self.rate_cap_per_s * n_ch4 * self.dt_s)
                extents[i] = max(0.0, cap)
        for i, c in enumerate(self.cells):
            ext = extents[i]
            if ext > 0.0:
                c.moles["CH4"] -= ext
                c.moles["O2"] -= 2.0 * ext
                c.moles["CO2"] = c.moles.get("CO2", 0.0) + ext
                c.moles["H2O"] = c.moles.get("H2O", 0.0) + 2.0 * ext
                q = Q_CH4 * ext
                if self.mutation == "double_apply_heat":
                    q *= 2.0
                c.U_J += q
                c.recompute_temperature()
        # archived conduction fluxes from post-reaction state
        delta_u = [0.0] * n
        for i in range(n - 1):
            qi = self.edge_G_W_K * (self.cells[i].temperature_K - self.cells[i + 1].temperature_K) * self.dt_s
            delta_u[i] -= qi
            delta_u[i + 1] += qi
        for i, c in enumerate(self.cells):
            c.U_J += delta_u[i]
            c.recompute_temperature()

    def run(self, steps: int) -> dict:
        burned_trace = []
        for _ in range(steps):
            self.step()
        moles_agg: dict[str, float] = {sp: 0.0 for sp in ATOMS}
        for c in self.cells:
            for sp in ATOMS:
                moles_agg[sp] += c.moles.get(sp, 0.0)
        elements_now = element_totals(moles_agg)
        m_now = sum(mass_kg(c.moles) for c in self.cells)
        e_now = sum(c.total_energy() for c in self.cells)
        for i, c in enumerate(self.cells):
            burned_trace.append(1.0 - c.moles.get("CH4", 0.0) / 0.15 if i < len(self.cells) else 0.0)
        return {
            "elements_rel": {el: abs(elements_now[el] - self.initial_elements[el]) / max(abs(self.initial_elements[el]), 1e-30) for el in ("C", "H", "O")},
            "mass_rel": abs(m_now - self.initial_mass_kg) / max(abs(self.initial_mass_kg), 1e-30),
            "energy_rel": abs(e_now - self.initial_total_energy) / max(abs(self.initial_total_energy), 1e-30),
            "final_fuel_consumed": [max(0.0, min(1.0, 1.0 - c.moles.get("CH4", 0.0) / 0.15)) for c in self.cells],
            "final_T_K": [c.temperature_K for c in self.cells],
            "total_energy": e_now,
        }
