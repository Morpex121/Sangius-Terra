"""Read-only access to Game/docs/data/materials.csv (DATA-COUNT-FREE)."""
from __future__ import annotations

import csv
from pathlib import Path

# docs/STRUCTURAL-MATTER-RD-1/src/structural_rd/catalog.py -> repo worktree root
_HERE = Path(__file__).resolve()
WORKTREE_ROOT = _HERE.parents[5]
MATERIALS_CSV = WORKTREE_ROOT / "Game" / "docs" / "data" / "materials.csv"

# Unit mapping established in SPEC.md section 0 (LOG-15: young_modulus is GPa).
_SI = {
    "density": ("density_kgm3", 1.0),
    "young_modulus": ("young_modulus_pa", 1e9),
    "thermal_expansion": ("thermal_expansion_1perk", 1.0),
    "tensile_strength": ("tensile_strength_pa", 1e6),
    "specific_heat_solid": ("cp_solid_jkgk", 1.0),
    "kth": ("kth_wmk", 1.0),
    "strength": ("strength_arb", 1.0),
}


def load_catalog(path: Path | None = None) -> dict:
    p = Path(path) if path else MATERIALS_CSV
    with open(p, encoding="utf-8-sig", newline="") as f:
        rows = list(csv.DictReader(f))
    by_id = {r["id"]: r for r in rows}
    cats = sorted({r["category"] for r in rows})
    return {"path": str(p), "rows": rows, "by_id": by_id, "categories": cats}


def material_si(cat: dict, mat_id: str) -> dict:
    r = cat["by_id"][mat_id]
    out = {"id": mat_id, "name": r["name"], "category": r["category"], "source": "catalog"}
    for col, (name, scale) in _SI.items():
        out[name] = float(r[col]) * scale
    return out


def required_slice(cat: dict) -> dict:
    ids = ["Iron", "Copper", "Granite", "Basalt", "Limestone", "Sandstone", "Acacia", "Oak", "Water"]
    return {i: material_si(cat, i) for i in ids}
