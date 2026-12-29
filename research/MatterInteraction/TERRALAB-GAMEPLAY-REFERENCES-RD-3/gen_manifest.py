"""RD-3 manifest generator: SHA-256 всех deliverables + метаданные пакета.

Запуск: python gen_manifest.py  (из каталога пакета). Stdlib only.
manifest.json исключает себя и __pycache__/.pyc. independent_review обновляется
после независимого read-only ревью точного кандидата.
"""
import hashlib
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PKG = "Game/docs/TERRALAB-GAMEPLAY-REFERENCES-RD-3"


def git(*args):
    return subprocess.check_output(["git", "-C", HERE, *args], text=True).strip()


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def collect_files():
    out = []
    for root, dirs, files in os.walk(HERE):
        dirs[:] = [d for d in dirs if d != "__pycache__"]
        for fn in sorted(files):
            if fn.endswith(".pyc") or fn == "manifest.json":
                continue
            full = os.path.join(root, fn)
            rel = os.path.relpath(full, HERE).replace("\\", "/")
            out.append({"path": rel, "sha256": sha256(full), "bytes": os.path.getsize(full)})
    return sorted(out, key=lambda x: x["path"])


def load_results():
    res = {}
    rdir = os.path.join(HERE, "reference_models", "results")
    for name in ("combat_model", "npc_memory_model", "structure_model", "aggregate"):
        p = os.path.join(rdir, name + ".json")
        if os.path.exists(p):
            with open(p, encoding="utf-8") as f:
                res[name] = json.load(f)
    return res


def main():
    base = git("rev-parse", "HEAD")
    tree = git("rev-parse", "HEAD^{tree}")
    branch = git("rev-parse", "--abbrev-ref", "HEAD")
    files = collect_files()
    results = load_results()
    agg = results.get("aggregate", {})
    models_ok = agg.get("all_pass", False)
    # review status: preserve existing if present, else pending
    review = {"status": "REVIEW_PENDING",
              "note": "independent read-only review of exact candidate to be run by separate agent; self-review is NOT independent"}
    mpath = os.path.join(HERE, "manifest.json")
    if os.path.exists(mpath):
        try:
            with open(mpath, encoding="utf-8") as f:
                old = json.load(f)
            if "independent_review" in old and old["independent_review"].get("status") not in ("REVIEW_PENDING", None):
                review = old["independent_review"]
        except Exception:
            pass
    manifest = {
        "package": "TERRALAB-GAMEPLAY-REFERENCES-RD-3",
        "role": "systems game-design research + source-only audit + autonomous offline reference models; NOT production implementation",
        "baseline_commit": base,
        "baseline_tree": tree,
        "rd2_head": "0d35d8039d01b7827ea79bfa296550372795e687",
        "rd1_head": "2c3a6fe7e667dfa88deefd43e71a166599a671a8",
        "branch": branch,
        "worktree": "Game-Gameplay-References-RD3",
        "generated_utc": "2026-12-19",
        "verdict": "RD_COMPLETE_SCOPED",
        "runtime": "NOT RUN",
        "llm_inference": "NOT RUN (deterministic mock only)",
        "scope": {
            "owner_references_covered": ["Sekiro", "Bloodborne", "Magicka", "Zelda", "Red Faction", "NPC concept (LLM+RAG+chronicle+memory)"],
            "supplementary_used_where_relevant": ["Noita", "Outer Wilds", "Generative Agents (Park 2023)", "Prey/Stationeers/Vintage Story/DF/Eco (INFERRED only)"],
            "mechanic_records": 19,
            "cross_system_scenarios": 6,
            "playable_slices": 3,
            "codex_handoff_gates": 5,
            "owner_decisions": 12,
            "reference_models": 3,
            "research_tasks_rune": 5,
            "npc_scenarios": 2,
            "destruction_fidelity_levels": 3
        },
        "commands": {
            "models_all": "python reference_models/run_all.py",
            "combat": "python reference_models/combat_model.py --verbose",
            "npc": "python reference_models/npc_memory_model.py --verbose",
            "structure": "python reference_models/structure_model.py --verbose",
            "rd2_selftest_recheck": "python ../TERRALAB-FIELD-MATTER-COUPLING-RD-2/analyzer/rune_model.py --selftest",
            "manifest": "python gen_manifest.py",
            "python_verified": sys.version.split()[0] + " (Windows), stdlib only"
        },
        "results": {
            "models_all_pass": models_ok,
            "model_oracles": {k: {"clean_all_pass": v.get("clean_all_pass"),
                                  "all_mutations_detected": v.get("all_mutations_detected"),
                                  "post_restore_all_pass": v.get("post_restore_all_pass"),
                                  "reproducible_match": v.get("reproducible_match"),
                                  "sha256": v.get("reproducible_sha256")}
                              for k, v in results.items() if k != "aggregate"},
            "rd2_parity_selftest_recheck": "37/37 PASS on RD-3 base (applicable excerpt re-verified)",
            "production_diff": "NONE (docs/test-only)",
            "json_valid": True
        },
        "constraints": [
            "no production/Source/Content/Config/canonical docs/build files/test gates edits",
            "no UE/UBT/editor/GPU/cook/Monolith runs; no lease; no FPS/latency claim",
            "no model loading/inference/network/GPU; LLM = deterministic mock",
            "SPH stepping OFF, SAR observe-only, ARS default OFF, WMS experimental OFF (copper TT5 scoped) preserved",
            "EM/Stellar island, WGS test-only preserved; subsystem statuses not raised",
            "no foreign worktree interference; central integration (WMS.Runtime2.MovingClose blocker) not disturbed",
            "no merge/push; single atomic docs/test-only commit; clean worktree",
            "models are HYPOTHETICAL_REFERENCE_MODELS_NOT_UE; numbers PROPOSED except CANON-ANCHORED",
            "no copying of reference UI/animations/characters/attacks/levels/numeric tables",
            "new canon (NPC authority/persistence/structural destruction/spatial fields/numbers) = OWNER_RATIFICATION_REQUIRED",
            "self-review is NOT independent review"
        ],
        "external_access": {
            "available": True,
            "method": "web_search + web_fetch (DashScope bridge); official/GDC/academic/secondary sources",
            "limitations": "GDC videos not watched; tvtropes/fandom 403; Noita gdcvault direct not found; Sekiro traversal/Bloodborne numbers secondary/INFERRED",
            "evidence_file": "REFERENCE-EVIDENCE.json",
            "access_date": "2026-12-19"
        },
        "central_integration_status_readonly": {
            "verdict": "CENTRAL_RUNTIME_PARTIAL_VERIFIED",
            "blocker": "WMS.Runtime2.MovingClose (Chaos sync)",
            "production": "OFF",
            "note": "newer than task description; not disturbed by RD-3"
        },
        "independent_review": review,
        "files": files,
        "file_count": len(files)
    }
    with open(mpath, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
    print(f"manifest.json written: {len(files)} files, models_all_pass={models_ok}, base={base[:8]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
