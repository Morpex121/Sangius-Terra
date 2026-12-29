"""CHARACTER-PHYSICS-RD-1 offline reference models (SI units, stdlib only).

This module is an ORIGINAL reduced-order model written for this R&D package.
It is not production code and does not import or copy external game code.
All physics state is binary64 Python float in SI units (m, kg, s, rad, N, N*s, J).
"""

from __future__ import annotations

import math
import random
import time
import tracemalloc
from typing import Callable, Iterable, Sequence

G0 = 9.81
SEED = 20261224


def is_finite_number(x: float) -> bool:
    return isinstance(x, (int, float)) and math.isfinite(float(x))


def all_finite(values: Iterable[float]) -> bool:
    return all(is_finite_number(v) for v in values)


# ---------------------------------------------------------------------------
# S1: simple pendulum (RK4)
# ---------------------------------------------------------------------------
def pendulum_rhs(theta: float, omega: float, length: float, g: float = G0) -> tuple[float, float]:
    return omega, -(g / length) * math.sin(theta)


def rk4_step(f: Callable[[Sequence[float]], Sequence[float]], y: Sequence[float], dt: float) -> tuple[float, ...]:
    k1 = f(y)
    y2 = tuple(y[i] + 0.5 * dt * k1[i] for i in range(len(y)))
    k2 = f(y2)
    y3 = tuple(y[i] + 0.5 * dt * k2[i] for i in range(len(y)))
    k3 = f(y3)
    y4 = tuple(y[i] + dt * k3[i] for i in range(len(y)))
    k4 = f(y4)
    return tuple(y[i] + (dt / 6.0) * (k1[i] + 2.0 * k2[i] + 2.0 * k3[i] + k4[i]) for i in range(len(y)))


def pendulum_energy(theta: float, omega: float, m: float, length: float, g: float = G0) -> float:
    return 0.5 * m * (length * omega) ** 2 - m * g * length * math.cos(theta)


def simulate_pendulum(theta0: float, omega0: float, length: float, m: float, dt: float, duration: float, g: float = G0):
    f = lambda y: pendulum_rhs(y[0], y[1], length, g)
    y = (theta0, omega0)
    steps = int(round(duration / dt))
    traj = [(0.0, y[0], y[1])]
    for i in range(steps):
        y = rk4_step(f, y, dt)
        traj.append(((i + 1) * dt, y[0], y[1]))
    return traj


# ---------------------------------------------------------------------------
# S2: double pendulum (two independent RHS formulations) + limb statics/IK
# ---------------------------------------------------------------------------
def double_pendulum_rhs_closed(y: Sequence[float], m1: float, m2: float, l1: float, l2: float, g: float = G0):
    """Closed-form planar double pendulum with angles from downward vertical."""
    t1, w1, t2, w2 = y
    d = t1 - t2
    den = 2.0 * m1 + m2 - m2 * math.cos(2.0 * d)
    a1 = (
        -g * (2.0 * m1 + m2) * math.sin(t1)
        - m2 * g * math.sin(t1 - 2.0 * t2)
        - 2.0 * math.sin(d) * m2 * (w2 * w2 * l2 + w1 * w1 * l1 * math.cos(d))
    ) / (l1 * den)
    a2 = (
        2.0 * math.sin(d)
        * (w1 * w1 * l1 * (m1 + m2) + g * (m1 + m2) * math.cos(t1) + w2 * w2 * l2 * m2 * math.cos(d))
    ) / (l2 * den)
    return (w1, a1, w2, a2)


def double_pendulum_rhs_lagrangian(y: Sequence[float], m1: float, m2: float, l1: float, l2: float, g: float = G0):
    """Independent formulation: build M(q) and solve 2x2 via Cramer's rule."""
    t1, w1, t2, w2 = y
    d = t1 - t2
    c = math.cos(d)
    s = math.sin(d)
    M11 = (m1 + m2) * l1 * l1
    M12 = m2 * l1 * l2 * c
    M22 = m2 * l2 * l2
    rhs1 = -m2 * l1 * l2 * s * w2 * w2 - (m1 + m2) * g * l1 * math.sin(t1)
    rhs2 = m2 * l1 * l2 * s * w1 * w1 - m2 * g * l2 * math.sin(t2)
    det = M11 * M22 - M12 * M12
    a1 = (rhs1 * M22 - M12 * rhs2) / det
    a2 = (M11 * rhs2 - M12 * rhs1) / det
    return (w1, a1, w2, a2)


def double_pendulum_energy(y: Sequence[float], m1: float, m2: float, l1: float, l2: float, g: float = G0) -> float:
    t1, w1, t2, w2 = y
    T = 0.5 * (m1 + m2) * l1 * l1 * w1 * w1 + 0.5 * m2 * l2 * l2 * w2 * w2 + m2 * l1 * l2 * w1 * w2 * math.cos(t1 - t2)
    V = -(m1 + m2) * g * l1 * math.cos(t1) - m2 * g * l2 * math.cos(t2)
    return T + V


def double_pendulum_tip(y: Sequence[float], l1: float, l2: float) -> tuple[float, float]:
    t1, _, t2, _ = y
    return (l1 * math.sin(t1) + l2 * math.sin(t2), -l1 * math.cos(t1) - l2 * math.cos(t2))


def simulate_double(rhs: Callable, y0: Sequence[float], params: dict, dt: float, duration: float):
    f = lambda yy: rhs(yy, **params)
    y = tuple(y0)
    steps = int(round(duration / dt))
    traj = [y]
    for _ in range(steps):
        y = rk4_step(f, y, dt)
        traj.append(y)
    return traj


