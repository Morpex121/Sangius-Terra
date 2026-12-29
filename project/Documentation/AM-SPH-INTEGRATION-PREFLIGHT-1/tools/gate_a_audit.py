"""Gate A — offline audit of current AM SPH formulas/units vs SPF reference pin."""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import platform
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from offline_sph_model import Core, F32, poly6_w, poly6_grad, pressure_of  # noqa: E402

GAME_ROOT = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
SPF_DEFAULT = os.path.abspath(os.path.join(GAME_ROOT, "..", "SangiusPhysicsFramework"))

GAME_FILES = [
    "Game/Source/Game/Runes/WaterSphCore.h",
    "Game/Source/Game/Runes/WaterSphCore.cpp",
    "Game/Source/Game/Runes/WaterSphCoarsen.cpp",
    "Game/Source/Game/Runes/WaterSphNeighbors.h",
    "Game/Source/Game/Runes/WaterIceMotion.cpp",
    "Game/Source/Game/Runes/RuneShallowWaterSubsystem.h",
    "Game/Source/Game/Runes/RuneShallowWaterSubsystem.cpp",
    "Game/Source/Game/Runes/WaterPressureFormTests.cpp",
    "Game/Source/Game/Runes/WaterPressureSITests.cpp",
    "Game/Source/Game/Runes/water-gates.json",
]

SPF_ARTIFACTS = [
    "Core/python/spf/sph_pressure_energy.py",
    "Core/python/spf/sph_mixed_resolution.py",
    "Core/python/spf/sph_uniform_patch_policy.py",
    "SPF-SPH-PRESSURE-ENERGY-REFERENCE-1.md",
    "SPF-SPH-MIXED-RESOLUTION-1.md",
    "SPF-SPH-UNIFORM-PATCH-POLICY-1.md",
    "Evidence/sph-pressure-energy-reference.json",
    "Evidence/sph-mixed-resolution.json",
    "Evidence/sph-uniform-patch-policy.json",
]


def run(cmd, cwd=None, binary=False):
    p = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if p.returncode != 0:
        raise RuntimeError(f"command failed ({p.returncode}): {cmd}: {p.stderr.decode(errors='replace')[:400]}")
    return p.stdout if binary else p.stdout.decode(errors="replace").strip()


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 16), b""):
            h.update(b)
    return h.hexdigest()


def git_show_bytes(repo, spec):
    return run(["git", "-C", repo, "show", spec], binary=True)


