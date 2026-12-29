#!/usr/bin/env python3
"""Reproduce working-tree bytes for research packages whose manifest.json pins
file sha256. Raw git blobs are LF; some files were CRLF in the owner's working
tree at manifest time. Convert per-file ONLY when the CRLF form matches the
recorded hash (evidence-driven, no blind conversion). Update PROVENANCE.csv.
Files matching neither form (mixed endings, e.g. common.hpp) are left as-is and
reported — consistent with project policy 'byte reproducibility from Git not
accepted' (CENTRAL-FINAL-RD-INTEGRATION-1)."""
import csv
import hashlib
import json
from pathlib import Path

MIRROR = Path(r"C:\Users\Hasee\Desktop\projekt\CLOUD-LAB-MIRROR")
RESEARCH = MIRROR / "research"


def sha(b):
    return hashlib.sha256(b).hexdigest()


def to_crlf(b):
    return b.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")


def main():
    converted, matched, mismatched, missing = [], [], [], []
    prov_path = MIRROR / "manifests/PROVENANCE.csv"
    prov = {r["mirror_path"]: r for r in csv.DictReader(prov_path.open(encoding="utf-8"))}
    for man_path in sorted(RESEARCH.rglob("manifest.json")):
        pkg = man_path.parent
        try:
            man = json.loads(man_path.read_text(encoding="utf-8"))
        except Exception:
            continue
        entries = man.get("files")
        if not isinstance(entries, list):
            continue
        for ent in entries:
            if not isinstance(ent, dict) or "path" not in ent or "sha256" not in ent:
                continue
            rel = ent["path"]
            p = pkg / rel
            mrel = p.relative_to(MIRROR).as_posix()
            if not p.exists():
                missing.append(mrel)
                continue
            raw = p.read_bytes()
            if sha(raw) == ent["sha256"]:
                matched.append(mrel)
                continue
            crlf = to_crlf(raw)
            if sha(crlf) == ent["sha256"]:
                p.write_bytes(crlf)
                converted.append(mrel)
                if mrel in prov:
                    prov[mrel]["sha256"] = sha(crlf)
                    prov[mrel]["bytes"] = str(len(crlf))
            else:
                mismatched.append(mrel)
    with prov_path.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=["mirror_path", "source_repo", "source_ref", "source_path", "sha256", "bytes"])
        w.writeheader()
        for k in sorted(prov):
            w.writerow(prov[k])
    print(f"matched={len(matched)} converted_to_crlf={len(converted)} "
          f"mismatched(mixed/other)={len(mismatched)} missing(excluded binaries)={len(missing)}")
    for m in mismatched:
        print("  MISMATCH", m)
    for m in missing[:10]:
        print("  MISSING", m)
    json.dump({"converted": converted, "mismatched": mismatched, "missing": missing},
              open(MIRROR / "tools/validation/results/normalize-research.json", "w", encoding="utf-8"),
              ensure_ascii=False, indent=1)


if __name__ == "__main__":
    main()
