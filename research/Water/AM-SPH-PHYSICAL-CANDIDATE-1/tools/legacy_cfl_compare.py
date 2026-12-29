"""T7 legacy HMax/N-once CFL reproducer (Python reference, no UE, no production edit)."""
from __future__ import annotations
import argparse, json, math, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import oracle


def make_lattice(nx, ny, nz, dx, spacing, vel_amp):
    parts = []
    pid = 1
    m = 1000.0 * dx ** 3
    for i in range(nx):
        for j in range(ny):
            for k in range(nz):
                pos = [(i - 0.5 * (nx - 1)) * dx * spacing,
                       (j - 0.5 * (ny - 1)) * dx * spacing,
                       (k - 0.5 * (nz - 1)) * dx * spacing]
                sv = 1.0 if (i + j + k) % 2 else -1.0
                parts.append({"id": pid, "pos": pos, "vel": [sv * vel_amp, 0.0, 0.0], "mass": m, "radius": dx})
                pid += 1
    return parts


def acoustic_ratio(parts, rho, dt_sub):
    hmin = min(2.0 * p["radius"] for p in parts)
    cmax = max(math.sqrt(oracle.B * oracle.GAMMA / oracle.RHO0 * (r / oracle.RHO0) ** (oracle.GAMMA - 1.0)) for r in rho)
    return dt_sub * cmax / (0.4 * hmin)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    results = {}
    for label, spacing, vel in [("uniform_compressed_095", 0.95, 0.12), ("uniform_compressed_085", 0.85, 0.20)]:
        parts = make_lattice(3, 3, 3, 0.02, spacing, vel)
        dt = 1.0 / 60.0
        rho, press, acc0 = oracle.evaluate(parts, "C1")
        hmax = max(2.0 * p["radius"] for p in parts)
        cmax0 = max(math.sqrt(oracle.B * oracle.GAMMA / oracle.RHO0 * (r / oracle.RHO0) ** (oracle.GAMMA - 1.0)) for r in rho)
        vmax0 = max(math.sqrt(sum(x * x for x in p["vel"])) for p in parts)
        nu = 0.018 / 1000.0
        lim = 0.4 * hmax / cmax0
        if vmax0 > 1e-12: lim = min(lim, 0.4 * hmax / vmax0)
        lim = min(lim, 0.125 * hmax * hmax / nu)
        N = max(1, int(math.ceil(dt / lim)))
        dts = dt / N
        # Legacy fixed-N loop with C1 force (kick-drift Euler), recompute density each substep
        cur = [dict(p) for p in parts]
        max_start_ac = 0.0; max_post_ac = 0.0; max_accel_ratio = 0.0
        for k in range(N):
            rho, press, acc = oracle.evaluate(cur, "C1")
            hmin = min(2.0 * p["radius"] for p in cur)
            max_start_ac = max(max_start_ac, acoustic_ratio(cur, rho, dts))
            amax = max(math.sqrt(sum(x * x for x in a)) for a in acc)
            max_accel_ratio = max(max_accel_ratio, dts * math.sqrt(amax / (0.25 * hmin)) if amax > 0 else 0.0)
            for i, p in enumerate(cur):
                for ax in range(3):
                    p["vel"][ax] += acc[i][ax] * dts
                    p["pos"][ax] += p["vel"][ax] * dts
            rpop, _, _ = oracle.evaluate(cur, "C1")
            max_post_ac = max(max_post_ac, acoustic_ratio(cur, rpop, dts))
        results[label] = {"dt_s": dt, "legacy_N": N, "legacy_dt_sub_s": dts,
                          "legacy_max_start_acoustic_ratio": max_start_ac,
                          "legacy_max_post_acoustic_ratio": max_post_ac,
                          "legacy_max_accel_ratio_ignored_by_legacy": max_accel_ratio,
                          "legacy_violates_ratio_gt_1": (max_start_ac > 1.0 + 1e-12 or max_post_ac > 1.0 + 1e-12 or max_accel_ratio > 1.0 + 1e-12)}
    out = {"gate": "AM-SPH-PHYSICAL-CANDIDATE-1/T7-LEGACY-REPRODUCER",
           "classification": "OFFLINE_PYTHON_REFERENCE",
           "note": "Legacy HMax/N-once production CFL omits per-substep re-evaluation and acceleration limit; candidate local CFL recomputes per substep and refuses post-check violation (see native results T7).",
           "cases": results}
    open(args.out, "w", encoding="utf-8").write(json.dumps(out, indent=2))
    print(json.dumps(out, indent=2))
    raise SystemExit(0 if all(v["legacy_violates_ratio_gt_1"] for v in results.values()) else 1)


if __name__ == "__main__":
    main()
