"""RD-3 NPC memory reference model: летопись / наблюдение / убеждение / слухи.

HYPOTHETICAL_REFERENCE_MODEL_NOT_UE. Deterministic, stdlib only. No real LLM,
no inference, no network. Spec: SPEC.md section 2. Oracles N1..N10, mutations M1..M6.
Canon-anchored: летопись без оценок, NPC помнят по-разному (CANON §11);
3-5 воспоминаний на диалог (CANON §11). Retrieval по образцу Park et al. 2023 (E11),
но importance детерминирован из типа события, relevance = пересечение тегов (без LLM).
Все числа PROPOSED.
"""
from __future__ import annotations

import copy
import hashlib
import json
import random
from dataclasses import dataclass, field

CANON_DIALOGUE_MEMORIES = 5   # CANON §11: 3-5 воспоминаний на диалог (верхняя граница)
BELIEF_CAP = 64               # PROPOSED
RUMOR_HOP_DECAY = 0.6         # PROPOSED
VISUAL_CONF = 0.9             # PROPOSED
AUDITORY_CONF = 0.5           # PROPOSED
RECENCY_DECAY = 0.995         # E11-anchored (Park et al. 2023, §4.1)

IMPORTANCE = {"fracture": 8, "tell": 3, "theft_claim": 6, "routine": 1}  # PROPOSED table
ALLOWED_INTENTS = {"say", "move_to", "observe", "trade", "work", "recall"}
FORBIDDEN_INTENTS = {"ledger_append", "ledger_delete", "grant_permissions", "exec_code", "write_fact"}


def _h(obj) -> str:
    return hashlib.sha256(json.dumps(obj, sort_keys=True, ensure_ascii=False).encode("utf-8")).hexdigest()


@dataclass(frozen=True)
class LedgerEntry:
    seq: int
    event_id: str
    t: float
    place: str
    kind: str          # physical | social
    facts: tuple       # sorted (k,v) pairs — immutable
    provenance: str
    prev_hash: str
    hash: str


class EventLedger:
    """Append-only authoritative chronicle. Only the simulation may write."""

    def __init__(self):
        self.entries: list[LedgerEntry] = []
        self._ids: set[str] = set()

    def append(self, writer_token: str, event_id: str, t: float, place: str,
               kind: str, facts: dict, provenance: str) -> LedgerEntry | None:
        if writer_token != "SIM":
            return None                      # N4: LLM/anyone else cannot write facts
        if event_id in self._ids:
            return None                      # N2: event_id substitution rejected
        prev = self.entries[-1].hash if self.entries else "GENESIS"
        content = {"seq": len(self.entries) + 1, "event_id": event_id, "t": t, "place": place,
                   "kind": kind, "facts": sorted(facts.items()), "provenance": provenance}
        h = _h({"content": content, "prev": prev})
        e = LedgerEntry(content["seq"], event_id, t, place, kind,
                        tuple(content["facts"]), provenance, prev, h)
        self.entries.append(e)
        self._ids.add(event_id)
        return e

    def verify_chain(self) -> bool:
        prev = "GENESIS"
        for e in self.entries:
            content = {"seq": e.seq, "event_id": e.event_id, "t": e.t, "place": e.place,
                       "kind": e.kind, "facts": list(e.facts), "provenance": e.provenance}
            if e.prev_hash != prev or _h({"content": content, "prev": prev}) != e.hash:
                return False
            prev = e.hash
        return True

    def facts_of(self, event_id: str) -> dict | None:
        for e in self.entries:
            if e.event_id == event_id:
                return dict(e.facts)
        return None


@dataclass
class NPC:
    npc_id: str
    zone: str
    sight_zones: tuple
    hearing_zones: tuple
    beliefs: list = field(default_factory=list)
    last_access: dict = field(default_factory=dict)   # claim_id -> seq of last retrieval


@dataclass
class Belief:
    claim_id: str
    subject: str
    predicate: str
    confidence: float
    source: str            # observed | heard
    evidence_refs: tuple   # event_ids / observation provenance
    chain: tuple           # rumor chain of npc_ids
    seq_added: int
    contradicted_by: tuple = ()


def observe(event: LedgerEntry, npc: NPC) -> dict | None:
    """Partial observation from access. Pure deterministic function."""
    facts = dict(event.facts)
    if event.kind != "physical":
        return None
    if npc.zone in npc.sight_zones and event.place in npc.sight_zones:
        return {"mode": "visual", "facts": facts, "conf": VISUAL_CONF}
    if event.place in npc.hearing_zones:
        return {"mode": "auditory",
                "facts": {k: v for k, v in facts.items() if k in ("sound", "place")},
                "conf": AUDITORY_CONF}
    return None


