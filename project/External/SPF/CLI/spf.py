#!/usr/bin/env python3
"""Sangius Physics Framework CLI.

Uses the same Python access layer as the MCP server; experiments delegate to the
compiled standalone C++ core binary (real calculation + independent oracle).
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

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
from spf.material_functions import (  # noqa: E402
    evaluate_material_property,
    list_property_functions,
)
from spf.references import inspect_reference, search_references  # noqa: E402
from spf.representation import verify_representation_prototype  # noqa: E402


def emit(obj, pretty: bool = True) -> None:
    if hasattr(sys.stdout, "reconfigure"):
        try:
            sys.stdout.reconfigure(encoding="utf-8")
        except Exception:
            pass
    if pretty:
        print(json.dumps(obj, indent=2, ensure_ascii=False))
    else:
        print(json.dumps(obj, ensure_ascii=False))


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="spf", description="Sangius Physics Framework CLI")
    p.add_argument("--compact", action="store_true", help="compact JSON output")
    sub = p.add_subparsers(dest="command", required=True)

    sub.add_parser("describe", help="describe architecture/version/blockers")
    sub.add_parser("source-status", help="source provenance and migration status")

    g = sub.add_parser("guide", help="get agent guide")
    g.add_argument("name", nargs="?", default=None)
    g.add_argument("--list", action="store_true")

    mat = sub.add_parser("material", help="material catalog operations")
    msub = mat.add_subparsers(dest="material_command", required=True)
    s = msub.add_parser("search", help="search materials")
    s.add_argument("--query")
    s.add_argument("--id")
    s.add_argument("--name")
    s.add_argument("--category")
    s.add_argument("--phystype")
    s.add_argument("--flag", action="append", dest="flags")
    s.add_argument("--filter", action="append", default=[], help="key=min:value or key=max:value or key=min..max")
    s.add_argument("--limit", type=int, default=20)
    s.add_argument("--offset", type=int, default=0)
    i = msub.add_parser("inspect", help="inspect one material")
    i.add_argument("material_id")
    msub.add_parser("categories", help="category counts")
    msub.add_parser("phystypes", help="phystype counts")
    msub.add_parser("meta", help="catalog metadata")

    cap = sub.add_parser("capabilities", help="material capability matrix")
    cap.add_argument("--material", required=True)
    cap.add_argument("--process")
    cap.add_argument("--representation")
    cap.add_argument("--environment")

    val = sub.add_parser("validate", help="validate a proposed operation")
    val.add_argument("--material", required=True)
    val.add_argument("--process", required=True)
    val.add_argument("--mass", type=float)
    val.add_argument("--t0", type=float)
    val.add_argument("--heat", type=float)
    val.add_argument("--representation", default=None)
    val.add_argument("--environment", default="spf_core_cpp")

    con = sub.add_parser("contract", help="get physical/integration contract")
    con.add_argument("subsystem", nargs="?")

    ev = sub.add_parser("evidence", help="query evidence registry")
    ev.add_argument("--id")
    ev.add_argument("--subsystem")
    ev.add_argument("--process")
    ev.add_argument("--material")
    ev.add_argument("--status")
    ev.add_argument("--limit", type=int, default=200)

    iss = sub.add_parser("issues", help="query known issues")
    iss.add_argument("--category")
    iss.add_argument("--subsystem")
    iss.add_argument("--status")
    iss.add_argument("--query")
    iss.add_argument("--limit", type=int, default=100)

    exp = sub.add_parser("experiment", help="isolated physical experiments")
    esub = exp.add_subparsers(dest="experiment_command", required=True)
    esub.add_parser("list")
    erun = esub.add_parser("run")
    erun.add_argument("experiment_id")
    eraw = esub.add_parser("raw")
    eraw.add_argument("--material", required=True)
    eraw.add_argument("--mass", type=float, required=True)
    eraw.add_argument("--t0", type=float, required=True)
    eraw.add_argument("--heat", type=float, required=True)
    epred = esub.add_parser("predict")
    epred.add_argument("--material", required=True)
    epred.add_argument("--mass", type=float, required=True)
    epred.add_argument("--t0", type=float, required=True)
    epred.add_argument("--heat", type=float, required=True)
    ebench = esub.add_parser("benchmark")
    ebench.add_argument("--material", default="Water")
    ebench.add_argument("--mass", type=float, default=1.0)
    ebench.add_argument("--t0", type=float, default=300.0)
    ebench.add_argument("--heat", type=float, default=42170.0)
    ebench.add_argument("--iterations", type=int, default=10)
    erep = esub.add_parser("replay")
    erep.add_argument("--material", required=True)
    erep.add_argument("--mass", type=float, required=True)
    erep.add_argument("--t0", type=float, required=True)
    erep.add_argument("--heat", type=float, required=True)
    erep.add_argument("--runs", type=int, default=2)

    prop = sub.add_parser("property", help="material property-function evaluator (SPF-MATERIAL-FUNCTIONS-1)")
    prop.add_argument("--list", action="store_true", help="list versioned extension functions")
    prop.add_argument("--material")
    prop.add_argument("--property")
    prop.add_argument("--function")
    prop.add_argument("--state", action="append", default=[], help="state key=value[,key=value]")
    prop.add_argument("--functions", default=None, help="extension JSON path; production default used by MCP")

    snap = sub.add_parser("snapshot", help="thermal snapshot/replay contract (Model/State/Solver + checksum)")
    snap.add_argument("--material", required=True)
    snap.add_argument("--mass", type=float, required=True)
    snap.add_argument("--t0", type=float, required=True)
    snap.add_argument("--heat", type=float, required=True)
    snap.add_argument("--runs", type=int, default=1)
    sres = sub.add_parser("snapshot-restore", help="restore/replay thermal snapshot v1 and optionally apply signed energy")
    sres.add_argument("--snapshot-file", required=True)
    sres.add_argument("--delta-energy", type=float, default=None)
    sres.add_argument("--no-replay", action="store_true")

    t = sub.add_parser("test", help="run allowlisted SPF test suites")
    t.add_argument(
        "suite",
        choices=[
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
    )
    r = sub.add_parser("rlc-simulate", help="run one bounded SPF-EM-RLC-DYNAMICS-REFERENCE-1 protocol JSON")
    r.add_argument("--protocol-file", required=True)
    fs = sub.add_parser("finite-storage-simulate", help="run one bounded SPF-EM-FINITE-ENERGY-STORAGE-1 protocol JSON")
    fs.add_argument("--protocol-file", required=True)
    tg = sub.add_parser("thermal-graph-simulate", help="run one bounded SPF-SPATIAL-THERMAL-CONDUCTION-1 protocol JSON")
    tg.add_argument("--protocol-file", required=True)

    ref = sub.add_parser("reference", help="external technology registry")
    rsub = ref.add_subparsers(dest="reference_command", required=True)
    rs = rsub.add_parser("search")
    rs.add_argument("--query")
    rs.add_argument("--status")
    rs.add_argument("--license")
    rs.add_argument("--category")
    rs.add_argument("--has-prototype", action="store_true", default=None)
    rs.add_argument("--limit", type=int, default=50)
    rs.add_argument("--offset", type=int, default=0)
    ri = rsub.add_parser("inspect")
    ri.add_argument("reference_id")

    rep = sub.add_parser("representation", help="run SPF-REP-1 representation/residency prototype")
    rep.add_argument("--raw", action="store_true")
    return p


def parse_filters(specs: list[str]) -> dict:
    filters: dict = {}
    for spec in specs:
        if "=" not in spec:
            raise ValueError(f"bad filter (expected key=value): {spec}")
        key, value = spec.split("=", 1)
        key = key.strip()
        value = value.strip()
        if ".." in value:
            lo, hi = value.split("..", 1)
            filters[key] = {"min": float(lo) if lo else None, "max": float(hi) if hi else None}
        elif value.startswith("min:"):
            filters[key] = {"min": float(value[4:])}
        elif value.startswith("max:"):
            filters[key] = {"max": float(value[4:])}
        else:
            try:
                filters[key] = {"min": float(value), "max": float(value)}
            except ValueError:
                filters[key] = value
    return filters


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    pretty = not args.compact
    try:
        if args.command == "describe":
            emit(describe(), pretty)
        elif args.command == "source-status":
            emit(source_status(), pretty)
        elif args.command == "guide":
            if args.list or args.name is None:
                emit(list_guides(), pretty)
            else:
                emit(get_guide(args.name), pretty)
        elif args.command == "material":
            cat = get_catalog()
            if args.material_command == "search":
                emit(
                    cat.search(
                        query=args.query,
                        id=args.id,
                        name=args.name,
                        category=args.category,
                        phystype=args.phystype,
                        flags=args.flags,
                        filters=parse_filters(args.filter),
                        limit=args.limit,
                        offset=args.offset,
                    ),
                    pretty,
                )
            elif args.material_command == "inspect":
                emit(cat.inspect(args.material_id), pretty)
            elif args.material_command == "categories":
                emit({"status": "OK", "total": len(cat.rows()), "categories": cat.categories()}, pretty)
            elif args.material_command == "phystypes":
                emit({"status": "OK", "total": len(cat.rows()), "phystypes": cat.phystypes()}, pretty)
            elif args.material_command == "meta":
                emit({"status": "OK", "metadata": cat.metadata}, pretty)
        elif args.command == "capabilities":
            emit(
                material_capabilities(
                    args.material,
                    process=args.process,
                    representation=args.representation,
                    execution_environment=args.environment,
                ),
                pretty,
            )
        elif args.command == "validate":
            state = {}
            if args.mass is not None:
                state["mass_kg"] = args.mass
            if args.t0 is not None:
                state["temperature_K"] = args.t0
            if args.heat is not None:
                state["heat_energy_J"] = args.heat
            emit(
                validate_operation(
                    material_id=args.material,
                    process=args.process,
                    initial_state=state,
                    representation=args.representation,
                    execution_environment=args.environment,
                ),
                pretty,
            )
        elif args.command == "contract":
            emit(get_contract(args.subsystem), pretty)
        elif args.command == "evidence":
            emit(
                evidence(
                    id=args.id,
                    subsystem=args.subsystem,
                    process=args.process,
                    material=args.material,
                    status=args.status,
                    limit=args.limit,
                ),
                pretty,
            )
        elif args.command == "issues":
            emit(
                known_issues(
                    category=args.category,
                    subsystem=args.subsystem,
                    status=args.status,
                    query=args.query,
                    limit=args.limit,
                ),
                pretty,
            )
        elif args.command == "experiment":
            if args.experiment_command == "list":
                emit(list_experiments(), pretty)
            elif args.experiment_command == "run":
                emit(run_registered_experiment(args.experiment_id), pretty)
            elif args.experiment_command == "raw":
                emit(run_raw_experiment(args.material, args.mass, args.t0, args.heat), pretty)
            elif args.experiment_command == "predict":
                emit(predict_thermal(args.material, args.mass, args.t0, args.heat), pretty)
            elif args.experiment_command == "benchmark":
                emit(
                    benchmark_thermal(
                        args.material, args.mass, args.t0, args.heat, args.iterations
                    ),
                    pretty,
                )
            elif args.experiment_command == "replay":
                emit(
                    replay_thermal(
                        args.material, args.mass, args.t0, args.heat, args.runs
                    ),
                    pretty,
                )
        elif args.command == "property":
            if args.list:
                emit(list_property_functions(args.functions), pretty)
            else:
                state = {}
                for spec in args.state:
                    for pair in spec.split(","):
                        if "=" not in pair:
                            raise ValueError(f"bad --state pair (expected key=value): {pair}")
                        key, value = pair.split("=", 1)
                        state[key] = value
                emit(
                    evaluate_material_property(
                        args.material or "",
                        args.property,
                        state,
                        function_id=args.function,
                        functions_path=args.functions,
                    ),
                    pretty,
                )
        elif args.command == "snapshot":
            if args.runs <= 1:
                emit(thermal_snapshot(args.material, args.mass, args.t0, args.heat), pretty)
            else:
                emit(
                    replay_thermal_snapshot(
                        args.material, args.mass, args.t0, args.heat, args.runs
                    ),
                    pretty,
                )
        elif args.command == "snapshot-restore":
            snap_obj = json.loads(Path(args.snapshot_file).read_text(encoding="utf-8"))
            emit(
                restore_thermal_snapshot(
                    snap_obj,
                    args.delta_energy,
                    replay=not args.no_replay,
                ),
                pretty,
            )
        elif args.command == "test":
            res = run_allowlisted_test(args.suite)
            emit(res, pretty)
            return 0 if res.get("passed") else 1
        elif args.command == "reference":
            if args.reference_command == "search":
                emit(
                    search_references(
                        query=args.query,
                        status=args.status,
                        license=args.license,
                        category=args.category,
                        has_prototype=args.has_prototype,
                        limit=args.limit,
                        offset=args.offset,
                    ),
                    pretty,
                )
            else:
                emit(inspect_reference(args.reference_id), pretty)
        elif args.command == "representation":
            if args.raw:
                from spf.representation import run_prototype_raw

                emit(run_prototype_raw(), pretty)
            else:
                emit(verify_representation_prototype(), pretty)
        elif args.command == "rlc-simulate":
            from spf.rlc import simulate_rlc

            proto = json.loads(Path(args.protocol_file).read_text(encoding="utf-8"))
            res = simulate_rlc(proto)
            emit(res, pretty)
            return 0 if res.get("ok") else 1
        elif args.command == "finite-storage-simulate":
            from spf.finite_storage import simulate_finite_storage

            proto = json.loads(Path(args.protocol_file).read_text(encoding="utf-8"))
            res = simulate_finite_storage(proto)
            emit(res, pretty)
            return 0 if res.get("ok") else 1
        elif args.command == "thermal-graph-simulate":
            from spf.spatial_thermal import simulate_conduction

            proto = json.loads(Path(args.protocol_file).read_text(encoding="utf-8"))
            res = simulate_conduction(proto)
            emit(res, pretty)
            return 0 if res.get("ok") else 1
        return 0
    except SpfError as exc:
        emit(exc.to_dict(), pretty)
        return 2
    except (ValueError, KeyError) as exc:
        emit({"status": "ERROR", "error": {"code": "INVALID_INPUT", "message": str(exc)}}, pretty)
        return 2


if __name__ == "__main__":
    sys.exit(main())
