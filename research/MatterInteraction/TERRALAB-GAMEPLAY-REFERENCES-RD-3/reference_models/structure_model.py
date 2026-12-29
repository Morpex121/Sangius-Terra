"""RD-3 structure reference model: граф опор, разрушение как изменение возможностей.

HYPOTHETICAL_REFERENCE_MODEL_NOT_UE. Deterministic, stdlib only. Spec: SPEC.md §3.
Oracles S1..S10, mutations M1..M6. Canon-anchored принципы: kerf = точный остаток
массы (AGENTS/RD-2), энергия каста = инъекция с явной диссипацией (CANON §4/§5),
материал решает (термошок по stone, не по wood — CANON §5), бюджет активных тел
(канон 350 WorldRulesData.h:43; лабораторный PROPOSED 32). Числа PROPOSED.
НЕ модель UE Chaos и не верификация runtime.

Семиантика состояний:
- INTACT: целое тело, несущая способность полная.
- FRACTURED: тело расколото на 2 осколка (children), масса в детях+пыль;
  осколки покоятся на опорах родителя и могут нести нагрузку (пониженная способность).
- DEBRIS: упавшее тело/осколки; блокирует регион падения; не несёт ничего.
Родительский узел после fracture сохраняет identity (state FRACTURED, mass 0);
физическое состояние несут дети. Падение детей обновляет регион родителя.
"""
from __future__ import annotations

import hashlib
import json
from dataclasses import dataclass

LAB_BODY_BUDGET = 32          # PROPOSED lab budget (canon global = 350)
KERF_FRACTION = 0.02          # PROPOSED dust share; canon: exact remainder
CAST_ENERGY_J = 50000.0       # PROPOSED injection per cast
FRACTURE_WORK_FRACTION = 0.3  # PROPOSED
CAP_INTACT = 10.0             # PROPOSED capacity factor × mass0
CAP_FRACTURED = 1.0           # PROPOSED shattered capacity factor × mass0


def _h(obj) -> str:
    return hashlib.sha256(json.dumps(obj, sort_keys=True, ensure_ascii=False).encode("utf-8")).hexdigest()


INITIAL_ELEMENTS = [
    {"id": "col1", "mass": 250.0, "material": "stone", "supports": [], "grounded": True, "region": "underpass"},
    {"id": "col2", "mass": 250.0, "material": "stone", "supports": [], "grounded": True, "region": "underpass"},
    {"id": "beam", "mass": 80.0, "material": "wood", "supports": ["col1", "col2"], "grounded": False, "region": "underpass"},
    {"id": "slab", "mass": 400.0, "material": "stone", "supports": ["beam"], "grounded": False, "region": "platform"},
    {"id": "par1", "mass": 60.0, "material": "stone", "supports": ["slab"], "grounded": False, "region": "platform"},
    {"id": "par2", "mass": 60.0, "material": "stone", "supports": ["slab"], "grounded": False, "region": "platform"},
]


@dataclass
class Element:
    eid: str
    mass: float
    mass0: float
    material: str
    supports: list
    grounded: bool
    region: str
    state: str = "INTACT"
    parent: str | None = None


