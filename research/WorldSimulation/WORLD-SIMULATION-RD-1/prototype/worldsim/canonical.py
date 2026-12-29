"""Canonical JSON, hashing and stable IDs. All functions are pure and deterministic."""
from __future__ import annotations

import hashlib
import json
import math
from typing import Any


class CanonicalError(ValueError):
    pass


def normalize(obj: Any) -> Any:
    """Normalize floats/dicts for canonical output."""
    if isinstance(obj, float):
        if not math.isfinite(obj):
            raise CanonicalError(f"non-finite float not allowed: {obj!r}")
        if obj == 0.0:
            return 0.0
        return obj
    if isinstance(obj, bool) or obj is None or isinstance(obj, (int, str)):
        return obj
    if isinstance(obj, dict):
        out = {}
        for k in sorted(obj.keys(), key=str):
            if not isinstance(k, str):
                raise CanonicalError("dict keys must be strings")
            out[k] = normalize(obj[k])
        return out
    if isinstance(obj, (list, tuple)):
        return [normalize(v) for v in obj]
    raise CanonicalError(f"unsupported type in canonical JSON: {type(obj).__name__}")


def canonical_json(obj: Any) -> str:
    return json.dumps(normalize(obj), sort_keys=True, separators=(",", ":"), ensure_ascii=True, allow_nan=False)


def canonical_bytes(obj: Any) -> bytes:
    return canonical_json(obj).encode("utf-8")


def sha256_hex(data: bytes | str) -> str:
    if isinstance(data, str):
        data = data.encode("utf-8")
    return hashlib.sha256(data).hexdigest()


def blake2b_hex(data: bytes | str, size: int = 16) -> str:
    if isinstance(data, str):
        data = data.encode("utf-8")
    return hashlib.blake2b(data, digest_size=size).hexdigest()


def stable_id(prefix: str, namespace: str, key_obj: Any) -> str:
    payload = namespace + "\x1f" + canonical_json(key_obj)
    return f"{prefix}_{blake2b_hex(payload, 16)}"


def state_hash(state: Any) -> str:
    return blake2b_hex("state\x1f" + canonical_json(state), 16)


def git_blob_sha1(data: bytes) -> str:
    header = f"blob {len(data)}\0".encode("ascii")
    return hashlib.sha1(header + data).hexdigest()


def is_close(a: float, b: float, rel: float = 1e-9, abs_tol: float = 1e-12) -> bool:
    return abs(a - b) <= max(abs_tol, rel * max(abs(a), abs(b)))


def rel_error(actual: float, oracle: float, scale: float | None = None) -> float:
    denom = scale if scale is not None else max(1.0, abs(oracle))
    return abs(actual - oracle) / max(abs(denom), 1e-30)
