"""Check 30/60 Hz drive trajectories in two equal-duration TerraProfile CSVs."""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path


def load(path, hz):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream))
    if len(rows) != hz * 24:
        raise ValueError(f"{hz} Hz: expected {hz*24} frames")
    for i, row in enumerate(rows):
        if (int(row["scenario"]), int(row["frame"])) != divmod(i, hz * 6):
            raise ValueError(f"out of order at row {i}")
        for key in ("drive_J", "work_J", "backlog_s", "water_kg", "save_ms"):
            if not math.isfinite(float(row[key])):
                raise ValueError(f"non-finite {key} at row {i}")
    if max(float(r["save_ms"]) for r in rows) <= 0 or float(rows[-1]["work_J"]) <= 0:
        raise ValueError("profile incomplete: expected save and positive work")
    if abs(float(rows[-1]["drive_J"]) - 10000) > .001:
        raise ValueError("not a 5-second fixed-time 2 kW stimulus")
    return rows


def compare(slow, fast):
    a, b = load(slow, 30), load(fast, 60)
    # Index zero samples the state before advancing the first interval.
    out = {"samples": len(a), "sha256": [hashlib.sha256(p.read_bytes()).hexdigest()
                                           for p in (slow, fast)]}
    for key in ("drive_J", "work_J", "backlog_s", "water_kg"):
        diffs = [abs(float(x[key]) - float(y[key])) for x, y in zip(a, b[::2])]
        out[key] = dict(max_delta=max(diffs), at_30hz_frame=diffs.index(max(diffs)),
                        last_aligned=[float(a[-1][key]), float(b[-2][key])],
                        last_recorded=[float(a[-1][key]), float(b[-1][key])])
    out["drive_match_at_csv_precision"] = all(out[k]["max_delta"] == 0
                                               for k in ("drive_J", "work_J"))
    return out


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("hz30", type=Path)
    cli.add_argument("hz60", type=Path)
    args = cli.parse_args()
    result = compare(args.hz30, args.hz60)
    print(json.dumps(result, indent=2))
    raise SystemExit(0 if result["drive_match_at_csv_precision"] else 1)
