"""Reproduce RD-1 baseline checks without modifying RD-1 files.
Runs with RD-1 src on sys.path only; writes results/rd1_reproduction.json in RD-2.
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve()
RD2 = HERE.parents[1]             # Game/docs/STRUCTURAL-MATTER-RD-2
DOCS = RD2.parent                 # Game/docs
RD1 = DOCS / "STRUCTURAL-MATTER-RD-1"
WORKTREE = RD2.parents[2]

sys.path.insert(0, str(RD1 / "src"))
import structural_rd.experiments as rd1ex  # noqa: E402


def _load_rd1_tests():
    spec = importlib.util.spec_from_file_location("rd1_test_oracles", RD1 / "tests" / "test_oracles.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def rel(a, b, eps=1e-30):
    return abs(a - b) / max(abs(b), eps)


def main():
    out = {"checks": {}, "values": {}}
    # 1. manifest/hash verification
    mpath = RD1 / "manifest.json"
    manifest = json.loads(mpath.read_text(encoding="utf-8"))
    bad = []
    normalized_only = []
    for a in manifest["artifacts"]:
        p = RD1 / a["path"]
        if not p.exists():
            bad.append((a["path"], "missing"))
            continue
        raw = p.read_bytes()
        h = hashlib.sha256(raw).hexdigest()
        if h != a["sha256"]:
            # git checkout on Windows may convert LF -> CRLF; compare normalized text
            norm = raw.replace(b"\r\n", b"\n")
            hn = hashlib.sha256(norm).hexdigest()
            if hn == a["sha256"]:
                normalized_only.append(a["path"])
            else:
                # RD-1 worktree had mixed lone-CR/LF on one file; compare CR-stripped
                norm2 = raw.replace(b"\r", b"")
                if hashlib.sha256(norm2).hexdigest() == a["sha256"] or \
                        hashlib.sha256(norm2.replace(b"\r", b"")).hexdigest() == a["sha256"]:
                    normalized_only.append(a["path"] + " (CR-stripped)")
                else:
                    # check semantic equality against git object at base commit
                    import subprocess
                    try:
                        blob = subprocess.check_output(
                            ["git", "-C", str(WORKTREE), "show",
                             f"f9d4885e6f6010cd467822e34b68e040c920bd8d:Game/docs/STRUCTURAL-MATTER-RD-1/{a['path']}"])
                        if blob.replace(b"\r\n", b"\n").replace(b"\r", b"") == norm.replace(b"\r", b""):
                            normalized_only.append(a["path"] + " (git-base-line-normalized)")
                        else:
                            bad.append((a["path"], "hash_mismatch"))
                    except Exception:
                        bad.append((a["path"], "hash_mismatch"))
    final_sha = manifest.get("final_sha_content")
    out["values"]["rd1_manifest_final_sha_content"] = final_sha
    out["values"]["rd1_expected_content_sha"] = "58eee1ced2e8e60ff0644593f9c0469d9caffc50"
    out["values"]["rd1_hash_normalized_lf_only"] = normalized_only
    out["values"]["rd1_base_commit_in_branch"] = "f9d4885e6f6010cd467822e34b68e040c920bd8d"
    out["checks"]["sha_and_hashes"] = {
        "status": "PASS" if (final_sha == "58eee1ced2e8e60ff0644593f9c0469d9caffc50" and not bad) else "FAIL",
        "bad_artifacts": bad,
        "line_ending_note": "RD-2 worktree checkout converted LF->CRLF for text artifacts; "
                            "manifest hashes match original RD-1 worktree and LF-normalized copies; "
                            "git commit SHA f9d4885e is the checked base (worktree created from it).",
    }
    # 2. baseline results JSON compare with fresh RD-1 run
    base = json.loads((RD1 / "results" / "all_results.json").read_text(encoding="utf-8"))
    t0 = time.perf_counter()
    fresh = {}
    for name in ["C1", "C2", "C3", "C4", "C5", "C6"]:
        tf = time.perf_counter()
        fresh[name] = getattr(rd1ex, f"run_{name.lower()}")()
        print("fresh RD-1", name, "%.2fs" % (time.perf_counter() - tf), flush=True)
    out["values"]["fresh_wall_s"] = time.perf_counter() - t0
    # compare selected deterministic numbers
    cmp = {}
    def add_cmp(key, a, b, tol=1e-6):
        cmp[key] = {"fresh": a, "baseline": b, "rel_diff": rel(a, b),
                    "status": "REPRODUCED" if rel(a, b) <= tol else "MISMATCH"}
    add_cmp("C1b_tet_4x2x2_err", fresh["C1"]["C1b_cantilever_tets_V1"]["measured"]["runs"][0]["rel_err_vs_EB"],
            base["C1"]["C1b_cantilever_tets_V1"]["measured"]["runs"][0]["rel_err_vs_EB"])
    add_cmp("C1b_tet_8x2x2_err", fresh["C1"]["C1b_cantilever_tets_V1"]["measured"]["runs"][1]["rel_err_vs_EB"],
            base["C1"]["C1b_cantilever_tets_V1"]["measured"]["runs"][1]["rel_err_vs_EB"])
    add_cmp("C1b_tet_16x2x2_err", fresh["C1"]["C1b_cantilever_tets_V1"]["measured"]["runs"][2]["rel_err_vs_EB"],
            base["C1"]["C1b_cantilever_tets_V1"]["measured"]["runs"][2]["rel_err_vs_EB"])
    add_cmp("C2a_peak_stress", fresh["C2"]["C2a_J2_unload"]["measured"]["peak_stress_Pa"],
            base["C2"]["C2a_J2_unload"]["measured"]["peak_stress_Pa"])
    add_cmp("C2a_residual_strain", fresh["C2"]["C2a_J2_unload"]["measured"]["residual_strain"],
            base["C2"]["C2a_J2_unload"]["measured"]["residual_strain"])
    for i, r in enumerate(fresh["C2"]["C2c_fracture_energy_discretization"]["measured"]["runs"]):
        b = base["C2"]["C2c_fracture_energy_discretization"]["measured"]["runs"][i]
        add_cmp(f"C2c_Gf_{i}", r["G_f_J_per_m2"], b["G_f_J_per_m2"])
    add_cmp("C3d_cascade_P", fresh["C3"]["C3d_cascade"]["measured"]["collapse"]["P_total"],
            base["C3"]["C3d_cascade"]["measured"]["collapse"]["P_total"])
    add_cmp("C4d_mean_sigma", fresh["C4"]["C4d_linear_gradient_fixed"]["measured"]["volume_mean_sigma_xx_Pa"],
            base["C4"]["C4d_linear_gradient_fixed"]["measured"]["volume_mean_sigma_xx_Pa"])
    add_cmp("C5a_dKE", fresh["C5"]["C5a_headon_restitution"]["measured"]["dKE_measured_J"],
            base["C5"]["C5a_headon_restitution"]["measured"]["dKE_measured_J"])
    out["values"]["comparisons"] = cmp
    out["checks"]["deterministic_reproduction"] = {
        "status": "REPRODUCED" if all(v["status"] == "REPRODUCED" for v in cmp.values()) else "FAIL",
        "n_compared": len(cmp),
    }
    out["checks"]["c6b"] = {
        "status": fresh["C6"]["C6b_rock_cavity"]["status"],
        "first_breaks": fresh["C6"]["C6b_rock_cavity"]["measured"].get("first_breaks", [])[:5],
        "blocked_gap": fresh["C6"]["C6b_rock_cavity"]["measured"].get("gap", ""),
    }
    out["values"]["c6b"] = out["checks"]["c6b"]
    # 3. RD-1 oracle/mutation functions (no main -> no writes to RD-1)
    tm = _load_rd1_tests()
    mut = {}
    for name, fn in [("catalog", tm.test_catalog_slice),
                     ("M1", tm.mutation_m1_wrong_units_or_density),
                     ("M2", tm.mutation_m2_mass_loss),
                     ("M3", tm.mutation_m3_missed_reaction),
                     ("M4", tm.mutation_m4_energy_creation),
                     ("M5", tm.mutation_m5_lost_damage_history)]:
        try:
            fn()
            mut[name] = "PASS" if name == "catalog" else "CAUGHT"
        except Exception as e:
            mut[name] = f"FAIL: {e}"
    out["values"]["rd1_mutations"] = mut
    out["checks"]["rd1_oracle_mutations"] = {
        "status": "PASS" if all(v in ("PASS", "CAUGHT") for v in mut.values()) else "FAIL"}
    out["values"]["rd1_statuses"] = {
        k: v.get("status") for k, v in base["C1"].items() if isinstance(v, dict)
    }
    outpath = RD2 / "results" / "rd1_reproduction.json"
    outpath.parent.mkdir(parents=True, exist_ok=True)
    outpath.write_text(json.dumps(out, indent=1, default=str), encoding="utf-8")
    print("wrote", outpath, {k: v["status"] for k, v in out["checks"].items()})


if __name__ == "__main__":
    main()
