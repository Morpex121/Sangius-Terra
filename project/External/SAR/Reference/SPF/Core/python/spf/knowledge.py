from __future__ import annotations

import json
import subprocess
from functools import lru_cache
from pathlib import Path
from typing import Any

from . import SPF_API_VERSION, SPF_VERSION, SOURCE_COMMIT
from .paths import DATA_DIR, EVIDENCE_DIR, GUIDES_DIR, KNOWLEDGE_DIR, SPF_ROOT


class SpfError(Exception):
    def __init__(self, code: str, message: str, details: dict[str, Any] | None = None):
        super().__init__(message)
        self.code = code
        self.message = message
        self.details = details or {}

    def to_dict(self) -> dict[str, Any]:
        out = {"status": "ERROR", "error": {"code": self.code, "message": self.message}}
        if self.details:
            out["error"]["details"] = self.details
        return out


def _load_json(path: Path) -> dict[str, Any]:
    with path.open("r", encoding="utf-8") as f:
        return json.load(f)


@lru_cache(maxsize=1)
def processes_data() -> dict[str, Any]:
    return _load_json(KNOWLEDGE_DIR / "processes.json")


@lru_cache(maxsize=1)
def contracts_data() -> dict[str, Any]:
    return _load_json(KNOWLEDGE_DIR / "contracts.json")


@lru_cache(maxsize=1)
def known_issues_data() -> dict[str, Any]:
    return _load_json(KNOWLEDGE_DIR / "known_issues.json")


@lru_cache(maxsize=1)
def evidence_data() -> dict[str, Any]:
    return _load_json(KNOWLEDGE_DIR / "evidence.json")


@lru_cache(maxsize=1)
def experiments_data() -> dict[str, Any]:
    return _load_json(KNOWLEDGE_DIR / "experiments.json")


@lru_cache(maxsize=1)
def source_migration_data() -> dict[str, Any]:
    return _load_json(KNOWLEDGE_DIR / "source_migration.json")


def guide_names() -> list[str]:
    return sorted(p.stem for p in GUIDES_DIR.glob("*.md"))


def get_guide(name: str) -> dict[str, Any]:
    requested = name.strip()
    key = requested.upper().replace("-", "_")
    for p in GUIDES_DIR.glob("*.md"):
        if p.stem.upper() == key:
            return {
                "status": "OK",
                "guide": p.stem,
                "available_guides": guide_names(),
                "content": p.read_text(encoding="utf-8"),
            }
    raise SpfError("GUIDE_NOT_FOUND", f"unknown guide: {name}", {"available_guides": guide_names()})


def list_guides() -> dict[str, Any]:
    return {
        "status": "OK",
        "guides": [
            {"name": p.stem, "path": str(p.relative_to(SPF_ROOT)).replace("\\", "/")}
            for p in sorted(GUIDES_DIR.glob("*.md"))
        ],
    }


def get_contract(subsystem: str | None = None) -> dict[str, Any]:
    contracts = contracts_data()["contracts"]
    if subsystem is None:
        return {
            "status": "OK",
            "available_contracts": sorted(contracts.keys()),
            "contracts": {
                k: {
                    "subsystem": v.get("subsystem"),
                    "status": v.get("status"),
                    "statement": v.get("statement"),
                }
                for k, v in contracts.items()
            },
        }
    key = subsystem.strip()
    if key not in contracts:
        # light alias normalization
        norm = key.lower().replace("-", "_").replace(" ", "_")
        for k in contracts:
            if k.lower() == norm:
                key = k
                break
    if key not in contracts:
        raise SpfError(
            "CONTRACT_NOT_FOUND",
            f"unknown contract/subsystem: {subsystem}",
            {"available_contracts": sorted(contracts.keys())},
        )
    return {"status": "OK", "contract_id": key, **contracts[key]}


