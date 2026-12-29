"""Independent Python double SI oracle for Gate T3/T5 (R0/R1/C1; no NumPy needed).

Implements SPF C1 symmetric pair-support and R0/R1 formulas directly from the committed
SPF specification and compares with candidate C++ fixture output. Also computes the
legacy R0 instantaneous power residual vs C1 on the same fixture (T5).
"""
from __future__ import annotations
import argparse, json, math

PI = math.pi
B = 2000.0
GAMMA = 7.0
RHO0 = 1000.0


def poly6_w(r, h):
    if not (0.0 <= r < h):
        return 0.0
    q = h * h - r * r
    return 315.0 / (64.0 * PI * h ** 9) * q * q * q


def poly6_norm(h):
    return 315.0 / (64.0 * PI * h ** 9)


def pressure(rho):
    s = rho / RHO0
    return B * (s ** GAMMA - 1.0)


def specific_internal_energy(rho):
    s = rho / RHO0
    return (B / RHO0) * (((s ** (GAMMA - 1.0) - 1.0) / (GAMMA - 1.0)) + 1.0 / s - 1.0)


def evaluate(parts, model):
    n = len(parts)
    h = [2.0 * p["radius"] for p in parts]
    h2 = [x * x for x in h]
    norm = [poly6_norm(x) for x in h]
    xs = [p["pos"] for p in parts]
    ms = [p["mass"] for p in parts]
    rho = [0.0] * n
    for i in range(n):
        rho[i] = ms[i] * norm[i] * h2[i] ** 3
    for i in range(n):
        for j in range(i + 1, n):
            dx = xs[i][0] - xs[j][0]; dy = xs[i][1] - xs[j][1]; dz = xs[i][2] - xs[j][2]
            r2 = dx * dx + dy * dy + dz * dz
            if model == "C1":
                max_h2 = max(h2[i], h2[j])
                if r2 < max_h2:
                    mh = max(h[i], h[j])
                    mn = poly6_norm(mh)
                    q = max_h2 - r2
                    w = mn * q * q * q
                    rho[i] += ms[j] * w
                    rho[j] += ms[i] * w
            elif model in ("R0", "R1"):
                for a, b in ((i, j), (j, i)):
                    hb = h[b]; hb2 = h2[b]
                    if r2 < hb2:
                        q = hb2 - r2
                        rho[a] += ms[b] * norm[b] * q * q * q
            else:
                raise ValueError(model)
    press = [pressure(r) for r in rho]
    forces = [[0.0, 0.0, 0.0] for _ in range(n)]
    for i in range(n):
        ci = press[i] / (rho[i] * rho[i])
        for j in range(i + 1, n):
            dx = xs[i][0] - xs[j][0]; dy = xs[i][1] - xs[j][1]; dz = xs[i][2] - xs[j][2]
            r2 = dx * dx + dy * dy + dz * dz
            cj = press[j] / (rho[j] * rho[j])
            if model == "R0":
                mh = max(h[i], h[j]);
                if r2 <= 0.0 or r2 >= mh * mh: continue
                q = mh * mh - r2
                scalar = 6.0 * ms[i] * ms[j] * ((press[i] + press[j]) / (rho[i] * rho[j])) * poly6_norm(mh) * q * q
            elif model == "C1":
                mh = max(h[i], h[j])
                if r2 <= 0.0 or r2 >= mh * mh: continue
                q = mh * mh - r2
                scalar = 6.0 * ms[i] * ms[j] * (ci + cj) * poly6_norm(mh) * q * q
            else:  # R1 fixed-H variational (two source supports)
                if r2 <= 0.0: continue
                scalar = 0.0
                if r2 < h2[j]:
                    q = h2[j] - r2
                    scalar += ci * norm[j] * q * q
                if r2 < h2[i]:
                    q = h2[i] - r2
                    scalar += cj * norm[i] * q * q
                scalar *= 6.0 * ms[i] * ms[j]
            fx, fy, fz = scalar * dx, scalar * dy, scalar * dz
            forces[i][0] += fx; forces[i][1] += fy; forces[i][2] += fz
            forces[j][0] -= fx; forces[j][1] -= fy; forces[j][2] -= fz
    acc = [[forces[i][k] / ms[i] for k in range(3)] for i in range(n)]
    return rho, press, acc


