"""Composite product properties computed from component state (experimental, SI).

No hardcoded item stats: mass/COM/inertia/stiffness/interface work are computed
from geometry, material properties and process history.
"""
from __future__ import annotations

import math
from typing import Dict, List

from . import geometry


def box_component(cid: str, sx: float, sy: float, sz: float, center, density: float,
                  E_Pa: float, yield0_Pa: float, H_Pa: float,
                  alpha_plastic: float = 0.0) -> Dict[str, object]:
    mesh = geometry.make_box(sx, sy, sz, center)
    props = geometry.mass_properties(mesh, density)
    return {
        "id": cid, "mesh": mesh, "material": {"density": density, "E_Pa": E_Pa,
                                             "yield0_Pa": yield0_Pa, "H_Pa": H_Pa},
        "alpha_plastic": alpha_plastic,
        "mass_kg": props["mass"], "com": props["com"], "inertia": props["inertia"],
        "volume_m3": props["volume"],
    }


def assembly_properties(parts: List[Dict[str, object]]) -> Dict[str, object]:
    total_m = 0.0
    first = [0.0, 0.0, 0.0]
    # inertia about global origin from per-part inertia about own COM + parallel axis
    I_origin = [[0.0] * 3 for _ in range(3)]
    yield_strengths = []
    for p in parts:
        m = float(p["mass_kg"])
        c = p["com"]
        total_m += m
        for k in range(3):
            first[k] += m * c[k]
        own = p["inertia"]
        I_origin[0][0] += own[0][0] + m * (c[1] * c[1] + c[2] * c[2])
        I_origin[1][1] += own[1][1] + m * (c[0] * c[0] + c[2] * c[2])
        I_origin[2][2] += own[2][2] + m * (c[0] * c[0] + c[1] * c[1])
        I_origin[0][1] -= m * c[0] * c[1]
        I_origin[1][0] = I_origin[0][1]
        I_origin[0][2] -= m * c[0] * c[2]
        I_origin[2][0] = I_origin[0][2]
        I_origin[1][2] -= m * c[1] * c[2]
        I_origin[2][1] = I_origin[1][2]
        mat = p["material"]
        yield_strengths.append(mat["yield0_Pa"] + mat["H_Pa"] * float(p["alpha_plastic"]))
    if total_m <= 0.0:
        raise ValueError("empty_assembly")
    com = tuple(x / total_m for x in first)
    # shift inertia to assembly COM: I_c = I_o - m (|c|^2 I - c c^T)
    I_c = [[0.0] * 3 for _ in range(3)]
    c2 = sum(x * x for x in com)
    for r in range(3):
        for s in range(3):
            I_c[r][s] = I_origin[r][s] - total_m * ((c2 if r == s else 0.0) - com[r] * com[s])
    return {"mass_kg": total_m, "com": com, "inertia_C": I_c,
            "min_yield_strength_Pa": min(yield_strengths),
            "yield_strengths_Pa": yield_strengths}


def numerical_assembly_oracle(parts: List[Dict[str, object]], n: int = 24) -> Dict[str, object]:
    """Independent deterministic midpoint quadrature per box (disjoint parts).

    Each box is integrated over its own bounding box with an n^3 midpoint grid;
    parts are combined by summing integrals about the global origin, then the
    assembly inertia is shifted to the assembly COM with the parallel-axis
    identity. This calls no analytic box inertia formula.
    """
    total_m = 0.0
    first = [0.0] * 3
    second = [[0.0] * 3 for _ in range(3)]
    occupied = 0
    for p in parts:
        mesh = p["mesh"]
        xs = [v[0] for v in mesh.verts]
        ys = [v[1] for v in mesh.verts]
        zs = [v[2] for v in mesh.verts]
        lo = (min(xs), min(ys), min(zs))
        hi = (max(xs), max(ys), max(zs))
        rho = float(p["material"]["density"])
        step = tuple((hi[k] - lo[k]) / n for k in range(3))
        for i in range(n):
            x = lo[0] + (i + 0.5) * step[0]
            for j in range(n):
                y = lo[1] + (j + 0.5) * step[1]
                for k in range(n):
                    z = lo[2] + (k + 0.5) * step[2]
                    occupied += 1
                    dm = rho * step[0] * step[1] * step[2]
                    total_m += dm
                    pt = (x, y, z)
                    for a in range(3):
                        first[a] += dm * pt[a]
                    for a in range(3):
                        for b in range(3):
                            second[a][b] += dm * pt[a] * pt[b]
    com = tuple(f / total_m for f in first)
    C = [[second[a][b] - total_m * com[a] * com[b] for b in range(3)] for a in range(3)]
    tr = C[0][0] + C[1][1] + C[2][2]
    inertia = [[(tr if a == b else 0.0) - C[a][b] for b in range(3)] for a in range(3)]
    return {"mass_kg": total_m, "com": com, "inertia_C": inertia, "occupied_cells": occupied}


def beam_stiffness(E_Pa: float, area_m2: float, length_m: float) -> float:
    if E_Pa <= 0.0 or area_m2 <= 0.0 or length_m <= 0.0:
        raise ValueError("invalid_beam_parameters")
    return E_Pa * area_m2 / length_m


def functional_properties(parts: List[Dict[str, object]], handle_id: str,
                          interface_Gc_Jm2: float, interface_area_m2: float) -> Dict[str, float]:
    asm = assembly_properties(parts)
    handle = next(p for p in parts if p["id"] == handle_id)
    com = handle["com"]
    # bounding box of handle mesh gives section area along x
    xs = [v[0] for v in handle["mesh"].verts]
    ys = [v[1] for v in handle["mesh"].verts]
    zs = [v[2] for v in handle["mesh"].verts]
    length = max(xs) - min(xs)
    area = (max(ys) - min(ys)) * (max(zs) - min(zs))
    k = beam_stiffness(handle["material"]["E_Pa"], area, length)
    return {
        "mass_kg": asm["mass_kg"],
        "com_x": com[0],
        "inertia_izz": asm["inertia_C"][2][2],
        "handle_axial_stiffness_Nm": k,
        "interface_work_J": interface_Gc_Jm2 * interface_area_m2,
        "min_yield_strength_Pa": asm["min_yield_strength_Pa"],
    }
