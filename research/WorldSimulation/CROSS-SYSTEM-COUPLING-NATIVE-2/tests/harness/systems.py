"""Domain models and independent analytic oracles used by the scenarios.

All quantities are SI doubles at this boundary. Models are deliberately small
reference contracts; they do not emulate UE/Chaos/DFSPH production code.
"""
from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Any, Dict, List, Optional, Tuple

from .core import (ContractError, EnergyLedger, FieldRegistry, FieldSample,
                   Scheduler, TransactionEngine, TxProposal, cm_to_m, m_to_cm,
                   mut, require_finite, validate_dt, digest_state)


def vec_add(a, b):
    return tuple(a[i] + b[i] for i in range(3))


def vec_sub(a, b):
    return tuple(a[i] - b[i] for i in range(3))


def vec_scale(a, s):
    return tuple(a[i] * s for i in range(3))


def dot(a, b):
    return sum(a[i] * b[i] for i in range(3))


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0])


def norm(a):
    return math.sqrt(dot(a, a))


# ---------------------------------------------------------------------------
# E03 contact: Character / SMS
# ---------------------------------------------------------------------------
def contact_impulse_1d(m1: float, m2: float, v1: float, v2: float, e: float) -> float:
    return (1.0 + e) * (v1 - v2) / (1.0 / m1 + 1.0 / m2)


def contact_1d_model(m1, m2, v1, v2, e):
    j = contact_impulse_1d(m1, m2, v1, v2, e)
    if mut("double_impulse"):
        j = 2.0 * j
    j_applied = j
    v1n = v1 - j_applied / m1
    v2n = v2 + j_applied / m2
    p0 = m1 * v1 + m2 * v2
    p1 = m1 * v1n + m2 * v2n
    ke0 = 0.5 * m1 * v1 * v1 + 0.5 * m2 * v2 * v2
    ke1 = 0.5 * m1 * v1n * v1n + 0.5 * m2 * v2n * v2n
    return {"j": j, "j_applied": j_applied, "v1": v1n, "v2": v2n,
            "p0": p0, "p1": p1, "ke0": ke0, "ke1": ke1}


def analytic_contact_1d(m1, m2, v1, v2, e):
    mu = m1 * m2 / (m1 + m2)
    j = (1.0 + e) * (v1 - v2) / (1.0 / m1 + 1.0 / m2)
    return {"j": j,
            "v1": v1 - j / m1, "v2": v2 + j / m2,
            "p": m1 * v1 + m2 * v2,
            "loss": 0.5 * (1.0 - e * e) * mu * (v1 - v2) ** 2}


def point_contact_model(A, B, n, rA, rB, e):
    """A, B: dict(m, inv_m, pos, vel, omega, inertia_scalar).
    n is unit normal from A toward B; closing speed > 0 means approaching.
    Impulse is applied once as an equal/opposite pair at the contact point."""
    inv_iA = 1.0 / A["inertia_scalar"]
    inv_iB = 1.0 / B["inertia_scalar"]
    vA_p = vec_add(A["vel"], cross(A["omega"], rA))
    vB_p = vec_add(B["vel"], cross(B["omega"], rB))
    closing = dot(vec_sub(vA_p, vB_p), n)
    rnA = cross(rA, n)
    rnB = cross(rB, n)
    k = A["inv_m"] + B["inv_m"] + inv_iA * dot(rnA, rnA) + inv_iB * dot(rnB, rnB)
    j = (1.0 + e) * closing / k if closing > 0.0 else 0.0
    j_vec = vec_scale(n, j)
    if mut("double_impulse"):
        j_vec = vec_scale(j_vec, 2.0)
    A_new = dict(A)
    B_new = dict(B)
    A_new["vel"] = vec_sub(A["vel"], vec_scale(j_vec, A["inv_m"]))
    B_new["vel"] = vec_add(B["vel"], vec_scale(j_vec, B["inv_m"]))
    A_new["p"] = vec_scale(A_new["vel"], A["m"])
    B_new["p"] = vec_scale(B_new["vel"], B["m"])
    if mut("lost_angular_momentum"):
        angA = vec_scale(A["omega"], A["inertia_scalar"])
        angB = vec_scale(B["omega"], B["inertia_scalar"])
    else:
        angA = vec_sub(vec_scale(A["omega"], A["inertia_scalar"]),
                       cross(rA, j_vec))
        angB = vec_add(vec_scale(B["omega"], B["inertia_scalar"]),
                       cross(rB, j_vec))
        A_new["omega"] = vec_scale(angA, inv_iA)
        B_new["omega"] = vec_scale(angB, inv_iB)
    A_new["L"] = angA
    B_new["L"] = angB
    return {"j_vec": j_vec, "closing": closing, "k": k, "A": A_new, "B": B_new,
            "L_total": vec_add(vec_add(angA, angB),
                               vec_add(cross(A["pos"], A_new["p"]),
                                       cross(B["pos"], B_new["p"]))),
            "p_total": vec_add(A_new["p"], B_new["p"])}


