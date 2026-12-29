"""SPF-AM-UNIFIED-MATTER-CORE-1 portable CPU reference core (no UE dependencies).

Research/reference candidate only. Not production acceptance. SI doubles.
Fault-injection parameters exist ONLY for mutation tests; default None is the real path.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
from dataclasses import dataclass, field
from typing import Any, Dict, List, Optional, Sequence, Tuple

SCHEMA_VERSION = "mc.state.v1"
R_GAS = 8.314462618

# Approved property authority: Game/docs/data/materials.csv rows (owner freeze: SPF catalog target authority).
# fields: density, cp_s, cp_l, cp_g, t_melt, t_boil, Lf, Lv, kth
APPROVED_PROPERTIES: Dict[str, Dict[str, float]] = {
    "Water": {
        "density_kg_m3": 1000.0, "cp_solid": 2217.0, "cp_liquid": 4217.0, "cp_gas": 2067.0,
        "t_melt_K": 273.0, "t_boil_K": 373.0, "Lf": 350016.0, "Lv": 2350080.0, "kth": 0.6,
    },
    "Copper": {
        "density_kg_m3": 8960.0, "cp_solid": 889.0, "cp_liquid": 1153.0, "cp_gas": 973.0,
        "t_melt_K": 1358.0, "t_boil_K": 0.0, "Lf": 493136.0, "Lv": 6921350.0, "kth": 401.0,
    },
    "Granite": {
        "density_kg_m3": 2700.0, "cp_solid": 769.0, "cp_liquid": 852.0, "cp_gas": 462.0,
        "t_melt_K": 1500.0, "t_boil_K": 0.0, "Lf": 369090.0, "Lv": 2690900.0, "kth": 2.5,
    },
}

# Legacy MakeWaterProfile() hardcoded values (Game/Source/Game/Materials/MaterialProfile.h).
LEGACY_WATER: Dict[str, float] = {
    "density_kg_m3": 1000.0, "cp_solid": 2090.0, "cp_liquid": 4217.0, "cp_gas": 2020.0,
    "t_melt_K": 273.15, "t_boil_K": 373.15, "Lf": 334000.0, "Lv": 2260000.0, "kth": 0.6,
}

# Rune field constants extracted from RuneEffects.h / RuneMatrix.cpp (pinned in Rune-Cause evidence).
RUNES: Dict[str, Dict[str, Any]] = {
    "Fehu": {"dp_T": 100.0, "dLight": 50.0},
    "Isa": {"dp_T": -100.0, "dEntropy": 0.02},
    "Raidho": {"dV": 10.0},
}
PAIRS: Dict[Tuple[str, str], Dict[str, float]] = {
    ("Fehu", "Fehu"): {"T": 50.0, "Light": 25.0},
    ("Isa", "Isa"): {"T": -50.0, "Entropy": 0.02},
    ("Raidho", "Raidho"): {"V": 20.0},
    ("Fehu", "Raidho"): {"T": 50.0, "V": 50.0},
    ("Raidho", "Fehu"): {"T": 30.0, "V": 30.0},
    ("Isa", "Raidho"): {"T": -30.0, "V": 30.0},
    ("Raidho", "Isa"): {"T": -20.0, "V": 20.0},
}
TRIPLES: Dict[Tuple[str, str, str], Dict[str, float]] = {
    ("Fehu", "Fehu", "Isa"): {"T": 200.0},
    ("Isa", "Isa", "Fehu"): {"T": -200.0},
    ("Fehu", "Isa", "Fehu"): {"T": 150.0, "ShockMult": 1.5},
    ("Isa", "Fehu", "Isa"): {"T": -150.0, "ShockMult": 1.5},
    ("Fehu", "Raidho", "Fehu"): {"V": 100.0, "Light": 100.0},
    ("Isa", "Raidho", "Isa"): {"T": -50.0, "V": 80.0},
    ("Raidho", "Fehu", "Raidho"): {"T": 40.0, "V": 60.0},
    ("Raidho", "Isa", "Raidho"): {"T": -40.0, "V": 60.0},
    ("Raidho", "Raidho", "Fehu"): {"T": 30.0, "V": 120.0},
    ("Raidho", "Raidho", "Isa"): {"T": -30.0, "V": 120.0},
}
FEHU_ISA_PAIR_TRIGGERS_SHOCK = {("Fehu", "Isa"), ("Isa", "Fehu")}
ENV_DEFAULT = {"Material": "Stone", "brittleness": 0.8, "fracture_threshold": 50.0, "HC": 1.0, "humidity": 0.0, "MagicBackground": 0.0, "resistance": 0.0}


class MatterError(Exception):
    def __init__(self, code: str, message: str):
        self.code = code
        self.message = message
        super().__init__(f"{code}: {message}")


def properties_for(material_id: str, source: str = "approved", fault: Optional[str] = None) -> Dict[str, float]:
    """Return a property record. Unknown material/source -> structured error, no silent fallback."""
    if fault == "wrong_property_source" and material_id == "Water":
        source = "legacy"
    if material_id == "Water" and source == "legacy":
        return dict(LEGACY_WATER)
    if source not in ("approved", "legacy"):
        raise MatterError("INVALID_PROPERTY_SOURCE", f"unknown source {source!r}")
    try:
        return dict(APPROVED_PROPERTIES[material_id])
    except KeyError:
        raise MatterError("UNKNOWN_MATERIAL", f"material {material_id!r} not in approved catalog subset")


def _anchors(P: Dict[str, float]) -> Dict[str, float]:
    cp_s, cp_l, cp_g = P["cp_solid"], P["cp_liquid"], P["cp_gas"]
    tm, tb = P["t_melt_K"], P["t_boil_K"]
    lf, lv = P["Lf"], P["Lv"]
    melt_valid = tm > 0.0
    boil_valid = (tb > 0.0) and (not melt_valid or tb > tm)
    hm0 = cp_s * tm if melt_valid else 0.0
    hm1 = hm0 + lf if melt_valid else 0.0
    if melt_valid and boil_valid:
        hb0 = hm1 + cp_l * (tb - tm)
        hb1 = hb0 + lv
    elif boil_valid and not melt_valid:
        hb0 = cp_l * tb
        hb1 = hb0 + lv
    else:
        hb0 = hm1
        hb1 = hm1
    return {"cp_s": cp_s, "cp_l": cp_l, "cp_g": cp_g, "tm": tm, "tb": tb, "lf": lf, "lv": lv,
            "melt_valid": melt_valid, "boil_valid": boil_valid, "hm0": hm0, "hm1": hm1, "hb0": hb0, "hb1": hb1}


def enthalpy_of_temperature(T_K: float, P: Dict[str, float]) -> float:
    if not math.isfinite(T_K) or T_K < 0.0:
        raise MatterError("INVALID_TEMPERATURE", f"T={T_K!r}")
    A = _anchors(P)
    if not A["melt_valid"]:
        if not A["boil_valid"] or T_K <= A["tb"]:
            return A["cp_l"] * T_K
        return A["hb1"] + A["cp_g"] * (T_K - A["tb"])
    if T_K <= A["tm"]:
        return A["cp_s"] * T_K
    if not A["boil_valid"] or T_K <= A["tb"]:
        return A["hm1"] + A["cp_l"] * (T_K - A["tm"])
    return A["hb1"] + A["cp_g"] * (T_K - A["tb"])


def state_from_enthalpy(h: float, P: Dict[str, float], fault: Optional[str] = None) -> Dict[str, Any]:
    if not math.isfinite(h) or h < 0.0:
        raise MatterError("INVALID_ENTHALPY", f"h={h!r}")
    A = _anchors(P)
    if fault == "wrong_phase" and A["melt_valid"] and A["hm0"] <= h < A["hm1"]:
        return {"temperature_K": A["tm"], "phase": "Liquid", "solid_fraction": 0.0, "liquid_fraction": 1.0, "gas_fraction": 0.0}
    if not A["melt_valid"]:
        if not A["boil_valid"] or h < A["hb0"]:
            T = h / A["cp_l"]
            return {"temperature_K": T, "phase": "Liquid", "solid_fraction": 0.0, "liquid_fraction": 1.0, "gas_fraction": 0.0}
        if h < A["hb1"]:
            gas = (h - A["hb0"]) / A["lv"]
            return {"temperature_K": A["tb"], "phase": "Liquid", "solid_fraction": 0.0, "liquid_fraction": 1.0 - gas, "gas_fraction": gas}
        T = A["tb"] + (h - A["hb1"]) / A["cp_g"]
        return {"temperature_K": T, "phase": "Gas", "solid_fraction": 0.0, "liquid_fraction": 0.0, "gas_fraction": 1.0}
    if h < A["hm0"]:
        T = h / A["cp_s"]
        return {"temperature_K": T, "phase": "Solid", "solid_fraction": 1.0, "liquid_fraction": 0.0, "gas_fraction": 0.0}
    if h < A["hm1"]:
        sf = (A["hm1"] - h) / A["lf"] if A["lf"] > 0 else 1.0
        sf = min(1.0, max(0.0, sf))
        return {"temperature_K": A["tm"], "phase": "Solid", "solid_fraction": sf, "liquid_fraction": 1.0 - sf, "gas_fraction": 0.0}
    if not A["boil_valid"] or h < A["hb0"]:
        T = A["tm"] + (h - A["hm1"]) / A["cp_l"]
        return {"temperature_K": T, "phase": "Liquid", "solid_fraction": 0.0, "liquid_fraction": 1.0, "gas_fraction": 0.0}
    if h < A["hb1"]:
        gf = (h - A["hb0"]) / A["lv"] if A["lv"] > 0 else 1.0
        gf = min(1.0, max(0.0, gf))
        return {"temperature_K": A["tb"], "phase": "Liquid", "solid_fraction": 0.0, "liquid_fraction": 1.0 - gf, "gas_fraction": gf}
    T = A["tb"] + (h - A["hb1"]) / A["cp_g"]
    return {"temperature_K": T, "phase": "Gas", "solid_fraction": 0.0, "liquid_fraction": 0.0, "gas_fraction": 1.0}


@dataclass
class Component:
    material_id: str
    mass_kg: float
    specific_enthalpy_J_per_kg: float
    source: str = "approved"
    damage: float = 0.0
    plastic_deformation: float = 0.0

    def canonical(self) -> Dict[str, Any]:
        return {"material_id": self.material_id, "mass_kg": self.mass_kg,
                "specific_enthalpy_J_per_kg": self.specific_enthalpy_J_per_kg, "source": self.source,
                "damage": self.damage, "plastic_deformation": self.plastic_deformation}


@dataclass
class MatterState:
    state_id: str
    revision: int
    components: List[Component]
    volume_m3: float = 1.0e-3
    com_m: Tuple[float, float, float] = (0.0, 0.0, 0.0)
    momentum_kg_m_s: Tuple[float, float, float] = (0.0, 0.0, 0.0)
    spin_L_kg_m2_s: Tuple[float, float, float] = (0.0, 0.0, 0.0)
    inertia_kg_m2: Tuple[float, float, float] = (1.0, 1.0, 1.0)  # diagonal about COM for rotational energy/L
    omega_rad_s: Tuple[float, float, float] = (0.0, 0.0, 0.0)
    lineage: List[str] = field(default_factory=list)
    bonds: List[Dict[str, Any]] = field(default_factory=list)
    ledger: List[Dict[str, Any]] = field(default_factory=list)
    schema_version: str = SCHEMA_VERSION
    fault: Optional[str] = None  # mutation-test injection only; None on real path

    def mass_kg(self) -> float:
        return math.fsum(c.mass_kg for c in self.components)

    def enthalpy_J(self) -> float:
        return math.fsum(c.mass_kg * c.specific_enthalpy_J_per_kg for c in self.components)

    def density_kg_m3(self) -> float:
        if self.volume_m3 <= 0:
            raise MatterError("INVALID_VOLUME", "volume must be > 0")
        return self.mass_kg() / self.volume_m3

    def temperature_K(self) -> float:
        # Primary component thermal readout (homogeneous core); multi-component reports per-component in summary.
        if not self.components:
            raise MatterError("INVALID_STATE", "no components")
        c = self.components[0]
        P = properties_for(c.material_id, c.source if c.source in ("approved", "legacy") else "approved")
        return state_from_enthalpy(c.specific_enthalpy_J_per_kg, P)["temperature_K"]

    def thermal_summary(self) -> Dict[str, Any]:
        out = []
        for c in self.components:
            src = c.source if c.source != "approved" else "approved"
            P = properties_for(c.material_id, src)
            s = state_from_enthalpy(c.specific_enthalpy_J_per_kg, P, self.fault)
            out.append({"material_id": c.material_id, "mass_kg": c.mass_kg,
                        "specific_enthalpy_J_per_kg": c.specific_enthalpy_J_per_kg,
                        "enthalpy_J": c.mass_kg * c.specific_enthalpy_J_per_kg,
                        "phase": s["phase"], "temperature_K": s["temperature_K"],
                        "solid_fraction": s["solid_fraction"], "liquid_fraction": s["liquid_fraction"],
                        "gas_fraction": s["gas_fraction"], "damage": c.damage,
                        "plastic_deformation": c.plastic_deformation, "source": src})
        return {"schema_version": self.schema_version, "state_id": self.state_id, "revision": self.revision,
                "mass_kg": self.mass_kg(), "volume_m3": self.volume_m3, "density_kg_m3": self.density_kg_m3(),
                "total_enthalpy_J": self.enthalpy_J(), "temperature_K": self.temperature_K(),
                "com_m": list(self.com_m), "momentum_kg_m_s": list(self.momentum_kg_m_s),
                "linear_momentum_magnitude": math.sqrt(sum(x * x for x in self.momentum_kg_m_s)),
                "angular_momentum_about_origin_kg_m2_s": list(self.angular_momentum_about_origin()),
                "spin_L_kg_m2_s": list(self.spin_L_kg_m2_s), "omega_rad_s": list(self.omega_rad_s),
                "inertia_kg_m2": list(self.inertia_kg_m2), "lineage": list(self.lineage), "bonds": list(self.bonds),
                "components": out}

    def angular_momentum_about_origin(self) -> Tuple[float, float, float]:
        cx, cy, cz = self.com_m
        px, py, pz = self.momentum_kg_m_s
        lx, ly, lz = cy * pz - cz * py, cz * px - cx * pz, cx * py - cy * px
        return (lx + self.spin_L_kg_m2_s[0], ly + self.spin_L_kg_m2_s[1], lz + self.spin_L_kg_m2_s[2])

    def kinetic_energy_J(self) -> float:
        m = self.mass_kg()
        if m <= 0:
            raise MatterError("INVALID_MASS", "mass must be > 0")
        px, py, pz = self.momentum_kg_m_s
        trans = 0.5 * (px * px + py * py + pz * pz) / m
        rot = 0.5 * sum(self.inertia_kg_m2[i] * self.omega_rad_s[i] ** 2 for i in range(3))
        return trans + rot

    def canonical(self) -> Dict[str, Any]:
        return {
            "schema_version": self.schema_version, "state_id": self.state_id, "revision": self.revision,
            "components": [c.canonical() for c in self.components], "volume_m3": self.volume_m3,
            "com_m": list(self.com_m), "momentum_kg_m_s": list(self.momentum_kg_m_s),
            "spin_L_kg_m2_s": list(self.spin_L_kg_m2_s), "inertia_kg_m2": list(self.inertia_kg_m2),
            "omega_rad_s": list(self.omega_rad_s), "lineage": list(self.lineage),
            "bonds": list(self.bonds), "ledger": list(self.ledger),
        }

    def to_json(self) -> str:
        return json.dumps(self.canonical(), sort_keys=True, separators=(",", ":"), allow_nan=False)

    def clone(self) -> "MatterState":
        return copy.deepcopy(self)

    @staticmethod
    def from_temperature(material_id: str, mass_kg: float, T_K: float, source: str = "approved",
                         state_id: str = "mc:body:1", volume_m3: Optional[float] = None,
                         fault: Optional[str] = None) -> "MatterState":
        if not math.isfinite(mass_kg) or mass_kg <= 0.0:
            raise MatterError("INVALID_MASS", f"mass={mass_kg!r}")
        P = properties_for(material_id, source, fault)
        h = enthalpy_of_temperature(T_K, P)
        if volume_m3 is None:
            volume_m3 = mass_kg / P["density_kg_m3"]
        return MatterState(state_id=state_id, revision=0,
                           components=[Component(material_id, mass_kg, h, "legacy" if (fault == "wrong_property_source" and material_id == "Water") else source)],
                           volume_m3=volume_m3, fault=fault)

    def add_heat(self, Q_J: float, source_tag: str = "External", operation_id: str = "op", fault: Optional[str] = None) -> Dict[str, Any]:
        if not math.isfinite(Q_J):
            raise MatterError("NONFINITE_HEAT", f"Q={Q_J!r}")
        m = self.mass_kg()
        if m <= 0:
            raise MatterError("INVALID_MASS", "mass must be > 0")
        Qeff = Q_J
        if fault == "wrong_unit_kJ":
            Qeff = Q_J * 1000.0
        if fault == "double_count_heat":
            Qeff = Q_J * 2.0
        # Single-component thermal path; heterogeneous states distribute by mass fraction (declared policy).
        for c in self.components:
            dh = Qeff * (c.mass_kg / m) / c.mass_kg
            if c.specific_enthalpy_J_per_kg + dh < 0.0:
                raise MatterError("REFUSED_NEGATIVE_ENTHALPY", "heat removal below reference state h=0 refused atomically")
        rev0 = self.revision
        for c in self.components:
            c.specific_enthalpy_J_per_kg += Qeff * (c.mass_kg / m) / c.mass_kg
        self.revision += 1
        entry = {"event": "AddHeat", "source": source_tag, "delta_energy_J": Qeff, "delta_mass_kg": 0.0,
                 "revision_before": rev0, "revision_after": self.revision, "operation_id": operation_id}
        self.ledger.append(entry)
        return entry


def contact_step(a: MatterState, b: MatterState, dt_s: float, conductance_W_per_K: float,
                 operation_id: str = "contact", fault: Optional[str] = None) -> Dict[str, Any]:
    """Symmetric energy-conserving explicit contact step (no overshoot clamp; dt refinement tested)."""
    if dt_s <= 0 or conductance_W_per_K < 0:
        raise MatterError("INVALID_CONTACT_PARAM", "dt>0, conductance>=0 required")
    Ta, Tb = a.temperature_K(), b.temperature_K()
    dT = Ta - Tb
    if dT == 0.0 or conductance_W_per_K == 0.0:
        return {"Q_hot_to_cold_J": 0.0, "Ta_before": Ta, "Tb_before": Tb, "Ta_after": Ta, "Tb_after": Tb}
    Q = conductance_W_per_K * dT * dt_s
    if Q > 0:
        hot, cold = a, b
    else:
        hot, cold = b, a
        Q = -Q
    if fault == "double_count_heat":
        hot.add_heat(Q, "Contact", operation_id)   # WRONG: heats both bodies (creates energy)
        cold.add_heat(Q, "Contact", operation_id)
    else:
        hot.add_heat(-Q, "Contact", operation_id)
        cold.add_heat(Q, "Contact", operation_id)
    return {"Q_hot_to_cold_J": Q, "Ta_before": Ta, "Tb_before": Tb,
            "Ta_after": a.temperature_K(), "Tb_after": b.temperature_K()}


def merge_inelastic(a: MatterState, b: MatterState, operation_id: str, bond_kind: str = "BOND",
                    fault: Optional[str] = None) -> MatterState:
    """Inelastic mechanical join. Mechanical join != mixing/chemical reaction: components stay tagged."""
    if bond_kind not in ("CONTACT", "BOND", "SEPARATE"):
        raise MatterError("INVALID_BOND_KIND", bond_kind)
    ma, mb = a.mass_kg(), b.mass_kg()
    if ma <= 0 or mb <= 0:
        raise MatterError("INVALID_MASS", "merge parts must have positive mass")
    m = ma + mb
    pa, pb = a.momentum_kg_m_s, b.momentum_kg_m_s
    p = (pa[0] + pb[0], pa[1] + pb[1], pa[2] + pb[2])
    com = tuple((ma * a.com_m[i] + mb * b.com_m[i]) / m for i in range(3))
    La, Lb = a.angular_momentum_about_origin(), b.angular_momentum_about_origin()
    Ltot = (La[0] + Lb[0], La[1] + Lb[1], La[2] + Lb[2])
    # New inertia about COM (parallel-axis sum; isotropic bodies declared diagonal).
    ra, rb = a.com_m, b.com_m
    def dab2(u, v): return sum((u[i] - v[i]) ** 2 for i in range(3))
    inew = []
    for i in range(3):
        inew.append(a.inertia_kg_m2[i] + b.inertia_kg_m2[i] + ma * dab2(ra, com) + mb * dab2(rb, com))
    # inelastic: rotation uses existing spin L about new COM for energy accounting
    Lorb = (com[1] * p[2] - com[2] * p[1], com[2] * p[0] - com[0] * p[2], com[0] * p[1] - com[1] * p[0])
    Lspin = (Ltot[0] - Lorb[0], Ltot[1] - Lorb[1], Ltot[2] - Lorb[2])
    omega = tuple(Lspin[i] / inew[i] if inew[i] > 0 else 0.0 for i in range(3))
    K_before = a.kinetic_energy_J() + b.kinetic_energy_J()
    K_after = 0.5 * (p[0] ** 2 + p[1] ** 2 + p[2] ** 2) / m + 0.5 * sum(inew[i] * omega[i] ** 2 for i in range(3))
    if fault == "double_count_heat":
        K_diss = K_before - K_after
        thermal_add = 2.0 * K_diss  # WRONG: double-count kinetic loss
    else:
        K_diss = K_before - K_after
        thermal_add = K_diss
    if K_diss < -1e-9:
        raise MatterError("REFUSED_ENERGY_CREATION", f"inelastic merge K_after>K_before: {K_diss}")
    K_diss = max(0.0, K_diss)
    comps: List[Component] = []
    for ca, cb in zip(a.components, b.components):
        pass  # no-op; components merged below
    # Component policy: keep mechanical provenance; group same-material thermal fields only if both single-component.
    if len(a.components) == 1 and len(b.components) == 1 and a.components[0].material_id == b.components[0].material_id:
        ca, cb = a.components[0], b.components[0]
        hnew = (ma * ca.specific_enthalpy_J_per_kg + mb * cb.specific_enthalpy_J_per_kg + thermal_add) / m
        dmg = 0.0 if fault == "damage_reset" else max(ca.damage, cb.damage)
        plast = 0.0 if fault == "damage_reset" else max(ca.plastic_deformation, cb.plastic_deformation)
        comps = [Component(ca.material_id, m, hnew, ca.source, dmg, plast)]
    else:
        # Heterogeneous join: per-component enthalpy carried; thermal_add distributed by mass fraction.
        for c, owner_mass in [(c, ma) for c in a.components] + [(c, mb) for c in b.components]:
            dh = thermal_add * (c.mass_kg / m) / c.mass_kg
            dmg = 0.0 if fault == "damage_reset" else c.damage
            plast = 0.0 if fault == "damage_reset" else c.plastic_deformation
            comps.append(Component(c.material_id, c.mass_kg, c.specific_enthalpy_J_per_kg + dh, c.source, dmg, plast))
    new_id = "mc:merge:" + hashlib.sha256((operation_id + "|" + "|".join(sorted([a.state_id, b.state_id]))).encode()).hexdigest()[:16]
    bonds = list(a.bonds) + list(b.bonds) + [{"a": a.state_id, "b": b.state_id, "kind": bond_kind, "strength": "NOT_MODELED"}]
    lineage = sorted(set(list(a.lineage) + list(b.lineage) + [a.state_id, b.state_id]))
    out = MatterState(state_id=new_id, revision=max(a.revision, b.revision),
                      components=comps, volume_m3=a.volume_m3 + b.volume_m3, com_m=com,  # type: ignore[arg-type]
                      momentum_kg_m_s=p, spin_L_kg_m2_s=Lspin, inertia_kg_m2=tuple(inew),  # type: ignore[arg-type]
                      omega_rad_s=omega, lineage=lineage, bonds=bonds,
                      ledger=list(a.ledger) + list(b.ledger) + [
                          {"event": "InelasticMerge", "source": "InelasticMerge(kinetic->internal)",
                           "delta_energy_J": thermal_add, "kinetic_loss_J": K_diss,
                           "work_J": 0.0, "delta_mass_kg": 0.0,
                           "revision_before": max(a.revision, b.revision),
                           "revision_after": max(a.revision, b.revision) + 1, "operation_id": operation_id}])
    out.revision = max(a.revision, b.revision) + 1
    return out


def tombstone_delete(state: MatterState, operation_id: str, reason: str = "dust") -> Dict[str, Any]:
    """Explicit deletion: mass is NOT silently lost; it is recorded in a tombstone ledger record."""
    if not state.components or state.mass_kg() <= 0:
        raise MatterError("INVALID_STATE", "tombstone requires positive mass state")
    return {"event": "TombstoneDelete", "source": "ExplicitDelete", "delta_energy_J": 0.0,
            "delta_mass_kg": -state.mass_kg(), "tombstone_mass_kg": state.mass_kg(),
            "state_id": state.state_id, "reason": reason, "operation_id": operation_id,
            "revision_before": state.revision, "revision_after": state.revision + 1}


def split_by_fraction(state: MatterState, fractions: Sequence[float], operation_id: str,
                      child_com: Optional[Sequence[Sequence[float]]] = None,
                      fault: Optional[str] = None) -> List[MatterState]:
    if len(fractions) < 2:
        raise MatterError("INVALID_SPLIT", "at least two children required")
    if any((not math.isfinite(f)) or f <= 0.0 for f in fractions):
        raise MatterError("INVALID_SPLIT", "fractions must be finite positive")
    total = math.fsum(fractions)
    if abs(total - 1.0) > 1e-12:
        raise MatterError("REFUSED_FRACTION_SUM", f"fractions sum {total} != 1")
    m = state.mass_kg()
    children: List[MatterState] = []
    for idx, f in enumerate(fractions):
        cm = m * f
        if fault == "mass_loss" and idx == 0:
            cm = m * f * 0.99  # WRONG: loses 1% of first child mass
        comps = [Component(c.material_id, cm * (c.mass_kg / m), c.specific_enthalpy_J_per_kg,
                           c.source, c.damage, c.plastic_deformation) for c in state.components]
        if child_com is not None:
            com = tuple(child_com[idx])
        else:
            com = tuple(state.com_m[i] + (idx - (len(fractions) - 1) / 2.0) * 0.1 for i in range(3))
        cid = "mc:split:" + hashlib.sha256((operation_id + "|" + state.state_id + f"|{idx}").encode()).hexdigest()[:16]
        children.append(MatterState(state_id=cid, revision=state.revision + 1, components=comps,
                                    volume_m3=state.volume_m3 * f, com_m=com,  # type: ignore[arg-type]
                                    momentum_kg_m_s=tuple(x * f for x in state.momentum_kg_m_s),  # type: ignore[arg-type]
                                    spin_L_kg_m2_s=(0.0, 0.0, 0.0),
                                    inertia_kg_m2=tuple(x * f for x in state.inertia_kg_m2),  # type: ignore[arg-type]
                                    omega_rad_s=state.omega_rad_s, lineage=state.lineage + [state.state_id],
                                    bonds=[], ledger=list(state.ledger) + [
                                        {"event": "Split", "source": "Split", "delta_energy_J": 0.0,
                                         "delta_mass_kg": 0.0, "revision_before": state.revision,
                                         "revision_after": state.revision + 1, "operation_id": operation_id}]))
    return children


class StateStore:
    """Single-owner transaction store: prepare/commit/abort, revision check, idempotent replay."""
    def __init__(self) -> None:
        self.states: Dict[str, MatterState] = {}
        self.ops: Dict[str, Dict[str, Any]] = {}
        self.prepared: Dict[str, Dict[str, Any]] = {}

    def put_initial(self, s: MatterState) -> None:
        self.states[s.state_id] = s.clone()

    def prepare(self, tx_id: str, base_revision: int, payload: Dict[str, Any]) -> str:
        canonical = json.dumps(payload, sort_keys=True, separators=(",", ":"), allow_nan=False)
        self.prepared[tx_id] = {"base_revision": base_revision, "payload": payload, "hash": hashlib.sha256(canonical.encode()).hexdigest()}
        return self.prepared[tx_id]["hash"]

    def commit(self, tx_id: str, fault: Optional[str] = None) -> Dict[str, Any]:
        if tx_id not in self.prepared:
            raise MatterError("TX_NOT_PREPARED", tx_id)
        prep = self.prepared[tx_id]
        if tx_id in self.ops:
            if fault == "repeated_transaction":
                # WRONG: apply payload a second time instead of idempotent replay
                pass
            else:
                prev = self.ops[tx_id]
                if prev["hash"] != prep["hash"]:
                    raise MatterError("REFUSED_TX_CONFLICT", "same tx id different payload")
                return {"status": "NOOP_EXACT_REPLAY", "tx_id": tx_id, "result": prev["result"]}
        payload = prep["payload"]
        op = payload.get("op")
        sid = payload.get("state_id")
        state = self.states.get(sid)
        if state is None:
            raise MatterError("UNKNOWN_STATE", str(sid))
        if fault not in ("stale_revision", "repeated_transaction") and state.revision != prep["base_revision"]:
            raise MatterError("REFUSED_STALE_REVISION", f"base {prep['base_revision']} current {state.revision}")
        # Execute on copy for atomic rollback.
        work = state.clone()
        if op == "add_heat":
            entry = work.add_heat(payload["Q_J"], payload.get("source", "External"), tx_id)
            new_state = work
            result = {"state": new_state.canonical(), "entry": entry}
        elif op == "merge":
            other = self.states.get(payload["other_state_id"])
            if other is None:
                raise MatterError("UNKNOWN_STATE", str(payload["other_state_id"]))
            new_state = merge_inelastic(work, other.clone(), tx_id, payload.get("bond_kind", "BOND"))
            new_state.state_id = sid  # single-owner target slot for this transaction family
            new_state.revision = state.revision + 1
            result = {"state": new_state.canonical()}
        elif op == "split":
            children = split_by_fraction(work, payload["fractions"], tx_id, payload.get("child_com"))
            new_state = work
            new_state.revision = state.revision + 1
            result = {"children": [c.canonical() for c in children]}
        else:
            raise MatterError("UNKNOWN_OP", str(op))
        # commit atomically
        if op == "merge":
            self.states[sid] = new_state
            self.states.pop(payload["other_state_id"], None)
        else:
            self.states[sid] = new_state
        if op == "split":
            for c in [MatterState.from_canonical(cd) for cd in result["children"]]:
                self.states[c.state_id] = c
        self.ops[tx_id] = {"hash": prep["hash"], "result": result}
        del self.prepared[tx_id]
        return {"status": "COMMITTED", "tx_id": tx_id, "result": result}

    def abort(self, tx_id: str) -> Dict[str, Any]:
        if tx_id in self.prepared:
            del self.prepared[tx_id]
            return {"status": "ABORTED", "tx_id": tx_id}
        return {"status": "NOT_PREPARED", "tx_id": tx_id}


# Helper to rebuild state from canonical (for split results in store)
def _from_canonical(cls, d: Dict[str, Any]) -> MatterState:
    return MatterState(
        state_id=d["state_id"], revision=d["revision"],
        components=[Component(**c) for c in d["components"]],
        volume_m3=d["volume_m3"], com_m=tuple(d["com_m"]),
        momentum_kg_m_s=tuple(d["momentum_kg_m_s"]), spin_L_kg_m2_s=tuple(d["spin_L_kg_m2_s"]),
        inertia_kg_m2=tuple(d["inertia_kg_m2"]), omega_rad_s=tuple(d["omega_rad_s"]),
        lineage=list(d["lineage"]), bonds=list(d["bonds"]), ledger=list(d["ledger"]),
        schema_version=d.get("schema_version", SCHEMA_VERSION))
MatterState.from_canonical = classmethod(_from_canonical)


# ---------------- Rune field parity model (Fehu/Isa/Raidho subset) ----------------
def apply_rune_chain(chain: Sequence[Tuple[str, float]], initial: Optional[Dict[str, float]] = None,
                     env: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    S = {"Temperature": 293.15, "Entropy": 0.5, "LightFlux": 0.0, "Velocity": 0.0,
         "ThermalShock": 0.0, "ThermalShockRequested": False, "ThermalShockMultiplier": 1.0}
    if initial:
        S.update(initial)
    E = dict(ENV_DEFAULT)
    if env:
        E.update(env)
    peak = trough = S["Temperature"]
    for name, mag in chain:
        if name not in RUNES:
            raise MatterError("UNKNOWN_OPERATOR", name)
        r = RUNES[name]
        S["Temperature"] += r.get("dp_T", 0.0) * mag
        S["LightFlux"] += r.get("dLight", 0.0) * mag
        S["Entropy"] += r.get("dEntropy", 0.0) * mag
        if "dV" in r:
            S["Velocity"] += r["dV"] * mag
        peak = max(peak, S["Temperature"]); trough = min(trough, S["Temperature"])
    for i in range(len(chain) - 1):
        key = (chain[i][0], chain[i + 1][0])
        if key in FEHU_ISA_PAIR_TRIGGERS_SHOCK:
            S["ThermalShockRequested"] = True
        eff = PAIRS.get(key)
        if eff:
            S["Temperature"] += eff.get("T", 0.0)
            S["LightFlux"] += eff.get("Light", 0.0)
            S["Entropy"] += eff.get("Entropy", 0.0)
            S["Velocity"] += eff.get("V", 0.0)
        peak = max(peak, S["Temperature"]); trough = min(trough, S["Temperature"])
    for i in range(len(chain) - 2):
        key3 = (chain[i][0], chain[i + 1][0], chain[i + 2][0])
        eff = TRIPLES.get(key3)
        if eff:
            S["Temperature"] += eff.get("T", 0.0)
            S["LightFlux"] += eff.get("Light", 0.0)
            S["Velocity"] += eff.get("V", 0.0)
            if "ShockMult" in eff:
                S["ThermalShockMultiplier"] = eff["ShockMult"]
        peak = max(peak, S["Temperature"]); trough = min(trough, S["Temperature"])
    if S["ThermalShockRequested"]:
        S["ThermalShock"] = (peak - trough) * E["brittleness"] * S["ThermalShockMultiplier"]
        S["ThermalShockRequested"] = False
        S["ThermalShockMultiplier"] = 1.0
    S["Entropy"] = min(1.0, max(0.0, S["Entropy"]))
    S["Temperature"] = max(0.0, S["Temperature"])
    return {"field": S, "peak_K": peak, "trough_K": trough, "env": E}


def rune_cast_heat(chain: Sequence[Tuple[str, float]], mass_kg: float, start_T_K: float,
                   material_id: str = "Water", env: Optional[Dict[str, Any]] = None,
                   source: str = "approved", fault: Optional[str] = None) -> Dict[str, Any]:
    """Mirror URuneEffectSolver::BuildEffectPackage heat mapping onto the explicit state core."""
    res = apply_rune_chain(chain, {"Temperature": start_T_K}, env)
    E = res["env"]
    delta_field_T = res["field"]["Temperature"] - start_T_K
    factor = 1.0 - max(0.0, min(E.get("resistance", 0.0), 0.8))
    mb = max(0.0, min(1.0, E.get("MagicBackground", 0.0)))
    magic_weight = 1.0 / max(1.0 - 0.5 * mb, 0.25)
    eff_hc = max(0.1, E["HC"] * (1.0 + E.get("humidity", 0.0)))
    target_delta_K = delta_field_T * factor * magic_weight / eff_hc
    P = properties_for(material_id, source, fault)
    T_target = max(0.0, start_T_K + target_delta_K)
    h0 = enthalpy_of_temperature(start_T_K, P)
    h1 = enthalpy_of_temperature(T_target, P)
    Q = mass_kg * (h1 - h0)
    st = MatterState.from_temperature(material_id, mass_kg, start_T_K, source, fault=fault)
    st.add_heat(Q, "Cast", "rune-cast", fault=fault)
    return {"chain": [list(c) for c in chain], "field": res["field"], "thermal_shock": res["field"]["ThermalShock"],
            "target_delta_K": target_delta_K, "Q_J": Q, "before": MatterState.from_temperature(material_id, mass_kg, start_T_K, source).thermal_summary(),
            "after": st.thermal_summary()}
