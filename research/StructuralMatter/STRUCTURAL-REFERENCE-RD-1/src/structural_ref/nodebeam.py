"""Explicit dynamic 2D node-beam network (NB)."""
from __future__ import annotations

import math
from typing import Dict, List, Optional, Sequence, Tuple

import numpy as np

from .lattice import bond_stiffness_from_E, node_mass, triangular_geometry, assemble_axial_stiffness, solve_dirichlet, free_nodes_to_dofs
from .oracles import pd_cell_bonds, lattice_elastic_constants


class NodeBeamSystem:
    """Point masses joined by axial beams (tension/compression, optional damping/plasticity/break)."""

    def __init__(self, nodes: np.ndarray, bonds: np.ndarray, k: float, node_mass_kg: float,
                 damping: float = 0.0, break_strain: float = float("inf"),
                 yield_strain: Optional[float] = None, fixed_mask: Optional[np.ndarray] = None):
        self.nodes = np.asarray(nodes, dtype=float)
        self.bonds = np.asarray(bonds, dtype=int)
        self.n = len(self.nodes)
        self.b = len(self.bonds)
        self.k = float(k)
        self.m = np.full(self.n, float(node_mass_kg), dtype=float)
        self.damping = float(damping)
        self.break_strain = float(break_strain)
        self.yield_strain = None if yield_strain is None else float(yield_strain)
        self.L0 = np.linalg.norm(self.nodes[self.bonds[:, 1]] - self.nodes[self.bonds[:, 0]], axis=1)
        self.Lr = self.L0.copy()
        self.active = np.ones(self.b, dtype=bool)
        self.x = self.nodes.copy()
        self.v = np.zeros((self.n, 2), dtype=float)
        self.fixed_mask = np.zeros(self.n, dtype=bool) if fixed_mask is None else np.asarray(fixed_mask, dtype=bool)
        self.E_plast = 0.0
        self.E_frac = 0.0
        self.E_damp = 0.0
        self.W_ext = 0.0
        self.broken_events = 0
        self.plastic_events = 0
        self._f_prev = np.zeros((self.n, 2), dtype=float)
        self._initialized = False
        self.E_plast_rate_last = 0.0

    def set_state(self, x: np.ndarray, v: np.ndarray) -> None:
        self.x = np.asarray(x, dtype=float).copy()
        self.v = np.asarray(v, dtype=float).copy()
        self._f_prev, _ = self.compute_forces(self.x, self.v)
        self._initialized = True

    def compute_forces(self, x: np.ndarray, v: np.ndarray, apply_events: bool = False) -> Tuple[np.ndarray, Dict[str, float]]:
        """Elastic/damping forces on current active bonds (events handled at step boundary)."""
        if apply_events:
            # backward-compatible call path: apply events first, then forces
            self.apply_events_at_current_state()
        b = np.nonzero(self.active)[0]
        f = np.zeros((self.n, 2), dtype=float)
        if len(b) == 0:
            return f, {"U_el": 0.0, "damp_rate": 0.0, "E_plast_inc": 0.0, "E_frac_inc": 0.0, "broken": 0, "max_strain": 0.0}
        i = self.bonds[b, 0]
        j = self.bonds[b, 1]
        d = x[j] - x[i]
        L = np.linalg.norm(d, axis=1)
        n = d / L[:, None]
        ext = L - self.Lr[b]
        vrel = np.sum((v[j] - v[i]) * n, axis=1)
        fmag = self.k * ext + self.damping * vrel
        U_el = float(0.5 * self.k * np.sum(ext * ext))
        damp_rate = float(self.damping * np.sum(vrel * vrel))
        fvec = fmag[:, None] * n
        np.add.at(f, i, fvec)
        np.add.at(f, j, -fvec)
        if np.any(self.fixed_mask):
            f[self.fixed_mask] = 0.0
        strain_total = (L - self.L0[b]) / self.L0[b]
        max_strain = float(np.max(strain_total)) if len(strain_total) else 0.0
        return f, {
            "U_el": U_el, "damp_rate": damp_rate, "E_plast_inc": 0.0,
            "E_frac_inc": 0.0, "broken": 0, "max_strain": max_strain,
        }

    def apply_events_at_current_state(self) -> Dict[str, int]:
        """Check plasticity and bond break at the current positions; update ledger accordingly."""
        b = np.nonzero(self.active)[0]
        out = {"broken": 0, "plastic": 0, "E_frac_inc": 0.0, "E_plast_inc": 0.0}
        if len(b) == 0:
            return out
        i = self.bonds[b, 0]
        j = self.bonds[b, 1]
        d = self.x[j] - self.x[i]
        L = np.linalg.norm(d, axis=1)
        if self.yield_strain is not None:
            ext_total = L - self.Lr[b]
            ey = self.yield_strain * self.L0[b]
            over = np.abs(ext_total) > ey
            if np.any(over):
                sign = np.sign(ext_total[over])
                pl_inc = ext_total[over] - sign * ey[over]
                self.Lr[b[over]] += pl_inc
                E_pl = float(np.sum(np.abs(self.k * ey[over] * pl_inc)))
                self.E_plast += E_pl
                self.plastic_events += int(np.count_nonzero(over))
                out["plastic"] = int(np.count_nonzero(over))
                out["E_plast_inc"] = E_pl
        ext = L - self.Lr[b]
        strain_total = (L - self.L0[b]) / self.L0[b]
        if math.isfinite(self.break_strain):
            to_break = strain_total > self.break_strain
            if np.any(to_break):
                E_frac_inc = float(0.5 * self.k * np.sum(ext[to_break] ** 2))
                self.E_frac += E_frac_inc
                n_b = int(np.count_nonzero(to_break))
                self.broken_events += n_b
                self.active[b[to_break]] = False
                out["broken"] = n_b
                out["E_frac_inc"] = E_frac_inc
        return out

    def step(self, dt: float) -> Dict[str, float]:
        """Velocity-Verlet step with velocity-dependent damping; events at step boundary."""
        if not self._initialized:
            self._f_prev, _ = self.compute_forces(self.x, self.v)
            self._initialized = True
        a_prev = self._f_prev / self.m[:, None]
        v_half = self.v + 0.5 * dt * a_prev
        self.x = self.x + dt * v_half
        f_new, diag = self.compute_forces(self.x, v_half)
        a_new = f_new / self.m[:, None]
        self.v = v_half + 0.5 * dt * a_new
        self.E_damp += diag["damp_rate"] * dt
        ev = self.apply_events_at_current_state()
        self._f_prev, _ = self.compute_forces(self.x, self.v)
        diag.update({"broken": ev["broken"], "E_frac_inc": ev["E_frac_inc"], "E_plast_inc": ev["E_plast_inc"]})
        return diag

    def step_yoshida(self, dt: float) -> Dict[str, float]:
        """4th-order symmetric composition for velocity-independent (damping=0) force; events at boundary."""
        if self.damping != 0.0:
            return self.step(dt)
        cbrt2 = 2.0 ** (1.0 / 3.0)
        w1 = 1.0 / (2.0 - cbrt2)
        w0 = -cbrt2 / (2.0 - cbrt2)
        c = [0.5 * w1, 0.5 * (w0 + w1), 0.5 * (w0 + w1), 0.5 * w1]
        d = [w1, w0, w1]
        diag_last = None
        self.x = self.x + c[0] * dt * self.v
        for k in range(3):
            f, diag = self.compute_forces(self.x, self.v)
            self.v = self.v + d[k] * dt * (f / self.m[:, None])
            self.x = self.x + c[k + 1] * dt * self.v
            diag_last = diag
        ev = self.apply_events_at_current_state()
        f_end, diag_end = self.compute_forces(self.x, self.v)
        self._f_prev = f_end
        if diag_last is not None:
            diag_last.update({"broken": ev["broken"], "E_frac_inc": ev["E_frac_inc"], "E_plast_inc": ev["E_plast_inc"], "max_strain": diag_end["max_strain"]})
        return diag_last if diag_last is not None else {"max_strain": 0.0}

    def energy_state(self) -> Dict[str, float]:
        b = np.nonzero(self.active)[0]
        if len(b):
            i, j = self.bonds[b, 0], self.bonds[b, 1]
            L = np.linalg.norm(self.x[j] - self.x[i], axis=1)
            ext = L - self.Lr[b]
            U = float(0.5 * self.k * np.sum(ext * ext))
        else:
            U = 0.0
        K = float(0.5 * np.sum(self.m * np.sum(self.v * self.v, axis=1)))
        return {"K": K, "U_el": U, "E_plast": self.E_plast, "E_frac": self.E_frac, "E_damp": self.E_damp, "W_ext": self.W_ext}

    def total_energy(self) -> float:
        s = self.energy_state()
        return s["K"] + s["U_el"] + s["E_plast"] + s["E_frac"] + s["E_damp"]

    def connected_components(self) -> Tuple[np.ndarray, int]:
        from .connectivity import components_full
        active_edges = self.bonds[self.active]
        return components_full(self.n, active_edges)


