"""Acceptance, independent analytic oracle, seeded differential and benchmark suite
for SPF-ELECTROSTATIC-REFERENCE-1. No UE/Game/SAR access.
"""
from __future__ import annotations

import hashlib
import json
import math
import random
import statistics
import subprocess
import sys
import time
import tracemalloc
from pathlib import Path
from typing import Any

from .electrostatics import (
    DEFAULT_MAX_SOURCES,
    DEFAULT_NEAR_FIELD_RADIUS_M,
    EPSILON0_F_PER_M,
    ElectrostaticModel,
    coulomb_constant,
    electric_field_at,
    force_on_source,
    forces_and_pair_energy,
    pair_energy,
    pair_energy_analytic,
    potential_at,
    potential_energy_of_charge,
    validate_sources,
    work_by_field_isolated_pair,
    work_by_field_on_test_charge,
)
from .paths import CORE_BIN_DIR, SPF_ROOT

SPEC_PATH = SPF_ROOT / "Data" / "Reference" / "spf_electrostatic_reference_spec.json"
SEED = 20261220
DRIVER_NAME = "spf-electrostatics-driver.exe" if sys.platform == "win32" else "spf-electrostatics-driver"


def _tol_eq(actual: float, expected: float, abs_tol: float = 1e-11, rel_tol: float = 1e-9) -> bool:
    return abs(actual - expected) <= abs_tol + rel_tol * max(1.0, abs(expected))


def _err_to_tol(actual: float, expected: float, abs_tol: float = 1e-11, rel_tol: float = 1e-9) -> float:
    tol = abs_tol + rel_tol * max(1.0, abs(expected))
    return abs(actual - expected) / tol if tol > 0 else 0.0


def _norm(v: list[float]) -> float:
    return math.sqrt(sum(x * x for x in v))


def _sub(a: list[float], b: list[float]) -> list[float]:
    return [a[i] - b[i] for i in range(3)]


def _rot_z(v: list[float], ang: float) -> list[float]:
    c, s = math.cos(ang), math.sin(ang)
    return [c * v[0] - s * v[1], s * v[0] + c * v[1], v[2]]


def _rotate_sources(sources: list[dict[str, Any]], ang: float, shift: list[float]) -> list[dict[str, Any]]:
    out = []
    for s in sources:
        p = _rot_z(s["position_m"], ang)
        out.append({"id": s["id"], "charge_C": s["charge_C"],
                    "position_m": [p[0] + shift[0], p[1] + shift[1], p[2] + shift[2]]})
    return out


def _driver_path() -> Path:
    return CORE_BIN_DIR / DRIVER_NAME


def _run_driver(lines: list[str]) -> list[dict[str, Any]]:
    driver = _driver_path()
    if not driver.is_file():
        raise FileNotFoundError(f"native driver not found: {driver}; run Tools/build_core.ps1")
    proc = subprocess.run(
        [str(driver)], input="\n".join(lines) + "\n", capture_output=True, text=True,
        encoding="utf-8", errors="replace", timeout=120, check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"electrostatics driver failed rc={proc.returncode}: {proc.stderr[:500]}")
    out = [json.loads(ln) for ln in proc.stdout.splitlines() if ln.strip()]
    if len(out) != len(lines):
        raise RuntimeError(f"driver returned {len(out)} lines for {len(lines)} inputs")
    return out


def _tokens_for_sources(sources: list[dict[str, Any]]) -> list[str]:
    toks = [str(len(sources))]
    for s in sources:
        p = s["position_m"]
        toks += [repr(float(p[0])), repr(float(p[1])), repr(float(p[2])), repr(float(s["charge_C"]))]
    return toks


def generate_seeded_corpus() -> list[dict[str, Any]]:
    rng = random.Random(SEED)
    cases: list[dict[str, Any]] = []
    for idx in range(40):
        cid = f"es_seed_{idx:02d}"
        if idx < 34:
            n = rng.randint(1, 5)
            pts: list[list[float]] = []
            while len(pts) < n:
                p = [rng.uniform(-4.0, 4.0) for _ in range(3)]
                if all(_norm(_sub(p, q)) > 0.15 for q in pts):
                    pts.append(p)
            sources = []
            for k, p in enumerate(pts):
                q = rng.choice([-1.0, 1.0]) * (10.0 ** rng.uniform(-4.0, 1.0))
                if rng.random() < 0.05:
                    q = 0.0
                sources.append({"id": f"p{k}", "charge_C": q, "position_m": p})
            eps = rng.choice([1.0, 2.5, 10.0])
            mode = ("potential_field", "forces_energy", "work")[idx % 3]
            query = [rng.uniform(-3.0, 3.0) for _ in range(3)]
            # Ensure query is not in near-field of any source.
            while any(_norm(_sub(query, s["position_m"])) <= DEFAULT_NEAR_FIELD_RADIUS_M * 10 for s in sources):
                query = [rng.uniform(-3.0, 3.0) for _ in range(3)]
            start = [rng.uniform(-3.0, 3.0) for _ in range(3)]
            end = [rng.uniform(-3.0, 3.0) for _ in range(3)]
            while any(_norm(_sub(start, s["position_m"])) <= DEFAULT_NEAR_FIELD_RADIUS_M * 10 for s in sources):
                start = [rng.uniform(-3.0, 3.0) for _ in range(3)]
            while any(_norm(_sub(end, s["position_m"])) <= DEFAULT_NEAR_FIELD_RADIUS_M * 10 for s in sources):
                end = [rng.uniform(-3.0, 3.0) for _ in range(3)]
            cases.append({
                "case_id": cid, "kind": "valid", "mode": mode, "epsilon_r": eps,
                "near_field_radius_m": DEFAULT_NEAR_FIELD_RADIUS_M, "sources": sources,
                "query_m": query, "test_charge_C": rng.choice([-1.0, 1.0]) * 10.0 ** rng.uniform(-3.0, 0.5),
                "start_m": start, "end_m": end,
            })
        else:
            base_sources = [
                {"id": "a", "charge_C": 1.0, "position_m": [0.0, 0.0, 0.0]},
                {"id": "b", "charge_C": -1.0, "position_m": [1.0, 0.0, 0.0]},
            ]
            if idx < 37:
                sep = 5.0e-7
                sources = [
                    {"id": "a", "charge_C": 1.0, "position_m": [0.0, 0.0, 0.0]},
                    {"id": "b", "charge_C": -1.0, "position_m": [sep, 0.0, 0.0]},
                ]
                cases.append({
                    "case_id": cid, "kind": "refusal_refused_near_field_or_coincident",
                    "mode": "potential_field", "epsilon_r": 1.0,
                    "near_field_radius_m": DEFAULT_NEAR_FIELD_RADIUS_M, "sources": sources,
                    "query_m": [2.0, 0.0, 0.0], "expected_status": "REFUSED_NEAR_FIELD_OR_COINCIDENT",
                })
            elif idx < 39:
                query = [5.0e-7, 0.0, 0.0] if idx == 37 else [0.0, 0.0, 0.0]
                cases.append({
                    "case_id": cid, "kind": "refusal_query_near_source",
                    "mode": "potential_field", "epsilon_r": 2.5,
                    "near_field_radius_m": DEFAULT_NEAR_FIELD_RADIUS_M, "sources": base_sources,
                    "query_m": query, "expected_status": "REFUSED_NEAR_FIELD_OR_COINCIDENT",
                })
            else:
                cases.append({
                    "case_id": cid, "kind": "refusal_invalid_epsilon",
                    "mode": "forces_energy", "epsilon_r": 0.0 if idx == 39 else -1.0,
                    "near_field_radius_m": DEFAULT_NEAR_FIELD_RADIUS_M, "sources": base_sources,
                    "query_m": [2.0, 0.0, 0.0], "expected_status": "REFUSED_INVALID_EPSILON_R",
                })
    return cases


