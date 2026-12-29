#!/usr/bin/env python3
"""Build the full Sangius Terra material dataset.

Imports every part in order (adds rows into the shared R list), then writes CSV.
Run from anywhere: python build_materials.py
"""
import csv
import importlib
import os
import sys

DATA_DIR = r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data'
sys.path.insert(0, DATA_DIR)

# part1 defines add() and R; parts 2-4 append to the same R
import gen_materials_part1 as p1
importlib.reload(p1)
import gen_materials_part2
import gen_materials_part3
import gen_materials_part5
import gen_materials_part6
# DATA-WORLD-1: world-surface pack (ordinary flora, organic soils, cryosphere,
# straw, charcoal). Self-owned rows (_no_expand); expand_materials skips them.
import gen_materials_part7
# part4 also holds the alchemical/flora/creature rows; import it for its side effects
# while suppressing its own CSV write by importing its add() calls only
import re

# part4 writes the CSV on import; instead, execute its add() block without the writer.
part4_path = os.path.join(DATA_DIR, 'gen_materials_part4.py')
src = open(part4_path, encoding='utf-8').read()
marker = '# --------------------------------------------------------- assemble CSV'
body = src.split(marker)[0]
exec(compile(body, part4_path, 'exec'), {'__name__': 'part4', 'sys': sys})

# expand every category to at least 200 entries
import expand_materials
added = expand_materials.expand(p1.R)
print('variants added:', added)

# wood gets its own regional generator, 1000 entries across 7 continents
import gen_wood
wood_count = gen_wood.build()
print('wood entries:', wood_count)

R = p1.R

COLS = ["id","name","category","phystype","density","t_melt","t_boil","strength",
        "mohs","kth","elec","aff1","aff1v","aff2","aff2v","lifedrain","memory",
        "timeres","proc","flags","origin","yield_pct","gangue",
        "flammable","magic_cond","brittle_response",
        # D5/DATA-2: appended after gangue so the legacy positional repair
        # (indices 16/17/19) in generate_material_assets.py stays valid.
        "specific_heat_solid","specific_heat_liquid","specific_heat_gas",
        "latent_fusion","latent_vaporization","young_modulus","thermal_expansion",
        "dielectric_strength","emissivity","porosity","tensile_strength",
        # F2b (LOG-17): Ea Arrhenius, J/mol; appended last so the legacy
        # positional repair (indices 16/17/19) stays valid.
        "activation_energy"]

cat_order = ["Ore","MagicOre","Metal","MagicAlloy","Alloy","Rock","Soil","Ice","Wood",
             "Fiber","Cloth","Food","Liquid","Crystal","Gem","Ceramic",
             "Alchemical","Flora","Creature"]

seen = {}
dupes = []
for r in R:
    if r['id'] in seen:
        dupes.append(r['id'])
    seen[r['id']] = True

rows = sorted(R, key=lambda r: (cat_order.index(r['category'])
                                if r['category'] in cat_order else 99,
                                r['name']))

# MAT-R3 data: reaction capabilities and magic/physical response are derived from
# the canonical physical class and category — behaviour comes from data, not from
# material names. New columns are appended after gangue so the legacy positional
# repair in generate_material_assets.py (indices 16/17/19) stays valid.
FLAMMABLE_PHY = {"Wood", "Fiber", "Flesh", "Food"}
FLAMMABLE_CAT = {"Wood", "Fiber", "Cloth", "Food", "Flora", "Creature"}
OXIDIZE_CAT = {"Ore", "MagicOre", "Metal", "MagicAlloy", "Alloy"}
CHARS_PHY = {"Wood", "Fiber", "Food"}
CHARS_CAT = {"Cloth", "Flora"}
# D5/DATA-2: organic classes decompose instead of melting (t_melt 500-620 K).
DECOMPOSE_CAT = {"Wood", "Fiber", "Flora", "Food", "Creature"}
DECOMPOSE_PHY = {"Wood", "Fiber", "Flesh", "Food"}
CRACK_PHY = {"Stone", "Soil"}
CRACK_CAT = {"Rock", "Soil", "Ceramic"}
MAGIC_COND = {"Crystal": "2.0", "Water": "1.0", "Stone": "0.7", "Metal": "0.3",
              "Wood": "0.5", "Fiber": "0.5", "Flesh": "0.6", "Food": "0.6", "Soil": "0.6"}