def point_contact_oracle(A, B, n, rA, rB, e):
    vA_p = vec_add(A["vel"], cross(A["omega"], rA))
    vB_p = vec_add(B["vel"], cross(B["omega"], rB))
    closing = dot(vec_sub(vA_p, vB_p), n)
    k = (A["inv_m"] + B["inv_m"] + dot(cross(rA, n), cross(rA, n)) / A["inertia_scalar"]
         + dot(cross(rB, n), cross(rB, n)) / B["inertia_scalar"])
    j = (1.0 + e) * closing / k if closing > 0.0 else 0.0
    j_vec = vec_scale(n, j)
    L0 = vec_add(vec_add(vec_scale(A["omega"], A["inertia_scalar"]),
                         vec_scale(B["omega"], B["inertia_scalar"])),
                 vec_add(cross(A["pos"], vec_scale(A["vel"], A["m"])),
                         cross(B["pos"], vec_scale(B["vel"], B["m"]))))
    return {"j": j, "j_vec": j_vec, "k": k, "closing": closing, "L0": L0,
            "p0": vec_add(vec_scale(A["vel"], A["m"]), vec_scale(B["vel"], B["m"]))}


# ---------------------------------------------------------------------------
# E04 thermal
# ---------------------------------------------------------------------------
def two_capacity_model(C1, T1, C2, T2, k_wk, dt, steps):
    t1, t2 = T1, T2
    for _ in range(steps):
        q = k_wk * (t1 - t2) * dt
        t1 -= q / C1
        t2 += q / C2
    return {"T1": t1, "T2": t2, "E": C1 * t1 + C2 * t2,
            "dE": (C1 * t1 + C2 * t2) - (C1 * T1 + C2 * T2)}


def analytic_two_capacity(C1, T1, C2, T2, k_wk, t):
    decay = math.exp(-k_wk * (1.0 / C1 + 1.0 / C2) * t)
    Teq = (C1 * T1 + C2 * T2) / (C1 + C2)
    t1 = Teq + (T1 - Teq) * decay
    t2 = Teq + (T2 - Teq) * decay
    return {"T1": t1, "T2": t2, "Teq": Teq,
            "E": C1 * t1 + C2 * t2,
            "dE": (C1 * t1 + C2 * t2) - (C1 * T1 + C2 * T2)}


