"""Gate C — focused offline reproducers + option map (no production code changes)."""
from __future__ import annotations

import argparse
import json
import math
import os
import platform
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from offline_sph_model import Core, F32  # noqa: E402

GAME_ROOT = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))


def make_block(left: int, right: int, spacing: float) -> Core:
    c = Core(); c.params.gravity_cm_s2 = 0.0; c.params.viscosity = 0.0
    for sign in (-1, 1):
        d = left if sign < 0 else right
        for i in range(8 // d):
            for j in range(16 // d):
                for k in range(16 // d):
                    pos = np.array([sign * (i + 0.5) * d, (j + 0.5) * d - 8.0,
                                    (k + 0.5) * d - 8.0]) * spacing
                    c.add_lattice_grain(pos, [0, 0, 0], float(d), 1)
    return c


def uc(c: Core) -> float:
    s = c.density.astype(np.float64) / 1000.0
    return float(np.sum(c.mass.astype(np.float64) * 2.0 * ((s ** 6 - 1.0) / 6.0 + 1.0 / s - 1.0)))


def repro_mixed():
    c = make_block(2, 4, 1.0); c.compute_density_pressure()
    sel = np.max(np.abs(c.pos), axis=1) <= 2.01
    acc = c.step_forces(0.0)
    return {"n": c.n(), "rho_max_kg_m3": float(c.density.max()),
            "rho_jump_pct_over_rho0": 100.0 * (float(c.density.max()) / 1000.0 - 1.0),
            "P_max_Pa": float(c.pressure.max()), "B_Pa": 2000.0,
            "P_max_over_B": float(c.pressure.max()) / 2000.0,
            "central_max_accel_m_s2": float(0.01 * np.max(np.linalg.norm(acc[sel], axis=1))),
            "all_max_accel_m_s2": float(0.01 * np.max(np.linalg.norm(acc, axis=1))),
            "known_doc_values": {"central_accel_doc": 82.272283, "SPF_C1_3D_density_max": 0.5128,
                                 "SPF_C1_3D_P_over_B_max": 17.137, "SPF_C1_spurious_accel": 218.2},
            "failure_threshold": "interface density jump should be <=2% rho0 and spurious accel <=0.1 m/s^2 per SPF proposed thresholds"}


def repro_cfl_world():
    c = make_block(2, 4, 1.0); c.compute_density_pressure(); dt = 1.0 / 60.0
    k0 = float(np.sum(0.5 * c.mass * np.sum((c.vel * 0.01) ** 2, axis=1)))
    u0 = uc(c)
    n_sub = c.cfl_substep_count(dt); dts = float(F32(dt) / F32(n_sub))
    peak = float(c.density.max()); ac = adv = acc_r = nu_r = 0.0
    for k in range(n_sub):
        a = c.step_forces(dts)
        peak = max(peak, float(c.density.max()))
        for i in range(c.n()):
            h = 0.02 * float(c.radius[i])
            sound = math.sqrt(14.0) * (float(c.density[i]) / 1000.0) ** 3
            speed = float(np.sqrt(np.sum(c.vel[i] * c.vel[i]))) * 0.01
            accel = float(np.sqrt(np.sum(a[i] * a[i]))) * 0.01
            ac = max(ac, dts * sound / (0.4 * h))
            adv = max(adv, dts * speed / (0.4 * h))
            acc_r = max(acc_r, dts * math.sqrt(accel / (0.25 * h)))
            nu_r = max(nu_r, dts * float(c.params.viscosity) / (1000.0 * 0.125 * h * h))
        c.resolve_boundary()
        if k + 1 < n_sub:
            c.compute_density_pressure()
    c.compute_density_pressure()
    k1 = float(np.sum(0.5 * c.mass * np.sum((c.vel * 0.01) ** 2, axis=1)))
    u1 = uc(c)
    return {"scene": "E-world Block(2,4,1.0) dt=1/60", "n": c.n(), "substeps": n_sub,
            "dt_sub_s": dts, "peak_rho_kg_m3": peak, "K0_J": k0, "K1_J": k1,
            "Uc0_J": u0, "Uc1_J": u1, "delta_K_plus_Uc_J": (k1 + u1) - (k0 + u0),
            "cfl_ratio_acoustic": ac, "cfl_ratio_advection": adv,
            "cfl_ratio_acceleration": acc_r, "cfl_ratio_viscosity": nu_r,
            "doc_reference": {"substeps": 3, "dt_sub_s": 0.00555555569, "peak_rho": 1311.144,
                              "delta_K_plus_Uc_J": 0.6338166, "cfl_acoustic": 2.9283},
            "failure_threshold": "actual dt_sub must stay below local acoustic/advective/acceleration/viscous limits (ratios <=1; SPF proposed <=0.8)"}


def repro_column():
    c = Core(); c.params.gravity_cm_s2 = 0.0; c.params.viscosity = 0.0
    for sign in (-1, 1):
        d = 4
        for i in range(2):
            for j in range(4):
                for k in range(4):
                    c.add_lattice_grain(np.array([sign * (i + 0.5) * d, (j + 0.5) * d - 8.0,
                                                  (k + 0.5) * d - 8.0]), [0, 0, 0], float(d), 1)
    c.set_boundary([-8, -8, -8], [8, 8, 24]); c.params.gravity_cm_s2 = 980.0; c.params.viscosity = 0.018
    c.compute_density_pressure()
    subs = 0; ac = adv = acc_r = nu_r = 0.0; peak = 0.0; first_sleep = -1
    for step in range(120):
        c.compute_density_pressure()
        n_sub = c.cfl_substep_count(1.0 / 60.0)
        dts = float(F32(1.0 / 60.0) / F32(n_sub)); subs += n_sub
        for k in range(n_sub):
            a = c.step_forces(dts)
            for i in range(c.n()):
                h = 0.02 * float(c.radius[i])
                sound = math.sqrt(14.0) * (float(c.density[i]) / 1000.0) ** 3
                speed = float(np.sqrt(np.sum(c.vel[i] * c.vel[i]))) * 0.01
                accel = float(np.sqrt(np.sum(a[i] * a[i]))) * 0.01
                ac = max(ac, dts * sound / (0.4 * h))
                adv = max(adv, dts * speed / (0.4 * h))
                acc_r = max(acc_r, dts * math.sqrt(accel / (0.25 * h)))
                nu_r = max(nu_r, dts * float(c.params.viscosity) / (1000.0 * 0.125 * h * h))
            peak = max(peak, float(c.density.max()))
            c.resolve_boundary()
            if k + 1 < n_sub:
                c.compute_density_pressure()
        c.step_sleep(1.0 / 60.0)
        if first_sleep < 0 and c.n() < 64:
            first_sleep = step
    vmax = float(np.max(np.sqrt(np.sum(c.vel * c.vel, axis=1)))) if c.n() else 0.0
    return {"scene": "L-column Block(4,4,1.0) basin [-8,-8,-8..8,8,24] g=980 mu=.018 120 steps dt=1/60",
            "initial_n": 64, "remaining_active": c.n(), "first_sleep_frame": first_sleep,
            "vmax_final_cm_s": vmax, "substeps": subs, "peak_rho_kg_m3": peak,
            "cfl_ratio_acoustic": ac, "cfl_ratio_advection": adv,
            "cfl_ratio_acceleration": acc_r, "cfl_ratio_viscosity": nu_r,
            "doc_reference": {"remaining_active": 37, "substeps": 467, "vmax_m_s": 0.71409,
                              "acoustic": 6.2071, "advection": 1.3134, "acceleration": 2.0646,
                              "viscosity": 0.000125, "peak_rho": 2122.015},
            "note": "float reduction order differs from UE; peak rho/acoustic/accel/viscosity match doc, "
                    "remaining 47 vs doc 37 and advection ratio differ; qualifies non-settling + CFL violation"}


def repro_power():
    def power_pair(game: bool):
        pos = [np.array([0.0, 0, 0]), np.array([2.5, 0, 0])]
        vel = [np.array([30.0, 0, 0]), np.array([-10.0, 0, 0])]
        mass = [0.008, 0.064]; rad = [2.0, 4.0]
        pos_m = [p * 0.01 for p in pos]; vel_m = [v * 0.01 for v in vel]
        h = [2 * r * 0.01 for r in rad]
        def w(d, hh):
            return 315.0 / (64 * math.pi * hh ** 9) * (hh * hh - d * d) ** 3 if 0 < d < hh else 0.0
        def grad(diff, hh):
            d = float(np.linalg.norm(diff))
            if d <= 1e-12 or d >= hh: return np.zeros(3)
            return -945.0 / (32 * math.pi * hh ** 9) * (hh * hh - d * d) ** 2 * diff
        rho = [mass[i] * w(0.0, h[i]) + sum(mass[j] * w(float(np.linalg.norm(pos_m[i] - pos_m[j])), h[j])
                                             for j in range(2) if j != i) for i in range(2)]
        p = [2000.0 * ((rho[i] / 1000.0) ** 7 - 1.0) for i in range(2)]
        acc = [np.zeros(3), np.zeros(3)]
        for i in range(2):
            j = 1 - i
            diff = pos_m[i] - pos_m[j]
            hh = max(h) if game else max(h[i], h[j])
            g = grad(diff, hh)
            if game:
                acc[i] = -mass[j] * (p[i] + p[j]) / (rho[i] * rho[j]) * g
            else:
                acc[i] = -mass[j] * (p[i] / rho[i] ** 2 + p[j] / rho[j] ** 2) * g
        work = 0.0
        for i in range(2):
            j = 1 - i
            hh = h[j] if game else max(h[i], h[j])
            g = grad(pos_m[i] - pos_m[j], hh)
            drho = mass[j] * float(np.dot(g, vel_m[i] - vel_m[j]))
            work += mass[i] * float(np.dot(vel_m[i], acc[i])) + mass[i] * p[i] / rho[i] ** 2 * drho
        return work
    return {"fixture": "two grains r=2/4cm m=.008/.064kg d=2.5cm v=30/-10 cm/s; SI double",
            "game_R0_power_defect_W": power_pair(True),
            "spf_C1_power_defect_W": power_pair(False),
            "spf_doc_legacy_power_residual_relative": 1.4e-4,
            "failure_threshold": "consistent barotropic model requires instantaneous power identity ~0"}


def repro_topology():
    c = make_block(4, 4, 1.0); c.compute_density_pressure()
    u0 = uc(c); c.merge_pair(0, 1); c.compute_density_pressure(); u1 = uc(c)
    c.split_grain(0, 13); c.compute_density_pressure(); u2 = uc(c)
    return {"fixture": "coarse block 4/4, merge(0,1), split(0, seed 13)",
            "Uc_original_J": u0, "Uc_after_merge_J": u1, "delta_merge_J": u1 - u0,
            "Uc_after_split_J": u2, "delta_split_J": u2 - u1,
            "doc_reference": {"Uc_original_J": 2.253649, "Uc_after_merge_J": 2.275032,
                              "Uc_after_split_J_UE_seed13": 2.343095, "compensation_J": 0.0},
            "note": "split direction uses numpy RNG, not UE FRandomStream; delta_U nonzero either way"}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    out = {
        "gate": "AM-SPH-INTEGRATION-PREFLIGHT-1/C",
        "classification": "OFFLINE_MODEL_ONLY",
        "production_code_changed": False,
        "production_sph_stepping": "OFF",
        "base_sha": subprocess.check_output(["git", "-C", GAME_ROOT, "rev-parse", "9058f15d"]).decode().strip(),
        "environment": {"python": sys.version.split()[0], "numpy": np.__version__, "platform": platform.platform()},
        "reproducers": {
            "R1_mixed_resolution": repro_mixed(),
            "R2_cfl_world": repro_cfl_world(),
            "R3_rest_column": repro_column(),
            "R4_power_defect": repro_power(),
            "R5_topology_energy_jump": repro_topology(),
        },
    }
    out["blockers"] = [
        {"id": "SPH-B1", "category": "discretization", "title": "Mixed-resolution density/pressure/spurious acceleration",
         "reproducer": "R1_mixed_resolution", "owner_decision_required": True,
         "status": "OPEN_BLOCKER",
         "options": [
             {"id": "OPT-M1", "name": "Adopt SPF C1 symmetric pair-support force inside uniform patches",
              "physical_basis": "exact discrete gradient of U for fixed H; power identity cancels; still R0-like density estimator",
              "code_impact": "WaterSphCore.cpp StepForces coefficient; SPF candidate code only, no production port",
              "cost": "same one gradient per interacting pair, ~2 flops/pair; UE re-baseline of all pressure tests required",
              "risk": "does not fix mixed-interface density jump (SPF C1 FAIL: 0.5128 rho0, 17.137 B); changes force values",
              "decision": "owner SPH-PRESSURE-ENERGY-1"},
             {"id": "OPT-M2", "name": "Adopt SPF C2 uniform-patch policy + explicit refusal of overlapping mixed supports",
              "physical_basis": "same-resolution interacting patch only; refuse MIXED_RESOLUTION_UNSUPPORTED before physics publication; M/P/L exact on uniform split/merge, report delta_U/pressure jump",
              "code_impact": "policy guard in density/force step, split/merge/wake transitions, scheduler refusal path; production integration not started",
              "cost": "pair check + transition check (~O(pairs) bool), forecast/interval optional; requires Game tests/behavior changes",
              "risk": "changes allowed state space; cannot mix wake/coarsen resolutions in place; no physical cutting/thermal law modeled",
              "decision": "owner/Codex architecture; SPF C2 is verified reference only"},
             {"id": "OPT-M3", "name": "Research grad-h / truly resolution-consistent SPH formulation",
              "physical_basis": "consistent dp/dh term and kernel normalization; not established by SPF",
              "code_impact": "new model; outside preflight mandate", "cost": "high (research + implementation + validation)",
              "risk": "no accepted candidate; do not start", "decision": "defer"},
             {"id": "OPT-M4", "name": "Keep R0 baseline, diagnostics only",
              "physical_basis": "no change", "code_impact": "none", "cost": "0",
              "risk": "non-conservative formulation and mixed interface defect remain; no physical candidate claim",
              "decision": "baseline only; production stepping stays OFF"}]},
        {"id": "SPH-B2", "category": "integrator/step-control", "title": "CFL under-resolved on mixed support and long frames",
         "reproducer": "R2_cfl_world + R3_rest_column", "owner_decision_required": True,
         "status": "OPEN_BLOCKER",
         "options": [
             {"id": "OPT-C1", "name": "Local per-substep CFL scheduler (SPF Case I style)",
              "physical_basis": "dt_sub re-evaluated from min support H_min, current c(rho), vmax, amax, nu; SPF local/maxH ratio <=0.8",
              "code_impact": "Step/CflSubstepCount loop; carry work counters/refusals; adaptive substep count",
              "cost": "O(N) rescan per substep + more density/force passes; E-world acoustic ratio 2.93 implies ~3x substeps (~9 vs 3); column 6.2 implies ~6x; needs UE perf re-measure",
              "risk": "frame spikes if not scheduled/budgeted; changes test timing; integrator/step-control owner decision",
              "decision": "owner (integrator/step control)"},
             {"id": "OPT-C2", "name": "Narrow CflSubstepCount correction: use H_min and current extrema once per Step",
              "physical_basis": "min support governs acoustic limit; still conservative once-per-step selection",
              "code_impact": "replace HMax max with min support in WaterSphCore.cpp:219-230",
              "cost": "N grows by HMax/HMin (2x on 2/4 cm mixed) plus density/velocity effects; cheaper than OPT-C1",
              "risk": "still does not re-evaluate during substep / density growth within step; requires UE run to validate",
              "decision": "owner; possible first bounded fix after decision"},
             {"id": "OPT-C3", "name": "Reduce global fixed dt", "physical_basis": "uniformly smaller dt",
              "code_impact": "Params.FixedDtS/production clock", "cost": "up to 4x all steps for 1/240; no local adaptivity",
              "risk": "does not fix mixed-support worst case; changes global timing", "decision": "not recommended alone"},
             {"id": "OPT-C4", "name": "Keep diagnostic only; production stepping OFF", "physical_basis": "none",
              "code_impact": "none", "cost": "0", "risk": "stability not claimed", "decision": "baseline"}]},
        {"id": "SPH-B3", "category": "implementation/integrator", "title": "REST non-termination after D2 fix",
         "reproducer": "R3_rest_column (plus Gate B S2b 600-frame 27-grain bath)", "owner_decision_required": True,
         "status": "OPEN_BLOCKER",
         "options": [
             {"id": "OPT-R1", "name": "Freeze REST gate; keep production stepping OFF until force law/CFL decided",
              "physical_basis": "unresolved dynamics: vmax 11-71 cm/s > MicroSpeedCmS=1; residual allowance blocks forced sleep",
              "code_impact": "none", "cost": "0", "risk": "known-red tests remain red", "decision": "recommended preflight baseline"},
             {"id": "OPT-R2", "name": "Physical dissipation model (proper viscosity with thermal ledger)",
              "physical_basis": "explicit physical viscous stress converts kinetic energy into audited heat; current mu*10*W*Rel is tuned lump",
              "code_impact": "StepForces viscosity term + energy/enthalpy ledger + tests",
              "cost": "new kernel/tests; UE re-baseline; uncertain settling time", "risk": "changes dynamics; needs owner model decision",
              "decision": "owner SPH-PRESSURE-ENERGY-1"},
             {"id": "OPT-R3", "name": "Relax sleep criteria / add damping or clamps",
              "physical_basis": "none — masks instability; forbidden by mandate without energy accounting",
              "code_impact": "WaterSphCore sleep/damping", "cost": "low code, high integrity risk",
              "risk": "false green; violates no-hidden-damping rule", "decision": "NOT recommended"},
             {"id": "OPT-R4", "name": "Increase REST residual allowance / force hydrostatic merge",
              "physical_basis": "numerical approximation relaxation", "code_impact": "StepSleep bounds",
              "cost": "low", "risk": "weakens conservation semantics/tolerance; needs owner decision",
              "decision": "owner tolerance decision"}]},
        {"id": "SPH-B4", "category": "model/formulation", "title": "Legacy R0 common-H pair force non-conservative",
         "reproducer": "R4_power_defect", "owner_decision_required": True, "status": "OPEN_BLOCKER",
         "options": [
             {"id": "OPT-F1", "name": "C1 symmetric pair support inside uniform patches (with OPT-M2)",
              "physical_basis": "exact discrete energy gradient and power identity; SPF measured FD 1.42e-8, expansion 1.157e-6 J",
              "code_impact": "StepForces coefficient", "cost": "small per-pair; UE re-baseline",
              "risk": "mixed interface still fails; requires owner decision", "decision": "owner SPH-PRESSURE-ENERGY-1"},
             {"id": "OPT-F2", "name": "R1 fixed-H variational force (two kernel gradients per pair)",
              "physical_basis": "variational derivative for fixed per-particle H",
              "code_impact": "StepForces two grad calls per pair", "cost": "~2x pressure gradient work",
              "risk": "mixed support still not consistent; variable-h needs grad-h", "decision": "owner"},
             {"id": "OPT-F3", "name": "Keep R0 baseline", "physical_basis": "none claimed",
              "code_impact": "none", "cost": "0", "risk": "power defect measured", "decision": "baseline only"}]},
        {"id": "SPH-B5", "category": "discretization/semantics", "title": "Merge/Split discrete energy jump uncompensated",
         "reproducer": "R5_topology_energy_jump", "owner_decision_required": True, "status": "OPEN_BLOCKER",
         "options": [
             {"id": "OPT-T1", "name": "Adopt SPF C2 uniform-scope transition rule: report delta_U/pressure jump, compensation=0, not automatic adaptation",
              "physical_basis": "SPF-SPH-UNIFORM-PATCH-POLICY-1: exact M/P/L; discrete pressure/energy jump is discretization artifact; no invented credit",
              "code_impact": "Coarsen/Split/Wake transition path + telemetry", "cost": "transition checks + diagnostics",
              "risk": "cannot hide physical cutting/thermal work; owner needs to accept non-zero jump", "decision": "owner/Codex"},
             {"id": "OPT-T2", "name": "Add compensation ledger credit", "physical_basis": "would require physical cutting/resolution-change law (NOT_MODELED)",
              "code_impact": "ledger/energy", "cost": "medium", "risk": "invented conservation credit; SPF explicitly rejects",
              "decision": "not recommended"},
             {"id": "OPT-T3", "name": "Keep current merge/split behavior and report delta as diagnostic",
              "physical_basis": "no change", "code_impact": "none", "cost": "0", "risk": "jump remains unexplained in conservation claim",
              "decision": "baseline"}]},
    ]
    out["summary"] = {
        "blockers_open": [b["id"] for b in out["blockers"]],
        "production_code_changes": 0,
        "reason_no_narrow_code_fix": [
            "Only proven implementation bugs found in Gate A were already fixed before this session (D2 100^5, AM-01 additive volume); re-verified offline.",
            "Remaining blockers change model/formulation/integrator/tolerances/state-space semantics -> require explicit owner decision per mandate.",
            "No exclusive UE/UBT slot (LEASE_BLOCKED): any source change would be uncompilable/unverifiable in this session.",
            "Production SPH stepping stays OFF.",
        ],
        "handoff_to_codex": "Choose one owner decision bundle: (M2+C1/F1+CFL OPT-C2 local scheduler then UE re-baseline) or keep diagnostics-only. Reproducers R1-R5 are small and executable offline.",
    }
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=2)
    print("Gate C reproducers/options written:", args.out)
    print(json.dumps({k: v for k, v in out["reproducers"].items()}, indent=2, default=str)[:4000])


if __name__ == "__main__":
    main()
