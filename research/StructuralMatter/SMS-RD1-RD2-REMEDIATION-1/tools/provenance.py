"""Gate A provenance audit: committed blobs, raw/LF hashes, adversarial verifier."""
from __future__ import annotations
import hashlib
import json
import subprocess
import tempfile
from pathlib import Path

RD1_MAN = "f9d4885e6f6010cd467822e34b68e040c920bd8d"
RD1_CON = "58eee1ced2e8e60ff0644593f9c0469d9caffc50"
RD2_MAN = "cd4ef79000e6faf0c218873d0d374866a318cf06"
RD2_CON = "87a038b01454a0c0fd018088235ed67cfcc5816f"
RD1_REL = "Game/docs/STRUCTURAL-MATTER-RD-1"
RD2_REL = "Game/docs/STRUCTURAL-MATTER-RD-2"


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def is_binary(path: str, b: bytes) -> bool:
    return path.lower().endswith(".png") or (b"\x00" in b)


def lf_norm(b: bytes) -> bytes:
    return b.replace(b"\r\n", b"\n").replace(b"\r", b"\n")


def git_show(repo: Path, rev: str, rel: str) -> bytes:
    p = subprocess.run(["git", "-C", str(repo), "show", f"{rev}:{rel}"],
                       capture_output=True)
    if p.returncode != 0:
        raise FileNotFoundError(f"git show {rev}:{rel}: {p.stderr.decode('utf-8', 'replace')}")
    return p.stdout


def analyze_manifest(repo: Path, man_commit: str, rel_dir: str,
                     orig_worktree: Path | None):
    manifest = json.loads(git_show(repo, man_commit, f"{rel_dir}/manifest.json"))
    rows = []
    counts = {"total": 0, "raw_match_manifest": 0, "lf_match_manifest": 0,
              "worktree_match_manifest": 0, "binary_raw_only": 0,
              "text_total": 0, "raw_blob_equals_lf_norm": 0}
    for a in manifest["artifacts"]:
        path = a["path"]
        blob = git_show(repo, man_commit, f"{rel_dir}/{path}")
        binary = is_binary(path, blob)
        raw_h = sha(blob); lf_b = lf_norm(blob); lf_h = sha(lf_b)
        old = a["sha256"]
        wt_h = None
        if orig_worktree is not None:
            p = orig_worktree / rel_dir / path
            if p.exists():
                wt_h = sha(p.read_bytes())
        row = {"path": path, "binary": binary,
               "bytes_git_blob": len(blob),
               "sha256_git_blob_raw": raw_h,
               "bytes_lf": None if binary else len(lf_b),
               "sha256_lf": None if binary else lf_h,
               "old_manifest_sha256": old,
               "old_manifest_bytes": a["bytes"],
               "old_eq_committed_raw": old == raw_h and a["bytes"] == len(blob),
               "old_eq_lf_norm": (not binary) and old == lf_h and a["bytes"] == len(lf_b),
               "old_eq_original_worktree": (wt_h == old) if wt_h is not None else None,
               "committed_raw_equals_lf_norm": (not binary) and raw_h == lf_h}
        rows.append(row)
        counts["total"] += 1
        counts["raw_match_manifest"] += int(row["old_eq_committed_raw"])
        counts["lf_match_manifest"] += int(row["old_eq_lf_norm"])
        if wt_h is not None:
            counts["worktree_match_manifest"] += int(wt_h == old)
        if binary:
            counts["binary_raw_only"] += 1
        else:
            counts["text_total"] += 1
            counts["raw_blob_equals_lf_norm"] += int(raw_h == lf_h)
    return {"manifest_sha256": sha(git_show(repo, man_commit, f"{rel_dir}/manifest.json")),
            "manifest_final_sha_content": manifest.get("final_sha_content"),
            "counts": counts, "rows": rows}


def verify_dir(base: Path, entries, normalize_text=True):
    """Verify manifest entries against a directory; canonical LF for text, raw binary."""
    out = []
    for e in entries:
        p = base / e["path"]
        binary = e.get("binary", False)
        if not p.exists():
            out.append((e["path"], "MISSING")); continue
        b = p.read_bytes()
        got_raw = sha(b); got_lf = None if binary else sha(lf_norm(b))
        exp_raw = e.get("sha256_git_blob_raw"); exp_lf = e.get("sha256_lf")
        if binary:
            ok = got_raw == exp_raw
            out.append((e["path"], "PASS" if ok else "MISMATCH"))
        else:
            ok = (got_lf == exp_lf) if normalize_text else (got_raw == exp_raw)
            out.append((e["path"], "PASS" if ok else "MISMATCH"))
    return out