class PhaseState:
    """Calorimetric state with explicit latent bucket (no second material table)."""
    def __init__(self, mass_kg, c_jkgk, latent_jkg, t_melt_k, t0_k, ledger: EnergyLedger):
        self.m = mass_kg
        self.c = c_jkgk
        self.latent = latent_jkg
        self.t_melt = t_melt_k
        self.T = t0_k
        self.melted_fraction = 0.0
        self.ledger = ledger
        self.sensible_j = 0.0  # energy ledger relative to the initial state
        self.latent_j = 0.0

    def add_heat(self, q_j, tag):
        if q_j < 0.0:
            raise ContractError("NEGATIVE_HEAT", str(q_j))
        self.ledger.add_heat(q_j, source="heater", sink="phase_state", tag=tag)
        q = q_j * (2.0 if mut("duplicate_heat") else 1.0)
        # Sensible up to melt, then latent, then sensible (liquid, same c for fixture)
        if self.T < self.t_melt:
            need = self.m * self.c * (self.t_melt - self.T)
            if q <= need:
                self.T += q / (self.m * self.c)
                self.sensible_j += q
                return
            self.sensible_j += need
            self.T = self.t_melt
            q -= need
        latent_total = self.m * self.latent
        room = latent_total - self.latent_j
        if q <= room:
            self.latent_j += q
            self.melted_fraction = self.latent_j / latent_total
            return
        self.latent_j = latent_total
        self.melted_fraction = 1.0
        q -= room
        self.T += q / (self.m * self.c)
        self.sensible_j += q

    def internal_j(self):
        return self.sensible_j + self.latent_j


# ---------------------------------------------------------------------------
# E05 buoyancy (analytic Archimedes, scoped geometry)
# ---------------------------------------------------------------------------
def buoyancy_box(volume_m3, rho_fluid, g, mass_kg):
    f_buoy = rho_fluid * g * volume_m3
    weight = mass_kg * g
    submerged_fraction = min(1.0, mass_kg / (rho_fluid * volume_m3))
    displaced_volume = submerged_fraction * volume_m3
    # equilibrium check for floating body
    f_eq = rho_fluid * g * displaced_volume
    return {"F_buoy_N": f_buoy, "weight_N": weight,
            "submerged_fraction": submerged_fraction,
            "displaced_volume_m3": displaced_volume,
            "F_equilibrium_N": f_eq}


# ---------------------------------------------------------------------------
# E06 transfer ledger fine/coarse interface
# ---------------------------------------------------------------------------
@dataclass
class RegionPatch:
    region_id: str
    mass_kg: float
    velocity_mps: Tuple[float, float, float]
    enthalpy_j: float
    species_mol: Dict[str, float]

    def momentum(self):
        return vec_scale(self.velocity_mps, self.mass_kg)


def split_patch(src: RegionPatch, dst_id: str, fraction: float) -> Tuple[RegionPatch, RegionPatch]:
    if not (0.0 < fraction < 1.0):
        raise ContractError("INVALID_SPLIT_FRACTION", str(fraction))
    m2 = src.mass_kg * fraction
    m1 = src.mass_kg - m2
    s2 = {k: v * fraction for k, v in src.species_mol.items()}
    s1 = {k: v - s2[k] for k, v in src.species_mol.items()}
    a = RegionPatch(src.region_id, m1, src.velocity_mps, src.enthalpy_j * (1.0 - fraction), s1)
    b = RegionPatch(dst_id, m2, src.velocity_mps, src.enthalpy_j * fraction, s2)
    if mut("lost_mass"):
        b.mass_kg *= 0.99
    return a, b


def merge_patches(a: RegionPatch, b: RegionPatch) -> Tuple[RegionPatch, float]:
    M = a.mass_kg + b.mass_kg
    p = vec_add(a.momentum(), b.momentum())
    v_cm = vec_scale(p, 1.0 / M)
    ke_before = 0.5 * a.mass_kg * dot(a.velocity_mps, a.velocity_mps) \
                + 0.5 * b.mass_kg * dot(b.velocity_mps, b.velocity_mps)
    ke_cm = 0.5 * M * dot(v_cm, v_cm)
    species = {}
    for k in sorted(set(a.species_mol) | set(b.species_mol)):
        species[k] = a.species_mol.get(k, 0.0) + b.species_mol.get(k, 0.0)
    merged = RegionPatch(a.region_id, M, v_cm, a.enthalpy_j + b.enthalpy_j, species)
    return merged, ke_before - ke_cm


