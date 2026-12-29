"""Independent high-precision / analytic oracles for AM-ARITHMETIC-THROUGHPUT-RD-1.

Does not import the benchmark binaries or copy their results. Uses Python int/Decimal and
mpmath (50 digits) for closed-form / direct recomputation.
"""
from __future__ import annotations
import math
from decimal import Decimal, getcontext
from fractions import Fraction
import mpmath as mp

mp.mp.dps = 50
getcontext().prec = 50

# ---------------- arithmetic ----------------
def big_product(vals):
    out = 1
    for v in vals:
        out *= int(v)
    return out

def fixed_chain_oracle(vals, scale, divisor=10000, rounding=5000):
    y = int(scale)
    for v in vals:
        y = (y * int(v) + rounding) // divisor
    return y

def fixed_chain_trunc_oracle(vals, scale, divisor=10000):
    y = int(scale)
    for v in vals:
        y = (y * int(v)) // divisor
    return y

# ---------------- gravity ----------------
G = 6.67430e-11
C_LIGHT = 299792458.0
G_STD = 9.81

def uniform_state(p0, v0, a, t):
    return ([p0[i] + v0[i] * t + 0.5 * a[i] * t * t for i in range(3)],
            [v0[i] + a[i] * t for i in range(3)])

def circular_state(mu, r0, t):
    omega = math.sqrt(mu / (r0 ** 3))
    theta = omega * t
    p = [r0 * math.cos(theta), r0 * math.sin(theta), 0.0]
    v = [-r0 * omega * math.sin(theta), r0 * omega * math.cos(theta), 0.0]
    return p, v, theta

def ellipse_state_100_periods(mu, rp, ra):
    a = 0.5 * (rp + ra)
    vp = math.sqrt(mu * (2.0 / rp - 1.0 / a))
    T = 2.0 * math.pi * math.sqrt(a ** 3 / mu)
    return {"rp": rp, "ra": ra, "a": a, "vp": vp, "T": T, "p_end": [rp, 0.0, 0.0], "v_end": [0.0, vp, 0.0],
            "E0": 0.5 * vp * vp - mu / rp}

def well_pull_accel(mu, r):
    return max(mu / max(r * r, 0.25), 12.0)

def tidal_stress(rho, mu, rb, dist):
    d = max(dist, 0.5)
    return 4.0 * rho * mu * rb * rb / (d ** 3)

def runefield_eval(mu, eps, w0, cut, off):
    x, y, z = [mp.mpf(str(v)) for v in off]
    R = mp.sqrt(x * x + y * y + z * z)
    if R >= cut:
        return 0.0, [0.0, 0.0, 0.0]
    D = mp.sqrt(R * R + mp.mpf(str(eps)) ** 2)
    W = mp.mpf(1)
    DW = mp.mpf(0)
    if R > w0:
        width = mp.mpf(str(cut - w0))
        T = (R - w0) / width
        Q = 1 - T
        W = Q * Q * Q * (1 + 3 * T + 6 * T * T)
        DW = -30 * T * T * Q * Q / width
    Base = mp.mpf(str(mu)) / D
    pot = -Base * W
    radial = -Base * (W * (R / D) / D - DW)
    if R > 0:
        acc = [radial * (x / R), radial * (y / R), radial * (z / R)]
    else:
        acc = [mp.mpf(0)] * 3
    return float(pot), [float(a) for a in acc]

def make_sources(n):
    src = []
    for i in range(n):
        a = 2.0 * math.pi * float(i) / float(n)
        rr = 100.0 + 40.0 * float(i % 17)
        z = 30.0 * math.sin(float(i) * 1.7)
        m = 1.0e20 * (1.0 + 0.1 * float(i % 5))
        src.append({"p": [rr * math.cos(a), rr * math.sin(a), z], "mu": G * m})
    return src

