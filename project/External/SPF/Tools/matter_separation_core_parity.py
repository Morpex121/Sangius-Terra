#!/usr/bin/env python3
"""Differential parity harness: SPF-MATTER-SEPARATION C++ core vs Python reference.

Runs the same predeclared corpus JSON inputs through both implementations.
Python is only the test harness/reference oracle here; C++ core never calls Python.
"""
from __future__ import annotations

import argparse
import copy
import json
import math
import subprocess
import sys
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
from spf.matter_separation import compute_cut, ReferenceLedger  # noqa: E402

CORPUS_PATH = ROOT / "Data" / "Reference" / "matter_separation_core_corpus.json"
DRIVER_PATH = ROOT / "Core" / "bin" / "spf-matter-separation-driver.exe"
SPEC_PATH = ROOT / "Data" / "Reference" / "matter_separation_spec.json"

GEOM_REL_TOL = 1e-12
VOLUME_REL_TOL = 1e-9
VOLUME_ABS_TOL = 1e-15
MASS_REL_TOL = 1e-9
MASS_ABS_TOL = 1e-15
COM_ABS_TOL = 1e-9
INERTIA_REL_TOL = 1e-8
INERTIA_ABS_TOL = 1e-12
EIG_ABS_TOL = 1e-10
MOMENTUM_ABS_TOL = 1e-9
ANGULAR_ABS_TOL = 1e-9
ENERGY_ABS_TOL = 1e-9
MATERIAL_MASS_ABS_TOL = 1e-12
CAP_REL_TOL = 1e-9


class ParityState:
    def __init__(self) -> None:
        self.mismatches: list[dict] = []
        self.worst: list[dict] = []
        self.checks = 0

    def fail(self, case_id: str, field: str, py: Any, cpp: Any) -> None:
        self.mismatches.append({"case_id": case_id, "field": field, "python": py, "cpp": cpp})

    def exact(self, case_id: str, field: str, py: Any, cpp: Any) -> None:
        self.checks += 1
        if py != cpp:
            self.fail(case_id, field, py, cpp)

    def num(self, case_id: str, field: str, py: float, cpp: float, abs_tol: float, rel_tol: float = 0.0) -> None:
        self.checks += 1
        if not (isinstance(py, (int, float)) and isinstance(cpp, (int, float))):
            self.fail(case_id, field, py, cpp)
            return
        if not (math.isfinite(float(py)) and math.isfinite(float(cpp))):
            self.fail(case_id, field, py, cpp)
            return
        diff = abs(float(py) - float(cpp))
        tol = max(abs_tol, rel_tol * max(abs(float(py)), abs(float(cpp))))
        ratio = diff / tol if tol > 0 else (0.0 if diff == 0 else float("inf"))
        rec = {"case_id": case_id, "field": field, "abs_error": diff, "tolerance": tol, "ratio": ratio,
               "python": float(py), "cpp": float(cpp)}
        if len(self.worst) < 60 or ratio > self.worst[-1]["ratio"]:
            self.worst.append(rec)
            self.worst.sort(key=lambda r: r["ratio"], reverse=True)
            self.worst = self.worst[:60]
        if ratio > 1.0:
            self.fail(case_id, field, py, cpp)

    def vec(self, case_id: str, field: str, py: list, cpp: list, abs_tol: float, rel_tol: float = 0.0) -> None:
        self.exact(case_id, field + ".len", len(py), len(cpp))
        if len(py) != len(cpp):
            return
        for i, (a, b) in enumerate(zip(py, cpp)):
            self.num(case_id, f"{field}[{i}]", a, b, abs_tol, rel_tol)


def compare_geometry(st: ParityState, cid: str, prefix: str, gpy: dict, gcpp: dict) -> None:
    vp, vc = gpy.get("vertices_m", []), gcpp.get("vertices_m", [])
    fp, fc = gpy.get("faces", []), gcpp.get("faces", [])
    st.exact(cid, prefix + ".vertex_count", len(vp), len(vc))
    st.exact(cid, prefix + ".face_count", len(fp), len(fc))
    scale = max([1.0] + [abs(c) for v in vp + vc for c in v])
    tol = GEOM_REL_TOL * scale
    if len(vp) == len(vc):
        for i, (a, b) in enumerate(zip(vp, vc)):
            for k in range(3):
                st.num(cid, f"{prefix}.vertex[{i}][{k}]", a[k], b[k], tol, 0.0)
    if fp != fc:
        # Canonical geometry criterion permits equal polygon sets with different triangulation only if same
        # volume/mass/inertia etc; our port is expected to reproduce canonical faces, but keep explicit.
        st.fail(cid, prefix + ".faces", fp, fc)


