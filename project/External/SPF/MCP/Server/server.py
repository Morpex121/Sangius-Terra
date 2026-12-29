#!/usr/bin/env python3
"""Sangius Physics Framework MCP server (Python, stdio transport).

Protocol stdout is reserved for MCP JSON-RPC; all logging goes to stderr.
No arbitrary shell commands or unrestricted filesystem APIs are exposed:
all operations are allowlisted calls into the SPF package and compiled C++ core.
"""
from __future__ import annotations

import json
import logging
import math
import sys
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "Core" / "python"))

import mcp.types as types  # noqa: E402
from mcp.server import Server  # noqa: E402
from mcp.server.stdio import stdio_server  # noqa: E402

from spf import SPF_VERSION  # noqa: E402
from spf.capabilities import material_capabilities, validate_operation  # noqa: E402
from spf.catalog import get_catalog  # noqa: E402
from spf.experiments import (  # noqa: E402
    benchmark_thermal,
    predict_thermal,
    replay_thermal,
    replay_thermal_snapshot,
    restore_thermal_snapshot,
    run_allowlisted_test,
    run_raw_experiment,
    run_registered_experiment,
    thermal_snapshot,
)
from spf.material_functions import (  # noqa: E402
    evaluate_material_property,
    list_property_functions,
)
from spf.knowledge import (  # noqa: E402
    SpfError,
    describe,
    evidence,
    get_contract,
    get_guide,
    known_issues,
    list_experiments,
    list_guides,
    source_status,
)
from spf.references import inspect_reference, search_references  # noqa: E402

logging.basicConfig(stream=sys.stderr, level=logging.INFO, format="spf-mcp: %(message)s")
log = logging.getLogger("spf-mcp")


_MCP_SPECIAL_NUMBERS = {
    "nan": float("nan"),
    "+nan": float("nan"),
    "-nan": float("nan"),
    "inf": float("inf"),
    "+inf": float("inf"),
    "infinity": float("inf"),
    "+infinity": float("inf"),
    "-inf": float("-inf"),
    "-infinity": float("-inf"),
}


def _thermal_number(value: Any, name: str) -> float:
    """Accept JSON numbers or NaN/Inf sentinel strings for structured error parity.

    Standard JSON has no non-finite numeric literals; sentinel strings let MCP
    clients exercise the same invalid-number handling as CLI/UE without invalid JSON.
    """
    if isinstance(value, bool):
        raise SpfError("INVALID_INPUT", f"{name} must be numeric")
    if isinstance(value, (int, float)):
        return float(value)
    if isinstance(value, str):
        token = value.strip().lower()
        if token in _MCP_SPECIAL_NUMBERS:
            return _MCP_SPECIAL_NUMBERS[token]
        raise SpfError("INVALID_INPUT", f"{name} must be numeric or a NaN/Inf sentinel string")
    raise SpfError("INVALID_INPUT", f"{name} must be numeric")


def _schema(properties: dict[str, Any], required: list[str] | None = None) -> dict[str, Any]:
    return {
        "type": "object",
        "properties": properties,
        "required": required or [],
        "additionalProperties": False,
    }