def adversarial_checks(entries, sample_text, sample_bin):
    """Clean LF, clean CRLF, one-byte corruption, missing, wrong SHA."""
    results = {}
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        for e in entries:
            p = root / e["path"]
            p.parent.mkdir(parents=True, exist_ok=True)
            # reconstruct from stored canonical bytes not available here; caller passes bytes
            p.write_bytes(e["_canonical_bytes"])
        # clean LF (canonical)
        res_lf = dict(verify_dir(root, entries, normalize_text=True))
        results["clean_LF"] = {k: res_lf[k] for k in (sample_text + [sample_bin])}
        # clean CRLF for text samples (binary untouched)
        for e in entries:
            if not e.get("binary", False) and e["path"] in sample_text:
                b = (root / e["path"]).read_bytes().replace(b"\r\n", b"\n")
                (root / e["path"]).write_bytes(b.replace(b"\n", b"\r\n"))
        res_crlf = dict(verify_dir(root, entries, normalize_text=True))
        results["clean_CRLF_normalized"] = {k: res_crlf[k] for k in sample_text}
        # one-byte corruption of first text sample
        p = root / sample_text[0]
        b = bytearray(p.read_bytes()); b[len(b)//2] ^= 0x01; p.write_bytes(bytes(b))
        res_cor = dict(verify_dir(root, entries, normalize_text=True))
        results["one_byte_corruption"] = {sample_text[0]: res_cor[sample_text[0]]}
        # missing file
        p.unlink()
        res_miss = dict(verify_dir(root, entries, normalize_text=True))
        results["missing_file"] = {sample_text[0]: res_miss[sample_text[0]]}
        # wrong sha entry (restore bytes, alter expected)
        e0 = [e for e in entries if e["path"] == sample_text[0]][0]
        p.write_bytes(e0["_canonical_bytes"])
        bad_entries = [dict(e) for e in entries]
        for e in bad_entries:
            if e["path"] == sample_text[0]:
                e["sha256_lf"] = "0" * 64
        res_wrong = dict(verify_dir(root, bad_entries, normalize_text=True))
        results["wrong_sha"] = {sample_text[0]: ("WRONG_SHA" if res_wrong[sample_text[0]] == "MISMATCH"
                                                 else res_wrong[sample_text[0]])}
        # binary raw only: corrupt binary byte -> MISMATCH
        pb = root / sample_bin
        bb = bytearray(pb.read_bytes()); bb[len(bb)//2] ^= 0x01; pb.write_bytes(bytes(bb))
        res_bin = dict(verify_dir(root, entries, normalize_text=True))
        results["binary_byte_corruption"] = {sample_bin: res_bin[sample_bin]}
    return results


def main(out_dir: Path):
    repo = Path(__file__).resolve().parents[5]  # worktree root
    # parents: tools->pkg->docs->Game->worktree? count below
    # tools/provenance.py: [0]=tools,[1]=pkg,[2]=docs,[3]=Game,[4]=worktree
    repo = Path(__file__).resolve().parents[4]
    orig1 = Path("C:/Users/Hasee/Desktop/projekt/Game-Structural-Matter-RD-1")
    orig2 = Path("C:/Users/Hasee/Desktop/projekt/Game-Structural-Matter-RD-2")
    a1 = analyze_manifest(repo, RD1_MAN, RD1_REL, orig1 if orig1.exists() else None)
    a2 = analyze_manifest(repo, RD2_MAN, RD2_REL, orig2 if orig2.exists() else None)
    # adversarial check on first text file (not fem.py) and first png in RD2
    for a, rel in [(a1, RD1_REL), (a2, RD2_REL)]:
        entries = []
        for r in a["rows"]:
            blob = git_show(repo, RD2_MAN if rel == RD2_REL else RD1_MAN, f"{rel}/{r['path']}")
            entries.append({"path": r["path"], "binary": r["binary"],
                            "sha256_git_blob_raw": r["sha256_git_blob_raw"],
                            "sha256_lf": r["sha256_lf"],
                            "_canonical_bytes": blob if r["binary"] else lf_norm(blob)})
        text_samples = [r["path"] for r in a["rows"] if not r["binary"]][:1]
        bin_samples = [r["path"] for r in a["rows"] if r["binary"]][:1]
        a["adversarial"] = adversarial_checks(entries, text_samples, bin_samples[0])
    out = {"schema": "sms-remediation-provenance.v1",
           "rd1_content_sha": RD1_CON, "rd1_manifest_commit": RD1_MAN,
           "rd2_content_sha": RD2_CON, "rd2_manifest_commit": RD2_MAN,
           "rd1": a1, "rd2": a2,
           "note": "old manifest hashes were worktree-EOL dependent; committed raw counts "
                   "22/69 and 27/75; canonical policy for new package: binary raw only, "
                   "text canonical LF; semantic fallback is never PASS"}
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "A_provenance.json").write_text(
        json.dumps(out, indent=1), encoding="utf-8")
    print("RD1 counts", a1["counts"])
    print("RD2 counts", a2["counts"])
    print("adversarial RD1", a1["adversarial"])
    print("adversarial RD2", a2["adversarial"])


if __name__ == "__main__":
    root = Path(__file__).resolve().parents[1]
    main(root / "results")
