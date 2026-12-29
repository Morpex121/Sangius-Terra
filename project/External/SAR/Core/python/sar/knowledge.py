from __future__ import annotations

import json
import subprocess
from typing import Any

from .paths import DATA, EVIDENCE, GUIDES, KNOWLEDGE, ROOT, SarError


def _load_json(path) -> Any:
    if not path.exists():
        raise SarError(f"missing data file: {path}", "DATA_MISSING")
    return json.loads(path.read_text(encoding="utf-8"))


def describe() -> dict[str, Any]:
    return {
        "name": "Sangius Adaptive Runtime (SAR)",
        "sar_version": "0.1.0",
        "gate": "SAR-BOOTSTRAP / SAR-CORE-1 / SAR-MCP-1",
        "architecture": "SAR coordinates budgets/envelopes/queues; SPF owns physical admissibility; Unreal owns native execution/GPU/Chaos. No second physics engine or Unreal scheduler.",
        "core_language": "C++17",
        "core_dependencies": "standard library only (no UE headers, no SPF internals, no GPU API, no mandatory Python runtime in Core)",
        "implemented": ["AdaptiveController multi-resource bidirectional", "LegacyGovernor BASELINE_MODEL policy port (not UE runtime)",
                        "WorkScheduler DRR bounded cooperative queues", "MockActuators SYNTHETIC CPU/GPU/VRAM",
                        "Canonical SPF-SAR-2.0 wire adapter/ledger (contract-only, no runtime bridge)",
                        "CLI", "Python oracle/invariants", "stdio MCP server"],
        "not_proven": ["UE plugin compile/load/telemetry (SOURCE_CREATED only)",
                       "real RHI/GPU timing evidence", "production SPH physics",
                       "real UE actuators", "OpenCode end-to-end CLIENT_AGENT_VERIFIED",
                       "SPF-SAR runtime bridge/automatic actuator (contract-only; SAR_SCHEMA_MATCH not claimed)"],
        "honesty_rules": ["DATA != IMPLEMENTED != VERIFIED != AVAILABLE",
                          "Historical PASS is not current runtime PASS",
                          "Synthetic standalone timing is NOT game FPS"],
        "profiles": ["terralab_33ms", "standalone_60fps", "standalone_33ms"],
        "guides": list_guides()["guides"],
        "contracts": [c["id"] for c in _load_json(KNOWLEDGE / "contracts.json").get("contracts", [])],
    }


def get_contract(contract_id: str = "") -> dict[str, Any]:
    data = _load_json(KNOWLEDGE / "contracts.json")
    if not contract_id:
        return {"contracts": [{"id": c["id"], "title": c.get("title"), "status": c.get("status")}
                              for c in data.get("contracts", [])]}
    for c in data.get("contracts", []):
        if c.get("id") == contract_id:
            return {"found": True, "contract": c}
    return {"found": False, "error": f"contract not found: {contract_id}"}


def known_issues(category: str = "", status: str = "", query: str = "", limit: int = 100) -> dict[str, Any]:
    data = _load_json(KNOWLEDGE / "known_issues.json")
    q = query.lower().strip()
    limit = max(1, min(int(limit), 500))
    items = []
    for it in data.get("issues", []):
        if category and it.get("category") != category:
            continue
        if status and it.get("status") != status:
            continue
        hay = json.dumps(it, ensure_ascii=False).lower()
        if q and q not in hay:
            continue
        items.append(it)
    return {"schema_version": data.get("schema_version"), "total": len(items), "items": items[:limit],
            "note": data.get("note", "")}


def list_guides() -> dict[str, Any]:
    guides = sorted(p.stem for p in GUIDES.glob("*.md"))
    return {"guides": guides}


def get_guide(name: str = "") -> dict[str, Any]:
    if not name:
        return list_guides()
    if not name.replace("_", "").replace("-", "").isalnum():
        raise SarError("invalid guide name", "BAD_INPUT")
    for p in GUIDES.glob("*.md"):
        if p.stem.lower() == name.lower():
            return {"name": p.stem, "path": f"Data/Guides/{p.name}", "content": p.read_text(encoding="utf-8")}
    return {"found": False, "error": f"guide not found: {name}", "guides": list_guides()["guides"]}


