"""Test bootstrap: add prototype and R&D root to sys.path."""
from __future__ import annotations

import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
PROTO = os.path.join(ROOT, "prototype")
for p in (PROTO, ROOT):
    if p not in sys.path:
        sys.path.insert(0, p)
