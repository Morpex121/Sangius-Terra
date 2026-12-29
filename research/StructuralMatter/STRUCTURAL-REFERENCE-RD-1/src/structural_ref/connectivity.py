"""Connectivity: full traversal (oracle/baseline) vs local split maintenance (graph + voxels)."""
from __future__ import annotations

from collections import deque
from typing import Dict, List, Optional, Sequence, Tuple

import numpy as np


def components_full(n: int, edges: np.ndarray, active_nodes: Optional[np.ndarray] = None) -> Tuple[np.ndarray, int]:
    """Connected components by union-find over all active nodes/edges (from scratch)."""
    if active_nodes is None:
        active_nodes = np.ones(n, dtype=bool)
    parent = np.arange(n, dtype=int)

    def find(a: int) -> int:
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a

    for u, v in np.asarray(edges, dtype=int):
        if not (active_nodes[u] and active_nodes[v]):
            continue
        ru, rv = find(int(u)), find(int(v))
        if ru != rv:
            if ru < rv:
                parent[rv] = ru
            else:
                parent[ru] = rv
    labels = np.full(n, -1, dtype=int)
    mapping: Dict[int, int] = {}
    for i in range(n):
        if not active_nodes[i]:
            continue
        r = find(i)
        if r not in mapping:
            mapping[r] = len(mapping)
        labels[i] = mapping[r]
    return labels, len(mapping)


def canonical_partition(labels: np.ndarray) -> np.ndarray:
    """Canonical label array: each node labeled by minimum node index in its component (-1 inactive)."""
    lab = np.asarray(labels, dtype=int)
    out = lab.copy()
    for l in np.unique(lab):
        if l < 0:
            continue
        idx = np.nonzero(lab == l)[0]
        out[idx] = int(idx.min())
    return out


class LocalGraphConnectivity:
    """General graph with local edge-removal component maintenance."""

    def __init__(self, n: int, edges: np.ndarray):
        self.n = n
        self.adj: List[set] = [set() for _ in range(n)]
        for u, v in np.asarray(edges, dtype=int):
            if u == v:
                continue
            self.adj[int(u)].add(int(v))
            self.adj[int(v)].add(int(u))
        edges_arr = np.asarray(edges, dtype=int)
        self.comp, self.ncomp = components_full(n, edges_arr)
        self.next_label = int(self.comp.max() + 1) if n and np.any(self.comp >= 0) else 0
        self.local_work_nodes = 0

    def active_nodes(self) -> np.ndarray:
        return np.ones(self.n, dtype=bool)

    def remove_edge(self, u: int, v: int) -> bool:
        """Remove edge; return True if a split occurred. Local two-sided BFS with early meet."""
        u, v = int(u), int(v)
        if v not in self.adj[u]:
            return False
        self.adj[u].discard(v)
        self.adj[v].discard(u)
        cu = self.comp[u]
        if cu != self.comp[v]:
            return False
        # two-sided BFS restricted to cu
        side_u = {u}
        side_v = {v}
        q_u = [u]
        q_v = [v]
        iu = iv = 0
        split = False
        side_exhausted = None
        while True:
            # expand one node from u side
            progressed = False
            while iu < len(q_u):
                x = q_u[iu]; iu += 1; progressed = True
                self.local_work_nodes += 1
                for y in self.adj[x]:
                    if self.comp[y] != cu:
                        continue
                    if y in side_v:
                        return False
                    if y not in side_u:
                        side_u.add(y); q_u.append(y)
                if iu >= len(q_u):
                    side_exhausted = side_u; split = True
                    break
                break
            if split:
                break
            while iv < len(q_v):
                x = q_v[iv]; iv += 1; progressed = True
                self.local_work_nodes += 1
                for y in self.adj[x]:
                    if self.comp[y] != cu:
                        continue
                    if y in side_u:
                        return False
                    if y not in side_v:
                        side_v.add(y); q_v.append(y)
                if iv >= len(q_v):
                    side_exhausted = side_v; split = True
                    break
                break
            if split:
                break
            if not progressed:
                break
        if not split:
            return False
        # relabel exhausted side (valid regardless of size)
        new_label = self.next_label
        self.next_label += 1
        for x in side_exhausted:
            self.comp[x] = new_label
        self.ncomp += 1
        return True


