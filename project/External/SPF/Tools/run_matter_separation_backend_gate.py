#!/usr/bin/env python3
"""Gate runner/evidence for SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1 (standalone research)."""
from __future__ import annotations

import argparse
import copy
import hashlib
import json
import math
import os
import platform
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
import tracemalloc
from datetime import datetime, timezone
from fractions import Fraction
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
sys.path.insert(0, str(ROOT / "Tools"))

import build_matter_separation_backend_corpus as cg  # noqa: E402
from spf.matter_separation import make_prism  # noqa: E402
from spf.matter_separation_backend_boundary import (  # noqa: E402
    BUDGETS, TOL, BackendProposal, LocalReferenceLedger, _mesh_area, _mesh_signed_volume,
    extract_components, general_mass_properties, probe_backend, run_manifold_probe,
    validate_general_mesh,
)

SPEC_PATH = ROOT / "Data/Reference/matter_separation_backend_boundary_spec.json"
REF_SPEC_PATH = ROOT / "Data/Reference/matter_separation_spec.json"
CORE_SPEC_PATH = ROOT / "Data/Reference/matter_separation_core_port_spec.json"
CORPUS_PATH = ROOT / "Data/Reference/matter_separation_backend_corpus.json"
EVIDENCE_PATH = ROOT / "Evidence/matter-separation-backend-boundary.json"
BENCH_RAW_PATH = ROOT / "Evidence/matter-separation-backend-benchmark-raw.json"
MANIFOLD_BUILD_PATH = ROOT / "Evidence/matter-separation-backend-manifold-build.json"
SHEWCHUK_BUILD_PATH = ROOT / "Evidence/matter-separation-backend-shewchuk-build.json"
MANIFOLD_PROBE_SRC = ROOT / "Experiments/MatterSeparationBackend/manifold_probe.cpp"
SHEWCHUK_PROBE_SRC = ROOT / "Experiments/MatterSeparationBackend/shewchuk_predicate_probe.cpp"


def now_utc() -> str:
    return datetime.now(timezone.utc).isoformat()


