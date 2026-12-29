#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Generate ../manifest.json with SHA-256 of every deliverable (excluding the
manifest itself). Read-only over the package; stdlib only. Reproduce:
    python gen_manifest.py
"""
import hashlib
import json
import os
from datetime import datetime, timezone

HERE = os.path.dirname(os.path.abspath(__file__))
PKG = os.path.normpath(os.path.join(HERE, ".."))
BASELINE = "2c3a6fe7e667dfa88deefd43e71a166599a671a8"
TREE = "9eb8f2b39c8643dee15527f7d12e635d8849483c"
PARENT = "b2f8c86889e02de101a673810c7593bc092ac0cb"


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def load_result(name):
    p = os.path.join(HERE, "results", name)
    if os.path.exists(p):
        return json.load(open(p, encoding="utf-8"))
    return None


def main():
    files = []
    for root, dirs, names in os.walk(PKG):
        dirs[:] = [d for d in dirs if d != "__pycache__"]  # skip gitignored bytecode
        for n in sorted(names):
            if n.endswith(".pyc"):
                continue
            p = os.path.join(root, n)
            rel = os.path.relpath(p, PKG).replace("\\", "/")
            if rel == "manifest.json":
                continue
            files.append({"path": rel, "sha256": sha256(p), "bytes": os.path.getsize(p)})
    files.sort(key=lambda x: x["path"])

    mut = load_result("mutation_tests.json")
    coll = load_result("collisions.json")
    selftest = load_result("selftest.json")
    sm_path = os.path.join(PKG, "SOURCE-MAP.json")
    channel_classes = {}
    if os.path.exists(sm_path):
        sm = json.load(open(sm_path, encoding="utf-8"))
        for c in sm.get("channels", []):
            channel_classes[c["classification"]] = channel_classes.get(c["classification"], 0) + 1
    manifest = {
        "package": "TERRALAB-FIELD-MATTER-COUPLING-RD-2",
        "role": "independent source-only R&D; offline; docs/test-only; no production edits; no UE/UBT/GPU/Monolith",
        "baseline_commit": BASELINE,
        "baseline_tree": TREE,
        "parent_commit": PARENT,
        "rd1_head": BASELINE,
        "branch": "terralab/field-matter-coupling-rd-2",
        "worktree": "Game-Field-Matter-Coupling-RD2",
        "generated_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "verdict": "RD_COMPLETE_SCOPED",
        "runtime": "NOT RUN",
        "scope": {
            "runes_covered": 44,
            "channels_traced": 17,
            "channel_classes": channel_classes,
            "environment_params_audited": 11,
            "contrast_experiments": 10,
            "new_environment_applications": 3,
            "architecture_variants": 3,
            "priority_demos_selected": 4,
            "rd1_catalog_reassessed": 30,
        },
        "commands": {
            "parity_selftest": "python analyzer/rune_model.py --selftest",
            "collisions": "python analyzer/rd2_analysis.py --collisions",
            "env": "python analyzer/rd2_analysis.py --env",
            "feedback": "python analyzer/rd2_analysis.py --feedback",
            "mutations": "python analyzer/rd2_analysis.py --mutations",
            "all": "python analyzer/rd2_analysis.py --all",
            "sourcemap": "python analyzer/gen_sourcemap.py",
            "manifest": "python analyzer/gen_manifest.py",
            "python_verified": "3.14.7 (Windows), stdlib only",
        },
        "results": {
            "parity_selftest": ({"passed": selftest.get("passed"), "failures": selftest.get("failures")}
                                if selftest else "run rune_model.py --selftest (37/37 expected)"),
            "mutation_tests": ({"all_injected_faults_detected": mut.get("all_injected_faults_detected"),
                                "post_restore_failures": mut.get("post_restore_failures"),
                                "mutations_detected": [m["mutation"] for m in mut.get("mutations", []) if m.get("detected")]}
                               if mut else None),
            "collisions": ({"groups_with_field_loss": len(coll.get("collision_groups_with_field_loss", [])),
                            "true_equivalences": len(coll.get("true_equivalences", [])),
                            "C1_refuted": coll.get("named_counterexamples", {}).get("C1_Fehu_vs_FehuWunjo", {}).get("interpretation")}
                           if coll else None),
            "feedback_model": "HYPOTHETICAL_REFERENCE_MODEL_NOT_UE",
        },
        "constraints": [
            "no production/Source/Content/Config/Build.cs/contract edits",
            "no existing test/threshold changes",
            "no UE/UBT/editor/GPU/Monolith runs; no lease; no FPS claim",
            "SPH stepping OFF, SAR observe-only, ARS default OFF, WMS experimental OFF preserved",
            "WMS scoped one copper TT5 not extended to groups/crash/menu-load",
            "no foreign branch interference; no central-branch / MULTIBODY PREFLIGHT duplication",
            "no merge/push; single atomic docs/test-only commit; clean worktree",
            "Python model is NOT UE verification; reference feedback model is HYPOTHETICAL",
            "subsystem statuses not raised; ISLAND/BLOCKED preserved",
            "self-review is NOT independent review",
        ],
        "independent_review": {
            "status": "ACCEPT",
            "reviewer": "separate general-purpose read-only agent (not self-review)",
            "first_pass": "ACCEPT_WITH_NOTES on 2a5d6922: 7/7 substance PASS, 3 minor defects (D1 pyc in manifest, D2 26/30 coverage, D3 stale ARS claim)",
            "fixes": "D1 manifest excludes __pycache__/.pyc (22 files); D2 all 30 RD-1 candidates bucketed; D3 INTEGRATION-MAP SPF/ARS corrected (ArsContracts.h:112)",
            "re_review": "ACCEPT on amended candidate 526bafae: all 3 defects FIXED, all regression checks PASS (37/37 selftest, 5/5 mutations, hashes 0 mismatch, no production diff, C1 refutation preserved, statuses not raised)",
            "note": "final commit additionally records this review metadata in manifest.json; substantive candidate unchanged",
        },
        "files": files,
        "file_count": len(files),
    }
    out = os.path.join(PKG, "manifest.json")
    with open(out, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
    print("manifest.json: %d files hashed; verdict=%s" % (len(files), manifest["verdict"]))


if __name__ == "__main__":
    main()
