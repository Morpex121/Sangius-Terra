"""RD-3 CPU laboratory: DFSPH variants, transfer ledger, neighbor algorithms, surface tiles.

All CPU_EXPERIMENT_VERIFIED_SCOPED (Python proxy; not UE/GPU/native).
Reuses RD-2 math (read-only import from Game/docs/WATER-SYSTEM-COMPREHENSIVE-RD-2/scripts).
"""
from __future__ import annotations
import copy
import json
import math
import os
import sys
import time

import numpy as np
from scipy.spatial import cKDTree

HERE = os.path.dirname(os.path.abspath(__file__))
PKG = os.path.dirname(HERE)
REPO_DOCS = os.path.dirname(os.path.dirname(os.path.dirname(PKG)))
RD2_SCRIPTS = os.path.join(os.path.dirname(PKG), "WATER-SYSTEM-COMPREHENSIVE-RD-2", "scripts")
if RD2_SCRIPTS not in sys.path:
    sys.path.insert(0, RD2_SCRIPTS)
import rd2_lab as R2  # noqa: E402

PI = math.pi


# ============================================================ DFSPH R3
class DfsphR3Params:
    def __init__(self, rho0=1000.0, h=0.02, dt=1.0 / 240.0, max_error_pct=0.01,
                 max_error_v_pct=0.1, min_iter=2, max_iter=100, max_iter_v=100,
                 use_divergence=True, gvec=(0, 0, -9.81), visc_alpha=0.0,
                 bc_factor=1.0, xsph=0.0, warmstart=False, active_set=False,
                 max_substep_dt=0.005, cfl_v=0.5, cfl_accel=0.25, cfl_rho_guard=True,
                 max_retries=3, rho_max_guard=1.5, max_substeps=100000):
        self.rho0 = rho0; self.h = h; self.dt = dt
        self.max_error_pct = max_error_pct; self.max_error_v_pct = max_error_v_pct
        self.min_iter = min_iter; self.max_iter = max_iter; self.max_iter_v = max_iter_v
        self.use_divergence = use_divergence
        self.gvec = np.asarray(gvec, dtype=np.float64)
        self.visc_alpha = visc_alpha
        self.bc_factor = bc_factor
        self.xsph = xsph
        self.warmstart = warmstart
        self.active_set = active_set
        self.max_substep_dt = max_substep_dt
        self.cfl_v = cfl_v
        self.cfl_accel = cfl_accel
        self.cfl_rho_guard = cfl_rho_guard
        self.max_retries = max_retries
        self.rho_max_guard = rho_max_guard
        self.max_substeps = max_substeps


def dfsph_bc_factor(prm):
    return float(getattr(prm, "bc_factor", 1.0))


def _r3_pressure_accel(s, nb, gij, gb, pvec, bc_factor=1.0):
    i, j, bi, bj, bg = nb
    n = len(s.x)
    a = np.zeros((n, 3))
    if len(i):
        psum = pvec[i] + pvec[j]
        f = gij * psum[:, None]
        np.add.at(a, i, -(s.V[j])[:, None] * f)
        np.add.at(a, j, +(s.V[i])[:, None] * f)
    if len(bi):
        f = gb * (bc_factor * pvec[bi])[:, None]
        np.add.at(a, bi, -(s.bv[bj])[:, None] * f)
    return a


def _r3_delta(s, nb, gij, gb, bvel=None):
    """delta_i = V_i sum_f (v_i-v_j).grad + sum_b V_b (v_i - v_b).grad."""
    i, j, bi, bj, bg = nb
    delta = np.zeros(len(s.x))
    if len(i):
        dotij = np.sum((s.v[i] - s.v[j]) * gij, axis=1)
        np.add.at(delta, i, s.V[i] * dotij)
        np.add.at(delta, j, s.V[j] * dotij)
    if len(bi):
        vb = 0.0 if bvel is None else bvel[bj]
        dotb = np.sum((s.v[bi] - vb) * gb, axis=1)
        np.add.at(delta, bi, s.bv[bj] * dotb)
    return delta


def _r3_density(s, nb):
    i, j, bi, bj, bg = nb
    h = s.h; rho0 = s.rho0
    rho = s.m * R2.cubic_w(0.0, h)
    if len(i):
        d = np.linalg.norm(s.x[i] - s.x[j], axis=1)
        W = R2.cubic_w(d, np.maximum(h[i], h[j]))
        np.add.at(rho, i, s.m[j] * W)
        np.add.at(rho, j, s.m[i] * W)
    if len(bi):
        d = np.linalg.norm(bg, axis=1)
        W = R2.cubic_w(d, h[bi])
        np.add.at(rho, bi, rho0 * s.bv[bj] * W)
    s.rho = rho
    return rho


def _r3_aij_pj(s, nb, a, gij, gb):
    i, j, bi, bj, bg = nb
    val = np.zeros(len(s.x))
    if len(i):
        dotij = np.sum((a[i] - a[j]) * gij, axis=1)
        np.add.at(val, i, s.V[i] * dotij)
        np.add.at(val, j, s.V[j] * dotij)
    if len(bi):
        dotb = np.sum(a[bi] * gb, axis=1)
        np.add.at(val, bi, s.bv[bj] * dotb)
    return val


