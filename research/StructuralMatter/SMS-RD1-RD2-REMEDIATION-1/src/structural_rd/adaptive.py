"""Candidate D: adaptive structural matter (coarse<->fine, active<->rest) on a
1D chain of material elements with 2D particle microstate for invariant tests.

State ownership: a Segment owns either fine material elements (with current
microstate r/v/T) or a coarse aggregate (moments + residual material history).
Transitions preserve mass, COM, linear/angular momentum, thermal enthalpy,
damage/plastic/broken history, lineage IDs and topology. Microstate (positions,
velocities, temperatures) is reconstructed from stored second moments; the
reconstruction is NOT exact and carries explicit error bounds.
"""
from __future__ import annotations

import copy
from dataclasses import dataclass, field
import numpy as np


@dataclass
class FineElement:
    id: str
    l0: float
    k: float
    strength: float
    mass: float
    r: np.ndarray
    v: np.ndarray
    T: float
    damage: float = 0.0     # 0..1 irreversible
    plastic: float = 0.0    # plastic elongation (m)
    broken: bool = False

    def copy(self):
        return copy.deepcopy(self)


@dataclass
class Segment:
    kind: str  # 'fine' | 'coarse'
    # fine state (kind == 'fine')
    fine: FineElement | None = None
    # coarse state (kind == 'coarse')
    members: list = field(default_factory=list)  # list of FineElement history; None in compact mode
    compact_history: dict | None = None  # compact aggregate+sparse history (no FineElement objects)
    mass: float = 0.0
    com: np.ndarray = field(default_factory=lambda: np.zeros(2))
    vel_com: np.ndarray = field(default_factory=lambda: np.zeros(2))
    L_int: float = 0.0
    I_zz: float = 0.0
    cov: np.ndarray = field(default_factory=lambda: np.zeros((2, 2)))
    enthalpy: float = 0.0
    T_mean: float = 0.0
    T_var: float = 0.0
    l0_total: float = 0.0
    k_eff: float = 0.0
    strength_eff: float = 0.0
    plastic_total: float = 0.0
    damage_integral: float = 0.0
    damage_max: float = 0.0
    cp: float = 1.0
    err_pos: float = 0.0
    err_vel: float = 0.0
    err_temp: float = 0.0
    # reconstruction metadata
    _pattern_T: str = "ramp"
    _omega: float = 0.0
    _gen: int = 0

    @property
    def n_members(self):
        if self.kind == "fine":
            return 1
        if self.compact_history is not None:
            return int(self.compact_history["n"])
        return len(self.members)

    def ids(self):
        if self.kind == "fine":
            return [self.fine.id]
        if self.compact_history is not None:
            return _compact_ids(self.compact_history)
        return [m.id for m in self.members]

    def broken_ids(self):
        if self.kind == "fine":
            return [self.fine.id] if self.fine.broken else []
        if self.compact_history is not None:
            ids = self.ids()
            return [ids[i] for i in self.compact_history.get("broken_idx", [])]
        return [m.id for m in self.members if m.broken]

    def stiffness(self):
        if self.kind == "fine":
            return self.fine.k * (1.0 - self.fine.damage)
        return self.k_eff

    def strength(self):
        if self.kind == "fine":
            return self.fine.strength * (1.0 - self.fine.damage)
        return self.strength_eff

    def rest_length(self):
        return self.fine.l0 if self.kind == "fine" else self.l0_total

    def is_broken(self):
        if self.kind == "fine":
            return self.fine.broken
        if self.compact_history is not None:
            return len(self.compact_history.get("broken_idx", [])) > 0
        return any(m.broken for m in self.members)


