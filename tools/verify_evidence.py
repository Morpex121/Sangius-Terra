#!/usr/bin/env python3
"""Independent audit of AM-PHYSICS-ATLAS-1 EVIDENCE.csv against production HEAD.

For each evidence code: file exists? excerpt/symbol present? sha256 drift vs
recorded pin? line range plausible? Classification:
  CONFIRMED        - excerpt found, sha matches recorded pin
  CONFIRMED_DRIFT  - excerpt found, file changed since pin (expected for +WT rows)
  SYMBOL_MISSING   - file exists but excerpt/symbol not found
  FILE_MISSING     - path absent at HEAD
Read-only. Output: RESULTS/evidence-audit.csv + summary.
"""
import csv
import hashlib
import json
from collections import Counter
from pathlib import Path

WT = Path(r"C:\Users\Hasee\Desktop\projekt\Game-CSVRD1")
PKG = WT / "Game/docs/TERRALAB-CROSS-SYSTEM-VALIDATION-RD-1"
ATLAS = WT / "Game/docs/R&D/AM-PHYSICS-ATLAS-1"
HEAD = "09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6"


def sha256(p):
    h = hashlib.sha256()
    with p.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    (PKG / "RESULTS").mkdir(parents=True, exist_ok=True)
    rows = list(csv.DictReader((ATLAS / "EVIDENCE.csv").open(encoding="utf-8-sig")))
    out = []
    counts = Counter()
    for r in rows:
        path = r["path"]
        p = WT / path
        rec = {
            "id": r["id"], "path": path, "symbol": r["symbol"],
            "pinned_revision": r["revision"], "pinned_sha256": r["sha256"],
            "claimed_status": r["status"],
        }
        if not p.exists():
            rec.update(verdict="FILE_MISSING", current_sha256="", excerpt_found=False,
                       sha_drift=None, note="path absent at production HEAD")
            counts["FILE_MISSING"] += 1
            out.append(rec)
            continue
        text = p.read_text(encoding="utf-8", errors="replace")
        cur_sha = sha256(p)
        drift = cur_sha != r["sha256"]
        excerpt = (r.get("excerpt") or "").strip()
        symbol = (r.get("symbol") or "").strip()
        found = bool(excerpt and excerpt in text)
        if not found and symbol:
            found = symbol in text
        renamed = False
        if not found and symbol:
            # secondary: core identifier token (handles receiver renames, e.g. D2 MaterialProfile->Body)
            import re as _re
            toks = _re.findall(r"[A-Za-z_][A-Za-z0-9_]{4,}", symbol)
            for t in toks:
                if t in text and t not in ("float", "const", "static", "void", "return"):
                    found = True
                    renamed = True
                    break
        # line-range plausibility
        lines = text.splitlines()
        try:
            start, end = int(r["start"]), int(r["end"])
            range_ok = 1 <= start <= end <= len(lines) + 5
        except (ValueError, KeyError):
            range_ok = None
        if found and renamed:
            verdict = "CONFIRMED_RENAMED"
        elif found and not drift:
            verdict = "CONFIRMED"
        elif found and drift:
            verdict = "CONFIRMED_DRIFT"
        else:
            verdict = "SYMBOL_MISSING"
        counts[verdict] += 1
        rec.update(verdict=verdict, current_sha256=cur_sha, excerpt_found=found,
                   sha_drift=drift, line_range_plausible=range_ok,
                   note=("file changed since pin (expected for +WT rows)" if drift and found
                         else "excerpt/symbol not found at HEAD" if not found else ""))
        out.append(rec)
    with (PKG / "RESULTS/evidence-audit.csv").open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=list(out[0].keys()))
        w.writeheader()
        w.writerows(out)
    summary = {"head": HEAD, "total": len(out), "counts": dict(counts),
               "missing_ids": [r["id"] for r in out if r["verdict"] == "FILE_MISSING"],
               "symbol_missing_ids": [r["id"] for r in out if r["verdict"] == "SYMBOL_MISSING"]}
    (PKG / "RESULTS/evidence-audit-summary.json").write_text(
        json.dumps(summary, ensure_ascii=False, indent=1), encoding="utf-8")
    print(json.dumps(summary, ensure_ascii=False, indent=1))


if __name__ == "__main__":
    main()
