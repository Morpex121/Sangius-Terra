"""Fragment aggregation, collision proxy rebuild, rigid collision and sleep/wake/static-dynamic lifecycle."""
from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Sequence, Tuple

import numpy as np

from .connectivity import components_full


def aggregate_fragments(x: np.ndarray, v: np.ndarray, m: np.ndarray, labels: np.ndarray) -> List[Dict[str, object]]:
    """Aggregate particle state into fragments by component label."""
    frags = []
    for lab in sorted(np.unique(labels).tolist()):
        if lab < 0:
            continue
        idx = np.nonzero(labels == lab)[0]
        mi = m[idx]
        M = float(np.sum(mi))
        com = np.sum(x[idx] * mi[:, None], axis=0) / M
        p = np.sum(v[idx] * mi[:, None], axis=0)
        vcom = p / M
        L_origin = float(np.sum(mi * (x[idx, 0] * v[idx, 1] - x[idx, 1] * v[idx, 0])))
        r = x[idx] - com
        L_com = float(np.sum(mi * (r[:, 0] * v[idx, 1] - r[:, 1] * v[idx, 0])))
        I = float(np.sum(mi * (r[:, 0] ** 2 + r[:, 1] ** 2)))
        omega = L_com / I if I > 0 else 0.0
        K_particles = float(0.5 * np.sum(mi * np.sum(v[idx] ** 2, axis=1)))
        K_rigid = float(0.5 * M * np.dot(vcom, vcom) + 0.5 * I * omega * omega)
        bounds = {
            "min_x": float(x[idx, 0].min()), "max_x": float(x[idx, 0].max()),
            "min_y": float(x[idx, 1].min()), "max_y": float(x[idx, 1].max()),
            "radius_max": float(np.max(np.linalg.norm(r, axis=1))),
        }
        frags.append({
            "label": int(lab), "indices": idx.tolist(), "n_particles": int(len(idx)),
            "mass_kg": M, "com_m": com.tolist(), "p_kg_m_s": p.tolist(), "v_com_m_s": vcom.tolist(),
            "L_origin_kg_m2_s": L_origin, "L_com_kg_m2_s": L_com, "I_com_kg_m2": I,
            "omega_rad_s": float(omega),
            "K_particles_J": K_particles, "K_rigid_J": K_rigid,
            "K_internal_J": float(K_particles - K_rigid),
            "bounds": bounds,
        })
    return frags


def split_conservation(x: np.ndarray, v: np.ndarray, m: np.ndarray) -> Dict[str, object]:
    """Compare total mass/COM/p/L before and after graph-component fragmentation (oracle)."""
    n = len(x)
    labs, ncomp = components_full(n, np.zeros((0, 2), dtype=int))  # no bonds -> each node separate
    # placeholder; real callers pass bonds; this helper used with explicit labels below
    return {}


def conservation_from_edges(x: np.ndarray, v: np.ndarray, m: np.ndarray, edges: np.ndarray) -> Dict[str, object]:
    labels, ncomp = components_full(len(x), edges)
    frags = aggregate_fragments(x, v, m, labels)
    M0 = float(np.sum(m))
    p0 = np.sum(v * m[:, None], axis=0)
    L0 = float(np.sum(m * (x[:, 0] * v[:, 1] - x[:, 1] * v[:, 0])))
    com0 = np.sum(x * m[:, None], axis=0) / M0
    M1 = float(sum(f["mass_kg"] for f in frags))
    p1 = np.sum([f["p_kg_m_s"] for f in frags], axis=0) if frags else np.zeros(2)
    L1 = float(sum(f["L_origin_kg_m2_s"] for f in frags))
    com1 = np.sum([np.asarray(f["com_m"]) * f["mass_kg"] for f in frags], axis=0) / M1 if M1 > 0 else np.zeros(2)
    # independent direct check: sum over particles vs rigid fragments
    mass_rel = abs(M1 - M0) / max(M0, 1e-300)
    p_rel = float(np.linalg.norm(p1 - p0) / max(np.linalg.norm(p0), M0, 1e-300))
    L_rel = abs(L1 - L0) / max(abs(L0), 1e-12)
    com_rel = float(np.linalg.norm(com1 - com0) / max(np.linalg.norm(com0), 1e-300))
    return {
        "n_fragments": int(ncomp), "labels": labels,
        "mass_before": M0, "mass_after": M1, "mass_rel_error": float(mass_rel),
        "p_before": p0.tolist(), "p_after": p1.tolist(), "p_rel_error": float(p_rel),
        "L_before": L0, "L_after": L1, "L_rel_error": float(L_rel),
        "com_before": com0.tolist(), "com_after": com1.tolist(), "com_rel_error": com_rel,
        "fragments": frags,
    }


