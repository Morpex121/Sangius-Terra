#!/usr/bin/env python3
"""Run F01-F13 CPU experiments and write raw evidence + summary (SPEC V1)."""
import json
import platform
import sys
import time
import traceback
from pathlib import Path

HERE = Path(__file__).resolve()
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "src"))

from matter_rd import experiments, mutations  # noqa: E402
from matter_rd.common import sha256_hex  # noqa: E402

RAW = ROOT / "raw"


def write_json(path, obj):
    path.write_text(json.dumps(obj, indent=1, ensure_ascii=False, sort_keys=True) + "\n",
                    encoding="utf-8", newline="\n")


def main():
    RAW.mkdir(parents=True, exist_ok=True)
    t0_all = time.perf_counter()
    summary = []
    all_results = {}
    log_lines = []

    def log(msg):
        print(msg)
        log_lines.append(msg)

    for fid, fn in experiments.ALL_EVAL:
        t0 = time.perf_counter()
        try:
            res = fn()
            err = None
        except Exception:
            res = {"status": "FAIL", "criteria": [], "data": {}}
            err = traceback.format_exc()
        dt = time.perf_counter() - t0
        write_json(RAW / f"{fid}.json", res)
        all_results[fid] = res
        summary.append((fid, res["status"], round(dt, 3), len(res.get("criteria", []))))
        log(f"{fid}: {res['status']} ({dt:.2f}s) criteria={len(res.get('criteria', []))}"
            + ("" if err is None else " ERROR"))
        if err:
            log(err)
    # F13 mutations/negative controls
    t0 = time.perf_counter()
    try:
        res13 = mutations.run_f13_eval()
        err13 = None
    except Exception:
        res13 = {"status": "FAIL", "criteria": [], "data": {}}
        err13 = traceback.format_exc()
    dt13 = time.perf_counter() - t0
    write_json(RAW / "F13.json", res13)
    all_results["F13"] = res13
    summary.append(("F13", res13["status"], round(dt13, 3), len(res13.get("criteria", []))))
    log(f"F13: {res13['status']} ({dt13:.2f}s) caught={res13.get('data', {}).get('caught')}/12")
    if err13:
        log(err13)

    write_json(RAW / "all_results.json", all_results)
    with (RAW / "summary.csv").open("w", encoding="utf-8", newline="\n") as f:
        f.write("id,status,seconds,criteria\n")
        for row in summary:
            f.write(f"{row[0]},{row[1]},{row[2]},{row[3]}\n")
    (RAW / "run_log.txt").write_text("\n".join(log_lines) + "\n", encoding="utf-8", newline="\n")
    meta = {
        "schema": "matter.separation.run_meta.v1",
        "started_unix": time.time(),
        "duration_seconds": round(time.perf_counter() - t0_all, 3),
        "python": sys.version,
        "platform": platform.platform(),
        "seed": 20261224,
        "spec_version": "V1",
        "scope": "CPU offline Python/NumPy/SciPy; UE/GPU/RHI NOT_RUN; C++ BUILD=NOT_RUN",
        "commands": ["python tests/run_experiments.py"],
        "statuses": {fid: all_results[fid]["status"] for fid in all_results},
        "raw_sha256": {
            p.name: sha256_hex(p.read_bytes()) for p in sorted(RAW.glob("*.json"))
        },
    }
    write_json(RAW / "run_meta.json", meta)
    log(f"TOTAL {meta['duration_seconds']}s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