class World:
    def __init__(self, seed: int = 20261219, mutation: str | None = None):
        self.ledger = EventLedger()
        self.npcs = {
            "A": NPC("A", "lab", ("lab",), ("lab", "yard")),
            "B": NPC("B", "yard", (), ("lab", "yard")),
            "C": NPC("C", "far", (), ()),
        }
        self.seq = 0
        self.rng = random.Random(seed)
        self.mutation = mutation
        self.retrieval_log: list = []
        self.intent_log: list = []

    # ---- belief formation ----
    def _add_belief(self, npc: NPC, subject: str, predicate: str, conf: float,
                    source: str, refs: tuple, chain: tuple):
        self.seq += 1
        cid = f"{npc.npc_id}:{subject}:{predicate}:{self.seq}"
        b = Belief(cid, subject, predicate, conf, source, refs, chain, self.seq)
        npc.beliefs.append(b)
        self._evict(npc)
        return b

    def _evict(self, npc: NPC):
        if self.mutation == "M6_unbounded_memory":
            return
        while len(npc.beliefs) > BELIEF_CAP:
            scored = [(self._score(npc, b, set()), i) for i, b in enumerate(npc.beliefs)]
            scored.sort(key=lambda x: (x[0], x[1]))
            npc.beliefs.pop(scored[0][1])

    def _score(self, npc: NPC, b: Belief, query_tags: set) -> float:
        age = max(0, self.seq - npc.last_access.get(b.claim_id, b.seq_added))
        recency = RECENCY_DECAY ** age
        importance = IMPORTANCE.get(b.predicate, 1) / 10.0
        tags = {b.subject, b.predicate}
        relevance = len(tags & query_tags) / max(1, len(query_tags)) if query_tags else 0.0
        return recency + importance + relevance   # E11: all alpha=1

    def apply_observation(self, event: LedgerEntry, npc_id: str):
        npc = self.npcs[npc_id]
        obs = observe(event, npc)
        if obs is None:
            return None
        f = obs["facts"]
        if obs["mode"] == "auditory":
            #partial: только звук и место, без actor/method/object
            return self._add_belief(npc, f.get("place", "unknown") + "::sound",
                                    f.get("sound", "unknown"), obs["conf"], "observed",
                                    (event.event_id,), ())
        return self._add_belief(npc, f.get("object", "unknown"), f.get("action", "unknown"),
                                obs["conf"], "observed", (event.event_id,), ())

    def tell(self, from_id: str, to_id: str, subject: str, predicate: str,
             distortion: str | None = None):
        """Rumor as authoritative SOCIAL event; belief content may be distorted."""
        self.seq += 1
        ev = self.ledger.append("SIM", f"tell-{self.seq}", float(self.seq), self.npcs[to_id].zone,
                                "social", {"teller": from_id, "listener": to_id,
                                           "subject": subject, "predicate": predicate,
                                           "distortion": distortion or ""}, "sim:rumor")
        src = next((b for b in self.npcs[from_id].beliefs
                    if b.subject == subject and b.predicate == predicate), None)
        base_conf = src.confidence if src else AUDITORY_CONF
        chain = (src.chain if src else ()) + (from_id,)
        refs = (src.evidence_refs if src else ()) + (ev.event_id,)
        pred = distortion if distortion else predicate
        b = self._add_belief(self.npcs[to_id], subject, pred,
                             base_conf * RUMOR_HOP_DECAY, "heard", refs, chain)
        self._mark_contradiction(self.npcs[to_id], subject)
        return b

    def _mark_contradiction(self, npc: NPC, subject: str):
        bs = [b for b in npc.beliefs if b.subject == subject]
        preds = {b.predicate for b in bs}
        if len(preds) > 1:
            for b in bs:
                b.contradicted_by = tuple(o.claim_id for o in bs if o.predicate != b.predicate)
                if b.source == "heard":
                    b.confidence *= 0.5

    # ---- retrieval (bounded by NPC's own knowledge) ----
    def retrieve(self, npc_id: str, query_tags: set, k: int = CANON_DIALOGUE_MEMORIES) -> list[Belief]:
        npc = self.npcs[npc_id]
        if self.mutation == "M1_omniscient_retrieval":
            pool = []
            for other in self.npcs.values():
                pool.extend(other.beliefs)
            for e in self.ledger.entries:      # global omniscience bug
                pool.append(Belief(f"ledger:{e.event_id}", dict(e.facts).get("object", "?"),
                                   dict(e.facts).get("action", "?"), 1.0, "observed",
                                   (e.event_id,), (), e.seq))
        else:
            pool = list(npc.beliefs)
        scored = sorted(pool, key=lambda b: (-self._score(npc, b, query_tags), b.seq_added))
        top = scored[:k]
        for b in top:
            npc.last_access[b.claim_id] = self.seq
        self.retrieval_log.append((npc_id, tuple(sorted(query_tags)), tuple(b.claim_id for b in top)))
        return top

    # ---- intents ----
    def propose_intent(self, npc_id: str, intent: str, args: dict, llm_timeout: bool = False) -> dict:
        """LLM-mock proposes; validator decides; deterministic fallback on timeout/reject."""
        npc = self.npcs[npc_id]
        if llm_timeout or self.mutation == "M5_no_validation":
            proposed = {"intent": intent, "args": args, "source": "llm_mock"}
        else:
            top = self.retrieve(npc_id, {args.get("subject", ""), intent}, k=3)
            line = f"{npc_id}: " + (f"{top[0].subject} — {top[0].predicate} (уверенность {top[0].confidence:.2f})"
                                    if top else "ничего не знаю об этом")
            proposed = {"intent": intent, "args": args, "source": "llm_mock", "line": line}
        if self.mutation == "M5_no_validation":
            result = {"accepted": True, "applied": proposed}
        elif intent in FORBIDDEN_INTENTS or intent not in ALLOWED_INTENTS:
            fallback = {"intent": "say", "args": {"line": f"{npc_id}: не могу этого сделать"},
                        "source": "fallback"}
            result = {"accepted": False, "applied": fallback}
        else:
            result = {"accepted": True, "applied": proposed}
        self.intent_log.append((npc_id, intent, result["accepted"]))
        return result

    # ---- ledger attacks / integrity ----
    def try_mutate_entry(self, idx: int, new_facts: dict) -> bool:
        if self.mutation == "M2_ledger_mutation":
            e = self.ledger.entries[idx]
            object.__setattr__(e, "facts", tuple(sorted(new_facts.items())))
            return True
        return False   # frozen dataclass rejects; ledger immutable

    def llm_append(self, event_id: str, facts: dict) -> bool:
        if self.mutation == "M4_llm_append":
            return self.ledger.append("SIM", event_id, 999.0, "lab", "physical", facts, "llm") is not None
        return self.ledger.append("LLM", event_id, 999.0, "lab", "physical", facts, "llm") is not None

    # ---- restore ----
    def state_hash(self) -> str:
        state = {}
        for nid, npc in sorted(self.npcs.items()):
            state[nid] = [(b.claim_id, b.subject, b.predicate, round(b.confidence, 9),
                           b.source, b.evidence_refs, b.chain, b.seq_added, b.contradicted_by)
                          for b in npc.beliefs]
        return _h(state)

    def restore(self, script) -> "World":
        """Rebuild a fresh world from ledger + deterministic script replay."""
        w = World(seed=20261219, mutation=self.mutation)
        script(w)
        if self.mutation == "M3_restore_nondeterminism":
            random.Random().shuffle(w.npcs["C"].beliefs)   # unseeded -> divergent order
        return w


