"""Independent Python oracle for SPF-MATERIAL-FUNCTIONS-1.

This module implements the property-function contract separately from the C++
evaluator and does not invoke the compiled core. It is used only to cross-check
C++ results and to keep the contract unambiguous.
"""
from __future__ import annotations

import math
from typing import Any

MISSING_ZERO_FIELDS = {"t_boil", "t_melt", "kth", "density"}


def _number(value: Any) -> float | None:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return None
    result = float(value)
    if not math.isfinite(result):
        return None
    return result


def _parse_state_number(state: dict[str, Any], key: str) -> tuple[float | None, str | None]:
    if key not in state:
        return None, "MISSING_STATE_VARIABLE"
    raw = state[key]
    if isinstance(raw, bool):
        return None, "INVALID_STATE_VARIABLE"
    if isinstance(raw, (int, float)):
        value = float(raw)
    elif isinstance(raw, str):
        text = raw.strip()
        if not text:
            return None, "INVALID_STATE_VARIABLE"
        try:
            value = float(text)
        except ValueError:
            return None, "INVALID_STATE_VARIABLE"
    else:
        return None, "INVALID_STATE_VARIABLE"
    if not math.isfinite(value):
        return None, "INVALID_STATE_VARIABLE"
    return value, None


def _base_result(fn: dict[str, Any], material_id: str, doc: dict[str, Any]) -> dict[str, Any]:
    prov = fn.get("provenance", {}) or {}
    return {
        "status": "OK",
        "function_id": fn.get("id", ""),
        "material_id": material_id,
        "property": fn.get("property", ""),
        "kind": fn.get("kind", ""),
        "unit": fn.get("unit", ""),
        "value": None,
        "has_value": False,
        "validity": {"in_range": True, "clamped": False, "out_of_range": False},
        "extrapolation_policy": fn.get("extrapolation_policy", ""),
        "interpolation_policy": fn.get("interpolation_policy", ""),
        "weighting": fn.get("weighting", ""),
        "uncertainty": fn.get("uncertainty", ""),
        "provenance": {"source": prov.get("source", "")},
        "extension": {
            "schema_version": doc.get("schema_version"),
            "extension_version": doc.get("extension_version"),
        },
        "error": None,
        "warnings": [],
    }


def _error(res: dict[str, Any], status: str, code: str, message: str) -> dict[str, Any]:
    res["status"] = status
    res["has_value"] = False
    res["value"] = None
    res["error"] = {"code": code, "message": message}
    return res


def _state_num(res: dict[str, Any], state: dict[str, Any], key: str) -> tuple[float | None, dict[str, Any] | None]:
    value, error = _parse_state_number(state, key)
    if error == "MISSING_STATE_VARIABLE":
        return None, _error(res, "MISSING_STATE_VARIABLE", "MISSING_STATE_VARIABLE", f"state variable required: {key}")
    if error:
        return None, _error(res, "INVALID_STATE", "INVALID_STATE_VARIABLE", f"state variable is not a finite number: {key}")
    return value, None


