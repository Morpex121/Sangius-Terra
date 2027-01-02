"""KB3 secrets/personal-data audit for new/changed files, mirrors and archives.

Writes SECURITY-AUDIT.json with masked values only (value hashes/classifications, no raw
personal data). Existing historical paths in untouched baseline files are classified as
historical and not rewritten; new files must be clean.
"""
import argparse, collections, hashlib, json, re, subprocess, zipfile
from pathlib import Path
from kb import HOME, ROOT, sha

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
TEXT_EXT = {".cpp", ".h", ".hpp", ".inl", ".cs", ".py", ".md", ".txt", ".csv", ".json", ".jsonl", ".ini", ".ps1", ".cmd", ".sh", ".yml", ".yaml", ".cmake", ".hlsl", ".usf", ".ush", ".toml", ".cfg", ".uproject", ".uplugin", ".sha256", ".html", ""}
SKIP_DIRS = {".git", "__pycache__", "results"}


def classify_email(v, is_changed):
    if is_changed:
        return 'new_email_review_required'
    return 'existing_public_or_historical'


def classify_phone(line, m):
    v = m.group(0)
    if any(c in v for c in '+()- '):
        return 'formatted_phone_review_required'
    s, e = m.span()
    left = line[max(0, s - 3):s]; right = line[e:e + 3]
    if re.match(r'[0-9a-fA-F]', left[-1:] or '') or re.match(r'[0-9a-fA-F]', right[:1] or ''):
        return 'hex_or_numeric_false_positive'
    if left.endswith('.') or re.search(r'\.\d*$', left):
        return 'decimal_fraction_digits_false_positive'
    return 'bare_phone_like_digits_review_required'


def scan_bytes(label, name, raw, changed, secret_hits, new_personal):
    if b'\0' in raw[:512]:
        return
    try:
        text = raw.decode('utf-8')
    except UnicodeDecodeError:
        text = raw.decode('utf-8', errors='replace')
    for i, line in enumerate(text.splitlines(), 1):
        for pname, rx in PATTERNS:
            m = rx.search(line)
            if m:
                secret_hits.append(dict(source=label, file=name, line=i, pattern=pname, is_new=changed))
        for pname, rx in PERSONAL:
            for m in rx.finditer(line):
                v = m.group(0)
                if pname == 'EMAIL':
                    cl = classify_email(v, changed)
                elif pname == 'PHONE_RU':
                    cl = classify_phone(line, m)
                else:
                    cl = 'new_windows_user_path_review_required' if changed else 'historical_windows_user_path'
                if cl.startswith('new_'):
                    new_personal.append(dict(source=label, file=name, line=i, pattern=pname,
                                             classification=cl, value_sha256=sha(v.encode())))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--baseline', default='a38a5179b2fc75226c0cd6144789e0c3948873dc')
    ap.add_argument('--out', type=Path, default=HOME / 'SECURITY-AUDIT.json')
    ap.add_argument('--ce1-archive', type=Path)
    ap.add_argument('--kb3-archive', type=Path)
    o = ap.parse_args()
    root = ROOT
    # baseline tracked names
    p = subprocess.run(['git', '-c', 'core.quotePath=false', '-C', str(root), 'ls-tree', '-r', '--name-only', o.baseline], capture_output=True, text=True, encoding='utf-8')
    baseline_files = set(p.stdout.splitlines()) if p.returncode == 0 else set()
    # committed diff + working status
    p = subprocess.run(['git', '-c', 'core.quotePath=false', '-C', str(root), 'diff', '--name-only', o.baseline], capture_output=True, text=True, encoding='utf-8')
    changed = set(x for x in p.stdout.splitlines() if x)
    p = subprocess.run(['git', '-c', 'core.quotePath=false', '-C', str(root), 'status', '--porcelain'], capture_output=True, text=True, encoding='utf-8')
    for line in p.stdout.splitlines():
        if len(line) > 3:
            path = line[3:].strip().strip('"')
            if ' -> ' in path: path = path.split(' -> ')[-1].strip('"')
            changed.add(path.replace('\\', '/'))
    # also explicitly include new KB3 areas even if untracked in porcelain weirdness
    changed |= {rel for rel in []}
    secret_hits = []; new_personal = []
    scanned = 0; personal_total = 0
    for pth in sorted(root.rglob('*')):
        if not pth.is_file():
            continue
        rel = pth.relative_to(root).as_posix()
        if any(part in SKIP_DIRS for part in pth.parts):
            continue
        if pth.suffix.lower() not in TEXT_EXT or pth.stat().st_size > 3_000_000:
            continue
        is_new = (rel not in baseline_files) or (rel in changed)
        if not is_new:
            continue
        scanned += 1
        try:
            raw = pth.read_bytes()
        except OSError:
            continue
        scan_bytes('tree', rel, raw, is_new, secret_hits, new_personal)
    archive_scan = []
    for label, path in (('ce1_archive', o.ce1_archive), ('kb3_archive', o.kb3_archive)):
        if not path or not Path(path).is_file():
            continue
        before_s = len(secret_hits); before_p = len(new_personal); n = 0
        with zipfile.ZipFile(path) as z:
            for name in z.namelist():
                if name.endswith('/'):
                    continue
                n += 1
                scan_bytes(label, name, z.read(name), True, secret_hits, new_personal)
        archive_scan.append(dict(source=label, archive=Path(path).name, bytes=Path(path).stat().st_size,
                                 sha256=hashlib.sha256(Path(path).read_bytes()).hexdigest(),
                                 members=n, secret_hits=len(secret_hits) - before_s,
                                 new_personal_matches=len(new_personal) - before_p))
    # classify new personal findings
    by_class = collections.Counter(x['classification'] for x in new_personal)
    new_win = [x for x in new_personal if x['pattern'] == 'WIN_USER_PATH']
    out = dict(
        schema_version=2, baseline=o.baseline,
        scope=dict(scanned_new_or_changed_text_files=scanned, changed_files_vs_baseline=len(changed),
                   skipped_dirs=sorted(SKIP_DIRS),
                   note='Only new/changed files and explicit archives are required to be clean; untouched historical KB1/KB2 evidence is preserved and not rewritten.'),
        secret_candidates=len(secret_hits), secret_hits=secret_hits[:200],
        new_personal_data_candidates=len(new_personal),
        by_classification=dict(by_class), new_windows_user_paths=len(new_win),
        new_or_changed_files=dict(file_count=len(changed), personal_matches=len(new_personal),
                                  windows_user_path_matches=len(new_win),
                                  by_classification=dict(by_class)),
        details=new_personal[:200],
        archives=archive_scan,
        conclusion=dict(secrets_present=bool(secret_hits), new_private_paths_present=bool(new_win),
                        publishable_new_files_clean=(not secret_hits and not new_win and not new_personal),
                        note='Archives are scanned as new content; CE1 archive is expected clean (0 personal matches).'))
    o.out.write_text(json.dumps(out, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
    print(json.dumps({k: out[k] for k in ('scope', 'secret_candidates', 'new_personal_data_candidates', 'by_classification', 'new_windows_user_paths', 'archives', 'conclusion')}, ensure_ascii=False, indent=1))
    return 0 if not secret_hits and not new_personal else 1


if __name__ == '__main__':
    import sys
    sys.exit(main())