def static_limb_torques(theta1: float, theta2: float, m1: float, m2: float, l1: float, l2: float, g: float = G0):
    """Lumped planar 2-link limb, angles from +x axis, gravity (0,-g).

    Potential V = (m1+m2)*g*l1*sin(theta1) + m2*g*l2*sin(theta2).
    Static holding torque equals dV/dtheta (positive generalized torque).
    """
    tau1 = (m1 + m2) * g * l1 * math.cos(theta1)
    tau2 = m2 * g * l2 * math.cos(theta2)
    return tau1, tau2


def simulate_static_limb(theta1_des: float, theta2_des: float, m1: float, m2: float, l1: float, l2: float,
                         dt: float = 1.0 / 240.0, duration: float = 2.0, g: float = G0,
                         initial_offset: tuple[float, float] = (0.0, 0.0)):
    """Gravity-compensated PD hold; lumped point masses at link ends, joint inertias from links.

    Generalized inertia (point masses at elbow and hand, links massless):
      M11 = (m1+m2) l1^2 ; M12 = m2 l1 l2 cos(t1-t2) ; M22 = m2 l2^2
    Coriolis/centrifugal terms included; gravity torque included; PD holds target.
    initial_offset lets the caller start away from target (transient rejection test).
    """
    t1, t2 = theta1_des + initial_offset[0], theta2_des + initial_offset[1]
    w1, w2 = 0.0, 0.0
    M11 = (m1 + m2) * l1 * l1
    M12_base = m2 * l1 * l2
    M22 = m2 * l2 * l2
    Kp1 = 900.0 * M11
    Kd1 = 60.0 * M11
    Kp2 = 900.0 * M22
    Kd2 = 60.0 * M22
    steps = int(round(duration / dt))
    max_angle_err = 0.0
    for _ in range(steps):
        # Coriolis/centrifugal and gravity torques for point masses at l1 (m1) and l2 (m2)
        c = math.cos(t1 - t2)
        s = math.sin(t1 - t2)
        M12 = M12_base * c
        # Equations from L = 0.5*M11*w1^2 + M12*w1*w2 + 0.5*M22*w2^2 - V
        # d/dt(dL/dw1)-dL/dt1 = M11 a1 + M12 a2 + m2 l1 l2 s (w2^2) + (m1+m2) g l1 cos t1
        # d/dt(dL/dw2)-dL/dt2 = M12 a1 + M22 a2 - m2 l1 l2 s (w1^2) + m2 g l2 cos t2
        h1 = m2 * l1 * l2 * s * w2 * w2 + (m1 + m2) * g * l1 * math.cos(t1)
        h2 = -m2 * l1 * l2 * s * w1 * w1 + m2 * g * l2 * math.cos(t2)
        tau1 = (m1 + m2) * g * l1 * math.cos(theta1_des) + Kp1 * (theta1_des - t1) - Kd1 * w1
        tau2 = m2 * g * l2 * math.cos(theta2_des) + Kp2 * (theta2_des - t2) - Kd2 * w2
        r1 = tau1 - h1
        r2 = tau2 - h2
        det = M11 * M22 - M12 * M12
        a1 = (r1 * M22 - M12 * r2) / det
        a2 = (M11 * r2 - M12 * r1) / det
        w1 += a1 * dt
        w2 += a2 * dt
        t1 += w1 * dt
        t2 += w2 * dt
        max_angle_err = max(max_angle_err, abs(t1 - theta1_des), abs(t2 - theta2_des))
    tau1_final = (m1 + m2) * g * l1 * math.cos(theta1_des) + Kp1 * (theta1_des - t1) - Kd1 * w1
    tau2_final = m2 * g * l2 * math.cos(theta2_des) + Kp2 * (theta2_des - t2) - Kd2 * w2
    return {"theta1": t1, "theta2": t2, "omega1": w1, "omega2": w2,
            "max_angle_error": max_angle_err, "tau1_final": tau1_final, "tau2_final": tau2_final}


def analytic_ik_2link(x: float, y: float, l1: float, l2: float, elbow_sign: float = 1.0):
    """Law-of-cosines IK for planar 2-link; returns dict with reachable/clamped/singular."""
    r = math.hypot(x, y)
    r_min = abs(l1 - l2)
    r_max = l1 + l2
    eps = 1e-12
    singular = (abs(r - r_min) < 1e-9) or (abs(r - r_max) < 1e-9)
    reachable = (r_min - eps <= r <= r_max + eps)
    if r < eps:
        # fully collapsed target; define deterministic pose
        return {"reachable": True, "clamped": False, "singular": True, "r_eff": 0.0,
                "theta1": 0.0, "theta2": math.pi if l1 >= l2 else -math.pi, "x_eff": 0.0, "y_eff": 0.0}
    if r > r_max:
        r_eff = r_max
        clamped = True
    elif r < r_min:
        r_eff = r_min
        clamped = True
    else:
        r_eff = r
        clamped = False
    cos2 = (r_eff * r_eff - l1 * l1 - l2 * l2) / (2.0 * l1 * l2)
    cos2 = max(-1.0, min(1.0, cos2))
    t2_mag = math.acos(cos2)
    theta2 = elbow_sign * t2_mag
    # wrist position for effective radius, preserving direction of target
    ux, uy = x / r, y / r
    k1 = l1 + l2 * math.cos(theta2)
    k2 = l2 * math.sin(theta2)
    theta1 = math.atan2(uy, ux) - math.atan2(k2, k1)
    x_eff = l1 * math.cos(theta1) + l2 * math.cos(theta1 + theta2)
    y_eff = l1 * math.sin(theta1) + l2 * math.sin(theta1 + theta2)
    return {"reachable": reachable, "clamped": clamped, "singular": singular, "r_eff": r_eff,
            "theta1": theta1, "theta2": theta2, "x_eff": x_eff, "y_eff": y_eff}