def _r3_factor(s, nb, gij, gb, bc_factor=1.0):
    i, j, bi, bj, bg = nb
    n = len(s.x)
    sumg = np.zeros(n); gpi = np.zeros((n, 3))
    if len(i):
        Vg_i = gij * s.V[j][:, None]
        Vg_j = gij * s.V[i][:, None]
        np.add.at(sumg, i, np.sum(Vg_i * Vg_i, axis=1))
        np.add.at(sumg, j, np.sum(Vg_j * Vg_j, axis=1))
        np.add.at(gpi, i, Vg_i)
        np.add.at(gpi, j, -Vg_j)
    if len(bi):
        Vbg = gb * (bc_factor * s.bv[bj])[:, None]
        np.add.at(gpi, bi, Vbg)
    sumg += np.sum(gpi * gpi, axis=1)
    factor = np.where(sumg > 1e-20, 1.0 / np.maximum(sumg, 1e-30), 0.0)
    return factor


def dfsph_step_r3(s, prm, accel_field=None, t=0.0, bounds_clamp=None,
                  active_mask=None, retry_state=None):
    """DFSPH substep with ablation switches. Returns diagnostics dict.

    s must have attributes: x, v, m, h, V, rho0, rho, bx, bv, and optionally bvel.
    accel_field: None -> prm.gvec constant; array (N,3) -> per-particle; callable(x,t).
    """
    dt = prm.dt
    n = len(s.x)
    rho0 = prm.rho0
    h = s.h
    bc = dfsph_bc_factor(prm)
    res = {"status": "OK", "iter_v": 0, "iter_p": 0, "density_err_v": 0.0,
           "density_err_p": 0.0, "W_pressure_J": 0.0, "W_pressure_indep_J": 0.0,
           "W_wall_J": 0.0, "W_xsph_J": 0.0, "W_visc_J": 0.0,
           "boundary_impulse_Ns": np.zeros(3),
           "boundary_torque_on_boundary_Nm": np.zeros(3),
           "retries": 0, "substeps": 0}
    if not (np.isfinite(dt) and dt > 0) or n == 0:
        res["status"] = "INVALID_INPUT"; return res
    if not (np.isfinite(h).all() and np.all(h > 0)):
        res["status"] = "INVALID_H"; return res
    if np.any(~np.isfinite(s.x)) or np.any(~np.isfinite(s.v)):
        res["status"] = "NON_FINITE_STATE"; return res
    if np.any(s.m <= 0) or np.any(s.V <= 0):
        res["status"] = "INVALID_MASS"; return res
    bvel = getattr(s, "bvel", None)
    if bvel is not None and len(s.bx) and bvel.shape != (len(s.bx), 3):
        res["status"] = "INVALID_BVEL"; return res
    # Validate and freeze the external acceleration field BEFORE any state mutation.
    if accel_field is None:
        acc_frozen = np.broadcast_to(prm.gvec, (n, 3)).copy()
    elif callable(accel_field):
        acc_frozen = np.asarray(accel_field(s.x, t), dtype=np.float64)
        if acc_frozen.shape != (n, 3) or np.any(~np.isfinite(acc_frozen)):
            res["status"] = "NON_FINITE_FIELD"; return res
    else:
        acc_frozen = np.asarray(accel_field, dtype=np.float64)
        if acc_frozen.shape != (n, 3) or np.any(~np.isfinite(acc_frozen)):
            res["status"] = "NON_FINITE_FIELD"; return res
    nb = R2.dfsph_compute_nb(s)
    i, j, bi, bj, bg = nb
    gij, gb = R2.dfsph_grads(s, nb)
    _r3_density(s, nb)
    if np.any(~np.isfinite(s.rho)) or np.any(s.rho <= 1e-6):
        res["status"] = "DENSITY_OUT_OF_DOMAIN"; return res
    factor = _r3_factor(s, nb, gij, gb, bc)
    ncnt = R2.dfsph_neighbor_count(s, nb)
    deficient = ncnt < 20
    # ---- divergence solve
    if prm.use_divergence:
        delta = _r3_delta(s, nb, gij, gb, bvel)
        dAdv = np.maximum(delta, 0.0)
        dAdv[deficient] = 0.0
        factorV = factor / dt
        pv = dAdv * factorV
        eta = (1.0 / dt) * prm.max_error_v_pct * 0.01 * rho0
        it = 0; chk = False; avg = 0.0
        while ((not chk) or it < 1) and it < prm.max_iter_v:
            a = _r3_pressure_accel(s, nb, gij, gb, pv, bc)
            aij = _r3_aij_pj(s, nb, a, gij, gb) * dt
            s_i = -dAdv
            resid = np.minimum(s_i - aij, 0.0)
            resid[deficient] = 0.0
            if prm.active_set:
                upd = resid != 0.0
                pv = np.where(upd, np.maximum(pv - 0.5 * resid * factorV, 0.0), pv)
            else:
                pv = np.maximum(pv - 0.5 * resid * factorV, 0.0)
            avg = -rho0 * float(np.sum(resid)) / n
            chk = avg <= eta
            it += 1
            if it >= prm.max_iter_v: break
        res["iter_v"] = it
        res["density_err_v"] = avg
        a = _r3_pressure_accel(s, nb, gij, gb, pv, bc)
        ke0 = 0.5 * float(np.sum(s.m * np.sum(s.v * s.v, axis=1)))
        dv = dt * a
        vmid = s.v + 0.5 * dv
        res["W_pressure_indep_J"] += float(np.sum(s.m[:, None] * vmid * dv))
        s.v = s.v + dv
        res["W_pressure_J"] += 0.5 * float(np.sum(s.m * np.sum(s.v * s.v, axis=1))) - ke0
        if len(bi):
            ab = -(s.bv[bj][:, None] * gb * pv[bi][:, None] * bc)
            imp = np.zeros(3); tq = np.zeros(3)
            for q in range(len(bi)):
                jb = -s.m[bi[q]] * ab[q] * dt
                imp += jb
                tq += np.cross(s.bx[bj[q]], jb)
            res["boundary_impulse_Ns"] += imp
            res["boundary_torque_on_boundary_Nm"] += tq
            if bvel is not None:
                res["W_wall_J"] += float(np.sum(s.m[bi] * np.sum(ab * bvel[bj], axis=1)) * dt)
        factor = factorV * dt
    # ---- non-pressure acceleration (frozen/validated at entry)
    s.v = s.v + acc_frozen * dt
    if prm.visc_alpha > 0 and len(i):
        diff = s.x[i] - s.x[j]; d2 = np.sum(diff * diff, axis=1); d = np.sqrt(d2)
        hh = np.maximum(h[i], h[j])
        vdotr = np.sum((s.v[i] - s.v[j]) * diff, axis=1)
        c = np.sqrt(2000.0 * 7.0 / rho0 * np.maximum(s.rho / rho0, 1e-12) ** 6)
        cbar = 0.5 * (c[i] + c[j]); rhobar = 0.5 * (s.rho[i] + s.rho[j])
        eps2 = (0.01 ** 2) * hh * hh
        pi = np.where(vdotr < 0, -prm.visc_alpha * cbar * hh * vdotr /
                      np.maximum(rhobar * (d2 + eps2), 1e-30), 0.0)
        Fv = gij * (-s.m[i] * s.m[j] * pi)[:, None]
        pwr = np.sum(Fv * (s.v[i] - s.v[j]), axis=1)
        res["W_visc_J"] = float(np.sum(np.maximum(-pwr, 0.0))) * dt
        av = np.zeros((n, 3))
        np.add.at(av, i, Fv / s.m[i][:, None]); np.add.at(av, j, -Fv / s.m[j][:, None])
        s.v = s.v + dt * av
    # ---- constant-density solve
    delta = _r3_delta(s, nb, gij, gb, bvel)
    dAdvP = s.rho / rho0 + dt * delta
    factorP = factor / (dt * dt)
    s0 = 1.0 - dAdvP
    prev_p = getattr(s, "_prev_p", None)
    if prm.warmstart and prev_p is not None and len(prev_p) == n:
        # SPlisHSPlasH warm-start (TimeStepDFSPH.cpp pressureSolve USE_WARMSTART branch)
        p = np.where(dAdvP > 1.0, 0.5 * np.minimum(prev_p, 0.00025) / (dt * dt), 0.0)
    else:
        p = -np.minimum(s0, 0.0) * factorP
    etaP = prm.max_error_pct * 0.01 * rho0
    it = 0; chk = False; avg = 0.0
    while ((not chk) or (it < prm.min_iter)) and it < prm.max_iter:
        a = _r3_pressure_accel(s, nb, gij, gb, p, bc)
        aij = _r3_aij_pj(s, nb, a, gij, gb) * (dt * dt)
        resid_vec = np.minimum(s0 - aij, 0.0)
        if prm.active_set:
            upd = resid_vec != 0.0
            p = np.where(upd, np.maximum(p - 0.5 * (s0 - aij) * factorP, 0.0), p)
        else:
            p = np.maximum(p - 0.5 * (s0 - aij) * factorP, 0.0)
        avg = -rho0 * float(np.sum(resid_vec)) / n
        chk = avg <= etaP
        it += 1
        if it >= prm.max_iter: break
    res["iter_p"] = it
    res["density_err_p"] = avg
    a = _r3_pressure_accel(s, nb, gij, gb, p, bc)
    ke0 = 0.5 * float(np.sum(s.m * np.sum(s.v * s.v, axis=1)))
    dv = dt * a
    vmid = s.v + 0.5 * dv
    res["W_pressure_indep_J"] += float(np.sum(s.m[:, None] * vmid * dv))
    s.v = s.v + dv
    res["W_pressure_J"] += 0.5 * float(np.sum(s.m * np.sum(s.v * s.v, axis=1))) - ke0
    if len(bi):
        ab = -(s.bv[bj][:, None] * gb * p[bi][:, None] * bc)
        imp = np.zeros(3); tq = np.zeros(3)
        for q in range(len(bi)):
            jb = -s.m[bi[q]] * ab[q] * dt
            imp += jb
            tq += np.cross(s.bx[bj[q]], jb)
        res["boundary_impulse_Ns"] += imp
        res["boundary_torque_on_boundary_Nm"] += tq
        if bvel is not None:
            res["W_wall_J"] += float(np.sum(s.m[bi] * np.sum(ab * bvel[bj], axis=1)) * dt)
    s._prev_p = p * (dt * dt) if prm.warmstart else None
    s._last_p = p.copy()
    # ---- XSPH velocity smoothing (optional)
    if prm.xsph > 0 and len(i):
        d = np.linalg.norm(s.x[i] - s.x[j], axis=1)
        W = R2.cubic_w(d, np.maximum(h[i], h[j]))
        num = np.zeros((n, 3)); den = np.zeros(n)
        rel = (s.v[j] - s.v[i]) * (s.m[j] / np.maximum(s.rho[j], 1e-12) * W)[:, None]
        np.add.at(num, i, rel); np.add.at(den, i, W * s.m[j] / np.maximum(s.rho[j], 1e-12))
        ke0 = 0.5 * float(np.sum(s.m * np.sum(s.v * s.v, axis=1)))
        s.v = s.v + prm.xsph * num
        ke1 = 0.5 * float(np.sum(s.m * np.sum(s.v * s.v, axis=1)))
        res["W_xsph_J"] = ke1 - ke0
    # ---- integrate positions + moving boundary particles
    s.x = s.x + dt * s.v
    if len(s.bx) and bvel is not None:
        s.bx = s.bx + dt * bvel
    if bounds_clamp is not None:
        lo = np.asarray(bounds_clamp[0], float); hi = np.asarray(bounds_clamp[1], float)
        for ax in range(3):
            low = s.x[:, ax] < lo[ax] + 0.25 * h
            s.x[low, ax] = lo[ax] + 0.25 * h[low]
            s.v[low, ax] = np.where(s.v[low, ax] < 0, 0.0, s.v[low, ax])
            high = s.x[:, ax] > hi[ax] - 0.25 * h
            s.x[high, ax] = hi[ax] - 0.25 * h[high]
            s.v[high, ax] = np.where(s.v[high, ax] > 0, 0.0, s.v[high, ax])
    res["substeps"] = 1
    return res