def known_issues(
    *,
    category: str | None = None,
    subsystem: str | None = None,
    status: str | None = None,
    query: str | None = None,
    limit: int = 100,
) -> dict[str, Any]:
    data = known_issues_data()
    items = data["issues"]
    allowed_cats = set(data["categories"])
    if category and category not in allowed_cats:
        raise SpfError(
            "INVALID_CATEGORY",
            f"unknown issue category: {category}",
            {"categories": data["categories"]},
        )
    q = (query or "").casefold()
    out = []
    for item in items:
        if category and item["category"] != category:
            continue
        if subsystem and subsystem.casefold() not in item["affected_subsystem"].casefold():
            continue
        if status and item["status"].casefold() != status.casefold():
            continue
        if q:
            hay = " ".join(
                [
                    item.get("id", ""),
                    item.get("title", ""),
                    item.get("description", ""),
                    item.get("affected_subsystem", ""),
                ]
            ).casefold()
            if q not in hay:
                continue
        out.append(item)
    limit = max(1, min(int(limit), 500))
    return {
        "status": "OK",
        "categories": data["categories"],
        "total": len(out),
        "count": min(len(out), limit),
        "items": out[:limit],
    }


def evidence(
    *,
    subsystem: str | None = None,
    process: str | None = None,
    material: str | None = None,
    status: str | None = None,
    id: str | None = None,
    kind: str | None = None,
    limit: int = 200,
) -> dict[str, Any]:
    data = evidence_data()
    out = []
    for e in data.get("entries", []):
        if id and e.get("id", "").casefold() != id.casefold():
            continue
        if subsystem and subsystem.casefold() not in e.get("subsystem", "").casefold():
            continue
        if process and process not in (e.get("processes") or []):
            continue
        if material and material.casefold() not in [str(m).casefold() for m in (e.get("materials") or [])]:
            continue
        if status and e.get("status", "").casefold() != status.casefold():
            continue
        if kind and e.get("kind", "").casefold() != kind.casefold():
            continue
        out.append(e)
    limit = max(1, min(int(limit), 500))
    return {
        "status": "OK",
        "note": data.get("note"),
        "total": len(out),
        "count": min(len(out), limit),
        "items": out[:limit],
    }


def list_experiments() -> dict[str, Any]:
    from .experiments import core_binary, core_backend_status

    backend = core_backend_status()
    exps = []
    oracle = experiments_data().get("oracle")
    for e in experiments_data().get("experiments", []):
        entry = dict(e)
        entry["oracle"] = oracle
        entry["backend_ready"] = backend["ready"]
        entry["availability"] = "AVAILABLE" if backend["ready"] else "BLOCKED"
        if not backend["ready"]:
            entry["blocked_reason"] = backend.get("reason")
        exps.append(entry)
    return {
        "status": "OK",
        "backend": experiments_data().get("backend"),
        "oracle": experiments_data().get("oracle"),
        "backend_status": backend,
        "count": len(exps),
        "experiments": exps,
    }


def _read_git_head_no_subprocess(repo: Path) -> str | None:
    """Pure read of .git/HEAD (no subprocess, no network, no mutation)."""
    try:
        git_dir = repo / ".git"
        if git_dir.is_file():
            text = git_dir.read_text(encoding="utf-8").strip()
            if text.startswith("gitdir:"):
                git_dir = (repo / text[7:].strip()).resolve()
        if not git_dir.is_dir():
            return None
        head = (git_dir / "HEAD").read_text(encoding="utf-8").strip()
        if head.startswith("ref:"):
            ref_name = head[4:].strip()
            ref_path = git_dir / ref_name
            if ref_path.exists():
                return ref_path.read_text(encoding="utf-8").strip()
            packed = git_dir / "packed-refs"
            if packed.exists():
                for line in packed.read_text(encoding="utf-8").splitlines():
                    if line and not line.startswith(("#", "^")):
                        parts = line.split()
                        if len(parts) == 2 and parts[1] == ref_name:
                            return parts[0]
            return None
        return head if len(head) == 40 else None
    except Exception:
        return None