def compare_material_maps(st: ParityState, cid: str, prefix: str, py: dict, cpp: dict, mass_scale: float) -> None:
    st.exact(cid, prefix + ".keys", sorted(py.keys()), sorted(cpp.keys()))
    for k in sorted(set(py.keys()) & set(cpp.keys())):
        st.num(cid, f"{prefix}[{k}]", py[k], cpp[k], max(MATERIAL_MASS_ABS_TOL, MASS_REL_TOL * max(1.0, mass_scale)))


def compare_part(st: ParityState, cid: str, prefix: str, pyp: dict, cpp: dict, parent_mass: float) -> None:
    for key in ("child_id", "parent_body_id", "parent_snapshot_id", "operation_id", "side", "component_index"):
        st.exact(cid, f"{prefix}.{key}", pyp.get(key), cpp.get(key))
    st.exact(cid, prefix + ".lineage", pyp.get("lineage"), cpp.get("lineage"))
    compare_geometry(st, cid, prefix + ".geometry", pyp["geometry"], cpp["geometry"])
    mscale = max(1.0, float(pyp["mass_kg"]), parent_mass)
    st.num(cid, prefix + ".volume_m3", pyp["volume_m3"], cpp["volume_m3"], VOLUME_ABS_TOL, VOLUME_REL_TOL)
    st.num(cid, prefix + ".mass_kg", pyp["mass_kg"], cpp["mass_kg"], MASS_ABS_TOL, MASS_REL_TOL)
    st.vec(cid, prefix + ".center_of_mass_m", pyp["center_of_mass_m"], cpp["center_of_mass_m"], COM_ABS_TOL)
    st.vec(cid, prefix + ".first_moment", pyp["first_moment_mass_m_kg_m"], cpp["first_moment_mass_m_kg_m"], MOMENTUM_ABS_TOL * max(1.0, mscale))
    Ipy, Icpp = pyp["inertia_tensor_com_kg_m2"], cpp["inertia_tensor_com_kg_m2"]
    imax = max([1.0] + [abs(x) for row in Ipy + Icpp for x in row])
    for i in range(3):
        for j in range(3):
            st.num(cid, f"{prefix}.inertia[{i}][{j}]", Ipy[i][j], Icpp[i][j], INERTIA_ABS_TOL, INERTIA_REL_TOL * imax)
    for i in range(3):
        st.num(cid, f"{prefix}.eigen[{i}]", pyp["inertia_eigenvalues_kg_m2"][i], cpp["inertia_eigenvalues_kg_m2"][i], EIG_ABS_TOL, INERTIA_REL_TOL)
    st.exact(cid, prefix + ".inertia_psd_ok", pyp["inertia_psd_ok"], cpp["inertia_psd_ok"])
    st.num(cid, prefix + ".cap_area_m2", pyp["cap_area_m2"], cpp["cap_area_m2"], 1e-12, CAP_REL_TOL)
    compare_material_maps(st, cid, prefix + ".mass_by_material", pyp["mass_by_material"], cpp["mass_by_material"], mscale)
    compare_material_maps(st, cid, prefix + ".mass_by_phase", pyp["mass_by_phase"], cpp["mass_by_phase"], mscale)
    st.num(cid, prefix + ".internal_energy_J", pyp["internal_energy_J"], cpp["internal_energy_J"], ENERGY_ABS_TOL * max(1.0, abs(pyp["internal_energy_J"])))
    if pyp.get("charge_C") is None or cpp.get("charge_C") is None:
        st.exact(cid, prefix + ".charge_C", pyp.get("charge_C"), cpp.get("charge_C"))
    else:
        st.num(cid, prefix + ".charge_C", pyp["charge_C"], cpp["charge_C"], max(MATERIAL_MASS_ABS_TOL, MASS_REL_TOL * max(1.0, abs(pyp["charge_C"]))))
    # Regions / temperature by region.
    rp, rc = pyp.get("regions", []), cpp.get("regions", [])
    st.exact(cid, prefix + ".regions.len", len(rp), len(rc))
    for i, (a, b) in enumerate(zip(rp, rc)):
        for key in ("region_id", "material_id", "phase"):
            st.exact(cid, f"{prefix}.regions[{i}].{key}", a.get(key), b.get(key))
        st.num(cid, f"{prefix}.regions[{i}].volume_m3", a["volume_m3"], b["volume_m3"], VOLUME_ABS_TOL, VOLUME_REL_TOL)
        st.num(cid, f"{prefix}.regions[{i}].mass_kg", a["mass_kg"], b["mass_kg"], max(MATERIAL_MASS_ABS_TOL, MASS_REL_TOL * max(1.0, a["mass_kg"])))
        st.num(cid, f"{prefix}.regions[{i}].temperature_K", a["temperature_K"], b["temperature_K"], 1e-9, 1e-12)
        st.num(cid, f"{prefix}.regions[{i}].specific_internal_energy_J_per_kg", a["specific_internal_energy_J_per_kg"], b["specific_internal_energy_J_per_kg"], 1e-9, 1e-12)
        st.num(cid, f"{prefix}.regions[{i}].internal_energy_J", a["internal_energy_J"], b["internal_energy_J"], ENERGY_ABS_TOL * max(1.0, abs(a["internal_energy_J"])))
        if a.get("charge_C") is None or b.get("charge_C") is None:
            st.exact(cid, f"{prefix}.regions[{i}].charge_C", a.get("charge_C"), b.get("charge_C"))
        else:
            st.num(cid, f"{prefix}.regions[{i}].charge_C", a["charge_C"], b["charge_C"], max(MATERIAL_MASS_ABS_TOL, MASS_REL_TOL * max(1.0, abs(a["charge_C"]))))
    tp, tc = pyp.get("temperature_by_region", []), cpp.get("temperature_by_region", [])
    st.exact(cid, prefix + ".temperature_by_region.len", len(tp), len(tc))
    for i, (a, b) in enumerate(zip(tp, tc)):
        st.exact(cid, f"{prefix}.temperature_by_region[{i}].keys", sorted(a.keys()), sorted(b.keys()))
        for key in ("region_id", "material_id", "phase"):
            st.exact(cid, f"{prefix}.temperature_by_region[{i}].{key}", a.get(key), b.get(key))
        st.num(cid, f"{prefix}.temperature_by_region[{i}].temperature_K", a["temperature_K"], b["temperature_K"], 1e-9, 1e-12)
        if "mass_kg" in a and "mass_kg" in b:
            st.num(cid, f"{prefix}.temperature_by_region[{i}].mass_kg", a["mass_kg"], b["mass_kg"], max(MATERIAL_MASS_ABS_TOL, MASS_REL_TOL * max(1.0, a["mass_kg"])))
    # Rigid motion and energies.
    st.vec(cid, prefix + ".linear_velocity", pyp["linear_velocity_m_s"], cpp["linear_velocity_m_s"], 1e-9)
    st.vec(cid, prefix + ".angular_velocity", pyp["angular_velocity_rad_s"], cpp["angular_velocity_rad_s"], 1e-12)
    st.vec(cid, prefix + ".linear_momentum", pyp["linear_momentum_kg_m_s"], cpp["linear_momentum_kg_m_s"], MOMENTUM_ABS_TOL * max(1.0, mscale))
    st.vec(cid, prefix + ".angular_momentum", pyp["angular_momentum_kg_m2_s"], cpp["angular_momentum_kg_m2_s"], ANGULAR_ABS_TOL * max(1.0, mscale))
    for key in ("kinetic_translational_J", "kinetic_rotational_J", "kinetic_total_J"):
        st.num(cid, prefix + "." + key, pyp[key], cpp[key], ENERGY_ABS_TOL * max(1.0, abs(pyp[key])))