def dfsph_adaptive_frame(s, prm, dt_outer, accel_field=None, t0=0.0, max_substeps=None):
    """Adaptive substepping with force-based CFL, guard and retry on failure."""
    if not (np.isfinite(dt_outer) and dt_outer > 0):
        return {"status": "INVALID_DT", "substeps": 0, "retries": 0}
    total = {"status": "OK", "substeps": 0, "retries": 0, "iter_p": [], "iter_v": [],
             "W_pressure_J": 0.0, "W_pressure_indep_J": 0.0, "W_wall_J": 0.0,
             "W_xsph_J": 0.0, "W_visc_J": 0.0,
             "max_rho": 0.0, "min_rho": 1e300, "boundary_impulse_Ns": np.zeros(3),
             "boundary_torque_on_boundary_Nm": np.zeros(3),
             "dt_min": None, "dt_history": [], "t_history": []}
    t = t0; remaining = dt_outer
    budget = max_substeps if max_substeps is not None else prm.max_substeps
    guard = 0
    while remaining > dt_outer * 1e-12 and total["substeps"] < budget:
        # propose dt from max_substep_dt and CFL (advective/accel; acoustic not needed in DFSPH)
        vmax = float(np.max(np.linalg.norm(s.v, axis=1))) if len(s.x) else 0.0
        if accel_field is None:
            amax = float(np.linalg.norm(prm.gvec))
        elif callable(accel_field):
            af = np.asarray(accel_field(s.x, t), float)
            amax = float(np.max(np.linalg.norm(af, axis=1))) if len(af) else 0.0
        else:
            af = np.asarray(accel_field, float)
            amax = float(np.max(np.linalg.norm(af, axis=1))) if len(af) else 0.0
        dts = min(remaining, prm.max_substep_dt)
        if vmax > 1e-12:
            dts = min(dts, prm.cfl_v * float(np.min(s.h)) / vmax)
        if amax > 1e-12 and prm.cfl_accel > 0:
            dts = min(dts, math.sqrt(prm.cfl_accel * float(np.min(s.h)) / amax))
        dts = max(dts, 1e-7)
        saved = s.copy() if hasattr(s, "copy") else copy.deepcopy(s)
        saved_prev = getattr(s, "_prev_p", None)
        prm.dt = dts
        r = dfsph_step_r3(s, prm, accel_field=accel_field, t=t)
        if r["status"] == "OK" and prm.cfl_rho_guard:
            maxr = float(np.max(s.rho)) if len(s.rho) else 0.0
            if not np.isfinite(maxr) or maxr > prm.rho_max_guard * prm.rho0:
                r["status"] = "RHO_GUARD"
        if r["status"] != "OK" and total["retries"] < prm.max_retries and dts > 1e-7:
            s.x = saved.x.copy(); s.v = saved.v.copy(); s.rho = saved.rho.copy()
            if len(s.bx) and saved.bx.shape == s.bx.shape:
                s.bx = saved.bx.copy()
            s._prev_p = saved_prev
            total["retries"] += 1
            remaining = remaining  # retry same remaining with smaller dt
            prm.max_substep_dt = dts * 0.5
            guard += 1
            if guard > 20: total["status"] = "RETRY_EXHAUSTED"; break
            continue
        if r["status"] != "OK":
            total["status"] = r["status"]; total["substeps"] += r["substeps"]
            total["iter_p"].append(r["iter_p"]); total["iter_v"].append(r["iter_v"])
            return total
        total["substeps"] += 1
        total["iter_p"].append(r["iter_p"]); total["iter_v"].append(r["iter_v"])
        total["W_pressure_J"] += r["W_pressure_J"]
        total["W_pressure_indep_J"] += r["W_pressure_indep_J"]
        total["W_wall_J"] += r["W_wall_J"]
        total["W_xsph_J"] += r["W_xsph_J"]
        total["W_visc_J"] += r["W_visc_J"]
        total["boundary_impulse_Ns"] += r["boundary_impulse_Ns"]
        total["boundary_torque_on_boundary_Nm"] += r["boundary_torque_on_boundary_Nm"]
        total["dt_history"].append(dts); total["t_history"].append(t)
        total["max_rho"] = max(total["max_rho"], float(np.max(s.rho)))
        total["min_rho"] = min(total["min_rho"], float(np.min(s.rho)))
        total["dt_min"] = dts if total["dt_min"] is None else min(total["dt_min"], dts)
        remaining -= dts; t += dts
    if remaining > dt_outer * 1e-12:
        total["status"] = "BUDGET_EXHAUSTED"
    total["remaining_s"] = remaining
    return total