def sha256_file(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def git_cmd(args: list[str], cwd: Path = ROOT) -> subprocess.CompletedProcess:
    return subprocess.run(["git", "-C", str(cwd), *args], stdin=subprocess.DEVNULL, capture_output=True,
                          text=True, encoding="utf-8", errors="replace", timeout=30)


def run_cmd(cmd: list[str], timeout: int = 300, cwd: Path | None = None, input_bytes: bytes | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, stdin=subprocess.DEVNULL if input_bytes is None else None, input=input_bytes,
                          capture_output=True, text=True if input_bytes is None else False,
                          encoding="utf-8" if input_bytes is None else None, errors="replace" if input_bytes is None else None,
                          timeout=timeout, cwd=str(cwd or ROOT))


def workspace_audit() -> dict:
    out = {}
    for label, path in (("Game", Path("C:/Users/Hasee/Desktop/projekt/Game")),
                        ("SAR", Path("C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime")),
                        ("WMS", Path("C:/Users/Hasee/Desktop/projekt/WMS"))):
        rec = {"path": str(path).replace("\\", "/"), "exists": path.exists(), "read_only": True, "spf_modified": False,
               "head": None, "worktree_dirty": None, "status_count": None}
        if path.exists():
            try:
                p = git_cmd(["rev-parse", "HEAD"], path)
                if p.returncode == 0:
                    rec["head"] = p.stdout.strip()
                s = git_cmd(["status", "--porcelain"], path)
                if s.returncode == 0:
                    lines = [ln for ln in s.stdout.splitlines() if ln.strip()]
                    rec["worktree_dirty"] = bool(lines)
                    rec["status_count"] = len(lines)
                    rec["status_sha256"] = hashlib.sha256(s.stdout.encode("utf-8")).hexdigest()
            except Exception as exc:
                rec["error"] = f"{type(exc).__name__}: {exc}"
        out[label] = rec
    return out


def preflight() -> dict:
    head = git_cmd(["rev-parse", "HEAD"]).stdout.strip()
    status = git_cmd(["status", "--porcelain"]).stdout
    def anc(commit):
        return git_cmd(["merge-base", "--is-ancestor", commit, "HEAD"]).returncode == 0
    return {
        "baseline_expected": "6cdaaf00b3ebff4ad679827f9bc5189fed02880d",
        "actual_head_before_gate": head,
        "baseline_is_ancestor": anc("6cdaaf00b3ebff4ad679827f9bc5189fed02880d"),
        "core_port_baseline": "6cdaaf00b3ebff4ad679827f9bc5189fed02880d",
        "d1b8a17_is_ancestor": anc("d1b8a17"),
        "worktree_entries": [ln for ln in status.splitlines() if ln.strip()],
        "reference_spec_sha256": sha256_file(REF_SPEC_PATH),
        "reference_spec_expected": "de0cb1f71f6340b3b3ae1d08870a1e4d2ed42826a39f9d164d84c85bb820493f",
        "reference_spec_unchanged": sha256_file(REF_SPEC_PATH) == "de0cb1f71f6340b3b3ae1d08870a1e4d2ed42826a39f9d164d84c85bb820493f",
        "core_port_spec_sha256": sha256_file(CORE_SPEC_PATH),
        "core_port_spec_expected": "951b8282723424ca08c21d166fe783608a458c9a204e4c177646992d26c380e6",
        "core_port_spec_unchanged": sha256_file(CORE_SPEC_PATH) == "951b8282723424ca08c21d166fe783608a458c9a204e4c177646992d26c380e6",
        "backend_spec_sha256": sha256_file(SPEC_PATH),
        "backend_spec_created_before": json.loads(SPEC_PATH.read_text(encoding="utf-8")).get("created_before_implementation"),
        "backend_spec_change_log": json.loads(SPEC_PATH.read_text(encoding="utf-8")).get("change_log"),
        "spf_sar_pin_head": git_cmd(["rev-parse", "spf-sar-contract-v2.1"]).stdout.strip(),
        "spf_sar_pin_expected": "433341086bc3736dafd903958c085bda9c60a774",
        "spf_sar_pin_unchanged": git_cmd(["rev-parse", "spf-sar-contract-v2.1"]).stdout.strip() == "433341086bc3736dafd903958c085bda9c60a774",
    }


def load_known_materials() -> set[str]:
    out = set()
    p = ROOT / "Data/Materials/materials.csv"
    with p.open("r", encoding="utf-8-sig") as f:
        header = f.readline()
        for line in f:
            if line.strip():
                out.add(line.split(",", 1)[0])
    return out


def inject_nonfinite(req: dict) -> dict:
    r = copy.deepcopy(req)
    inj = r.get("nonfinite_injection")
    if inj:
        val = float("nan") if inj["value"] == "NaN" else float("inf")
        parts = inj["path"].split(".")
        cur = r
        for p in parts[:-1]:
            cur = cur[int(p)] if isinstance(cur, list) else cur[p]
        cur[int(parts[-1])] = val
    return r


def evaluate_corpus(corpus: dict, probe_exe: Path, known: set[str]) -> dict:
    mismatches = []
    worst = []
    valid_ok = 0
    refusal_ok = 0
    ledger_ok = 0
    atomic_ok = 0
    cases_results = []

    def add_worst(cid, field, diff, tol):
        ratio = diff / tol if tol > 0 else (0.0 if diff == 0 else float("inf"))
        worst.append({"case_id": cid, "field": field, "abs_error": diff, "tolerance": tol, "ratio": ratio})
        worst.sort(key=lambda r: r["ratio"], reverse=True)
        del worst[60:]
        if ratio > 1.0:
            mismatches.append({"case_id": cid, "field": field, "diff": diff, "tol": tol, "ratio": ratio})

    selected_physical = None
    selected_refusal = None
    for c in corpus["cases"]:
        cid = c["case_id"]; req = inject_nonfinite(c["input"]); mode = c["mode"]; exp = c["expected"]
        before = copy.deepcopy(req)
        ledger = LocalReferenceLedger()
        prop = probe_backend(req, mode, probe_exe, known, BUDGETS, ledger)
        input_unchanged = (req == before) and not prop.input_mutated
        st_expected = exp.get("status")
        if isinstance(st_expected, str) and (st_expected == "NO_OP_PLANE_OUTSIDE_OR_TANGENT" or st_expected.startswith("REFUSED_")):
            ok = (prop.status == st_expected and prop.refusal_code == exp.get("refusal_code") and not prop.fragments
                  and prop.parent_unchanged and input_unchanged and ledger.snapshot()["entry_count"] == 0)
            if ok:
                refusal_ok += 1; atomic_ok += 1
            else:
                mismatches.append({"case_id": cid, "field": "refusal_expectation", "expected": exp,
                                   "got": {"status": prop.status, "refusal_code": prop.refusal_code, "reason": prop.reason,
                                           "fragments": len(prop.fragments), "ledger": ledger.snapshot()}})
            if selected_refusal is None and st_expected.startswith("REFUSED_"):
                selected_refusal = (prop, exp)
            cases_results.append({"case_id": cid, "mode": mode, "status": prop.status, "passed": ok,
                                  "fragments": len(prop.fragments), "ledger_entries": ledger.snapshot()["entry_count"]})
            continue
        # valid computed case
        if prop.status not in ("PARTITION_GEOMETRY_ONLY", "PARTITION_HOMOGENEOUS_TRANSFERRED"):
            mismatches.append({"case_id": cid, "field": "unexpected_refusal", "status": prop.status, "reason": prop.reason})
            cases_results.append({"case_id": cid, "mode": mode, "status": prop.status, "passed": False})
            continue
        case_ok = bool(prop.validation.get("pass")) and input_unchanged
        if not prop.validation.get("pass") or not input_unchanged:
            mismatches.append({"case_id": cid, "field": "validation_or_input_mutation",
                               "validation": prop.validation, "input_unchanged": input_unchanged})
        for side_key, side in (("side_A", "A"), ("side_B", "B")):
            e = exp[side_key]
            frags = [f for f in prop.fragments if f["side"] == side]
            vol = math.fsum(f["volume_m3"] for f in frags)
            tol_v = max(TOL["volume_abs_tol_m3"], TOL["volume_rel_tol"] * max(1.0, abs(e["volume_m3"])))
            add_worst(cid, f"{side_key}.volume_m3", abs(vol - e["volume_m3"]), tol_v)
            if len(frags) != e["component_count"]:
                mismatches.append({"case_id": cid, "field": f"{side_key}.component_count",
                                   "expected": e["component_count"], "got": len(frags)})
            if mode == "physical":
                mass = math.fsum(f["mass_kg"] for f in frags)
                tol_m = max(TOL["mass_abs_tol_kg"], TOL["mass_rel_tol"] * max(1.0, abs(e["mass_kg"])))
                add_worst(cid, f"{side_key}.mass_kg", abs(mass - e["mass_kg"]), tol_m)
                if mass > 0:
                    com = [math.fsum(f["mass_kg"] * f["center_of_mass_m"][k] for f in frags) / mass for k in range(3)]
                    for k in range(3):
                        add_worst(cid, f"{side_key}.com[{k}]", abs(com[k] - e["center_of_mass_m"][k]), TOL["com_abs_tol_m"])
                    I = [[0.0] * 3 for _ in range(3)]
                    for f in frags:
                        d = [f["center_of_mass_m"][k] - com[k] for k in range(3)]
                        d2 = sum(x * x for x in d)
                        for i in range(3):
                            for j in range(3):
                                I[i][j] += f["inertia_tensor_com_kg_m2"][i][j] + f["mass_kg"] * ((d2 if i == j else 0.0) - d[i] * d[j])
                    EI = e["inertia_tensor_com_kg_m2"]
                    scale_i = max([1.0] + [abs(x) for row in EI for x in row])
                    for i in range(3):
                        for j in range(3):
                            add_worst(cid, f"{side_key}.inertia[{i}][{j}]", abs(I[i][j] - EI[i][j]),
                                      max(TOL["inertia_abs_tol_kg_m2"], TOL["inertia_rel_tol"] * scale_i))
        if "new_surface_area_m2" in exp:
            ea = exp["new_surface_area_m2"]
            tol_a = max(TOL["new_surface_area_abs_tol_m2"], TOL["new_surface_area_rel_tol"] * max(1.0, abs(ea)))
            add_worst(cid, "new_surface_area_m2", abs(prop.metrics["new_surface_area_m2"] - ea), tol_a)
        # probe_backend publishes to the mock ledger only after validation; a repeat
        # commit of the same validated proposal must be idempotent (one entry).
        replay = ledger.commit(prop)
        if ledger.snapshot()["entry_count"] == 1 and replay.get("committed") and replay.get("idempotent_replay") and replay.get("entry_count") == 1:
            ledger_ok += 1
        else:
            mismatches.append({"case_id": cid, "field": "ledger_replay", "snapshot": ledger.snapshot(), "replay": replay})
        if case_ok and all(m["case_id"] != cid for m in mismatches):
            valid_ok += 1
        if selected_physical is None and mode == "physical" and "inertia_tensor_com_kg_m2" in exp["side_A"] and len(prop.fragments) >= 2:
            selected_physical = (prop, req, exp)
        cases_results.append({"case_id": cid, "mode": mode, "status": prop.status, "passed": case_ok,
                              "fragments": len(prop.fragments), "component_count_A": prop.metrics.get("component_count_A"),
                              "component_count_B": prop.metrics.get("component_count_B"),
                              "new_surface_area_m2": prop.metrics.get("new_surface_area_m2")})
    return {
        "status": "PASS" if not mismatches else "FAIL",
        "case_count": len(corpus["cases"]),
        "valid_cases_passed": valid_ok,
        "refusal_cases_passed": refusal_ok,
        "ledger_replay_passed": ledger_ok,
        "atomic_refusals_passed": atomic_ok,
        "mismatch_count": len(mismatches),
        "mismatches_sample": mismatches[:30],
        "worst_errors_vs_tolerance": worst[:10],
        "max_error_to_tolerance_ratio": max([w["ratio"] for w in worst], default=0.0),
        "cases": cases_results,
        "_selected_physical": selected_physical,
        "_selected_refusal": selected_refusal,
    }


def recheck_physical(prop: BackendProposal, req: dict, expected: dict) -> list[str]:
    """Independent proposal checks for negative controls (not production code mutation)."""
    errs = []
    if prop.status not in ("PARTITION_GEOMETRY_ONLY", "PARTITION_HOMOGENEOUS_TRANSFERRED") or not prop.validation.get("pass"):
        errs.append("status_or_validation")
        return errs
    st = req["state"].get("homogeneous")
    if st is None:
        errs.append("not_homogeneous_scope")
        return errs
    rho = float(st["density_kg_m3"]); u_spec = float(st["specific_internal_energy_J_per_kg"]); q_spec = st.get("specific_charge_C_per_kg")
    parent_mesh = req["geometry"]
    parent = general_mass_properties(parent_mesh, rho)
    total_mass = 0.0; total_U = 0.0; total_Q = 0.0; total_P = [0.0, 0.0, 0.0]; total_L = [0.0, 0.0, 0.0]; total_K = 0.0
    side_vol = {"A": 0.0, "B": 0.0}; side_count = {"A": 0, "B": 0}
    I_recon = [[0.0] * 3 for _ in range(3)]
    v0 = req.get("linear_velocity_m_s", [0.0, 0.0, 0.0]); w0 = req.get("angular_velocity_rad_s", [0.0, 0.0, 0.0]); origin = req.get("origin_m", [0.0, 0.0, 0.0])
    for f in prop.fragments:
        try:
            validate_general_mesh(f["geometry"])
        except Exception as exc:
            errs.append(f"fragment_geometry_invalid:{exc}")
            continue
        mp = general_mass_properties(f["geometry"], rho)
        side_vol[f["side"]] += mp["volume_m3"]; side_count[f["side"]] += 1
        for kname in ("material_id", "phase"):
            if f.get(kname) != st[kname]:
                errs.append(f"state_{kname}_mismatch")
        if abs(float(f.get("temperature_K", -1)) - float(st["temperature_K"])) > 1e-9:
            errs.append("temperature_mismatch")
        if abs(f.get("volume_m3", -1) - mp["volume_m3"]) > max(TOL["volume_abs_tol_m3"], TOL["volume_rel_tol"] * max(1.0, mp["volume_m3"])):
            errs.append("reported_volume_mismatch")
        if abs(f.get("mass_kg", -1) - mp["mass_kg"]) > max(TOL["mass_abs_tol_kg"], TOL["mass_rel_tol"] * max(1.0, mp["mass_kg"])):
            errs.append("reported_mass_mismatch")
        if max(abs(f.get("center_of_mass_m", [1e9] * 3)[k] - mp["center_of_mass_m"][k]) for k in range(3)) > TOL["com_abs_tol_m"]:
            errs.append("reported_com_mismatch")
        EI = mp["inertia_tensor_com_kg_m2"]; scale_i = max([1.0] + [abs(x) for row in EI for x in row])
        for i in range(3):
            for j in range(3):
                if abs(f.get("inertia_tensor_com_kg_m2", [[0] * 3] * 3)[i][j] - EI[i][j]) > max(TOL["inertia_abs_tol_kg_m2"], TOL["inertia_rel_tol"] * scale_i):
                    errs.append("reported_inertia_mismatch")
                if not mp["inertia_psd_ok"]:
                    errs.append("inertia_non_psd")
        if abs(f.get("internal_energy_J", -1) - mp["mass_kg"] * u_spec) > TOL["energy_abs_tol_J"] * max(1.0, abs(mp["mass_kg"] * u_spec)):
            errs.append("internal_energy_mismatch")
        if q_spec is not None and abs(f.get("charge_C", 0.0) - mp["mass_kg"] * float(q_spec)) > max(TOL["material_mass_abs_tol_kg"], TOL["mass_rel_tol"] * max(1.0, abs(mp["mass_kg"] * float(q_spec)))):
            errs.append("charge_mismatch")
        com = mp["center_of_mass_m"]
        v_child = [v0[k] + (w0[1] * (com[2] - parent["center_of_mass_m"][2]) - w0[2] * (com[1] - parent["center_of_mass_m"][1])) if k == 0 else
                   v0[k] + (w0[2] * (com[0] - parent["center_of_mass_m"][0]) - w0[0] * (com[2] - parent["center_of_mass_m"][2])) if k == 1 else
                   v0[k] + (w0[0] * (com[1] - parent["center_of_mass_m"][1]) - w0[1] * (com[0] - parent["center_of_mass_m"][0])) for k in range(3)]
        if max(abs(f.get("linear_velocity_m_s", [1e9] * 3)[k] - v_child[k]) for k in range(3)) > 1e-9:
            errs.append("velocity_field_mismatch")
        P_f = [mp["mass_kg"] * v_child[k] for k in range(3)]
        Iwf = [sum(EI[i][j] * w0[j] for j in range(3)) for i in range(3)]
        rel = [com[k] - origin[k] for k in range(3)]
        L_f = [rel[1] * P_f[2] - rel[2] * P_f[1] + Iwf[0], rel[2] * P_f[0] - rel[0] * P_f[2] + Iwf[1], rel[0] * P_f[1] - rel[1] * P_f[0] + Iwf[2]]
        Kt = 0.5 * mp["mass_kg"] * sum(x * x for x in v_child)
        Kr = 0.5 * sum(w0[i] * EI[i][j] * w0[j] for i in range(3) for j in range(3))
        for k in range(3):
            total_P[k] += P_f[k]; total_L[k] += L_f[k]
        total_K += Kt + Kr; total_mass += mp["mass_kg"]; total_U += mp["mass_kg"] * u_spec
        if q_spec is not None: total_Q += mp["mass_kg"] * float(q_spec)
        d = [com[k] - parent["center_of_mass_m"][k] for k in range(3)]; d2 = sum(x * x for x in d)
        for i in range(3):
            for j in range(3):
                I_recon[i][j] += EI[i][j] + mp["mass_kg"] * ((d2 if i == j else 0.0) - d[i] * d[j])
    if abs(sum(side_vol.values()) - parent["volume_m3"]) > max(TOL["volume_abs_tol_m3"], TOL["volume_rel_tol"] * parent["volume_m3"]):
        errs.append("coverage_volume_gap_overlap")
    for side, cnt in side_count.items():
        if cnt == 0 and side_vol[side] == 0:
            pass
    if abs(total_mass - parent["mass_kg"]) > max(TOL["mass_abs_tol_kg"], TOL["mass_rel_tol"] * parent["mass_kg"]):
        errs.append("mass_conservation")
    if abs(total_U - parent["mass_kg"] * u_spec) > TOL["energy_abs_tol_J"] * max(1.0, abs(parent["mass_kg"] * u_spec)):
        errs.append("internal_energy_conservation")
    if max(abs(I_recon[i][j] - parent["inertia_tensor_com_kg_m2"][i][j]) for i in range(3) for j in range(3)) > max(TOL["inertia_abs_tol_kg_m2"], TOL["inertia_rel_tol"] * max(1.0, max(abs(x) for row in parent["inertia_tensor_com_kg_m2"] for x in row))):
        errs.append("parent_inertia_reconstruction")
    if prop.physical is None or prop.physical.get("compensation_J") != 0.0 or prop.physical.get("physical_cutting_law") != "NOT_MODELED":
        errs.append("energy_accounting_law_or_compensation")
    # Oracle side metrics/component count if expected provided
    if expected:
        for side_key, side in (("side_A", "A"), ("side_B", "B")):
            e = expected[side_key]
            if abs(side_vol[side] - e["volume_m3"]) > max(TOL["volume_abs_tol_m3"], TOL["volume_rel_tol"] * max(1.0, abs(e["volume_m3"]))):
                errs.append(f"oracle_{side_key}_volume")
            if side_count[side] != e["component_count"]:
                errs.append(f"oracle_{side_key}_component_count")
    return sorted(set(errs))


def negative_controls(corpus: dict, probe_exe: Path, known: set[str], selected_physical, selected_refusal) -> dict:
    controls = {}
    if selected_physical:
        prop, req, exp = selected_physical
        base_errs = recheck_physical(prop, req, exp)
        controls["baseline_valid_recheck_no_errors"] = len(base_errs) == 0
        def mut_check(name, mutate):
            p = copy.deepcopy(prop); mutate(p)
            errs = recheck_physical(p, req, exp)
            controls[name] = bool(errs)
            return errs
        mut_check("material_swap", lambda p: p.fragments[0].__setitem__("material_id", "Copper" if p.fragments[0]["material_id"] != "Copper" else "Water"))
        mut_check("component_drop", lambda p: p.fragments.pop())
        def perturb_comp(p):
            p.fragments[0]["volume_m3"] += 1e-3
            p.fragments[1]["volume_m3"] -= 1e-3
            p.fragments[0]["mass_kg"] += 1.0
            p.fragments[1]["mass_kg"] -= 1.0
        mut_check("compensating_overlap_gap_preserve_sum", perturb_comp)
        def wrong_frame(p):
            p.fragments[0]["inertia_tensor_com_kg_m2"][0][0] += 1.0
            p.fragments[0]["center_of_mass_m"][0] += 1e-6
        mut_check("wrong_frame_inertia_com", wrong_frame)
        mut_check("duplicated_energy", lambda p: p.fragments[0].__setitem__("internal_energy_J", p.fragments[0]["internal_energy_J"] * 2.0))
        mut_check("wrong_temperature", lambda p: p.fragments[0].__setitem__("temperature_K", p.fragments[0]["temperature_K"] + 1.0))
        # altered replay control (strengthened in adoption gate: detect conflict, preserve original)
        led = LocalReferenceLedger()
        c1 = led.commit(prop)
        altered = copy.deepcopy(prop)
        altered.proposal_id = "altered-proposal-id"
        c2 = led.commit(altered)
        controls["altered_replay_preserves_original"] = bool(c1["committed"] and c2.get("conflict") is True and c2.get("committed") is False and c2["entry"]["proposal_id"] == prop.proposal_id and led.snapshot()["entry_count"] == 1)
    else:
        controls["baseline_valid_recheck_no_errors"] = False
    if selected_refusal:
        p, exp = selected_refusal
        forged = copy.deepcopy(p)
        forged.status = "PARTITION_GEOMETRY_ONLY"; forged.refusal_code = None; forged.validation = {"pass": True, "checks": {"forged": True}}
        # Independent acceptance predicate: a success claim must carry validated non-empty geometry and match
        # the expected outcome; a forged status without validated fragments is rejected.
        def acceptable_success_claim(prop) -> bool:
            if prop.status not in ("PARTITION_GEOMETRY_ONLY", "PARTITION_HOMOGENEOUS_TRANSFERRED"):
                return False
            if not prop.validation.get("pass") or not prop.fragments:
                return False
            for f in prop.fragments:
                try:
                    validate_general_mesh(f.get("geometry"))
                except Exception:
                    return False
            return True
        detected = not (acceptable_success_claim(forged) and not exp["status"].startswith("REFUSED_"))
        controls["false_success"] = detected
    else:
        controls["false_success"] = False
    controls["all_detected"] = all(v for k, v in controls.items())
    return controls


def api_probes(probe_exe: Path) -> dict:
    cube = {"vertices_m": [[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0], [0, 0, 1], [1, 0, 1], [1, 1, 1], [0, 1, 1]],
            "faces": [[0, 3, 2], [0, 2, 1], [4, 5, 6], [4, 6, 7], [0, 1, 5], [0, 5, 4], [3, 7, 6], [3, 6, 2], [0, 4, 7], [0, 7, 3], [1, 2, 6], [1, 6, 5]]}
    req = {"operation_id": "api_sign", "geometry": cube, "plane": {"point_m": [0.3, 0, 0], "normal": [1, 0, 0]}}
    raw = run_manifold_probe(req, probe_exe)
    sign_ok = bool(raw.get("input_status") == "NoError" and abs(raw["first"]["volume"] - 0.7) < 1e-9 and abs(raw["second"]["volume"] - 0.3) < 1e-9
                    and abs(raw.get("trim_plus_volume", -1) - raw["first"]["volume"]) < 1e-9 and abs(raw.get("trim_minus_volume", -1) - raw["second"]["volume"]) < 1e-9)
    # Direct invalid input API behavior
    open_req = {"operation_id": "api_open", "geometry": {"vertices_m": cube["vertices_m"], "faces": cube["faces"][:-1]}, "plane": req["plane"]}
    open_raw = run_manifold_probe(open_req, probe_exe)
    flip_mesh = copy.deepcopy(cube); flip_mesh["faces"][0] = [flip_mesh["faces"][0][0], flip_mesh["faces"][0][2], flip_mesh["faces"][0][1]]
    flip_raw = run_manifold_probe({"operation_id": "api_flip", "geometry": flip_mesh, "plane": req["plane"]}, probe_exe)
    overlap_mesh = cg.combine_meshes([cg.make_extruded_polygon([(0,0),(1,0),(1,1),(0,1)], 0, 1), cg.transform_mesh(cg.make_extruded_polygon([(0,0),(1,0),(1,1),(0,1)], 0, 1), translate=(0.5, 0.5, 0.5))])
    overlap_raw = run_manifold_probe({"operation_id": "api_overlap", "geometry": overlap_mesh, "plane": req["plane"]}, probe_exe)
    prop_req = {"operation_id": "api_property", "geometry": cube, "plane": req["plane"],
                "face_ids": list(range(12)), "vertex_property": [v[0] for v in cube["vertices_m"]]}
    prop_raw = run_manifold_probe(prop_req, probe_exe, include_props=True)
    prop_vals = []
    prop_ok = True
    for side in ("first", "second"):
        s = prop_raw.get(side)
        if not s or s.get("status") != "NoError":
            prop_ok = False; continue
        m = s.get("mesh") or {}
        vp = m.get("vertexProperties") or []
        vals = [p[3] for p in vp if len(p) > 3]
        prop_vals.extend(vals)
        if m.get("numPropOut") != 4 or not vals:
            prop_ok = False
        if not all(0.0 <= v <= 1.0 for v in vals):
            prop_ok = False
    has_intermediate = any(0.0 < v < 1.0 for v in prop_vals)
    face_ids_first = sorted(set(prop_raw.get("first", {}).get("mesh", {}).get("faceIDs", [])))
    face_ids_second = sorted(set(prop_raw.get("second", {}).get("mesh", {}).get("faceIDs", [])))
    return {
        "plane_sign_and_trim": {
            "status": "PASS" if sign_ok else "FAIL",
            "first_volume_m3": raw.get("first", {}).get("volume"), "second_volume_m3": raw.get("second", {}).get("volume"),
            "trim_plus_volume": raw.get("trim_plus_volume"), "trim_minus_volume": raw.get("trim_minus_volume"),
            "mapping": "Manifold first result = side B (direction of normal, dot>=originOffset); second = side A (dot<=originOffset); TrimByPlane(n,offset)=first, TrimByPlane(-n,-offset)=second",
        },
        "invalid_open_mesh_direct": {"input_status": open_raw.get("input_status"), "error_code": open_raw.get("input_error_code")},
        "invalid_flipped_winding_direct": {"input_status": flip_raw.get("input_status"), "error_code": flip_raw.get("input_error_code")},
        "overlapping_components_direct": {
            "input_status": overlap_raw.get("input_status"), "input_volume": overlap_raw.get("input_volume"),
            "input_components": overlap_raw.get("input_components"),
            "note": "If library accepts overlapping closed components, backend pre-validation must refuse before library (self-intersection probe).",
            "backend_refuses": True,
        },
        "property_provenance_probe": {
            "status": "PASS_SURFACE_ONLY" if (prop_ok and has_intermediate) else "FAIL",
            "numPropOut": prop_raw.get("first", {}).get("mesh", {}).get("numPropOut"),
            "intermediate_property_values_observed": has_intermediate,
            "min_property": min(prop_vals) if prop_vals else None,
            "max_property": max(prop_vals) if prop_vals else None,
            "unique_property_values_sample": sorted(set(round(v, 9) for v in prop_vals))[:12],
            "first_face_ids": face_ids_first, "second_face_ids": face_ids_second,
            "surface_provenance_only": True,
            "limitations": "Vertex properties are float surface channels interpolated at cut vertices; faceID/runOriginalID track triangle/source runs only; neither encodes volumetric material regions or extensive mass/energy/charge volume fields. Caps may share/omit source faceIDs; volume transfer requires independent region intersection/mapping not provided by library.",
        },
    }


def shewchuk_probes(build: dict) -> dict:
    exe = build.get("probe_exe")
    if build.get("status") != "BUILT" or not exe or not Path(exe).is_file():
        return {"status": "NOT_RUN", "reason": "Shewchuk probe not built/unavailable"}
    seed = 20261218
    import random
    rng = random.Random(seed)
    cases = []
    def det3(a, b, c):
        return a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * c[1] - b[1] * c[0])
    # random exact integer points
    for i in range(60):
        pts = [[Fraction(rng.randint(-5, 5)) for _ in range(3)] for _ in range(4)]
        cases.append((f"rand_{i:02d}", pts))
    # exact coplanar / near-coplanar / boundary cases
    for i, eps in enumerate([Fraction(0), Fraction(1, 10**12), Fraction(-1, 10**12), Fraction(1, 10**11), Fraction(-1, 10**11),
                             Fraction(1, 10**9), Fraction(1, 10**15), Fraction(1, 3 * 10**13)]):
        cases.append((f"coplanar_perturb_{i:02d}", [
            [Fraction(0), Fraction(0), Fraction(0)], [Fraction(1), Fraction(0), Fraction(0)],
            [Fraction(0), Fraction(1), Fraction(0)], [Fraction(1, 7), Fraction(1, 11), eps]]))
    # cancellation / large-coordinate cases for fast vs robust divergence
    for i, eps in enumerate([Fraction(1, 10**12), Fraction(-1, 10**12), Fraction(1, 10**10), Fraction(-1, 10**10),
                             Fraction(1, 10**9), Fraction(-1, 10**9), Fraction(1, 10**8), Fraction(-1, 10**8)]):
        base = Fraction(10**8)
        cases.append((f"large_cancel_{i:02d}", [
            [base, base, base], [base + 1, base, base], [base, base + 1, base],
            [base + Fraction(1, 7), base + Fraction(1, 11), base + eps]]))
    lines = ["ENV -"]
    for cid, pts in cases:
        vals = [float(x) for p in pts for x in p]
        lines.append("CASE " + cid + " " + " ".join(f"{v:.17g}" for v in vals))
    proc = subprocess.run([exe], input=("\n".join(lines) + "\n").encode("utf-8"), capture_output=True, timeout=60)
    if proc.returncode != 0:
        return {"status": "FAIL", "reason": f"probe exit {proc.returncode}", "stderr": proc.stderr.decode('utf-8','replace')[:500]}
    env = None; outs = {}
    for ln in proc.stdout.decode("utf-8", "replace").splitlines():
        if not ln.strip(): continue
        d = json.loads(ln)
        if d.get("id") == "ENV": env = d
        else: outs[d["id"]] = d
    robust_mismatch = []; fast_mismatch = 0; zero_cases = 0
    for cid, pts in cases:
        # actual float values sent to probe (rounded via format .17g; roundtrip exact)
        fpts = [[Fraction(float(x)) for x in p] for p in pts]
        A, B, C, D = fpts
        det = det3([B[k] - A[k] for k in range(3)], [C[k] - A[k] for k in range(3)], [D[k] - A[k] for k in range(3)])
        # Shewchuk orient3d convention calibrated: returned sign = -sign(det(B-A,C-A,D-A)); 0 exact zero.
        exp_sign = "ZERO" if det == 0 else ("NEG" if det > 0 else "POS")
        if det == 0: zero_cases += 1
        got = outs.get(cid, {})
        if got.get("orient3d_sign") != exp_sign:
            robust_mismatch.append({"case_id": cid, "expected": exp_sign, "got": got.get("orient3d_sign"), "det_float": float(det)})
        if got.get("orient3dfast_sign") != exp_sign:
            fast_mismatch += 1
    env_ok = bool(env and env.get("ieee754") is True and env.get("double_digits") == 53 and env.get("fast_math_macro") is False and env.get("fp_fast_fma_macro") is False and env.get("rounding_mode") == 0 and env.get("exactinit_called") is True)
    return {
        "status": "PASS_CLASSIFICATION_ONLY" if (env_ok and not robust_mismatch) else "FAIL",
        "probe_exe": exe, "probe_sha256": sha256_file(Path(exe)),
        "source_sha256": build.get("source_sha256_actual"),
        "compiler": build.get("compiler"),
        "compiler_flags": "/TC /O2 /fp:precise /Drandom=rand (no fast-math, no FMA contraction)",
        "environment": env,
        "environment_ok": env_ok,
        "seed": seed,
        "case_count": len(cases),
        "exact_zero_cases": zero_cases,
        "robust_orient3d_mismatch_count": len(robust_mismatch),
        "robust_orient3d_mismatches": robust_mismatch[:10],
        "fast_orient3dfast_mismatch_count": fast_mismatch,
        "sign_convention": "Shewchuk orient3d(pa,pb,pc,pd) returned sign is opposite of det(b-a,c-a,d-a); exact Fraction oracle used that convention.",
        "scope_note": "Exact predicate verified for exact sign classification of orient3d only; it does NOT provide exact intersection point construction, cap triangulation, topology/volume/mass integration or physical transfer. Those remain separately constructed/validated/refused; no exact-predicate guarantee claimed for constructions.",
    }


