from __future__ import annotations

import csv
import hashlib
import json
from functools import lru_cache
from pathlib import Path
from typing import Any, Iterable

from .paths import MATERIALS_CSV, MATERIALS_SCHEMA, SPF_ROOT


def _parse_number(value: str | None) -> float | None:
    if value is None:
        return None
    s = value.strip()
    if not s:
        return None
    try:
        return float(s)
    except ValueError:
        return None


def _parse_bool(value: str | None) -> bool:
    return (value or "").strip().lower() in {"1", "true", "yes"}


class MaterialCatalog:
    """Single source of material data for CLI, MCP, tests and future UE plugin.

    Reads the untouched committed `materials.csv` (5286 rows at de595b56).
    No defaults or invented physical values are introduced for missing fields.
    """

    def __init__(self, csv_path: Path | None = None, schema_path: Path | None = None):
        self.csv_path = Path(csv_path or MATERIALS_CSV)
        self.schema_path = Path(schema_path or MATERIALS_SCHEMA)
        self._rows: list[dict[str, Any]] = []
        self._by_id: dict[str, dict[str, Any]] = {}
        self._by_lower_id: dict[str, str] = {}
        self.schema = self._load_schema()
        self.columns: list[str] = [c["name"] for c in self.schema["columns"]]
        self._column_schema = {c["name"]: c for c in self.schema["columns"]}
        self.metadata = self._load_rows()

    def _load_schema(self) -> dict[str, Any]:
        with self.schema_path.open("r", encoding="utf-8") as f:
            return json.load(f)

    def _load_rows(self) -> dict[str, Any]:
        raw = self.csv_path.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        with self.csv_path.open("r", encoding="utf-8-sig", newline="") as f:
            reader = csv.DictReader(f)
            header = list(reader.fieldnames or [])
            if header != self.columns:
                missing = [c for c in self.columns if c not in header]
                extra = [c for c in header if c not in self.columns]
                raise ValueError(
                    f"materials.csv header mismatch vs schema: missing={missing}, extra={extra}"
                )
            for line_no, row in enumerate(reader, start=2):
                if not any((v or "").strip() for v in row.values()):
                    continue
                rec = self._normalize(row, line_no)
                mid = rec["id"]
                if mid in self._by_id:
                    raise ValueError(f"duplicate material id {mid!r} at line {line_no}")
                self._by_id[mid] = rec
                self._by_lower_id[mid.lower()] = mid
                self._rows.append(rec)
        if not self._rows:
            raise ValueError("materials.csv contains no data rows")
        return {
            "source_repository": self.schema["source"]["repository"],
            "source_commit": self.schema["source"]["commit"],
            "source_path": self.schema["source"]["path"],
            "spf_path": str(self.csv_path.relative_to(SPF_ROOT)).replace("\\", "/")
            if self.csv_path.is_relative_to(SPF_ROOT)
            else str(self.csv_path),
            "sha256": sha,
            "size_bytes": len(raw),
            "row_count": len(self._rows),
            "column_count": len(self.columns),
            "columns": self.columns,
            "schema_version": self.schema.get("schema_version"),
            "uncertainty_policy": self.schema.get("uncertainty_policy"),
        }

    def _normalize(self, row: dict[str, str], line_no: int) -> dict[str, Any]:
        raw = {k: (row.get(k) or "") for k in self.columns}
        numeric: dict[str, float | None] = {}
        missing: list[str] = []
        for name in self.columns:
            spec = self._column_schema[name]
            ctype = spec["type"]
            if ctype == "number":
                v = _parse_number(raw[name])
                numeric[name] = v
                required = bool(spec.get("required"))
                zero_is_missing = bool(spec.get("zero_is_missing"))
                is_missing = v is None or (zero_is_missing and v == 0.0)
                if is_missing and (required or zero_is_missing):
                    missing.append(name)
            else:
                v = raw[name].strip()
                if not v:
                    missing.append(name)
        flags = [x.strip() for x in raw["flags"].split("|") if x.strip()]
        enum_values = {
            "phystype": raw["phystype"],
            "category": raw["category"],
            "brittle_response": raw["brittle_response"],
            "proc": raw["proc"],
        }
        rec = {
            "id": raw["id"],
            "name": raw["name"],
            "category": raw["category"],
            "phystype": raw["phystype"],
            "line": line_no,
            "raw": raw,
            "numeric": numeric,
            "flags": flags,
            "flammable": _parse_bool(raw.get("flammable")),
            "source_line": line_no,
            "source_row": line_no - 1,
            "missing_parameters": sorted(set(missing)),
            "composition": {
                "phystype": raw["phystype"],
                "category": raw["category"],
                "gangue": raw["gangue"] or None,
                "yield_pct": numeric.get("yield_pct"),
                "affinities": {
                    k: numeric.get(f"{k}v")
                    for k in ("aff1", "aff2")
                    if raw.get(k)
                },
                "origin": raw["origin"] or None,
            },
            "phase_fields": {
                "t_melt_K": numeric.get("t_melt"),
                "t_boil_K": numeric.get("t_boil"),
                "decomposes_instead_of_melting": "decomposes" in flags,
            },
        }
        # Affinities with school name as key.
        rec["composition"]["affinities"] = {
            raw["aff1"]: numeric.get("aff1v") for _ in [0] if raw.get("aff1")
        }
        if raw.get("aff2"):
            rec["composition"]["affinities"][raw["aff2"]] = numeric.get("aff2v")
        return rec

    def rows(self) -> list[dict[str, Any]]:
        return self._rows

    def resolve_id(self, material_id: str) -> str | None:
        if material_id in self._by_id:
            return material_id
        return self._by_lower_id.get(material_id.strip().lower())

    def get(self, material_id: str) -> dict[str, Any] | None:
        resolved = self.resolve_id(material_id)
        return self._by_id.get(resolved) if resolved else None

    def require(self, material_id: str) -> dict[str, Any]:
        rec = self.get(material_id)
        if rec is None:
            raise KeyError(f"MATERIAL_NOT_FOUND: {material_id}")
        return rec

    def categories(self) -> dict[str, int]:
        counts: dict[str, int] = {}
        for rec in self._rows:
            counts[rec["category"]] = counts.get(rec["category"], 0) + 1
        return dict(sorted(counts.items(), key=lambda kv: (-kv[1], kv[0])))

    def phystypes(self) -> dict[str, int]:
        counts: dict[str, int] = {}
        for rec in self._rows:
            counts[rec["phystype"]] = counts.get(rec["phystype"], 0) + 1
        return dict(sorted(counts.items(), key=lambda kv: (-kv[1], kv[0])))

    def search(
        self,
        *,
        query: str | None = None,
        id: str | None = None,
        id_exact: str | None = None,
        name: str | None = None,
        category: str | None = None,
        phystype: str | None = None,
        flags: Iterable[str] | None = None,
        filters: dict[str, Any] | None = None,
        min_values: dict[str, float] | None = None,
        max_values: dict[str, float] | None = None,
        limit: int = 20,
        offset: int = 0,
    ) -> dict[str, Any]:
        if limit < 0 or limit > 500:
            raise ValueError("limit must be between 0 and 500")
        if offset < 0:
            raise ValueError("offset must be >= 0")
        q = (query or "").strip().casefold()
        want_flags = set(flags or [])
        merged_min = {k: v for k, v in (filters or {}).items() if k.endswith("_min")}
        merged_max = {k: v for k, v in (filters or {}).items() if k.endswith("_max")}
        # also accept properties dict: filters={"density":{"min":..,"max":..}}
        prop_ranges: dict[str, dict[str, float]] = {}
        if filters:
            for k, v in filters.items():
                if isinstance(v, dict) and k in self._column_schema:
                    prop_ranges[k] = v
                elif k.endswith("_min"):
                    merged_min[k[:-4]] = v
                elif k.endswith("_max"):
                    merged_max[k[:-4]] = v
        if min_values:
            for k, v in min_values.items():
                merged_min[k] = v
        if max_values:
            for k, v in max_values.items():
                merged_max[k] = v
        # validate numeric columns
        for k in list(merged_min) + list(merged_max) + list(prop_ranges):
            spec = self._column_schema.get(k)
            if spec is None:
                raise ValueError(f"unknown filter field: {k}")
            if spec["type"] != "number":
                raise ValueError(f"field {k} is not numeric and cannot be range-filtered")
        matched: list[dict[str, Any]] = []
        for rec in self._rows:
            if id_exact is not None and rec["id"] != id_exact:
                continue
            if id is not None and id.casefold() not in rec["id"].casefold():
                continue
            if name is not None and name.casefold() not in rec["name"].casefold():
                continue
            if category is not None and rec["category"].casefold() != category.casefold():
                continue
            if phystype is not None and rec["phystype"].casefold() != phystype.casefold():
                continue
            if want_flags and not want_flags.issubset(set(rec["flags"])):
                continue
            if q:
                haystack = " ".join(
                    [rec["id"], rec["name"], rec["category"], rec["phystype"], rec["raw"]["origin"]]
                ).casefold()
                if q not in haystack:
                    continue
            ok = True
            num = rec["numeric"]
            for k, v in merged_min.items():
                nv = num.get(k)
                if nv is None or nv < float(v):
                    ok = False
                    break
            if not ok:
                continue
            for k, v in merged_max.items():
                nv = num.get(k)
                if nv is None or nv > float(v):
                    ok = False
                    break
            if not ok:
                continue
            for k, rng in prop_ranges.items():
                nv = num.get(k)
                if nv is None:
                    ok = False
                    break
                if "min" in rng and rng["min"] is not None and nv < float(rng["min"]):
                    ok = False
                    break
                if "max" in rng and rng["max"] is not None and nv > float(rng["max"]):
                    ok = False
                    break
            if ok:
                matched.append(rec)
        total = len(matched)
        page = matched[offset : offset + limit] if limit > 0 else []
        return {
            "total": total,
            "limit": limit,
            "offset": offset,
            "count": len(page),
            "has_more": offset + len(page) < total,
            "catalog": {
                "source_commit": self.metadata["source_commit"],
                "source_path": self.metadata["source_path"],
                "sha256": self.metadata["sha256"],
                "row_count": self.metadata["row_count"],
            },
            "items": [self._summary(r) for r in page],
        }

    def _summary(self, rec: dict[str, Any]) -> dict[str, Any]:
        n = rec["numeric"]
        return {
            "id": rec["id"],
            "name": rec["name"],
            "category": rec["category"],
            "phystype": rec["phystype"],
            "density_kg_m3": n.get("density"),
            "t_melt_K": n.get("t_melt") or None,
            "t_boil_K": n.get("t_boil") or None,
            "specific_heat_solid_J_per_kgK": n.get("specific_heat_solid"),
            "specific_heat_liquid_J_per_kgK": n.get("specific_heat_liquid"),
            "specific_heat_gas_J_per_kgK": n.get("specific_heat_gas"),
            "latent_fusion_J_per_kg": n.get("latent_fusion"),
            "latent_vaporization_J_per_kg": n.get("latent_vaporization"),
            "thermal_conductivity_W_per_mK": n.get("kth"),
            "flags": rec["flags"],
            "flammable": rec["flammable"],
            "missing_parameters": rec["missing_parameters"],
        }

    def inspect(self, material_id: str) -> dict[str, Any]:
        rec = self.get(material_id)
        if rec is None:
            raise KeyError(f"MATERIAL_NOT_FOUND: {material_id}")
        schema_by_col = self._column_schema
        parameters: dict[str, Any] = {}
        for name in self.columns:
            if name in {"id", "name", "category", "phystype", "flags"}:
                continue
            spec = schema_by_col[name]
            raw_val = rec["raw"][name]
            if spec["type"] == "number":
                val = rec["numeric"].get(name)
                present = not (
                    val is None or (spec.get("zero_is_missing") and val == 0.0)
                )
                parameters[name] = {
                    "value": val if present else None,
                    "raw": raw_val,
                    "unit": spec["unit"],
                    "present": present,
                    "status": "DATA_PRESENT" if present else "DATA_MISSING",
                    "meaning": spec["description"],
                }
            elif spec["type"] == "boolean":
                parameters[name] = {
                    "value": rec["flammable"],
                    "raw": raw_val,
                    "unit": None,
                    "present": bool(raw_val.strip()),
                    "status": "DATA_PRESENT" if raw_val.strip() else "DATA_MISSING",
                    "meaning": spec["description"],
                }
            else:
                present = bool(raw_val.strip())
                parameters[name] = {
                    "value": raw_val if present else None,
                    "raw": raw_val,
                    "unit": spec["unit"],
                    "present": present,
                    "status": "DATA_PRESENT" if present else "DATA_MISSING",
                    "meaning": spec["description"],
                }
        return {
            "status": "OK",
            "material": {
                "id": rec["id"],
                "name": rec["name"],
                "category": rec["category"],
                "phystype": rec["phystype"],
                "flags": rec["flags"],
                "flammable": rec["flammable"],
                "composition": rec["composition"],
                "phase": rec["phase_fields"],
                "source_line": rec["source_line"],
                "source_row": rec["source_row"],
            },
            "parameters": parameters,
            "missing_parameters": rec["missing_parameters"],
            "uncertainty": {
                "status": "NOT_PROVIDED_BY_SOURCE",
                "note": self.schema.get("uncertainty_policy"),
            },
            "units_system": "SI-derived with source catalog units; temperatures in K, energy in J",
            "source": {
                "repository": self.metadata["source_repository"],
                "commit": self.metadata["source_commit"],
                "path": self.metadata["source_path"],
                "sha256": self.metadata["sha256"],
                "line": rec["source_line"],
            },
        }


@lru_cache(maxsize=1)
def get_catalog() -> MaterialCatalog:
    return MaterialCatalog()