def _case_command_lines(case: dict[str, Any]) -> list[str]:
    eps = case["epsilon_r"]
    near = case["near_field_radius_m"]
    sources = case["sources"]
    q = case["query_m"]
    if case["mode"] == "potential_field":
        return [
            "potential " + " ".join([repr(eps), repr(near), *[repr(float(x)) for x in q], *_tokens_for_sources(sources)]),
            "field " + " ".join([repr(eps), repr(near), *[repr(float(x)) for x in q], *_tokens_for_sources(sources)]),
        ]
    if case["mode"] == "forces_energy":
        toks = _tokens_for_sources(sources)
        return [
            "net_force " + " ".join([repr(eps), repr(near), *toks]),
            "pair_energy " + " ".join([repr(eps), repr(near), *toks]),
        ]
    return [
        "work " + " ".join([
            repr(eps), repr(near), repr(case["test_charge_C"]),
            *[repr(float(x)) for x in case["start_m"]],
            *[repr(float(x)) for x in case["end_m"]],
            *_tokens_for_sources(sources),
        ]),
    ]


def _run_diff(cases: list[dict[str, Any]]) -> dict[str, Any]:
    lines: list[str] = []
    slices: list[tuple[int, int, dict[str, Any]]] = []
    for case in cases:
        case_lines = _case_command_lines(case)
        start = len(lines)
        lines.extend(case_lines)
        slices.append((start, start + len(case_lines), case))
    replies = _run_driver(lines)
    mismatch = 0
    checks = 0
    worst_ratio = 0.0
    worst_case = None
    refusal_matches = 0
    refusal_total = 0
    for start, end, case in slices:
        part = replies[start:end]
        sources = case["sources"]
        eps = case["epsilon_r"]
        near = case["near_field_radius_m"]
        if case["kind"] != "valid":
            refusal_total += 1
            expected_status = case["expected_status"]
            if case["mode"] == "potential_field":
                py = potential_at(sources, case["query_m"], epsilon_r=eps, near_field_radius_m=near)
            elif case["mode"] == "forces_energy":
                py = forces_and_pair_energy(sources, epsilon_r=eps, near_field_radius_m=near)
            else:
                py = work_by_field_on_test_charge(
                    sources, case["test_charge_C"], case["start_m"], case["end_m"],
                    epsilon_r=eps, near_field_radius_m=near,
                )
            ok = py["status"] == expected_status and all(r["status"] == expected_status for r in part)
            if ok:
                refusal_matches += 1
            else:
                mismatch += 1
            continue
        if case["mode"] == "potential_field":
            py_phi = potential_at(sources, case["query_m"], epsilon_r=eps, near_field_radius_m=near)
            py_e = electric_field_at(sources, case["query_m"], epsilon_r=eps, near_field_radius_m=near)
            cpp_phi, cpp_e = part
            checks += 1
            r = _err_to_tol(cpp_phi.get("value"), py_phi["value_V"])
            if r > worst_ratio:
                worst_ratio, worst_case = r, case["case_id"] + ":potential"
            if r > 1.0:
                mismatch += 1
            for k in range(3):
                checks += 1
                r = _err_to_tol(cpp_e["value"][k], py_e["value_V_per_m"][k])
                if r > worst_ratio:
                    worst_ratio, worst_case = r, case["case_id"] + f":field[{k}]"
                if r > 1.0:
                    mismatch += 1
        elif case["mode"] == "forces_energy":
            py = forces_and_pair_energy(sources, epsilon_r=eps, near_field_radius_m=near)
            cpp_f, cpp_u = part
            # Driver source order == case order; Python output sorted by id. Cases use p0..p(n-1)
            # so lexicographic ordering equals numeric order except p10+ is never reached (n<=5).
            order = [s["id"] for s in sources]
            for idx, sid in enumerate(order):
                exp_f = py["net_force_per_source_N"][sid]
                for k in range(3):
                    checks += 1
                    r = _err_to_tol(cpp_f["value"][idx][k], exp_f[k])
                    if r > worst_ratio:
                        worst_ratio, worst_case = r, case["case_id"] + f":force[{idx}][{k}]"
                    if r > 1.0:
                        mismatch += 1
            checks += 1
            r = _err_to_tol(cpp_u["value"], py["total_potential_energy_J"])
            if r > worst_ratio:
                worst_ratio, worst_case = r, case["case_id"] + ":energy"
            if r > 1.0:
                mismatch += 1
        else:
            py = work_by_field_on_test_charge(
                sources, case["test_charge_C"], case["start_m"], case["end_m"],
                epsilon_r=eps, near_field_radius_m=near,
            )
            cpp_w = part[0]
            checks += 2
            r = _err_to_tol(cpp_w["value"], py["work_by_field_J"])
            if r > worst_ratio:
                worst_ratio, worst_case = r, case["case_id"] + ":work_field"
            if r > 1.0:
                mismatch += 1
            r2 = _err_to_tol(cpp_w["work_external_J"], py["work_by_external_agent_J"])
            if r2 > worst_ratio:
                worst_ratio, worst_case = r2, case["case_id"] + ":work_external"
            if r2 > 1.0:
                mismatch += 1
    # Deterministic repeat: Python semantic exact and driver bitwise text repeat.
    repeat_py = []
    for case in cases:
        if case["kind"] != "valid":
            continue
        if case["mode"] == "potential_field":
            r = potential_at(case["sources"], case["query_m"], epsilon_r=case["epsilon_r"])
            repeat_py.append((r["status"], r.get("value_V")))
        elif case["mode"] == "forces_energy":
            r = forces_and_pair_energy(case["sources"], epsilon_r=case["epsilon_r"])
            repeat_py.append((r["status"], r.get("total_potential_energy_J")))
        else:
            r = work_by_field_on_test_charge(
                case["sources"], case["test_charge_C"], case["start_m"], case["end_m"], epsilon_r=case["epsilon_r"]
            )
            repeat_py.append((r["status"], r.get("work_by_field_J")))
    first_again = []
    for case in cases:
        if case["kind"] != "valid":
            continue
        if case["mode"] == "potential_field":
            r = potential_at(case["sources"], case["query_m"], epsilon_r=case["epsilon_r"])
            first_again.append((r["status"], r.get("value_V")))
        elif case["mode"] == "forces_energy":
            r = forces_and_pair_energy(case["sources"], epsilon_r=case["epsilon_r"])
            first_again.append((r["status"], r.get("total_potential_energy_J")))
        else:
            r = work_by_field_on_test_charge(
                case["sources"], case["test_charge_C"], case["start_m"], case["end_m"], epsilon_r=case["epsilon_r"]
            )
            first_again.append((r["status"], r.get("work_by_field_J")))
    replies_repeat = _run_driver(lines)
    return {
        "case_count": len(cases),
        "valid_cases": sum(1 for c in cases if c["kind"] == "valid"),
        "refusal_cases": refusal_total,
        "numeric_checks": checks,
        "refusal_matches": refusal_matches,
        "mismatch_count": mismatch,
        "max_error_to_tolerance_ratio": worst_ratio,
        "worst_check": worst_case,
        "python_repeat_semantic_exact": repeat_py == first_again,
        "cpp_driver_repeat_bitwise_text": replies == replies_repeat,
        "status": "PASS" if mismatch == 0 and refusal_total == refusal_matches else "FAIL",
    }


