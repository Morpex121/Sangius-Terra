"""SPF-MATERIAL-FUNCTIONS-1 Python access layer / independent oracle adapter.

Calls the compiled C++ core `property` command, validates the result against
the independent Python oracle, and leaves the canonical catalog untouched.
"""
from __future__ import annotations

import json
import math
from pathlib import Path
from typing import Any

from .catalog import get_catalog
from .knowledge import SpfError
from .material_functions_oracle import evaluate_property_oracle
from .paths import MATERIALS_CSV, SPF_ROOT

FUNCTIONS_PATH = SPF_ROOT / "Data" / "MaterialFunctions" / "property_functions.json"


def _core_binary() -> Path:
    import sys

    from .experiments import core_binary

    return core_binary()


def load_functions_document(path: str | Path | None = None) -> dict[str, Any]:
    p = Path(path) if path else FUNCTIONS_PATH
    if not p.exists():
        raise SpfError("FUNCTIONS_FILE_NOT_FOUND", f"property functions file not found: {p}")
    try:
        doc = json.loads(p.read_text(encoding="utf-8"))
    except Exception as exc:
        raise SpfError("INVALID_FUNCTIONS_JSON", f"cannot parse property functions JSON: {exc}") from exc
    if doc.get("schema_version") != "1.0":
        raise SpfError(
            "UNSUPPORTED_SCHEMA_VERSION",
            f"unsupported property functions schema_version: {doc.get('schema_version')}",
            {"supported": ["1.0"]},
        )
    if not isinstance(doc.get("extension_version"), str) or not doc["extension_version"]:
        raise SpfError("INVALID_FUNCTIONS_DOCUMENT", "extension_version is required")
    if not isinstance(doc.get("functions"), list):
        raise SpfError("INVALID_FUNCTIONS_DOCUMENT", "functions array is required")
    seen: set[str] = set()
    for fn in doc["functions"]:
        for key in ("id", "material_id", "property", "kind", "unit", "extrapolation_policy", "uncertainty", "provenance"):
            if key not in fn or fn[key] in (None, "", {}):
                raise SpfError("INVALID_FUNCTIONS_DOCUMENT", f"function missing required field: {key}")
        if fn["id"] in seen:
            raise SpfError("INVALID_FUNCTIONS_DOCUMENT", f"duplicate property function id: {fn['id']}")
        seen.add(fn["id"])
        if fn["extrapolation_policy"] not in {"refuse", "clamp"}:
            raise SpfError("INVALID_FUNCTIONS_DOCUMENT", f"unsupported extrapolation_policy: {fn['extrapolation_policy']}")
    return doc


def list_property_functions(functions_path: str | Path | None = None) -> dict[str, Any]:
    doc = load_functions_document(functions_path)
    items = []
    for fn in doc["functions"]:
        items.append(
            {
                "id": fn["id"],
                "material_id": fn["material_id"],
                "property": fn["property"],
                "kind": fn["kind"],
                "unit": fn["unit"],
                "interpolation_policy": fn.get("interpolation_policy"),
                "extrapolation_policy": fn.get("extrapolation_policy"),
                "uncertainty": fn.get("uncertainty"),
                "provenance": fn.get("provenance"),
            }
        )
    return {
        "status": "OK",
        "operation": "list_material_property_functions",
        "schema_version": doc.get("schema_version"),
        "extension_version": doc.get("extension_version"),
        "function_count": len(items),
        "functions": items,
        "path": "Data/MaterialFunctions/property_functions.json"
        if Path(functions_path or FUNCTIONS_PATH).resolve() == FUNCTIONS_PATH.resolve()
        else str(functions_path),
    }


def _normalize_state(state: dict[str, Any] | None) -> dict[str, str]:
    out: dict[str, str] = {}
    for key, value in (state or {}).items():
        if not isinstance(key, str) or not key:
            raise SpfError("INVALID_INPUT", "state keys must be non-empty strings")
        if isinstance(value, bool):
            out[key] = "true" if value else "false"
        elif isinstance(value, (int, float)):
            if not math.isfinite(float(value)):
                raise SpfError("INVALID_INPUT", f"state value for {key} must be finite")
            out[key] = repr(value)
        elif isinstance(value, str):
            out[key] = value
        else:
            raise SpfError("INVALID_INPUT", f"state value for {key} must be a scalar string/number")
    return out


def material_property_unit(property_id: str) -> str | None:
    cat = get_catalog()
    for col in cat.schema.get("columns", []):
        if col.get("name") == property_id:
            return col.get("unit")
    return None


