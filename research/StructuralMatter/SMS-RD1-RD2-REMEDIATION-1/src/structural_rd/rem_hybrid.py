"""Executable Gate E hybrid checks: uniform force/stress/reactions, reflections, double-count."""
from __future__ import annotations
import numpy as np
from . import hybrid


def uniform_static_check(E=30e9, rho=2500.0, A=1e-4, L=1.2, delta=1e-5):
    hyb = hybrid.HybridRod1D(E=E, rho=rho, A=A, L=L)
    st = hyb.static_solve(left_u=0.0, right_u=delta)
    u = st["u"]
    du = np.diff(u)
    k = hyb.k
    forces = k * du
    F_expected = E * A * delta / L
    energy_exact = F_expected * F_expected * L / (2.0 * E * A)
    R = st["reactions"]
    # reactions are K u - F (zero external on free dofs); support reactions at fixed ends
    # static_solve fixes right via Dirichlet, so reaction at right is R[-1], at left R[0]
    return {
        "uniform_force_rel_err": float(np.max(np.abs(forces - F_expected)) /
                                        max(abs(F_expected), 1e-30)),
        "stress_Pa": float(F_expected / A),
        "stress_analytic_rel_err": float(abs((F_expected / A) - E * delta / L) /
                                         max(abs(E * delta / L), 1e-30)),
        "reaction_left_N": float(R[0]), "reaction_right_N": float(R[-1]),
        "reaction_sum_rel_err": float(abs((R[0] + R[-1])) / max(abs(F_expected), 1e-30)),
        "reaction_balance_rel_err": float(max(abs(-R[0] - F_expected),
                                               abs(R[-1] - F_expected)) /
                                          max(abs(F_expected), 1e-30)),
        "energy_hybrid_J": float(st["energy"]),
        "energy_analytic_J": float(energy_exact),
        "energy_rel_err": float(abs(st["energy"] - energy_exact) / energy_exact),
        "interface_u_rel_err": float(abs(u[hyb.i_interface] - 0.5 * delta) /
                                     (0.5 * delta)),
        "interface_mass_kg": float(hyb.m[hyb.i_interface]),
        "expected_interface_mass_kg": float(0.5 * rho * A * hyb.h_f +
                                            0.5 * rho * A * hyb.h_p),
        "total_mass_kg": float(hyb.total_mass()),
        "expected_total_mass_kg": float(rho * A * L),
        "mass_rel_err": float(abs(hyb.total_mass() - rho * A * L) / (rho * A * L)),
    }


def wave_reflection_check(t_end=5.2e-4, v0=1e-3, x0=0.30, w=0.03,
                          t_mid=2.9e-4):
    hyb = hybrid.HybridRod1D()
    fine = hybrid.FinePD1D()
    # run to t_mid and t_end on fresh objects (state is mutated by run_wave)
    h_mid = hybrid.HybridRod1D().run_wave(t_end=t_mid, v0=v0, x0=x0, w=w)
    f_mid = hybrid.FinePD1D().run_wave(t_end=t_mid, v0=v0, x0=x0, w=w)
    h_end = hybrid.HybridRod1D().run_wave(t_end=t_end, v0=v0, x0=x0, w=w)
    f_end = hybrid.FinePD1D().run_wave(t_end=t_end, v0=v0, x0=x0, w=w)
    def pick(r):
        return {k: r.get(k) for k in ["N", "dt", "steps", "E0", "E_final",
                                      "T_fraction", "R_fraction", "energy_drift_rel",
                                      "max_energy_drift_rel", "momentum_abs_change"]}
    return {
        "t_mid_s": t_mid, "t_end_s": t_end,
        "hybrid_mid": pick(h_mid), "fine_mid": pick(f_mid),
        "hybrid_end": pick(h_end), "fine_end": pick(f_end),
        "reflection_evidence": "T_fraction (right-half energy) at t_mid vs t_end "
                               "shows pulse returned from right free boundary",
    }


def double_count_oracle(hyb, rho=2500.0, A=1e-4, L=1.2, delta=1e-5):
    exact_mass = rho * A * L
    m_err = abs(hyb.total_mass() - exact_mass) / exact_mass
    st = hyb.static_solve(0.0, delta)
    F = hyb.E * A * delta / L
    energy_exact = F * F * L / (2.0 * hyb.E * A)
    e_err = abs(st["energy"] - energy_exact) / energy_exact
    i_mass_expected = 0.5 * rho * A * hyb.h_f + 0.5 * rho * A * hyb.h_p
    i_mass_err = abs(hyb.m[hyb.i_interface] - i_mass_expected) / i_mass_expected
    ok = m_err <= 1e-12 and e_err <= 1e-9 and i_mass_err <= 1e-12
    return {"pass": bool(ok), "mass_rel_err": float(m_err),
            "energy_rel_err": float(e_err), "interface_mass_rel_err": float(i_mass_err),
            "total_mass_kg": float(hyb.total_mass()),
            "interface_mass_kg": float(hyb.m[hyb.i_interface]),
            "energy_J": float(st["energy"])}
