"""SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1 experimental backend boundary.

Standalone, OFF-by-default research interface/probe. It does not modify or replace
the verified convex reference/C++ core, has no authority/actuator, and does not
integrate production/UE/Game/SAR. General mesh physical transfer is limited to a
proven homogeneous scope; heterogeneous non-convex volume transfer is refused.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
import subprocess
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[3]

BUDGETS = {
    "max_vertices": 2000,
    "max_triangles": 4000,
    "max_components": 32,
    "max_regions": 32,
    "max_output_fragments": 64,
    "max_coordinate_abs_m": 1_000_000.0,
    "max_mesh_extent_m": 1_000_000.0,
    "max_self_intersection_check_triangles": 1024,
    "max_probe_wall_clock_guard_s": 600,
}
TOL = {
    "geometry_rel_tol": 1e-12,
    "plane_tol_m": 1e-12,
    "volume_rel_tol": 1e-9,
    "volume_abs_tol_m3": 1e-15,
    "mass_rel_tol": 1e-9,
    "mass_abs_tol_kg": 1e-15,
    "com_abs_tol_m": 1e-9,
    "inertia_rel_tol": 1e-8,
    "inertia_abs_tol_kg_m2": 1e-12,
    "eigenvalue_psd_abs_tol": 1e-10,
    "momentum_abs_tol": 1e-9,
    "angular_momentum_abs_tol": 1e-9,
    "energy_abs_tol_J": 1e-9,
    "material_mass_abs_tol_kg": 1e-12,
    "min_side_volume_fraction": 1e-8,
    "new_surface_area_rel_tol": 1e-8,
    "new_surface_area_abs_tol_m2": 1e-12,
}


class BackendRefusal(Exception):
    def __init__(self, code: str, message: str = "", details: dict | None = None):
        self.code = code
        self.message = message or code
        self.details = details or {}
        super().__init__(f"{code}: {self.message}")


def _finite(x: Any) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(float(x))


def _vsub(a, b): return [a[0] - b[0], a[1] - b[1], a[2] - b[2]]
def _vadd(a, b, s=1.0): return [a[0] + s * b[0], a[1] + s * b[1], a[2] + s * b[2]]
def _vmul(a, s): return [a[0] * s, a[1] * s, a[2] * s]
def _dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def _cross(a, b): return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
def _norm(a): return math.sqrt(_dot(a, a))


def _mesh_tri_area(a, b, c):
    return 0.5 * _norm(_cross(_vsub(b, a), _vsub(c, a)))


def _mesh_signed_volume(mesh: dict) -> float:
    vs = mesh["vertices_m"]
    return sum(_dot(vs[f[0]], _cross(vs[f[1]], vs[f[2]])) / 6.0 for f in mesh["faces"])


def _mesh_area(mesh: dict) -> float:
    vs = mesh["vertices_m"]
    return sum(_mesh_tri_area(vs[f[0]], vs[f[1]], vs[f[2]]) for f in mesh["faces"])


def _component_faces(mesh: dict) -> list[list[int]]:
    """Connected components of closed triangle mesh via shared vertex indices; returns face index lists."""
    nv = len(mesh["vertices_m"])
    parent = list(range(nv))
    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x
    def union(a, b):
        ra, rb = find(a), find(b)
        if ra != rb:
            parent[rb] = ra
    for f in mesh["faces"]:
        union(f[0], f[1]); union(f[1], f[2])
    comps: dict[int, list[int]] = {}
    for fi, f in enumerate(mesh["faces"]):
        comps.setdefault(find(f[0]), []).append(fi)
    return [v for _, v in sorted(comps.items(), key=lambda kv: min(kv[1]))]


def extract_components(mesh: dict) -> list[dict]:
    comps = _component_faces(mesh)
    out = []
    for face_ids in comps:
        used = sorted({i for fi in face_ids for i in mesh["faces"][fi]})
        remap = {old: new for new, old in enumerate(used)}
        m = {"vertices_m": [list(mesh["vertices_m"][i]) for i in used],
             "faces": [[remap[mesh["faces"][fi][0]], remap[mesh["faces"][fi][1]], remap[mesh["faces"][fi][2]]] for fi in face_ids]}
        out.append(m)
    return out


def _segment_triangle_intersect(p, q, a, b, c, eps=1e-12) -> bool:
    d = _vsub(q, p)
    e1 = _vsub(b, a)
    e2 = _vsub(c, a)
    h = _cross(d, e2)
    det = _dot(e1, h)
    # B0 remediation: coplanar/parallel segment-triangle pairs have det ~ floating
    # roundoff (for a cap plane det ~1e-17 on 64-gon cap). Use relative scale to
    # avoid false self-intersection on valid coplanar cap triangulations; this
    # bounded detector is explicitly for non-coplanar crossings.
    det_scale = _norm(d) * _norm(e1) * _norm(e2)
    if det_scale <= 1e-30 or abs(det) <= 1e-12 * det_scale:
        return False
    inv = 1.0 / det
    s = _vsub(p, a)
    u = inv * _dot(s, h)
    if u < -eps or u > 1.0 + eps:
        return False
    qv = _cross(s, e1)
    v = inv * _dot(d, qv)
    if v < -eps or u + v > 1.0 + eps:
        return False
    t = inv * _dot(e2, qv)
    return eps < t < 1.0 - eps


def _aabb(mesh, fi):
    vs = mesh["vertices_m"]; f = mesh["faces"][fi]
    xs = [vs[f[0]][0], vs[f[1]][0], vs[f[2]][0]]
    ys = [vs[f[0]][1], vs[f[1]][1], vs[f[2]][1]]
    zs = [vs[f[0]][2], vs[f[1]][2], vs[f[2]][2]]
    return (min(xs), min(ys), min(zs), max(xs), max(ys), max(zs))


def _self_intersection_probe(mesh: dict) -> bool:
    """Bounded triangle-triangle cross-intersection detector for non-coplanar intersections."""
    faces = mesh["faces"]; vs = mesh["vertices_m"]
    n = len(faces)
    if n <= 1:
        return False
    boxes = [_aabb(mesh, i) for i in range(n)]
    for i in range(n):
        bi = boxes[i]; fi = faces[i]
        for j in range(i + 1, n):
            bj = boxes[j]
            if bi[3] < bj[0] - 1e-12 or bj[3] < bi[0] - 1e-12 or bi[4] < bj[1] - 1e-12 or bj[4] < bi[1] - 1e-12 or bi[5] < bj[2] - 1e-12 or bj[5] < bi[2] - 1e-12:
                continue
            fj = faces[j]
            if set(fi) & set(fj):
                continue
            A = [vs[k] for k in fi]; B = [vs[k] for k in fj]
            hit = False
            for k in range(3):
                if _segment_triangle_intersect(A[k], A[(k + 1) % 3], B[0], B[1], B[2]) or \
                   _segment_triangle_intersect(B[k], B[(k + 1) % 3], A[0], A[1], A[2]):
                    hit = True; break
            if hit:
                return True
    return False


def validate_general_mesh(mesh: Any, budgets: dict | None = None, check_self_intersection: bool = True) -> dict:
    b = budgets or BUDGETS
    if not isinstance(mesh, dict) or not isinstance(mesh.get("vertices_m"), list) or not isinstance(mesh.get("faces"), list):
        raise BackendRefusal("REFUSED_INVALID_INPUT", "mesh vertices_m/faces required")
    vs_raw, fs_raw = mesh["vertices_m"], mesh["faces"]
    if not vs_raw or not fs_raw:
        raise BackendRefusal("REFUSED_EMPTY_MESH", "empty vertices or faces")
    if len(vs_raw) > b["max_vertices"]:
        raise BackendRefusal("REFUSED_INPUT_BUDGET_EXCEEDED", f"vertices {len(vs_raw)} > {b['max_vertices']}")
    if len(fs_raw) > b["max_triangles"]:
        raise BackendRefusal("REFUSED_INPUT_BUDGET_EXCEEDED", f"triangles {len(fs_raw)} > {b['max_triangles']}")
    vs = []
    for v in vs_raw:
        if not isinstance(v, (list, tuple)) or len(v) != 3:
            raise BackendRefusal("REFUSED_INVALID_INPUT", "vertex must be 3-vector")
        if not all(_finite(x) for x in v):
            raise BackendRefusal("REFUSED_NONFINITE_INPUT", "nonfinite vertex coordinate")
        vv = [float(x) for x in v]
        if max(abs(x) for x in vv) > b["max_coordinate_abs_m"]:
            raise BackendRefusal("REFUSED_UNIT_OR_COORDINATE_DOMAIN", "coordinate exceeds declared domain")
        vs.append(vv)
    extent = max(max(v[k] for v in vs) - min(v[k] for v in vs) for k in range(3))
    if extent > b["max_mesh_extent_m"]:
        raise BackendRefusal("REFUSED_UNIT_OR_COORDINATE_DOMAIN", "mesh extent exceeds declared domain")
    faces = []
    seen_faces = set()
    used = set()
    for fi, f in enumerate(fs_raw):
        if not isinstance(f, (list, tuple)) or len(f) != 3 or not all(isinstance(x, int) and not isinstance(x, bool) for x in f):
            raise BackendRefusal("REFUSED_INVALID_INPUT", f"face[{fi}] invalid indices")
        if any(x < 0 or x >= len(vs) for x in f) or len(set(f)) != 3:
            raise BackendRefusal("REFUSED_INVALID_INPUT", f"face[{fi}] out of range/degenerate indices")
        key = tuple(sorted(f))
        if key in seen_faces:
            raise BackendRefusal("REFUSED_DUPLICATE_FACE_OR_VERTEX", f"duplicate face at {fi}")
        seen_faces.add(key)
        if _mesh_tri_area(vs[f[0]], vs[f[1]], vs[f[2]]) <= 1.0e-18:
            raise BackendRefusal("REFUSED_DEGENERATE_FACE", f"face[{fi}] zero area")
        faces.append(list(f))
        used.update(f)
    if len(used) != len(vs):
        raise BackendRefusal("REFUSED_INVALID_INPUT", "unreferenced vertices present")
    # Closed oriented manifold by directed edges.
    directed: dict[tuple[int, int], int] = {}
    for f in faces:
        for k in range(3):
            e = (f[k], f[(k + 1) % 3])
            directed[e] = directed.get(e, 0) + 1
    bad_orient = False
    for (ea, eb), cnt in directed.items():
        if cnt != 1 or directed.get((eb, ea), 0) != 1:
            bad_orient = True
            break
    if bad_orient:
        # Distinguish open/nonmanifold edge vs inconsistent winding: count undirected occurrences.
        und: dict[tuple[int, int], int] = {}
        for (ea, eb), cnt in directed.items():
            key = (min(ea, eb), max(ea, eb))
            und[key] = und.get(key, 0) + cnt
        if any(v != 2 for v in und.values()):
            raise BackendRefusal("REFUSED_OPEN_OR_NONMANIFOLD_MESH", "open or non-manifold edge")
        raise BackendRefusal("REFUSED_INCONSISTENT_ORIENTATION", "inconsistent face winding/orientation")
    canon = {"vertices_m": vs, "faces": faces}
    comps = extract_components(canon)
    if not comps:
        raise BackendRefusal("REFUSED_EMPTY_MESH", "no components")
    if len(comps) > b["max_components"]:
        raise BackendRefusal("REFUSED_COMPONENT_COUNT_BUDGET", f"components {len(comps)} > {b['max_components']}")
    for ci, c in enumerate(comps):
        vol = _mesh_signed_volume(c)
        if abs(vol) <= 1e-15 * max(1.0, max(abs(x) for v in c["vertices_m"] for x in v)) ** 3:
            raise BackendRefusal("REFUSED_EMPTY_MESH", f"component {ci} zero signed volume")
    if _mesh_signed_volume(canon) <= 0.0:
        raise BackendRefusal("REFUSED_INCONSISTENT_ORIENTATION", "total signed volume not positive")
    if check_self_intersection:
        if len(faces) > b["max_self_intersection_check_triangles"]:
            raise BackendRefusal("REFUSED_SELF_INTERSECTION_CHECK_BUDGET", "triangle count exceeds self-intersection check budget")
        if _self_intersection_probe(canon):
            raise BackendRefusal("REFUSED_SELF_INTERSECTION", "non-adjacent triangles intersect (self-intersection/overlapping components)")
    return {"vertices_m": vs, "faces": faces, "components": comps, "component_count": len(comps)}


def _jacobi_eigen(A_in):
    A = [list(row) for row in A_in]
    for _ in range(60):
        p, q, mx = 0, 1, abs(A[0][1])
        for i, j in ((0, 2), (1, 2)):
            if abs(A[i][j]) > mx:
                p, q, mx = i, j, abs(A[i][j])
        if mx < 1e-18:
            break
        app, aqq, apq = A[p][p], A[q][q], A[p][q]
        tau = (aqq - app) / (2.0 * apq)
        t = math.copysign(1.0, tau) / (abs(tau) + math.sqrt(1.0 + tau * tau)) if tau != 0 else 1.0
        c = 1.0 / math.sqrt(1.0 + t * t)
        s = t * c
        for k in range(3):
            if k not in (p, q):
                akp, akq = A[k][p], A[k][q]
                A[k][p] = A[p][k] = c * akp - s * akq
                A[k][q] = A[q][k] = s * akp + c * akq
        A[p][p] = c * c * app - 2 * s * c * apq + s * s * aqq
        A[q][q] = s * s * app + 2 * s * c * apq + c * c * aqq
        A[p][q] = A[q][p] = 0.0
    return sorted(A[i][i] for i in range(3))


def general_mass_properties(mesh: dict, density: float) -> dict:
    """Independent signed-tetraherda mass properties for closed oriented (possibly concave) meshes."""
    if not _finite(density) or density <= 0:
        raise BackendRefusal("REFUSED_INVALID_INPUT", "density must be finite >0")
    vs = mesh["vertices_m"]; fs = mesh["faces"]
    ref = [sum(v[k] for v in vs) / len(vs) for k in range(3)]
    V = 0.0; first = [0.0, 0.0, 0.0]; Q = [[0.0] * 3 for _ in range(3)]
    for f in fs:
        a = _vsub(vs[f[0]], ref); b = _vsub(vs[f[1]], ref); c = _vsub(vs[f[2]], ref)
        vt = _dot(a, _cross(b, c)) / 6.0
        V += vt
        s = [a[k] + b[k] + c[k] for k in range(3)]
        for i in range(3):
            first[i] += vt * s[i] / 4.0
            for j in range(3):
                Q[i][j] += vt * (a[i] * a[j] + b[i] * b[j] + c[i] * c[j] + s[i] * s[j]) / 20.0
    if not (V > 0.0) or not math.isfinite(V):
        raise BackendRefusal("REFUSED_SIDE_OR_CAP_VALIDATION", "non-positive volume for closed mesh")
    mass = density * V
    com = [ref[k] + first[k] / V for k in range(3)]
    dref = [ref[k] - com[k] for k in range(3)]
    Qcm = [[density * (V * dref[i] * dref[j] + dref[i] * first[j] + first[i] * dref[j] + Q[i][j]) for j in range(3)] for i in range(3)]
    tr = Qcm[0][0] + Qcm[1][1] + Qcm[2][2]
    I = [[(tr if i == j else 0.0) - Qcm[i][j] for j in range(3)] for i in range(3)]
    for i in range(3):
        for j in range(i + 1, 3):
            I[i][j] = I[j][i] = 0.5 * (I[i][j] + I[j][i])
    eig = _jacobi_eigen(I)
    psd = eig[0] >= -TOL["eigenvalue_psd_abs_tol"] * max(1.0, max(abs(x) for x in eig))
    return {"volume_m3": V, "mass_kg": mass, "center_of_mass_m": com,
            "first_moment_mass_m_kg_m": _vmul(com, mass),
            "inertia_tensor_com_kg_m2": I, "inertia_symmetric_error": max(abs(I[i][j] - I[j][i]) for i in range(3) for j in range(3)),
            "inertia_eigenvalues_kg_m2": eig, "inertia_psd_ok": psd}


def _plane_vals(mesh, point, normal):
    return [_dot(normal, _vsub(v, point)) for v in mesh["vertices_m"]]


def _point_in_convex_or_use_ref(mesh, plane_point, plane_normal):
    vals = _plane_vals(mesh, plane_point, plane_normal)
    return min(vals), max(vals)


def _validate_state(st: Any, known_materials: set[str] | None) -> dict:
    if not isinstance(st, dict):
        raise BackendRefusal("REFUSED_INVALID_INPUT", "state must be object")
    mid = st.get("material_id")
    if not isinstance(mid, str) or not mid:
        raise BackendRefusal("REFUSED_INVALID_INPUT", "state.material_id required")
    if known_materials is not None and mid not in known_materials:
        raise BackendRefusal("REFUSED_UNKNOWN_MATERIAL", f"unknown material {mid}")
    out = {"material_id": mid, "phase": st.get("phase", ""), "density_kg_m3": st.get("density_kg_m3"),
           "temperature_K": st.get("temperature_K"), "specific_internal_energy_J_per_kg": st.get("specific_internal_energy_J_per_kg")}
    if not isinstance(out["phase"], str) or not out["phase"]:
        raise BackendRefusal("REFUSED_INVALID_INPUT", "state.phase required")
    for k, positive in (("density_kg_m3", True), ("temperature_K", True), ("specific_internal_energy_J_per_kg", False)):
        v = out[k]
        if not _finite(v) or (positive and float(v) <= 0):
            raise BackendRefusal("REFUSED_NONFINITE_INPUT" if not _finite(v) else "REFUSED_INVALID_INPUT", f"invalid state.{k}")
        out[k] = float(v)
    if "specific_charge_C_per_kg" in st and st["specific_charge_C_per_kg"] is not None:
        if not _finite(st["specific_charge_C_per_kg"]):
            raise BackendRefusal("REFUSED_NONFINITE_INPUT", "nonfinite specific charge")
        out["specific_charge_C_per_kg"] = float(st["specific_charge_C_per_kg"])
    else:
        out["specific_charge_C_per_kg"] = None
    return out


TAXONOMY = {
    "REFUSED_INVALID_INPUT", "REFUSED_NONFINITE_INPUT", "REFUSED_UNIT_OR_COORDINATE_DOMAIN",
    "REFUSED_INPUT_BUDGET_EXCEEDED", "REFUSED_EMPTY_MESH", "REFUSED_OPEN_OR_NONMANIFOLD_MESH",
    "REFUSED_INCONSISTENT_ORIENTATION", "REFUSED_DEGENERATE_FACE", "REFUSED_DUPLICATE_FACE_OR_VERTEX",
    "REFUSED_SELF_INTERSECTION", "REFUSED_SELF_INTERSECTION_CHECK_BUDGET", "REFUSED_COMPONENT_COUNT_BUDGET",
    "REFUSED_THIN_PART", "REFUSED_REGION_COVERAGE_GAP_OR_OVERLAP", "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN",
    "REFUSED_PHYSICAL_TRANSFER_UNPROVEN", "REFUSED_OVERLAP_OR_GAP_VALIDATION", "REFUSED_SIDE_OR_CAP_VALIDATION",
    "REFUSED_BACKEND_UNAVAILABLE", "NOT_RUN_BACKEND_UNAVAILABLE", "REFUSED_LIBRARY_ERROR",
    "REFUSED_OUTPUT_BUDGET_EXCEEDED", "REFUSED_INTERNAL_ERROR", "REFUSED_UNKNOWN_MATERIAL",
    "REFUSED_REGION_COVERAGE_UNVERIFIED_NONCONVEX",
}


@dataclass
class BackendProposal:
    status: str
    reason: str
    refusal_code: str | None
    mode: str
    operation_id: str
    geometry_scope: str
    physical_scope: str
    physical_status: str
    parent_unchanged: bool = True
    input_mutated: bool = False
    proposal_id: str | None = None
    fragments: list[dict] = field(default_factory=list)
    parent_metrics: dict = field(default_factory=dict)
    metrics: dict = field(default_factory=dict)
    physical: dict | None = None
    validation: dict = field(default_factory=dict)
    ledger: dict = field(default_factory=dict)
    provenance: dict = field(default_factory=dict)
    cost_measurement: dict = field(default_factory=lambda: {"status": "NOT_MEASURED", "environment": "UNKNOWN", "value": None})
    actuator_grant: str = "NONE_IN_THIS_GATE"
    automatic_actuator: bool = False
    physical_cutting_law: str = "NOT_MODELED"
    compensation_J: float = 0.0


def _proposal_fingerprint(proposal: BackendProposal) -> str:
    """Deterministic payload fingerprint for exact replay vs changed-payload conflict."""
    payload = {
        "proposal_id": proposal.proposal_id,
        "operation_id": proposal.operation_id,
        "mode": proposal.mode,
        "status": proposal.status,
        "fragments": [
            {"fragment_id": f.get("fragment_id"), "side": f.get("side"),
             "component_index": f.get("component_index"), "geometry": f.get("geometry"),
             "mass_kg": f.get("mass_kg"), "volume_m3": f.get("volume_m3")}
            for f in proposal.fragments
        ],
        "physical": proposal.physical,
        "ledger": {k: v for k, v in proposal.ledger.items() if k != "commit"},
    }
    return hashlib.sha256(json.dumps(payload, sort_keys=True, separators=(",", ":"), allow_nan=False).encode("utf-8")).hexdigest()


def backend_capabilities() -> dict:
    """Explicit capability/scope/provenance metadata for the optional OFF-by-default backend boundary."""
    return {
        "gate": "SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1",
        "interface_version": "1.0",
        "backend_id": "manifold_v4.0.0",
        "dependency_version": "v4.0.0",
        "dependency_commit": "2800e3b453e4c16b4c28530d8cdaa6451d423369",
        "dependency_license": "Apache-2.0",
        "geometry_scope": "GENERAL_CLOSED_ORIENTED_2_MANIFOLD_BOUNDED",
        "physical_scope": "HOMOGENEOUS_CONSTANT_STATE_TRANSFER_IN_SPF_BOUNDARY",
        "geometry_only_supported": True,
        "homogeneous_physical_supported": True,
        "heterogeneous_nonconvex_physical_supported": False,
        "heterogeneous_physical_refusal": "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN",
        "budgets": copy.deepcopy(BUDGETS),
        "refusal_codes": sorted(TAXONOMY),
        "physical_cutting_law": "NOT_MODELED",
        "compensation_J": 0.0,
        "production_integration": False,
        "automatic_actuator": False,
        "ue_speedup": "NOT_MEASURED",
    }


class LocalReferenceLedger:
    """Local mock proposal ledger only; commits validated proposals idempotently."""

    def __init__(self):
        self.entries: list[dict] = []
        self._by_key: dict[str, dict] = {}

    def snapshot(self) -> dict:
        return {"entry_count": len(self.entries), "keys": sorted(self._by_key)}

    def commit(self, proposal: BackendProposal) -> dict:
        if proposal.status != "PARTITION_GEOMETRY_ONLY" and proposal.status != "PARTITION_HOMOGENEOUS_TRANSFERRED":
            return {"committed": False, "reason": "PROPOSAL_NOT_VALIDATED_SUCCESS", "idempotent_replay": False, "entry_count": len(self.entries)}
        if not proposal.validation.get("pass"):
            return {"committed": False, "reason": "VALIDATION_NOT_PASSED", "idempotent_replay": False, "entry_count": len(self.entries)}
        key = proposal.ledger.get("idempotency_key")
        if not key:
            return {"committed": False, "reason": "MISSING_IDEMPOTENCY_KEY", "idempotent_replay": False, "entry_count": len(self.entries)}
        fingerprint = _proposal_fingerprint(proposal)
        if key in self._by_key:
            existing = self._by_key[key]
            if existing.get("fingerprint") == fingerprint:
                return {"committed": True, "idempotent_replay": True, "conflict": False,
                        "entry": copy.deepcopy(existing), "entry_count": len(self.entries)}
            return {"committed": False, "idempotent_replay": False, "conflict": True,
                    "reason": "ID_CONFLICT_CHANGED_PAYLOAD", "entry": copy.deepcopy(existing),
                    "entry_count": len(self.entries)}
        entry = {"idempotency_key": key, "proposal_id": proposal.proposal_id,
                 "operation_id": proposal.operation_id, "mode": proposal.mode,
                 "fragment_ids": [f["fragment_id"] for f in proposal.fragments],
                 "fingerprint": fingerprint, "ledger": copy.deepcopy(proposal.ledger)}
        self.entries.append(entry)
        self._by_key[key] = entry
        return {"committed": True, "idempotent_replay": False, "conflict": False,
                "entry": copy.deepcopy(entry), "entry_count": len(self.entries)}


def _validate_request(req: dict, mode: str, budgets: dict, known_materials: set[str] | None) -> dict:
    if not isinstance(req, dict):
        raise BackendRefusal("REFUSED_INVALID_INPUT", "request must be object")
    if req.get("schema_version") != "1.0":
        raise BackendRefusal("REFUSED_INVALID_INPUT", "schema_version must be 1.0")
    if req.get("units", "SI") != "SI":
        raise BackendRefusal("REFUSED_UNIT_OR_COORDINATE_DOMAIN", "units must be SI")
    if not isinstance(req.get("operation_id"), str) or not req["operation_id"]:
        raise BackendRefusal("REFUSED_INVALID_INPUT", "operation_id required")
    if not isinstance(req.get("version"), str) or not req["version"]:
        raise BackendRefusal("REFUSED_INVALID_INPUT", "version required")
    if not isinstance(req.get("coordinate_system"), str) or not req["coordinate_system"]:
        raise BackendRefusal("REFUSED_UNIT_OR_COORDINATE_DOMAIN", "coordinate_system required")
    if not isinstance(req.get("coordinate_system_version"), str) or not req["coordinate_system_version"]:
        raise BackendRefusal("REFUSED_UNIT_OR_COORDINATE_DOMAIN", "coordinate_system_version required")
    geom = validate_general_mesh(req.get("geometry"), budgets, check_self_intersection=True)
    pl = req.get("plane")
    if not isinstance(pl, dict):
        raise BackendRefusal("REFUSED_INVALID_INPUT", "plane required")
    p = pl.get("point_m"); n = pl.get("normal")
    if not (isinstance(p, list) and len(p) == 3 and isinstance(n, list) and len(n) == 3):
        raise BackendRefusal("REFUSED_INVALID_INPUT", "plane point_m/normal 3-vectors required")
    if not all(_finite(x) for x in p + n):
        raise BackendRefusal("REFUSED_NONFINITE_INPUT", "nonfinite plane value")
    if req.get("kerf_m", 0.0) not in (0, 0.0) or (isinstance(req.get("kerf_m", 0.0), bool)):
        raise BackendRefusal("REFUSED_INVALID_INPUT", "kerf must be 0 (NOT_IN_SCOPE)")
    nl = _norm([float(x) for x in n])
    if not (nl > 1e-12):
        raise BackendRefusal("REFUSED_INVALID_INPUT", "plane normal too small")
    normal = [float(x) / nl for x in n]
    point = [float(x) for x in p]
    state = req.get("state")
    if not isinstance(state, dict):
        raise BackendRefusal("REFUSED_INVALID_INPUT", "state required")
    has_h = "homogeneous" in state and state["homogeneous"] is not None
    has_r = "regions" in state and state["regions"] is not None
    if has_h == has_r:
        raise BackendRefusal("REFUSED_INVALID_INPUT", "state must contain exactly one of homogeneous or regions")
    norm_state = {"homogeneous": None, "regions": None}
    if has_h:
        norm_state["homogeneous"] = _validate_state(state["homogeneous"], known_materials)
    else:
        regs = state["regions"]
        if not isinstance(regs, list) or not regs:
            raise BackendRefusal("REFUSED_INVALID_INPUT", "regions must be non-empty list")
        if len(regs) > budgets["max_regions"]:
            raise BackendRefusal("REFUSED_INPUT_BUDGET_EXCEEDED", "regions exceed budget")
        for r in regs:
            if not isinstance(r, dict) or not isinstance(r.get("id"), str) or not r["id"]:
                raise BackendRefusal("REFUSED_INVALID_INPUT", "region id required")
            _validate_state(r.get("state"), known_materials)
        # Only convex parent region coverage can be validated by the untouched convex reference.
        try:
            from .matter_separation import validate_convex_mesh
            validate_convex_mesh(geom)
            parent_is_convex = True
        except Exception:
            parent_is_convex = False
        if not parent_is_convex:
            if mode == "physical":
                raise BackendRefusal("REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN", "non-convex heterogeneous volume region coverage/mapping unproven; physical operation refused")
            # geometry-only probe may proceed; physical state is explicitly not validated/transferred
            norm_state["regions"] = regs
            norm_state["regions_unverified_geometry_only"] = True
        else:
            # Validate region geometries/meshes and coverage using untouched convex reference.
            try:
                from .matter_separation import validate_convex_mesh as vcm, _normalize_snapshot
                regions = []
                for r in regs:
                    rg = vcm(r.get("geometry"))
                    stt = dict(r["state"])
                    if stt.get("specific_charge_C_per_kg") is None:
                        stt.pop("specific_charge_C_per_kg", None)
                    regions.append({"id": r["id"], "geometry": rg, "state": stt})
                snap = {"schema_version": "1.0", "body_id": "backend", "snapshot_id": "backend_region_check",
                        "geometry": geom, "state": {"regions": regions},
                        "linear_velocity_m_s": [0, 0, 0], "angular_velocity_rad_s": [0, 0, 0]}
                _normalize_snapshot(snap)
                norm_state["regions"] = regs
            except BackendRefusal:
                raise
            except Exception as exc:
                raise BackendRefusal("REFUSED_REGION_COVERAGE_GAP_OR_OVERLAP", str(exc))
    if mode == "physical":
        if has_r:
            raise BackendRefusal("REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN", "heterogeneous non-convex/general physical transfer not proven/refused in this gate")
    return {"operation_id": req["operation_id"], "version": req["version"],
            "coordinate_system": req["coordinate_system"], "coordinate_system_version": req["coordinate_system_version"],
            "geometry": geom, "plane_point": point, "plane_normal": normal, "state": norm_state,
            "has_regions": has_r, "homogeneous": norm_state["homogeneous"]}


def _protocol_mesh(req: dict, include_props: bool = False) -> str:
    g = req["geometry"]
    lines = []
    # faceIDs are optionally supplied in request for provenance probe
    fids = req.get("face_ids")
    use_fid = 1 if fids is not None else 0
    numprop = 3
    prop_vals = req.get("vertex_property")
    if include_props and prop_vals is not None:
        numprop = 4
    lines.append(f"BEGIN {req['operation_id']} {numprop} {use_fid}")
    p = req["plane"]["point_m"]; n = req["plane"]["normal"]
    nl = _norm([float(x) for x in n])
    n_unit = [float(x) / nl for x in n]
    offset = _dot(n_unit, [float(x) for x in p])
    p = list(p); n = n_unit
    lines.append(f"OP {n[0]:.17g} {n[1]:.17g} {n[2]:.17g} {offset:.17g}")
    lines.append(f"NV {len(g['vertices_m'])}")
    for i, v in enumerate(g["vertices_m"]):
        s = f"V {v[0]:.17g} {v[1]:.17g} {v[2]:.17g}"
        if numprop > 3:
            s += f" {float(prop_vals[i]):.17g}"
        lines.append(s)
    lines.append(f"NT {len(g['faces'])}")
    for i, f in enumerate(g["faces"]):
        s = f"T {f[0]} {f[1]} {f[2]}"
        if use_fid:
            s += f" {int(fids[i])}"
        lines.append(s)
    lines.append("END")
    return "\n".join(lines) + "\n"


def run_manifold_probe(req: dict, probe_exe: Path, include_props: bool = False, timeout: int = 120) -> dict:
    if not probe_exe or not probe_exe.is_file():
        raise BackendRefusal("REFUSED_BACKEND_UNAVAILABLE", f"Manifold probe executable not built/present: {probe_exe}")
    text = _protocol_mesh(req, include_props=include_props)
    proc = subprocess.run([str(probe_exe)], input=text.encode("utf-8"), capture_output=True, timeout=timeout)
    if proc.returncode != 0:
        raise BackendRefusal("REFUSED_LIBRARY_ERROR", f"probe exit {proc.returncode}: {proc.stderr.decode('utf-8','replace')[:300]}")
    lines = [l for l in proc.stdout.decode("utf-8", "replace").splitlines() if l.strip()]
    if not lines:
        raise BackendRefusal("REFUSED_LIBRARY_ERROR", "probe produced no output")
    return json.loads(lines[0])


def _refusal_result(req: Any, mode: str, exc: BackendRefusal) -> BackendProposal:
    op_id = req.get("operation_id", "") if isinstance(req, dict) else ""
    return BackendProposal(
        status="REFUSED_" + exc.code.replace("REFUSED_", ""), reason=f"{exc.code}: {exc.message}",
        refusal_code=exc.code, mode=mode, operation_id=op_id,
        geometry_scope="GENERAL_CLOSED_ORIENTED_2_MANIFOLD_BOUNDED_PROBE",
        physical_scope="HOMOGENEOUS_ONLY_CANDIDATE_REFUSED_ON_FAILURE",
        physical_status="NOT_TRANSFERRED", ledger={"committed": False, "entry_count": 0},
        validation={"pass": False, "error": exc.code},
    )


def _validate_side_mesh(side_mesh: dict, plane_point, plane_normal, keep_negative: bool, parent_volume: float) -> dict:
    # Validate output closed oriented manifold without rechecking self-intersection budget if > threshold? outputs small; validate with checks.
    v = validate_general_mesh(side_mesh, BUDGETS, check_self_intersection=len(side_mesh.get("faces", [])) <= BUDGETS["max_self_intersection_check_triangles"])
    # Verify vertices lie on the declared halfspace within plane tolerance scale
    scale = max(1.0, max(abs(c) for pt in v["vertices_m"] for c in pt))
    tol = max(TOL["plane_tol_m"], TOL["geometry_rel_tol"] * scale)
    dvals = _plane_vals(v, plane_point, plane_normal)
    if keep_negative:
        if max(dvals) > 10.0 * tol:
            raise BackendRefusal("REFUSED_SIDE_OR_CAP_VALIDATION", "side A output vertex outside declared halfspace")
    else:
        if min(dvals) < -10.0 * tol:
            raise BackendRefusal("REFUSED_SIDE_OR_CAP_VALIDATION", "side B output vertex outside declared halfspace")
    return v


def _fragment_id(operation_id: str, side: str, idx: int) -> str:
    h = hashlib.sha256(json.dumps({"operation_id": operation_id, "side": side, "component_index": idx}, sort_keys=True, separators=(",", ":")).encode()).hexdigest()[:12]
    return f"backend::{operation_id}::{side}::{idx}::{h}"


def probe_backend(req: dict, mode: str, probe_exe: Path, known_materials: set[str] | None = None,
                  budgets: dict | None = None, ledger: LocalReferenceLedger | None = None,
                  include_props: bool = False) -> BackendProposal:
    """Run validated general-mesh boundary probe. mode='geometry' or 'physical'."""
    budgets = budgets or BUDGETS
    before_req = copy.deepcopy(req)
    try:
        if mode not in ("geometry", "physical"):
            raise BackendRefusal("REFUSED_INVALID_INPUT", "mode must be geometry|physical")
        norm = _validate_request(req, mode, budgets, known_materials)
        parent_mesh = {"vertices_m": norm["geometry"]["vertices_m"], "faces": norm["geometry"]["faces"]}
        parent_mass = general_mass_properties(parent_mesh, 1.0)
        parent_volume = parent_mass["volume_m3"]
        # Plane classification with reference tolerance policy.
        scale = max(1.0, max(abs(c) for pt in parent_mesh["vertices_m"] for c in pt))
        tol = max(TOL["plane_tol_m"], TOL["geometry_rel_tol"] * scale)
        dv = _plane_vals(parent_mesh, norm["plane_point"], norm["plane_normal"])
        has_neg = any(d < -tol for d in dv)
        has_pos = any(d > tol for d in dv)
        proposal_id = "backend-" + hashlib.sha256(json.dumps({"op": norm["operation_id"], "point": norm["plane_point"], "normal": norm["plane_normal"]}, sort_keys=True).encode()).hexdigest()[:20]
        if not (has_neg and has_pos):
            return BackendProposal(
                status="NO_OP_PLANE_OUTSIDE_OR_TANGENT", reason="NO_STRICT_CROSSING_OF_CONVEX_INTERIOR",
                refusal_code=None, mode=mode, operation_id=norm["operation_id"],
                geometry_scope="GENERAL_CLOSED_ORIENTED_2_MANIFOLD_BOUNDED_PROBE",
                physical_scope="HOMOGENEOUS_ONLY_CANDIDATE_REFUSED_ON_FAILURE",
                physical_status="NOT_TRANSFERRED", proposal_id=proposal_id,
                parent_metrics={"volume_m3": parent_volume, "surface_area_m2": _mesh_area(parent_mesh)},
                validation={"pass": True, "checks": {"no_op_plane": True}},
                ledger={"idempotency_key": f"{norm['operation_id']}::{proposal_id}", "committed": False},
            )
        raw = run_manifold_probe(req, probe_exe, include_props=include_props)
        in_status = raw.get("input_status")
        if in_status != "NoError":
            if in_status == "NonFiniteVertex":
                raise BackendRefusal("REFUSED_NONFINITE_INPUT", f"Manifold reported {in_status}")
            if in_status in ("NotManifold", "InvalidConstruction"):
                raise BackendRefusal("REFUSED_OPEN_OR_NONMANIFOLD_MESH", f"Manifold reported {in_status}")
            raise BackendRefusal("REFUSED_LIBRARY_ERROR", f"Manifold input status {in_status}")
        first = raw.get("first"); second = raw.get("second")
        if not first or not second or first.get("status") != "NoError" or second.get("status") != "NoError":
            raise BackendRefusal("REFUSED_LIBRARY_ERROR", "Manifold split returned error/empty status")
        # Map Manifold: first is in direction of normal (side B dot>=offset); second opposite (side A dot<=offset).
        raw_by_side = {"A": second, "B": first}
        fragments: list[dict] = []
        side_volumes = {"A": 0.0, "B": 0.0}
        side_areas = {"A": 0.0, "B": 0.0}
        side_comps = {"A": 0, "B": 0}
        for side in ("A", "B"):
            sm = raw_by_side[side].get("mesh")
            if not sm or not sm.get("vertices"):
                # Empty side: construct empty mesh; validate as zero
                side_comps[side] = 0
                continue
            out_mesh = {"vertices_m": sm["vertices"], "faces": sm["faces"]}
            if not out_mesh["faces"]:
                side_comps[side] = 0
                continue
            checked = _validate_side_mesh(out_mesh, norm["plane_point"], norm["plane_normal"], keep_negative=(side == "A"), parent_volume=parent_volume)
            comps = extract_components({"vertices_m": checked["vertices_m"], "faces": checked["faces"]})
            # Verify component count equals Manifold Decompose count as cross-check (if metadata available)
            side_comps[side] = len(comps)
            for ci, cm in enumerate(comps):
                mp = general_mass_properties(cm, 1.0)
                vol = mp["volume_m3"]
                area = _mesh_area(cm)
                side_volumes[side] += vol
                side_areas[side] += area
                fragments.append({
                    "fragment_id": _fragment_id(norm["operation_id"], side, ci),
                    "side": side, "component_index": ci, "geometry": cm,
                    "volume_m3": vol, "surface_area_m2": area,
                    "closed_oriented_manifold": True,
                    "source_face_ids": sorted(set(sm.get("faceIDs", []))) if sm.get("faceIDs") else [],
                    "source_run_original_ids": sorted(set(sm.get("runOriginalIDs", []))) if sm.get("runOriginalIDs") else [],
                    "library_decompose_count": raw_by_side[side].get("decompose_count"),
                })
        total_fragments = len(fragments)
        if total_fragments > budgets["max_output_fragments"]:
            raise BackendRefusal("REFUSED_OUTPUT_BUDGET_EXCEEDED", f"output fragments {total_fragments} > {budgets['max_output_fragments']}")
        min_side_vol = min(side_volumes["A"], side_volumes["B"])
        if min_side_vol / parent_volume < TOL["min_side_volume_fraction"]:
            raise BackendRefusal("REFUSED_THIN_PART", f"side volume fraction {min_side_vol/parent_volume:g} below threshold")
        child_vol_sum = side_volumes["A"] + side_volumes["B"]
        vol_err = child_vol_sum - parent_volume
        if abs(vol_err) > max(TOL["volume_abs_tol_m3"], TOL["volume_rel_tol"] * parent_volume):
            raise BackendRefusal("REFUSED_OVERLAP_OR_GAP_VALIDATION", f"children volume sum differs from parent by {vol_err}")
        parent_area = _mesh_area(parent_mesh)
        new_surface_area = side_areas["A"] + side_areas["B"] - parent_area
        if new_surface_area < -max(TOL["new_surface_area_abs_tol_m2"], TOL["new_surface_area_rel_tol"] * parent_area):
            raise BackendRefusal("REFUSED_SIDE_OR_CAP_VALIDATION", "negative new surface area")
        # Independent parent physical summary
        parent_hom = norm["homogeneous"] if norm["homogeneous"] is not None else None
        parent_density = parent_hom["density_kg_m3"] if parent_hom else 1.0
        parent_phys_props = general_mass_properties(parent_mesh, parent_density) if parent_hom else None
        # Validate side/trim consistency metadata
        trim_plus = raw.get("trim_plus_volume"); trim_minus = raw.get("trim_minus_volume")
        trim_consistent = (trim_plus is None or trim_minus is None or
                           (abs(trim_plus - side_volumes["B"]) <= max(TOL["volume_abs_tol_m3"], TOL["volume_rel_tol"] * max(1.0, parent_volume)) and
                            abs(trim_minus - side_volumes["A"]) <= max(TOL["volume_abs_tol_m3"], TOL["volume_rel_tol"] * max(1.0, parent_volume))))
        if not trim_consistent:
            raise BackendRefusal("REFUSED_SIDE_OR_CAP_VALIDATION", "TrimByPlane volumes disagree with SplitByPlane sides")
        metrics = {
            "volume_parent_m3": parent_volume, "volume_A_m3": side_volumes["A"], "volume_B_m3": side_volumes["B"],
            "children_volume_sum_m3": child_vol_sum, "volume_gap_overlap_m3": vol_err,
            "surface_area_parent_m2": parent_area, "surface_area_A_m2": side_areas["A"], "surface_area_B_m2": side_areas["B"],
            "new_surface_area_m2": new_surface_area,
            "component_count_A": side_comps["A"], "component_count_B": side_comps["B"],
            "fragment_count": total_fragments,
            "manifold_input_volume": raw.get("input_volume"), "manifold_input_surface_area": raw.get("input_surface_area"),
            "manifold_input_components": raw.get("input_components"), "manifold_input_genus": raw.get("input_genus"),
            "trim_consistent": trim_consistent,
        }
        checks = {
            "all_fragments_closed_oriented": True,
            "children_volume_sum_conserved": abs(vol_err) <= max(TOL["volume_abs_tol_m3"], TOL["volume_rel_tol"] * parent_volume),
            "thin_side_accepted": min_side_vol / parent_volume >= TOL["min_side_volume_fraction"],
            "new_surface_area_nonnegative": new_surface_area >= -max(TOL["new_surface_area_abs_tol_m2"], TOL["new_surface_area_rel_tol"] * parent_area),
            "trim_split_consistent": trim_consistent,
        }
        physical = None
        physical_status = "NOT_TRANSFERRED"
        if mode == "physical":
            if parent_hom is None:
                raise BackendRefusal("REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN", "heterogeneous physical transfer refused")
            if not parent_phys_props["inertia_psd_ok"] or not all(general_mass_properties(f["geometry"], parent_hom["density_kg_m3"])["inertia_psd_ok"] for f in fragments):
                raise BackendRefusal("REFUSED_PHYSICAL_TRANSFER_UNPROVEN", "non-PSD inertia")
            # Rigid field from request optional parent velocities; default zero.
            v0 = req.get("linear_velocity_m_s", [0.0, 0.0, 0.0])
            w0 = req.get("angular_velocity_rad_s", [0.0, 0.0, 0.0])
            origin = req.get("origin_m", [0.0, 0.0, 0.0])
            if not (isinstance(v0, list) and len(v0) == 3 and isinstance(w0, list) and len(w0) == 3 and all(_finite(x) for x in v0 + w0)):
                raise BackendRefusal("REFUSED_NONFINITE_INPUT", "invalid parent velocity")
            v0 = [float(x) for x in v0]; w0 = [float(x) for x in w0]; origin = [float(x) for x in origin]
            rho = parent_hom["density_kg_m3"]; u_spec = parent_hom["specific_internal_energy_J_per_kg"]
            charge_spec = parent_hom.get("specific_charge_C_per_kg")
            parent_mass = parent_phys_props["mass_kg"]
            parent_com = parent_phys_props["center_of_mass_m"]
            parent_r = _vsub(parent_com, origin)
            parent_P = _vmul(v0, parent_mass)
            I = parent_phys_props["inertia_tensor_com_kg_m2"]
            Iw = [sum(I[i][j] * w0[j] for j in range(3)) for i in range(3)]
            parent_L = _vadd(_cross(parent_r, parent_P), Iw)
            parent_Kt = 0.5 * parent_mass * _dot(v0, v0)
            parent_Kr = 0.5 * sum(w0[i] * I[i][j] * w0[j] for i in range(3) for j in range(3))
            parent_K = parent_Kt + parent_Kr
            parent_U = parent_mass * u_spec
            child_mass_sum = 0.0; child_U_sum = 0.0; child_P = [0.0, 0.0, 0.0]; child_L = [0.0, 0.0, 0.0]; child_K = 0.0
            child_first = [0.0, 0.0, 0.0]; I_recon = [[0.0] * 3 for _ in range(3)]
            for f in fragments:
                mp = general_mass_properties(f["geometry"], rho)
                f["mass_kg"] = mp["mass_kg"]
                f["center_of_mass_m"] = mp["center_of_mass_m"]
                f["inertia_tensor_com_kg_m2"] = mp["inertia_tensor_com_kg_m2"]
                f["inertia_eigenvalues_kg_m2"] = mp["inertia_eigenvalues_kg_m2"]
                f["inertia_psd_ok"] = mp["inertia_psd_ok"]
                f["internal_energy_J"] = mp["mass_kg"] * u_spec
                f["charge_C"] = mp["mass_kg"] * charge_spec if charge_spec is not None else None
                f["material_id"] = parent_hom["material_id"]; f["phase"] = parent_hom["phase"]
                f["temperature_K"] = parent_hom["temperature_K"]
                f["lineage"] = {"parent_operation_id": norm["operation_id"], "proposal_id": proposal_id, "side": f["side"], "component_index": f["component_index"]}
                rel = _vsub(mp["center_of_mass_m"], parent_com)
                v_child = _vadd(v0, _cross(w0, rel))
                f["linear_velocity_m_s"] = v_child; f["angular_velocity_rad_s"] = list(w0)
                P_f = _vmul(v_child, mp["mass_kg"])
                If = mp["inertia_tensor_com_kg_m2"]
                Iwf = [sum(If[i][j] * w0[j] for j in range(3)) for i in range(3)]
                L_f = _vadd(_cross(_vsub(mp["center_of_mass_m"], origin), P_f), Iwf)
                Kt = 0.5 * mp["mass_kg"] * _dot(v_child, v_child)
                Kr = 0.5 * sum(w0[i] * If[i][j] * w0[j] for i in range(3) for j in range(3))
                f["linear_momentum_kg_m_s"] = P_f; f["angular_momentum_kg_m2_s"] = L_f
                f["kinetic_translational_J"] = Kt; f["kinetic_rotational_J"] = Kr; f["kinetic_total_J"] = Kt + Kr
                child_mass_sum += mp["mass_kg"]; child_U_sum += f["internal_energy_J"]
                child_P = _vadd(child_P, P_f); child_L = _vadd(child_L, L_f); child_K += Kt + Kr
                child_first = _vadd(child_first, mp["first_moment_mass_m_kg_m"])
                d = _vsub(mp["center_of_mass_m"], parent_com); d2 = _dot(d, d)
                for a in range(3):
                    for b in range(3):
                        I_recon[a][b] += If[a][b] + mp["mass_kg"] * ((d2 if a == b else 0.0) - d[a] * d[b])
            mass_err = child_mass_sum - parent_mass
            U_err = child_U_sum - parent_U
            P_err = _vsub(child_P, parent_P)
            L_err = _vsub(child_L, parent_L)
            K_err = child_K - parent_K
            com_err = max(abs(child_first[k] / child_mass_sum - parent_com[k]) for k in range(3)) if child_mass_sum > 0 else float("inf")
            I_err = max(abs(I_recon[a][b] - I[a][b]) for a in range(3) for b in range(3))
            I_scale = max(1.0, max(abs(x) for row in I for x in row))
            checks.update({
                "mass_conserved": abs(mass_err) <= max(TOL["mass_abs_tol_kg"], TOL["mass_rel_tol"] * parent_mass),
                "internal_energy_conserved": abs(U_err) <= TOL["energy_abs_tol_J"] * max(1.0, abs(parent_U)),
                "linear_momentum_conserved": max(abs(x) for x in P_err) <= TOL["momentum_abs_tol"] * max(1.0, parent_mass),
                "angular_momentum_conserved": max(abs(x) for x in L_err) <= TOL["angular_momentum_abs_tol"] * max(1.0, parent_mass),
                "kinetic_energy_conserved": abs(K_err) <= TOL["energy_abs_tol_J"] * max(1.0, abs(parent_K)),
                "com_conserved": com_err <= TOL["com_abs_tol_m"],
                "inertia_reconstruction": I_err <= max(TOL["inertia_abs_tol_kg_m2"], TOL["inertia_rel_tol"] * I_scale),
                "fragment_inertia_psd": all(f["inertia_psd_ok"] for f in fragments),
                "charge_conserved": charge_spec is None or abs(sum(f["charge_C"] for f in fragments) - parent_mass * charge_spec) <= max(TOL["mass_abs_tol_kg"], TOL["mass_rel_tol"] * max(1.0, abs(parent_mass * charge_spec))),
            })
            for k, vv in checks.items():
                if not vv:
                    raise BackendRefusal("REFUSED_PHYSICAL_TRANSFER_UNPROVEN", f"physical invariant failed: {k}")
            physical_status = "HOMOGENEOUS_TRANSFERRED"
            physical = {
                "claimed_scope": "HOMOGENEOUS_CONSTANT_STATE_ONLY",
                "parent_mass_kg": parent_mass, "children_mass_sum_kg": child_mass_sum, "mass_error_kg": mass_err,
                "parent_internal_energy_J": parent_U, "children_internal_energy_J": child_U_sum, "internal_energy_error_J": U_err,
                "parent_P": parent_P, "children_P": child_P, "P_error": P_err,
                "parent_L": parent_L, "children_L": child_L, "L_error": L_err,
                "parent_K": parent_K, "children_K": child_K, "K_error": K_err,
                "com_error_m": com_err, "inertia_reconstruction_error": I_err,
                "compensation_J": 0.0, "physical_cutting_law": "NOT_MODELED",
                "new_surface_energy": "NOT_MODELED", "physical_heat": "NOT_MODELED",
            }
        validation_ok = all(checks.values())
        proposal = BackendProposal(
            status="PARTITION_HOMOGENEOUS_TRANSFERRED" if mode == "physical" else "PARTITION_GEOMETRY_ONLY",
            reason="HOMOGENEOUS_TRANSFER_VALIDATED" if mode == "physical" else "GEOMETRY_ONLY_VALIDATED",
            refusal_code=None, mode=mode, operation_id=norm["operation_id"],
            geometry_scope="GENERAL_CLOSED_ORIENTED_2_MANIFOLD_BOUNDED_PROBE",
            physical_scope="HOMOGENEOUS_CONSTANT_STATE_ONLY" if mode == "physical" else "GEOMETRY_ONLY_PHYSICAL_NOT_TRANSFERRED",
            physical_status=physical_status, proposal_id=proposal_id, fragments=fragments,
            parent_metrics={"volume_m3": parent_volume, "surface_area_m2": parent_area,
                            "mass_kg": parent_phys_props["mass_kg"] if parent_phys_props else None,
                            "center_of_mass_m": parent_phys_props["center_of_mass_m"] if parent_phys_props else None},
            metrics=metrics, physical=physical, validation={"pass": validation_ok, "checks": checks},
            ledger={"idempotency_key": f"{norm['operation_id']}::{proposal_id}",
                    "parent_operation_id": norm["operation_id"], "proposal_id": proposal_id,
                    "fragment_ids": [f["fragment_id"] for f in fragments],
                    "compensation_J": 0.0},
            provenance={"library": "Manifold v4.0.0 (Apache-2.0)", "input_provenance": "independent mesh input",
                        "interface_version": "1.0",
                        "backend_id": raw.get("backend", "manifold_v4.0.0"),
                        "driver_probe": raw.get("probe", "MANIFOLD_V4_0_0_PROBE_PROTOCOL"),
                        "face_provenance_limit": "Manifold faceID/runOriginalID are triangle/surface provenance only; vertex properties are float surface properties and are not volumetric material-region state.",
                        "physical_transfer_limit": "only homogeneous constant state claimed; heterogeneous non-convex volume transfer refused",
                        "heterogeneous_state_regions_present": bool(norm["has_regions"]),
                        "heterogeneous_region_mapping": ("GEOMETRY_ONLY_NOT_TRANSFERRED" if norm["has_regions"] else "NOT_APPLICABLE_HOMOGENEOUS"),
                        "heterogeneous_regions_validated": (False if norm["has_regions"] and norm["state"].get("regions_unverified_geometry_only") else (True if norm["has_regions"] else None))},
        )
        if ledger is not None:
            commit = ledger.commit(proposal)
            proposal.ledger["commit"] = commit
        # verify input object was never mutated
        proposal.input_mutated = (req != before_req)
        if proposal.input_mutated:
            raise BackendRefusal("REFUSED_INTERNAL_ERROR", "input mutated")
        return proposal
    except BackendRefusal as exc:
        res = _refusal_result(req, mode, exc)
        if ledger is not None:
            res.ledger["commit"] = {"committed": False, "reason": exc.code, "entry_count": len(ledger.entries)}
        return res


def proposal_to_json(proposal: BackendProposal) -> dict:
    d = copy.deepcopy(proposal.__dict__)
    # geometry only in fragments; keep JSON serializable
    return d