def evaluate_material_property(
    material_id: str,
    property_id: str | None = None,
    state: dict[str, Any] | None = None,
    *,
    function_id: str | None = None,
    functions_path: str | Path | None = None,
    verify_oracle: bool = True,
) -> dict[str, Any]:
    if not material_id:
        raise SpfError("INVALID_INPUT", "material_id is required")
    if not function_id and not property_id:
        raise SpfError("INVALID_INPUT", "provide property_id or function_id")
    cat = get_catalog()
    rec = cat.get(material_id)
    if rec is None:
        raise SpfError("MATERIAL_NOT_FOUND", f"material not found: {material_id}")
    resolved_id = rec["id"]
    fpath = Path(functions_path) if functions_path else FUNCTIONS_PATH
    doc = load_functions_document(fpath) if (function_id or verify_oracle) else None
    norm_state = _normalize_state(state)
    cmd_args = [
        "property",
        "--material",
        resolved_id,
        "--csv",
        str(MATERIALS_CSV),
    ]
    if function_id:
        cmd_args += ["--function", function_id, "--functions", str(fpath)]
    else:
        assert property_id is not None
        unit = material_property_unit(property_id)
        cmd_args += ["--property", property_id, "--unit", unit or "catalog_source_unit"]
    for key, value in norm_state.items():
        cmd_args += ["--state", f"{key}={value}"]
    binary = _core_binary()
    if not binary.exists():
        raise SpfError("BACKEND_NOT_AVAILABLE", f"compiled core binary not found at {binary}; run Tools/build_core.ps1")
    try:
        import subprocess

        proc = subprocess.run(
            [str(binary), *cmd_args],
            cwd=str(SPF_ROOT),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=30,
            check=False,
        )
    except Exception as exc:
        raise SpfError("BACKEND_ERROR", f"core property invocation failed: {exc}") from exc
    stdout = proc.stdout.strip()
    try:
        parsed = json.loads(stdout) if stdout else None
    except json.JSONDecodeError:
        parsed = None
    if proc.returncode != 0 or parsed is None:
        msg = None
        if isinstance(parsed, dict):
            msg = (parsed.get("error") or {}).get("message")
        raise SpfError(
            "INVALID_INPUT",
            msg or f"core property evaluation failed with exit code {proc.returncode}",
            {"stdout": stdout[:1000], "stderr": proc.stderr[-1000:]},
        )
    if parsed.get("status") == "ERROR":
        err = parsed.get("error") or {}
        raise SpfError("INVALID_INPUT", err.get("message") or "core returned ERROR")
    result: dict[str, Any] = {
        "status": "OK",
        "operation": "evaluate_material_property",
        "result": parsed,
        "backend": {
            "binary": "Core/bin/spf-core.exe (or platform equivalent)",
            "process_returncode": proc.returncode,
            "stderr": proc.stderr.strip(),
        },
        "catalog": {
            "source_commit": cat.metadata["source_commit"],
            "source_path": cat.metadata["source_path"],
            "sha256": cat.metadata["sha256"],
        },
    }
    if verify_oracle:
        assert doc is not None
        try:
            oracle = evaluate_property_oracle(
                rec,
                doc,
                material_id=resolved_id,
                property_id=property_id,
                function_id=function_id,
                state=norm_state,
                implicit_unit=material_property_unit(property_id) if property_id else None,
            )
        except (KeyError, ValueError) as exc:
            raise SpfError("INVALID_INPUT", str(exc)) from exc
        checks = {
            "status_matches": parsed.get("status") == oracle.get("status"),
            "function_id_matches": parsed.get("function_id") == oracle.get("function_id"),
            "property_matches": parsed.get("property") == oracle.get("property"),
            "kind_matches": parsed.get("kind") == oracle.get("kind"),
            "unit_matches": parsed.get("unit") == oracle.get("unit"),
            "validity_matches": parsed.get("validity") == oracle.get("validity"),
            "error_code_matches": (parsed.get("error") or {}).get("code") == (oracle.get("error") or {}).get("code"),
            "value_presence_matches": bool(parsed.get("has_value")) == bool(oracle.get("has_value")),
        }
        if parsed.get("has_value") and oracle.get("has_value"):
            pv = float(parsed["value"])
            ov = float(oracle["value"])
            checks["value_within_tolerance"] = abs(pv - ov) <= 1.0e-9 * max(1.0, abs(ov))
        else:
            checks["value_within_tolerance"] = parsed.get("value") is None and oracle.get("value") is None
        result["oracle_check"] = {
            "oracle_id": "SPF-INDEPENDENT-PYTHON-MATERIAL-FUNCTION-ORACLE",
            "expected": oracle,
            "checks": checks,
            "pass": all(checks.values()),
        }
        result["verified"] = bool(result["oracle_check"]["pass"])
    else:
        result["oracle_check"] = None
        result["verified"] = parsed.get("status") == "OK" and bool(parsed.get("has_value"))
    return result