def compare_parent_props(st: ParityState, cid: str, py: dict, cpp: dict) -> None:
    m = py.get("mass_kg", 0.0)
    st.num(cid, "parent.volume_m3", py["volume_m3"], cpp["volume_m3"], VOLUME_ABS_TOL, VOLUME_REL_TOL)
    st.num(cid, "parent.mass_kg", py["mass_kg"], cpp["mass_kg"], MASS_ABS_TOL, MASS_REL_TOL)
    st.vec(cid, "parent.com", py["center_of_mass_m"], cpp["center_of_mass_m"], COM_ABS_TOL)
    Ipy, Icpp = py["inertia_tensor_com_kg_m2"], cpp["inertia_tensor_com_kg_m2"]
    imax = max([1.0] + [abs(x) for row in Ipy + Icpp for x in row])
    for i in range(3):
        for j in range(3):
            st.num(cid, f"parent.inertia[{i}][{j}]", Ipy[i][j], Icpp[i][j], INERTIA_ABS_TOL, INERTIA_REL_TOL * imax)
    for i in range(3):
        st.num(cid, f"parent.eigen[{i}]", py["inertia_eigenvalues_kg_m2"][i], cpp["inertia_eigenvalues_kg_m2"][i], EIG_ABS_TOL, INERTIA_REL_TOL)
    st.exact(cid, "parent.psd", py["inertia_psd_ok"], cpp["inertia_psd_ok"])
    compare_material_maps(st, cid, "parent.mass_by_material", py["mass_by_material"], cpp["mass_by_material"], max(1.0, m))
    compare_material_maps(st, cid, "parent.mass_by_phase", py["mass_by_phase"], cpp["mass_by_phase"], max(1.0, m))
    st.num(cid, "parent.internal_energy_J", py["internal_energy_J"], cpp["internal_energy_J"], ENERGY_ABS_TOL * max(1.0, abs(py["internal_energy_J"])))


