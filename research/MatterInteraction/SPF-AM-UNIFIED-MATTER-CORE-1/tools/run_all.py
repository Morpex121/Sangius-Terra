"""Run all gates, write raw evidence + computed summary/verdicts. Exit 0 iff all gates PASS_SCOPED."""
from __future__ import annotations

import csv
import json
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
EVID = PKG / "evidence"


def main() -> int:
    EVID.mkdir(parents=True, exist_ok=True)
    runs = []
    # run each gate script; capture exit code
    for script in ["gate_ab.py", "gate_c.py", "gate_d.py", "gate_e.py", "gate_f.py", "gate_g.py"]:
        p = subprocess.run([sys.executable, str(HERE / script)], cwd=PKG, capture_output=True, text=True)
        runs.append({"script": script, "exit_code": p.returncode, "stdout_tail": p.stdout[-500:], "stderr_tail": p.stderr[-500:]})
        print(f"{script}: exit={p.returncode}")
    # unit tests
    p = subprocess.run([sys.executable, "-m", "unittest", "discover", "-s", "tests", "-v"], cwd=PKG, capture_output=True, text=True)
    runs.append({"script": "tests/test_core_unit.py", "exit_code": p.returncode, "stdout_tail": p.stderr[-800:], "stderr_tail": ""})
    print(f"unittest: exit={p.returncode}")

    ab = json.loads((EVID / "gate-ab.json").read_text(encoding="utf-8"))
    c = json.loads((EVID / "gate-c.json").read_text(encoding="utf-8"))
    d = json.loads((EVID / "gate-d.json").read_text(encoding="utf-8"))
    e = json.loads((EVID / "gate-e.json").read_text(encoding="utf-8"))
    f = json.loads((EVID / "gate-f.json").read_text(encoding="utf-8"))
    g = json.loads((EVID / "gate-g.json").read_text(encoding="utf-8"))
    verdicts = {
        "A": ab["gate_a_verdict"], "B": ab["gate_b_verdict"],
        "C": c["verdict"], "D": d["verdict"], "E": e["verdict"], "F": f["verdict"], "G": g["verdict"],
        "H": "PASS_SCOPED" if all(r["exit_code"] == 0 for r in runs) else "FAIL",
    }
    verdicts["OVERALL"] = "PASS_SCOPED" if all(v == "PASS_SCOPED" for v in verdicts.values()) else "PARTIAL"
    summary = {"package": "SPF-AM-UNIFIED-MATTER-CORE-1", "verdicts": verdicts,
               "criteria": {"A_B": ab["criteria"], "C": c["criteria"], "D": d["criteria"], "E": e["criteria"],
                            "F": f["criteria"], "G": g["criteria"]},
               "runs": runs, "independent_review": "REVIEW_PENDING",
               "production_ready": False, "ue_run": False}
    (EVID / "summary.json").write_text(json.dumps(summary, indent=2, sort_keys=True), encoding="utf-8")
    # raw CSV exports
    with open(EVID / "gate-c-summary.csv", "w", newline="", encoding="utf-8") as fh:
        w = csv.writer(fh)
        w.writerow(["gate", "criterion", "pass"])
        for k, v in c["criteria"].items():
            w.writerow(["C", k, bool(v)])
    hdr = ["case_id", "chain", "start_T_K", "field_T_K", "field_T_delta_K", "shock", "cast_water_delta_T_K", "cast_water_final_T_K", "cast_water_phase"]
    if (PKG / "RUNE-CAUSE-MATRIX.csv").exists():
        rows = list(csv.DictReader(open(PKG / "RUNE-CAUSE-MATRIX.csv", encoding="utf-8")))
        with open(EVID / "gate-e-rune-cases.csv", "w", newline="", encoding="utf-8") as fh:
            w = csv.DictWriter(fh, fieldnames=list(rows[0].keys())[:12])
            w.writeheader()
            for r in rows:
                w.writerow({k: r.get(k, "") for k in w.fieldnames})
    print(json.dumps(verdicts, indent=2))
    return 0 if all(v == "PASS_SCOPED" for v in verdicts.values()) else 1


if __name__ == "__main__":
    raise SystemExit(main())
