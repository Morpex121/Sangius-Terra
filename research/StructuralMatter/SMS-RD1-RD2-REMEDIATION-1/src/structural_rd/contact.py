"""Candidate C (companion): 2D rigid disk contact with restitution, friction,
swept TOI and explicit momentum/energy/angular-momentum ledger. SI units.

This is a contact/oracle prototype, not a structural solver.
"""
from __future__ import annotations

import numpy as np


def kinetic(m, v, I, w):
    return 0.5 * m * float(np.dot(v, v)) + 0.5 * I * w * w


def headon_analytic(m1, m2, v1, v2, e):
    """1D (x-axis) two-body restitution formulas."""
    p = m1 * v1 + m2 * v2
    mu = m1 * m2 / (m1 + m2)
    vrel = v1 - v2
    v1p = (p + m2 * e * (v2 - v1)) / (m1 + m2)
    # impulse form: v1' = v1 - (1+e) mu (v1-v2)/m1
    v1p = v1 - (1.0 + e) * mu * vrel / m1
    v2p = v2 + (1.0 + e) * mu * vrel / m2
    ke0 = 0.5 * m1 * v1 ** 2 + 0.5 * m2 * v2 ** 2
    ke1 = 0.5 * m1 * v1p ** 2 + 0.5 * m2 * v2p ** 2
    return {"v1": v1p, "v2": v2p, "p": p, "mu": mu,
            "vrel_before": vrel, "vrel_after": v1p - v2p,
            "KE0": ke0, "KE1": ke1, "dKE": ke1 - ke0,
            "dissipated": -(ke1 - ke0)}


def _rot(w, r):
    return np.array([-w * r[1], w * r[0]])


def resolve_disk_contact(b1, b2, n, e, mu=0.0):
    """Impulse resolution for two 2D disks. b: dict with m, r, I, p, v, w.
    n points from b1 to b2. Returns (Jn, Jt, dKE) and mutates bodies."""
    n = np.asarray(n, float)
    n = n / np.linalg.norm(n)
    t = np.array([-n[1], n[0]])
    # contact point
    r1 = b1["r"] * n
    r2 = -b2["r"] * n
    vr = (b2["v"] + _rot(b2["w"], r2)) - (b1["v"] + _rot(b1["w"], r1))
    vn = float(np.dot(vr, n))
    if vn > 0:
        return 0.0, 0.0, 0.0
    ke0 = kinetic(b1["m"], b1["v"], b1["I"], b1["w"]) + kinetic(b2["m"], b2["v"], b2["I"], b2["w"])
    inv_mass_n = 1.0 / b1["m"] + 1.0 / b2["m"]
    r1xn = r1[0] * n[1] - r1[1] * n[0]
    r2xn = r2[0] * n[1] - r2[1] * n[0]
    denom_n = inv_mass_n + r1xn * r1xn / b1["I"] + r2xn * r2xn / b2["I"]
    Jn = -(1.0 + e) * vn / denom_n
    # apply normal impulse
    b1["v"] = b1["v"] - (Jn / b1["m"]) * n
    b2["v"] = b2["v"] + (Jn / b2["m"]) * n
    b1["w"] += (r1[0] * (-Jn * n[1]) - r1[1] * (-Jn * n[0])) / b1["I"]
    b2["w"] += (r2[0] * (Jn * n[1]) - r2[1] * (Jn * n[0])) / b2["I"]
    Jt = 0.0
    if mu > 0:
        vr2 = (b2["v"] + _rot(b2["w"], r2)) - (b1["v"] + _rot(b1["w"], r1))
        vt = float(np.dot(vr2, t))
        r1xt = r1[0] * t[1] - r1[1] * t[0]
        r2xt = r2[0] * t[1] - r2[1] * t[0]
        denom_t = inv_mass_n + r1xt * r1xt / b1["I"] + r2xt * r2xt / b2["I"]
        Jt = -vt / denom_t
        Jt = float(np.clip(Jt, -mu * Jn, mu * Jn))
        b1["v"] = b1["v"] - (Jt / b1["m"]) * t
        b2["v"] = b2["v"] + (Jt / b2["m"]) * t
        b1["w"] += (r1[0] * (-Jt * t[1]) - r1[1] * (-Jt * t[0])) / b1["I"]
        b2["w"] += (r2[0] * (Jt * t[1]) - r2[1] * (Jt * t[0])) / b2["I"]
    ke1 = kinetic(b1["m"], b1["v"], b1["I"], b1["w"]) + kinetic(b2["m"], b2["v"], b2["I"], b2["w"])
    return float(Jn), float(Jt), ke1 - ke0


