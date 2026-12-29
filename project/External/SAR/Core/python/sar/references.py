from __future__ import annotations

import json
from typing import Any

from .paths import ROOT, SarError


def get_registry() -> dict[str, Any]:
    p = ROOT / "EXTERNAL-TECH-REGISTRY.json"
    if not p.exists():
        raise SarError("EXTERNAL-TECH-REGISTRY.json missing", "DATA_MISSING")
    return json.loads(p.read_text(encoding="utf-8"))


def search_references(query: str = "", category: str = "", disposition: str = "",
                      status: str = "", limit: int = 50, offset: int = 0) -> dict[str, Any]:
    reg = get_registry()
    q = query.lower().strip()
    limit = max(1, min(int(limit), 200))
    offset = max(0, int(offset))
    hits = []
    for e in reg.get("entries", []):
        hay = " ".join(str(e.get(k, "")) for k in ("id", "name", "url", "license", "benefit", "limitations", "role", "existing_equivalent")).lower()
        if q and q not in hay:
            continue
        if category and str(e.get("category", "")) != category:
            continue
        if disposition and str(e.get("disposition", "")) != disposition:
            continue
        if status and str(e.get("status", "")) != status:
            continue
        hits.append({k: e.get(k) for k in ("id", "name", "category", "license", "disposition",
                                            "availability", "status", "url", "used_in_sar")})
    total = len(hits)
    page = hits[offset:offset + limit]
    return {"schema_version": reg.get("schema_version"), "total": total, "offset": offset,
            "limit": limit, "items": page, "note": reg.get("note", "")}


def inspect_reference(reference_id: str) -> dict[str, Any]:
    reg = get_registry()
    for e in reg.get("entries", []):
        if e.get("id") == reference_id:
            return {"found": True, "entry": e, "note": reg.get("note", "")}
    return {"found": False, "error": f"reference id not found: {reference_id}"}


def registry_validation_errors() -> list[str]:
    required = ["id", "name", "url", "commit_or_version", "license", "existing_equivalent",
                "disposition", "availability", "benefit", "integration_cost", "limitations",
                "dependencies", "verification_plan", "measured_result", "attribution",
                "category", "status", "used_in_sar"]
    reg = get_registry()
    errs = []
    seen = set()
    for i, e in enumerate(reg.get("entries", [])):
        for k in required:
            if k not in e:
                errs.append(f"entry {i} ({e.get('id', '?')}) missing {k}")
        if e.get("id") in seen:
            errs.append(f"duplicate id {e.get('id')}")
        seen.add(e.get("id"))
        if e.get("disposition") not in {"reuse", "adapt", "reference", "reject", "defer", "planned"}:
            errs.append(f"bad disposition {e.get('id')}: {e.get('disposition')}")
        if e.get("used_in_sar") and not e.get("measured_result"):
            errs.append(f"used_in_sar without measured_result {e.get('id')}")
    return errs