def make_fine_chain(n=64, m=1.0, k=1.0e6, l0=0.05, strength=1.0e5,
                    rng=None, generic_micro=False):
    rng = rng or np.random.default_rng(20261219)
    out = []
    x = 0.0
    for i in range(n):
        if generic_micro:
            # arbitrary 2D microstate (non-affine) to exercise reconstruction error
            rr = np.array([x + 0.2 * l0 * rng.normal(), 0.1 * l0 * rng.normal()])
            vv = rng.normal(0.0, 1.0, 2) * 0.5 + np.array([0.1 * i / n, 0.0])
            TT = 300.0 + 20.0 * rng.normal() + 0.5 * i / n
        else:
            rr = np.array([x + 0.5 * l0, 0.0])
            vv = np.zeros(2)
            TT = 300.0
        out.append(Segment(kind="fine", fine=FineElement(
            id=f"E{i:04d}", l0=l0, k=k, strength=strength, mass=m, r=rr, v=vv,
            T=TT)))
        x += l0
    return out


def _weighted_pattern(n, masses):
    """Deterministic zero-weighted-mean, weighted-orthonormal 2-column pattern."""
    mw = masses / np.sum(masses)
    k = np.arange(n, dtype=float)
    u = k - np.sum(mw * k)
    u = u / np.sqrt(max(np.sum(mw * u * u), 1e-30))
    # second pattern: nonlinear (quadratic centered) orthogonalized to u
    q = (k - n / 2.0) ** 2
    q = q - np.sum(mw * q) - np.sum(mw * q * u) * u
    nq = np.sqrt(max(np.sum(mw * q * q), 1e-30))
    if nq < 1e-12:
        # fallback alternating
        q = np.where(np.arange(n) % 2 == 0, 1.0, -1.0)
        q = q - np.sum(mw * q) - np.sum(mw * q * u) * u
        nq = np.sqrt(max(np.sum(mw * q * q), 1e-30))
    q = q / nq
    return np.column_stack([u, q])


def _compact_ids(ch):
    if ch.get("id_pattern") is not None:
        pat = ch["id_pattern"]
        return [f"{pat['prefix']}{pat['start'] + i * pat['step']:0{pat['width']}d}"
                for i in range(int(ch["n"]))]
    return list(ch["ids"])


def _array_or_scalar(vals):
    if len(vals) > 0 and all(v == vals[0] for v in vals):
        return {"uniform": True, "value": vals[0]}
    return {"uniform": False, "values": list(vals)}


def _expand_hist(ch, key):
    spec = ch[key]
    if spec["uniform"]:
        return [spec["value"]] * int(ch["n"])
    return list(spec["values"])


def _make_compact_history(fes):
    ids = [f.id for f in fes]
    pat = None
    # deterministic canonical ID pattern only if exact contiguous zero-padded E####
    if ids and all(x.startswith("E") and x[1:].isdigit() and len(x) == 5 for x in ids):
        nums = [int(x[1:]) for x in ids]
        if nums == list(range(nums[0], nums[0] + len(nums))):
            pat = {"prefix": "E", "start": nums[0], "step": 1, "width": 4}
    n = len(fes)
    dam_sparse = {str(i): float(f.damage) for i, f in enumerate(fes) if f.damage != 0.0}
    plas_sparse = {str(i): float(f.plastic) for i, f in enumerate(fes) if f.plastic != 0.0}
    broken_idx = [i for i, f in enumerate(fes) if f.broken]
    return {
        "n": n, "ids": None if pat is not None else ids, "id_pattern": pat,
        "l0": _array_or_scalar([float(f.l0) for f in fes]),
        "k": _array_or_scalar([float(f.k) for f in fes]),
        "strength": _array_or_scalar([float(f.strength) for f in fes]),
        "mass": _array_or_scalar([float(f.mass) for f in fes]),
        "damage_sparse": dam_sparse, "plastic_sparse": plas_sparse,
        "broken_idx": broken_idx, "topology_ids_count": n,
    }