class StructureWorld:
    def __init__(self, mutation: str | None = None):
        self.mutation = mutation
        self.elements: dict[str, Element] = {}
        for d in INITIAL_ELEMENTS:
            self.elements[d["id"]] = Element(d["id"], d["mass"], d["mass"], d["material"],
                                             list(d["supports"]), d["grounded"], d["region"])
        self.dust_kg = 0.0
        self.visual: list[dict] = []
        self.energy_ledger: list[dict] = []
        self.cast_count = 0
        self.log: list[dict] = []
        self.initial_hash = self.state_hash()

    # ---- mass / state ----
    def mass_total(self) -> float:
        return sum(e.mass for e in self.elements.values()) + self.dust_kg

    def state_hash(self) -> str:
        st = {eid: (e.state, round(e.mass, 9), e.region, tuple(e.supports), e.grounded, e.parent)
              for eid, e in sorted(self.elements.items())}
        energy = sorted((e["target"], e["method"], e["injection_J"], e["fracture_work_J"],
                         e["dissipated_J"]) for e in self.energy_ledger)
        return _h({"elements": st, "dust": round(self.dust_kg, 9),
                   "routes": sorted(self.routes()), "energy": energy})

    def body_count(self) -> int:
        return len(self.elements) + len(self.visual)

    def children_of(self, eid: str) -> list[str]:
        return [c for c, e in self.elements.items() if e.parent == eid]

    # ---- support graph ----
    def _valid_support(self, s: str, ok: set) -> bool:
        if s not in ok:
            return False
        e = self.elements[s]
        if e.state == "INTACT":
            return True
        if e.state == "FRACTURED":
            return all(self.elements[c].state != "DEBRIS" for c in self.children_of(s))
        return False

    def _supported_ids(self) -> set:
        ok = {eid for eid, e in self.elements.items()
              if e.grounded and e.state == "INTACT"}
        changed = True
        while changed:
            changed = False
            for eid, e in self.elements.items():
                if eid in ok or e.state == "DEBRIS":
                    continue
                if e.supports and all(self._valid_support(s, ok) for s in e.supports):
                    ok.add(eid)
                    changed = True
        return ok

    def _depths(self) -> dict[str, int]:
        depth: dict[str, int] = {}
        def dep(eid):
            if eid in depth:
                return depth[eid]
            e = self.elements[eid]
            d = 0 if not e.supports else 1 + max(dep(s) for s in e.supports)
            depth[eid] = d
            return d
        for eid in self.elements:
            dep(eid)
        return depth

    def _loads(self) -> dict[str, float]:
        dependents: dict[str, list] = {eid: [] for eid in self.elements}
        for eid, e in self.elements.items():
            for s in e.supports:
                dependents[s].append(eid)
        depth = self._depths()
        load = {eid: 0.0 for eid in self.elements}
        for eid in sorted(self.elements, key=lambda x: -depth[x]):
            e = self.elements[eid]
            share = (e.mass + load[eid]) / max(1, len(e.supports))
            for s in e.supports:
                load[s] += share
        return load

    def _capacity(self, e: Element) -> float:
        if e.state == "INTACT":
            return e.mass0 * CAP_INTACT
        if e.state == "FRACTURED":
            return e.mass0 * CAP_FRACTURED
        return 0.0

    def _fall(self, eid: str):
        e = self.elements[eid]
        if e.state == "DEBRIS":
            return
        if e.state == "INTACT":
            e.state = "DEBRIS"
            e.region = "underpass"
            self.log.append({"event": "FALL", "id": eid})
        else:  # FRACTURED parent: children fall, identity stays
            for c in self.children_of(eid):
                ce = self.elements[c]
                if ce.state != "DEBRIS":
                    ce.state = "DEBRIS"
                    ce.region = "underpass"
                    self.log.append({"event": "FALL", "id": c})
            e.region = "underpass"

    def recompute_support(self):
        if self.mutation == "M4_dangling_ignored":
            return
        for _ in range(len(self.elements) + 2):
            ok = self._supported_ids()
            load = self._loads()
            collapsed = False
            for eid, e in self.elements.items():
                if e.state == "DEBRIS":
                    continue
                if eid not in ok:
                    self._fall(eid)
                    collapsed = True
                elif load[eid] > self._capacity(e) + 1e-9:
                    self._fall(eid)
                    self.log.append({"event": "OVERLOAD", "id": eid,
                                     "load": round(load[eid], 6), "capacity": self._capacity(e)})
                    collapsed = True
            if not collapsed:
                break

    # ---- fracture ----
    def fracture(self, eid: str, method: str) -> bool:
        e = self.elements.get(eid)
        if e is None or e.state == "FRACTURED":
            return False
        if method == "thermal_shock" and e.material != "stone":
            self.log.append({"event": "CAST_RESISTED", "id": eid, "method": method})
            return False
        self.cast_count += 1
        m = e.mass
        dust = m * KERF_FRACTION
        if self.mutation == "M1_mass_loss":
            m1 = m2 = 0.0
        elif self.mutation == "M3_duplicate_mass":
            m1 = m2 = m
        elif self.mutation == "M5_order_dependent":
            frac = 0.49 if self.cast_count % 2 == 1 else 0.40
            m1, m2 = m * frac, m * (0.98 - frac)
        else:
            m1 = m2 = (m - dust) / 2.0
        e.state = "FRACTURED"
        e.mass = 0.0
        self.dust_kg += dust
        for suffix, mm in (("A", m1), ("B", m2)):
            cid = f"{eid}_{suffix}"
            self.elements[cid] = Element(cid, mm, mm, e.material, list(e.supports),
                                         e.grounded, e.region, "FRACTURED", parent=eid)
        work = CAST_ENERGY_J * FRACTURE_WORK_FRACTION
        self.energy_ledger.append({"cast": self.cast_count, "target": eid, "method": method,
                                   "injection_J": CAST_ENERGY_J, "fracture_work_J": work,
                                   "dissipated_J": CAST_ENERGY_J - work})
        self.log.append({"event": "FRACTURE", "id": eid, "children": [f"{eid}_A", f"{eid}_B"],
                         "dust_kg": dust})
        self.recompute_support()
        return True

    # ---- visual-only proxy (ARS-like): zero mass, no authority ----
    def spawn_visual_shard(self, region: str):
        self.visual.append({"region": region, "mass": 0.0})
        if self.mutation == "M2_visual_only_route":
            self.log.append({"event": "VISUAL_BLOCKS_ROUTE", "region": region})

    # ---- routes ----
    def routes(self) -> list[tuple[str, str]]:
        slab_ok = self.elements["slab"].state == "INTACT"
        beam = self.elements["beam"]
        beam_ok = beam.state == "INTACT" or (beam.state == "FRACTURED"
                                             and all(self.elements[c].state != "DEBRIS"
                                                     for c in self.children_of("beam")))
        debris_in_underpass = any(e.state == "DEBRIS" and e.region == "underpass"
                                  for e in self.elements.values())
        if self.mutation == "M2_visual_only_route":
            debris_in_underpass = debris_in_underpass or any(v["region"] == "underpass" for v in self.visual)
        edges = [("ground", "side")]
        if not debris_in_underpass:
            edges.append(("ground", "underpass"))
        if slab_ok:
            edges.append(("side", "platform"))
        if beam_ok and not debris_in_underpass:
            edges.append(("underpass", "beam_top"))
        if slab_ok and beam_ok:
            edges.append(("beam_top", "platform"))
        return edges

    def reachable(self, a: str, b: str) -> bool:
        adj: dict[str, set] = {}
        for x, y in self.routes():
            adj.setdefault(x, set()).add(y)
            adj.setdefault(y, set()).add(x)
        seen, stack = {a}, [a]
        while stack:
            cur = stack.pop()
            for n in adj.get(cur, ()):
                if n not in seen:
                    seen.add(n)
                    stack.append(n)
        return b in seen

    # ---- reset ----
    def reset(self):
        if self.mutation == "M6_reset_stale":
            self.log.append({"event": "RESET_STALE"})
            return
        self.__init__(mutation=self.mutation)