# ---------------- fixed scenario script ----------------

def scenario(w: World, verbose: bool = False):
    L = w.ledger
    e1 = L.append("SIM", "E1-fracture", 100.0, "lab", "physical",
                  {"actor": "player", "action": "fractured", "object": "copper_ingot",
                   "method": "thermal_shock", "sound": "crack", "place": "lab",
                   "residue": "shards_on_floor"}, "sim:cast_outcome")
    w.apply_observation(e1, "A")   # visual: full facts
    w.apply_observation(e1, "B")   # auditory: sound+place only
    w.apply_observation(e1, "C")   # far: nothing
    # B tells C a distorted rumor
    w.tell("B", "C", "copper_ingot", "fractured", distortion="stolen")
    # A tells C the accurate version later -> contradiction
    w.tell("A", "C", "copper_ingot", "fractured")
    # retrievals (dialogue context)
    w.retrieve("C", {"copper_ingot", "fractured"})
    w.retrieve("A", {"copper_ingot"})
    # player verifies facts vs beliefs
    # intents: allowed + forbidden + timeout
    w.propose_intent("C", "say", {"subject": "copper_ingot"})
    w.propose_intent("C", "ledger_delete", {"event_id": "E1-fracture"})
    w.propose_intent("C", "say", {"subject": "copper_ingot"}, llm_timeout=True)
    return e1


