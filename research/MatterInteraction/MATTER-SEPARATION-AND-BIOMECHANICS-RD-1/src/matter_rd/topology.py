"""Topology change transaction and rigid/thermal state transfer ledger (SI)."""
import math

from . import geometry as geo
from .common import state_hash


class ETransferFailure:
    None_ = "None"
    InvalidInput = "InvalidInput"
    NonFinite = "NonFinite"
    MassMismatch = "MassMismatch"
    MomentumMismatch = "MomentumMismatch"
    AngularMismatch = "AngularMismatch"
    EnthalpyMismatch = "EnthalpyMismatch"
    CompositionMismatch = "CompositionMismatch"
    InertiaMismatch = "InertiaMismatch"
    EnergyCreation = "EnergyCreation"
    StaleGeneration = "StaleGeneration"
    VolumeMismatch = "VolumeMismatch"
    NotClosed = "NotClosed"


class MaterialBody:
    """Parent body snapshot: geometry + material ledger state (SI)."""

    def __init__(self, poly, density, velocity, omega, temperature_k=300.0,
                 cp_j_per_kg_k=840.0, composition=None, body_id="B0", generation=0,
                 functional_state=None):
        self.poly = poly
        self.density = float(density)
        self.velocity = tuple(float(x) for x in velocity)
        self.omega = tuple(float(x) for x in omega)
        self.temperature_k = float(temperature_k)
        self.cp = float(cp_j_per_kg_k)
        self.composition = dict(composition or {"SYN_A": 1.0})
        self.body_id = body_id
        self.generation = int(generation)
        self.functional_state = functional_state
        vol, cen, cov = geo.inertia_volume(poly)
        self.volume = vol
        self.mass = self.density * vol
        self.centre = cen
        self.cov = cov  # integral x x^T dV about centroid
        self.inertia = self._inertia_from_cov(self.density, cov)
        self.enthalpy_j = self.mass * self.cp * self.temperature_k

    @staticmethod
    def _inertia_from_cov(rho, cov):
        tr = cov[0][0] + cov[1][1] + cov[2][2]
        I = [[0.0] * 3 for _ in range(3)]
        for i in range(3):
            for j in range(3):
                I[i][j] = rho * ((tr if i == j else 0.0) - cov[i][j])
        return I

    def snapshot_hash(self):
        return state_hash({
            "id": self.body_id, "gen": self.generation,
            "poly": self.poly.to_dict(), "rho": self.density,
            "v": self.velocity, "w": self.omega,
            "T": self.temperature_k, "cp": self.cp,
            "comp": self.composition, "func": self.functional_state,
        })


def _add(a, b):
    return [a[i] + b[i] for i in range(3)]


def _sub(a, b):
    return [a[i] - b[i] for i in range(3)]


def _cross(a, b):
    return [a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0]]


def _mat_vec(M, v):
    return [sum(M[i][j] * v[j] for j in range(3)) for i in range(3)]


def _moments(children, reference):
    """Aggregate mass, p, L about reference, energy, enthalpy, composition, inertia."""
    M = 0.0
    P = [0.0, 0.0, 0.0]
    L = [0.0, 0.0, 0.0]
    K = 0.0
    H = 0.0
    comp = {}
    for c in children:
        m = c["mass"]
        r = _sub(c["centre"], reference)
        v = c["velocity"]
        w = c["omega"]
        M += m
        P = _add(P, [m * x for x in v])
        L = _add(L, _add([m * x for x in _cross(r, v)], _mat_vec(c["inertia"], w)))
        K += 0.5 * m * sum(x * x for x in v) + 0.5 * sum(w[i] * x for i, x in enumerate(_mat_vec(c["inertia"], w)))
        H += c["enthalpy_j"]
        for k, f in c["composition"].items():
            comp[k] = comp.get(k, 0.0) + m * f
    return {"mass": M, "p": P, "L": L, "K": K, "H": H, "comp_mass": comp}


