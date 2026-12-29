#!/usr/bin/env python3
"""Restore small machine-evidence files (.ndjson/.log) excluded by the first
filter pass, so research package self-tests (sha256 verification) can run.
Uses the same exceptions as build_mirror.file_ok. Appends PROVENANCE rows."""
import csv
import hashlib
import subprocess
from pathlib import Path

PROJEKT = Path(r"C:\Users\Hasee\Desktop\projekt")
MIRROR = PROJEKT / "CLOUD-LAB-MIRROR"
RESULTS = PROJEKT / "CLOUD-LAB-SYNC-1" / "results"
REPOS = {"Game": PROJEKT / "Game", "SangiusPhysicsFramework": PROJEKT / "SangiusPhysicsFramework",
         "SangiusAdaptiveRuntime": PROJEKT / "SangiusAdaptiveRuntime"}
R3A_WT = PROJEKT / "Game-R3A"
SUP_MAP = {
    "Game/docs/R&D/AM-PHYSICS-ATLAS-1": "project/Documentation/R&D/AM-PHYSICS-ATLAS-1",
}


def new_ok(name, size):
    ext = Path(name).suffix.lower()
    norm = name.replace("\\", "/")
    # strip "Repo:ref:" prefix for path-pattern checks
    if norm.count(":") >= 2 and not norm.startswith("C:"):
        norm = norm.split(":", 2)[2]
    if ext == ".json" and "/Data/Reference/" in "/" + norm:
        return size <= 5_000_000
    if ext == ".ndjson":
        return size <= 1_000_000
    if ext == ".log":
        return size <= 1_000_000 and any(s in "/" + norm for s in ("/evidence/", "/raw/", "/results/", "/Evidence/"))
    return False


def refnorm(ref):
    if "@" in ref:
        return ref.split("@")[-1][:12]
    return ref[:12]


def main():
    prov_path = MIRROR / "manifests/PROVENANCE.csv"
    rows = list(csv.DictReader(prov_path.open(encoding="utf-8")))
    parent_map = {}
    for r in rows:
        key = (r["source_repo"], refnorm(r["source_ref"]), str(Path(r["source_path"]).parent).replace("\\", "/"))
        parent_map[key] = str(Path(r["mirror_path"]).parent).replace("\\", "/")

    skipped = list(csv.DictReader((RESULTS / "build-skipped.csv").open(encoding="utf-8")))
    restored, unmatched = [], []
    new_rows = []
    for s in skipped:
        if s["reason"] != "filtered":
            continue
        path, size = s["path"], int(s["bytes"])
        if not new_ok(path, size):
            continue
        if path.startswith(str(R3A_WT)):
            rel = str(Path(path).relative_to(R3A_WT)).replace("\\", "/")
            target = None
            for src, dst in SUP_MAP.items():
                if rel.startswith(src + "/"):
                    target = dst + "/" + rel[len(src) + 1:]
                    break
            if not target:
                unmatched.append(path)
                continue
            data = Path(path).read_bytes()
            repo, ref, orig = "Game-R3A", "WORKING_TREE_UNCOMMITTED@2026-12-29", rel
        else:
            parts = path.split(":", 2)
            if len(parts) != 3 or parts[0] not in REPOS:
                unmatched.append(path)
                continue
            repo_name, ref, orig = parts
            key = (repo_name, refnorm(ref), str(Path(orig).parent).replace("\\", "/"))
            mdir = parent_map.get(key)
            if not mdir:
                # fallback: map via research package catalog (build-report.json)
                import json
                br = json.loads((RESULTS / "build-report.json").read_text(encoding="utf-8"))
                norm_orig = orig.replace("\\", "/")
                for rp in br["research_pkgs"]:
                    sp = rp["source_path"].replace("\\", "/")
                    if norm_orig.startswith(sp + "/"):
                        mp = f"research/{rp['category']}/{rp['package']}"
                        mdir = mp + "/" + str(Path(norm_orig[len(sp) + 1:]).parent).replace("\\", "/")
                        mdir = mdir.rstrip("/.")
                        break
            if not mdir:
                unmatched.append(path)
                continue
            target = mdir + "/" + Path(orig).name
            p = subprocess.run(["git", "-C", str(REPOS[repo_name]), "show", f"{ref}:{orig}"],
                               capture_output=True)
            if p.returncode != 0:
                unmatched.append(path)
                continue
            data = p.stdout
            repo = repo_name
        dest = MIRROR / target
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)
        new_rows.append({"mirror_path": target, "source_repo": repo, "source_ref": ref,
                         "source_path": orig, "sha256": hashlib.sha256(data).hexdigest(),
                         "bytes": len(data)})
        restored.append(target)

    with prov_path.open("a", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=["mirror_path", "source_repo", "source_ref", "source_path", "sha256", "bytes"])
        w.writerows(new_rows)
    print(f"restored: {len(restored)} files, {sum(r['bytes'] for r in new_rows)/1e6:.2f} MB")
    for t in restored:
        print("  +", t)
    if unmatched:
        print(f"unmatched (review): {len(unmatched)}")
        for u in unmatched[:15]:
            print("  ?", u)


if __name__ == "__main__":
    main()
