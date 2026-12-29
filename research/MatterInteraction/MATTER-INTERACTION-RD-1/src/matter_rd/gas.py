"""Isothermal multi-species gas control-volume chain with exact species accounting."""

from __future__ import annotations

import math
from dataclasses import dataclass, field

from .common import Refused, canonical_json, digest, require_finite, require_nonnegative

R_GAS = 8.314462618


@dataclass
class GasVolume:
    volume_m3: float
    moles: dict[str, float]
    temperature_K: float
    fixed: bool = False


@dataclass
class GasChain:
    species: list[str]
    volumes: list[GasVolume]
    conductance_mol_per_Pa_s: float
    generation: int = 1
    applied_events: set[str] = field(default_factory=set)
    boundary_net_mol: dict[str, float] = field(default_factory=dict)
    ledger: list[dict] = field(default_factory=list)
    mutation: str | None = None

    def __post_init__(self) -> None:
        self.boundary_net_mol = {s: 0.0 for s in self.species}
        for v in self.volumes:
            require_nonnegative(v.volume_m3, "volume")
            require_finite(v.temperature_K, "temperature")
            if v.volume_m3 <= 0 or v.temperature_K <= 0:
                raise Refused("INVALID_GAS_VOLUME", "volume/T must be positive")
            for s in self.species:
                v.moles.setdefault(s, 0.0)
                require_nonnegative(v.moles[s], "moles")

    def partial_pressure(self, idx: int, species: str) -> float:
        v = self.volumes[idx]
        return v.moles[species] * R_GAS * v.temperature_K / v.volume_m3

    def pressure(self, idx: int) -> float:
        return sum(self.partial_pressure(idx, s) for s in self.species)

    def total_moles(self, species: str, include_fixed: bool = False) -> float:
        return sum(v.moles[species] for v in self.volumes if include_fixed or not v.fixed)

    def state_dict(self) -> dict:
        return {
            "generation": self.generation,
            "volumes": [
                {"v": v.volume_m3, "T": v.temperature_K, "moles": {s: v.moles[s] for s in self.species}, "fixed": v.fixed}
                for v in self.volumes
            ],
        }

    def state_hash(self) -> str:
        return digest(self.state_dict())

    def _validate_event(self, event_id: str, generation: int) -> None:
        if generation != self.generation:
            raise Refused("STALE_EVENT", f"event generation {generation} != {self.generation}")
        if event_id in self.applied_events:
            raise Refused("DUPLICATE_EVENT", event_id)

    def inject(self, idx: int, species: str, delta_mol: float, event_id: str, generation: int) -> None:
        self._validate_event(event_id, generation)
        n = require_finite(delta_mol, "delta_mol")
        if n < 0.0 and self.mutation != "negative_mass_accept":
            raise Refused("NEGATIVE_MASS", "negative injection amount")
        if species not in self.species or idx < 0 or idx >= len(self.volumes) or self.volumes[idx].fixed:
            raise Refused("INVALID_TARGET", f"{idx}/{species}")
        self.volumes[idx].moles[species] += n
        self.applied_events.add(event_id)
        self.ledger.append({"event": event_id, "node": idx, "species": species, "delta_mol": n})

    def _stable_substep(self, edges: list[tuple[int, int]], bound: float) -> float | None:
        dt_max = None
        for i, j in edges:
            vi, vj = self.volumes[i], self.volumes[j]
            if vi.fixed and vj.fixed:
                continue
            k = self.conductance_mol_per_Pa_s * R_GAS * (
                (0.0 if vi.fixed else vi.temperature_K / vi.volume_m3)
                + (0.0 if vj.fixed else vj.temperature_K / vj.volume_m3)
            )
            if k > 0:
                lim = bound / k
                dt_max = lim if dt_max is None else min(dt_max, lim)
        return dt_max

    def _step_once(self, edges: list[tuple[int, int]], dt: float) -> None:
        delta = [{s: 0.0 for s in self.species} for _ in self.volumes]
        for i, j in edges:
            vi, vj = self.volumes[i], self.volumes[j]
            for s in self.species:
                dn = self.conductance_mol_per_Pa_s * (self.partial_pressure(i, s) - self.partial_pressure(j, s)) * dt
                if dn > 0:
                    dn = min(dn, vi.moles[s])
                elif dn < 0:
                    dn = max(dn, -vj.moles[s])
                delta[i][s] -= dn
                delta[j][s] += dn
                if vi.fixed and not vj.fixed:
                    self.boundary_net_mol[s] += dn
                elif vj.fixed and not vi.fixed:
                    self.boundary_net_mol[s] -= dn
        for idx, v in enumerate(self.volumes):
            if v.fixed:
                continue
            for s in self.species:
                v.moles[s] += delta[idx][s]
                if v.moles[s] < -1e-15:
                    raise AssertionError("negative moles after conservative update")
                if v.moles[s] < 0.0:
                    v.moles[s] = 0.0

    def step(self, dt_s: float, edges: list[tuple[int, int]] | None = None, stability_bound: float = 0.25) -> int:
        require_nonnegative(dt_s, "dt")
        if edges is None:
            edges = [(i, i + 1) for i in range(len(self.volumes) - 1)]
        if not edges or dt_s == 0:
            return 0
        lim = self._stable_substep(edges, stability_bound)
        if lim is None or lim <= 0:
            return 0
        n_sub = max(1, math.ceil(dt_s / lim - 1e-12))
        h = dt_s / n_sub
        for _ in range(n_sub):
            self._step_once(edges, h)
        return n_sub

    def zone_average_equalize(self) -> dict:
        """Monstermos-like one-shot zone averaging (information comparison only)."""
        if any(v.fixed for v in self.volumes):
            raise Refused("FIXED_NODE_IN_ZONE", "zone average needs all-free volumes")
        total_v = sum(v.volume_m3 for v in self.volumes)
        out_moles = {}
        for s in self.species:
            total_n = sum(v.moles[s] for v in self.volumes)
            conc = total_n / total_v
            out_moles[s] = total_n
            for v in self.volumes:
                v.moles[s] = conc * v.volume_m3
        return out_moles

    def state_json(self) -> str:
        return canonical_json(self.state_dict())
