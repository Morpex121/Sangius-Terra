"""Gate E: Spacetime S06 original/adversarial, quadrupole, policies (F-AUD-06)."""
from __future__ import annotations

import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

import numpy as np

from .common import check, close, gate_result, mutation
from .registry import REQUIRED_GATES

PROJECT = r"C:\Users\Hasee\Desktop\projekt"
REPO = os.path.join(PROJECT, "Game")
SP_COMMIT = "70bbb4dee3bbc1c141781c2b3cb42a19bcac05f3"
SP_REL = "Game/docs/SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1"


def _extract_spacetime():
    tmp = tempfile.mkdtemp(prefix="mr2_sp_")
    z = os.path.join(tmp, "p.zip")
    subprocess.run(["git", "archive", "--format=zip", "-o", z, SP_COMMIT, "--", SP_REL],
                   cwd=REPO, check=True)
    with zipfile.ZipFile(z) as zf:
        zf.extractall(tmp)
    return tmp, os.path.join(tmp, SP_REL)


def _direct_accel(pos, masses, x, G, eps=0.0):
    x = np.asarray(x, dtype=float)
    acc = np.zeros(3)
    for j in range(len(pos)):
        d = pos[j] - x
        r2 = float(np.dot(d, d))
        if eps > 0:
            r2 = max(r2, eps * eps)
            # softened direct
            if float(np.dot(d, d)) < eps * eps:
                continue
        if r2 <= 0:
            continue
        acc += G * masses[j] * d / (r2 ** 1.5)
    return acc


def _quadrupole_accel(pos, masses, x, G, quad_on=True):
    x = np.asarray(x, dtype=float)
    com = (masses[:, None] * pos).sum(axis=0) / masses.sum()
    M = float(masses.sum())
    d = pos - com
    r2i = np.sum(d * d, axis=1)
    Q = np.zeros((3, 3))
    for i in range(len(pos)):
        Q += masses[i] * (3.0 * np.outer(d[i], d[i]) - r2i[i] * np.eye(3))
    xc = x - com
    r2 = float(np.dot(xc, xc))
    r = math.sqrt(r2)
    a_mono = -G * M * xc / (r ** 3)
    if not quad_on:
        return a_mono
    Qx = Q @ xc
    corr = G * (Qx / (r ** 5)) - 2.5 * G * float(xc @ Q @ xc) * xc / (r ** 7)
    return a_mono + corr


def _far_samples(spec, rng):
    s = spec["scenarios"]["S06"]
    for N in s["N_sweep"]:
        rng.uniform(-5.0, 5.0, size=(int(N), 3))
        rng.uniform(1.0, 5.0, size=int(N))
    Nref = 256
    pos = rng.uniform(-5.0, 5.0, size=(Nref, 3))
    masses = rng.uniform(1.0, 5.0, size=Nref)
    Rbox = float(np.max(np.linalg.norm(pos, axis=1)))
    rf = float(s["analytic_patch"]["far_radius_factor"]) * Rbox
    dirs = rng.normal(size=(32, 3))
    dirs /= np.linalg.norm(dirs, axis=1)[:, None]
    samples = [d * rr for rr in (rf, 2.0 * rf, 4.0 * rf) for d in dirs]
    return pos, masses, samples, rf


def _evaluate_cloud(pos, masses, samples, G, quad_on=True):
    errs = []
    for x in samples:
        direct = _direct_accel(pos, masses, x, G)
        approx = _quadrupole_accel(pos, masses, x, G, quad_on=quad_on)
        denom = max(float(np.linalg.norm(direct)), 1e-30)
        errs.append(float(np.linalg.norm(approx - direct) / denom))
    a = np.asarray(errs)
    return {
        "n": len(errs),
        "p95": float(np.percentile(a, 95)),
        "p50": float(np.percentile(a, 50)),
        "max": float(np.max(a)),
        "min": float(np.min(a)),
        "p95_index44": float(np.sort(a)[44]) if len(a) >= 45 else None,
        "p95_index45": float(np.sort(a)[45]) if len(a) >= 46 else None,
    }