# ============================================================ Transfer ledger (Gate F)
class TransferLedger:
    """Single-authority region ledger with snapshot->plan->validate->commit/rollback."""

    REPRESENTATIONS = {"REST", "DFSPH_PATCH", "SHALLOW", "RIGID_ICE"}

    def __init__(self):
        self.regions = {}
        self.events = []
        self.seen_event_ids = set()
        self._epoch = 0
        self.history = []  # for rollback/audit

    def add_region(self, region_id, owner, mass, momentum, enthalpy, species, phase, volume,
                   stable_id, generation=0):
        st = {
            "regionId": int(region_id), "owner": owner, "stableId": str(stable_id),
            "generation": int(generation), "epoch": int(self._epoch),
            "massKg": float(mass), "mom": np.asarray(momentum, float),
            "angMom": np.zeros(3), "enthalpyJ": float(enthalpy),
            "species": {k: float(v) for k, v in species.items()},
            "phase": str(phase), "volumeM3": float(volume),
            "externalWorkJ": 0.0, "unresolvedEnergyJ": 0.0,
        }
        self.regions[int(region_id)] = st
        return st

    def _clone(self):
        return {k: copy.deepcopy(v) for k, v in self.regions.items()}

    @staticmethod
    def totals(regions):
        m = sum(r["massKg"] for r in regions.values())
        p = np.sum([r["mom"] for r in regions.values()], axis=0) if regions else np.zeros(3)
        am = np.sum([r["angMom"] for r in regions.values()], axis=0) if regions else np.zeros(3)
        h = sum(r["enthalpyJ"] for r in regions.values())
        sp = {}
        for r in regions.values():
            for k, v in r["species"].items():
                sp[k] = sp.get(k, 0.0) + v
        vol = sum(r["volumeM3"] for r in regions.values())
        return {"mass": m, "mom": p, "angMom": am, "enthalpy": h, "species": sp, "volume": vol}

    def plan_transfer(self, event_id, src_id, dst_id, mass, momentum, enthalpy, species,
                      volume, expected_epoch=None, expected_generation=None, phase=None):
        """Immutable plan; does not mutate state. Returns (ok, plan_or_reason)."""
        if event_id in self.seen_event_ids:
            return False, "DUPLICATE_EVENT"
        if expected_epoch is not None and int(expected_epoch) != int(self._epoch):
            return False, "STALE_EPOCH"
        if src_id not in self.regions or dst_id not in self.regions or src_id == dst_id:
            return False, "INVALID_REGION"
        for v in (mass, enthalpy, volume):
            if not np.isfinite(v):
                return False, "NON_FINITE"
        if not np.all(np.isfinite(momentum)):
            return False, "NON_FINITE"
        if mass < -1e-15 or enthalpy < 0 or volume < -1e-15:
            return False, "NEGATIVE_QUANTITY"
        if any((not np.isfinite(v)) or v < -1e-15 for v in species.values()):
            return False, "NEGATIVE_SPECIES"
        if expected_generation is not None and int(expected_generation) != self.regions[src_id]["generation"]:
            return False, "STALE_GENERATION"
        plan = {"eventId": str(event_id), "src": int(src_id), "dst": int(dst_id),
                "mass": float(mass), "mom": np.asarray(momentum, float),
                "enthalpy": float(enthalpy), "species": dict(species),
                "volume": float(volume), "phase": phase,
                "epoch": int(self._epoch), "order": (int(src_id), int(dst_id), str(event_id))}
        return True, plan

    def validate_plan(self, plan):
        src = self.regions.get(plan["src"]); dst = self.regions.get(plan["dst"])
        if src is None or dst is None:
            return "INVALID_REGION"
        if plan["mass"] > src["massKg"] + 1e-12:
            return "OVERDRAW_MASS"
        if plan["volume"] > src["volumeM3"] + 1e-12:
            return "OVERDRAW_VOLUME"
        if plan["enthalpy"] > src["enthalpyJ"] + 1e-9:
            return "OVERDRAW_ENTHALPY"
        for k, v in plan["species"].items():
            if v > src["species"].get(k, 0.0) + 1e-12:
                return "OVERDRAW_SPECIES"
        if plan["phase"] is not None and plan["phase"] not in ("liquid", "solid", "gas"):
            return "INVALID_PHASE"
        return "OK"

    def commit(self, plan, inject_failure=None):
        """Atomic commit with rollback on injected failure. Returns (ok, reason)."""
        reason = self.validate_plan(plan)
        if reason != "OK":
            return False, reason
        if plan["eventId"] in self.seen_event_ids:
            return False, "DUPLICATE_EVENT"
        if int(plan["epoch"]) != int(self._epoch):
            return False, "STALE_EPOCH"
        backup = self._clone()
        src = self.regions[plan["src"]]; dst = self.regions[plan["dst"]]
        try:
            if inject_failure == "after_debit":
                raise RuntimeError("injected failure after debit")
            src["massKg"] -= plan["mass"]
            src["mom"] = src["mom"] - plan["mom"]
            src["enthalpyJ"] -= plan["enthalpy"]
            src["volumeM3"] -= plan["volume"]
            for k, v in plan["species"].items():
                src["species"][k] = src["species"].get(k, 0.0) - v
            dst["massKg"] += plan["mass"]
            dst["mom"] = dst["mom"] + plan["mom"]
            dst["enthalpyJ"] += plan["enthalpy"]
            dst["volumeM3"] += plan["volume"]
            for k, v in plan["species"].items():
                dst["species"][k] = dst["species"].get(k, 0.0) + v
            if inject_failure == "negative_mass":
                src["massKg"] = -1.0
                raise RuntimeError("injected negative mass")
            if src["massKg"] < -1e-12 or dst["massKg"] < -1e-12:
                raise RuntimeError("negative mass after transfer")
            if src["enthalpyJ"] < -1e-9:
                raise RuntimeError("negative enthalpy")
            # ownership transitions: explicit owner change recorded on both regions
            if plan["phase"] is not None:
                dst["phase"] = plan["phase"]
            self.regions = backup  # commit point: compute into backup with applied changes
            backup = self._clone()
            # apply to current regions atomically (same ops)
            src2 = self.regions[plan["src"]]; dst2 = self.regions[plan["dst"]]
            src2["massKg"] -= plan["mass"]; src2["mom"] = src2["mom"] - plan["mom"]
            src2["enthalpyJ"] -= plan["enthalpy"]; src2["volumeM3"] -= plan["volume"]
            for k, v in plan["species"].items():
                src2["species"][k] = src2["species"].get(k, 0.0) - v
            dst2["massKg"] += plan["mass"]; dst2["mom"] = dst2["mom"] + plan["mom"]
            dst2["enthalpyJ"] += plan["enthalpy"]; dst2["volumeM3"] += plan["volume"]
            for k, v in plan["species"].items():
                dst2["species"][k] = dst2["species"].get(k, 0.0) + v
            if plan["phase"] is not None:
                dst2["phase"] = plan["phase"]
            if inject_failure:
                raise RuntimeError("injected failure: " + str(inject_failure))
        except Exception as e:
            self.regions = backup
            return False, f"ROLLBACK:{e}"
        self.seen_event_ids.add(plan["eventId"])
        self.events.append(plan)
        self._epoch += 1
        return True, "OK"

    def transition_owner(self, event_id, region_id, new_owner, expected_epoch=None):
        if event_id in self.seen_event_ids:
            return False, "DUPLICATE_EVENT"
        if new_owner not in self.REPRESENTATIONS:
            return False, "INVALID_OWNER"
        if expected_epoch is not None and int(expected_epoch) != int(self._epoch):
            return False, "STALE_EPOCH"
        if region_id not in self.regions:
            return False, "INVALID_REGION"
        self.regions[region_id]["owner"] = new_owner
        self.regions[region_id]["generation"] += 1
        self.regions[region_id]["epoch"] = self._epoch + 1
        self.seen_event_ids.add(event_id)
        self._epoch += 1
        return True, "OK"

    def to_dto(self):
        return json.dumps({"epoch": self._epoch, "events": self.events,
                           "regions": {str(k): {**v, "mom": v["mom"].tolist(),
                                                "angMom": v["angMom"].tolist()}
                                       for k, v in self.regions.items()}},
                          sort_keys=True, default=str)

    @staticmethod
    def from_dto(text):
        d = json.loads(text)
        L = TransferLedger()
        L._epoch = d["epoch"]
        for k, v in d["regions"].items():
            v["regionId"] = int(k); v["mom"] = np.array(v["mom"]); v["angMom"] = np.array(v["angMom"])
            L.regions[int(k)] = v
        L.events = d["events"]
        L.seen_event_ids = {e["eventId"] for e in d["events"]}
        return L