# ---------------------------------------------------------------------------
# S3: 1-DOF PD stability
# ---------------------------------------------------------------------------
def simulate_pd_joint(theta0: float, theta_target: float, J: float, Kp: float, Kd: float, dt: float,
                      duration: float, tau_max: float | None = None, clamp_limit: float | None = None,
                      gravity_torque: float = 0.0) -> dict:
    theta = theta0
    omega = 0.0
    steps = int(round(duration / dt))
    max_abs_theta = abs(theta)
    limit_impulse = 0.0
    diverged = False
    for _ in range(steps):
        tau = Kp * (theta_target - theta) - Kd * omega + gravity_torque
        if tau_max is not None:
            tau = max(-tau_max, min(tau_max, tau))
        alpha = tau / J
        omega += alpha * dt
        theta += omega * dt
        if clamp_limit is not None and theta > clamp_limit:
            theta = clamp_limit
            if omega > 0.0:
                # stop outward angular momentum; record constraint impulse magnitude * dt
                limit_impulse += J * abs(omega)
                omega = 0.0
        if not all_finite((theta, omega)) or abs(theta) > 1e6 or abs(omega) > 1e6:
            diverged = True
            break
        max_abs_theta = max(max_abs_theta, abs(theta))
    return {"theta": theta, "omega": omega, "max_abs_theta": max_abs_theta,
            "final_abs_theta": abs(theta), "diverged": diverged, "limit_impulse": limit_impulse}


# ---------------------------------------------------------------------------
# S4: impacts and rigid-body impulse ledger
# ---------------------------------------------------------------------------
def collision_1d(m1: float, m2: float, v1: float, v2: float, e: float):
    p_before = m1 * v1 + m2 * v2
    ke_before = 0.5 * m1 * v1 * v1 + 0.5 * m2 * v2 * v2
    mu = m1 * m2 / (m1 + m2)
    vrel = v1 - v2
    # impulse on body 1 is -J, body 2 +J
    J = -(1.0 + e) * mu * vrel
    v1_after = v1 + J / m1
    v2_after = v2 - J / m2
    p_after = m1 * v1_after + m2 * v2_after
    ke_after = 0.5 * m1 * v1_after ** 2 + 0.5 * m2 * v2_after ** 2
    ke_loss_analytic = 0.5 * mu * (1.0 - e * e) * vrel * vrel
    return {
        "v1": v1_after, "v2": v2_after, "J": J,
        "momentum_error": abs(p_after - p_before),
        "energy_change": ke_after - ke_before,
        "energy_change_error": abs((ke_after - ke_before) + ke_loss_analytic),
        "ke_loss_analytic": ke_loss_analytic,
        "ke_loss_measured": ke_before - ke_after,
    }


def offcenter_impulse_ledger(m: float, I: float, rx: float, ry: float, Jx: float, Jy: float,
                             vx: float = 0.0, vy: float = 0.0, omega: float = 0.0) -> dict:
    """Planar rigid body impulse at COM offset r; returns momentum/energy ledger errors."""
    px0, py0 = m * vx, m * vy
    # rigid body COM is at origin: angular momentum about origin is spin I*omega only
    L0 = I * omega
    ke0 = 0.5 * m * (vx * vx + vy * vy) + 0.5 * I * omega * omega
    vx1 = vx + Jx / m
    vy1 = vy + Jy / m
    # angular impulse (r x J)_z = rx*Jy - ry*Jx
    omega1 = omega + (rx * Jy - ry * Jx) / I
    px1, py1 = m * vx1, m * vy1
    L1 = I * omega1
    ke1 = 0.5 * m * (vx1 * vx1 + vy1 * vy1) + 0.5 * I * omega1 * omega1
    # analytic delta K for impulse at point with velocity v_p = v + omega x r:
    # dv = J/m, domega = (r x J)/I; dK = v_p . J + 0.5 * (J.J/m + (r x J)^2/I)
    vpx, vpy = vx - omega * ry, vy + omega * rx
    rxj = rx * Jy - ry * Jx
    dke_analytic = vpx * Jx + vpy * Jy + 0.5 * (Jx * Jx + Jy * Jy) / m + 0.5 * (rxj * rxj) / I
    return {
        "linear_momentum_error": math.hypot((px1 - px0) - Jx, (py1 - py0) - Jy),
        "angular_momentum_error": abs((L1 - L0) - rxj),
        "energy_ledger_error": abs((ke1 - ke0) - dke_analytic),
        "dke_measured": ke1 - ke0,
        "dke_analytic": dke_analytic,
    }


# ---------------------------------------------------------------------------
# S5: balance inverted pendulum with ankle torque and contact reaction
# ---------------------------------------------------------------------------
def simulate_balance(m: float, h: float, g: float, Kp: float, Kd: float, tau_max: float,
                     push_impulse: float, dt: float, duration: float, passive: bool = False) -> dict:
    I = m * h * h
    theta = 0.0
    omega = 0.0
    # horizontal COM impulse at COM -> angular impulse h*J
    omega += (h * push_impulse) / I
    steps = int(round(duration / dt))
    max_abs_theta = 0.0
    max_excursion = 0.0
    min_N = float("inf")
    max_friction_ratio = 0.0
    for _ in range(steps):
        tau = 0.0 if passive else max(-tau_max, min(tau_max, -Kp * theta - Kd * omega))
        alpha = (m * g * h * math.sin(theta) + tau) / I
        # contact reactions at this instant (before integration)
        ax = h * (alpha * math.cos(theta) - omega * omega * math.sin(theta))
        ay = h * (-alpha * math.sin(theta) - omega * omega * math.cos(theta))
        N = m * (g + ay)
        Fx = m * ax
        min_N = min(min_N, N)
        if N > 1e-9:
            max_friction_ratio = max(max_friction_ratio, abs(Fx) / N)
        else:
            max_friction_ratio = float("inf")
        omega += alpha * dt
        theta += omega * dt
        if not all_finite((theta, omega)):
            break
        max_abs_theta = max(max_abs_theta, abs(theta))
        max_excursion = max(max_excursion, abs(h * math.sin(theta)))
    return {
        "theta": theta, "omega": omega, "max_abs_theta": max_abs_theta,
        "com_excursion": max_excursion, "min_N": min_N, "max_friction_ratio": max_friction_ratio,
        "final_abs_theta": abs(theta),
    }


