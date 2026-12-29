"""spacetime_core.py — independent Python CPU reference models for
SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1.

Units are SI: m, s, kg, m/s, m/s^2, J, N, J/kg, s^-2.
This is a research model, NOT production UE code. Nothing here is compiled.
Conventions:
  potential phi [J/kg], acceleration a = -grad(phi) [m/s^2],
  tidal tensor T_ij = d a_i / d x_j [s^-2].
Model classes are separated by label; fictional clock/portal/topology/extreme
laws are never presented as General Relativity.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
from dataclasses import dataclass, field
from typing import Callable, Dict, Iterable, List, Optional, Sequence, Tuple

import numpy as np

FICTIONAL_LAW_CLOCK_RATE_MAP = "FICTIONAL_LAW_CLOCK_RATE_MAP"
FICTIONAL_LAW_PORTAL = "FICTIONAL_LAW_PORTAL"
FICTIONAL_LAW_TOPOLOGY_TRANSACTION = "FICTIONAL_LAW_TOPOLOGY_TRANSACTION"
FICTIONAL_LAW_EXTREME_FIELD_PROXY = "FICTIONAL_LAW_EXTREME_FIELD_PROXY"
PHYSICS_CLASSICAL_NEWTONIAN = "PHYSICS_CLASSICAL_NEWTONIAN"

# ---------------------------------------------------------------------------
# validation helpers (validation happens BEFORE mutation, rejection is atomic)
# ---------------------------------------------------------------------------

class ValidationError(ValueError):
    """Raised when an input violates a contract; callers must not mutate state."""


def _as_vec3(value, name: str = "vec") -> np.ndarray:
    arr = np.asarray(value, dtype=np.float64)
    if arr.shape != (3,):
        raise ValidationError(f"{name}: expected shape (3,), got {arr.shape}")
    if not np.all(np.isfinite(arr)):
        raise ValidationError(f"{name}: non-finite value")
    return arr


def validate_dt(dt: float) -> float:
    if not isinstance(dt, (int, float, np.floating, np.integer)):
        raise ValidationError("dt: not a number")
    dt = float(dt)
    if not math.isfinite(dt) or dt <= 0.0:
        raise ValidationError(f"dt must be finite and > 0, got {dt}")
    return dt


def validate_rate(rate: float) -> float:
    if not isinstance(rate, (int, float, np.floating, np.integer)):
        raise ValidationError("rate: not a number")
    rate = float(rate)
    if not math.isfinite(rate) or rate < 0.0:
        raise ValidationError(f"rate must be finite and >= 0, got {rate}")
    return rate


def state_hash(obj) -> str:
    """Deterministic bitwise-ish hash of a JSON-serialisable state."""
    blob = json.dumps(obj, sort_keys=True, separators=(",", ":"), allow_nan=True)
    return hashlib.sha256(blob.encode("utf-8")).hexdigest()


# ---------------------------------------------------------------------------
# Gravity primitives: potential, acceleration, tidal tensor
# ---------------------------------------------------------------------------

def uniform_field(a: Sequence[float]) -> Dict:
    a = _as_vec3(a, "uniform acceleration")
    return {"type": "uniform", "a": a.tolist()}


def point_field(mu: float, center: Sequence[float], eps: float) -> Dict:
    if not math.isfinite(mu) or mu < 0.0:
        raise ValidationError("mu must be finite and >= 0")
    if not math.isfinite(eps) or eps <= 0.0:
        raise ValidationError("softening eps must be finite and > 0 (no singularity in core)")
    c = _as_vec3(center, "center")
    return {"type": "point", "mu": float(mu), "center": c.tolist(), "eps": float(eps)}


def point_potential(mu: float, eps: float, r: np.ndarray) -> np.ndarray:
    s = np.sum(r * r, axis=-1) + eps * eps
    return -mu / np.sqrt(s)


def point_accel(mu: float, eps: float, r: np.ndarray) -> np.ndarray:
    s = np.sum(r * r, axis=-1) + eps * eps
    return -mu * r / (s ** 1.5)[..., None]


def point_tidal_tensor(mu: float, eps: float, r: np.ndarray) -> np.ndarray:
    """T_ij = d a_i / d x_j = -mu [ delta_ij s^-3/2 - 3 x_i x_j s^-5/2 ]."""
    r = np.asarray(r, dtype=np.float64)
    s = float(np.dot(r, r) + eps * eps)
    eye = np.eye(3)
    return -mu * (eye / s ** 1.5 - 3.0 * np.outer(r, r) / s ** 2.5)


def eval_field(primitives: Sequence[Dict], x: Sequence[float],
               want_gradient: bool = True) -> Dict:
    """Superposition of analytic primitives. Returns phi, a, T, valid, error."""
    try:
        x = _as_vec3(x, "query point")
    except ValidationError as exc:
        return {"valid": False, "error": str(exc), "phi": 0.0,
                "a": [0.0, 0.0, 0.0], "T": [[0.0] * 3 for _ in range(3)]}
    phi = 0.0
    acc = np.zeros(3)
    T = np.zeros((3, 3))
    try:
        for prim in primitives:
            kind = prim.get("type")
            if kind == "uniform":
                acc = acc + _as_vec3(prim["a"], "uniform a")
            elif kind == "point":
                mu = float(prim["mu"])
                eps = float(prim["eps"])
                c = _as_vec3(prim["center"], "point center")
                if not (math.isfinite(mu) and mu >= 0.0 and math.isfinite(eps) and eps > 0.0):
                    raise ValidationError("invalid point primitive")
                r = x - c
                phi += float(point_potential(mu, eps, r))
                acc = acc + point_accel(mu, eps, r)
                if want_gradient:
                    T = T + point_tidal_tensor(mu, eps, r)
            else:
                raise ValidationError(f"unknown primitive type {kind!r}")
    except (ValidationError, KeyError, TypeError, ValueError) as exc:
        return {"valid": False, "error": str(exc), "phi": 0.0,
                "a": [0.0, 0.0, 0.0], "T": [[0.0] * 3 for _ in range(3)]}
    if not (math.isfinite(phi) and np.all(np.isfinite(acc)) and np.all(np.isfinite(T))):
        return {"valid": False, "error": "non-finite field value", "phi": 0.0,
                "a": [0.0, 0.0, 0.0], "T": [[0.0] * 3 for _ in range(3)]}
    return {"valid": True, "phi": float(phi), "a": acc.tolist(), "T": T.tolist()}


def field_accel(primitives: Sequence[Dict], x: np.ndarray) -> np.ndarray:
    return np.asarray(eval_field(primitives, x, want_gradient=False)["a"], dtype=np.float64)


# ---------------------------------------------------------------------------
# Integrators
# ---------------------------------------------------------------------------

def step_verlet(accel_fn: Callable[[np.ndarray], np.ndarray], x: np.ndarray,
                v: np.ndarray, dt: float) -> Tuple[np.ndarray, np.ndarray]:
    """Kick-drift-kick velocity Verlet (symplectic for conservative forces)."""
    dt = validate_dt(dt)
    a0 = accel_fn(x)
    v_half = v + 0.5 * dt * a0
    x1 = x + dt * v_half
    a1 = accel_fn(x1)
    v1 = v_half + 0.5 * dt * a1
    return x1, v1


def step_midpoint(accel_fn: Callable[[np.ndarray, float], np.ndarray], x: np.ndarray,
                  v: np.ndarray, t: float, dt: float) -> Tuple[np.ndarray, np.ndarray]:
    """Explicit midpoint (RK2) for time-dependent acceleration a(x, t)."""
    dt = validate_dt(dt)
    a0 = accel_fn(x, t)
    xm = x + 0.5 * dt * v
    vm = v + 0.5 * dt * a0
    am = accel_fn(xm, t + 0.5 * dt)
    return x + dt * vm, v + dt * am


def step_rk4(accel_fn: Callable[[np.ndarray, float], np.ndarray], x: np.ndarray,
             v: np.ndarray, t: float, dt: float) -> Tuple[np.ndarray, np.ndarray]:
    dt = validate_dt(dt)
    k1x, k1v = v, accel_fn(x, t)
    k2x = v + 0.5 * dt * k1v
    k2v = accel_fn(x + 0.5 * dt * k1x, t + 0.5 * dt)
    k3x = v + 0.5 * dt * k2v
    k3v = accel_fn(x + 0.5 * dt * k2x, t + 0.5 * dt)
    k4x = v + dt * k3v
    k4v = accel_fn(x + dt * k3x, t + dt)
    x1 = x + (dt / 6.0) * (k1x + 2 * k2x + 2 * k3x + k4x)
    v1 = v + (dt / 6.0) * (k1v + 2 * k2v + 2 * k3v + k4v)
    return x1, v1


def step_euler(accel_fn: Callable[[np.ndarray], np.ndarray], x: np.ndarray,
               v: np.ndarray, dt: float) -> Tuple[np.ndarray, np.ndarray]:
    """Explicit Euler (baseline, non-symplectic; used only for comparison)."""
    dt = validate_dt(dt)
    a = accel_fn(x)
    return x + dt * v, v + dt * a


def simulate_ballistic_midpoint(a0: Sequence[float], jerk: Sequence[float],
                                x0: Sequence[float], v0: Sequence[float],
                                dt: float, steps: int) -> np.ndarray:
    a0 = _as_vec3(a0, "a0")
    jerk = _as_vec3(jerk, "jerk")
    x = _as_vec3(x0, "x0").copy()
    v = _as_vec3(v0, "v0").copy()

    def acc(xx, t):
        return a0 + jerk * t

    t = 0.0
    for _ in range(steps):
        x, v = step_midpoint(acc, x, v, t, dt)
        t += dt
    return x


# ---------------------------------------------------------------------------
# N-body: direct, Barnes-Hut octree, particle-mesh (grid) alternative
# ---------------------------------------------------------------------------

def pair_accelerations(positions: np.ndarray, masses: np.ndarray, G: float = 1.0,
                       eps: float = 0.0) -> np.ndarray:
    """Symmetric direct O(N^2) acceleration (Newton's third law enforced).
    Vectorised over j for each i so Python overhead is O(N), operations O(N^2)."""
    positions = np.asarray(positions, dtype=np.float64)
    masses = np.asarray(masses, dtype=np.float64)
    n = len(masses)
    acc = np.zeros((n, 3), dtype=np.float64)
    for i in range(n):
        if i + 1 >= n:
            break
        d = positions[i + 1:] - positions[i]
        r2 = np.einsum("ij,ij->i", d, d) + eps * eps
        if np.any(r2 <= 0.0):
            raise ValidationError("coincident particles without softening")
        inv_r3 = 1.0 / (r2 * np.sqrt(r2))
        f = G * d * inv_r3[:, None]
        acc[i] += (masses[i + 1:, None] * f).sum(axis=0)
        acc[i + 1:] -= masses[i] * f
    return acc


def direct_accel_independent(positions: np.ndarray, masses: np.ndarray,
                             G: float = 1.0, eps: float = 0.0) -> np.ndarray:
    """Independent non-symmetric O(N^2) reference used to check pair symmetry."""
    positions = np.asarray(positions, dtype=np.float64)
    masses = np.asarray(masses, dtype=np.float64)
    n = len(masses)
    acc = np.zeros((n, 3), dtype=np.float64)
    for i in range(n):
        d = positions - positions[i]
        r2 = np.einsum("ij,ij->i", d, d) + eps * eps
        r2[i] = 1.0  # self term masked below
        inv_r3 = 1.0 / (r2 * np.sqrt(r2))
        inv_r3[i] = 0.0
        acc[i] = (G * masses[:, None] * d * inv_r3[:, None]).sum(axis=0)
    return acc


def step_nbody_direct(positions: np.ndarray, velocities: np.ndarray,
                      masses: np.ndarray, dt: float, G: float = 1.0,
                      eps: float = 0.0) -> Tuple[np.ndarray, np.ndarray]:
    """Kick-drift-kick with direct symmetric accelerations."""
    dt = validate_dt(dt)
    a0 = pair_accelerations(positions, masses, G, eps)
    v_half = velocities + 0.5 * dt * a0
    x1 = positions + dt * v_half
    a1 = pair_accelerations(x1, masses, G, eps)
    v1 = v_half + 0.5 * dt * a1
    return x1, v1


class _OctreeNode:
    __slots__ = ("center", "half", "mass", "com", "children", "points")

    def __init__(self, center, half):
        self.center = center
        self.half = half
        self.mass = 0.0
        self.com = np.zeros(3)
        self.children: Optional[List["_OctreeNode"]] = None
        self.points: Optional[List[int]] = None


def _build_tree(positions: np.ndarray, masses: np.ndarray,
                leaf_cap: int = 1) -> _OctreeNode:
    lo = positions.min(axis=0)
    hi = positions.max(axis=0)
    center = 0.5 * (lo + hi)
    half = float(np.max(hi - lo) * 0.5) + 1e-9
    idxs = list(range(len(masses)))

    def build(center, half, idxs, depth=0):
        node = _OctreeNode(center, half)
        m = float(np.sum(masses[idxs]))
        node.mass = m
        if m > 0.0:
            node.com = (positions[idxs] * masses[idxs, None]).sum(axis=0) / m
        else:
            node.com = positions[idxs].mean(axis=0)
        if len(idxs) <= leaf_cap or depth >= 32:
            node.points = list(idxs)
            return node
        q = half * 0.5
        bins: Dict[Tuple[int, int, int], List[int]] = {}
        for k in idxs:
            key = (1 if positions[k][0] >= center[0] else 0,
                   1 if positions[k][1] >= center[1] else 0,
                   1 if positions[k][2] >= center[2] else 0)
            bins.setdefault(key, []).append(k)
        node.children = []
        for key in sorted(bins.keys()):
            c = np.array([center[0] + (q if key[0] else -q),
                          center[1] + (q if key[1] else -q),
                          center[2] + (q if key[2] else -q)])
            node.children.append(build(c, q, bins[key], depth + 1))
        return node

    return build(center, half, idxs)


def barnes_hut_accel(positions: np.ndarray, masses: np.ndarray, theta: float = 0.5,
                     G: float = 1.0, eps: float = 0.0,
                     leaf_cap: int = 1) -> np.ndarray:
    """Barnes-Hut octree. Deterministic traversal (children sorted by octant key).
    Counters: barnes_hut_accel.last_nodes (visited node-point interactions),
    barnes_hut_accel.last_node_count."""
    if theta <= 0.0 or not math.isfinite(theta):
        raise ValidationError("theta must be finite and > 0")
    positions = np.asarray(positions, dtype=np.float64)
    masses = np.asarray(masses, dtype=np.float64)
    if positions.ndim != 2 or positions.shape[1] != 3 or len(masses) != len(positions):
        raise ValidationError("bad N-body arrays")
    if not (np.all(np.isfinite(positions)) and np.all(np.isfinite(masses))):
        raise ValidationError("non-finite N-body input")
    n = len(masses)
    root = _build_tree(positions, masses, leaf_cap)
    acc = np.zeros((n, 3), dtype=np.float64)
    visited = 0
    for i in range(n):
        out = np.zeros(3)
        stack: List[Tuple[_OctreeNode, bool]] = [(root, True)]
        while stack:
            node, is_root = stack.pop()
            visited += 1
            if node.points is not None:
                for k in node.points:
                    if k == i:
                        continue
                    d = positions[k] - positions[i]
                    r2 = float(np.dot(d, d)) + eps * eps
                    if r2 <= 0.0:
                        continue
                    out += G * masses[k] * d / (r2 ** 1.5)
                continue
            if not is_root:
                d = node.com - positions[i]
                r = math.sqrt(float(np.dot(d, d)))
                if node.half * 2.0 / max(r, 1e-30) < theta:
                    r2 = r * r + eps * eps
                    if r2 > 0.0:
                        out += G * node.mass * d / (r2 ** 1.5)
                    continue
            assert node.children is not None
            for child in reversed(node.children):
                stack.append((child, False))
        acc[i] = out
    barnes_hut_accel.last_nodes = visited
    barnes_hut_accel.last_node_count = _count_nodes(root)
    return acc


def _count_nodes(node: _OctreeNode) -> int:
    c = 1
    if node.children:
        for ch in node.children:
            c += _count_nodes(ch)
    return c


def particle_mesh_accel(positions: np.ndarray, masses: np.ndarray,
                        grid_n: int = 16, G: float = 1.0,
                        box_half: float = 10.0) -> np.ndarray:
    """Particle-mesh (CIC deposit + FFT Green's function + CIC gather).

    Periodic box [-box_half, box_half)^3. Independent alternative to tree."""
    n = len(masses)
    h = 2.0 * box_half / grid_n
    rho = np.zeros((grid_n, grid_n, grid_n), dtype=np.float64)
    coords = (positions + box_half) / h
    for p, m in zip(coords, masses):
        i0 = np.floor(p).astype(int)
        frac = p - i0
        for dx in (0, 1):
            for dy in (0, 1):
                for dz in (0, 1):
                    w = ((frac[0] if dx else 1 - frac[0]) *
                         (frac[1] if dy else 1 - frac[1]) *
                         (frac[2] if dz else 1 - frac[2]))
                    rho[(i0[0] + dx) % grid_n,
                        (i0[1] + dy) % grid_n,
                        (i0[2] + dz) % grid_n] += m * w
    rho /= h ** 3
    k = 2 * math.pi * np.fft.fftfreq(grid_n, d=h)
    kx, ky, kz = np.meshgrid(k, k, k, indexing="ij")
    k2 = kx * kx + ky * ky + kz * kz
    k2[0, 0, 0] = 1.0
    # Potential in Fourier space: phi_k = -4*pi*G*rho_k/k^2; acceleration = -grad phi
    # FFT convention: F[grad phi] = i k F[phi] -> a_k = -i k phi_k = i k * 4 pi G rho/k^2
    rho_k = np.fft.fftn(rho)
    phi_k = -4.0 * math.pi * G * rho_k / k2
    phi_k[0, 0, 0] = 0.0
    ax_k = 1j * kx * phi_k
    ay_k = 1j * ky * phi_k
    az_k = 1j * kz * phi_k
    gx = np.real(np.fft.ifftn(ax_k))
    gy = np.real(np.fft.ifftn(ay_k))
    gz = np.real(np.fft.ifftn(az_k))
    acc = np.zeros((n, 3), dtype=np.float64)
    for p_i, p in enumerate(coords):
        i0 = np.floor(p).astype(int)
        frac = p - i0
        for dx in (0, 1):
            for dy in (0, 1):
                for dz in (0, 1):
                    w = ((frac[0] if dx else 1 - frac[0]) *
                         (frac[1] if dy else 1 - frac[1]) *
                         (frac[2] if dz else 1 - frac[2]))
                    ix = (i0[0] + dx) % grid_n
                    iy = (i0[1] + dy) % grid_n
                    iz = (i0[2] + dz) % grid_n
                    acc[p_i] += w * np.array([gx[ix, iy, iz], gy[ix, iy, iz], gz[ix, iy, iz]])
    return -acc  # a = -grad phi; gx,gy,gz above are grad phi


# ---------------------------------------------------------------------------
# Field work and conservative/nonconservative helpers
# ---------------------------------------------------------------------------

def line_work(field_fn: Callable[[np.ndarray], np.ndarray],
              points: np.ndarray, closed: bool = False) -> float:
    """Work integral W = integral a(x) . dx (a is force per unit mass).
    Trapezoid on each segment; refined by caller for convergence."""
    total = 0.0
    n = len(points)
    segments = n if closed else n - 1
    for i in range(segments):
        p0 = points[i]
        p1 = points[(i + 1) % n]
        f0 = field_fn(p0)
        f1 = field_fn(p1)
        total += 0.5 * float(np.dot(f0 + f1, p1 - p0))
    return total


def simpson_line_work(field_fn: Callable[[np.ndarray], np.ndarray],
                      points: np.ndarray, closed: bool = False) -> float:
    """Composite Simpson per segment (pairs of subintervals)."""
    total = 0.0
    n = len(points)
    segments = n if closed else n - 1
    for i in range(segments):
        p0 = points[i]
        p1 = points[(i + 1) % n]
        pm = 0.5 * (p0 + p1)
        f0 = field_fn(p0)
        fm = field_fn(pm)
        f1 = field_fn(p1)
        total += (float(np.dot(f0, p1 - p0)) + 4.0 * float(np.dot(fm, p1 - p0)) +
                  float(np.dot(f1, p1 - p0))) / 6.0
    return total


def manufactured_vortex_field(k: float) -> Callable[[np.ndarray], np.ndarray]:
    """Nonconservative F = (-k*y, k*x, 0) [N/kg]; curl F = (0,0,2k), circulation 2*pi*k*R^2."""
    if not math.isfinite(k):
        raise ValidationError("k must be finite")

    def f(x):
        x = _as_vec3(x, "query")
        return np.array([-k * x[1], k * x[0], 0.0])
    return f


# ---------------------------------------------------------------------------
# Clock domains: r = d(tau)/d(T), tau = integral r dT (FICTIONAL law)
# ---------------------------------------------------------------------------

def _simpson(f: Callable[[float], float], a: float, b: float, n: int = 8) -> float:
    if b <= a:
        return 0.0
    if n % 2 == 1:
        n += 1
    h = (b - a) / n
    s = f(a) + f(b)
    for i in range(1, n):
        s += (4.0 if i % 2 else 2.0) * f(a + i * h)
    return s * h / 3.0


_GL8_X = (
    -0.9602898564975363, -0.7966664774136267, -0.5255324099163290, -0.1834346424956498,
    0.1834346424956498, 0.5255324099163290, 0.7966664774136267, 0.9602898564975363)
_GL8_W = (
    0.1012285362903763, 0.2223810344533745, 0.3137066458778873, 0.3626837833783620,
    0.3626837833783620, 0.3137066458778873, 0.2223810344533745, 0.1012285362903763)


def integrate_rate(rate_fn: Callable[[float], float], t0: float, t1: float,
                   breakpoints: Sequence[float] = ()) -> float:
    """Integral of rate over [t0, t1], splitting at known breakpoints.
    Uses 8-point Gauss-Legendre on the OPEN interval of each piece: exact for
    piecewise-constant rates (no boundary ambiguity at jumps) and high-order accurate
    for smooth rates."""
    if t1 < t0:
        raise ValidationError("time must not run backwards (negative time)")
    if t1 == t0:
        return 0.0
    pts = sorted({t0, t1, *[b for b in breakpoints if t0 < b < t1]})
    total = 0.0
    for a, b in zip(pts[:-1], pts[1:]):
        mid = 0.5 * (a + b)
        half = 0.5 * (b - a)
        s = 0.0
        for xi, wi in zip(_GL8_X, _GL8_W):
            s += wi * rate_fn(mid + half * xi)
        total += half * s
    return total


@dataclass
class ClockDomain:
    domain_id: str
    rate: float = 1.0
    tau: float = 0.0
    generation: int = 0

    def validate(self) -> None:
        self.rate = validate_rate(self.rate)
        if not math.isfinite(self.tau) or self.tau < 0.0:
            raise ValidationError("tau must be finite and >= 0")


class ClockScheduler:
    """Deterministic monotonic global clock T + local accumulated tau per domain.

    Event order is (T_event, domain_id, seq).  r >= 0 only.  A domain with r == 0
    is explicitly FROZEN: its local processes do not advance; its events due in
    local time do not fire.  No negative dt is used for reverse time.
    """

    def __init__(self, domain_ids: Iterable[str]):
        self.T = 0.0
        self.domains: Dict[str, ClockDomain] = {
            d: ClockDomain(d) for d in domain_ids}
        self.events: List[Dict] = []
        self.fired: List[Dict] = []
        self._seq = 0

    def snapshot(self) -> Dict:
        return {
            "T": self.T,
            "domains": {k: {"rate": v.rate, "tau": v.tau, "generation": v.generation}
                        for k, v in sorted(self.domains.items())},
            "events": copy.deepcopy(self.events),
            "fired": copy.deepcopy(self.fired),
            "seq": self._seq,
        }

    @classmethod
    def from_snapshot(cls, snap: Dict) -> "ClockScheduler":
        obj = cls([])
        obj.T = snap["T"]
        obj.domains = {k: ClockDomain(k, v["rate"], v["tau"], v["generation"])
                       for k, v in snap["domains"].items()}
        obj.events = copy.deepcopy(snap["events"])
        obj.fired = copy.deepcopy(snap["fired"])
        obj._seq = snap["seq"]
        return obj

    def set_rate(self, domain_id: str, rate: float) -> None:
        rate = validate_rate(rate)
        if domain_id not in self.domains:
            raise ValidationError(f"unknown domain {domain_id}")
        self.domains[domain_id].rate = rate

    def schedule_event(self, domain_id: str, target_tau: float,
                       payload: str = "") -> int:
        if domain_id not in self.domains:
            raise ValidationError(f"unknown domain {domain_id}")
        if not math.isfinite(target_tau):
            raise ValidationError("event target_tau non-finite")
        self._seq += 1
        ev = {"id": self._seq, "domain": domain_id,
              "target_tau": float(target_tau), "payload": payload,
              "fired": False}
        self.events.append(ev)
        return self._seq

    def advance(self, dt: float) -> Dict:
        dt = validate_dt(dt)
        T0 = self.T
        T1 = T0 + dt
        for d in self.domains.values():
            d.validate()
        T_events: List[Tuple] = []
        for d in self.domains.values():
            delta_tau = integrate_rate(lambda _t: d.rate, T0, T1)
            new_tau = d.tau + delta_tau
            # events of this domain due in (old_tau, new_tau], in local time order
            due = [e for e in self.events
                   if (not e["fired"]) and e["domain"] == d.domain_id
                   and d.tau < e["target_tau"] <= new_tau]
            due.sort(key=lambda e: (e["target_tau"], e["domain"], e["id"]))
            for e in due:
                if d.rate > 0.0:
                    frac = (e["target_tau"] - d.tau) / delta_tau
                    t_ev = T0 + dt * min(max(frac, 0.0), 1.0)
                else:
                    # frozen domain: no local time elapses, events cannot be due
                    continue
                T_events.append((t_ev, d.domain_id, e["id"], e))
            d.tau = new_tau
            d.tau = max(0.0, d.tau)  # no negative local time (guard only, r>=0)
        T_events.sort(key=lambda item: (item[0], item[1], item[2]))
        for t_ev, dom, eid, e in T_events:
            e["fired"] = True
            self.fired.append({"T": t_ev, "domain": dom, "id": eid,
                               "payload": e["payload"]})
        self.T = T1
        return {"T": self.T, "fired_now": len(T_events)}


# ---------------------------------------------------------------------------
# Spatial contracts: rigid portals and affine charts
# ---------------------------------------------------------------------------

def validate_rotation(R) -> np.ndarray:
    R = np.asarray(R, dtype=np.float64)
    if R.shape != (3, 3):
        raise ValidationError("rotation must be 3x3")
    if not np.all(np.isfinite(R)):
        raise ValidationError("rotation has non-finite entries")
    if np.max(np.abs(R.T @ R - np.eye(3))) > 1e-9:
        raise ValidationError("rotation is not orthogonal")
    det = float(np.linalg.det(R))
    if abs(det - 1.0) > 1e-9:
        raise ValidationError(f"rotation handedness/determinant invalid: det={det}")
    return R


@dataclass
class PortalTransform:
    """One-way rigid portal map in coordinate frame: x' = R x + t.
    Frames move with velocities V_A (source frame) and V_B (destination frame):
      v' = R (v - V_A) + V_B.
    For a static isometry V_A = V_B = 0.  Moving portal does work on body:
      W_portal = dK, charged to an explicit external source ledger.
    """
    R: np.ndarray
    t: np.ndarray
    V_A: np.ndarray = field(default_factory=lambda: np.zeros(3))
    V_B: np.ndarray = field(default_factory=lambda: np.zeros(3))

    def __post_init__(self):
        self.R = validate_rotation(self.R)
        self.t = _as_vec3(self.t, "t")
        self.V_A = _as_vec3(self.V_A, "V_A")
        self.V_B = _as_vec3(self.V_B, "V_B")

    def map_position(self, x) -> np.ndarray:
        return self.R @ _as_vec3(x, "x") + self.t

    def inverse_position(self, xp) -> np.ndarray:
        return self.R.T @ (_as_vec3(xp, "x'") - self.t)

    def map_velocity(self, v) -> np.ndarray:
        return self.R @ (_as_vec3(v, "v") - self.V_A) + self.V_B

    def inverse_velocity(self, vp) -> np.ndarray:
        return self.R.T @ (_as_vec3(vp, "v'") - self.V_B) + self.V_A

    def map_momentum(self, p, mass: float) -> np.ndarray:
        p = _as_vec3(p, "p")
        if not math.isfinite(mass) or mass <= 0.0:
            raise ValidationError("mass must be finite and > 0")
        return mass * self.map_velocity(p / mass)

    def map_angular_momentum(self, L) -> np.ndarray:
        return self.R @ _as_vec3(L, "L")

    def kinetic_delta(self, v, mass: float) -> float:
        v = _as_vec3(v, "v")
        vp = self.map_velocity(v)
        return 0.5 * mass * (float(np.dot(vp, vp)) - float(np.dot(v, v)))


@dataclass
class AffineChart:
    """x' = A x + b.  Non-isometric chart; kind distinguishes passive coordinate
    relabelling from an active physical deformation (NOT gravity)."""
    A: np.ndarray
    b: np.ndarray
    kind: str = "physical_deformation"

    def __post_init__(self):
        self.A = np.asarray(self.A, dtype=np.float64)
        if self.A.shape != (3, 3):
            raise ValidationError("A must be 3x3")
        if not np.all(np.isfinite(self.A)):
            raise ValidationError("A non-finite")
        det = float(np.linalg.det(self.A))
        if not math.isfinite(det) or abs(det) <= 1e-12:
            raise ValidationError("degenerate Jacobian rejected")
        self.b = _as_vec3(self.b, "b")
        if self.kind not in ("physical_deformation", "coordinate_relabel"):
            raise ValidationError("unknown chart kind")

    @property
    def det(self) -> float:
        return float(np.linalg.det(self.A))

    @property
    def volume_scale(self) -> float:
        return abs(self.det)

    def map_position(self, x) -> np.ndarray:
        return self.A @ _as_vec3(x, "x") + self.b

    def inverse_position(self, xp) -> np.ndarray:
        return np.linalg.solve(self.A, _as_vec3(xp, "x'") - self.b)

    def map_density(self, rho: float) -> float:
        if self.kind == "coordinate_relabel":
            return rho  # physical density is frame-invariant; components scale in formula only
        return rho / self.volume_scale

    def flux_density_scaled(self, J, rho: float):
        J = _as_vec3(J, "J")
        if self.kind == "coordinate_relabel":
            return self.A @ J
        return (self.A @ J) / self.volume_scale

    def pullback_vector(self, xp_delta) -> np.ndarray:
        """dx = A^-1 dx' (coordinate delta)."""
        return np.linalg.solve(self.A, _as_vec3(xp_delta, "dx'"))

    def map_gradient(self, g) -> np.ndarray:
        """Covector transform g' = A^-T g."""
        g = _as_vec3(g, "g")
        return np.linalg.solve(self.A.T, g)

    def distance(self, dx) -> float:
        d = self.A @ _as_vec3(dx, "dx")
        if self.kind == "coordinate_relabel":
            return float(np.linalg.norm(np.linalg.solve(self.A, d)))
        return float(np.linalg.norm(d))


# ---------------------------------------------------------------------------
# Topology transactions
# ---------------------------------------------------------------------------

class TopologyGraph:
    """Region adjacency graph with generation and atomic transactions."""

    def __init__(self, regions: Dict[str, Dict], edges: Iterable[Tuple[str, str]]):
        self.regions = copy.deepcopy(regions)
        self.edges = {tuple(sorted(e)) for e in edges}
        self.generation = 1
        self.delivered_events: List[str] = []

    def snapshot(self) -> Dict:
        return {"regions": copy.deepcopy(self.regions),
                "edges": sorted(self.edges),
                "generation": self.generation,
                "delivered_events": list(self.delivered_events)}

    def _validate_edge(self, e: Tuple[str, str]) -> Tuple[str, str]:
        a, b = e
        if a not in self.regions or b not in self.regions:
            raise ValidationError(f"edge references unknown region: {e}")
        if a == b:
            raise ValidationError("self-edge")
        return tuple(sorted((a, b)))

    def apply_transaction(self, ops: Sequence[Dict], expected_generation: int) -> int:
        """All-or-nothing.  ops: cut(edge), connect(edge), transfer(from,to,mass)."""
        if not isinstance(expected_generation, int):
            raise ValidationError("generation must be int")
        if expected_generation != self.generation:
            raise ValidationError(
                f"stale generation {expected_generation} != current {self.generation}")
        work_regions = copy.deepcopy(self.regions)
        work_edges = set(self.edges)
        for op in ops:
            kind = op.get("op")
            if kind == "cut":
                e = self._validate_edge(tuple(op["edge"]))
                if e not in work_edges:
                    raise ValidationError(f"cut of absent edge {e}")
                work_edges.remove(e)
            elif kind == "connect":
                e = self._validate_edge(tuple(op["edge"]))
                if e not in work_edges:
                    work_edges.add(e)
            elif kind == "transfer":
                a, b = op["from"], op["to"]
                if a not in work_regions or b not in work_regions:
                    raise ValidationError("transfer unknown region")
                mass = float(op["mass"])
                if not math.isfinite(mass) or mass < 0.0:
                    raise ValidationError("transfer mass must be finite and >= 0")
                if work_regions[a]["mass"] + 1e-12 < mass:
                    raise ValidationError("transfer exceeds available mass")
                work_regions[a]["mass"] -= mass
                work_regions[b]["mass"] += mass
            else:
                raise ValidationError(f"unknown op {kind!r}")
        # commit only after every op validated
        self.regions = work_regions
        self.edges = work_edges
        self.generation += 1
        return self.generation

    def deliver_event(self, event: Dict) -> None:
        eid = event["id"]
        if eid in self.delivered_events:
            raise ValidationError(f"duplicate delivery {eid}")
        if event.get("generation") != self.generation:
            raise ValidationError("stale generation event")
        src, dst = event.get("from"), event.get("to")
        if src not in self.regions or dst not in self.regions:
            raise ValidationError("event region unknown")
        edge = tuple(sorted((src, dst)))
        if edge not in self.edges:
            raise ValidationError("event across disconnected regions")
        amount = float(event.get("mass", 0.0))
        if amount < 0.0 or not math.isfinite(amount):
            raise ValidationError("invalid event mass")
        if self.regions[src]["mass"] + 1e-12 < amount:
            raise ValidationError("event exceeds source mass")
        self.regions[src]["mass"] -= amount
        self.regions[dst]["mass"] += amount
        self.delivered_events.append(eid)

    def reachable(self, start: str, max_steps: int = 1000) -> List[str]:
        if start not in self.regions:
            raise ValidationError("unknown start region")
        seen = {start}
        queue = [start]
        steps = 0
        while queue:
            steps += 1
            if steps > max_steps:
                raise ValidationError("traversal step bound exceeded")
            cur = queue.pop(0)
            for a, b in sorted(self.edges):
                if a == cur and b not in seen:
                    seen.add(b)
                    queue.append(b)
                elif b == cur and a not in seen:
                    seen.add(a)
                    queue.append(a)
        return sorted(seen)


# ---------------------------------------------------------------------------
# Extreme-field proxy
# ---------------------------------------------------------------------------

class DepositLedger:
    """Event-ID ledger: a source/sink deposit with an already-seen event ID is rejected
    (exactly-once).  Used to prove no double deposit across Matter/Character/Water."""

    def __init__(self):
        self.seen = set()
        self.deposited = []

    def deposit(self, event_id: str, amount: float) -> bool:
        if event_id in self.seen:
            return False
        self.seen.add(event_id)
        self.deposited.append(event_id)
        return True

    @property
    def double_deposits(self) -> int:
        return len(self.deposited) - len(self.seen)


def capture_to_reservoir(mass: float, energy_j: float, reservoir: Dict) -> Dict:
    """Move a captured body into the reservoir: mass and energy are transferred,
    never deleted.  Returns a NEW reservoir dict (callers commit atomically)."""
    if not (math.isfinite(mass) and mass >= 0.0):
        raise ValidationError("capture mass invalid")
    if not math.isfinite(energy_j):
        raise ValidationError("capture energy invalid")
    out = {"mass": float(reservoir.get("mass", 0.0)) + float(mass),
           "energy_j": float(reservoir.get("energy_j", 0.0)) + float(energy_j),
           "captured_count": int(reservoir.get("captured_count", 0)) + 1}
    return out


def adaptive_substeps(mu: float, eps: float, r: float, v: float, dt: float,
                      c_dyn: float = 0.2, max_substeps: int = 64) -> int:
    r = max(r, eps)
    speed = max(v, 1e-12)
    t_dyn = math.sqrt((r * r + eps * eps) ** 1.5 / max(mu, 1e-300))
    dt_sub = min(dt, c_dyn * r / speed, c_dyn * t_dyn)
    if dt_sub <= 0.0 or not math.isfinite(dt_sub):
        return max_substeps
    return int(min(max_substeps, max(1, math.ceil(dt / dt_sub))))