def _analytic_checks() -> dict[str, Any]:
    checks: dict[str, bool] = {}
    details: dict[str, Any] = {}
    k0 = coulomb_constant(1.0)
    pair = [
        {"id": "a", "charge_C": 1.0, "position_m": [0.0, 0.0, 0.0]},
        {"id": "b", "charge_C": -1.0, "position_m": [1.0, 0.0, 0.0]},
    ]
    fr = forces_and_pair_energy(pair)
    checks["A1_opposite_same_zero"] = bool(
        fr["ok"] and _tol_eq(-fr["total_potential_energy_J"], k0, 1e-3)
        and _tol_eq(fr["net_force_per_source_N"]["a"][0], k0, 1e-3)
        and _tol_eq(fr["net_force_per_source_N"]["b"][0], -k0, 1e-3)
        and abs(fr["net_force_per_source_N"]["a"][1]) <= 1e-6
    )
    same = [
        {"id": "a", "charge_C": 1.0, "position_m": [0.0, 0.0, 0.0]},
        {"id": "b", "charge_C": 1.0, "position_m": [1.0, 0.0, 0.0]},
    ]
    frs = forces_and_pair_energy(same)
    checks["A1_same_charge"] = bool(
        frs["ok"] and _tol_eq(frs["total_potential_energy_J"], k0, 1e-3)
        and frs["net_force_per_source_N"]["a"][0] < 0.0
    )
    zero = [
        {"id": "a", "charge_C": 0.0, "position_m": [0.0, 0.0, 0.0]},
        {"id": "b", "charge_C": 1.0, "position_m": [1.0, 0.0, 0.0]},
    ]
    frz = forces_and_pair_energy(zero)
    checks["zero_charge"] = bool(
        frz["ok"] and abs(frz["total_potential_energy_J"]) <= 1e-12
        and all(abs(x) <= 1e-12 for x in frz["net_force_per_source_N"]["b"])
    )

    # Inverse-square scaling and charge scaling.
    f1 = forces_and_pair_energy(same)["net_force_per_source_N"]["a"][0]
    same2 = [{"id": "a", "charge_C": 1.0, "position_m": [0, 0, 0]},
             {"id": "b", "charge_C": 1.0, "position_m": [2.0, 0, 0]}]
    same4 = [{"id": "a", "charge_C": 1.0, "position_m": [0, 0, 0]},
             {"id": "b", "charge_C": 1.0, "position_m": [4.0, 0, 0]}]
    f2 = forces_and_pair_energy(same2)["net_force_per_source_N"]["a"][0]
    f4 = forces_and_pair_energy(same4)["net_force_per_source_N"]["a"][0]
    checks["A2_inverse_square"] = bool(
        _tol_eq(f1 / f2, 4.0, 1e-12) and _tol_eq(f1 / f4, 16.0, 1e-12)
    )
    qscale = [{"id": "a", "charge_C": 2.0, "position_m": [0, 0, 0]},
              {"id": "b", "charge_C": 3.0, "position_m": [1.0, 0, 0]}]
    checks["charge_product_scaling"] = _tol_eq(
        forces_and_pair_energy(qscale)["net_force_per_source_N"]["a"][0], -6.0 * k0, 1e-3
    )
    details["coulomb_constant_vacuum_N_m2_per_C2"] = k0

    # Potential gradient and force-energy finite difference.
    gen = [
        {"id": "a", "charge_C": 2.0e-3, "position_m": [0.2, -0.3, 0.4]},
        {"id": "b", "charge_C": -1.5e-3, "position_m": [1.1, 0.5, -0.2]},
        {"id": "c", "charge_C": 0.7e-3, "position_m": [-0.4, 0.8, 0.9]},
    ]
    qpt = [0.3, 1.2, -0.6]
    step = 1.0e-5
    e_exact = electric_field_at(gen, qpt)["value_V_per_m"]
    grad = []
    for axis in range(3):
        plus = list(qpt); minus = list(qpt)
        plus[axis] += step; minus[axis] -= step
        grad.append((potential_at(gen, plus)["value_V"] - potential_at(gen, minus)["value_V"]) / (2 * step))
    checks["A3_field_minus_gradient"] = all(
        _tol_eq(e_exact[i], -grad[i], abs_tol=1e-7, rel_tol=1e-4) for i in range(3)
    )
    # Force vs gradient of pair energy: move charge "a" slightly.
    u0 = pair_energy(gen)["total_potential_energy_J"]
    fa = force_on_source(gen, "a")["force_N"]
    fd_force = []
    for axis in range(3):
        moved = json.loads(json.dumps(gen))
        moved[0]["position_m"][axis] += step
        uplus = pair_energy(moved)["total_potential_energy_J"]
        moved[0]["position_m"][axis] -= 2 * step
        uminus = pair_energy(moved)["total_potential_energy_J"]
        fd_force.append(-(uplus - uminus) / (2 * step))
    checks["A3_force_minus_grad_energy"] = all(
        _tol_eq(fa[i], fd_force[i], abs_tol=1e-4, rel_tol=1e-4) for i in range(3)
    )
    # Work path: straight line; check against potential difference and numeric trapezoid.
    start = [0.3, -1.0, 0.2]
    end = [1.4, 0.7, -0.5]
    qtest = 1.0e-3
    wres = work_by_field_on_test_charge(gen, qtest, start, end)
    analytic_phi_start = sum(
        coulomb_constant() * s["charge_C"] / _norm(_sub(start, s["position_m"])) for s in gen
    )
    analytic_phi_end = sum(
        coulomb_constant() * s["charge_C"] / _norm(_sub(end, s["position_m"])) for s in gen
    )
    checks["A3_work_equals_q_delta_phi"] = bool(
        wres["ok"]
        and _tol_eq(wres["work_by_field_J"], qtest * (analytic_phi_start - analytic_phi_end), abs_tol=1e-12, rel_tol=1e-9)
        and _tol_eq(wres["work_by_external_agent_J"], -wres["work_by_field_J"], abs_tol=1e-12)
        and wres["energy_accounting"]["closed_system"] is False
    )
    # Direct numerical line integral of E along path.
    nseg = 400
    path = [[start[i] + (end[i] - start[i]) * (t / nseg) for i in range(3)] for t in range(nseg + 1)]
    work_num = 0.0
    for t in range(nseg):
        mid = [(path[t][i] + path[t + 1][i]) * 0.5 for i in range(3)]
        e_mid = electric_field_at(gen, mid)["value_V_per_m"]
        dl = [path[t + 1][i] - path[t][i] for i in range(3)]
        work_num += qtest * sum(e_mid[i] * dl[i] for i in range(3))
    checks["A3_work_line_integral"] = _tol_eq(work_num, wres["work_by_field_J"], abs_tol=1e-12, rel_tol=1e-4)
    details["work_line_integral_J"] = work_num

    # Permutation and rigid transform covariance.
    perm = [gen[2], gen[0], gen[1]]
    checks["A4_permutation_invariance"] = bool(
        _tol_eq(potential_at(perm, qpt)["value_V"], potential_at(gen, qpt)["value_V"])
        and _tol_eq(electric_field_at(perm, qpt)["value_V_per_m"][0], e_exact[0])
        and _tol_eq(pair_energy(perm)["total_potential_energy_J"], u0)
    )
    ang = 0.73
    shift = [2.5, -1.2, 0.8]
    rot_gen = _rotate_sources(gen, ang, shift)
    qpt_r = _rot_z(qpt, ang)
    qpt_r = [qpt_r[i] + shift[i] for i in range(3)]
    e_rot = electric_field_at(rot_gen, qpt_r)["value_V_per_m"]
    e_exp = _rot_z(e_exact, ang)
    f_rot = force_on_source(rot_gen, "a")["force_N"]
    f_exp = _rot_z(fa, ang)
    checks["A4_rigid_transform_covariance"] = bool(
        _tol_eq(potential_at(rot_gen, qpt_r)["value_V"], potential_at(gen, qpt)["value_V"])
        and all(_tol_eq(e_rot[i], e_exp[i], abs_tol=1e-9, rel_tol=1e-9) for i in range(3))
        and all(_tol_eq(f_rot[i], f_exp[i], abs_tol=1e-12, rel_tol=1e-9) for i in range(3))
        and _tol_eq(pair_energy(rot_gen)["total_potential_energy_J"], u0)
    )

    # Coincidence/near-field refusal, not clipped.
    coinc = [{"id": "a", "charge_C": 1.0, "position_m": [0, 0, 0]},
             {"id": "b", "charge_C": 1.0, "position_m": [0, 0, 0]}]
    r_coinc = pair_energy(coinc)
    r_near = potential_at(pair, [1.0 + 5e-7, 0, 0])
    r_src = potential_at(pair, [0.0, 0.0, 0.0])
    r_cfg = potential_at(
        [{"id": "a", "charge_C": 1.0, "position_m": [0, 0, 0]}], [5e-4, 0, 0],
        near_field_radius_m=1e-3,
    )
    r_ok = potential_at(
        [{"id": "a", "charge_C": 1.0, "position_m": [0, 0, 0]}], [2e-3, 0, 0],
        near_field_radius_m=1e-3,
    )
    checks["A5_coincidence_nearfield_refusal"] = bool(
        r_coinc["status"] == "REFUSED_NEAR_FIELD_OR_COINCIDENT"
        and r_near["status"] == "REFUSED_NEAR_FIELD_OR_COINCIDENT"
        and r_src["status"] == "REFUSED_NEAR_FIELD_OR_COINCIDENT"
        and r_cfg["status"] == "REFUSED_NEAR_FIELD_OR_COINCIDENT"
        and r_ok["status"] == "OK"
        and "value_V" not in r_near and "value_V" not in r_src and "value_V" not in r_cfg
    )

    # Dielectric scaling.
    scales = []
    base_u = pair_energy(gen, epsilon_r=1.0)["total_potential_energy_J"]
    base_e = electric_field_at(gen, qpt, epsilon_r=1.0)["value_V_per_m"]
    base_f = force_on_source(gen, "a", epsilon_r=1.0)["force_N"]
    for eps in (2.5, 10.0):
        scales.append(
            _tol_eq(pair_energy(gen, epsilon_r=eps)["total_potential_energy_J"], base_u / eps)
            and all(_tol_eq(electric_field_at(gen, qpt, epsilon_r=eps)["value_V_per_m"][i], base_e[i] / eps) for i in range(3))
            and all(_tol_eq(force_on_source(gen, "a", epsilon_r=eps)["force_N"][i], base_f[i] / eps) for i in range(3))
        )
    checks["A6_dielectric_scaling"] = all(scales) and all(
        potential_at(gen, qpt, epsilon_r=e)["status"] == "REFUSED_INVALID_EPSILON_R"
        for e in (0.0, -1.0)
    )

    # Cancellation, symmetry, action-reaction.
    tri = [
        {"id": "a", "charge_C": 1.0, "position_m": [1.0, 0.0, 0.0]},
        {"id": "b", "charge_C": 1.0, "position_m": [-0.5, math.sqrt(3.0) / 2.0, 0.0]},
        {"id": "c", "charge_C": 1.0, "position_m": [-0.5, -math.sqrt(3.0) / 2.0, 0.0]},
    ]
    e_center = electric_field_at(tri, [0.0, 0.0, 0.0])["value_V_per_m"]
    fr_tri = forces_and_pair_energy(tri)
    sum_f = [sum(f[k] for f in fr_tri["forces_N"]) for k in range(3)]
    force_mags = sorted(_norm(f) for f in fr_tri["forces_N"])
    checks["A7_symmetric_cancellation"] = bool(
        _norm(e_center) < 1e-5
        and all(abs(x) < 1e-5 for x in sum_f)
        and force_mags[0] > 0.0
        and _tol_eq(force_mags[0], force_mags[1])
        and _tol_eq(force_mags[1], force_mags[2])
    )
    checks["A7_action_reaction_multi"] = all(abs(x) < 1e-12 for x in sum_f)
    # Superposition: field of two sources equals sum of fields individually.
    two_a = [pair[0]]; two_b = [pair[1]]
    qfar = [0.4, 0.9, -0.3]
    e1 = electric_field_at(two_a, qfar)["value_V_per_m"]
    e2 = electric_field_at(two_b, qfar)["value_V_per_m"]
    e12 = electric_field_at(pair, qfar)["value_V_per_m"]
    checks["A7_superposition"] = all(_tol_eq(e12[i], e1[i] + e2[i]) for i in range(3))

    # Extreme finite inputs and nonfinite guards.
    extreme = [
        {"id": "bigq", "charge_C": 1.0e3, "position_m": [-1.0e4, 0.0, 0.0]},
        {"id": "smallq", "charge_C": -1.0e-6, "position_m": [1.0e4, 0.0, 0.0]},
    ]
    r_ext = potential_at(extreme, [0.0, 0.0, 0.0])
    r_ext_f = forces_and_pair_energy([{"id": "a", "charge_C": 1e3, "position_m": [0, 0, 0]},
                                      {"id": "b", "charge_C": 1e3, "position_m": [1e-3, 0, 0]}])
    checks["A8_extreme_finite"] = bool(
        r_ext["status"] == "OK" and math.isfinite(r_ext["value_V"])
        and r_ext_f["status"] == "OK" and all(math.isfinite(x) for f in r_ext_f["forces_N"] for x in f)
    )
    checks["A8_nonfinite_refusal"] = bool(
        potential_at([{"id": "a", "charge_C": float("nan"), "position_m": [0, 0, 0]}], [1, 1, 1])["status"] == "REFUSED_NONFINITE"
        and potential_at(pair, [float("inf"), 1, 1])["status"] == "REFUSED_NONFINITE"
        and potential_at(pair, [1, 1, 1], epsilon_r=float("nan"))["status"] == "REFUSED_INVALID_EPSILON_R"
        and forces_and_pair_energy([{"id": "a", "charge_C": 1.0, "position_m": [float("nan"), 0, 0]}])["status"] == "REFUSED_NONFINITE"
    )
    many = [{"id": f"s{i:03d}", "charge_C": 1.0, "position_m": [float(i) * 0.01, 0.0, 0.0]} for i in range(5)]
    checks["A8_budget_refusal"] = pair_energy(many, max_sources=4)["status"] == "REFUSED_BUDGET_EXCEEDED"

    # Fixed external source vs isolated pair work bookkeeping.
    ext_work = work_by_field_on_test_charge(two_a, 0.5, [2.0, 0, 0], [4.0, 0, 0])
    iso_work = work_by_field_isolated_pair(0.5, 1.0, 2.0, 4.0)
    checks["A9_fixed_vs_isolated_work"] = bool(
        ext_work["ok"] and iso_work["ok"]
        and _tol_eq(ext_work["work_by_field_J"], iso_work["work_by_field_J"], abs_tol=1e-12, rel_tol=1e-9)
        and _tol_eq(ext_work["work_by_external_agent_J"], iso_work["work_by_external_agent_J"], abs_tol=1e-12)
        and ext_work["energy_accounting"]["closed_system"] is False
        and iso_work["energy_accounting"]["closed_system"] is True
        and abs(iso_work["energy_accounting"]["work_by_field_plus_delta_U_J"]) <= 1e-12
        and ext_work["energy_accounting"]["compensation_J"] == 0.0
        and iso_work["energy_accounting"]["compensation_J"] == 0.0
    )

    # Analytic 2/3 charge closed-form oracles independent of reference loops.
    q2 = [
        {"id": "a", "charge_C": 1.2, "position_m": [1.0, 2.0, 3.0]},
        {"id": "b", "charge_C": -0.7, "position_m": [4.0, -1.0, 2.0]},
    ]
    sep = math.sqrt((4 - 1) ** 2 + (-1 - 2) ** 2 + (2 - 3) ** 2)
    exp_u2 = k0 * 1.2 * (-0.7) / sep
    res_u2 = pair_energy(q2)["total_potential_energy_J"]
    # 3-charge: U = k * sum_{i<j} q_i q_j / r_ij; field at (0,0,0)
    q3 = [
        {"id": "a", "charge_C": 1.0, "position_m": [1.0, 0.0, 0.0]},
        {"id": "b", "charge_C": -2.0, "position_m": [0.0, 2.0, 0.0]},
        {"id": "c", "charge_C": 3.0, "position_m": [0.0, 0.0, -1.0]},
    ]
    exp_u3 = k0 * (1.0 * -2.0 / math.sqrt(5.0) + 1.0 * 3.0 / math.sqrt(2.0) + -2.0 * 3.0 / math.sqrt(5.0))
    exp_e3 = [
        k0 * (1.0 * (-1.0) / 1.0 ** 3 + -2.0 * 0.0 / 2.0 ** 3 + 3.0 * 0.0 / 1.0 ** 3),
        k0 * (1.0 * 0.0 / 1.0 ** 3 + -2.0 * (-2.0) / 2.0 ** 3 + 3.0 * 0.0 / 1.0 ** 3),
        k0 * (1.0 * 0.0 / 1.0 ** 3 + -2.0 * 0.0 / 2.0 ** 3 + 3.0 * 1.0 / 1.0 ** 3),
    ]
    res_u3 = pair_energy(q3)["total_potential_energy_J"]
    res_e3 = electric_field_at(q3, [0.0, 0.0, 0.0])["value_V_per_m"]
    checks["A10_analytic_two_charge"] = _tol_eq(res_u2, exp_u2, abs_tol=1e-12, rel_tol=1e-9)
    checks["A10_analytic_three_charge"] = bool(
        _tol_eq(res_u3, exp_u3, abs_tol=1e-12, rel_tol=1e-9)
        and all(_tol_eq(res_e3[i], exp_e3[i], abs_tol=1e-3, rel_tol=1e-9) for i in range(3))
    )
    # Potential energy share bookkeeping: sum q_i phi_i = 2 U.
    res_gen = forces_and_pair_energy(gen)
    share_sum = sum(res_gen["charge_times_potential_J"].values())
    checks["per_charge_potential_bookkeeping"] = _tol_eq(share_sum, 2.0 * res_gen["total_potential_energy_J"])
    checks["A14_no_self_terms"] = bool(
        force_on_source([{"id": "a", "charge_C": 1.0, "position_m": [0, 0, 0]}], "a")["force_N"] == [0.0, 0.0, 0.0]
        and pair_energy([{"id": "a", "charge_C": 1.0, "position_m": [0, 0, 0]}])["total_potential_energy_J"] == 0.0
        and res_gen["self_terms"] == "EXCLUDED"
    )
    # Stale revision + atomic refusal.
    model = ElectrostaticModel(gen, epsilon_r=2.0, revision=3)
    stale = model.potential_at(qpt, expected_revision=2)
    checks["A12_stale_revision_refusal"] = bool(
        stale["status"] == "REFUSED_STALE_REVISION" and "value_V" not in stale
        and model.potential_at(qpt, expected_revision=3)["status"] == "OK"
    )
    return {
        "checks": checks,
        "details": details,
        "values": {
            "two_charge_U_J": res_u2,
            "three_charge_U_J": res_u3,
            "coulomb_constant": k0,
            "work_field_external_J": ext_work["work_by_field_J"],
            "work_field_isolated_J": iso_work["work_by_field_J"],
        },
    }


