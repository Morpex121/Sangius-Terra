#!/usr/bin/env python3
"""Generate mirror manifests and package CSVs from staged content + git facts.

Read-only against owner repos. Writes into CLOUD-LAB-MIRROR/manifests and
CLOUD-LAB-SYNC-1/results.
"""
import csv
import json
import re
import subprocess
from datetime import datetime, timezone
from pathlib import Path

PROJEKT = Path(r"C:\Users\Hasee\Desktop\projekt")
GAME = PROJEKT / "Game"
R3A_WT = PROJEKT / "Game-R3A"
SPF = PROJEKT / "SangiusPhysicsFramework"
SAR = PROJEKT / "SangiusAdaptiveRuntime"
MIRROR = PROJEKT / "CLOUD-LAB-MIRROR"
RESULTS = PROJEKT / "CLOUD-LAB-SYNC-1" / "results"
MAN = MIRROR / "manifests"
NOW = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def git(repo, *a):
    p = subprocess.run(["git", "-C", str(repo), *a], capture_output=True,
                       text=True, encoding="utf-8", errors="replace")
    return p.stdout.strip() if p.returncode == 0 else None


def jload(p):
    return json.loads(Path(p).read_text(encoding="utf-8"))


def main():
    MAN.mkdir(parents=True, exist_ok=True)
    build = jload(RESULTS / "build-report.json")
    inv = jload(RESULTS / "inventory.json")
    probe = jload(RESULTS / "probe.json")

    # ---------- SOURCE-BASELINE.json ----------
    r3a = build["r3a"]
    master = build["master"]
    status_master = git(GAME, "status", "--porcelain").splitlines()
    status_r3a = git(R3A_WT, "status", "--porcelain").splitlines()
    src_delta = [l[3:] for l in status_r3a
                 if l.startswith(" M Game/Source/") or l.startswith("?? Game/Source/")]
    alpha = jload(MIRROR / "project/Documentation/TERRALAB-R3-PLAY/ALPHA-STATE.json")
    baseline = {
        "generated_utc": NOW,
        "tool": "CLOUD-LAB-SYNC-1 build_mirror.py + gen_manifests.py",
        "game_repo": {
            "local_path": str(GAME),
            "remote": git(GAME, "remote", "get-url", "origin"),
            "master_sha": master,
            "master_date": git(GAME, "log", "-1", "--format=%ad", "--date=iso", master),
            "alpha_branch": "codex/r3-alpha1-integration",
            "alpha_sha": r3a,
            "alpha_date": git(GAME, "log", "-1", "--format=%ad", "--date=iso", r3a),
            "merge_base_master_alpha": git(GAME, "merge-base", master, r3a),
            "alpha_ahead_of_master": int(git(GAME, "rev-list", "--count", f"{master}..{r3a}")),
            "worktrees": inv["worktrees"],
            "uncommitted_master_entries": len(status_master),
            "uncommitted_alpha_entries": len(status_r3a),
            "uncommitted_alpha_source_files": src_delta,
            "note": ("Mirror project/Source = committed alpha HEAD. Uncommitted alpha source delta "
                     "(DeepSeek integration in progress) is NOT included; file list recorded here. "
                     "Docs supplements from working tree are marked WORKING_TREE_UNCOMMITTED@2026-12-29."),
        },
        "spf_repo": {"local_path": str(SPF), "head": build["spf_head"],
                     "branch": git(SPF, "branch", "--show-current"),
                     "branches": git(SPF, "branch", "--format=%(refname:short)").splitlines(),
                     "uncommitted_entries": len(git(SPF, "status", "--porcelain").splitlines())},
        "sar_repo": {"local_path": str(SAR), "head": build["sar_head"],
                     "branch": git(SAR, "branch", "--show-current"),
                     "branches": git(SAR, "branch", "--format=%(refname:short)").splitlines(),
                     "uncommitted_entries": len(git(SAR, "status", "--porcelain").splitlines())},
        "rescue_snapshot": {
            "path": str(PROJEKT / "TerraLab-LocalRescue-20261227"),
            "trees_txt": "worktree HEAD snapshot 2026-12-27 (49 worktrees, since pruned; branches kept)",
        },
        "alpha_state": alpha,
        "supplements_working_tree": [
            "project/Documentation/TERRALAB-PACKAGE-STATUS.md",
            "project/Documentation/TERRALAB-INTEGRATION-QUEUE.md",
            "project/Documentation/R&D/AM-PHYSICS-ATLAS-1/",
            "project/Config/DefaultGame.ini",
        ],
    }
    (MAN / "SOURCE-BASELINE.json").write_text(json.dumps(baseline, ensure_ascii=False, indent=1), encoding="utf-8")

    # ---------- INTEGRATION-STATUS.json (parse PACKAGE-STATUS.md working-tree version) ----------
    text = (MIRROR / "project/Documentation/TERRALAB-PACKAGE-STATUS.md").read_text(encoding="utf-8")
    section_map = {
        "Игра": "GAME", "Часть": "PARTIAL", "Отдельный режим": "SEPARATE_MODE",
        "Наблюдение": "OBSERVATION", "Вне игры": "OUT_OF_GAME",
        "Предшественник": "PREDECESSOR", "Служебное": "SERVICE",
    }
    integration = {}
    cur = None
    for line in text.splitlines():
        m = re.match(r"^### (.+?) • \d+", line)
        if m:
            cur = section_map.get(m.group(1).strip(), m.group(1).strip())
            continue
        m = re.match(r"^\| ([a-z0-9\-]+) \| ([0-9a-f]{9}) \| (.+) \|$", line)
        if m and cur:
            integration["terralab/" + m.group(1)] = {
                "class": cur, "short_sha": m.group(2), "note": m.group(3).strip()}
    # water gates historical statuses
    wg = probe["source_gates"].get("Game/Runes/water-gates.json", {})
    integration["_water_gates_historical"] = wg
    # central final RD decisions (verbatim key verdicts)
    integration["_central_final_rd_integration_1"] = {
        "report": "project/Documentation/CENTRAL-FINAL-RD-INTEGRATION-1/REPORT.md",
        "date": "2026-12-26", "base": "ac4d09c6",
        "ue_run": "13/16 run-20261226-170513; known-red: Game.Terrain.LakeSleepReturnsMass, Game.Water.SphLedgerThawLatticeStep, Game.Water.SphSleepFullPath",
        "verdicts": {
            "adaptive-time 1ea59078": "carry BLOCKED; FixedAccumulator ALREADY_IMPLEMENTED; e9b1ee33 test ADOPTED_VERIFIED_SCOPED",
            "simulation-optimization ab4f3497": "C1+C2 EXPERIMENTAL_OFF (bFinalRdCsr=false); C3 Verlet DEFER",
            "simload/wms 1ea59078,f774594c,d46865db": "ALREADY_IMPLEMENTED scoped; new manager REJECT; general queues/multirate DEFER",
            "ars f7a0f533 / wms d46865db / wgs 4da50c0d / matter becf3ed7": "no common proven lifecycle; BLOCKED_REVIEW for game enablement",
            "sparse-field 808e8af9": "sparse_snapshot.hpp bounds/validation BLOCKED; universal engine REJECT",
            "sms f9d4885e,cd4ef790,61db3d35,0313e4eb": "continuum FAIL/BLOCKED; GPU/SIMD NOT_RUN",
        },
    }
    (MAN / "INTEGRATION-STATUS.json").write_text(json.dumps(integration, ensure_ascii=False, indent=1), encoding="utf-8")

    # ---------- SYSTEMS.json (atlas A-O + source dirs + gates) ----------
    atlas_csv = MIRROR / "project/Documentation/R&D/AM-PHYSICS-ATLAS-1/SYSTEMS.csv"
    systems = []
    with atlas_csv.open(encoding="utf-8-sig") as f:
        for row in csv.DictReader(f):
            systems.append(row)
    src_dirs = {
        "A": ["CharacterPhysics", "Characters", "Physics"],
        "B": ["Runes (GravityWellActor)", "AM", "Physics (Stellar)"],
        "C": ["Physics (EMNetworkSubsystem)", "Runes"],
        "D": ["Physics (EM)", "Materials"],
        "E": ["Materials (Thermal*)", "AM", "Data"],
        "F": ["Runes (WaterSph*, RuneShallowWater*)", "Terrain (StTerrainLake*)", "World (SimLoadGovernor)"],
        "G": ["World (TerraSteam)", "MatterInteraction via research/_source"],
        "H": ["Data (MaterialData, materials.csv)", "Materials"],
        "I": ["Materials (MaterialContactReactions)", "Physics (MaterialReactions)"],
        "J": ["SMS", "Playable (PlayableYardJoint)"],
        "K": ["World (SimLoadGovernor)", "Runes (RunePhysicsWorldSubsystem)", "Central"],
        "L": ["CharacterPhysics", "World (TerraCargo)", "Playable (PlayableWoodGrip)"],
        "M": ["World (TerraWorkshop, TerraCraftGraph, TerraRegions)", "Levels (Slice*)"],
        "N": ["Runes (RuneCasterComponent)", "Casting", "Magic", "UI (ChainBuilder)"],
        "O": ["WMS", "ARS", "World (TerraWorldFrame, ZoneStateSubsystem)", "Terrain (StTerrainWorld)"],
    }
    gate_files = [k for k in probe["source_gates"]]
    for s in systems:
        s["source_dirs_game_module"] = src_dirs.get(s["id"], [])
        s["mirror_source_root"] = "project/Source/Game/"
    systems_out = {
        "generated_utc": NOW,
        "source": "AM-PHYSICS-ATLAS-1/SYSTEMS.csv (working tree 2026-12-29) + inventory",
        "systems": systems,
        "gate_files": gate_files,
        "external_frameworks": {
            "SPF": {"mirror": "project/External/SPF", "head": build["spf_head"],
                    "role": "Sangius Physics Framework: thermal/state/circuits solvers, reference oracles"},
            "SAR": {"mirror": "project/External/SAR", "head": build["sar_head"],
                    "role": "Sangius Adaptive Runtime: adaptive presentation/runtime adapters"},
        },
    }
    (MAN / "SYSTEMS.json").write_text(json.dumps(systems_out, ensure_ascii=False, indent=1), encoding="utf-8")

    # ---------- RESEARCH.json + RESEARCH-INVENTORY.csv ----------
    inv_by_branch = {b["branch"]: b for b in inv["branches"]}
    research = []
    for rp in build["research_pkgs"]:
        pkg_dir = MIRROR / "research" / rp["category"] / rp["package"]
        report = pkg_dir / "REPORT.md"
        purpose = ""
        if report.exists():
            for line in report.read_text(encoding="utf-8", errors="replace").splitlines():
                line = line.strip()
                if line and not line.startswith(("#", "---", "=")):
                    purpose = line[:300]
                    break
            if not purpose:
                purpose = report.read_text(encoding="utf-8", errors="replace").splitlines()[0][:300]
        integ = integration.get(rp["branch"], {})
        key = []
        for kf in ("REPORT.md", "SPEC.md", "HANDOFF.md", "LIMITATIONS.md", "MANIFEST.json", "AUDIT.md"):
            if (pkg_dir / kf).exists():
                key.append(kf)
        tests = sorted(str(p.relative_to(pkg_dir)).replace("\\", "/")
                       for p in pkg_dir.rglob("*.py")
                       if p.name.startswith(("test_", "selftest")) or p.name.endswith("_selftest.py")
                       or p.parent.name == "tests")
        research.append({
            "package": rp["package"], "category": rp["category"],
            "branch": rp["branch"], "sha": rp["sha"], "date": rp["date"],
            "source_path": rp["source_path"],
            "mirror_path": f"research/{rp['category']}/{rp['package']}",
            "files": rp["files"], "bytes": rp["bytes"],
            "purpose_first_line": purpose, "key_files": key, "python_tests": tests,
            "integration_class": integ.get("class", "UNKNOWN"),
            "integration_note": integ.get("note", ""),
        })
    (MAN / "RESEARCH.json").write_text(json.dumps({"generated_utc": NOW, "packages": research},
                                                  ensure_ascii=False, indent=1), encoding="utf-8")
    with (RESULTS / "RESEARCH-INVENTORY.csv").open("w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["package", "category", "branch", "sha", "date", "integration_class",
                    "files", "bytes", "key_files", "python_tests_count", "mirror_path",
                    "source_path", "purpose_first_line", "integration_note"])
        for r in research:
            w.writerow([r["package"], r["category"], r["branch"], r["sha"], r["date"],
                        r["integration_class"], r["files"], r["bytes"], ";".join(r["key_files"]),
                        len(r["python_tests"]), r["mirror_path"], r["source_path"],
                        r["purpose_first_line"], r["integration_note"]])

    # ---------- TESTS.json ----------
    tests = {"generated_utc": NOW, "cpu_python": [], "cpu_cpp_standalone": [],
             "ue_required": [], "gpu_required": []}
    for p in sorted(MIRROR.rglob("*.py")):
        rel = str(p.relative_to(MIRROR)).replace("\\", "/")
        if rel.startswith("tools/"):
            continue
        if p.name.startswith(("test_", "selftest")) or p.name.endswith("_selftest.py") or p.name == "test_package.py":
            tests["cpu_python"].append(rel)
    for p in sorted((MIRROR / "tests/standalone/central-harness").rglob("*")):
        if p.suffix in (".cpp", ".h", ".hpp") or p.name == "CMakeLists.txt":
            tests["cpu_cpp_standalone"].append(str(p.relative_to(MIRROR)).replace("\\", "/"))
    for p in sorted((MIRROR / "project/Source").rglob("*Tests.cpp")):
        tests["ue_required"].append(str(p.relative_to(MIRROR)).replace("\\", "/"))
    for p in sorted(MIRROR.rglob("*.hlsl")):
        tests["gpu_required"].append(str(p.relative_to(MIRROR)).replace("\\", "/"))
    tests["counts"] = {k: len(v) for k, v in tests.items() if isinstance(v, list)}
    (MAN / "TESTS.json").write_text(json.dumps(tests, ensure_ascii=False, indent=1), encoding="utf-8")

    print("manifests written:")
    for k in ("SOURCE-BASELINE.json", "INTEGRATION-STATUS.json", "SYSTEMS.json", "RESEARCH.json", "TESTS.json"):
        print(" ", k, (MAN / k).stat().st_size, "bytes")
    print("integration branches parsed:", len([k for k in integration if k.startswith("terralab/")]))
    print("research packages:", len(research))
    print("tests counts:", tests["counts"])


if __name__ == "__main__":
    main()
