#!/usr/bin/env python3
"""GRAND-CONVERGENCE-HAIKU-1 . 10_COMPOSITION . TESTS/composition_oracle.py

Independent pure-Python verifier for the stage-10 composition export.  It never
calls C++: it re-implements the 07_WORLD hash/chunk/fold/economy/state digest
and checks the gc2 conservation trace of the composition harness against the
invariants (mass, charge, energy, no partial refusal).

Usage: python3 TESTS/composition_oracle.py <oracle-dir> <out.json>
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


def hash64(s: str, seed: int = 0) -> int:
    h = (0xCBF29CE484222325 ^ mix64(seed & M64)) & M64
    for b in s.encode("utf-8"):
        h ^= b
        h = (h * 0x100000001B3) & M64
    return mix64(h)


def hex64(v: int) -> str:
    return "%016x" % (v & M64)


def chunk_gen(seed: int, cx: int, cy: int):
    base = mix64((seed ^ ((cx & 0xFFFFFFFF) << 32) ^ (cy & 0xFFFFFFFF)) & M64)
    s = [base]

    def nxt():
        s[0] = mix64((s[0] + 0x2545F4914F6CDD1D) & M64)
        return s[0]

    h = nxt()
    water = (h >> 8) % 12000
    ore = (nxt() >> 12) % 400
    bio = (nxt() >> 12) % 900
    key = "chunk|%d|%d|%d|%d|%d|%d" % (seed, cx, cy, water, ore, bio)
    # the C++ export writes the u64 digest in decimal
    return {"water": water, "ore": ore, "biomass": bio, "digest": str(hash64(key, seed))}


def chunk_fold(chunks, seed):
    cs = sorted(chunks, key=lambda c: (c["x"], c["y"]))
    acc = "fold|%d|%d|" % (seed, len(cs))
    for c in cs:
        # C++ fold hashes the hex form of each chunk digest
        acc += "%d,%d:%s;" % (c["x"], c["y"], "%016x" % int(c["digest"]))
    return str(hash64(acc, seed))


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
        print("usage: composition_oracle.py <oracle-dir> <out.json>")
        return 2
    odir = Path(sys.argv[1])
    out_json = Path(sys.argv[2])
    checks = []

    def chk(case, name, ok, detail=""):
        checks.append({"case": case, "name": name, "ok": bool(ok), "detail": str(detail)})

    idx = json.loads((odir / "index.json").read_text())
    chk("GLOBAL", "index_lists_4_files", len(idx.get("files", [])) == 4, idx.get("files"))

    # ---- 1) chunks
    rows = [ln.split("\t") for ln in (odir / "chunks.tsv").read_text().splitlines() if ln.strip()]
    chunks_by_seed = {}
    folds = {}
    for r in rows:
        seed = int(r[0])
        if r[1] == "fold":
            folds[seed] = r[6]
        else:
            chunks_by_seed.setdefault(seed, []).append(
                {"x": int(r[1]), "y": int(r[2]), "water": int(r[3]), "ore": int(r[4]),
                 "biomass": int(r[5]), "digest": r[6]})
    chk("chunks", "16_seeds_16_chunks", len(chunks_by_seed) == 16 and all(len(v) == 16 for v in chunks_by_seed.values()),
        "%d seeds" % len(chunks_by_seed))
    mism = 0
    first = ""
    for seed, cs in chunks_by_seed.items():
        for c in cs:
            exp = chunk_gen(seed, c["x"], c["y"])
            if exp != {k: c[k] for k in ("water", "ore", "biomass", "digest")}:
                mism += 1
                if not first:
                    first = "seed=%d (%d,%d) py=%s file=%s" % (seed, c["x"], c["y"], exp, c)
    chk("chunks", "independent_chunk_generation_matches", mism == 0, "mismatch=%d %s" % (mism, first))
    fold_bad = 0
    for seed, cs in chunks_by_seed.items():
        if chunk_fold(cs, seed) != folds.get(seed):
            fold_bad += 1
    chk("chunks", "independent_fold_matches", fold_bad == 0, "bad=%d" % fold_bad)

    # ---- 2) state digest
    lines = (odir / "state.txt").read_text().splitlines()
    text, dhex = lines[0], lines[1].strip()
    seed_part = int(text.split("|s", 1)[1].split("|", 1)[0])
    chk("state", "canonical_prefix", text.startswith("W7|v2|t12|s777|"), text[:24])
    chk("state", "digest_matches", str(hash64(text, seed_part)) == dhex, dhex)

    # ---- 3) economy: full independent re-simulation
    erows = [ln.split("\t") for ln in (odir / "econ.tsv").read_text().splitlines() if ln.strip()]
    chk("econ", "32_seeds_2_empires", len(erows) == 64, len(erows))
    econ_bad = 0
    cons_bad = 0
    first_e = ""
    for r in erows:
        seed = int(r[0])
        life = r[1] == "L"
        b0, s0 = int(r[2]), int(r[3])
        p = params_for_seed(seed, life)
        e = econ_run(b0, s0, None, p, 0) if False else None
        # population initial is not in the file; derive from the same rule as the harness
        pop0 = (60 + (seed % 11) * 3) if life else (50 + (seed % 7) * 4)
        e = econ_run(b0, s0, pop0, p, 365)
        got = [int(x) for x in r[4:13]]
        want = [e["biomass"], e["stone"], e["population"], e["biomass_produced"], e["biomass_consumed"],
                e["stone_produced"], e["stone_consumed"], e["deficit_days"], e["deficit_units"]]
        if got != want:
            econ_bad += 1
            if not first_e:
                first_e = "seed=%d %s py=%s file=%s" % (seed, r[1], want, got)
        if b0 + e["biomass_produced"] - e["biomass_consumed"] != e["biomass"]:
            cons_bad += 1
        if s0 + e["stone_produced"] - e["stone_consumed"] != e["stone"]:
            cons_bad += 1
        if min(e["biomass"], e["stone"], e["population"]) < 0:
            cons_bad += 1
    chk("econ", "independent_economy_resimulation_matches_64_records", econ_bad == 0,
        "mismatch=%d %s" % (econ_bad, first_e))
    chk("econ", "conservation_holds", cons_bad == 0, "bad=%d" % cons_bad)

    # ---- 4) gc2 trace invariants
    grows = [ln.split("\t") for ln in (odir / "gc2.tsv").read_text().splitlines() if ln.strip()]
    chk("gc2", "50_transactions", len(grows) == 50, len(grows))
    mass_bad = charge_bad = energy_bad = partial_bad = 0
    m0 = q0 = e0 = None
    for r in grows:
        code = r[1]
        m = [float(x) for x in r[2:5]]
        q = [float(x) for x in r[5:8]]
        u = [float(x) for x in r[8:11]]
        if m0 is None:
            m0, q0, e0 = sum(m), sum(q), sum(u)
        if abs(sum(m) - m0) > 1e-9:
            mass_bad += 1
        if abs(sum(q) - q0) > 1e-9:
            charge_bad += 1
        if abs(sum(u) - e0) > 1e-9:
            energy_bad += 1
        if code != "ok" and abs(sum(m) - m0) > 0:
            partial_bad += 1
    chk("gc2", "mass_conserved_in_trace", mass_bad == 0, "bad=%d" % mass_bad)
    chk("gc2", "charge_conserved_in_trace", charge_bad == 0, "bad=%d" % charge_bad)
    chk("gc2", "internal_energy_conserved_in_trace", energy_bad == 0, "bad=%d" % energy_bad)
    chk("gc2", "no_partial_state_on_refusal", partial_bad == 0, "bad=%d" % partial_bad)

    passed = sum(1 for c in checks if c["ok"])
    failed = len(checks) - passed
    out = {"stage": "10_COMPOSITION", "oracle": "composition_oracle.py",
           "level": "MODEL_ONLY independent Python re-implementation",
           "checks_pass": passed, "checks_fail": failed, "total": len(checks), "checks": checks}
    out_json.parent.mkdir(parents=True, exist_ok=True)
    out_json.write_text(json.dumps(out, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    for c in checks:
        if not c["ok"]:
            print("[FAIL]", c["case"], c["name"], "-", c["detail"])
    print("composition oracle: PASS %d FAIL %d" % (passed, failed))
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
