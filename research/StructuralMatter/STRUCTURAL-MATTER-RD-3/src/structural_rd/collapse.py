"""RD-3 Gate D: 2D dynamic truss collapse under gravity with ground contact.
Supports: node pin (ux,uy=0), roller_y (uy=0). Bars: elastic-brittle axial
springs (EA/L, strength=area*sigma_u). Explicit velocity-Verlet; gravity PE,
contact restitution e, fracture energy of broken bars, support reactions.
Not a scripted collapse: failure follows from equilibrium/mechanism + gravity.
"""
from __future__ import annotations

import numpy as np
from . import fem


class DynamicTruss:
    def __init__(self, rho=2500.0, g=9.81, ground_y=-2.0, restitution=0.2,
                 sigma_u=200e6):
        nodes, elements, bottom, top = fem.build_bridge()
        self.X = np.asarray(nodes, float).copy()
        self.N = len(self.X)
        self.elements = elements  # includes i,j,EA,area,strength 1e12 default
        self.bottom = bottom
        self.top = top
        self.rho = rho
        self.g = g
        self.ground_y = ground_y
        self.e = restitution
        self.sigma_u = sigma_u
        # masses: half of bar mass (rho*area*L) to each end
        m = np.zeros(self.N)
        for el in elements:
            i, j = el["i"], el["j"]
            L = np.linalg.norm(self.X[j] - self.X[i])
            bm = rho * el["area"] * L
            m[i] += 0.5 * bm
            m[j] += 0.5 * bm
        self.m = m
        self.bi = np.array([el["i"] for el in elements], dtype=int)
        self.bj = np.array([el["j"] for el in elements], dtype=int)
        self.L0 = np.linalg.norm(self.X[self.bj] - self.X[self.bi], axis=1)
        self.k = np.array([el["EA"] / L for el, L in zip(elements, self.L0)])
        self.Fmax = np.array([el["area"] * sigma_u for el in elements])
        self.alive = np.ones(len(elements), dtype=bool)
        self.y = self.X.copy()
        self.v = np.zeros_like(self.X)
        self.f_int = np.zeros_like(self.X)
        self.E_frac = 0.0
        self.E_contact = 0.0
        self.contact_count = 0
        self.broken = []

    def set_supports(self, supports):
        """supports: dict node -> 'pin'|'roller_y'"""
        self.fixed_dofs = []
        for n, kind in supports.items():
            if kind == "pin":
                self.fixed_dofs += [2 * int(n), 2 * int(n) + 1]
            elif kind == "roller_y":
                self.fixed_dofs += [2 * int(n) + 1]
            elif kind == "roller_x":
                self.fixed_dofs += [2 * int(n)]
        self.fixed_dofs = sorted(set(self.fixed_dofs))

    def _forces(self, allow_break=True):
        r = self.y[self.bj] - self.y[self.bi]
        L = np.linalg.norm(r, axis=1)
        Ls = np.maximum(L, 1e-30)
        n = r / Ls[:, None]
        dl = L - self.L0
        F = np.where(self.alive, self.k * dl, 0.0)
        # breakage if force magnitude exceeds limit (tension or compression)
        if allow_break:
            brk = self.alive & (np.abs(F) > self.Fmax)
            if np.any(brk):
                U_b = 0.5 * self.k[brk] * dl[brk] ** 2
                self.E_frac += float(np.sum(U_b))
                self.alive[brk] = False
                for idx in np.nonzero(brk)[0]:
                    self.broken.append(int(idx))
                F = np.where(self.alive, self.k * dl, 0.0)
        fpair = F[:, None] * n
        f = np.zeros_like(self.y)
        np.add.at(f, self.bi, fpair)   # tension pulls bi toward bj (+n)
        np.add.at(f, self.bj, -fpair)
        # gravity
        f[:, 1] -= self.m * self.g
        U = float(np.sum(0.5 * self.k[self.alive] * dl[self.alive] ** 2))
        return f, U

    def run(self, supports, t_end=2.0, dt=1e-4, log_every=100, record=True):
        self.set_supports(supports)
        f, U = self._forces(allow_break=True)
        K = 0.5 * float(np.sum(self.m[:, None] * self.v * self.v))
        PE = float(np.sum(self.m * self.g * self.y[:, 1]))
        E0 = K + U + PE
        n_steps = int(np.ceil(t_end / dt))
        hist = []
        max_pen = 0.0
        max_drop = 0.0
        contact_times = []
        reactions_log = []
        for step in range(1, n_steps + 1):
            # state update (bar breakage) at current positions BEFORE half kick
            f, U = self._forces(allow_break=True)
            # half kick
            a = f / self.m[:, None]
            self.v += 0.5 * dt * a
            # zero fixed dofs
            for d in self.fixed_dofs:
                self.v[d // 2, d % 2] = 0.0
            # drift
            self.y += self.v * dt
            # recompute force at new positions (no state update mid-step)
            f_new, U = self._forces(allow_break=False)
            # second half kick (constraints zero after)
            self.v += 0.5 * dt * (f_new / self.m[:, None])
            for d in self.fixed_dofs:
                self.v[d // 2, d % 2] = 0.0
            f = f_new
            # floor contact AFTER the complete conservative Verlet step so that
            # the impulse energy accounting is not corrupted by half-kick asymmetry
            below = self.y[:, 1] < self.ground_y
            if np.any(below):
                U_before_clamp = U
                pen = self.ground_y - self.y[below, 1]
                max_pen = max(max_pen, float(np.max(pen)))
                ke_loss_total = 0.0
                delta_pe = 0.0
                for n in np.nonzero(below)[0]:
                    y_pen = self.ground_y - self.y[n, 1]
                    self.y[n, 1] = self.ground_y
                    delta_pe += self.m[n] * self.g * y_pen
                    if self.v[n, 1] < 0.0:
                        vy = self.v[n, 1]
                        ke = 0.5 * self.m[n] * vy * vy
                        e_eff = self.e if abs(vy) > 2.0 * self.g * dt else 0.0
                        self.v[n, 1] = -e_eff * vy
                        if e_eff == 0.0:
                            self.v[n, 1] = 0.0
                        ke_loss_total += ke * (1.0 - e_eff * e_eff)
                        self.contact_count += 1
                        if len(contact_times) < 500:
                            contact_times.append(step * dt)
                # potential change due to position clamp (bar elastic + gravity):
                f_after, U_after_clamp = self._forces(allow_break=False)
                f = f_after
                U = U_after_clamp
                self.E_contact += ke_loss_total - (U_after_clamp - U_before_clamp) - delta_pe
            if step % log_every == 0 or step == n_steps:
                K = 0.5 * float(np.sum(self.m[:, None] * self.v * self.v))
                PE = float(np.sum(self.m * self.g * self.y[:, 1]))
                drop = float(np.mean(self.y[:, 1] - self.X[:, 1]))
                max_drop = max(max_drop, -drop)
                # reactions: at fixed dofs, support force = -(f_int + gravity + contact)
                # using current total applied force f; contact impulses not stored in f;
                # for stable cases contact none; approximate reaction from f before contact.
                react = np.zeros(2)
                for d in self.fixed_dofs:
                    n = d // 2
                    if d % 2 == 1:
                        react[1] += -f[n, 1]
                    else:
                        react[0] += -f[n, 0]
                if record and len(hist) < 400:
                    hist.append({"t": step * dt, "K": K, "U": U, "PE": PE,
                                 "E_frac": self.E_frac, "E_contact": self.E_contact,
                                 "drop": drop, "contacts": self.contact_count,
                                 "reaction_x": float(react[0]),
                                 "reaction_y": float(react[1])})
                if record:
                    reactions_log.append(react.copy())
        K = 0.5 * float(np.sum(self.m[:, None] * self.v * self.v))
        PE = float(np.sum(self.m * self.g * self.y[:, 1]))
        drift = E0 - (K + U + PE) - self.E_contact - self.E_frac
        n_tail = max(1, len(reactions_log) // 5)
        if reactions_log:
            tail = np.asarray(reactions_log[-n_tail:])
            mean_react = tail.mean(axis=0)
        else:
            mean_react = np.zeros(2)
        return {"supports": supports, "dt": dt, "steps": n_steps,
                "mean_reaction_tail": mean_react.tolist(),
                "E0": E0, "final_K": K, "final_U": U, "final_PE": PE,
                "E_frac": self.E_frac, "E_contact": self.E_contact,
                "drift": drift, "drift_rel": drift / max(abs(E0), 1e-30),
                "contact_count": self.contact_count,
                "first_contact_time": contact_times[0] if contact_times else None,
                "max_penetration": max_pen, "max_drop": max_drop,
                "broken_bars": len(self.broken),
                "final_reaction": reactions_log[-1].tolist() if reactions_log else None,
                "total_weight": float(np.sum(self.m * self.g)),
                "n_nodes": self.N, "n_bars": len(self.elements),
                "total_mass": float(np.sum(self.m)),
                "history": hist}


def support_scenarios():
    nodes, elements, bottom, top = fem.build_bridge()
    # initial 3 supports: pin left bottom, middle roller, right roller
    three = {bottom[0]: "pin", bottom[2]: "roller_y", bottom[4]: "roller_y"}
    neg = {bottom[0]: "pin", bottom[4]: "roller_y"}  # remove middle support -> stable simply supported
    two = {bottom[0]: "pin", bottom[4]: "roller_y"}
    collapse = {bottom[0]: "pin"}  # remove right roller -> rotation mechanism about pin
    return {"three": three, "negative_after_middle_removal": neg,
            "collapse_after_right_removal": collapse}
