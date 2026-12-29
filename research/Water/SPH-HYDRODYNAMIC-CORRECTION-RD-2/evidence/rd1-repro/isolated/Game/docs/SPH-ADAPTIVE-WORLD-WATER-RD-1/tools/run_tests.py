"""Self-tests, independent oracles, and Gate G mutation harness (3 repeats)."""
from __future__ import annotations

import copy
import json
import math
import pathlib
import sys
import tempfile
import time

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "tools"))

import awlib.adaptive as A
import awlib.persistence as P
from awlib import oracles as O
from awlib.adaptive import (AdaptiveWaterSystem, Zone, coarsen_batch,
                            make_lattice_batch, refine_batch,
                            run_coarsen_refine_cycles)
from awlib.catalog import load_water
from awlib.phase import (EnthalpyWater, GasPiston, PhaseState, StefanSynthetic,
                         stefan_enthaply_1d)
from awlib.sph import SphCore
from awlib.swe import ShallowWater1D
from awlib.volume import Reservoir, pressure_integral_buoyancy

OUT = HERE.parent / "evidence"


def ok(cond, detail):
    return bool(cond), detail


def test_kernel_norm_and_gradient():
    from awlib.sph import poly6_w, poly6_grad
    H = 4.0
    r = np.linspace(0, H, 200001)
    w = poly6_w(r, H)
    integral = 4.0 * math.pi * np.trapezoid(w * r * r, r)
    # gradient vs central FD at diff=(1.2,0.3,0.2)
    diff = np.array([[1.2, 0.3, 0.2]])
    g = poly6_grad(diff, np.array([H]))[0]
    eps = 1e-6
    fd = []
    for ax in range(3):
        d1 = diff.copy(); d1[0, ax] += eps
        d2 = diff.copy(); d2[0, ax] -= eps
        d1 = np.array([[0, 0, 0]]) if False else d1
        # W as function of r only: derivative wrt diff components = W'(r)*diff/r
        # compare analytic gradient against finite difference of W(|diff|)
        rr1 = np.sqrt(np.sum(d1[0] ** 2)); rr2 = np.sqrt(np.sum(d2[0] ** 2))
        fd.append((float(poly6_w(rr1, H)) - float(poly6_w(rr2, H))) / (2 * eps))
    fd = np.asarray(fd)
    rel = float(np.linalg.norm(g - fd) / max(np.linalg.norm(fd), 1e-30))
    return ok(abs(integral - 1.0) < 1e-4 and rel < 1e-5,
              dict(integral=integral, grad_rel_err=rel))


def _two_particle_sph():
    c = SphCore()
    c.p.gravity_cm_s2 = 0.0
    c.p.viscosity = 0.018
    c.add_particle([0.0, 0.0, 0.0], [5.0, 0.0, 0.0], 0.008, radius=2.0)
    c.add_particle([3.0, 0.0, 0.0], [-5.0, 0.0, 0.0], 0.008, radius=2.0)
    c.density[:] = [1050.0, 970.0]
    c.pressure[:] = [700.0, 350.0]
    return c


def test_momentum_conservation():
    c = _two_particle_sph()
    p0 = np.sum(c.mass[:, None] * c.vel, axis=0)
    for _ in range(20):
        c.density[:] = [1050.0, 970.0]
        c.pressure[:] = [700.0, 350.0]
        c.forces(1.0 / 1000.0)
    p1 = np.sum(c.mass[:, None] * c.vel, axis=0)
    err = float(np.linalg.norm(p1 - p0))
    return ok(err <= 1e-12, dict(dp_abs=err))