# ---------------------------------------------------------------------------
# S6: animation <-> physics transition
# ---------------------------------------------------------------------------
def clip_x(t: float, A: float = 0.3, f: float = 1.0) -> float:
    return A * math.sin(2.0 * math.pi * f * t)


def clip_v(t: float, A: float = 0.3, f: float = 1.0) -> float:
    return A * 2.0 * math.pi * f * math.cos(2.0 * math.pi * f * t)


def transition_handoff(m: float, t_s: float, dt: float, horizon: float, naive_zero: bool = False,
                       pose_capture_offset: float = 0.0) -> dict:
    # clip state at the switch (captured before enabling physics)
    clip_px = clip_x(t_s)
    clip_pv = clip_v(t_s)
    # correct handoff copies clip pose+velocity; mutations zero velocity or offset pose
    x0 = clip_px + pose_capture_offset
    v0 = 0.0 if naive_zero else clip_pv
    p_initial = m * v0
    p_expected = m * clip_pv
    steps = int(round(horizon / dt))
    x = x0
    for _ in range(steps):
        x += v0 * dt
    return {
        "velocity_jump": abs(v0 - clip_pv),
        "position_jump": abs(x0 - clip_px),
        "initial_momentum_error": abs(p_initial - p_expected),
        "naive_velocity_jump": abs(0.0 - clip_pv),
        "mutation_position_jump_detected": abs(x0 - clip_px) > 1e-6,
        "final_x": x,
    }


def reverse_transition_handoff(m: float, x_phys: float, v_phys: float, clip_start_x: float,
                               clip_end_x: float, blend_time: float = 0.1, dt: float = 1.0 / 240.0,
                               inject_visual_impulse: float = 0.0,
                               missing_pose_capture: bool = False) -> dict:
    """Authoritative physics body keeps integrating (no applied force) while visual pose blends.

    The visual pose starts from the captured authoritative pose (correct) or from the clip start
    (mutation missing_pose_capture). inject_visual_impulse is an erroneous gameplay impulse during
    visual-only blending; the authoritative momentum change measures whether it was recorded.
    """
    px, vx = x_phys, v_phys
    p_before = m * vx
    steps = max(1, int(round(blend_time / dt)))
    visual = clip_start_x if missing_pose_capture else px
    visual_start_jump = abs(visual - px)
    max_blend_step = 0.0
    prev_visual = visual
    for i in range(steps + 1):
        u = i / steps
        s = u * u * (3.0 - 2.0 * u)
        clip_x_i = clip_start_x + (clip_end_x - clip_start_x) * s
        visual = (1.0 - s) * px + s * clip_x_i
        if i > 0:
            max_blend_step = max(max_blend_step, abs(visual - prev_visual))
        prev_visual = visual
        # authoritative body: unforced physics step; mutation adds an impulse during visual blend
        if inject_visual_impulse != 0.0:
            vx += inject_visual_impulse / m
        px += vx * dt
    p_after = m * vx
    return {
        "visual_position_jump": visual_start_jump,
        "authoritative_momentum_change": abs(p_after - p_before),
        "blend_endpoint_error": abs(visual - clip_end_x),
        "max_visual_step": max_blend_step,
        "mutation_jump_detected": visual_start_jump > 1e-6,
        "mutation_impulse_detected": abs(p_after - p_before) > 1e-6,
    }


# ---------------------------------------------------------------------------
# S7: local gravity, dash / double jump ledgers
# ---------------------------------------------------------------------------
def verlet_uniform_gravity(m: float, g: float, dt: float, duration: float, v0: float = 0.0, y0: float = 0.0):
    y, v = y0, v0
    a = lambda: -g
    steps = int(round(duration / dt))
    e0 = 0.5 * m * v * v + m * g * y
    for _ in range(steps):
        y_new = y + v * dt + 0.5 * a() * dt * dt
        a_new = a()
        v_new = v + 0.5 * (a() + a_new) * dt
        y, v = y_new, v_new
    e1 = 0.5 * m * v * v + m * g * y
    p_change = m * v - m * v0
    p_expected = -m * g * duration
    return {
        "momentum_error": abs(p_change - p_expected),
        "energy_relative_error": abs(e1 - e0) / max(1e-12, abs(e0)),
        "final_y": y, "final_v": v,
    }


