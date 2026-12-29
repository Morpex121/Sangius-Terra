"""Sangius Adaptive Runtime (SAR) Python access layer.

Python is intentionally OUTSIDE Core: it provides CLI/MCP, independent oracle checks,
knowledge access and safe subprocess wrappers around the compiled C++ Core binary.
"""
from __future__ import annotations

SAR_VERSION = "0.1.0"
GATE = "SAR-BOOTSTRAP / SAR-CORE-1 / SAR-MCP-1"