BRITTLE_HOT_PHY = {"Stone", "Crystal"}
BRITTLE_HOT_CAT = {"Rock", "Gem", "Ceramic"}
# The part generators name some affinities after physical elements (Water/Air/Earth)
# that are not magic schools in EElement (canon §5). Normalize to the closest school
# so ImportFromRow accepts the row; previously these rows were rejected wholesale.
SCHOOL_FIX = {"Water": "Ice", "Air": "Wind", "Earth": "Nature"}
VALID_SCHOOLS = {"Fire", "Ice", "Motion", "Life", "Death", "Gravity", "Knowledge",
                 "Space", "Time", "Chaos", "Order", "Illusion", "Blood", "Nature",
                 "Memory", "Wind", "None", ""}

def derive_capabilities(r):
    phy = r.get("phystype", "")
    cat = r.get("category", "")
    for slot in ("aff1", "aff2"):
        school = r.get(slot, "")
        r[slot] = SCHOOL_FIX.get(school, school)
        if r[slot] not in VALID_SCHOOLS:
            raise ValueError(f"unknown magic school {r[slot]!r} in {r.get('id')}")
    flammable = phy in FLAMMABLE_PHY or cat in FLAMMABLE_CAT
    # DATA-WORLD-1: organic soil horizons (humus/litter/turf/compost, marked with a
    # manual decomposes flag) burn and char like the plant matter they come from.
    organic_soil = cat == "Soil" and "decomposes" in (r.get("flags", "") or "")
    flammable = flammable or organic_soil
    oxidizes = phy == "Metal" or cat in OXIDIZE_CAT
    chars = (flammable and (phy in CHARS_PHY or cat in CHARS_CAT)) or organic_soil
    freezable = phy == "Water" or cat == "Liquid"
    cracks = phy in CRACK_PHY or cat in CRACK_CAT
    decomposes = cat in DECOMPOSE_CAT or phy in DECOMPOSE_PHY
    r["flammable"] = "1" if flammable else "0"
    r["magic_cond"] = MAGIC_COND.get(phy, "0.5")
    if phy in BRITTLE_HOT_PHY or cat in BRITTLE_HOT_CAT:
        r["brittle_response"] = "IncreasesWhenHeated"
    elif phy == "Metal":
        r["brittle_response"] = "DecreasesWhenHeated"
    else:
        r["brittle_response"] = "Constant"
    flags = [f for f in (r.get("flags", "") or "").split("|") if f]
    for f, on in (("oxidizes", oxidizes), ("chars", chars),
                  ("cracks_frozen", cracks), ("freezable", freezable),
                  ("decomposes", decomposes)):
        if on and f not in flags:
            flags.append(f)
    r["flags"] = "|".join(flags)

# D5/DATA-2: physical columns derived from phystype/category like oxidizes/chars.
# Units: cp J/(kg*K), latent J/kg, young_modulus GPa, thermal_expansion 1/K,
# dielectric_strength MV/m, emissivity/porosity 0..1, tensile_strength MPa.
# CSV strength for rocks is COMPRESSION (evidence: Granite 150 MPa, class range
# 100-250 MPa); rock tensile_strength is 10-20 MPa capped at 0.15*strength so
# tensile < compressive holds for soft rocks too (strength down to 5 MPa).

def _u01(id_, salt):
    """Deterministic [0,1) deviation from the id hash; stable across runs."""
    h = 0
    for ch in id_ + ":" + str(salt):
        h = (h * 131 + ord(ch)) & 0xFFFFFFFF
    return ((h >> 8) % 10000) / 10000.0


def _rv(id_, salt, lo, hi, nd=3):
    return round(lo + (hi - lo) * _u01(id_, salt), nd)


