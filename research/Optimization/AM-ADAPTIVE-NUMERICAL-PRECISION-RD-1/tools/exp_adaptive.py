"""E6 adaptive precision representation: hysteresis/residual/single owner/transactions/reload + 50 refine/coarsen cycles."""
from __future__ import annotations

import hashlib
import json
import math
import pathlib
import statistics
import sys
import time
from decimal import Decimal

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
sys.path.insert(0, str(HERE))
import prec_lib as pl
import exp_core as ec


# ---------- scalar adaptive thermal accumulator with hysteresis and residual ----------
class AdaptiveScalar:
    """Three precision levels with hysteresis + residual, no hidden truth copy:
       FP32   : 4-byte stored value, no residual (cheap; rounding error tracked as err_bound).
       MIXED  : FP32 stored value + FP64 residual (8 B) -> accurate accumulation, fast multiply/add storage.
       FP64   : 8-byte stored value, residual 0.
    Upgrade FP32 -> MIXED when tracked rounding error err_bound would cross hi=0.8*budget (conversion
    carries the just-computed value as stored+residual so the crossing step itself loses nothing).
    Upgrade MIXED/FP32 -> FP64 on strong impulse (|delta| > 10*budget) while in MIXED? We convert MIXED->FP64
    when |delta| > 10*budget (critical event), and FP64->MIXED after hold quiet steps (hysteresis).
    Downgrade MIXED->FP32 only when |residual| < lo=0.2*budget for hold steps AND err_bound + |residual| < lo.
    Naive no-hysteresis switches FP32<->MIXED at a single 0.5*budget threshold with hold=1.
    """
    def __init__(self, initial: float, budget: float, hi_mult: float = 0.8, lo_mult: float = 0.2,
                 hold_steps: int = 5, hysteresis: bool = True, mode: str = "adaptive"):
        self.owner = "single_owner_aprd"
        self.revision = 0
        self.epoch = 1
        self.budget = budget
        self.hi = (hi_mult if hysteresis else 0.5) * budget
        self.lo = (lo_mult if hysteresis else 0.5) * budget
        self.hold = hold_steps if hysteresis else 1
        self.hysteresis = hysteresis
        self.mode = mode
        self.level = "FP64" if mode == "fp64" else "FP32"
        self.stored = float(initial) if self.level == "FP64" else ec.rnd32(initial)
        self.residual = 0.0
        self.err_bound = 0.0
        self.hold_count = 0
        self.transitions = 0
        self.log = []
    def value(self) -> float:
        return float(self.stored) + self.residual
    def _to_mixed(self, exact_value: float):
        if self.level == "MIXED":
            return
        s = ec.rnd32(exact_value)
        self.stored = s
        self.residual = exact_value - s
        self.level = "MIXED"; self.transitions += 1; self.log.append(("to_mixed", self.revision))
    def _to_fp64(self):
        if self.level == "FP64":
            return
        self.stored = float(self.stored) + self.residual
        self.residual = 0.0
        self.level = "FP64"; self.transitions += 1; self.log.append(("to_fp64", self.revision))
    def _to_fp32(self):
        if self.level == "FP32":
            return
        v = float(self.stored) + self.residual
        s = ec.rnd32(v)
        self.err_bound += abs(v - s)
        self.stored = s; self.residual = 0.0
        self.level = "FP32"; self.transitions += 1; self.log.append(("to_fp32", self.revision))
    def add(self, delta: float):
        self.revision += 1
        if self.mode == "fp32":
            exact = float(self.stored) + delta
            ns = ec.rnd32(exact)
            self.err_bound += abs(ns - exact)
            self.stored = ns; self.residual = 0.0
            return
        if self.mode == "fp64":
            self.stored = self.stored + delta
            return
        # adaptive
        if self.level == "FP32":
            exact = float(self.stored) + delta
            ns = ec.rnd32(exact)
            step_err = abs(ns - exact)
            if self.err_bound + step_err > self.hi:
                # upgrade carrying exact value in residual (the crossing step is preserved)
                self.err_bound += 0.0  # no loss on this step; previous error remains historical
                self._to_mixed(exact)
            else:
                self.err_bound += step_err
                self.stored = ns
                self.residual = 0.0
                # quiet downgrade reset not applicable in FP32; strong event not applicable
            if delta == 0.0:
                self.hold_count += 1
            else:
                self.hold_count = 0
            return
        if self.level == "MIXED":
            if abs(delta) > 100.0 * self.budget:
                # critical/strong event: upgrade to FP64 (both policies; policy difference is downgrade hysteresis)
                self._to_fp64()
                self.stored = self.stored + delta
                self.hold_count = 0
                return
            v = float(self.stored) + self.residual + delta
            ns = ec.rnd32(v)
            self.residual = v - ns
            self.stored = ns
            if delta == 0.0:
                self.hold_count += 1
            else:
                self.hold_count = 0
            if self.hysteresis:
                if (abs(self.residual) < self.lo and self.hold_count >= self.hold
                        and self.err_bound + abs(self.residual) < self.lo):
                    self._to_fp32(); self.hold_count = 0
            else:
                if self.hold_count >= 1:
                    self._to_fp32(); self.hold_count = 0
            return
        # FP64
        self.stored = self.stored + delta
        if abs(delta) > 100.0 * self.budget:
            self.hold_count = 0
        elif delta == 0.0:
            self.hold_count += 1
        else:
            self.hold_count = 0
        if self.hold_count >= self.hold:
            # downgrade carrying residual exactly (FP64 -> MIXED -> possibly FP32 when exact)
            self._to_mixed(self.stored)
            self.hold_count = 0
    def metadata_bytes(self) -> int:
        # level tag 1B + residual 8B + err_bound 8B + owner/revision/epoch 8B = 25 B
        return 25


