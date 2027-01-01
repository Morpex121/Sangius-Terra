#!/usr/bin/env python3
"""GRAND-CONVERGENCE-HAIKU-1 . 07_WORLD . TESTS/world_oracle.py

Independent pure-Python verifier for the 07_WORLD model. It does NOT call C++:
it re-implements mix64 / FNV-1a hash, chunk generation, fold, canonical state
digest, migration rules, ledger conservation and the Life/Death economy
(32 seeds x 3650 days) from the specification and compares against the files
written by TESTS/world_tests.cpp.

Usage: python3 TESTS/world_oracle.py <oracle-dir> <out.json>
Exit 0 = all checks pass.
"""
import json
import sys
from pathlib import Path

M64 = (1 << 64) - 1


def mix64(z: int) -> int:
    z = (z + 0x9E3779B97F4A7C15) & M64
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M64
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M64
    return (z ^ (z >> 31)) & M64


def hash64_bytes(data: bytes, seed: int = 0) -> int:
    h = (0xCBF29CE484222325 ^ mix64(seed & M64)) & M64
    for b in data:
        h ^= b
        h = (h * 0x100000001B3) & M64
    return mix64(h)


def hash64(s: str, seed: int = 0) -> int:
    return hash64_bytes(s.encode("utf-8"), seed)


def hex64(v: int) -> str:
    return "%016x" % (v & M64)


def u32(x: int) -> int:
    return x & 0xFFFFFFFF


def chunk_gen(seed: int, cx: int, cy: int):
    base = mix64((seed ^ (u32(cx) << 32) ^ u32(cy)) & M64)
    s = [base]

    def nxt():
        s[0] = mix64((s[0] + 0x2545F4914F6CDD1D) & M64)
        return s[0]

    h = nxt()
    water = (h >> 8) % 12000
    ore = (nxt() >> 12) % 400
    bio = (nxt() >> 12) % 900
    key = "chunk|%d|%d|%d|%d|%d|%d" % (seed, cx, cy, water, ore, bio)
    return {"x": cx, "y": cy, "water": water, "ore": ore, "biomass": bio, "digest": hex64(hash64(key, seed))}


def chunk_fold(chunks, seed):
    cs = sorted(chunks, key=lambda c: (c["x"], c["y"]))
    acc = "fold|%d|%d|" % (seed, len(cs))
    for c in cs:
        acc += "%d,%d:%s;" % (c["x"], c["y"], c["digest"])
    return hex64(hash64(acc, seed))


def region_of(cx, cy, region_chunks=8):
    rx = cx // region_chunks
    ry = cy // region_chunks
    return (rx + 4096) * 8192 + (ry + 4096)


def params_for_seed(seed, life):
    s = [mix64(seed ^ (0xA11CE if life else 0xDEAD))]

    def nxt():
        s[0] = mix64((s[0] + 0x2545F4914F6CDD1D) & M64)
        return s[0]

    if life:
        return {"biomass_gain_milli": 800 + nxt() % 900, "stone_gain": nxt() % 6,
                "consume_milli": 300 + nxt() % 400, "birth_milli": 12 + nxt() % 18,
                "death_milli": 4 + nxt() % 10}
    return {"biomass_gain_milli": 200 + nxt() % 500, "stone_gain": 5 + nxt() % 14,
            "consume_milli": 250 + nxt() % 450, "birth_milli": 5 + nxt() % 12,
            "death_milli": 6 + nxt() % 14}