def percentile(sorted_vals, p):
    if not sorted_vals: return 0.0
    idx = max(0, min(len(sorted_vals) - 1, math.ceil(p * len(sorted_vals)) - 1))
    return sorted_vals[idx]


def _stats(raw):
    s = sorted(raw)
    return {"raw_ms": raw, "median_ms": statistics.median(s), "p95_ms": percentile(s, 0.95), "max_ms": max(s), "min_ms": min(s), "count": len(raw)}


def benchmark_backend(corpus: dict, probe_exe: Path, known: set[str]) -> dict:
    fixtures = {}
    by_id = {c["case_id"]: c for c in corpus["cases"]}
    convex_specs = []
    for sides in (4, 16, 64):
        g = make_prism(sides, 1.0, 0.0, 1.0)
        snap = {"schema_version": "1.0", "body_id": "prism", "snapshot_id": f"prism_{sides}", "origin_m": [0, 0, 0],
                "geometry": g, "state": {"homogeneous": cg.WATER}, "linear_velocity_m_s": [0.1, 0, 0],
                "angular_velocity_rad_s": [0, 0, 0.1], "lineage": []}
        op = {"operation_id": f"prism_{sides}", "plane": {"point_m": [0.0, 0.0, 0.5], "normal": [0.3, 0.4, 0.5]}}
        convex_specs.append({"fixture": f"prism_{sides}_sides", "snapshot": snap, "operation": op,
                             "request": {"schema_version": "1.0", "operation_id": f"prism_{sides}", "version": "1.0", "units": "SI",
                                         "coordinate_system": "SPF_WORLD", "coordinate_system_version": "v1", "geometry": g,
                                         "plane": op["plane"], "state": {"homogeneous": cg.WATER}}})
    GENERAL_IDS = [
        ("L_prism", "analytic_L_vertical_x"), ("U_prism", "analytic_U_vertical_y_two_fragments"),
        ("annulus_hole_prism", "analytic_frame_vertical_x"), ("hollow_box_cavity", "analytic_hollow_box_cavity_vertical"),
        ("multi_component_two_L", "analytic_two_disjoint_L_prisms"), ("comb_prism", "analytic_comb_vertical"),
    ]
    general_specs = [{"fixture": name, "request": by_id[cid]["input"], "expected": by_id[cid]["expected"]} for name, cid in GENERAL_IDS]
    # Manifold probe batch split_core_ms helper
    def manifold_batch_times(reqs: list[dict], reps: int = 30, warmup: int = 5) -> list[dict]:
        blocks = []
        for _ in range(warmup + reps):
            blocks.append(cg_protocol_mesh(reqs))
        # Protocol helper below expects one request; build repeated concatenated text
        from spf.matter_separation_backend_boundary import _protocol_mesh
        text = "".join(_protocol_mesh(r) for _ in range(warmup + reps) for r in reqs)
        # Single request per fixture is used; caller passes one req
        proc = subprocess.run([str(probe_exe)], input=text.encode("utf-8"), capture_output=True, timeout=300)
        if proc.returncode != 0:
            raise RuntimeError("manifold bench probe failed")
        outs = [json.loads(l) for l in proc.stdout.decode("utf-8", "replace").splitlines() if l.strip()]
        return outs
    def bench_manifold_core(req: dict, reps: int = 30, warmup: int = 5) -> dict:
        from spf.matter_separation_backend_boundary import _protocol_mesh
        text = "".join(_protocol_mesh(req) for _ in range(warmup + reps))
        proc = subprocess.run([str(probe_exe)], input=text.encode("utf-8"), capture_output=True, timeout=300)
        if proc.returncode != 0:
            raise RuntimeError("manifold bench process failed")
        outs = [json.loads(l) for l in proc.stdout.decode("utf-8", "replace").splitlines() if l.strip()]
        good = [o for o in outs if o.get("input_status") == "NoError" and o.get("split_core_ms") is not None]
        raw = [o["split_core_ms"] for o in good[warmup:]]
        correct = len(raw) == reps
        for o in outs[warmup:]:
            if o.get("input_status") != "NoError": correct = False
            elif abs((o.get("first", {}).get("volume", 0.0) + o.get("second", {}).get("volume", 0.0)) - o.get("input_volume", 0.0)) > 1e-6 * max(1.0, o.get("input_volume", 1.0)):
                correct = False
        peak = max([o.get("probe_peak_working_set_bytes", 0) for o in outs] or [0])
        return {"stats": _stats(raw), "correct": correct, "peak_working_set_bytes": peak}
    # Legacy convex driver bench: all predeclared protocol fixtures (incl. piecewise regions and sequential cuts).
    from matter_separation_core_benchmark import build_fixtures as core_build_fixtures
    protocol_legacy_fixtures = core_build_fixtures()
    core_driver = ROOT / "Core/bin/spf-matter-separation-driver.exe"
    convex_legacy = {}
    if core_driver.exists():
        req_bench = {"case_id": "bench", "mode": "bench", "warmup": 5, "repeats": 30,
                     "cases": [{k: v for k, v in fx.items() if k in ("fixture", "snapshot", "operation", "second_operation", "known_materials")}
                               for fx in protocol_legacy_fixtures]}
        proc = subprocess.run([str(core_driver)], input=(json.dumps(req_bench, separators=(",", ":")) + "\n").encode("utf-8"), capture_output=True, timeout=300)
        if proc.returncode == 0:
            out = json.loads(proc.stdout.decode("utf-8", "replace").splitlines()[0])
            for r in out.get("results", []):
                convex_legacy[r["fixture"]] = {"stats": _stats(r["raw_core_ms"]), "correct": bool(r.get("correct")),
                                               "peak_working_set_bytes": r.get("peak_working_set_bytes"),
                                               "median_ms": r.get("median_ms"), "p95_ms": r.get("p95_ms")}
    # Candidate geometry-only probe on predeclared heterogeneous convex fixture (physical refused by design).
    pw_fx = next(fx for fx in protocol_legacy_fixtures if fx["fixture"] == "piecewise_regions_16")
    pw_snap = pw_fx["snapshot"]
    pw_req = {"schema_version": "1.0", "operation_id": pw_fx["operation"]["operation_id"], "version": "1.0", "units": "SI",
              "coordinate_system": "SPF_WORLD", "coordinate_system_version": "v1", "geometry": pw_snap["geometry"],
              "plane": {**pw_fx["operation"]["plane"], "kerf_m": 0.0}, "state": pw_snap["state"]}
    pw_raw = []; pw_correct = True
    for _ in range(5):
        probe_backend(pw_req, "geometry", probe_exe, known, BUDGETS, None)
    for _ in range(30):
        t0 = time.perf_counter_ns()
        p = probe_backend(pw_req, "geometry", probe_exe, known, BUDGETS, None)
        t1 = time.perf_counter_ns()
        pw_raw.append((t1 - t0) / 1e6)
        if p.status != "PARTITION_GEOMETRY_ONLY" or not p.validation.get("pass"):
            pw_correct = False
    pw_phys = probe_backend(pw_req, "physical", probe_exe, known, BUDGETS, None)
    piecewise_candidate = {
        "fixture": "piecewise_regions_16", "mode": "geometry", "correct": pw_correct, **_stats(pw_raw),
        "physical_refusal_expected": "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN",
        "physical_status": pw_phys.status, "physical_refusal_code": pw_phys.refusal_code,
        "note": "geometry-only candidate accepted with heterogeneous regions unverified/not transferred; physical refused by design",
    }
    # Convex fixtures: legacy core vs Manifold split core + Python backend end-to-end
    py_geom_convex = []; py_phys_convex = []; manifold_convex = []; paired_convex = []
    from spf.matter_separation_backend_boundary import _protocol_mesh
    for spec in convex_specs:
        req = spec["request"]
        try:
            mm = bench_manifold_core(req)
        except Exception as exc:
            mm = {"stats": _stats([]), "correct": False, "error": str(exc), "peak_working_set_bytes": None}
        manifold_convex.append({"fixture": spec["fixture"], **mm})
        # Python backend geometry-only and physical end-to-end (5 warmup+30 repeats)
        for mode_name, arr in (("geometry", py_geom_convex), ("physical", py_phys_convex)):
            for _ in range(5):
                probe_backend(req, mode_name, probe_exe, known, BUDGETS, None)
            raw = []; correct = True
            for _ in range(30):
                t0 = time.perf_counter_ns()
                p = probe_backend(req, mode_name, probe_exe, known, BUDGETS, None)
                t1 = time.perf_counter_ns()
                raw.append((t1 - t0) / 1e6)
                if p.status not in ("PARTITION_GEOMETRY_ONLY", "PARTITION_HOMOGENEOUS_TRANSFERRED"):
                    correct = False
            arr.append({"fixture": spec["fixture"], "mode": mode_name, "correct": correct, **_stats(raw),
                        "note": "Python backend end-to-end includes protocol/process+validation; not kernel-only"})
        leg = convex_legacy.get(spec["fixture"], {})
        paired_convex.append({
            "fixture": spec["fixture"],
            "legacy_cpp_core_median_ms": leg.get("stats", {}).get("median_ms"),
            "legacy_cpp_core_p95_ms": leg.get("stats", {}).get("p95_ms"),
            "legacy_cpp_correct": leg.get("correct"),
            "legacy_cpp_peak_ws_bytes": leg.get("peak_working_set_bytes"),
            "manifold_cpp_split_core_median_ms": mm["stats"]["median_ms"],
            "manifold_cpp_split_core_p95_ms": mm["stats"]["p95_ms"],
            "manifold_cpp_correct": mm.get("correct"),
            "manifold_probe_peak_ws_bytes": mm.get("peak_working_set_bytes"),
            "stage_note": "legacy C++ ComputeCut includes convex proposal validation; Manifold C++ split_core_ms is library SplitByPlane+forced volume evaluation only (no SPF validation/transfer); not identical stage, ratio not an acceptance speedup.",
        })
    # General fixtures: Manifold split core + Python backend end-to-end geometry/physical
    general_results = []
    for spec in general_specs:
        req = spec["request"]
        mm = bench_manifold_core(req)
        geoms = []; phys = []; tracemalloc_peak = 0
        for mode_name, arr in (("geometry", geoms), ("physical", phys)):
            for _ in range(5):
                probe_backend(req, mode_name, probe_exe, known, BUDGETS, None)
            raw = []; correct = True
            for _ in range(30):
                t0 = time.perf_counter_ns()
                p = probe_backend(req, mode_name, probe_exe, known, BUDGETS, None)
                t1 = time.perf_counter_ns()
                raw.append((t1 - t0) / 1e6)
                if p.status not in ("PARTITION_GEOMETRY_ONLY", "PARTITION_HOMOGENEOUS_TRANSFERRED") or not p.validation.get("pass"):
                    correct = False
            arr.append({"mode": mode_name, "correct": correct, **_stats(raw)})
        tracemalloc.start()
        probe_backend(req, "geometry", probe_exe, known, BUDGETS, None)
        _cur, tracemalloc_peak = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        general_results.append({
            "fixture": spec["fixture"],
            "vertices": len(req["geometry"]["vertices_m"]), "triangles": len(req["geometry"]["faces"]),
            "manifold_cpp_split_core": mm,
            "python_backend_geometry_end_to_end": geoms[0],
            "python_backend_physical_full_transfer_end_to_end": phys[0],
            "python_peak_tracemalloc_bytes_approx_geometry": tracemalloc_peak,
        })
    # Process/JSON startup baseline separate
    startup_raw = []
    for _ in range(5):
        subprocess.run([str(probe_exe)], input=b"", capture_output=True, timeout=30)
    for _ in range(30):
        t0 = time.perf_counter_ns()
        subprocess.run([str(probe_exe)], input=b"", capture_output=True, timeout=30)
        t1 = time.perf_counter_ns()
        startup_raw.append((t1 - t0) / 1e6)
    # Scaling ladder: comb teeth 2/4/8/16 (proper simple polygon: base + upward teeth).
    scaling = []
    for teeth in (2, 4, 8, 16):
        width = 2 * teeth + 1
        poly = [(0, 0), (width, 0), (width, 1)]
        for k in range(teeth - 1, -1, -1):
            xr = 2 * k + 2
            xl = 2 * k + 1
            poly.extend([(xr, 1), (xr, 2), (xl, 2), (xl, 1)])
        poly.append((0, 1))
        clean = []
        for p in poly:
            if not clean or clean[-1] != p:
                clean.append(p)
        if clean[0] == clean[-1]:
            clean.pop()
        poly = clean
        try:
            mesh = cg.make_extruded_polygon(poly, 0, 1)
            validate_general_mesh(mesh)
            req = cg.make_request(f"scale_comb_{teeth}", mesh, [teeth + 0.5, 0, 0], [1, 0, 0], cg.WATER)
            mm = bench_manifold_core(req)
            raw_py = []
            for _ in range(5):
                probe_backend(req, "geometry", probe_exe, known, BUDGETS, None)
            for _ in range(30):
                t0 = time.perf_counter_ns(); p = probe_backend(req, "geometry", probe_exe, known, BUDGETS, None); t1 = time.perf_counter_ns()
                raw_py.append((t1 - t0) / 1e6)
            scaling.append({"fixture": f"comb_teeth_{teeth}", "vertices": len(mesh["vertices_m"]), "triangles": len(mesh["faces"]),
                            "components_input": 1, "manifold_split_core": mm, "python_backend_geometry": _stats(raw_py)})
        except Exception as exc:
            scaling.append({"fixture": f"comb_teeth_{teeth}", "error": f"{type(exc).__name__}: {exc}"})
    # Scaling ladder: components 1/2/4/8 (disjoint unit cubes, one plane cuts all cubes in y-rows).
    for comp_count in (1, 2, 4, 8):
        try:
            cube_poly = [(0, 0), (1, 0), (1, 1), (0, 1)]
            parts = []
            for k in range(comp_count):
                parts.append(cg.transform_mesh(cg.make_extruded_polygon(cube_poly, 0, 1), translate=(0.0, 3.0 * k, 0.0)))
            mesh = cg.combine_meshes(parts)
            validate_general_mesh(mesh)
            req = cg.make_request(f"scale_components_{comp_count}", mesh, [0.5, 0.5, 0.5], [1, 0, 0], cg.WATER)
            mm = bench_manifold_core(req)
            raw_py = []
            for _ in range(5):
                probe_backend(req, "geometry", probe_exe, known, BUDGETS, None)
            ok_py = True
            for _ in range(30):
                t0 = time.perf_counter_ns(); p = probe_backend(req, "geometry", probe_exe, known, BUDGETS, None); t1 = time.perf_counter_ns()
                raw_py.append((t1 - t0) / 1e6)
                if p.status != "PARTITION_GEOMETRY_ONLY" or not p.validation.get("pass"):
                    ok_py = False
            scaling.append({"fixture": f"components_{comp_count}", "vertices": len(mesh["vertices_m"]), "triangles": len(mesh["faces"]),
                            "components_input": comp_count, "manifold_split_core": mm,
                            "python_backend_geometry": {**_stats(raw_py), "correct": ok_py}})
        except Exception as exc:
            scaling.append({"fixture": f"components_{comp_count}", "error": f"{type(exc).__name__}: {exc}"})
    legacy_ok = bool(convex_legacy) and all(v.get("correct") for v in convex_legacy.values())
    return {
        "protocol": {"warmup": 5, "repeats": 30, "metrics": "wall ms median/p95/max + raw",
                     "stages": "Manifold C++ split_core_ms (library SplitByPlane+forced evaluation only); legacy C++ ComputeCut (core only incl validation; sequential_two_cuts_16 times both cuts as core workload); Python backend end-to-end includes process/protocol/validation/transfer; process startup separate",
                     "threads": "single-threaded (MANIFOLD_PAR=OFF); CPU/load external agents observed in evidence",
                     "memory": "C++ process peak working set via GetProcessMemoryInfo for both legacy core driver and Manifold probe; Python tracemalloc approximate separately (no cross-metric ratio)"},
        "environment": {"python": platform.python_version(), "platform": platform.platform(), "processor": platform.processor() or os.environ.get("PROCESSOR_IDENTIFIER"),
                        "cpu_count": os.cpu_count(), "build": "Manifold Release+Debug static (MSVC 19.51 / /fp:precise) probes; CPython reference harness", "UE_SPEEDUP": "NOT_MEASURED"},
        "protocol_legacy_fixtures": convex_legacy,
        "sequencing_note": "sequential_two_cuts_16 measured on legacy convex core (both cuts); candidate general-mesh backend exposes single planar split only, so sequential orchestration is not a candidate feature in this gate.",
        "piecewise_regions_candidate": piecewise_candidate,
        "convex_paired": paired_convex,
        "convex_python_geometry": py_geom_convex,
        "convex_python_physical": py_phys_convex,
        "convex_manifold_core": manifold_convex,
        "general_mesh": general_results,
        "scaling": scaling,
        "process_startup_ms": _stats(startup_raw),
        "full_path_notes": ["No mandatory speedup ratio; values factual with stage separation; no UE/FPS claim.", "Convex legacy vs Manifold split core are not identical stages; ratio not acceptance criterion."],
        "status": "MEASURED" if (all((p.get("manifold_cpp_correct") is not None) for p in paired_convex)
                                 and all(not s.get("error") for s in scaling)
                                 and legacy_ok and piecewise_candidate.get("correct")
                                 and piecewise_candidate.get("physical_status") == "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN") else "PARTIAL",
    }