def make_disk(m, r, p, v=(0.0, 0.0), w=0.0):
    I = 0.5 * m * r * r
    return {"m": float(m), "r": float(r), "I": I,
            "p": np.asarray(p, float).copy(), "v": np.asarray(v, float).copy(), "w": float(w)}


def simulate_headon(m1=2.0, m2=1.0, r1=0.1, r2=0.1, v1=5.0, v2=-3.0, e=0.8):
    b1 = make_disk(m1, r1, [-1.0, 0.0], [v1, 0.0])
    b2 = make_disk(m2, r2, [1.0, 0.0], [v2, 0.0])
    # swept TOI: |(p2 + v2 t) - (p1 + v1 t)| = r1+r2 (1D y=0)
    dp = b2["p"][0] - b1["p"][0]
    dv = b2["v"][0] - b1["v"][0]
    R = r1 + r2
    # solve dp + dv t = R (approach from left: dp > R)
    t_toi = (dp - R) / (-dv)
    # advance to TOI
    b1["p"] = b1["p"] + b1["v"] * t_toi
    b2["p"] = b2["p"] + b2["v"] * t_toi
    p0 = m1 * b1["v"] + m2 * b2["v"]
    Jn, Jt, dKE = resolve_disk_contact(b1, b2, [1.0, 0.0], e, mu=0.0)
    p1 = m1 * b1["v"] + m2 * b2["v"]
    an = headon_analytic(m1, m2, v1, v2, e)
    return {"t_toi": float(t_toi), "b1": b1, "b2": b2, "Jn": Jn,
            "momentum_before": p0.tolist(), "momentum_after": p1.tolist(),
            "dKE_measured": float(dKE), "analytic": an,
            "vrel_ratio": float((b1["v"][0] - b2["v"][0]) / (v1 - v2))}


