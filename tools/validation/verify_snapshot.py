"""Verify the current cloud-lab snapshot in a clean checkout. Python stdlib only."""
from pathlib import Path
import collections
import csv
import hashlib
import json
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
META = ROOT / "manifests"


def require(condition, why):
    if not condition:
        raise SystemExit(f"FAIL {why}")


def load(path):
    return json.loads(path.read_bytes())


def check():
    files = set(subprocess.check_output(
        ["git", "ls-files", "-z"], cwd=ROOT).decode().strip("\0").split("\0"))
    manifest = load(META / "MANIFEST.json")
    hashes = {}
    sizes = {}
    for line in (META / "SHA256SUMS").read_text(encoding="utf-8").splitlines():
        digest, rel = line.split("  ", 1)
        require(rel in files and rel not in hashes, rel)
        f = ROOT / rel
        require(f.is_file() and not f.is_symlink(), rel)
        raw = f.read_bytes()
        require(hashlib.sha256(raw).hexdigest() == digest, rel)
        sizes[rel] = len(raw)
        hashes[rel] = digest
    self_files = {"manifests/SHA256SUMS", "manifests/MANIFEST.json", "SHA256SUMS", "MANIFEST.json"}
    require(set(hashes) == files - {"manifests/SHA256SUMS", "SHA256SUMS"}, "checksum coverage")
    for rel in self_files:
        files.remove(rel)
    # Root publication manifest/sums must cover the tree independently too.
    root_sums = (ROOT / "SHA256SUMS").read_text(encoding="utf-8").splitlines()
    root_files = set()
    for line in root_sums:
        digest, rel = line.split("  ", 1)
        f = ROOT / rel
        require(f.is_file() and hashlib.sha256(f.read_bytes()).hexdigest() == digest, "root sum " + rel)
        root_files.add(rel)
    require(root_files == set(hashes) | {"manifests/SHA256SUMS"}, "root checksum coverage")
    require(manifest["files"] == len(files), "file count")
    require(manifest["bytes"] == sum(sizes[x] for x in files), "size")
    counts = collections.Counter()
    for path in files:
        counts[path.split("/")[0]] += sizes[path]
    require(counts == {k:v["bytes"] for k,v in manifest["groups"].items()}, "groups")
    with (META / "PROVENANCE.csv").open(encoding="utf-8-sig", newline="") as f:
        seen = set()
        for row in csv.DictReader(f):
            p = row["mirror_path"]
            require(p not in seen and hashes.get(p) == row["sha256"]
                    and int(row["bytes"]) == sizes[p], "provenance " + p)
            seen.add(p)
    registry = load(META / "INTEGRATION-STATUS.json")
    systems = registry["systems"]
    baseline = load(META / "SOURCE-BASELINE.json")
    evidence = load(META / "CONTROL.json")
    require(baseline["production_commit"] == registry["production_commit"]
            == evidence["production_commit"] == manifest["production_commit"], "baseline")
    for key, row in systems.items():
        require(key == row["id"] and set(row["dependencies"]) <= systems.keys(), key)
        if row["production_path"]:
            path = row["production_path"].replace("Game/Source/", "project/Source/", 1)
            require(path in files, path)
        if row["status"] == "ACTIVE_VERIFIED":
            require(row["last_check"] == "PASS", key)
            test = row["evidence_level"]
            ref = (evidence["world"][test[-1]] if test.startswith("Game.Central.WholeWorld / stage ")
                   else evidence["client"][test[7:]] if test.startswith("client/")
                   else evidence["automation"][test])
            require(ref["status"] == "PASS" and ref["errors"] == 0, key)
    for kind, counts in registry["counts"].items():
        require(collections.Counter(r["status"] for r in systems.values()
                                    if r["kind"] == kind) == counts, kind)
    queue = (ROOT / "tasks/TASK-BACKLOG.md").read_text(encoding="utf-8")
    n = 0
    for d in (ROOT / "tasks/pending").glob("CL-*"):
        require(d.is_dir() and f"pending/{d.name}/TASK.md" in queue, d)
        for doc in ("TASK", "CONTEXT", "CONTRACT", "ACCEPTANCE", "REFERENCES", "LIMITATIONS"):
            require((d / (doc + ".md")).stat().st_size > 0, d)
        require(isinstance(load(d / "REPRODUCER/case.json"), dict), d)
        load(d / "TESTS/expected.json")
        compile((d / "TESTS/check.py").read_bytes(), str(d), "exec")
        n += 1
    require(n == manifest["tasks"], "task count")
    print(f"PASS {len(hashes)} checksums, {len(seen)} provenance rows,"
          f" {len(systems)} records, {n} task fixtures. Candidate solutions NOT_RUN.")


if __name__ == "__main__":
    check()