def _expand_compact_history(ch):
    ids = _compact_ids(ch)
    l0 = _expand_hist(ch, "l0"); k = _expand_hist(ch, "k")
    st = _expand_hist(ch, "strength"); mass = _expand_hist(ch, "mass")
    dam = [0.0] * int(ch["n"]); pl = [0.0] * int(ch["n"])
    bro = [False] * int(ch["n"])
    for i_s, v in ch.get("damage_sparse", {}).items():
        dam[int(i_s)] = float(v)
    for i_s, v in ch.get("plastic_sparse", {}).items():
        pl[int(i_s)] = float(v)
    for i in ch.get("broken_idx", []):
        bro[int(i)] = True
    return ids, l0, k, st, mass, dam, pl, bro


def coarsen(segments, start, end, cp=1.0, mass_loss_fraction=0.0, compact=False):
    """Merge fine segments [start, end) into one coarse segment."""
    if end - start < 2:
        raise ValueError("need at least 2 segments")
    chosen = segments[start:end]
    for s in chosen:
        if s.kind != "fine":
            raise ValueError("coarsen expects fine segments")
        if s.fine.broken:
            raise ValueError("cannot coarsen across a broken element")
    fes = [s.fine for s in chosen]
    n = len(fes)
    ids = [f.id for f in fes]
    l0 = np.array([f.l0 for f in fes])
    k = np.array([f.k for f in fes])
    st = np.array([f.strength for f in fes])
    mass = np.array([f.mass for f in fes]) * (1.0 - mass_loss_fraction)
    r = np.array([f.r for f in fes])
    v = np.array([f.v for f in fes])
    T = np.array([f.T for f in fes])
    D = np.array([f.damage for f in fes])
    pl = np.array([f.plastic for f in fes])
    bk = np.array([f.broken for f in fes])
    M = float(np.sum(mass))
    com = np.sum(mass[:, None] * r, axis=0) / M
    p_tot = np.sum(mass[:, None] * v, axis=0)
    vel_com = p_tot / M
    rel_r = r - com
    rel_v = v - vel_com
    # angular momentum about z (2D scalar): sum m (rx vy - ry vx)
    L_int = float(np.sum(mass * (rel_r[:, 0] * rel_v[:, 1] - rel_r[:, 1] * rel_v[:, 0])))
    I_zz = float(np.sum(mass * np.sum(rel_r * rel_r, axis=1)))
    cov = (mass[:, None, None] * rel_r[:, :, None] * rel_r[:, None, :]).sum(axis=0) / M
    # thermal: H = sum m cp T
    H = float(np.sum(mass * cp * T))
    T_mean = H / (M * cp)
    T_var = float(np.sum(mass * cp * (T - T_mean) ** 2) / (M * cp))
    # effective series stiffness with damage-degraded member stiffness
    kd = k * (1.0 - D)
    k_eff = 1.0 / float(np.sum(1.0 / np.maximum(kd, 1e-30)))
    strength_eff = float(np.min(st * (1.0 - D)))
    # error bounds of microstate reconstruction (defined against deterministic pattern)
    pat = _weighted_pattern(n, mass / max(1.0 - mass_loss_fraction, 1e-12) if False else mass)
    chol = np.linalg.cholesky(cov + 1e-30 * np.eye(2))
    r_rec = com[None, :] + (chol @ pat.T).T
    err_pos = float(np.max(np.linalg.norm(r - r_rec, axis=1)))
    omega = L_int / I_zz if I_zz > 1e-30 else 0.0
    v_rec = vel_com[None, :] + omega * np.column_stack([-rel_r[:, 1], rel_r[:, 0]]) if False else None
    # rigid rotation about reconstructed offsets (matches I_zz and L_int)
    rel_r_rec = r_rec - com
    v_rec = vel_com[None, :] + omega * np.column_stack([-rel_r_rec[:, 1], rel_r_rec[:, 0]])
    err_vel = float(np.max(np.linalg.norm(v - v_rec, axis=1)))
    patT = pat[:, 0]
    T_rec = T_mean + np.sqrt(max(T_var, 0.0)) * patT
    err_temp = float(np.max(np.abs(T - T_rec)))
    # strip microstate from member history (keep material recipe + irreversible history)
    history = []
    if not compact:
        for f in fes:
            h = FineElement(id=f.id, l0=f.l0, k=f.k, strength=f.strength, mass=f.mass,
                            r=np.zeros(2), v=np.zeros(2), T=0.0, damage=f.damage,
                            plastic=f.plastic, broken=f.broken)
            history.append(h)
    ch = _make_compact_history(fes) if compact else None
    seg = Segment(kind="coarse", members=history, compact_history=ch,
                  mass=M, com=com, vel_com=vel_com,
                  L_int=L_int, I_zz=I_zz, cov=cov, enthalpy=H, T_mean=T_mean,
                  T_var=T_var, l0_total=float(np.sum(l0)), k_eff=k_eff,
                  strength_eff=strength_eff, plastic_total=float(np.sum(pl)),
                  damage_integral=float(np.sum(mass * D)),
                  damage_max=float(np.max(D)), cp=cp,
                  err_pos=err_pos, err_vel=err_vel, err_temp=err_temp,
                  _omega=omega)
    # observed reconstruction errors (aliases err_* kept for compatibility; NOT a priori bounds)
    seg.observed_error_pos = err_pos
    seg.observed_error_vel = err_vel
    seg.observed_error_temp = err_temp
    return segments[:start] + [seg] + segments[end:]


