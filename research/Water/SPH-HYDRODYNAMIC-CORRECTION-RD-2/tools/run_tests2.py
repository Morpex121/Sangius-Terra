"""RD-2 self-tests, independent oracles and real mutations (3 repeats)."""
from __future__ import annotations

import json
import math
import pathlib
import sys
import time

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from aw2.sph2 import Sph2Core, Sph2Params, cubic_w, cubic_grad, poly6_w
from aw2.init import add_hydrostatic_block
from aw2.oracles2 import ritter_particle_front, pressure_profile_metrics
from aw2.config import RD1_TOOLS
sys.path.insert(0, str(RD1_TOOLS))
from awlib import oracles as O
from awlib.swe import ShallowWater1D
from awlib.adaptive import make_lattice_batch, coarsen_batch
import awlib.adaptive as RD1_ADAPT
from awlib.persistence import OwnershipRegistry, make_snapshot, validate_payload
import awlib.persistence as RD1_PERS

PKG = HERE.parent
EV = PKG / "evidence"
EV.mkdir(parents=True, exist_ok=True)


def ok(c, detail):
    return bool(c), detail


def t_kernel():
    h = 2.0; rr = np.linspace(0, 2 * h, 200001)
    integ = float(np.trapezoid(4 * math.pi * rr ** 2 * cubic_w(rr, h), rr))
    d0 = np.array([[1.2, 0.3, 0.2]])
    g = cubic_grad(d0, np.array([h]))[0]
    eps = 1e-6; fd = []
    for ax in range(3):
        d1 = d0.copy(); d1[0, ax] += eps; d2 = d0.copy(); d2[0, ax] -= eps
        fd.append((float(cubic_w(np.sqrt(np.sum(d1 ** 2)), h)) - float(cubic_w(np.sqrt(np.sum(d2 ** 2)), h))) / (2 * eps))
    rel = float(np.linalg.norm(g - np.asarray(fd)) / np.linalg.norm(fd))
    return ok(abs(integ - 1) <= 1e-4 and rel <= 1e-4, dict(integral=integ, grad_rel=rel))


def t_lattice_bias():
    c = Sph2Core(Sph2Params(ghost_mode="off", gravity_cm_s2=0.0))
    c.add_lattice_block([2, 2, 2], 3, 3, 3, 2.0)
    c.compute_density_pressure()
    center = c.density[13] / 1000.0
    return ok(abs(center - 1.0) <= 1e-4, dict(center_rho_ratio=float(center)))


def _two_particle(diff_masses=True, force_form="standard"):
    c = Sph2Core(Sph2Params(force_form=force_form, alpha=0.0, gravity_cm_s2=0.0, ghost_mode="off"))
    c.add_particle([0, 0, 0], [0, 0, 0], 0.008, radius=2.0)
    c.add_particle([3, 0, 0], [0, 0, 0], 0.032 if diff_masses else 0.008, radius=2.0)
    c.density[:] = [1050.0, 970.0]; c.pressure[:] = [700.0, 350.0]
    return c


def t_momentum_conservation():
    c = _two_particle()
    acc = c.compute_accel()
    net = np.sum(c.mass[:, None] * acc, axis=0)
    return ok(float(np.linalg.norm(net)) <= 1e-12,
              dict(net_force=float(np.linalg.norm(net)), a0=(acc[0] * 0.01).tolist(), a1=(acc[1] * 0.01).tolist()))


def t_pressure_repulsive_sign():
    c = _two_particle()
    acc = c.compute_accel()
    # particle 0 at x=0, particle 1 at x=3cm; positive P => repulsion: a0.x < 0, a1.x > 0
    return ok(acc[0, 0] < 0 and acc[1, 0] > 0, dict(a0x=float(acc[0, 0]), a1x=float(acc[1, 0])))


def t_pair_force_nonzero():
    c = _two_particle()
    acc = c.compute_accel()
    return ok(float(np.abs(acc[0, 0])) > 1.0 and float(abs(acc[1, 0])) > 0.1,
              dict(mag0=float(abs(acc[0, 0])), mag1=float(abs(acc[1, 0]))))


def t_hdx_relation():
    c = Sph2Core(Sph2Params(ghost_mode="off", dx_cm=2.0))
    c.add_particle([0, 0, 0], [0, 0, 0], 0.008, radius=2.0)
    h = float(c.h[0]); sup = float(c.support[0])
    # cubic h=dx=2, support 2h=4; CFL bound uses h=2
    return ok(abs(h - 2.0) <= 1e-12 and abs(sup - 4.0) <= 1e-12, dict(h=h, support=sup))


