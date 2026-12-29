"""Sangius Physics Framework independent Python access layer (catalog, capabilities, MCP)."""
from .paths import SPF_ROOT, DATA_DIR, EVIDENCE_DIR

SPF_VERSION = "0.1.0"
SPF_API_VERSION = "1.0"
SOURCE_COMMIT = "de595b56cc575e41d6549271fbfd3178204b9417"

__all__ = [
    "SPF_ROOT",
    "DATA_DIR",
    "EVIDENCE_DIR",
    "SPF_VERSION",
    "SPF_API_VERSION",
    "SOURCE_COMMIT",
]