TOOL_DEFS: list[types.Tool] = [
    types.Tool(
        name="physics_describe",
        description=(
            "Describe SPF architecture, version, source commit, supported subsystems, physical contracts, "
            "execution environments, known blockers and agent onboarding guide map."
        ),
        inputSchema=_schema({}),
    ),
    types.Tool(
        name="physics_get_guide",
        description=(
            "Return an agent guide by name (START_HERE, MATTER_CONTRACT, MATERIAL_GUIDE, "
            "UNITS_AND_PRECISION, ENERGY_CONTRACT, REPRESENTATION_GUIDE, CHAOS_INTEGRATION, "
            "COLLISION_LIFECYCLE, PHYSICAL_SUPPORT, TERRAIN_MATTER, PERSISTENCE_GUIDE, "
            "VERIFICATION_GUIDE, KNOWN_LIMITATIONS, DEVELOPMENT_GUIDE). Omit name to list guides."
        ),
        inputSchema=_schema(
            {
                "name": {"type": "string", "description": "Guide name; omit to list available guides."},
            }
        ),
    ),
    types.Tool(
        name="material_search",
        description=(
            "Search the full committed Sangius Terra material catalog (5286 rows). Filter by id/name "
            "substring, category, phystype, flags and numeric ranges; supports pagination. Returns source provenance."
        ),
        inputSchema=_schema(
            {
                "query": {"type": "string", "description": "Substring in id/name/category/phystype/origin (Unicode)."},
                "id": {"type": "string", "description": "Substring match on material id."},
                "name": {"type": "string", "description": "Substring match on display name."},
                "category": {"type": "string"},
                "phystype": {"type": "string"},
                "flags": {"type": "array", "items": {"type": "string"}, "description": "Required flags (all must be present)."},
                "filters": {
                    "type": "object",
                    "description": "Numeric range filters, e.g. {\"density\":{\"min\":1000,\"max\":3000}} or {\"t_melt_min\":273}.",
                    "additionalProperties": True,
                },
                "limit": {"type": "integer", "minimum": 0, "maximum": 500, "default": 20},
                "offset": {"type": "integer", "minimum": 0, "default": 0},
            }
        ),
    ),
    types.Tool(
        name="material_inspect",
        description=(
            "Inspect one material: full parameters, units, flags/composition/phase fields, missing parameters, "
            "source provenance and uncertainty status (no invented values)."
        ),
        inputSchema=_schema(
            {"material_id": {"type": "string", "description": "Material id, e.g. Water, Copper, Granite."}},
            ["material_id"],
        ),
    ),
    types.Tool(
        name="material_capabilities",
        description=(
            "Return applicability of physical processes for a material as independent dimensions: "
            "DATA_PRESENT/DATA_MISSING/DATA_UNCERTAIN, IMPLEMENTED/NOT_IMPLEMENTED, "
            "CORE_VERIFIED/INTEGRATION_VERIFIED/RUNTIME_VERIFIED/NOT_PROVEN, AVAILABLE/BLOCKED/CONDITIONALLY_AVAILABLE "
            "per representation x execution environment, with blockers/evidence/contracts."
        ),
        inputSchema=_schema(
            {
                "material_id": {"type": "string"},
                "process": {"type": "string", "description": "Optional process id filter."},
                "representation": {"type": "string", "description": "Optional representation filter."},
                "execution_environment": {
                    "type": "string",
                    "description": "Optional environment filter: spf_core_cpp, spf_mcp_isolated, unreal_runtime.",
                },
            },
            ["material_id"],
        ),
    ),
    types.Tool(
        name="physics_validate",
        description=(
            "Validate a proposed physical operation (material x process x representation x environment x initial state). "
            "Returns VALID only after static eligibility AND a real C++ calculation + independent oracle agreement; "
            "otherwise NOT_IMPLEMENTED/BLOCKED/CONDITIONAL/INVALID_INPUT with reasons. Never returns a fabricated PASS."
        ),
        inputSchema=_schema(
            {
                "material_id": {"type": "string"},
                "process": {"type": "string"},
                "initial_state": {
                    "type": "object",
                    "description": "e.g. {\"mass_kg\":1,\"temperature_K\":300,\"heat_energy_J\":44450}",
                    "additionalProperties": True,
                },
                "representation": {"type": "string", "default": "lumped_material_state"},
                "execution_environment": {"type": "string", "default": "spf_core_cpp"},
            },
            ["material_id", "process"],
        ),
    ),
    types.Tool(
        name="material_property_evaluate",
        description=(
            "Evaluate a single deterministic material property via the compiled C++ property-function evaluator "
            "(SPF-MATERIAL-FUNCTIONS-1) with independent Python oracle agreement. With function_id it uses the "
            "versioned production extension Data/MaterialFunctions/property_functions.json; without function_id it "
            "reads a catalog scalar constant property_id directly from materials.csv. Out-of-range/missing-state/"
            "missing-data results are structured statuses, never silent extrapolation or invented values."
        ),
        inputSchema=_schema(
            {
                "material_id": {"type": "string"},
                "property_id": {"type": "string", "description": "Catalog scalar column or function property name."},
                "function_id": {"type": "string", "description": "Registered extension function id, e.g. Copper.thermal_conductivity."},
                "state": {
                    "type": "object",
                    "description": "State variables passed to the evaluator, e.g. {\"phase\":\"Liquid\",\"temperature_K\":323}.",
                    "additionalProperties": True,
                },
            },
            ["material_id"],
        ),
    ),
    types.Tool(
        name="material_property_list",
        description="List registered production material property-function extension aliases, kinds, units, uncertainty and provenance.",
        inputSchema=_schema({}),
    ),
    types.Tool(
        name="physics_get_contract",
        description=(
            "Get a physical or integration contract by subsystem id; omit subsystem to list contracts. "
            "Contracts are tagged CURRENT_CORE_CONTRACT, HISTORICAL_*, BLOCKED_*, REFERENCE_ONLY or FUTURE design."
        ),
        inputSchema=_schema({"subsystem": {"type": "string"}}),
    ),
    types.Tool(
        name="physics_evidence",
        description=(
            "Query evidence registry (tests, run ids, paths, applicability boundaries). Historical Terra results "
            "and current SPF results are clearly distinguished; historical PASS is not transferred automatically."
        ),
        inputSchema=_schema(
            {
                "id": {"type": "string"},
                "subsystem": {"type": "string"},
                "process": {"type": "string"},
                "material": {"type": "string"},
                "status": {"type": "string"},
                "kind": {"type": "string"},
                "limit": {"type": "integer", "minimum": 1, "maximum": 500, "default": 200},
            }
        ),
    ),
    types.Tool(
        name="physics_known_issues",
        description=(
            "Query known physical/numerical/engine/performance/representation limitations and unverified hypotheses. "
            "Includes SPH blockers, known-red REST tests, Chaos collider-swap wake finding and terrain support limits."
        ),
        inputSchema=_schema(
            {
                "category": {
                    "type": "string",
                    "enum": [
                        "PHYSICAL_MODEL_DEFECT",
                        "NUMERICAL_DEFECT",
                        "ENGINE_INTEGRATION_DEFECT",
                        "PERFORMANCE_LIMITATION",
                        "REPRESENTATION_LIMITATION",
                        "UNVERIFIED_HYPOTHESIS",
                    ],
                },
                "subsystem": {"type": "string"},
                "status": {"type": "string"},
                "query": {"type": "string"},
                "limit": {"type": "integer", "minimum": 1, "maximum": 500, "default": 100},
            }
        ),
    ),
    types.Tool(
        name="physics_list_experiments",
        description="List actually runnable reproducible SPF experiments, their materials, parameters, backend and oracle.",
        inputSchema=_schema({}),
    ),
    types.Tool(
        name="physics_source_status",
        description=(
            "Return source commit, copy provenance, migration status per module, local modifications, known divergences "
            "and verification status. Read-only check of source repo HEAD changes; never syncs or writes to source."
        ),
        inputSchema=_schema({}),
    ),
    types.Tool(
        name="physics_experiment",
        description=(
            "Run a real isolated physics experiment through the compiled C++ thermal core with independent oracle check. "
            "Pass experiment_id from physics_list_experiments, or explicit material_id/mass_kg/initial_temperature_K/heat_energy_J."
        ),
        inputSchema=_schema(
            {
                "experiment_id": {"type": "string"},
                "material_id": {"type": "string"},
                "mass_kg": {"type": "number"},
                "initial_temperature_K": {"type": "number"},
                "heat_energy_J": {"type": "number"},
            }
        ),
    ),
    types.Tool(
        name="physics_predict",
        description=(
            "Predict the final lumped thermal state using the real compiled C++ algorithm (not a lookup table) and "
            "compare it with the independent Python oracle. Returns structured state/energy/units/diagnostics."
        ),
        inputSchema=_schema(
            {
                "material_id": {"type": "string"},
                "mass_kg": {"type": "number"},
                "initial_temperature_K": {"type": "number"},
                "heat_energy_J": {"type": "number"},
            },
            ["material_id", "mass_kg", "initial_temperature_K", "heat_energy_J"],
        ),
    ),
    types.Tool(
        name="physics_reference_search",
        description=(
            "Search the external technology registry (EXTERNAL-TECH-REGISTRY.json): source URLs, observed version/commit, "
            "license, algorithm, SPF equivalent, proposed adaptation, cost/benefit, limitations, verification requirements "
            "and status (REFERENCE_ONLY/ADAPTATION_CANDIDATE/PROTOTYPED/etc). No external code is copied."
        ),
        inputSchema=_schema(
            {
                "query": {"type": "string", "description": "Search id/name/algorithm/adaptation/limitations/artifacts."},
                "status": {
                    "type": "string",
                    "enum": [
                        "REFERENCE_ONLY",
                        "ALREADY_IMPLEMENTED",
                        "ADAPTATION_CANDIDATE",
                        "REUSE_CANDIDATE",
                        "PROTOTYPED",
                        "VERIFIED",
                        "REJECTED",
                    ],
                },
                "license": {"type": "string", "description": "Substring in license name/spdx or open_source/commercial."},
                "category": {"type": "string", "description": "Filter by category (geometry, physics, fluid, mathematics, material, persistence, testing, gpu, visual, destruction, determinism)."},
                "has_prototype": {"type": "boolean", "description": "Filter entries with/without prototype_refs."},
                "limit": {"type": "integer", "minimum": 0, "maximum": 200, "default": 50},
                "offset": {"type": "integer", "minimum": 0, "default": 0},
            }
        ),
    ),
    types.Tool(
        name="physics_reference_inspect",
        description=(
            "Inspect one external technology entry in full: source URLs, version/commit, license/obligations, relevant algorithm, "
            "existing SPF equivalent, proposed adaptation, gameplay/performance benefit, integration cost, limitations, "
            "verification requirements, status and linked SPF artifacts/prototype."
        ),
        inputSchema=_schema(
            {"reference_id": {"type": "string", "description": "Technology id, e.g. sofa, genesis, agx-dynamics, pysph, dualsphysics, comsol-material-library, moose, newton, noita."}},
            ["reference_id"],
        ),
    ),
    types.Tool(
        name="physics_test",
        description=(
            "Run an allowlisted SPF test suite: core_cpp (C++ tests), core_selftest (spf-core selftest), "
            "oracle_selfcheck (all registered experiments vs oracle), python_unit (SPF Python tests), "
            "representation_prototype (SPF-REP-1 C++ prototype + independent Python oracle), "
            "sph_reference (SPF-SPH-REFERENCE-1 independent 8-case reference corpus/oracles; production SPH stepping remains OFF), "
            "sph_pressure_energy (SPF-SPH-PRESSURE-ENERGY-REFERENCE-1 independent conservative pressure-work/energy reference "
            "corpus A-J, RESEARCH_ONLY; production SPH stepping remains OFF), "
            "sph_mixed_resolution (SPF-SPH-MIXED-RESOLUTION-1 bounded mixed-resolution reference selection controls+candidates, "
            "RESEARCH_ONLY; production integration NOT_STARTED_OFF), "
            "sph_uniform_patch_policy (SPF-SPH-UNIFORM-PATCH-POLICY-1 pure deterministic uniform-patch reference policy, "
            "REFERENCE_POLICY_ONLY; no actuator/world mutation), "
            "matter_separation (SPF-MATTER-SEPARATION-1 reference convex SLICE partition + technology scout, "
            "REFERENCE_ONLY; no UE/Game/SAR integration), "
            "sar_contract_hardening (SPF-SAR-CONTRACT-HARDENING-1 normative v2.1 contract, strict parser and "
            "independent semantic reference; CONTRACT_ONLY, no actuator/runtime), "
            "electrostatic_reference (SPF-ELECTROSTATIC-REFERENCE-1 stationary point charges in vacuum/homogeneous "
            "dielectric with explicit near-field refusal, independent analytic oracles and C++ parity; REFERENCE_VERIFIED_SCOPED), "
            "magnetostatic_reference (SPF-MAGNETOSTATIC-REFERENCE-1 far-field dipoles, closed polyline loops, weak linear induced "
            "dipole, inductance convention and optional Boris probe; separate capability matrix, REFERENCE_VERIFIED_SCOPED), "
            "dc_circuit_electrothermal (SPF-DC-CIRCUIT-ELECTROTHERMAL-1 lumped DC MNA, explicit conductor fixtures, "
            "Joule coupling to existing verified thermal API, request journal/rollback, sever revision; REFERENCE_VERIFIED_SCOPED), "
            "em_induction_reference (SPF-EM-INDUCTION-REFERENCE-1 lumped induction, Faraday-Lenz/open EMF, RL/coupled coils, "
            "variable-L energy ledger, state journal/thermal staging; REFERENCE_VERIFIED_SCOPED), "
            "em_electromechanical_coupling (SPF-EM-ELECTROMECHANICAL-COUPLING-1 one-coordinate motor/generator, prescribed/free "
            "RK4 dynamics, energy/momentum/thermal staging and bounds; REFERENCE_VERIFIED_SCOPED), "
            "em_eddy_current (SPF-EM-EDDY-CURRENT-1 lumped single shorted loop, exact exponential piecewise-constant EMF, "
            "prescribed flux/motion, induction heating/braking, energy/thermal ledger; REFERENCE_VERIFIED_SCOPED; spatial eddy NOT_MODELED), "
            "em_finite_magnet_reference (SPF-EM-FINITE-MAGNET-REFERENCE-1 bounded uniform cylinder/cuboid prescribed-M field "
            "and fixed-M pair interaction energy/force/torque; REFERENCE_VERIFIED_SCOPED; no induced material response), "
            "em_magnetic_material_response (SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1 bounded scalar reversible linear/tanh and "
            "passive play-stop hysteresis with explicit N/V/fixed-T fixture, energy/dissipation/thermal staging; REFERENCE_VERIFIED_SCOPED), "
            "em_rlc_dynamics (SPF-EM-RLC-DYNAMICS-REFERENCE-1 bounded series RC/RL/RLC transients with exact event splits, "
            "independent work/heat ledger, lossless R=0 LC, Python state/thermal staging; REFERENCE_VERIFIED_SCOPED; "
            "native transaction parity NOT_CLAIMED), "
            "em_finite_energy_storage (SPF-EM-FINITE-ENERGY-STORAGE-1 bounded discharge-only finite energy reservoir, "
            "explicit V_oc/R_int/current/power limits, resistor/RC/RL/RLC coupling, exact resistor depletion split or atomic "
            "rollback refusal, Python state journal/thermal; E2 motor NOT_RUN/NOT_IMPLEMENTED; REFERENCE_VERIFIED_SCOPED), "
            "spatial_thermal_conduction (SPF-SPATIAL-THERMAL-CONDUCTION-1 bounded 1D/orthogonal 2D control-volume graph, "
            "symmetric conductance edges, explicit constant-C or existing verified enthalpy/phase material cells, explicit "
            "stable substeps, insulated/flux/prescribed-temperature/Dirichlet external reservoir ledger, Python state journal/topology; "
            "REFERENCE_VERIFIED_SCOPED; no arbitrary FEM/CFD or mixed SPH), coupled_native_state_transactions (SPF-COUPLED-NATIVE-STATE-AND-TRANSACTIONS-1 native typed stateful facade, coupled finite discharge-only source + E2 translational reluctance slider + thermal staging/conduction, RLC/magnetic memory/conduction snapshots; REFERENCE_VERIFIED_SCOPED)."
        ),
        inputSchema=_schema(
            {
                "suite": {
                    "type": "string",
                    "enum": [
                        "core_cpp",
                        "core_selftest",
                        "oracle_selfcheck",
                        "python_unit",
                        "representation_prototype",
                        "sph_reference",
                        "sph_pressure_energy",
                        "sph_mixed_resolution",
                        "sph_uniform_patch_policy",
                        "matter_separation",
                        "sar_contract_hardening",
                        "electrostatic_reference",
                        "magnetostatic_reference",
                        "dc_circuit_electrothermal",
                        "em_induction_reference",
                        "em_electromechanical_coupling",
                        "em_eddy_current",
                        "em_finite_magnet_reference",
                        "em_magnetic_material_response",
                        "em_rlc_dynamics",
                        "em_finite_energy_storage",
                        "spatial_thermal_conduction",
                        "coupled_native_state_transactions",
                    ],
                }
            },
            ["suite"],
        ),
    ),
    types.Tool(
        name="physics_benchmark",
        description=(
            "Measure real wall-clock time of the compiled C++ thermal experiment CLI over N iterations. "
            "Includes process startup/JSON I/O; not a kernel-only benchmark or FPS claim."
        ),
        inputSchema=_schema(
            {
                "material_id": {"type": "string", "default": "Water"},
                "mass_kg": {"type": "number", "default": 1.0},
                "initial_temperature_K": {"type": "number", "default": 300.0},
                "heat_energy_J": {"type": "number", "default": 42170.0},
                "iterations": {"type": "integer", "minimum": 1, "maximum": 100, "default": 10},
            }
        ),
    ),
    types.Tool(
        name="physics_snapshot",
        description=(
            "Create or restore the SPF thermal snapshot v1 contract (Model/State/Solver, material identity/revision, "
            "units, canonical field order, energy ledger, checksum, replay metadata). action=create builds from inputs "
            "and replays; action=restore parses snapshot JSON via canonical C++ core, verifies checksum/material revision, "
            "restores state_after, optionally applies delta_energy_J atomically, and optionally replays from inputs."
        ),
        inputSchema=_schema(
            {
                "action": {"type": "string", "enum": ["create", "restore"], "default": "create"},
                "material_id": {"type": "string"},
                "mass_kg": {"anyOf": [{"type": "number"}, {"type": "string"}]},
                "initial_temperature_K": {"anyOf": [{"type": "number"}, {"type": "string"}]},
                "heat_energy_J": {"anyOf": [{"type": "number"}, {"type": "string"}]},
                "runs": {"type": "integer", "minimum": 1, "maximum": 10, "default": 2},
                "snapshot": {"type": "object", "description": "Snapshot object (or response containing snapshot) for action=restore."},
                "delta_energy_J": {"anyOf": [{"type": "number"}, {"type": "string"}], "description": "Optional signed energy applied after restore; NaN/Inf sentinel strings accepted for structured error checks."},
                "replay": {"type": "boolean", "default": True},
            }
        ),
    ),
    types.Tool(
        name="physics_replay",
        description=(
            "Re-run the same isolated C++ thermal experiment multiple times and check deterministic state output "
            "plus oracle agreement."
        ),
        inputSchema=_schema(
            {
                "material_id": {"type": "string"},
                "mass_kg": {"type": "number"},
                "initial_temperature_K": {"type": "number"},
                "heat_energy_J": {"type": "number"},
                "runs": {"type": "integer", "minimum": 1, "maximum": 10, "default": 2},
            },
            ["material_id", "mass_kg", "initial_temperature_K", "heat_energy_J"],
        ),
    ),
]


