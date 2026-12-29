"""Mutation/fault switches for negative tests. Baseline has WORLDSIM_FAULT unset."""
from __future__ import annotations

import os

FAULT_ENV = "WORLDSIM_FAULT"


def current_fault() -> str | None:
    v = os.environ.get(FAULT_ENV)
    return v or None


def is_fault(name: str) -> bool:
    return current_fault() == name