def source_status() -> dict[str, Any]:
    mig = source_migration_data()
    manifest_path = SPF_ROOT / "SOURCE-MANIFEST.json"
    manifest_info: dict[str, Any] = {"path": "SOURCE-MANIFEST.json", "present": manifest_path.exists()}
    if manifest_path.exists():
        try:
            man = _load_json(manifest_path)
            manifest_info.update(
                {
                    "schema_version": man.get("schema_version"),
                    "generated_at_utc": man.get("generated_at_utc"),
                    "entry_count": len(man.get("entries", [])),
                    "spf_git_head_at_manifest": man.get("spf_git_head_at_manifest"),
                }
            )
        except Exception as exc:  # pragma: no cover
            manifest_info["error"] = str(exc)
    # MCP stays pure read: no subprocess/network/filesystem mutation. The read-only
    # source HEAD check is performed by Tools/verify_isolation.py and stored here.
    check_path = EVIDENCE_DIR / "source-check.json"
    check: dict[str, Any] = {}
    if check_path.exists():
        try:
            check = _load_json(check_path)
        except Exception as exc:  # pragma: no cover
            check = {"error": str(exc)}
    source_head_now = check.get("source_head_observed_now_readonly")
    spf_head = _read_git_head_no_subprocess(SPF_ROOT) or check.get("spf_git_head")
    divergences = []
    if source_head_now and source_head_now != mig["source_commit_copied"]:
        divergences.append(
            {
                "kind": "source_repo_head_moved_since_copy",
                "copied_commit": mig["source_commit_copied"],
                "observed_source_head": source_head_now,
                "action": "read-only detection; SPF does not auto-sync or overwrite files",
            }
        )
    return {
        "status": "OK",
        "spf_version": SPF_VERSION,
        "spf_api_version": SPF_API_VERSION,
        "spf_git_head": spf_head or "UNCOMMITTED_OR_NOT_RECORDED",
        "source_commit_copied": mig["source_commit_copied"],
        "source_head_at_copy": mig["source_head_at_copy"],
        "source_head_observed_now_readonly": source_head_now,
        "source_check_timestamp_utc": check.get("checked_at_utc"),
        "source_repository": mig["source_repository"],
        "source_repository_policy": "READ-ONLY; never modified by SPF",
        "migration_status": "partial_core_vertical_slice",
        "migrated_modules": mig.get("modules", []),
        "known_divergences": divergences
        + [
            {
                "kind": "reference_vs_core_separation",
                "note": "Reference/ is not compiled by Core/CMakeLists.txt; no duplicate UCLASS/subsystems.",
            }
        ],
        "untracked_or_research_provenance": mig.get("untracked_or_research_provenance", []),
        "missing_research_references": mig.get("missing_research_references", []),
        "manifest": manifest_info,
        "verification_status": {
            "core_thermal": "CORE_VERIFIED",
            "catalog": "VERIFIED_BY_HASH_AND_TESTS",
            "mcp": "PROTOCOL_AND_TOOL_VERIFIED_IN_BOOTSTRAP_TESTS",
            "unreal_plugin": "see SPF-STATUS.md / Evidence/ue-plugin.json",
            "reference_modules_not_ported": "NOT_PROVEN_IN_SPF",
        },
    }