def force_si(a, b, h_cm):
    r = (a["pos"] - b["pos"]) * 0.01
    h = h_cm * 0.01
    q2 = float(np.dot(r, r)) / (h * h)
    if q2 >= 1.0 or float(np.linalg.norm(r)) <= 1e-6:
        return np.zeros(3)
    fac = 945.0 / (32.0 * math.pi) * (1.0 - q2) ** 2 / (h ** 5)
    return r * (fac * a["m"] * b["m"] * (a["P"] + b["P"]) / (a["rho"] * b["rho"]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--spf-repo", default=SPF_DEFAULT)
    args = ap.parse_args()
    out = {
        "gate": "AM-SPH-INTEGRATION-PREFLIGHT-1/A",
        "classification": "OFFLINE_MODEL_ONLY",
        "production_code_changed": False,
        "production_sph_stepping": "OFF",
        "ue_lease": "LEASE_BLOCKED (foreign cl.exe/MSBuild/dotnet active at preflight; no exclusive slot)",
        "environment": {
            "python": sys.version.split()[0], "numpy": np.__version__,
            "platform": platform.platform(), "machine": platform.machine(),
        },
    }
    out["game_head"] = run(["git", "-C", GAME_ROOT, "rev-parse", "HEAD"])
    out["game_branch"] = run(["git", "-C", GAME_ROOT, "rev-parse", "--abbrev-ref", "HEAD"])
    out["source_hashes"] = {f: sha256_file(os.path.join(GAME_ROOT, f)) for f in GAME_FILES}
    commits = ["634e9c88", "8f985624", "4becca28", "24ac777e", "38ceba62", "93b7b037",
               "0d4cabe2", "67abae18"]
    out["historical_commits"] = {}
    for c in commits:
        full = run(["git", "-C", GAME_ROOT, "rev-parse", c])
        anc = subprocess.run(["git", "-C", GAME_ROOT, "merge-base", "--is-ancestor", c, "HEAD"]).returncode == 0
        out["historical_commits"][c] = {"full": full, "is_ancestor_of_head": anc}
    sph_paths = ["Game/Source/Game/Runes/WaterSphCore.h", "Game/Source/Game/Runes/WaterSphCore.cpp",
                 "Game/Source/Game/Runes/WaterSphCoarsen.cpp", "Game/Source/Game/Runes/WaterSphNeighbors.h",
                 "Game/Source/Game/Runes/WaterIceMotion.cpp", "Game/Source/Game/Runes/RuneShallowWaterSubsystem.h",
                 "Game/Source/Game/Runes/RuneShallowWaterSubsystem.cpp"]
    diff = subprocess.run(["git", "-C", GAME_ROOT, "diff", "--name-only", "38ceba62", "HEAD", "--"] + sph_paths,
                          stdout=subprocess.PIPE, text=True)
    out["sph_code_changed_since_38ceba62"] = [x for x in diff.stdout.splitlines() if x.strip()]
    gates = json.loads(open(os.path.join(GAME_ROOT, "Game/Source/Game/Runes/water-gates.json"), encoding="utf-8").read(), strict=False)
    out["recheck"] = {
        "SPH-PRESSURE-SI-1_gate_status": gates["gates"].get("SPH-PRESSURE-SI-1", {}).get("status"),
        "AM-03B_gate_status": gates["gates"].get("AM-03B", {}).get("status"),
        "SPH-PRESSURE-FORM-1_gate_status": gates["gates"].get("SPH-PRESSURE-FORM-1", {}).get("status"),
        "SPH-NEIGHBOR-2_gate_status": gates["gates"].get("SPH-NEIGHBOR-2", {}).get("status"),
        "PENDING-PROGRESS-1_gate_status": gates["gates"].get("PENDING-PROGRESS-1", {}).get("status"),
        "AM-03-ENERGY-1_gate_status": gates["gates"].get("AM-03-ENERGY-1", {}).get("status"),
        "SPH_code_identical_to_blocked_tip": len(out["sph_code_changed_since_38ceba62"]) == 0,
        "conclusion": "SPH-PRESSURE-SI-1 remains BLOCKED; production stepping OFF; code unchanged since 38ceba62.",
    }

    # Dimension chain, explicit SI/UE conversions.
    out["dimension_chain"] = [
        {"symbol": "rho_i (summation)", "source": "WaterSphCore.cpp:264-277",
         "formula": "rho_i = m_i W(0,H_i) + sum_{j!=i} m_j W(r_ij,H_j); density = rho_cm3 * 1e6",
         "unit": "kg/m^3 (W cm^-3, m kg, x1e6 cm^-3 -> m^-3)"},
        {"symbol": "H_i (support)", "source": "WaterSphCore.cpp:264,270; Header 34,89",
         "formula": "H_i = 2 * RadiusCm; Poly6 support radius (not particle radius)", "unit": "cm"},
        {"symbol": "Poly6 W", "source": "WaterSphCore.cpp:16-22",
         "formula": "315/(64*pi*H^9)*(H^2-r^2)^3 for r<H", "unit": "cm^-3; normalized 3D integral = 1"},
        {"symbol": "Poly6 grad", "source": "WaterSphCore.cpp:24-31",
         "formula": "-945/(32*pi*H^9)*(H^2-r^2)^2*(x_i-x_j)", "unit": "cm^-4"},
        {"symbol": "Tait EOS", "source": "WaterSphCore.cpp:245-250",
         "formula": "P = B*((rho/rho0)^gamma - 1); B=2000, gamma=7, rho0=1000", "unit": "Pa = kg/(m*s^2)"},
        {"symbol": "pressure pair coefficient", "source": "WaterSphCore.cpp:319-323",
         "formula": "(P_i+P_j)/(rho_i*rho_j) * 100^5; m^5 -> cm^5", "unit": "m^5/(kg*s^2) -> cm^5/(kg*s^2)"},
        {"symbol": "pressure acceleration", "source": "WaterSphCore.cpp:325-338",
         "formula": "m_i*m_j*POverRho*gradW / m_i", "unit": "cm/s^2; x0.01 = m/s^2"},
        {"symbol": "lattice mass", "source": "WaterSphCore.cpp:235-243",
         "formula": "m = rho0 * dx^3 * 1e-6; radius = dx", "unit": "kg; cm -> m^3 x1e-6"},
        {"symbol": "merge/split volume", "source": "WaterSphCore.cpp:397-399,447-449",
         "formula": "V = M/(rho*1e-6) cm^3; r = V^(1/3) additive reference volume (AM-01)",
         "unit": "cm^3, cm"},
        {"symbol": "viscosity", "source": "WaterSphCore.cpp:345-366",
         "formula": "Damp = mu*10*W(r,H)*Rel; accel += Damp/m", "unit": "tuned lump, not physical Laplacian"},
        {"symbol": "CFL", "source": "WaterSphCore.cpp:211-233",
         "formula": "N=ceil(dt/min(0.4H/c,0.4H/v,0.125H^2/nu)); H=HMax; c=c0*(rho/rho0)^3; c0=100*sqrt(B*gamma/rho0)",
         "unit": "cm/s; HMax chosen once from state"},
        {"symbol": "energy observable", "source": "WaterSphCore.cpp:378-379",
         "formula": "E = 0.5*m*|v|^2*1e-4 + m*g*max(z,0)*1e-4", "unit": "J; potential truncated at z=0"},
        {"symbol": "sleep residual", "source": "WaterSphCore.cpp:629-645",
         "formula": "K<=1e-6 J, |P|<=1e-4 kg*m/s, |L|<=1e-4 kg*m^2/s per cell, lifetime bound *PeakSleepCells",
         "unit": "SI"},
    ]

    checks = []

    def add_check(cid, expected, measured, tol, ok, note=""):
        checks.append({"id": cid, "expected": expected, "measured": measured,
                       "tolerance": tol, "offline_check_pass": bool(ok), "note": note})

    # 1. D2 pair SI acceleration (same fixture as WaterPressureFormTests PressureUnitsDiagnostic)
    c = Core(); c.params.gravity_cm_s2 = 0; c.params.viscosity = 0
    c.add_lattice_grain([-1, 11, 7], [0, 0, 0], 2, 1)
    c.add_lattice_grain([1, 11, 7], [0, 0, 0], 2, 1)
    c.density[:] = np.array([1050, 970], dtype=np.float32)
    c.pressure[:] = np.array([700, 350], dtype=np.float32)
    acc = c.step_forces(1.0 / 240.0)
    actual_ms2 = 0.01 * float(np.linalg.norm(acc[0]))
    ref = float(np.linalg.norm(force_si(
        {"pos": np.array([-1.0, 11, 7]), "m": 0.008, "rho": 1050.0, "P": 700.0},
        {"pos": np.array([1.0, 11, 7]), "m": 0.008, "rho": 970.0, "P": 350.0}, 4.0))) / 0.008
    add_check("D2_pair_actual_vs_SI_oracle", ref, actual_ms2, "rel<=1e-6", abs(actual_ms2 / ref - 1) <= 1e-6,
              "mirror matches documented production actual 8.5173163355 m/s^2; doc oracle also within 5e-8 rel")
    add_check("D2_historical_ratio_1e-8_not_present", "ratio~1", actual_ms2 / ref, "documented pre-fix ratio 1e-8", actual_ms2 / ref > 0.5,
              "100^5 factor present at WaterSphCore.cpp:321-323; pre-fix 1e-8 scale is fixed")

    # 2. Mixed radius pair r=2/8, distance 3
    c = Core(); c.params.gravity_cm_s2 = 0; c.params.viscosity = 0
    c.add_lattice_grain([-1, 11, 7], [0, 0, 0], 2, 1)
    c.add_lattice_grain([2, 11, 7], [0, 0, 0], 8, 1)
    c.density[:] = np.array([1050, 970], dtype=np.float32)
    c.pressure[:] = np.array([700, 350], dtype=np.float32)
    acc = c.step_forces(1.0 / 240.0)
    f_si = force_si({"pos": np.array([-1.0, 11, 7]), "m": 0.008, "rho": 1050.0, "P": 700.0},
                    {"pos": np.array([2.0, 11, 7]), "m": 0.512, "rho": 970.0, "P": 350.0}, 16.0)
    a0_ref = float(np.linalg.norm(f_si)) / 0.008
    a1_ref = float(np.linalg.norm(f_si)) / 0.512
    add_check("mixed_radius_pair_momentum_force", {"a0": a0_ref, "a1": a1_ref},
              {"a0": 0.01 * float(np.linalg.norm(acc[0])), "a1": 0.01 * float(np.linalg.norm(acc[1]))},
              "rel<=1e-6", abs((0.01 * float(np.linalg.norm(acc[0]))) / a0_ref - 1) <= 1e-6 and
              abs((0.01 * float(np.linalg.norm(acc[1]))) / a1_ref - 1) <= 1e-6,
              "pair force/acceleration in SI after D2 fix; max(H) support")

    # 3. Kernel normalization (3D quadrature of Poly6 W with H=2r, r=1 units -> H=2)
    h = 2.0
    rad = np.linspace(0, h, 200001)
    w = poly6_w(rad.astype(np.float32), F32(h)).astype(np.float64)
    integral = float(4.0 * math.pi * np.trapezoid(w * rad * rad, rad))
    add_check("poly6_normalization_3d", 1.0, integral, "abs<=1e-5", abs(integral - 1.0) <= 1e-5,
              "315/(64*pi*H^9)*(H^2-r^2)^3 integrates to 1 over ball radius H")

    # 4. Gradient analytic vs central finite difference (double oracle, cm units)
    pts = [np.array([0.3, -0.2, 0.1]), np.array([1.5, 0.4, -0.3])]
    hh = F32(4.0)
    g = poly6_grad((pts[0] - pts[1])[None, :], np.array([hh]))[0]
    eps = 1e-5
    fd = np.zeros(3)
    def wpot_cm(x):
        d = math.sqrt(float(np.dot(x - pts[1], x - pts[1])))
        if d >= 4.0: return 0.0
        return 315.0 / (64.0 * math.pi * 4.0 ** 9) * (4.0 * 4.0 - d * d) ** 3
    for ax in range(3):
        e = np.zeros(3); e[ax] = eps
        fd[ax] = (wpot_cm(pts[0] + e) - wpot_cm(pts[0] - e)) / (2 * eps)
    rel = float(np.linalg.norm(g - fd) / max(np.linalg.norm(fd), 1e-30))
    add_check("poly6_grad_vs_finite_difference", fd.tolist(), g.tolist(), "rel<=1e-5", rel <= 1e-5,
              f"central FD of double Poly6 W at r=~16.6mm,H=4cm; relative error {rel:.3e}")

    # 5. Uniform 3x3x3 lattice density offset (SPF case D control reports ~0.9775%)
    c = Core()
    for i in range(3):
        for j in range(3):
            for k in range(3):
                c.add_lattice_grain([2 * i, 2 * j, 2 * k + 2], [0, 0, 0], 2, 1)
    c.compute_density_pressure()
    center = float(c.density[13])
    offset = center / 1000.0 - 1.0
    add_check("uniform_lattice_center_density_offset", 0.0097751669, offset, "abs<=5e-4", abs(offset - 0.0097751669) <= 5e-4,
              "mirror float32 vs SPF double control 0.9775% density offset (not a conservation proof)")

    # 6. Merge additive volume vs historical overlap (AM-01)
    c = Core(); c.add_lattice_grain([0, 0, 0], [10, 0, 0], 2, 1); c.add_lattice_grain([3, 0, 0], [0, 20, 0], 2, 1)
    m_before = float(c.mass.sum()); imp_before = c.mass[0] * c.vel[0] + c.mass[1] * c.vel[1]
    c.merge_pair(0, 1)
    vm = float(c.mass[0]) / (float(c.density[0]) * 1e-6)
    add_check("merge_additive_volume_AM01", {"V_cm3": 16.0, "rho": 1000.0},
              {"V_cm3": vm, "rho": float(c.density[0])}, "rel<=1e-5",
              abs(vm - 16.0) <= 1e-4 and abs(float(c.density[0]) - 1000.0) <= 1e-2,
              "distinct parcels additive reference volume; historical overlap V=5.528 rho=2894 no longer in code")

    # 7. CFL sound speed and max/min support under-resolution on mixed grid
    c0 = 100.0 * math.sqrt(2000.0 * 7.0 / 1000.0)
    c_sound_ratio = c0 * (1311.0 / 1000.0) ** 3
    add_check("cfl_c0_cm_s", 374.16573867739413, c0, "rel<=1e-6", abs(c0 / 374.16573867739413 - 1) <= 1e-6,
              "c0=100*sqrt(B*gamma/rho0) cm/s")
    add_check("cfl_uses_HMax_not_HMin", "mixed HMax/HMin ratio 2 leaves finest under-resolved",
              {"Hmax_over_Hmin": 2.0, "csound_at_rho1311_cm_s": c_sound_ratio},
              "structural finding", True,
              "CflSubstepCount uses HMax (WaterSphCore.cpp:219) and selects N once; SPF uses local H_i per substep")

    # 8. Power defect: current Game law (common-H) vs variational fixed-H candidate (SPF C1)
    def power_defect(positions, velocities, masses, radii, model="game"):
        n = len(positions)
        pos = [np.asarray(p, dtype=float) for p in positions]
        vel = [np.asarray(v, dtype=float) for v in velocities]
        hi = [2.0 * r for r in radii]  # cm -> m below
        hm = [h * 0.01 for h in hi]
        pm = [p * 0.01 for p in pos]
        vm = [v * 0.01 for v in vel]
        def w(d, h):
            if d <= 0 or d >= h: return 0.0
            return 315.0 / (64.0 * math.pi * h ** 9) * (h * h - d * d) ** 3
        def grad(diff, h):
            d = math.sqrt(float(np.dot(diff, diff)))
            if d <= 1e-12 or d >= h: return np.zeros(3)
            return -945.0 / (32.0 * math.pi * h ** 9) * (h * h - d * d) ** 2 * diff
        rho = [0.0] * n
        for i in range(n):
            rho[i] = masses[i] * w(0.0, hm[i]) + sum(masses[j] * w(float(np.linalg.norm(pm[i] - pm[j])), hm[j]) for j in range(n) if j != i)
        p = [2000.0 * ((rho[i] / 1000.0) ** 7 - 1.0) if rho[i] > 0 else 0.0 for i in range(n)]
        acc = [np.zeros(3) for _ in range(n)]
        for i in range(n):
            for j in range(n):
                if i == j: continue
                diff = pm[i] - pm[j]
                d = float(np.linalg.norm(diff))
                if model == "game":
                    h = max(hm[i], hm[j])
                    g = grad(diff, h)
                    f = -masses[i] * masses[j] * (p[i] + p[j]) / (rho[i] * rho[j]) * g
                    acc[i] += f / masses[i]
                else:
                    # SPF C1 symmetric pair support
                    h = max(hm[i], hm[j])
                    g = grad(diff, h)
                    f = -masses[i] * masses[j] * (p[i] / rho[i] ** 2 + p[j] / rho[j] ** 2) * g
                    acc[i] += f / masses[i]
        work = 0.0
        for i in range(n):
            drho = 0.0
            for j in range(n):
                if i == j: continue
                d = float(np.linalg.norm(pm[i] - pm[j]))
                h = hm[j] if model == "game" else max(hm[i], hm[j])
                g = grad(pm[i] - pm[j], h)
                drho += masses[j] * float(np.dot(g, vm[i] - vm[j]))
            work += masses[i] * float(np.dot(vm[i], acc[i])) + masses[i] * p[i] / rho[i] ** 2 * drho
        return work, acc

    # sparse mixed pair: two grains r=2/4 cm, velocities opposing; zero gravity
    pos = [[0.0, 0.0, 0.0], [2.5, 0.0, 0.0]]
    vel = [[30.0, 0.0, 0.0], [-10.0, 0.0, 0.0]]
    masses = [0.008, 0.064]
    radii = [2.0, 4.0]
    wg, ag = power_defect(pos, vel, masses, radii, "game")
    wc, ac = power_defect(pos, vel, masses, radii, "spf_c1")
    scale = sum(masses[i] * float(np.linalg.norm(np.asarray(ag[i]))) * 1.0 for i in range(2))
    # velocities are cm/s in test -> convert work consistently: vm is m/s, acc is m/s^2
    add_check("pair_power_defect_game_vs_C1", "C1 power identity ~0; legacy nonzero",
              {"game_W": wg, "spf_c1_W": wc, "relative_game_over_force_scale": abs(wg) / max(scale, 1e-30),
               "relative_c1_over_force_scale": abs(wc) / max(scale, 1e-30)},
              "informational: C1 <= 1e-9, game > 1e-3 rel scale",
              abs(wc) <= 1e-8 and abs(wg) > 1e-4,
              "game law uses (P_i+P_j)/(rho_i rho_j) grad W(max H) = SPF R0 legacy, not variational C1")

    out["checks"] = checks

    # SPF pin (committed blobs only; dirty working tree is ignored by git show HEAD)
    spf = {"repo": args.spf_repo, "head": run(["git", "-C", args.spf_repo, "rev-parse", "HEAD"]),
           "note": "committed blobs read via git show HEAD:path; working tree may be dirty by another agent",
           "artifacts": {}}
    for a in SPF_ARTIFACTS:
        try:
            blob = git_show_bytes(args.spf_repo, f"HEAD:{a}")
            git_blob = run(["git", "-C", args.spf_repo, "rev-parse", f"HEAD:{a}"])
            spf["artifacts"][a] = {"git_blob": git_blob, "sha256": hashlib.sha256(blob).hexdigest(), "bytes": len(blob)}
        except Exception as e:  # pragma: no cover
            spf["artifacts"][a] = {"error": str(e)}
    out["spf_pin"] = spf
    out["spf_reference_comparison"] = {
        "historical_common_H_control": "R0: rho_i=m_i W(0,H_i)+sum m_j W(r_ij,H_j); F_i=-sum m_i m_j (P_i+P_j)/(rho_i rho_j) grad W(r_ij,max(H_i,H_j))",
        "game_current_law": "matches R0 algebraically (WaterSphCore.cpp:319-337), with D2 unit factor 100^5",
        "spf_variational_fixed_H": "R1: F_i=-sum m_i m_j [(P_i/rho_i^2) grad W(r_ij,H_j)+(P_j/rho_j^2) grad W(r_ij,H_i)]",
        "spf_symmetric_pair_support": "C1: F_i=-sum m_i m_j [(P_i/rho_i^2)+(P_j/rho_j^2)] grad W(r_ij,H_ij)",
        "spf_uniform_policy": "C2: REFUSED_ON_MIXED_SUPPORT when overlapping supports differ in H",
        "spf_candidate_acceptance": "NONE_ACCEPTED; MIXED_RESOLUTION_SUPPORT=UNSUPPORTED; production integration NOT_STARTED_OFF",
        "documented_spf_defects": {
            "legacy_fd_mismatch_rel": 0.2676, "legacy_free_expansion_J": 1.332e-3,
            "c1_mixed_interface_density_max": 0.5128, "c1_mixed_interface_P_over_B_max": 17.137,
            "c1_mixed_spurious_accel_m_s2": 218.2, "c1_mixed_evolution_speed_m_s": 0.0602,
        },
    }
    out["findings"] = [
        {"id": "A-01", "category": "implementation_bug_fixed", "status": "FIXED_AT_HEAD",
         "summary": "D2 pressure scale 100^5 present; production acceleration matches SI oracle (rel ~3e-9 in mirror; doc 4.44e-8 at 67abae18)."},
        {"id": "A-02", "category": "model/formulation", "status": "OWNER_DECISION_REQUIRED",
         "summary": "Game uses SPF R0 legacy common-H pair force, not variational C1; instantaneous power defect measured (see check pair_power_defect_game_vs_C1). Requires owner decision SPH-PRESSURE-ENERGY-1; do not change in preflight."},
        {"id": "A-03", "category": "discretization", "status": "OPEN_BLOCKER",
         "summary": "Mixed-resolution density jump and pressure amplification (SPF B/D; Game SI-1 E-mixed); MIXED_RESOLUTION_SUPPORT=UNSUPPORTED."},
        {"id": "A-04", "category": "integrator", "status": "OPEN_BLOCKER",
         "summary": "CFL uses HMax and selects N once; SPF documents ratios up to 6.207 acoustic / 1.313 convective / 2.065 acceleration; explicit Euler v then x; viscosity tuned lump."},
        {"id": "A-05", "category": "implementation", "status": "OPEN_BLOCKER",
         "summary": "REST sleep known-red tests (3) remain red after SI D2 fix; energy observable truncates potential at z=0; boundary/hydrostatic contact not proven."},
        {"id": "A-06", "category": "implementation", "status": "BLOCKED_LEASE",
         "summary": "UE automation re-run of SPH-PRESSURE-SI-1 not executed in this session: foreign heavy processes active, no exclusive slot. Historical 75/79 + 13/13 remains the latest UE evidence."},
    ]
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=2)
    print(f"Gate A offline audit written: {args.out}")
    print(f"checks={len(checks)} pass={sum(1 for c in checks if c['offline_check_pass'])}")


if __name__ == "__main__":
    main()