def derive_physical(r):
    phy = r.get("phystype", "")
    cat = r.get("category", "")
    id_ = r["id"]
    strength = float(r.get("strength", 0) or 0)
    density = float(r.get("density", 0) or 0)

    # --- specific heat J/(kg*K) and latent heats J/kg; Water matches MakeWaterProfile.
    if phy == "Water":
        cp_s = _rv(id_, 1, 1800, 2300, 0)
        cp_l = _rv(id_, 2, 3800, 4300, 0)
        cp_g = _rv(id_, 3, 1900, 2100, 0)
        lf = _rv(id_, 4, 300000, 360000, 0)
        lv = _rv(id_, 5, 2100000, 2400000, 0)
    else:
        if phy == "Metal":
            cp_s = _rv(id_, 1, 250, 600, 0) if cat in ("Alloy", "MagicAlloy") else _rv(id_, 1, 130, 900, 0)
        elif phy == "Stone":
            cp_s = _rv(id_, 1, 500, 900, 0) if cat in ("Ore", "MagicOre") else (
                _rv(id_, 1, 700, 1100, 0) if cat == "Ceramic" else _rv(id_, 1, 700, 1000, 0))
        elif phy == "Soil":
            cp_s = _rv(id_, 1, 800, 1200, 0)
        elif phy == "Wood":
            cp_s = _rv(id_, 1, 1200, 2000, 0)
        elif phy == "Fiber":
            cp_s = _rv(id_, 1, 1200, 1700, 0)
        elif phy == "Flesh":
            cp_s = _rv(id_, 1, 1500, 3500, 0)
        elif phy == "Food":
            cp_s = _rv(id_, 1, 2000, 3800, 0)
        elif phy == "Crystal":
            cp_s = _rv(id_, 1, 400, 900, 0)
        else:
            cp_s = _rv(id_, 1, 700, 1000, 0)
        cp_l = round(cp_s * (1.05 + 0.25 * _u01(id_, 2)))
        cp_g = round(cp_l * (0.45 + 0.40 * _u01(id_, 3)))
        if phy == "Metal":
            lf = _rv(id_, 4, 150000, 450000, 0) if cat in ("Alloy", "MagicAlloy") else _rv(id_, 4, 20000, 500000, 0)
            lv = _rv(id_, 5, 1500000, 7000000, 0)
        elif phy == "Stone":
            lf = _rv(id_, 4, 150000, 400000, 0) if cat in ("Ore", "MagicOre") else (
                _rv(id_, 4, 200000, 500000, 0) if cat == "Ceramic" else _rv(id_, 4, 300000, 600000, 0))
            lv = _rv(id_, 5, 1000000, 4000000, 0) if cat in ("Ore", "MagicOre") else _rv(id_, 5, 2000000, 5000000, 0)
        elif phy == "Soil":
            lf, lv = _rv(id_, 4, 150000, 350000, 0), _rv(id_, 5, 1500000, 3500000, 0)
        elif phy in ("Wood", "Fiber", "Flesh", "Food"):
            # Decomposition plateau, not melting (bDecomposesInsteadOfMelting);
            # lv is informational: the phase model skips the liquid interval.
            lf, lv = _rv(id_, 4, 150000, 400000, 0), _rv(id_, 5, 500000, 1500000, 0)
        elif phy == "Crystal":
            lf, lv = _rv(id_, 4, 200000, 600000, 0), _rv(id_, 5, 1500000, 4000000, 0)
        else:
            lf, lv = _rv(id_, 4, 200000, 500000, 0), _rv(id_, 5, 1500000, 4000000, 0)

    # --- Young modulus GPa (liquids: 0, no shear stiffness).
    if phy == "Water":
        young = 0.0
    elif phy == "Metal":
        young = _rv(id_, 6, 50, 210) if cat in ("Alloy", "MagicAlloy") else _rv(id_, 6, 40, 220)
    elif phy == "Stone":
        young = _rv(id_, 6, 30, 120) if cat in ("Ore", "MagicOre") else (
            _rv(id_, 6, 50, 400) if cat == "Ceramic" else _rv(id_, 6, 20, 100))
    elif phy == "Soil":
        young = _rv(id_, 6, 0.005, 0.1)
    elif phy == "Wood":
        young = _rv(id_, 6, 5, 20)
    elif phy == "Fiber":
        young = _rv(id_, 6, 0.5, 5) if cat == "Cloth" else _rv(id_, 6, 5, 40)
    elif phy == "Flesh":
        young = _rv(id_, 6, 0.01, 25)
    elif phy == "Food":
        young = _rv(id_, 6, 0.001, 0.05)
    elif phy == "Crystal":
        young = _rv(id_, 6, 100, 1200) if cat == "Gem" else _rv(id_, 6, 50, 150)
    else:
        young = _rv(id_, 6, 10, 100)

    # --- thermal expansion 1/K (anchors: Iron 12e-6, Copper 16.5e-6, Wood 30e-6).
    if phy == "Metal":
        alpha = _rv(id_, 7, 8e-6, 25e-6, 9)
    elif phy == "Stone":
        alpha = _rv(id_, 7, 3e-6, 12e-6, 9)
    elif phy == "Soil":
        alpha = _rv(id_, 7, 5e-6, 15e-6, 9)
    elif phy == "Wood":
        alpha = _rv(id_, 7, 20e-6, 50e-6, 9)
    elif phy == "Fiber":
        alpha = _rv(id_, 7, 10e-6, 40e-6, 9)
    elif phy == "Flesh":
        alpha = _rv(id_, 7, 15e-6, 45e-6, 9)
    elif phy == "Food":
        alpha = _rv(id_, 7, 30e-6, 80e-6, 9)
    elif phy == "Crystal":
        alpha = _rv(id_, 7, 1e-6, 15e-6, 9)
    elif phy == "Water":
        alpha = _rv(id_, 7, 100e-6, 400e-6, 9)
    else:
        alpha = _rv(id_, 7, 5e-6, 20e-6, 9)

    # --- dielectric strength MV/m (anchors: Iron 1, Wood 0.2, Water 0.1, Crystal 5, Glass 10).
    if phy == "Metal":
        diel = _rv(id_, 8, 0.5, 2.0)
    elif phy == "Stone":
        diel = _rv(id_, 8, 8, 40) if cat == "Ceramic" else _rv(id_, 8, 5, 20)
    elif phy == "Soil":
        diel = _rv(id_, 8, 1, 10)
    elif phy == "Wood":
        diel = _rv(id_, 8, 0.1, 0.5)
    elif phy == "Fiber":
        diel = _rv(id_, 8, 0.1, 1.0)
    elif phy in ("Flesh", "Food"):
        diel = _rv(id_, 8, 0.05, 0.5)
    elif phy == "Crystal":
        diel = _rv(id_, 8, 5, 20) if cat == "Gem" else _rv(id_, 8, 3, 8)
    elif phy == "Water":
        diel = _rv(id_, 8, 0.05, 0.3)
    else:
        diel = _rv(id_, 8, 1, 10)

    # --- emissivity 0..1 (polished metals low, oxidized/organic surfaces high).
    if phy == "Metal":
        emis = _rv(id_, 9, 0.1, 0.4) if cat in ("Alloy", "MagicAlloy") else _rv(id_, 9, 0.05, 0.35)
    elif phy == "Stone":
        emis = _rv(id_, 9, 0.6, 0.9) if cat in ("Ore", "MagicOre") else _rv(id_, 9, 0.85, 0.97)
    elif phy == "Soil":
        emis = _rv(id_, 9, 0.85, 0.97)
    elif phy == "Wood":
        emis = _rv(id_, 9, 0.8, 0.92)
    elif phy == "Fiber":
        emis = _rv(id_, 9, 0.75, 0.92)
    elif phy == "Flesh":
        emis = _rv(id_, 9, 0.85, 0.98)
    elif phy == "Food":
        emis = _rv(id_, 9, 0.85, 0.97)
    elif phy == "Crystal":
        emis = _rv(id_, 9, 0.5, 0.85)
    elif phy == "Water":
        emis = _rv(id_, 9, 0.9, 0.99)
    else:
        emis = _rv(id_, 9, 0.7, 0.95)

    # --- porosity 0..1; wood derived from density (cell wall substance ~1500 kg/m3).
    if phy == "Wood":
        por = round(min(0.92, max(0.05, 1.0 - density / 1500.0)), 3)
    elif phy == "Metal":
        por = _rv(id_, 10, 0.0, 0.01)
    elif phy == "Stone":
        por = _rv(id_, 10, 0.02, 0.15) if cat in ("Ore", "MagicOre") else (
            _rv(id_, 10, 0.0, 0.25) if cat == "Ceramic" else _rv(id_, 10, 0.005, 0.2))
    elif phy == "Soil":
        por = _rv(id_, 10, 0.3, 0.6)
    elif phy == "Fiber":
        por = _rv(id_, 10, 0.5, 0.85) if cat == "Cloth" else _rv(id_, 10, 0.4, 0.8)
    elif phy == "Flesh":
        por = _rv(id_, 10, 0.02, 0.3)
    elif phy == "Food":
        por = _rv(id_, 10, 0.05, 0.4)
    elif phy == "Crystal":
        por = _rv(id_, 10, 0.0, 0.02)
    else:
        por = 0.0

    # --- tensile strength MPa. Rock: 10-20 MPa (granite class) capped at 0.15*strength.
    if phy == "Water":
        tens = 0.0
    elif cat == "Rock":
        tens = round(min(_rv(id_, 11, 10, 20, 2), 0.15 * strength), 2)
    elif phy == "Stone":
        tens = _rv(id_, 11, 5, 30, 2) if cat in ("Ore", "MagicOre") else _rv(id_, 11, 20, 80, 2)
    elif phy == "Soil":
        tens = _rv(id_, 11, 0.01, 0.5, 2)
    elif phy == "Metal":
        tens = _rv(id_, 11, 250, 900, 1) if cat == "Alloy" else (
            _rv(id_, 11, 300, 1000, 1) if cat == "MagicAlloy" else _rv(id_, 11, 150, 600, 1))
    elif phy == "Wood":
        tens = round(strength * (0.55 + 0.30 * _u01(id_, 11)), 2)
    elif phy == "Fiber":
        tens = _rv(id_, 11, 30, 150, 1) if cat == "Cloth" else _rv(id_, 11, 100, 600, 1)
    elif phy == "Flesh":
        tens = _rv(id_, 11, 1, 50, 2)
    elif phy == "Food":
        tens = _rv(id_, 11, 0.05, 1.0, 2)
    elif phy == "Crystal":
        tens = _rv(id_, 11, 50, 300, 1) if cat == "Gem" else _rv(id_, 11, 30, 150, 1)
    else:
        tens = _rv(id_, 11, 5, 40, 2)

    # --- activation energy J/mol (LOG-17/F2b Arrhenius, provisional-pending-
    # approval). Literature: pyrolysis/combustion 100-150 kJ/mol (~120), metal
    # oxidation 100-170 kJ/mol (~150); other classes get the pyrolysis default.
    if phy == "Metal" or cat in OXIDIZE_CAT:
        ea = _rv(id_, 12, 130000, 170000, 0)
    elif phy in ("Wood", "Fiber", "Flesh", "Food") or cat in ("Wood", "Fiber", "Cloth", "Food", "Flora", "Creature"):
        ea = _rv(id_, 12, 100000, 140000, 0)
    else:
        ea = 120000.0

    r["specific_heat_solid"] = str(int(cp_s))
    r["specific_heat_liquid"] = str(int(cp_l))
    r["specific_heat_gas"] = str(int(cp_g))
    r["latent_fusion"] = str(int(lf))
    r["latent_vaporization"] = str(int(lv))
    r["young_modulus"] = f"{young:.3f}"
    r["thermal_expansion"] = f"{alpha:.3e}"
    r["dielectric_strength"] = f"{diel:.3f}"
    r["emissivity"] = f"{emis:.3f}"
    r["porosity"] = f"{por:.3f}"
    r["tensile_strength"] = f"{tens:.2f}"
    r["activation_energy"] = str(int(ea))

    # DATA-WORLD-1: Ice is SOLID water. The Water branch above assumes a liquid
    # (young=0, tensile=0, alpha 100-400e-6); restore real ice mechanics so thermal
    # shock and fracture behave. cp/latent stay water-correct (ice ~2100 / 334000).
    if cat == "Ice":
        r["young_modulus"] = f"{_rv(id_, 13, 5.0, 10.0):.3f}"
        r["tensile_strength"] = f"{_rv(id_, 14, 1.0, 3.0, 2):.2f}"
        r["thermal_expansion"] = f"{_rv(id_, 15, 30e-6, 60e-6, 9):.3e}"
        r["porosity"] = f"{_rv(id_, 16, 0.0, 0.12):.3f}"


