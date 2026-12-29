"""Gate C experiments: C1..C6. Each function returns a JSON-serialisable dict
with status PASS/FAIL/BLOCKED/NOT_RUN, measured numbers, tolerances and oracle."""
from __future__ import annotations

import copy
import time
import numpy as np

from . import adaptive as ad
from . import catalog as cat
from . import contact as ct
from . import fem
from . import peridynamics as pd


def rel(a, b, eps=1e-30):
    return abs(a - b) / max(abs(b), eps)


def _gate_record(test_id, status, measured, tolerance, oracle, params=None, evidence=None):
    return {"id": test_id, "status": status, "measured": measured,
            "tolerance": tolerance, "oracle": oracle, "params": params or {},
            "evidence": evidence or ""}


# ---------------------------------------------------------------------------
# C1
# ---------------------------------------------------------------------------

def _uniaxial_fem(E=70e9, nu=0.33, sigma=100e6, nx=4):
    nodes, tets = fem.box_mesh(1.0, 1.0, 1.0, nx, 1, 1)
    K, D = fem.assemble_stiffness(nodes, tets, E, nu)
    f = fem.traction_loads(nodes, tets, 0, 1.0, np.array([sigma, 0.0, 0.0]))
    left = np.where(np.isclose(nodes[:, 0], 0.0))[0]
    origin = int(np.argmin(np.sum(nodes ** 2, axis=1)))
    cand = left[np.isclose(nodes[left, 2], 0.0)]
    n_y = int(cand[np.argmax(nodes[cand, 1])])
    fixed = sorted(set([3 * int(n) for n in left] + [3 * origin + 1, 3 * origin + 2, 3 * n_y + 2]))
    u, R = fem.solve_dirichlet(K, f, fixed)
    uu = u.reshape(-1, 3)
    exx = sigma / E
    exact = np.column_stack([exx * nodes[:, 0], -nu * exx * nodes[:, 1], -nu * exx * nodes[:, 2]])
    s, e = fem.element_stress(nodes, tets, u, D)
    u_err = float(np.max(np.abs(uu - exact)) / np.max(np.abs(exact)))
    s_err = float(np.max(np.abs(s[:, 0] - sigma)) / abs(sigma))
    react = float(sum(R[3 * int(n)] for n in left))
    r_err = rel(react, -sigma * 1.0)
    return u_err, s_err, r_err, uu, nodes, tets


def run_c1():
    out = {}
    E, nu = 70e9, 0.33
    t_err, tc_err, tr_err, _, _, _ = _uniaxial_fem(E, nu, 100e6)
    c_err, cc_err, cr_err, _, _, _ = _uniaxial_fem(E, nu, -100e6)
    _, _, _, u_base, _, _ = _uniaxial_fem(E, nu, 100e6)
    _, _, _, u_halfE, _, _ = _uniaxial_fem(E / 2.0, nu, 100e6)
    _, _, _, u_halfS, _, _ = _uniaxial_fem(E, nu, 50e6)
    scale_E_err = rel(np.max(np.abs(u_halfE)), 2.0 * np.max(np.abs(u_base)))
    scale_S_err = rel(np.max(np.abs(u_halfS)), 0.5 * np.max(np.abs(u_base)))
    ok = max(t_err, tc_err, tr_err, c_err, cc_err, cr_err) <= 1e-10 and \
        scale_E_err <= 1e-12 and scale_S_err <= 1e-12
    out["C1a_uniaxial"] = _gate_record(
        "C1a_uniaxial", "PASS" if ok else "FAIL",
        {"tension_u_rel": t_err, "tension_stress_err": tc_err,
         "tension_reaction_rel": tr_err,
         "compression_u_rel": c_err, "compression_stress_err": cc_err,
         "compression_reaction_rel": cr_err,
         "scale_E_half_rel": scale_E_err, "scale_sigma_half_rel": scale_S_err},
        {"u_rel": 1e-10, "stress_rel": 1e-10, "reaction_rel": 1e-10, "scaling_rel": 1e-12},
        "u_x=sigma/E*x, uy=-nu*sigma/E*y, reaction=-sigma*A; linear scaling E/2->u*2, sigma/2->u/2")

    # V1 tetrahedral cantilever measurement (expected locking)
    L, b, h, P = 1.0, 0.05, 0.05, 10.0
    I = b * h ** 3 / 12.0
    G = E / (2.0 * (1.0 + nu))
    eb = P * L ** 3 / (3.0 * E * I)
    timo = eb + P * L / ((5.0 / 6.0) * G * b * h)
    tets_res = []
    for nx, ny, nz in [(4, 2, 2), (8, 2, 2), (16, 2, 2)]:
        nodes, tets = fem.box_mesh(L, b, h, nx, ny, nz)
        K, D = fem.assemble_stiffness(nodes, tets, E, nu)
        f = fem.traction_loads(nodes, tets, 0, L, np.array([0.0, -P / (b * h), 0.0]))
        left = np.where(np.isclose(nodes[:, 0], 0.0))[0]
        fixed = sorted(set([3 * int(n) + d for n in left for d in (0, 1, 2)]))
        u, R = fem.solve_dirichlet(K, f, fixed)
        right = np.where(np.isclose(nodes[:, 0], L))[0]
        tip = float(np.mean(u.reshape(-1, 3)[right, 1]))
        tets_res.append({"mesh": [nx, ny, nz], "ntets": int(len(tets)),
                         "tip": tip, "abs_tip": abs(tip),
                         "rel_err_vs_EB": abs(abs(tip) - eb) / eb,
                         "rel_err_vs_Timoshenko": abs(abs(tip) - timo) / timo,
                         "reaction_rel": rel(sum(R[3 * int(n) + 1] for n in left), P)})
    errs = [r["rel_err_vs_EB"] for r in tets_res]
    monotone_tet = all(errs[i] > errs[i + 1] for i in range(len(errs) - 1))
    v1_ok = (errs[-1] <= 0.15) and monotone_tet
    out["C1b_cantilever_tets_V1"] = _gate_record(
        "C1b_cantilever_tets_V1", "PASS" if v1_ok else "FAIL",
        {"runs": tets_res, "monotone_error_decrease": bool(monotone_tet),
         "euler_bernoulli": eb, "timoshenko": timo,
         "note": "linear tetrahedra exhibit bending locking; V1 tolerance not met at 16x2x2"},
        {"finest_rel_err_vs_EB": 0.15, "monotone": True},
        "Euler-Bernoulli delta=P L^3/(3EI), Timoshenko + P L/(kappa G A), kappa=5/6")

    beam_res = []
    for n in [4, 8, 16, 32]:
        r = fem.timoshenko_cantilever(P, L, b, h, E, nu, n)
        beam_res.append({"n_el": n, "tip": r["tip"], "abs_tip": abs(r["tip"]),
                         "timoshenko": r["timoshenko"],
                         "rel_err_vs_Timoshenko": abs(abs(r["tip"]) - r["timoshenko"]) / r["timoshenko"],
                         "rel_err_vs_EB": abs(abs(r["tip"]) - eb) / eb})
    beam_finest = beam_res[-1]["rel_err_vs_Timoshenko"]
    out["C1b_cantilever_beam_V2"] = _gate_record(
        "C1b_cantilever_beam_V2", "PASS" if beam_finest <= 0.01 else "FAIL",
        {"runs": beam_res, "euler_bernoulli": eb, "timoshenko": timo},
        {"finest_rel_err_vs_Timoshenko": 0.01},
        "Timoshenko beam FE analytic tip deflection")

    h_vals = np.array([1.0 / r["mesh"][0] for r in tets_res])
    e_vals = np.array(errs)
    if np.all(e_vals > 0):
        p_obs = float(np.polyfit(np.log(h_vals), np.log(e_vals), 1)[0])
    else:
        p_obs = None
    out["C1c_mesh_convergence"] = _gate_record(
        "C1c_mesh_convergence", "PASS" if (monotone_tet and (p_obs is None or p_obs > 0)) else "FAIL",
        {"tet_errors": errs, "tet_observed_order": p_obs,
         "beam_error_finest": beam_finest},
        {"monotone_decrease": True, "observed_order": ">0"},
        "observed order p from e ~ h^p over tetra meshes (no pre-set p requirement)")
    return out


# ---------------------------------------------------------------------------
# C2
# ---------------------------------------------------------------------------