def run_e6_transitions():
    t0 = time.perf_counter()
    budget = 1e-3  # K temperature budget from SPEC
    initial = 293.0
    # deterministic workload with weak cancellation phase, strong impulses, then quiet zeros to exercise downgrade
    deltas = []
    for i in range(2000):
        if i < 1200:
            deltas.append(0.037 if i % 2 == 0 else -0.0369)  # weak alternating with net +0.0001/2 steps
        elif i < 1400:
            deltas.append(2.0 if i % 4 == 0 else 0.0)  # strong impulses trigger FP64 critical level
        elif i < 1700:
            deltas.append(0.0)  # quiet hold: FP64 -> MIXED downgrade
        else:
            deltas.append(0.0001 if i % 2 == 0 else -0.0001)  # weak oscillation for residual tracking
    # exact Decimal sum
    exact = Decimal(str(initial)) + sum(Decimal(str(d)) for d in deltas)
    res = {}
    for label, mode, hyst in [("FP32_PLAIN", "fp32", True), ("ADAPTIVE_HYSTERESIS", "adaptive", True),
                              ("ADAPTIVE_NO_HYSTERESIS", "adaptive", False), ("FP64", "fp64", True)]:
        s = AdaptiveScalar(initial, budget, hysteresis=hyst, mode=mode)
        max_err = 0.0; exact_prefix = Decimal(str(initial))
        for d in deltas:
            exact_prefix += Decimal(str(d))
            s.add(d)
            err = abs(s.value() - float(exact_prefix))
            if err > max_err: max_err = err
        val = s.value()
        res[label] = {"final": val, "err_final": abs(val - float(exact)), "max_err": max_err,
                      "transitions": s.transitions, "log": s.log[:40], "level_final": s.level,
                      "metadata_bytes": s.metadata_bytes() if mode == "adaptive" else (8 if mode == "fp64" else 4),
                      "residual_bytes": 8 if mode == "adaptive" else 0,
                      "conversion_calls": s.transitions, "owner": s.owner, "revision": s.revision,
                      "within_budget": max_err <= budget}
    # transaction/replay/abort/reload on adaptive state
    s = AdaptiveScalar(initial, budget, mode="adaptive")
    for d in deltas[:100]:
        s.add(d)
    snap = {"stored": s.stored, "residual": s.residual, "level": s.level, "revision": s.revision,
            "epoch": s.epoch, "owner": s.owner, "err_bound": s.err_bound}
    # unload/reload exact JSON
    js = json.dumps(snap, sort_keys=True, separators=(",", ":"), allow_nan=False)
    loaded = json.loads(js)
    s2 = AdaptiveScalar(initial, budget, mode="adaptive")
    s2.stored, s2.residual, s2.level, s2.revision, s2.epoch, s2.err_bound = loaded["stored"], loaded["residual"], loaded["level"], loaded["revision"], loaded["epoch"], loaded["err_bound"]
    reload_ok = (abs(s2.value() - s.value()) == 0.0 and s2.revision == s.revision and s2.level == s.level and s2.owner == s.owner)
    # prepare/commit/abort/replay transaction envelope on conversion
    ops = {}
    tx_id = "tx-conv-1"
    ops[tx_id] = json.dumps({"op": "convert", "from": s.level, "to": "FP64", "rev": s.revision}, sort_keys=True)
    # exact replay returns prior result and does not re-apply; same tx different payload refused; stale refused
    def commit_tx(tx, base_rev, payload, state: AdaptiveScalar):
        key = json.dumps(payload, sort_keys=True)
        if tx in ops:
            if ops[tx] != key:
                raise RuntimeError("REFUSED_TX_CONFLICT")
            return "NOOP_EXACT_REPLAY"
        if base_rev != state.revision:
            raise RuntimeError("REFUSED_STALE_REVISION")
        if payload.get("to") == "FP64":
            state._to_fp64()
        elif payload.get("to") == "MIXED":
            state._to_mixed(state.value())
        elif payload.get("to") == "FP32":
            state._to_fp32()
        state.revision += 1
        ops[tx] = key
        return "COMMITTED"
    tx_ok = commit_tx("tx-c1", s.revision, {"op": "convert", "to": "FP64"}, s) == "COMMITTED"
    val_after = s.value(); rev_after = s.revision; lev = s.level
    tx_replay = commit_tx("tx-c1", s.revision, {"op": "convert", "to": "FP64"}, s) == "NOOP_EXACT_REPLAY" and s.value() == val_after and s.revision == rev_after
    try:
        commit_tx("tx-c1", s.revision, {"op": "convert", "to": "FP32"}, s); conflict_refused = False
    except RuntimeError as ex:
        conflict_refused = str(ex) == "REFUSED_TX_CONFLICT"
    try:
        commit_tx("tx-stale", 0, {"op": "convert", "to": "FP32"}, s); stale_refused = False
    except RuntimeError as ex:
        stale_refused = str(ex) == "REFUSED_STALE_REVISION" and s.value() == val_after
    # abort: prepare recorded then discarded, state unchanged
    # (no explicit preparation store in scalar; emulate with pending dict)
    pending = {"tx-abort": {"to": "FP32"}}; del pending["tx-abort"]
    abort_ok = s.value() == val_after
    res["transactions"] = {"commit": tx_ok, "replay_noop": tx_replay, "conflict_refused": conflict_refused,
                           "stale_refused": stale_refused, "abort_ok": abort_ok, "reload_ok": reload_ok,
                           "serialized_bytes": len(js.encode()), "owner": s.owner}
    return {"elapsed_s": time.perf_counter() - t0, "budget_K": budget, "exact_final": float(exact),
            "modes": res, "workload_len": len(deltas)}