def beam_geometry(a: float, L: float = 0.5, H: float = 0.05) -> Tuple[np.ndarray, np.ndarray]:
    return triangular_geometry(L, H, a)


def make_beam_system(a: float, E: float = 30e9, rho: float = 2500.0, t: float = 1.0,
                     L: float = 0.5, H: float = 0.05, damping: float = 0.0,
                     break_strain: float = float("inf"), yield_strain: Optional[float] = None) -> NodeBeamSystem:
    nodes, bonds = beam_geometry(a, L, H)
    k, _ = bond_stiffness_from_E(E, t)
    m = node_mass(rho, a, t)
    return NodeBeamSystem(nodes, bonds, k, m, damping=damping, break_strain=break_strain, yield_strain=yield_strain)


def affine_patch_nodebeam(a: float = 0.02, nx: int = 12, ny: int = 8, E: float = 30e9, t: float = 1.0) -> Dict[str, object]:
    """NB affine patch test uses the same triangular axial network geometry and virial oracle."""
    from .lattice import affine_patch_test
    res = affine_patch_test(a=a, nx=nx, ny=ny, E=E, t=t)
    res = dict(res)
    res["model"] = "node_beam"
    return res


def cantilever_nodebeam(spacings: Sequence[float], L: float = 0.5, H: float = 0.05, P: float = 1000.0,
                        E: float = 30e9, t: float = 1.0) -> List[Dict[str, object]]:
    """Static stiffness response of the NB axial network (same elastic operator as dynamic NB)."""
    from .lattice import cantilever_test
    rows = cantilever_test("node_beam", L, H, P, E, 1.0 / 3.0, spacings, t=t, horizon_factor=0.0)
    return rows