for r in rows:
    derive_capabilities(r)
    derive_physical(r)

# D1=B (2026-12-01, level-gates LAB-2-F): t_melt/t_boil fill, backported from the
# CSV-level patch so regeneration reproduces the catalog byte-for-byte.
# Stone 1500 / Soil 1400 / Crystal 1900 / Metal 1906.49 / Water 273.15 (only where
# the generator left 0); Water t_boil 373.15; Alchemical t_boil = t_melt + 500.
# Organics (Wood/Fiber/Flesh/Food) are untouched: they decompose, not melt.
MELT_FILL = {"Stone": "1500", "Soil": "1400", "Crystal": "1900",
             "Metal": "1906.49", "Water": "273.15"}
for r in rows:
    if float(r.get("t_melt") or 0) == 0:
        fill = MELT_FILL.get(r["phystype"])
        if fill:
            r["t_melt"] = fill
    if float(r.get("t_boil") or 0) == 0:
        if r["phystype"] == "Water":
            r["t_boil"] = "373.15"
        elif r["category"] == "Alchemical":
            r["t_boil"] = str(int(float(r["t_melt"]) + 500))

out = os.path.join(DATA_DIR, 'materials.csv')
with open(out, 'w', newline='', encoding='utf-8-sig') as f:
    w = csv.DictWriter(f, fieldnames=COLS)
    w.writeheader()
    for r in rows:
        w.writerow({c: r.get(c, '') for c in COLS})

print('rows written:', len(rows))
print('duplicate ids:', dupes or 'none')
print()
counts = {}
for r in rows:
    counts[r['category']] = counts.get(r['category'], 0) + 1
for c in cat_order:
    print(f'  {c:12s} {counts.get(c, 0)}')
print(f'  {"TOTAL":12s} {len(rows)}')
print('\noutput:', out)
