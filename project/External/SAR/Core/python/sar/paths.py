from __future__ import annotations

from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
DATA = ROOT / "Data"
TRACES = DATA / "Traces"
KNOWLEDGE = DATA / "Knowledge"
GUIDES = DATA / "Guides"
PROFILES = DATA / "Profiles"
EVIDENCE = ROOT / "Evidence"
CORE_BIN = ROOT / "Core" / "bin"
SAR_CORE_EXE = CORE_BIN / ("sar-core.exe" if (CORE_BIN / "sar-core.exe").exists() else "sar-core")
SAR_TESTS_EXE = CORE_BIN / ("sar_tests.exe" if (CORE_BIN / "sar_tests.exe").exists() else "sar_tests")
REPO_ROOT = ROOT


class SarError(Exception):
    """Structured error for CLI/MCP (no raw tracebacks to protocol stdout)."""
    def __init__(self, message: str, code: str = "SAR_ERROR"):
        super().__init__(message)
        self.code = code
