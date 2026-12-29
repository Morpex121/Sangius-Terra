"""Aggregate offline evidence for AM-SPH-PHYSICAL-CANDIDATE-1."""
from __future__ import annotations
import argparse, hashlib, json, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
GATE = os.path.normpath(os.path.join(HERE, ".."))
REPO = os.path.normpath(os.path.join(GATE, "..", "..", ".."))


def load(p):
    return json.load(open(os.path.join(GATE, "evidence", p), encoding="utf-8"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    native = load("native-tests.json")
    oracle = load("oracle-parity.json")
    spf = load("spf-parity.json")
    legacy = load("legacy-cfl-reproducer.json")
    mat = load("material-migration.json")
    wms = load("wms-contract.json")
    ars = load("ars-contract.json")
    sar = load("sar-contract.json")
    rest = load("rest-research.json")
    native_pass = all(v["pass"] for v in native["tests"].values())
    legacy_pass = all(v["legacy_violates_ratio_gt_1"] for v in legacy["cases"].values())
    summary = {
        "gate": "AM-SPH-PHYSICAL-CANDIDATE-1",
        "classification": "OFFLINE_REFERENCE_NATIVE_LIGHTWEIGHT",
        "base_commit": "edf378e7f6949f5e3a51b5ea863ffaf34461367d",
        "worktree": "C:/Users/Hasee/Desktop/projekt/Game-AM-SPH-CANDIDATE",
        "branch": "terralab/am-sph-physical-candidate-1",
        "worktree_head_at_run": subprocess.check_output(["git", "-C", REPO, "rev-parse", "HEAD"], text=True).strip(),
        "worktree_dirty_paths_at_run": len([x for x in subprocess.check_output(["git", "-C", REPO, "status", "--porcelain"], text=True).splitlines() if x.strip()]),
        "candidate_sha_note": "frozen candidate SHA is manifest.json candidate_commit; evidence generated on candidate branch working tree",
        "production_sph_stepping": "OFF",
        "ue_lease": "LEASE_BLOCKED (no UE/UBT/RHI/Monolith run; lightweight standalone C++17/Python only)",
        "spec_sha256": open(os.path.join(GATE, "SPEC.sha256"), encoding="utf-8").read().split()[0],
        "checks": {
            "native_tests": {"pass": native_pass, "count": len(native["tests"]),
                             "tests": {k: v["pass"] for k, v in native["tests"].items()}},
            "oracle_parity": {"pass": oracle["all_pass"], "max_rel": {k: v["max_relative_error"] for k, v in oracle["fixtures"].items()}},
            "spf_parity": {"pass": spf["all_pass"], "spf_head": spf["spf_head"]},
            "legacy_cfl_reproducer": {"pass": legacy_pass},
            "material_migration_contract": {"pass": mat["all_pass"]},
            "wms_contract": {"pass": wms["all_pass"]},
            "ars_contract": {"pass": ars["all_pass"]},
            "sar_contract": {"pass": sar["all_pass"]},
            "rest_research_candidate": {
                "bath_vmax_final_m_s": rest["cases"]["bath_3x3x3_600frames"]["vmax_final_m_s"],
                "l_column_vmax_final_m_s": rest["cases"]["l_column_64grains_120frames"]["vmax_final_m_s"],
                "sleep_implemented": False, "viscosity_implemented": False},
        },
    }
    summary["all_offline_checks_pass"] = all(x["pass"] for x in summary["checks"].values() if isinstance(x, dict) and "pass" in x)
    open(args.out, "w", encoding="utf-8").write(json.dumps(summary, indent=2))
    print(json.dumps({"all_offline_checks_pass": summary["all_offline_checks_pass"],
                      "failed": [k for k, v in summary["checks"].items() if isinstance(v, dict) and "pass" in v and not v["pass"]]}, indent=2))
    raise SystemExit(0 if summary["all_offline_checks_pass"] else 1)


if __name__ == "__main__":
    main()
