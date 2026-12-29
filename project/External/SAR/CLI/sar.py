#!/usr/bin/env python3
"""Sangius Adaptive Runtime (SAR) CLI. Works without MCP."""
from __future__ import annotations

import argparse
import base64
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from sar import SAR_VERSION  # noqa: E402
from sar import core, experiments, knowledge, references, spf_contract_v2, spf_contract_v21  # noqa: E402
from sar.paths import SarError  # noqa: E402


def emit(obj, pretty: bool = True) -> None:
    if hasattr(sys.stdout, "reconfigure"):
        try:
            sys.stdout.reconfigure(encoding="utf-8")
        except Exception:
            pass
    print(json.dumps(obj, indent=2 if pretty else None, ensure_ascii=False))


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="sar", description="Sangius Adaptive Runtime CLI")
    p.add_argument("--compact", action="store_true", help="compact JSON output")
    sub = p.add_subparsers(dest="command", required=True)
    sub.add_parser("describe")
    sub.add_parser("source-status")
    sub.add_parser("profiles")
    pi = sub.add_parser("profile")
    pi.add_argument("name")

    c = sub.add_parser("contract")
    c.add_argument("contract_id", nargs="?", default="")

    g = sub.add_parser("guide")
    g.add_argument("name", nargs="?", default="")

    ev = sub.add_parser("evidence")
    ev.add_argument("--query", default="")
    ev.add_argument("--subsystem", default="")
    ev.add_argument("--kind", default="")
    ev.add_argument("--limit", type=int, default=200)

    iss = sub.add_parser("issues")
    iss.add_argument("--category", default="")
    iss.add_argument("--status", default="")
    iss.add_argument("--query", default="")
    iss.add_argument("--limit", type=int, default=100)

    ref = sub.add_parser("reference")
    rsub = ref.add_subparsers(dest="ref_command", required=True)
    rs = rsub.add_parser("search")
    rs.add_argument("--query", default="")
    rs.add_argument("--category", default="")
    rs.add_argument("--disposition", default="")
    rs.add_argument("--status", default="")
    rs.add_argument("--limit", type=int, default=50)
    rs.add_argument("--offset", type=int, default=0)
    ri = rsub.add_parser("inspect")
    ri.add_argument("reference_id")

    act = sub.add_parser("actuator")
    asub = act.add_subparsers(dest="act_command", required=True)
    asub.add_parser("list")

    at = sub.add_parser("analyze-trace")
    at.add_argument("--trace", required=True)

    sim = sub.add_parser("simulate")
    sim.add_argument("--profile", default="terralab_33ms")
    sim.add_argument("--trace", required=True)
    sim.add_argument("--scenario", default="")

    rep = sub.add_parser("replay")
    rep.add_argument("--profile", default="terralab_33ms")
    rep.add_argument("--trace", required=True)
    rep.add_argument("--scenario", default="")

    te = sub.add_parser("test")
    te.add_argument("--suite", default="all", choices=["core", "oracle", "all"])

    sub.add_parser("benchmark")
    for n in ("e", "i", "j", "spf"):
        sub.add_parser(f"scenario-{n}")
    sub.add_parser("scenario-spf-legacy")
    sub.add_parser("spf-v2-scenario")
    sub.add_parser("spf-v2-check")
    sub.add_parser("spf-v21-scenario")
    sub.add_parser("spf-v21-check")
    sub.add_parser("spf-v21-fixtures")
    sub.add_parser("spf-v21-conformance")
    sub.add_parser("spf-v21-session")
    sub.add_parser("list-experiments")
    return p


def _run_v21_session() -> int:
    """SPF-SAR-2.1 public JSON-lines boundary (strict parse + schema + semantic)."""
    session = None
    for raw_line in sys.stdin.buffer:
        line = raw_line.strip()
        if not line:
            continue
        try:
            cmd = spf_contract_v21.strict_parse_json(line)
        except spf_contract_v21.StrictJsonError as exc:
            print(json.dumps({"ok": False, "code": exc.code, "error": exc.message},
                             ensure_ascii=False), flush=True)
            continue
        if not isinstance(cmd, dict):
            print(json.dumps({"ok": False, "code": "JSON_SYNTAX_ERROR",
                              "error": "command line root must be object"}), flush=True)
            continue
        op = cmd.get("op")
        if op == "init":
            ctx = cmd.get("trusted_context")
            if not isinstance(ctx, dict):
                print(json.dumps({"ok": False, "code": "BAD_COMMAND",
                                  "error": "init requires trusted_context object"}), flush=True)
                continue
            try:
                session = spf_contract_v21.V21Session(ctx)
                print(json.dumps({"ok": True, "result": session.ledger_state()},
                                 ensure_ascii=False), flush=True)
            except Exception as exc:
                print(json.dumps({"ok": False, "code": "SESSION_INIT_FAILED",
                                  "error": f"{type(exc).__name__}: {exc}"}), flush=True)
            continue
        if session is None:
            print(json.dumps({"ok": False, "code": "SESSION_NOT_INITIALIZED",
                              "error": "send init command first"}), flush=True)
            continue
        if op == "state":
            print(json.dumps({"ok": True, "result": session.ledger_state()},
                             ensure_ascii=False), flush=True)
            continue
        if op == "apply_wire":
            if "message_b64" in cmd:
                try:
                    raw = base64.b64decode(str(cmd["message_b64"]), validate=True)
                except Exception as exc:
                    print(json.dumps({"ok": False, "code": "BAD_COMMAND",
                                      "error": f"invalid base64: {exc}"}), flush=True)
                    continue
            else:
                raw = cmd.get("message")
            try:
                res = session.apply_wire(str(cmd.get("operation", "")), raw, cmd.get("sender"))
                print(json.dumps({"ok": True, "result": res,
                                  "ledger_state": session.ledger_state()},
                                 ensure_ascii=False), flush=True)
            except Exception as exc:
                print(json.dumps({"ok": False, "code": "INTERNAL_ERROR",
                                  "error": f"{type(exc).__name__}: {exc}"}), flush=True)
            continue
        if op == "apply_local":
            try:
                res = session.apply_local(str(cmd.get("operation", "")),
                                          cmd.get("args") or {}, cmd.get("sender"))
                print(json.dumps({"ok": True, "result": res,
                                  "ledger_state": session.ledger_state()},
                                 ensure_ascii=False), flush=True)
            except Exception as exc:
                print(json.dumps({"ok": False, "code": "INTERNAL_ERROR",
                                  "error": f"{type(exc).__name__}: {exc}"}), flush=True)
            continue
        print(json.dumps({"ok": False, "code": "UNKNOWN_COMMAND",
                          "error": f"unknown session op: {op}"}), flush=True)
    return 0