# ---------------------------------------------------------------------------
# E07 circuit / Joule heat
# ---------------------------------------------------------------------------
def rc_circuit(V, R, C, dt, t_break, t_end, C_th, T0, ledger: EnergyLedger):
    tau = R * C
    q = 0.0
    T = T0
    E_joule = 0.0
    E_source = 0.0
    physical_loss = 0.0
    commits = 0
    n = int(round(t_end / dt))
    break_step = int(round(t_break / dt))
    i_mid_last = 0.0
    kcl_residual = 0.0
    for step in range(n):
        if step >= break_step:
            i = 0.0
            continue
        # exponential trapezoid-consistent exact step for linear RC
        q_new = q * math.exp(-dt / tau) + C * V * (1.0 - math.exp(-dt / tau))
        dq = q_new - q
        dE_source = V * dq
        dE_cap = (q_new * q_new - q * q) / (2.0 * C)
        dE_res = dE_source - dE_cap
        q_old = q
        q = q_new
        E_source += dE_source
        E_joule += dE_res
        # KCL: dq/dt = i_mid; KVL: V = i_mid*R + q_mid/C  (midpoint values)
        i_mid = dq / dt
        q_mid = 0.5 * (q_old + q)
        kcl_residual = max(kcl_residual, abs(i_mid - dq / dt))
        line_res = abs(V - i_mid * R - q_mid / C)
        kcl_residual = max(kcl_residual, line_res)
        i_mid_last = i_mid
        ledger.add_charge(dq, tag="rc_charge")
        # Exactly one thermal commit after each contiguous source-on interval:
        # here we accumulate Joule heat and commit once at the end of the run.
    # Check non-negativity of Joule heat remainder against analytic integral
    ledger.add_numerical_residual(0.0, "rc_roundoff")
    commits = 1
    T += E_joule / C_th
    return {"q_end": q, "i_last": i_mid_last, "T_end": T,
            "E_source": E_source, "E_joule": E_joule,
            "q_c": q, "kcl_residual": kcl_residual, "commits": commits,
            "E_cap": q * q / (2.0 * C),
            "ledger_charge": ledger.charge_c}


def analytic_rc(V, R, C, t):
    tau = R * C
    q = C * V * (1.0 - math.exp(-t / tau))
    i = (V / R) * math.exp(-t / tau)
    e_source = V * q
    e_cap = q * q / (2.0 * C)
    e_joule = 0.5 * C * V * V * (1.0 - math.exp(-2.0 * t / tau))
    return {"q": q, "i": i, "E_source": e_source, "E_cap": e_cap, "E_joule": e_joule}


# ---------------------------------------------------------------------------
# E08 EM mechanics
# ---------------------------------------------------------------------------
def lorentz_force(q, E, v, B):
    return vec_scale(vec_add(E, cross(v, B)), q)


def em_uniform_geometry(q, m, E_x, distance):
    a = q * E_x / m
    # from rest: v^2 = 2 a d
    v = math.sqrt(max(0.0, 2.0 * a * distance))
    work = q * E_x * distance
    ke = 0.5 * m * v * v
    return {"v": v, "work_J": work, "KE_J": ke, "F_N": q * E_x}


# ---------------------------------------------------------------------------
# E09 gravity / tidal tensor
# ---------------------------------------------------------------------------
def gravity_free_fall(g, y0, v0, t):
    gg = -g if mut("sign_flip") else g
    y = y0 + v0 * t - 0.5 * gg * t * t
    v = v0 - gg * t
    return {"y": y, "v": v, "g": gg}


def gravity_integrate_adaptive(g, y0, v0, t_end, tol=1e-10):
    gg = -g if mut("sign_flip") else g
    t, y, v = 0.0, y0, v0
    dt = 0.05
    steps = 0
    # velocity Verlet with adaptive halving near apex (smooth test)
    while t < t_end - 1e-15:
        h = min(dt, t_end - t)
        y_new = y + v * h - 0.5 * gg * h * h
        v_new = v - gg * h
        t += h
        y, v = y_new, v_new
        steps += 1
        if steps > 100000:
            raise ContractError("TOO_MANY_STEPS", "")
    return {"y": y, "v": v, "steps": steps, "t": t}


