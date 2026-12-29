#!/usr/bin/env python3
"""Generate SOURCE-MANIFEST.json for all SPF files, reference copies and research."""
from __future__ import annotations

import hashlib
import json
import subprocess
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = Path(r"C:/Users/Hasee/Desktop/projekt/Game")
COMMIT = "de595b56cc575e41d6549271fbfd3178204b9417"

EXCLUDED_DIRS = {
    ".git",
    "Core/build",
    "Core/bin",
    "__pycache__",
    "Unreal/Binaries",
    "Unreal/Intermediate",
    "Unreal/Saved",
    "Unreal/DerivedDataCache",
    ".pytest_cache",
    ".venv",
}
HANDLED_PREFIXES = ("Reference/", "HistoricalResearch/")
EXCLUDE_FILES = {"SOURCE-MANIFEST.json"}


def sha256_file(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def is_excluded(rel: str) -> bool:
    if rel in EXCLUDE_FILES:
        return True
    if rel.startswith("Evidence/"):
        return True  # generated evidence is tracked separately; avoids self-referential hashes
    if rel.startswith(HANDLED_PREFIXES):
        return True
    parts = rel.split("/")
    if "core/build" in rel.lower() or "core/bin" in rel.lower():
        return True
    for d in EXCLUDED_DIRS:
        if rel == d or rel.startswith(d + "/"):
            return True
    if "__pycache__" in parts or rel.endswith(".pyc"):
        return True
    if any(part == ".venv" for part in parts):
        return True
    # Generated Unreal output can appear under plugin subdirectories as well.
    if rel.startswith("Unreal/") and any(part in {"Binaries", "Intermediate", "Saved", "DerivedDataCache"} for part in parts):
        return True
    return False


def git_head_readonly(repo: Path) -> str | None:
    if not (repo / ".git").exists():
        return None
    try:
        out = subprocess.check_output(["git", "-C", str(repo), "rev-parse", "HEAD"], stderr=subprocess.DEVNULL, timeout=5)
        return out.decode().strip()
    except Exception:
        return None


SPECIAL: dict[str, dict] = {
    "Core/include/spf/ThermalMaterial.h": {
        "source_paths": ["Game/Source/Game/Materials/MaterialProfile.h"],
        "dependencies": ["Core/src/ThermalMaterial.cpp"],
        "implementation_status": "IMPLEMENTED",
        "confirmation_status": "CORE_VERIFIED",
        "known_limitations": "FFieldState/ApplyFieldDelta omitted; no UObject/UE_LOG; formulas unchanged.",
        "local_changes": [
            "USTRUCT/UPROPERTY/UENUM/GAME_API replaced by plain C++17 declarations",
            "FMath helpers replaced with std::max/min equivalent",
            "UE_LOG warning-once replaced by per-profile diagnostics strings",
            "FFieldState::ApplyFieldDelta omitted from vertical slice",
            "internal constant renamed SMALL_NUMBER->SPF_SMALL_NUMBER to avoid UE macro collision in canonical UBT compilation (formula unchanged)",
        ],
    },
    "Core/src/ThermalMaterial.cpp": {
        "source_paths": ["Game/Source/Game/Materials/MaterialProfile.cpp"],
        "dependencies": ["Core/include/spf/ThermalMaterial.h"],
        "implementation_status": "IMPLEMENTED",
        "confirmation_status": "CORE_VERIFIED",
        "known_limitations": "Formulas unchanged; decomposition branch not independently exercised by SPF experiments.",
        "local_changes": ["UE containers/log replaced with standard C++; thermodynamic formulas unchanged"],
    },
    "Core/include/spf/MaterialCsv.h": {
        "source_paths": ["Game/Source/Game/Data/MaterialData.h", "Game/Source/Game/Materials/MaterialProfile.h"],
        "dependencies": ["Core/include/spf/ThermalMaterial.h"],
        "implementation_status": "IMPLEMENTED",
        "confirmation_status": "CORE_VERIFIED",
        "known_limitations": "Subset of source UMaterialData fields needed for thermal vertical slice and metadata.",
        "local_changes": ["UE UObject/UPROPERTY material data asset replaced by plain record struct"],
    },
    "Core/src/MaterialCsv.cpp": {
        "source_paths": ["Game/Source/Game/Data/MaterialData.cpp", "Game/Source/Game/Materials/MaterialProfile.h"],
        "dependencies": ["Core/include/spf/MaterialCsv.h", "Core/src/ThermalMaterial.cpp", "Data/Materials/materials.csv"],
        "implementation_status": "IMPLEMENTED",
        "confirmation_status": "CORE_VERIFIED",
        "known_limitations": "Legacy cp_s/cp_l/cp_g/lf/lv fallbacks accepted if present; current CSV has modern columns; no physical values invented.",
        "local_changes": ["ImportFromRow/ToProfile mapping ported to standalone CSV reader with same fallback semantics"],
    },
    "Core/cli/main.cpp": {
        "source_paths": ["Game/Source/Game/Materials/MaterialProfile.cpp", "Game/Source/Game/Data/MaterialData.cpp"],
        "dependencies": ["Core/include/spf/MaterialCsv.h", "Core/include/spf/ThermalMaterial.h", "Core/include/spf/Version.h"],
        "implementation_status": "IMPLEMENTED",
        "confirmation_status": "CORE_VERIFIED_BY_TESTS",
        "known_limitations": "CLI wrapper; computes thermal state only; JSON structured output.",
        "local_changes": ["New SPF CLI around adapted algorithm; no new physics formula"],
    },
    "Core/tests/test_thermal.cpp": {
        "source_paths": ["Game/Source/Game/Materials/MaterialEnthalpyTests.cpp"],
        "dependencies": ["Core/include/spf/MaterialCsv.h", "Core/include/spf/ThermalMaterial.h"],
        "implementation_status": "IMPLEMENTED",
        "confirmation_status": "CORE_VERIFIED",
        "known_limitations": "Standalone checks mirror source invariants plus catalog row tests; Source UE automation tests remain in Reference.",
        "local_changes": ["Reimplemented water enthalpy invariant tests in standalone C++; added catalog Copper/Granite/Quartz/Iron checks"],
    },
    "Core/src/ThermalMaterial.cpp ": {},
    "Data/Materials/materials.csv": {
        "source_paths": ["Game/docs/data/materials.csv"],
        "dependencies": [],
        "implementation_status": "DATA_SOURCE_UNMODIFIED",
        "confirmation_status": "VERIFIED_HASH_AND_TESTS",
        "known_limitations": "Source catalog has no explicit uncertainty table; missing values reported as DATA_MISSING; 5286 rows at this commit.",
        "local_changes": [],
    },
    "Data/Materials/schema.json": {
        "source_paths": ["Game/docs/data/materials.csv"],
        "dependencies": ["Data/Materials/materials.csv"],
        "implementation_status": "NEW_SPF_DERIVED",
        "confirmation_status": "VERIFIED_BY_TESTS",
        "known_limitations": "Machine-readable description of source columns; descriptions authored, values not changed.",
        "local_changes": ["New schema derived from committed CSV header semantics"],
    },
    "Data/Materials/catalog-metadata.json": {
        "source_paths": ["Game/docs/data/materials.csv"],
        "dependencies": ["Data/Materials/materials.csv", "Data/Materials/schema.json"],
        "implementation_status": "GENERATED_DATA",
        "confirmation_status": "VERIFIED_HASH_AND_TESTS",
        "known_limitations": "Generated statistics from canonical CSV; regenerate if snapshot changes.",
        "local_changes": ["New metadata artifact"],
    },
    "Core/include/spf/ThermalSnapshot.h": {
        "source_paths": [],
        "dependencies": ["Core/include/spf/ThermalMaterial.h", "Core/include/spf/MaterialCsv.h", "Core/include/spf/ThermalSnapshot.cpp"],
        "implementation_status": "IMPLEMENTED",
        "confirmation_status": "CORE_AND_UE_RUNTIME_PARITY_VERIFIED",
        "known_limitations": "Lumped material thermal snapshot v1 only; FNV-1a64 diagnostic checksum not cryptographic or cross-platform bitwise proof.",
        "local_changes": ["New canonical snapshot/restore/replay API around unchanged thermal formulas"],
    },
    "Core/src/ThermalSnapshot.cpp": {
        "source_paths": ["Game/Source/Game/Materials/MaterialProfile.cpp"],
        "dependencies": ["Core/include/spf/ThermalSnapshot.h", "Core/src/ThermalMaterial.cpp", "Core/src/MaterialCsv.cpp"],
        "implementation_status": "IMPLEMENTED",
        "confirmation_status": "CORE_AND_UE_RUNTIME_PARITY_VERIFIED",
        "known_limitations": "Canonical transition/snapshot/restore/replay path; restore verifies checksum, material revision and enthalpy inversion consistency; no persistence format migration beyond schema 1.0.",
        "local_changes": ["New atomic thermal session/energy ledger/snapshot module using adapted MaterialProfile formulas unchanged; helper names SPF-prefixed for UE unity safety"],
    },
    "Core/tests/test_thermal_snapshot.cpp": {
        "source_paths": [],
        "dependencies": ["Core/include/spf/ThermalSnapshot.h", "Core/src/ThermalSnapshot.cpp"],
        "implementation_status": "IMPLEMENTED",
        "confirmation_status": "CORE_VERIFIED_BY_TESTS",
        "known_limitations": "Standalone C++ snapshot/restore/replay/atomicity/ledger/stale-revision tests.",
        "local_changes": ["New SPF thermal snapshot test harness"],
    },
    "Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/Public/SangiusThermalBridge.h": {
        "source_paths": [],
        "dependencies": ["Core/include/spf/ThermalSnapshot.h", "Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/Private/SangiusThermalBridge.cpp"],
        "implementation_status": "IMPLEMENTED",
        "confirmation_status": "UE_RUNTIME_VERIFIED_WATER_COPPER_PARITY",
        "known_limitations": "Native C++ bridge only (not Blueprint invocation verified); no Chaos/SPH/fields actuator; one isolated session per instance, not thread-safe per instance.",
        "local_changes": ["New thin native bridge public API using UE types; no second thermal formula implementation"],
    },
    "Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/Private/SangiusThermalBridge.cpp": {
        "source_paths": [],
        "dependencies": ["SangiusThermalBridge.h", "SangiusMaterialCatalog.h", "Core/include/spf/ThermalSnapshot.h"],
        "implementation_status": "IMPLEMENTED",
        "confirmation_status": "UE_RUNTIME_VERIFIED_WATER_COPPER_PARITY",
        "known_limitations": "Uses exact-byte staged canonical Core thermal TUs compiled by UBT; no automatic physics actuator, no packaged runtime test.",
        "local_changes": ["Thin bridge over canonical InitializeThermalSession/ApplyThermalEnergy/RestoreThermalSession/ReplayThermalSnapshot; atomic failure semantics"],
    },
    "Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/Private/SangiusPhysicsAutomationTests.cpp": {
        "source_paths": [],
        "dependencies": ["SangiusMaterialCatalog.h", "SangiusThermalBridge.h", "Data/Reference/thermal_bridge_parity_cases.tsv"],
        "implementation_status": "IMPLEMENTED",
        "confirmation_status": "UE_RUNTIME_VERIFIED_CATALOG_AND_THERMAL_PARITY",
        "known_limitations": "Nullrhi isolated editor/commandlet automation only; not packaged runtime, not RHI visual proof, not Blueprint invocation.",
        "local_changes": ["New catalog parity + native thermal bridge parity 23-case automation consuming TSV expected values generated from independent oracle"],
    },
    "Data/Reference/thermal_bridge_parity_cases.tsv": {
        "source_paths": [],
        "dependencies": ["Tools/build_thermal_bridge_parity.py"],
        "implementation_status": "GENERATED_DATA",
        "confirmation_status": "GENERATED_FROM_INDEPENDENT_ORACLE_AND_CANONICAL_CLI",
        "known_limitations": "Expected values generated from independent Python oracle + canonical checksum; consumed by UE automation test only, not a runtime contract.",
        "local_changes": ["New generated parity corpus TSV"],
    },
    "Data/Reference/thermal_bridge_stale_revision_snapshot.json": {
        "source_paths": [],
        "dependencies": ["Tools/build_thermal_bridge_parity.py"],
        "implementation_status": "GENERATED_FIXTURE",
        "confirmation_status": "GENERATED_VALID_CHECKSUM_STALE_REVISION_FIXTURE",
        "known_limitations": "Test fixture only: valid FNV checksum, deliberately wrong catalog row/revision.",
        "local_changes": ["New stale-revision rejection fixture"],
    },
    "Data/Reference/thermal_bridge_tampered_snapshot.json": {
        "source_paths": [],
        "dependencies": ["Tools/build_thermal_bridge_parity.py"],
        "implementation_status": "GENERATED_FIXTURE",
        "confirmation_status": "GENERATED_TAMPERED_CHECKSUM_FIXTURE",
        "known_limitations": "Test fixture only: altered state with old checksum for rejection test.",
        "local_changes": ["New checksum tamper fixture"],
    },
    "Data/PhysicalConstants/physical_constants.json": {
        "source_paths": ["Game/Source/Game/Physics/PhysicalUnits.h"],
        "dependencies": [],
        "implementation_status": "COPIED_REFERENCE_AND_DATA_EXTRACT",
        "confirmation_status": "CROSS_CHECKED_AGAINST_SOURCE",
        "known_limitations": "C++ conversion helper not compiled in SPF Core yet; constants mirror source header.",
        "local_changes": ["Extracted constants/conversion factors to JSON; values unchanged"],
    },
}

KNOWLEDGE_SOURCES = {
    "Data/Knowledge/processes.json": ["Game/Source/Game/Data/MaterialData.cpp", "Game/Source/Game/Materials/MaterialProfile.cpp", "Game/Source/Game/Terrain/terrain-gates.json", "Game/Source/Game/Runes/water-gates.json"],
    "Data/Knowledge/contracts.json": ["Game/docs/CANON.md", "Game/docs/SPH-PRESSURE-FORM-1.md", "Game/docs/SPH-PRESSURE-SI-1.md", "Game/docs/SPH-NEIGHBOR-2.md", "Game/docs/PENDING-PROGRESS-1.md", "Game/docs/AM-03-ENERGY-1.md", "Game/docs/AM-03A.md", "Game/docs/AM-03B.md", "Game/docs/PLANET-PLAN.md", "Game/Source/Game/Terrain/terrain-gates.json"],
    "Data/Knowledge/known_issues.json": ["Game/docs/SPH-PRESSURE-SI-1.md", "Game/Source/Game/Terrain/terrain-gates.json", "Game/Source/Game/Runes/water-gates.json", "Game/docs/PIE-CLAW-DIAG-20261130.md", "AGENTS.md"],
    "Data/Knowledge/evidence.json": ["Game/Source/Game/Terrain/terrain-gates.json", "Game/Source/Game/Runes/water-gates.json", "Game/Source/Game/World/world-gates.json", "Game/docs/archive/STATUS-2026-12-07.md"],
    "Data/Knowledge/experiments.json": ["Core/src/ThermalMaterial.cpp"],
    "Data/Knowledge/source_migration.json": ["Evidence/reference-copy.json"],
}


def main() -> int:
    copy = json.loads((ROOT / "Evidence" / "reference-copy.json").read_text(encoding="utf-8"))
    mat_meta = json.loads((ROOT / "Data" / "Materials" / "catalog-metadata.json").read_text(encoding="utf-8"))
    entries: list[dict] = []

    for rec in copy["reference_files"]:
        src_path = rec["source_path"]
        leaf = src_path.rsplit("/", 1)[-1]
        is_test = "Tests" in leaf or "Test" in leaf
        is_gate = leaf.endswith("-gates.json") or "acceptance.json" in leaf
        entries.append(
            {
                "target_path": rec["target_path"],
                "source_repository": copy["source_repo"],
                "source_commit": COMMIT,
                "source_path": src_path,
                "source_paths": [src_path],
                "source_sha256": rec["sha256"],
                "sha256": rec["sha256"],
                "size_bytes": rec["size_bytes"],
                "provenance_class": "REFERENCE_UNMODIFIED",
                "dependencies": (
                    ["unreal_engine_5.8_reference_only"]
                    if src_path.startswith("Game/Source/")
                    else ["reference_documentation_or_data"]
                ),
                "implementation_status": (
                    "REFERENCE_ORIGINAL_TEST" if is_test else ("REFERENCE_GATE_EVIDENCE" if is_gate else "REFERENCE_UNMODIFIED")
                ),
                "confirmation_status": "SOURCE_COMMIT_BLOB_VERIFIED_NOT_VERIFIED_IN_SPF",
                "known_limitations": "Unchanged committed source snapshot; not compiled by SPF Core unless separately adapted; source blockers remain as documented in Data/Knowledge.",
                "local_changes": [],
            }
        )

    for rec in copy["external_files"]:
        entries.append(
            {
                "target_path": rec["target_path"],
                "source_repository": "external_research_not_in_source_commit",
                "source_commit": None,
                "source_path": rec["source_path"],
                "source_paths": [rec["source_path"]],
                "source_sha256": rec["sha256"],
                "sha256": rec["sha256"],
                "size_bytes": rec["size_bytes"],
                "provenance_class": "HISTORICAL_RESEARCH_UNMODIFIED",
                "dependencies": [],
                "implementation_status": "HISTORICAL_RESEARCH_FILE",
                "confirmation_status": "HISTORICAL_NOT_CURRENT_VERIFICATION",
                "known_limitations": "Historical/research artifact; provenance separate from committed snapshot; not current contract or verification.",
                "local_changes": [],
            }
        )

    owner_prov_path = ROOT / "HistoricalResearch" / "OWNER-HISTORICAL-PROVENANCE.json"
    owner_prov_entries = 0
    if owner_prov_path.exists():
        owner_prov = json.loads(owner_prov_path.read_text(encoding="utf-8"))
        art = owner_prov["artifact"]
        art_path = ROOT / art["target_path"]
        if art_path.exists():
            actual_sha = sha256_file(art_path)
            if actual_sha != art["sha256"]:
                raise SystemExit(f"owner historical artifact hash mismatch: {actual_sha} != {art['sha256']}")
            entries.append(
                {
                    "target_path": art["target_path"],
                    "source_repository": "owner_historical_artifact_not_in_source_commit",
                    "source_commit": None,
                    "source_path": art["source_path"],
                    "source_paths": [art["source_path"]],
                    "source_sha256": art["sha256"],
                    "sha256": actual_sha,
                    "size_bytes": art_path.stat().st_size,
                    "provenance_class": "HISTORICAL_RESEARCH_UNMODIFIED",
                    "dependencies": ["HistoricalResearch/OWNER-HISTORICAL-PROVENANCE.json"],
                    "implementation_status": "HISTORICAL_RESEARCH_FILE",
                    "confirmation_status": "HISTORICAL_NOT_CURRENT_VERIFICATION",
                    "known_limitations": "Historical owner plan/tech recommendations; claims not current verification; no external code copied into SPF.",
                    "local_changes": [],
                }
            )
            owner_prov_entries += 1
        prov_rel = str(owner_prov_path.relative_to(ROOT)).replace("\\", "/")
        entries.append(
            {
                "target_path": prov_rel,
                "source_repository": None,
                "source_commit": None,
                "source_path": None,
                "source_paths": [],
                "source_sha256": None,
                "sha256": sha256_file(owner_prov_path),
                "size_bytes": owner_prov_path.stat().st_size,
                "provenance_class": "OWNER_HISTORICAL_PROVENANCE_RECORD",
                "dependencies": [art["target_path"]],
                "implementation_status": "PROVENANCE_REGISTERED",
                "confirmation_status": "HASH_VERIFIED_IN_MANIFEST_GENERATION",
                "known_limitations": "Provenance metadata only; does not verify historical claims.",
                "local_changes": ["New SPF provenance record for copied owner artifact"],
            }
        )
        owner_prov_entries += 1

    # Product files not in Reference/HistoricalResearch
    for p in sorted(ROOT.rglob("*")):
        if not p.is_file():
            continue
        rel = str(p.relative_to(ROOT)).replace("\\", "/")
        if is_excluded(rel):
            continue
        special = SPECIAL.get(rel)
        if special:
            source_paths = special.get("source_paths", [])
            source_sha = None
            if source_paths:
                ref = ROOT / "Reference" / source_paths[0]
                if ref.exists():
                    source_sha = sha256_file(ref)
            entries.append(
                {
                    "target_path": rel,
                    "source_repository": copy["source_repo"] if source_paths else None,
                    "source_commit": COMMIT if source_paths else None,
                    "source_path": source_paths[0] if source_paths else None,
                    "source_paths": source_paths,
                    "source_sha256": source_sha,
                    "sha256": sha256_file(p),
                    "size_bytes": p.stat().st_size,
                    "provenance_class": "ADAPTED_CORE" if rel.startswith("Core/") else "DATA_DERIVED_OR_COPIED",
                    "dependencies": special.get("dependencies", []),
                    "implementation_status": special["implementation_status"],
                    "confirmation_status": special["confirmation_status"],
                    "known_limitations": special["known_limitations"],
                    "local_changes": special["local_changes"],
                }
            )
            continue
        # Generic classification by area
        prototype_files = {
            "Core/include/spf/RepresentationMapping.h",
            "Core/src/RepresentationMapping.cpp",
            "Core/tests/test_representation.cpp",
        }
        if rel in prototype_files:
            prov = "NEW_SPF_PROTOTYPE"
            deps = ["EXTERNAL-TECH-REGISTRY.json", "SPF-REPRESENTATION-MAPPING.md", "SPF-PHYSICAL-RESIDENCY.md"]
            impl = "PROTOTYPED"
            conf = "ISOLATED_PROTOTYPE_TESTS_AND_INDEPENDENT_ORACLE_PASS; NOT_UE_CHAOS_VERIFIED"
            lim = "Policy/control prototype only; not a physics solver; no UE/Chaos binding; Chaos collider-swap wake remains engine-level risk; no SOFA/AGX code used."
            changes = []
        elif rel.startswith("Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/Private/SangiusCoreStaging/"):
            prov = "GENERATED_CORE_STAGING"
            deps = ["Tools/sync_spf_core_to_ue.py", "Core/src/ThermalMaterial.cpp", "Core/src/ThermalSnapshot.cpp"]
            impl = "GENERATED_EXACT_BYTE_FROM_CANONICAL_CORE"
            conf = "HASH_CHECKED_BEFORE_UE_BUILD"
            lim = "Generated exact-byte staging; edit canonical Core and run Tools/sync_spf_core_to_ue.py --write; UBT compiles same translation units inside SangiusPhysicsRuntime."
            changes = []
        elif rel.startswith("Core/python/spf/"):
            if rel.endswith(("sph_pressure_energy.py", "sph_pressure_energy_suite.py", "sph_mixed_resolution.py", "sph_uniform_patch_policy.py", "matter_separation.py")):
                prov = "NEW_SPF_RESEARCH_REFERENCE"
                deps = ["Data/Reference/sph_pressure_energy_cases.json", "SPF-SPH-PRESSURE-ENERGY-REFERENCE-1.md"]
                impl = "RESEARCH_REFERENCE_IMPLEMENTED"
                conf = "RESEARCH_ONLY_TESTS_PASSED_NOT_PRODUCTION_SPH"
                lim = "Independent research/reference solver/harness only; fixed-H scope; production SPH stepping OFF; no Terra gate cleared."
                changes = []
            elif rel.endswith("integration_audits.py"):
                prov = "NEW_SPF_AUDIT_TOOL"
                deps = ["Evidence/thermal-bridge-audit.json", "Evidence/sar-compatibility-audit.json"]
                impl = "AUDIT_IMPLEMENTED"
                conf = "READ_ONLY_AUDIT_TESTS_PASSED"
                lim = "Read-only follow-up audit tool; does not modify thermal bridge, SAR or canonical contracts."
                changes = []
            else:
                prov = "NEW_SPF_SERVICE_ADAPTATION"
                deps = ["Data/Materials/materials.csv", "Data/Knowledge/*.json"]
                if rel.endswith("references.py"):
                    deps = ["EXTERNAL-TECH-REGISTRY.json"]
                elif rel.endswith("representation.py"):
                    deps = ["Core/include/spf/RepresentationMapping.h", "SPF-REPRESENTATION-MAPPING.md"]
                impl = "IMPLEMENTED"
                conf = (
                    "CORE_VERIFIED_BY_TESTS"
                    if p.name != "oracle.py"
                    else "CORE_VERIFIED_INDEPENDENT_ORACLE"
                )
                lim = "SPF adaptation layer; not a second production physics engine (oracle/test helpers are test-only)."
                changes = []
        elif rel == "EXTERNAL-TECH-REGISTRY.json":
            prov = "NEW_SPF_REGISTRY"
            deps = ["EXTERNAL-TECH-COMPARISON.md"]
            impl = "IMPLEMENTED"
            conf = "VERIFIED_BY_TESTS_AND_MCP_PROTOCOL"
            lim = "Research registry; license/owner review required before reuse; no external code/data copied."
            changes = []
        elif rel.startswith("Core/"):
            prov = "NEW_SPF_CORE_BUILD"
            deps = []
            impl = "IMPLEMENTED"
            conf = "CORE_VERIFIED_BY_TESTS"
            lim = "Standalone C++17 build scaffolding."
            changes = []
        elif rel.startswith("Data/Reference/"):
            prov = "NEW_SPF_REFERENCE_CORPUS"
            deps = ["SPF-SPH-PRESSURE-ENERGY-REFERENCE-1.md" if "sph_pressure_energy" in rel else "SPF-SPH-REFERENCE-PLAN.md"]
            impl = "GENERATED_OR_AUTHORED_REFERENCE_CORPUS"
            conf = "DECLARED_RESEARCH_CORPUS_TESTS_PASSED"
            lim = "Research/reference corpus only; not production acceptance; tolerances/failure modes predeclared."
            changes = []
        elif rel.startswith("Data/Knowledge/"):
            prov = "NEW_SPF_KNOWLEDGE"
            deps = KNOWLEDGE_SOURCES.get(rel, [])
            impl = "IMPLEMENTED"
            conf = "VERIFIED_BY_TESTS"
            lim = "Authored SPF knowledge/contracts/registry from cited source; historical vs current separated."
            changes = ["New SPF knowledge artifact"]
        elif rel.startswith("Data/Guides/"):
            prov = "NEW_SPF_GUIDE"
            deps = ["Data/Knowledge/contracts.json", "Data/Knowledge/known_issues.json"]
            impl = "IMPLEMENTED"
            conf = "VERIFIED_BY_MCP_GUIDE_TEST"
            lim = "Agent guide; not physical law by itself."
            changes = ["New SPF agent guide"]
        elif rel.startswith("Tests/"):
            prov = "NEW_SPF_TEST"
            deps = ["Core/python/spf", "Core/bin/spf-core.exe", "MCP/Server/server.py"]
            impl = "IMPLEMENTED"
            conf = "PASSED_IN_EVIDENCE_PYTHON_TESTS"
            lim = "Automated regression tests for bootstrap scope; not UE runtime tests."
            changes = []
        elif rel.startswith("Tools/"):
            prov = "NEW_SPF_TOOLING"
            deps = []
            impl = "IMPLEMENTED"
            conf = "USED_TO_PRODUCE_EVIDENCE"
            lim = "Read-only provenance/verification tooling; never modifies source repo."
            changes = []
        elif rel.startswith("MCP/"):
            prov = "NEW_SPF_MCP"
            deps = ["Core/python/spf", "Data/Guides", "Data/Knowledge"]
            impl = "IMPLEMENTED"
            conf = "PROTOCOL_VERIFIED" if rel.endswith("server.py") else "VERIFIED_BY_TESTS"
            lim = "Local stdio MCP; no arbitrary shell/filesystem tool; OpenCode GUI session not directly run."
            changes = ["New SPF MCP artifact"]
        elif rel.startswith("Unreal/"):
            prov = "NEW_SPF_UE_PLUGIN_SOURCE"
            deps = ["Unreal Engine 5.8", "Data/Materials/materials.csv (canonical runtime path)"]
            impl = "IMPLEMENTED_SOURCE_AND_ISOLATED_UE_RUNTIME_VERIFIED"
            conf = "CATALOG_AND_CANONICAL_STAGED_THERMAL_BRIDGE_RUNTIME_VERIFIED_ISOLATED_PROJECT"
            lim = "Catalog loader + canonical staged thermal bridge native API; no Chaos/SPH/fields bridge, no packaged runtime, no editor panel; isolated SangiusPhysicsTest only."
            changes = ["New independent SPF UE plugin/test project source; not linked to original game"]
        elif rel.startswith("Integration/SAR/"):
            prov = "NEW_SPF_SAR_CONTRACT_ARTIFACT"
            deps = ["SPF-SAR-INTERFACE.md", "Data/Knowledge/contracts.json", "Data/Knowledge/known_issues.json"]
            if rel.endswith(".schema.json"):
                impl = "JSON_SCHEMA_DRAFT_2020_12_CONTRACT"
                conf = "VALIDATED_BY_REAL_JSONSCHEMA_IN_SPF"
            elif "/fixtures/" in rel:
                impl = "CONTRACT_FIXTURE_POSITIVE_OR_NEGATIVE"
                conf = "VALIDATED_BY_REAL_JSONSCHEMA_IN_SPF"
            elif rel.endswith("migration-packet.json"):
                impl = "MIGRATION_PACKET_PARTIAL"
                conf = "HASHES_AND_MAPPING_VERIFIED_IN_SPF"
            elif rel.endswith("behavioral-scenarios.json"):
                impl = "BEHAVIORAL_SCENARIO_CORPUS"
                conf = "EXECUTED_BY_INDEPENDENT_PYTHON_STATE_MACHINE"
            elif rel.endswith("requirements-contract.txt"):
                impl = "PINNED_OPEN_SOURCE_TEST_DEPENDENCY_SET"
                conf = "LICENSE_AND_VERSION_VERIFIED_MIT"
            else:
                impl = "CONTRACT_FIXTURE_OR_MANIFEST"
                conf = "VERIFIED_IN_SPF_TESTS"
            lim = "Contract/schema/fixture/migration only; no SAR runtime integration, no actuator; SAR_SCHEMA_MATCH not claimed."
            changes = []
        elif rel.startswith("Integration/"):
            prov = "NEW_SPF_INTEGRATION_DOC"
            deps = ["Data/Knowledge/contracts.json", "Data/Knowledge/known_issues.json"]
            impl = "DOCUMENTED"
            conf = "DOCUMENTATION_ONLY"
            lim = "Integration boundary doc; adapters not implemented yet."
            changes = []
        elif rel.startswith("Evidence/"):
            prov = "SPF_EVIDENCE_ARTIFACT"
            deps = ["Tools/verify_all.py"]
            impl = "GENERATED_FROM_REAL_RUNS"
            conf = "MEASURED_IN_THIS_SESSION"
            lim = "Evidence snapshot for this session; paths/commands recorded."
            changes = []
        elif rel in {
            "README.md",
            "AGENTS.md",
            "CHANGELOG.md",
            "SPF-STATUS.md",
            "SPF-NEXT.md",
            "Documentation/ARCHITECTURE.md",
            "EXTERNAL-TECH-COMPARISON.md",
            "SPF-REPRESENTATION-MAPPING.md",
            "SPF-REPRESENTATION-3D-RESEARCH.md",
            "SPF-SAR-INTERFACE.md",
            "SPF-SOLVER-COUPLING.md",
            "SPF-PHYSICAL-RESIDENCY.md",
            "SPF-SPH-REFERENCE-PLAN.md",
            "SPF-MATERIAL-FUNCTIONS.md",
            "SPF-ADAPTIVE-INDICATORS.md",
            "SPF-SPH-PRESSURE-ENERGY-REFERENCE-1.md",
            "SPF-SPH-MIXED-RESOLUTION-1.md",
            "SPF-SPH-UNIFORM-PATCH-POLICY-1.md",
            "SPF-MATTER-SEPARATION-1.md",
            "SPF-SAR-CONTRACT-HARDENING-1.md",
            "SPF-MATTER-SEPARATION-CORE-PORT-1.md",
        }:
            prov = "NEW_SPF_DOCUMENTATION"
            deps = ["Data/Knowledge", "Evidence", "EXTERNAL-TECH-REGISTRY.json"]
            impl = "DOCUMENTED"
            conf = "UPDATED_WITH_EVIDENCE"
            lim = "Documentation/research plan; refer to SPF-STATUS for honest implementation scope."
            changes = []
        else:
            prov = "NEW_SPF_FILE"
            deps = []
            impl = "IMPLEMENTED"
            conf = "VERIFIED_BY_TESTS" if rel == ".gitignore" else "RECORDED"
            lim = ""
            changes = []
        entries.append(
            {
                "target_path": rel,
                "source_repository": None,
                "source_commit": None,
                "source_path": None,
                "source_paths": [],
                "source_sha256": None,
                "sha256": sha256_file(p),
                "size_bytes": p.stat().st_size,
                "provenance_class": prov,
                "dependencies": deps,
                "implementation_status": impl,
                "confirmation_status": conf,
                "known_limitations": lim,
                "local_changes": changes,
            }
        )

    provenance_counts: dict[str, int] = {}
    for e in entries:
        provenance_counts[e["provenance_class"]] = provenance_counts.get(e["provenance_class"], 0) + 1
    manifest = {
        "schema_version": "1.0",
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "spf_version": "0.1.0",
        "source_repository": copy["source_repo"],
        "source_commit": COMMIT,
        "spf_git_head_at_manifest": git_head_readonly(ROOT),
        "source_isolation_policy": "Source repo is READ-ONLY. Reference files copied via git ls-tree/cat-file at commit; no hardlinks/symlinks; source never modified.",
        "evidence_policy": "Evidence/ artifacts are generated by real runs and tracked separately (see Evidence/verify-all-summary.json); SOURCE-MANIFEST covers source/reference/research/product files.",
        "summary": {
            "total_entries": len(entries),
            "reference_committed_files": len(copy["reference_files"]),
            "reference_committed_bytes": copy["copied_committed_bytes"],
            "external_research_files": len(copy["external_files"]) + owner_prov_entries,
            "catalog": {
                "source_path": copy["material_catalog"]["source_path"],
                "target_path": copy["material_catalog"]["target_path"],
                "sha256": copy["material_catalog"]["sha256"],
                "bytes": copy["material_catalog"]["bytes"],
                "row_count": mat_meta.get("row_count"),
                "unique_id_count": mat_meta.get("unique_id_count"),
            },
            "provenance_counts": provenance_counts,
        },
        "excluded_policy": copy["excluded_policy"],
        "entries": entries,
    }
    out = ROOT / "SOURCE-MANIFEST.json"
    out.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({"entries": len(entries), "counts": provenance_counts, "bytes": out.stat().st_size}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
