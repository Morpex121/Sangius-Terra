"""F08 functional graph of a synthetic organism (typed edges, BFS oracle).

Functional state is separate from geometry: losing signal/support changes
availability, it never silently deletes or alters component-local state.
"""
from collections import deque
from .common import state_hash

SUPPORT = "support"
SIGNAL = "signal"
RESOURCE = "resource"
ACTUATOR = "actuator"


class Organism:
    def __init__(self):
        self.nodes = {
            "bio": {"kind": "source", "alive": True, "charge_j": 100.0, "temp_k": 310.0, "hash": "bio0"},
            "necro": {"kind": "source", "alive": False, "work_j": 0.0, "charge_j": 0.0, "temp_k": 280.0, "hash": "nec0"},
            "core": {"kind": "core", "charge_j": 5.0, "temp_k": 310.0, "hash": "core0"},
            "left_support": {"kind": "support", "charge_j": 1.0, "temp_k": 309.0, "hash": "ls0"},
            "left_act": {"kind": "actuator", "charge_j": 2.0, "temp_k": 309.0, "hash": "la0",
                          "resource_cost": 10.0, "local_deformation": 0.01},
            "right_act": {"kind": "actuator", "charge_j": 2.0, "temp_k": 310.0, "hash": "ra0",
                           "resource_cost": 10.0, "local_deformation": 0.0},
            "reservoir": {"kind": "resource", "resource_j": 100.0, "charge_j": 0.0, "temp_k": 300.0, "hash": "res0"},
            "sensor": {"kind": "sensor", "charge_j": 0.5, "temp_k": 310.0, "hash": "sen0"},
        }
        self.edges = [
            (SUPPORT, "core", "left_support"),
            (SUPPORT, "left_support", "left_act"),
            (SUPPORT, "core", "right_act"),
            (SUPPORT, "core", "reservoir"),
            (SUPPORT, "core", "sensor"),
            (SIGNAL, "bio", "core"),
            (SIGNAL, "bio", "left_act"),
            (SIGNAL, "bio", "right_act"),
            (SIGNAL, "necro", "core"),
            (SIGNAL, "necro", "left_act"),
            (SIGNAL, "necro", "right_act"),
            (RESOURCE, "reservoir", "left_act"),
            (RESOURCE, "reservoir", "right_act"),
            (ACTUATOR, "left_act", "core"),
            (ACTUATOR, "right_act", "core"),
        ]

    def remove_edge(self, typ, a, b):
        before = len(self.edges)
        self.edges = [e for e in self.edges if e != (typ, a, b)]
        return len(self.edges) < before

    def add_edge(self, typ, a, b):
        if (typ, a, b) not in self.edges:
            self.edges.append((typ, a, b))

    def state_snapshot(self):
        return {k: dict(v) for k, v in self.nodes.items()}


def _undirected_adj(edges, typ):
    adj = {}
    for t, a, b in edges:
        if t != typ:
            continue
        adj.setdefault(a, []).append(b)
        adj.setdefault(b, []).append(a)
    return adj


def component_of(node, edges):
    adj = _undirected_adj(edges, SUPPORT)
    seen = {node}
    q = deque([node])
    while q:
        u = q.popleft()
        for v in adj.get(u, []):
            if v not in seen:
                seen.add(v)
                q.append(v)
    return seen


def signal_reachable(node, nodes, edges):
    active_sources = []
    for name, st in nodes.items():
        if st.get("kind") == "source":
            if name == "bio" and st.get("alive"):
                active_sources.append(name)
            if name == "necro" and st.get("work_j", 0.0) > 0.0:
                active_sources.append(name)
    adj = {}
    for t, a, b in edges:
        if t == SIGNAL:
            adj.setdefault(a, []).append(b)
    seen = set(active_sources)
    q = deque(active_sources)
    while q:
        u = q.popleft()
        for v in adj.get(u, []):
            if v not in seen:
                seen.add(v)
                q.append(v)
    return node in seen, active_sources


def available(node, nodes, edges):
    if nodes[node].get("kind") != "actuator":
        return False
    if not any(t == ACTUATOR and a == node for t, a, b in edges):
        return False
    comp = component_of(node, edges)
    if "core" not in comp:
        return False
    reach, _ = signal_reachable(node, nodes, edges)
    if not reach:
        return False
    # resource: reservoir must be in the same structural component and have resource
    if "reservoir" not in comp:
        return False
    has_resource_edge = any(t == RESOURCE and b == node for t, a, b in edges)
    if not has_resource_edge:
        return False
    if nodes["reservoir"]["resource_j"] < nodes[node].get("resource_cost", 0.0):
        return False
    return True


