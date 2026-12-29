"""2D sparse active-chunk vs full archived diffusion."""

from __future__ import annotations

from dataclasses import dataclass, field


@dataclass
class DiffusionGrid:
    nx: int
    ny: int
    ambient: float = 300.0
    coeff: float = 0.1
    temps: list[float] | None = None
    _edges: list[tuple[int, int]] = field(init=False, repr=False, default_factory=list)
    _adj: list[list[int]] = field(init=False, repr=False, default_factory=list)

    def __post_init__(self) -> None:
        if self.temps is None:
            self.temps = [self.ambient] * (self.nx * self.ny)
        edges: list[tuple[int, int]] = []
        nx, ny = self.nx, self.ny
        for y in range(ny):
            row = y * nx
            for x in range(nx - 1):
                edges.append((row + x, row + x + 1))
        for y in range(ny - 1):
            row = y * nx
            for x in range(nx):
                edges.append((row + x, row + x + nx))
        self._edges = edges
        adj: list[list[int]] = [[] for _ in range(nx * ny)]
        for eid, (a, b) in enumerate(edges):
            adj[a].append(eid)
            adj[b].append(eid)
        self._adj = adj

    def step_full(self) -> int:
        old = self.temps
        delta = [0.0] * len(old)
        r = self.coeff
        edges = self._edges
        for a, b in edges:
            q = r * (old[a] - old[b])
            delta[a] -= q
            delta[b] += q
        self.temps = [old[i] + delta[i] for i in range(len(old))]
        return len(edges)

    def chunk_of(self, idx: int, chunk: int) -> tuple[int, int]:
        x = idx % self.nx
        y = idx // self.nx
        return (x // chunk, y // chunk)

    def _active_nodes(self) -> list[int]:
        amb = self.ambient
        return [i for i, t in enumerate(self.temps) if t != amb]

    def active_chunks(self, chunk: int) -> set[tuple[int, int]]:
        active: set[tuple[int, int]] = set()
        nx = self.nx
        for idx in self._active_nodes():
            active.add((idx % nx // chunk, idx // nx // chunk))
        return active

    def step_active(self, chunk: int, drop_boundary_mutation: bool = False) -> tuple[int, int]:
        """Returns (edges_evaluated, active_chunk_count)."""
        old = self.temps
        active_nodes = self._active_nodes()
        if not active_nodes:
            return 0, 0
        nx = self.nx
        active_chunks = {(idx % nx // chunk, idx // nx // chunk) for idx in active_nodes}
        use_edges: set[int] = set()
        if drop_boundary_mutation:
            for idx in active_nodes:
                for eid in self._adj[idx]:
                    a, b = self._edges[eid]
                    ca = (a % nx // chunk, a // nx // chunk)
                    cb = (b % nx // chunk, b // nx // chunk)
                    if ca in active_chunks and cb in active_chunks:
                        use_edges.add(eid)
        else:
            for idx in active_nodes:
                use_edges.update(self._adj[idx])
        delta = [0.0] * len(old)
        r = self.coeff
        edges = self._edges
        for eid in use_edges:
            a, b = edges[eid]
            q = r * (old[a] - old[b])
            delta[a] -= q
            delta[b] += q
        self.temps = [old[i] + delta[i] for i in range(len(old))]
        return len(use_edges), len(active_chunks)

    def run_full(self, steps: int) -> int:
        total = 0
        for _ in range(steps):
            total += self.step_full()
        return total

    def run_active(self, steps: int, chunk: int, drop_boundary_mutation: bool = False) -> tuple[int, float]:
        if drop_boundary_mutation:
            total_edges = 0
            frac_sum = 0.0
            total_chunks = ((self.nx + chunk - 1) // chunk) * ((self.ny + chunk - 1) // chunk)
            for _ in range(steps):
                e, active = self.step_active(chunk, drop_boundary_mutation=True)
                total_edges += e
                frac_sum += active / total_chunks if total_chunks else 0.0
            return total_edges, frac_sum / max(steps, 1)
        return self._run_active_incremental(steps, chunk)

    def _run_active_incremental(self, steps: int, chunk: int) -> tuple[int, float]:
        amb = self.ambient
        nx = self.nx
        edges = self._edges
        adj = self._adj
        r = self.coeff
        active: set[int] = {i for i, t in enumerate(self.temps) if t != amb}
        total_chunks = ((self.nx + chunk - 1) // chunk) * ((self.ny + chunk - 1) // chunk)
        total_edges = 0
        frac_sum = 0.0
        for _ in range(steps):
            if not active:
                break
            delta: dict[int, float] = {}
            evaluated = 0
            for i in sorted(active):
                for eid in adj[i]:
                    a, b = edges[eid]
                    if i == b and a in active:
                        continue
                    evaluated += 1
                    q = r * (self.temps[a] - self.temps[b])
                    delta[a] = delta.get(a, 0.0) - q
                    delta[b] = delta.get(b, 0.0) + q
            for idx, dv in delta.items():
                v = self.temps[idx] + dv
                self.temps[idx] = v
                if v != amb:
                    active.add(idx)
                else:
                    active.discard(idx)
            chunks = {(idx % nx // chunk, idx // nx // chunk) for idx in active}
            total_edges += evaluated
            frac_sum += len(chunks) / total_chunks if total_chunks else 0.0
        return total_edges, frac_sum / max(steps, 1)


def hot_grid(nx: int, ny: int, chunk: int, hot_delta: float = 100.0, ambient: float = 300.0, coeff: float = 0.1) -> DiffusionGrid:
    g = DiffusionGrid(nx=nx, ny=ny, ambient=ambient, coeff=coeff)
    cx0 = nx // 2 - 2
    cy0 = ny // 2 - 2
    for y in range(cy0, cy0 + 4):
        for x in range(cx0, cx0 + 4):
            if 0 <= x < nx and 0 <= y < ny:
                g.temps[y * nx + x] = ambient + hot_delta
    return g
