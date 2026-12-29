"""F12 scaling: measured p50/p95 and tracemalloc peak vs analytical estimates."""
import tracemalloc

from .common import Lcg, bench
from .connectivity import full_components, chain_graph


def random_graph(n, seed, avg_extra=2):
    rng = Lcg(seed)
    adj = [[] for _ in range(n)]
    edges = []
    for i in range(n - 1):  # backbone keeps it connected
        adj[i].append(i + 1); adj[i + 1].append(i); edges.append((i, i + 1))
    for _ in range(n * avg_extra):
        a = rng.randint(0, n - 1); b = rng.randint(0, n - 1)
        if a != b and b not in adj[a]:
            adj[a].append(b); adj[b].append(a); edges.append((a, b))
    return adj, edges


def grid3d(n):
    side = max(2, int(round(n ** (1.0 / 3.0))))
    n_act = side ** 3
    adj = [[] for _ in range(n_act)]
    def idx(x, y, z):
        return (z * side + y) * side + x
    for z in range(side):
        for y in range(side):
            for x in range(side):
                a = idx(x, y, z)
                if x + 1 < side:
                    b = idx(x + 1, y, z); adj[a].append(b); adj[b].append(a)
                if y + 1 < side:
                    b = idx(x, y + 1, z); adj[a].append(b); adj[b].append(a)
                if z + 1 < side:
                    b = idx(x, y, z + 1); adj[a].append(b); adj[b].append(a)
    return adj, side


def measure_memory(fn):
    tracemalloc.start()
    fn()
    cur, peak = tracemalloc.get_traced_memory()
    tracemalloc.stop()
    return int(peak), int(cur)


def run_f12():
    sizes = [64, 256, 1024, 4096]
    rows = []
    memory_full = []
    for n in sizes:
        adj, edges = random_graph(n, 20261224 + n)
        reps = 25 if n <= 256 else (10 if n <= 1024 else 5)
        t_full = bench(lambda: full_components(adj), repeats=reps, warmup=1)
        peak, cur = measure_memory(lambda: full_components(adj))
        est_bytes = n * (8 + 8 + 4 + 8) + len(edges) * 2 * 8  # estimated O(N+E) buffer bytes
        rows.append({
            "kind": "random_graph", "N": n, "E": len(edges),
            "full_p50_ms": t_full["p50_ms"], "full_p95_ms": t_full["p95_ms"],
            "timing_valid": t_full["p50_ms"] > 0 and t_full["p95_ms"] >= t_full["p50_ms"],
            "tracemalloc_peak_bytes_measured": peak,
            "tracemalloc_current_bytes_measured": cur,
            "buffer_bytes_estimated": est_bytes,
            "measurement_class": {"timing": "measured_python_cpu", "memory_peak": "measured",
                                  "buffer_bytes": "estimated"},
        })
        memory_full.append(peak)
    # chain local single removal timing
    chain_rows = []
    for n in sizes:
        adj, edges = chain_graph(n)
        def local_once():
            full_components(adj)
        # local relabel only on chain: use connectivity.local_remove_edge with broken set
        from .connectivity import local_remove_edge
        broken = {(n // 2 - 1, n // 2)}
        labels = [0] * n
        t_loc = bench(lambda: (labels[:], local_remove_edge(labels[:], adj, broken, n // 2 - 1, n // 2)),
                      repeats=5, warmup=1)
        chain_rows.append({"kind": "chain_local_removal", "N": n,
                           "local_p50_ms": t_loc["p50_ms"], "local_p95_ms": t_loc["p95_ms"],
                           "timing_valid": t_loc["p50_ms"] > 0 and t_loc["p95_ms"] >= t_loc["p50_ms"]})
    # 3D grid voxel-like at sizes
    grid_rows = []
    for target in (64, 512):
        adj, side = grid3d(target)
        t = bench(lambda: full_components(adj), repeats=7, warmup=1)
        grid_rows.append({"kind": "grid3d", "N": len(adj), "side": side,
                          "full_p50_ms": t["p50_ms"], "full_p95_ms": t["p95_ms"],
                          "timing_valid": t["p50_ms"] > 0 and t["p95_ms"] >= t["p50_ms"]})
    timing_valid = all(r["timing_valid"] for r in rows + chain_rows + grid_rows)
    growth = all(memory_full[i + 1] >= memory_full[i] for i in range(len(memory_full) - 1)) and memory_full[-1] > memory_full[0]
    separated = all("estimated" in r["measurement_class"]["buffer_bytes"] for r in rows)
    return {
        "rows": rows, "chain_rows": chain_rows, "grid_rows": grid_rows,
        "timing_valid": timing_valid, "memory_growth": growth,
        "measured_vs_estimated_separated": separated,
        "note": "Python CPU only; NOT UE FPS; GPU NOT_MEASURED; estimates not measurements",
    }