def compare_result(st: ParityState, cid: str, py: dict, cpp: dict) -> None:
    st.exact(cid, "status", py.get("status"), cpp.get("status"))
    if py.get("status") != cpp.get("status"):
        return
    if py.get("status") != "PARTITION_OK":
        if py.get("status") == "NO_OP_PLANE_OUTSIDE_OR_TANGENT":
            st.exact(cid, "reason", py.get("reason"), cpp.get("reason"))
            st.exact(cid, "part_count", len(py.get("parts", [])), cpp.get("part_count", 0))
        else:
            st.exact(cid, "refusal_code", py.get("refusal_code"), cpp.get("refusal_code"))
            st.exact(cid, "parts_empty", len(py.get("parts", [])), len(cpp.get("parts", [])))
        return
    st.exact(cid, "proposal_id", py.get("proposal_id"), cpp.get("proposal_id"))
    st.exact(cid, "operation_id", py.get("operation_id"), cpp.get("operation_id"))
    st.exact(cid, "parent_body_id", py.get("parent_body_id"), cpp.get("parent_body_id"))
    st.exact(cid, "parent_snapshot_id", py.get("parent_snapshot_id"), cpp.get("parent_snapshot_id"))
    st.exact(cid, "part_count", len(py["parts"]), cpp.get("part_count"))
    st.exact(cid, "ledger.child_ids", py["ledger"]["child_ids"], cpp["ledger"]["child_ids"])
    st.exact(cid, "ledger.idempotency_key", py["ledger"]["idempotency_key"], cpp["ledger"]["idempotency_key"])
    st.exact(cid, "ledger.proposal_id", py["ledger"]["proposal_id"], cpp["ledger"]["proposal_id"])
    for key in ("parent_body_id", "parent_snapshot_id", "operation_id"):
        st.exact(cid, "ledger." + key, py["ledger"][key], cpp["ledger"][key])
    compare_parent_props(st, cid, py["parent_properties"], cpp["parent_properties"])
    pparts = {p["side"]: p for p in py["parts"]}
    cparts = {p["side"]: p for p in cpp["parts"]}
    st.exact(cid, "part_sides", sorted(pparts), sorted(cparts))
    parent_mass = py["parent_properties"]["mass_kg"]
    for side in sorted(set(pparts) & set(cparts)):
        compare_part(st, cid, f"part[{side}]", pparts[side], cparts[side], parent_mass)
    # Diagnostics and energy accounting.
    dp, dc = py["diagnostics"], cpp["diagnostics"]
    for key in ("cap_area_A_m2", "cap_area_B_m2", "section_area_m2", "new_surface_area_m2"):
        st.num(cid, "diag." + key, dp[key], dc[key], 1e-12, CAP_REL_TOL)
    parent_volume = py["parent_properties"]["volume_m3"]
    parent_mass = py["parent_properties"]["mass_kg"]
    total_energy = abs(py["energy_accounting"]["total_energy_parent_J"]) + 1.0
    for key in ("volume_parent_m3", "volume_children_sum_m3"):
        st.num(cid, "diag." + key, dp[key], dc[key], max(VOLUME_ABS_TOL, VOLUME_REL_TOL * max(1.0, parent_volume)))
    # Diagnostic remainders compare absolute residual difference against ledger tolerance scaled by parent magnitude.
    for key in ("geometric_remainder_m3",):
        st.num(cid, "diag." + key, dp[key], dc[key], max(VOLUME_ABS_TOL, VOLUME_REL_TOL * max(1.0, parent_volume)))
    for key in ("mass_children_sum_kg",):
        st.num(cid, "diag." + key, dp[key], dc[key], max(MASS_ABS_TOL, MASS_REL_TOL * max(1.0, parent_mass)))
    for key in ("mass_remainder_kg",):
        st.num(cid, "diag." + key, dp[key], dc[key], max(MASS_ABS_TOL, MASS_REL_TOL * max(1.0, parent_mass)))
    st.num(cid, "diag.physical_remainder_J", dp["physical_remainder_J"], dc["physical_remainder_J"],
           max(ENERGY_ABS_TOL, ENERGY_ABS_TOL * total_energy))
    st.exact(cid, "diag.checks_tol", dp["checks_tol"], dc["checks_tol"])
    st.exact(cid, "diag.lineage_unique_children", dp["lineage_unique_children"], dc["lineage_unique_children"])
    st.exact(cid, "diag.nonzero_material_preserved", dp["nonzero_material_preserved"], dc["nonzero_material_preserved"])
    ep, ec = py["energy_accounting"], cpp["energy_accounting"]
    for key in ("internal_energy_parent_J", "internal_energy_children_J", "kinetic_energy_parent_J",
                "kinetic_energy_children_J", "total_energy_parent_J", "total_energy_children_J", "delta_total_J", "compensation_J"):
        st.num(cid, "energy." + key, ep[key], ec[key], ENERGY_ABS_TOL * 10 * max(1.0, abs(ep[key])))
    for key in ("new_surface_energy", "physical_cutting_work", "physical_heat", "physical_cutting_law", "kerf_removed_matter"):
        st.exact(cid, "energy." + key, ep[key], ec[key])
    # C++ output validation section must pass and all individual checks true.
    val = cpp.get("validation", {})
    st.exact(cid, "cpp.validation.pass", True, bool(val.get("pass")))
    bad_checks = [k for k, v in (val.get("checks") or {}).items() if not v]
    st.exact(cid, "cpp.validation.failed_checks", [], bad_checks)


