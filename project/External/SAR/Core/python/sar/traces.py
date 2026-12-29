from __future__ import annotations

import math
from pathlib import Path

from .paths import ROOT, TRACES, SarError

MAX_TRACE_BYTES = 5_000_000
MAX_TRACE_ROWS = 200_000
ALLOWED_TRACE_ROOT = TRACES.resolve()


def resolve_trace_path(trace: str) -> Path:
    """Allow only local CSV traces inside Data/Traces (no arbitrary paths/traversal)."""
    if not isinstance(trace, str) or not trace.strip():
        raise SarError("trace path is required", "BAD_INPUT")
    raw = Path(trace.strip())
    candidates = []
    if raw.is_absolute():
        candidates.append(raw)
    else:
        candidates.append(ROOT / raw)
        candidates.append(TRACES / raw)
    chosen: Path | None = None
    inside_seen = False
    denied_seen = False
    for c in candidates:
        try:
            r = c.resolve(strict=False)
        except OSError:
            continue
        try:
            r.relative_to(ALLOWED_TRACE_ROOT)
        except ValueError:
            denied_seen = True
            continue
        inside_seen = True
        if not r.exists():
            continue
        if r.suffix.lower() != ".csv":
            raise SarError("trace must be a .csv file", "BAD_INPUT")
        chosen = r
        break
    if chosen is None:
        if denied_seen and not inside_seen:
            # Any explicit/traversal path outside Data/Traces is denied even if absent.
            raise SarError("trace path must be inside Data/Traces", "PATH_DENIED")
        raise SarError(f"trace not found under Data/Traces: {trace}", "NOT_FOUND")
    if chosen.stat().st_size > MAX_TRACE_BYTES:
        raise SarError(f"trace too large (> {MAX_TRACE_BYTES} bytes)", "SIZE_LIMIT")
    line_count = 0
    with chosen.open("r", encoding="utf-8", errors="replace") as f:
        for _ in f:
            line_count += 1
            if line_count > MAX_TRACE_ROWS:
                raise SarError(f"trace too large (> {MAX_TRACE_ROWS} rows)", "SIZE_LIMIT")
    return chosen


def parse_trace_rows(path: Path) -> list[dict[str, str]]:
    rows: list[dict[str, str]] = []
    with path.open("r", encoding="utf-8", errors="replace") as f:
        header_line = f.readline()
        if header_line.startswith("\ufeff"):
            header_line = header_line[1:]
        headers = [h.strip().lower() for h in header_line.strip().split(",")]
        for line in f:
            if not line.strip():
                continue
            cols = line.rstrip("\r\n").split(",")
            rows.append({headers[i]: (cols[i].strip() if i < len(cols) else "") for i in range(len(headers))})
    return rows


def parse_metric(raw: str) -> float | None:
    """None = unknown/invalid (matches Core ParseMetric: empty/nan/inf/negative/absurd)."""
    s = (raw or "").strip().lower()
    if not s or s in {"nan", "inf", "+inf", "-inf", "infinity", "-infinity"}:
        return None
    try:
        v = float(s)
    except ValueError:
        return None
    if not math.isfinite(v) or v < 0.0 or v > 1e9:
        return None
    return v


def compute_window_p95(values: list[tuple[float, float | None]], latest_t: float,
                       min_window_ms: float = 2000.0, min_samples: int = 8) -> tuple[float | None, int]:
    """Independent Python oracle for the time-window nearest-rank p95."""
    if not values:
        return None, 0
    min_t = latest_t - min_window_ms
    selected = [v for (t, v) in values if t >= min_t]
    if len(selected) < min_samples:
        selected = [v for (_, v) in values[-min_samples:]]
    valid = sorted(v for v in selected if v is not None)
    if not valid:
        return None, len(selected)
    idx = max(0, min(len(valid) - 1, math.ceil(0.95 * len(valid)) - 1))
    return valid[idx], len(selected)