def make_impact_strip(a: float, L: float = 0.4, H: float = 0.04, E: float = 30e9, rho: float = 2500.0,
                      t: float = 1.0, damping: float = 0.0, break_strain: float = 0.02,
                      yield_strain: Optional[float] = None) -> Tuple[NodeBeamSystem, Dict[str, object]]:
    nodes, bonds = triangular_geometry(L, H, a)
    k, ck = bond_stiffness_from_E(E, t)
    m = node_mass(rho, a, t)
    sys = NodeBeamSystem(nodes, bonds, k, m, damping=damping, break_strain=break_strain, yield_strain=yield_strain)
    return sys, {"k_N_m": k, "m_node_kg": m, "oracle_constants": ck, "L_m": L, "H_m": H, "a_m": a}


def run_impact(a: float = 0.02, v_impact: float = 150.0, dt_factor: float = 1.0, n_steps: int = 400,
               break_strain: float = 0.02, yield_strain: Optional[float] = None,
               damping: float = 0.0, L: float = 0.4, H: float = 0.04, E: float = 30e9,
               rho: float = 2500.0, t: float = 1.0, striker_frac: float = 0.25,
               capture_trace: bool = False, return_system: bool = False) -> Dict[str, object]:
    sys, meta = make_impact_strip(a, L, H, E, rho, t, damping, break_strain, yield_strain)
    x, y = sys.nodes[:, 0], sys.nodes[:, 1]
    # striker: left segment initially moving with v_impact along +x; target at rest
    xcut = x.min() + striker_frac * (x.max() - x.min())
    striker = x <= xcut
    v0 = np.zeros_like(sys.x)
    v0[striker, 0] = v_impact
    sys.set_state(sys.x.copy(), v0)
    e0_state = sys.energy_state()
    E0 = e0_state["K"] + e0_state["U_el"]
    p0 = float(np.sum(sys.m[:, None] * sys.v, axis=0)[0])
    c = math.sqrt(E / rho)
    dt_cfl = 0.3 * a / c
    dt = dt_cfl * dt_factor
    trace = []
    t_sim = 0.0
    for step in range(n_steps):
        if damping == 0.0:
            diag = sys.step_yoshida(dt)
        else:
            diag = sys.step(dt)
        t_sim += dt
        if capture_trace:
            st = sys.energy_state()
            trace.append({
                "step": step + 1, "t_s": t_sim,
                "K": st["K"], "U_el": st["U_el"], "E_plast": st["E_plast"],
                "E_frac": st["E_frac"], "E_damp": st["E_damp"],
                "E_total": st["K"] + st["U_el"] + st["E_plast"] + st["E_frac"] + st["E_damp"],
                "broken": sys.broken_events,
            })
    fin = sys.energy_state()
    E_final = fin["K"] + fin["U_el"] + fin["E_plast"] + fin["E_frac"] + fin["E_damp"]
    E_num = E_final - E0  # W_ext=0 free-free
    p = float(np.sum(sys.m[:, None] * sys.v, axis=0)[0])
    comp, ncomp = sys.connected_components()
    # active components count (ignore isolated? all nodes active)
    frag_sizes = np.bincount(comp, minlength=sys.n)
    frag_sizes = frag_sizes[frag_sizes > 0]
    out = {
        "model": "node_beam", "a_m": a, "dt_s": dt, "dt_factor": dt_factor, "steps": n_steps,
        "t_sim_s": t_sim, "v_impact_m_s": v_impact, "break_strain": break_strain,
        "yield_strain": yield_strain, "damping": damping,
        "n_nodes": sys.n, "n_bonds_initial": sys.b, "bonds_broken": int(sys.broken_events),
        "plastic_events": int(sys.plastic_events), "fragments": int(ncomp),
        "fragment_sizes": [int(s) for s in sorted(frag_sizes.tolist(), reverse=True)][:20],
        "E0_J": float(E0), "K_J": float(fin["K"]), "U_el_J": float(fin["U_el"]),
        "E_plast_J": float(fin["E_plast"]), "E_frac_J": float(fin["E_frac"]),
        "E_damp_J": float(fin["E_damp"]), "E_num_residual_J": float(E_num),
        "closure_rel": float(abs(E_num) / max(E0, 1e-300)),
        "E_num_over_E0": float(E_num / max(E0, 1e-300)),
        "momentum_x_initial": p0, "momentum_x_final": p,
        "momentum_rel_error": float(abs(p - p0) / max(abs(p0), 1e-300)),
        "max_strain": float(diag["max_strain"]) if n_steps > 0 else 0.0,
        "meta": meta, "trace": trace if capture_trace else None,
    }
    if return_system:
        out["system"] = sys
    return out
