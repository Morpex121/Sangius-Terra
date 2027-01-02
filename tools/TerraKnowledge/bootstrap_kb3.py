"""Minimal offline/GitHub bootstrap for TERRALAB-KNOWLEDGE-BASE-3.

Modes:
  --db PATH                      existing portable KB3 SQLite (offline)
  --archive ZIP --sha256 HEX     KB3 FINAL archive (offline; verifies SHA/CRC)
  --url URL --sha256 HEX         optional HTTP(S) download of KB3 archive
  --github                       sparse-clone the published KB3 Git branch and rebuild KB3 portable DB
                                 from committed inputs via tools/TerraKnowledge/portable.py
No third-party packages are required.  UE/GPU/Windows are not needed for read-only KB3 use.
"""
import argparse, hashlib, io, json, os, shutil, sqlite3, subprocess, sys, tempfile, urllib.request, zipfile
from pathlib import Path

HOME = Path(__file__).resolve().parent
EXPECTED_BASELINE = '877a84ad77f8194a78be740f8e2af65b0dfa2d9d'
EXPECTED_KB_VERSION = '3'
DEFAULT_REPO = 'https://github.com/Morpex121/Sangius-Terra.git'
DEFAULT_BRANCH = 'research/terralab-knowledge-base-3'
MAX_ARCHIVE_BYTES = 512 * 1024 * 1024
SPARSE_PATHS = ['tools/TerraKnowledge', 'knowledge', 'manifests', 'project/Source',
                'project/External/SPF/Evidence', 'project/Documentation', 'evidence', 'TL-DS',
                'research/terralab-convergence-implementation-2', 'research/terralab-convergence-engine-1']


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
            check = name.rstrip('/')
            if not check or check.startswith('/') or '\\' in name or ':' in name or any(p in ('', '.', '..') for p in check.split('/')):
                raise ValueError('unsafe archive member: ' + name)
            target = (dest / check).resolve()
            if not (str(target) == str(root) or str(target).startswith(str(root) + os.sep)):
                raise ValueError('archive member escapes destination: ' + name)
            if name.endswith('/') or info.is_dir():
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
        if meta.get('baseline', '') != EXPECTED_BASELINE:
            raise ValueError(f"unexpected baseline {meta.get('baseline','')}; expected {EXPECTED_BASELINE}")
        if meta.get('kb_version', '') != EXPECTED_KB_VERSION:
            raise ValueError(f"unexpected kb_version {meta.get('kb_version','')}; expected {EXPECTED_KB_VERSION} (use bootstrap_kb2.py for KB2)")
        schema = c.execute('PRAGMA user_version').fetchone()[0]
        if schema != 2:
            raise ValueError('schema version ' + str(schema) + '; expected 2')
        search = meta.get('search', '')
        if search not in ('fts5', 'like'):
            raise ValueError('search mode missing/unsupported: ' + search)
        if search == 'fts5':
            c.execute('SELECT count(*) FROM search').fetchone()
        q = lambda sql, *a: c.execute(sql, a).fetchone()[0]
        counts = {r[0]: r[1] for r in c.execute("SELECT f.kind,count(*) FROM facts f JOIN sources s USING(sid) WHERE s.active=1 GROUP BY f.kind")}
        conflicts = q('SELECT count(*) FROM conflicts')
        stale = q("SELECT count(*) FROM evidence WHERE validity LIKE 'stale-%'")
        checks = dict(ce1_results=q("SELECT count(*) FROM facts WHERE id LIKE 'ce1-result:%'"),
                      ce1_editor_tests=q("SELECT count(*) FROM tests WHERE id LIKE 'ce1-editor-test:%'"),
                      ce1_client_scenarios=q("SELECT count(*) FROM tests WHERE id LIKE 'ce1-client:%'"),
                      ce1_profiles=q("SELECT count(*) FROM performance WHERE proof='ce1-evidence-csv'"))
        if checks['ce1_results'] != 17 or checks['ce1_editor_tests'] != 227 or checks['ce1_client_scenarios'] != 39 or checks['ce1_profiles'] != 15:
            raise ValueError('KB3 CE1 inventory mismatch: ' + json.dumps(checks))
        if conflicts < 10:
            raise ValueError('KB3 conflicts < 10 (KB2 7 + CE1 3 expected)')
        if stale != 0:
            raise ValueError('KB3 stale claims: ' + str(stale))
        return dict(db=str(db), bytes=db.stat().st_size, baseline=meta['baseline'], kb_version=meta['kb_version'],
                    schema=schema, search=search, integrity=ic, foreign_key_violations=0,
                    counts=counts, conflicts=conflicts, stale=stale, ce1=checks,
                    ce1_source_commit=meta.get('ce1_source_commit'), ce1_mirror_commit=meta.get('ce1_mirror_commit'))
    finally:
        c.close()


def run_search(tools_home, db, query):
    p = subprocess.run([sys.executable, str(Path(tools_home) / 'query.py'), '--db', str(db), '--json', '--limit', '5', query],
                       capture_output=True, text=True, encoding='utf-8')
    if p.returncode != 0:
        raise ValueError('query smoke failed: ' + (p.stderr or p.stdout)[:400])
    rows = json.loads(p.stdout)
    return len(rows), [r.get('id') or r.get('path') for r in rows[:5]]


def run_context(tools_home, db, task, profile, out_context, budget_kib=None):
    out_context = Path(out_context).resolve()
    cmd = [sys.executable, str(Path(tools_home) / 'build_context.py'), '--db', str(db), '--task', task, '--target', profile, '--out', str(out_context)]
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
        for line in z.read('SHA256SUMS').decode().splitlines():
            h, n = line.split('  ', 1)
            if hashlib.sha256(z.read(n)).hexdigest() != h:
                raise ValueError('context SHA256SUMS mismatch: ' + n)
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


