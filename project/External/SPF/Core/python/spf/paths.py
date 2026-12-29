from __future__ import annotations

from pathlib import Path

# .../Core/python/spf/paths.py -> SPF_ROOT = parents[3]
SPF_ROOT = Path(__file__).resolve().parents[3]
DATA_DIR = SPF_ROOT / "Data"
EVIDENCE_DIR = SPF_ROOT / "Evidence"
MATERIALS_CSV = DATA_DIR / "Materials" / "materials.csv"
MATERIALS_SCHEMA = DATA_DIR / "Materials" / "schema.json"
KNOWLEDGE_DIR = DATA_DIR / "Knowledge"
GUIDES_DIR = DATA_DIR / "Guides"
CORE_BIN_DIR = SPF_ROOT / "Core" / "bin"