def shallow_water_applicable(depth_m, horizontal_scale_m, gvec, basin_normal=(0, 0, 1),
                             g_dominance_cos=math.cos(math.radians(30)), max_depth_ratio=0.1):
    """Applicability oracle for shallow-water representation (no silent misuse)."""
    g = np.asarray(gvec, float); n = np.asarray(basin_normal, float)
    if not (np.isfinite(depth_m) and depth_m > 0 and np.isfinite(horizontal_scale_m) and horizontal_scale_m > 0):
        return False, "INVALID_GEOMETRY"
    gn = float(np.linalg.norm(g)); nn = float(np.linalg.norm(n))
    if not (gn > 1e-9 and nn > 1e-9) or not np.isfinite(gn):
        return False, "ZERO_OR_INVALID_GRAVITY"
    # basin_normal points from the floor into the fluid (upward); gravity must
    # oppose it: cosang = -g.n/(|g||n|) > 0 for a normal basin.
    cosang = float(-np.dot(g, n) / (gn * nn))
    if cosang <= 0.0:
        return False, "INVERTED_GRAVITY_RELATIVE_TO_BASIN_NORMAL"
    if cosang < g_dominance_cos:
        return False, "GRAVITY_NOT_ALIGNED_WITH_BASIN_NORMAL"
    if depth_m / horizontal_scale_m > max_depth_ratio:
        return False, "TOO_DEEP_FOR_SHALLOW"
    return True, "APPLICABLE"


