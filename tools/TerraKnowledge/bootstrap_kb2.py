"""Minimal Linux/offline-friendly bootstrap for TERRALAB-KNOWLEDGE-BASE-2.

Verifies a portable or full SQLite knowledge base (integrity/FK/baseline/schema/FTS5),
runs a read-only search smoke-test and builds one compact context zip with the bundled
tools. No third-party packages, server, embeddings or paid API are required.

Examples:
  python3 bootstrap_kb2.py --db knowledge.sqlite --task IMP2-04A --profile SMALL --out-context kb2.zip
  python3 bootstrap_kb2.py --archive TERRALAB-KNOWLEDGE-BASE-2-FINAL.zip --sha256 <hex> --task IMP2-04B --out-context B.zip
  python3 bootstrap_kb2.py --url https://example.invalid/TERRALAB-KNOWLEDGE-BASE-2-FINAL.zip --sha256 <hex> --out-context C.zip
The --url mode is optional and never assumed; without network use --db or --archive offline.
"""
import argparse, hashlib, io, json, os, shutil, sqlite3, subprocess, sys, tempfile, urllib.request, zipfile
from pathlib import Path

HOME = Path(__file__).resolve().parent
EXPECTED_BASELINE = '877a84ad77f8194a78be740f8e2af65b0dfa2d9d'
MAX_ARCHIVE_BYTES = 512 * 1024 * 1024


def sha_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1024 * 1024), b''):
            h.update(b)
    return h.hexdigest()


def safe_extract(archive, dest):
    dest = Path(dest); dest.mkdir(parents=True, exist_ok=True)
    root = dest.resolve()
    with zipfile.ZipFile(archive) as z:
        bad = z.testzip()
        if bad is not None:
            raise ValueError('archive CRC error: ' + bad)
        for info in z.infolist():
            name = info.filename
            if not name:
                raise ValueError('empty archive member')
            is_dir = name.endswith('/')
            check = name.rstrip('/')
            if not check or check.startswith('/') or '\\' in name or ':' in name or any(p in ('', '.', '..') for p in check.split('/')):
                raise ValueError('unsafe archive member: ' + name)
            target = (dest / check).resolve()
            if not (str(target) == str(root) or str(target).startswith(str(root) + os.sep)):
                raise ValueError('archive member escapes destination: ' + name)
            if is_dir or info.is_dir():
                target.mkdir(parents=True, exist_ok=True); continue
            target.parent.mkdir(parents=True, exist_ok=True)
            with z.open(info) as src, open(target, 'wb') as out:
                shutil.copyfileobj(src, out, 1024 * 1024)
    db = dest / 'knowledge.sqlite'
    if not db.is_file():
        raise ValueError('archive has no portable root knowledge.sqlite')
    return db


def verify_db(db):
    db = Path(db).resolve()
    if not db.is_file():
        raise ValueError('database not found: ' + str(db))
    c = sqlite3.connect(db.as_uri() + '?mode=ro', uri=True, timeout=30)
    c.row_factory = sqlite3.Row
    try:
        ic = c.execute('PRAGMA integrity_check').fetchone()[0]
        if ic != 'ok':
            raise ValueError('integrity_check: ' + str(ic))
        if c.execute('PRAGMA foreign_key_check').fetchall():
            raise ValueError('foreign_key_check violations')
        meta = {r[0]: r[1] for r in c.execute('SELECT key,value FROM meta')}
        baseline = meta.get('baseline', '')
        if baseline != EXPECTED_BASELINE:
            raise ValueError(f'unexpected baseline {baseline}; expected {EXPECTED_BASELINE}')
        schema = c.execute('PRAGMA user_version').fetchone()[0]
        if schema != 2:
            raise ValueError('schema version ' + str(schema) + '; expected 2')
        search = meta.get('search', '')
        if search not in ('fts5', 'like'):
            raise ValueError('search mode missing/unsupported: ' + search)
        if search == 'fts5':
            c.execute('SELECT count(*) FROM search').fetchone()
        counts = {r[0]: r[1] for r in c.execute("SELECT f.kind,count(*) FROM facts f JOIN sources s USING(sid) WHERE s.active=1 GROUP BY f.kind")}
        conflicts = c.execute('SELECT count(*) FROM conflicts').fetchone()[0]
        stale = c.execute("SELECT count(*) FROM evidence WHERE validity LIKE 'stale-%'").fetchone()[0]
        imp2 = c.execute("SELECT count(*) FROM facts WHERE kind<>'documents' AND sid IN (SELECT sid FROM sources WHERE path='knowledge/imp2-import.json' AND active=1)").fetchone()[0]
        return dict(db=str(db), bytes=db.stat().st_size, baseline=baseline, schema=schema, search=search,
                    integrity=ic, foreign_key_violations=0, counts=counts, conflicts=conflicts, stale=stale,
                    import_fact_count=imp2)
    finally:
        c.close()


def run_search(db, query):
    p = subprocess.run([sys.executable, str(HOME / 'query.py'), '--db', str(db), '--json', '--limit', '5', query],
                       capture_output=True, text=True, encoding='utf-8')
    if p.returncode != 0:
        raise ValueError('query smoke failed: ' + (p.stderr or p.stdout)[:400])
    rows = json.loads(p.stdout)
    return len(rows), [r.get('id') or r.get('path') for r in rows[:5]]