def transfer_state(parent, children_spec, frame=None, injected=None):
    """Transfer rigid+thermal state of parent to child polyhedra.

    children_spec: list of dicts {poly, id}. frame: optional (R, boost) for
    frame-invariance test (applied to parent state AND geometry consistently).
    Returns (children_states, diagnostics, failure).
    """
    if not children_spec:
        return None, None, ETransferFailure.InvalidInput
    # finite checks
    vals = list(parent.velocity) + list(parent.omega) + [parent.density, parent.temperature_k, parent.cp]
    if not all(math.isfinite(x) for x in vals) or parent.mass <= 0.0:
        return None, None, ETransferFailure.NonFinite if any(not math.isfinite(x) for x in vals) else ETransferFailure.InvalidInput
    R, boost = frame if frame else (None, None)
    w_parent = list(parent.omega)
    v_parent = list(parent.velocity)
    cen_parent = list(parent.centre)
    if R is not None:
        # rotate vectors/tensors and geometry for frame invariance test
        w_parent = _mat_vec(R, w_parent)
        v_parent = _add(_mat_vec(R, v_parent), list(boost))
        cen_parent = _add(_mat_vec(R, cen_parent), list(boost))
    out = []
    for spec in children_spec:
        poly = spec["poly"]
        vol, cen, cov = geo.inertia_volume(poly)
        if vol <= 0.0 or not all(math.isfinite(x) for x in cen):
            return None, None, ETransferFailure.VolumeMismatch
        if R is not None:
            cen_t = _add(_mat_vec(R, list(cen)), list(boost))
            # rotate covariance tensor: R C R^T
            cov_t = [[sum(R[i][a] * cov[a][b] * R[j][b] for a in range(3) for b in range(3))
                      for j in range(3)] for i in range(3)]
        else:
            cen_t = list(cen)
            cov_t = cov
        mass = parent.density * vol
        inertia = MaterialBody._inertia_from_cov(parent.density, cov_t)
        r = _sub(cen_t, cen_parent)
        # rigid velocity field v + w x r
        v_child = _add(v_parent, _cross(w_parent, r))
        child = {
            "id": spec["id"], "parent_id": parent.body_id,
            "generation": parent.generation + 1,
            "poly": poly, "volume": vol, "mass": mass, "centre": tuple(cen_t),
            "inertia": inertia, "velocity": v_child, "omega": list(w_parent),
            "temperature_k": parent.temperature_k, "cp": parent.cp,
            "enthalpy_j": mass * parent.cp * parent.temperature_k,
            "composition": dict(parent.composition),
            "cov": cov_t, "functional_state": parent.functional_state,
            "frame": frame,
        }
        if injected == "drop_mass" and spec is children_spec[0]:
            child["mass"] *= 0.99
        if injected == "wrong_omega_sign" and spec is children_spec[0]:
            child["omega"] = [-x for x in w_parent]
        out.append(child)

    # reference: for frame variant, reference origin is also boosted
    ref = [0.0, 0.0, 0.0]
    if R is not None:
        ref = list(boost)
    agg = _moments(out, ref)
    pf = _moments([{"mass": parent.mass, "centre": tuple(cen_parent),
                    "velocity": v_parent, "omega": w_parent,
                    "inertia": parent.inertia, "enthalpy_j": parent.enthalpy_j,
                    "composition": parent.composition}], ref)
    # parent inertia in rotated frame
    if R is not None:
        Ip = [[sum(R[i][a] * parent.inertia[a][b] * R[j][b] for a in range(3) for b in range(3))
               for j in range(3)] for i in range(3)]
        pL = _add(_cross([parent.mass * x for x in _sub(cen_parent, ref)], v_parent), _mat_vec(Ip, w_parent))
        pK = 0.5 * parent.mass * sum(x * x for x in v_parent) + 0.5 * sum(w_parent[i] * x for i, x in enumerate(_mat_vec(Ip, w_parent)))
        pH = parent.enthalpy_j
    else:
        pL = _add(_cross([parent.mass * x for x in _sub(cen_parent, ref)], v_parent), _mat_vec(parent.inertia, w_parent))
        pK = 0.5 * parent.mass * sum(x * x for x in v_parent) + 0.5 * sum(w_parent[i] * x for i, x in enumerate(_mat_vec(parent.inertia, w_parent)))
        pH = parent.enthalpy_j

    mass_res = abs(agg["mass"] - parent.mass)
    p_res = math.sqrt(sum((agg["p"][i] - pf["p"][i]) ** 2 for i in range(3)))
    L_res = math.sqrt(sum((agg["L"][i] - pL[i]) ** 2 for i in range(3)))
    H_res = abs(agg["H"] - pH)
    comp_res = 0.0
    for k in set(list(parent.composition.keys()) + list(agg["comp_mass"].keys())):
        expected = parent.mass * parent.composition.get(k, 0.0)
        comp_res = max(comp_res, abs(agg["comp_mass"].get(k, 0.0) - expected))
    # inertia parallel-axis reconstruction about parent centroid (in frame)
    cov_sum = [[0.0] * 3 for _ in range(3)]
    for c in out:
        m = c["mass"]
        r = _sub(c["centre"], tuple(cen_parent))
        for i in range(3):
            for j in range(3):
                cov_sum[i][j] += parent.density * c["cov"][i][j] + m * r[i] * r[j]
    if R is not None:
        pcov = [[sum(R[i][a] * parent.cov[a][b] * R[j][b] for a in range(3) for b in range(3))
                 for j in range(3)] for i in range(3)]
    else:
        pcov = parent.cov
    mass_cov = [[parent.density * pcov[i][j] for j in range(3)] for i in range(3)]
    cov_scale = max(1e-30, max(abs(mass_cov[i][j]) for i in range(3) for j in range(3)))
    inertia_res = max(abs(cov_sum[i][j] - mass_cov[i][j]) for i in range(3) for j in range(3)) / cov_scale
    K_scale = max(1e-30, abs(pK))
    E_res = pK - agg["K"]  # rigid split should conserve KE; report any residual
    diag = {
        "mass_residual_kg": mass_res, "mass_rel": mass_res / parent.mass,
        "momentum_residual_kgm_s": p_res, "angular_residual": L_res,
        "enthalpy_residual_j": H_res, "composition_residual_kg": comp_res,
        "inertia_rel_residual": inertia_res,
        "parent_KE_J": pK, "children_KE_J": agg["K"],
        "energy_residual_J": E_res, "energy_balance_rel": abs(E_res) / K_scale,
        "child_masses": [c["mass"] for c in out],
        "child_centres": [list(c["centre"]) for c in out],
    }

    # validator contract
    def fail(code):
        return None, diag, code
    tol = {"mass_rel": 1e-12, "p_abs": 1e-9, "L_abs": 1e-9, "H_rel": 1e-12,
           "comp_abs": 1e-12, "inertia_rel": 1e-10, "energy_rel": 1e-9}
    if diag["mass_rel"] > tol["mass_rel"]:
        return fail(ETransferFailure.MassMismatch)
    if p_res > tol["p_abs"]:
        return fail(ETransferFailure.MomentumMismatch)
    if L_res > tol["L_abs"]:
        return fail(ETransferFailure.AngularMismatch)
    if H_res / max(parent.enthalpy_j, 1e-30) > tol["H_rel"]:
        return fail(ETransferFailure.EnthalpyMismatch)
    if comp_res > tol["comp_abs"]:
        return fail(ETransferFailure.CompositionMismatch)
    if inertia_res > tol["inertia_rel"]:
        return fail(ETransferFailure.InertiaMismatch)
    if E_res > 1e-9 * max(1.0, abs(pK)) or abs(E_res) / K_scale > tol["energy_rel"]:
        return fail(ETransferFailure.EnergyCreation)
    return out, diag, ETransferFailure.None_