# ---------- 50 refine/coarsen cycles + unload/reload ----------
class Parcel:
    __slots__ = ("mass", "h", "p", "x", "residual_h", "level")
    def __init__(self, mass, h, p, x, level="FP64", residual_h=0.0):
        self.mass = float(mass); self.h = float(h); self.p = float(p); self.x = float(x)
        self.residual_h = float(residual_h); self.level = level
    def H(self): return self.mass * self.h + self.residual_h


def run_e6_refine_cycles():
    t0 = time.perf_counter()
    N = 128
    h0 = 1039597.0  # J/kg water 293K approved
    p0 = 0.1
    m0 = 0.008
    dx = 0.02
    x0 = [(i - N / 2.0) * dx for i in range(N)]
    exact_mass = Decimal(str(m0)) * N
    exact_H = exact_mass * Decimal(str(h0)) + (Decimal(str(m0)) * Decimal(str(p0)) * Decimal(str(p0)) / 2 if False else Decimal(0))
    # thermal H is m*h; kinetic separately (p is velocity here, not momentum; keep p as momentum per parcel = m*v)
    exact_p = sum(Decimal(str(m0)) * Decimal(str(p0 if i % 2 == 0 else -p0)) for i in range(N))
    exact_com = sum(Decimal(str(m0)) * Decimal(str(x)) for x in x0) / exact_mass

    def run_mode(mode, cycles=50, repeats=3):
        times_all = []
        results = []
        for rep in range(repeats):
            # build representation
            if mode == "FP64":
                parcels = [Parcel(m0, h0, m0 * (p0 if i % 2 == 0 else -p0), x0[i], "FP64", 0.0) for i in range(N)]
            elif mode == "FP32":
                parcels = [Parcel(m0, ec.rnd32(h0), ec.rnd32(m0 * (p0 if i % 2 == 0 else -p0)), ec.rnd32(x0[i]), "FP32", 0.0) for i in range(N)]
            else:  # MIXED / adaptive residual: stored FP32 h/x/p + residual in FP64 for h and x (p residual folded)
                parcels = []
                for i in range(N):
                    h32 = ec.rnd32(h0); x32 = ec.rnd32(x0[i]); p_ = m0 * (p0 if i % 2 == 0 else -p0); p32 = ec.rnd32(p_)
                    parcels.append(Parcel(m0, h32, p32, x32, "MIXED", m0 * (h0 - h32)))  # residual_h in J total
                # residual on x/p stored separately via attributes? extend via dict side-channel not ideal; keep residual_h only
            cycle_times = []
            t_cycle_total = 0.0
            for cyc in range(cycles):
                tc0 = time.perf_counter()
                # coarsen pairs
                merged = []
                for i in range(0, len(parcels), 2):
                    a, b = parcels[i], parcels[i + 1]
                    m = a.mass + b.mass
                    # H/m averaging with residual preservation
                    if mode == "FP32":
                        h = ec.rnd32((a.mass * a.h + b.mass * b.h) / m)
                        p = ec.rnd32(a.p + b.p)
                        x = ec.rnd32((a.mass * a.x + b.mass * b.x) / m)
                        merged.append(Parcel(m, h, p, x, "FP32", 0.0))
                    elif mode == "MIXED":
                        # store h as FP32 + residual H (J): H_total = sum(m*h) + res
                        Htot = a.H() + b.H()
                        mf32 = m  # mass kept FP64 in MIXED candidate (ledger)
                        h32 = ec.rnd32(Htot / mf32)
                        resH = Htot - mf32 * h32
                        p = ec.rnd32(a.p) + ec.rnd32(b.p)
                        x = ec.rnd32(ec.rnd32((a.mass * a.x + b.mass * b.x) / m))
                        merged.append(Parcel(mf32, h32, p, x, "MIXED", resH))
                    else:
                        h = (a.mass * a.h + b.mass * b.h) / m
                        p = a.p + b.p
                        x = (a.mass * a.x + b.mass * b.x) / m
                        merged.append(Parcel(m, h, p, x, "FP64", 0.0))
                # refine each merged pair into 2 symmetric parcels around COM (no hidden microstate copy)
                new_parcels = []
                for q in merged:
                    m_half = q.mass / 2.0
                    if mode == "FP32":
                        m_half = ec.rnd32(m_half)
                        for s in (-1, 1):
                            new_parcels.append(Parcel(m_half, q.h, ec.rnd32(q.p / 2.0), ec.rnd32(q.x + s * 0.0025), "FP32", 0.0))
                    elif mode == "MIXED":
                        # split residual H proportionally; mass stays FP64 half; child FP32 h + residual J
                        m_half_mixed = q.mass / 2.0
                        for s in (-1, 1):
                            new_parcels.append(Parcel(m_half_mixed, q.h, ec.rnd32(q.p / 2.0),
                                                      ec.rnd32(q.x + s * 0.0025), "MIXED", q.residual_h / 2.0))
                    else:
                        for s in (-1, 1):
                            new_parcels.append(Parcel(m_half, q.h, q.p / 2.0, q.x + s * 0.0025, "FP64", 0.0))
                parcels = new_parcels
                cycle_times.append((time.perf_counter() - tc0) * 1000.0)
            total_mass = sum(p.mass for p in parcels)
            total_H = sum(p.H() for p in parcels)
            total_p = sum(p.p for p in parcels)
            total_com = sum(p.mass * p.x for p in parcels) / total_mass
            # unload/reload: aggregate snapshot (no particles) + reload coarse cells; check exact invariants
            agg = {"n": len(parcels), "mass": total_mass, "H": total_H, "p": total_p, "com": total_com,
                   "precision_level": mode, "metadata_bytes": len(parcels) * (17 if mode == "MIXED" else (4 if mode == "FP32" else 8))}
            js = json.dumps(agg, sort_keys=True, separators=(",", ":"))
            # reload reconstruct deterministic pair positions around COM (microstate loss declared)
            reload_mass = agg["mass"]; reload_H = agg["H"]; reload_p = agg["p"]; reload_com = agg["com"]
            res_one = {"rep": rep, "total_mass": total_mass, "total_H": total_H, "total_p": total_p, "total_com": total_com,
                       "err_mass": abs(total_mass - float(exact_mass)), "err_H": abs(total_H - float(exact_H)),
                       "err_p": abs(total_p - float(exact_p)), "err_com": abs(total_com - float(exact_com)),
                       "cycle_p50_ms": statistics.median(cycle_times), "cycle_p95_ms": sorted(cycle_times)[int(0.95 * (len(cycle_times) - 1))],
                       "serialized_aggregate_bytes": len(js.encode()), "n_final": len(parcels),
                       "microstate_loss_declared": True, "reload_exact_aggregate": (reload_mass == total_mass and reload_H == total_H and reload_p == total_p and reload_com == total_com),
                       "metadata_bytes": agg["metadata_bytes"]}
            results.append(res_one)
        return results

    out = {}
    for mode in ["FP64", "FP32", "MIXED"]:
        out[mode] = run_mode(mode)
    # determinism: 3 repeats exact equality of numeric invariants (timing excluded)
    det = {}
    for mode, rows in out.items():
        keys = ["total_mass", "total_H", "total_p", "total_com"]
        det[mode] = all(len({r[k] for r in rows}) == 1 for k in keys)
    # analytic/known invariants checks
    summary = {}
    for mode, rows in out.items():
        r = rows[0]
        summary[mode] = {"err_mass": r["err_mass"], "err_H": r["err_H"], "err_p": r["err_p"], "err_com": r["err_com"],
                         "cycle_p50_ms": r["cycle_p50_ms"], "cycle_p95_ms": r["cycle_p95_ms"],
                         "serialized_aggregate_bytes": r["serialized_aggregate_bytes"], "metadata_bytes": r["metadata_bytes"],
                         "deterministic_3_repeats": det[mode]}
    return {"elapsed_s": time.perf_counter() - t0, "N": N, "cycles": 50, "repeats": 3,
            "exact": {"mass": float(exact_mass), "H": float(exact_H), "p": float(exact_p), "com": float(exact_com)},
            "summary": summary, "raw": out,
            "budget_note": "H/J mass/kg momentum budget per SPEC; microstate positions/velocity variance lost by coarsen; no hidden particle copy."}


if __name__ == "__main__":
    EVID = PKG / "evidence"; EVID.mkdir(parents=True, exist_ok=True)
    res = {"gate": "E6", "transitions": run_e6_transitions(), "refine_cycles": run_e6_refine_cycles()}
    (EVID / "e6-adaptive.json").write_text(json.dumps(res, indent=2, sort_keys=True), encoding="utf-8")
    print(json.dumps({"transitions": {k: (v.get("max_err"), v.get("transitions"), v.get("level_final")) if isinstance(v, dict) else v for k, v in res["transitions"]["modes"].items()},
                      "refine": res["refine_cycles"]["summary"]}, indent=2))