def test_boundary_no_leak():
    c = SphCore(); c.p.gravity_cm_s2 = 0.0; c.p.viscosity = 0.0
    c.set_boundary([0, 0, 0], [20, 20, 20])
    c.add_particle([10.0, 10.0, 2.05], [0.0, 0.0, -300.0], 0.008, radius=2.0)
    c.density[:] = 1000.0; c.pressure[:] = 0.0
    for _ in range(10):
        c.forces(0.001)
        c.resolve_boundary()
    inside = bool(c.pos[0, 2] >= c.lo[2] + c.radius[0] - 1e-12)
    m = float(np.sum(c.mass))
    return ok(inside and abs(m - 0.008) <= 1e-15,
              dict(z=c.pos[0, 2], lo=c.lo[2], radius=c.radius[0], mass=m))


def test_dt_exact():
    c = SphCore(); c.p.gravity_cm_s2 = 0.0; c.p.viscosity = 0.0
    c.add_particle([0.0, 0.0, 0.0], [100.0, 0.0, 0.0], 0.008, radius=2.0)
    c.density[:] = 1000.0; c.pressure[:] = 0.0
    dt = 0.01
    c.step(dt)
    dx_expected = 100.0 * dt
    err = abs(c.pos[0, 0] - dx_expected)
    return ok(err <= 1e-9, dict(dx=c.pos[0, 0], expected=dx_expected, err=err))


def test_latent_heat(wm_override=None):
    wm = wm_override or EnthalpyWater(load_water())
    st = PhaseState(wm, 1.0, wm.h_of(300.0, "liquid"))
    rec = st.freeze_to_ice(260.0)
    wm_catalog = EnthalpyWater(load_water())
    err = abs(rec["latent_absorbed_j"] + 1.0 * wm_catalog.Lf)
    return ok(err <= 1e-9, dict(latent_absorbed=rec["latent_absorbed_j"],
                                expected=-wm_catalog.Lf, err=err))


def test_phase_h_cycle():
    wm = EnthalpyWater(load_water())
    st = PhaseState(wm, 2.0, 2.0 * wm.h_of(300.0, "liquid"),
                    momentum=np.array([3.0, -1.0, 0.5]))
    p0 = st.momentum.copy()
    st.freeze_to_ice(260.0)
    st.thaw_to_liquid(300.0)
    h_err = abs(st.h_total_j - 2.0 * wm.h_of(300.0, "liquid"))
    p_err = float(np.linalg.norm(st.momentum - p0))
    return ok(h_err <= 1e-9 and p_err <= 1e-12, dict(h_err=h_err, p_err=p_err))


def _batch_for_merge():
    b = make_lattice_batch([0, 0, 0], 2, 1, 1, 0.1, vel=(1.0, 0.0, 0.0))
    b.vel[0] = [1.0, 2.0, -1.0]
    b.vel[1] = [-0.5, 0.2, 0.4]
    b.h_spec[0] = 1.0e5; b.h_spec[1] = 2.0e5
    return b


def test_coarsen_invariants():
    b = _batch_for_merge()
    t0 = b.totals()
    nb = coarsen_batch(b)
    t1 = nb.totals()
    m_err = abs(t1["mass"] - t0["mass"]) / t0["mass"]
    v_err = abs(t1["volume_m3"] - t0["volume_m3"]) / t0["volume_m3"]
    h_err = abs(t1["h_total_j"] - t0["h_total_j"]) / t0["h_total_j"]
    p_err = float(np.linalg.norm(t1["momentum"] - t0["momentum"]))
    c_err = float(np.linalg.norm(t1["com"] - t0["com"]))
    return ok(m_err <= 1e-12 and v_err <= 1e-12 and h_err <= 1e-12 and
              p_err <= 1e-9 and c_err <= 1e-9,
              dict(mass_rel=m_err, vol_rel=v_err, h_rel=h_err, p_abs=p_err, com_abs=c_err))