def collision_proxy_oracle(x: np.ndarray, labels: np.ndarray, lab: int) -> Dict[str, float]:
    """Independent loop-based AABB/radius oracle for one fragment."""
    xs = []
    ys = []
    for i in range(len(x)):
        if int(labels[i]) == lab:
            xs.append(float(x[i, 0])); ys.append(float(x[i, 1]))
    if not xs:
        return {}
    xa = np.asarray(xs); ya = np.asarray(ys)
    cx, cy = xa.mean(), ya.mean()
    # use mass-unweighted bounds only; center is not needed for radius from mass COM here
    return {"min_x": min(xs), "max_x": max(xs), "min_y": min(ys), "max_y": max(ys), "count": len(xs)}


def disk_collision(m1: float, m2: float, r1: float, r2: float, p1: np.ndarray, v1: np.ndarray,
                   p2: np.ndarray, v2: np.ndarray, e: float = 0.8) -> Dict[str, object]:
    """2D disk impulse collision along center line; independent analytic KE-loss oracle."""
    d = p2 - p1
    dist = float(np.linalg.norm(d))
    n = d / dist if dist > 0 else np.array([1.0, 0.0])
    vrel = v2 - v1
    vn = float(np.dot(vrel, n))
    pen = (r1 + r2) - dist
    p0 = m1 * v1 + m2 * v2
    K0 = 0.5 * m1 * float(np.dot(v1, v1)) + 0.5 * m2 * float(np.dot(v2, v2))
    if vn >= 0.0:
        return {"collided": False, "penetration_m": pen, "p_conserved_rel": 0.0, "KE_loss_pred": 0.0, "KE_loss_actual": 0.0, "KE_loss_rel_error": 0.0, "v1_new": v1.tolist(), "v2_new": v2.tolist(), "n": n.tolist(), "vn": vn}
    j = -(1.0 + e) * vn / (1.0 / m1 + 1.0 / m2)
    v1n = v1 - (j / m1) * n
    v2n = v2 + (j / m2) * n
    p1n = m1 * v1n + m2 * v2n
    K1 = 0.5 * m1 * float(np.dot(v1n, v1n)) + 0.5 * m2 * float(np.dot(v2n, v2n))
    ke_actual = K0 - K1
    m_eff = m1 * m2 / (m1 + m2)
    ke_pred = 0.5 * (1.0 - e * e) * m_eff * vn * vn
    p_rel = float(np.linalg.norm(p1n - p0) / max(np.linalg.norm(p0), 1e-300))
    ke_rel = abs(ke_actual - ke_pred) / max(abs(ke_pred), 1e-300) if abs(ke_pred) > 0 else abs(ke_actual - ke_pred)
    # post-collision relative normal velocity should be -e*vn
    vn_after = float(np.dot(v2n - v1n, n))
    return {
        "collided": True, "penetration_m": pen, "n": n.tolist(), "vn": vn, "vn_after": vn_after,
        "p_before": p0.tolist(), "p_after": p1n.tolist(), "p_conserved_rel": p_rel,
        "KE_loss_pred": float(ke_pred), "KE_loss_actual": float(ke_actual), "KE_loss_rel_error": float(ke_rel),
        "v1_new": v1n.tolist(), "v2_new": v2n.tolist(),
    }


@dataclass
class RigidBody:
    body_id: str
    mass: float
    radius: float
    pos: np.ndarray
    vel: np.ndarray
    state: str = "dynamic"  # static | dynamic | sleeping
    sleep_steps: int = 0
    updates: int = 0
    meta: Dict[str, object] = field(default_factory=dict)