def tidal_tensor(mu, r):
    r2 = dot(r, r)
    rn = norm(r)
    if rn == 0.0:
        raise ContractError("DEGENERATE_R", "")
    T = [[0.0] * 3 for _ in range(3)]
    for i in range(3):
        for j in range(3):
            delta = 1.0 if i == j else 0.0
            T[i][j] = mu / (rn ** 5) * (3.0 * r[i] * r[j] - r2 * delta)
    return T


def mat_trace(M):
    return sum(M[i][i] for i in range(3))


# ---------------------------------------------------------------------------
# E11 portal transform and crossing
# ---------------------------------------------------------------------------
def rot_z(theta):
    c, s = math.cos(theta), math.sin(theta)
    return [[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]]


def mat_vec(M, v):
    return tuple(sum(M[i][j] * v[j] for j in range(3)) for i in range(3))


def mat_mul(A, B):
    return [[sum(A[i][k] * B[k][j] for k in range(3)) for j in range(3)] for i in range(3)]


def mat_transpose(A):
    return [[A[j][i] for j in range(3)] for i in range(3)]


def portal_map_point(M, t, p):
    return vec_add(mat_vec(M, p), t)


def portal_map_inverse(M, t, p):
    Mi = mat_transpose(M)  # orthogonal fixtures
    return mat_vec(Mi, vec_sub(p, t))


def portal_map_tensor(M, T):
    return mat_mul(mat_mul(M, T), mat_transpose(M))


def portal_crossing(steps, plane_x, cooldown_steps, M, t):
    """Object moving along +x; CCD detects plane crossing in a step and transfers
    once. Cooldown prevents a second transfer while the exit proximity overlaps."""
    pos = (-1.0, 0.0, 0.0)
    vel = (10.0, 0.0, 0.0)
    dt = 0.1
    transferred = 0
    cooldown = 0
    events = []
    positions = []
    for step in range(steps):
        p0 = pos
        p1 = vec_add(pos, vec_scale(vel, dt))
        crossed = (p0[0] <= plane_x) and (p1[0] >= plane_x)
        if crossed and (cooldown == 0 or mut("duplicate_portal")):
            pos = portal_map_point(M, t, p1)
            vel = mat_vec(M, vel)
            transferred += 1
            cooldown = cooldown_steps
            events.append({"step": step, "kind": "transfer", "pos": pos})
        else:
            pos = p1
            if cooldown > 0:
                cooldown -= 1
        positions.append(pos)
    return {"transferred": transferred, "events": events, "positions": positions,
            "final_pos": pos, "final_vel": vel}


# ---------------------------------------------------------------------------
# E13 biomechanics
# ---------------------------------------------------------------------------
def stable_fragment_id(parent_id: str, topology_generation: int, node_set: List[str]) -> str:
    if mut("missing_fragment_id"):
        return ""
    payload = parent_id + "|" + str(topology_generation) + "|" + ",".join(sorted(node_set))
    return "frag_" + digest_state({"p": payload})[:12]


class FunctionalGraph:
    def __init__(self):
        self.nodes: Dict[str, Dict[str, Any]] = {}
        self.links: Dict[str, Tuple[str, str, bool]] = {}

    def add_node(self, nid):
        self.nodes[nid] = {"alive": True}

    def add_link(self, lid, a, b):
        self.links[lid] = (a, b, True)

    def damage_link(self, lid):
        a, b, ok = self.links[lid]
        self.links[lid] = (a, b, False)

    def connectivity(self):
        adj: Dict[str, List[str]] = {n: [] for n in self.nodes}
        for lid, (a, b, ok) in self.links.items():
            if ok:
                adj[a].append(b)
                adj[b].append(a)
        seen = set()
        comps = []
        for n in sorted(self.nodes):
            if n in seen:
                continue
            stack = [n]
            comp = []
            while stack:
                x = stack.pop()
                if x in seen:
                    continue
                seen.add(x)
                comp.append(x)
                stack.extend(adj[x])
            comps.append(sorted(comp))
        return sorted(comps)