def verlet_two_body_gravity(m1: float, m2: float, r0: float, dt: float, duration: float, G: float = 6.67430e-11):
    # circular orbit: v = sqrt(G*(m1+m2)/r0); place along x with opposite velocities
    r1 = [-m2 / (m1 + m2) * r0, 0.0]
    r2 = [m1 / (m1 + m2) * r0, 0.0]
    vrel = math.sqrt(G * (m1 + m2) / r0)
    v1 = [0.0, -m2 / (m1 + m2) * vrel]
    v2 = [0.0, m1 / (m1 + m2) * vrel]
    def accel(rr1, rr2):
        # Newtonian mutual gravity: F1 = G*m1*m2*(r2-r1)/d^3 -> a1 = G*m2*(r2-r1)/d^3
        #                                    a2 = -G*m1*(r2-r1)/d^3
        dx, dy = rr2[0] - rr1[0], rr2[1] - rr1[1]
        d = math.hypot(dx, dy)
        f = G / (d * d * d)
        a1 = [f * m2 * dx, f * m2 * dy]
        a2 = [-f * m1 * dx, -f * m1 * dy]
        return a1, a2
    a1, a2 = accel(r1, r2)
    # diagnostic: relative acceleration magnitude must equal vrel^2 / r0 for the circular orbit
    rel_accel = math.hypot(a2[0] - a1[0], a2[1] - a1[1])
    rel_accel_expected = vrel * vrel / r0
    E0 = (0.5 * m1 * (v1[0] ** 2 + v1[1] ** 2) + 0.5 * m2 * (v2[0] ** 2 + v2[1] ** 2)
          - G * m1 * m2 / math.hypot(r2[0] - r1[0], r2[1] - r1[1]))
    p0 = [m1 * v1[0] + m2 * v2[0], m1 * v1[1] + m2 * v2[1]]
    steps = int(round(duration / dt))
    for _ in range(steps):
        r1n = [r1[0] + v1[0] * dt + 0.5 * a1[0] * dt * dt, r1[1] + v1[1] * dt + 0.5 * a1[1] * dt * dt]
        r2n = [r2[0] + v2[0] * dt + 0.5 * a2[0] * dt * dt, r2[1] + v2[1] * dt + 0.5 * a2[1] * dt * dt]
        a1n, a2n = accel(r1n, r2n)
        v1 = [v1[0] + 0.5 * (a1[0] + a1n[0]) * dt, v1[1] + 0.5 * (a1[1] + a1n[1]) * dt]
        v2 = [v2[0] + 0.5 * (a2[0] + a2n[0]) * dt, v2[1] + 0.5 * (a2[1] + a2n[1]) * dt]
        r1, r2, a1, a2 = r1n, r2n, a1n, a2n
    p1 = [m1 * v1[0] + m2 * v2[0], m1 * v1[1] + m2 * v2[1]]
    E1 = (0.5 * m1 * (v1[0] ** 2 + v1[1] ** 2) + 0.5 * m2 * (v2[0] ** 2 + v2[1] ** 2)
          - G * m1 * m2 / math.hypot(r2[0] - r1[0], r2[1] - r1[1]))
    return {
        "com_momentum_drift": math.hypot(p1[0] - p0[0], p1[1] - p0[1]),
        "energy_relative_drift": abs(E1 - E0) / max(1e-30, abs(E0)),
        "final_separation": math.hypot(r2[0] - r1[0], r2[1] - r1[1]),
        "relative_accel_error": abs(rel_accel - rel_accel_expected) / max(1e-30, rel_accel_expected),
    }


class ImpulseLedger:
    """Explicit source ledger: every impulse must be recorded; no pose-driven momentum."""

    def __init__(self):
        self.events: list[dict] = []

    def record(self, name: str, mass: float, impulse: tuple[float, float], v_before: tuple[float, float],
               recoil_mass: float | None = None) -> dict:
        jx, jy = impulse
        dvx, dvy = jx / mass, jy / mass
        v_after = (v_before[0] + dvx, v_before[1] + dvy)
        dke = 0.5 * mass * (v_after[0] ** 2 + v_after[1] ** 2) - 0.5 * mass * (v_before[0] ** 2 + v_before[1] ** 2)
        dke_analytic = (jx * v_before[0] + jy * v_before[1]) + 0.5 * (jx * jx + jy * jy) / mass
        ev = {"name": name, "mass": mass, "impulse": impulse, "dv": (dvx, dvy),
              "v_before": v_before, "v_after": v_after,
              "momentum_error": math.hypot(mass * (v_after[0] - v_before[0]) - jx,
                                            mass * (v_after[1] - v_before[1]) - jy),
              "energy_delta_measured": dke, "energy_ledger_error": abs(dke - dke_analytic)}
        if recoil_mass is not None:
            rv = (-jx / recoil_mass, -jy / recoil_mass)
            total_p = (mass * v_after[0] + recoil_mass * rv[0], mass * v_after[1] + recoil_mass * rv[1])
            before_p = (mass * v_before[0], mass * v_before[1])
            ev["recoil_velocity"] = rv
            ev["recoil_total_momentum_error"] = math.hypot(total_p[0] - before_p[0], total_p[1] - before_p[1])
        self.events.append(ev)
        return ev


def simulate_kinematic_push(push_impulse: float, mass: float = 75.0, dt: float = 1.0 / 240.0,
                            duration: float = 0.5) -> dict:
    """Kinematic candidate: prescribed upright pose; no momentum/impulse state exists.

    A finite-difference of the prescribed COM trajectory is used to measure its momentum change.
    Expected physical impulse is push_impulse; kinematic ledger reports its actual change.
    """
    steps = int(round(duration / dt))
    xs = [0.0 for _ in range(steps + 1)]  # prescribed pose does not respond to external push
    v_meas = (xs[-1] - xs[-2]) / dt
    delta_p = mass * (v_meas - 0.0)
    return {
        "prescribed_delta_p": delta_p,
        "expected_impulse": push_impulse,
        "momentum_ledger_error": abs(push_impulse - delta_p),
    }


def dash_without_source_ledger(mass: float = 70.0, dash_dv: float = 12.0) -> dict:
    """Mutation: body receives dash delta-v directly but no explicit source event is recorded."""
    v_after = dash_dv
    actual_delta_p = mass * v_after
    ledger_delta_p = 0.0
    return {
        "actual_delta_p": actual_delta_p,
        "ledger_delta_p": ledger_delta_p,
        "momentum_ledger_error": abs(actual_delta_p - ledger_delta_p),
    }