def _negative_controls() -> dict[str, bool]:
    pair = [
        {"id": "a", "charge_C": 1.0, "position_m": [0.0, 0.0, 0.0]},
        {"id": "b", "charge_C": 1.0, "position_m": [1.0, 0.0, 0.0]},
    ]
    good = forces_and_pair_energy(pair)
    out: dict[str, bool] = {}
    # mutated output checks: wrong force sign / wrong energy added / omitted dielectric scaling / missing source
    mutated_force = json.loads(json.dumps(good))
    mutated_force["net_force_per_source_N"]["a"][0] *= -1.0
    out["force_sign_mutation_detected"] = not _tol_eq(
        mutated_force["net_force_per_source_N"]["a"][0], good["net_force_per_source_N"]["a"][0], 1e-3
    )
    mutated_energy = json.loads(json.dumps(good))
    mutated_energy["total_potential_energy_J"] *= 0.5
    out["energy_shift_detected"] = not _tol_eq(
        mutated_energy["total_potential_energy_J"], good["total_potential_energy_J"], 1e-3
    )
    no_dielectric = pair_energy(pair, epsilon_r=1.0)["total_potential_energy_J"]
    scaled = pair_energy(pair, epsilon_r=2.5)["total_potential_energy_J"]
    out["missed_dielectric_scaling_detected"] = not _tol_eq(no_dielectric, scaled, 1e-3)
    out["source_coincidence_detected"] = pair_energy(
        [{"id": "a", "charge_C": 1.0, "position_m": [0, 0, 0]},
         {"id": "b", "charge_C": -1.0, "position_m": [0, 0, 0]}]
    )["status"] == "REFUSED_NEAR_FIELD_OR_COINCIDENT"
    out["near_query_detected"] = potential_at(pair, [1.0, 0.0, 0.0])["status"] == "REFUSED_NEAR_FIELD_OR_COINCIDENT"
    out["duplicate_id_detected"] = validate_sources(
        [{"id": "a", "charge_C": 1.0, "position_m": [0, 0, 0]},
         {"id": "a", "charge_C": 2.0, "position_m": [1, 0, 0]}]
    )[1].startswith("REFUSED_INVALID_SOURCE_ID")
    out["unknown_source_detected"] = force_on_source(pair, "missing")["status"] == "REFUSED_UNKNOWN_SOURCE_ID"
    out["nonfinite_detected"] = potential_at(
        [{"id": "a", "charge_C": float("nan"), "position_m": [0, 0, 0]}], [1, 1, 1]
    )["status"] == "REFUSED_NONFINITE"
    out["nonpositive_epsilon_detected"] = potential_at(pair, [2, 0, 0], epsilon_r=-2.0)["status"] == "REFUSED_INVALID_EPSILON_R"
    out["budget_exceeded_detected"] = pair_energy(
        [{"id": f"s{i}", "charge_C": 1.0, "position_m": [float(i), 0, 0]} for i in range(4)], max_sources=3
    )["status"] == "REFUSED_BUDGET_EXCEEDED"
    out["stale_revision_detected"] = ElectrostaticModel(pair, revision=2).potential_at(
        [2.0, 0, 0], expected_revision=1
    )["status"] == "REFUSED_STALE_REVISION"
    out["atomic_refusal_no_partial_value"] = "value_V" not in potential_at(pair, [1.0, 0.0, 0.0])
    return out


