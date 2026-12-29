"""AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1 — CPU precision representation library.

Emulated numeric formats (especially FP16/BF16/fixed/quantization) are software models,
NOT hardware acceleration. Default paths are real computation; fault hooks are only for
mutation tests.
"""
from __future__ import annotations

import math
import struct
from dataclasses import dataclass, field
from typing import Dict, Iterable, List, Optional, Tuple

FP16_MAX = 65504.0
FP32_MAX = 3.4028234663852886e38


class NumFormat:
    name = "base"
    def rnd(self, x: float, tracker: Optional["Track"] = None) -> float:
        return float(x)
    def describe(self) -> Dict:
        return {"name": self.name}


class Track:
    def __init__(self) -> None:
        self.overflow = 0
        self.underflow = 0
        self.nan = 0
        self.saturated = 0
        self.negative = 0
        self.ops = 0
    def as_dict(self) -> Dict[str, int]:
        return {"overflow": self.overflow, "underflow": self.underflow, "nan": self.nan,
                "saturated": self.saturated, "negative": self.negative, "ops": self.ops}


class FP64Fmt(NumFormat):
    name = "FP64"
    def rnd(self, x, tracker=None):
        v = float(x)
        if tracker:
            tracker.ops += 1
            if math.isnan(v): tracker.nan += 1
            if math.isinf(v): tracker.overflow += 1
        return v


class FP32Fmt(NumFormat):
    name = "FP32"
    def rnd(self, x, tracker=None):
        v = float(x)
        if tracker:
            tracker.ops += 1
            if math.isnan(v): tracker.nan += 1; return v
        if math.isnan(v):
            return v
        try:
            out = struct.unpack("<f", struct.pack("<f", v))[0]
        except OverflowError:
            out = math.copysign(math.inf, v)
            if tracker: tracker.overflow += 1
        if tracker:
            if math.isinf(out) and math.isfinite(v): tracker.overflow += 1
            if out != 0.0 and abs(out) < 1.1754943508222875e-38 and v != 0.0: tracker.underflow += 1
        return out


class FP16Fmt(NumFormat):
    name = "FP16"
    def rnd(self, x, tracker=None):
        v = float(x)
        if tracker: tracker.ops += 1
        if math.isnan(v):
            if tracker: tracker.nan += 1
            return v
        if math.isinf(v):
            if tracker: tracker.overflow += 1
            return v
        if abs(v) > FP16_MAX:
            if tracker: tracker.overflow += 1
            return math.copysign(math.inf, v)
        try:
            out = struct.unpack("<e", struct.pack("<e", v))[0]
        except OverflowError:
            if tracker: tracker.overflow += 1
            return math.copysign(math.inf, v)
        if tracker and out != 0.0 and abs(out) < 6.103515625e-05 and v != 0.0:
            tracker.underflow += 1
        return out


def _f32_bits(x: float) -> int:
    return struct.unpack("<I", struct.pack("<f", x))[0]


def _bits_f32(b: int) -> float:
    return struct.unpack("<f", struct.pack("<I", b & 0xFFFFFFFF))[0]


class BF16Fmt(NumFormat):
    name = "BF16"
    def rnd(self, x, tracker=None):
        v = float(x)
        if tracker: tracker.ops += 1
        if math.isnan(v):
            if tracker: tracker.nan += 1
            return v
        if math.isinf(v):
            if tracker: tracker.overflow += 1
            return v
        if abs(v) > FP32_MAX:
            if tracker: tracker.overflow += 1
            return math.copysign(math.inf, v)
        try:
            f = struct.unpack("<f", struct.pack("<f", v))[0]
        except OverflowError:
            if tracker: tracker.overflow += 1
            return math.copysign(math.inf, v)
        b = _f32_bits(f)
        exp = (b >> 23) & 0xFF
        if exp == 0xFF:  # inf/nan
            return f
        # round-to-nearest-even to 7 mantissa bits (top 16 bits of f32)
        lsb = (b >> 16) & 1
        b2 = b + 0x7FFF + lsb
        b2 &= 0xFFFF0000
        out = _bits_f32(b2)
        if tracker and out != 0.0 and v != 0.0 and abs(out) < 1.1754943508222875e-38:
            tracker.underflow += 1
        return out


class FixedFmt(NumFormat):
    """Fixed-point with explicit scale (units per LSB) and signed integer width."""
    def __init__(self, name: str, scale: float, bits: int, signed: bool = True):
        self.name = name
        self.scale = float(scale)
        self.bits = int(bits)
        self.signed = bool(signed)
        if signed:
            self.lo = -(1 << (bits - 1)); self.hi = (1 << (bits - 1)) - 1
        else:
            self.lo = 0; self.hi = (1 << bits) - 1
        self.saturation_mode = False
    def quantize_int(self, x: float, tracker: Optional[Track] = None) -> int:
        q = int(round(x / self.scale))  # Python round = ties-to-even
        if q < self.lo or q > self.hi:
            if tracker: tracker.overflow += 1
            if self.saturation_mode:
                if tracker: tracker.saturated += 1
                q = self.lo if q < self.lo else self.hi
            else:
                raise OverflowError(f"{self.name} overflow: {x} -> int {q} outside [{self.lo},{self.hi}]")
        return q
    def rnd(self, x, tracker=None):
        if tracker: tracker.ops += 1
        if not math.isfinite(float(x)):
            if tracker:
                if math.isnan(float(x)): tracker.nan += 1
                else: tracker.overflow += 1
            return float(x)
        if x < 0 and tracker: tracker.negative += 1
        q = self.quantize_int(float(x), tracker)
        return q * self.scale


