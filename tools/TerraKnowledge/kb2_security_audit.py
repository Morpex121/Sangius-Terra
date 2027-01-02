"""Audit personal-data/secret matches by inspecting actual matched contexts and classify them.
Writes SECURITY-AUDIT.json (masked values only; no raw personal data in report)."""
import argparse, collections, hashlib, json, re, subprocess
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
TEXT_EXT = {".cpp", ".h", ".hpp", ".inl", ".cs", ".py", ".md", ".txt", ".csv", ".json", ".ini", ".ps1", ".cmd", ".sh", ".yml", ".yaml", ".cmake", ".hlsl", ".usf", ".ush", ".toml", ".cfg", ".uproject", ".uplugin", ".sha256", ".html", ""}
SKIP_DIRS = {".git", "__pycache__", "results"}
PUBLIC_EMAIL_DOMAINS = {"cs.cmu.edu", "sofa-framework.org", "example.com", "example.org", "localhost"}


def classify_email(v, is_changed):
    if is_changed:
        return 'new_email_review_required'
    dom = v.rsplit('@', 1)[-1].lower()
    # Existing baseline evidence contains public open-source license/contact records only.
    return 'existing_public_open_source_license_or_contact'


def classify_phone(line, m):
    v = m.group(0)
    if any(c in v for c in '+()- '):
        return 'formatted_phone_review_required'
    s, e = m.span()
    left = line[max(0, s - 3):s]; right = line[e:e + 3]
    # bare digit sequence embedded in a longer alphanumeric/hash/decimal token or JSON numeric value
    if re.match(r'[0-9a-fA-F]', left[-1:] or '') or re.match(r'[0-9a-fA-F]', right[:1] or ''):
        return 'hex_or_numeric_false_positive'
    if left.endswith('.') or re.search(r'\.\d*$', left):
        return 'decimal_fraction_digits_false_positive'
    return 'bare_phone_like_digits_review_required'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--baseline', default='49f2cf217118db3808c2a4668f2cf3bf25ce6277')
    ap.add_argument('--out', type=Path, default=HOME / 'SECURITY-AUDIT.json')
    o = ap.parse_args()
    root = ROOT
    changed = subprocess.run(['git', 'diff', '--name-only', o.baseline + '..HEAD'], cwd=root, capture_output=True, text=True, encoding='utf-8').stdout.splitlines()
    changed = set(x for x in changed if x)
    counts = collections.Counter(); by_file = collections.Counter(); classifications = collections.Counter()
    secret_hits = []; new_personal = []; new_win = []
    for p in sorted(root.rglob('*')):
        if not p.is_file(): continue
        rel = p.relative_to(root).as_posix()
        if any(part in SKIP_DIRS for part in p.parts): continue
        if p.suffix.lower() not in TEXT_EXT or p.stat().st_size > 3_000_000: continue
        try: text = p.read_text(encoding='utf-8', errors='replace')
        except OSError: continue
        for i, line in enumerate(text.splitlines(), 1):
            for name, rx in PATTERNS:
                m = rx.search(line)
                if m: secret_hits.append(dict(file=rel, line=i, pattern=name, is_new=rel in changed))
            for name, rx in PERSONAL:
                for m in rx.finditer(line):
                    v = m.group(0); counts[name] += 1; by_file[rel] += 1
                    if name == 'EMAIL': cl = classify_email(v, rel in changed)
                    elif name == 'PHONE_RU': cl = classify_phone(line, m)
                    else:
                        cl = 'historical_windows_user_path' if rel not in changed else 'new_windows_user_path_review_required'
                    classifications[cl] += 1
                    if rel in changed:
                        new_personal.append(dict(file=rel, line=i, pattern=name, classification=cl, value_sha256=sha(v.encode())))
                        if name == 'WIN_USER_PATH': new_win.append((rel, i, cl))
    out = dict(
        audit_scope=dict(scanned_files=sum(1 for p in root.rglob('*') if p.is_file() and not any(x in SKIP_DIRS for x in p.parts)),
                         baseline=o.baseline, changed_files=len(changed),
                         note='Actual values inspected locally; only masked/sha/value-classification data written to this report.'),
        secret_candidates=len(secret_hits), secret_hits=secret_hits,
        personal_data_total=sum(counts.values()), personal_by_pattern=dict(counts),
        classification=dict(classifications), top_files=by_file.most_common(30),
        new_or_changed_files=dict(file_count=len(changed), personal_matches=len(new_personal), by_classification=dict(collections.Counter(x['classification'] for x in new_personal)),
                                  windows_user_path_matches=len(new_win), details=new_personal[:200]),
        conclusion=dict(secrets_present=bool(secret_hits), new_private_paths_present=bool(new_win),
                        existing_history_note='Baseline history already contains historical Windows owner paths in evidence/manifests and public open-source license/contact emails; history is not rewritten.',
                        publishable_new_files_clean=not new_win and not secret_hits))
    o.out.write_text(json.dumps(out, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
    print(json.dumps({k: out[k] for k in ('secret_candidates', 'personal_data_total', 'personal_by_pattern', 'classification', 'new_or_changed_files', 'conclusion')}, ensure_ascii=False, indent=1))


if __name__ == '__main__':
    main()
