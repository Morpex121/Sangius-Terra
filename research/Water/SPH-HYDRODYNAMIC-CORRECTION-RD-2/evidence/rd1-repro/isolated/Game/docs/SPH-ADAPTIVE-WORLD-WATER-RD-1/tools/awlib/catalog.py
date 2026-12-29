"""Read-only catalog access: single authoritative property source for this R&D."""
from __future__ import annotations

import csv
import hashlib
import io
from dataclasses import dataclass
from pathlib import Path
from typing import Dict

REPO_ROOT = Path(__file__).resolve().parents[5]


def materials_path() -> Path:
    return REPO_ROOT / "Game" / "docs" / "data" / "materials.csv"


@dataclass(frozen=True)
class CatalogRow:
    line_no: int
    record_id: str
    fields: Dict[str, str]


def _rows():
    p = materials_path()
    raw = p.read_bytes()
    text = raw.decode("utf-8-sig")
    reader = csv.DictReader(io.StringIO(text, newline=""))
    for i, row in enumerate(reader):
        yield i + 2, row  # line 1 = header


def find_row(predicate) -> CatalogRow:
    for line_no, row in _rows():
        if predicate(row):
            return CatalogRow(line_no=line_no, record_id=row.get("id", ""), fields=row)
    raise KeyError("catalog row not found")


def _num(row: Dict[str, str], key: str) -> float:
    return float(row[key])


@dataclass(frozen=True)
class WaterProps:
    source_path: str
    source_sha256: str
    line_no: int
    record_id: str
    density: float
    t_melt: float
    t_boil: float
    cp_solid: float
    cp_liquid: float
    cp_gas: float
    latent_fusion: float
    latent_vaporization: float
    kth: float
    # companion catalog row for ice density (explicitly labelled)
    ice_density: float
    ice_line_no: int
    ice_record_id: str


def load_water() -> WaterProps:
    p = materials_path()
    sha = hashlib.sha256(p.read_bytes()).hexdigest()
    w = find_row(lambda r: r.get("id", "").strip() == "Water" and r.get("phystype", "").strip() == "Water")
    ice = find_row(lambda r: r.get("id", "").strip() == "GlacierIce")
    f = w.fields
    fi = ice.fields
    return WaterProps(
        source_path="Game/docs/data/materials.csv",
        source_sha256=sha,
        line_no=w.line_no,
        record_id=w.record_id,
        density=_num(f, "density"),
        t_melt=_num(f, "t_melt"),
        t_boil=_num(f, "t_boil"),
        cp_solid=_num(f, "specific_heat_solid"),
        cp_liquid=_num(f, "specific_heat_liquid"),
        cp_gas=_num(f, "specific_heat_gas"),
        latent_fusion=_num(f, "latent_fusion"),
        latent_vaporization=_num(f, "latent_vaporization"),
        kth=_num(f, "kth"),
        ice_density=_num(fi, "density"),
        ice_line_no=ice.line_no,
        ice_record_id=ice.record_id,
    )
