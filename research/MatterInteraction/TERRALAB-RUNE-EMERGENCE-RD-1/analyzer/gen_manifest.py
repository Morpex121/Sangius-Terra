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
BASELINE = "b2f8c86889e02de101a673810c7593bc092ac0cb"
TREE = "ffb6fa6b0b0d368b835249d380b5aaa3929fcdd5"


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    files = []
    for root, _dirs, names in os.walk(PKG):
        for n in sorted(names):
            p = os.path.join(root, n)
            rel = os.path.relpath(p, PKG).replace("\\", "/")
            if rel == "manifest.json":
                continue
            files.append({"path": rel, "sha256": sha256(p), "bytes": os.path.getsize(p)})
    files.sort(key=lambda x: x["path"])
    manifest = {
        "package": "TERRALAB-RUNE-EMERGENCE-RD-1",
        "role": "independent source-only research; no production edits; no UE/UBT/GPU runs",
        "baseline_commit": BASELINE,
        "baseline_tree": TREE,
        "candidate_commit": "7f325697d03a8245c482f158a442bc26c0fc9d43",
        "branch": "terralab/rune-emergence-rd-1",
        "worktree": "Game-Rune-Emergence-RD",
        "generated_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "verdict": "RD_COMPLETE_SCOPED",
        "verdict_meaning": "research + analyzer complete in permitted scope; NOT runtime PASS",
        "scope": {
            "runes_covered": 44,
            "ordered_pairs_analyzed": 1936,
            "ordered_triples_analyzed": 85184,
            "curated_chains": 28,
            "experiments_cataloged": 30,
            "selftests": "37/37 PASS",
            "perthro": "pinned factor 1.0 (stochastic in gameplay)",
        },
        "commands": {
            "selftest": "python analyzer/rune_emergence.py --selftest",
            "inventory": "python analyzer/rune_emergence.py --inventory",
            "analyze": "python analyzer/rune_emergence.py --analyze",
            "manifest": "python analyzer/gen_manifest.py",
            "python_verified": "3.14.7 (Windows), stdlib only",
        },
        "tests": {
            "analyzer_selftest": {"total": 37, "passed": 37, "failed": 0,
                                  "result_file": "analyzer/results/selftest.json"},
            "parity_gate_reference": "Game.Data.RuneEffectParity / RuneParity, run-20261122-210556 (Data/data-gates.json)",
            "note": "analyzer self-tests pin the model to source; they are NOT UE runtime tests",
        },
        "constraints": [
            "no production/Content/Config/Build.cs/contract edits",
            "no existing test/threshold changes",
            "no UE/UBT/editor/GPU/cook runs; no lease; no FPS claim",
            "no WMS enable in normal game; no foreign branch interference",
            "no SPF/ARS/SAR/WGS/WMS contract changes; no rune alphabet expansion",
            "no merge/push; single local docs-only commit",
            "self-review is NOT independent review",
        ],
        "external_sources": {
            "access": "web search available; one query executed (Noita)",
            "quality": "community-level (HN/Reddit), weak evidence; other game principles are internal-knowledge interpretation",
            "urls": [
                "https://news.ycombinator.com/item?id=24394880",
                "https://news.ycombinator.com/item?id=24394259",
                "https://www.reddit.com/r/noita/comments/1eqo5nt/an_actual_steam_review_of_the_game/",
            ],
        },
        "files": files,
        "file_count": len(files),
    }
    out = os.path.join(PKG, "manifest.json")
    with open(out, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
    print("manifest.json: %d files hashed" % len(files))


if __name__ == "__main__":
    main()
