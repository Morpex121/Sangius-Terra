"""RD-2 Gate E: minimal two-way 1D FEM <-> 1D PD hybrid interface (shared node).
SI units. Explicit velocity-Verlet for dynamics, exact direct solve for statics.
Left half: linear FEM elements; right half: 1D bond chain (PD); interface node
mass is the sum of half-cell masses from both sides, counted once.
"""
from __future__ import annotations

import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as spla


class HybridRod1D:
    def __init__(self, E=30e9, rho=2500.0, A=1e-4, L=1.2, h_f=0.04, h_p=0.02,
                 interface_mass_bug=False):
        self.E, self.rho, self.A, self.L = E, rho, A, L
        self.h_f, self.h_p = h_f, h_p
        nf = int(round((L / 2.0) / h_f))
        np_ = int(round((L / 2.0) / h_p))
        assert abs(nf * h_f - L / 2.0) < 1e-12 and abs(np_ * h_p - L / 2.0) < 1e-12
        self.nf, self.np = nf, np_
        x_left = np.linspace(0.0, L / 2.0, nf + 1)
        x_right = L / 2.0 + np.arange(1, np_ + 1) * h_p
        self.x = np.concatenate([x_left, x_right])
        self.N = len(self.x)
        self.i_interface = nf
        # elements/bonds: (i,j,k,side) side 0 FEM, 1 PD
        elems = []
        self.m = np.zeros(self.N)
        for e in range(nf):
            i, j = e, e + 1
            k = E * A / h_f
            elems.append((i, j, k, 0))
            self.m[i] += 0.5 * rho * A * h_f
            self.m[j] += 0.5 * rho * A * h_f
        for e in range(np_):
            i = nf + e
            j = nf + e + 1
            k = E * A / h_p
            elems.append((i, j, k, 1))
            self.m[i] += 0.5 * rho * A * h_p
            self.m[j] += 0.5 * rho * A * h_p
        if interface_mass_bug:
            # mutation: double-count the interface half-cell from the PD side
            self.m[nf] += 0.5 * rho * A * h_p
        self.elems = elems
        self.k = np.array([e[2] for e in elems])
        self.ei = np.array([e[0] for e in elems], dtype=int)
        self.ej = np.array([e[1] for e in elems], dtype=int)
        self.side = np.array([e[3] for e in elems], dtype=int)
        self.x_mid = 0.5 * (self.x[self.ei] + self.x[self.ej])
        self.u = np.zeros(self.N)
        self.v = np.zeros(self.N)
        self.f_int = np.zeros(self.N)

    def total_mass(self):
        return float(np.sum(self.m))

    def static_solve(self, left_u=0.0, right_u=None, right_f=None):
        """Dirichlet left/right displacements or Neumann right force."""
        K = np.zeros((self.N, self.N))
        for i, j, k, s in self.elems:
            K[i, i] += k; K[j, j] += k; K[i, j] -= k; K[j, i] -= k
        fixed = {0: left_u}
        vals = {}
        F = np.zeros(self.N)
        if right_u is not None:
            fixed[self.N - 1] = right_u
        else:
            F[self.N - 1] = right_f
        # remove rigid mode: left fixed
        free = [i for i in range(self.N) if i not in fixed]
        u = np.zeros(self.N)
        for i, val in fixed.items():
            u[i] = val
        rhs = F[free] - K[np.ix_(free, list(fixed))] @ u[list(fixed)]
        u[free] = np.linalg.solve(K[np.ix_(free, free)], rhs)
        R = K @ u - F
        return {"u": u, "reactions": R, "K": K, "energy": 0.5 * float(u @ K @ u)}

    def _force(self, u=None, asym_bug=False):
        u = self.u if u is None else u
        du = u[self.ej] - u[self.ei]
        fpair = self.k * du
        f = np.zeros(self.N)
        np.add.at(f, self.ei, fpair)
        np.add.at(f, self.ej, -fpair)
        if asym_bug:
            # corrupt the interface bond force: break Newton's third law there
            idx = self.nf  # bond from interface (nf) to nf+1 is element index nf (last FEM nf-1, first PD nf)
            if idx < len(self.k):
                fpair_i = self.k[idx] * (u[self.ej[idx]] - u[self.ei[idx]])
                # subtract correct j contribution and add 1.001x
                f[self.ej[idx]] += 0.001 * fpair_i
        return f

    def run_wave(self, t_end=1.3e-4, v0=1e-5, x0=None, w=0.06, dt=None,
                 asym_bug=False, record_every=5, unidirectional=True):
        c = np.sqrt(self.E / self.rho)
        if dt is None:
            dt = 0.1 * min(self.h_f, self.h_p) / c
        if x0 is None:
            x0 = 0.25 * self.L
        if unidirectional:
            # right-going pulse: u=gauss, v=-c du/dx
            g = np.exp(-0.5 * ((self.x - x0) / w) ** 2)
            self.u = v0 * g
            self.v = c * v0 * ((self.x - x0) / (w * w)) * g
        else:
            self.u = np.zeros(self.N)
            self.v = v0 * np.exp(-0.5 * ((self.x - x0) / w) ** 2)
        self.f_int = self._force(asym_bug=False)
        E0 = self._energy()[0]
        P0 = float(np.dot(self.m, self.v))
        nsteps = int(np.ceil(t_end / dt))
        k0 = 0.5 * float(np.sum(self.m * self.v * self.v))
        u0 = 0.0
        hist = []
        drift_max = 0.0
        for n in range(nsteps):
            dt_step = min(dt, t_end - n * dt)
            a = self.f_int / self.m
            self.v += 0.5 * dt_step * a
            self.u += dt_step * self.v
            self.f_int = self._force(asym_bug=asym_bug)
            self.v += 0.5 * dt_step * (self.f_int / self.m)
            if asym_bug:
                pass
            if n % record_every == 0:
                Etot, Eleft, Eright, U = self._energy()
                drift = (Etot - E0) / max(E0, 1e-30)
                drift_max = max(drift_max, abs(drift))
                hist.append({"step": n, "t": (n + 1) * dt_step, "E": Etot,
                             "E_left": Eleft, "E_right": Eright, "U": U})
        Etot, Eleft, Eright, U = self._energy()
        P1 = float(np.dot(self.m, self.v))
        return {"N": self.N, "dof": self.N, "dt": dt, "steps": nsteps,
                "E0": E0, "E_final": Etot, "E_left_final": Eleft,
                "E_right_final": Eright, "T_fraction": Eright / E0,
                "R_fraction": Eleft / E0,
                "energy_drift_rel": abs(Etot - E0) / E0,
                "max_energy_drift_rel": drift_max,
                "momentum_initial": P0, "momentum_final": P1,
                "momentum_abs_change": abs(P1 - P0),
                "history": hist}

    def _energy(self):
        f_int = self._force()
        K = 0.5 * float(np.sum(self.m * self.v * self.v))
        du = self.u[self.ej] - self.u[self.ei]
        U_el = 0.5 * self.k * du * du
        U = float(np.sum(U_el))
        # partition energy: nodes left of interface (strictly x<mid) plus half interface,
        # right of interface plus half interface; element energy by side (FEM vs PD)
        mid = 0.5 * self.L
        mask_left_nodes = self.x < mid - 1e-12
        mask_right_nodes = self.x > mid + 1e-12
        iface = np.isclose(self.x, mid, atol=1e-12)
        k_left = 0.5 * float(np.sum((self.m[mask_left_nodes]) * self.v[mask_left_nodes] ** 2))
        k_right = 0.5 * float(np.sum((self.m[mask_right_nodes]) * self.v[mask_right_nodes] ** 2))
        if np.any(iface):
            # split by half-cell mass contributions: use mass parts
            # interface mass = 0.5 rho A h_f + 0.5 rho A h_p
            m_f = 0.5 * self.rho * self.A * self.h_f
            m_p = 0.5 * self.rho * self.A * self.h_p
            tot = m_f + m_p
            k_left += 0.5 * m_f * float(np.sum(self.v[iface] ** 2))
            k_right += 0.5 * m_p * float(np.sum(self.v[iface] ** 2))
        U_left = float(np.sum(U_el[self.side == 0]))
        U_right = float(np.sum(U_el[self.side == 1]))
        Eleft = k_left + U_left
        Eright = k_right + U_right
        return K + U, Eleft, Eright, U