class StepFmt(NumFormat):
    """Quantization to a decimal/integer step (round each update)."""
    def __init__(self, step: float):
        self.step = float(step)
        self.name = f"QUANT_{step:g}"
    def rnd(self, x, tracker=None):
        if tracker: tracker.ops += 1
        if not math.isfinite(float(x)):
            if tracker:
                if math.isnan(float(x)): tracker.nan += 1
                else: tracker.overflow += 1
            return float(x)
        return round(float(x) / self.step) * self.step


class MixedResidualAccumulator:
    """Stored state in `fmt` + FP64 residual; true value ~= stored + residual."""
    def __init__(self, fmt: NumFormat, initial: float = 0.0, fault: Optional[str] = None):
        self.fmt = fmt
        self.fault = fault
        self.track = Track()
        self.stored = fmt.rnd(float(initial), self.track)
        self.residual = float(initial) - float(self.stored)
        if fault == "drop_residual":
            self.residual = 0.0
    def add(self, delta: float, per_step_round: bool = False) -> float:
        if per_step_round:
            old = float(self.stored)
            self.stored = self.fmt.rnd(old + delta, self.track)
            return float(self.stored)
        s = float(self.stored) + self.residual + float(delta)
        new_stored = self.fmt.rnd(s, self.track)
        if self.fault == "drop_residual":
            self.residual = 0.0
        else:
            self.residual = s - float(new_stored)
        self.stored = new_stored
        return float(self.stored) + self.residual
    def value(self) -> float:
        return float(self.stored) + (0.0 if self.fault == "drop_residual" else self.residual)


class SimpleAccumulator:
    """Direct finite-precision accumulator: state = round_fmt(state + delta) each step."""
    def __init__(self, fmt: NumFormat, initial: float = 0.0, compute_fmt: Optional[NumFormat] = None):
        self.fmt = fmt
        self.compute_fmt = compute_fmt or fmt
        self.track = Track()
        self.stored = fmt.rnd(float(initial), self.track)
    def add(self, delta: float) -> float:
        v = self.compute_fmt.rnd(float(self.stored) + float(delta), self.track)
        self.stored = self.fmt.rnd(v, self.track)
        return float(self.stored)
    def value(self) -> float:
        return float(self.stored)


def block_scale_fp16(values: Sequence[float], compute_fp64: bool = True) -> Dict:
    """Block-scaled FP16: power-of-two scale metadata + FP16 payload; reconstruct in FP64.
    Emulated; compute_fp64 flag distinguishes storage-only vs compute-in-fp32 note."""
    if not values:
        return {"values": [], "scale": 1.0, "scale_exp": 0, "overflow": 0, "max_abs": 0.0}
    max_abs = max(abs(float(v)) for v in values)
    if max_abs == 0.0:
        exp = 0
    else:
        exp = math.ceil(math.log2(max_abs / 60000.0)) if max_abs > 60000.0 else 0
    # Keep scale power of two; if max_abs <= 60000, scale=1 (no overflow in fp16).
    scale = float(2.0 ** exp)
    f16 = FP16Fmt()
    track = Track()
    q = [f16.rnd(float(v) / scale, track) for v in values]
    rec = [float(x) * scale for x in q]
    return {"values": rec, "scale": scale, "scale_exp": exp, "overflow": track.overflow,
            "max_abs": max_abs, "payload_bytes": 2 * len(values), "metadata_bytes": 8,
            "compute_fp64": compute_fp64}

def local_frame_f32(values_world_m: Sequence[float], origin_m: Optional[Sequence[float]] = None) -> Dict:
    """Convert world coordinates to local FP32 values + FP64 origin; reconstruct origin+local."""
    n = len(values_world_m)
    org = list(origin_m) if origin_m is not None else [0.0] * n
    if origin_m is None:
        org = [float(v) for v in values_world_m]
    f32 = FP32Fmt()
    local = [f32.rnd(float(values_world_m[i]) - float(org[i])) for i in range(n)]
    rec = [float(org[i]) + float(local[i]) for i in range(n)]
    return {"local_f32": local, "origin_f64": [float(x) for x in org], "reconstructed": rec,
            "payload_bytes": 4 * n, "metadata_bytes": 8 * n, "cancellation_avoided": True}

def format_table() -> Dict[str, Dict]:
    return {
        "FP64": {"kind": "ieee754_binary64", "storage_bytes": 8, "emulated": False, "compute_bytes": 8},
        "FP32": {"kind": "ieee754_binary32", "storage_bytes": 4, "emulated": True, "compute_bytes": 4},
        "FP16": {"kind": "ieee754_binary16", "storage_bytes": 2, "emulated": True, "compute_bytes": 2},
        "BF16": {"kind": "bfloat16_1_8_7", "storage_bytes": 2, "emulated": True, "compute_bytes": 2},
        "INT16": {"kind": "signed_fixed_point", "storage_bytes": 2, "emulated": True},
        "INT32": {"kind": "signed_fixed_point", "storage_bytes": 4, "emulated": True},
        "INT64": {"kind": "signed_fixed_point", "storage_bytes": 8, "emulated": True},
        "FP32_FP64RES": {"kind": "mixed_storage_plus_double_residual", "storage_bytes": 12, "emulated": True},
    }
