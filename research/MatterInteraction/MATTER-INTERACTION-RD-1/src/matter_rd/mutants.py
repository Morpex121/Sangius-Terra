"""Actual mutant paths proving invariant predicates detect broken behavior."""

from __future__ import annotations

from .gas import GasChain, GasVolume
from .reaction import Reactor


def mutant_negative_mass_accept() -> dict:
    """Mutant bypasses the negative-amount guard and creates negative moles."""
    g = GasChain(["N2"], [GasVolume(1.0, {"N2": 0.05}, 300.0)], 1e-4, mutation="negative_mass_accept")
    h0 = g.state_hash()
    g.inject(0, "N2", -0.10, "mut_neg", g.generation)
    nonnegative = all(v.moles["N2"] >= 0.0 for v in g.volumes)
    return {
        "mutant_path": "GasChain.inject(mutation='negative_mass_accept')",
        "mutant_nonnegative_predicate": nonnegative,
        "state_hash_changed": g.state_hash() != h0,
        "detected": (not nonnegative),
    }


def mutant_stale_event_apply() -> dict:
    """Mutant bypasses generation validation and applies a stale event."""
    r = Reactor({"CH4": 1.0, "O2": 2.0}, generation=2, mutation="stale_event_apply")
    h0 = r.state_hash()
    r.add_heat_direct(10.0, "mut_stale", 1)
    unchanged = r.state_hash() == h0
    return {
        "mutant_path": "Reactor.add_heat_direct(mutation='stale_event_apply', generation=1, current=2)",
        "mutant_state_hash_unchanged_predicate": unchanged,
        "heat_total_J": r.heat_total_J,
        "detected": (not unchanged),
    }