class FinePD1D:
    """All-PD 1D chain oracle with uniform spacing h."""
    def __init__(self, E=30e9, rho=2500.0, A=1e-4, L=1.2, h=0.02):
        self.E, self.rho, self.A, self.L, self.h = E, rho, A, L, h
        n = int(round(L / h))
        self.n = n
        self.x = np.linspace(0, n * h, n + 1)
        self.N = n + 1
        self.m = np.full(self.N, rho * A * h)
        self.m[0] = 0.5 * rho * A * h
        self.m[-1] = 0.5 * rho * A * h
        self.k = np.full(n, E * A / h)
        self.ei = np.arange(n)
        self.ej = np.arange(1, n + 1)
        self.x_mid = 0.5 * (self.x[self.ei] + self.x[self.ej])
        self.u = np.zeros(self.N)
        self.v = np.zeros(self.N)

    def _force(self):
        du = self.u[self.ej] - self.u[self.ei]
        fp = self.k * du
        f = np.zeros(self.N)
        np.add.at(f, self.ei, fp)
        np.add.at(f, self.ej, -fp)
        return f

    def _energy(self):
        K = 0.5 * float(np.sum(self.m * self.v ** 2))
        du = self.u[self.ej] - self.u[self.ei]
        Ue = 0.5 * self.k * du * du
        U = float(np.sum(Ue))
        mid = 0.5 * self.L
        mask_l = self.x < mid - 1e-12
        mask_r = self.x > mid + 1e-12
        iface = np.isclose(self.x, mid, atol=1e-12)
        k_left = 0.5 * float(np.sum(self.m[mask_l] * self.v[mask_l] ** 2))
        k_right = 0.5 * float(np.sum(self.m[mask_r] * self.v[mask_r] ** 2))
        if np.any(iface):
            mm = self.m[iface]
            k_left += 0.25 * float(np.sum(mm * self.v[iface] ** 2))
            k_right += 0.25 * float(np.sum(mm * self.v[iface] ** 2))
        U_left = float(np.sum(Ue[self.x_mid < mid]))
        U_right = float(np.sum(Ue[self.x_mid > mid]))
        return K + U, k_left + U_left, k_right + U_right, U

    def run_wave(self, t_end=1.3e-4, v0=1e-5, x0=None, w=0.06, dt=None,
                 unidirectional=True):
        c = np.sqrt(self.E / self.rho)
        if dt is None:
            dt = 0.1 * self.h / c
        if x0 is None:
            x0 = 0.25 * self.L
        if unidirectional:
            g = np.exp(-0.5 * ((self.x - x0) / w) ** 2)
            self.u = v0 * g
            self.v = c * v0 * ((self.x - x0) / (w * w)) * g
        else:
            self.u = np.zeros(self.N)
            self.v = v0 * np.exp(-0.5 * (self.x - x0) ** 2 / (w * w))
        f = self._force()
        E0 = self._energy()[0]
        P0 = float(np.dot(self.m, self.v))
        nsteps = int(np.ceil(t_end / dt))
        for n in range(nsteps):
            dt_step = min(dt, t_end - n * dt)
            a = f / self.m
            self.v += 0.5 * dt_step * a
            self.u += dt_step * self.v
            f = self._force()
            self.v += 0.5 * dt_step * (f / self.m)
        Etot, El, Er, U = self._energy()
        P1 = float(np.dot(self.m, self.v))
        return {"N": self.N, "dof": self.N, "dt": dt, "steps": nsteps,
                "E0": E0, "E_final": Etot, "E_left_final": El, "E_right_final": Er,
                "T_fraction": Er / E0, "R_fraction": El / E0,
                "energy_drift_rel": abs(Etot - E0) / E0,
                "momentum_abs_change": abs(P1 - P0),
                "total_mass": float(np.sum(self.m)), "interface_mass": float(self.m[int(round(self.L / 2 / self.h))]),
                "static_stiffness": None}
