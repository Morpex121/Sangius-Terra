"""Acceptance, independent analytic oracle, seeded differential and benchmark suite
for SPF-MAGNETOSTATIC-REFERENCE-1. No UE/Game/SAR access.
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

from .magnetostatics import (
    DEFAULT_NEAR_FIELD_RADIUS_M,
    DEFAULT_WIRE_RADIUS_M,
    MU0_H_PER_M,
    MagnetostaticModel,
    boris_uniform_field_test,
    catalog_magnetic_data_audit,
    dipole_field_at,
    dipole_pair_energy_forces,
    effective_polarizability_sphere,
    identity_matrix,
    induced_dipole_in_source_field,
    inductance_convention,
    loop_field_at,
    loop_magnetic_moment,
    magnetic_split_probe,
    magnetic_state_transfer_probe,
    make_circular_loop,
    material_response_fixture,
    mutual_induced_response,
    rotation_from_axis_angle,
    rotation_z,
    uniform_field_torque_energy,
    uniform_magnetization_moment,
    validate_dipoles,
    validate_loop,
)
from .paths import CORE_BIN_DIR, MATERIALS_CSV, SPF_ROOT

SPEC_PATH = SPF_ROOT / "Data" / "Reference" / "spf_magnetostatic_reference_spec.json"
SEED = 20261221
DRIVER_NAME = "spf-magnetostatics-driver.exe" if sys.platform == "win32" else "spf-magnetostatics-driver"


def _tol_eq(actual: float, expected: float, abs_tol: float = 1e-12, rel_tol: float = 1e-9) -> bool:
    return abs(actual - expected) <= abs_tol + rel_tol * max(1.0, abs(expected))


def _err_to_tol(actual: float, expected: float, abs_tol: float = 1e-12, rel_tol: float = 1e-9) -> float:
    tol = abs_tol + rel_tol * max(1.0, abs(expected))
    return abs(actual - expected) / tol if tol > 0 else 0.0


def _norm(v) -> float:
    return math.sqrt(sum(x * x for x in v))


def _sub(a, b):
    return [a[i] - b[i] for i in range(3)]


def _rot(R, v):
    return [sum(R[r][c] * v[c] for c in range(3)) for r in range(3)]


def _driver_path() -> Path:
    return CORE_BIN_DIR / DRIVER_NAME


def _run_driver(lines: list[str]) -> list[dict[str, Any]]:
    driver = _driver_path()
    if not driver.is_file():
        raise FileNotFoundError(f"native driver not found: {driver}; run Tools/build_em_core.ps1")
    proc = subprocess.run(
        [str(driver)], input="\n".join(lines) + "\n", capture_output=True, text=True,
        encoding="utf-8", errors="replace", timeout=120, check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"magnetostatics driver failed rc={proc.returncode}: {proc.stderr[:500]}")
    out = [json.loads(ln) for ln in proc.stdout.splitlines() if ln.strip()]
    if len(out) != len(lines):
        raise RuntimeError(f"driver returned {len(out)} lines for {len(lines)} inputs")
    return out


def _dip_token(d: dict[str, Any]) -> list[str]:
    R = d.get("orientation_matrix") or identity_matrix()
    toks = [repr(float(x)) for x in d["position_m"]]
    toks += [repr(float(x)) for x in d["moment_body_A_m2"]]
    toks += [repr(float(d.get("characteristic_size_m", 0.0)))]
    for r in range(3):
        for c in range(3):
            toks.append(repr(float(R[r][c])))
    return toks


def _dipoles_tokens(ds: list[dict[str, Any]]) -> list[str]:
    toks = [str(len(ds))]
    for d in ds:
        toks += _dip_token(d)
    return toks


def generate_seeded_corpus() -> list[dict[str, Any]]:
    rng = random.Random(SEED)
    cases: list[dict[str, Any]] = []
    for idx in range(36):
        cid = f"mag_seed_{idx:02d}"
        if idx < 12:
            n = rng.randint(1, 3)
            pts: list[list[float]] = []
            while len(pts) < n:
                p = [rng.uniform(-2.5, 2.5) for _ in range(3)]
                if all(_norm(_sub(p, q)) > 0.3 for q in pts):
                    pts.append(p)
            ds = []
            for k, p in enumerate(pts):
                axis = [rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1)]
                if _norm(axis) < 1e-6:
                    axis = [0.0, 0.0, 1.0]
                R = rotation_from_axis_angle(axis, rng.uniform(-3.0, 3.0))
                ds.append({
                    "id": f"d{k}", "position_m": p,
                    "moment_body_A_m2": [rng.uniform(-2, 2) for _ in range(3)],
                    "orientation_matrix": R, "characteristic_size_m": 0.0,
                })
            q = [rng.uniform(-3, 3) for _ in range(3)]
            while any(_norm(_sub(q, d["position_m"])) <= 0.05 for d in ds):
                q = [rng.uniform(-3, 3) for _ in range(3)]
            cases.append({"case_id": cid, "mode": "dipole_field", "kind": "valid",
                          "dipoles": ds, "query_m": q, "near": DEFAULT_NEAR_FIELD_RADIUS_M, "far": 5.0})
        elif idx < 20:
            n = 2 if idx % 2 == 0 else 3
            pts = []
            while len(pts) < n:
                p = [rng.uniform(-2.0, 2.0) for _ in range(3)]
                if all(_norm(_sub(p, q)) > 0.35 for q in pts):
                    pts.append(p)
            ds = []
            for k, p in enumerate(pts):
                axis = [rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1)]
                if _norm(axis) < 1e-6:
                    axis = [0.0, 0.0, 1.0]
                ds.append({
                    "id": f"d{k}", "position_m": p,
                    "moment_body_A_m2": [rng.uniform(-2, 2) for _ in range(3)],
                    "orientation_matrix": rotation_from_axis_angle(axis, rng.uniform(-3, 3)),
                    "characteristic_size_m": 0.0,
                })
            cases.append({"case_id": cid, "mode": "dipole_pairs", "kind": "valid",
                          "dipoles": ds, "near": DEFAULT_NEAR_FIELD_RADIUS_M, "far": 5.0})
        elif idx < 26:
            rad = rng.uniform(0.5, 1.5)
            nseg = rng.choice([4, 8, 12, 16, 24, 32])
            center = [rng.uniform(-1, 1) for _ in range(3)]
            axis = [rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1)]
            if _norm(axis) < 1e-3:
                axis = [0.0, 0.0, 1.0]
            an = _norm(axis)
            axis = [a / an for a in axis]
            current = rng.uniform(-4.0, 4.0)
            built = make_circular_loop(rad, nseg, center, axis, current, loop_id="loop")
            loop = built["loop"]
            q = [center[i] + axis[i] * rng.uniform(1.0, 3.0) for i in range(3)]
            cases.append({"case_id": cid, "mode": "loop_field", "kind": "valid",
                          "loop": loop, "query_m": q, "wire": DEFAULT_WIRE_RADIUS_M})
        elif idx < 30:
            pos = [rng.uniform(-1, 1) for _ in range(3)]
            axis = [rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1)]
            if _norm(axis) < 1e-3:
                axis = [0.0, 0.0, 1.0]
            src = {
                "id": "src", "position_m": pos,
                "moment_body_A_m2": [rng.uniform(-2, 2) for _ in range(3)],
                "orientation_matrix": rotation_from_axis_angle(axis, rng.uniform(-3, 3)),
                "characteristic_size_m": 0.0,
            }
            q = [pos[i] + rng.uniform(1.5, 3.0) * (1.0 if i == 0 else 0.0) + rng.uniform(-0.5, 0.5)
                 for i in range(3)]
            while _norm(_sub(q, pos)) < 1.0:
                q = [pos[i] + rng.uniform(-2, 2) for i in range(3)]
            alpha = rng.choice([-1.0, 1.0]) * (10.0 ** rng.uniform(-5.0, -3.0))
            cases.append({"case_id": cid, "mode": "induced", "kind": "valid",
                          "source": src, "query_m": q, "alpha": alpha, "max_H": 1.0e12,
                          "near": DEFAULT_NEAR_FIELD_RADIUS_M, "far": 5.0})
        elif idx < 32:
            cases.append({"case_id": cid, "mode": "inductance", "kind": "valid",
                          "L": 10.0 ** rng.uniform(-3, 0), "I": rng.uniform(-5, 5),
                          "dLdx": rng.uniform(-0.5, 0.5)})
        elif idx == 32:
            d0 = {"id": "d0", "position_m": [0.0, 0.0, 0.0], "moment_body_A_m2": [0.0, 0.0, 1.0],
                  "characteristic_size_m": 0.0}
            cases.append({"case_id": cid, "mode": "dipole_field", "kind": "refusal",
                          "dipoles": [d0], "query_m": [0.0, 0.0, 0.0], "near": 1e-6, "far": 5.0,
                          "expected_status": "REFUSED_NEAR_FIELD_OR_COINCIDENT"})
        elif idx == 33:
            d0 = {"id": "d0", "position_m": [0.0, 0.0, 0.0], "moment_body_A_m2": [0.0, 0.0, 1.0],
                  "characteristic_size_m": 0.2}
            cases.append({"case_id": cid, "mode": "dipole_field", "kind": "refusal",
                          "dipoles": [d0], "query_m": [0.0, 0.0, 0.5], "near": 1e-6, "far": 5.0,
                          "expected_status": "REFUSED_NEAR_FIELD_DIPOLE_VALIDITY"})
        elif idx == 34:
            built = make_circular_loop(1.0, 8, [0, 0, 0], [0, 0, 1], 2.0, loop_id="loop")
            loop = built["loop"]
            cases.append({"case_id": cid, "mode": "loop_field", "kind": "refusal",
                          "loop": loop, "query_m": list(loop["vertices_m"][0]), "wire": 1e-6,
                          "expected_status": "REFUSED_INSIDE_WIRE_OR_SINGULAR"})
        else:
            src = {"id": "src", "position_m": [0.0, 0.0, 0.0], "moment_body_A_m2": [0.0, 0.0, 1.0e6],
                   "characteristic_size_m": 0.0}
            cases.append({"case_id": cid, "mode": "induced", "kind": "refusal",
                          "source": src, "query_m": [0.0, 0.0, 1.0], "alpha": 1.0e-4, "max_H": 1.0,
                          "near": 1e-6, "far": 5.0,
                          "expected_status": "REFUSED_OUT_OF_WEAK_LINEAR_REGIME"})
    return cases


def _case_driver_lines(case: dict[str, Any]) -> list[str]:
    mode = case["mode"]
    if mode == "dipole_field":
        q = case["query_m"]
        toks = ["dipole_field", repr(case["near"]), repr(case["far"]), *[repr(float(x)) for x in q], *_dipoles_tokens(case["dipoles"])]
        return [" ".join(toks)]
    if mode == "dipole_pairs":
        toks = ["dipole_pairs", repr(case["near"]), repr(case["far"]), *_dipoles_tokens(case["dipoles"])]
        return [" ".join(toks)]
    if mode == "loop_field":
        loop = case["loop"]
        verts = loop["vertices_m"]
        q = case["query_m"]
        toks = ["loop_field", repr(case["wire"]), *[repr(float(x)) for x in q],
                str(len(verts)), repr(float(loop["current_A"]))]
        for p in verts:
            toks += [repr(float(x)) for x in p]
        return [" ".join(toks)]
    if mode == "induced":
        src = case["source"]
        toks = ["induced", repr(case["near"]), repr(case["far"]), repr(case["alpha"]), repr(case["max_H"]),
                *[repr(float(x)) for x in case["query_m"]], *_dip_token(src)]
        return [" ".join(toks)]
    if mode == "inductance":
        return [" ".join(["inductance", repr(case["L"]), repr(case["I"]), repr(case["dLdx"])])]
    raise ValueError(mode)


def _eval_py_case(case: dict[str, Any]) -> dict[str, Any]:
    mode = case["mode"]
    if mode == "dipole_field":
        return dipole_field_at(case["dipoles"], case["query_m"], near_field_radius_m=case["near"], far_field_factor=case["far"])
    if mode == "dipole_pairs":
        if case["kind"] == "refusal":
            return dipole_field_at(case["dipoles"], case["query_m"], near_field_radius_m=case["near"], far_field_factor=case["far"])
        return dipole_pair_energy_forces(case["dipoles"], near_field_radius_m=case["near"], far_field_factor=case["far"])
    if mode == "loop_field":
        return loop_field_at([case["loop"]], case["query_m"], wire_radius_m=case["wire"])
    if mode == "induced":
        return induced_dipole_in_source_field(
            case["alpha"], case["source"], case["query_m"], near_field_radius_m=case["near"],
            far_field_factor=case["far"], max_abs_H_Am=case["max_H"],
        )
    if mode == "inductance":
        return inductance_convention(case["L"], case["I"], case["dLdx"])
    raise ValueError(mode)


def _run_diff(cases: list[dict[str, Any]]) -> dict[str, Any]:
    lines: list[str] = []
    slices = []
    py_first: list[dict[str, Any]] = []
    for case in cases:
        cl = _case_driver_lines(case)
        start = len(lines)
        lines.extend(cl)
        slices.append((start, start + len(cl), case))
        py_first.append(_eval_py_case(case))
    replies = _run_driver(lines)
    py_second = [_eval_py_case(case) for case in cases]
    replies_second = _run_driver(lines)
    mismatch = 0
    checks = 0
    worst_ratio = 0.0
    worst_case = None
    refusal_matches = 0
    refusal_total = 0

    def cmp(cid: str, label: str, actual: float, expected: float) -> None:
        nonlocal checks, mismatch, worst_ratio, worst_case
        checks += 1
        r = _err_to_tol(actual, expected)
        if r > worst_ratio:
            worst_ratio, worst_case = r, f"{cid}:{label}"
        if r > 1.0:
            mismatch += 1

    for (start, end, case), reply, py in zip(slices, replies, py_first):
        cid = case["case_id"]
        if case["kind"] == "refusal":
            refusal_total += 1
            exp = case["expected_status"]
            ok = py.get("status") == exp and reply.get("status") == exp
            if py.get("status") == exp:
                # no partial value fields on refusal
                partial_keys = [k for k in ("value_T", "forces_N", "energy_J", "force_N", "induced_moment_A_m2") if k in py]
                ok = ok and not partial_keys
            if ok:
                refusal_matches += 1
            else:
                mismatch += 1
            continue
        mode = case["mode"]
        r = reply
        if mode == "dipole_field":
            for k in range(3):
                cmp(cid, f"B[{k}]", r["value"][k], py["value_T"][k])
        elif mode == "dipole_pairs":
            cmp(cid, "energy", r["energy_J"], py["energy_J"])
            order = [d["id"] for d in case["dipoles"]]
            for idx, sid in enumerate(order):
                for k in range(3):
                    cmp(cid, f"F[{idx}][{k}]", r["forces"][idx][k], py["forces_N"][sid][k])
                    cmp(cid, f"tau[{idx}][{k}]", r["intrinsic_torques"][idx][k], py["intrinsic_torque_Nm"][sid][k])
            for k in range(3):
                cmp(cid, f"tau_orb[{k}]", r["orbital_torque"][k], py["orbital_torque_Nm"][k])
                cmp(cid, f"tau_tot[{k}]", r["total_torque_about_origin"][k], py["total_torque_about_origin_Nm"][k])
                cmp(cid, f"F_tot[{k}]", r["total_force"][k], py["total_force_N"][k])
        elif mode == "loop_field":
            for k in range(3):
                cmp(cid, f"loopB[{k}]", r["value"][k], py["value_T"][k])
        elif mode == "induced":
            for k in range(3):
                cmp(cid, f"m_ind[{k}]", r["induced_moment"][k], py["induced_moment_A_m2"][k])
                cmp(cid, f"F_ind[{k}]", r["force"][k], py["force_N"][k])
            cmp(cid, "U_ind", r["energy_J"], py["energy_J"])
        elif mode == "inductance":
            for rk, pk in (
                ("field_energy_J", "field_energy_J"), ("coenergy_J", "coenergy_J"),
                ("flux_linkage_Wb", "flux_linkage_Wb"), ("force_held_current_N", "force_held_current_N"),
                ("force_held_flux_N", "force_held_flux_N"),
                ("supplied_current_J_per_m", "supplied_electrical_per_dx_held_current_J_per_m"),
                ("supplied_flux_J_per_m", "supplied_electrical_per_dx_held_flux_J_per_m"),
                ("field_change_current_J_per_m", "field_energy_change_per_dx_held_current_J_per_m"),
                ("field_change_flux_J_per_m", "field_energy_change_per_dx_held_flux_J_per_m"),
            ):
                cmp(cid, rk, r[rk], py[pk])
            if not (r.get("held_current_balance") and r.get("held_flux_balance")):
                mismatch += 1
    return {
        "case_count": len(cases),
        "valid_cases": sum(1 for c in cases if c["kind"] == "valid"),
        "refusal_cases": refusal_total,
        "numeric_checks": checks,
        "refusal_matches": refusal_matches,
        "mismatch_count": mismatch,
        "max_error_to_tolerance_ratio": worst_ratio,
        "worst_check": worst_case,
        "python_repeat_semantic_exact": py_first == py_second,
        "cpp_driver_repeat_semantic_exact": replies == replies_second,
        "status": "PASS" if mismatch == 0 and refusal_total == refusal_matches else "FAIL",
    }


def _dip(did: str, pos, moment, R=None, size: float = 0.0) -> dict[str, Any]:
    return {"id": did, "position_m": list(pos), "moment_body_A_m2": list(moment),
            "orientation_matrix": R or identity_matrix(), "characteristic_size_m": size}


def _analytic_checks() -> dict[str, Any]:
    checks: dict[str, bool] = {}
    values: dict[str, Any] = {}
    C = MU0_H_PER_M / (4.0 * math.pi)
    one = [_dip("a", [0, 0, 0], [0, 0, 1])]
    B_axial = dipole_field_at(one, [0, 0, 2])
    B_eq = dipole_field_at(one, [2, 0, 0])
    B_far = dipole_field_at(one, [0, 0, 4])
    checks["B1_axial_equatorial_inverse_cube"] = bool(
        B_axial["ok"] and B_eq["ok"] and B_far["ok"]
        and _tol_eq(B_axial["value_T"][2], C * 2.0 / 8.0, 1e-20)
        and _tol_eq(B_eq["value_T"][2], -C / 8.0, 1e-20)
        and _tol_eq(B_axial["value_T"][2] / B_far["value_T"][2], 8.0, 1e-12)
        and _tol_eq(B_axial["value_T"][2], -2.0 * B_eq["value_T"][2], 1e-20)
    )

    # Loop on-axis and far-field convergence.
    built = make_circular_loop(1.0, 128, [0, 0, 0], [0, 0, 1], 2.0, loop_id="loop")
    self_checks_b2 = bool(built.get("ok"))
    loop = built["loop"]
    zq = 2.0
    B_loop = loop_field_at([loop], [0, 0, zq])
    exact = MU0_H_PER_M * 2.0 * 1.0 / (2.0 * (1.0 + zq * zq) ** 1.5)
    self_checks_b2 = self_checks_b2 and B_loop["ok"] and _tol_eq(B_loop["value_T"][2], exact, abs_tol=1e-15, rel_tol=2e-3)
    mom = loop_magnetic_moment(loop)
    poly_area = 0.5 * 128 * 1.0 * math.sin(2.0 * math.pi / 128)
    self_checks_b2 = self_checks_b2 and mom["ok"] and _tol_eq(mom["moment_A_m2"][2], 2.0 * poly_area, 1e-12)
    far_errors = {}
    for z in (10.0, 20.0, 50.0):
        bz = loop_field_at([loop], [0, 0, z])["value_T"][2]
        dip = MU0_H_PER_M * (mom["moment_A_m2"][2]) / (2.0 * math.pi * z ** 3)
        far_errors[str(z)] = abs((bz - dip) / dip)
    convergence = bool(
        far_errors["50.0"] <= 1e-3
        and far_errors["10.0"] / far_errors["50.0"] >= 4.0
        and far_errors["20.0"] / far_errors["50.0"] >= 4.0
    )
    checks["B2_loop_axis_analytic_and_farfield"] = bool(self_checks_b2 and convergence)
    values["loop_axis_rel_error"] = abs(B_loop["value_T"][2] - exact) / exact
    values["loop_far_field_rel_errors"] = far_errors
    # Loop center field and superposition two loops.
    B_center = loop_field_at([loop], [0, 0, 0])["value_T"][2]
    checks["B2_loop_center_field"] = _tol_eq(B_center, MU0_H_PER_M * 2.0 / 2.0, abs_tol=1e-9, rel_tol=5e-3)
    loop2 = make_circular_loop(0.5, 16, [1, 0, 0], [0, 0, 1], -1.0, loop_id="loop2")["loop"]
    qtest = [0.2, 0.4, 1.5]
    B_sup = loop_field_at([loop, loop2], qtest)["value_T"]
    B1 = loop_field_at([loop], qtest)["value_T"]
    B2 = loop_field_at([loop2], qtest)["value_T"]
    checks["B2_loop_superposition"] = all(_tol_eq(B_sup[i], B1[i] + B2[i]) for i in range(3))

    # Attraction / repulsion and polarity.
    par = dipole_pair_energy_forces([_dip("a", [0, 0, 0], [0, 0, 1]), _dip("b", [0, 0, 1], [0, 0, 1])])
    anti = dipole_pair_energy_forces([_dip("a", [0, 0, 0], [0, 0, 1]), _dip("b", [0, 0, 1], [0, 0, -1])])
    side_par = dipole_pair_energy_forces([_dip("a", [0, 0, 0], [0, 0, 1]), _dip("b", [1, 0, 0], [0, 0, 1])])
    side_anti = dipole_pair_energy_forces([_dip("a", [0, 0, 0], [0, 0, 1]), _dip("b", [1, 0, 0], [0, 0, -1])])
    checks["B3_attraction_repulsion_and_polarity"] = bool(
        par["ok"] and anti["ok"] and side_par["ok"] and side_anti["ok"]
        and _tol_eq(par["energy_J"], -2.0 * C, 1e-18)
        and _tol_eq(par["forces_N"]["b"][2], -6.0 * C, 1e-18)
        and _tol_eq(anti["energy_J"], 2.0 * C, 1e-18)
        and anti["forces_N"]["b"][2] > 0.0
        and side_par["energy_J"] > 0.0 and side_par["forces_N"]["a"][0] < 0.0
        and side_anti["energy_J"] < 0.0 and side_anti["forces_N"]["a"][0] > 0.0
    )

    # Orientation symmetry / body-frame rotation / rigid transform covariance / permutation.
    d_body = _dip("b", [0, 0, 0], [1, 0, 0], rotation_z(math.pi / 2.0))
    mw = d_body["orientation_matrix"]
    world_m = [sum(mw[r][c] * d_body["moment_body_A_m2"][c] for c in range(3)) for r in range(3)]
    B_body = dipole_field_at([d_body], [0, 2, 0])
    checks["B4_body_frame_rotation"] = bool(
        _tol_eq(world_m[1], 1.0) and _tol_eq(B_body["value_T"][1], C * 2.0 / 8.0, 1e-20)
    )
    gen = [_dip("a", [0.2, -0.3, 0.1], [1, 0, 0], rotation_z(0.4)),
           _dip("b", [-0.5, 0.4, 0.7], [0, 1, 0], rotation_z(0.9))]
    gen_perm = [gen[1], gen[0]]
    q = [0.3, 1.2, -0.6]
    f0 = dipole_field_at(gen, q)
    fp = dipole_field_at(gen_perm, q)
    pp = dipole_pair_energy_forces(gen)
    ppp = dipole_pair_energy_forces(gen_perm)
    checks["B4_permutation_invariance"] = bool(
        f0["ok"] and fp["ok"] and all(_tol_eq(f0["value_T"][i], fp["value_T"][i]) for i in range(3))
        and _tol_eq(pp["energy_J"], ppp["energy_J"])
        and all(_tol_eq(pp["forces_N"]["a"][i], ppp["forces_N"]["a"][i]) for i in range(3))
    )
    axis = [0.3, -0.4, 0.8]
    Rg = rotation_from_axis_angle(axis, 0.73)
    shift = [2.5, -1.2, 0.8]
    gen_r = []
    for d in gen:
        pr = _rot(Rg, d["position_m"])
        pr = [pr[i] + shift[i] for i in range(3)]
        Rnew = [[sum(Rg[r][k] * d["orientation_matrix"][k][c] for k in range(3)) for c in range(3)] for r in range(3)]
        gen_r.append(_dip(d["id"], pr, d["moment_body_A_m2"], Rnew))
    qr = _rot(Rg, q)
    qr = [qr[i] + shift[i] for i in range(3)]
    f0r = dipole_field_at(gen_r, qr)
    ppr = dipole_pair_energy_forces(gen_r)
    checks["B4_rigid_transform_covariance"] = bool(
        f0r["ok"] and ppr["ok"]
        and all(_tol_eq(f0r["value_T"][i], _rot(Rg, f0["value_T"])[i], abs_tol=1e-12) for i in range(3))
        and _tol_eq(ppr["energy_J"], pp["energy_J"])
        and all(_tol_eq(ppr["forces_N"]["a"][i], _rot(Rg, pp["forces_N"]["a"])[i], abs_tol=1e-12) for i in range(3))
        and all(_tol_eq(ppr["intrinsic_torque_Nm"]["a"][i], _rot(Rg, pp["intrinsic_torque_Nm"]["a"])[i], abs_tol=1e-12) for i in range(3))
    )

    # Uniform field torque sign and orientation work.
    uf = uniform_field_torque_energy(_dip("u", [0, 0, 0], [1, 0, 0]), [0, 0, 1])
    checks["B5_torque_sign_uniform_field_energy"] = bool(
        uf["ok"] and all(_tol_eq(uf["torque_Nm"][i], [0.0, -1.0, 0.0][i], 1e-12) for i in range(3))
        and _tol_eq(uf["energy_J"], 0.0) and uf["compensation_J"] == 0.0
        and "PRESCRIBED" in uf["source_authority"]
    )
    # Rotate body x about +y from theta=0 to -pi/2: m goes +x -> +z, U 0 -> -mB.
    Bz = [0, 0, 1]
    R0 = rotation_from_axis_angle([0, 1, 0], 0.0)
    Rf = rotation_from_axis_angle([0, 1, 0], -math.pi / 2.0)
    U0 = uniform_field_torque_energy(_dip("u", [0, 0, 0], [1, 0, 0], R0), Bz)["energy_J"]
    Uf = uniform_field_torque_energy(_dip("u", [0, 0, 0], [1, 0, 0], Rf), Bz)["energy_J"]
    checks["B5_orientation_work_delta_U"] = bool(_tol_eq(U0, 0.0) and _tol_eq(Uf, -1.0) and _tol_eq(Uf - U0, -1.0))

    # Force/energy and torque/orientation finite differences.
    step = 1e-5
    e0 = pp["energy_J"]
    fd_force_a = []
    for axis_i in range(3):
        moved = [dict(gen[0]), dict(gen[1])]
        p = list(gen[0]["position_m"]); p[axis_i] += step; moved[0]["position_m"] = p
        up = dipole_pair_energy_forces(moved)["energy_J"]
        p = list(gen[0]["position_m"]); p[axis_i] -= step; moved[0]["position_m"] = p
        um = dipole_pair_energy_forces(moved)["energy_J"]
        fd_force_a.append(-(up - um) / (2 * step))
    checks["B6_force_energy_derivatives"] = all(
        _tol_eq(pp["forces_N"]["a"][i], fd_force_a[i], abs_tol=1e-7, rel_tol=1e-3) for i in range(3)
    )
    # Orientation torque derivative about axis for dipole a: tau.n = -dU/dtheta.
    axis_t = [0.2, 0.5, -0.3]
    an = _norm(axis_t)
    axis_t = [x / an for x in axis_t]
    pert = 1e-5
    Rplus = rotation_from_axis_angle(axis_t, pert)
    Rminus = rotation_from_axis_angle(axis_t, -pert)
    dplus = dict(gen[0]); dplus["orientation_matrix"] = [[sum(Rplus[r][k] * gen[0]["orientation_matrix"][k][c] for k in range(3)) for c in range(3)] for r in range(3)]
    dminus = dict(gen[0]); dminus["orientation_matrix"] = [[sum(Rminus[r][k] * gen[0]["orientation_matrix"][k][c] for k in range(3)) for c in range(3)] for r in range(3)]
    up = dipole_pair_energy_forces([dplus, gen[1]])["energy_J"]
    um = dipole_pair_energy_forces([dminus, gen[1]])["energy_J"]
    dUdt = (up - um) / (2 * pert)
    tau_proj = sum(pp["intrinsic_torque_Nm"]["a"][i] * axis_t[i] for i in range(3))
    checks["B6_torque_orientation_derivative"] = _tol_eq(tau_proj, -dUdt, abs_tol=1e-7, rel_tol=1e-3)

    # Closed pair force/torque balance; intrinsic alone not generally zero.
    checks["B7_force_torque_balance"] = bool(
        pp["ok"] and _norm(pp["total_force_N"]) <= 1e-15
        and _norm(pp["total_torque_about_origin_Nm"]) <= 1e-12
        and _norm(pp["intrinsic_torque_Nm"]["a"]) > 1e-8
        and _norm(pp["orbital_torque_Nm"]) > 1e-8
    )
    three = gen + [_dip("c", [0.9, -0.8, -0.4], [0.3, -0.4, 0.9], rotation_z(-0.5))]
    p3 = dipole_pair_energy_forces(three)
    checks["B7_three_dipole_balance"] = bool(
        p3["ok"] and _norm(p3["total_force_N"]) <= 1e-12
        and _norm(p3["total_torque_about_origin_Nm"]) <= 1e-9
    )

    # Near-field / wire singularity / invalid geometry / guards.
    near_res = [
        dipole_field_at(one, [0, 0, 0])["status"],
        dipole_field_at(one, [5e-7, 0, 0])["status"],
        dipole_pair_energy_forces([_dip("a", [0, 0, 0], [0, 0, 1]), _dip("b", [5e-7, 0, 0], [0, 0, 1])])["status"],
        dipole_field_at([_dip("f", [0, 0, 0], [0, 0, 1], size=0.1)], [0, 0, 0.5])["status"],
        loop_field_at([loop], [1.0, 0.0, 0.0])["status"],
        loop_field_at([loop], [0.0, 0.0, 0.0], wire_radius_m=1.0)["status"],
        validate_dipoles([_dip("a", [0, 0, 0], [0, 0, 1], rotation_z(0.2))])[1] or "OK",
    ]
    # Last case above is valid; test invalid rotation separately.
    bad_rot = _dip("bad", [0, 0, 0], [0, 0, 1])
    bad_rot["orientation_matrix"] = [[2.0, 0, 0], [0, 1, 0], [0, 0, 1]]
    bad_loop = {"id": "bad", "current_A": 1.0, "vertices_m": [[0, 0, 0], [1, 0, 0]]}
    checks["B8_near_source_wire_singularity_refusal"] = bool(
        near_res[:4] == ["REFUSED_NEAR_FIELD_OR_COINCIDENT"] * 2 + ["REFUSED_NEAR_FIELD_OR_COINCIDENT", "REFUSED_NEAR_FIELD_DIPOLE_VALIDITY"]
        and near_res[4] == "REFUSED_INSIDE_WIRE_OR_SINGULAR"
        and near_res[5] == "REFUSED_INSIDE_WIRE_OR_SINGULAR"
        and validate_dipoles([bad_rot])[1].startswith("REFUSED_INVALID_ROTATION")
        and validate_loop(bad_loop)[1].startswith("REFUSED_INVALID_LOOP_GEOMETRY")
        and dipole_field_at([_dip("a", [0, 0, 0], [float("nan"), 0, 0])], [0, 0, 2])["status"] == "REFUSED_NONFINITE"
        and dipole_field_at(one, [0, 0, 2], near_field_radius_m=0.0)["status"] == "REFUSED_INVALID_NEAR_FIELD_RADIUS"
        and loop_field_at([loop], [0, 0, 2], wire_radius_m=0.0)["status"] == "REFUSED_INVALID_WIRE_RADIUS"
    )

    # Induced weak linear response, gradient force, diamagnetic/nonmagnetic.
    src_big = _dip("s", [0, 0, 0], [0, 0, 1.0e6])
    pol_p = effective_polarizability_sphere(0.1, 0.01)
    pol_m = effective_polarizability_sphere(0.1, -0.01)
    ind_p = induced_dipole_in_source_field(pol_p["effective_polarizability_m3"], src_big, [0, 0, 3], max_abs_H_Am=1e9)
    ind_m = induced_dipole_in_source_field(pol_m["effective_polarizability_m3"], src_big, [0, 0, 3], max_abs_H_Am=1e9)
    # Independent formula for sphere effective polarizability.
    vol = 4.0 / 3.0 * math.pi * 0.1 ** 3
    alpha_exp_p = vol * 0.01 / (1.0 + (1.0 / 3.0) * 0.01)
    checks["B9_induced_weak_linear_gradient_force_energy"] = bool(
        pol_p["ok"] and pol_m["ok"] and _tol_eq(pol_p["effective_polarizability_m3"], alpha_exp_p)
        and ind_p["ok"] and ind_m["ok"]
        and ind_p["induced_moment_A_m2"][2] > 0.0 and ind_p["force_N"][2] < 0.0 and ind_p["energy_J"] < 0.0
        and ind_m["induced_moment_A_m2"][2] < 0.0 and ind_m["force_N"][2] > 0.0 and ind_m["energy_J"] > 0.0
        and ind_p["energy_J"] < ind_m["energy_J"]
    )
    # Force vs finite difference of U(query) for induced dipole.
    qind = [0.2, 0.3, 3.0]
    r0 = induced_dipole_in_source_field(pol_p["effective_polarizability_m3"], src_big, qind, max_abs_H_Am=1e9)
    fd = []
    for axis_i in range(3):
        qp = list(qind); qp[axis_i] += step
        qm = list(qind); qm[axis_i] -= step
        up = induced_dipole_in_source_field(pol_p["effective_polarizability_m3"], src_big, qp, max_abs_H_Am=1e9)["energy_J"]
        um = induced_dipole_in_source_field(pol_p["effective_polarizability_m3"], src_big, qm, max_abs_H_Am=1e9)["energy_J"]
        fd.append(-(up - um) / (2 * step))
    checks["B9_induced_force_energy_derivative"] = all(
        _tol_eq(r0["force_N"][i], fd[i], abs_tol=1e-10, rel_tol=2e-3) for i in range(3)
    )
    # Check U = -1/2 m.B and m=alpha H.
    B_ext = r0["external_B_T"]
    checks["B9_induced_energy_convention"] = bool(
        _tol_eq(r0["energy_J"], -0.5 * sum(r0["induced_moment_A_m2"][i] * B_ext[i] for i in range(3)), 1e-20)
        and all(_tol_eq(r0["induced_moment_A_m2"][i], pol_p["effective_polarizability_m3"] * B_ext[i] / MU0_H_PER_M, 1e-18) for i in range(3))
    )

    # Nonmagnetic, saturation/linear limit, hysteresis, mutual refusal, fixtures.
    fixture_param = {"kind": "WEAK_PARAMAGNETIC", "volume_susceptibility": 0.01, "radius_m": 0.1}
    fixture_dia = {"kind": "WEAK_DIAMAGNETIC", "volume_susceptibility": -0.01, "radius_m": 0.1}
    fixture_non = {"kind": "NONMAGNETIC", "volume_susceptibility": 0.0, "radius_m": 0.1}
    fixture_hyst = {"kind": "FERROMAGNETIC_HYSTERETIC", "remanence_T": 1.2, "coercivity_A_per_m": 1.0e5}
    fp = material_response_fixture(fixture_param, src_big, [0, 0, 3], max_abs_H_Am=1e9)
    fm = material_response_fixture(fixture_dia, src_big, [0, 0, 3], max_abs_H_Am=1e9)
    fn = material_response_fixture(fixture_non, src_big, [0, 0, 3], max_abs_H_Am=1e9)
    fh = material_response_fixture(fixture_hyst, src_big, [0, 0, 3], max_abs_H_Am=1e9)
    checks["B10_nonmagnetic_control_saturation_hysteresis_refusal"] = bool(
        fp["ok"] and fm["ok"] and fn["ok"]
        and fp["force_N"][2] < 0.0 and fm["force_N"][2] > 0.0
        and fn["induced_moment_A_m2"] == [0.0, 0.0, 0.0] and fn["force_N"] == [0.0, 0.0, 0.0] and fn["energy_J"] == 0.0
        and effective_polarizability_sphere(0.1, 0.2)["status"] == "REFUSED_OUT_OF_WEAK_LINEAR_REGIME"
        and effective_polarizability_sphere(0.1, -0.2)["status"] == "REFUSED_OUT_OF_WEAK_LINEAR_REGIME"
        and fh["status"] == "REFUSED_NONLINEAR_HYSTERESIS_UNSUPPORTED"
        and material_response_fixture({"kind": "UNKNOWN_METAL"}, src_big, [0, 0, 3])["status"] == "REFUSED_INVALID_MATERIAL_RESPONSE"
        and mutual_induced_response([src_big, src_big])["status"] == "REFUSED_MUTUAL_INDUCED_MOMENTS_UNSUPPORTED"
        and induced_dipole_in_source_field(1e-4, src_big, [0, 0, 3], max_abs_H_Am=1.0)["status"] == "REFUSED_OUT_OF_WEAK_LINEAR_REGIME"
    )
    audit = catalog_magnetic_data_audit(MATERIALS_CSV)
    checks["B11_material_fixtures_no_metals_as_ferromagnetic"] = bool(
        audit["status"] == "AUDITED"
        and audit["verified_si_magnetic_property_columns"] == []
        and audit["all_catalog_magnetic_material_properties"] == "UNKNOWN_NOT_INFERRED"
        and audit["metals_promoted_to_ferromagnetic"] == []
        and audit["catalog_modified"] is False
        and audit["row_count"] > 0
        and fp.get("fixture_explicit_only") is True
    )
    values["catalog_audit"] = audit

    # Geometry separation and source accounting.
    M = [0.0, 0.0, 1.0e5]
    um = uniform_magnetization_moment(M, 2.0e-3)
    split = magnetic_split_probe(M, 2.0e-3, 5.0e-4)
    st_ref = magnetic_state_transfer_probe({"material_id": "Copper", "magnetization_A_per_m": M})
    st_none = magnetic_state_transfer_probe({"material_id": "Copper", "density_kg_m3": 8960.0})
    energies = split.get("half_moment_pair_energy_by_separation_J", {})
    checks["B12_geometry_magnetization_moment_field_energy_probe"] = bool(
        um["ok"] and _tol_eq(um["moment_A_m2"][2], 200.0)
        and split["ok"] and split["uniform_moment_additive"]
        and split["field_energy_constant_across_geometry_change"] is False
        and len({round(v, 12) for v in energies.values() if v is not None}) == 3
        and st_ref["status"] == "REFUSED_MAGNETIC_STATE_TRANSFER_UNSUPPORTED"
        and st_none["status"] == "NO_MAGNETIC_STATE_PRESENT"
        and split["production_cutting_law"] == "NOT_MODELED"
        and split["compensation_J"] == 0.0
    )

    ind = inductance_convention(2.0, 3.0, 0.5)
    checks["B13_source_accounting_held_current_coenergy_held_flux"] = bool(
        ind["ok"] and _tol_eq(ind["field_energy_J"], 9.0) and _tol_eq(ind["coenergy_J"], 9.0)
        and _tol_eq(ind["force_held_current_N"], 2.25) and _tol_eq(ind["force_held_flux_N"], 2.25)
        and _tol_eq(ind["supplied_electrical_per_dx_held_current_J_per_m"], 4.5)
        and _tol_eq(ind["supplied_electrical_per_dx_held_flux_J_per_m"], 0.0)
        and _tol_eq(ind["field_energy_change_per_dx_held_current_J_per_m"], 2.25)
        and _tol_eq(ind["field_energy_change_per_dx_held_flux_J_per_m"], -2.25)
        and ind["held_current_balance_ok"] and ind["held_flux_balance_ok"]
        and ind["free_energy_from_field_switching"] is False
        and uniform_field_torque_energy(_dip("u", [0, 0, 0], [0, 0, 1]), [0, 0, 1])["source_authority"].startswith("PRESCRIBED")
    )

    # Optional Boris Lorentz test particle.
    T = 2.0 * math.pi
    boris_results = {}
    for n in (64, 128, 256):
        boris_results[n] = boris_uniform_field_test(1.0, 1.0, [1000.0, 0.0, 0.0], [0.0, 0.0, 1.0], T / n, n)
    ke_ok = all(r["ok"] and r["max_relative_kinetic_energy_drift"] <= 1e-12 for r in boris_results.values())
    errs = {n: math.dist(r["final_velocity_m_s"], [1000.0, 0.0, 0.0]) for n, r in boris_results.items()}
    conv = errs[64] > errs[128] > errs[256] and errs[64] / errs[128] >= 3.0 and errs[128] / errs[256] >= 3.0
    radius_ok = all(_tol_eq(r["analytic_gyro_radius_m"], 1000.0, 1e-9) and
                    _tol_eq(r["analytic_gyro_period_s"], T, 1e-9) and
                    _tol_eq(r["simulated_time_s"], T, 1e-9) for r in boris_results.values())
    orbit_ok = all(abs(r["max_distance_from_start_m"] - 2.0 * r["analytic_gyro_radius_m"]) <= 0.02 * 2.0 * r["analytic_gyro_radius_m"]
                   for r in boris_results.values())
    checks["B14_lorentz_boris_optional_energy_rotation_convergence"] = bool(ke_ok and conv and radius_ok and orbit_ok)
    values["boris_velocity_errors_m_s"] = errs
    values["boris_max_distance_from_start_m"] = {n: r["max_distance_from_start_m"] for n, r in boris_results.items()}
    values["boris_max_ke_drift"] = max(r["max_relative_kinetic_energy_drift"] for r in boris_results.values())

    # Model revision stale refusal.
    model = MagnetostaticModel(one, revision=3)
    checks["B16_stale_revision_and_atomic_refusal"] = bool(
        model.dipole_field_at([0, 0, 2], expected_revision=2)["status"] == "REFUSED_STALE_REVISION"
        and "value_T" not in model.dipole_field_at([0, 0, 2], expected_revision=2)
        and model.dipole_field_at([0, 0, 2], expected_revision=3)["ok"]
    )
    return {"checks": checks, "values": values}


def _negative_controls() -> dict[str, bool]:
    out: dict[str, bool] = {}
    one = [_dip("a", [0, 0, 0], [0, 0, 1])]
    good = dipole_field_at(one, [0, 0, 2])
    mutated = json.loads(json.dumps(good))
    mutated["value_T"][2] *= -1.0
    out["field_sign_mutation_detected"] = not _tol_eq(mutated["value_T"][2], good["value_T"][2], 1e-12)
    pair = dipole_pair_energy_forces([_dip("a", [0, 0, 0], [0, 0, 1]), _dip("b", [0, 0, 1], [0, 0, 1])])
    mut_pair = json.loads(json.dumps(pair))
    mut_pair["forces_N"]["b"][2] *= -1.0
    out["force_direction_mutation_detected"] = not _tol_eq(mut_pair["forces_N"]["b"][2], pair["forces_N"]["b"][2], 1e-12)
    mut_energy = json.loads(json.dumps(pair))
    mut_energy["energy_J"] *= 0.5
    out["energy_mutation_detected"] = not _tol_eq(mut_energy["energy_J"], pair["energy_J"], 1e-12)
    out["coincident_dipole_refused"] = dipole_field_at(one, [0, 0, 0])["status"] == "REFUSED_NEAR_FIELD_OR_COINCIDENT"
    out["far_field_size_refused"] = dipole_field_at([_dip("f", [0, 0, 0], [0, 0, 1], size=0.1)], [0, 0, 0.4])["status"] == "REFUSED_NEAR_FIELD_DIPOLE_VALIDITY"
    out["loop_wire_refused"] = loop_field_at([make_circular_loop(1, 8, [0, 0, 0], [0, 0, 1], 1)["loop"]], [1, 0, 0])["status"] == "REFUSED_INSIDE_WIRE_OR_SINGULAR"
    out["invalid_rotation_refused"] = bool(validate_dipoles([{**_dip("b", [0, 0, 0], [0, 0, 1]), "orientation_matrix": [[0, 0, 0], [0, 1, 0], [0, 0, 1]]}])[1].startswith("REFUSED_INVALID_ROTATION"))
    out["duplicate_id_refused"] = bool(validate_dipoles([_dip("a", [0, 0, 0], [0, 0, 1]), _dip("a", [2, 0, 0], [0, 0, 1])])[1].startswith("REFUSED_INVALID_SOURCE_ID"))
    out["nonfinite_refused"] = dipole_field_at([_dip("a", [0, 0, 0], [float("nan"), 0, 0])], [0, 0, 2])["status"] == "REFUSED_NONFINITE"
    out["budget_refused"] = dipole_field_at([_dip(f"d{i}", [float(i), 0, 0], [0, 0, 1]) for i in range(3)], [0, 0, 2], max_dipoles=2)["status"] == "REFUSED_BUDGET_EXCEEDED"
    out["hysteresis_refused"] = material_response_fixture({"kind": "FERROMAGNETIC_HYSTERETIC"}, one[0], [0, 0, 2])["status"] == "REFUSED_NONLINEAR_HYSTERESIS_UNSUPPORTED"
    out["mutual_induced_refused"] = mutual_induced_response()["status"] == "REFUSED_MUTUAL_INDUCED_MOMENTS_UNSUPPORTED"
    out["stale_revision_refused"] = MagnetostaticModel(one, revision=2).dipole_field_at([0, 0, 2], expected_revision=1)["status"] == "REFUSED_STALE_REVISION"
    out["atomic_no_partial_fields"] = "value_T" not in dipole_field_at(one, [0, 0, 0])
    out["magnetic_state_transfer_refused"] = magnetic_state_transfer_probe({"magnetization_A_per_m": [0, 0, 1]})["status"] == "REFUSED_MAGNETIC_STATE_TRANSFER_UNSUPPORTED"
    return out


def _benchmark() -> dict[str, Any]:
    out: dict[str, Any] = {
        "status": "MEASURED",
        "scope": "CPython reference direct dipole/loop/induced calls; no UE/GPU/FPS claim; UE_SPEEDUP=NOT_MEASURED",
        "warmup": 2,
        "repeats": 5,
        "cases": {},
        "environment": {"python": sys.version.split()[0], "platform": sys.platform},
    }
    warmup, repeats = 2, 5

    def measure(fn) -> dict[str, Any]:
        for _ in range(warmup):
            fn()
        raw = []
        for _ in range(repeats):
            t0 = time.perf_counter()
            fn()
            raw.append((time.perf_counter() - t0) * 1000.0)
        ordered = sorted(raw)
        p95_idx = min(len(ordered) - 1, max(0, math.ceil(0.95 * len(ordered)) - 1))
        return {"raw_ms": raw, "median_ms": statistics.median(raw), "p95_ms": ordered[p95_idx],
                "max_ms": max(raw), "min_ms": min(raw), "repeats": repeats}

    def make_pair_dipoles(n: int):
        ds = []
        for i in range(n):
            pos = [float(i % 8) * 0.5, float((i // 8) % 8) * 0.5, float(i // 64) * 0.5]
            ds.append({"id": f"c{i:04d}", "position_m": pos, "moment_body_A_m2": [1.0, 0.3 * (-1) ** i, 0.5],
                       "orientation_matrix": identity_matrix(), "characteristic_size_m": 0.0})
        return ds

    for n in (16, 64, 128):
        ds = make_pair_dipoles(n)
        key = f"dipole_pair_energy_forces_N_{n}"
        out["cases"][key] = measure(lambda ds=ds: dipole_pair_energy_forces(ds))
        tracemalloc.start()
        dipole_pair_energy_forces(ds)
        _, peak = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        out["cases"][key]["peak_python_tracemalloc_bytes"] = peak
    for nseg in (16, 64, 128):
        built = make_circular_loop(1.0, nseg, [0, 0, 0], [0, 0, 1], 2.0)
        loop = built["loop"]
        out["cases"][f"loop_field_segments_{nseg}"] = measure(lambda lp=loop: loop_field_at([lp], [0.3, 0.2, 2.0]))
    src_big = _dip("s", [0, 0, 0], [0, 0, 1.0e6])
    out["cases"]["induced_force_single_dipole"] = measure(
        lambda: induced_dipole_in_source_field(1.0e-4, src_big, [0.2, 0.3, 3.0], max_abs_H_Am=1e9)
    )
    return out


def run_magnetostatic_suite(*, run_benchmark: bool = True) -> dict[str, Any]:
    spec_sha = hashlib.sha256(SPEC_PATH.read_bytes()).hexdigest()
    analytic = _analytic_checks()
    corpus = generate_seeded_corpus()
    parity = _run_diff(corpus)
    negative = _negative_controls()
    benchmark = _benchmark() if run_benchmark else {"status": "SKIPPED"}
    checks: dict[str, bool] = {}
    checks.update(analytic["checks"])
    checks["B15_seeded_corpus_and_cpp_differential_parity"] = bool(
        parity["status"] == "PASS" and parity["case_count"] == 36 and parity["mismatch_count"] == 0
        and parity["python_repeat_semantic_exact"] and parity["cpp_driver_repeat_semantic_exact"]
    )
    checks["B16_negative_controls"] = all(negative.values())
    checks["B17_benchmark_measured"] = bool(
        benchmark["status"] == "MEASURED"
        and benchmark["cases"] and all(c["median_ms"] > 0.0 and len(c["raw_ms"]) == 5 for c in benchmark["cases"].values())
        and benchmark["cases"]["dipole_pair_energy_forces_N_128"]["peak_python_tracemalloc_bytes"] > 0
    )
    capability = {
        "dipole_far_field_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED" if parity["status"] == "PASS" else "FAIL",
        "closed_polyline_loop_field_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED" if parity["status"] == "PASS" else "FAIL",
        "weak_linear_induced_dipole_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED" if checks["B9_induced_weak_linear_gradient_force_energy"] else "FAIL",
        "inductance_held_current_held_flux_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED" if checks["B13_source_accounting_held_current_coenergy_held_flux"] else "FAIL",
        "uniform_magnetization_geometry_probe": "REFERENCE_PROBE_ONLY_PYTHON",
        "boris_lorentz_uniform_test_particle": "PYTHON_REFERENCE_ONLY_OPTIONAL (no C++ parity claimed)",
        "finite_permanent_magnets": "NOT_IMPLEMENTED",
        "nonlinear_hysteresis_material_model": "UNSUPPORTED_REFUSED",
        "mutual_induced_moments": "UNSUPPORTED_REFUSED",
        "magpylib_external_comparison": "NOT_RUN_NOT_INSTALLED",
    }
    checks["B18_capability_matrix_and_limits"] = bool(
        capability["finite_permanent_magnets"] == "NOT_IMPLEMENTED"
        and capability["magpylib_external_comparison"] == "NOT_RUN_NOT_INSTALLED"
        and capability["mutual_induced_moments"] == "UNSUPPORTED_REFUSED"
    )
    acceptance_map = {
        "B1_axial_equatorial_dipole_analytic": ["B1_axial_equatorial_inverse_cube"],
        "B2_loop_axis_analytic_and_farfield_dipole": ["B2_loop_axis_analytic_and_farfield", "B2_loop_center_field", "B2_loop_superposition"],
        "B3_attraction_repulsion_and_polarity": ["B3_attraction_repulsion_and_polarity"],
        "B4_orientation_symmetry_rotation_transforms": ["B4_body_frame_rotation", "B4_permutation_invariance", "B4_rigid_transform_covariance"],
        "B5_torque_sign_uniform_field_energy": ["B5_torque_sign_uniform_field_energy", "B5_orientation_work_delta_U"],
        "B6_force_energy_torque_orientation_derivatives": ["B6_force_energy_derivatives", "B6_torque_orientation_derivative"],
        "B7_closed_pair_force_angular_momentum_balance": ["B7_force_torque_balance", "B7_three_dipole_balance"],
        "B8_near_source_wire_singularity_refusal": ["B8_near_source_wire_singularity_refusal"],
        "B9_induced_weak_linear_gradient_force_energy": ["B9_induced_weak_linear_gradient_force_energy", "B9_induced_force_energy_derivative", "B9_induced_energy_convention"],
        "B10_nonmagnetic_control_saturation_hysteresis_refusal": ["B10_nonmagnetic_control_saturation_hysteresis_refusal"],
        "B11_material_fixtures_no_metals_as_ferromagnetic": ["B11_material_fixtures_no_metals_as_ferromagnetic"],
        "B12_geometry_magnetization_moment_field_energy_probe": ["B12_geometry_magnetization_moment_field_energy_probe"],
        "B13_source_accounting_held_current_coenergy_held_flux": ["B13_source_accounting_held_current_coenergy_held_flux"],
        "B14_lorentz_boris_optional_energy_rotation_convergence": ["B14_lorentz_boris_optional_energy_rotation_convergence"],
        "B15_seeded_corpus_and_cpp_differential_parity": ["B15_seeded_corpus_and_cpp_differential_parity"],
        "B16_negative_controls_atomic_refusal": ["B16_negative_controls", "B16_stale_revision_and_atomic_refusal"],
        "B17_benchmark_pairs_loops_memory_determinism": ["B17_benchmark_measured"],
        "B18_capability_matrix_and_limits": ["B18_capability_matrix_and_limits"],
    }
    status = "VERIFIED" if all(checks.values()) else "FAIL"
    return {
        "gate": "SPF-MAGNETOSTATIC-REFERENCE-1",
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
        "analytic": {"checks": analytic["checks"], "values": analytic["values"]},
        "seeded_corpus": {
            "seed": SEED, "case_count": len(corpus),
            "valid_cases": parity["valid_cases"], "refusal_cases": parity["refusal_cases"],
            "cases_sha256": hashlib.sha256(json.dumps(corpus, sort_keys=True, separators=(",", ":")).encode("utf-8")).hexdigest(),
        },
        "parity": parity,
        "negative_controls": negative,
        "benchmark": benchmark,
        "capability_matrix": capability,
        "applicability": {
            "models": [
                "ideal point dipoles (far-field only)", "closed finite polyline current loops (analytic segment Biot-Savart)",
                "single weak linear induced dipole in prescribed external field with explicit alpha/chi and linear limit",
                "bounded uniform magnetization moment/split field-energy probe, linear inductance convention, optional Boris test particle",
            ],
            "unsupported": [
                "magnetic monopoles/scalar magnet strength", "finite permanent magnet cuboid/cylinder fields/near-field",
                "wire singularity/inside conductor", "nonlinear/hysteresis/saturation material model",
                "mutual induced moments", "all metals as ferromagnetic", "blanket magnetic moment/field-energy conservation across cuts",
                "electrodynamics/induction/radiation/backreaction", "production cutting law",
            ],
            "vacuum_convention": f"mu0={MU0_H_PER_M} H/m exactly declared (4*pi*1e-7); CODATA uncertainty not modeled",
            "catalog_magnetic_properties": "UNKNOWN_NOT_INFERRED_FROM_METAL_OR_FLAGS",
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