def dash_double_jump_ledger(mass: float = 70.0, dash_dv: float = 12.0, jump_dv: float = 6.2,
                            recoil_mass: float = 5.0):
    ledger = ImpulseLedger()
    dashes_allowed = 0
    jumps_allowed = 0
    refused = 0
    for _ in range(3):
        if dashes_allowed < 2:
            dashes_allowed += 1
            ledger.record("dash", mass, (mass * dash_dv, 0.0), (0.0, 0.0), recoil_mass=recoil_mass)
        else:
            refused += 1
    for _ in range(3):
        if jumps_allowed < 2:
            jumps_allowed += 1
            ledger.record("double_jump", mass, (0.0, mass * jump_dv), (0.0, 0.0), recoil_mass=recoil_mass)
        else:
            refused += 1
    dash_events = [e for e in ledger.events if e["name"] == "dash"]
    jump_events = [e for e in ledger.events if e["name"] == "double_jump"]
    return {
        "dashes_allowed": dashes_allowed,
        "air_jumps_allowed": jumps_allowed,
        "third_refused_count": refused,
        "dash_momentum_error": max(e["momentum_error"] for e in dash_events),
        "dash_energy_ledger_error": max(e["energy_ledger_error"] for e in dash_events),
        "recoil_total_momentum_error": max(e["recoil_total_momentum_error"] for e in ledger.events),
        "jump_momentum_error": max(e["momentum_error"] for e in jump_events),
        "stamina_resource_present": False,
        "events": ledger.events,
    }


def local_field_ledger(mass: float = 70.0, g_local: float = 9.81, dt: float = 1e-3, duration: float = 1.0):
    """External field impulse ledger: integral of m*g_local*dt must equal momentum change."""
    v = 0.0
    impulse = 0.0
    steps = int(round(duration / dt))
    for _ in range(steps):
        f = mass * g_local
        v += (f / mass) * dt
        impulse += f * dt
    return {"momentum_change": abs(mass * v - impulse), "ledger_impulse": impulse}


# ---------------------------------------------------------------------------
# S8: contact stability, tunneling, joint limits
# ---------------------------------------------------------------------------
def simulate_contact_1d(m: float = 10.0, g: float = G0, z0: float = 0.5, dt: float = 1.0 / 240.0, duration: float = 3.0):
    z = z0
    v = 0.0
    steps = int(round(duration / dt))
    max_penetration = 0.0
    impulses = []
    speeds_rest = []
    for i in range(steps):
        v -= g * dt
        z += v * dt
        if z < 0.0:
            max_penetration = max(max_penetration, -z)
            z = 0.0
            if v < 0.0:
                j = -m * v
                v = 0.0
                impulses.append(j)
        t = (i + 1) * dt
        if t >= 1.5 and t <= 3.0:
            speeds_rest.append(abs(v))
    resting_force = (sum(impulses) / len(impulses)) / dt if impulses else 0.0
    # impulses include only steps with collision; on resting every step collides when v<0
    # compute average normal force over resting window from last half impulses if available
    # better: record every step normal impulse
    return {
        "max_penetration": max_penetration,
        "resting_normal_force": resting_force,
        "resting_normal_relative_error": abs(resting_force - m * g) / (m * g),
        "resting_speed_rms": math.sqrt(sum(s * s for s in speeds_rest) / len(speeds_rest)) if speeds_rest else 0.0,
        "final_z": z, "final_v": v,
    }


def simulate_contact_1d_tracked(m: float = 10.0, g: float = G0, z0: float = 0.5, dt: float = 1.0 / 240.0, duration: float = 3.0):
    """Velocity-level sequential impulse for a 1D point mass against z=0.

    Contact is solved before the position update: no post-step penetration remains.
    """
    z = z0
    v = 0.0
    steps = int(round(duration / dt))
    max_penetration = 0.0
    resting_forces = []
    resting_speeds = []
    for i in range(steps):
        v_trial = v - g * dt
        z_trial = z + v_trial * dt
        normal_impulse = 0.0
        if z_trial < 0.0:
            # velocity-level contact solve: choose v_new so z_new == 0 (e=0)
            v_new = -z / dt
            normal_impulse = m * (v_new - v_trial)  # positive upward impulse
            v = v_new
            z = 0.0
        else:
            v = v_trial
            z = z_trial
        max_penetration = max(max_penetration, max(0.0, -z))
        t = (i + 1) * dt
        if t >= 1.5:
            resting_forces.append(normal_impulse / dt)
            resting_speeds.append(v)
    mean_f = sum(resting_forces) / len(resting_forces)
    return {
        "max_penetration": max_penetration,
        "resting_normal_force": mean_f,
        "resting_normal_relative_error": abs(mean_f - m * g) / (m * g),
        "resting_speed_rms": math.sqrt(sum(s * s for s in resting_speeds) / len(resting_speeds)),
        "final_z": z, "final_v": v,
    }


def tunneling_run(speeds: Sequence[float], dt: float = 1.0 / 60.0, radius: float = 0.05,
                  thickness: float = 0.02, x_wall: float = 5.0):
    """Compare naive discrete endpoint test with swept/substep CCD against a thin wall."""
    naive_missed = 0
    swept_missed = 0
    total = len(speeds)
    max_step = 0.25 * thickness
    for v in speeds:
        # expanded slab for sphere center: [x_wall - r, x_wall + t + r]
        lo = x_wall - radius
        hi = x_wall + thickness + radius
        # naive discrete stepping: inspect only end-of-step positions until passing the wall
        x = 0.0
        hit_naive = False
        while x <= hi:
            x_next = x + v * dt
            if lo <= x_next <= hi:
                hit_naive = True
                break
            x = x_next
        if not hit_naive:
            naive_missed += 1
        # swept: substep with max displacement <= 0.25*thickness, segment crossing check
        nsub = max(1, int(math.ceil(abs(v * dt) / max_step)))
        sub_dt = dt / nsub
        hit_swept = False
        xc = 0.0
        while xc <= hi:
            for _ in range(nsub):
                xn = xc + v * sub_dt
                a, b = min(xc, xn), max(xc, xn)
                if b >= lo and a <= hi:
                    hit_swept = True
                    break
                xc = xn
            if hit_swept:
                break
        if not hit_swept:
            swept_missed += 1
    return {"total": total, "naive_missed": naive_missed, "swept_missed": swept_missed,
            "max_substep_displacement": max_step}


