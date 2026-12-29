"""Conservative fine<->coarse control-volume transfer."""

from __future__ import annotations

import math
from dataclasses import dataclass

from .common import require_nonnegative


@dataclass
class FineVolume:
    volume_m3: float
    mass_kg: float
    heat_capacity_J_K: float
    H_J: float
    species_moles: dict[str, float]

    def temperature(self) -> float:
        return self.H_J / self.heat_capacity_J_K


def make_fine_chain(n: int, volume_m3: float = 0.01, mass_kg: float = 10.0, cp: float = 1000.0) -> list[FineVolume]:
    out: list[FineVolume] = []
    for i in range(n):
        t = 300.0 + 50.0 * math.sin(math.pi * (i + 0.5) / n)
        c = mass_kg * cp
        # species fixture proportional to volume (density 2 mol/m^3 N2, 0.5 mol/m^3 O2)
        moles = {"N2": 2.0 * volume_m3, "O2": 0.5 * volume_m3}
        out.append(FineVolume(volume_m3=volume_m3, mass_kg=mass_kg, heat_capacity_J_K=c, H_J=c * t, species_moles=moles))
    return out


def coarsen(vols: list[FineVolume], factor: int, drop_remainder: bool = False) -> list[FineVolume]:
    if factor < 2:
        raise ValueError("factor >= 2")
    out: list[FineVolume] = []
    for start in range(0, len(vols), factor):
        group = vols[start:start + factor]
        if len(group) < factor and drop_remainder:
            continue
        v = sum(x.volume_m3 for x in group)
        m = sum(x.mass_kg for x in group)
        c = sum(x.heat_capacity_J_K for x in group)
        h = sum(x.H_J for x in group)
        species = sorted(group[0].species_moles)
        mol = {s: sum(x.species_moles.get(s, 0.0) for x in group) for s in species}
        out.append(FineVolume(volume_m3=v, mass_kg=m, heat_capacity_J_K=c, H_J=h, species_moles=mol))
    return out


def refine(coarse: list[FineVolume], factor: int, template_volumes: list[FineVolume] | None = None) -> list[FineVolume]:
    out: list[FineVolume] = []
    for idx, c in enumerate(coarse):
        for sub in range(factor):
            frac = 1.0 / factor
            if template_volumes is not None:
                start = idx * factor
                if start + sub < len(template_volumes):
                    v = template_volumes[start + sub].volume_m3
                    v_ref = sum(template_volumes[start:start + factor][k].volume_m3 for k in range(len(template_volumes[start:start + factor])))
                    frac = v / v_ref if v_ref > 0 else 1.0 / factor
                    out.append(FineVolume(
                        volume_m3=v,
                        mass_kg=c.mass_kg * frac,
                        heat_capacity_J_K=c.heat_capacity_J_K * frac,
                        H_J=c.H_J * frac,
                        species_moles={s: n * frac for s, n in c.species_moles.items()},
                    ))
                    continue
            out.append(FineVolume(
                volume_m3=c.volume_m3 * frac,
                mass_kg=c.mass_kg * frac,
                heat_capacity_J_K=c.heat_capacity_J_K * frac,
                H_J=c.H_J * frac,
                species_moles={s: n * frac for s, n in c.species_moles.items()},
            ))
    return out


def totals(vols: list[FineVolume]) -> dict[str, float]:
    species = sorted(vols[0].species_moles) if vols else []
    return {
        "mass": sum(v.mass_kg for v in vols),
        "volume": sum(v.volume_m3 for v in vols),
        "enthalpy": sum(v.H_J for v in vols),
        "heat_capacity": sum(v.heat_capacity_J_K for v in vols),
        "species": {s: sum(v.species_moles.get(s, 0.0) for v in vols) for s in species},
    }


def closure_rel(before: dict, after: dict) -> dict:
    def r(a: float, b: float) -> float:
        return abs(a - b) / max(abs(b), 1e-30)
    species = sorted(set(before["species"]) | set(after["species"]))
    return {
        "mass": r(after["mass"], before["mass"]),
        "volume": r(after["volume"], before["volume"]),
        "enthalpy": r(after["enthalpy"], before["enthalpy"]),
        "species": {s: r(after["species"].get(s, 0.0), before["species"].get(s, 0.0)) for s in species},
    }


def max_coarse_temp_error(coarse: list[FineVolume], fine: list[FineVolume], factor: int) -> float:
    err = 0.0
    for ci, c in enumerate(coarse):
        group = fine[ci * factor:(ci + 1) * factor]
        if not group:
            continue
        t_fine = sum(v.H_J for v in group) / sum(v.heat_capacity_J_K for v in group)
        t_coarse = c.H_J / c.heat_capacity_J_K
        err = max(err, abs(t_coarse - t_fine))
    return err