def refine(segments, idx, damage_reset_bug=False, mass_gain_bug=0.0):
    """Expand coarse segment at index idx back into fine segments. Microstate is
    reconstructed from stored moments; material history is preserved exactly."""
    s = segments[idx]
    if s.kind != "coarse":
        return list(segments)
    if s.compact_history is not None:
        ids, l0s, ks, sts, masses0, dams, pls, bros = _expand_compact_history(s.compact_history)
        n = len(ids)
        mass = np.array(masses0, dtype=float)
    else:
        mem = s.members
        n = len(mem)
        ids = [m.id for m in mem]
        l0s = [m.l0 for m in mem]; ks = [m.k for m in mem]
        sts = [m.strength for m in mem]; masses0 = [m.mass for m in mem]
        dams = [m.damage for m in mem]; pls = [m.plastic for m in mem]
        bros = [m.broken for m in mem]
        mass = np.array(masses0, dtype=float)
    if mass_gain_bug:
        mass = mass * (1.0 + mass_gain_bug)
    com = s.com.copy()
    pat = _weighted_pattern(n, mass)
    cov = s.cov
    chol = np.linalg.cholesky(cov + 1e-30 * np.eye(2))
    r_rec = com[None, :] + (chol @ pat.T).T
    rel_r = r_rec - com
    omega = s._omega
    v_rec = s.vel_com[None, :] + omega * np.column_stack([-rel_r[:, 1], rel_r[:, 0]])
    T_rec = s.T_mean + np.sqrt(max(s.T_var, 0.0)) * pat[:, 0]
    out = []
    for k in range(n):
        D = 0.0 if damage_reset_bug else dams[k]
        f = FineElement(id=ids[k], l0=l0s[k], k=ks[k], strength=sts[k], mass=float(mass[k]),
                        r=r_rec[k].copy(), v=v_rec[k].copy(), T=float(T_rec[k]),
                        damage=D, plastic=pls[k], broken=bros[k])
        out.append(Segment(kind="fine", fine=f))
    return segments[:idx] + out + segments[idx + 1:]


def set_rest(segments, active_mask):
    """active<->rest marker: rest means no integration, full state retained."""
    for s, a in zip(segments, active_mask):
        s.rest = not bool(a)
    return segments