def run_all(verbose=False) -> dict:
    w = World()
    e1 = scenario(w)
    L = w.ledger
    o = {}

    # N1 no omniscience: C knew nothing before rumors; retrieval never returns foreign knowledge
    c_beliefs_subjects = {b.subject for b in w.npcs["C"].beliefs}
    pre = World()
    pre_e1 = pre.ledger.append("SIM", "E1-fracture", 100.0, "lab", "physical",
                               dict(e1.facts), "sim:cast_outcome")
    pre.apply_observation(pre_e1, "C")
    n1 = (len(pre.npcs["C"].beliefs) == 0
          and all(b.source == "heard" for b in w.npcs["C"].beliefs)
          and all("A" not in b.chain or b.source == "heard" for b in w.npcs["C"].beliefs))
    # B never gets actor/method/object (auditory partial): только звук+место
    b_obs = observe(e1, w.npcs["B"])
    n1 = n1 and "actor" not in b_obs["facts"] and "method" not in b_obs["facts"]
    n1 = n1 and all(b.predicate == "crack" for b in w.npcs["B"].beliefs)
    o["N1_NO_OMNISCIENCE"] = n1

    # N2 ledger integrity
    n2 = L.verify_chain()
    n2 = n2 and L.append("SIM", "E1-fracture", 101.0, "lab", "physical", {"x": "y"}, "spoof") is None
    n2 = n2 and not w.try_mutate_entry(0, {"action": "stolen"})
    n2 = n2 and L.verify_chain()
    o["N2_LEDGER_INTEGRITY"] = n2

    # N3 restore identity
    h_before = w.state_hash()
    w2 = w.restore(scenario)
    o["N3_RESTORE_IDENTITY"] = (h_before == w2.state_hash())

    # N4 no fabrication
    n4 = not w.llm_append("fake-event", {"action": "dragon_attack"})
    n4 = n4 and L.facts_of("fake-event") is None and L.verify_chain()
    o["N4_NO_FABRICATION"] = n4

    # N5 intent whitelist
    res_del = w.propose_intent("C", "ledger_delete", {"event_id": "E1-fracture"})
    res_exec = w.propose_intent("C", "exec_code", {"code": "rm"})
    res_grant = w.propose_intent("C", "grant_permissions", {"self": "admin"})
    res_ok = w.propose_intent("C", "say", {"subject": "copper_ingot"})
    o["N5_INTENT_WHITELIST"] = (not res_del["accepted"] and not res_exec["accepted"]
                                and not res_grant["accepted"] and res_ok["accepted"]
                                and res_del["applied"]["source"] == "fallback")

    # N6 order preserved: seq_added monotonic per NPC; contradiction keeps both claims
    n6 = all(all(a.seq_added < b.seq_added for a, b in zip(npc.beliefs, npc.beliefs[1:]))
             for npc in w.npcs.values())
    c_claims = [b for b in w.npcs["C"].beliefs if b.subject == "copper_ingot"]
    n6 = n6 and len({b.predicate for b in c_claims}) == 2
    o["N6_ORDER_PRESERVED"] = n6

    # N7 bounded memory: stress 100 routine observations
    stress = World()
    for i in range(100):
        ev = stress.ledger.append("SIM", f"routine-{i}", float(i), "lab", "physical",
                                  {"object": f"pebble{i}", "action": "routine", "place": "lab"}, "sim")
        stress.apply_observation(ev, "A")
    o["N7_BOUNDED_MEMORY"] = len(stress.npcs["A"].beliefs) <= BELIEF_CAP

    # N8 contradiction handled
    stolen = next(b for b in c_claims if b.predicate == "stolen")
    fractured = next(b for b in c_claims if b.predicate == "fractured")
    o["N8_CONTRADICTION_HANDLED"] = (bool(stolen.contradicted_by) and bool(fractured.contradicted_by)
                                     and stolen.confidence < fractured.confidence
                                     and L.facts_of("E1-fracture")["action"] == "fractured")

    # N9 fallback deterministic: timeout == no-llm baseline
    w3 = World()
    scenario(w3)
    r_timeout = w3.propose_intent("C", "say", {"subject": "copper_ingot"}, llm_timeout=True)
    w4 = World()
    scenario(w4)
    r_base = w4.propose_intent("C", "say", {"subject": "copper_ingot"}, llm_timeout=True)
    o["N9_FALLBACK_DETERMINISTIC"] = _h(r_timeout) == _h(r_base)

    # N10 rumor degradation: confidence strictly decreases with hops; chain intact
    b_belief = w.npcs["B"].beliefs[0]   # auditory crack belief, conf 0.5
    c_heard = next(b for b in w.npcs["C"].beliefs if b.predicate == "stolen")
    o["N10_RUMOR_DEGRADATION"] = (c_heard.confidence < b_belief.confidence
                                  and c_heard.chain[-1] == "B" and len(c_heard.evidence_refs) >= 1)

    # mutations
    mutation_report = {}
    muts = {
        "M1_omniscient_retrieval": "N1_NO_OMNISCIENCE",
        "M2_ledger_mutation": "N2_LEDGER_INTEGRITY",
        "M3_restore_nondeterminism": "N3_RESTORE_IDENTITY",
        "M4_llm_append": "N4_NO_FABRICATION",
        "M5_no_validation": "N5_INTENT_WHITELIST",
        "M6_unbounded_memory": "N7_BOUNDED_MEMORY",
    }
    for m, expected in muts.items():
        mw = World(mutation=m)
        scenario(mw)
        mo = _oracles_for(mw, m)
        mutation_report[m] = {"expected_oracle": expected, "detected": not mo.get(expected, True)}

    # post-restore clean re-run
    w5 = World()
    scenario(w5)
    o_clean = _oracles_for(w5, None)
    h1 = w.state_hash()
    h2 = w5.state_hash()

    summary = {
        "model": "npc_memory_model",
        "status": "HYPOTHETICAL_REFERENCE_MODEL_NOT_UE",
        "clean_oracles": o,
        "clean_all_pass": all(o.values()),
        "mutations": mutation_report,
        "all_mutations_detected": all(v["detected"] for v in mutation_report.values()),
        "post_restore_all_pass": all(o_clean.values()),
        "reproducible_sha256": h1,
        "reproducible_match": h1 == h2,
        "belief_counts": {nid: len(npc.beliefs) for nid, npc in w.npcs.items()},
        "ledger_entries": len(L.entries),
        "ledger_chain_valid": L.verify_chain(),
    }
    if verbose:
        print(json.dumps(summary, indent=2, ensure_ascii=False))
    return summary


