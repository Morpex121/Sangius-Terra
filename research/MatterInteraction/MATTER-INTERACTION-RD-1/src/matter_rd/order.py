"""Update-order sensitivity: archived CVG vs naive in-place cellular sweep."""

from __future__ import annotations

from dataclasses import dataclass

from .common import digest


@dataclass
class ArchivedChain:
    temps: list[float]
    fraction: float = 0.1

    def step(self, order: list[int]) -> None:
        n = len(self.temps)
        deltas = [0.0] * n
        old = self.temps
        for i in order:
            if i < 0 or i >= n:
                raise ValueError("order index")
            if i < n - 1:
                q = self.fraction * (old[i] - old[i + 1])
                # symmetric edge, accumulated then applied
                deltas[i] -= q
                deltas[i + 1] += q
        self.temps = [old[i] + deltas[i] for i in range(n)]

    def run(self, order: list[int], steps: int) -> list[float]:
        for _ in range(steps):
            self.step(order)
        return list(self.temps)


@dataclass
class NaiveInplaceChain:
    temps: list[float]
    fraction: float = 0.1

    def step(self, order: list[int]) -> None:
        n = len(self.temps)
        t = self.temps
        for i in order:
            if i < 0 or i >= n:
                raise ValueError("order index")
            if i < n - 1:
                q = self.fraction * (t[i] - t[i + 1])
                t[i] -= q
                t[i + 1] += q

    def run(self, order: list[int], steps: int) -> list[float]:
        for _ in range(steps):
            self.step(order)
        return list(self.temps)


def initial_temps(n: int, ambient: float = 300.0, hot: tuple[int, ...] = (15, 16), hot_t: float = 400.0) -> list[float]:
    t = [ambient] * n
    for i in hot:
        if 0 <= i < n:
            t[i] = hot_t
    return t


def make_orders(n: int, seeds: tuple[int, ...] = (1, 2, 3, 4, 5)) -> dict[str, list[int]]:
    import random
    orders = {"forward": list(range(n)), "reverse": list(range(n - 1, -1, -1))}
    for seed in seeds:
        rng = random.Random(seed)
        o = list(range(n))
        rng.shuffle(o)
        orders[f"seed_{seed}"] = o
    return orders


def state_hash(values: list[float]) -> str:
    return digest([float(v) for v in values])
