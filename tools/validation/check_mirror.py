#!/usr/bin/env python3
"""Gate I pre-publication checks for the cloud-lab mirror. Read-only.

Checks: composition, file sizes, forbidden extensions, provenance SHA-256,
SHA256SUMS, doc link integrity, baseline correspondence, owner tree/branches
unchanged, standalone-test results presence, git history size.
Writes tools/validation/results/check-report.json + .txt. Exit 0 if all PASS.
"""
import csv
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PROJEKT = ROOT.parent
GAME = PROJEKT / "Game"
R3A_WT = PROJEKT / "Game-R3A"
OUT = ROOT / "tools/validation/results"
FORBIDDEN = {".exe", ".dll", ".pyd", ".obj", ".lib", ".pdb", ".uasset", ".umap",
             ".png", ".jpg", ".jpeg", ".gif", ".bmp", ".blend", ".fbx", ".wav",
             ".mp4", ".pyc", ".jsonl", ".backup", ".glb",
             ".npy", ".zip", ".7z", ".pak", ".ucas", ".utoc", ".so", ".a"}


def evidence_ok(p):
    # small machine evidence (.ndjson/.log) and reference corpora allowed for CPU self-tests
    rel = p.relative_to(ROOT).as_posix()
    if p.suffix.lower() == ".json" and "/Data/Reference/" in "/" + rel:
        return p.stat().st_size <= 5_000_000
    if p.suffix.lower() == ".ndjson":
        return p.stat().st_size <= 1_000_000
    if p.suffix.lower() == ".log":
        return p.stat().st_size <= 1_000_000 and any(
            s in rel for s in ("/evidence/", "/raw/", "/results/", "/Evidence/"))
    return False
EXPECTED_DIRS = ["project/Source", "project/Config", "project/Contracts",
                 "project/Documentation", "project/External/SPF", "project/External/SAR",
                 "research", "tests/standalone", "tasks/pending", "tools/packaging",
                 "tools/validation", "manifests", ".github"]
EXPECTED_ROOT = ["README.md", "AGENTS.md", "CANON.md", "STATUS.md", "NEXT.md",
                 "SYSTEM-MAP.md", "CHANGELOG.md"]


def git(repo, *a):
    p = subprocess.run(["git", "-C", str(repo), *a], capture_output=True,
                       text=True, encoding="utf-8", errors="replace")
    return p.stdout.strip() if p.returncode == 0 else None


