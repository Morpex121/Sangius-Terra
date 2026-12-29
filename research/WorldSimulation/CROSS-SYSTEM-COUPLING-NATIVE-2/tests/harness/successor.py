"""Successor scenarios E17-E24 (inter-system defects from MASTER-REMEDIATION-1).

Uses the frozen CPU reference models in MASTER-REMEDIATION-1/src/python. These
are reference contracts, not native/C++/UE execution.
"""
from __future__ import annotations
import os, sys
from typing import Dict, Any

PKG = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
REMED = os.path.normpath(os.path.join(PKG, "..", "MASTER-REMEDIATION-1", "src", "python"))
if REMED not in sys.path:
    sys.path.insert(0, REMED)
import remediation_lib as R  # noqa: E402

NAMES = {
    "S17_atomic_rejection": "atomic rejection leaves multi-owner state unchanged",
    "S18_duplicate_stale": "duplicate idempotency and stale epoch rejection",
    "S19_cross_owner_transfer": "cross-owner transfer closes mass/p/enthalpy/species",
    "S20_save_reload": "save/reload preserves canonical digest and epoch",
    "S21_energy_double_counting": "field work recorded exactly once",
    "S22_clock_portal": "clock external work and portal once/cooldown/stale",
    "S23_topology_material_split": "topology/material split preserves mass/species/enthalpy/IDs",
    "S24_budget_deferral": "budget starvation defers without loss",
}

def run_successor_scenarios():
    r = R.run_new_scenarios()
    out = []
    for i, (key, name) in enumerate(NAMES.items(), start=17):
        ok = bool(r["checks"].get(key))
        out.append({
            "id": f"E{i}", "legacy_key": key, "name": name, "seed": R.GLOBAL_SEED,
            "provenance": "MASTER-REMEDIATION-1/src/python/remediation_lib.py:run_new_scenarios @ 7016de18",
            "inputs": {"scenario": key}, "oracle": {"criterion": name},
            "outputs": r.get("detail", {}), "checks": [{"name": key, "ok": ok}],
            "pass": ok, "status": "CPU_EXPERIMENT_VERIFIED_SCOPED" if ok else "FAIL",
        })
    return out