def power_residual(parts, model):
    rho, press, acc = evaluate(parts, model)
    n = len(parts)
    forces = [[acc[i][k] * parts[i]["mass"] for k in range(3)] for i in range(n)]
    h = [2.0 * p["radius"] for p in parts]
    xs = [p["pos"] for p in parts]
    vs = [p["vel"] for p in parts]
    kp = math.fsum(forces[i][0] * vs[i][0] + forces[i][1] * vs[i][1] + forces[i][2] * vs[i][2] for i in range(n))
    dudt = 0.0
    for i in range(n):
        drho = 0.0
        for j in range(n):
            if i == j: continue
            dx = xs[i][0] - xs[j][0]; dy = xs[i][1] - xs[j][1]; dz = xs[i][2] - xs[j][2]
            r2 = dx * dx + dy * dy + dz * dz
            he = max(h[i], h[j]) if model == "C1" else h[j]
            if r2 <= 0.0 or r2 >= he * he: continue
            q = he * he - r2
            fac = -945.0 / (32.0 * PI * he ** 9) * q * q
            gx, gy, gz = fac * dx, fac * dy, fac * dz
            vx = vs[i][0] - vs[j][0]; vy = vs[i][1] - vs[j][1]; vz = vs[i][2] - vs[j][2]
            drho += parts[j]["mass"] * (gx * vx + gy * vy + gz * vz)
        dudt += parts[i]["mass"] * press[i] / (rho[i] * rho[i]) * drho
    resid = kp + dudt
    scale = abs(kp) + abs(dudt)
    return {"kinetic_power_W": kp, "internal_rate_W": dudt, "residual_W": resid,
            "scale_W": scale, "normalized": abs(resid) / max(scale, 1e-30)}


def compare(cand, orc, key):
    max_rel = 0.0
    worst = None
    for row, orow in zip(cand, orc):
        for a, b in row.items():
            vb = b if not isinstance(b, list) else None
            if isinstance(a, str) and a in ("id",):
                continue
            # cand row fields: rho, pressure, accel; orc supplies rho list/pressure/acc
            if a == "rho":
                vals, ovs = [row["rho"]], [orow["rho"]]
            elif a == "pressure":
                vals, ovs = [row["pressure"]], [orow["pressure"]]
            elif a == "accel":
                vals, ovs = row["accel"], orow["accel"]
            else:
                continue
            for x, y in zip(vals, ovs):
                denom = max(abs(y), 1e-12)
                rel = abs(x - y) / denom
                if rel > max_rel:
                    max_rel = rel
                    worst = {"key": a, "cand": x, "oracle": y, "rel": rel}
    return max_rel, worst


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--fixtures", required=True)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    fx = json.load(open(args.fixtures, encoding="utf-8"))
    out = {"gate": "AM-SPH-PHYSICAL-CANDIDATE-1/T3-T5", "classification": "OFFLINE_ORACLE",
           "fixtures": {}}
    all_ok = True
    for name, f in fx["fixtures"].items():
        parts = [{"id": p["id"], "pos": p["pos"], "vel": p["vel"], "mass": p["mass"], "radius": p["radius"]}
                 for p in f["particles"]]
        rho, press, acc = evaluate(parts, "C1")
        # candidate particles were sorted by id; fixtures already id-sorted; align by id anyway
        by_id = {p["id"]: p for p in f["particles"]}
        cand_parts = [by_id[k] for k in sorted(by_id)]
        # compare candidate rho/pressure/accel (C1) with oracle
        rows = [{"rho": f["particles"][i]["rho"], "pressure": f["particles"][i]["pressure"],
                 "accel": f["particles"][i]["accel"]} for i in range(len(f["particles"]))]
        orows = [{"rho": rho[i], "pressure": press[i], "accel": acc[i]} for i in range(len(parts))]
        max_rel = 0.0; worst = None
        for i in range(len(rows)):
            for key in ("rho", "pressure"):
                denom = max(abs(orows[i][key]), 1e-12)
                rel = abs(rows[i][key] - orows[i][key]) / denom
                if rel > max_rel: max_rel = rel; worst = {"id": parts[i]["id"], "key": key, "rel": rel}
            ovec = orows[i]["accel"]
            cvec = rows[i]["accel"]
            aerr = max(abs(cvec[ax] - ovec[ax]) for ax in range(3))
            ascale = max((math.sqrt(sum(x * x for x in o["accel"])) for o in orows), default=0.0)
            rel = aerr / max(ascale, 1e-12)
            if rel > max_rel: max_rel = rel; worst = {"id": parts[i]["id"], "key": "accel_normwise", "rel": rel}
        ok = max_rel <= 1e-12
        all_ok = all_ok and ok
        out["fixtures"][name] = {"max_relative_error": max_rel, "worst": worst, "pass": ok,
                                 "policy_status_candidate": f["policy_status"],
                                 "candidate_particles": len(parts)}
        if name.startswith("F1"):
            out["power_residual_F1"] = {
                "C1": power_residual(parts, "C1"),
                "R0_legacy": power_residual(parts, "R0"),
                "R1": power_residual(parts, "R1"),
            }
            r0n = out["power_residual_F1"]["R0_legacy"]["normalized"]
            out["power_residual_F1"]["legacy_residual_ge_1e-4"] = r0n >= 1.0e-4
            all_ok = all_ok and (r0n >= 1.0e-4) and (out["power_residual_F1"]["C1"]["normalized"] <= 1e-10)
    out["all_pass"] = all_ok
    open(args.out, "w", encoding="utf-8").write(json.dumps(out, indent=2))
    print(json.dumps({"all_pass": all_ok, "fixtures": {k: v["max_relative_error"] for k, v in out["fixtures"].items()},
                      "F1_power": out.get("power_residual_F1", {})}, indent=2)[:3000])
    raise SystemExit(0 if all_ok else 1)


if __name__ == "__main__":
    main()