def describe() -> dict[str, Any]:
    procs = processes_data()
    issues = known_issues_data()["issues"]
    contracts = contracts_data()["contracts"]
    try:
        from .references import registry_meta

        ref_meta = registry_meta()
    except Exception:
        ref_meta = {"available": False}
    blockers = [
        {
            "id": i["id"],
            "category": i["category"],
            "status": i["status"],
            "title": i["title"],
        }
        for i in issues
        if i.get("status") in {"BLOCKED", "OPEN", "KNOWN_RED", "UNVERIFIED", "SCOPED"}
    ]
    return {
        "status": "OK",
        "name": "Sangius Physics Framework (SPF)",
        "version": SPF_VERSION,
        "api_version": SPF_API_VERSION,
        "source_commit": SOURCE_COMMIT,
        "purpose": "Independent physics toolkit for matter/material state, physical laws/contracts, adaptive representations, MCP access, experiments and UE integration.",
        "architecture": {
            "principles": [
                "MATTER EXISTS CONTINUOUSLY",
                "SIMULATION IS ADAPTIVE",
                "REPRESENTATION DOES NOT DEFINE PHYSICAL LAW",
            ],
            "spf_owns": [
                "material data and catalog",
                "physical laws/contracts",
                "material state, thermal energy, enthalpy, phase transitions, composition",
                "fields (future/reference)",
                "adaptive representation contracts",
                "geometry transforms and specialized solvers",
                "state preservation contracts",
            ],
            "unreal_chaos_owns": [
                "native contacts and collisions",
                "friction and supported rigid body dynamics",
                "native sleep/wake and physics scene",
                "rendering, characters, animation, Niagara, audio",
            ],
            "integration_layer": [
                "units",
                "geometry/collision publication",
                "physical effect transfer",
                "state sync",
                "representation lifecycle",
                "engine diagnostics",
            ],
            "authority_rule": "One authoritative owner per physical state; no duplicate motion/mass/energy solver.",
        },
        "supported_subsystems": {
            "working_in_spf_core": [
                "material catalog (5286 rows)",
                "material query/inspection/capabilities",
                "lumped thermal material state (adapted MaterialProfile enthalpy/phase algorithm)",
                "isolated representation mapping / physical residency policy prototype SPF-REP-1 (C++, not UE/Chaos runtime verified)",
                "external technology registry + MCP reference search/inspect",
                "knowledge/contracts/evidence/known issues",
                "MCP server + CLI + independent oracle",
            ],
            "reference_only_or_blocked": [
                "SPH fluids (production stepping disabled; SPH-PRESSURE-SI-1 BLOCKED)",
                "REST lake/water support and freeze/thaw general scope",
                "terrain support residency (TERRAIN-SUPPORT-1 BLOCKED)",
                "geometry SLICE/fracture",
                "fields/gravity/stellar/cosmic",
                "persistence (AM-02 copper line only)",
                "adaptive/collective matter",
                "UE runtime physics bridge / editor panel",
            ],
        },
        "representations": procs.get("representations", {}),
        "execution_environments": procs.get("environments", {}),
        "physical_processes": [
            {
                "id": p["id"],
                "name": p["name"],
                "representations": p.get("representations", []),
                "available_in": [
                    env
                    for env, imp in p.get("implementations", {}).items()
                    if imp.get("availability") == "AVAILABLE" and imp.get("status") == "IMPLEMENTED"
                ],
                "blocked_by": p.get("blocker_issue_ids", []),
            }
            for p in procs.get("processes", [])
        ],
        "contracts": [
            {"id": k, "subsystem": v.get("subsystem"), "status": v.get("status")}
            for k, v in contracts.items()
        ],
        "external_technology_registry": ref_meta,
        "external_reference_tools": ["physics_reference_search", "physics_reference_inspect"],
        "known_blockers": blockers,
        "guides": {
            "tool": "physics_get_guide",
            "available": guide_names(),
            "start_here": "START_HERE",
            "note": "Ordinary MCP tools work even if client does not auto-load MCP resources/prompts.",
        },
        "recommended_first_calls": [
            "physics_get_guide(name='START_HERE')",
            "material_search(query='Water')",
            "material_inspect(material_id='Copper')",
            "material_capabilities(material_id='Water')",
            "physics_known_issues(subsystem='SPH')",
            "physics_validate(material_id='Copper', process='thermal_single_phase_heating', initial_state={'mass_kg':1,'temperature_K':300,'heat_energy_J':44450}, representation='lumped_material_state', execution_environment='spf_core_cpp')",
            "physics_experiment(experiment_id='thermal_water_fusion_partial')",
            "physics_reference_search(query='representation')",
            "physics_reference_inspect(reference_id='sofa')",
            "physics_test(suite='representation_prototype')",
        ],
    }
