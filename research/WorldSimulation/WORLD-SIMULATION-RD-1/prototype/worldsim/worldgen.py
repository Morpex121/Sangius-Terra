"""Deterministic seed+coordinate world generation (aligned with project GEN-2 world contract)."""
from __future__ import annotations

import math
from typing import Iterable

from .canonical import blake2b_hex, canonical_json, stable_id, state_hash
from . import faults

DEFAULT_CONFIG = {
    "seed": 1337,
    "diameter_m": 1024.0,
    "chunk_m": 32.0,
    "radius_m": 512.0,
    "grid_n": 32,
    "height_octaves": 3,
    "height_amplitude_m": 600.0,
}

_OCTAVES = ((512.0, 0.55), (128.0, 0.30), (32.0, 0.15))
_BIOMES = ("water", "tundra", "steppe", "grassland", "forest", "highland")
_CULTURES = ("riverfolk", "steppe_clans", "forest_wardens", "highland_holds")

_FAULT_ORDER_COUNTER = 0


def _hash_u64(*parts: object) -> int:
    payload = "\x1f".join(str(p) for p in parts)
    return int(blake2b_hex("wg\x1f" + payload, 8), 16)


def _rand01(*parts: object) -> float:
    return (_hash_u64(*parts) >> 11) / float(1 << 53)


def _smooth(t: float) -> float:
    return t * t * t * (t * (t * 6.0 - 15.0) + 10.0)


def _value_noise(x: float, y: float, seed: int, salt: str) -> float:
    x0 = math.floor(x)
    y0 = math.floor(y)
    fx = _smooth(x - x0)
    fy = _smooth(y - y0)
    v00 = _rand01(seed, salt, x0, y0)
    v10 = _rand01(seed, salt, x0 + 1, y0)
    v01 = _rand01(seed, salt, x0, y0 + 1)
    v11 = _rand01(seed, salt, x0 + 1, y0 + 1)
    a = v00 + (v10 - v00) * fx
    b = v01 + (v11 - v01) * fx
    return a + (b - a) * fy


def height_at_m(x_m: float, y_m: float, seed: int) -> float:
    """Pure function of world coordinates; independent of grid resolution/order."""
    acc = 0.0
    total = 0.0
    for idx, (wavelength, amp) in enumerate(_OCTAVES):
        acc += _value_noise(x_m / wavelength, y_m / wavelength, seed, f"h{idx}") * amp
        total += amp
    n = acc / total
    return (n - 0.5) * DEFAULT_CONFIG["height_amplitude_m"]


def moisture_at_m(x_m: float, y_m: float, seed: int) -> float:
    return _value_noise(x_m / 384.0, y_m / 384.0, seed, "moist")


def _biome(height_m: float, moisture: float) -> str:
    if height_m < -180.0:
        return "water"
    if height_m < -80.0:
        return "tundra"
    if height_m < 40.0:
        if moisture < 0.42:
            return "steppe"
        return "grassland" if moisture < 0.62 else "forest"
    return "highland"


def in_disc(ix: int, iy: int) -> bool:
    cfg = DEFAULT_CONFIG
    cx = (ix + 0.5) * cfg["chunk_m"]
    cy = (iy + 0.5) * cfg["chunk_m"]
    return math.hypot(cx, cy) <= cfg["radius_m"] + cfg["chunk_m"] * 0.5