def split_with_ledger(parent, point, normal, frame=None):
    """Plane split with transaction: snapshot -> plan -> validate -> commit/rollback."""
    snap_hash = parent.snapshot_hash()
    neg, pos, cut_fail = geo.clip_by_plane(parent.poly, point, normal)
    if cut_fail != geo.EFailure.None_:
        return None, {"failure": cut_fail, "rolled_back": True}, cut_fail
    base = f"{parent.body_id}.g{parent.generation + 1}"
    children_spec = [{"poly": neg, "id": base + ".c0"}, {"poly": pos, "id": base + ".c1"}]
    children, diag, t_fail = transfer_state(parent, children_spec, frame=frame)
    if t_fail != ETransferFailure.None_:
        # rollback: nothing derived remains committed, parent snapshot untouched
        return None, {"failure": t_fail, "rolled_back": True,
                      "snapshot_preserved": parent.snapshot_hash() == snap_hash, "diag": diag}, t_fail
    # validation: closed/oriented, volume sum, centroid moment
    vsum = sum(c["volume"] for c in children)
    vres = abs(vsum - parent.volume) / parent.volume
    mom = [sum(c["mass"] * c["centre"][i] for c in children) for i in range(3)]
    if frame is not None:
        R, boost = frame
        c_t = _add(_mat_vec(R, list(parent.centre)), list(boost))
        expected = [parent.mass * c_t[i] for i in range(3)]
    else:
        expected = [parent.mass * parent.centre[i] for i in range(3)]
    mres = math.sqrt(sum((mom[i] - expected[i]) ** 2 for i in range(3))) / max(1e-30, parent.mass)
    closure_ok = all(geo.is_closed_oriented(c["poly"])[0] for c in children)
    if vres > 1e-10 or mres > 1e-10 or not closure_ok:
        return None, {"failure": ETransferFailure.VolumeMismatch, "rolled_back": True,
                      "snapshot_preserved": parent.snapshot_hash() == snap_hash,
                      "volume_rel": vres, "centroid_rel": mres, "closed": closure_ok}, ETransferFailure.VolumeMismatch
    tx = {
        "parent_id": parent.body_id, "parent_generation": parent.generation,
        "child_ids": [c["id"] for c in children],
        "generation": parent.generation + 1,
        "lineage": {c["id"]: parent.body_id for c in children},
        "volume_rel_residual": vres, "centroid_rel_residual": mres,
        "closed_oriented": closure_ok, "commit": "committed",
        "parent_snapshot_hash": snap_hash,
    }
    return children, {"diag": diag, "tx": tx}, ETransferFailure.None_