def simulate_falling_ball(r=0.05, m=1.0, h=1.0, e=0.6, g=9.81, dt=1.0 / 240.0,
                          t_end=3.0, x0=0.0, vx0=0.0, w0=0.0, mu=0.0):
    """Ball above floor y=0; event-driven sub-stepping handles all floor hits
    within a dt (no penetration, supports separation and recontact)."""
    b = make_disk(m, r, [x0, h + r], [vx0, 0.0], w0)
    t = 0.0
    contacts = []
    diss_total = 0.0
    max_pen = 0.0
    E0 = kinetic(b["m"], b["v"], b["I"], b["w"]) + m * g * (b["p"][1] - r)
    resting = False
    v_rest = 2.0 * g * dt

    def resolve_floor(v_in, t_contact):
        nonlocal resting, diss_total
        e_eff = e if abs(v_in) > v_rest else 0.0
        ke_before = kinetic(b["m"], b["v"], b["I"], b["w"])
        Jn = (1.0 + e_eff) * abs(v_in) * b["m"] if abs(v_in) > 1e-15 else 0.0
        b["v"][1] = e_eff * abs(v_in)
        if e_eff == 0.0:
            b["v"][1] = 0.0
            resting = True
        Jt = 0.0
        if mu > 0 and Jn > 0:
            vcx = b["v"][0] + b["w"] * r
            Jt = -vcx / (1.0 / b["m"] + r * r / b["I"])
            Jt = float(np.clip(Jt, -mu * Jn, mu * Jn))
            b["v"][0] += Jt / b["m"]
            b["w"] += (r * Jt) / b["I"]
        ke_after = kinetic(b["m"], b["v"], b["I"], b["w"])
        diss = ke_before - ke_after
        diss_total += diss
        contacts.append({"t": t_contact, "v_before": float(v_in), "v_after": float(b["v"][1]),
                         "Jn": float(Jn), "Jt": float(Jt),
                         "dKE": float(ke_after - ke_before),
                         "x": float(b["p"][0]), "w": float(b["w"])})

    while t < t_end - 1e-15:
        dt_step = min(dt, t_end - t)
        if resting:
            b["p"][1] = r
            b["v"][1] = 0.0
            b["p"][0] += b["v"][0] * dt_step
            t += dt_step
            continue
        tau = dt_step
        elapsed = 0.0
        while tau > 1e-15:
            vy0 = b["v"][1]
            y0 = b["p"][1]
            c0 = y0 - r
            disc = vy0 * vy0 + 2.0 * g * c0
            s_hit = None
            if disc >= -1e-15:
                s_cand = (vy0 + np.sqrt(max(disc, 0.0))) / g
                if -1e-12 <= s_cand <= tau + 1e-15:
                    s_hit = max(0.0, min(s_cand, tau))
            if s_hit is None:
                b["p"][0] += b["v"][0] * tau
                vy_new = b["v"][1] - g * tau
                b["p"][1] += b["v"][1] * tau - 0.5 * g * tau * tau
                b["v"][1] = vy_new
                if b["p"][1] < r - 1e-12:
                    max_pen = max(max_pen, r - b["p"][1])
                elapsed += tau
                tau = 0.0
            else:
                b["p"][0] += b["v"][0] * s_hit
                v_in = b["v"][1] - g * s_hit
                b["p"][1] = r
                b["v"][1] = v_in
                elapsed += s_hit
                tau -= s_hit
                resolve_floor(v_in, t + elapsed)
                if resting:
                    b["p"][1] = r
                    b["v"][1] = 0.0
                    b["p"][0] += b["v"][0] * tau
                    elapsed += tau
                    tau = 0.0
        t += dt_step
    return {"contacts": contacts, "n_contacts": len(contacts), "final": b,
            "dissipated": diss_total, "E0": E0,
            "E_final": kinetic(b["m"], b["v"], b["I"], b["w"]) + m * g * (b["p"][1] - r),
            "max_penetration": max_pen}


def simulate_sliding_disk(m=1.0, r=0.1, vx0=2.0, mu=0.5, g=9.81, dt=1.0 / 2000.0,
                          t_end=1.0):
    """Disk sliding on floor with Coulomb friction; tracks body angular momentum
    and external floor angular impulse; returns energy + spin results."""
    I = 0.5 * m * r * r
    x, y = 0.0, r
    vx, vy = vx0, 0.0
    w = 0.0
    t = 0.0
    L0 = m * (x * vy - y * vx) + I * w
    ext_ang_imp = 0.0
    ext_lin_imp = np.zeros(2)
    diss = 0.0
    comp_diss = 0.0
    while t < t_end:
        # gravity impulse at COM: angular impulse about origin = x * (-m g dt)
        ext_ang_imp -= x * m * g * dt
        vy -= g * dt
        # resting contact solve: normal impulse to stop downward velocity
        if y <= r + 1e-12 and vy < 0:
            Jn = -m * vy  # e=0
            vy = 0.0
            vcx = vx + w * r
            # tangential impulse at contact point (0,-r): Jt along x
            Jt = -vcx / (1.0 / m + r * r / I)
            Jt = float(np.clip(Jt, -mu * Jn, mu * Jn))
            vx_before = vx
            w_before = w
            ke_before = 0.5 * m * vx * vx + 0.5 * I * w * w
            vx += Jt / m
            w += r * Jt / I
            ke_after = 0.5 * m * vx * vx + 0.5 * I * w * w
            diss += ke_before - ke_after
            ext_lin_imp += np.array([Jt, Jn])
            # angular impulse about origin P x J with P=(x,0): x*Jn
            ext_ang_imp += x * Jn
        x += vx * dt
        y = r
        t += dt
    Lf = m * (x * vy - y * vx) + I * w
    return {"x": x, "vx": vx, "w": w, "contact_velocity": vx + w * r,
            "L0": L0, "L_final": Lf, "ext_ang_impulse": ext_ang_imp,
            "L_balance_error": (Lf - L0) - ext_ang_imp,
            "KE_final": 0.5 * m * vx * vx + 0.5 * I * w * w,
            "KE_initial": 0.5 * m * vx0 * vx0, "dissipated": diss,
            "energy_balance_error": (0.5 * m * vx0 * vx0) - (0.5 * m * vx * vx + 0.5 * I * w * w) - diss}


