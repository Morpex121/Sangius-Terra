"""Frozen RD-2 constants and paths (SPEC v1)."""
from __future__ import annotations

import pathlib

HERE = pathlib.Path(__file__).resolve().parent
TOOLS = HERE.parent
PKG = TOOLS.parent
REPO = PKG.parents[2]
RD1_TOOLS = REPO / "Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/tools"
EVIDENCE = PKG / "evidence"

G_CM = 980.0
G_SI = 9.81
RHO0 = 1000.0
GAMMA = 7.0
B_BASELINE = 2000.0
B_CANDIDATE = 45000.0
ALPHA_DEFAULT = 0.05
DX_DEFAULT_CM = 2.0
H_MAX_CM = 32.0  # max test depth 0.32 m