def main(argv=None) -> int:
    args = build_parser().parse_args(argv)
    pretty = not args.compact
    try:
        if args.command == "describe":
            emit(knowledge.describe(), pretty)
        elif args.command == "source-status":
            emit(knowledge.source_status(), pretty)
        elif args.command == "profiles":
            emit(core.profiles(), pretty)
        elif args.command == "profile":
            profs = core.profiles().get("profiles", [])
            hit = [x for x in profs if x.get("name") == args.name]
            emit({"found": bool(hit), "profile": hit[0] if hit else None,
                  "profiles": [x.get("name") for x in profs]}, pretty)
        elif args.command == "contract":
            emit(knowledge.get_contract(args.contract_id), pretty)
        elif args.command == "guide":
            emit(knowledge.get_guide(args.name), pretty)
        elif args.command == "evidence":
            emit(knowledge.evidence(args.query, args.subsystem, args.kind, args.limit), pretty)
        elif args.command == "issues":
            emit(knowledge.known_issues(args.category, args.status, args.query, args.limit), pretty)
        elif args.command == "reference":
            if args.ref_command == "search":
                emit(references.search_references(args.query, args.category, args.disposition,
                                                  args.status, args.limit, args.offset), pretty)
            else:
                emit(references.inspect_reference(args.reference_id), pretty)
        elif args.command == "actuator":
            emit(knowledge.actuators(), pretty)
        elif args.command == "analyze-trace":
            emit(experiments.analyze_trace(args.trace), pretty)
        elif args.command == "simulate":
            emit(experiments.simulate(args.profile, args.trace, args.scenario), pretty)
        elif args.command == "replay":
            r = experiments.replay(args.profile, args.trace, args.scenario)
            r.pop("run1", None)
            emit(r, pretty)
        elif args.command == "test":
            r = experiments.run_test_suite(args.suite)
            emit(r, pretty)
            return 0 if r.get("ok") else 1
        elif args.command == "benchmark":
            emit(core.benchmark(timeout=300.0), pretty)
        elif args.command == "scenario-spf-legacy":
            emit(core.scenario("spf"), pretty)
        elif args.command == "spf-v2-scenario":
            emit(spf_contract_v2.run_behavioral_scenarios(), pretty)
        elif args.command == "spf-v2-check":
            emit(spf_contract_v2.run_contract_gate(cross_repo=False), pretty)
        elif args.command == "spf-v21-scenario":
            emit(spf_contract_v21.run_v21_behavioral_scenarios(), pretty)
        elif args.command == "spf-v21-check":
            emit({
                "schema_meta": spf_contract_v21.schema_meta_validation(),
                "fixtures": spf_contract_v21.validate_v21_fixtures(),
                "behavioral": spf_contract_v21.run_v21_behavioral_scenarios(),
                "conformance": spf_contract_v21.run_v21_conformance(),
                "migration_packet": spf_contract_v21.validate_v21_migration_packet(),
                "SAR_SCHEMA_MATCH": False,
                "runtime_integration": False,
                "actuator_grant": "NONE_IN_THIS_GATE",
                "automatic_actuator": False,
            }, pretty)
        elif args.command == "spf-v21-fixtures":
            emit(spf_contract_v21.validate_v21_fixtures(), pretty)
        elif args.command == "spf-v21-conformance":
            emit(spf_contract_v21.run_v21_conformance(), pretty)
        elif args.command == "spf-v21-session":
            return _run_v21_session()
        elif args.command.startswith("scenario-"):
            emit(core.scenario(args.command.split("-")[1]), pretty)
        elif args.command == "list-experiments":
            emit(experiments.list_experiments(), pretty)
        else:
            raise SarError(f"unknown command: {args.command}", "BAD_INPUT")
        return 0
    except SarError as exc:
        emit({"ok": False, "error": str(exc), "code": exc.code}, pretty)
        return 2
    except Exception as exc:
        emit({"ok": False, "error": f"internal error: {exc}", "code": "INTERNAL_ERROR"}, pretty)
        return 3


if __name__ == "__main__":
    raise SystemExit(main())