def swept_wall(m=1.0, r=0.01, x0=0.0, v=1000.0, wall_x=1.0, wall_thickness=0.02, dt=1.0 / 60.0):
    """Swept vs naive step for a fast disk hitting a thin wall segment."""
    # wall spans [wall_x, wall_x + wall_thickness]
    # swept: solve x0 + v t = wall_x - r
    t_toi = (wall_x - r - x0) / v
    swept_hit = (0.0 <= t_toi <= dt)
    x_swept = x0 + v * min(t_toi, dt)
    collided_swept = False
    if swept_hit:
        collided_swept = True
        # reflect (e=1) and advance remaining time
        t_rem = dt - t_toi
        x_swept = wall_x - r - v * t_rem
        v_after = -v
    else:
        v_after = v
    # naive: integrate x += v*dt and check overlap at end only
    x_naive = x0 + v * dt
    naive_hit = (x_naive + r >= wall_x) and (x_naive - r <= wall_x + wall_thickness)
    naive_tunneled = (x_naive - r > wall_x + wall_thickness) and (x0 + r < wall_x)
    # check crossing during interval (what a continuous test would see)
    crossing = (x0 + r < wall_x) and (x0 + v * dt + r > wall_x)
    return {"t_toi_analytic": float(t_toi), "swept_hit": bool(swept_hit),
            "swept_collided": collided_swept, "x_swept_end": float(x_swept),
            "v_after": float(v_after), "x_naive_end": float(x_naive),
            "naive_collided": bool(naive_hit), "naive_tunneled": bool(naive_tunneled),
            "crossing_in_interval": bool(crossing)}


def impulse_energy_identity(seed: int = 20261219, n: int = 50):
    rng = np.random.default_rng(seed)
    max_err = 0.0
    max_err_zero = 0.0
    for _ in range(n):
        m = float(rng.uniform(0.1, 10.0))
        v = rng.normal(0.0, 5.0, 2)
        dv = rng.normal(0.0, 3.0, 2)
        lhs = 0.5 * m * (np.dot(v + dv, v + dv) - np.dot(v, v))
        rhs = m * np.dot(v, dv) + 0.5 * m * np.dot(dv, dv)
        max_err = max(max_err, abs(lhs - rhs) / max(abs(rhs), 1e-30))
    # counter-propagating impulse and zero speed
    v0 = np.array([0.0, 0.0])
    lhs0 = 0.5 * 2.0 * (np.dot(v0 + np.array([0.5, -0.5]), v0 + np.array([0.5, -0.5])) - 0.0)
    rhs0 = 2.0 * np.dot(v0, np.array([0.5, -0.5])) + 0.5 * 2.0 * np.dot([0.5, -0.5], [0.5, -0.5])
    max_err_zero = abs(lhs0 - rhs0) / max(abs(rhs0), 1e-30)
    return {"max_rel_err": max_err, "zero_speed_rel_err": max_err_zero, "n": n}