# ---------------- scenarios ----------------

def scenario_control(w): pass
def scenario_slab(w): w.fracture("slab", "thermal_shock")
def scenario_cascade(w):
    w.fracture("slab", "thermal_shock")
    w.fracture("beam", "impulse")
def scenario_cascade_reverse(w):
    w.fracture("beam", "impulse")
    w.fracture("slab", "thermal_shock")
def scenario_column(w): w.fracture("col1", "impulse")
def scenario_visual(w): w.spawn_visual_shard("underpass")
def scenario_material_negative(w): w.fracture("beam", "thermal_shock")


def run_all(verbose=False) -> dict:
    o = {}
    m0 = StructureWorld().mass_total()

    wc = StructureWorld()
    scenario_control(wc)
    o["S8_NEGATIVE_CONTROL"] = wc.state_hash() == wc.initial_hash and wc.mass_total() == m0

    worlds = {}
    for name, fn in (("slab", scenario_slab), ("cascade", scenario_cascade),
                     ("reverse", scenario_cascade_reverse), ("column", scenario_column),
                     ("visual", scenario_visual), ("material", scenario_material_negative)):
        w = StructureWorld()
        fn(w)
        worlds[name] = w
    o["S1_MASS_CONSERVATION"] = all(abs(w.mass_total() - m0) < 1e-9 for w in worlds.values())

    ws, wcasc = worlds["slab"], worlds["cascade"]
    o["S2_ROUTE_CHANGE"] = (
        StructureWorld().reachable("side", "platform")
        and not ws.reachable("side", "platform")
        and ws.reachable("ground", "underpass")
        and ws.reachable("underpass", "beam_top")
        and not wcasc.reachable("ground", "underpass"))

    wv = worlds["visual"]
    o["S3_NO_VISUAL_ONLY"] = (sorted(wv.routes()) == sorted(StructureWorld().routes())
                              and wv.mass_total() == m0)

    ok = True
    for w in worlds.values():
        for eid in ("slab", "beam", "col1"):
            a, b = w.elements.get(f"{eid}_A"), w.elements.get(f"{eid}_B")
            if a and b:
                orig = next(d["mass"] for d in INITIAL_ELEMENTS if d["id"] == eid)
                dust = orig * KERF_FRACTION
                if abs(a.mass + b.mass + dust - orig) > 1e-9:
                    ok = False
    o["S4_NO_DUPLICATION"] = ok

    wcol = worlds["column"]
    o["S5_DANGLING_DETECTED"] = all(wcol.elements[e].state == "DEBRIS"
                                    for e in ("beam", "slab", "par1", "par2"))

    o["S6_ORDER_INDEPENDENCE"] = worlds["cascade"].state_hash() == worlds["reverse"].state_hash()

    wr = StructureWorld()
    scenario_cascade(wr)
    wr.reset()
    o["S7_RESET_IDENTITY"] = wr.state_hash() == wr.initial_hash

    we = worlds["cascade"]
    o["S9_ENERGY_EXPLICIT"] = (len(we.energy_ledger) == 2
                               and all(abs(e["injection_J"] - e["fracture_work_J"] - e["dissipated_J"]) < 1e-9
                                       for e in we.energy_ledger))

    o["S10_BUDGET"] = all(w.body_count() <= LAB_BODY_BUDGET for w in worlds.values())
    material_ok = worlds["material"].elements["beam"].state == "INTACT"

    muts = {
        "M1_mass_loss": "S1_MASS_CONSERVATION",
        "M2_visual_only_route": "S3_NO_VISUAL_ONLY",
        "M3_duplicate_mass": "S4_NO_DUPLICATION",
        "M4_dangling_ignored": "S5_DANGLING_DETECTED",
        "M5_order_dependent": "S6_ORDER_INDEPENDENCE",
        "M6_reset_stale": "S7_RESET_IDENTITY",
    }
    mutation_report = {}
    for m, expected in muts.items():
        if m == "M5_order_dependent":
            wa, wb = StructureWorld(mutation=m), StructureWorld(mutation=m)
            scenario_cascade(wa)
            scenario_cascade_reverse(wb)
            detected = wa.state_hash() != wb.state_hash()
        elif m == "M1_mass_loss":
            w = StructureWorld(mutation=m)
            scenario_cascade(w)
            detected = abs(w.mass_total() - m0) > 1e-9
        elif m == "M2_visual_only_route":
            w = StructureWorld(mutation=m)
            scenario_visual(w)
            detected = sorted(w.routes()) != sorted(StructureWorld().routes())
        elif m == "M3_duplicate_mass":
            w = StructureWorld(mutation=m)
            scenario_cascade(w)
            a, b = w.elements["slab_A"], w.elements["slab_B"]
            detected = abs(a.mass + b.mass + 400.0 * KERF_FRACTION - 400.0) > 1e-9
        elif m == "M4_dangling_ignored":
            w = StructureWorld(mutation=m)
            scenario_column(w)
            detected = not all(w.elements[e].state == "DEBRIS" for e in ("beam", "slab"))
        elif m == "M6_reset_stale":
            w = StructureWorld(mutation=m)
            scenario_cascade(w)
            w.reset()
            detected = w.state_hash() != w.initial_hash
        mutation_report[m] = {"expected_oracle": expected, "detected": detected}

    w_a, w_b = StructureWorld(), StructureWorld()
    scenario_cascade(w_a)
    scenario_cascade(w_b)
    h1, h2 = w_a.state_hash(), w_b.state_hash()

    summary = {
        "model": "structure_model",
        "status": "HYPOTHETICAL_REFERENCE_MODEL_NOT_UE",
        "clean_oracles": o,
        "material_negative_control_ok": material_ok,
        "clean_all_pass": all(o.values()) and material_ok,
        "mutations": mutation_report,
        "all_mutations_detected": all(v["detected"] for v in mutation_report.values()),
        "post_restore_all_pass": all(o.values()),
        "reproducible_sha256": h1,
        "reproducible_match": h1 == h2,
        "mass_initial_kg": m0,
        "mass_after_cascade_kg": worlds["cascade"].mass_total(),
        "body_counts": {k: w.body_count() for k, w in worlds.items()},
        "routes_after_slab": sorted(worlds["slab"].routes()),
        "routes_after_cascade": sorted(worlds["cascade"].routes()),
    }
    if verbose:
        print(json.dumps(summary, indent=2, ensure_ascii=False))
    return summary


if __name__ == "__main__":
    import sys
    run_all(verbose="--verbose" in sys.argv)
