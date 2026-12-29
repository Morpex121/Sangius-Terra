#!/usr/bin/env python3
"""Secret / personal-data scanner for the mirror (Gate I.4).

Reports file:line + pattern name + MASKED context. Never prints the secret.
Exit 1 if high-severity candidates found (review required), 0 otherwise.
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "tools/validation/results"

PATTERNS = [
    ("PRIVATE_KEY", re.compile(r"-----BEGIN (?:RSA |EC |DSA |OPENSSH |PGP )?PRIVATE KEY-----")),
    ("OPENAI_KEY", re.compile(r"\bsk-[A-Za-z0-9_\-]{20,}\b")),
    ("GITHUB_PAT", re.compile(r"\bghp_[A-Za-z0-9]{30,}\b")),
    ("GITHUB_FINE", re.compile(r"\bgithub_pat_[A-Za-z0-9_]{30,}\b")),
    ("AWS_KEY", re.compile(r"\bAKIA[0-9A-Z]{16}\b")),
    ("SLACK_TOKEN", re.compile(r"\bxox[baprs]-[A-Za-z0-9\-]{10,}\b")),
    ("GOOGLE_KEY", re.compile(r"\bAIza[0-9A-Za-z_\-]{35}\b")),
    ("BEARER", re.compile(r"(?i)\bbearer\s+[a-z0-9_\-\.=]{20,}")),
    ("ASSIGN_SECRET", re.compile(r"(?i)\b(api[_-]?key|apikey|secret[_-]?key|access[_-]?token|auth[_-]?token|client[_-]?secret|password|passwd|pwd)\b\s*[:=]\s*[\"'][^\"'\s]{12,}[\"']")),
    ("TELEGRAM_BOT", re.compile(r"\b\d{8,10}:[A-Za-z0-9_\-]{35}\b")),
]
PERSONAL = [
    ("EMAIL", re.compile(r"\b[A-Za-z0-9._%+\-]+@[A-Za-z0-9.\-]+\.[A-Za-z]{2,}\b")),
    ("PHONE_RU", re.compile(r"(?<!\d)(?:\+7|8)[\s\-(]?\d{3}[\s\-)]?\d{3}[\s\-]?\d{2}[\s\-]?\d{2}(?!\d)")),
    ("WIN_USER_PATH", re.compile(r"(?i)C:[\\/]Users[\\/](?!Public\b)[A-Za-z0-9_\-\.]+")),
]
TEXT_EXT = {".cpp", ".h", ".hpp", ".inl", ".cs", ".py", ".md", ".txt", ".csv", ".json",
            ".ini", ".ps1", ".cmd", ".sh", ".yml", ".yaml", ".cmake", ".hlsl", ".usf",
            ".ush", ".toml", ".cfg", ".uproject", ".uplugin", ".sha256", ".html", ""}
SKIP_DIRS = {".git", "__pycache__", "results"}


def mask(s):
    s = s.strip()
    return s[:6] + "…[MASKED]…" + s[-4:] if len(s) > 14 else "[MASKED]"


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    hits, personal = [], []
    files = 0
    for p in sorted(ROOT.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(ROOT).as_posix()
        if any(part in SKIP_DIRS for part in p.parts):
            continue
        if p.suffix.lower() not in TEXT_EXT or p.stat().st_size > 3_000_000:
            continue
        files += 1
        try:
            text = p.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        for i, line in enumerate(text.splitlines(), 1):
            for name, rx in PATTERNS:
                m = rx.search(line)
                if m:
                    hits.append({"file": rel, "line": i, "pattern": name,
                                 "masked": mask(m.group(0))})
            for name, rx in PERSONAL:
                for m in rx.finditer(line):
                    personal.append({"file": rel, "line": i, "pattern": name,
                                     "masked": mask(m.group(0))})
    report = {"scanned_files": files, "secret_candidates": hits,
              "personal_data_candidates": personal,
              "note": "Candidates require human review; masked output only. "
                      "WIN_USER_PATH is expected in evidence paths (owner decision)."}
    (OUT / "secret-scan.json").write_text(json.dumps(report, ensure_ascii=False, indent=1), encoding="utf-8")
    print(f"scanned files: {files}")
    print(f"secret candidates: {len(hits)}")
    for h in hits[:40]:
        print(f"  {h['file']}:{h['line']} {h['pattern']} {h['masked']}")
    print(f"personal-data candidates: {len(personal)} (see secret-scan.json)")
    by = {}
    for h in personal:
        by[h["pattern"]] = by.get(h["pattern"], 0) + 1
    print("  by pattern:", by)
    return 1 if hits else 0


if __name__ == "__main__":
    sys.exit(main())