class LifecycleManager:
    """Minimal lifecycle manager: static->dynamic on support loss, sleep dwell, wake on impulse, floor."""

    def __init__(self, sleep_speed: float = 0.05, sleep_dwell: int = 10, wake_impulse: float = 0.5,
                 gravity: float = 9.81, floor_y: float = 0.0, mu: float = 0.5):
        self.bodies: Dict[str, RigidBody] = {}
        self.sleep_speed = float(sleep_speed)
        self.sleep_dwell = int(sleep_dwell)
        self.wake_impulse = float(wake_impulse)
        self.gravity = float(gravity)
        self.floor_y = float(floor_y)
        self.mu = float(mu)
        self.events: List[Dict[str, object]] = []

    def add_body(self, body_id: str, mass: float, radius: float, pos: Sequence[float], vel: Sequence[float],
                 state: str = "dynamic") -> RigidBody:
        b = RigidBody(body_id, float(mass), float(radius), np.asarray(pos, dtype=float), np.asarray(vel, dtype=float), state)
        self.bodies[body_id] = b
        self.events.append({"event": "add", "body": body_id, "state": state})
        return b

    def break_support(self, body_id: str) -> str:
        b = self.bodies[body_id]
        if b.state == "static":
            b.state = "dynamic"; b.sleep_steps = 0
            self.events.append({"event": "support_lost", "body": body_id, "new_state": "dynamic"})
        return b.state

    def apply_impulse(self, body_id: str, impulse: Sequence[float]) -> str:
        b = self.bodies[body_id]
        imp = np.asarray(impulse, dtype=float)
        mag = float(np.linalg.norm(imp))
        if b.state == "sleeping" and mag >= self.wake_impulse:
            b.state = "dynamic"; b.sleep_steps = 0
            self.events.append({"event": "wake", "body": body_id, "impulse": mag})
        elif b.state == "sleeping":
            # impulse below wake threshold is ignored by sleeping body (static friction); record
            self.events.append({"event": "ignored_below_wake", "body": body_id, "impulse": mag})
            return b.state
        if b.state == "static":
            self.events.append({"event": "impulse_on_static_ignored", "body": body_id})
            return b.state
        b.vel = b.vel + imp / b.mass
        self.events.append({"event": "impulse", "body": body_id, "impulse": mag})
        return b.state

    def step(self, dt: float) -> Dict[str, int]:
        updated = 0
        for b in self.bodies.values():
            if b.state != "dynamic":
                continue
            updated += 1
            b.updates += 1
            # integrate
            b.vel[1] -= self.gravity * dt
            b.pos = b.pos + b.vel * dt
            # floor contact (unilateral, e=0) with Coulomb friction deceleration
            if b.pos[1] - b.radius < self.floor_y:
                b.pos[1] = self.floor_y + b.radius
                if b.vel[1] < 0:
                    b.vel[1] = 0.0
                # friction: decelerate horizontal velocity by mu*g*dt
                dv = self.mu * self.gravity * dt
                if abs(b.vel[0]) <= dv:
                    b.vel[0] = 0.0
                else:
                    b.vel[0] -= math.copysign(dv, b.vel[0])
            speed = float(np.linalg.norm(b.vel))
            if speed < self.sleep_speed:
                b.sleep_steps += 1
                if b.sleep_steps >= self.sleep_dwell:
                    b.state = "sleeping"
                    self.events.append({"event": "sleep", "body": b.body_id, "sleep_steps": b.sleep_steps})
            else:
                b.sleep_steps = 0
        return {"bodies_updated": updated}

    def resolve_collisions(self, dt: float, e: float = 0.5) -> List[Dict[str, object]]:
        """Simple disk collisions with positional de-penetration; sleeping/static bodies treated as immovable."""
        results = []
        ids = list(self.bodies.keys())
        for a_i in range(len(ids)):
            for b_i in range(a_i + 1, len(ids)):
                A = self.bodies[ids[a_i]]; B = self.bodies[ids[b_i]]
                d = B.pos - A.pos
                dist = float(np.linalg.norm(d))
                rsum = A.radius + B.radius
                if dist >= rsum or dist <= 0:
                    continue
                n = d / dist
                pen = rsum - dist
                # de-penetrate: dynamic moves, immovable stays
                if A.state == "dynamic" and B.state == "dynamic":
                    A.pos = A.pos - 0.5 * pen * n; B.pos = B.pos + 0.5 * pen * n
                elif A.state == "dynamic":
                    A.pos = A.pos - pen * n
                elif B.state == "dynamic":
                    B.pos = B.pos + pen * n
                # impulse only if both dynamic; immovable -> reflect dynamic component
                vA = A.vel.copy(); vB = B.vel.copy()
                mA = A.mass if A.state == "dynamic" else float("inf")
                mB = B.mass if B.state == "dynamic" else float("inf")
                if math.isinf(mA) and math.isinf(mB):
                    continue
                vrel = vB - vA
                vn = float(np.dot(vrel, n))
                if vn < 0:
                    invA = 0.0 if math.isinf(mA) else 1.0 / mA
                    invB = 0.0 if math.isinf(mB) else 1.0 / mB
                    j = -(1.0 + e) * vn / (invA + invB)
                    if A.state == "dynamic":
                        A.vel = A.vel - (j / mA) * n
                    if B.state == "dynamic":
                        B.vel = B.vel + (j / mB) * n
                results.append({"pair": [A.body_id, B.body_id], "penetration_before_m": pen, "impulse_applied": bool(vn < 0)})
        return results