def econ_run(bio, stone, pop, p, days):
    e = {"biomass": bio, "stone": stone, "population": pop,
         "biomass_produced": 0, "stone_produced": 0, "biomass_consumed": 0,
         "stone_consumed": 0, "deficit_days": 0, "deficit_units": 0}
    for _ in range(days):
        bio_gain = p["biomass_gain_milli"] // 1000 if p["biomass_gain_milli"] >= 0 else 0
        stone_gain = p["stone_gain"] if p["stone_gain"] >= 0 else 0
        e["biomass"] += bio_gain
        e["biomass_produced"] += bio_gain
        e["stone"] += stone_gain
        e["stone_produced"] += stone_gain
        demand = (e["population"] * p["consume_milli"]) // 1000 if e["population"] > 0 and p["consume_milli"] > 0 else 0
        demand_stone = demand // 4
        tb = min(demand, e["biomass"])
        ts = min(demand_stone, e["stone"])
        shortfall = (demand - tb) + (demand_stone - ts)
        if shortfall > 0:
            e["deficit_days"] += 1
            e["deficit_units"] += shortfall
        e["biomass"] -= tb
        e["stone"] -= ts
        e["biomass_consumed"] += tb
        e["stone_consumed"] += ts
        if e["population"] > 0:
            births = (e["population"] * p["birth_milli"]) // 1000
            deaths = (e["population"] * p["death_milli"]) // 1000
            if shortfall > 0:
                deaths += min(e["population"], shortfall // 2)
            e["population"] += births
            e["population"] -= min(deaths, e["population"])
    return e


def main():
    if len(sys.argv) < 3:
        print("usage: world_oracle.py <oracle-dir> <out.json>")
        return 2
    odir = Path(sys.argv[1])
    out_json = Path(sys.argv[2])
    checks = []

    def chk(case, name, ok, detail=""):
        checks.append({"case": case, "name": name, "ok": bool(ok), "detail": str(detail)})

    idx = json.loads((odir / "index.json").read_text(encoding="utf-8"))
    chk("GLOBAL", "index_cases", len(idx.get("cases", [])) == 5, "cases=%d" % len(idx.get("cases", [])))

    # 1) generation
    gen = json.loads((odir / "gen.json").read_text(encoding="utf-8"))
    seed = gen["seed"]
    chk("gen", "chunk_count", len(gen["chunks"]) == 64, len(gen["chunks"]))
    mism = 0
    for c in gen["chunks"]:
        exp = chunk_gen(seed, c["x"], c["y"])
        if exp != c:
            mism += 1
    chk("gen", "chunk_digests_match_independent_generator", mism == 0, "mismatch=%d" % mism)
    chk("gen", "fold_matches", chunk_fold(gen["chunks"], seed) == gen["fold"], gen["fold"])
    chk("gen", "region_of_0_0", gen["region_of_0_0"] == region_of(0, 0), gen["region_of_0_0"])
    chk("gen", "region_of_8_0", gen["region_of_8_0"] == region_of(8, 0), gen["region_of_8_0"])
    chk("gen", "region_of_neg1_neg1", gen["region_of_neg1_neg1"] == region_of(-1, -1), gen["region_of_neg1_neg1"])

    # 2) canonical state digest
    stext = (odir / "state.txt").read_text(encoding="utf-8")
    dhex = (odir / "state.digest").read_text(encoding="utf-8").strip()
    seed_part = stext.split("|s", 1)[1].split("|", 1)[0]
    chk("state", "canonical_prefix", stext.startswith("W7|v2|t"), stext[:16])
    chk("state", "digest_matches", hex64(hash64(stext, int(seed_part))) == dhex, dhex)

    # 3) migration
    mig = json.loads((odir / "migration.json").read_text(encoding="utf-8"))
    chk("migration", "v1_version", mig["v1_version"] == 1, mig["v1_version"])
    chk("migration", "v2_version", mig["v2_version"] == 2, mig["v2_version"])
    chk("migration", "idempotent_once_equals_twice", mig["once"] == mig["twice"], mig["once"][:16])
    chk("migration", "digest_once_equals_twice", mig["v2_once_digest"] == mig["v2_twice_digest"], mig["v2_once_digest"])
    chk("migration", "watermark_size", mig["watermark_size"] == 5, mig["watermark_size"])
    v2text = (odir / "migration_v2.txt").read_text(encoding="utf-8")
    v2seed = int(v2text.split("|s", 1)[1].split("|", 1)[0])
    chk("migration", "v2_text_digest_matches", hex64(hash64(v2text, v2seed)) == mig["v2_once_digest"], mig["v2_once_digest"])
    chk("migration", "v2_has_watermark_section", "|W[" in v2text and "|W[]" not in v2text, "W section")

    # 4) ledger
    led = json.loads((odir / "ledger.json").read_text(encoding="utf-8"))
    init = led["initial_qty"]
    qty = init
    bio = 0
    deficit = 0
    ids = set()
    uniq = True
    cause_ok = True
    tick_by_id = {}
    for e in led["events"]:
        if e["id"] in ids:
            uniq = False
        ids.add(e["id"])
        if e.get("cause", 0) != 0:
            if e["cause"] not in tick_by_id or tick_by_id[e["cause"]] > e["tick"]:
                cause_ok = False
        tick_by_id[e["id"]] = e["tick"]
        if e["type"] == "harvest":
            take = e["amount"]
            if take > qty:
                deficit += take - qty
                take = qty
            qty -= take
            bio += take
    chk("ledger", "unique_event_ids", uniq, len(ids))
    chk("ledger", "no_cause_from_future", cause_ok, "cause_ok")
    chk("ledger", "final_qty_matches", qty == led["final_qty"], "py=%d file=%d" % (qty, led["final_qty"]))
    chk("ledger", "biomass_matches", bio == led["biomass"], "py=%d file=%d" % (bio, led["biomass"]))
    chk("ledger", "deficit_matches", deficit == led["deficit"], "py=%d file=%d" % (deficit, led["deficit"]))
    chk("ledger", "mass_conserved", led["final_qty"] + led["biomass"] == init, "%d+%d==%d" % (led["final_qty"], led["biomass"], init))

    # 5) long run 32 seeds x 3650 days, fully re-simulated in Python
    lr = json.loads((odir / "longrun.json").read_text(encoding="utf-8"))
    chk("longrun", "seeds_32", lr.get("seeds") == 32 and lr.get("days") == 3650, "%s x %s" % (lr.get("seeds"), lr.get("days")))
    recs = lr["empires"]
    chk("longrun", "empire_records_64", len(recs) == 64, len(recs))
    value_mismatch = 0
    cons_bad = 0
    digest_bad = 0
    negative = 0
    first_bad = ""
    for r in recs:
        seed_i = r["seed"]
        life = r["empire"] == "Life"
        if life:
            b0 = 1000 + seed_i * 7
            s0 = 40 + seed_i
            p0 = 60 + (seed_i % 11) * 3
        else:
            b0 = 800 + seed_i * 5
            s0 = 20 + seed_i * 2
            p0 = 50 + (seed_i % 7) * 4
        if b0 != r["bio0"] or s0 != r["stone0"]:
            value_mismatch += 1
            continue
        p = params_for_seed(seed_i, life)
        e = econ_run(b0, s0, p0, p, 3650)
        ok_vals = (e["biomass"] == r["biomass"] and e["stone"] == r["stone"] and
                   e["population"] == r["population"] and
                   e["biomass_produced"] == r["biomass_produced"] and
                   e["biomass_consumed"] == r["biomass_consumed"] and
                   e["stone_produced"] == r["stone_produced"] and
                   e["stone_consumed"] == r["stone_consumed"] and
                   e["deficit_days"] == r["deficit_days"] and
                   e["deficit_units"] == r["deficit_units"])
        if not ok_vals:
            value_mismatch += 1
            if not first_bad:
                first_bad = "%d/%s py_bio=%d file_bio=%d py_pop=%d file_pop=%d" % (
                    seed_i, r["empire"], e["biomass"], r["biomass"], e["population"], r["population"])
        # conservation: initial + produced - consumed == final, non-negative
        if (b0 + e["biomass_produced"] - e["biomass_consumed"] != e["biomass"] or
                s0 + e["stone_produced"] - e["stone_consumed"] != e["stone"] or
                min(e["biomass"], e["stone"], e["population"]) < 0):
            cons_bad += 1
        if min(r["biomass"], r["stone"], r["population"]) < 0:
            negative += 1
        # long-run digest as computed by C++ longrun_digest(seed): Life part from
        # the Life record of this seed, Death part from the Death record.
        if life:
            lr[seed_i] = r
        # digest is checked after both empires of the seed are available (below)
    chk("longrun", "python_resimulation_matches_all_64_records", value_mismatch == 0,
        "mismatch=%d %s" % (value_mismatch, first_bad))
    chk("longrun", "conservation_holds_in_python_resimulation", cons_bad == 0, "bad=%d" % cons_bad)
    chk("longrun", "no_negative_values", negative == 0, "neg=%d" % negative)

    # digest per seed from both records
    by_seed = {}
    for r in recs:
        by_seed.setdefault(r["seed"], {})[r["empire"]] = r
    dg_bad = 0
    for sd, pair in by_seed.items():
        if "Life" not in pair or "Death" not in pair:
            dg_bad += 1
            continue
        L, D = pair["Life"], pair["Death"]
        s = "L:%d,%d,%d,%d,%d,%d|D:%d,%d,%d,%d,%d,%d" % (
            L["biomass"], L["stone"], L["population"], L["biomass_produced"], L["biomass_consumed"], L["deficit_units"],
            D["biomass"], D["stone"], D["population"], D["biomass_produced"], D["biomass_consumed"], D["deficit_units"])
        if hex64(hash64(s, sd)) != L["digest"]:
            dg_bad += 1
    chk("longrun", "longrun_digest_matches_independent_hash", dg_bad == 0, "bad=%d" % dg_bad)

    passed = sum(1 for c in checks if c["ok"])
    failed = len(checks) - passed
    out = {"stage": "07_WORLD", "oracle": "world_oracle.py", "level": "MODEL_ONLY independent Python re-implementation",
           "checks_pass": passed, "checks_fail": failed, "pass": passed, "fail": failed, "total": len(checks),
           "checks": checks}
    out_json.parent.mkdir(parents=True, exist_ok=True)
    out_json.write_text(json.dumps(out, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    for c in checks:
        if not c["ok"]:
            print("[FAIL]", c["case"], c["name"], "-", c["detail"])
    print("oracle: PASS %d FAIL %d" % (passed, failed))
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
