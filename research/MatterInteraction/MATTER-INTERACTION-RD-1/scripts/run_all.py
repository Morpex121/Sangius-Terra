#!/usr/bin/env python3
"""Run the offline Gate C suite. Usage: python scripts/run_all [output_dir]"""

from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
PKG = ROOT.parent
sys.path.insert(0, str(PKG / "src"))

from matter_rd.experiments import run_all  # noqa: E402


def main() -> int:
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else PKG / "raw"
    spec = PKG / "SPEC.json"
    payload = run_all(out, spec)
    print(f"experiments={len(payload['experiments'])} all_pass={payload['all_experiments_pass']} "
          f"mutations_all_detected={payload['all_mutations_detected']} "
          f"wall_ms={payload['budget']['offline_total_wall_ms']:.2f}")
    for e in payload["experiments"]:
        print(f"  {e['id']} {e['name']}: {e['status']}")
        for k, v in e["checks"].items():
            if not v:
                print(f"    FAILED CHECK: {k}")
    ok = payload["all_experiments_pass"] and payload["all_mutations_detected"] and payload["budget"]["within_wall_budget"]
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