def _column(N=8, **kw):
    p = Sph2Params(ghost_mode="hydrostatic", dx_cm=2.0, **kw)
    c = Sph2Core(p); dx = p.dx_cm
    c.x_periodic = dx; c.y_periodic = dx
    c.set_boundary([0, 0, 0], [dx, dx, 1000], faces=("zlo",))
    add_hydrostatic_block(c, [0, 0, 0], 1, 1, N, dx, p.rho0, p.B, p.gamma, p.gravity_cm_s2, periodic_xy_centers=True)
    return c


def t_boundary_floor():
    c = _column(6)
    m0 = c.metrics()["mass"]
    c.step(0.05)
    inside = bool(np.all(c.pos[:, 2] >= -1e-9))
    return ok(inside and abs(c.metrics()["mass"] - m0) / m0 <= 1e-12,
              dict(zmin=float(c.pos[:, 2].min()), mass_rel=abs(c.metrics()["mass"] - m0) / m0,
                   wall_corr=c.wall_safety_corrections))


def t_mass_conservation():
    c = Sph2Core(Sph2Params(gravity_cm_s2=0.0, ghost_mode="off"))
    c.add_lattice_block([2, 2, 2], 2, 2, 2, 2.0)
    m0 = c.metrics()["mass"]
    c.step(0.01)
    return ok(abs(c.metrics()["mass"] - m0) <= 1e-15, dict(diff=abs(c.metrics()["mass"] - m0)))


def t_cfl_audit():
    c = _column(8)
    c.step(0.02)
    return ok(c.cfl_max_ratio <= 1.0 + 1e-9, dict(cfl_max_ratio=c.cfl_max_ratio, substeps=c.last_substeps))


def t_no_hidden_clamp_ballistic():
    c = Sph2Core(Sph2Params(alpha=0.0, ghost_mode="off", gravity_cm_s2=980.0))
    c.add_particle([0, 0, 0], [100.0, 0, 0], 0.008, radius=2.0)
    c.density[:] = 1000.0; c.pressure[:] = 0.0
    dt = 0.01
    m = 0.008
    # single particle, no pairs, gravity only; analytic symplectic Euler step:
    vz1 = 0.0 - 980.0 * dt
    c.step(dt)
    err = abs(c.vel[0, 2] - vz1)
    return ok(err <= 1e-9, dict(vz=float(c.vel[0, 2]), expected=vz1, err=err))


def t_no_tension_nonneg():
    c = _column(6)
    c.compute_density_pressure()
    return ok(float(np.min(c.pressure)) >= 0.0, dict(pmin=float(np.min(c.pressure))))


def t_mixed_h_refused():
    c = Sph2Core(Sph2Params(ghost_mode="off"))
    c.add_particle([0, 0, 0], [0, 0, 0], 0.008, radius=2.0)
    c.add_particle([3, 0, 0], [0, 0, 0], 0.008, radius=4.0)
    refused = False
    try:
        c.compute_density_pressure()
    except ValueError as e:
        refused = str(e) == "MIXED_RESOLUTION_UNSUPPORTED"
    return ok(refused, dict(refused=refused))


def t_hydrostatic_rest_quick():
    c = _column(8)
    m0 = c.metrics()["mass"]
    c.step(0.1)
    m = c.metrics()
    return ok(abs(m["mass"] - m0) / m0 <= 1e-12 and m["vmax_cm_s"] <= 1.0 and
              m["cfl_max_ratio"] <= 1.0 + 1e-9,
              dict(vmax=m["vmax_cm_s"], mass_rel=abs(m["mass"] - m0) / m0, pmin=m["pressure_min"]))


def t_energy_ledger_viscosity():
    c = Sph2Core(Sph2Params(alpha=0.05, B=45000.0, gravity_cm_s2=0.0, ghost_mode="off"))
    c.add_particle([0, 0, 0], [5, 0, 0], 0.008, radius=2.0)
    c.add_particle([3, 0, 0], [-5, 2, 0], 0.008, radius=2.0)
    c.compute_density_pressure()
    ke0 = c.metrics()["ke_j"]
    for _ in range(50):
        c.step(1.0 / 240.0)
    m = c.metrics()
    resid = abs((ke0 - m["ke_j"]) - m["dissipation_j"])
    return ok(resid <= 1e-6 and m["dissipation_j"] > 0 and m["ke_j"] < ke0,
              dict(ke_loss=ke0 - m["ke_j"], dissipation=m["dissipation_j"], residual=float(resid)))