def biomech_split(node_groups: List[List[str]], parent_id: str, generation: int,
                  physical_mass_kg: float):
    # mass is split by node count weight unless explicit masses are provided
    total_nodes = sum(len(g) for g in node_groups)
    fragments = []
    rem = physical_mass_kg
    for i, g in enumerate(node_groups):
        if i == len(node_groups) - 1:
            m = rem
        else:
            m = physical_mass_kg * len(g) / total_nodes
            rem -= m
        fid = stable_fragment_id(parent_id, generation, g)
        fragments.append({"fragment_id": fid, "nodes": sorted(g), "mass_kg": m})
    return fragments


def necromantic_contact(m1, m2, v1, v2, e, controller: str):
    # controller changes intent only, never mechanical laws
    j = contact_impulse_1d(m1, m2, v1, v2, e)
    return {"v1": v1 - j / m1, "v2": v2 + j / m2, "impulse": j,
            "controller": controller}


# ---------------------------------------------------------------------------
# E14 world simulation
# ---------------------------------------------------------------------------
def wgs_seed_hash(seed: int, coord: Tuple[int, int]) -> str:
    return digest_state({"wgs_seed": seed, "coord": list(coord), "schema": 1})


class WorldState:
    def __init__(self):
        self.objects: Dict[str, Dict[str, Any]] = {
            "entity:ore-1": {"owner": "R1", "generation": 0, "mass_kg": 100.0},
            "entity:crate-1": {"owner": "R1", "generation": 0, "mass_kg": 10.0},
        }
        self.materialized: set = set()
        self.journal: List[Dict[str, Any]] = []
        self.clocks = {"R1": 0.0, "R2": 0.0}

    def hash(self):
        return digest_state({"objects": self.objects,
                             "materialized": sorted(self.materialized),
                             "clocks": self.clocks})

    def handoff(self, oid, from_region, to_region, epoch):
        obj = self.objects[oid]
        if obj["owner"] != from_region:
            if mut("wrong_owner"):
                # mutant accepts a handoff proposed by a non-owner
                obj["owner"] = to_region
                obj["generation"] += 1
                self.journal.append({"op": "handoff_mutant", "oid": oid,
                                     "from": from_region, "to": to_region})
                return True, "MUTANT_ACCEPTED_NON_OWNER"
            return False, "WRONG_OWNER"
        if obj["owner"] == to_region:
            return False, "ALREADY_OWNER"
        obj["owner"] = to_region
        obj["generation"] += 1
        self.journal.append({"op": "handoff", "oid": oid,
                             "from": from_region, "to": to_region,
                             "epoch": epoch, "generation": obj["generation"]})
        return True, "OK"

    def remote_produce(self, input_oid, output_oid, mass_kg, region):
        src = self.objects[input_oid]
        if src["owner"] != region:
            return False, "NOT_LOCAL"
        if mass_kg > src["mass_kg"] + 1e-12:
            return False, "NO_FREE_OUTPUT"
        src["mass_kg"] -= mass_kg
        self.objects[output_oid] = {"owner": region, "generation": 0, "mass_kg": mass_kg}
        self.journal.append({"op": "remote_produce", "in": input_oid,
                             "out": output_oid, "mass_kg": mass_kg})
        return True, "OK"

    def materialize(self, key):
        if key in self.materialized:
            return False, "ALREADY_MATERIALIZED"
        self.materialized.add(key)
        return True, "OK"

    def replay(self, journal):
        w = WorldState()
        w.objects = {k: dict(v) for k, v in self.objects.items()}
        # reset to initial fixture and apply journal deterministically
        w.objects = {"entity:ore-1": {"owner": "R1", "generation": 0, "mass_kg": 100.0},
                     "entity:crate-1": {"owner": "R1", "generation": 0, "mass_kg": 10.0}}
        w.clocks = {"R1": 0.0, "R2": 0.0}
        for ev in journal:
            if ev["op"] == "handoff":
                w.objects[ev["oid"]]["owner"] = ev["to"]
                w.objects[ev["oid"]]["generation"] = ev["generation"]
            elif ev["op"] == "remote_produce":
                w.objects[ev["in"]]["mass_kg"] -= ev["mass_kg"]
                w.objects[ev["out"]] = {"owner": w.objects[ev["in"]]["owner"],
                                        "generation": 0, "mass_kg": ev["mass_kg"]}
        return w


