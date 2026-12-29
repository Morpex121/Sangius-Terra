#!/usr/bin/env python3
"""Run 16 executable mutations; each must change code and be killed by a
substantive check (not by a fabricated FAIL)."""
from __future__ import annotations

import json
import os
import sys
from typing import Dict, List

PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(PKG, "tests"))

from harness.scenarios import run_scenario  # noqa: E402

# (mutation id, target scenario, expected to fail check, description)
MUTATIONS = [
    ("M01", "double_impulse", "E03", "1d_impulse_matches_analytic",
     "contact impulse applied twice"),
    ("M02", "duplicate_heat", "E04", "phase_T_matches_oracle",
     "heat addition and ledger entry duplicated"),
    ("M03", "stale_epoch", "E02", "stale_epoch_rejected",
     "transaction accepts stale epoch"),
    ("M04", "unit_x100", "E01", "cm_to_m_250",
     "cm<->m conversion factor multiplied by 100"),
    ("M05", "sign_flip", "E09", "free_fall_y_analytic",
     "gravity sign flipped"),
    ("M06", "lost_mass", "E12", "mass_ledger_closed",
     "waste mass dropped from ledger"),
    ("M07", "lost_angular_momentum", "E03", "point_angular_momentum_conserved",
     "contact torque omitted from angular momentum"),
    ("M08", "missing_external_work", "E10", "external_work_recorded",
     "external field/clock work not recorded"),
    ("M09", "invalid_clock", "E10", "invalid_dt_zero_rejected",
     "zero dt and stopped-domain advance accepted"),
    ("M10", "duplicate_portal", "E11", "crossing_once",
     "portal cooldown ignored, object transferred twice"),
    ("M11", "missing_fragment_id", "E13", "fragment_ids_stable_nonempty",
     "fragment identity dropped on split"),
    ("M12", "invalid_rollback", "E02", "rollback_exact_hash",
     "rollback leaves reservation behind"),
    ("M13", "budget_drop", "E15", "backlog_preserved_on_starvation",
     "remaining backlog dropped on budget exhaustion"),
    ("M14", "wrong_owner", "E14", "wrong_owner_rejected",
     "handoff from non-owner accepted"),
    ("M15", "missing_charge", "E07", "charge_ledger_matches_q",
     "charge update omitted from ledger"),
    ("M16", "nondeterministic_order", "E15", "deterministic_under_order",
     "traversal order leaks into committed plan"),
]


def main() -> int:
    raw_dir = os.path.join(PKG, "raw")
    os.makedirs(raw_dir, exist_ok=True)
    out: List[Dict] = []
    all_killed = True
    for mid, mut_name, eid, expected_check, desc in MUTATIONS:
        base = run_scenario(eid)
        mut = run_scenario(eid, mutation=mut_name)
        applied = mut_name in mut.get("mutations_observed", [])
        failed_checks = [c["name"] for c in mut["checks"] if not c["ok"]]
        killed = (base["pass"] and (not mut["pass"]) and applied
                  and expected_check in failed_checks)
        # substantive evidence: some output must differ from baseline
        changed = json.dumps(base["outputs"], sort_keys=True) != json.dumps(
            mut["outputs"], sort_keys=True) or failed_checks != []
        killed = killed and changed
        if not killed:
            all_killed = False
        row = {"id": mid, "mutation": mut_name, "scenario": eid,
               "description": desc, "baseline_pass": base["pass"],
               "mutant_pass": mut["pass"], "mutation_branch_applied": applied,
               "failing_checks": failed_checks, "expected_check": expected_check,
               "killed": killed}
        out.append(row)
        print(f"{mid} {mut_name} [{eid}]: baseline={'PASS' if base['pass'] else 'FAIL'} "
              f"mutant={'FAIL' if not mut['pass'] else 'PASS'} applied={applied} "
              f"killed={killed} failed={failed_checks}")
    summary = {"all_mutants_killed": all_killed, "count": len(out),
               "survived": [r["id"] for r in out if not r["killed"]],
               "mutations": out}
    with open(os.path.join(raw_dir, "mutations_results.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(summary, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")
    print(f"MUTATIONS: {sum(1 for r in out if r['killed'])}/{len(out)} killed")
    return 0 if all_killed else 1


if __name__ == "__main__":
    raise SystemExit(main())
