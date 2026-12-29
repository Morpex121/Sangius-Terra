"""E7 SPH known-fail preservation with precision variants (read-only SPH-ADAPTIVE awlib.sph)
and E8 SMS elasticity/damage precision sensitivity within verified remediation models only."""
from __future__ import annotations

import hashlib
import json
import math
import pathlib
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
sys.path.insert(0, str(HERE))
import prec_lib as pl
import exp_core as ec

SPH_ROOT = pathlib.Path("C:/Users/Hasee/Desktop/projekt/Game-SPH-ADAPTIVE-WATER-RD-1/Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1")
SMS_ROOT = pathlib.Path("C:/Users/Hasee/Desktop/projekt/Game-SMS-RD1-RD2-REMEDIATION-1/Game/docs/SMS-RD1-RD2-REMEDIATION-1")


def sha256(p: pathlib.Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest() if p.exists() else None


def _quantize_state(core, kind: str, overflow_box: dict):
    if kind == "FP64":
        return
    if kind == "FP32_STORAGE":
        core.pos = core.pos.astype("float32").astype("float64")
        core.vel = core.vel.astype("float32").astype("float64")
    elif kind == "MIXED_FP32RES":
        # state kept as FP32 stored + FP64 residual -> exact FP64 value used for physics; cost = extra 8B/component
        sp = core.pos.astype("float32").astype("float64"); rp = core.pos - sp
        sv = core.vel.astype("float32").astype("float64"); rv = core.vel - sv
        core.pos = sp + rp
        core.vel = sv + rv
        core._residual_bytes = core.pos.size * 8 + core.vel.size * 8
    elif kind == "FIXED_INT32_1e-4":
        # positions 1e-4 cm, velocities 1e-4 cm/s, int32
        for arr in (core.pos, core.vel):
            for idx in range(arr.shape[0]):
                for k in range(3):
                    v = float(arr[idx, k])
                    q = round(v / 1e-4)
                    if q < -(1 << 31) or q > (1 << 31) - 1:
                        overflow_box["count"] += 1
                        q = max(-(1 << 31), min((1 << 31) - 1, q))
                    arr[idx, k] = q * 1e-4
    elif kind == "FP16_STORAGE":
        for arr in (core.pos, core.vel):
            arr[:] = [[ec.rnd16(float(x)) for x in row] for row in arr]
    else:
        raise ValueError(kind)


def _run_sph_b2(kind: str):
    sys.path.insert(0, str(SPH_ROOT / "tools"))
    from awlib.sph import SphCore
    c = SphCore()
    c.p.gravity_cm_s2 = 980.0
    c.set_boundary([-100, -100, 0], [100, 100, 100])
    c.add_lattice_block([-2, -2, 1], 3, 3, 3, 2.0)
    m0 = c.metrics()["mass"]; dt = 1.0 / 60.0; frames = 120
    ov = {"count": 0}
    t0 = time.perf_counter()
    for _ in range(frames):
        c.step(dt)
        _quantize_state(c, kind, ov)
    m = c.metrics()
    volume = float(sum(c.mass / c.p.rest_density))
    footprint = 0.06 * 0.06
    depth_m = volume / footprint
    p_bot_oracle = 1000.0 * 9.81 * depth_m
    p_bottom = float(m["pressure_min"]) if False else None
    import numpy as np
    p_bottom = float(np.mean(c.pressure[c.pos[:, 2] <= 2.01]))
    pressure_rel = abs(p_bottom - p_bot_oracle) / p_bot_oracle
    status = "PASS_SCOPED" if (abs(m["mass"] - m0) / m0 <= 1e-12 and m["vmax_cm_s"] < 1.0 and pressure_rel <= 0.10) else "FAIL"
    return {"kind": kind, "frames": frames, "dt": dt, "n": c.n, "mass_drift_rel": abs(m["mass"] - m0) / m0,
            "vmax_cm_s": m["vmax_cm_s"], "pressure_bottom_mean_pa": p_bottom, "oracle_bottom_pa": p_bot_oracle,
            "pressure_bottom_rel_err": pressure_rel, "pressure_min": m["pressure_min"], "pressure_max": m["pressure_max"],
            "energy_j": m["energy_j"], "overflow_count": ov["count"], "finite": all(math.isfinite(x) for x in [m["vmax_cm_s"], p_bottom, m["energy_j"]]),
            "elapsed_s": time.perf_counter() - t0, "status": status}


def _run_sph_b4(kind: str):
    sys.path.insert(0, str(SPH_ROOT / "tools"))
    from awlib.sph import SphCore
    import numpy as np
    from awlib import oracles as O
    from awlib.config import G_STD
    c = SphCore()
    c.p.gravity_cm_s2 = 980.0
    c.y_periodic = 2.0
    c.set_boundary([0, -1e6, 0], [60, 1e6, 30])
    c.add_lattice_block([1, 0, 1], 10, 1, 5, 2.0)
    m0 = c.metrics()["mass"]
    t_end = 0.06; dt_out = 1.0 / 240.0; steps = int(round(t_end / dt_out))
    ov = {"count": 0}; t0 = time.perf_counter()
    for _ in range(steps):
        c.step(dt_out)
        _quantize_state(c, kind, ov)
    m = c.metrics()
    front_cm = float(np.max(c.pos[:, 0]))
    front_m = (front_cm - 20.0) * 0.01
    oracle_front = O.ritter_front(t_end, 0.10, G_STD)
    leak = bool(np.any(c.pos[:, 0] < c.lo[0] - 1e-9) or np.any(c.pos[:, 0] > c.hi[0] + 1e-9) or
                np.any(c.pos[:, 2] < -1e-9) or np.any(c.pos[:, 2] > 30 + 1e-9))
    front_rel = abs(front_m - oracle_front) / oracle_front
    status = "PASS_SCOPED" if (not leak and abs(m["mass"] - m0) / m0 <= 1e-12 and front_rel <= 0.25) else "FAIL"
    return {"kind": kind, "steps": steps, "n": c.n, "mass_drift_rel": abs(m["mass"] - m0) / m0, "leak": leak,
            "front_m": front_m, "oracle_front_m": oracle_front, "front_rel_err": front_rel,
            "density_min": m["density_min"], "density_max": m["density_max"], "pressure_min": m["pressure_min"],
            "pressure_max": m["pressure_max"], "energy_j": m["energy_j"], "overflow_count": ov["count"],
            "finite": all(math.isfinite(x) for x in [front_m, m["energy_j"]]), "elapsed_s": time.perf_counter() - t0, "status": status}


def run_e7():
    t0 = time.perf_counter()
    known = {}
    p = SPH_ROOT / "evidence" / "gate-b-scenarios.json"
    if p.exists():
        d = json.loads(p.read_text(encoding="utf-8"))
        known = {"source": str(p).replace("\\", "/"), "sha256": sha256(p),
                 "B2": {k: d.get("B2", {}).get(k) for k in ["status", "vmax_cm_s", "pressure_bottom_rel_err", "note"]},
                 "B4": {k: d.get("B4", {}).get(k) for k in ["status", "front_m", "oracle_front_m", "front_rel_err", "leak"]}}
    out = {"gate": "E7", "known_reference": known, "sph_adaptive_pin": "1d30178d4d621edb0cf54ff137e4eed317d905ba",
           "precision_variants": {}}
    for scenario, fn in [("B2_resting_bath", _run_sph_b2), ("B4_dam_break", _run_sph_b4)]:
        out["precision_variants"][scenario] = {}
        for kind in ["FP64", "FP32_STORAGE", "MIXED_FP32RES", "FP16_STORAGE", "FIXED_INT32_1e-4"]:
            try:
                r = fn(kind)
            except Exception as ex:
                r = {"kind": kind, "error": f"{type(ex).__name__}: {ex}", "status": "FAIL"}
            out["precision_variants"][scenario][kind] = r
    # known FAIL preserved: no precision variant becomes PASS_SCOPED; FP64 status matches reference FAIL
    all_fail = all(v.get("status") == "FAIL" for scen in out["precision_variants"].values() for v in scen.values())
    ref_fail = (known.get("B2", {}).get("status") == "FAIL" and known.get("B4", {}).get("status") == "FAIL")
    out["known_fail_preserved"] = bool(all_fail and ref_fail)
    out["note"] = "Precision variants do not promote known FAILs; FP64 is reference, not automatic truth; model/CFL/REST blockers unchanged (production SPH stepping OFF)."
    out["elapsed_s"] = time.perf_counter() - t0
    return out


def run_e8():
    t0 = time.perf_counter()
    # SMS exact_epsc formula present in remediation source (read-only check)
    dmg = SMS_ROOT / "src" / "structural_rd" / "damage_fem.py"
    dmg_txt = dmg.read_text(encoding="utf-8", errors="replace") if dmg.exists() else ""
    has_exact_epsc = "exact_epsc" in dmg_txt and "sqrt(12" in dmg_txt
    out = {"gate": "E8", "sms_pin": "0313e4ebf0d18251c3908dcce2105a9e6d46e231",
           "sms_status": "REMEDIATION_CANDIDATE_LOCAL / REVIEW_PENDING; Gate B FAIL (PD NOT_REACHED, FEM FAIL); Gate C FAIL; solver not selected",
           "sms_source": str(dmg).replace("\\", "/"), "sms_source_sha256": sha256(dmg),
           "exact_epsc_formula_present": has_exact_epsc, "elastic_bar": {}, "damage_threshold": {}}
    # 1D elastic bar: N elements, fixed left, load P at tip, exact u_tip = P L/(E A), stress uniform
    N = 16; L = 1.0; A = 1.0e-4; E_mod = 200.0e9; P = 1000.0
    h = L / N; exact_u = P * L / (E_mod * A); exact_stress = P / A; exact_strain = exact_stress / E_mod
    # solve tridiagonal K u = f in different precision representations (K coeff k=EA/h, f tip=P)
    k_elem = E_mod * A / h
    def solve_bar(rnd, mode="plain"):
        # Thomas algorithm with all arithmetic rounded to format
        n = N  # free DOFs nodes 2..N+1; node 1 fixed
        diag = [rnd(2.0 * k_elem) for _ in range(n)]
        diag[-1] = rnd(k_elem)  # free tip has one element attached
        off = [rnd(-k_elem) for _ in range(n - 1)]
        rhs = [rnd(0.0) for _ in range(n)]; rhs[-1] = rnd(P)
        # forward elimination
        cprime = [0.0] * n; dprime = [0.0] * n
        cprime[0] = rnd(off[0] / diag[0]) if n > 1 else 0.0
        dprime[0] = rnd(rhs[0] / diag[0])
        for i in range(1, n):
            denom = rnd(diag[i] - rnd(off[i - 1] * cprime[i - 1])) if i < n - 1 else rnd(diag[i] - rnd(off[i - 1] * cprime[i - 1]))
            if denom == 0.0:
                return None
            cprime[i] = rnd(off[i] / denom) if i < n - 1 else 0.0
            dprime[i] = rnd(rnd(rhs[i] - rnd(off[i - 1] * dprime[i - 1])) / denom)
        x = [0.0] * n; x[-1] = dprime[-1]
        for i in range(n - 2, -1, -1):
            x[i] = rnd(dprime[i] - rnd(cprime[i] * x[i + 1]))
        return x
    reps = {"FP64": float, "FP32": ec.rnd32, "FP16": ec.rnd16, "BF16": ec.rnd_bf16,
            "QUANT_0.001": lambda x: round(x, 3), "QUANT_0.01": lambda x: round(x, 2)}
    for name, rnd in reps.items():
        try:
            x = solve_bar(rnd)
            if x is None:
                out["elastic_bar"][name] = {"finite": False, "err_u_tip_m": None, "status": "FAIL"}
                continue
            err = abs(x[-1] - exact_u); rel = err / exact_u
            out["elastic_bar"][name] = {"u_tip_m": x[-1], "exact_u_tip_m": exact_u, "err_u_tip_m": err, "rel_err": rel,
                                         "finite": math.isfinite(x[-1]), "status": "PASS_SCOPED" if rel <= 1e-3 else "FAIL"}
        except Exception as ex:
            out["elastic_bar"][name] = {"error": f"{type(ex).__name__}: {ex}", "finite": False, "status": "FAIL"}
    # damage threshold timing: e0=0.01, R=2*l_ch/h with l_ch=0.05,h=0.03 -> exact eps_c from SMS formula
    e0 = 0.01; l_ch = 0.05; hc = 0.03; R = 2.0 * l_ch / hc
    eps_c = e0 * (-1.0 + math.sqrt(12.0 * R - 3.0)) / 2.0
    ramp = 1.0e-5  # strain per step
    # exact step when strain first >= eps_c: strain_k = k*ramp, k>=1
    exact_step = math.ceil(eps_c / ramp)
    out["damage_threshold"]["exact_eps_c"] = eps_c; out["damage_threshold"]["e0"] = e0; out["damage_threshold"]["R"] = R
    out["damage_threshold"]["ramp_strain_per_step"] = ramp; out["damage_threshold"]["exact_first_crossing_step"] = exact_step
    for name, rnd in reps.items():
        eps_stored = rnd(0.0); step = None; overflow = 0
        for k in range(1, 5000):
            new = rnd(eps_stored + rnd(ramp))
            if not math.isfinite(new):
                overflow += 1; break
            eps_stored = new
            if eps_stored >= rnd(eps_c):
                step = k; break
        out["damage_threshold"][name] = {"first_crossing_step": step, "step_error": None if step is None else step - exact_step,
                                         "eps_at_detect": eps_stored, "overflow": overflow,
                                         "status": "PASS_SCOPED" if step == exact_step else "FAIL"}
    out["sms_note"] = "Elastic/damage sensitivity only within remediation model formulas; NOT SMS fracture verification, NO solver selection; SMS remains REVIEW_PENDING / Gate B FAIL."
    out["elapsed_s"] = time.perf_counter() - t0
    return out


if __name__ == "__main__":
    EVID = PKG / "evidence"; EVID.mkdir(parents=True, exist_ok=True)
    for name, fn in [("e7-sph", run_e7), ("e8-sms", run_e8)]:
        r = fn()
        (EVID / f"{name}.json").write_text(json.dumps(r, indent=2, sort_keys=True), encoding="utf-8")
        print(name, json.dumps({k: v for k, v in r.items() if k in ("known_fail_preserved", "elapsed_s")}))
