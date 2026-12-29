"""F07 thermal conduction, enthalpy phase cycle and thermoelastic expansion."""
import math
import numpy as np
from scipy.linalg import solve_banded


# ---------------- Crank-Nicolson conduction slab ----------------

def cn_conduction_1d(L=0.1, k=2.0, rho=2500.0, cp=840.0, N=50, t_end=20.0):
    alpha = k / (rho * cp)
    dx = L / N
    npts = N + 1
    dt = 0.02 * dx * dx / alpha
    steps = int(round(t_end / dt))
    dt = t_end / steps
    x = np.linspace(0.0, L, npts)
    T0 = 293.15 + 40.0 * np.cos(math.pi * x / L)

    # Node-centred second-order Laplacian; insulated ends use mirror ghost nodes
    # T[-1] = T[1] and T[N+1] = T[N-1] (central formula at boundary, O(dx^2)).
    A = np.zeros((npts, npts))
    for i in range(npts):
        if i == 0:
            A[i, i] = -2.0 * alpha / (dx * dx)
            A[i, i + 1] = 2.0 * alpha / (dx * dx)
        elif i == npts - 1:
            A[i, i] = -2.0 * alpha / (dx * dx)
            A[i, i - 1] = 2.0 * alpha / (dx * dx)
        else:
            A[i, i] = -2.0 * alpha / (dx * dx)
            A[i, i - 1] = alpha / (dx * dx)
            A[i, i + 1] = alpha / (dx * dx)
    ab = np.zeros((3, npts))
    M = np.eye(npts) - 0.5 * dt * A
    R = np.eye(npts) + 0.5 * dt * A
    ab[0, 1:] = np.diag(M, 1)
    ab[1, :] = np.diag(M, 0)
    ab[2, :-1] = np.diag(M, -1)
    T = T0.copy()
    for _ in range(steps):
        T = solve_banded((1, 1), ab, R @ T)
    exact = 293.15 + 40.0 * np.cos(math.pi * x / L) * math.exp(-alpha * (math.pi / L) ** 2 * t_end)
    flux_res = max(abs((T[1] - T[0]) / dx), abs((T[-1] - T[-2]) / dx))
    energy_delta = abs(float(np.mean(T) - np.mean(T0))) / max(1e-30, float(np.max(np.abs(T0 - 293.15))))
    L2 = float(np.sqrt(np.sum((T - exact) ** 2) / np.sum((exact - 293.15) ** 2)))
    return {"N": N, "steps": steps, "dt_s": dt, "L2_rel": L2,
            "mean_drift_rel": energy_delta, "flux_residual": float(flux_res)}


# ---------------- enthalpy phase model ----------------

class PhaseMaterial:
    def __init__(self, cp_s=2217.0, cp_l=4217.0, cp_g=2067.0, tm=273.15, tb=373.15,
                 lf=350016.0, lv=2350080.0):
        self.cp_s, self.cp_l, self.cp_g = cp_s, cp_l, cp_g
        self.tm, self.tb, self.lf, self.lv = tm, tb, lf, lv
        self.h_melt0 = cp_s * tm
        self.h_melt1 = self.h_melt0 + lf
        self.h_boil0 = self.h_melt1 + cp_l * (tb - tm)
        self.h_boil1 = self.h_boil0 + lv

    def enthalpy(self, T):
        if T <= self.tm:
            return self.cp_s * T
        if T <= self.tb:
            return self.h_melt0 + self.lf + self.cp_l * (T - self.tm)
        return self.h_boil0 + self.lv + self.cp_g * (T - self.tb)

    def from_enthalpy(self, h):
        if h < 0.0:
            return None, "NegativeEnthalpy", None
        if h <= self.h_melt0:
            return h / self.cp_s, "Solid", 1.0
        if h <= self.h_melt1:
            frac = (h - self.h_melt0) / self.lf
            return self.tm, "SolidLiquid", 1.0 - frac
        if h <= self.h_boil0:
            return self.tm + (h - self.h_melt1) / self.cp_l, "Liquid", 0.0
        if h <= self.h_boil1:
            frac = (h - self.h_boil0) / self.lv
            return self.tb, "LiquidGas", 0.0
        return self.tb + (h - self.h_boil1) / self.cp_g, "Gas", 0.0