def _benchmark() -> dict[str, Any]:
    sizes = [16, 128, 512]
    warmup = 2
    repeats = 5
    out: dict[str, Any] = {
        "status": "MEASURED",
        "scope": "CPython direct O(N^2) reference over prevalidated immutable ElectrostaticModel (validation done once in constructor; query/pair/force loops only); no UI/UE/GPU claim; UE_SPEEDUP=NOT_MEASURED",
        "warmup_per_size": warmup,
        "repeats_per_size": repeats,
        "sizes": {},
        "environment": {"python": sys.version.split()[0], "platform": sys.platform},
    }
    for n in sizes:
        # deterministic spread lattice at least 0.01 m apart
        srcs = [
            {"id": f"c{i:04d}", "charge_C": (1.0 if i % 2 == 0 else -1.0) * (1.0 + 0.001 * i),
             "position_m": [float(i % 16) * 0.02, float((i // 16) % 16) * 0.02, float(i // 256) * 0.05]}
            for i in range(n)
        ]
        # Query points offset from all sources: start at (10, 10, 10) + grid small offsets
        queries = [[10.0 + 0.01 * i, 10.0 + 0.02 * (i % 16), 10.0 + 0.03 * (i % 8)] for i in range(n)]
        model = ElectrostaticModel(srcs)

        def op_potential_field() -> None:
            for q in queries:
                model.potential_at(q)
                model.electric_field_at(q)

        def op_pair_energy() -> None:
            model.pair_energy()

        def op_net_force() -> None:
            model.forces_and_pair_energy()

        results: dict[str, Any] = {}
        for name, fn in (
            ("potential_and_field_queries_at_N_points", op_potential_field),
            ("pair_energy_O_N2", op_pair_energy),
            ("net_force_all_charges_O_N2", op_net_force),
        ):
            for _ in range(warmup):
                fn()
            raw = []
            for _ in range(repeats):
                t0 = time.perf_counter()
                fn()
                raw.append((time.perf_counter() - t0) * 1000.0)
            ordered = sorted(raw)
            p95_idx = min(len(ordered) - 1, max(0, math.ceil(0.95 * len(ordered)) - 1))
            results[name] = {
                "raw_ms": raw,
                "median_ms": statistics.median(raw),
                "p95_ms": ordered[p95_idx],
                "max_ms": max(raw),
                "min_ms": min(raw),
                "repeats": repeats,
            }
        # Memory peak for one pair_energy call (representative largest O(N^2) operation; no query caching).
        tracemalloc.start()
        model.pair_energy()
        _, peak = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        out["sizes"][str(n)] = {
            "N": n,
            "operations": results,
            "peak_python_tracemalloc_bytes_pair_energy_call": peak,
            "source_count_after_validation": len(validate_sources(srcs)[0]),
        }
    return out


def run_electrostatic_suite(*, run_benchmark: bool = True) -> dict[str, Any]:
    spec_sha = hashlib.sha256(SPEC_PATH.read_bytes()).hexdigest()
    analytic = _analytic_checks()
    corpus = generate_seeded_corpus()
    parity = _run_diff(corpus)
    negative = _negative_controls()
    benchmark = _benchmark() if run_benchmark else {"status": "SKIPPED", "reason": "run_benchmark=false"}
    checks: dict[str, bool] = {}
    checks.update(analytic["checks"])
    checks["A11_seeded_corpus_and_cpp_differential_parity"] = bool(
        parity["status"] == "PASS" and parity["case_count"] == 40 and parity["mismatch_count"] == 0
        and parity["python_repeat_semantic_exact"] and parity["cpp_driver_repeat_bitwise_text"]
    )
    checks["A12_negative_controls"] = all(negative.values())
    checks["A13_benchmark_measured"] = bool(
        benchmark["status"] == "MEASURED"
        and all(
            benchmark["sizes"][str(n)]["operations"][op]["median_ms"] > 0.0
            for n in (16, 128, 512)
            for op in ("potential_and_field_queries_at_N_points", "pair_energy_O_N2", "net_force_all_charges_O_N2")
        )
    )
    acceptance_map = {
        "A1_opposite_same_zero_charges": ["A1_opposite_same_zero", "A1_same_charge", "zero_charge"],
        "A2_inverse_square_scaling": ["A2_inverse_square", "charge_product_scaling"],
        "A3_potential_gradient_force_energy_finite_differences": [
            "A3_field_minus_gradient", "A3_force_minus_grad_energy", "A3_work_equals_q_delta_phi", "A3_work_line_integral"],
        "A4_permutation_rigid_transforms": ["A4_permutation_invariance", "A4_rigid_transform_covariance"],
        "A5_coincidence_nearfield_refusal": ["A5_coincidence_nearfield_refusal"],
        "A6_dielectric_scaling": ["A6_dielectric_scaling"],
        "A7_cancellation_symmetry_action_reaction": [
            "A7_symmetric_cancellation", "A7_action_reaction_multi", "A7_superposition"],
        "A8_extreme_finite_and_nonfinite_guards": ["A8_extreme_finite", "A8_nonfinite_refusal", "A8_budget_refusal"],
        "A9_fixed_external_work_vs_isolated_pair": ["A9_fixed_vs_isolated_work"],
        "A10_analytic_two_three_charge_oracles": ["A10_analytic_two_charge", "A10_analytic_three_charge", "per_charge_potential_bookkeeping"],
        "A11_seeded_corpus_and_cpp_differential_parity": ["A11_seeded_corpus_and_cpp_differential_parity"],
        "A12_negative_controls_atomic_refusal": ["A12_negative_controls", "A12_stale_revision_refusal"],
        "A13_benchmark_direct_O_N2_sizes_16_128_512": ["A13_benchmark_measured"],
        "A14_applicability_limitations_and_no_self_terms": ["A14_no_self_terms"],
    }
    status = "VERIFIED" if all(checks.values()) else "FAIL"
    return {
        "gate": "SPF-ELECTROSTATIC-REFERENCE-1",
        "spec_sha256": spec_sha,
        "status": status,
        "REFERENCE_VERIFIED_SCOPED": "VERIFIED" if status == "VERIFIED" else "FAIL",
        "NATIVE_PARITY_VERIFIED_SCOPED": "VERIFIED" if parity["status"] == "PASS" else "FAIL",
        "checks": checks,
        "acceptance_matrix": [
            {"id": cid, "passed": all(checks.get(k, False) for k in acceptance_map[cid]),
             "evidence": "analytic/parity/negative/benchmark suite checks: " + ",".join(acceptance_map[cid])}
            for cid in json.loads(SPEC_PATH.read_text(encoding="utf-8"))["acceptance_matrix"]
        ],
        "analytic": {"checks": analytic["checks"], "details": analytic["details"], "values": analytic["values"]},
        "seeded_corpus": {
            "seed": SEED,
            "case_count": len(corpus),
            "valid_cases": parity["valid_cases"],
            "refusal_cases": parity["refusal_cases"],
            "cases_sha256": hashlib.sha256(json.dumps(corpus, sort_keys=True, separators=(",", ":")).encode("utf-8")).hexdigest(),
        },
        "parity": parity,
        "negative_controls": negative,
        "benchmark": benchmark,
        "applicability": {
            "model": "stationary point charges in vacuum or homogeneous linear isotropic dielectric",
            "self_terms": "EXCLUDED",
            "near_field": "explicit refusal <= near_field_radius_m; never clipped",
            "unsupported": [
                "conductors/surface charge redistribution", "dielectric breakdown/ionization",
                "radiation/electrodynamic retardation", "self-force/self-energy",
                "nonlinear/anisotropic/inhomogeneous dielectrics", "finite-size regularization",
            ],
            "potential_gauge": "phi(infinity)=0",
            "vacuum_convention": f"epsilon0={EPSILON0_F_PER_M} F/m (CODATA 2018 declared)",
        },
        "preserved_statuses": {
            "PRODUCTION_INTEGRATION": "NOT_STARTED_OFF",
            "PRODUCTION_SPH_STEPPING": "OFF",
            "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED",
            "PHYSICAL_CUTTING_LAW": "NOT_MODELED",
            "UE_SPEEDUP": "NOT_MEASURED",
            "ACTUATOR_GRANT": "NONE_IN_THIS_GATE",
            "automatic_actuator": False,
            "SAR_SCHEMA_MATCH": False,
            "SAR_migration": "PARTIAL",
            "runtime_integration": False,
        },
    }