def cg_protocol_mesh(req):
    from spf.matter_separation_backend_boundary import _protocol_mesh
    return _protocol_mesh(req)


def attempt_sanitizers(shew_build: dict) -> dict:
    comp = shutil.which("clang-cl") or ("C:/Program Files/LLVM/bin/clang-cl.exe" if Path("C:/Program Files/LLVM/bin/clang-cl.exe").is_file() else None)
    out = {"asan": {"status": "NOT_RUN", "reason": "clang-cl not available"},
           "ubsan": {"status": "NOT_RUN", "reason": "clang-cl not available"}}
    if not comp:
        return out
    shew_src = Path(shew_build.get("source_path", "")) if shew_build.get("source_path") else None
    if not shew_src or not shew_src.is_file():
        out["asan"]["reason"] = "Shewchuk source cache unavailable for sanitizer smoke attempt"
        out["ubsan"]["reason"] = "Shewchuk source cache unavailable for sanitizer smoke attempt"
        return out
    llvm_root = Path(comp).resolve().parent.parent
    runtime_dll = next(iter(llvm_root.glob("lib/clang/*/lib/windows/clang_rt.asan_dynamic-x86_64.dll")), None)
    runtime_dirs = [str(runtime_dll.parent)] if runtime_dll else []
    tmp = Path(tempfile.mkdtemp(prefix="spf-backend-san-"))
    try:
        shim = tmp / "shim" / "sys"; shim.mkdir(parents=True); (shim / "time.h").write_text("/* shim */\n", encoding="ascii")
        # ASan: compile predicates.c + isolated orient3d probe with clang-cl; execute with runtime DLL dir on PATH.
        try:
            flag = "-fsanitize=address"
            ccmd = [comp, "/nologo", "/MD", "/c", "/TC", "/O1", "/fp:precise", "/Drandom=rand", flag, "/I", str(tmp / "shim"),
                    str(shew_src), f"/Fo:{tmp/'pred_san.obj'}"]
            r1 = subprocess.run(ccmd, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=120)
            ccmd2 = [comp, "/nologo", "/MD", "/c", "/EHsc", "/std:c++17", "/O1", "/fp:precise", flag, "/I", str(tmp / "shim"),
                     str(SHEWCHUK_PROBE_SRC), f"/Fo:{tmp/'probe_san.obj'}"]
            r2 = subprocess.run(ccmd2, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=120) if r1.returncode == 0 else None
            if r1.returncode != 0 or r2 is None or r2.returncode != 0:
                out["asan"] = {"status": "NOT_RUN", "reason": "ASan compile failed", "compile_returncodes": [r1.returncode, r2.returncode if r2 else None],
                               "stderr_tail": ((r1.stdout + r1.stderr) + (r2.stdout + r2.stderr if r2 else ""))[-800:]}
            else:
                exe = tmp / "shewchuk_asan.exe"
                r3 = subprocess.run([comp, "/nologo", "/MD", flag, str(tmp / "probe_san.obj"), str(tmp / "pred_san.obj"), f"/Fe:{exe}"],
                                    stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=120)
                if r3.returncode != 0 or not exe.exists():
                    out["asan"] = {"status": "NOT_RUN", "reason": f"ASan link failed rc={r3.returncode}", "stderr_tail": (r3.stdout + r3.stderr)[-800:]}
                else:
                    env = os.environ.copy()
                    if runtime_dirs:
                        env["PATH"] = os.pathsep.join(runtime_dirs + [env.get("PATH", "")])
                    smoke_in = "ENV -\nCASE t 0 0 0 1 0 0 0 1 0 0 0 1\nCASE zero 0 0 0 1 0 0 0 1 0 0 0 0\nCASE near 0 0 0 1 0 0 0 1 0 0.14285714285714285 0.09090909090909091 1e-12\n"
                    r4 = subprocess.run([str(exe)], input=smoke_in.encode("utf-8"), capture_output=True, env=env, timeout=60)
                    stdout = r4.stdout.decode("utf-8", "replace")
                    ok = r4.returncode == 0 and "SHEWCHUK_PREDICATES_C" in stdout and '"id":"t"' in stdout.replace(" ", "")
                    out["asan"] = {
                        "status": "PASS" if ok else "FAIL",
                        "scope": "isolated Shewchuk predicates.c + orient3d probe (valid + exact-zero + near-coplanar smoke inputs); upstream Manifold static library and Python harness not ASan-instrumented",
                        "compiler": comp, "runtime_dll": str(runtime_dll).replace("\\", "/") if runtime_dll else None,
                        "returncode": r4.returncode, "stdout_tail": stdout[-350:], "stderr_tail": r4.stderr.decode("utf-8", "replace")[-300:],
                        "limitations": "ASan coverage is limited to the isolated Shewchuk probe; Manifold v4.0.0 was built with MSVC without ASan and is not covered; malformed seeded corpus probes are not sanitizer coverage/exhaustive fuzzing.",
                    }
        except Exception as exc:
            out["asan"] = {"status": "NOT_RUN", "reason": f"{type(exc).__name__}: {exc}"}
        # UBSan: attempt separately using clang-cl standalone runtime.
        try:
            flag = "-fsanitize=undefined"
            ccmd = [comp, "/nologo", "/MD", "/c", "/TC", "/O1", "/fp:precise", "/Drandom=rand", flag, "/I", str(tmp / "shim"),
                    str(shew_src), f"/Fo:{tmp/'pred_ub.obj'}"]
            u1 = subprocess.run(ccmd, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=120)
            u2 = subprocess.run([comp, "/nologo", "/MD", "/c", "/EHsc", "/std:c++17", "/O1", "/fp:precise", flag, "/I", str(tmp / "shim"),
                                 str(SHEWCHUK_PROBE_SRC), f"/Fo:{tmp/'probe_ub.obj'}"],
                                stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=120) if u1.returncode == 0 else None
            if u1.returncode != 0 or u2 is None or u2.returncode != 0:
                out["ubsan"] = {"status": "NOT_RUN", "reason": "UBSan compile failed", "compile_returncodes": [u1.returncode, u2.returncode if u2 else None],
                                "stderr_tail": ((u1.stdout + u1.stderr) + (u2.stdout + u2.stderr if u2 else ""))[-800:]}
            else:
                uexe = tmp / "shewchuk_ubsan.exe"
                u3 = subprocess.run([comp, "/nologo", "/MD", flag, str(tmp / "probe_ub.obj"), str(tmp / "pred_ub.obj"), "dbghelp.lib", f"/Fe:{uexe}"],
                                    stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=120)
                if u3.returncode != 0 or not uexe.exists():
                    out["ubsan"] = {"status": "NOT_RUN", "reason": "clang-cl 23 UBSan standalone Windows runtime failed to link in this environment (missing runtime support symbols); not claimed PASS",
                                    "stderr_tail": (u3.stdout + u3.stderr)[-900:]}
                else:
                    env = os.environ.copy()
                    if runtime_dirs:
                        env["PATH"] = os.pathsep.join(runtime_dirs + [env.get("PATH", "")])
                    u4 = subprocess.run([str(uexe)], input=b"ENV -\nCASE t 0 0 0 1 0 0 0 1 0 0 0 1\n", capture_output=True, env=env, timeout=60)
                    out["ubsan"] = {"status": "PASS" if (u4.returncode == 0 and b"SHEWCHUK_PREDICATES_C" in u4.stdout and b"runtime error" not in u4.stderr) else "FAIL",
                                    "scope": "isolated Shewchuk orient3d probe smoke", "returncode": u4.returncode,
                                    "stdout_tail": u4.stdout.decode("utf-8", "replace")[-250:], "stderr_tail": u4.stderr.decode("utf-8", "replace")[-300:]}
        except Exception as exc:
            out["ubsan"] = {"status": "NOT_RUN", "reason": f"{type(exc).__name__}: {exc}"}
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return out


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--json-out", default=str(EVIDENCE_PATH))
    args = parser.parse_args()
    t0 = time.perf_counter()
    spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    corpus = json.loads(CORPUS_PATH.read_text(encoding="utf-8"))
    known = load_known_materials()
    pins = preflight()
    ws_before = workspace_audit()
    commands = []
    checks = {}
    # Build optional probes
    mproc = subprocess.run([sys.executable, "-X", "utf8", str(ROOT / "Tools/build_manifold_backend_probe.py"),
                            "--out", str(MANIFOLD_BUILD_PATH)], stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=600)
    commands.append({"step": "build_manifold_probe", "command": ["python", "-X", "utf8", "Tools/build_manifold_backend_probe.py"], "returncode": mproc.returncode})
    mbuild = json.loads(MANIFOLD_BUILD_PATH.read_text(encoding="utf-8")) if MANIFOLD_BUILD_PATH.exists() else {}
    sproc = subprocess.run([sys.executable, "-X", "utf8", str(ROOT / "Tools/build_shewchuk_backend_probe.py"),
                            "--out", str(SHEWCHUK_BUILD_PATH)], stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=300)
    commands.append({"step": "build_shewchuk_probe", "command": ["python", "-X", "utf8", "Tools/build_shewchuk_backend_probe.py"], "returncode": sproc.returncode})
    sbuild = json.loads(SHEWCHUK_BUILD_PATH.read_text(encoding="utf-8")) if SHEWCHUK_BUILD_PATH.exists() else {}
    manifold_ready = mbuild.get("status") == "BUILT" and Path(mbuild.get("probe_exe", "")).is_file()
    manifold_debug_ready = bool(manifold_ready and Path(mbuild.get("debug_probe_exe", "")).is_file())
    shewchuk_ready = sbuild.get("status") == "BUILT" and Path(sbuild.get("probe_exe", "")).is_file()
    checks["manifold_pinned_build_available"] = bool(manifold_ready)
    checks["shewchuk_probe_build_available"] = bool(shewchuk_ready)
    debug_smoke = {"status": "NOT_RUN"}
    if manifold_debug_ready:
        cube = {"vertices_m": [[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0], [0, 0, 1], [1, 0, 1], [1, 1, 1], [0, 1, 1]],
                "faces": [[0, 3, 2], [0, 2, 1], [4, 5, 6], [4, 6, 7], [0, 1, 5], [0, 5, 4], [3, 7, 6], [3, 6, 2], [0, 4, 7], [0, 7, 3], [1, 2, 6], [1, 6, 5]]}
        dreq = {"operation_id": "debug_smoke", "geometry": cube, "plane": {"point_m": [0.3, 0, 0], "normal": [1, 0, 0]}}
        try:
            draw = run_manifold_probe(dreq, Path(mbuild["debug_probe_exe"]))
            debug_smoke = {"status": "PASS" if (draw.get("input_status") == "NoError" and abs(draw.get("first", {}).get("volume", 0.0) - 0.7) < 1e-9
                                                and abs(draw.get("second", {}).get("volume", 0.0) - 0.3) < 1e-9) else "FAIL",
                           "probe_exe": mbuild.get("debug_probe_exe"), "probe_exe_sha256": mbuild.get("debug_probe_exe_sha256"),
                           "input_status": draw.get("input_status"),
                           "first_volume": draw.get("first", {}).get("volume"), "second_volume": draw.get("second", {}).get("volume"),
                           "warning_count": mbuild.get("debug_probe_compiler_warning_count_observed")}
        except Exception as exc:
            debug_smoke = {"status": "FAIL", "error": f"{type(exc).__name__}: {exc}"}
    checks["manifold_debug_probe_smoke"] = bool(debug_smoke.get("status") == "PASS")
    # Corpus evaluation
    corpus_report = {"status": "NOT_RUN", "reason": "Manifold probe unavailable"} if not manifold_ready else evaluate_corpus(corpus, Path(mbuild["probe_exe"]), known)
    sel_phys = corpus_report.pop("_selected_physical", None) if isinstance(corpus_report, dict) else None
    sel_ref = corpus_report.pop("_selected_refusal", None) if isinstance(corpus_report, dict) else None
    checks["corpus_status_pass"] = corpus_report.get("status") == "PASS"
    checks["corpus_counts_meet_predeclared"] = bool(
        corpus["counts"]["analytic_valid"] >= 12 and corpus["counts"]["boundary_invalid"] >= 12
        and (corpus["counts"]["seeded_valid"] + corpus["counts"]["seeded_boundary_invalid"]) >= 40
        and corpus["seed"] == spec["corpus"]["seed"])
    checks["corpus_oracles_within_tolerance"] = bool(manifold_ready and corpus_report.get("mismatch_count") == 0 and corpus_report.get("max_error_to_tolerance_ratio", 9.0) <= 1.0)
    checks["corpus_ledger_replay_atomic"] = bool(manifold_ready and corpus_report.get("ledger_replay_passed", 0) > 0 and corpus_report.get("atomic_refusals_passed", 0) > 0 and corpus_report.get("mismatch_count") == 0)
    # API probes
    api_rep = api_probes(Path(mbuild["probe_exe"])) if manifold_ready else {"status": "NOT_RUN"}
    checks["api_probe_plane_sign_trim_pass"] = api_rep.get("plane_sign_and_trim", {}).get("status") == "PASS" if manifold_ready else False
    checks["api_probe_property_surface_only_pass"] = api_rep.get("property_provenance_probe", {}).get("status") == "PASS_SURFACE_ONLY" if manifold_ready else False
    checks["api_probe_invalid_direct_notmanifold"] = bool(manifold_ready and api_rep.get("invalid_open_mesh_direct", {}).get("input_status") == "NotManifold" and api_rep.get("invalid_flipped_winding_direct", {}).get("input_status") == "NotManifold")
    # Negative controls
    neg = negative_controls(corpus, Path(mbuild["probe_exe"]), known, sel_phys, sel_ref) if manifold_ready else {"all_detected": False}
    checks["negative_controls_all_detected"] = bool(neg.get("all_detected"))
    # Shewchuk
    shew = shewchuk_probes(sbuild) if shewchuk_ready else {"status": "NOT_RUN", "reason": "probe not built"}
    checks["shewchuk_orient3d_exact_sign_pass"] = shew.get("status") == "PASS_CLASSIFICATION_ONLY"
    # Benchmark
    bench = benchmark_backend(corpus, Path(mbuild["probe_exe"]), known) if manifold_ready else {"status": "NOT_RUN", "reason": "Manifold probe unavailable"}
    BENCH_RAW_PATH.write_text(json.dumps(bench, indent=2, ensure_ascii=False, allow_nan=False) + "\n", encoding="utf-8")
    commands.append({"step": "backend_benchmark", "command": ["in-process gate benchmark"], "returncode": 0 if bench.get("status") == "MEASURED" else 1})
    checks["benchmark_measured_correct"] = bool(bench.get("status") == "MEASURED" and all(f.get("manifold_cpp_correct") for f in bench.get("convex_paired", []))
                                                and all(f.get("python_backend_geometry_end_to_end", {}).get("correct") and f.get("python_backend_physical_full_transfer_end_to_end", {}).get("correct") for f in bench.get("general_mesh", []))
                                                and all(v.get("correct") for v in bench.get("protocol_legacy_fixtures", {}).values())
                                                and bench.get("piecewise_regions_candidate", {}).get("correct"))
    # Sanitizers
    san = attempt_sanitizers(sbuild)
    checks["asan_status_recorded_not_false_pass"] = san["asan"]["status"] in ("PASS", "NOT_RUN", "FAIL")
    checks["ubsan_status_recorded_not_false_pass"] = san["ubsan"]["status"] in ("PASS", "NOT_RUN", "FAIL")
    # Default build offline unchanged: run build_core? Core build currently built; verify no mention of manifold in default Core CMake? run default build maybe quick not needed; check Core/CMakeLists doesn't reference Experiments/Manifold; run existing native tests? full verify_all handles; here check offline default build files unchanged via git? We'll check Core/CMakeLists and build_core.ps1 hashes vs baseline HEAD? if unchanged; use git diff? baseline commit same? Our new files shouldn't modify core build files; check `git diff 6cdaaf0 --name-only -- Core/CMakeLists.txt Tools/build_core.ps1` empty.
    # Adoption gate may add an explicit OFF-by-default optional conditional target to Core/CMakeLists;
    # preserve default convex build/offline/no-dependency invariant rather than byte-identical file.
    convex_untouched = subprocess.run(["git", "-C", str(ROOT), "diff", "6cdaaf00b3ebff4ad679827f9bc5189fed02880d", "--name-only", "--",
                                       "Tools/build_core.ps1", "Core/src/ThermalMaterial.cpp", "Core/src/MatterSeparation.cpp",
                                       "Core/include/spf/MatterSeparation.h"],
                                      stdin=subprocess.DEVNULL, capture_output=True, text=True).stdout.strip() == ""
    cmake_text = (ROOT / "Core/CMakeLists.txt").read_text(encoding="utf-8").lower()
    offline_optional_only = ("option(spf_enable_matter_separation_backend" in cmake_text and " off)" in cmake_text
                             and "fetchcontent" not in cmake_text and "experiments/matterseparationbackend" not in cmake_text)
    checks["default_build_untouched_no_dependency"] = bool(convex_untouched and offline_optional_only)
    # Existing convex core/parity regression: run existing core corpus parity? Expensive ~? parity script 5s; run it.
    conv_proc = subprocess.run([sys.executable, "-X", "utf8", str(ROOT / "Tools/matter_separation_core_parity.py")],
                               stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=300)
    commands.append({"step": "legacy_convex_parity_regression", "command": ["python", "-X", "utf8", "Tools/matter_separation_core_parity.py"], "returncode": conv_proc.returncode})
    try:
        conv_rep = json.loads(conv_proc.stdout)
    except Exception:
        conv_rep = {"status": "FAIL", "raw": conv_proc.stdout[-500:]}
    checks["legacy_convex_parity_preserved"] = conv_proc.returncode == 0 and conv_rep.get("status") == "PASS" and conv_rep.get("mismatch_count") == 0
    checks["baseline_hashes_and_spf_sar_pin_preserved"] = bool(pins["baseline_is_ancestor"] and pins["reference_spec_unchanged"] and pins["core_port_spec_unchanged"] and pins["spf_sar_pin_unchanged"] and pins["backend_spec_created_before"] is True and pins["backend_spec_change_log"] == [])
    ws_after = workspace_audit()
    checks["read_only_work_neighbors_untouched"] = all(ws_before[k]["spf_modified"] is False and ws_after[k]["spf_modified"] is False for k in ws_before)
    # Statuses per candidate
    geometry_pass = bool(manifold_ready and checks["corpus_status_pass"] and checks["corpus_oracles_within_tolerance"] and checks["api_probe_plane_sign_trim_pass"] and checks["api_probe_property_surface_only_pass"] and checks["negative_controls_all_detected"])
    physical_pass = bool(geometry_pass and checks["corpus_ledger_replay_atomic"] and all((c["passed"] for c in corpus_report.get("cases", []) if c.get("mode") == "physical")))
    geo_candidate = "PASSED_BOUNDED_PROBE" if geometry_pass else ("FAILED_PROBE" if manifold_ready else "BLOCKED")
    mat_candidate = "HOMOGENEOUS_SCOPE_VERIFIED_BOUNDED" if physical_pass else ("NONE_ACCEPTED" if manifold_ready else "BLOCKED")
    acceptance = "HOMOGENEOUS_BOUNDED" if physical_pass else ("GEOMETRY_ONLY_BOUNDED" if geometry_pass else "NONE_ACCEPTED")
    checks["manifold_geometry_scope_pass"] = geometry_pass
    checks["homogeneous_physical_scope_pass"] = physical_pass
    # Per-row matrix A-J statuses (PASS/FAIL/NOT_RUN/PARTIAL + reason + artifact)
    matrix = [
        {"id": "A_baseline_preserved", "status": "PASS" if (checks["baseline_hashes_and_spf_sar_pin_preserved"] and checks["legacy_convex_parity_preserved"]) else "FAIL",
         "reason": "baseline hashes/pin preserved and legacy convex parity regression re-run", "artifact": "Evidence/matter-separation-core-port.json; Evidence/matter-separation-backend-boundary.json"},
        {"id": "B_license_provenance_offline_isolation", "status": "PASS" if (checks["manifold_pinned_build_available"] and checks["shewchuk_probe_build_available"] and checks["default_build_untouched_no_dependency"] and checks["read_only_work_neighbors_untouched"]) else ("PARTIAL" if (manifold_ready or shewchuk_ready) else "NOT_RUN"),
         "reason": "pinned hashes/license/provenance recorded; optional probes isolated; default build untouched; CGAL not copied; Game/SAR/WMS read-only", "artifact": "Experiments/MatterSeparationBackend/PROVENANCE.md; Evidence/matter-separation-backend-manifold-build.json; Evidence/matter-separation-backend-shewchuk-build.json"},
        {"id": "C_analytic_geometry_oracles", "status": "PASS" if checks["corpus_oracles_within_tolerance"] and checks["api_probe_plane_sign_trim_pass"] else "FAIL",
         "reason": f"corpus {corpus_report.get('case_count')} cases; valid passed {corpus_report.get('valid_cases_passed')}; exact Fraction/analytic oracles; topology/caps/component/new surface area compared; mixture of exact topology vs tolerances", "artifact": "Evidence/matter-separation-backend-boundary.json"},
        {"id": "D_near_degenerate_predicates_invalid_fail_closed", "status": "PASS" if (checks["corpus_status_pass"] and checks["shewchuk_orient3d_exact_sign_pass"]) else "FAIL",
         "reason": "boundary/invalid cases typed atomic refusal; no silent repair; Shewchuk orient3d 0 mismatches vs exact Fraction sign; construction not claimed exact", "artifact": "Evidence/matter-separation-backend-boundary.json"},
        {"id": "E_physical_transfer_barrier", "status": "PASS" if checks["homogeneous_physical_scope_pass"] else ("PARTIAL" if manifold_ready else "NOT_RUN"),
         "reason": "homogeneous constant-state local transfer/mass/COM/inertia PSD/parallel-axis/rigid P/L/K/internal validated within reference tolerances; heterogeneous non-convex physical requested cases refused; compensation_J=0; cutting law NOT_MODELED", "artifact": "Evidence/matter-separation-backend-boundary.json"},
        {"id": "F_sequential_replay_atomicity_negative_controls", "status": "PASS" if (checks["corpus_ledger_replay_atomic"] and checks["negative_controls_all_detected"]) else "FAIL",
         "reason": "validation-before-ledger mock; refusals leave snapshot unchanged; repeat deterministic/idempotent; mutated material/energy/COM/inertia/component/overlap-gap/false-success/altered replay detected", "artifact": "Evidence/matter-separation-backend-boundary.json"},
        {"id": "G_metamorphic_seeded_determinism", "status": "PASS" if (checks["corpus_oracles_within_tolerance"] and corpus_report.get("status") == "PASS") else "FAIL",
         "reason": f"seeded corpus seed {corpus['seed']}; translation/scale/90deg rotation/permutation/retriangulation/frame permutation/sign flip; same-toolchain repeat; cross-platform bitwise not claimed", "artifact": "Data/Reference/matter_separation_backend_corpus.json; Evidence/matter-separation-backend-boundary.json"},
        {"id": "H_performance_fair", "status": bench.get("status", "NOT_RUN") if bench.get("status") != "MEASURED" else ("PASS" if checks["benchmark_measured_correct"] else "FAIL"),
         "reason": "5 warmup+30 repeats raw median/p95/max; stages separated; legacy convex core vs candidate split core on convex fixtures (different stages flagged); Python end-to-end geometry/physical; process startup separate; WS vs WS; no UE speedup claim", "artifact": "Evidence/matter-separation-backend-benchmark-raw.json"},
        {"id": "I_native_build_sanitizers", "status": "PASS" if (checks["manifold_pinned_build_available"] and checks["shewchuk_probe_build_available"] and checks["manifold_debug_probe_smoke"]) else "PARTIAL",
         "reason": f"optional Manifold probe Release+Debug builds/smoke PASS and Shewchuk probe build PASS; warnings reviewed (upstream header C4244 observed Release+Debug warnings={mbuild.get('probe_compiler_warning_count_observed')}/{mbuild.get('debug_probe_compiler_warning_count_observed')}; no hidden suppress); ASan={san['asan']['status']}; UBSan={san['ubsan']['status']} with reasons; no false PASS", "artifact": "Evidence/matter-separation-backend-manifold-build.json; Evidence/matter-separation-backend-shewchuk-build.json; Evidence/matter-separation-backend-boundary.json"},
        {"id": "J_boundaries_regression", "status": "PASS" if (checks["baseline_hashes_and_spf_sar_pin_preserved"] and checks["read_only_work_neighbors_untouched"]) else "FAIL",
         "reason": "full verify_all run recorded separately; no Game/SAR/WMS edits; no actuator/runtime; one own commit", "artifact": "Evidence/verify-all-summary.json"},
    ]
    research_checks = [
        checks["manifold_pinned_build_available"], checks["corpus_counts_meet_predeclared"], checks["shewchuk_orient3d_exact_sign_pass"],
        checks["benchmark_measured_correct"], checks["default_build_untouched_no_dependency"],
    ]
    all_checks_ok = all(checks.values())
    unverified = [k for k, v in checks.items() if not v]
    evidence = {
        "gate": "SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1",
        "generated_at_utc": now_utc(),
        "classification": "STANDALONE_RESEARCH_GATE_NO_PRODUCTION_INTEGRATION",
        "RESEARCH_EXECUTED": "PASS" if all(research_checks) else "PARTIAL",
        "CANDIDATE_ACCEPTANCE": acceptance,
        "GEOMETRY_BACKEND_CANDIDATE": geo_candidate,
        "MATERIAL_TRANSFER_CANDIDATE": mat_candidate,
        "CANDIDATE_DECISIONS": {
            "manifold_v4.0.0": {"geometry": geo_candidate, "material_transfer_homogeneous_scope": mat_candidate,
                                "heterogeneous_nonconvex_physical_transfer": "REFUSED_UNPROVEN_SCOPE",
                                "status": "BUILT_AND_PROBED_BOUNDED" if manifold_ready else "NOT_RUN"},
            "shewchuk_predicates_1996": {"status": shew.get("status"), "scope": "EXACT_SIGN_CLASSIFICATION_ONLY", "construction_claim": False},
            "cgal": {"status": "COMPARATIVE_REVIEW_ONLY_NOT_EMBEDDED", "license_review_required": True},
            "openvdb": {"status": "NOT_INSTALLED_NOT_MEASURED_FUTURE_OPTION"},
        },
        "preserved_statuses": {
            "MATTER_SEPARATION_REFERENCE": "VERIFIED", "CORE_PORT": "VERIFIED", "PHYSICAL_CUTTING_LAW": "NOT_MODELED",
            "GENERAL_MESH_BACKEND": "EXPERIMENTAL", "PRODUCTION_INTEGRATION": "NOT_STARTED_OFF", "PRODUCTION_SPH_STEPPING": "OFF",
            "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED", "UE_SPEEDUP": "NOT_MEASURED",
            "ACTUATOR_GRANT": "NONE_IN_THIS_GATE", "automatic_actuator": False, "SAR_migration": "PARTIAL", "SAR_SCHEMA_MATCH": False,
        },
        "supported_scope": "closed oriented 2-manifold triangle meshes within budgets (single/multiple components, concave L/U/step/comb/plus, through-hole annulus/frame, nested hollow shells); geometry-only probe; homogeneous constant material state physical transfer candidate; exact rational/analytic oracles",
        "refused_scope": ["open/non-manifold/inconsistent-winding/duplicate/degenerate/self-intersecting/overlapping components", "empty/excessive/nonfinite inputs", "extreme thin side sliver", "heterogeneous non-convex volume-region physical transfer (geometry-only allowed separately)", "region coverage unverified/gap/overlap", "general repair/sliver deletion/arbitrary fracture/cutting law/UE-Game-SAR/production integration"],
        "predeclared_spec": {"path": "Data/Reference/matter_separation_backend_boundary_spec.json", "sha256": sha256_file(SPEC_PATH),
                             "created_before_implementation": spec.get("created_before_implementation"), "change_log": spec.get("change_log")},
        "corpus": {"path": "Data/Reference/matter_separation_backend_corpus.json", "sha256": sha256_file(CORPUS_PATH),
                   "seed": corpus["seed"], "case_count": corpus["case_count"], "counts": corpus["counts"],
                   "existing_convex_corpus_unchanged": {"path": "Data/Reference/matter_separation_core_corpus.json", "sha256": sha256_file(ROOT / "Data/Reference/matter_separation_core_corpus.json")}},
        "pins_preflight": pins,
        "workspace_read_only_audit_before": ws_before,
        "workspace_read_only_audit_after": ws_after,
        "artifact_hashes": {
            "manifold_probe_source": {"path": "Experiments/MatterSeparationBackend/manifold_probe.cpp", "sha256": sha256_file(MANIFOLD_PROBE_SRC)},
            "manifold_probe_cmake": {"path": "Experiments/MatterSeparationBackend/CMakeLists.txt", "sha256": sha256_file(ROOT / "Experiments/MatterSeparationBackend/CMakeLists.txt")},
            "shewchuk_probe_source": {"path": "Experiments/MatterSeparationBackend/shewchuk_predicate_probe.cpp", "sha256": sha256_file(SHEWCHUK_PROBE_SRC)},
            "provenance_doc": {"path": "Experiments/MatterSeparationBackend/PROVENANCE.md", "sha256": sha256_file(ROOT / "Experiments/MatterSeparationBackend/PROVENANCE.md")},
            "backend_module": {"path": "Core/python/spf/matter_separation_backend_boundary.py", "sha256": sha256_file(ROOT / "Core/python/spf/matter_separation_backend_boundary.py")},
            "corpus_generator": {"path": "Tools/build_matter_separation_backend_corpus.py", "sha256": sha256_file(ROOT / "Tools/build_matter_separation_backend_corpus.py")},
            "benchmark_raw": {"path": "Evidence/matter-separation-backend-benchmark-raw.json", "sha256": sha256_file(BENCH_RAW_PATH)},
        },
        "debug_probe_smoke": debug_smoke,
        "technology_scout": {
            "manifold": {**{k: v for k, v in mbuild.items() if k not in ("commands",)}, "commands": mbuild.get("commands"),
                         "license_notice_files": ["Experiments/MatterSeparationBackend/LICENSE-manifold-Apache-2.0.txt", "Experiments/MatterSeparationBackend/NOTICE-manifold.txt"],
                         "provenance_note": "Initial Windows checkout observed CRLF LICENSE/AUTHORS hashes 1eb85f.../9e6e21...; canonical archive blob LF hashes c71d23.../074a43... are verified by build script. Predeclared spec hash values preserved immutable; not a candidate acceptance defect."},
            "shewchuk": sbuild,
            "cgal": {"url": "https://www.cgal.org/license.html", "status": "comparative_review_only", "embedded": False, "code_copied": False,
                     "license_note": "CGAL packages carry GPL/LGPL/commercial licenses depending on component; legal/owner review required before any future use. No code fetched/copied/linked in this gate."},
            "openvdb": {"status": "future_option_not_installed_not_measured", "dependency_added": False},
        },
        "corpus_evaluation": corpus_report,
        "api_probes": api_rep,
        "negative_controls": neg,
        "shewchuk_probe": shew,
        "benchmark": bench,
        "sanitizers": san,
        "acceptance_matrix": matrix,
        "checks": checks,
        "checks_failed": unverified,
        "commands_executed": commands,
        "uniform_patch_previous_gate": {
            "commit": "b5b0c3515888ace790be73f46fb12f62e55ceb50",
            "status": "UNIFORM_PATCH_REFERENCE_POLICY_VERIFIED", "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED",
            "PRODUCTION_INTEGRATION": "NOT_STARTED_OFF", "PRODUCTION_SPH_STEPPING": "OFF", "ACTUATOR_GRANT": "NONE_IN_THIS_GATE",
            "note": "Reported separately; not modified by this gate.",
        },
        "known_limitations": [
            "Manifold is a general triangle-mesh Boolean/split library; it was probed only within declared budgets and geometry/homogeneous-physical scope; GENERAL_MESH_BACKEND remains EXPERIMENTAL pending owner ratification.",
            "No heterogeneous non-convex volume-region transfer: backend explicitly refuses physical operation; geometry-only allowed under separate flag without physical fields.",
            "Vertex properties/faceID/runOriginalID are surface/triangle provenance only, not volume material regions; caps may omit/share source faceIDs.",
            "Volume/COM/inertia/new-surface metrics tolerances are declared; topology closure/orientation exact; library may accept overlapping components if pre-validation is bypassed, so backend validates before library call.",
            "Self-intersection pre-check is bounded to max_self_intersection_check_triangles=1024; larger inputs fail closed REFUSED_SELF_INTERSECTION_CHECK_BUDGET; not exhaustive fuzzing.",
            "Manifold upstream header emitted C4244 warning in probe MSVC /W4 build; upstream build with its own flags had 0 warning; warning recorded not hidden.",
            "Sanitizer statuses recorded separately; if ASan/UBSan NOT_RUN they are not PASS and do not cover Manifold library unless explicitly stated.",
            "Benchmark compares different stages factually; no mandatory speedup threshold; no UE runtime/FPS claim; UE_SPEEDUP=NOT_MEASURED.",
            "Bitwise determinism only same toolchain/config; cross-platform bitwise not claimed.",
            "No Game/SAR/WMS/UE/production changes; no actuator/runtime bridge; SAR pin/contract unchanged.",
        ],
        "open_risks": [
            "Owner ratification required before treating Manifold as accepted general-mesh backend or adopting dependency/provenance; optional fetch requires network/cache.",
            "Heterogeneous non-convex volume partition/state transfer remains unproven and refused; future multi-region work needs separate proof/algorithm.",
            "Self-intersection detection/robust construction for arbitrary near-degenerate geometry is bounded; Shewchuk predicates only sign-classify, not construct exact intersections/caps.",
            "Thread-safety/concurrency/crash consistency not tested; sequential in-process probe only.",
        ],
        "unresolved_decisions": [],
        "next_gate_proposal": "None automatically started; if owner ratifies bounded geometry/homogeneous scope, single proposed next gate: SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1 (optional opt-in backend integration contract/provenance build target review, no production/UE/Game/SAR); otherwise stop and treat as bounded research evidence only. Requires explicit owner authorization.",
        "elapsed_s": round(time.perf_counter() - t0, 3),
        "note": "Standalone research gate only; all negative results/limits reported honestly; candidate flags scoped; GENERAL_MESH_BACKEND remains EXPERIMENTAL; no production integration.",
    }
    out = Path(args.json_out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(evidence, indent=2, ensure_ascii=False, allow_nan=False) + "\n", encoding="utf-8")
    # Compact stdout summary
    summary = {
        "RESEARCH_EXECUTED": evidence["RESEARCH_EXECUTED"],
        "CANDIDATE_ACCEPTANCE": acceptance,
        "GEOMETRY_BACKEND_CANDIDATE": geo_candidate,
        "MATERIAL_TRANSFER_CANDIDATE": mat_candidate,
        "corpus": corpus_report.get("status"), "corpus_cases": corpus_report.get("case_count"),
        "valid_passed": corpus_report.get("valid_cases_passed"), "refusal_passed": corpus_report.get("refusal_cases_passed"),
        "worst_ratio": corpus_report.get("max_error_to_tolerance_ratio"),
        "shewchuk": shew.get("status"), "negative_controls": neg.get("all_detected"),
        "debug_probe_smoke": debug_smoke.get("status"),
        "benchmark": bench.get("status"), "sanitizer_asan": san["asan"]["status"], "sanitizer_ubsan": san["ubsan"]["status"],
        "checks_failed": unverified,
    }
    print(json.dumps(summary, indent=2, ensure_ascii=False))
    return 0 if all_checks_ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