def evaluate_property_oracle(
    rec: dict[str, Any],
    doc: dict[str, Any],
    *,
    material_id: str,
    property_id: str | None = None,
    function_id: str | None = None,
    state: dict[str, Any] | None = None,
    implicit_unit: str | None = None,
) -> dict[str, Any]:
    state = state or {}
    if function_id is None:
        if not property_id:
            raise ValueError("property_id or function_id is required")
        raw_text = rec["raw"].get(property_id)
        res = {
            "status": "OK",
            "function_id": f"catalog.{rec['id']}.{property_id}",
            "material_id": rec["id"],
            "property": property_id,
            "kind": "constant_catalog",
            "unit": implicit_unit if implicit_unit is not None else "catalog_source_unit",
            "value": None,
            "has_value": False,
            "validity": {"in_range": True, "clamped": False, "out_of_range": False},
            "extrapolation_policy": "refuse",
            "interpolation_policy": "none",
            "weighting": "",
            "uncertainty": "NOT_PROVIDED_BY_SOURCE",
            "provenance": {"source": "Data/Materials/materials.csv"},
            "extension": {"schema_version": "1.0", "extension_version": "implicit_catalog_constant_v1"},
            "error": None,
            "warnings": [],
        }
        if raw_text is None:
            return _error(res, "DATA_MISSING", "CATALOG_FIELD_NOT_PRESENT", f"catalog field not present: {property_id}")
        text = raw_text.strip()
        if not text:
            return _error(res, "DATA_MISSING", "CATALOG_FIELD_EMPTY", f"catalog field is empty: {property_id}")
        try:
            value = float(text)
        except ValueError:
            return _error(res, "DATA_MISSING", "CATALOG_FIELD_NOT_NUMERIC", f"catalog field is not numeric: {property_id}")
        if not math.isfinite(value):
            return _error(res, "DATA_MISSING", "CATALOG_FIELD_NOT_NUMERIC", f"catalog field is not numeric: {property_id}")
        if value == 0.0 and property_id in MISSING_ZERO_FIELDS:
            return _error(res, "DATA_MISSING", "CATALOG_FIELD_ZERO_MISSING", f"catalog field is zero/missing by schema convention: {property_id}")
        res["has_value"] = True
        res["value"] = value
        return res

    fn = next((f for f in doc.get("functions", []) if f.get("id") == function_id), None)
    if fn is None:
        raise KeyError(f"PROPERTY_FUNCTION_NOT_FOUND: {function_id}")
    if fn.get("material_id") != material_id:
        raise ValueError(f"property function {function_id} is bound to material {fn.get('material_id')}, not {material_id}")
    res = _base_result(fn, material_id, doc)
    kind = fn["kind"]

    if kind == "constant_catalog":
        field = fn["field"]
        raw_text = rec["raw"].get(field)
        if raw_text is None:
            return _error(res, "DATA_MISSING", "CATALOG_FIELD_NOT_PRESENT", f"catalog field not present: {field}")
        text = raw_text.strip()
        if not text:
            return _error(res, "DATA_MISSING", "CATALOG_FIELD_EMPTY", f"catalog field is empty: {field}")
        try:
            value = float(text)
        except ValueError:
            return _error(res, "DATA_MISSING", "CATALOG_FIELD_NOT_NUMERIC", f"catalog field is not numeric: {field}")
        if not math.isfinite(value):
            return _error(res, "DATA_MISSING", "CATALOG_FIELD_NOT_NUMERIC", f"catalog field is not numeric: {field}")
        if fn.get("missing_if_zero", True) and value == 0.0:
            return _error(res, "DATA_MISSING", "CATALOG_FIELD_ZERO_MISSING", f"catalog field is zero/missing by policy: {field}")
        res["has_value"] = True
        res["value"] = value
        return res

    if kind == "constant":
        res["has_value"] = True
        res["value"] = float(fn["value"])
        return res

    if kind == "phase_dependent":
        if "phase" not in state or not str(state.get("phase", "")).strip():
            return _error(res, "MISSING_STATE_VARIABLE", "MISSING_STATE_VARIABLE", "state variable required: phase")
        phase = str(state["phase"]).strip()
        values = fn.get("values_by_phase", {})
        if phase not in values:
            res["validity"]["out_of_range"] = True
            res["validity"]["in_range"] = False
            return _error(res, "OUT_OF_RANGE", "PHASE_NOT_DEFINED", f"phase has no value in property function: {phase}")
        res["has_value"] = True
        res["value"] = float(values[phase])
        return res

    if kind == "damage_dependent":
        damage, err_res = _state_num(res, state, "damage")
        if err_res:
            return err_res
        assert damage is not None
        if damage < 0.0 or damage > 1.0:
            res["validity"]["out_of_range"] = True
            res["validity"]["in_range"] = False
            return _error(res, "OUT_OF_RANGE", "DAMAGE_OUT_OF_RANGE", "damage must be within [0,1]")
        res["has_value"] = True
        res["value"] = float(fn["undamaged_value"]) + (float(fn["damaged_value"]) - float(fn["undamaged_value"])) * damage
        return res

    if kind == "composition_dependent":
        weights_sum = 0.0
        weighted = 0.0
        for name, comp_value in fn.get("component_values", {}).items():
            weight, err_res = _state_num(res, state, f"comp_{name}")
            if err_res:
                return err_res
            assert weight is not None
            if weight < 0.0:
                return _error(res, "INVALID_STATE", "NEGATIVE_COMPOSITION_WEIGHT", f"negative composition weight: comp_{name}")
            weights_sum += weight
            weighted += weight * float(comp_value)
        if abs(weights_sum - 1.0) > 1.0e-6:
            return _error(res, "INVALID_STATE", "COMPOSITION_WEIGHTS_NOT_NORMALIZED", "composition weights must sum to 1 within 1e-6")
        res["has_value"] = True
        res["value"] = weighted
        return res

    if kind in {"tabulated", "temperature_dependent"}:
        x_var = "temperature_K" if kind == "temperature_dependent" else fn["x_variable"]
        x, err_res = _state_num(res, state, x_var)
        if err_res:
            return err_res
        assert x is not None
        knots = [(float(k[0]), float(k[1])) for k in fn["knots"]]
        min_x, max_x = knots[0][0], knots[-1][0]
        if x < min_x or x > max_x:
            if fn["extrapolation_policy"] == "clamp":
                x = max(min_x, min(max_x, x))
                res["validity"]["clamped"] = True
                res["validity"]["out_of_range"] = True
                res["validity"]["in_range"] = False
                res["warnings"].append("CLAMPED_OUT_OF_RANGE")
            else:
                res["validity"]["out_of_range"] = True
                res["validity"]["in_range"] = False
                return _error(res, "OUT_OF_RANGE", "INPUT_OUT_OF_RANGE", f"state variable outside valid knot range: {x_var}")
        if x <= min_x:
            value = knots[0][1]
        elif x >= max_x:
            value = knots[-1][1]
        else:
            value = knots[-1][1]
            for (x0, y0), (x1, y1) in zip(knots, knots[1:]):
                if x0 <= x <= x1:
                    t = (x - x0) / (x1 - x0)
                    value = y0 + (y1 - y0) * t
                    break
        res["has_value"] = True
        res["value"] = value
        return res

    if kind == "piecewise":
        x_var = fn["x_variable"]
        x, err_res = _state_num(res, state, x_var)
        if err_res:
            return err_res
        assert x is not None
        segments = fn["segments"]
        min_x = float(segments[0]["min"])
        max_x = float(segments[-1]["max"])
        if x < min_x or x > max_x:
            if fn["extrapolation_policy"] == "clamp":
                x = max(min_x, min(max_x, x))
                res["validity"]["clamped"] = True
                res["validity"]["out_of_range"] = True
                res["validity"]["in_range"] = False
                res["warnings"].append("CLAMPED_OUT_OF_RANGE")
            else:
                res["validity"]["out_of_range"] = True
                res["validity"]["in_range"] = False
                return _error(res, "OUT_OF_RANGE", "INPUT_OUT_OF_RANGE", f"state variable outside valid piecewise range: {x_var}")
        for i, seg in enumerate(segments):
            lo = float(seg["min"])
            hi = float(seg["max"])
            is_last = i == len(segments) - 1
            if x >= lo and (x < hi or (is_last and x <= hi)):
                res["has_value"] = True
                res["value"] = float(seg["value"])
                return res
        res["validity"]["out_of_range"] = True
        res["validity"]["in_range"] = False
        return _error(res, "OUT_OF_RANGE", "PIECEWISE_GAP", "piecewise segments do not cover input value")

    return _error(res, "INVALID_STATE", "UNKNOWN_KIND", f"unknown property function kind: {kind}")
