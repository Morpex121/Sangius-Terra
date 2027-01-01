"""Read-only integrity and status check. Python 3.9+. No game or archive code is run."""
import csv
import hashlib
from pathlib import Path, PurePosixPath
import sys
import zipfile
from collections import Counter

ROOT = Path(__file__).resolve().parent

def require(test, reason):
    if not test:
        raise ValueError(reason)

def read_table(path, delimiter):
    with (ROOT / path).open(encoding="utf-8-sig", newline="") as file:
        return list(csv.DictReader(file, delimiter=delimiter, strict=True))

def run():
    stage = sys.argv[1] if len(sys.argv) > 1 else ""
    require(len(sys.argv) <= 2 and (not stage or stage in [f"{i:02}" for i in range(11)]),
            "Use check.py or check.py NN (00 to 10)")
    entries = set()
    for line in (ROOT / "SHA256SUMS").read_text(encoding="utf-8").splitlines():
        expected, name = line.split("  ", 1)
        rel = PurePosixPath(name)
        file = ROOT / rel
        require(not rel.is_absolute() and ".." not in rel.parts and ":" not in name
                and chr(92) not in name and not file.is_symlink() and file.is_file()
                and file.resolve().is_relative_to(ROOT) and name not in entries, name)
        sha = hashlib.sha256()
        with file.open("rb") as stream:
            for chunk in iter(lambda: stream.read(1024 * 512), b""):
                sha.update(chunk)
        require(sha.hexdigest() == expected, "Modified file " + name)
        entries.add(name)
    for n in range(11):
        require(f"TASKS/{n:02}.txt" in entries, f"Missing task {n}")
    with zipfile.ZipFile(ROOT / "REF/ORIGINAL/TERRALAB-OPUS-HAIKU-INTEGRATION-HANDOFF-2027-01-01.zip") as data:
        require(data.testzip() is None, "Original archive CRC failure")
    expected = {tuple(line.split(chr(9))) for line in (ROOT / "ROUTES.tsv").read_text(encoding="utf-8").splitlines()}
    systems = read_table("REF/AUDIT/COVERAGE-61.csv", ",")
    risks = read_table("REF/AUDIT/FINDINGS.csv", ",")
    require(len(systems) == 61 and len(risks) == 20 and len(expected) == 81, "Source rows")
    require(sum(r["historical_ue_gap"] == "1" for r in systems) == 11, "Historical gaps")
    for kind, source in [("system", systems), ("risk", risks)]:
        require({i for s,k,i in expected if k == kind} == {r["id"] for r in source}, kind)
    rows = read_table("WORK/STATE.tsv", chr(9))
    require((ROOT / "WORK/HANDOFF.md").stat().st_size > 0, "Empty HANDOFF")
    require(len(rows) == len(expected) and {(r["stage"],r["kind"],r["id"]) for r in rows} == expected,
            "Missing, duplicate or reassigned rows in WORK/STATE.tsv")
    for r in rows:
        ident = r["id"]
        require(None not in r and None not in r.values(), "Column count " + ident)
        require(r["code"] in "TODO PRESENT WIRED PARTIAL OBSERVER OFF BLOCKED NA".split(), "code " + ident)
        values = [r[k] for k in ("CPU","UE","GPU")]
        require(set(values) <= {"NOT_RUN","PASS","FAIL","BLOCKED","NA"}, "status " + ident)
        if r["code"] in ("PRESENT","WIRED","OBSERVER"):
            require(r["path_symbol"].strip(), "Missing project call site " + ident)
        if "PASS" in values or "FAIL" in values:
            require(r["evidence"].strip(), "Missing test evidence " + ident)
        if r["code"] in ("NA","BLOCKED","PARTIAL","OFF") or "BLOCKED" in values or "FAIL" in values:
            require(r["next"].strip(), "Missing reason or action " + ident)
    print("Integrity OK,", len(entries), "fixed files. 61 systems, 11 historical gaps, 20 findings.")
    print("Mutable WORK is checked only for structure. This is not a game test.")
    chosen = [r for r in rows if not stage or r["stage"] == stage]
    for key in ("code","CPU","UE","GPU"):
        print(key, dict(Counter(r[key] for r in chosen)))
    if stage:
        print((ROOT / "TASKS" / (stage+".txt")).read_text(encoding="utf-8"))
        for r in chosen:
            print(r["id"], r["code"], r["UE"], r["next"])

if __name__ == "__main__":
    try:
        if hasattr(sys.stdout, "reconfigure"):
            sys.stdout.reconfigure(errors="backslashreplace")
        run()
    except (OSError, ValueError, csv.Error, KeyError, zipfile.BadZipFile) as exc:
        sys.exit("CHECK FAILED " + str(exc))