def github_clone(workspace, repo_url, branch):
    ws = Path(workspace).resolve()
    if ws.exists() and any(ws.iterdir()):
        raise ValueError('--workspace must be new or empty')
    ws.parent.mkdir(parents=True, exist_ok=True)
    cmd = ['git', 'clone', '--depth', '1', '--filter=blob:none', '--sparse', '--branch', branch, repo_url, str(ws)]
    p = subprocess.run(cmd, capture_output=True, text=True, encoding='utf-8')
    if p.returncode != 0:
        raise ValueError('git clone failed: ' + (p.stderr or p.stdout)[:500])
    p = subprocess.run(['git', '-C', str(ws), 'sparse-checkout', 'set'] + SPARSE_PATHS,
                       capture_output=True, text=True, encoding='utf-8')
    if p.returncode != 0:
        raise ValueError('git sparse-checkout failed: ' + (p.stderr or p.stdout)[:500])
    home = ws / 'tools/TerraKnowledge'
    if not (home / 'portable.py').is_file():
        raise ValueError('cloned branch lacks tools/TerraKnowledge/portable.py')
    db = ws / 'kb3-portable.sqlite'
    p = subprocess.run([sys.executable, str(home / 'portable.py'), '--root', str(ws), '--db', str(db)],
                       capture_output=True, text=True, encoding='utf-8')
    if p.returncode != 0:
        raise ValueError('portable build failed: ' + (p.stderr or p.stdout)[:600])
    return ws, home, db, json.loads(p.stdout)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument('--db', type=Path, help='existing portable KB3 knowledge.sqlite (offline)')
    g.add_argument('--archive', type=Path, help='TERRALAB-KNOWLEDGE-BASE-3-FINAL.zip (offline)')
    g.add_argument('--url', help='optional HTTP(S) URL of KB3 archive (network required)')
    g.add_argument('--github', action='store_true', help='sparse-clone KB3 branch from GitHub and rebuild portable DB')
    ap.add_argument('--sha256', help='expected archive SHA256 (or sidecar <archive>.sha256); required for archive/url')
    ap.add_argument('--workspace', type=Path, help='new/empty directory for --github sparse clone (and keep it)')
    ap.add_argument('--repo-url', default=DEFAULT_REPO)
    ap.add_argument('--branch', default=DEFAULT_BRANCH)
    ap.add_argument('--workdir', type=Path, help='optional empty directory to extract archive into')
    ap.add_argument('--task', default='KB3-L01', help='task for compact context (default KB3-L01)')
    ap.add_argument('--profile', default='SMALL', help='MICRO/SMALL/STANDARD/EXTENDED/CUSTOM (default SMALL)')
    ap.add_argument('--budget-kib', type=int)
    ap.add_argument('--query', default='PairedDrive', help='read-only search smoke query')
    ap.add_argument('--out-context', type=Path, default=Path('kb3-context.zip'))
    o = ap.parse_args()
    tmp = None
    try:
        source = {}
        if o.github:
            if not o.workspace:
                raise ValueError('--github requires --workspace <new/empty dir>')
            ws, tools_home, db, build = git_clone(o.workspace, o.repo_url, o.branch)
            source = dict(mode='github', repo_url=o.repo_url, branch=o.branch, workspace=str(ws),
                          built=build, sha256=sha_file(db), bytes=db.stat().st_size)
            source_dir = ws
        elif o.url:
            if not o.sha256:
                raise ValueError('--url requires --sha256 from trusted publication report/sidecar')
            tmp = Path(tempfile.mkdtemp(prefix='kb3-bootstrap-'))
            arch = tmp / 'TERRALAB-KNOWLEDGE-BASE-3-FINAL.zip'
            req = urllib.request.Request(o.url, headers={'User-Agent': 'TerraLab-KB3-bootstrap/1'})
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
            o.archive = arch
            source = dict(mode='url', url=o.url, sha256=got, bytes=arch.stat().st_size)
        if 'source' not in source or o.archive:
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
                        raise ValueError('--workdir must be empty/new')
                    db = safe_extract(arch, o.workdir); keep = True
                else:
                    if tmp is None: tmp = Path(tempfile.mkdtemp(prefix='kb3-bootstrap-'))
                    db = safe_extract(arch, tmp / 'extracted'); keep = False
                source = dict(mode='archive', path=str(arch), sha256=got, bytes=arch.stat().st_size,
                              workdir=str(db.parent), kept=keep)
                tools_home = db.parent; source_dir = db.parent
            else:
                db = Path(o.db).resolve(); tools_home = HOME; source_dir = None
                source = dict(mode='db', path=str(db), sha256=sha_file(db), bytes=db.stat().st_size)
        info = verify_db(db)
        hits, hit_ids = run_search(tools_home, db, o.query)
        ctx = run_context(tools_home, db, o.task, o.profile, o.out_context, o.budget_kib)
        out = dict(status='OK', kb_version='3', expected_baseline=EXPECTED_BASELINE, source=source,
                   database=info, smoke=dict(query=o.query, hits=hits, sample_ids=hit_ids),
                   context=dict(task=o.task, profile=o.profile, path=ctx['path'], bytes=ctx.get('bytes'),
                                archive_bytes=ctx.get('archive_bytes'), total_parts=ctx.get('total_parts', 1),
                                sha256=ctx['sha256'], categories=ctx.get('categories')),
                   notes=['Read-only KB3 use; canonical source SQLite/archive was not modified.',
                          'UE/Win64/GPU/hardware reruns are NOT_RUN in KB3; CE1 reported statuses remain reported.',
                          'TERRALAB-GRAND-RESEARCH-2 results are not yet confirmed/imported.'])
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