def invariants(segments, cp=1.0):
    total_m = 0.0
    com_num = np.zeros(2)
    p = np.zeros(2)
    L = 0.0
    H = 0.0
    D_int = 0.0
    D_max = 0.0
    plastic = 0.0
    strength_min = np.inf
    k_series_inv = 0.0
    ids = []
    broken_ids = []
    dof = len(segments)
    n_members = 0
    for s in segments:
        n_members += s.n_members
        if s.kind == "fine":
            f = s.fine
            m = f.mass
            total_m += m
            com_num += m * f.r
            p += m * f.v
            L += m * (f.r[0] * f.v[1] - f.r[1] * f.v[0])
            H += m * cp * f.T
            D_int += m * f.damage
            D_max = max(D_max, f.damage)
            plastic += f.plastic
            strength_min = min(strength_min, f.strength * (1.0 - f.damage))
            k_series_inv += 1.0 / max(f.k * (1.0 - f.damage), 1e-30)
            ids.append(f.id)
            if f.broken:
                broken_ids.append(f.id)
        else:
            total_m += s.mass
            com_num += s.mass * s.com
            p += s.mass * s.vel_com
            L += s.mass * (s.com[0] * s.vel_com[1] - s.com[1] * s.vel_com[0]) + s.L_int
            H += s.enthalpy
            D_int += s.damage_integral
            D_max = max(D_max, s.damage_max)
            plastic += s.plastic_total
            strength_min = min(strength_min, s.strength_eff)
            k_series_inv += 1.0 / max(s.k_eff, 1e-30)
            if s.compact_history is not None:
                ids.extend(s.ids())
                broken_ids.extend(s.broken_ids())
            else:
                for m in s.members:
                    ids.append(m.id)
                    if m.broken:
                        broken_ids.append(m.id)
    com = com_num / total_m if total_m else np.zeros(2)
    return {"mass": float(total_m), "com": com, "momentum": p, "L": float(L),
            "enthalpy": float(H), "damage_integral": float(D_int),
            "damage_max": float(D_max), "plastic_total": float(plastic),
            "strength_min": float(strength_min),
            "k_eff_series": float(1.0 / max(k_series_inv, 1e-30)),
            "ids": ids, "broken_ids": broken_ids, "dof": dof,
            "n_members": n_members}


def solve_elastic_brittle_static(segments, right_disp, auto_refine=False, latency_log=None):
    """Quasi-static series chain, brittle elastic failure. Returns fracture load,
    element id/position at failure, active segments, refine count."""
    segs = [copy.deepcopy(s) for s in segments]
    n_refines = 0
    L0_total = sum(s.rest_length() for s in segs)
    target_strain = right_disp / L0_total
    while True:
        # if any broken element exists -> no load path (already fractured)
        if any(s.is_broken() for s in segs):
            return {"fractured": True, "load": 0.0, "member_id": None,
                    "position": None, "segments": segs, "refines": n_refines}
        k_total_inv = sum(1.0 / s.stiffness() for s in segs)
        k_total = 1.0 / k_total_inv
        F = k_total * right_disp
        # find weakest segment at this force
        strengths = np.array([s.strength() for s in segs])
        w_idx = int(np.argmin(strengths))
        if F <= strengths[w_idx] * (1.0 + 1e-12):
            # elastic equilibrium: no failure yet
            strain = F / k_total / L0_total
            return {"fractured": False, "load": float(F), "strain": float(strain),
                    "member_id": None, "position": None, "segments": segs,
                    "refines": n_refines}
        # failure driven by weakest segment
        s = segs[w_idx]
        if s.kind == "coarse":
            if auto_refine:
                # auto-refine before allowing internal failure (no silent erase)
                t0 = __import__("time").perf_counter()
                segs = refine(segs, w_idx)
                if latency_log is not None:
                    latency_log.append(__import__("time").perf_counter() - t0)
                n_refines += 1
                continue
            else:
                raise RuntimeError("coarse strength reached without auto_refine")
        # break fine element at its strength (force-limited event)
        F_break = s.strength()
        # position: cumulative rest length before this segment
        pos = sum(x.rest_length() for x in segs[:w_idx]) + 0.5 * s.fine.l0
        s.fine.broken = True
        return {"fractured": True, "load": float(F_break),
                "member_id": s.fine.id, "position": float(pos),
                "segments": segs, "refines": n_refines,
                "fracture_strain": float(F_break / k_total / L0_total)}
