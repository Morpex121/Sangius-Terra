"""E14 mutation controls on isolated copies of the experimental module."""
from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
PKG = os.path.dirname(HERE)
SCRIPTS = os.path.join(PKG, "scripts")

# (mutation_id, file, old, new, target_test, description)
MUTATIONS = [
    ("M01_drop_chips", "geometry.py",
     '"chips_mass_kg": m_b["mass"],', '"chips_mass_kg": 0.0,',
     "E01_GEOMETRY", "mass loss: chips dropped from removal ledger"),
    ("M02_double_spend", "transaction.py",
     'src.setdefault("resources", {})[key] = float(src["resources"].get(key, 0.0)) - amount',
     'src.setdefault("resources", {})[key] = float(src["resources"].get(key, 0.0)) - 2.0 * amount',
     "E10_TRANSACTIONS", "double resource spend"),
    ("M03_heat_sign", "thermal.py",
     "h = h + dh_in - dh_out", "h = h + dh_in + dh_out",
     "E03_THERMAL", "wrong sign of removed heat"),
    ("M04_fraction_blend", "mixing.py",
     "element_mass[name] = element_mass.get(name, 0.0) + blended_m * float(w)",
     "element_mass[name] = element_mass.get(name, 0.0) + seg_m * float(w)",
     "E05_MIXING", "wrong composition fraction"),
    ("M05_no_parallel_axis", "composite.py",
     "I_origin[2][2] += own[2][2] + m * (c[0] * c[0] + c[1] * c[1])",
     "I_origin[2][2] += own[2][2]",
     "E08_COMPOSITE", "missing parallel-axis term"),
    ("M06_interface_energy", "joining.py",
     '"interface_energy_J": stored_J + dissipated_J',
     '"interface_energy_J": 0.0',
     "E06_JOINING", "interface energy omitted from ledger"),
    ("M07_repeat_commit", "transaction.py",
     '        if tx_id in self.applied:\n            # WMS-01C: repeated event is idempotent by tx id (no double spend).\n            return {"status": "duplicate", "result": self.applied[tx_id]}',
     '        if False:\n            return {"status": "duplicate", "result": self.applied[tx_id]}',
     "E10_TRANSACTIONS", "repeated commit not idempotent"),
    ("M08_stale_accept", "transaction.py",
     '        if int(ent["generation"]) != expected_generation:\n            raise StaleGenerationError("stale_generation")',
     '        if False:\n            raise StaleGenerationError("stale_generation")',
     "E10_TRANSACTIONS", "stale generation accepted at propose"),
    ("M09_dag_cycle", "graph.py",
     '        if len(order) != len(self.ops):\n            raise ProcessGraphError("process_graph_cycle")',
     '        if False:\n            raise ProcessGraphError("process_graph_cycle")',
     "E09_PROCESS_GRAPH", "DAG cycle/order validation disabled"),
    ("M10_coarse_history", "adaptive.py",
     '"fine_cells": copy.deepcopy(cells)}',
     '"fine_cells": []}',
     "E11_ADAPTIVE", "history/internal variable distribution lost on coarse transition"),
    ("M11_cm_m_conversion", "geometry.py",
     "return math.pi * radius * radius * height",
     "return math.pi * (radius * 100.0) * (radius * 100.0) * height",
     "E01_GEOMETRY", "cm/m conversion error"),
    ("M12_hardcoded_quality", "composite.py",
     'yield_strengths.append(mat["yield0_Pa"] + mat["H_Pa"] * float(p["alpha_plastic"]))',
     "yield_strengths.append(250e6)",
     "E08_COMPOSITE", "hardcoded material quality ignores history"),
    ("M13_skip_rollback", "transaction.py",
     "            if not skip_rollback:\n                self.store.entities = snapshot[\"entities\"]",
     "            if False:\n                self.store.entities = snapshot[\"entities\"]",
     "E10_TRANSACTIONS", "rollback skipped after failed transaction"),
]


def run_one(m: tuple, mutations_root: str) -> dict:
    mid, fname, old, new, test_id, desc = m
    tmp = os.path.join(mutations_root, mid)
    dst = os.path.join(tmp, "craftexp")
    shutil.copytree(os.path.join(SCRIPTS, "craftexp"), dst)
    fpath = os.path.join(dst, fname)
    with open(fpath, "r", encoding="utf-8") as fh:
        src = fh.read()
    count = src.count(old)
    if count != 1:
        return {"id": mid, "mutation": desc, "test": test_id, "status": "MUTATION_APPLY_FAILED",
                "occurrences": count}
    mutated = src.replace(old, new, 1)
    with open(fpath, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(mutated)
    out_json = os.path.join(tmp, "result.json")
    proc = subprocess.run([sys.executable, os.path.join(HERE, "run_all.py"),
                           "--scripts-dir", tmp, "--only", test_id, "--out", out_json],
                          capture_output=True, text=True, timeout=300)
    killed = proc.returncode != 0
    detail = {}
    if os.path.exists(out_json):
        with open(out_json, "r", encoding="utf-8") as fh:
            detail = json.load(fh)
    test_res = detail.get("results", {}).get(test_id, {})
    status = "KILLED" if killed and test_res.get("status") == "FAIL" else "SURVIVED"
    # compute diff for evidence (minimal unified diff)
    import difflib
    diff = "".join(difflib.unified_diff(src.splitlines(True), mutated.splitlines(True),
                                        fromfile="original/" + fname, tofile=mid + "/" + fname, n=1))
    return {"id": mid, "file": fname, "mutation": desc, "test": test_id,
            "status": status, "returncode": proc.returncode,
            "observed_error": test_res.get("error", ""),
            "diff": diff, "source_restored": True}


def main() -> int:
    out_path = os.path.join(PKG, "raw", "mutations.json")
    if len(sys.argv) > 1:
        out_path = sys.argv[1]
    root = tempfile.mkdtemp(prefix="craft-mutations-")
    try:
        results = [run_one(m, root) for m in MUTATIONS]
    finally:
        shutil.rmtree(root, ignore_errors=True)
    payload = {"base_status": "original tests must pass separately (see raw/results.json)",
               "total": len(results),
               "killed": sum(1 for r in results if r["status"] == "KILLED"),
               "survived": sum(1 for r in results if r["status"] != "KILLED"),
               "mutations": results}
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(payload, fh, indent=1, sort_keys=True, ensure_ascii=True)
        fh.write("\n")
    print(json.dumps({"total": payload["total"], "killed": payload["killed"],
                      "survived": payload["survived"],
                      "statuses": {r["id"]: r["status"] + ":" + r.get("observed_error", "")[:80]
                                   for r in results}}, indent=1))
    return 0 if payload["survived"] == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
