"""F03 bond-break / component connectivity: local BFS vs full BFS vs union-find."""
from collections import deque

from .common import Lcg, bench


def make_geometric_graph(n, seed, mean_degree=6.0):
    rng = Lcg(seed)
    pts = [(rng.uniform(), rng.uniform()) for _ in range(n)]
    r2 = mean_degree / (3.141592653589793 * n)  # pi r^2 = mean_degree/n (roughly)
    adj = [[] for _ in range(n)]
    edges = []
    for i in range(n):
        for j in range(i + 1, n):
            dx = pts[i][0] - pts[j][0]
            dy = pts[i][1] - pts[j][1]
            if dx * dx + dy * dy <= r2:
                adj[i].append(j)
                adj[j].append(i)
                edges.append((i, j))
    return adj, edges


def chain_graph(n):
    adj = [[] for _ in range(n)]
    edges = []
    for i in range(n - 1):
        adj[i].append(i + 1)
        adj[i + 1].append(i)
        edges.append((i, i + 1))
    return adj, edges


def full_components(adj, broken=frozenset()):
    n = len(adj)
    labels = [-1] * n
    examined = 0
    comps = []
    for s in range(n):
        if labels[s] != -1:
            continue
        q = deque([s])
        labels[s] = s
        members = []
        while q:
            u = q.popleft()
            examined += 1
            members.append(u)
            for v in adj[u]:
                if labels[v] == -1 and ((min(u, v), max(u, v)) not in broken):
                    labels[v] = s
                    q.append(v)
        mn = min(members)
        for m in members:
            labels[m] = mn
        comps.append(sorted(members))
    return labels, comps, examined


def union_find_components(adj, broken=frozenset()):
    n = len(adj)
    parent = list(range(n))

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a

    for u in range(n):
        for v in adj[u]:
            if u < v and (min(u, v), max(u, v)) not in broken:
                ru, rv = find(u), find(v)
                if ru != rv:
                    if ru < rv:
                        parent[rv] = ru
                    else:
                        parent[ru] = rv
    mn = {}
    for i in range(n):
        r = find(i)
        mn[r] = min(mn.get(r, i), i)
    return [mn[find(i)] for i in range(n)]


def local_remove_edge(labels, adj, broken, u, v):
    """Update labels after removing edge (u,v); returns examined nodes."""
    if labels[u] != labels[v]:
        return 0
    # BFS from u within its current component without the newly broken edge
    old = labels[u]
    seen = {u}
    q = deque([u])
    reached_v = False
    examined = 0
    while q:
        x = q.popleft()
        examined += 1
        if x == v:
            reached_v = True
            break
        for y in adj[x]:
            if y in seen:
                continue
            if (min(x, y), max(x, y)) in broken:
                continue
            if labels[y] != old:
                continue
            seen.add(y)
            q.append(y)
    if reached_v:
        return examined
    # component splits into `seen` and the rest of the old label.  The side that
    # does NOT contain the old minimum id gets the new canonical min label.
    if old in seen:
        rest = [i for i, l in enumerate(labels) if l == old and i not in seen]
        new_label = min(rest)
        for m in rest:
            labels[m] = new_label
    else:
        new_label = min(seen)
        for m in seen:
            labels[m] = new_label
    return examined


def build_and_delete(adj, edges, delete_indices):
    broken = set()
    labels, _, _ = full_components(adj)
    work = 0
    for idx in delete_indices:
        u, v = edges[idx]
        key = (min(u, v), max(u, v))
        broken.add(key)
        work += local_remove_edge(labels, adj, broken, u, v)
    return labels, broken, work


def run_f03():
    rng = Lcg(20261224)
    mismatches_full = 0
    mismatches_uf = 0
    trial_details = []
    worst_ratio = 0.0
    local_ms = []
    full_ms = []
    for t in range(30):
        adj, edges = make_geometric_graph(200, 20261224 + t)
        if len(edges) < 10:
            continue
        m = max(1, int(0.15 * len(edges)))
        del_idx = [rng.randint(0, len(edges) - 1) for _ in range(m)]
        labels, broken, work = build_and_delete(adj, edges, del_idx)
        full_lab, _, _ = full_components(adj, broken)
        uf = union_find_components(adj, broken)
        if labels != full_lab:
            mismatches_full += 1
        if uf != full_lab:
            mismatches_uf += 1
        if work > 0:
            worst_ratio = max(worst_ratio, work / (200.0 * max(1, m)))
        # time one representative trial
        if t == 0:
            def do_local():
                build_and_delete(adj, edges, del_idx)

            def do_full():
                full_components(adj, frozenset(min(edges[i]) for i in del_idx))

            local_ms = bench(do_local, repeats=7, warmup=1)["p50_ms"]
            full_ms = bench(do_full, repeats=7, warmup=1)["p50_ms"]
        trial_details.append({"trial": t, "edges": len(edges), "removed": m,
                              "components": len(set(labels)), "local_work": work})

    # chain split
    n = 2048
    adj, edges = chain_graph(n)
    labels, broken, work = build_and_delete(adj, edges, [1023])
    comps = len(set(labels))
    size_a = sum(1 for x in labels if x == labels[0])
    size_b = n - size_a
    full_lab, _, full_work = full_components(adj, broken)
    chain_match = labels == full_lab and union_find_components(adj, broken) == full_lab

    return {
        "random_trials": len(trial_details),
        "mismatch_vs_full": mismatches_full,
        "mismatch_vs_union_find": mismatches_uf,
        "local_ms_p50_trial0": local_ms, "full_ms_p50_trial0": full_ms,
        "worst_local_work_ratio_per_removal_observed": worst_ratio,
        "chain": {"components": comps, "size_a": size_a, "size_b": size_b,
                  "local_examined": work, "full_examined": full_work,
                  "labels_match_full": chain_match,
                  "worst_case_note": "local BFS is O(component_size); no O(1) claim"},
        "trials": trial_details[:5],
    }
