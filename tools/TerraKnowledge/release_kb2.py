"""Build the self-contained TERRALAB-KNOWLEDGE-BASE-2-FINAL distribution.

Run only with a fresh portable SQLite snapshot built by portable.py from the allowlist.
The full local ~412 MB DB and raw local/private logs are never included.
"""
from kb import *
from build_context import context
from validate import validate
from export import export
import argparse, shutil, zipfile


def digest(p):
    h = hashlib.sha256()
    with Path(p).open('rb') as f:
        for b in iter(lambda: f.read(1024 * 1024), b''):
            h.update(b)
    return h.hexdigest()


def build(db, root):
    c = connect(db)
    if c.execute("SELECT 1 FROM sources WHERE origin<>'mirror' OR active=0 LIMIT 1").fetchone() or c.execute('SELECT 1 FROM packages').fetchone():
        raise ValueError('use a fresh portable database with only active mirror sources and no packages')
    if c.execute("SELECT count(*) FROM sources").fetchone()[0] > 1200:
        raise ValueError('use portable.py (source count > 1200)')
    result = validate(c, True)
    if result['conflicts'] != 7 or result['stale'] != 0:
        raise ValueError('unexpected portable validation summary: ' + dump(result))
    root = Path(root); root.mkdir(parents=True, exist_ok=False)
    for pattern in ['*.py', '*.md', '*.txt', '*.sql', '*.json', 'technical-index.jsonl',
                    'examples/*.py', 'tests/*.py', 'schemas/*.json']:
        for src in HOME.glob(pattern):
            if src.name in ('MANIFEST.json', 'SHA256SUMS') or src.name == 'knowledge.sqlite':
                continue
            p = root / src.relative_to(HOME); p.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(src, p)
    shutil.copyfile(db, root / 'knowledge.sqlite')
    export(c, root / 'exports')
    for key in 'ABCDE':
        context(c, root / 'packages' / (key + '.zip'), task='TASK-' + key)
    c.close()
    files = sorted(p for p in root.rglob('*') if p.is_file())
    checks = {p.relative_to(root).as_posix(): digest(p) for p in files}
    manifest = dict(name='TERRALAB-KNOWLEDGE-BASE-2', version=2, baseline=result['baseline'], summary=result,
                    scope='Portable technical subset of KB2/IMP2; no private archive, no raw editor logs or user saves, no full 412 MB local DB.',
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
    print(dump(dict(path=str(archive), size=archive.stat().st_size, sha256=digest(archive), members=len(checks) + 1,
                    files=len(checks), portable_sources=result['counts'].get('documents'), validation=result)))


if __name__ == '__main__':
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument('--db', type=Path, required=True)
    a.add_argument('--out', type=Path, required=True)
    o = a.parse_args()
    build(o.db, o.out)