def joint_limit_run(dt: float = 1.0 / 240.0, duration: float = 2.0, clamp: bool = True):
    lim = math.pi / 2.0
    return simulate_pd_joint(theta0=0.0, theta_target=2.0, J=2.0, Kp=400.0, Kd=20.0, dt=dt,
                             duration=duration, tau_max=None, clamp_limit=lim if clamp else None)


# ---------------------------------------------------------------------------
# S10: wall contact and reduced-order fall recovery
# ---------------------------------------------------------------------------
def wall_run(dt: float = 1.0 / 240.0):
    """2D reduced body against a vertical wall at x=0 (constraint x<=0), sequential impulse.

    Applied press force accelerates into the wall; the contact solver computes the normal impulse
    from the trial normal velocity and clamps post-solve penetration. Tangential foot force F_t
    is applied while in contact; friction ratio is |F_t|/N from solved N (not assigned).
    """
    m = 75.0
    g = G0
    mu = 0.9
    F_in = 1200.0
    a_up_target = 2.0
    F_t = m * (g + a_up_target)
    x = 0.0
    vx = 0.0
    y = 0.0
    vy = 0.0
    max_pen_post = 0.0
    max_pre_violation = 0.0
    max_ratio = 0.0
    min_N = float("inf")
    press_duration = 0.5
    detach_duration = 0.3
    steps_press = int(round(press_duration / dt))
    for _ in range(steps_press):
        # normal direction: press into +x wall; integrate trial velocity and position
        vx_trial = vx + (F_in / m) * dt
        x_trial = x + vx_trial * dt
        if x_trial > 0.0:
            # velocity-level contact solve: enforce x_new == 0, restitution 0
            vx_new = -x / dt
            normal_impulse = m * (vx_trial - vx_new)  # wall impulse on body (-x)
            N = normal_impulse / dt
            vx = vx_new
            x = 0.0
            max_pre_violation = max(max_pre_violation, x_trial)
        else:
            vx = vx_trial
            x = x_trial
            N = 0.0
        max_pen_post = max(max_pen_post, max(0.0, x))
        min_N = min(min_N, N)
        # finite friction cone check against solved N
        if N > 1e-9:
            max_ratio = max(max_ratio, abs(F_t) / N)
            if abs(F_t) > mu * N:
                # friction cannot support requested tangent force: clamp tangent acceleration
                ft_eff = math.copysign(mu * N, F_t)
            else:
                ft_eff = F_t
        else:
            ft_eff = 0.0
        vy += (ft_eff / m - g) * dt
        y += vy * dt
    height_gain = y
    steps_detach = int(round(detach_duration / dt))
    detach_pen = 0.0
    for _ in range(steps_detach):
        # press removed: no horizontal force; body remains at/behind wall
        vx += 0.0
        x += vx * dt
        if x > 0.0:
            detach_pen = max(detach_pen, x)
            x = 0.0
            vx = 0.0
        vy -= g * dt
        y += vy * dt
    return {
        "max_penetration": max_pen_post,
        "preprojection_violation": max_pre_violation,
        "contact_normal_positive": min_N > 0.0,
        "contact_threshold_ok": min_N > 1e-6 * F_in,
        "friction_ratio_max": max_ratio,
        "height_gain": height_gain,
        "contact_normal_min": min_N,
        "final_y": y,
        "detach_penetration": detach_pen,
        "F_t_needed": F_t,
    }


def wall_kinematic_ledger_check(m: float = 75.0, a_up: float = 2.0, g: float = G0,
                                dt: float = 1.0 / 240.0, duration: float = 0.5):
    """Kinematic prescribed wall path: integrate prescribed y(t) and measure required force.

    The kinematic model has no force/contact state: it reports zero contact reaction. Required
    force is recovered from the prescribed acceleration (finite difference), not a literal.
    """
    steps = int(round(duration / dt))
    ys = [0.5 * a_up * ((i * dt) ** 2) for i in range(steps + 1)]
    # second derivative by central difference on the prescribed trajectory
    acc_meas = (ys[-1] - 2.0 * ys[-2] + ys[-3]) / (dt * dt)
    required_force = m * (g + acc_meas)
    kinematic_contact_force = 0.0  # no contact ledger in K model
    return {"required_force": required_force, "contact_force": kinematic_contact_force,
            "measured_acceleration": acc_meas,
            "ledger_error": abs(required_force - kinematic_contact_force)}