def evidence(query: str = "", subsystem: str = "", kind: str = "", limit: int = 200) -> dict[str, Any]:
    data = _load_json(KNOWLEDGE / "evidence.json")
    q = query.lower().strip()
    limit = max(1, min(int(limit), 500))
    items = []
    for it in data.get("entries", []):
        if subsystem and it.get("subsystem") != subsystem:
            continue
        if kind and it.get("kind") != kind:
            continue
        if q and q not in json.dumps(it, ensure_ascii=False).lower():
            continue
        items.append(it)
    files = []
    if EVIDENCE.exists():
        files = sorted(str(p.relative_to(ROOT)).replace("\\", "/") for p in EVIDENCE.glob("*.json"))
    return {"schema_version": data.get("schema_version"), "total": len(items), "items": items[:limit],
            "evidence_files": files, "note": data.get("note", "")}


def actuators() -> dict[str, Any]:
    data = _load_json(ROOT / "ACTUATOR-REGISTRY.json")
    return data


def _git_head(repo: str) -> dict[str, Any]:
    """Read-only, non-blocking HEAD check via .git/HEAD + refs files.

    Deliberately avoids spawning git in MCP/CLI: concurrent sessions on large
    original repos can hold locks and a blocking git status/rev-parse would
    stall the stdio server. No writes, no lock acquisition.
    """
    try:
        root = Path(repo)
        gitdir = root / ".git"
        if gitdir.is_file():
            txt = gitdir.read_text(encoding="utf-8", errors="replace").strip()
            if txt.lower().startswith("gitdir:"):
                gitdir = (root / txt.split(":", 1)[1].strip()).resolve()
        head_file = gitdir / "HEAD"
        if not head_file.exists():
            return {"available": False, "error": "no .git/HEAD"}
        val = head_file.read_text(encoding="utf-8", errors="replace").strip()
        if val.startswith("ref:"):
            ref = val.split(":", 1)[1].strip()
            ref_file = gitdir / ref
            if ref_file.exists():
                return {"available": True, "head": ref_file.read_text(encoding="utf-8").strip(),
                        "working_tree_dirty_entries": None,
                        "dirty_note": "not computed (read-only non-blocking mode avoids git status locks)",
                        "method": "read_git_head_file", "read_only": True}
            packed = gitdir / "packed-refs"
            if packed.exists():
                for line in packed.read_text(encoding="utf-8", errors="replace").splitlines():
                    if line.endswith(" " + ref):
                        return {"available": True, "head": line.split()[0],
                                "working_tree_dirty_entries": None, "method": "packed-refs", "read_only": True}
            return {"available": False, "error": f"ref not found: {ref}"}
        return {"available": True, "head": val, "working_tree_dirty_entries": None,
                "method": "detached_head_file", "read_only": True}
    except Exception as exc:  # pragma: no cover
        return {"available": False, "error": str(exc)}


def source_status() -> dict[str, Any]:
    manifest = _load_json(ROOT / "SOURCE-MANIFEST.json")
    hist = _load_json(ROOT / "HistoricalResearch" / "HISTORICAL-MANIFEST.json")
    srcs = manifest.get("sources", {})
    live = {}
    for key in ("Game", "SPF"):
        path = srcs.get(key, {}).get("path", "")
        if path:
            live[key] = _git_head(path)
    drift = {}
    for key in ("Game", "SPF"):
        snap = srcs.get(key, {}).get("head_at_capture")
        now = live.get(key, {}).get("head")
        drift[key] = {"snapshot_head": snap, "live_head": now,
                      "changed_since_capture": bool(now and snap and now != snap),
                      "note": "Snapshot is historical reference; never auto-synced. Parallel source commits are not SAR work."}
    return {
        "schema_version": manifest.get("schema_version"),
        "sar_version": manifest.get("sar_version"),
        "sources": srcs,
        "live_source_check": live,
        "drift": drift,
        "manifest_summary": manifest.get("summary"),
        "historical_manifest": {"originals": len(hist.get("originals", [])),
                                "missing_or_found": hist.get("missing_or_found", [])},
        "policy": manifest.get("capture_policy"),
        "source_repos_read_only": True,
    }