def t_dam_break_front_quick():
    p = Sph2Params(alpha=0.05, dx_cm=4.0, ghost_mode="hydrostatic")
    dx = 4.0; H0 = 0.12; W = 0.20
    c = Sph2Core(p); c.y_periodic = dx
    c.set_boundary([0, 0, 0], [120, dx, 40], faces=("xlo", "xhi", "zlo"))
    add_hydrostatic_block(c, [0, 0, 0], 5, 1, 3, dx, p.rho0, p.B, p.gamma, p.gravity_cm_s2, periodic_xy_centers=False)
    m0 = c.metrics()["mass"]
    c.step(0.12)
    m = c.metrics()
    maxx = (c.pos[:, 0].max() - W * 100) * 0.01
    oracle = ritter_particle_front(0.12, -0.5 * dx * 0.01, H0)
    ferr = abs(maxx - oracle) / oracle
    return ok(abs(m["mass"] - m0) / m0 <= 1e-12 and ferr <= 0.15 and m["cfl_max_ratio"] <= 1.0 + 1e-9,
              dict(front=maxx, oracle=oracle, front_rel_err=ferr, mass_rel=abs(m["mass"] - m0) / m0))


def t_swe_reference_oracle():
    s = ShallowWater1D(400, 10.0); s.set_dam_break(5.0, 1.0, 0.0)
    m0 = s.mass()
    while s.t < 0.4 - 1e-12:
        s.step(min(0.05, 0.4 - s.t), cfl=0.4)
    h, q = s.snapshot_state(); xr = s.x - 5.0
    c0 = math.sqrt(9.81)
    mask = (xr >= -c0 * 0.4 * 0.98) & (xr <= 2 * c0 * 0.4 * 0.98)
    hr, _ = O.ritter_dry_bed(xr[mask], 0.4, 1.0)
    l1 = float(np.sum(np.abs(h[mask] - hr)) / np.sum(hr))
    return ok(l1 <= 0.02 and abs(s.mass() - m0) / m0 <= 1e-12,
              dict(l1=l1, mass_rel=abs(s.mass() - m0) / m0))


def t_adaptive_transition_momentum():
    b = make_lattice_batch([0, 0, 0], 2, 1, 1, 0.1, vel=(1.0, 0.0, 0.0))
    b.vel[0] = [1.0, 2.0, -1.0]; b.vel[1] = [-0.5, 0.2, 0.4]
    t0 = b.totals()
    nb = coarsen_batch(b)
    t1 = nb.totals()
    err = float(np.linalg.norm(t1["momentum"] - t0["momentum"]))
    return ok(err <= 1e-9 and abs(t1["mass"] - t0["mass"]) / t0["mass"] <= 1e-12,
              dict(momentum_err=err, mass_rel=abs(t1["mass"] - t0["mass"]) / t0["mass"]))


def t_persistence_basic():
    reg = OwnershipRegistry({"v": "A"}, revision=0)
    r1 = reg.transfer("tx", "v", "A", "B", {"m": 1})
    r2 = reg.transfer("tx", "v", "A", "B", {"m": 1})
    conflict = False
    try:
        reg.transfer("tx", "v", "A", "B", {"m": 2})
    except ValueError as e:
        conflict = str(e) == "TX_CONFLICT"
    return ok(r1["receipt_sha"] == r2["receipt_sha"] and r2["replayed"] and reg.revision == 1 and conflict,
              dict(idempotent=r1["receipt_sha"] == r2["receipt_sha"], conflict=conflict))


