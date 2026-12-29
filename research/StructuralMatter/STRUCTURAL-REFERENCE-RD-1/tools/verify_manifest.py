"""Independent verifier for manifest.json canonical hashes and completeness."""
from __future__ import annotations

import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "manifest.json"
EXCLUDE_NAMES = {"manifest.json"}
EXCLUDE_DIRS = {"__pycache__"}


def canonical_bytes(path: Path):
    raw = path.read_bytes()
    if b"\x00" in raw:
        return raw, "binary_raw"
    try:
        raw.decode("utf-8")
    except UnicodeDecodeError:
        return raw, "binary_raw"
    text = raw.decode("utf-8")
    return text.replace("\r\n", "\n").replace("\r", "\n").encode("utf-8"), "text_canonical_lf"


def main() -> int:
    if not MANIFEST.exists():
        print("MANIFEST_MISSING")
        return 1
    m = json.loads(MANIFEST.read_text(encoding="utf-8"))
    listed = {e["path"]: e for e in m.get("artifacts", [])}
    errors = []
    checked = 0
    for rel, e in sorted(listed.items()):
        p = ROOT / rel
        if not p.exists():
            errors.append({"path": rel, "error": "MISSING"})
            continue
        canon, kind = canonical_bytes(p)
        sha = hashlib.sha256(canon).hexdigest()
        raw = p.read_bytes()
        if kind != e.get("kind"):
            errors.append({"path": rel, "error": "KIND_MISMATCH", "expected": e.get("kind"), "got": kind})
        if len(canon) != e.get("bytes_canonical") or sha != e.get("sha256_canonical"):
            errors.append({"path": rel, "error": "CANONICAL_MISMATCH", "expected": e.get("sha256_canonical"), "got": sha})
        if len(raw) != e.get("bytes_raw") or hashlib.sha256(raw).hexdigest() != e.get("sha256_raw"):
            errors.append({"path": rel, "error": "RAW_MISMATCH"})
        checked += 1
    # completeness: files present on disk not listed (excluding manifest and caches)
    extra = []
    for p in sorted(ROOT.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(ROOT)
        if any(part in EXCLUDE_DIRS for part in rel.parts):
            continue
        if rel.as_posix() in EXCLUDE_NAMES or p.suffix in {".pyc", ".pyo"}:
            continue
        if rel.as_posix() not in listed:
            extra.append(rel.as_posix())
    for x in extra:
        errors.append({"path": x, "error": "NOT_IN_MANIFEST"})
    out = {"status": "PASS" if not errors else "FAIL", "checked": checked, "listed": len(listed), "extra_files": len(extra), "errors": errors[:50]}
    print(json.dumps(out, indent=2, ensure_ascii=True))
    return 0 if not errors else 1


if __name__ == "__main__":
    raise SystemExit(main())