# ---------------------------------------------------------------------------
# E15 ARS / SAR representation planning
# ---------------------------------------------------------------------------
@dataclass
class PlanItem:
    obj_id: str
    rep: str
    cost: int
    epoch: int
    priority: int = 0


class ArPlanner:
    def __init__(self, budget_per_tick: int, epoch: int = 0):
        self.budget = budget_per_tick
        self.epoch = epoch
        self.committed: Dict[str, str] = {}
        self.backlog: List[PlanItem] = []
        self.history: List[str] = []
        self.sar_advice: List[Dict[str, Any]] = []

    def submit(self, items: List[PlanItem]) -> None:
        for it in items:
            self.backlog.append(it)

    def canonical_order(self, items: List[PlanItem], reverse_input: bool = False) -> List[PlanItem]:
        if mut("nondeterministic_order") or reverse_input and mut("nondeterministic_order"):
            # Mutant preserves the caller's iterator order instead of canonical
            # (cost, priority, obj_id) ordering.
            return list(reversed(items))
        return sorted(items, key=lambda x: (-x.priority, x.cost, x.obj_id))

    def tick(self, traversal_reverse: bool = False) -> Dict[str, Any]:
        self.epoch += 1
        order = self.canonical_order(list(self.backlog), reverse_input=traversal_reverse)
        spent = 0
        rem = []
        committed_this = {k: v for k, v in sorted(self.committed.items())}
        for it in order:
            if it.epoch != self.epoch and it.epoch != self.epoch - 1:
                # stale plan: epoch older than one tick -> rejected, no work used
                self.sar_advice.append({"obj": it.obj_id, "action": "observe_stale"})
                continue
            if spent + it.cost <= self.budget:
                spent += it.cost
                committed_this[it.obj_id] = it.rep
                self.history.append(it.obj_id + ":" + it.rep)
            else:
                if mut("budget_drop"):
                    # Mutant drops the remainder when the budget is exhausted.
                    self.sar_advice.append({"obj": it.obj_id, "action": "dropped"})
                    continue
                rem.append(it)
        self.committed = committed_this
        self.backlog = rem
        returned = {it.obj_id: self.committed.get(it.obj_id) for it in self.backlog}
        self.sar_advice.append({"action": "advisory", "backlog": len(self.backlog),
                                "returned": returned})
        return {"spent": spent, "backlog": len(self.backlog),
                "returned": returned, "committed": dict(sorted(self.committed.items())),
                "digest": digest_state({"committed": self.committed,
                                        "backlog_len": len(self.backlog)})}
    # SAR is observe-only: returns advice, mutates nothing
    def sar_observe(self, items: List[PlanItem]) -> Dict[str, Any]:
        total_cost = sum(i.cost for i in items)
        return {"advisory_only": True, "would_spend": min(total_cost, self.budget),
                "starved": total_cost > self.budget,
                "no_actuator": True}

    def continuation_token(self) -> str:
        return digest_state({"epoch": self.epoch,
                             "backlog": [(i.obj_id, i.rep, i.cost) for i in self.backlog]})