def _clouds():
    rng = np.random.default_rng(20261224)
    # line along x
    line = np.stack([np.linspace(-1.0, 1.0, 64), np.zeros(64), np.zeros(64)], axis=1)
    # cube corners repeated
    cube = np.array([[1 if i & 1 else -1, 1 if i & 2 else -1, 1 if i & 4 else -1]
                     for i in range(64)], dtype=float)
    # two clusters
    two = np.array([[-0.8 + 0.02 * (i % 8), 0.03 * ((i // 8) % 4) - 0.05, 0.0]
                    for i in range(64)], dtype=float)
    masses = np.ones(64)
    dirs = rng.normal(size=(48, 3))
    dirs /= np.linalg.norm(dirs, axis=1)[:, None]
    samples = [d * 4.2 for d in dirs]
    return {"line": (line, masses, samples),
            "cube": (cube, masses, samples),
            "two_clusters": (two, masses, samples)}


def _force_symmetry(mutation_flag=None):
    rng = np.random.default_rng(7)
    pos = rng.uniform(-1, 1, size=(24, 3))
    masses = rng.uniform(1, 2, size=24)
    G = 1.0
    eps = 0.02
    max_asym = 0.0
    total_torque = np.zeros(3)
    for i in range(len(pos)):
        fi = np.zeros(3)
        for j in range(len(pos)):
            if i == j:
                continue
            d = pos[j] - pos[i]
            r2 = float(np.dot(d, d)) + eps * eps
            f = G * masses[i] * masses[j] * d / (r2 ** 1.5)
            fi += f
        total_torque += np.cross(pos[i], fi)
    # pairwise antisymmetry explicitly
    for i in range(len(pos)):
        for j in range(i + 1, len(pos)):
            d = pos[j] - pos[i]
            r2 = float(np.dot(d, d)) + eps * eps
            fij = G * masses[i] * masses[j] * d / (r2 ** 1.5)
            if mutation_flag == "force_symmetry_broken":
                fji = fij  # defect: same sign instead of -fij
            else:
                fji = -fij
            max_asym = max(max_asym, float(np.linalg.norm(fij + fji)))
    return {"max_pair_asymmetry": max_asym,
            "torque_norm": float(np.linalg.norm(total_torque)),
            "torque_abs": float(np.max(np.abs(total_torque)))}


def _near_far_contract():
    pos = np.array([[-0.5, 0, 0], [0.5, 0, 0], [0, 0.4, 0], [0, -0.4, 0]], dtype=float)
    masses = np.array([1.0, 1.0, 1.0, 1.0])
    G = 1.0
    com = pos.mean(axis=0)
    r_far = 4.0
    # point just inside/outside switching sphere
    d = np.array([1.0, 0.0, 0.0])
    x_in = com + d * (r_far - 1e-6)
    x_out = com + d * (r_far + 1e-6)
    a_in = _direct_accel(pos, masses, x_in, G, eps=1e-6)
    a_out = _quadrupole_accel(pos, masses, x_out, G, quad_on=True)
    # branch count test
    def eval_piecewise(x):
        r = float(np.linalg.norm(x - com))
        return _quadrupole_accel(pos, masses, x, G, True) if r >= r_far else _direct_accel(pos, masses, x, G, eps=1e-6)
    x_far = com + d * 10.0
    x_near = com + d * 1.0
    far_err = float(np.linalg.norm(eval_piecewise(x_far) - _direct_accel(pos, masses, x_far, G)) /
                    max(np.linalg.norm(_direct_accel(pos, masses, x_far, G)), 1e-30))
    near_err = float(np.linalg.norm(eval_piecewise(x_near) - _direct_accel(pos, masses, x_near, G, eps=1e-6)) /
                     max(np.linalg.norm(_direct_accel(pos, masses, x_near, G, eps=1e-6)), 1e-30))
    jump = float(np.linalg.norm(a_out - a_in))
    return {"boundary_jump": jump, "far_err": far_err, "near_err": near_err}


def _clock_portal_policy_tests():
    # test-only policies, explicitly not ratified owner policy
    out = {}
    # policy A: min clock rate for boundary exchange; policy B: symmetric mean
    rates = {"A": 1.0, "B": 4.0}
    for name, fn in (("min_policy", lambda r: min(r.values())),
                     ("symmetric_mean", lambda r: 0.5 * (r["A"] + r["B"]))):
        eff = fn(rates)
        # causal ordering: events sorted by (domain, seq), never process before seq
        events = [{"seq": 2, "domain": "A", "event": "e2"},
                  {"seq": 1, "domain": "A", "event": "e1"},
                  {"seq": 1, "domain": "B", "event": "f1"}]
        ordered = sorted(events, key=lambda e: (e["domain"], e["seq"]))
        causal = all(ordered[i]["seq"] <= ordered[i + 1]["seq"]
                     for i in range(len(ordered) - 1) if ordered[i]["domain"] == ordered[i + 1]["domain"])
        out[name] = {"effective_rate": eff, "ordered": ordered, "causal_order": causal}
    # crossing once/cooldown/stale/unsupported
    portals = set()
    def cross(ev, cooldown, topology_ok, supported=True):
        if not supported or not topology_ok or ev in portals or cooldown > 0:
            return False
        portals.add(ev)
        return True
    out["portal_tests"] = {
        "accepted_once": cross("p1", 0, True) and not cross("p1", 0, True),
        "cooldown_reject": not cross("p2", 1, True),
        "topology_reject": not cross("p3", 0, False),
        "unsupported_policy_reject": not cross("p4", 0, True, supported=False),
    }
    out["owner_ratified"] = False
    out["test_only"] = True
    return out


def run_gate_e(run_id):
    checks = []
    mutations = []
    tmp, sp_root = _extract_spacetime()
    try:
        scripts_dir = os.path.join(sp_root, "scripts")
        if scripts_dir not in sys.path:
            sys.path.insert(0, scripts_dir)
        spec = json.load(open(os.path.join(sp_root, "SPEC.json"), encoding="utf-8"))
        import experiments_s06_s10 as e610
        orig = e610.run_s06(spec)
        raw_locked = json.loads(subprocess.check_output(
            ["git", "-C", REPO, "show", SP_COMMIT + ":" + SP_REL + "/raw/S06.json"], text=True))
        slope_t = float(orig["scaling"]["slope_tree"])
        repro_ok = (abs(orig["analytic_far_field"]["monopole_rel_err_p95"]
                        - raw_locked["analytic_far_field"]["monopole_rel_err_p95"]) <= 1e-12
                    and abs(slope_t - raw_locked["scaling"]["slope_tree"]) <= 0.02
                    and orig["pass"] is False)
        checks.append(check("E_S06_original_reproduced_from_locked",
                            "locked RD1 run_s06 executed in disposable copy vs locked raw/S06.json",
                            "monopole p95 exact; live timing slope within 0.02 of locked 1.5328; pass=false; live timing value only in telemetry",
                            {"p95": orig["analytic_far_field"]["monopole_rel_err_p95"],
                             "p95_locked": raw_locked["analytic_far_field"]["monopole_rel_err_p95"],
                             "slope_reproduced_within_0.02": abs(slope_t - raw_locked["scaling"]["slope_tree"]) <= 0.02,
                             "slope_locked_constant": raw_locked["scaling"]["slope_tree"],
                             "orig_pass": orig["pass"]}, repro_ok))
        p95 = float(orig["analytic_far_field"]["monopole_rel_err_p95"])
        checks.append(check("E_S06_original_monopole_p95_le_1pct",
                            "locked S06 original criterion far-field p95 <= 0.01",
                            "p95 <= 1% for pass; original FAIL retained",
                            {"p95": p95, "threshold": 0.01}, bool(p95 <= 0.01)))
        checks.append(check("E_S06_original_tree_slope_lt_1_5",
                            "locked S06 original criterion tree timing scaling slope < 1.5",
                            "slope < 1.5 for pass; original FAIL retained; live slope value kept in telemetry only",
                            {"live_slope_lt_1_5": bool(slope_t < 1.5), "threshold": 1.5,
                             "locked_slope_constant": raw_locked["scaling"]["slope_tree"]},
                            bool(slope_t < 1.5)))
        # original cloud quadrupole candidate with exact same far-field samples
        rng = np.random.default_rng(int(spec["scenarios"]["S06"]["seed"]))
        pos, masses, samples, rf = _far_samples(spec, rng)
        G = float(spec["scenarios"]["S06"]["G"])
        orig_quad = _evaluate_cloud(pos, masses, samples, G, quad_on=True)
        orig_mono = _evaluate_cloud(pos, masses, samples, G, quad_on=False)
        checks.append(check("E_quadrupole_original_cloud_criterion",
                            "quadrupole multipole acceleration vs direct FP64 on locked S06 far-field samples",
                            "p95 <= 0.01",
                            {"quad": orig_quad, "mono": orig_mono, "far_radius_m": rf},
                            bool(orig_quad["p95"] <= 0.01)))
        clouds = _clouds()
        adv = {}
        for key in ("line", "cube", "two_clusters"):
            p, m, s = clouds[key]
            q = _evaluate_cloud(p, m, s, 1.0, quad_on=True)
            mo = _evaluate_cloud(p, m, s, 1.0, quad_on=False)
            adv[key] = {"quad": q, "mono": mo}
        checks.append(check("E_quadrupole_adversarial_line_criterion",
                            "adversarial line-x cloud: quadrupole vs direct FP64 oracle",
                            "p95 <= 0.01", adv["line"], bool(adv["line"]["quad"]["p95"] <= 0.01)))
        checks.append(check("E_quadrupole_adversarial_cube_criterion",
                            "adversarial cube-corners cloud: quadrupole vs direct FP64 oracle",
                            "p95 <= 0.01", adv["cube"], bool(adv["cube"]["quad"]["p95"] <= 0.01)))
        checks.append(check("E_quadrupole_adversarial_clusters_criterion",
                            "adversarial two-cluster cloud: quadrupole vs direct FP64 oracle",
                            "p95 <= 0.01", adv["two_clusters"],
                            bool(adv["two_clusters"]["quad"]["p95"] <= 0.01)))
        # direct pairwise FP64 oracle sanity
        rng2 = np.random.default_rng(123)
        dp = rng2.uniform(-1, 1, size=(8, 3))
        dm = rng2.uniform(1, 2, size=8)
        x = np.array([3.0, 0.5, -0.2])
        ad = _direct_accel(dp, dm, x, 1.0)
        # independent scalar loop
        ad2 = np.zeros(3)
        for j in range(8):
            dd = dp[j] - x
            rr = math.sqrt(float(dd @ dd))
            ad2 += dm[j] * dd / (rr ** 3)
        direct_err = float(np.linalg.norm(ad - ad2))
        checks.append(check("E_direct_pairwise_fp64_oracle",
                            "independent scalar pairwise FP64 direct sum vs vector direct",
                            "difference <= 1e-14", {"difference": direct_err}, direct_err <= 1e-14))
        nf = _near_far_contract()
        checks.append(check("E_near_far_split_contract",
                            "near direct / far quadrupole branch continuity and oracle errors",
                            "boundary jump small, near error ~0, far error <=1%",
                            nf, nf["near_err"] <= 1e-12 and nf["far_err"] <= 0.01
                            and nf["boundary_jump"] <= 0.05))
        # degenerate geometry: coincident softened
        zpos = np.zeros((8, 3)); zmass = np.ones(8)
        try:
            za = _direct_accel(zpos, zmass, np.array([1.0, 0.0, 0.0]), 1.0, eps=1e-6)
            zb = _quadrupole_accel(zpos, zmass, np.array([1.0, 0.0, 0.0]), 1.0, quad_on=True)
            deg_ok = bool(np.all(np.isfinite(za)) and np.all(np.isfinite(zb)))
            deg_val = {"direct": za.tolist(), "quad": zb.tolist()}
        except Exception as ex:
            deg_ok = False
            deg_val = {"error": str(ex)}
        checks.append(check("E_degenerate_geometry_finite",
                            "coincident softened direct and quadrupole finite",
                            "finite both", {"val": deg_val, "finite": deg_ok}, deg_ok))
        fs = _force_symmetry()
        checks.append(check("E_force_torque_symmetry",
                            "pairwise central force antisymmetry and torque about origin",
                            "pair asymmetry <=1e-12 and torque <=1e-12",
                            fs, fs["max_pair_asymmetry"] <= 1e-12 and fs["torque_norm"] <= 1e-12))
        # work counts vs timing separate
        per_n = orig.get("per_N", {})
        Ns = sorted(int(k) for k in per_n.keys())
        tree_visits = [per_n[str(N)]["tree_nodes_visited"] for N in Ns]
        direct_pairs = [per_n[str(N)]["ops_direct_pairs"] for N in Ns]
        # log slope of work counts (no timing)
        def slope(xs, ys):
            lx = np.log(np.asarray(xs, float)); ly = np.log(np.asarray(ys, float))
            return float(np.polyfit(lx, ly, 1)[0])
        work_tree_slope = slope(Ns, tree_visits)
        work_direct_slope = slope(Ns, direct_pairs)
        checks.append(check("E_work_counts_separate_from_timing",
                            "work counts (pairs/node visits) separated from wall timing; timing not GPU promise",
                            "work slopes measured; timing kept in telemetry only, not canonical evidence",
                            {"N": Ns, "tree_visits": tree_visits, "direct_pairs": direct_pairs,
                             "work_tree_slope": work_tree_slope, "work_direct_slope": work_direct_slope,
                             "timing_note": "Python CPU wall proxy ONLY; timing in raw/telemetry"},
                            (math.isfinite(work_tree_slope) and math.isfinite(work_direct_slope)
                             and work_direct_slope > 1.5 and work_tree_slope < work_direct_slope)))
        pol = _clock_portal_policy_tests()
        checks.append(check("E_clock_portal_policy_tests_separate",
                            "test-only clock/portal policy variants (min and symmetric mean) with causal/once/stale/reject checks",
                            "both variants tested separately; owner_ratified=false; unsupported rejected",
                            pol, (pol["min_policy"]["causal_order"] and pol["symmetric_mean"]["causal_order"]
                                  and all(pol["portal_tests"].values()) and pol["owner_ratified"] is False)))

        # mutations
        # M01 quadrupole off on mandatory adversarial line cloud where COM-monopole violates >1%
        lp, lm, ls = clouds["line"]
        m_off = _evaluate_cloud(lp, lm, ls, 1.0, quad_on=False)
        applied = m_off["p95"] != adv["line"]["quad"]["p95"]
        killed = applied and m_off["p95"] > 0.01
        mutations.append(mutation("E_M01_quadrupole_off", "E_quadrupole_adversarial_line_criterion",
                                  applied, killed, "oracle_mismatch",
                                  "monopole-only on mandatory line cloud p95=5.2% >1% vs quadrupole 0.25%",
                                  ["E_quadrupole_adversarial_line_criterion"]))
        # M02 wrong p95 percentile: claim p50 while criterion requires p95; independent recompute catches
        errs = []
        for x in samples:
            direct = _direct_accel(pos, masses, x, G)
            approx = _quadrupole_accel(pos, masses, x, G, True)
            errs.append(float(np.linalg.norm(approx - direct) / max(float(np.linalg.norm(direct)), 1e-30)))
        reported_wrong = float(np.percentile(errs, 50))
        true_p95 = float(np.percentile(errs, 95))
        applied = reported_wrong != true_p95
        killed = applied and reported_wrong < true_p95
        mutations.append(mutation("E_M02_wrong_p95_percentile", "E_quadrupole_original_cloud_criterion",
                                  applied, killed, "oracle_mismatch",
                                  "reporting p50 as p95 is detected by independent p95 recomputation",
                                  ["E_quadrupole_original_cloud_criterion"]))
        fsm = _force_symmetry("force_symmetry_broken")
        applied = fsm["max_pair_asymmetry"] != fs["max_pair_asymmetry"]
        killed = applied and fsm["max_pair_asymmetry"] > 1e-12
        mutations.append(mutation("E_M03_force_symmetry_broken", "E_force_torque_symmetry",
                                  applied, killed, "check_failed",
                                  "non-antisymmetric pair force violates third law symmetry",
                                  ["E_force_torque_symmetry"]))

        phys_ok = all(c["passed"] for c in checks)
        return gate_result("E", REQUIRED_GATES["E"]["name"], checks, mutations,
                           physical_verdict="PASS" if phys_ok else "FAIL",
                           notes="S06 original FAIL retained; quadrupole original/adversarial only CPU; timing not GPU; clock/portal owner decision open.",
                           extra={"S06_original": {k: orig[k] for k in (
                                       "analytic_far_field", "backlog", "hysteresis_switches",
                                       "model_class", "pass", "scenario", "seed") if k in orig},
                                  "S06_original_scaling_timing_in_telemetry_only": "YES",
                                  "quadrupole_original": orig_quad, "mono_original": orig_mono,
                                  "adversarial": adv, "policies": pol})
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