class LocalVoxelConnectivity:
    """3D solid voxel grid (6-neighbor face adjacency) with local removal maintenance."""

    def __init__(self, mask: np.ndarray):
        self.shape = tuple(int(s) for s in mask.shape)
        self.active = np.asarray(mask, dtype=bool).copy()
        self.comp = np.full(self.shape, -1, dtype=int)
        self.ncomp = 0
        self.local_work_nodes = 0
        self._full_init()

    def _full_init(self) -> None:
        labels, ncomp = voxel_full_components(self.active)
        self.comp = labels
        self.ncomp = ncomp
        self.next_label = int(labels.max() + 1) if ncomp > 0 else 0

    def _neighbors(self, x: int, y: int, z: int) -> List[Tuple[int, int, int]]:
        nx, ny, nz = self.shape
        out = []
        for dx, dy, dz in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)):
            xx, yy, zz = x + dx, y + dy, z + dz
            if 0 <= xx < nx and 0 <= yy < ny and 0 <= zz < nz:
                if self.active[xx, yy, zz]:
                    out.append((xx, yy, zz))
        return out

    def remove(self, x: int, y: int, z: int) -> bool:
        """Remove solid voxel; return True if it split its component."""
        if not self.active[x, y, z]:
            return False
        old_label = int(self.comp[x, y, z])
        nbrs = self._neighbors(x, y, z)
        self.active[x, y, z] = False
        self.comp[x, y, z] = -1
        if len(nbrs) <= 1:
            # check whether component vanished
            if len(nbrs) == 0:
                self.ncomp -= 1
            return False
        nbr_set = set(nbrs)
        # BFS from first neighbor; early exit once all old neighbors reached
        start = nbrs[0]
        seen = {start}
        q = [start]
        i = 0
        reached = 1 if start in nbr_set else 0
        while i < len(q):
            cx, cy, cz = q[i]; i += 1
            self.local_work_nodes += 1
            for nb in self._neighbors(cx, cy, cz):
                if self.comp[nb] != old_label:
                    continue
                if nb not in seen:
                    seen.add(nb); q.append(nb)
                    if nb in nbr_set:
                        reached += 1
            if reached == len(nbr_set):
                return False  # all neighbors mutually connected -> no split
        # not all neighbors reached -> split; collect remaining components
        components = [seen]
        remaining_neighbors = [nb for nb in nbrs if nb not in seen]
        assigned = set(seen)
        for nb in remaining_neighbors:
            if nb in assigned:
                continue
            comp_set = {nb}
            qq = [nb]
            j = 0
            assigned.add(nb)
            while j < len(qq):
                cx, cy, cz = qq[j]; j += 1
                self.local_work_nodes += 1
                for n2 in self._neighbors(cx, cy, cz):
                    if self.comp[n2] != old_label or n2 in assigned:
                        continue
                    assigned.add(n2); comp_set.add(n2); qq.append(n2)
            components.append(comp_set)
        # keep largest component on old label; relabel others
        components.sort(key=len, reverse=True)
        for comp_set in components[1:]:
            new_label = self.next_label
            self.next_label += 1
            for (cx, cy, cz) in comp_set:
                self.comp[cx, cy, cz] = new_label
            self.ncomp += 1
        return True

    def canonical(self) -> np.ndarray:
        lab = self.comp.copy()
        # canonical by minimum flat index in component
        out = np.full_like(lab, -1)
        for l in np.unique(lab):
            if l < 0:
                continue
            idx = np.nonzero(lab == l)
            flat = np.ravel_multi_index(idx, self.shape)
            min_idx = int(flat.min())
            out[idx] = min_idx
        return out


def voxel_full_components(mask: np.ndarray) -> Tuple[np.ndarray, int]:
    """Full BFS components over 6-neighbor active voxels."""
    shape = mask.shape
    labels = np.full(shape, -1, dtype=int)
    active = np.asarray(mask, dtype=bool)
    ncomp = 0
    nx, ny, nz = shape
    for x in range(nx):
        for y in range(ny):
            for z in range(nz):
                if not active[x, y, z] or labels[x, y, z] >= 0:
                    continue
                labels[x, y, z] = ncomp
                q = deque([(x, y, z)])
                while q:
                    cx, cy, cz = q.popleft()
                    for dx, dy, dz in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)):
                        xx, yy, zz = cx + dx, cy + dy, cz + dz
                        if 0 <= xx < nx and 0 <= yy < ny and 0 <= zz < nz and active[xx, yy, zz] and labels[xx, yy, zz] < 0:
                            labels[xx, yy, zz] = ncomp
                            q.append((xx, yy, zz))
                ncomp += 1
    return labels, ncomp