def _tool_dispatch(name: str, a: dict[str, Any]) -> dict[str, Any]:
    if name == "physics_describe":
        return describe()
    if name == "physics_get_guide":
        if not a.get("name"):
            return list_guides()
        return get_guide(a["name"])
    if name == "material_search":
        filters = dict(a.get("filters") or {})
        return get_catalog().search(
            query=a.get("query"),
            id=a.get("id"),
            name=a.get("name"),
            category=a.get("category"),
            phystype=a.get("phystype"),
            flags=a.get("flags"),
            filters=filters,
            limit=a.get("limit", 20),
            offset=a.get("offset", 0),
        )
    if name == "material_inspect":
        return get_catalog().inspect(a["material_id"])
    if name == "material_capabilities":
        return material_capabilities(
            a["material_id"],
            process=a.get("process"),
            representation=a.get("representation"),
            execution_environment=a.get("execution_environment"),
        )
    if name == "physics_validate":
        return validate_operation(
            material_id=a["material_id"],
            process=a["process"],
            initial_state=a.get("initial_state") or {},
            representation=a.get("representation"),
            execution_environment=a.get("execution_environment"),
        )
    if name == "material_property_evaluate":
        return evaluate_material_property(
            a["material_id"],
            a.get("property_id"),
            a.get("state") or {},
            function_id=a.get("function_id"),
        )
    if name == "material_property_list":
        return list_property_functions()
    if name == "physics_get_contract":
        return get_contract(a.get("subsystem"))
    if name == "physics_evidence":
        return evidence(
            id=a.get("id"),
            subsystem=a.get("subsystem"),
            process=a.get("process"),
            material=a.get("material"),
            status=a.get("status"),
            kind=a.get("kind"),
            limit=a.get("limit", 200),
        )
    if name == "physics_known_issues":
        return known_issues(
            category=a.get("category"),
            subsystem=a.get("subsystem"),
            status=a.get("status"),
            query=a.get("query"),
            limit=a.get("limit", 100),
        )
    if name == "physics_list_experiments":
        return list_experiments()
    if name == "physics_source_status":
        return source_status()
    if name == "physics_reference_search":
        return search_references(
            query=a.get("query"),
            status=a.get("status"),
            license=a.get("license"),
            category=a.get("category"),
            has_prototype=a.get("has_prototype"),
            limit=a.get("limit", 50),
            offset=a.get("offset", 0),
        )
    if name == "physics_reference_inspect":
        return inspect_reference(a["reference_id"])
    if name == "physics_experiment":
        if a.get("experiment_id"):
            return run_registered_experiment(a["experiment_id"])
        required = ["material_id", "mass_kg", "initial_temperature_K", "heat_energy_J"]
        missing = [k for k in required if k not in a]
        if missing:
            raise SpfError(
                "INVALID_INPUT",
                "provide experiment_id or all of material_id, mass_kg, initial_temperature_K, heat_energy_J",
                {"missing": missing},
            )
        return run_raw_experiment(
            a["material_id"],
            a["mass_kg"],
            a["initial_temperature_K"],
            a["heat_energy_J"],
        )
    if name == "physics_predict":
        return predict_thermal(
            a["material_id"],
            a["mass_kg"],
            a["initial_temperature_K"],
            a["heat_energy_J"],
        )
    if name == "physics_test":
        return run_allowlisted_test(a["suite"])
    if name == "physics_benchmark":
        return benchmark_thermal(
            a.get("material_id", "Water"),
            a.get("mass_kg", 1.0),
            a.get("initial_temperature_K", 300.0),
            a.get("heat_energy_J", 42170.0),
            a.get("iterations", 10),
        )
    if name == "physics_snapshot":
        action = a.get("action", "create")
        if action == "restore":
            if "snapshot" not in a or not isinstance(a["snapshot"], dict):
                raise SpfError("INVALID_INPUT", "snapshot object is required for action=restore")
            delta = a.get("delta_energy_J")
            if delta is not None:
                delta = _thermal_number(delta, "delta_energy_J")
            return restore_thermal_snapshot(
                a["snapshot"],
                delta,
                replay=bool(a.get("replay", True)),
            )
        if action != "create":
            raise SpfError("INVALID_INPUT", f"unknown physics_snapshot action: {action}")
        required = ["material_id", "mass_kg", "initial_temperature_K", "heat_energy_J"]
        missing = [k for k in required if k not in a]
        if missing:
            raise SpfError("INVALID_INPUT", "missing required create inputs", {"missing": missing})
        mass = _thermal_number(a["mass_kg"], "mass_kg")
        t0 = _thermal_number(a["initial_temperature_K"], "initial_temperature_K")
        heat = _thermal_number(a["heat_energy_J"], "heat_energy_J")
        runs = int(a.get("runs", 2))
        if runs <= 1:
            return thermal_snapshot(a["material_id"], mass, t0, heat)
        return replay_thermal_snapshot(a["material_id"], mass, t0, heat, runs)
    if name == "physics_replay":
        return replay_thermal(
            a["material_id"],
            a["mass_kg"],
            a["initial_temperature_K"],
            a["heat_energy_J"],
            a.get("runs", 2),
        )
    raise SpfError("TOOL_NOT_FOUND", f"unknown tool: {name}")


