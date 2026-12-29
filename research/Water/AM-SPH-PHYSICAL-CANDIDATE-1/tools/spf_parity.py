"""T3/T9 SPF committed-reference parity check (read-only isolated archive of SPF HEAD)."""
from __future__ import annotations
import argparse, hashlib, json, math, os, shutil, subprocess, sys, tarfile, tempfile

PI = math.pi


def sha256_file(p):
    return hashlib.sha256(open(p, "rb").read()).hexdigest()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--fixtures", required=True)
    ap.add_argument("--native-results", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--spf-repo", default=r"C:\Users\Hasee\Desktop\projekt\SangiusPhysicsFramework")
    ap.add_argument("--work", default=r"C:\Users\Hasee\AppData\Local\Temp\opencode\spf-parity-am-cand")
    args = ap.parse_args()
    spf_repo = args.spf_repo
    head = subprocess.check_output(["git", "-C", spf_repo, "rev-parse", "HEAD"], text=True).strip()
    blobs = {}
    for path in ["Core/python/spf/sph_pressure_energy.py", "Core/python/spf/sph_mixed_resolution.py",
                 "Core/python/spf/sph_uniform_patch_policy.py", "SPF-SPH-MIXED-RESOLUTION-1.md",
                 "SPF-SPH-UNIFORM-PATCH-POLICY-1.md", "Integration/SAR/spf-sar-contract.v2.1.schema.json"]:
        raw = subprocess.check_output(["git", "-C", spf_repo, "show", f"HEAD:{path}"])
        blobs[path] = {"git_blob": subprocess.check_output(["git", "-C", spf_repo, "rev-parse", f"HEAD:{path}"], text=True).strip(),
                       "sha256": hashlib.sha256(raw).hexdigest()}
    work = args.work
    if os.path.isdir(work):
        shutil.rmtree(work)
    os.makedirs(work, exist_ok=True)
    tar_path = os.path.join(work, "head.tar")
    subprocess.check_call(["git", "-C", spf_repo, "archive", "--format=tar", f"--output={tar_path}", "HEAD"])
    with tarfile.open(tar_path) as tf:
        tf.extractall(work)
    os.remove(tar_path)
    sys.path.insert(0, os.path.join(work, "Core", "python"))
    from spf.sph_mixed_resolution import (Particle, SphSystem, evaluate_density, evaluate_forces,
                                          R0, R1, C1, C2)
    from spf.sph_pressure_energy import SphEos
    import spf.sph_uniform_patch_policy as policy

    fixtures = json.load(open(args.fixtures, encoding="utf-8"))["fixtures"]
    native = json.load(open(args.native_results, encoding="utf-8"))["tests"]
    out = {"gate": "AM-SPH-PHYSICAL-CANDIDATE-1/SPF-PARITY", "spf_head": head, "spf_blobs": blobs,
           "fixture_parity": {}, "policy_parity": {}, "transition_parity": {}, "all_pass": True}

    # ---- C1/R0/R1 numerical parity on candidate fixtures ----
    for name, f in fixtures.items():
        parts = f["particles"]
        sys_parts = [Particle(i, list(p["pos"]), list(p["vel"]), p["mass"], p["radius"]) for i, p in enumerate(parts)]
        res = {}
        for label, model in [("C1", C1), ("R0", R0), ("R1", R1)]:
            sysm = SphSystem(sys_parts, eos=SphEos(), gravity_m_s2=(0.0, 0.0, 0.0))
            evaluate_density(sysm, model)
            forces = evaluate_forces(sysm, model)
            accs = [[forces[i][k] / parts[i]["mass"] for k in range(3)] for i in range(len(parts))]
            max_rel = 0.0; worst = None
            for i, p in enumerate(parts):
                for key, candval, orval in [("rho", p["rho"], sysm.particles[i].density_kg_m3),
                                            ("pressure", p["pressure"], sysm.particles[i].pressure_Pa)]:
                    rel = abs(candval - orval) / max(abs(orval), 1e-12)
                    if rel > max_rel: max_rel = rel; worst = (i, key)
                aerr = max(abs(p["accel"][ax] - accs[i][ax]) for ax in range(3))
                ascale = max((math.sqrt(sum(x * x for x in a)) for a in accs), default=0.0)
                rel = aerr / max(ascale, 1e-12)
                if rel > max_rel: max_rel = rel; worst = (i, "accel_normwise")
            res[label] = {"max_relative_error": max_rel, "worst": worst}
        ok = res["C1"]["max_relative_error"] <= 1e-12
        out["all_pass"] = out["all_pass"] and ok
        out["fixture_parity"][name] = {"C1_ok": ok, "models": res,
                                       "candidate_policy_status": f["policy_status"]}

    # ---- C2 policy parity ----
    def spf_state(plist):
        return {"origin_m": [0.0, 0.0, 0.0],
                "particles": [{"id": p["id"], "pos_m": p["pos"], "vel_m_s": p.get("vel", [0, 0, 0]),
                               "mass_kg": p["mass"], "H_m": 2.0 * p["radius"]} for p in plist]}
    policy_cases = {
        "uniform_F1": spf_state([{"id": p["id"], "pos": p["pos"], "vel": p["vel"], "mass": p["mass"], "radius": p["radius"]} for p in fixtures["F1_equal_H_diff_mass"]["particles"]]),
        "separate_gap": spf_state([{"id": 1, "pos": [-0.0, 0, 0], "mass": 0.008, "radius": 0.02},
                                   {"id": 2, "pos": [0.08, 0, 0], "mass": 0.064, "radius": 0.04}]),
        "close_gap_1e-9": spf_state([{"id": 1, "pos": [0.0, 0, 0], "mass": 0.008, "radius": 0.02},
                                     {"id": 2, "pos": [0.08 * (1 - 1e-9), 0, 0], "mass": 0.064, "radius": 0.04}]),
        "mixed_overlap": spf_state([{"id": 1, "pos": [-0.01, 0.11, 0.07], "mass": 0.008, "radius": 0.02},
                                    {"id": 2, "pos": [0.02, 0.11, 0.07], "mass": 0.064, "radius": 0.04}]),
        "same_class_boundary": spf_state([{"id": 1, "pos": [0.0, 0, 0], "mass": 0.008, "radius": 0.02},
                                          {"id": 2, "pos": [0.04, 0, 0], "mass": 0.008, "radius": 0.02}]),
    }
    expected = {"uniform_F1": "UNIFORM_INTERACTION_SUPPORTED", "separate_gap": "SEPARATE_RESOLUTIONS_NO_OVERLAP",
                "close_gap_1e-9": "MIXED_RESOLUTION_UNSUPPORTED", "mixed_overlap": "MIXED_RESOLUTION_UNSUPPORTED",
                "same_class_boundary": "UNIFORM_INTERACTION_SUPPORTED"}
    for k, st in policy_cases.items():
        r = policy.evaluate_state(st)
        ok = r["status"] == expected[k]
        out["all_pass"] = out["all_pass"] and ok
        out["policy_parity"][k] = {"spf_status": r["status"], "expected": expected[k],
                                   "ok": ok, "conflicts": len(r.get("conflicts", []))}
    # candidate native T1 policy details cross-check
    t1 = native["T1_policy_refusals_gap_boundary_invalid"]["details"]
    out["policy_parity"]["candidate_T1"] = {"statuses": {k: t1[k] for k in ("mixed_status", "gap_status", "close_status", "same_boundary_status")},
                                            "ok": (t1["mixed_status"] == "MIXED_RESOLUTION_UNSUPPORTED" and
                                                   t1["gap_status"] == "SEPARATE_RESOLUTIONS_NO_OVERLAP" and
                                                   t1["close_status"] == "MIXED_RESOLUTION_UNSUPPORTED" and
                                                   t1["same_boundary_status"] == "UNIFORM_INTERACTION_SUPPORTED")}

    # ---- transition parity (T11 isolated coarse<->8 fine; T9 moving transverse merge) ----
    def tp_particle(pid, pos, mass, H, vel=(0.0, 0.0, 0.0)):
        return {"id": pid, "pos_m": list(pos), "vel_m_s": list(vel), "mass_kg": mass, "H_m": H}
    m_fine = 1000.0 * 0.02 ** 3
    m_coarse = 1000.0 * 0.04 ** 3
    coarse_state = {"origin_m": [0, 0, 0], "particles": [tp_particle(1, (0, 0, 0), m_coarse, 0.08)]}
    children = []
    cid = 10
    for sx in (-0.01, 0.01):
        for sy in (-0.01, 0.01):
            for sz in (-0.01, 0.01):
                children.append(tp_particle(cid, (sx, sy, sz), m_fine, 0.04)); cid += 1
    split_prop = {"operation_id": "t11-split", "origin_m": [0, 0, 0],
                  "operations": [{"kind": "SPLIT", "source_id": 1, "children": children}]}
    rs = policy.evaluate_transition(coarse_state, split_prop)
    t11 = native["T11_uniform_merge_split_uc_pressure_jump"]["details"]
    ok_split = (rs["status"] == "TRANSITION_REFERENCE_ALLOWED" and
                abs(rs["energy_accounting"]["delta_U_J"] - t11["split_delta_U_J"]) <= 1e-9 and
                abs(rs["energy_accounting"]["pressure_energy_jump_Pa"] - t11["split_pressure_jump_Pa"]) <= 1e-9 and
                rs["energy_accounting"]["compensation_J"] == 0.0)
    out["all_pass"] = out["all_pass"] and ok_split
    out["transition_parity"]["T11_split"] = {
        "spf_status": rs["status"], "spf_delta_U_J": rs.get("energy_accounting", {}).get("delta_U_J"),
        "candidate_delta_U_J": t11["split_delta_U_J"],
        "spf_pressure_jump_Pa": rs.get("energy_accounting", {}).get("pressure_energy_jump_Pa"),
        "candidate_pressure_jump_Pa": t11["split_pressure_jump_Pa"],
        "ok": ok_split}
    # moving transverse merge (T9) -> invariant violation
    moving_state = {"origin_m": [0, 0, 0], "particles": [
        tp_particle(1, (-0.01, 0, 0), 0.008, 0.04, (0.0, 0.2, 0.0)),
        tp_particle(2, (0.01, 0, 0), 0.008, 0.04, (0.0, -0.2, 0.0))]}
    merge_prop = {"operation_id": "t9-merge", "origin_m": [0, 0, 0],
                  "operations": [{"kind": "MERGE", "source_ids": [1, 2],
                                  "child": tp_particle(3, (0, 0, 0), 0.016, 2.0 * math.cbrt(0.016 / 1000.0))}]}
    rm = policy.evaluate_transition(moving_state, merge_prop)
    t9 = native["T9_transitions_invariants_policy_compensation"]["details"]
    ok_move = rm["status"] == "TRANSITION_REFUSED_INVARIANT_VIOLATION"
    out["all_pass"] = out["all_pass"] and ok_move
    out["transition_parity"]["T9_moving_merge"] = {"spf_status": rm["status"],
                                                   "candidate_status": t9["moving_merge_status"],
                                                   "ok": ok_move}
    open(args.out, "w", encoding="utf-8").write(json.dumps(out, indent=2))
    print(json.dumps({"all_pass": out["all_pass"], "fixture_parity": {k: v["C1_ok"] for k, v in out["fixture_parity"].items()},
                      "policy": {k: v.get("ok", v.get("statuses")) for k, v in out["policy_parity"].items()},
                      "transitions": {k: v.get("ok") for k, v in out["transition_parity"].items()}}, indent=2))
    raise SystemExit(0 if out["all_pass"] else 1)


if __name__ == "__main__":
    main()
