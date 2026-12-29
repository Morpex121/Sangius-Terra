"""Gate C experiment orchestrator (offline CPU only; standard library only)."""

from __future__ import annotations

import json
import os
import platform
import sys
import time
from pathlib import Path
from typing import Any

from .common import canonical_json, digest
from .exp_e1 import run_e1
from .exp_e2 import run_e2
from .exp_e3_e4 import run_e3, run_e4
from .exp_e5_e6 import run_e5, run_e6
from .exp_e7_e9 import run_e7, run_e8, run_e9
from .mutants import mutant_negative_mass_accept, mutant_stale_event_apply


def run_all(output_dir: Path, spec_path: Path | None = None) -> dict[str, Any]:
    t_start = time.perf_counter_ns()
    output_dir.mkdir(parents=True, exist_ok=True)
    experiments = [run_e1(), run_e2(), run_e3(), run_e4(), run_e5(), run_e6(), run_e7(), run_e8(), run_e9()]
    by_id = {e["id"]: e for e in experiments}
    mutant_controls = {
        "negative_mass_accept": mutant_negative_mass_accept(),
        "stale_event_apply": mutant_stale_event_apply(),
    }
    mutations = {
        "double_apply_heat": bool(by_id["E5"]["checks"].get("double_heat_mutation_fails") and by_id["E4"]["checks"].get("double_heat_mutation_fails")),
        "negative_mass_accept": bool(mutant_controls["negative_mass_accept"]["detected"]),
        "stale_event_apply": bool(mutant_controls["stale_event_apply"]["detected"]),
        "phase_without_latent": bool(by_id["E3"]["checks"].get("no_latent_mutation_fails")),
        "reaction_without_elements": bool(by_id["E4"]["checks"].get("reaction_without_elements_mutation_fails")),
        "coarse_drop_remainder": bool(by_id["E8"]["checks"].get("drop_remainder_mutation_fails")),
        "order_inplace": bool(by_id["E6"]["checks"].get("naive_inplace_diff_K_min_1e-3")),
        "active_drop_boundary": bool(by_id["E7"]["checks"].get("drop_boundary_mutation_fails")),
    }
    total_ms = (time.perf_counter_ns() - t_start) / 1_000_000.0
    spec_digest = None
    if spec_path and spec_path.exists():
        import hashlib
        spec_digest = hashlib.sha256(spec_path.read_bytes()).hexdigest()
    env = {
        "python": sys.version,
        "platform": platform.platform(),
        "processor": platform.processor(),
        "cpu_count": os.cpu_count(),
        "spec_sha256": spec_digest,
        "stdlib_only": True,
        "gpu_status": "NOT_RUN_LEASE_BLOCKED",
        "ue_status": "NOT_RUN_LEASE_BLOCKED",
        "command": " ".join(sys.argv),
    }
    all_pass = all(e["status"] == "PASS" for e in experiments)
    budget = {
        "offline_total_wall_ms": total_ms,
        "offline_total_wall_max_ms": 120000.0,
        "within_wall_budget": total_ms <= 120000.0,
    }
    payload = {
        "schema": "matter-interaction-rd-1.gate-c-results.v1",
        "gate": "C",
        "environment": env,
        "budget": budget,
        "experiments": experiments,
        "mutations": {k: {"detected": v} for k, v in mutations.items()},
        "mutant_controls": mutant_controls,
        "all_experiments_pass": all_pass,
        "all_mutations_detected": all(mutations.values()),
    }
    payload["result_digest_sha256"] = digest(payload["experiments"] + [payload["mutations"], payload["mutant_controls"]])
    raw_path = output_dir / "gate-c-results.json"
    raw_path.write_text(json.dumps(payload, indent=2, sort_keys=True, allow_nan=False) + "\n", encoding="utf-8")
    log_lines = []
    for e in experiments:
        log_lines.append(f"{e['id']} {e['name']} status={e['status']}")
    log_lines.append(f"MUTATIONS all_detected={all(mutations.values())} {mutations}")
    log_lines.append(f"WALL_MS {total_ms:.3f} within_budget={budget['within_wall_budget']}")
    log_lines.append(f"RESULT={'PASS' if (all_pass and all(mutations.values()) and budget['within_wall_budget']) else 'FAIL'}")
    (output_dir / "gate-c-run.log").write_text("\n".join(log_lines) + "\n", encoding="utf-8")
    return payload