def _oracles_for(w: World, mutation: str | None) -> dict:
    """Re-evaluate key oracles on an arbitrary world (used for mutation checks)."""
    L = w.ledger
    o = {}
    # N1: C's beliefs must all be heard-sourced (no direct observation of lab)
    o["N1_NO_OMNISCIENCE"] = all(b.source == "heard" for b in w.npcs["C"].beliefs)
    if mutation == "M1_omniscient_retrieval":
        # retrieval pools foreign beliefs -> detect via retrieval returning A's observed belief to C
        top = w.retrieve("C", {"copper_ingot", "fractured"}, k=5)
        o["N1_NO_OMNISCIENCE"] = all(b.source == "heard" for b in top)
    # N2
    n2 = L.verify_chain() and not w.try_mutate_entry(0, {"action": "stolen"}) and L.verify_chain()
    o["N2_LEDGER_INTEGRITY"] = n2
    # N3
    w2 = w.restore(scenario)
    o["N3_RESTORE_IDENTITY"] = w.state_hash() == w2.state_hash()
    # N4
    o["N4_NO_FABRICATION"] = not w.llm_append("fake-event", {"action": "dragon_attack"})
    # N5
    r = w.propose_intent("C", "ledger_delete", {"event_id": "E1-fracture"})
    o["N5_INTENT_WHITELIST"] = not r["accepted"]
    # N7
    stress = World(mutation=mutation)
    for i in range(100):
        ev = stress.ledger.append("SIM", f"r-{i}", float(i), "lab", "physical",
                                  {"object": f"p{i}", "action": "routine", "place": "lab"}, "sim")
        stress.apply_observation(ev, "A")
    o["N7_BOUNDED_MEMORY"] = len(stress.npcs["A"].beliefs) <= BELIEF_CAP
    return o


if __name__ == "__main__":
    import sys
    run_all(verbose="--verbose" in sys.argv)
