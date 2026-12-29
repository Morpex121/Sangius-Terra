"""Single runner: fixed seeds, exit code, machine-readable raw results."""
from __future__ import annotations

import argparse
import datetime
import hashlib
import json
import os
import platform
import sys
import time
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
PKG = os.path.dirname(HERE)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--scripts-dir", default=os.path.join(PKG, "scripts"))
    ap.add_argument("--only", default="")
    ap.add_argument("--out", default=os.path.join(PKG, "raw", "results.json"))
    ap.add_argument("--seed", type=int, default=1337)
    args = ap.parse_args()

    sys.path.insert(0, args.scripts_dir)
    sys.path.insert(0, HERE)
    import test_experiments  # noqa: E402
    from craftexp import slice_e2e  # noqa: E402

    only = [x.strip() for x in args.only.split(",") if x.strip()]
    names = only or list(test_experiments.TEST_SPEC.keys())
    results = {}
    started = time.time()
    status_counter = {"PASS": 0, "FAIL": 0, "OPEN": 0}
    for name in names:
        if name not in test_experiments.TEST_SPEC:
            results[name] = {"status": "NOT_RUN", "reason": "unknown_test_name"}
            continue
        fn, seed = test_experiments.TEST_SPEC[name]
        t0 = time.perf_counter()
        try:
            detail = fn(seed)
            results[name] = {"status": "PASS", "duration_s": time.perf_counter() - t0,
                             "seed": seed, "detail": detail}
            status_counter["PASS"] += 1
        except NotImplementedError as exc:
            results[name] = {"status": "OPEN", "duration_s": time.perf_counter() - t0,
                             "seed": seed, "reason": str(exc)}
            status_counter["OPEN"] += 1
        except Exception as exc:
            results[name] = {"status": "FAIL", "duration_s": time.perf_counter() - t0,
                             "seed": seed, "error": repr(exc),
                             "traceback": traceback.format_exc()[-2000:]}
            status_counter["FAIL"] += 1
    payload = {
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "python": sys.version,
        "platform": platform.platform(),
        "seed": args.seed,
        "scripts_dir": os.path.abspath(args.scripts_dir),
        "module_sha256": {
            f: hashlib.sha256(open(os.path.join(args.scripts_dir, "craftexp", f), "rb").read()).hexdigest()
            for f in sorted(os.listdir(os.path.join(args.scripts_dir, "craftexp"))) if f.endswith(".py")
        },
        "tests_sha256": hashlib.sha256(open(os.path.join(HERE, "test_experiments.py"), "rb").read()).hexdigest(),
        "duration_s": time.time() - started,
        "summary": status_counter,
        "results": results,
    }
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(payload, fh, indent=1, sort_keys=True, ensure_ascii=True, allow_nan=False)
        fh.write("\n")
    print(json.dumps({"summary": status_counter, "out": os.path.abspath(args.out),
                      "tests": {k: v["status"] for k, v in results.items()}}, sort_keys=True))
    return 1 if status_counter["FAIL"] > 0 else 0


if __name__ == "__main__":
    raise SystemExit(main())