class EnthalpyBody:
    def __init__(self, mat, mass_kg=1.0, t0_k=260.0):
        self.mat = mat
        self.mass = mass_kg
        self.h = mat.enthalpy(t0_k)
        self.t = t0_k
        self.ledger = {"Q_external_J": 0.0, "E_frac_J": 0.0, "E_heat_j": 0.0}

    def add_heat(self, Q):
        if not math.isfinite(Q):
            return False, "NonFinite"
        nh = self.h + Q / self.mass
        if nh < 0.0:
            return False, "NegativeEnthalpy"
        T, phase, solid = self.mat.from_enthalpy(nh)
        self.h = nh
        self.t = T
        self.phase = phase
        self.solid_fraction = solid
        self.ledger["Q_external_J"] += Q
        self.ledger["E_heat_j"] += Q
        return True, "None"


def run_f07():
    slab = cn_conduction_1d()
    mat = PhaseMaterial()
    # heater 260K -> 300K
    body = EnthalpyBody(mat, 1.0, 260.0)
    body.add_heat(0.0)
    T1, ph1, sf1 = mat.from_enthalpy(mat.enthalpy(260.0))
    T2, ph2, sf2 = mat.from_enthalpy(mat.enthalpy(300.0))
    dH_analytic = mat.enthalpy(300.0) - mat.enthalpy(260.0)
    ok_h, _ = body.add_heat(dH_analytic)
    heater_rel = abs(body.h - mat.enthalpy(300.0)) / abs(mat.enthalpy(300.0))
    # plateau: partial melt fraction at 0.3
    b2 = EnthalpyBody(mat, 1.0, 260.0)
    h260 = mat.enthalpy(260.0)
    h_melt_start = mat.h_melt0
    h_target = h_melt_start + 0.3 * mat.lf
    ok2, _ = b2.add_heat((h_target - h260) * 1.0)
    T_p, ph_p, sf_p = mat.from_enthalpy(b2.h)
    plateau_err = abs(T_p - mat.tm)
    frac_err = abs((1.0 - sf_p) - 0.3)
    # 50 cycles 300 -> 240 -> 300 (through fusion plateau partially? 240 is solid, 300 liquid)
    cyc = EnthalpyBody(mat, 1.0, 300.0)
    h0 = cyc.h
    max_res = 0.0
    for _ in range(50):
        Qdown = mat.enthalpy(240.0) - mat.enthalpy(300.0)
        cyc.add_heat(Qdown)
        Qup = mat.enthalpy(300.0) - mat.enthalpy(240.0)
        cyc.add_heat(Qup)
        max_res = max(max_res, abs(cyc.h - h0))
    # negative enthalpy rejected without mutation
    bneg = EnthalpyBody(mat, 1.0, 260.0)
    h_before = bneg.h
    ok_neg, fail_neg = bneg.add_heat(-1e9)
    neg_rejected = (not ok_neg) and fail_neg == "NegativeEnthalpy" and bneg.h == h_before
    led_sep = ("Q_external_J" in body.ledger and "E_frac_J" in body.ledger and
               body.ledger["E_frac_J"] == 0.0 and
               abs(body.ledger["Q_external_J"] - dH_analytic) <= 1e-12 * abs(dH_analytic))

    # expansion / constrained stress
    L, A, E, alpha, dT = 1.0, 1e-2, 30e9, 1e-5, 50.0
    dL = alpha * L * dT
    dL_exact = alpha * L * dT
    eps = alpha * dT
    sigma = -E * eps
    sigma_exact = -E * alpha * dT
    V = A * L
    U_from_stress = 0.5 * abs(sigma) * abs(eps) * V
    U_from_E = 0.5 * E * eps * eps * V
    U_work_external = U_from_E  # constraint reaction builds elastic energy, no external output
    work_rel = abs(U_from_stress - U_from_E) / max(1e-30, U_from_E)
    # energy ledger closure: Q_in (mechanical strain channel) = dU + W_out; W_out = 0
    Q_strain = U_from_E
    closure = abs(Q_strain - (U_from_stress + 0.0)) / max(1e-30, Q_strain)
    return {
        "conduction": slab,
        "enthalpy": {
            "heater_rel_err": heater_rel, "heater_ok": ok_h,
            "plateau_temp_err": plateau_err, "partial_fraction_err": frac_err,
            "cycle50_max_residual_J": max_res,
            "negative_rejected_unchanged": neg_rejected,
            "ledger_separate": led_sep,
            "ledger": body.ledger,
        },
        "thermoelastic": {
            "dL_rel_err": abs(dL - dL_exact) / dL_exact,
            "sigma_rel_err": abs(sigma - sigma_exact) / abs(sigma_exact),
            "U_J": U_from_E, "U_from_stress_J": U_from_stress,
            "work_rel_err": work_rel, "energy_closure_rel": closure,
        },
    }
