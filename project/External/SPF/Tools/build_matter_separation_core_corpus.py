#!/usr/bin/env python3
"""Build the predeclared seeded differential corpus for SPF-MATTER-SEPARATION-CORE-PORT-1.

Deterministic from fixed seed; no result-based filtering. Inputs are valid JSON;
expected outputs are from the independent Python reference (never used by C++ core).
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
import random
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.matter_separation import (  # noqa: E402
    compute_cut,
    make_box,
    make_concave_l_prism,
    make_prism,
    make_tetra,
    validate_convex_mesh,
)

SEED = 20261216
CORPUS_PATH = ROOT / "Data" / "Reference" / "matter_separation_core_corpus.json"
SPEC_PATH = ROOT / "Data" / "Reference" / "matter_separation_core_port_spec.json"
REF_SPEC_PATH = ROOT / "Data" / "Reference" / "matter_separation_spec.json"

WATER = {"material_id": "Water", "phase": "Liquid", "density_kg_m3": 1000.0, "temperature_K": 300.0,
         "specific_internal_energy_J_per_kg": 100.0, "specific_charge_C_per_kg": 0.002}
COPPER = {"material_id": "Copper", "phase": "Solid", "density_kg_m3": 8960.0, "temperature_K": 350.0,
          "specific_internal_energy_J_per_kg": 200.0, "specific_charge_C_per_kg": 0.001}
WATER_NO_CHARGE = {"material_id": "Water", "phase": "Liquid", "density_kg_m3": 1000.0, "temperature_K": 300.0,
                   "specific_internal_energy_J_per_kg": 100.0}
COPPER_NO_CHARGE = {"material_id": "Copper", "phase": "Solid", "density_kg_m3": 8960.0, "temperature_K": 350.0,
                    "specific_internal_energy_J_per_kg": 200.0}


def snapshot(body_id, snapshot_id, geometry, state, vel=(0.2, -0.1, 0.05), omega=(0.1, 0.2, -0.15),
             origin=(0.0, 0.0, 0.0), lineage=None, **extra):
    s = {
        "schema_version": "1.0", "body_id": body_id, "snapshot_id": snapshot_id,
        "origin_m": list(origin), "geometry": geometry, "state": state,
        "linear_velocity_m_s": list(vel), "angular_velocity_rad_s": list(omega),
        "lineage": copy.deepcopy(lineage or []),
    }
    s.update(extra)
    return s


def homog(st, charge=None):
    st = copy.deepcopy(st)
    if charge is None and "specific_charge_C_per_kg" in st:
        st.pop("specific_charge_C_per_kg", None)
    if charge is not None:
        st["specific_charge_C_per_kg"] = charge
    return {"homogeneous": st}


def regions_state(regions):
    return {"regions": regions}


def plane(px, py, pz, nx, ny, nz):
    return {"point_m": [px, py, pz], "normal": [nx, ny, nz]}


def random_unit(rng):
    while True:
        v = [rng.gauss(0, 1), rng.gauss(0, 1), rng.gauss(0, 1)]
        n = math.sqrt(sum(x * x for x in v))
        if n > 1e-6:
            return [x / n for x in v]


def make_boxes_state(rng, use_regions=False, no_charge=False):
    x0 = rng.uniform(-1.5, 0.5)
    y0 = rng.uniform(-1.5, 0.5)
    z0 = rng.uniform(-1.5, 0.5)
    dx = rng.uniform(0.35, 2.2)
    dy = rng.uniform(0.35, 2.2)
    dz = rng.uniform(0.35, 2.2)
    body = make_box(x0, x0 + dx, y0, y0 + dy, z0, z0 + dz)
    if not use_regions:
        st = WATER_NO_CHARGE if no_charge else (WATER if rng.random() < 0.5 else COPPER)
        return body, homog(st)
    axis = rng.choice([0, 1, 2])
    cuts = sorted([rng.uniform(0.25, 0.45), rng.uniform(0.55, 0.8)])
    bounds = [x0, x0 + dx] if axis == 0 else ([y0, y0 + dy] if axis == 1 else [z0, z0 + dz])
    breaks = [bounds[0], bounds[0] + (bounds[1] - bounds[0]) * cuts[0], bounds[0] + (bounds[1] - bounds[0]) * cuts[1], bounds[1]]
    regs = []
    mats = [WATER, COPPER, WATER_NO_CHARGE if no_charge else WATER]
    for i in range(3):
        if axis == 0:
            g = make_box(breaks[i], breaks[i + 1], y0, y0 + dy, z0, z0 + dz)
        elif axis == 1:
            g = make_box(x0, x0 + dx, breaks[i], breaks[i + 1], z0, z0 + dz)
        else:
            g = make_box(x0, x0 + dx, y0, y0 + dy, breaks[i], breaks[i + 1])
        st = copy.deepcopy(mats[i])
        if no_charge:
            st.pop("specific_charge_C_per_kg", None)
        regs.append({"id": f"reg_{i}", "geometry": g, "state": st})
    return body, regions_state(regs)


def cut_plane_through_centroid(geom, rng, frac=None):
    c = [sum(v[k] for v in geom["vertices_m"]) / len(geom["vertices_m"]) for k in range(3)]
    n = random_unit(rng)
    ds = [sum(n[k] * (v[k] - c[k]) for k in range(3)) for v in geom["vertices_m"]]
    lo, hi = min(ds), max(ds)
    if hi - lo < 1e-9:
        hi = lo + 1e-6
    if frac is None:
        frac = rng.uniform(0.25, 0.75)
    target = lo + frac * (hi - lo)
    point = [c[k] + n[k] * target for k in range(3)]
    return plane(point[0], point[1], point[2], n[0], n[1], n[2])


def compact_float_list(lst):
    return [float(x) for x in lst]


def main() -> int:
    rng = random.Random(SEED)
    cases = []

    def add_case(cid, family, snap, op, expected_status_kind=None):
        try:
            py = compute_cut(copy.deepcopy(snap), copy.deepcopy(op))
        except Exception as exc:  # pragma: no cover - generation failure should be explicit
            raise RuntimeError(f"Python reference crashed on case {cid}: {exc}") from exc
        if expected_status_kind == "partition_ok" and py.get("status") != "PARTITION_OK":
            raise RuntimeError(f"Generated valid case {cid} did not partition: {py.get('status')} {py.get('reason')}")
        cases.append({
            "case_id": cid, "family": family, "input": {"snapshot": snap, "operation": op},
            "known_materials": ["Water", "Copper"],
            "expected": py,
        })

    # Historical fixtures (reference acceptance A-K) as differential cases.
    cube = make_box(0, 1, 0, 1, 0, 1)
    base_snap = snapshot("cube", "cube_snap", cube, homog(WATER, charge=0.002))
    add_case("hist_cube_central", "historical_valid", base_snap, {"operation_id": "central", "plane": plane(0.5, 0, 0, 1, 0, 0)}, "partition_ok")
    add_case("hist_cube_offcenter", "historical_valid", base_snap, {"operation_id": "offcenter", "plane": plane(0.3, 0, 0, 1, 0, 0)}, "partition_ok")
    add_case("hist_cube_x_third", "historical_valid", base_snap, {"operation_id": "third", "plane": plane(1.0 / 3.0, 0, 0, 1, 0, 0)}, "partition_ok")
    rigid_snap = snapshot("rigid", "rigid_snap", cube, homog(WATER, charge=0.002), vel=(0.4, -0.2, 0.3), omega=(0.5, 0.1, -0.3), origin=(10.0, -5.0, 2.0))
    add_case("hist_cube_rigid_oblique", "historical_valid", rigid_snap, {"operation_id": "oblique", "plane": plane(0.4, 0.6, 0.5, 0.3, -0.5, 0.7)}, "partition_ok")
    tetra = make_tetra(1.0, (0.0, 0.0, 0.0))
    n = [0.2, -0.3, 0.4]
    nl = math.sqrt(sum(x * x for x in n))
    n = [x / nl for x in n]
    dv = [sum(n[k] * v[k] for k in range(3)) for v in tetra["vertices_m"]]
    target = min(dv) + 0.35 * (max(dv) - min(dv))
    add_case("hist_tetra_oblique", "historical_valid", snapshot("tetra", "tetra_snap", tetra, homog(WATER, charge=0.002), vel=(0.2, -0.1, 0.15), omega=(0.3, 0.1, -0.2)),
             {"operation_id": "tetra_cut", "plane": plane(target * n[0], target * n[1], target * n[2], n[0], n[1], n[2])}, "partition_ok")
    r1 = make_box(0, 0.5, 0, 1, 0, 1)
    r2 = make_box(0.5, 1, 0, 1, 0, 1)
    mixed_snap = snapshot("mixed", "mixed_snap", cube, regions_state([
        {"id": "water_half", "geometry": r1, "state": copy.deepcopy(WATER)},
        {"id": "copper_half", "geometry": r2, "state": copy.deepcopy(COPPER)},
    ]), vel=(0, 0, 0), omega=(0, 0, 0))
    add_case("hist_mixed_y04", "historical_valid", mixed_snap, {"operation_id": "cut_y", "plane": plane(0, 0.4, 0, 0, 1, 0)}, "partition_ok")
    add_case("hist_mixed_boundary", "historical_valid", mixed_snap, {"operation_id": "boundary", "plane": plane(0.5, 0, 0, 1, 0, 0)}, "partition_ok")
    r3 = make_box(0, 0.25, 0, 1, 0, 1)
    r4 = make_box(0.25, 0.6, 0, 1, 0, 1)
    r5 = make_box(0.6, 1, 0, 1, 0, 1)
    three_snap = snapshot("three", "three_snap", cube, regions_state([
        {"id": "a", "geometry": r3, "state": copy.deepcopy(WATER_NO_CHARGE)},
        {"id": "b", "geometry": r4, "state": copy.deepcopy(COPPER)},
        {"id": "c", "geometry": r5, "state": copy.deepcopy(WATER)},
    ]), vel=(0.1, -0.2, 0.3), omega=(0.0, 0.2, -0.1))
    add_case("hist_three_regions_oblique", "historical_valid", three_snap, {"operation_id": "oblique3", "plane": plane(0.4, 0.7, 0.5, 0.3, -0.2, 0.5)}, "partition_ok")
    add_case("hist_thin_valid_1e-6", "historical_valid", base_snap, {"operation_id": "thin_valid", "plane": plane(1.0 - 1e-6, 0, 0, 1, 0, 0)}, "partition_ok")
    add_case("hist_scale_2", "historical_valid", snapshot("scaled", "scaled_snap", make_box(0, 2, 0, 2, 0, 2), homog(WATER)), {"operation_id": "scale", "plane": plane(1, 0, 0, 1, 0, 0)}, "partition_ok")
    trans_cube = {"vertices_m": [[v[k] + [3.0, -2.0, 5.0][k] for k in range(3)] for v in cube["vertices_m"]], "faces": [list(f) for f in cube["faces"]]}
    add_case("hist_translation", "historical_valid", snapshot("trans", "trans_snap", validate_convex_mesh(trans_cube), homog(WATER)),
             {"operation_id": "trans", "plane": plane(3.5, -2.0, 5.0, 1, 0, 0)}, "partition_ok")
    ang = 0.5
    R = [[math.cos(ang), -math.sin(ang), 0], [math.sin(ang), math.cos(ang), 0], [0, 0, 1]]
    def rot(v): return [sum(R[i][j] * v[j] for j in range(3)) for i in range(3)]
    rot_cube = {"vertices_m": [rot(v) for v in cube["vertices_m"]], "faces": [list(f) for f in cube["faces"]]}
    add_case("hist_rotation", "historical_valid", snapshot("rot", "rot_snap", validate_convex_mesh(rot_cube), homog(WATER), vel=tuple(rot(base_snap["linear_velocity_m_s"])), omega=tuple(rot(base_snap["angular_velocity_rad_s"]))),
             {"operation_id": "rot", "plane": plane(*rot([0.5, 0, 0]), *rot([1, 0, 0]))}, "partition_ok")
    add_case("hist_sign_flip", "historical_valid", base_snap, {"operation_id": "flip", "plane": plane(0.5, 0, 0, -1, 0, 0)}, "partition_ok")
    perm_snap = copy.deepcopy(base_snap); perm_snap["geometry"]["faces"] = list(reversed(perm_snap["geometry"]["faces"]))
    add_case("hist_face_permutation", "historical_valid", perm_snap, {"operation_id": "perm", "plane": plane(0.5, 0, 0, 1, 0, 0)}, "partition_ok")
    nocharge_snap = snapshot("nocharge", "nocharge_snap", cube, homog(WATER_NO_CHARGE))
    add_case("hist_null_charge", "historical_valid", nocharge_snap, {"operation_id": "nullcharge", "plane": plane(0.5, 0, 0, 1, 0, 0)}, "partition_ok")
    # Sequential second cut built from verified Python child A of first cut.
    first = compute_cut(copy.deepcopy(base_snap), {"operation_id": "seq1", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    child_a = next(p for p in first["parts"] if p["side"] == "A")
    child_snap = snapshot(child_a["child_id"], "child_snap_A", child_a["geometry"], homog(WATER, charge=0.002),
                          vel=child_a["linear_velocity_m_s"], omega=child_a["angular_velocity_rad_s"],
                          lineage=child_a["lineage"])
    add_case("hist_sequential_child_cut", "historical_valid", child_snap, {"operation_id": "seq2", "plane": plane(0.0, 0.3, 0.0, 0, 1, 0)}, "partition_ok")

    # Seeded valid corpus.
    families = [("box", 40, False, False), ("box_regions", 25, True, False), ("tetra", 20, False, False),
                ("prism4", 8, False, False), ("prism8", 8, False, False), ("prism16", 10, False, False),
                ("box_no_charge", 8, False, True)]
    case_idx = 0
    for fam, count, use_regions, no_charge in families:
        for i in range(count):
            case_idx += 1
            if fam in ("box", "box_no_charge"):
                geom, st = make_boxes_state(rng, use_regions=False, no_charge=no_charge)
            elif fam == "box_regions":
                geom, st = make_boxes_state(rng, use_regions=True, no_charge=no_charge)
            elif fam == "tetra":
                scale = rng.uniform(0.4, 1.5)
                center = (rng.uniform(-0.5, 0.5), rng.uniform(-0.5, 0.5), rng.uniform(-0.5, 0.5))
                geom = make_tetra(scale, center)
                st = homog(copy.deepcopy(WATER if rng.random() < 0.5 else COPPER))
            else:
                sides = int(fam[5:])
                radius = rng.uniform(0.4, 1.5)
                z0 = rng.uniform(-0.5, 0.2)
                geom = make_prism(sides, radius, z0, z0 + rng.uniform(0.5, 1.5))
                st = homog(copy.deepcopy(WATER if rng.random() < 0.5 else COPPER))
            vel = (rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1))
            omega = (rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1))
            origin = (rng.uniform(-10, 10), rng.uniform(-10, 10), rng.uniform(-10, 10))
            sid = f"seed_{case_idx:03d}_{fam}"
            snap = snapshot(f"body_{case_idx:03d}", sid, geom, st, vel=vel, omega=omega, origin=origin)
            pl = cut_plane_through_centroid(geom, rng)
            add_case(sid, f"seeded_valid_{fam}", snap, {"operation_id": f"cut_{case_idx:03d}", "plane": pl}, "partition_ok")

    # Historical edge cases + boundary/invalid corpus (>=30).
    add_case("edge_outside_pos", "boundary", base_snap, {"operation_id": "e_out_pos", "plane": plane(2, 0, 0, 1, 0, 0)})
    add_case("edge_outside_neg", "boundary", base_snap, {"operation_id": "e_out_neg", "plane": plane(-1, 0, 0, 1, 0, 0)})
    add_case("edge_tangent_face0", "boundary", base_snap, {"operation_id": "e_face0", "plane": plane(0, 0, 0, 1, 0, 0)})
    add_case("edge_tangent_face1", "boundary", base_snap, {"operation_id": "e_face1", "plane": plane(1, 0, 0, 1, 0, 0)})
    add_case("edge_tangent_vertex", "boundary", base_snap, {"operation_id": "e_vertex", "plane": plane(0, 0, 0, 1, 1, 1)})
    add_case("edge_tangent_edge", "boundary", base_snap, {"operation_id": "e_edge", "plane": plane(0, 0, 0, 1, 1, 0)})
    add_case("edge_within_tol_1e-13", "boundary", base_snap, {"operation_id": "e_tol_1e13", "plane": plane(1 - 5e-13, 0, 0, 1, 0, 0)})
    add_case("edge_within_tol_1e-12", "boundary", base_snap, {"operation_id": "e_tol_1e12", "plane": plane(1 - 1e-12, 0, 0, 1, 0, 0)})
    add_case("edge_minus_eps_1e-9", "boundary", base_snap, {"operation_id": "e_meps", "plane": plane(1 + 1e-9, 0, 0, 1, 0, 0)})
    add_case("edge_thin_valid_1e-6", "boundary", base_snap, {"operation_id": "e_thin_valid", "plane": plane(1 - 1e-6, 0, 0, 1, 0, 0)})
    add_case("edge_thin_extreme_1e-10", "boundary", base_snap, {"operation_id": "e_thin_extreme", "plane": plane(1 - 1e-10, 0, 0, 1, 0, 0)})
    add_case("edge_thin_1e-9", "boundary", base_snap, {"operation_id": "e_thin_1e9", "plane": plane(1 - 1e-9, 0, 0, 1, 0, 0)})
    add_case("edge_oblique_vertex_tangent2", "boundary", base_snap, {"operation_id": "e_oblique_tangent", "plane": plane(1, 1, 1, 1, 1, 1)})
    add_case("edge_plane_normal_neg_sign", "boundary", base_snap, {"operation_id": "e_flip", "plane": plane(0.5, 0, 0, -1, 0, 0)})

    open_mesh = copy.deepcopy(cube); open_mesh["faces"] = open_mesh["faces"][:-1]
    add_case("invalid_open_mesh", "invalid", snapshot("bad", "bad_open", open_mesh, homog(WATER)), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    bad_orient = copy.deepcopy(cube); bad_orient["faces"][0] = [bad_orient["faces"][0][0], bad_orient["faces"][0][2], bad_orient["faces"][0][1]]
    add_case("invalid_bad_orientation", "invalid", snapshot("bad", "bad_orient", bad_orient, homog(WATER)), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    unreferenced = copy.deepcopy(cube); unreferenced["vertices_m"] = unreferenced["vertices_m"] + [[9.0, 9.0, 9.0]]
    add_case("invalid_unreferenced_vertex", "invalid", snapshot("bad", "bad_unref", unreferenced, homog(WATER)), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    concave = make_concave_l_prism()
    add_case("invalid_concave", "invalid", snapshot("bad", "bad_concave", concave, homog(WATER)), {"operation_id": "x", "plane": plane(0.5, 0, 0.5, 1, 0, 0)})
    cube_b = make_box(2, 3, 0, 1, 0, 1)
    multi = {"vertices_m": cube["vertices_m"] + cube_b["vertices_m"], "faces": cube["faces"] + [[i + 8 for i in f] for f in cube_b["faces"]]}
    add_case("invalid_multi_component", "invalid", snapshot("bad", "bad_multi", multi, homog(WATER)), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    for name, state in [
        ("negative_density", homog({**WATER, "density_kg_m3": -1.0})),
        ("zero_density", homog({**WATER, "density_kg_m3": 0.0})),
        ("negative_temperature", homog({**WATER, "temperature_K": -5.0})),
        ("empty_phase", homog({**WATER, "phase": ""})),
        ("unknown_material", homog({**WATER, "material_id": "UnobtainiumXYZ"})),
    ]:
        add_case(f"invalid_state_{name}", "invalid", snapshot("bad", f"bad_{name}", cube, state), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    add_case("invalid_lost_local_state", "invalid", snapshot("bad", "bad_lost", cube, homog(WATER), local_state_complete=False), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    add_case("invalid_deformation", "invalid", snapshot("bad", "bad_deform", cube, homog(WATER), deformation="plastic"), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    no_motion = snapshot("bad", "bad_nomotion", cube, homog(WATER)); no_motion.pop("linear_velocity_m_s")
    add_case("invalid_missing_linear_velocity", "invalid", no_motion, {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    no_omega = snapshot("bad", "bad_noomega", cube, homog(WATER)); no_omega.pop("angular_velocity_rad_s")
    add_case("invalid_missing_angular_velocity", "invalid", no_omega, {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    add_case("invalid_normal_zero", "invalid", base_snap, {"operation_id": "x", "plane": plane(0.5, 0, 0, 0, 0, 0)})
    add_case("invalid_normal_tiny", "invalid", base_snap, {"operation_id": "x", "plane": plane(0.5, 0, 0, 1e-13, 0, 0)})
    add_case("invalid_operation_id_empty", "invalid", base_snap, {"operation_id": "", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    add_case("invalid_kerf_nonzero", "invalid", base_snap, {"operation_id": "x", "kerf_m": 0.01, "plane": plane(0.5, 0, 0, 1, 0, 0)})
    add_case("invalid_missing_body_id", "invalid", snapshot("", "bad_id", cube, homog(WATER)), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    add_case("invalid_missing_snapshot_id", "invalid", snapshot("bad", "", cube, homog(WATER)), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    gap_regs = [{"id": "r1", "geometry": make_box(0, 0.5, 0, 1, 0, 1), "state": copy.deepcopy(WATER)},
                {"id": "r2", "geometry": make_box(0.6, 1, 0, 1, 0, 1), "state": copy.deepcopy(COPPER)}]
    add_case("invalid_region_gap", "invalid", snapshot("bad", "bad_gap", cube, regions_state(gap_regs)), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    overlap_regs = [{"id": "r1", "geometry": make_box(0, 0.6, 0, 1, 0, 1), "state": copy.deepcopy(WATER)},
                    {"id": "r2", "geometry": make_box(0.4, 0.8, 0, 1, 0, 1), "state": copy.deepcopy(COPPER)}]
    add_case("invalid_region_overlap", "invalid", snapshot("bad", "bad_overlap", cube, regions_state(overlap_regs)), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    dup_regs = [{"id": "same", "geometry": make_box(0, 0.5, 0, 1, 0, 1), "state": copy.deepcopy(WATER)},
                {"id": "same", "geometry": make_box(0.5, 1, 0, 1, 0, 1), "state": copy.deepcopy(COPPER)}]
    add_case("invalid_duplicate_region_id", "invalid", snapshot("bad", "bad_dupreg", cube, regions_state(dup_regs)), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    add_case("invalid_empty_regions", "invalid", snapshot("bad", "bad_emptyreg", cube, {"regions": []}), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    too_many_v = copy.deepcopy(cube); too_many_v["vertices_m"] = cube["vertices_m"] + [[0.0, 0.0, 0.0]] * (513 - len(cube["vertices_m"]))
    add_case("invalid_limit_vertices", "invalid", snapshot("bad", "bad_vlim", too_many_v, homog(WATER)), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    too_many_f = copy.deepcopy(cube); too_many_f["faces"] = (cube["faces"] * 100)[:1025]
    add_case("invalid_limit_faces", "invalid", snapshot("bad", "bad_flim", too_many_f, homog(WATER)), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})
    # Two-sided coverage gap + extra region state invalid.
    bad_reg_state = [{"id": "r1", "geometry": make_box(0, 1, 0, 1, 0, 1), "state": {**copy.deepcopy(WATER), "density_kg_m3": -3.0}}]
    add_case("invalid_region_state_negative_density", "invalid", snapshot("bad", "bad_regstate", cube, regions_state(bad_reg_state)), {"operation_id": "x", "plane": plane(0.5, 0, 0, 1, 0, 0)})

    valid_count = sum(1 for c in cases if c["expected"].get("status") == "PARTITION_OK")
    non_partition = len(cases) - valid_count
    spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    ref_spec = json.loads(REF_SPEC_PATH.read_text(encoding="utf-8"))
    corpus = {
        "schema_version": "1.0",
        "gate": "SPF-MATTER-SEPARATION-CORE-PORT-1",
        "seed": SEED,
        "generation": "Tools/build_matter_separation_core_corpus.py deterministic seeded; no result-based filtering",
        "core_port_spec_path": "Data/Reference/matter_separation_core_port_spec.json",
        "core_port_spec_sha256": hashlib.sha256(SPEC_PATH.read_bytes()).hexdigest(),
        "reference_spec_sha256": hashlib.sha256(REF_SPEC_PATH.read_bytes()).hexdigest(),
        "case_count": len(cases),
        "partition_ok_count": valid_count,
        "non_partition_count": non_partition,
        "families": sorted({c["family"] for c in cases}),
        "cases": cases,
    }
    out = json.dumps(corpus, ensure_ascii=False, indent=1, allow_nan=False) + "\n"
    CORPUS_PATH.write_text(out, encoding="utf-8", newline="\n")
    summary = {
        "path": str(CORPUS_PATH.relative_to(ROOT)).replace("\\", "/"),
        "sha256": hashlib.sha256(CORPUS_PATH.read_bytes()).hexdigest(),
        "case_count": len(cases), "partition_ok_count": valid_count,
        "non_partition_count": non_partition, "seed": SEED,
        "size_bytes": CORPUS_PATH.stat().st_size,
    }
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