# ============================================================ Neighbor algorithms (Gate G2)
def neighbors_brute(x, h):
    x = np.asarray(x, float); h = np.asarray(h, float); n = len(x)
    pairs = []
    for i in range(n):
        if i + 1 >= n: break
        d = np.linalg.norm(x[i + 1:] - x[i], axis=1)
        m = np.maximum(h[i], h[i + 1:])
        for j in np.nonzero((d < 2.0 * m) & (d > 0))[0]:
            pairs.append((i, i + 1 + int(j)))
    return np.array(pairs, dtype=np.int64).reshape(-1, 2)


def neighbors_sorted_csr(x, h, capacity=0):
    """Counting-sort grid -> compact cell ranges -> pair-once CSR; explicit overflow refusal."""
    x = np.asarray(x, float); h = np.asarray(h, float)
    n = len(x)
    if n < 2:
        return {"pairs": np.zeros((0, 2), np.int64), "csr": {"offsets": np.zeros(n + 1, int), "ids": np.zeros(0, int)},
                "overflow": False, "cells": 0, "visits": 0, "candidate_checks": 0}
    support = 2.0 * np.max(h)
    lo = np.min(x, axis=0); hi = np.max(x, axis=0)
    dims = np.maximum(1, np.floor((hi - lo) / support).astype(int) + 1)
    ncells = int(dims[0] * dims[1] * dims[2])
    if ncells > 8_000_000:
        # fallback spatial hash for huge sparse boxes
        return neighbors_hash(x, h, capacity)
    c = np.clip(np.floor((x - lo) / support).astype(int), 0, dims[1:] if False else dims - 1)
    cid = (c[:, 0] * dims[1] + c[:, 1]) * dims[2] + c[:, 2]
    counts = np.bincount(cid, minlength=ncells)
    offsets = np.zeros(ncells + 1, np.int64)
    np.cumsum(counts, out=offsets[1:])
    order = np.argsort(cid, kind='stable')
    cell_of_sorted = cid[order]
    pairs_set = []
    adj = [[] for _ in range(n)]
    visits = 0; checks = 0
    # iterate cells, check 27-neighborhood (each pair once via j>i and cell ordering)
    starts = offsets[:-1]; ends = offsets[1:]
    for cell in np.nonzero(counts)[0]:
        if ends[cell] == starts[cell]: continue
        cx = cell // (dims[1] * dims[2]); cy = (cell // dims[2]) % dims[1]; cz = cell % dims[2]
        members = order[starts[cell]:ends[cell]]
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    nx = cx + dx; ny = cy + dy; nz = cz + dz
                    if nx < 0 or ny < 0 or nz < 0 or nx >= dims[0] or ny >= dims[1] or nz >= dims[2]: continue
                    ncell = (nx * dims[1] + ny) * dims[2] + nz
                    if ends[ncell] == starts[ncell]: continue
                    nbrs = order[starts[ncell]:ends[ncell]]
                    for i in members:
                        for j in nbrs:
                            if j <= i: continue
                            visits += 1
                            d2 = float(np.sum((x[i] - x[j]) ** 2))
                            lim = 2.0 * max(h[i], h[j])
                            checks += 1
                            if d2 < lim * lim:
                                pairs_set.append((int(i), int(j)))
                                adj[i].append(int(j)); adj[j].append(int(i))
                                if capacity > 0 and (len(adj[i]) > capacity or len(adj[j]) > capacity):
                                    return {"pairs": np.zeros((0, 2), np.int64), "csr": None,
                                            "overflow": True, "cells": ncells, "visits": visits,
                                            "candidate_checks": checks}
    pairs = np.array(sorted(pairs_set), dtype=np.int64).reshape(-1, 2)
    off = np.zeros(n + 1, np.int64)
    for i in range(n):
        adj[i].sort(); off[i + 1] = off[i] + len(adj[i])
    ids = np.array([j for lst in adj for j in lst], dtype=np.int64)
    return {"pairs": pairs, "csr": {"offsets": off, "ids": ids}, "overflow": False,
            "cells": ncells, "visits": visits, "candidate_checks": checks}