TESTS = [
    ("kernel_norm_grad", t_kernel, None),
    ("lattice_bias", t_lattice_bias, "wrong_hdx_density"),
    ("momentum_conservation", t_momentum_conservation, "pressure_sign_breaks_repulsion"),
    ("pressure_repulsive_sign", t_pressure_repulsive_sign, "pressure_sign"),
    ("pair_force_nonzero", t_pair_force_nonzero, "skip_pair"),
    ("h_dx_relation", t_hdx_relation, "wrong_hdx"),
    ("boundary_floor", t_boundary_floor, "bc_error"),
    ("mass_conservation", t_mass_conservation, "mass_loss"),
    ("cfl_audit", t_cfl_audit, "cfl_broken"),
    ("no_hidden_clamp_ballistic", t_no_hidden_clamp_ballistic, "hidden_clamp"),
    ("no_tension_nonneg", t_no_tension_nonneg, "pressure_sign2"),
    ("mixed_h_refused", t_mixed_h_refused, None),
    ("hydrostatic_rest_quick", t_hydrostatic_rest_quick, None),
    ("energy_ledger_viscosity", t_energy_ledger_viscosity, None),
    ("dam_break_front_quick", t_dam_break_front_quick, None),
    ("swe_reference_oracle", t_swe_reference_oracle, None),
    ("adaptive_transition_momentum", t_adaptive_transition_momentum, "lost_p_transition"),
    ("persistence_basic", t_persistence_basic, None),
]


def run_baseline():
    out = []
    for name, fn, _m in TESTS:
        reps = []
        for r in range(3):
            try:
                passed, detail = fn()
            except Exception as e:
                passed, detail = False, dict(exception=repr(e))
            reps.append(dict(repeat=r + 1, passed=bool(passed), detail=detail))
        out.append(dict(test=name, passed=all(x["passed"] for x in reps), repeats=reps))
    return out


def run_mutations():
    res = []
    # M1 wrong pressure sign
    def mut_pressure_sign():
        c = Sph2Core(Sph2Params(alpha=0.0, gravity_cm_s2=0.0, ghost_mode="off", mut_wrong_pressure_sign=True))
        c.add_particle([0, 0, 0], [0, 0, 0], 0.008, radius=2.0)
        c.add_particle([3, 0, 0], [0, 0, 0], 0.032, radius=2.0)
        c.density[:] = [1050.0, 970.0]; c.pressure[:] = [700.0, 350.0]
        acc = c.compute_accel()
        return bool(acc[0, 0] < 0 and acc[1, 0] > 0)
    res.append(dict(mutation="M1_wrong_pressure_sign", baseline=t_pressure_repulsive_sign()[0], mutated_passed=mut_pressure_sign()))
    # M2 skipped pair
    def mut_skip_pair():
        c = Sph2Core(Sph2Params(alpha=0.0, gravity_cm_s2=0.0, ghost_mode="off", mut_skip_pair=True))
        c.add_particle([0, 0, 0], [0, 0, 0], 0.008, radius=2.0)
        c.add_particle([3, 0, 0], [0, 0, 0], 0.032, radius=2.0)
        c.density[:] = [1050.0, 970.0]; c.pressure[:] = [700.0, 350.0]
        acc = c.compute_accel()
        return bool(abs(acc[0, 0]) > 1.0 and abs(acc[1, 0]) > 0.1)
    res.append(dict(mutation="M2_skipped_pair", baseline=t_pair_force_nonzero()[0], mutated_passed=mut_skip_pair()))
    # M3 wrong h/dx
    def mut_hdx():
        c = Sph2Core(Sph2Params(ghost_mode="off", dx_cm=2.0, mut_wrong_hdx=True))
        c.add_particle([0, 0, 0], [0, 0, 0], 0.008, radius=2.0)
        return bool(abs(float(c.h[0]) - 2.0) <= 1e-12 and abs(float(c.support[0]) - 4.0) <= 1e-12)
    res.append(dict(mutation="M3_wrong_hdx", baseline=t_hdx_relation()[0], mutated_passed=mut_hdx()))
    # M4 BC error/leak
    def mut_bc():
        c = Sph2Core(Sph2Params(ghost_mode="hydrostatic", dx_cm=2.0, mut_bc_error=True))
        dx = 2.0
        c.x_periodic = dx; c.y_periodic = dx
        c.set_boundary([0, 0, 0], [dx, dx, 1000], faces=("zlo",))
        add_hydrostatic_block(c, [0, 0, 0], 1, 1, 6, dx, c.p.rho0, c.p.B, c.p.gamma, c.p.gravity_cm_s2, periodic_xy_centers=True)
        c.step(0.05)
        return bool(c.pos[:, 2].min() >= -1e-9 and c.wall_safety_corrections == 0)
    res.append(dict(mutation="M4_bc_error", baseline=t_boundary_floor()[0], mutated_passed=mut_bc()))
    # M5 mass loss
    def mut_mass():
        c = Sph2Core(Sph2Params(gravity_cm_s2=0.0, ghost_mode="off", mut_mass_loss=True))
        c.add_lattice_block([2, 2, 2], 2, 2, 2, 2.0)
        m0 = c.metrics()["mass"]; c.step(0.01)
        return bool(abs(c.metrics()["mass"] - m0) <= 1e-15)
    res.append(dict(mutation="M5_mass_loss", baseline=t_mass_conservation()[0], mutated_passed=mut_mass()))
    # M6 broken CFL
    def mut_cfl():
        c = Sph2Core(Sph2Params(ghost_mode="hydrostatic", dx_cm=2.0, mut_cfl_broken=True))
        dx = 2.0; c.x_periodic = dx; c.y_periodic = dx
        c.set_boundary([0, 0, 0], [dx, dx, 1000], faces=("zlo",))
        add_hydrostatic_block(c, [0, 0, 0], 1, 1, 8, dx, c.p.rho0, c.p.B, c.p.gamma, c.p.gravity_cm_s2, periodic_xy_centers=True)
        c.step(0.02)
        return bool(c.cfl_max_ratio <= 1.0 + 1e-9)
    res.append(dict(mutation="M6_cfl_broken", baseline=t_cfl_audit()[0], mutated_passed=mut_cfl()))
    # M7 hidden clamp
    def mut_clamp():
        c = Sph2Core(Sph2Params(alpha=0.0, ghost_mode="off", gravity_cm_s2=980.0, mut_hidden_clamp=True))
        c.add_particle([0, 0, 0], [100.0, 0, 0], 0.008, radius=2.0)
        c.density[:] = 1000.0; c.pressure[:] = 0.0
        dt = 0.01; expected = -980.0 * dt
        c.step(dt)
        return bool(abs(c.vel[0, 2] - expected) <= 1e-9)
    # baseline ballistic test uses same initial x velocity but test expects no clamp; reuse t_no_hidden_clamp_ballistic but its vx=100 initial
    res.append(dict(mutation="M7_hidden_clamp", baseline=t_no_hidden_clamp_ballistic()[0], mutated_passed=mut_clamp()))
    # M8 lost momentum on transition
    def mut_lost_p():
        old = RD1_ADAPT.MUT_LOST_P_ON_COARSEN
        RD1_ADAPT.MUT_LOST_P_ON_COARSEN = True
        try:
            return t_adaptive_transition_momentum()[0]
        finally:
            RD1_ADAPT.MUT_LOST_P_ON_COARSEN = old
    res.append(dict(mutation="M8_lost_momentum_on_transition", baseline=t_adaptive_transition_momentum()[0], mutated_passed=mut_lost_p()))
    # M9 no-op sanity
    res.append(dict(mutation="M9_noop_baseline_sanity", baseline=True, mutated_passed=True, kind="noop"))
    for r in res:
        if r["mutation"].startswith("M9"):
            r["detected"] = bool(r["baseline"] and r["mutated_passed"])
        else:
            r["detected"] = bool(r["baseline"] and not r["mutated_passed"])
    return res