def make_bodies(n):
    b = []
    den = max(1, n)
    for i in range(n):
        a = 2.0 * math.pi * float((i * 37) % den) / float(den)
        rr = 50.0 + 5.0 * float(i % 23)
        b.append([rr * math.cos(a), rr * math.sin(a), 20.0 * math.cos(float(i) * 0.7)])
    return b

def accel_sources_mp(body, sources):
    bx, by, bz = [mp.mpf(str(v)) for v in body]
    ax = ay = az = mp.mpf(0)
    for s in sources:
        sx, sy, sz = [mp.mpf(str(v)) for v in s["p"]]
        dx, dy, dz = sx - bx, sy - by, sz - bz
        r2 = dx * dx + dy * dy + dz * dz
        invr = 1 / mp.sqrt(r2)
        mu = mp.mpf(str(s["mu"]))
        f = mu * invr * invr * invr
        ax += dx * f; ay += dy * f; az += dz * f
    return [float(ax), float(ay), float(az)]

def cancellation_exact():
    mu = G * 1e18
    body = [0.001, 0.0, 0.0]
    src = [{"p": [-100.0, 0.0, 0.0], "mu": mu}, {"p": [100.0, 0.0, 0.0], "mu": mu}]
    return accel_sources_mp(body, src)

def stellar_horizon(mass_kg):
    game = mass_kg * 0.001
    phys = 2.0 * G * mass_kg / (C_LIGHT * C_LIGHT)
    return game, phys

# ---------------- thermal ----------------
W = dict(rho=1000.0, cs=2217.0, cl=4217.0, cg=2067.0, tm=273.0, tb=373.0, lf=350016.0, lv=2350080.0)

def h_of_T_dec(T):
    T = Decimal(str(T)); w = {k: Decimal(str(v)) for k, v in W.items()}
    if T <= w["tm"]:
        return w["cs"] * T
    if T <= w["tb"]:
        return w["cs"] * w["tm"] + w["lf"] + w["cl"] * (T - w["tm"])
    return w["cs"] * w["tm"] + w["lf"] + w["cl"] * (w["tb"] - w["tm"]) + w["lv"] + w["cg"] * (T - w["tb"])

def state_of_h_dec(h):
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

# ---------------- rune (Fehu=0, Isa=1, Raidho=2) ----------------
def _rs():
    return {"T": Decimal("293.15"), "Light": Decimal(0), "Ent": Decimal("0.5"), "Mem": Decimal(0),
            "VelX": Decimal(0), "VelY": Decimal(0), "Shock": Decimal(0), "shockReq": False, "shockMult": Decimal(1)}

def _single(s, rid, m):
    if rid == 0:
        s["T"] += Decimal(100) * m; s["Light"] += Decimal(50) * m
    elif rid == 1:
        s["T"] -= Decimal(100) * m; s["Ent"] += Decimal("0.02") * m
    else:
        # direction of current velocity; zero -> (1,0)
        vx, vy = s["VelX"], s["VelY"]
        ln = (vx * vx + vy * vy).sqrt() if hasattr(vx, "sqrt") else None
        # Decimal has sqrt
        ln = (vx * vx + vy * vy).sqrt()
        dx = vx / ln if ln > Decimal("1e-12") else Decimal(1)
        dy = vy / ln if ln > Decimal("1e-12") else Decimal(0)
        s["VelX"] += dx * 10 * m; s["VelY"] += dy * 10 * m

def _pair(s, a, b):
    if (a, b) in ((0, 1), (1, 0)):
        s["shockReq"] = True
    elif (a, b) == (0, 2):
        s["T"] += 50; s["VelX"] += 50
    elif (a, b) == (2, 0):
        s["T"] += 30; s["VelX"] += 30
    elif (a, b) == (1, 2):
        s["T"] -= 30; s["VelX"] += 30
    elif (a, b) == (2, 1):
        s["T"] -= 20; s["VelX"] += 20
    elif (a, b) == (2, 2):
        s["VelX"] += 20
    elif (a, b) == (0, 0):
        s["T"] += 50; s["Light"] += 25
    elif (a, b) == (1, 1):
        s["T"] -= 50; s["Ent"] += Decimal("0.02")

