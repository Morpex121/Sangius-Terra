#!/usr/bin/env python3
"""Build INTERACTION-MATRIX.csv: atlas COUPLINGS claims independently verified
against evidence audit (production HEAD) + CONTROL.json shared-world tests."""
import csv
import json
from pathlib import Path

PKG = Path(r"C:\Users\Hasee\Desktop\projekt\Game-CSVRD1\Game\docs\TERRALAB-CROSS-SYSTEM-VALIDATION-RD-1")
ATLAS = PKG.parent / "R&D" / "AM-PHYSICS-ATLAS-1"
MIRROR = Path(r"C:\Users\Hasee\Desktop\projekt\CLOUD-LAB-MIRROR")

ev = {r["id"]: r for r in csv.DictReader((PKG / "RESULTS/evidence-audit.csv").open(encoding="utf-8"))}
ctrl = json.loads((MIRROR / "manifests/CONTROL.json").read_text(encoding="utf-8"))
auto = ctrl.get("automation", {})
passed_tests = {k for k, v in auto.items() if isinstance(v, dict) and v.get("status") == "PASS"}

# system -> shared-world test prefixes (UE automation that exercises the system in world)
SYS_TESTS = {
    "A": ["Game.CharacterPhysics", "Game.Playable", "Game.Materials.PlanarCut", "Game.Combat"],
    "B": ["Game.AM.Numerics.Gravity", "Game.Runes.Gravity", "Game.AM.Numerics"],
    "C": ["Game.EM", "Game.Physics.EM", "Game.Runes.Charge"],
    "D": ["Game.EM", "Game.Runes.Lorentz"],
    "E": ["Game.Materials.Thermal", "Game.Materials.CombinedThermal", "Game.Playable.CombinedThermal", "Game.Materials.Phase"],
    "F": ["Game.Water", "Game.Terrain.Lake", "Game.Runes.Water", "Game.Runes.Sph"],
    "G": ["Game.World.Steam", "Game.Materials.Gas", "Game.World.TerraSteam"],
    "H": ["Game.Data", "Game.Materials.Catalog"],
    "I": ["Game.Materials.Reaction", "Game.Materials.Burning", "Game.Materials.Contact"],
    "J": ["Game.SMS", "Game.Playable.Yard", "Game.Playable.Combined"],
    "K": ["Game.Time", "Game.Runes.Time", "Game.World.Clock"],
    "L": ["Game.Character", "Game.Playable.Cargo", "Game.World.Cargo"],
    "M": ["Game.World.Workshop", "Game.World.Craft", "Game.Playable.Production", "Game.World.Casting"],
    "N": ["Game.Runes.Cast", "Game.Magic", "Game.Runes.Chain", "Game.Runes.Effect"],
    "O": ["Game.World", "Game.ARS", "Game.WMS", "Game.AM", "Game.Terralab", "Game.Playable"],
}

def shared_world(sys_id):
    prefixes = SYS_TESTS.get(sys_id, [])
    hits = sorted(t for t in passed_tests if any(t.startswith(p) for p in prefixes))
    return hits

def ev_verdict(codes):
    vs = []
    for c in codes.split():
        r = ev.get(c)
        vs.append(f"{c}:{r['verdict']}" if r else f"{c}:NOT_IN_AUDIT")
    return vs

rows = []
for r in csv.DictReader((ATLAS / "COUPLINGS.csv").open(encoding="utf-8-sig")):
    src, tgt, status = r["source"], r["target"], r["status"]
    codes = r["evidence"]
    verdicts = ev_verdict(codes)
    bad = [v for v in verdicts if "SYMBOL_MISSING" in v or "FILE_MISSING" in v or "NOT_IN_AUDIT" in v]
    drift = [v for v in verdicts if "CONFIRMED_DRIFT" in v]
    implemented = status in ("двустороннее", "одностороннее", "частичное", "диагностическое")
    if status == "неизвестно":
        my = "UNVERIFIED"
    elif status == "отсутствует":
        my = "ABSENT_CONFIRMED"
    elif implemented and not bad:
        my = "CONFIRMED_CODE_DRIFT" if drift else "CONFIRMED_CODE"
    elif implemented and bad:
        my = "PARTIAL_EVIDENCE"
    else:
        my = "REVIEW"
    quantity_real = r["quantity"] not in ("не установлено", "")
    sw_src, sw_tgt = shared_world(src), shared_world(tgt)
    # link tested in shared world only if both ends have passing world tests AND status implemented
    link_world = bool(sw_src and sw_tgt and implemented)
    rows.append({
        "id": r["id"], "source": src, "target": tgt,
        "atlas_status": status, "my_verification": my,
        "quantity": r["quantity"], "quantity_real": quantity_real,
        "period": r["period"], "mechanism": r["mechanism"],
        "direction": "bidirectional" if status == "двустороннее" else ("unidirectional" if status in ("одностороннее", "частичное") else "n/a"),
        "feedback": r["reverse"],
        "evidence_codes": codes, "evidence_verdicts": ";".join(verdicts),
        "shared_world_tests_source": len(sw_src), "shared_world_tests_target": len(sw_tgt),
        "link_exercised_in_shared_world": link_world,
        "research_only": status == "диагностическое",
    })

with (PKG / "INTERACTION-MATRIX.csv").open("w", newline="", encoding="utf-8") as f:
    w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
    w.writeheader()
    w.writerows(rows)

from collections import Counter
c = Counter(r["my_verification"] for r in rows)
impl = sum(1 for r in rows if r["atlas_status"] in ("двустороннее", "одностороннее", "частичное"))
world = sum(1 for r in rows if r["link_exercised_in_shared_world"])
summary = {"total_links": len(rows), "my_verification_counts": dict(c),
           "implemented_claimed": impl, "links_exercised_in_shared_world": world,
           "passed_automation_tests": len(passed_tests)}
(PKG / "RESULTS/matrix-summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=1), encoding="utf-8")
print(json.dumps(summary, ensure_ascii=False, indent=1))