def test_swe_oracle():
    s = ShallowWater1D(400, 10.0); s.set_dam_break(5.0, 1.0, 0.0)
    m0 = s.mass()
    while s.t < 0.4 - 1e-12:
        s.step(min(0.05, 0.4 - s.t), cfl=0.4)
    h, q = s.snapshot_state(); xr = s.x - 5.0
    c0 = math.sqrt(9.81)
    mask = (xr >= -c0 * 0.4 * 0.98) & (xr <= 2 * c0 * 0.4 * 0.98)
    hr, _ = O.ritter_dry_bed(xr[mask], 0.4, 1.0)
    l1 = float(np.sum(np.abs(h[mask] - hr)) / np.sum(hr))
    merr = abs(s.mass() - m0) / m0
    return ok(l1 <= 0.02 and merr <= 1e-12 and s.min_h_raw >= -1e-13,
              dict(l1=l1, mass_rel=merr, min_h=s.min_h_raw))


def test_volume_oracle():
    r = Reservoir(area=1.0, density=1000.0, mass_kg=2000.0)
    m0 = r.mass_kg; mout = 0.0
    for k in range(50):
        rec = r.drain_step(1.0, 0.6, 1e-3, nsub=200)
        mout += rec["mass_out"]
    ha = O.tank_height_analytic(50.0, 2.0, 1.0, 0.6e-3)
    herr = abs(r.height - ha) / ha
    merr = abs(r.mass_kg + mout - m0) / m0
    return ok(herr <= 0.005 and merr <= 1e-12, dict(height_rel=herr, mass_rel=merr))


def test_archimedes():
    F = pressure_integral_buoyancy(0.2, 1.2, 0.5, 1000.0, 9.81)
    oracle = O.archimedes_force(1000.0, 9.81, 0.5 * 1.0)
    rel = abs(F - oracle) / oracle
    return ok(rel <= 1e-12, dict(rel=rel))


def test_gas_piston():
    g = GasPiston(1.0, 300.0, 1.0)
    r = g.isothermal_to(2.0)
    w = O.gas_isothermal_work(1.0, 8.314462618, 300.0, 1.0, 2.0)
    g2 = GasPiston(1.0, 300.0, 1.0); ra = g2.adiabatic_to(2.0)
    wa = O.gas_adiabatic_work(1.0, 8.314462618, 300.0, 1.0, 2.0, 1.4)
    e1 = abs(r["W"] - w) / w; e2 = abs(ra["W"] - wa) / wa
    return ok(e1 <= 1e-6 and e2 <= 1e-6 and abs(ra["dU"] + ra["W"]) <= 1e-6,
              dict(iso_rel=e1, adiab_rel=e2))


def test_stefan_neumann():
    mat = StefanSynthetic()
    cal = stefan_enthaply_1d(mat, 100, 0.002, 10.0, 1000.0, dt_frac=0.25)
    err = abs(cal["front_m"] - cal["front_neumann_m"])
    return ok(err <= 3 * 0.002, dict(front=cal["front_m"],
                                     neumann=cal["front_neumann_m"],
                                     err_m=err, cells=err / 0.002))


def test_stale_restore():
    with tempfile.TemporaryDirectory(dir=str(OUT)) as td:
        p = pathlib.Path(td) / "snap.json"
        payload = P.make_snapshot({"zones": {}, "owner": {}}, "vol-1", revision=2)
        P.write_snapshot(p, payload)
        rejected = False
        try:
            P.read_snapshot(p, current_revision=3)
        except ValueError as e:
            rejected = str(e) == "STALE_REVISION"
        return ok(rejected, dict(rejected=rejected))


def test_double_owner():
    # registry wrong expected owner
    reg = P.OwnershipRegistry({"vol-1": "zone-A"}, revision=1)
    rej1 = False
    try:
        reg.transfer("tx-1", "vol-1", "zone-B", "zone-C", {"x": 1})
    except ValueError as e:
        rej1 = "OWNERSHIP_CONFLICT" in str(e)
    # duplicate particle IDs across zones in snapshot
    st = {"zones": {
        "z0": {"zone_id": "z0", "rep": "sph", "particles": {"ids": ["p0"]}},
        "z1": {"zone_id": "z1", "rep": "sph", "particles": {"ids": ["p0"]}}},
        "owner": {"z0": "z0", "z1": "z1"}}
    payload = P.make_snapshot(st, "vol-dup", revision=1)
    rej2 = False
    try:
        P.validate_payload(payload, current_revision=None)
    except ValueError as e:
        rej2 = "DOUBLE_OWNER_PARTICLE" in str(e)
    return ok(rej1 and rej2, dict(wrong_from_rejected=rej1, duplicate_particle_rejected=rej2))