def all_disc_coords() -> list[tuple[int, int]]:
    n = DEFAULT_CONFIG["grid_n"]
    lo = -(n // 2)
    hi = n // 2
    out = [(ix, iy) for iy in range(lo, hi) for ix in range(lo, hi) if in_disc(ix, iy)]
    return sorted(out, key=lambda c: (c[1], c[0]))


def _settlement_history(seed: int, settlement_id: str) -> list[dict]:
    h = int(blake2b_hex(f"hist\x1f{seed}\x1f{settlement_id}", 8), 16)
    events = []
    kinds = ("founded", "first_harvest", "temple_raised", "plague_years", "treaty_signed")
    year = 1 + (h % 7)
    for i, kind in enumerate(kinds):
        h = int(blake2b_hex(f"hist\x1f{seed}\x1f{settlement_id}\x1f{i}", 8), 16)
        year += 3 + (h % 19)
        events.append({
            "event_id": stable_id("wev", "worldsim/worldgen-history/v1", {"seed": seed, "settlement": settlement_id, "ordinal": i}),
            "type": kind,
            "year": year,
            "magnitude": round((h % 1000) / 1000.0, 6),
        })
    return events


def generate(seed: int = 1337, chunk_order: Iterable[tuple[int, int]] | None = None) -> dict:
    """Generate canonical region state. chunk_order only models generation order."""
    global _FAULT_ORDER_COUNTER
    cfg = dict(DEFAULT_CONFIG)
    cfg["seed"] = int(seed)
    coords = list(all_disc_coords()) if chunk_order is None else list(chunk_order)
    if sorted(coords, key=lambda c: (c[1], c[0])) != all_disc_coords():
        raise ValueError("chunk_order must be a permutation of in-disc chunk coordinates")

    chunks = []
    settlements = []
    for ix, iy in coords:
        cx = (ix + 0.5) * cfg["chunk_m"]
        cy = (iy + 0.5) * cfg["chunk_m"]
        h = height_at_m(cx, cy, seed)
        m = moisture_at_m(cx, cy, seed)
        biome = _biome(h, m)
        salt = 0
        if faults.is_fault("worldgen_global_rng"):
            _FAULT_ORDER_COUNTER += 1
            salt = _FAULT_ORDER_COUNTER
        res_hash = _hash_u64(seed, ix, iy, "res", salt)
        resource = {
            "fertility": round(((res_hash >> 8) & 0xFFFF) / 65535.0, 6),
            "ore": round(((res_hash >> 24) & 0xFFFF) / 65535.0, 6),
            "wood": round(((res_hash >> 40) & 0xFFFF) / 65535.0, 6),
        }
        chunk = {
            "coord": [ix, iy],
            "center_m": [round(cx, 6), round(cy, 6)],
            "height_m": round(h, 6),
            "moisture": round(m, 6),
            "biome": biome,
            "resource": resource,
        }
        chunks.append(chunk)
        if biome in ("grassland", "forest", "steppe") and -60.0 < h < 150.0:
            settle_roll = _hash_u64(seed, ix, iy, "settle") % 1000
            if settle_roll < 28:
                sid = stable_id("stl", "worldsim/settlement/v1", {"seed": seed, "ix": ix, "iy": iy})
                culture = _CULTURES[(res_hash >> 4) % len(_CULTURES)]
                settlements.append({
                    "id": sid,
                    "coord": [ix, iy],
                    "center_m": [round(cx, 6), round(cy, 6)],
                    "height_m": round(h, 6),
                    "biome": biome,
                    "culture": culture,
                    "history": _settlement_history(seed, sid),
                })

    chunks.sort(key=lambda c: (c["coord"][1], c["coord"][0]))
    settlements.sort(key=lambda s: s["id"])
    # History is attached after canonical sorting only for output stability; it is
    # already a pure function of (seed, settlement id) and independent of order.
    state = {
        "schema_version": 1,
        "kind": "worldgen",
        "seed": int(seed),
        "config": cfg,
        "chunks": chunks,
        "settlements": settlements,
        "units": {"distance": "m", "time": "s"},
    }
    return {
        "state": state,
        "state_hash": state_hash(state),
        "stats": {
            "chunks": len(chunks),
            "settlements": len(settlements),
            "history_events": sum(len(s["history"]) for s in settlements),
        },
    }


def sample_height_points(seed: int, resolution_m: float) -> dict:
    """Sample world height on a regular grid. Common points must be identical across resolutions."""
    resolution_m = float(resolution_m)
    if resolution_m <= 0:
        raise ValueError("resolution must be positive")
    half = DEFAULT_CONFIG["radius_m"]
    n = int(round((2.0 * half) / resolution_m))
    pts = []
    for iy in range(n + 1):
        y = -half + iy * resolution_m
        for ix in range(n + 1):
            x = -half + ix * resolution_m
            if math.hypot(x, y) <= half:
                pts.append({"x_m": round(x, 6), "y_m": round(y, 6), "height_m": height_at_m(x, y, seed)})
    pts.sort(key=lambda p: (p["x_m"], p["y_m"]))
    return {
        "seed": seed,
        "resolution_m": resolution_m,
        "points": pts,
        "hash": blake2b_hex(canonical_json([(p["x_m"], p["y_m"], p["height_m"]) for p in pts]), 16),
    }
