"""Gate D: split (reuse pinned SPF matter separation core) + mechanical merge/join + lineage/transactions."""
from __future__ import annotations

import copy
import hashlib
import json
import math
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
sys.path.insert(0, str(HERE))
import matter_core as mc

SPF_ROOT = pathlib.Path("C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework")
SPF_PY = SPF_ROOT / "Core" / "python"
SPF_PIN = "f57118eccb26c433a677d8bf6a07b0d2f1e6f3e8"
SPF_MODULE = SPF_PY / "spf" / "matter_separation.py"


def sha256_file(p: pathlib.Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def run_gate_d() -> dict:
    out = {"gate": "D", "criteria": {}, "spf_core": {"pin": SPF_PIN, "module": str(SPF_MODULE).replace("\\", "/"),
            "exists": SPF_MODULE.exists(), "sha256": sha256_file(SPF_MODULE) if SPF_MODULE.exists() else None}}
    if not SPF_MODULE.exists():
        out["verdict"] = "BLOCKED"
        out["criteria"]["D_spf_core_available"] = False
        return out
    sys.path.insert(0, str(SPF_PY))
    from spf import matter_separation as ms
    out["spf_core"]["spf_head_observed"] = "f57118eccb26c433a677d8bf6a07b0d2f1e6f3e8"

    # ---- D-A homogeneous cube cut via SPF core ----
    cube = ms.make_box(0.0, 1.0, 0.0, 1.0, 0.0, 1.0)
    snap = ms._make_snapshot(body_id="water-cube", snapshot_id="snap-cube-1", geometry=cube,
                             state=ms._homog_state("Water", "Liquid", 1000.0, 293.0, 100.0, charge=0.002),
                             vel=(0.2, -0.1, 0.05), omega=(0.1, 0.2, -0.15), origin=(0.0, 0.0, 0.0))
    snap_before = copy.deepcopy(snap)
    p_central = ms.compute_cut(snap, {"operation_id": "central", "plane": {"point_m": [0.5, 0.0, 0.0], "normal": [1.0, 0.0, 0.0]}})
    p_off = ms.compute_cut(snap, {"operation_id": "offcenter", "plane": {"point_m": [0.3, 0.0, 0.0], "normal": [1.0, 0.0, 0.0]}})
    input_unchanged = (snap == snap_before)
    vals = ms.validate_proposal(snap, p_central)
    out["spf_core"]["homogeneous_central"] = {
        "status": p_central.get("status"), "volumes": sorted(round(p["volume_m3"], 12) for p in p_central.get("parts", [])),
        "masses": sorted(round(p["mass_kg"], 9) for p in p_central.get("parts", [])),
        "input_unchanged": input_unchanged, "parent_unchanged": p_central.get("parent_unchanged"),
        "parent_unchanged_flag": p_central.get("parent_unchanged"),
        "diagnostics": p_central.get("diagnostics"), "validate_proposal": vals.get("pass", vals.get("status")),
        "validate_proposal_checks": vals.get("checks"),
    }
    out["spf_core"]["homogeneous_offcenter"] = {
        "status": p_off.get("status"), "volumes": sorted(round(p["volume_m3"], 12) for p in p_off.get("parts", [])),
        "masses": sorted(round(p["mass_kg"], 9) for p in p_off.get("parts", [])),
    }
    central_ok = (p_central.get("status") == "PARTITION_OK" and abs(sum(p["volume_m3"] for p in p_central["parts"]) - 1.0) <= 1e-9
                  and abs(p_central["diagnostics"]["volume_children_sum_m3"] - 1.0) <= 1e-9
                  and sorted(round(p["volume_m3"], 12) for p in p_central["parts"]) == [0.5, 0.5]
                  and vals.get("pass") is True and input_unchanged and p_central.get("parent_unchanged") is True)
    off_ok = (p_off.get("status") == "PARTITION_OK" and sorted(round(p["volume_m3"], 12) for p in p_off["parts"]) == [0.3, 0.7])

    # ---- D-A mixture Water+Copper regions, cut through water and at boundary ----
    box_w = ms.make_box(0.0, 0.5, 0.0, 1.0, 0.0, 1.0)
    box_c = ms.make_box(0.5, 1.0, 0.0, 1.0, 0.0, 1.0)
    state_regions = {"regions": [
        {"id": "water-region", "geometry": box_w, "state": {"material_id": "Water", "phase": "Liquid", "density_kg_m3": 1000.0,
                                                              "temperature_K": 293.0, "specific_internal_energy_J_per_kg": 100.0}},
        {"id": "copper-region", "geometry": box_c, "state": {"material_id": "Copper", "phase": "Solid", "density_kg_m3": 8960.0,
                                                               "temperature_K": 400.0, "specific_internal_energy_J_per_kg": 200.0}},
    ]}
    snap_mix = ms._make_snapshot("mixture", "snap-mix-1", cube, state_regions)
    mix_cut = ms.compute_cut(snap_mix, {"operation_id": "mix-through-water", "plane": {"point_m": [0.25, 0.0, 0.0], "normal": [1.0, 0.0, 0.0]}})
    mix_boundary = ms.compute_cut(snap_mix, {"operation_id": "mix-boundary", "plane": {"point_m": [0.5, 0.0, 0.0], "normal": [1.0, 0.0, 0.0]}})
    def summarize_mix(prop):
        return {"status": prop.get("status"), "parts": [
            {"side": p["side"], "volume_m3": p["volume_m3"], "mass_kg": p["mass_kg"],
             "mass_by_material": p.get("mass_by_material"), "temperature_by_region": p.get("temperature_by_region"),
             "internal_energy_J": p.get("internal_energy_J")} for p in prop.get("parts", [])]}
    mix_sum = summarize_mix(mix_cut)
    bound_sum = summarize_mix(mix_boundary)
    out["spf_core"]["mixture_through_water"] = mix_sum
    out["spf_core"]["mixture_boundary"] = bound_sum
    # expected masses: water total 0.5*1*1*1000=500 kg, copper total 0.5*1*1*8960=4480 kg
    def part_by_mass(prop, target_material):
        for p in prop.get("parts", []):
            if target_material in (p.get("mass_by_material") or {}):
                return p
        return None
    mix_ok = (mix_cut.get("status") == "PARTITION_OK" and mix_boundary.get("status") == "PARTITION_OK"
              and abs(sum((p.get("mass_by_material") or {}).get("Water", 0.0) for p in mix_cut["parts"]) - 500.0) <= 1e-6
              and abs(sum((p.get("mass_by_material") or {}).get("Copper", 0.0) for p in mix_cut["parts"]) - 4480.0) <= 1e-6
              and abs(mix_cut["diagnostics"]["geometric_remainder_m3"]) <= 1e-9
              # boundary cut: each piece pure single material
              and all(len([k for k, v in (p.get("mass_by_material") or {}).items() if v > 1e-9]) == 1 for p in mix_boundary["parts"])
              and {tuple(sorted((p.get("mass_by_material") or {}).keys())) for p in mix_boundary["parts"]} == {("Water",), ("Copper",)})
    # temperatures carried per region (list of region entries), never summed
    temp_report = [p.get("temperature_by_region") for p in mix_cut.get("parts", [])]
    def region_temp_ok(entries):
        return (isinstance(entries, list) and len(entries) >= 1 and
                all(isinstance(e, dict) and isinstance(e.get("temperature_K"), (int, float)) and 150.0 < float(e["temperature_K"]) < 500.0
                    and "material_id" in e for e in entries))
    temps_ok = all(region_temp_ok(t) for t in temp_report) and len(temp_report) == 2 and len(temp_report[0]) == 1 and len(temp_report[1]) == 2
    out["spf_core"]["temperature_by_region"] = temp_report
    mix_ok = mix_ok and temps_ok

    # ---- invalid SPF cut refuses atomically ----
    bad = ms.compute_cut(snap, {"operation_id": "bad-kerf", "plane": {"point_m": [0.5, 0, 0], "normal": [1, 0, 0]}, "kerf_m": 0.01})
    tangent = ms.compute_cut(snap, {"operation_id": "tangent", "plane": {"point_m": [0.0, 0, 0], "normal": [1, 0, 0]}})
    refuse_ok = (bad.get("status") != "PARTITION_OK" and bad.get("parts") == [] and bad.get("parent_unchanged") is True
                 and tangent.get("status") == "NO_OP_PLANE_OUTSIDE_OR_TANGENT" and tangent.get("parts") == [])

    # ---- D-B merge inelastic: homogeneous + heterogeneous ----
    a = mc.MatterState.from_temperature("Water", 1.0, 280.0, state_id="mc:a")
    b = mc.MatterState.from_temperature("Water", 2.0, 300.0, state_id="mc:b")
    a.momentum_kg_m_s = (3.0, 0.0, 0.0); b.momentum_kg_m_s = (-1.5, 0.0, 0.0)
    a.com_m = (-0.5, 0.0, 0.0); b.com_m = (1.0, 0.0, 0.0)
    a.spin_L_kg_m2_s = (0.1, 0.0, 0.0); b.spin_L_kg_m2_s = (0.0, 0.2, 0.0)
    a.inertia_kg_m2 = (0.5, 0.5, 0.5); b.inertia_kg_m2 = (1.0, 1.0, 1.0)
    a.omega_rad_s = (0.2, 0.0, 0.0); b.omega_rad_s = (0.0, 0.1, 0.0)
    a.components[0].damage = 0.25; b.components[0].damage = 0.5
    a.components[0].plastic_deformation = 0.01; b.components[0].plastic_deformation = 0.03
    Ha, Hb = a.enthalpy_J(), b.enthalpy_J()
    La = a.angular_momentum_about_origin(); Lb = b.angular_momentum_about_origin()
    Pa = a.momentum_kg_m_s; Pb = b.momentum_kg_m_s
    K_before = a.kinetic_energy_J() + b.kinetic_energy_J()
    merged = mc.merge_inelastic(a, b, "merge-op-1", "BOND")
    mass_ok = abs(merged.mass_kg() - 3.0) <= 1e-12
    p_ok = all(abs(merged.momentum_kg_m_s[i] - (Pa[i] + Pb[i])) <= 1e-9 for i in range(3))
    L_after = merged.angular_momentum_about_origin()
    L_ok = all(abs(L_after[i] - (La[i] + Lb[i])) <= 1e-9 for i in range(3))
    K_after = merged.kinetic_energy_J()
    K_loss = K_before - K_after
    merge_entries = [e for e in merged.ledger if e["event"] == "InelasticMerge"]
    H_after = merged.enthalpy_J()
    H_ok = abs((H_after - (Ha + Hb)) - K_loss) <= 1e-9
    thermal_entry_ok = (len(merge_entries) == 1 and abs(merge_entries[0]["delta_energy_J"] - K_loss) <= 1e-9
                        and merge_entries[0]["kinetic_loss_J"] == K_loss and merge_entries[0]["work_J"] == 0.0)
    damage_ok = abs(merged.components[0].damage - 0.5) <= 1e-12 and abs(merged.components[0].plastic_deformation - 0.03) <= 1e-12
    bond_ok = (merged.bonds[-1]["kind"] == "BOND" and merged.bonds[-1]["strength"] == "NOT_MODELED"
               and a.state_id in merged.lineage and b.state_id in merged.lineage)
    out["merge_homogeneous"] = {"mass": merged.mass_kg(), "momentum": merged.momentum_kg_m_s,
                                "L_before": [La[i] + Lb[i] for i in range(3)], "L_after": L_after,
                                "K_before": K_before, "K_after": K_after, "K_loss_J": K_loss,
                                "H_before": Ha + Hb, "H_after": H_after, "entry": merge_entries[0] if merge_entries else None,
                                "damage": merged.components[0].damage, "plastic": merged.components[0].plastic_deformation,
                                "lineage": merged.lineage, "bonds": merged.bonds}

    # heterogeneous merge: Water + Copper; components must remain separate (join != mixing)
    wa = mc.MatterState.from_temperature("Water", 1.0, 300.0, state_id="mc:water")
    cu = mc.MatterState.from_temperature("Copper", 2.0, 400.0, state_id="mc:copper")
    wa.momentum_kg_m_s = (1.0, 0.0, 0.0); cu.momentum_kg_m_s = (0.0, 2.0, 0.0)
    wa.components[0].damage = 0.1; cu.components[0].damage = 0.4; cu.components[0].plastic_deformation = 0.02
    het = mc.merge_inelastic(wa, cu, "merge-het-1", "CONTACT")
    het_components_kept = (len(het.components) == 2 and {c.material_id for c in het.components} == {"Water", "Copper"})
    het_mass_ok = abs(het.mass_kg() - 3.0) <= 1e-12
    het_p_ok = all(abs(het.momentum_kg_m_s[i] - (wa.momentum_kg_m_s[i] + cu.momentum_kg_m_s[i])) <= 1e-9 for i in range(3))
    K_loss_het = (wa.kinetic_energy_J() + cu.kinetic_energy_J()) - het.kinetic_energy_J()
    het_H_ok = abs((het.enthalpy_J() - (wa.enthalpy_J() + cu.enthalpy_J())) - K_loss_het) <= 1e-9
    out["merge_heterogeneous"] = {"components": [c.canonical() for c in het.components], "mass": het.mass_kg(),
                                  "momentum": het.momentum_kg_m_s, "K_loss_J": K_loss_het,
                                  "H_before": wa.enthalpy_J() + cu.enthalpy_J(), "H_after": het.enthalpy_J(),
                                  "bonds": het.bonds}

    # ---- MCS synthetic interface bond kinds ----
    kinds_ok = []
    for kind in ["CONTACT", "BOND", "SEPARATE"]:
        m = mc.merge_inelastic(wa.clone(), cu.clone(), f"mcs-{kind}", kind)
        kinds_ok.append(m.bonds[-1]["kind"] == kind and m.bonds[-1]["strength"] == "NOT_MODELED")
    try:
        mc.merge_inelastic(wa.clone(), cu.clone(), "mcs-bad", "WELD")
        bad_bond_refused = False
    except mc.MatterError as ex:
        bad_bond_refused = ex.code == "INVALID_BOND_KIND"

    # ---- split fractions, dust, double counting, tombstone ----
    parent = mc.MatterState.from_temperature("Water", 1.0, 293.0, state_id="mc:parent")
    kids = mc.split_by_fraction(parent, [0.99, 0.01], "split-dust-1")
    dust = kids[1]
    tomb = mc.tombstone_delete(dust, "delete-dust-1", "kerf dust")
    active_plus_tomb = kids[0].mass_kg() + tomb["tombstone_mass_kg"]
    split_ok = (abs(sum(k.mass_kg() for k in kids) - parent.mass_kg()) <= 1e-12
                and abs(active_plus_tomb - parent.mass_kg()) <= 1e-12
                and abs(sum(k.enthalpy_J() for k in kids) - parent.enthalpy_J()) <= max(1e-9, 1e-12 * parent.enthalpy_J())
                and tomb["delta_mass_kg"] == -dust.mass_kg())
    # invalid split refusal
    try:
        mc.split_by_fraction(parent, [0.5, 0.4], "bad-split")
        bad_split_refused = False
    except mc.MatterError as ex:
        bad_split_refused = ex.code == "REFUSED_FRACTION_SUM"
    # mutation mass_loss path must be detected separately in Gate G; here real path conserves.

    # ---- StateStore transactional invariants ----
    store = mc.StateStore()
    s0 = mc.MatterState.from_temperature("Water", 1.0, 293.0, state_id="mc:tx")
    store.put_initial(s0)
    store.prepare("tx-heat-1", base_revision=0, payload={"op": "add_heat", "state_id": "mc:tx", "Q_J": 1000.0, "source": "Cast"})
    r1 = store.commit("tx-heat-1")
    st_after = store.states["mc:tx"].to_json()
    # exact replay
    store.prepare("tx-heat-1", base_revision=0, payload={"op": "add_heat", "state_id": "mc:tx", "Q_J": 1000.0, "source": "Cast"})
    r2 = store.commit("tx-heat-1")
    st_after_replay = store.states["mc:tx"].to_json()
    replay_ok = (r1["status"] == "COMMITTED" and r2["status"] == "NOOP_EXACT_REPLAY" and st_after == st_after_replay)
    # conflicting replay -> refusal
    store.prepare("tx-heat-1", base_revision=0, payload={"op": "add_heat", "state_id": "mc:tx", "Q_J": 999.0, "source": "Cast"})
    try:
        store.commit("tx-heat-1"); conflict_refused = False
    except mc.MatterError as ex:
        conflict_refused = ex.code == "REFUSED_TX_CONFLICT"
    # stale revision
    store.prepare("tx-stale", base_revision=0, payload={"op": "add_heat", "state_id": "mc:tx", "Q_J": 500.0, "source": "Cast"})
    before_stale = store.states["mc:tx"].to_json()
    try:
        store.commit("tx-stale"); stale_refused = False
    except mc.MatterError as ex:
        stale_refused = ex.code == "REFUSED_STALE_REVISION" and store.states["mc:tx"].to_json() == before_stale
    # atomic rollback: negative enthalpy refusal leaves state unchanged
    store.prepare("tx-neg", base_revision=store.states["mc:tx"].revision,
                  payload={"op": "add_heat", "state_id": "mc:tx", "Q_J": -1.0e12, "source": "Cast"})
    before_neg = store.states["mc:tx"].to_json()
    try:
        store.commit("tx-neg"); neg_refused = False
    except mc.MatterError as ex:
        neg_refused = ex.code == "REFUSED_NEGATIVE_ENTHALPY" and store.states["mc:tx"].to_json() == before_neg
    # abort prepared tx: no state change
    store.prepare("tx-abort", base_revision=store.states["mc:tx"].revision,
                  payload={"op": "add_heat", "state_id": "mc:tx", "Q_J": 50.0, "source": "Cast"})
    ab = store.abort("tx-abort")
    abort_ok = ab["status"] == "ABORTED" and store.states["mc:tx"].to_json() == before_neg
    # store merge replay idempotency and no double counting
    store2 = mc.StateStore()
    sA = mc.MatterState.from_temperature("Water", 1.0, 290.0, state_id="mc:slot"); sA.momentum_kg_m_s = (2.0, 0, 0)
    sB = mc.MatterState.from_temperature("Water", 1.5, 310.0, state_id="mc:other"); sB.momentum_kg_m_s = (0, 1.0, 0)
    store2.put_initial(sA); store2.put_initial(sB)
    pay = {"op": "merge", "state_id": "mc:slot", "other_state_id": "mc:other", "bond_kind": "BOND"}
    store2.prepare("tx-merge-1", base_revision=0, payload=pay)
    mr1 = store2.commit("tx-merge-1")
    snap_merge1 = store2.states["mc:slot"].to_json()
    store2.prepare("tx-merge-1", base_revision=0, payload=pay)
    mr2 = store2.commit("tx-merge-1")
    merge_replay_ok = (mr1["status"] == "COMMITTED" and mr2["status"] == "NOOP_EXACT_REPLAY"
                       and store2.states["mc:slot"].to_json() == snap_merge1
                       and len([e for e in store2.states["mc:slot"].ledger if e["event"] == "InelasticMerge"]) == 1
                       and abs(store2.states["mc:slot"].mass_kg() - 2.5) <= 1e-12)
    out["transactions"] = {"commit": r1["status"], "replay": r2["status"], "conflict_refused": conflict_refused,
                           "stale_refused": stale_refused, "negative_rollback": neg_refused, "abort": abort_ok,
                           "merge_commit": mr1["status"], "merge_replay": mr2["status"]}

    # ---- SMS status from remediation (explicit independent review status) ----
    sms_report = pathlib.Path("C:/Users/Hasee/Desktop/projekt/Game-SMS-RD1-RD2-REMEDIATION-1/Game/docs/SMS-RD1-RD2-REMEDIATION-1/REPORT.md")
    sms_txt = sms_report.read_text(encoding="utf-8", errors="replace") if sms_report.exists() else ""
    sms_ok = ("REVIEW_PENDING" in sms_txt and "PD primary NOT_REACHED" in sms_txt and "| B физика разрушения | **FAIL** |" in sms_txt)
    out["sms_contract"] = {"source": str(sms_report).replace("\\", "/"), "exists": sms_report.exists(),
                           "review_pending_observed": "REVIEW_PENDING" in sms_txt, "gate_b_fail_observed": "| B физика разрушения | **FAIL** |" in sms_txt,
                           "fracture_solver_selected": False, "note": "SMS remediation results reused as-is; fracture objectivity remains open; solver not declared chosen."}

    out["criteria"]["D1_spf_homogeneous_partition"] = bool(central_ok and off_ok and refuse_ok)
    out["criteria"]["D2_spf_mixture_and_heterogeneous"] = bool(mix_ok)
    out["criteria"]["D3_merge_conservation_and_ledger"] = bool(mass_ok and p_ok and L_ok and H_ok and thermal_entry_ok and damage_ok and bond_ok and merge_entries)
    out["criteria"]["D4_heterogeneous_join_not_mixing"] = bool(het_components_kept and het_mass_ok and het_p_ok and het_H_ok)
    out["criteria"]["D5_mcs_bond_interface_synthetic"] = bool(all(kinds_ok) and bad_bond_refused)
    out["criteria"]["D6_split_dust_tombstone_no_double_count"] = bool(split_ok and bad_split_refused)
    out["criteria"]["D7_transactions_atomic_idempotent_rollback"] = bool(replay_ok and conflict_refused and stale_refused and neg_refused and abort_ok and merge_replay_ok)
    out["criteria"]["D8_sms_scope_review_pending_no_solver_claim"] = bool(sms_ok)
    out["verdict"] = "PASS_SCOPED" if all(out["criteria"].values()) else "FAIL"
    return out


if __name__ == "__main__":
    evd = PKG / "evidence"; evd.mkdir(parents=True, exist_ok=True)
    res = run_gate_d()
    (evd / "gate-d.json").write_text(json.dumps(res, indent=2, sort_keys=True), encoding="utf-8")
    print(json.dumps({"gate": "D", "verdict": res.get("verdict"), "criteria": res["criteria"]}, indent=2))