def recovery_run(theta0: float, omega0: float, dt: float = 1.0 / 240.0, duration: float = 3.5, passive: bool = False):
    m = 75.0
    g = G0
    I = 20.0
    h = 0.95
    r = 0.25
    T = 2.5
    tau_max = 1200.0

    def zmin(theta: float) -> float:
        return r + (h - r) * abs(math.cos(theta))

    z = zmin(theta0)
    vz = 0.0
    theta = theta0
    omega = omega0
    max_pen = 0.0
    min_N_impulse = float("inf")
    actuator_work = 0.0
    steps = int(round(duration / dt))
    for i in range(steps):
        t = (i + 1) * dt
        if passive:
            a_z_cmd = -g
            alpha_cmd = 0.0
            tau = 0.0
        else:
            u = min(1.0, max(0.0, t / T))
            s = u * u * (3.0 - 2.0 * u)
            z_des = r + (h - r) * s
            theta_des = (math.pi / 2.0) * (1.0 - s)
            # smoothstep first/second derivatives
            ds_du = 6.0 * u * (1.0 - u)
            d2s_du2 = 6.0 - 12.0 * u
            z_des_dd = (h - r) * d2s_du2 / (T * T)
            theta_des_dd = -(math.pi / 2.0) * d2s_du2 / (T * T)
            # critically damped PD tracking around trajectory
            wn = 10.0
            a_z_cmd = z_des_dd + 2.0 * wn * (0.0 - vz) + wn * wn * (z_des - z)
            alpha_cmd = theta_des_dd + 2.0 * wn * (0.0 - omega) + wn * wn * (theta_des - theta)
            tau = max(-tau_max, min(tau_max, I * alpha_cmd))
        # vertical dynamics with ground contact clamp
        # ground support force handled as normal impulse when z would go below zmin
        vz += a_z_cmd * dt
        z += vz * dt
        # angular dynamics first so contact constraint sees the new theta
        alpha = tau / I
        omega += alpha * dt
        theta += omega * dt
        # ground contact constraint z >= zmin(theta), solved by projection with nonnegative normal impulse
        zm = zmin(theta)
        if z < zm:
            max_pen = max(max_pen, zm - z)  # pre-projection violation diagnostic
            z = zm
            if vz < 0.0:
                vz = 0.0  # normal impulse stops downward motion (restitution 0)
        actuator_work += abs(tau * omega * dt)
        if not all_finite((z, vz, theta, omega)):
            break
    post_projection_penetration = max(0.0, zmin(theta) - z)
    return {
        "final_z": z, "final_abs_theta": abs(theta), "final_vz": vz, "final_omega": omega,
        "max_penetration": post_projection_penetration,
        "solver_preprojection_violation": max_pen,
        "actuator_work_proxy": actuator_work,
        "reached_standing": (z >= 0.90 and abs(theta) <= 0.05),
        "stays_lying": (z < 0.90 and not (z >= 0.90 and abs(theta) <= 0.05)),
    }


# ---------------------------------------------------------------------------
# S9: cost simulation for 1/10/50 characters
# ---------------------------------------------------------------------------
def cost_init(n_chars: int, seed: int = SEED):
    rng = random.Random(seed)
    chars = []
    for c in range(n_chars):
        q = [rng.uniform(-0.3, 0.3) for _ in range(8)]
        w = [0.0] * 8
        q_des = [0.0] * 8
        Kp = [80.0 + 10.0 * j for j in range(8)]
        Kd = [8.0 + 1.0 * j for j in range(8)]
        J = [1.5 + 0.2 * j for j in range(8)]
        chars.append({"q": q, "w": w, "q_des": q_des, "Kp": Kp, "Kd": Kd, "J": J, "z": 0.0, "vz": 0.0})
    return chars


def cost_step(chars, dt: float = 1.0 / 60.0):
    for ch in chars:
        q, w = ch["q"], ch["w"]
        for j in range(8):
            tau = ch["Kp"][j] * (ch["q_des"][j] - q[j]) - ch["Kd"][j] * w[j]
            if j > 0:
                tau += 0.1 * (w[j - 1] - w[j])
            w[j] += (tau / ch["J"][j]) * dt
            q[j] += w[j] * dt
        ch["vz"] -= G0 * dt
        ch["z"] += ch["vz"] * dt
        if ch["z"] < 0.0:
            ch["z"] = 0.0
            if ch["vz"] < 0.0:
                ch["vz"] = 0.0


def cost_state(chars) -> list[float]:
    state = []
    for ch in chars:
        state.extend(ch["q"])
        state.extend(ch["w"])
    return state


def cost_simulate(n_chars: int, steps: int = 300, seed: int = SEED):
    chars = cost_init(n_chars, seed)
    dt = 1.0 / 60.0
    for _ in range(steps):
        cost_step(chars, dt)
    return cost_state(chars)


def state_hash(state: Sequence[float]) -> str:
    import hashlib
    import struct
    h = hashlib.sha256()
    for v in state:
        h.update(struct.pack("<d", float(v)))
    return h.hexdigest()


def measure_cost(n_chars: int, repeats: int = 7, warmup: int = 1, steps: int = 300) -> dict:
    dt = 1.0 / 60.0
    for _ in range(warmup):
        cost_simulate(n_chars, steps=steps)
    # real per-step timing samples (all steps x repeats)
    step_samples_ms = []
    run_totals_ms = []
    for _ in range(repeats):
        chars = cost_init(n_chars)
        total = 0.0
        for _ in range(steps):
            t0 = time.perf_counter_ns()
            cost_step(chars, dt)
            t1 = time.perf_counter_ns()
            ms = (t1 - t0) / 1e6
            step_samples_ms.append(ms)
            total += ms
        run_totals_ms.append(total)
    sorted_samples = sorted(step_samples_ms)
    p50 = sorted_samples[len(sorted_samples) // 2]
    p95 = sorted_samples[min(len(sorted_samples) - 1, int(math.ceil(0.95 * len(sorted_samples))) - 1)]
    tracemalloc.start()
    state = cost_simulate(n_chars, steps=steps)
    cur, peak = tracemalloc.get_traced_memory()
    tracemalloc.stop()
    return {
        "n_chars": n_chars,
        "steps": steps,
        "repeats": repeats,
        "total_ms_runs": run_totals_ms,
        "per_step_timing_samples": len(step_samples_ms),
        "per_step_ms_p50": p50,
        "per_step_ms_p95": p95,
        "tracemalloc_peak_bytes": peak,
        "state_hash": state_hash(state),
    }