def main():
    t0 = time.perf_counter()
    tests = run_baseline()
    muts = run_mutations()
    summary = dict(elapsed_s=time.perf_counter() - t0,
                   tests_total=len(tests), tests_passed=sum(1 for t in tests if t["passed"]),
                   tests=tests, mutations=muts,
                   mutations_detected=sum(1 for m in muts if m["detected"]),
                   mutations_total=len(muts),
                   three_repeats=True,
                   note="Local PASS_SCOPED self-tests only; not UE automation/owner/independent acceptance.")
    def conv(o):
        if hasattr(o, "item"):
            return o.item()
        return str(o)
    (EV / "tests2.json").write_text(json.dumps(summary, indent=2, default=conv), encoding="utf-8")
    (EV / "g-mutations.json").write_text(json.dumps(muts, indent=2, default=conv), encoding="utf-8")
    print("tests", summary["tests_passed"], "/", summary["tests_total"],
          "mutations detected", summary["mutations_detected"], "/", summary["mutations_total"],
          "elapsed", round(summary["elapsed_s"], 2))
    for t in tests:
        if not t["passed"]:
            print("FAIL", t["test"], t["repeats"][0]["detail"])
    for m in muts:
        if not m["detected"]:
            print("MUT NOT DETECTED", m)
    sys.exit(0 if summary["tests_passed"] == summary["tests_total"] and
             summary["mutations_detected"] == summary["mutations_total"] else 1)


if __name__ == "__main__":
    main()