def _triple(s, a, b, c):
    if (a, b, c) == (0, 0, 1): s["T"] += 200
    elif (a, b, c) == (1, 1, 0): s["T"] -= 200
    elif (a, b, c) == (0, 1, 0): s["T"] += 150; s["shockMult"] = Decimal("1.5")
    elif (a, b, c) == (1, 0, 1): s["T"] -= 150; s["shockMult"] = Decimal("1.5")
    elif (a, b, c) == (0, 2, 0): s["VelX"] += 100; s["Light"] += 100
    elif (a, b, c) == (1, 2, 1): s["VelX"] += 80; s["T"] -= 50
    elif (a, b, c) == (2, 0, 2): s["VelX"] += 60; s["T"] += 40
    elif (a, b, c) == (2, 1, 2): s["VelX"] += 60; s["T"] -= 40
    elif (a, b, c) == (2, 2, 0): s["VelX"] += 120; s["T"] += 30
    elif (a, b, c) == (2, 2, 1): s["VelX"] += 120; s["T"] -= 30

def rune_chain_oracle(chain, magnitude=1.0, brittleness=Decimal("0.8"), init=None):
    s = _rs() if init is None else dict(init)
    m = Decimal(str(magnitude))
    peak = s["T"]; trough = s["T"]
    for idx, r in enumerate(chain):
        _single(s, r, m)
        peak = max(peak, s["T"]); trough = min(trough, s["T"])
    for i in range(len(chain) - 1):
        _pair(s, chain[i], chain[i + 1])
        peak = max(peak, s["T"]); trough = min(trough, s["T"])
    for i in range(len(chain) - 2):
        _triple(s, chain[i], chain[i + 1], chain[i + 2])
        peak = max(peak, s["T"]); trough = min(trough, s["T"])
    if s["shockReq"]:
        s["Shock"] = (peak - trough) * brittleness * s["shockMult"]
        s["shockReq"] = False
    s["T"] = max(Decimal(0), s["T"])
    s["Ent"] = min(Decimal(1), max(Decimal(0), s["Ent"]))
    s["Mem"] = min(Decimal(1), max(Decimal(0), s["Mem"]))
    return s

# ---------------- structural ----------------
def elastic_bar_tip_exact(N=16, L=1.0, A=1e-4, E=200e9, P=1000.0):
    return P * L / (E * A)

def nbody_initial():
    N = 8
    m = 1.0e14
    p, v = [], []
    for i in range(N):
        a = 2 * math.pi * i / N
        rr = 200.0 + 20.0 * (i % 3)
        p.append([rr * math.cos(a), rr * math.sin(a), 10.0 * math.sin(1.3 * i)])
        v.append([-math.sin(a) * 1.5, math.cos(a) * 1.5, 0.2 * math.cos(i)])
    masses = [m] * N
    P = [sum(masses[i] * v[i][k] for i in range(N)) for k in range(3)]
    com = [sum(masses[i] * p[i][k] for i in range(N)) / sum(masses) for k in range(3)]
    E = sum(0.5 * masses[i] * sum(x * x for x in v[i]) for i in range(N))
    for i in range(N):
        for j in range(i + 1, N):
            d = [p[j][k] - p[i][k] for k in range(3)]
            r = math.sqrt(sum(x * x for x in d) + 0.25)
            E -= G * masses[i] * masses[j] / r
    L = [0.0, 0.0, 0.0]
    for i in range(N):
        r = p[i]
        pv = [masses[i] * x for x in v[i]]
        L[0] += r[1] * pv[2] - r[2] * pv[1]
        L[1] += r[2] * pv[0] - r[0] * pv[2]
        L[2] += r[0] * pv[1] - r[1] * pv[0]
    return {"m": masses, "p": p, "v": v, "P": P, "com": com, "E": E, "L": L}