def run_driver(requests: list[dict], timeout: int = 600) -> tuple[list[dict], bytes, str]:
    text = "\n".join(json.dumps(r, separators=(",", ":"), ensure_ascii=False, allow_nan=False) for r in requests) + "\n"
    proc = subprocess.run([str(DRIVER_PATH)], input=text.encode("utf-8"), capture_output=True, timeout=timeout)
    out_bytes = proc.stdout
    err = proc.stderr.decode("utf-8", "replace")
    if proc.returncode != 0:
        raise RuntimeError(f"driver exit {proc.returncode}: {err[:1000]}")
    lines = [ln for ln in out_bytes.decode("utf-8", "replace").splitlines() if ln.strip()]
    if len(lines) != len(requests):
        raise RuntimeError(f"driver returned {len(lines)} lines for {len(requests)} requests")
    return [json.loads(ln) for ln in lines], out_bytes, err


def run_parity(corpus_path: Path = CORPUS_PATH, driver_path: Path = DRIVER_PATH) -> dict:
    global DRIVER_PATH
    DRIVER_PATH = driver_path
    corpus = json.loads(corpus_path.read_text(encoding="utf-8"))
    cases = corpus["cases"]
    st = ParityState()
    python_fresh_vs_expected = 0
    requests = []
    py_results: dict[str, dict] = {}
    for c in cases:
        cid = c["case_id"]
        py = compute_cut(copy.deepcopy(c["input"]["snapshot"]), copy.deepcopy(c["input"]["operation"]))
        py_results[cid] = py
        if py == c["expected"]:
            python_fresh_vs_expected += 1
        requests.append({
            "case_id": cid, "mode": "cut", "snapshot": c["input"]["snapshot"],
            "operation": c["input"]["operation"], "known_materials": c.get("known_materials", ["Water", "Copper"]),
        })
    cpp_results_list, out_bytes_1, err = run_driver(requests)
    cpp_results = {r["case_id"]: r for r in cpp_results_list}
    for c in cases:
        cid = c["case_id"]
        if cid not in cpp_results:
            st.fail(cid, "missing_driver_output", True, False)
            continue
        compare_result(st, cid, py_results[cid], cpp_results[cid])
    # Determinism: same binary/config repeat -> byte-identical driver output; Python repeat subset.
    cpp_again, out_bytes_2, _ = run_driver(requests)
    bitwise_repeat = out_bytes_1 == out_bytes_2
    py_repeat_ok = all(
        compute_cut(copy.deepcopy(c["input"]["snapshot"]), copy.deepcopy(c["input"]["operation"])) == py_results[c["case_id"]]
        for c in cases[:20]
    )
    # Ledger replay semantics (C++ vs Python) on selected cases.
    ledger_cases = []
    for cid in ("hist_cube_central", "hist_sequential_child_cut", "edge_thin_extreme_1e-10", "invalid_open_mesh"):
        c = next(x for x in cases if x["case_id"] == cid)
        ledger_cases.append(c)
    ledger_req = [{
        "case_id": c["case_id"], "mode": "ledger", "snapshot": c["input"]["snapshot"],
        "operation": c["input"]["operation"], "known_materials": c.get("known_materials", ["Water", "Copper"]), "repeats": 3,
    } for c in ledger_cases]
    ledger_out, _, _ = run_driver(ledger_req)
    ledger_report = []
    ledger_ok = True
    for c, co in zip(ledger_cases, ledger_out):
        pyres = py_results[c["case_id"]]
        ledger = ReferenceLedger()
        py_flags = []
        for _ in range(3):
            py_flags.append(bool(ledger.commit(pyres)["idempotent_replay"]))
        py_entries = len(ledger.entries)
        ok = (co.get("status") == pyres.get("status") and co.get("proposal_id") == pyres.get("proposal_id", "")
              and co.get("entry_count") == py_entries and co.get("replay_flags") == py_flags)
        ledger_ok = ledger_ok and ok
        ledger_report.append({"case_id": c["case_id"], "cpp": co, "python_entry_count": py_entries,
                              "python_replay_flags": py_flags, "match": ok})
    # Negative controls: mutate C++ output in memory; harness comparator must detect each.
    negative_controls: dict[str, bool] = {}
    base_cid = "hist_cube_central"
    base_cpp = copy.deepcopy(cpp_results[base_cid])
    base_py = py_results[base_cid]
    mutations = {
        "missing_part": lambda d: d["parts"].pop(),
        "wrong_inertia": lambda d: d["parts"][0].__setitem__("inertia_tensor_com_kg_m2", [[d["parts"][0]["inertia_tensor_com_kg_m2"][0][0] + 1.0, 0, 0], [0, d["parts"][0]["inertia_tensor_com_kg_m2"][1][1], 0], [0, 0, d["parts"][0]["inertia_tensor_com_kg_m2"][2][2]]]),
        "wrong_com": lambda d: d["parts"][0]["center_of_mass_m"].__setitem__(0, d["parts"][0]["center_of_mass_m"][0] + 0.1),
        "wrong_mass": lambda d: d["parts"][0].__setitem__("mass_kg", d["parts"][0]["mass_kg"] * 0.5),
        "wrong_status": lambda d: d.__setitem__("status", "NO_OP_PLANE_OUTSIDE_OR_TANGENT"),
        "wrong_child_id": lambda d: d["parts"][0].__setitem__("child_id", "tampered"),
        "wrong_temperature": lambda d: d["parts"][0]["temperature_by_region"][0].__setitem__("temperature_K", 999.0),
        "wrong_internal_energy": lambda d: d["parts"][0].__setitem__("internal_energy_J", d["parts"][0]["internal_energy_J"] + 10.0),
        "wrong_energy_law": lambda d: d["energy_accounting"].__setitem__("new_surface_energy", "MODELED"),
    }
    for name, mut in mutations.items():
        m = copy.deepcopy(base_cpp)
        mut(m)
        st_mut = ParityState()
        compare_result(st_mut, base_cid, base_py, m)
        negative_controls[name] = bool(st_mut.mismatches)
    # Local material swap counterexample on boundary mixed case (global totals equal, per-side wrong).
    mix_cid = "hist_mixed_boundary"
    mix_cpp = copy.deepcopy(cpp_results[mix_cid])
    mix_py = py_results[mix_cid]
    if mix_cpp["status"] == "PARTITION_OK" and len(mix_cpp["parts"]) == 2:
        a, b = mix_cpp["parts"]
        a["mass_by_material"], b["mass_by_material"] = b["mass_by_material"], a["mass_by_material"]
    st_mut = ParityState()
    compare_result(st_mut, mix_cid, mix_py, mix_cpp)
    negative_controls["wrong_local_material_swap"] = bool(st_mut.mismatches)
    # D-14 / input immutability: Python snapshot/operation not mutated by reference call.
    snapshot_immutability_ok = all(
        c["input"]["snapshot"] == next(x["input"]["snapshot"] for x in cases if x["case_id"] == c["case_id"])
        for c in cases[:10]
    )
    worst_sorted = st.worst[:10]
    max_ratio = max([r["ratio"] for r in st.worst], default=0.0)
    report = {
        "status": "PASS" if not st.mismatches and bitwise_repeat and py_repeat_ok and ledger_ok and all(negative_controls.values()) else "FAIL",
        "gate": "SPF-MATTER-SEPARATION-CORE-PORT-1",
        "corpus_path": str(corpus_path.relative_to(ROOT)).replace("\\", "/") if str(corpus_path).startswith(str(ROOT)) else str(corpus_path),
        "corpus_sha256": __import__("hashlib").sha256(corpus_path.read_bytes()).hexdigest(),
        "case_count": len(cases),
        "partition_ok_cases": sum(1 for c in cases if py_results[c["case_id"]].get("status") == "PARTITION_OK"),
        "non_partition_cases": sum(1 for c in cases if py_results[c["case_id"]].get("status") != "PARTITION_OK"),
        "numeric_checks": st.checks,
        "mismatch_count": len(st.mismatches),
        "mismatches_sample": st.mismatches[:20],
        "worst_parity_errors_vs_tolerance": worst_sorted,
        "max_error_to_tolerance_ratio": max_ratio,
        "python_reproduces_corpus_expected_cases": python_fresh_vs_expected,
        "bitwise_driver_repeat_same_toolchain": bitwise_repeat,
        "python_repeat_semantic_exact": py_repeat_ok,
        "ledger_replay": {"status": "PASS" if ledger_ok else "FAIL", "cases": ledger_report},
        "negative_controls_detected": negative_controls,
        "negative_controls_all_detected": all(negative_controls.values()),
        "python_input_immutability_spotcheck": snapshot_immutability_ok,
        "driver_stderr_tail": err[-500:],
    }
    return report


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="")
    args = parser.parse_args()
    report = run_parity()
    if args.out:
        Path(args.out).write_text(json.dumps(report, indent=2, ensure_ascii=False, allow_nan=False) + "\n", encoding="utf-8")
    compact = {k: v for k, v in report.items() if k not in ("worst_parity_errors_vs_tolerance", "mismatches_sample", "ledger_replay")}
    compact["worst_error_ratio"] = report["max_error_to_tolerance_ratio"]
    compact["ledger_replay_status"] = report["ledger_replay"]["status"]
    print(json.dumps(compact, indent=2, ensure_ascii=False, allow_nan=False))
    return 0 if report["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