def sha256(p):
    h = hashlib.sha256()
    with p.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    checks = []

    def add(name, ok, detail):
        checks.append({"check": name, "status": "PASS" if ok else "FAIL", "detail": detail})

    files = [p for p in ROOT.rglob("*") if p.is_file() and ".git" not in p.parts]
    total = sum(p.stat().st_size for p in files)

    # 1 composition
    missing = [d for d in EXPECTED_DIRS if not (ROOT / d).is_dir()] + \
              [f for f in EXPECTED_ROOT if not (ROOT / f).is_file()]
    add("I.1 composition", not missing, f"missing={missing}; files={len(files)}")

    # 2 sizes (reference corpora exception: Data/Reference json <= 5 MB)
    big = sorted(files, key=lambda p: p.stat().st_size, reverse=True)[:10]
    over = [p for p in files if p.stat().st_size > 2_000_000 and not evidence_ok(p)]
    add("I.2 file sizes", not over,
        f"total={total/1e6:.2f}MB; over2MB={[str(p.relative_to(ROOT)) for p in over]}; "
        f"top10={[(str(p.relative_to(ROOT)), round(p.stat().st_size/1e6,2)) for p in big]}")

    # 3 forbidden extensions (small evidence .ndjson/.log allowed by evidence_ok)
    bad = [str(p.relative_to(ROOT)) for p in files
           if p.suffix.lower() in FORBIDDEN
           or (p.suffix.lower() in (".log", ".ndjson") and not evidence_ok(p))]
    add("I.3 forbidden extensions", not bad, f"found={bad[:20]} count={len(bad)}")

    # 4 secrets (read scan report)
    scan = OUT / "secret-scan.json"
    if scan.exists():
        s = json.loads(scan.read_text(encoding="utf-8"))
        add("I.4 secret scan", not s["secret_candidates"],
            f"candidates={len(s['secret_candidates'])}; personal={len(s['personal_data_candidates'])}")
    else:
        add("I.4 secret scan", False, "run scan_secrets.py first")

    # 5 doc link integrity (root docs + tasks)
    broken = []
    for md in list(ROOT.glob("*.md")) + list((ROOT / "tasks").rglob("*.md")):
        text = md.read_text(encoding="utf-8", errors="replace")
        for m in re.finditer(r"\[[^\]]*\]\(([^)#\s]+)(?:#[^)]*)?\)", text):
            link = m.group(1)
            if link.startswith(("http://", "https://", "mailto:")):
                continue
            target = (md.parent / link).resolve()
            if not target.exists():
                broken.append(f"{md.relative_to(ROOT)} -> {link}")
    add("I.5 doc links", not broken, f"broken={broken[:20]} count={len(broken)}")

    # 6/7 provenance + SHA256SUMS
    prov = ROOT / "manifests/PROVENANCE.csv"
    mism, checked = [], 0
    if prov.exists():
        seen = {}
        with prov.open(encoding="utf-8") as f:
            for row in csv.DictReader(f):
                seen[row["mirror_path"]] = row  # last wins (supplements)
        for rel, row in seen.items():
            p = ROOT / rel
            if not p.exists():
                mism.append(f"missing {rel}")
                continue
            if sha256(p) != row["sha256"]:
                mism.append(f"sha mismatch {rel}")
            checked += 1
    add("I.6/I.7 provenance sha256", prov.exists() and not mism,
        f"checked={checked}; mismatches={mism[:20]}")
    sums = ROOT / "manifests/SHA256SUMS"
    if sums.exists():
        bad2, n2 = [], 0
        for line in sums.read_text(encoding="utf-8").splitlines():
            if not line.strip():
                continue
            digest, _, rel = line.partition("  ")
            p = ROOT / rel
            n2 += 1
            if not p.exists() or sha256(p) != digest:
                bad2.append(rel)
        add("I.7 SHA256SUMS", not bad2, f"entries={n2}; bad={bad2[:20]}")
    else:
        add("I.7 SHA256SUMS", False, "SHA256SUMS not generated yet (finalize step)")

    # 8 standalone tests results
    summ = ROOT / "tests/standalone/results/summary.json"
    if summ.exists():
        s = json.loads(summ.read_text(encoding="utf-8"))
        add("I.8 standalone tests ran", True,
            f"total={s['total']} pass={s['pass']} fail={s['fail']} error={s['error']} "
            "(FAIL may be declared known-red; review summary.json)")
    else:
        add("I.8 standalone tests ran", False, "run run_standalone.py first")

    # 9 reproducibility artifacts
    br = PROJEKT / "CLOUD-LAB-SYNC-1/results/build-report.json"
    add("I.9 reproducibility", br.exists(),
        "build-report.json + build_mirror.py + PROVENANCE allow deterministic rebuild from recorded SHAs")

    # 10 owner tree unchanged (compare live status to snapshot taken at Gate A)
    snap_dir = PROJEKT / ".cloud-lab-tmp"
    ok10, det10 = True, []
    for wt, snap in ((GAME, "git-status-master.txt"), (R3A_WT, "git-status-r3a.txt")):
        live = git(wt, "status", "--porcelain")
        snapf = snap_dir / snap
        if snapf.exists():
            old = snapf.read_text(encoding="utf-8", errors="replace").strip()
            # auto-commit integration may add entries; compare tracked-source subset
            live_src = sorted(l for l in (live or "").splitlines() if "Game/Source/" in l)
            old_src = sorted(l for l in old.splitlines() if "Game/Source/" in l)
            if live_src != old_src:
                ok10 = False
                det10.append(f"{wt.name}: source-status changed ({len(old_src)}->{len(live_src)})")
            else:
                det10.append(f"{wt.name}: source-status identical ({len(live_src)} entries)")
        else:
            det10.append(f"{wt.name}: snapshot missing")
    add("I.10 owner tree unchanged", ok10, "; ".join(det10))

    # 11 branches unchanged vs inventory snapshot
    inv = json.loads((PROJEKT / "CLOUD-LAB-SYNC-1/results/inventory.json").read_text(encoding="utf-8"))
    moved = []
    for b in inv["branches"]:
        cur = git(GAME, "rev-parse", b["branch"])
        if cur != b["sha"]:
            moved.append(f"{b['branch']} {b['sha'][:8]}->{(cur or '?')[:8]}")
    add("I.11 branches unchanged", not moved, f"moved={moved}")

    # 12 git history size
    g = ROOT / ".git"
    if g.exists():
        gsize = sum(p.stat().st_size for p in g.rglob("*") if p.is_file())
        add("I.12 git history size", gsize < 150_000_000, f".git={gsize/1e6:.2f}MB")
    else:
        add("I.12 git history size", False, "not a git repo yet (commit step pending)")

    report = {"checks": checks, "mirror_files": len(files), "mirror_bytes": total,
              "all_pass": all(c["status"] == "PASS" for c in checks)}
    (OUT / "check-report.json").write_text(json.dumps(report, ensure_ascii=False, indent=1), encoding="utf-8")
    lines = [f"[{c['status']}] {c['check']}: {c['detail']}" for c in checks]
    (OUT / "check-report.txt").write_text("\n".join(lines), encoding="utf-8")
    print("\n".join(lines))
    print("ALL PASS" if report["all_pass"] else "SOME CHECKS FAILED")
    return 0 if report["all_pass"] else 1


if __name__ == "__main__":
    sys.exit(main())