def oracle_available(node, nodes, edges):
    """Independent oracle implementation (recursive DFS, precomputed source list)."""
    if nodes[node].get("kind") != "actuator":
        return False
    if not any(t == ACTUATOR and a == node for t, a, b in edges):
        return False
    support = {}
    for t, a, b in edges:
        if t == SUPPORT:
            support.setdefault(a, set()).add(b)
            support.setdefault(b, set()).add(a)
    comp = set()
    stack = [node]
    while stack:
        x = stack.pop()
        if x in comp:
            continue
        comp.add(x)
        stack.extend(support.get(x, ()))
    if "core" not in comp or "reservoir" not in comp:
        return False
    sources = [n for n, st in nodes.items()
               if st.get("kind") == "source" and
               ((n == "bio" and st.get("alive")) or (n == "necro" and st.get("work_j", 0.0) > 0))]
    sig = {}
    for t, a, b in edges:
        if t == SIGNAL:
            sig.setdefault(a, set()).add(b)
    reach = set(sources)
    stack = list(sources)
    while stack:
        x = stack.pop()
        for y in sig.get(x, ()):
            if y not in reach:
                reach.add(y)
                stack.append(y)
    if node not in reach:
        return False
    if not any(t == RESOURCE and b == node for t, a, b in edges):
        return False
    return nodes["reservoir"]["resource_j"] >= nodes[node].get("resource_cost", 0.0)


def tick(organism):
    """Pure availability update: does not heal edges or mutate node state."""
    return {n: available(n, organism.nodes, organism.edges) for n in organism.nodes}


def run_f08():
    results = {}
    # baseline
    org = Organism()
    avail = tick(org)
    baseline_oracle = all(avail[n] == oracle_available(n, org.nodes, org.edges) for n in org.nodes)
    results["baseline"] = {
        "available": {k: v for k, v in avail.items() if org.nodes[k]["kind"] == "actuator"},
        "oracle_match": baseline_oracle,
    }
    # support loss splits left limb
    org.remove_edge(SUPPORT, "core", "left_support")
    before_states = org.state_snapshot()
    comp = component_of("left_act", org.edges)
    avail_after = tick(org)
    preserved = all(org.nodes[n] == before_states[n] for n in comp)
    # 100 ticks no auto-heal
    edge_hash = state_hash(sorted(org.edges))
    for _ in range(100):
        tick(org)
    no_heal = state_hash(sorted(org.edges)) == edge_hash
    results["support_loss"] = {
        "component": sorted(comp),
        "left_available": avail_after["left_act"],
        "right_available": avail_after["right_act"],
        "separated_state_preserved": preserved,
        "no_auto_heal_100_ticks": no_heal,
        "oracle_match": all(avail_after[n] == oracle_available(n, org.nodes, org.edges) for n in org.nodes),
    }
    # necromantic source cannot restore structural support
    org.nodes["necro"]["work_j"] = 500.0
    org.nodes["bio"]["alive"] = False
    av_nec = tick(org)
    nec_rule = (av_nec["left_act"] is False) and (av_nec["right_act"] is True) and \
        all(av_nec[n] == oracle_available(n, org.nodes, org.edges) for n in org.nodes)
    results["necromantic_no_support_heal"] = {
        "left_available": av_nec["left_act"], "right_available": av_nec["right_act"],
        "rule_ok": nec_rule, "no_heal": state_hash(sorted(org.edges)) == edge_hash,
    }

    # signal loss only (fresh organism)
    org2 = Organism()
    org2.remove_edge(SIGNAL, "bio", "right_act")
    org2.remove_edge(SIGNAL, "necro", "right_act")
    structure_before = sorted([e for e in org2.edges if e[0] == SUPPORT])
    av_sig = tick(org2)
    signal_only = (av_sig["right_act"] is False and av_sig["left_act"] is True and
                   sorted([e for e in org2.edges if e[0] == SUPPORT]) == structure_before)
    org2.add_edge(SIGNAL, "bio", "right_act")
    av_restored = tick(org2)
    signal_restore = av_restored["right_act"] is True

    # necromantic control with intact structure
    org3 = Organism()
    org3.nodes["bio"]["alive"] = False
    org3.nodes["necro"]["work_j"] = 25.0
    av3 = tick(org3)
    nec_intact = (av3["left_act"] and av3["right_act"] and
                  all(av3[n] == oracle_available(n, org3.nodes, org3.edges) for n in org3.nodes))
    org3.nodes["necro"]["work_j"] = 0.0
    av3b = tick(org3)
    nec_needs_work = (not av3b["left_act"]) and (not av3b["right_act"])
    results["signal_and_necro"] = {
        "signal_loss_disables": signal_only, "signal_restore_enables": signal_restore,
        "necromantic_intact_structure_ok": nec_intact,
        "necromantic_zero_work_disables": nec_needs_work,
    }

    # resource depletion / resupply
    org4 = Organism()
    org4.nodes["reservoir"]["resource_j"] = 5.0
    av_dep = tick(org4)
    org4.nodes["reservoir"]["resource_j"] = 50.0
    av_res = tick(org4)
    results["resource"] = {
        "depleted_unavailable": (not av_dep["left_act"]) and (not av_dep["right_act"]),
        "resupplied_available": av_res["left_act"] and av_res["right_act"],
        "oracle_match": all(av_res[n] == oracle_available(n, org4.nodes, org4.edges) for n in org4.nodes),
    }
    results["data_schema"] = {
        "note": "synthetic organism layers/functional graph only; no medical thresholds",
        "node_count": len(org.nodes),
    }
    return results