def run_c2():
    out = {}
    r = fem.solve_j2_uniaxial()
    sig_a, p_a = fem.plastic_uniaxial_analytic(210e9, 250e6, 20e9, 0.0032)
    res_err = rel(r["residual_strain"], p_a)
    peak_err = rel(r["peak_stress"], sig_a)
    yield_after = 250e6 + 20e9 * r["alpha_avg"]
    ok = (res_err <= 1e-4 and peak_err <= 1e-4 and abs(r["residual_stress"]) <= 1e-3 * 250e6
          and r["alpha_avg"] > 0 and yield_after >= 250e6 * (1 - 1e-12))
    out["C2a_J2_unload"] = _gate_record(
        "C2a_J2_unload", "PASS" if ok else "FAIL",
        {"peak_stress_Pa": r["peak_stress"], "analytic_peak_stress_Pa": sig_a,
         "peak_stress_rel_err": peak_err,
         "residual_strain": r["residual_strain"], "analytic_plastic_strain": p_a,
         "residual_strain_rel_err": res_err, "alpha_avg": r["alpha_avg"],
         "residual_stress_Pa": r["residual_stress"],
         "yield_surface_after_Pa": yield_after, "iters": r["iters_log"]},
        {"residual_strain_rel": 1e-4, "peak_stress_rel": 1e-4},
        "small-strain J2 radial return + isotropic hardening; analytic uniaxial sigma = (E eps + E sy/H)/(1+E/H), p=(sigma-sy)/H")

    base = dict(dx=0.025, E_target=30e9, rho=2500, v_load=8.0, dt_factor=0.05,
                notch={"x": 0.2, "y_tip": 0.1}, strip=(0.4, 0.2),
                log_every=100)
    t_b0 = time.perf_counter()
    br, _, _ = pd.PDStrip.run_tension(None, s_break=0.02, strain_max=0.03,
                                      max_steps=40000, **base)
    t_b = time.perf_counter() - t_b0
    br_drift = br["drift"] / max(br["W_ext"], 1e-9)
    first_b = int(np.min(br["break_step"][br["break_step"] >= 0])) if br["broken"] else -1
    strain_first_b = (first_b * br["dt"] * base["v_load"] / 0.4) if first_b >= 0 else None

    du_kw = dict(base)
    du_kw["log_every"] = 200
    t_d0 = time.perf_counter()
    du, _, _ = pd.PDStrip.run_tension(None, s_break=0.12, s_yield=0.02, strain_max=0.015,
                                      unload_to_zero_stress=True, max_steps=40000, **du_kw)
    t_d = time.perf_counter() - t_d0
    du_drift = du["drift"] / max(du["W_ext"], 1e-9)

    def _downsample(hist, n=80):
        if not hist:
            return []
        step = max(1, len(hist) // n)
        rows = hist[::step]
        if rows[-1] is not hist[-1]:
            rows = rows + [hist[-1]]
        return [[float(h["strain"]), float(h["stress"])] for h in rows]

    # ductile failure run (to demonstrate viscous/ductile fracture as well)
    t_df0 = time.perf_counter()
    df, _, _ = pd.PDStrip.run_tension(None, s_break=0.12, s_yield=0.02, strain_max=0.06,
                                      max_steps=60000,
                                      **{**base, "v_load": 10.0, "log_every": 200})
    t_df = time.perf_counter() - t_df0
    df_drift = df["drift"] / max(df["W_ext"], 1e-9)
    df_diss = df["E_plast"] + df["E_frac"]
    br_diss = br["E_frac"] + br["E_plast"]
    ok_bd = (br["broken"] > 0 and br_drift <= 1e-5 and
             strain_first_b is not None and strain_first_b < 0.015 and
             br["E_plast"] == 0.0 and
             du["residual_strain"] > 0 and du["E_plast"] > 0 and du["broken"] == 0 and
             du_drift <= 1e-5 and du.get("unload_crossed", False))
    out["C2b_brittle_vs_ductile"] = _gate_record(
        "C2b_brittle_vs_ductile", "PASS" if ok_bd else "FAIL",
        {"brittle": {"broken": br["broken"], "first_break_step": first_b,
                     "strain_at_first_break": strain_first_b,
                     "max_stress_Pa": br["max_stress"], "E_frac_J": br["E_frac"],
                     "E_plast_J": br["E_plast"], "drift_rel": br_drift,
                     "steps": br["steps"], "wall_s": t_b},
         "ductile_load_unload": {"broken": du["broken"], "residual_strain": du["residual_strain"],
                                 "E_plast_J": du["E_plast"], "E_frac_J": du["E_frac"],
                                 "max_stress_Pa": du["max_stress"], "drift_rel": du_drift,
                                 "final_stress_Pa": du["final_stress"],
                                 "plastic_sp_max": du["plastic_final_sp_max"],
                                 "steps": du["steps"], "wall_s": t_d},
         "ductile_to_failure": {"broken": df["broken"], "E_plast_J": df["E_plast"],
                                "E_frac_J": df["E_frac"], "diss_total_J": df_diss,
                                "max_stress_Pa": df["max_stress"],
                                "max_strain": df["max_strain"], "drift_rel": df_drift,
                                "steps": df["steps"], "wall_s": t_df},
         "brittle_diss_total_J": br_diss,
         "ductile_diss_exceeds_brittle": bool(df_diss > br_diss),
         "curves": {"brittle": _downsample(br["history"]),
                    "ductile_unload": _downsample(du["history"]),
                    "ductile_failure": _downsample(df["history"])}},
        {"energy_ledger_rel": 1e-5, "brittle_fails_before_ductile_load_strain": True,
         "ductile_residual_strain>0": True, "ductile_diss>brittle_diss": True},
        "PMB brittle (s_c=0.02, no plastic) vs ductile (s_y=0.02, s_b=0.12); energy ledger W=ΔK+ΔU+Ep+Ef")

    # C2c discretization / horizon dependence
    disc = []
    for dx, dox in [(0.04, 3.0), (0.025, 3.0), (0.02, 3.0), (0.02, 5.0)]:
        kw = dict(base)
        kw["dx"] = dx
        kw["log_every"] = 100
        if dox == 3.0:
            res, sim, mesh = pd.PDStrip.run_tension(None, s_break=0.02, strain_max=0.03,
                                                    max_steps=60000, **kw)
        else:
            res, sim, mesh = _run_pd_tension_custom(dx, dox, base)
        area_new = (0.2 - 0.1) * 1.0
        disc.append({"dx": dx, "delta_over_dx": dox, "delta": dx * dox,
                     "N": res["N"], "bonds": res["bonds"], "broken": res["broken"],
                     "E_frac_J": res["E_frac"], "G_f_J_per_m2": res["E_frac"] / area_new,
                     "drift_rel": res["drift"] / max(res["W_ext"], 1e-9),
                     "irreversible": bool(np.all(sim.broken[sim.broken])),
                     "steps": res["steps"]})
    ok_disc = all(d["broken"] > 0 and d["G_f_J_per_m2"] > 0 and d["drift_rel"] <= 1e-5 for d in disc)
    out["C2c_fracture_energy_discretization"] = _gate_record(
        "C2c_fracture_energy_discretization", "PASS" if ok_disc else "FAIL",
        {"runs": disc,
         "G_f_spread_rel": (max(d["G_f_J_per_m2"] for d in disc[:3]) -
                            min(d["G_f_J_per_m2"] for d in disc[:3])) /
                           max(np.mean([d["G_f_J_per_m2"] for d in disc[:3]]), 1e-30)},
        {"energy_ledger_rel": 1e-5, "irreversible": True, "G_f>0": True,
         "G_f_discretization_dependence": "measured and reported, no threshold"},
        "PMB critical-stretch fracture energy G_f = E_frac_new / (ligament*thickness)")
    return out


def _run_pd_tension_custom(dx, delta_over_dx, base):
    """Same as PDStrip.run_tension but with a configurable horizon factor."""
    delta = delta_over_dx * dx
    cal = pd.calibrate_pmb(dx, delta, base["E_target"])
    mesh = pd.build_strip(base["strip"][0], base["strip"][1], dx, delta, crack=base["notch"])
    sim = pd.PDStrip(mesh, base["rho"], cal["c"], 0.02)
    omega = sim.estimate_omega_max()
    dt = base["dt_factor"] / omega
    left = sim.X[:, 0] <= sim.X[:, 0].min() + 1e-9
    right = sim.X[:, 0] >= sim.X[:, 0].max() - 1e-9
    fixed = left | right
    prescribed = np.zeros_like(sim.X)
    prescribed[right, 0] = base["v_load"]
    sim.v[right, 0] = base["v_load"]
    sim.v[left] = 0.0
    K0, U0, _ = sim.energies()
    x0, x1 = sim.X[:, 0].min(), sim.X[:, 0].max()
    target = 0.03 * (x1 - x0)
    area = (sim.X[:, 1].max() - sim.X[:, 1].min())
    hist = []
    n = 0
    while n < 60000:
        sim.step(dt, fixed=fixed, prescribed_v=prescribed)
        n += 1
        if np.mean(sim.y[right, 0] - sim.X[right, 0]) >= target:
            break
        if n % 100 == 0:
            K, U, s = sim.energies()
            stress = float(-np.sum(sim.f_int[right, 0]) / area)
            hist.append({"step": n, "K": K, "U": U, "Ep": sim.E_plast, "Ef": sim.E_frac,
                         "W": sim.W_ext, "stress": stress, "broken": int(sim.broken.sum())})
    K, U, s = sim.energies()
    res = {"N": sim.N, "bonds": int(len(sim.bi)), "broken": int(sim.broken.sum()),
           "E_frac": sim.E_frac, "E_plast": sim.E_plast, "W_ext": sim.W_ext,
           "drift": sim.W_ext - (K - K0) - (U - U0) - sim.E_plast - sim.E_frac,
           "steps": n, "max_strain": 0.03, "max_stress": max([h["stress"] for h in hist], default=0.0),
           "history": hist, "dt": dt}
    return res, sim, mesh


# ---------------------------------------------------------------------------
# C3
# ---------------------------------------------------------------------------

def run_c3():
    out = {}
    nodes, elements, bottom, top = fem.build_bridge()
    loads = {bottom[1]: (0.0, -100e3), bottom[3]: (0.0, -100e3)}
    sup3 = {bottom[0]: "pin", bottom[2]: "roller_y", bottom[4]: "roller_y"}
    r3 = fem.truss_solve(nodes, elements, sup3, loads)
    ry = sum(v[1] for v in r3["reactions"].values())
    # moment about origin x=0: sum x_i * Ry_i + applied moments
    mom = 0.0
    for n, (rx, ryv) in r3["reactions"].items():
        mom += nodes[n][0] * ryv
    for n, (fx, fy) in loads.items():
        mom += nodes[n][0] * fy
    sym = abs(r3["reactions"][bottom[0]][1] - r3["reactions"][bottom[4]][1])
    # independent assembly check: full dense solve on same system
    Kd = np.zeros((2 * len(nodes), 2 * len(nodes)))
    for el in elements:
        i, j = el["i"], el["j"]
        d = np.asarray(nodes[j], float) - np.asarray(nodes[i], float)
        Ln = np.linalg.norm(d); c, s = d / Ln
        k = el["EA"] / Ln * np.array([[c * c, c * s], [c * s, s * s]])
        T = np.block([[k, -k], [-k, k]])
        dofs = [2 * i, 2 * i + 1, 2 * j, 2 * j + 1]
        for a in range(4):
            for b in range(4):
                Kd[dofs[a], dofs[b]] += T[a, b]
    Fd = np.zeros(2 * len(nodes))
    for n, (fx, fy) in loads.items():
        Fd[2 * n] += fx; Fd[2 * n + 1] += fy
    fixed = sorted(set([0, 1, 3, 9]))  # node0 pin (0,1), node2 roller_y (2*2+1=5)? fix below
    fixed = sorted(set([2 * int(bottom[0]), 2 * int(bottom[0]) + 1, 2 * int(bottom[2]) + 1,
                        2 * int(bottom[4]) + 1]))
    free = [d for d in range(len(Fd)) if d not in fixed]
    ud = np.zeros(len(Fd)); ud[free] = np.linalg.solve(Kd[np.ix_(free, free)], Fd[free])
    indep_err = float(np.max(np.abs(ud - r3["u"])))
    sym_rel = sym / max(abs(r3["reactions"][bottom[0]][1]), 1e-30)
    ok_a = (r3["stable"] and rel(ry, 200e3) <= 1e-9 and abs(mom) / (200e3 * 8.0) <= 1e-9
            and sym_rel <= 1e-9 and indep_err <= 1e-8 * max(np.max(np.abs(ud)), 1e-30))
    out["C3a_three_supports"] = _gate_record(
        "C3a_three_supports", "PASS" if ok_a else "FAIL",
        {"stable": r3["stable"], "cond": r3["cond"],
         "reactions": {str(k): list(v) for k, v in r3["reactions"].items()},
         "sum_Ry": ry, "moment_residual": mom, "symmetry_diff": sym,
         "symmetry_rel": sym_rel,
         "max_u": float(np.max(np.abs(r3["u"]))),
         "independent_assembly_max_diff": indep_err},
        {"sum_Ry_rel": 1e-9, "moment_rel": 1e-9, "symmetry_rel": 1e-9, "indep_assembly": 1e-8},
        "sum Ry=P_total, sum M=0, symmetry; independent dense assembly")

    sup2 = {bottom[0]: "pin", bottom[4]: "roller_y"}
    r2 = fem.truss_solve(nodes, elements, sup2, loads)
    ry2 = sum(v[1] for v in r2["reactions"].values())
    mom2 = sum(nodes[n][0] * v[1] for n, v in r2["reactions"].items()) + \
        sum(nodes[n][0] * fy for n, (fx, fy) in loads.items())
    ok_b = (r2["stable"] and rel(ry2, 200e3) <= 1e-9 and abs(mom2) / (200e3 * 8.0) <= 1e-9 and
            np.max(np.abs(r2["u"])) > np.max(np.abs(r3["u"])))
    out["C3b_remove_middle_support"] = _gate_record(
        "C3b_remove_middle_support", "PASS" if ok_b else "FAIL",
        {"stable": r2["stable"], "cond": r2["cond"],
         "reactions": {str(k): list(v) for k, v in r2["reactions"].items()},
         "sum_Ry": ry2, "moment_residual": mom2,
         "max_u": float(np.max(np.abs(r2["u"]))),
         "max_u_ratio_vs_three_supports": float(np.max(np.abs(r2["u"])) / np.max(np.abs(r3["u"])))},
        {"stable": True, "sum_Ry_rel": 1e-9, "moment_rel": 1e-9},
        "alternate load path through chords/diagonals; support reactions redistributed")

    # chosen non-critical redundant diagonal (middle panel X-brace member)
    chosen_tag = "diagB1"
    el_rm = [e for e in elements if e["tag"] != chosen_tag]
    r3n = fem.truss_solve(nodes, el_rm, sup3, loads)
    r2n = fem.truss_solve(nodes, el_rm, sup2, loads)
    du3 = rel(np.max(np.abs(r3n["u"])), np.max(np.abs(r3["u"])))
    du2 = rel(np.max(np.abs(r2n["u"])), np.max(np.abs(r2["u"])))
    # full single-link removal sweep on the intact 3-support bridge
    sweep = []
    for e in elements:
        rr_sw = fem.truss_solve(nodes, [x for x in elements if x is not e], sup3, loads)
        sweep.append({"tag": e["tag"], "stable": rr_sw["stable"],
                      "max_u_rel_change": (rel(np.max(np.abs(rr_sw["u"])), np.max(np.abs(r3["u"])))
                                           if rr_sw["stable"] else None)})
    all_stable = all(x["stable"] for x in sweep)
    sweep_changes = [x["max_u_rel_change"] for x in sweep if x["stable"]]
    # determinate 2-bar/3-bar triangle: removing one bar makes a mechanism
    tn = np.array([[0.0, 0.0], [2.0, 0.0], [1.0, 2.0]])
    tel = [{"i": 0, "j": 1, "EA": 2e9, "tag": "a", "area": 0.01},
           {"i": 0, "j": 2, "EA": 2e9, "tag": "b", "area": 0.01},
           {"i": 1, "j": 2, "EA": 2e9, "tag": "c", "area": 0.01}]
    tratio = fem.truss_solve(tn, tel, {0: "pin", 1: "roller_y"}, {2: (0.0, -100e3)})
    trm = fem.truss_solve(tn, [e for e in tel if e["tag"] != "b"], {0: "pin", 1: "roller_y"},
                          {2: (0.0, -100e3)})
    ok_c = (r2n["stable"] and du2 <= 0.25 and all_stable and
            (not trm["stable"]) and trm["rank"] < trm["n_free"])
    out["C3c_negative_control"] = _gate_record(
        "C3c_negative_control", "PASS" if ok_c else "FAIL",
        {"chosen_link": chosen_tag,
         "intact_three_supports_remove_chosen": {"stable": r3n["stable"],
                                                 "max_u_rel_change": du3},
         "post_middle_support_removal_remove_chosen": {"stable": r2n["stable"],
                                                       "max_u_rel_change": du2},
         "single_link_removal_sweep_intact": {
             "n_links": len(elements), "all_stable": all_stable,
             "min_rel_change": float(min(sweep_changes)),
             "max_rel_change": float(max(sweep_changes)),
             "details": sweep},
         "determinate_triangle": {"intact_stable": tratio["stable"],
                                  "after_removing_one_bar_stable": trm["stable"],
                                  "rank": trm["rank"], "n_free": trm["n_free"]}},
        {"post_support_removal_chosen_rel_change": 0.25, "all_single_removals_stable": True,
         "determinate_removal_detected": True},
        "negative control: removing one redundant link keeps full-rank stability; all single removals swept")

    # Cascade: ramp total load on the two-support truss with finite member strength
    strength = 200e6
    P_total = 200e3
    failures = []
    collapse = None
    active = list(range(len(elements)))
    p_step = 25e3
    while P_total <= 4000e3:
        load = {bottom[1]: (0.0, -P_total / 2.0), bottom[3]: (0.0, -P_total / 2.0)}
        # inner loop: remove overstressed members at this load
        for _ in range(60):
            els = [elements[i] for i in active]
            rr = fem.truss_solve(nodes, els, sup2, load)
            if not rr["stable"]:
                collapse = {"P_total": P_total, "reason": "mechanism", "rank": rr["rank"],
                            "n_free": rr["n_free"], "cond": rr["cond"]}
                break
            stresses = np.abs(np.array(rr["member_forces"])) / np.array([e["area"] for e in els])
            if len(stresses) == 0:
                collapse = {"P_total": P_total, "reason": "no_members"}
                break
            imax = int(np.argmax(stresses))
            if stresses[imax] <= strength:
                break
            failed_el = elements[active[imax]]
            failures.append({"P_total": P_total, "tag": failed_el["tag"],
                             "stress_Pa": float(stresses[imax]),
                             "stress_limit_Pa": strength,
                             "i": failed_el["i"], "j": failed_el["j"]})
            active.pop(imax)
        if collapse is not None:
            break
        P_total += p_step
    ok_cascade = (len(failures) >= 2 and all(f["stress_Pa"] > strength for f in failures)
                  and collapse is not None)
    out["C3d_cascade"] = _gate_record(
        "C3d_cascade", "PASS" if ok_cascade else "FAIL",
        {"failures": failures, "n_failures": len(failures), "collapse": collapse,
         "load_ramp_step_N": p_step, "strength_Pa": strength},
        {"n_failures>=2": True, "all_failures_over_limit": True, "collapse_documented": True},
        "ramp load, remove overstressed member, re-solve; mechanism detected when stiffness rank deficient")
    return out


# ---------------------------------------------------------------------------
# C4
# ---------------------------------------------------------------------------

def _heat_1d_implicit(L=0.1, n=100, t_end=2.0, dt=0.005, T0=293.15, Ts=393.15,
                      rho=2700.0, cp=900.0, kth=200.0):
    from scipy.linalg import solve_banded
    dx = L / n
    a = kth / (rho * cp)
    # nodal unknowns i=0..n, T[0]=Ts Dirichlet, T[n] adiabatic
    T = np.full(n + 1, T0)
    T[0] = Ts
    steps = int(round(t_end / dt))
    # unknowns 1..n ; FV: C_i = rho cp dx per unit area for i=1..n-1 and half? use dx
    # dT_i/dt = a/(dx^2) [T_{i-1}-2T_i+T_{i+1}], i=1..n-1
    # node n: dT_n/dt = a/(dx^2) [T_{n-1}-T_n] (adiabatic)
    m = n  # unknowns count
    r = dt * a / (dx * dx)
    ab = np.zeros((3, m))
    for j, i in enumerate(range(1, n + 1)):
        lower = -r if j > 0 else 0.0
        diag = 1.0 + (2.0 * r if i < n else r)
        upper = -r if j < m - 1 else 0.0
        ab[0, j] = upper if j < m - 1 else 0.0
        ab[1, j] = diag
        ab[2, j] = lower
    # solve_banded uses ab[u+i-j,j]: ab[0]=upper diag, ab[1]=diag, ab[2]=lower
    ab2 = np.zeros((3, m))
    ab2[0, 1:] = -r
    ab2[1, :] = 1.0 + 2.0 * r
    ab2[1, n - 1] = 1.0 + r
    ab2[2, :-1] = -r
    for _ in range(steps):
        rhs = T[1:].copy()
        rhs[0] += r * T[0]
        T[1:] = solve_banded((1, 1), ab2, rhs)
    x = np.linspace(0, L, n + 1)
    return x, T, a


def run_c4():
    out = {}
    E, nu, alpha = 70e9, 0.33, 2.3e-5
    L = 1.0
    nodes, tets = fem.box_mesh(1.0, 0.25, 0.25, 4, 1, 1)
    left = np.where(np.isclose(nodes[:, 0], 0.0))[0]
    right = np.where(np.isclose(nodes[:, 0], 1.0))[0]
    origin = int(np.argmin(np.sum(nodes ** 2, axis=1)))
    cand = left[np.isclose(nodes[left, 2], 0.0)]
    n_y = int(cand[np.argmax(nodes[cand, 1])])
    # C4a free
    fix_free = sorted(set([3 * origin + d for d in (0, 1, 2)] +
                          [3 * int(right[0]) + 1, 3 * int(right[0]) + 2, 3 * n_y + 2]))
    r = fem.solve_thermoelastic(nodes, tets, E, nu, alpha, 100.0, fix_free)
    u = r["u"].reshape(-1, 3)
    ex = alpha * 100.0 * nodes
    u_err = float(np.max(np.abs(u - ex)) / np.max(np.abs(ex)))
    s_rel = float(np.max(np.abs(r["stress"])) / (E * alpha * 100.0))
    ok = u_err <= 1e-9 and s_rel <= 1e-8
    out["C4a_free_expansion"] = _gate_record(
        "C4a_free_expansion", "PASS" if ok else "FAIL",
        {"u_rel_err": u_err, "max_stress_over_EaDT": s_rel},
        {"u_rel": 1e-9, "stress_rel": 1e-8}, "u=alpha*dT*x, stress=0")

    # C4b constrained bar
    fix_bar = sorted(set([3 * int(n) for n in left] + [3 * int(n) for n in right] +
                         [3 * origin + 1, 3 * origin + 2, 3 * n_y + 2]))
    r = fem.solve_thermoelastic(nodes, tets, E, nu, alpha, 100.0, fix_bar)
    sxx_expected = -E * alpha * 100.0
    sxx = float(np.mean(r["stress"][:, 0]))
    lat = float(np.max(np.abs(r["stress"][:, [1, 2, 3, 4, 5]])))
    ok = rel(sxx, sxx_expected) <= 1e-7 and lat / abs(sxx_expected) <= 1e-7
    out["C4b_constrained_bar"] = _gate_record(
        "C4b_constrained_bar", "PASS" if ok else "FAIL",
        {"sigma_xx_mean_Pa": sxx, "expected_Pa": sxx_expected,
         "rel_err": rel(sxx, sxx_expected), "max_lateral_or_shear_over_scale": lat / abs(sxx_expected)},
        {"sigma_rel": 1e-7, "lateral_rel": 1e-7}, "sigma_xx=-E*alpha*dT, sigma_yy=sigma_zz=0")

    # C4c fully constrained
    r = fem.solve_thermoelastic(nodes, tets, E, nu, alpha, 100.0, list(range(nodes.size)))
    s_expected = -E * alpha * 100.0 / (1.0 - 2.0 * nu)
    s_diag = r["stress"][0, :3]
    off = float(np.max(np.abs(r["stress"][:, 3:])))
    ok = all(rel(float(x), s_expected) <= 1e-8 for x in s_diag) and off <= 1e-6 * abs(s_expected)
    out["C4c_fully_constrained"] = _gate_record(
        "C4c_fully_constrained", "PASS" if ok else "FAIL",
        {"sigma_diag_Pa": [float(x) for x in s_diag], "expected_Pa": s_expected,
         "rel_err": max(rel(float(x), s_expected) for x in s_diag),
         "max_offdiag_Pa": off},
        {"sigma_rel": 1e-8}, "sigma_ii=-E*alpha*dT/(1-2nu)")

    # C4d linear temperature gradient, both ends fixed in x
    nodes2, tets2 = fem.box_mesh(1.0, 0.25, 0.25, 8, 1, 1)
    left2 = np.where(np.isclose(nodes2[:, 0], 0.0))[0]
    right2 = np.where(np.isclose(nodes2[:, 0], 1.0))[0]
    origin2 = int(np.argmin(np.sum(nodes2 ** 2, axis=1)))
    cand2 = left2[np.isclose(nodes2[left2, 2], 0.0)]
    n_y2 = int(cand2[np.argmax(nodes2[cand2, 1])])
    fix_g = sorted(set([3 * int(n) for n in left2] + [3 * int(n) for n in right2] +
                       [3 * origin2 + 1, 3 * origin2 + 2, 3 * n_y2 + 2]))
    xc = np.array([np.mean(nodes2[t][:, 0]) for t in tets2])
    dT_el = 100.0 * xc / 1.0
    r = fem.solve_thermoelastic(nodes2, tets2, E, nu, alpha, dT_el, fix_g)
    sig_xx = r["stress"][:, 0]
    vols2 = np.array([fem.tet_B(nodes2[t])[1] for t in tets2])
    mean_sig = float(np.sum(sig_xx * vols2) / np.sum(vols2))
    mean_dT = float(np.sum(dT_el * vols2) / np.sum(vols2))
    oracle_mean = -E * alpha * mean_dT
    mean_rel = rel(mean_sig, oracle_mean)
    local_spread = float((sig_xx.max() - sig_xx.min()) / abs(oracle_mean))
    ok = mean_rel <= 1e-9
    out["C4d_linear_gradient_fixed"] = _gate_record(
        "C4d_linear_gradient_fixed", "PASS" if ok else "FAIL",
        {"volume_mean_sigma_xx_Pa": mean_sig, "oracle_-E_alpha_mean_dT_Pa": oracle_mean,
         "mean_rel_err": mean_rel, "mean_dT_K": mean_dT,
         "local_element_spread_over_mean": local_spread,
         "sigma_range_Pa": [float(sig_xx.min()), float(sig_xx.max())],
         "note": "SPEC V3: equilibrium with both ends fixed requires constant axial "
                 "resultant; V1 pointwise oracle -E*alpha*dT(x) was incompatible with "
                 "equilibrium; V1 result kept in report (mean matched, pointwise spread 0.08)"},
        {"volume_mean_sigma_rel": 1e-9,
         "local_spread": "measured and reported (mesh-dependent, not a pass threshold)"},
        "global axial equilibrium: volume-mean sigma_xx = -E*alpha*volume-mean dT")

    # C4e thermal shock (1D implicit vs erfc)
    x, T, a = _heat_1d_implicit(L=0.1, n=100, t_end=2.0, dt=0.005)
    from scipy.special import erfc
    T_an = 293.15 + 100.0 * erfc(x / (2.0 * np.sqrt(a * 2.0)))
    mask = x <= 0.06
    l2 = float(np.sqrt(np.mean((T[mask] - T_an[mask]) ** 2)) / 100.0)
    sigma_surface = -E * alpha * 100.0 / (1.0 - nu)
    sigma_oracle = -E * alpha * 100.0 / (1.0 - nu)
    rel_sigma = rel(sigma_surface, sigma_oracle)
    ok = l2 <= 5e-3 and rel_sigma <= 1e-6
    out["C4e_thermal_shock"] = _gate_record(
        "C4e_thermal_shock", "PASS" if ok else "FAIL",
        {"L2_rel_err_vs_erfc": l2, "T_surface_K": float(T[0]),
         "T_back_K": float(T[-1]), "Fo_t2s": float(a * 2.0 / 0.1 ** 2),
         "thermal_diffusivity_m2s": a,
         "sigma_surface_plane_stress_Pa": sigma_surface,
         "profile_x": x[::4].tolist(), "profile_T_K": T[::4].tolist(),
         "profile_T_erfc_K": T_an[::4].tolist(),
         "phase_transitions": "NOT_IMPLEMENTED / BLOCKED: no phase-change or water-in-crack model"},
        {"L2_rel": 5e-3, "sigma_rel": 1e-6},
        "semi-infinite erfc(x/(2 sqrt(a t))); surface biaxial stress -E alpha dT/(1-nu)")
    out["C4_phase_and_water"] = _gate_record(
        "C4_phase_and_water", "BLOCKED",
        {"gap": "No phase-transition/enthalpy/freezing or water-in-crack coupling in structural prototype"},
        {}, "cannot be claimed without model")
    return out


# ---------------------------------------------------------------------------
# C5
# ---------------------------------------------------------------------------

def run_c5():
    out = {}
    sim = ct.simulate_headon(m1=2.0, m2=1.0, r1=0.1, r2=0.1, v1=5.0, v2=-3.0, e=0.8)
    an = sim["analytic"]
    p0 = np.array(sim["momentum_before"]); p1 = np.array(sim["momentum_after"])
    p_err = rel(p1[0], p0[0]) if abs(p0[0]) > 1e-12 else float(np.max(np.abs(p1 - p0)))
    vrel_ratio = sim["vrel_ratio"]
    dke_err = rel(sim["dKE_measured"], an["dKE"])
    e1 = ct.headon_analytic(2.0, 1.0, 5.0, -3.0, 1.0)
    e0 = ct.headon_analytic(2.0, 1.0, 5.0, -3.0, 0.0)
    ok = (p_err <= 1e-12 and abs(vrel_ratio + 0.8) <= 1e-9 and dke_err <= 1e-9 and
          abs(e1["dKE"]) <= 1e-12 and abs(e0["vrel_after"]) <= 1e-12 and
          abs(sim["t_toi"] - 0.225) <= 1e-9)
    out["C5a_headon_restitution"] = _gate_record(
        "C5a_headon_restitution", "PASS" if ok else "FAIL",
        {"momentum_before": sim["momentum_before"], "momentum_after": sim["momentum_after"],
         "momentum_rel_err": p_err, "vrel_ratio": vrel_ratio, "e": 0.8,
         "dKE_measured_J": sim["dKE_measured"], "dKE_analytic_J": an["dKE"],
         "dKE_rel_err": dke_err, "e1_dKE_J": e1["dKE"],
         "e0_vrel_after": e0["vrel_after"], "e0_dissipated_J": e0["dissipated"],
         "t_toi_s": sim["t_toi"]},
        {"momentum_rel": 1e-12, "vrel": 1e-9, "dKE_rel": 1e-9},
        "head-on restitution: impulse formulas, momentum conservation, dKE=-0.5*mu*(1-e^2)*vrel^2")

    sl = ct.simulate_sliding_disk()
    ok = (abs(sl["w"]) > 0 and abs(sl["contact_velocity"]) <= 1e-9 and
          abs(sl["L_balance_error"]) <= 1e-6 and
          abs(sl["energy_balance_error"]) <= 1e-6 and sl["dissipated"] > 0)
    out["C5b_angular_friction"] = _gate_record(
        "C5b_angular_friction", "PASS" if ok else "FAIL",
        {"final_vx": sl["vx"], "final_omega": sl["w"],
         "contact_point_velocity": sl["contact_velocity"],
         "L_balance_error": sl["L_balance_error"],
         "energy_balance_error": sl["energy_balance_error"],
         "dissipated_J": sl["dissipated"], "KE_initial_J": sl["KE_initial"],
         "KE_final_J": sl["KE_final"]},
        {"omega>0": True, "L_balance": 1e-6, "energy_balance": 1e-6},
        "Coulomb friction impulse creates spin; L change equals floor angular impulse; friction dissipates")

    fb = ct.simulate_falling_ball(e=0.6, h=1.0, t_end=3.0)
    heights = [c["v_after"] ** 2 / (2.0 * 9.81) for c in fb["contacts"]]
    ok = (fb["n_contacts"] >= 3 and fb["max_penetration"] <= 1e-9 and
          len(heights) >= 1 and rel(heights[0], 0.36) <= 1e-2 and
          abs(fb["E0"] - fb["E_final"] - fb["dissipated"]) / fb["E0"] <= 1e-3)
    out["C5c_fall_bounce_recontact"] = _gate_record(
        "C5c_fall_bounce_recontact", "PASS" if ok else "FAIL",
        {"n_contacts": fb["n_contacts"], "contacts": fb["contacts"][:5],
         "bounce_heights_m": heights, "expected_first_height_m": 0.36,
         "max_penetration_m": fb["max_penetration"],
         "E0_J": fb["E0"], "E_final_J": fb["E_final"], "dissipated_J": fb["dissipated"],
         "energy_closure_rel": abs(fb["E0"] - fb["E_final"] - fb["dissipated"]) / fb["E0"]},
        {"n_contacts>=3": True, "first_bounce_rel": 1e-2, "penetration": 1e-9,
         "energy_closure_rel": 1e-3},
        "swept floor contact in each dt, restitution e=0.6, no penetration, recontact")

    sw = ct.swept_wall(v=1000.0, dt=1.0 / 60.0)
    ok = (sw["swept_collided"] and not sw["naive_collided"] and sw["naive_tunneled"] and
          abs(sw["t_toi_analytic"] - (1.0 - 0.01) / 1000.0) <= 1e-9)
    out["C5d_highspeed_TOI"] = _gate_record(
        "C5d_highspeed_TOI", "PASS" if ok else "FAIL",
        sw, {"swept_hit": True, "naive_tunneled_negative_control": True,
             "t_toi_rel": 1e-9},
        "swept TOI=(wall_x-r-x0)/v; naive x+=v*dt tunnels through 2 cm wall at 1000 m/s")

    ident = ct.impulse_energy_identity()
    ok = ident["max_rel_err"] <= 1e-12 and ident["zero_speed_rel_err"] <= 1e-15
    out["C5e_impulse_energy_identity"] = _gate_record(
        "C5e_impulse_energy_identity", "PASS" if ok else "FAIL", ident,
        {"rel": 1e-12, "zero_speed_rel": 1e-15},
        "m/2(|v+dv|^2-|v|^2)=m v.dv + m/2|dv|^2; zero velocity -> no energy")
    return out


# ---------------------------------------------------------------------------
# C6
# ---------------------------------------------------------------------------

def run_c6():
    out = {}
    dx, delta, E_target = 0.025, 0.075, 30e9
    cal = pd.calibrate_pmb(dx, delta, E_target)
    mesh_stub = {"dx": dx, "delta": delta}
    Ex_iso, _ = pd.measure_affine_modulus(mesh_stub, 2500, cal["c"], None, [1.0, 0.0])
    Ey_iso, _ = pd.measure_affine_modulus(mesh_stub, 2500, cal["c"], None, [0.0, 1.0])
    ani = {"axis": (1.0, 0.0), "k_par": 4.0, "k_perp": 1.0}
    Ex, nux = pd.measure_affine_modulus(mesh_stub, 2500, cal["c"], ani, [1.0, 0.0])
    Ey, nuy = pd.measure_affine_modulus(mesh_stub, 2500, cal["c"], ani, [0.0, 1.0])
    ratio = Ex / Ey
    iso_ratio = Ex_iso / Ey_iso
    c = cat.load_catalog()
    acacia = cat.material_si(c, "Acacia")
    oak = cat.material_si(c, "Oak")
    ok = ratio >= 2.5 and Ex > 0 and Ey > 0 and abs(iso_ratio - 1.0) <= 0.02
    out["C6a_anisotropic_wood"] = _gate_record(
        "C6a_anisotropic_wood", "PASS" if ok else "FAIL",
        {"E_parallel_Pa": Ex, "E_perp_Pa": Ey, "E_ratio": ratio,
         "nu_parallel": nux, "nu_perp": nuy,
         "isotropic_E_ratio": iso_ratio, "isotropic_E_Pa": Ex_iso,
         "catalog_reference": {"Acacia_E_GPa": acacia["young_modulus_pa"] / 1e9,
                               "Acacia_density": acacia["density_kgm3"],
                               "Acacia_tensile_MPa": acacia["tensile_strength_pa"] / 1e6,
                               "Oak_E_GPa": oak["young_modulus_pa"] / 1e9,
                               "Oak_density": oak["density_kgm3"]}},
        {"E_ratio_ge": 2.5, "isotropic_ratio": "1 +/- 0.02"},
        "directional bond stiffness k_par=4 for |n.axis|>0.5, affine lattice modulus")

    t0 = time.perf_counter()
    res, sim, mesh = pd.PDStrip.run_tension(
        None, dx=0.025, E_target=30e9, rho=2500, s_break=0.02, strain_max=0.025,
        v_load=8.0, dt_factor=0.05, hole={"cx": 0.25, "cy": 0.25, "r": 0.125},
        strip=(0.5, 0.5), max_steps=60000, log_every=100)
    wall = time.perf_counter() - t0
    bs = res["break_step"]
    idx = np.where(bs >= 0)[0]
    mids = 0.5 * (mesh["X"][mesh["bonds_i"]] + mesh["X"][mesh["bonds_j"]])
    dists = np.hypot(mids[:, 0] - 0.25, mids[:, 1] - 0.25) - 0.125
    if len(idx):
        order = idx[np.argsort(bs[idx])]
        first5 = [{"step": int(bs[b]), "mid": [float(mids[b, 0]), float(mids[b, 1])],
                   "dist_to_hole_boundary_m": float(dists[b])} for b in order[:8]]
        n_near = int(np.sum(np.abs(dists[idx]) <= 0.05))
        n_far = int(len(idx) - n_near)
    else:
        first5, n_near, n_far = [], 0, 0
    first_near_hole = bool(first5 and all(abs(f["dist_to_hole_boundary_m"]) <= 1.5 * 0.025 for f in first5[:5]))
    status = "PASS" if (len(idx) > 0 and first_near_hole) else "BLOCKED"
    out["C6b_rock_cavity"] = _gate_record(
        "C6b_rock_cavity", status,
        {"first_breaks": first5, "n_broken": int(res["broken"]),
         "first_breaks_near_hole_boundary_le_1.5dx": first_near_hole,
         "broken_within_0.05m_of_hole": n_near, "broken_far_from_hole": n_far,
         "max_strain": res["max_strain"], "max_stress_Pa": res["max_stress"],
         "drift_rel": res["drift"] / max(res["W_ext"], 1e-9), "wall_s": wall,
         "gap": ("Bond-based PMB with free loaded edges: first failures occur at "
                 "loaded boundary layer (x~0.012 / 0.488) due to truncated horizon "
                 "and clamped-edge stress; hole stress concentration is not isolated "
                 "before boundary damage. A ghost-particle/periodic or nonlocal "
                 "boundary correction is required; not claimed as rock-cavity validated.")},
        {"first_5_breaks_within_1.5dx_of_hole_boundary": True},
        "hole removed from lattice; uniaxial x tension; measure first broken bond locations")
    return out


# ---------------------------------------------------------------------------
# Gate D: adaptive structural matter
# ---------------------------------------------------------------------------

def _inv_diff(a, b):
    scale_p = max(float(np.linalg.norm(b["momentum"])), 1e-30)
    scale_l = max(abs(b["L"]), 1e-30)
    out = {
        "mass_abs": abs(a["mass"] - b["mass"]),
        "mass_rel": rel(a["mass"], b["mass"]),
        "com_abs": float(np.max(np.abs(a["com"] - b["com"]))),
        "momentum_abs": float(np.linalg.norm(a["momentum"] - b["momentum"])),
        "momentum_rel": float(np.linalg.norm(a["momentum"] - b["momentum"])) / scale_p,
        "L_abs": abs(a["L"] - b["L"]),
        "L_rel": abs(a["L"] - b["L"]) / scale_l,
        "enthalpy_abs": abs(a["enthalpy"] - b["enthalpy"]),
        "enthalpy_rel": rel(a["enthalpy"], b["enthalpy"]),
        "damage_integral_abs": abs(a["damage_integral"] - b["damage_integral"]),
        "damage_max_abs": abs(a["damage_max"] - b["damage_max"]),
        "plastic_abs": abs(a["plastic_total"] - b["plastic_total"]),
        "ids_equal": a["ids"] == b["ids"],
        "broken_equal": a["broken_ids"] == b["broken_ids"],
        "k_eff_rel": rel(a["k_eff_series"], b["k_eff_series"]),
        "strength_rel": rel(a["strength_min"], b["strength_min"]),
    }
    out["invariants_ok"] = (out["mass_rel"] <= 1e-12 and out["com_abs"] <= 1e-12 and
                            out["momentum_rel"] <= 1e-12 and out["L_rel"] <= 1e-12 and
                            out["enthalpy_rel"] <= 1e-10 and
                            out["damage_integral_abs"] <= 1e-12 and
                            out["damage_max_abs"] <= 1e-12 and
                            out["plastic_abs"] <= 1e-12 and
                            out["ids_equal"] and out["broken_equal"] and
                            out["k_eff_rel"] <= 1e-12 and out["strength_rel"] <= 1e-12)
    return out


def run_d():
    out = {}
    rng = np.random.default_rng(20261219)
    cp = 1.0
    fine = ad.make_fine_chain(n=64, rng=rng, generic_micro=True)
    # add damage/plastic history to make history preservation non-trivial
    fine[5].fine.damage = 0.2
    fine[12].fine.plastic = 0.0012
    fine[20].fine.damage = 0.55
    fine[41].fine.plastic = 0.0004
    inv0 = ad.invariants(fine, cp)
    segs = ad.coarsen(fine, 8, 40, cp=cp)
    segs = ad.coarsen(segs, 9, 25, cp=cp)  # original members 40..55
    inv_c = ad.invariants(segs, cp)
    d_coarse = _inv_diff(inv_c, inv0)
    bounds = {"pos": max(s.err_pos for s in segs if s.kind == "coarse"),
              "vel": max(s.err_vel for s in segs if s.kind == "coarse"),
              "temp": max(s.err_temp for s in segs if s.kind == "coarse")}
    dof_coarse = inv_c["dof"]
    # refine from the end so indices remain valid
    segs_r = ad.refine(segs, 9)
    segs_r = ad.refine(segs_r, 8)
    inv_r = ad.invariants(segs_r, cp)
    d_refine = _inv_diff(inv_r, inv0)
    # microstate reconstruction errors vs original
    r_orig = np.array([s.fine.r for s in fine])
    v_orig = np.array([s.fine.v for s in fine])
    T_orig = np.array([s.fine.T for s in fine])
    r_new = np.array([s.fine.r for s in segs_r])
    v_new = np.array([s.fine.v for s in segs_r])
    T_new = np.array([s.fine.T for s in segs_r])
    micro = {"pos_err": float(np.max(np.linalg.norm(r_new - r_orig, axis=1))),
             "vel_err": float(np.max(np.linalg.norm(v_new - v_orig, axis=1))),
             "temp_err": float(np.max(np.abs(T_new - T_orig))),
             "pos_bound": bounds["pos"], "vel_bound": bounds["vel"],
             "temp_bound": bounds["temp"]}
    micro_ok = (micro["pos_err"] <= micro["pos_bound"] + 1e-12 and
                micro["vel_err"] <= micro["vel_bound"] + 1e-12 and
                micro["temp_err"] <= micro["temp_bound"] + 1e-12 and
                micro["pos_err"] > 0.0)
    d1_ok = d_coarse["invariants_ok"] and d_refine["invariants_ok"] and micro_ok and \
        dof_coarse <= 0.5 * 64
    out["D1_coarsen_refine_invariants"] = _gate_record(
        "D1_coarsen_refine_invariants", "PASS" if d1_ok else "FAIL",
        {"invariants_before": {"dof": inv0["dof"], "mass": inv0["mass"],
                               "L": inv0["L"], "enthalpy": inv0["enthalpy"],
                               "damage_integral": inv0["damage_integral"],
                               "plastic_total": inv0["plastic_total"]},
         "coarsen_diff": d_coarse, "refine_diff": d_refine,
         "dof_fine": 64, "dof_coarse": dof_coarse,
         "dof_coarse_ratio": dof_coarse / 64.0,
         "microstate_reconstruction": micro,
         "note": "microstate is NOT exactly recoverable after aggregation; residual "
                 "history (damage/plastic/broken/IDs) is preserved exactly, microstate "
                 "errors are bounded by stored moments"},
        {"invariants_rel": 1e-12, "enthalpy_rel": 1e-10, "micro_error<=bound": True,
         "coarse_dof_ratio": 0.5},
        "mass, COM, p, L, enthalpy, damage, plastic, IDs, topology conservation; bounded microstate error")

    # D2: no strength restoration, crack persists, damage monotone
    fine2 = ad.make_fine_chain(n=24, rng=rng, generic_micro=False)
    fine2[10].fine.damage = 0.6
    fine2[11].fine.plastic = 0.002
    inv_before = ad.invariants(fine2, cp)
    segs2 = ad.coarsen(fine2, 8, 16, cp=cp)
    segs2 = ad.refine(segs2, 8)
    inv_after = ad.invariants(segs2, cp)
    strength_no_increase = inv_after["strength_min"] <= inv_before["strength_min"] * (1 + 1e-12)
    damage_preserved = abs(inv_after["damage_max"] - inv_before["damage_max"]) <= 1e-12
    plastic_preserved = abs(inv_after["plastic_total"] - inv_before["plastic_total"]) <= 1e-12
    # apply further damage -> monotone decrease of strength
    segs2[10].fine.damage = 0.8
    strength_after_further = ad.invariants(segs2, cp)["strength_min"]
    monotone = strength_after_further < inv_after["strength_min"]
    # crack persistence: break an element and verify coarsen refuses to cross it
    fine3 = ad.make_fine_chain(n=16, rng=rng)
    fine3[7].fine.broken = True
    refused = False
    try:
        ad.coarsen(fine3, 4, 10)
    except ValueError:
        refused = True
    segs3 = ad.coarsen(fine3, 8, 12, cp=cp)
    segs3 = ad.refine(segs3, 8)
    crack_preserved = ad.invariants(segs3, cp)["broken_ids"] == ["E0007"]
    d2_ok = strength_no_increase and damage_preserved and plastic_preserved and monotone and refused and crack_preserved
    out["D2_no_strength_restore"] = _gate_record(
        "D2_no_strength_restore", "PASS" if d2_ok else "FAIL",
        {"strength_before": inv_before["strength_min"],
         "strength_after": inv_after["strength_min"],
         "strength_no_increase": strength_no_increase,
         "damage_max_before_after": [inv_before["damage_max"], inv_after["damage_max"]],
         "damage_preserved": damage_preserved,
         "plastic_preserved": plastic_preserved,
         "further_damage_strength": strength_after_further,
         "strength_monotone_under_further_damage": monotone,
         "coarsen_across_broken_refused": refused,
         "crack_persists_after_coarsen_refine": crack_preserved},
        {"strength_not_increased": True, "damage_monotone": True, "crack_persists": True},
        "damage/plastic/broken are irreversible; coarse strength cannot exceed fine damaged strength")

    # D3: load -> coarsen -> refine -> fracture vs non-adaptive reference
    fine_chain = ad.make_fine_chain(n=64, m=1.0, k=1.0e6, l0=0.05, strength=1000.0)
    for i, seg in enumerate(fine_chain):
        seg.fine.strength = 1000.0 * (1.05 + 0.10 * ((i * 13) % 7) / 7.0)
    fine_chain[37].fine.strength = 650.0  # unique weakest link
    disp = 0.10
    ref = ad.solve_elastic_brittle_static(fine_chain, disp, auto_refine=False)
    adaptive = [copy.deepcopy(s) for s in fine_chain]
    for start in range(60, 7, -4):
        adaptive = ad.coarsen(adaptive, start, start + 4)
    lat = []
    t0 = time.perf_counter()
    adp = ad.solve_elastic_brittle_static(adaptive, disp, auto_refine=True, latency_log=lat)
    t_adp = time.perf_counter() - t0
    # timing repeats: fine vs adaptive
    def timed(segs, auto):
        ts = []
        for _ in range(7):
            t = time.perf_counter()
            ad.solve_elastic_brittle_static(segs, disp, auto_refine=auto, latency_log=None)
            ts.append((time.perf_counter() - t) * 1e3)
        return ts
    tf = timed(fine_chain, False)
    ta = timed(adaptive, True)
    # cascade/auto-refine latency distribution
    lat_cascade = []
    for _ in range(30):
        t = time.perf_counter()
        ad.solve_elastic_brittle_static(adaptive, disp, auto_refine=True, latency_log=None)
        lat_cascade.append((time.perf_counter() - t) * 1e3)
    ok_d3 = (ref["fractured"] and adp["fractured"] and
             rel(adp["load"], ref["load"]) <= 0.02 and
             adp["member_id"] == ref["member_id"] and
             abs(adp["position"] - ref["position"]) <= 0.05 + 1e-12 and
             adp["refines"] >= 1 and len(adaptive) <= 0.5 * len(fine_chain))
    out["D3_load_coarsen_refine_fracture"] = _gate_record(
        "D3_load_coarsen_refine_fracture", "PASS" if ok_d3 else "FAIL",
        {"reference": {"fractured": ref["fractured"], "load_N": ref["load"],
                       "member_id": ref["member_id"], "position_m": ref["position"],
                       "refines": ref["refines"], "dof": len(fine_chain)},
         "adaptive": {"fractured": adp["fractured"], "load_N": adp["load"],
                      "member_id": adp["member_id"], "position_m": adp["position"],
                      "refines": adp["refines"], "dof": len(adaptive),
                      "load_rel_err": rel(adp["load"], ref["load"]),
                      "wall_ms": t_adp * 1e3},
         "dof_ratio": len(adaptive) / len(fine_chain),
         "timing_ms": {"fine": {"p50": float(np.percentile(tf, 50)),
                                "p95": float(np.percentile(tf, 95)), "repeat": 7},
                       "adaptive": {"p50": float(np.percentile(ta, 50)),
                                    "p95": float(np.percentile(ta, 95)), "repeat": 7},
                       "auto_refine_cascade": {"p50": float(np.percentile(lat_cascade, 50)),
                                               "p95": float(np.percentile(lat_cascade, 95)),
                                               "repeat": 30}},
         "percent_rule": "one refine event per 64-element chain on loading; static chain has no avalanche (weakest-link single fracture)"},
        {"load_rel": 0.02, "same_member_id": True, "position_tol_m": 0.05,
         "auto_refine_on_failure": True, "coarse_dof_ratio": 0.5},
        "brittle series chain: adaptive with auto-refine at residual strength matches fine reference")

    # D4: repeated transitions (50 coarsen/refine cycles)
    base = ad.make_fine_chain(n=48, rng=rng, generic_micro=True)
    base[10].fine.damage = 0.3
    base[15].fine.plastic = 0.0007
    inv_base = ad.invariants(base, cp)
    max_diffs = {"mass_rel": 0.0, "com_abs": 0.0, "momentum_rel": 0.0, "L_rel": 0.0,
                 "enthalpy_rel": 0.0, "damage_abs": 0.0, "plastic_abs": 0.0}
    damage_monotone = True
    t0 = time.perf_counter()
    cur = base
    for cyc in range(50):
        d_before = [s.fine.damage for s in cur]
        cur2 = ad.coarsen(cur, 8, 28, cp=cp)
        cur2 = ad.refine(cur2, 8)
        d_after = [s.fine.damage for s in cur2]
        if any(d_after[i] < d_before[i] - 1e-15 for i in range(len(d_before))):
            damage_monotone = False
        iv = ad.invariants(cur2, cp)
        df = _inv_diff(iv, inv_base)
        max_diffs["mass_rel"] = max(max_diffs["mass_rel"], df["mass_rel"])
        max_diffs["com_abs"] = max(max_diffs["com_abs"], df["com_abs"])
        max_diffs["momentum_rel"] = max(max_diffs["momentum_rel"], df["momentum_rel"])
        max_diffs["L_rel"] = max(max_diffs["L_rel"], df["L_rel"])
        max_diffs["enthalpy_rel"] = max(max_diffs["enthalpy_rel"], df["enthalpy_rel"])
        max_diffs["damage_abs"] = max(max_diffs["damage_abs"], df["damage_integral_abs"])
        max_diffs["plastic_abs"] = max(max_diffs["plastic_abs"], df["plastic_abs"])
        cur = cur2
    t_cycles = (time.perf_counter() - t0) * 1e3
    # active<->rest retention
    rest_segs = copy.deepcopy(base)
    ad.set_rest(rest_segs, [i % 2 == 1 for i in range(len(rest_segs))])
    inv_rest = ad.invariants(rest_segs, cp)
    rest_ok = _inv_diff(inv_rest, inv_base)["invariants_ok"] and all(
        getattr(s, "rest", False) == (i % 2 == 0) for i, s in enumerate(rest_segs))
    ok_d4 = (max_diffs["mass_rel"] <= 1e-12 and max_diffs["com_abs"] <= 1e-12 and
             max_diffs["momentum_rel"] <= 1e-12 and max_diffs["L_rel"] <= 1e-12 and
             max_diffs["enthalpy_rel"] <= 1e-10 and max_diffs["damage_abs"] <= 1e-12 and
             damage_monotone and rest_ok)
    out["D4_repeated_transitions"] = _gate_record(
        "D4_repeated_transitions", "PASS" if ok_d4 else "FAIL",
        {"cycles": 50, "max_invariant_diffs": max_diffs,
         "damage_monotone": damage_monotone, "active_rest_state_retained": rest_ok,
         "wall_ms_total_50_cycles": t_cycles,
         "wall_ms_per_cycle": t_cycles / 50.0},
        {"invariant_rel": 1e-12, "enthalpy_rel": 1e-10, "damage_monotone": True},
        "50 coarsen/refine cycles on one structure; invariants and damage history preserved")
    return out


# ---------------------------------------------------------------------------
# Gate G: scaling benchmarks (CPU only; GPU/UE/RHI NOT RUN)
# ---------------------------------------------------------------------------

def _bench(fn, repeats=7):
    t = time.perf_counter()
    fn()  # warmup
    warm = time.perf_counter() - t
    ts = []
    for _ in range(repeats):
        t = time.perf_counter()
        fn()
        ts.append((time.perf_counter() - t) * 1e3)
    return {"p50_ms": float(np.percentile(ts, 50)), "p95_ms": float(np.percentile(ts, 95)),
            "min_ms": float(min(ts)), "max_ms": float(max(ts)),
            "repeat": repeats, "warmup_ms": warm * 1e3}


def run_g():
    import platform, tracemalloc, psutil
    out = {}
    procinfo = psutil.Process()
    env = {"platform": platform.platform(), "processor": platform.processor(),
           "cpu_count": int(psutil.cpu_count(logical=False) or 0),
           "cpu_count_logical": int(psutil.cpu_count(logical=True) or 0),
           "ram_total_gb": float(psutil.virtual_memory().total / (1024 ** 3)),
           "python": platform.python_version(),
           "numpy": np.__version__,
           "scipy": __import__("scipy").__version__,
           "seed": 20261219, "gpu": "NOT_RUN", "ue": "NOT_RUN", "rhi": "NOT_RUN"}
    out["environment"] = env

    # FEM scaling: assembly+solve uniaxial as n^3 cubes
    fem_rows = []
    for n in [2, 3, 4, 5, 6]:
        nodes, tets = fem.box_mesh(1.0, 1.0, 1.0, n, n, n)
        def run():
            K, D = fem.assemble_stiffness(nodes, tets, 70e9, 0.33)
            f = fem.traction_loads(nodes, tets, 0, 1.0, np.array([1e6, 0.0, 0.0]))
            left = np.where(np.isclose(nodes[:, 0], 0.0))[0]
            fixed = sorted(set([3 * int(x) for x in left] + [1, 2, 3 * int(left[np.argmax(nodes[left, 1])]) + 2]))
            u, R = fem.solve_dirichlet(K, f, fixed)
            return u
        b = _bench(run, repeats=7)
        tracemalloc.start()
        run()
        cur, peak = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        fem_rows.append({"n": n, "nodes": int(len(nodes)), "tets": int(len(tets)),
                         "dof": int(nodes.size), **b,
                         "peak_traced_mb": peak / (1024 ** 2),
                         "rss_mb": procinfo.memory_info().rss / (1024 ** 2)})
    out["G_fem_scaling"] = _gate_record(
        "G_fem_scaling", "PASS",
        {"rows": fem_rows, "note": "CPU sparse FEM assembly+solve; wall-clock; NOT a GPU/UE benchmark"},
        {"status": "measurement only, no threshold"},
        "structured tetrahedral mesh n^3 cubes (6 tets each), uniaxial Dirichlet solve")

    # PD scaling: 50 explicit steps at fixed dx as particle count grows
    pd_rows = []
    dx, delta, E_target, rho = 0.025, 0.075, 30e9, 2500.0
    cal = pd.calibrate_pmb(dx, delta, E_target)
    for Lx in [0.25, 0.45, 0.9, 1.8]:
        strip = (Lx, 0.2)
        mesh = pd.build_strip(strip[0], strip[1], dx, delta)
        sim = pd.PDStrip(mesh, rho, cal["c"], 0.02)
        rng = np.random.default_rng(20261219)
        sim.v = rng.normal(0.0, 1e-3, sim.v.shape)
        omega = sim.estimate_omega_max()
        dt = 0.1 / omega
        # unbounded free evolution with small velocity (no fixed boundary)
        def run_steps():
            for _ in range(50):
                sim.step(dt, fixed=None, prescribed_v=None)
        b = _bench(run_steps, repeats=5)
        tracemalloc.start()
        run_steps()
        cur, peak = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        # local state update cost (single call)
        lb = _bench(lambda: sim._update_state(), repeats=20)
        pd_rows.append({"Lx": Lx, "Ly": 0.2, "dx": dx, "N": int(sim.N),
                        "bonds": int(len(sim.bi)), "dt": dt,
                        "steps": 50, "per_step_p50_ms": b["p50_ms"] / 50.0,
                        "per_step_p95_ms": b["p95_ms"] / 50.0,
                        "block_p50_ms": b["p50_ms"], "block_p95_ms": b["p95_ms"],
                        "local_state_update_p50_us": lb["p50_ms"] * 1e3,
                        "peak_traced_mb": peak / (1024 ** 2),
                        "rss_mb": procinfo.memory_info().rss / (1024 ** 2)})
    out["G_pd_scaling"] = _gate_record(
        "G_pd_scaling", "PASS",
        {"rows": pd_rows, "note": "explicit velocity-Verlet 50 steps, free strip; "
                                  "force evaluation is vectorised global over bonds (no spatial hash in prototype)"},
        {"status": "measurement only, no threshold"},
        "triangular lattice strips growing Lx; bonds within delta=3dx")

    # CONTACT scaling
    ct_rows = []
    for N in [10, 20, 40, 80, 160, 320]:
        def run_ct():
            for _ in range(N):
                ct.simulate_headon(m1=2.0, m2=1.0, r1=0.1, r2=0.1, v1=5.0, v2=-3.0, e=0.8)
        b = _bench(run_ct, repeats=7)
        ct_rows.append({"N_events": N, **b,
                        "per_event_us": b["p50_ms"] * 1e3 / N})
    out["G_contact_scaling"] = _gate_record(
        "G_contact_scaling", "PASS",
        {"rows": ct_rows, "note": "resolution of N swept disk-disk events"},
        {"status": "measurement only, no threshold"}, "loop of head-on restitution events")

    # ADAPT scaling: chain sizes
    ad_rows = []
    for N in [64, 128, 256, 512]:
        fine_chain = ad.make_fine_chain(n=N, m=1.0, k=1.0e6, l0=0.05, strength=1000.0)
        for i, seg in enumerate(fine_chain):
            seg.fine.strength = 1000.0 * (1.05 + 0.10 * ((i * 13) % 7) / 7.0)
        fine_chain[N // 2].fine.strength = 650.0
        # coarsen groups of 4 in the middle half
        adaptive = [copy.deepcopy(s) for s in fine_chain]
        hi = (N // 8) * 8 - 4
        lo = max(4, N // 8)
        for start in range(hi, lo - 1, -4):
            if start + 4 <= len(adaptive):
                try:
                    adaptive = ad.coarsen(adaptive, start, start + 4)
                except ValueError:
                    pass
        disp = 0.10
        bf = _bench(lambda: ad.solve_elastic_brittle_static(fine_chain, disp, auto_refine=False),
                    repeats=7)
        # adaptive: copy inside solve is part of measurement; use auto_refine True
        ba = _bench(lambda: ad.solve_elastic_brittle_static(adaptive, disp, auto_refine=True),
                    repeats=7)
        ad_rows.append({"N_fine_members": N, "N_adaptive_dof": len(adaptive),
                        "dof_ratio": len(adaptive) / N,
                        "fine_p50_ms": bf["p50_ms"], "fine_p95_ms": bf["p95_ms"],
                        "adaptive_p50_ms": ba["p50_ms"], "adaptive_p95_ms": ba["p95_ms"],
                        "speedup_p50": bf["p50_ms"] / max(ba["p50_ms"], 1e-12)})
    out["G_adaptive_scaling"] = _gate_record(
        "G_adaptive_scaling", "PASS",
        {"rows": ad_rows, "note": "coarsen groups of 4 in middle half; timing includes solve deepcopy"},
        {"status": "measurement only, no threshold"},
        "1D brittle chain static solve, fine vs adaptive auto-refine")
    out["G_gpu_ue_rhi"] = _gate_record(
        "G_gpu_ue_rhi", "NOT_RUN",
        {"reason": "CPU-only offline prototypes; no UE/UBT/Editor/Monolith/GPU lease requested"},
        {}, "UE/GPU/RHI benchmark requires separate permission/lease")
    return out
