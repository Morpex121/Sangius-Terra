"""External technology registry access (SPF-EXTERNAL-TECH-1)."""
from __future__ import annotations

from functools import lru_cache
from typing import Any

from .knowledge import SpfError
from .paths import SPF_ROOT

REGISTRY_PATH = SPF_ROOT / "EXTERNAL-TECH-REGISTRY.json"


@lru_cache(maxsize=1)
def _registry() -> dict[str, Any]:
    import json

    return json.loads(REGISTRY_PATH.read_text(encoding="utf-8"))


def registry_meta() -> dict[str, Any]:
    data = _registry()
    return {
        "schema_version": data.get("schema_version"),
        "generated_at_utc": data.get("generated_at_utc"),
        "gate": data.get("gate"),
        "path": "EXTERNAL-TECH-REGISTRY.json",
        "status_legend": data.get("status_legend", {}),
        "category_legend": data.get("category_legend", {}),
        "summary": data.get("summary", {}),
        "prototype": data.get("prototype", {}),
    }


def _summary(tech: dict[str, Any]) -> dict[str, Any]:
    lic = tech.get("license", {})
    return {
        "id": tech["id"],
        "name": tech["name"],
        "status": tech["status"],
        "category": tech.get("category"),
        "categories": tech.get("categories", []),
        "source_urls": tech.get("source_urls", []),
        "version_or_commit": tech.get("version_or_commit", {}),
        "license": {
            "name": lic.get("name"),
            "spdx": lic.get("spdx"),
            "commercial": lic.get("commercial"),
            "code_copied": lic.get("code_copied"),
        },
        "integration_cost": tech.get("integration_cost"),
        "code_copied": tech.get("code_copied"),
        "prototype_refs": tech.get("prototype_refs", []),
        "spf_artifacts": tech.get("spf_artifacts", []),
    }


def search_references(
    *,
    query: str | None = None,
    status: str | None = None,
    license: str | None = None,
    category: str | None = None,
    has_prototype: bool | None = None,
    limit: int = 50,
    offset: int = 0,
) -> dict[str, Any]:
    data = _registry()
    if limit < 0 or limit > 200:
        raise ValueError("limit must be between 0 and 200")
    if offset < 0:
        raise ValueError("offset must be >= 0")
    legend = data.get("status_legend", {})
    if status and status not in legend:
        raise SpfError(
            "INVALID_STATUS",
            f"unknown external technology status: {status}",
            {"allowed_statuses": sorted(legend.keys())},
        )
    q = (query or "").casefold()
    lic_q = (license or "").casefold()
    cat_q = (category or "").casefold()
    matched = []
    for tech in data.get("technologies", []):
        if status and tech.get("status") != status:
            continue
        if cat_q:
            cats = [str(c) for c in tech.get("categories", [tech.get("category", "")])]
            if cat_q not in {c.casefold() for c in cats}:
                continue
        if has_prototype is not None:
            has = bool(tech.get("prototype_refs"))
            if has != bool(has_prototype):
                continue
        lic = tech.get("license", {})
        if lic_q and lic_q not in " ".join(
            str(x) for x in [lic.get("name", ""), lic.get("spdx", ""), "commercial" if lic.get("commercial") else "open_source"]
        ).casefold():
            continue
        if q:
            hay = " ".join(
                [
                    tech.get("id", ""),
                    tech.get("name", ""),
                    tech.get("relevant_algorithm", ""),
                    tech.get("existing_spf_equivalent", ""),
                    tech.get("proposed_adaptation", ""),
                    " ".join(tech.get("known_limitations", [])),
                    " ".join(tech.get("spf_artifacts", [])),
                ]
            ).casefold()
            if q not in hay:
                continue
        matched.append(tech)
    total = len(matched)
    page = matched[offset : offset + limit]
    meta = registry_meta()
    return {
        "status": "OK",
        "registry": {
            "schema_version": meta["schema_version"],
            "gate": meta["gate"],
            "path": meta["path"],
            "status_legend": legend,
            "category_legend": meta.get("category_legend", {}),
            "summary": meta["summary"],
            "prototype": meta["prototype"],
        },
        "total": total,
        "limit": limit,
        "offset": offset,
        "count": len(page),
        "has_more": offset + len(page) < total,
        "items": [_summary(t) for t in page],
    }


def inspect_reference(reference_id: str) -> dict[str, Any]:
    data = _registry()
    key = reference_id.strip().casefold()
    for tech in data.get("technologies", []):
        if tech.get("id", "").casefold() == key:
            return {
                "status": "OK",
                "registry_gate": data.get("gate"),
                "status_legend": data.get("status_legend", {}),
                "technology": tech,
                "prototype": data.get("prototype", {}) if tech.get("prototype_refs") else None,
            }
    raise SpfError(
        "REFERENCE_NOT_FOUND",
        f"unknown external technology reference: {reference_id}",
        {"available_ids": [t.get("id") for t in data.get("technologies", [])]},
    )
