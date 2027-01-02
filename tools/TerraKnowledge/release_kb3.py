"""Build the self-contained TERRALAB-KNOWLEDGE-BASE-3-FINAL distribution.

Run only with a fresh portable KB3 SQLite snapshot built by portable.py from the KB3
allowlist.  The full local DB and raw/private logs are never included.
"""
from kb import *
from build_context import context, pack
from validate import validate
from export import export
from kb3_audit_helpers import digest
import argparse, shutil, zipfile


def build(db, root):
    c = connect(db)
    if c.execute("SELECT 1 FROM sources WHERE origin<>'mirror' OR active=0 LIMIT 1").fetchone() or c.execute('SELECT 1 FROM packages').fetchone():
        raise ValueError('use a fresh portable database with only active mirror sources and no packages')
    if get(c, 'kb_version') != '3':
        raise ValueError('use a KB3 portable database (meta kb_version=3)')
    if c.execute("SELECT count(*) FROM sources").fetchone()[0] > 1500:
        raise ValueError('use portable.py (source count > 1500)')
    result = validate(c, True)
    if result['stale'] != 0 or result['conflicts'] < 10:
        raise ValueError('unexpected portable validation summary: ' + dump(result))
    root = Path(root); root.mkdir(parents=True, exist_ok=False)
    # root files and recursive tools/data dirs (history, schemas, tests, examples, research-tasks-kb3)
    skip_names = {'MANIFEST.json', 'SHA256SUMS', 'knowledge.sqlite'}
    for src in sorted(HOME.rglob('*')):
        if src.is_dir() or src.name in skip_names or src.suffix in ('.pyc', '.pyo') or '__pycache__' in src.parts:
            continue
        if src.suffix.lower() == '.zip':
            continue
        rel = src.relative_to(HOME)
        if rel.parts[0] in ('exports', 'packages', 'reports', 'contexts', '.local'):
            continue
        for pattern in ('.py', '.md', '.txt', '.sql', '.json', '.jsonl', '.csv'):
            if src.suffix.lower() == pattern:
                break
        else:
            if src.suffix.lower() not in ('.jsonl',):
                continue
        dst = root / rel; dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)
    shutil.copyfile(db, root / 'knowledge.sqlite')
    export(c, root / 'exports')
    for key in 'ABCDE':
        context(c, root / 'packages' / (key + '.zip'), task='TASK-' + key)
    # Linux-sandbox research contexts (no UE/GPU needed)
    (root / 'contexts').mkdir(exist_ok=True)
    for tid in ['KB3-L01', 'KB3-L02', 'KB3-L03', 'KB3-L04', 'KB3-L05', 'KB3-L06', 'KB3-L07', 'KB3-L08']:
        context(c, root / 'contexts' / (tid + '.zip'), task=tid, target='SMALL')
    c.close()
    files = sorted(p for p in root.rglob('*') if p.is_file())
    checks = {p.relative_to(root).as_posix(): digest(p) for p in files}
    manifest = dict(name='TERRALAB-KNOWLEDGE-BASE-3', version=3, baseline=result['baseline'],
                    kb_version='3', ce1_source_commit=get(connect(db), 'ce1_source_commit'),
                    summary=result,
                    scope='Portable technical subset of KB3/KB2/CE1; no private archive, no raw editor logs, no user saves, no full local DB.',
                    files={p.relative_to(root).as_posix(): dict(sha256=checks[p.relative_to(root).as_posix()], bytes=p.stat().st_size) for p in files})
    (root / 'MANIFEST.json').write_bytes((json.dumps(manifest, ensure_ascii=False, indent=2) + '\n').encode())
    checks['MANIFEST.json'] = digest(root / 'MANIFEST.json')
    (root / 'SHA256SUMS').write_bytes(''.join(f'{v}  {k}\n' for k, v in sorted(checks.items())).encode())
    archive = root.with_suffix('.zip')
    with zipfile.ZipFile(archive, 'x', zipfile.ZIP_DEFLATED, compresslevel=7) as z:
        for p in sorted(x for x in root.rglob('*') if x.is_file()):
            z.write(p, p.relative_to(root).as_posix())
    with zipfile.ZipFile(archive) as z:
        if z.testzip() is not None:
            raise ValueError('CRC error')
        if set(z.namelist()) != set(checks) | {'SHA256SUMS'}:
            raise ValueError('member set')
        for n, h in checks.items():
            with z.open(n) as f:
                got = hashlib.sha256()
                for b in iter(lambda: f.read(1024 * 1024), b''):
                    got.update(b)
            if got.hexdigest() != h:
                raise ValueError(n)
    print(dump(dict(path=str(archive), size=archive.stat().st_size, sha256=digest(archive),
                    members=len(checks) + 1, files=len(checks), portable_sources=result['counts'].get('documents'),
                    validation=result)))


if __name__ == '__main__':
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument('--db', type=Path, required=True)
    a.add_argument('--out', type=Path, required=True)
    o = a.parse_args()
    build(o.db, o.out)