def neighbors_hash(x, h, capacity=0, hash_bits=16):
    """Spatial hash (open chained buckets by open addressing via dict) with bounded capacity."""
    x = np.asarray(x, float); h = np.asarray(h, float); n = len(x)
    support = 2.0 * np.max(h)
    cells = {}
    c = np.floor(x / support).astype(int)
    for i in range(n):
        cells.setdefault((int(c[i, 0]), int(c[i, 1]), int(c[i, 2])), []).append(i)
    pairs = []; adj = [[] for _ in range(n)]; visits = 0; checks = 0
    for i in range(n):
        cx, cy, cz = int(c[i, 0]), int(c[i, 1]), int(c[i, 2])
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for j in cells.get((cx + dx, cy + dy, cz + dz), ()):
                        if j <= i: continue
                        visits += 1; checks += 1
                        d2 = float(np.sum((x[i] - x[j]) ** 2))
                        lim = 2.0 * max(h[i], h[j])
                        if d2 < lim * lim:
                            pairs.append((i, j)); adj[i].append(j); adj[j].append(i)
                            if capacity > 0 and (len(adj[i]) > capacity or len(adj[j]) > capacity):
                                return {"pairs": np.zeros((0, 2), np.int64), "csr": None,
                                        "overflow": True, "cells": len(cells), "visits": visits,
                                        "candidate_checks": checks}
    pairs = np.array(sorted(pairs), dtype=np.int64).reshape(-1, 2)
    off = np.zeros(n + 1, np.int64)
    for i in range(n):
        adj[i].sort(); off[i + 1] = off[i] + len(adj[i])
    ids = np.array([j for lst in adj for j in lst], dtype=np.int64)
    return {"pairs": pairs, "csr": {"offsets": off, "ids": ids}, "overflow": False,
            "cells": len(cells), "visits": visits, "candidate_checks": checks}


