from __future__ import annotations

import json
import subprocess
from typing import Any, Sequence

from .paths import SAR_CORE_EXE, SAR_TESTS_EXE, SarError


def _run(cmd: Sequence[str], timeout: float = 120.0) -> dict[str, Any]:
    try:
        p = subprocess.run(list(cmd), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           timeout=timeout, text=True, encoding="utf-8", errors="replace")
    except FileNotFoundError as exc:
        raise SarError(f"core binary not found: {cmd[0]} (build with Tools/build_core.ps1)", "CORE_NOT_BUILT") from exc
    except subprocess.TimeoutExpired as exc:
        raise SarError(f"core command timed out after {timeout}s", "CORE_TIMEOUT") from exc
    out = p.stdout.strip()
    if not out:
        raise SarError(f"core command produced no stdout (exit {p.returncode}): {p.stderr.strip()[:400]}", "CORE_EMPTY")
    try:
        obj = json.loads(out)
    except json.JSONDecodeError as exc:
        raise SarError(f"core command produced non-JSON stdout (exit {p.returncode}): {out[:200]}", "CORE_BAD_JSON") from exc
    if isinstance(obj, dict):
        obj.setdefault("_core_exit_code", p.returncode)
        if p.returncode != 0 and obj.get("ok") is not False:
            obj["_core_exit_code_nonzero"] = p.returncode
    return obj


def run_core(args: Sequence[str], timeout: float = 120.0) -> dict[str, Any]:
    if not SAR_CORE_EXE.exists():
        raise SarError(f"core binary missing: {SAR_CORE_EXE}", "CORE_NOT_BUILT")
    return _run([str(SAR_CORE_EXE), *args], timeout=timeout)


def describe() -> dict[str, Any]:
    return run_core(["describe"])


def profiles() -> dict[str, Any]:
    return run_core(["profiles"])


def run_cpp_tests() -> dict[str, Any]:
    if not SAR_TESTS_EXE.exists():
        raise SarError(f"tests binary missing: {SAR_TESTS_EXE}", "CORE_NOT_BUILT")
    return _run([str(SAR_TESTS_EXE)], timeout=120.0)


def scenario(name: str) -> dict[str, Any]:
    if name not in {"e", "i", "j", "spf"}:
        raise SarError("unknown scenario; allowed: e, i, j, spf", "BAD_INPUT")
    return run_core([f"scenario-{name}"])


def benchmark(timeout: float = 300.0) -> dict[str, Any]:
    return run_core(["benchmark"], timeout=timeout)


def simulate_core(profile: str, trace_path: str, scenario_label: str = "") -> dict[str, Any]:
    args = ["simulate", "--profile", profile, "--trace", trace_path]
    if scenario_label:
        args += ["--scenario", scenario_label]
    return run_core(args)


def analyze_trace_core(trace_path: str) -> dict[str, Any]:
    return run_core(["analyze-trace", "--trace", trace_path])