server = Server(
    "sangius-physics-framework",
    version=SPF_VERSION,
    instructions=(
        "SPF 0.1.0 independent physics toolkit. Start with physics_describe and "
        "physics_get_guide(name='START_HERE'). Use material_search/material_inspect/"
        "material_capabilities/physics_validate before operations. Use "
        "physics_reference_search/physics_reference_inspect for external technology research and reuse status. "
        "Blocked features (SPH production stepping, TERRAIN-SUPPORT-1, etc.) must not be presented as available; "
        "SPF-REP-1 is an isolated policy prototype, not UE/Chaos runtime verification."
    ),
)


@server.list_tools()
async def list_tools() -> list[types.Tool]:
    return TOOL_DEFS


@server.call_tool(validate_input=True)
async def call_tool(name: str, arguments: dict[str, Any]) -> Any:
    try:
        result = _tool_dispatch(name, arguments or {})
        if not isinstance(result, dict):
            result = {"status": "OK", "result": result}
        return result
    except SpfError as exc:
        log.info("tool %s structured error %s", name, exc.code)
        return types.CallToolResult(
            isError=True,
            content=[types.TextContent(type="text", text=json.dumps(exc.to_dict(), indent=2, ensure_ascii=False))],
            structuredContent=exc.to_dict(),
        )
    except (KeyError, ValueError, TypeError) as exc:
        err = SpfError("INVALID_INPUT", f"{type(exc).__name__}: {exc}").to_dict()
        return types.CallToolResult(
            isError=True,
            content=[types.TextContent(type="text", text=json.dumps(err, indent=2, ensure_ascii=False))],
            structuredContent=err,
        )
    except Exception as exc:  # pragma: no cover - defensive structured error
        log.exception("tool %s unexpected failure", name)
        err = SpfError("INTERNAL_ERROR", f"{type(exc).__name__}: {exc}").to_dict()
        return types.CallToolResult(
            isError=True,
            content=[types.TextContent(type="text", text=json.dumps(err, indent=2, ensure_ascii=False))],
            structuredContent=err,
        )