class VerletNeighborCache:
    """Verlet skin list: rebuild when max displacement > skin/2; filter skin pairs to true pairs."""

    def __init__(self, skin_factor=0.5):
        self.skin_factor = skin_factor
        self.ref_x = None
        self.skin = 0.0
        self.candidates = None
        self.rebuilds = 0
        self.filters = 0

    def query(self, x, h):
        x = np.asarray(x, float); h = np.asarray(h, float)
        need = self.ref_x is None or len(self.ref_x) != len(x)
        if not need:
            disp = float(np.max(np.linalg.norm(x - self.ref_x, axis=1)))
            if disp > 0.5 * self.skin:
                need = True
        if need:
            hmax = float(np.max(h)) if len(h) else 0.0
            self.skin = self.skin_factor * 2.0 * hmax
            # build with enlarged support: 2h + skin using sorted grid with modified h
            h_skin = h + self.skin * 0.5
            r = neighbors_sorted_csr(x, h_skin)
            self.candidates = r["pairs"]
            self.ref_x = x.copy()
            self.rebuilds += 1
            r["rebuilt"] = True
            r["skin"] = self.skin
            r["filtered_pairs"] = self._filter(x, h, self.candidates)
            return r
        self.filters += 1
        true_pairs = self._filter(x, h, self.candidates)
        off = np.zeros(len(x) + 1, np.int64)
        adj = [[] for _ in range(len(x))]
        for i, j in true_pairs:
            adj[i].append(j); adj[j].append(i)
        for i in range(len(x)):
            adj[i].sort(); off[i + 1] = off[i] + len(adj[i])
        ids = np.array([j for lst in adj for j in lst], dtype=np.int64)
        return {"pairs": true_pairs, "csr": {"offsets": off, "ids": ids}, "overflow": False,
                "cells": 0, "visits": len(self.candidates), "candidate_checks": len(self.candidates),
                "rebuilt": False, "skin": self.skin, "filtered_pairs": true_pairs}

    @staticmethod
    def _filter(x, h, cand):
        if len(cand) == 0:
            return np.zeros((0, 2), np.int64)
        i = cand[:, 0]; j = cand[:, 1]
        d = np.linalg.norm(x[i] - x[j], axis=1)
        lim = 2.0 * np.maximum(h[i], h[j])
        return cand[d < lim]


# ============================================================ Surface sparse tiles (G7)
def surface_theta_field_tiled(x, V, h, lo, hi, n, tile=8, only_near=True):
    """M3 number-density theta on a grid; optionally evaluate only tiles near particles
    and only points within 2h of some particle (narrow band), recording point work."""
    axis = [np.linspace(lo[a], hi[a], n) for a in range(3)]
    sp = (axis[0][1] - axis[0][0])
    X, Y, Z = np.meshgrid(axis[0], axis[1], axis[2], indexing='ij')
    pts = np.stack([X.ravel(), Y.ravel(), Z.ravel()], axis=1)
    field = np.zeros(len(pts))
    nt = max(1, int(math.ceil(n / tile)))
    tree = cKDTree(x)
    evaluated = 0
    tiles_used = 0
    for tx in range(nt):
        for ty in range(nt):
            for tz in range(nt):
                i0, i1 = tx * tile, min(n, (tx + 1) * tile)
                j0, j1 = ty * tile, min(n, (ty + 1) * tile)
                k0, k1 = tz * tile, min(n, (tz + 1) * tile)
                corners = np.array([[axis[0][i0], axis[1][j0], axis[2][k0]],
                                    [axis[0][i1 - 1], axis[1][j1 - 1], axis[2][k1 - 1]]])
                center = 0.5 * (corners[0] + corners[1])
                radius = 0.5 * np.linalg.norm(corners[1] - corners[0]) + 0.0
                if only_near:
                    # tile considered if any particle within radius + 2h of tile center
                    near = tree.query_ball_point(center, radius + 2.0 * np.max(h))
                    if not near:
                        continue
                tiles_used += 1
                sub = pts.reshape(n, n, n, 3)[i0:i1, j0:j1, k0:k1].reshape(-1, 3)
                val = np.zeros(len(sub))
                for q in range(len(x)):
                    d = np.linalg.norm(sub - x[q], axis=1)
                    val += V[q] * R2.cubic_w(d, h[q])
                field.reshape(n, n, n)[i0:i1, j0:j1, k0:k1] = val.reshape(i1 - i0, j1 - j0, k1 - k0)
                evaluated += len(sub)
    return field.reshape(n, n, n), sp, evaluated, tiles_used, len(pts)