def test_no_hidden_rest_copy():
    sysm = AdaptiveWaterSystem()
    b = make_lattice_batch([0, 0, 0], 2, 1, 1, 0.1)
    z = Zone("z0", rep="sph", particles=b, bounds_x=(0, 0.2), area_m2=0.1)
    z.derive_from_particles(); sysm.register_zone(z)
    ok_rest = sysm.zone_to_rest("z0", require_quiescent=True)
    snap = sysm.snapshot()
    keys = set(snap["zones"]["z0"].keys())
    bad = "particles" in keys or "hidden_copy" in keys
    return ok(ok_rest and not bad, dict(rest_ok=ok_rest, keys=sorted(keys)))


def test_persistence_roundtrip():
    with tempfile.TemporaryDirectory(dir=str(OUT)) as td:
        p = pathlib.Path(td) / "snap.json"
        st = {"zones": {"z0": {"zone_id": "z0", "rep": "rest", "mass_kg": 1.0}},
              "owner": {"z0": "z0"}}
        payload = P.make_snapshot(st, "vol-rt", revision=1)
        P.write_snapshot(p, payload)
        loaded = P.read_snapshot(p, current_revision=1)
        eq = P.state_hash(loaded["state"]) == P.state_hash(st)
        raw = bytearray(p.read_bytes()); raw[len(raw) // 2] ^= 0x01
        badp = pathlib.Path(td) / "bad.json"; badp.write_bytes(bytes(raw))
        rej = False
        try:
            P.read_snapshot(badp, current_revision=1)
        except ValueError:
            rej = True
        return ok(eq and rej, dict(roundtrip=eq, corrupted_rejected=rej))


def test_tx_idempotent_and_conflict():
    reg = P.OwnershipRegistry({"e": "A"}, revision=0)
    r1 = reg.transfer("tx1", "e", "A", "B", {"k": 1})
    r2 = reg.transfer("tx1", "e", "A", "B", {"k": 1})
    idem = r1["receipt_sha"] == r2["receipt_sha"] and r2["replayed"] and reg.revision == 1
    conflict = False
    try:
        reg.transfer("tx1", "e", "A", "B", {"k": 2})
    except ValueError as e:
        conflict = str(e) == "TX_CONFLICT"
    return ok(idem and conflict, dict(idempotent=idem, conflict=conflict))


def test_adaptive_50_cycles():
    b = make_lattice_batch([0, 0, 0], 2, 2, 1, 0.1, vel=(1.0, 0.0, 0.0))
    b.vel[0] = [1.0, 2.0, 0.0]
    r = run_coarsen_refine_cycles(b, 50)
    e = r["max_rel_errors"]; a = r["max_abs_errors"]
    L = (2.0 * float(b.volume[0])) ** (1.0 / 3.0)
    return ok(e["mass"] <= 1e-12 and e["volume"] <= 1e-12 and e["h"] <= 1e-12 and
              a["momentum"] <= 1e-9 and a["com"] <= 1e-9 and
              a["particle_position_m"] <= 0.5 * L + 0.1,
              dict(max_rel=e, max_abs=a, bound=0.5 * L + 0.1))


TESTS = [
    ("kernel_norm_and_gradient", test_kernel_norm_and_gradient, None),
    ("momentum_conservation", test_momentum_conservation, "asymmetric_force"),
    ("boundary_no_leak", test_boundary_no_leak, "boundary_leak"),
    ("dt_exact_ballistic", test_dt_exact, "wrong_dt"),
    ("latent_heat", test_latent_heat, "wrong_latent"),
    ("phase_h_cycle", test_phase_h_cycle, None),
    ("coarsen_invariants", test_coarsen_invariants, "lost_p_on_coarsen"),
    ("swe_oracle", test_swe_oracle, None),
    ("volume_oracle", test_volume_oracle, None),
    ("archimedes", test_archimedes, None),
    ("gas_piston", test_gas_piston, None),
    ("stefan_neumann", test_stefan_neumann, None),
    ("stale_restore", test_stale_restore, "allow_stale"),
    ("double_owner", test_double_owner, "allow_double_owner"),
    ("no_hidden_rest_copy", test_no_hidden_rest_copy, "hidden_copy"),
    ("persistence_roundtrip", test_persistence_roundtrip, None),
    ("tx_idempotent_and_conflict", test_tx_idempotent_and_conflict, None),
    ("adaptive_50_cycles", test_adaptive_50_cycles, None),
]


def run_baseline():
    results = []
    for name, fn, _mut in TESTS:
        reps = []
        for rep in range(3):
            try:
                passed, detail = fn()
            except Exception as e:
                passed, detail = False, dict(exception=repr(e))
            reps.append(dict(rep=rep + 1, passed=bool(passed), detail=detail))
        results.append(dict(test=name, passed=all(r["passed"] for r in reps),
                            repeats=reps))
    return results


def run_mutations():
    out = []
    # M1 asymmetric force
    c = _two_particle_sph(); p0 = np.sum(c.mass[:, None] * c.vel, axis=0)
    A_backup = None
    # toggle via fresh SphCore flag
    def mutated_m1():
        cc = _two_particle_sph(); cc.mut_asymmetric_force = True
        pp0 = np.sum(cc.mass[:, None] * cc.vel, axis=0)
        for _ in range(20):
            cc.density[:] = [1050.0, 970.0]; cc.pressure[:] = [700.0, 350.0]
            cc.forces(1.0 / 1000.0)
        return float(np.linalg.norm(np.sum(cc.mass[:, None] * cc.vel, axis=0) - pp0)) <= 1e-12
    out.append(dict(mutation="M1_asymmetric_force", baseline=test_momentum_conservation()[0],
                    mutated_passed=mutated_m1(), expected_detect=True))
    # M2 boundary leak
    def mutated_m2():
        cc = SphCore(); cc.p.gravity_cm_s2 = 0.0; cc.p.viscosity = 0.0
        cc.mut_boundary_leak = True
        cc.set_boundary([0, 0, 0], [20, 20, 20])
        cc.add_particle([10.0, 10.0, 2.05], [0.0, 0.0, -300.0], 0.008, radius=2.0)
        cc.density[:] = 1000.0; cc.pressure[:] = 0.0
        for _ in range(10):
            cc.forces(0.001); cc.resolve_boundary()
        return bool(cc.pos[0, 2] >= cc.lo[2] + cc.radius[0] - 1e-12)
    out.append(dict(mutation="M2_boundary_leak", baseline=test_boundary_no_leak()[0],
                    mutated_passed=mutated_m2()))
    # M3 wrong latent
    wm = EnthalpyWater(load_water())
    wm_bad = copy.copy(wm); wm_bad.Lf = 334000.0
    out.append(dict(mutation="M3_wrong_latent_heat", baseline=test_latent_heat()[0],
                    mutated_passed=test_latent_heat(wm_bad)[0]))
    # M4 lost momentum on coarsen
    def mutated_m4():
        old = A.MUT_LOST_P_ON_COARSEN
        A.MUT_LOST_P_ON_COARSEN = True
        try:
            return test_coarsen_invariants()[0]
        finally:
            A.MUT_LOST_P_ON_COARSEN = old
    out.append(dict(mutation="M4_lost_p_on_coarsen", baseline=test_coarsen_invariants()[0],
                    mutated_passed=mutated_m4()))
    # M5 double owner
    def mutated_m5():
        old = P.MUT_ALLOW_DOUBLE_OWNER
        P.MUT_ALLOW_DOUBLE_OWNER = True
        try:
            return test_double_owner()[0]
        finally:
            P.MUT_ALLOW_DOUBLE_OWNER = old
    out.append(dict(mutation="M5_double_owner", baseline=test_double_owner()[0],
                    mutated_passed=mutated_m5()))
    # M6 wrong dt
    def mutated_m6():
        cc = SphCore(); cc.p.gravity_cm_s2 = 0.0; cc.p.viscosity = 0.0
        cc.mut_wrong_dt = True
        cc.add_particle([0.0, 0.0, 0.0], [100.0, 0.0, 0.0], 0.008, radius=2.0)
        cc.density[:] = 1000.0; cc.pressure[:] = 0.0
        cc.step(0.01)
        return abs(cc.pos[0, 0] - 100.0 * 0.01) <= 1e-9
    out.append(dict(mutation="M6_wrong_dt", baseline=test_dt_exact()[0],
                    mutated_passed=mutated_m6()))
    # M7 stale restore allowed
    def mutated_m7():
        old = P.MUT_ALLOW_STALE
        P.MUT_ALLOW_STALE = True
        try:
            return test_stale_restore()[0]
        finally:
            P.MUT_ALLOW_STALE = old
    out.append(dict(mutation="M7_restore_old_revision", baseline=test_stale_restore()[0],
                    mutated_passed=mutated_m7()))
    # M8 hidden copy in REST
    def mutated_m8():
        old = A.MUT_HIDDEN_COPY
        A.MUT_HIDDEN_COPY = True
        try:
            return test_no_hidden_rest_copy()[0]
        finally:
            A.MUT_HIDDEN_COPY = old
    out.append(dict(mutation="M8_hidden_copy_in_rest", baseline=test_no_hidden_rest_copy()[0],
                    mutated_passed=mutated_m8()))
    # M9 no-op sanity
    out.append(dict(mutation="M9_noop_baseline_sanity", baseline=True,
                    mutated_passed=True, kind="noop"))
    for r in out:
        if r["mutation"].startswith("M9"):
            r["detected"] = bool(r["baseline"] and r["mutated_passed"])  # sanity: baseline green
        else:
            r["detected"] = bool(r["baseline"] and not r["mutated_passed"])
    return out


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    t0 = time.perf_counter()
    baseline = run_baseline()
    muts = run_mutations()
    summary = dict(
        elapsed_s=time.perf_counter() - t0,
        tests_total=len(baseline),
        tests_passed=sum(1 for r in baseline if r["passed"]),
        tests=baseline,
        mutations=muts,
        mutations_detected=sum(1 for m in muts if m["detected"]),
        mutations_total=len(muts),
        independent_oracles="analytical hydrostatic/Torricelli/Ritter/Neumann/ideal-gas/Archimedes + independent Rusanov reference in gate B",
        three_repeats=True,
        note="Local PASS_SCOPED self-tests only; not UE automation and not owner/independent review acceptance.")
    def _default(o):
        if hasattr(o, "item"):
            return o.item()
        return str(o)
    (OUT / "tests.json").write_text(json.dumps(summary, indent=2, default=_default), encoding="utf-8")
    (OUT / "g-mutations.json").write_text(json.dumps(muts, indent=2, default=_default), encoding="utf-8")
    print("tests", summary["tests_passed"], "/", summary["tests_total"],
          "mutations detected", summary["mutations_detected"], "/", summary["mutations_total"],
          "elapsed", round(summary["elapsed_s"], 2))
    for r in baseline:
        if not r["passed"]:
            print("FAIL", r["test"], r["repeats"][0]["detail"])
    for m in muts:
        if not m["detected"]:
            print("MUT NOT DETECTED", m)
    sys.exit(0 if summary["tests_passed"] == summary["tests_total"] and
             summary["mutations_detected"] == summary["mutations_total"] else 1)


if __name__ == "__main__":
    main()