GUIDE_NAMES = [
    "START_HERE",
    "MATTER_CONTRACT",
    "MATERIAL_GUIDE",
    "UNITS_AND_PRECISION",
    "ENERGY_CONTRACT",
    "REPRESENTATION_GUIDE",
    "CHAOS_INTEGRATION",
    "COLLISION_LIFECYCLE",
    "PHYSICAL_SUPPORT",
    "TERRAIN_MATTER",
    "PERSISTENCE_GUIDE",
    "VERIFICATION_GUIDE",
    "KNOWN_LIMITATIONS",
    "DEVELOPMENT_GUIDE",
]


@server.list_resources()
async def list_resources() -> list[types.Resource]:
    out = []
    for name in GUIDE_NAMES:
        p = ROOT / "Data" / "Guides" / f"{name}.md"
        if p.exists():
            out.append(
                types.Resource(
                    name=f"guide:{name}",
                    uri=f"spf://guide/{name}",  # type: ignore[arg-type]
                    description=f"SPF agent guide {name}",
                    mimeType="text/markdown",
                )
            )
    return out


@server.read_resource()
async def read_resource(uri: Any) -> str:
    s = str(uri)
    prefix = "spf://guide/"
    if s.startswith(prefix):
        name = s[len(prefix) :].split("?", 1)[0]
        return get_guide(name)["content"]
    if s.startswith("spf://guides/"):
        name = s[len("spf://guides/") :]
        return get_guide(name)["content"]
    raise ValueError(f"unknown resource uri: {s}")


@server.list_prompts()
async def list_prompts() -> list[types.Prompt]:
    return [
        types.Prompt(
            name=name,
            description=f"SPF guide prompt: {name}",
            arguments=[],
        )
        for name in GUIDE_NAMES
    ]


@server.get_prompt()
async def get_prompt(name: str, arguments: dict[str, str] | None) -> types.GetPromptResult:
    g = get_guide(name)
    return types.GetPromptResult(
        description=f"SPF guide {g['guide']}",
        messages=[
            types.PromptMessage(
                role="user",
                content=types.TextContent(type="text", text=g["content"]),
            )
        ],
    )


async def _main() -> None:
    log.info("starting SPF MCP stdio server (version %s)", SPF_VERSION)
    async with stdio_server() as (read_stream, write_stream):
        await server.run(read_stream, write_stream, server.create_initialization_options())


def main() -> None:
    import anyio

    anyio.run(_main)


if __name__ == "__main__":
    main()
