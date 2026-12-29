from __future__ import annotations

def _tstats(res: dict, keep_samples: bool = True) -> dict:
    out = {k: res[k] for k in ("p50_ms", "p95_ms", "mean_ms", "max_ms", "warmup", "repeats")}
    if keep_samples:
        out["samples_ms"] = res["samples_ms"]
    return out