def run_context(db, task, profile, out_context, budget_kib=None):
    out_context = Path(out_context).resolve()
    cmd = [sys.executable, str(HOME / 'build_context.py'), '--db', str(db), '--task', task, '--target', profile, '--out', str(out_context)]
    if budget_kib is not None:
        cmd += ['--budget-kib', str(int(budget_kib))]
    p = subprocess.run(cmd, capture_output=True, text=True, encoding='utf-8')
    if p.returncode != 0:
        raise ValueError('context build failed: ' + (p.stderr or p.stdout)[:400])
    res = json.loads(p.stdout)
    with zipfile.ZipFile(out_context) as z:
        bad = z.testzip()
        if bad is not None:
            raise ValueError('context zip CRC error: ' + bad)
        if 'SHA256SUMS' not in z.namelist():
            raise ValueError('context has no SHA256SUMS')
    res['sha256'] = sha_file(out_context)
    res['path'] = str(out_context)
    return res


def parse_sidecar(archive):
    side = Path(str(archive) + '.sha256')
    if side.is_file():
        tok = side.read_text(encoding='utf-8').split()
        if tok and len(tok[0]) == 64 and all(c in '0123456789abcdefABCDEF' for c in tok[0]):
            return tok[0].lower()
    return None


def main():
    global HOME
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument('--db', type=Path, help='existing portable or full knowledge.sqlite (offline)')
    g.add_argument('--archive', type=Path, help='TERRALAB-KNOWLEDGE-BASE-2-FINAL.zip (offline)')
    g.add_argument('--url', help='optional HTTP(S) URL of the archive (network required; never assumed)')
    ap.add_argument('--sha256', help='expected archive SHA256 (or sidecar <archive>.sha256); required for archive/url')
    ap.add_argument('--workdir', type=Path, help='optional empty directory to extract archive into')
    ap.add_argument('--task', default='IMP2-04A', help='task for compact context (default IMP2-04A)')
    ap.add_argument('--profile', default='SMALL', help='MICRO/SMALL/STANDARD/EXTENDED/CUSTOM (default SMALL)')
    ap.add_argument('--budget-kib', type=int)
    ap.add_argument('--query', default='bounded frontier', help='read-only search smoke query')
    ap.add_argument('--out-context', type=Path, default=Path('kb2-context.zip'))
    o = ap.parse_args()
    tmp = None
    try:
        source = {}
        if o.url:
            if not o.sha256:
                raise ValueError('--url requires --sha256 from a trusted publication report/sidecar; network is optional')
            tmp = Path(tempfile.mkdtemp(prefix='kb2-bootstrap-'))
            arch = tmp / 'TERRALAB-KNOWLEDGE-BASE-2-FINAL.zip'
            req = urllib.request.Request(o.url, headers={'User-Agent': 'TerraLab-KB2-bootstrap/1'})
            with urllib.request.urlopen(req, timeout=60) as r, open(arch, 'wb') as f:
                total = 0
                while True:
                    b = r.read(1024 * 1024)
                    if not b: break
                    total += len(b)
                    if total > MAX_ARCHIVE_BYTES: raise ValueError('download exceeds size limit')
                    f.write(b)
            got = sha_file(arch)
            if got != o.sha256.lower(): raise ValueError(f'archive SHA256 mismatch: {got}')
            source = dict(mode='url', url=o.url, sha256=got, bytes=arch.stat().st_size)
            o.archive = arch
        if o.archive:
            arch = Path(o.archive)
            expected = (o.sha256 or parse_sidecar(arch) or '').lower()
            if not expected:
                raise ValueError('archive verification requires --sha256 or a valid <archive>.sha256 sidecar')
            got = sha_file(arch)
            if got != expected:
                raise ValueError(f'archive SHA256 mismatch: {got}')
            if arch.stat().st_size > MAX_ARCHIVE_BYTES:
                raise ValueError('archive too large')
            if o.workdir:
                if o.workdir.exists() and any(o.workdir.iterdir()):
                    raise ValueError('--workdir must be an empty/new directory')
                db = safe_extract(arch, o.workdir)
                keep = True
            else:
                if tmp is None: tmp = Path(tempfile.mkdtemp(prefix='kb2-bootstrap-'))
                db = safe_extract(arch, tmp / 'extracted')
                keep = False
            source = dict(mode='archive', path=str(arch), sha256=got, bytes=arch.stat().st_size, workdir=str(db.parent), kept=keep)
            tools_home = db.parent
        else:
            db = Path(o.db).resolve()
            tools_home = HOME
            source = dict(mode='db', path=str(db))
        info = verify_db(db)
        # tools_home for archive is the flat extracted directory; for db mode use repo/tools directory.
        HOME = tools_home
        hits, hit_ids = run_search(db, o.query)
        ctx = run_context(db, o.task, o.profile, o.out_context, o.budget_kib)
        out = dict(status='OK', expected_baseline=EXPECTED_BASELINE, source=source, database=info,
                   smoke=dict(query=o.query, hits=hits, sample_ids=hit_ids),
                   context=dict(task=o.task, profile=o.profile, path=ctx['path'], bytes=ctx.get('bytes'),
                                archive_bytes=ctx.get('archive_bytes'), total_parts=ctx.get('total_parts', 1),
                                sha256=ctx['sha256'], categories=ctx.get('categories')),
                   notes=['Offline mode used; no network/secrets/server/embeddings required.'
                          if not o.url else 'URL download verified by SHA256.',
                          'Search and context are read-only; source SQLite was not modified.'])
        print(json.dumps(out, ensure_ascii=False, indent=1))
        return 0
    except Exception as e:
        print(json.dumps(dict(status='ERROR', error=str(e)), ensure_ascii=False))
        return 1
    finally:
        if tmp is not None and tmp.exists():
            try: shutil.rmtree(tmp)
            except Exception: pass


if __name__ == '__main__':
    sys.exit(main())
