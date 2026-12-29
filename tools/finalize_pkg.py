#!/usr/bin/env python3
import hashlib
import json
from datetime import datetime, timezone
from pathlib import Path

PKG = Path(r"C:\Users\Hasee\Desktop\projekt\Game-CSVRD1\Game\docs\TERRALAB-CROSS-SYSTEM-VALIDATION-RD-1")


def sha(p):
    h = hashlib.sha256()
    with p.open("rb") as f:
        for c in iter(lambda: f.read(1 << 20), b""):
            h.update(c)
    return h.hexdigest()


files = sorted(p for p in PKG.rglob("*") if p.is_file() and p.suffix != ".exe")
rows = []
for p in files:
    rel = p.relative_to(PKG).as_posix()
    if rel in ("SHA256SUMS", "MANIFEST.json"):
        continue
    rows.append(f"{sha(p)}  {rel}")
(PKG / "SHA256SUMS").write_text("\n".join(rows) + "\n", encoding="utf-8")
exp = json.loads((PKG / "RESULTS/experiments.json").read_text(encoding="utf-8"))
ms = json.loads((PKG / "RESULTS/matrix-summary.json").read_text(encoding="utf-8"))
man = {
    "package": "TERRALAB-CROSS-SYSTEM-VALIDATION-RD-1",
    "generated_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    "production_commit": "09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6",
    "cloud_lab_commit": "4a08187aba495364349edd74880856642bd64a55",
    "worktree": "Game-CSVRD1", "branch": "terralab/cross-system-validation-rd-1",
    "files": len(files), "bytes": sum(p.stat().st_size for p in files),
    "matrix": ms,
    "experiments": {e["experiment"]: e["status"] for e in exp["base"]["experiments"]},
    "E10": exp["E10"]["status"], "mutations_caught": f"{exp['mutation_caught']}/{exp['mutation_total']}",
    "defects": 9,
    "ue_runtime_rerun": "NOT_RUN (verified via primary artifacts; compact worktree, DeepSeek active)",
    "gpu_verified": False,
    "production_modified": False,
}
(PKG / "MANIFEST.json").write_text(json.dumps(man, ensure_ascii=False, indent=1), encoding="utf-8")
print(f"package: {len(files)} files, {man['bytes']/1e6:.2f} MB; SHA256SUMS {len(rows)} entries")
print(json.dumps(man["experiments"], ensure_ascii=False))
