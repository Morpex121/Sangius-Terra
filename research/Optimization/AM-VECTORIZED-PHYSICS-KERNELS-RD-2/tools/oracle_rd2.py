"""Independent oracles for AM-VECTORIZED-PHYSICS-KERNELS-RD-2 (Python int/Decimal/mpmath/numpy half).

Does not call the C++ kernels. Strict RD1 budgets and proposed candidate budgets are separate.
"""
from __future__ import annotations
import math
from decimal import Decimal, getcontext
import numpy as np
import mpmath as mp

mp.mp.dps = 50
getcontext().prec = 50
G = 6.67430e-11
C_LIGHT = 299792458.0

# ---------------- arithmetic ----------------
def big_product(vals):
    p = 1
    for v in vals:
        p *= int(v)
    return p

def normalized_product_dec(inputs, row_scale):
    r = Decimal(str(row_scale))
    out = Decimal(1)
    for v in inputs:
        out *= Decimal(int(v)) * Decimal("1e-5") * r
    return out

def fixed_chain_scaled_oracle(q, scale):
    y = int(scale)
    for k in range(5):
        y = (y * int(q[k]) + int(scale) // 2) // int(scale)
    return y

def fixed_chain_rounding_oracle(inputs, row_scale, scale):
    q = [int(round((int(v) * 1e-5 * row_scale) * scale)) for v in inputs]
    return fixed_chain_scaled_oracle(q, scale), q

def fp16_chain(inputs, row_scale):
    y = np.float16(1.0)
    for v in inputs:
        fac = np.float16(float(v) * 1e-5 * row_scale)
        y = np.float16(y * fac)
    return float(y)

def bf16_round_py(x):
    import struct
    u = struct.unpack("<I", struct.pack("<f", float(x)))[0]
    if (u & 0x7f800000) == 0x7f800000:
        return float(x)
    lsb = (u >> 16) & 1
    u = (u + 0x7fff + lsb) & 0xffff0000
    return struct.unpack("<f", struct.pack("<I", u))[0]

def bf16_chain(inputs, row_scale):
    y = 1.0
    for v in inputs:
        y = bf16_round_py(y * bf16_round_py(float(v) * 1e-5 * row_scale))
    return y

def rsqrt_newton_py(x, iters):
    import struct
    u = struct.unpack("<I", struct.pack("<f", float(x)))[0]
    i = (0x5f3759df - (u >> 1)) & 0xffffffff
    y = struct.unpack("<f", struct.pack("<I", i))[0]
    for _ in range(iters):
        y = y * (1.5 - 0.5 * x * y * y)
        y = np.float32(y)
        y = float(y)
    return y

# ---------------- thermal ----------------
W = dict(rho=1000.0, cs=2217.0, cl=4217.0, cg=2067.0, tm=273.0, tb=373.0, lf=350016.0, lv=2350080.0)

def h_of_T(T):
    T = Decimal(str(T)); w = {k: Decimal(str(v)) for k, v in W.items()}
    if T <= w["tm"]:
        return w["cs"] * T
    if T <= w["tb"]:
        return w["cs"] * w["tm"] + w["lf"] + w["cl"] * (T - w["tm"])
    return w["cs"] * w["tm"] + w["lf"] + w["cl"] * (w["tb"] - w["tm"]) + w["lv"] + w["cg"] * (T - w["tb"])

def state_of_h(h):
    h = Decimal(str(h)); w = {k: Decimal(str(v)) for k, v in W.items()}
    hm0 = w["cs"] * w["tm"]; hm1 = hm0 + w["lf"]
    hb0 = hm1 + w["cl"] * (w["tb"] - w["tm"]); hb1 = hb0 + w["lv"]
    if h < hm0:
        return {"T": h / w["cs"], "sf": Decimal(1), "lf": Decimal(0), "gf": Decimal(0), "phase": 0}
    if h < hm1:
        sf = (hm1 - h) / w["lf"]
        return {"T": w["tm"], "sf": sf, "lf": Decimal(1) - sf, "gf": Decimal(0), "phase": 0}
    if h < hb0:
        return {"T": w["tm"] + (h - hm1) / w["cl"], "sf": Decimal(0), "lf": Decimal(1), "gf": Decimal(0), "phase": 1}
    if h < hb1:
        gf = (h - hb0) / w["lv"]
        return {"T": w["tb"], "sf": Decimal(0), "lf": Decimal(1) - gf, "gf": gf, "phase": 1}
    return {"T": w["tb"] + (h - hb1) / w["cg"], "sf": Decimal(0), "lf": Decimal(0), "gf": Decimal(1), "phase": 2}

def thermal_contact_oracle():
    Ca, Cb, k, t = 4217.0, 12651.0, 100.0, 10.0
    Tc = (Ca * 350.0 + Cb * 300.0) / (Ca + Cb)
    lam = k * (1.0 / Ca + 1.0 / Cb)
    dT = (350.0 - 300.0) * math.exp(-lam * t)
    return {"Tc": Tc, "Ta": Tc + dT * Cb / (Ca + Cb), "Tb": Tc - dT * Ca / (Ca + Cb)}

def diffusion_exact(N, dt, steps, alpha=0.002):
    decay = (1.0 - 2.0 * alpha * dt * (1.0 - math.cos(2 * math.pi / N))) ** steps
    return [293.0 + decay * math.sin(2 * math.pi * i / N) for i in range(N)]

# ---------------- rune ----------------
def rune_chain_oracle(chain):
    T = Decimal("293.15"); Light = Decimal(0); Ent = Decimal("0.5"); VelX = Decimal(0); Shock = Decimal(0)
    shockReq = False; shockMult = Decimal(1)
    def single(rid):
        nonlocal T, Light, Ent, VelX
        if rid == 0:
            T += 100; Light += 50
        elif rid == 1:
            T -= 100; Ent += Decimal("0.02")
        else:
            ln = (VelX * VelX).sqrt()
            dx = VelX / ln if ln > Decimal("1e-12") else Decimal(1)
            VelX += dx * 10
    def pair(a, b):
        nonlocal T, Light, Ent, VelX, shockReq
        if (a, b) in ((0, 1), (1, 0)): shockReq = True
        elif (a, b) == (0, 2): T += 50; VelX += 50
        elif (a, b) == (2, 0): T += 30; VelX += 30
        elif (a, b) == (1, 2): T -= 30; VelX += 30
        elif (a, b) == (2, 1): T -= 20; VelX += 20
        elif (a, b) == (2, 2): VelX += 20
        elif (a, b) == (0, 0): T += 50; Light += 25
        elif (a, b) == (1, 1): T -= 50; Ent += Decimal("0.02")
    def triple(a, b, c):
        nonlocal T, Light, VelX, shockMult
        if (a, b, c) == (0, 0, 1): T += 200
        elif (a, b, c) == (1, 1, 0): T -= 200
        elif (a, b, c) == (0, 1, 0): T += 150; shockMult = Decimal("1.5")
        elif (a, b, c) == (1, 0, 1): T -= 150; shockMult = Decimal("1.5")
        elif (a, b, c) == (0, 2, 0): VelX += 100; Light += 100
        elif (a, b, c) == (1, 2, 1): VelX += 80; T -= 50
        elif (a, b, c) == (2, 0, 2): VelX += 60; T += 40
        elif (a, b, c) == (2, 1, 2): VelX += 60; T -= 40
        elif (a, b, c) == (2, 2, 0): VelX += 120; T += 30
        elif (a, b, c) == (2, 2, 1): VelX += 120; T -= 30
    peak = T; trough = T
    for r in chain:
        single(r); peak = max(peak, T); trough = min(trough, T)
    for i in range(len(chain) - 1):
        pair(chain[i], chain[i + 1]); peak = max(peak, T); trough = min(trough, T)
    for i in range(len(chain) - 2):
        triple(chain[i], chain[i + 1], chain[i + 2]); peak = max(peak, T); trough = min(trough, T)
    if shockReq:
        Shock = (peak - trough) * Decimal("0.8") * shockMult
    T = max(Decimal(0), T); Ent = min(Decimal(1), max(Decimal(0), Ent))
    return {"T": T, "Light": Light, "Ent": Ent, "VelX": VelX, "Shock": Shock}

def env_hc(mat, humidity):
    if mat == 0: rho, cp = 2700.0, 769.0
    elif mat == 1: rho, cp = 1000.0, 4217.0
    elif mat == 2: rho, cp = 873.0, 1502.0
    else: rho, cp = 7874.0, 518.0
    return max(0.1, 1.0 * (rho * cp) / (2700.0 * 769.0) * (1.0 + humidity))

def cast_T(T0, fieldDelta, mat, humidity, resistance=0.0, magic_bg=0.0):
    factor = 1.0 - min(0.8, max(0.0, resistance))
    mw = 1.0 / max(1.0 - 0.5 * magic_bg, 0.25)
    return T0 + fieldDelta * factor * mw / env_hc(mat, humidity)

# ---------------- gravity ----------------
def uniform_state(p0, v0, a, t):
    return ([p0[i] + v0[i] * t + 0.5 * a[i] * t * t for i in range(3)], [v0[i] + a[i] * t for i in range(3)])

def orbit_state_exact(mu, rp, ra, periods=100):
    a = 0.5 * (rp + ra)
    if abs(rp - ra) < 1e-12:
        v0 = math.sqrt(mu / rp)
        return {"rp": rp, "ra": ra, "a": rp, "T": 2 * math.pi * rp / v0, "vp": v0,
                "p_end": [rp, 0.0, 0.0], "v_end": [0.0, v0, 0.0], "E0": 0.5 * v0 * v0 - mu / rp}
    vp = math.sqrt(mu * (2.0 / rp - 1.0 / a))
    T = 2 * math.pi * math.sqrt(a ** 3 / mu)
    return {"rp": rp, "ra": ra, "a": a, "T": T, "vp": vp,
            "p_end": [rp, 0.0, 0.0], "v_end": [0.0, vp, 0.0], "E0": 0.5 * vp * vp - mu / rp}

def well_pull(mu, dist):
    return max(mu / max(dist * dist, 0.25), 12.0)

def tidal_stress(rho, mu, rb, dist):
    return 4.0 * rho * mu * rb * rb / (max(dist, 0.5) ** 3)

def accel_sources_mp(body, sources):
    bx, by, bz = [mp.mpf(str(v)) for v in body]
    ax = ay = az = mp.mpf(0)
    for s in sources:
        sx, sy, sz = [mp.mpf(str(v)) for v in s[0]]
        dx, dy, dz = sx - bx, sy - by, sz - bz
        r2 = dx * dx + dy * dy + dz * dz
        inv = 1 / mp.sqrt(r2)
        f = mp.mpf(str(s[1])) * inv * inv * inv
        ax += dx * f; ay += dy * f; az += dz * f
    return [float(ax), float(ay), float(az)]

def dynamic_sources_at_t5():
    t = 5.0
    return [([-100.0 + 2.0 * t, 1.0 * t, 0.5 * t], G * 1e18),
            ([100.0 - 1.5 * t, -0.5 * t, 2.0 * t], 5.0e-8),
            ([0.0, 50.0 + 0.1 * t, -30.0], 2.0e-8)]

def tidal_differential_exact(mu, r, L):
    return abs(mu * (1.0 / (r + L) ** 2 - 1.0 / r ** 2))

def coupling_well_heat():
    Rcm = 482.842712474619
    base10 = 200.0 + 40.0 * math.sqrt(10.0)
    scale = Rcm / base10
    heatRate = 200.0 * scale
    falloff = 0.5
    dT = heatRate * falloff * (1.0 / 60.0)
    return dT, Rcm, scale

def stellar_horizon(m):
    return m * 0.001, 2.0 * G * m / (C_LIGHT * C_LIGHT)

# ---------------- structural ----------------
def bar_exact():
    L, A, E, P = 1.0, 1e-4, 200e9, 1000.0
    u = P * L / (E * A)
    return {"u_tip": u, "stress": P / A, "strain": (P / A) / E, "energy": 0.5 * P * u,
            "lsb_rel": (1.0 / 4294967296.0) / u, "half_lsb_rel": 0.5 * (1.0 / 4294967296.0) / u}
