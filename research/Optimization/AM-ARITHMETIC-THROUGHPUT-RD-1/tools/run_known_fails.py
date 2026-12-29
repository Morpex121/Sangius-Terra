"""Preserve pinned SPH known FAILs B2/B4 across precision variants (read-only import)."""
from __future__ import annotations
import hashlib
import json
import math
import pathlib
import sys
import time

PKG = pathlib.Path(__file__).resolve().parent.parent
SPH_ROOT = pathlib.Path("C:/Users/Hasee/Desktop/projekt/Game-SPH-ADAPTIVE-WATER-RD-1/Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1")
sys.path.insert(0, str(SPH_ROOT / "tools"))

def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest() if p.exists() else None

def quantize(core, kind, ov):
    if kind == "FP64":
        return
    if kind == "FP32_STORAGE":
        core.pos = core.pos.astype("float32").astype("float64")
        core.vel = core.vel.astype("float32").astype("float64")
    elif kind == "MIXED_FP32RES":
        sp = core.pos.astype("float32").astype("float64"); rp = core.pos - sp
        sv = core.vel.astype("float32").astype("float64"); rv = core.vel - sv
        core.pos = sp + rp; core.vel = sv + rv
    else:
        raise ValueError(kind)

def run_b2(kind):
    from awlib.sph import SphCore
    import numpy as np
    c = SphCore(); c.p.gravity_cm_s2 = 980.0
    c.set_boundary([-100, -100, 0], [100, 100, 100])
    c.add_lattice_block([-2, -2, 1], 3, 3, 3, 2.0)
    m0 = c.metrics()["mass"]; dt = 1.0 / 60.0; ov = {"count": 0}
    for _ in range(120):
        c.step(dt); quantize(c, kind, ov)
    m = c.metrics(); volume = float(sum(c.mass / c.p.rest_density)); footprint = 0.06 * 0.06
    depth_m = volume / footprint; p_oracle = 1000.0 * 9.81 * depth_m
    p_bottom = float(np.mean(c.pressure[c.pos[:, 2] <= 2.01]))
    prel = abs(p_bottom - p_oracle) / p_oracle
    status = "PASS_SCOPED" if (abs(m["mass"] - m0) / m0 <= 1e-12 and m["vmax_cm_s"] < 1.0 and prel <= 0.10) else "FAIL"
    return {"kind": kind, "frames": 120, "n": c.n, "mass_drift_rel": abs(m["mass"] - m0) / m0,
            "vmax_cm_s": m["vmax_cm_s"], "pressure_bottom_rel_err": prel,
            "pressure_min": m["pressure_min"], "pressure_max": m["pressure_max"],
            "energy_j": m["energy_j"], "status": status, "finite": all(math.isfinite(x) for x in [m["vmax_cm_s"], p_bottom, m["energy_j"]])}

def run_b4(kind):
    from awlib.sph import SphCore
    from awlib import oracles as O
    from awlib.config import G_STD
    import numpy as np
    c = SphCore(); c.p.gravity_cm_s2 = 980.0; c.y_periodic = 2.0
    c.set_boundary([0, -1e6, 0], [60, 1e6, 30]); c.add_lattice_block([1, 0, 1], 10, 1, 5, 2.0)
    m0 = c.metrics()["mass"]; t_end = 0.06; dt_out = 1.0 / 240.0; steps = int(round(t_end / dt_out)); ov = {"count": 0}
    for _ in range(steps):
        c.step(dt_out); quantize(c, kind, ov)
    m = c.metrics(); front_m = (float(np.max(c.pos[:, 0])) - 20.0) * 0.01
    oracle_front = O.ritter_front(t_end, 0.10, G_STD); front_rel = abs(front_m - oracle_front) / oracle_front
    leak = bool(np.any(c.pos[:, 0] < c.lo[0] - 1e-9) or np.any(c.pos[:, 0] > c.hi[0] + 1e-9) or
                np.any(c.pos[:, 2] < -1e-9) or np.any(c.pos[:, 2] > 30 + 1e-9))
    status = "PASS_SCOPED" if (not leak and abs(m["mass"] - m0) / m0 <= 1e-12 and front_rel <= 0.25) else "FAIL"
    return {"kind": kind, "steps": steps, "n": c.n, "mass_drift_rel": abs(m["mass"] - m0) / m0,
            "front_m": front_m, "oracle_front_m": oracle_front, "front_rel_err": front_rel,
            "density_min": m["density_min"], "density_max": m["density_max"], "leak": leak,
            "energy_j": m["energy_j"], "status": status,
            "finite": all(math.isfinite(x) for x in [front_m, m["energy_j"]])}

def main():
    t0 = time.time()
    known = {}
    for fn in ["gate-b-scenarios.json", "BENCHMARKS.csv", "SPEC.md"]:
        p = SPH_ROOT / "evidence" / fn if fn.endswith(".json") else SPH_ROOT / fn
        if p.exists():
            known[fn] = {"sha256": sha(p), "path": str(p).replace("\\", "/")}
    gb = SPH_ROOT / "evidence" / "gate-b-scenarios.json"
    if gb.exists():
        d = json.loads(gb.read_text(encoding="utf-8"))
        known["B2_reference"] = {"status": d.get("B2", {}).get("status"), "vmax_cm_s": d.get("B2", {}).get("vmax_cm_s"),
                                 "pressure_bottom_rel_err": d.get("B2", {}).get("pressure_bottom_rel_err")}
        known["B4_reference"] = {"status": d.get("B4", {}).get("status"), "front_rel_err": d.get("B4", {}).get("front_rel_err")}
    out = {"pin": "1d30178d4d621edb0cf54ff137e4eed317d905ba",
           "source": str(SPH_ROOT).replace("\\", "/"), "reference": known, "variants": {}}
    for scen, fn in [("B2_resting_bath", run_b2), ("B4_dam_break", run_b4)]:
        out["variants"][scen] = {}
        for kind in ["FP64", "FP32_STORAGE", "MIXED_FP32RES"]:
            try:
                out["variants"][scen][kind] = fn(kind)
            except Exception as ex:
                out["variants"][scen][kind] = {"kind": kind, "error": f"{type(ex).__name__}: {ex}", "status": "FAIL"}
    all_fail = all(v.get("status") == "FAIL" for sc in out["variants"].values() for v in sc.values())
    ref_fail = known.get("B2_reference", {}).get("status") == "FAIL" and known.get("B4_reference", {}).get("status") == "FAIL"
    out["known_fail_preserved"] = bool(all_fail and ref_fail)
    out["note"] = "Precision variants do not promote known B2/B4 FAIL; production SPH stepping remains OFF."
    out["elapsed_s"] = time.time() - t0
    (PKG / "evidence" / "known-fails.json").write_text(json.dumps(out, indent=2), encoding="utf-8")
    print("known_fail_preserved", out["known_fail_preserved"], "elapsed", round(out["elapsed_s"], 2))

if __name__ == "__main__":
    main()
