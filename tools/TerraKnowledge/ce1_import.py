"""Read-only verification and deterministic ingestion of TERRALAB-CONVERGENCE-ENGINE-INTEGRATION-1.

The source archive is never modified.  The script verifies SHA256/CRC/manifest, stages a
sanitized technical mirror under research/terralab-convergence-engine-1/, optionally stages
the CE1 source snapshot and tools from the technical mirror commit, performs an independent
artifact audit (CSV recomputation, DriveCompare, SHA checks) and writes
knowledge/ce1-import.json for the rebuildable SQLite projection.

It never executes archive content and never touches project/Source production mirror files.
"""
import argparse, collections, csv, hashlib, io, json, math, os, re, shutil, subprocess, sys, zipfile
from pathlib import Path

HOME = Path(__file__).resolve().parent
ROOT = HOME.parents[1]
MIRROR = 'research/terralab-convergence-engine-1'
ARCHIVE_NAME = 'TERRALAB-CE1-KNOWLEDGE-DELTA.zip'
ARCHIVE_SHA = '211be9867cf75e98229bd7b48432c1c83980ad379fba8a7520cdbe5a3a810f01'
ARCHIVE_BYTES = 560461
PRODUCTION = '877a84ad77f8194a78be740f8e2af65b0dfa2d9d'
CE1_SOURCE = '0a782ca4716f48515d4dc30dca5b12b5ae1c0a74'
CE1_MIRROR = '9f2ac7b475abfb52f2adc25c0fa8fc7a706ea1b7'
CE1_PACKAGE = 'd3365641f6367f422f3fec48f428a227b3bda5ed'
KB2_COMMIT = 'a38a5179b2fc75226c0cd6144789e0c3948873dc'
KB2_SOURCE = 'a38a5179b2fc75226c0cd6144789e0c3948873dc'
PINNED = '0c4a83f4f4d2c227c5c6eacb695287c810329f9a'
SENSITIVE = re.compile(r'(?i)\b[a-z]:[\\/](?:Users|Temp|Windows|Program Files)[\\/]|/home/\w+/|[\w.%-]+@[\w.-]+\.[a-z]{2,}|\b(?:ghp_|github_pat_|AKIA)[a-z0-9_]{14,}|-----BEGIN (?:RSA |EC )?PRIVATE KEY')
SYSTEM_TAGS = {
    'CE1-01': ['WMS', 'FRAME', 'SNAPSHOT'], 'CE1-02': ['WMS', 'INDEX', 'PERSISTENCE'],
    'CE1-03': ['WMS', 'LEASE', 'PERSISTENCE'], 'CE1-04': ['MATTER', 'CHEMISTRY', 'HEAT'],
    'CE1-05': ['ENTHALPY', 'CONDUCTIVITY', 'HEAT'], 'CE1-06': ['FIELDS', 'CHARGE', 'AM'],
    'CE1-07': ['SPF', 'CATALOG'], 'CE1-08': ['ARS', 'WGS'],
    'CE1-09': ['K5', 'CASCADE', 'SIM'], 'CE1-10': ['SPH', 'SIMLOAD', 'SIM'],
    'CE1-11': ['SMS', 'CHAOS', 'SLICE', 'FRACTURE'], 'CE1-12': ['LAB', 'CONTROLS', 'PLAYER'],
    'CE1-13': ['WMS', 'WGS', 'SPH', 'CHEMISTRY'], 'CE1-14': ['THERMAL', 'BUOYANCY', 'WORKSHOP'],
    'CE1-15': ['SMS', 'SUPPORT', 'FRACTURE'], 'CE1-16': ['VEGETATION', 'PERSISTENCE'],
    'CE1-17': ['STEAMDRIVE', 'ADAPTIVE_TIME', 'HEAT'],
}


def sha_bytes(b):
    return hashlib.sha256(b).hexdigest()


def dump(obj):
    return json.dumps(obj, ensure_ascii=False, sort_keys=True, separators=(',', ':'), allow_nan=False)


def safe_member(name):
    if not name or name.startswith('/') or '\\' in name or any(p in ('', '.', '..') for p in name.split('/')):
        raise ValueError('unsafe archive member ' + repr(name))
    return name


def verify_archive(path):
    path = Path(path)
    raw = path.read_bytes()
    got = sha_bytes(raw)
    if got != ARCHIVE_SHA:
        raise ValueError(f'archive SHA256 mismatch: {got}')
    if len(raw) != ARCHIVE_BYTES:
        raise ValueError(f'archive size mismatch: {len(raw)}')
    with zipfile.ZipFile(path) as z:
        bad = z.testzip()
        if bad is not None:
            raise ValueError('archive CRC error: ' + bad)
        names = z.namelist()
        if len(names) != len(set(names)):
            raise ValueError('duplicate archive member names')
        for n in names:
            safe_member(n)
    return dict(name=path.name, sha256=got, bytes=len(raw), members=len(names), crc_ok=True)


def nearest_rank(vals, p):
    vals = sorted(vals)
    return vals[max(0, math.ceil(p * len(vals)) - 1)]


def compare_profiles(slow_path, fast_path, hz_slow=30, hz_fast=60):
    def load(p, hz):
        with open(p, encoding='utf-8-sig', newline='') as f:
            rows = list(csv.DictReader(f))
        if len(rows) != hz * 24:
            raise ValueError(f'{hz} Hz: expected {hz*24} frames')
        for i, row in enumerate(rows):
            if (int(row['scenario']), int(row['frame'])) != divmod(i, hz * 6):
                raise ValueError(f'out of order at row {i}')
        return rows
    a, b = load(slow_path, hz_slow), load(fast_path, hz_fast)
    out = dict(samples=len(a), sha256=[sha_bytes(Path(slow_path).read_bytes()), sha_bytes(Path(fast_path).read_bytes())])
    for key in ('drive_J', 'work_J', 'backlog_s', 'water_kg'):
        diffs = [abs(float(x[key]) - float(y[key])) for x, y in zip(a, b[::2])]
        out[key] = dict(max_delta=max(diffs), at_30hz_frame=diffs.index(max(diffs)),
                        last_aligned=[float(a[-1][key]), float(b[-2][key])],
                        last_recorded=[float(a[-1][key]), float(b[-1][key])])
    out['drive_match_at_csv_precision'] = all(out[k]['max_delta'] == 0 for k in ('drive_J', 'work_J'))
    return out


def audit_archive(path, mirror_dir=None):
    info = verify_archive(path)
    z = zipfile.ZipFile(path)
    D = lambda n: json.loads(z.read(n).decode('utf-8'))
    # checksum and manifest validation
    sums = {}
    for line in z.read('SHA256SUMS').decode('utf-8').splitlines():
        h, n = line.split('  ', 1)
        sums[n] = h
    bad_sums = [n for n, h in sums.items() if n not in z.namelist() or sha_bytes(z.read(n)) != h]
    man = D('MANIFEST.json')
    bad_manifest = [n for n, h in man['sha256'].items() if n not in z.namelist() or sha_bytes(z.read(n)) != h]
    # editor
    fe, be = D('evidence/final-editor.json'), D('evidence/baseline-editor.json')
    final_tests = fe['tests']
    final_ok = len(final_tests) == 227 and fe['passed'] == 227 and fe['total'] == 227 and not fe['failures'] \
        and all(isinstance(v, dict) and v.get('state') == 'Success' and v.get('errors') == 0 for v in final_tests.values())
    baseline_tests = be['tests']
    baseline_ok = len(baseline_tests) == 79 and be['passed'] == 79 and be['total'] == 79 and not be['failures'] \
        and all(isinstance(v, dict) and v.get('state') == 'Success' for v in baseline_tests.values())
    # client attempts
    client = D('evidence/client.json')
    client_fail = [dict(label=x['label'], case=x.get('case'), test=x.get('test'), passed=x.get('passed'))
                   for x in client if not x.get('passed')]
    # results / coverage
    results = D('evidence/results.json')
    # profiles and CSV recomputation
    profiles = D('evidence/profiles.json')
    rr = D('RESEARCH-RESULT.json')
    reported_metrics = {m['run']: m['metrics'] for m in rr.get('measurements', [])}
    profile_stats = {}
    csv_files = {}
    for p in profiles:
        label = p['label']
        csv_name = 'evidence/' + label + '.csv'
        if csv_name not in z.namelist():
            profile_stats[label] = dict(error='missing csv')
            continue
        raw = z.read(csv_name)
        csv_files[label] = dict(path=csv_name, sha256=sha_bytes(raw), bytes=len(raw))
        rows = list(csv.DictReader(io.StringIO(raw.decode('utf-8'))))
        stats = {}
        for key in ('wall_ms', 'GT_ms', 'GPU_ms', 'RAM_MiB', 'backlog_s', 'water_kg', 'ars_us', 'live'):
            if key not in rows[0]:
                continue
            vals = [float(r[key]) for r in rows if r.get(key) not in (None, '')]
            stats[key] = dict(p50=nearest_rank(vals, .5), p95=nearest_rank(vals, .95),
                              p99=nearest_rank(vals, .99), max=max(vals))
        if 'save_ms' in rows[0]:
            stats['save_ms_max'] = max(float(r['save_ms']) for r in rows)
            stats['save_events'] = sum(1 for r in rows if float(r['save_ms']) > 0)
        max_wall_idx = max(range(len(rows)), key=lambda i: float(rows[i]['wall_ms']))
        stats['peak_wall'] = dict(value=float(rows[max_wall_idx]['wall_ms']),
                                  scenario=rows[max_wall_idx].get('scenario'), frame=rows[max_wall_idx].get('frame'))
        # compare with reported measurements at report rounding (5 decimals except water)
        mismatches = []
        rp = reported_metrics.get(label, {})
        for k, got in stats.items():
            if k in ('save_ms_max', 'save_events', 'peak_wall') or k not in rp:
                continue
            for stat in ('p50', 'p95', 'p99', 'max'):
                ov = rp[k].get(stat)
                if ov is None:
                    continue
                tol = 0.01 if k == 'water_kg' else 0.00001
                if abs(ov - got[stat]) > tol:
                    mismatches.append(dict(metric=k, stat=stat, recomputed=got[stat], reported=ov))
        profile_stats[label] = dict(frames=len(rows), csv_sha256=csv_files[label]['sha256'],
                                    stats=stats, mismatches=mismatches,
                                    frames_match=(len(rows) == p['frames']))
    # DriveCompare: run shipped tool on archive CSVs in a temp dir
    pair_results = {}
    if mirror_dir and (Path(mirror_dir) / 'TOOLS/ce1/DriveCompare.py').is_file():
        import tempfile
        with tempfile.TemporaryDirectory() as td:
            td = Path(td)
            for label in ('Fixed30', 'Fixed60', 'Pair30', 'Pair60'):
                (td / (label + '.csv')).write_bytes(z.read('evidence/' + label + '.csv'))
            tool = Path(mirror_dir) / 'TOOLS/ce1/DriveCompare.py'
            for name, a, b in (('baseline_fixed', 'Fixed30', 'Fixed60'), ('paired', 'Pair30', 'Pair60')):
                p = subprocess.run([sys.executable, str(tool), str(td / (a + '.csv')), str(td / (b + '.csv'))],
                                   capture_output=True, text=True, encoding='utf-8')
                try:
                    out = json.loads(p.stdout)
                except Exception:
                    out = dict(raw=p.stdout, error=p.stderr)
                pair_results[name] = dict(returncode=p.returncode, result=out)
    else:
        pair_results['baseline_fixed'] = dict(returncode=1 if not compare_profiles_bytes(z.read('evidence/Fixed30.csv'), z.read('evidence/Fixed60.csv'))['drive_match_at_csv_precision'] else 0,
                                              result=compare_profiles_bytes(z.read('evidence/Fixed30.csv'), z.read('evidence/Fixed60.csv')))
        pair_results['paired'] = dict(returncode=0 if compare_profiles_bytes(z.read('evidence/Pair30.csv'), z.read('evidence/Pair60.csv'))['drive_match_at_csv_precision'] else 1,
                                      result=compare_profiles_bytes(z.read('evidence/Pair30.csv'), z.read('evidence/Pair60.csv')))
    # source hashes vs staged snapshot
    source_inventory = None
    inv_path = (Path(mirror_dir) / 'SOURCE-INVENTORY.json') if mirror_dir else None
    if inv_path and inv_path.is_file():
        source_inventory = json.loads(inv_path.read_text(encoding='utf-8'))
        source_map = {x['production_path']: x['sha256'] for x in source_inventory.get('files', [])}
    else:
        source_map = {}
    source_checks = []
    for r in results:
        expected = r['sha256']
        got = source_map.get(r['source']) if source_map else None
        source_checks.append(dict(id=r['id'], source=r['source'], claimed_sha256=expected,
                                  snapshot_sha256=got, match=(got == expected) if got else None))
    # index evidence files
    index_text = {n: z.read(n).decode('utf-8') for n in ('INDEX-1M.txt', 'INDEX-FAULT.txt', 'INDEX-READBACK.txt')}
    delta = D('delta.json')
    findings = [
        dict(id='editor-227', severity='info', statement='final-editor.json contains 227/227 Success tests; baseline 79/79 is a subset.'),
        dict(id='client-37-of-39', severity='caution',
             statement='client.json records 39 Win64/editor runtime attempts: 37 passed and 2 failed initially (Full-Win60, Full-WinSupport); both fixtures were corrected and rerun successfully per TEST-REPORT.md.'),
        dict(id='save-latency-scope', severity='caution',
             statement='82.572 -> 15.024 ms compares synchronous baseline save_ms (including write) with async Full-WholeWorld game-thread capture only; background worker/serialize/poll and window max 35.357 ms are separate.'),
        dict(id='wms-1m-scope', severity='caution',
             statement='The 1,000,000-record result is a standalone Windows exact-dedup receipt index (publish 20.238 s, reopen 2.376 s, peak WS 18.08 MiB); it is not a million full game saves and not a durable physical transaction journal.'),
        dict(id='status-scope', severity='caution',
             statement='CE1 reports VERIFIED_IN_ENGINE for 16 results and STANDALONE_TESTED for CE1-02. This audit verified artifacts and hashes only; independent UE/Win64/GPU rerun is NOT_RUN.'),
        dict(id='post-cut-peak', severity='open',
             statement='Full-WholeWorld peak wall_ms 87.4307 occurs at scenario 3 frame 33, near the cut aftermath, while the save capture at frame 120 is 15.0243 ms; post-cut peak remains to localize.'),
        dict(id='support-neighbor-gap', severity='open',
             statement='CE1 cut profile reports CE1_SUPPORT targets=0 delivered=0; dedicated SupportInput stand and WakeCascade synthetic tests do not prove delivery to a concrete neighbor of the cut granite.'),
    ]
    return dict(
        archive=info, archive_sha256=info['sha256'], archive_bytes=info['bytes'],
        checksums=dict(sha256sums_checked=len(sums), sha256sums_bad=bad_sums,
                       manifest_checked=len(man['sha256']), manifest_bad=bad_manifest),
        knowledge_delta=dict(schema=delta.get('schema'), agent=delta.get('agent'), baseline=delta.get('baseline'),
                             current=delta.get('current'), knowledge=delta.get('knowledge'),
                             campaign=delta.get('campaign'), items=len(delta.get('items', [])),
                             item_ids=[x['id'] for x in delta.get('items', [])]),
        editor=dict(baseline=dict(passed=be['passed'], total=be['total'], tests=len(baseline_tests), ok=baseline_ok),
                    final=dict(passed=fe['passed'], total=fe['total'], tests=len(final_tests), ok=final_ok,
                               new_vs_baseline=len(set(final_tests) - set(baseline_tests)),
                               revision=fe['revision'], run=fe['run']),
                    baseline_subset_final=set(baseline_tests) <= set(final_tests)),
        client=dict(attempts=len(client), passed=sum(1 for x in client if x.get('passed')),
                    failed=len(client_fail), failed_attempts=client_fail),
        results=dict(count=len(results), ids=[r['id'] for r in results],
                     reported_status={r['id']: r['status'] for r in results},
                     evidence_type={r['id']: r['evidence'] for r in results}),
        profiles=profile_stats, csv_files=csv_files,
        pair_compare=pair_results,
        source_checks=source_checks,
        source_all_match=all(x['match'] for x in source_checks) if source_checks else None,
        index_evidence=index_text,
        verification=rr.get('verification') if 'verification' in rr else D('evidence/verification.json'),
        findings=findings,
    )


def compare_profiles_bytes(slow_bytes, fast_bytes):
    import tempfile
    with tempfile.TemporaryDirectory() as td:
        a = Path(td) / 'a.csv'; b = Path(td) / 'b.csv'
        a.write_bytes(slow_bytes); b.write_bytes(fast_bytes)
        return compare_profiles(a, b)


def stage_archive(path, root):
    root = Path(root)
    dest = root / MIRROR
    dest.mkdir(parents=True, exist_ok=True)
    entries = []
    with zipfile.ZipFile(path) as z:
        for info in z.infolist():
            if info.is_dir():
                continue
            rel = safe_member(info.filename)
            raw = z.read(rel)
            try:
                text = raw.decode('utf-8')
            except UnicodeDecodeError:
                text = None
            clean = SENSITIVE.sub('sanitized/', text) if text is not None else None
            dst = dest / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            if clean is not None:
                dst.write_text(clean, encoding='utf-8', newline='\n')
                out_bytes = clean.encode('utf-8')
            else:
                dst.write_bytes(raw)
                out_bytes = raw
            entries.append(dict(path=rel, sha256=sha_bytes(raw), mirror_sha256=sha_bytes(out_bytes),
                                bytes=len(raw), sanitized=(clean != text) if clean is not None else False))
    inv = dict(archive=dict(name=ARCHIVE_NAME, sha256=ARCHIVE_SHA, bytes=ARCHIVE_BYTES),
               campaign='TERRALAB-CONVERGENCE-ENGINE-INTEGRATION-1', kb2_commit=KB2_COMMIT,
               production_baseline=PRODUCTION, source_commit=CE1_SOURCE, package_commit=CE1_PACKAGE,
               mirror_commit=CE1_MIRROR, entries=entries,
               sanitized_files=sum(1 for e in entries if e['sanitized']))
    (dest / 'ARCHIVE-INVENTORY.json').write_text(json.dumps(inv, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
    return inv


def git_show(repo, rev, path):
    p = subprocess.run(['git', '-C', str(repo), 'show', f'{rev}:{path}'], capture_output=True)
    if p.returncode != 0:
        return None
    return p.stdout


def stage_source_snapshot(root, source_repo, archive, source_rev=CE1_SOURCE, mirror_rev=CE1_MIRROR):
    root = Path(root); dest = root / MIRROR
    diff = subprocess.run(['git', '-C', str(source_repo), 'diff', '--name-only', f'{PRODUCTION}..{source_rev}', '--', 'Game/Source'],
                          capture_output=True, text=True, encoding='utf-8', check=True).stdout.splitlines()
    with zipfile.ZipFile(archive) as z:
        result_sources = sorted({r['source'] for r in json.loads(z.read('evidence/results.json')) if r.get('source')})
    wanted = sorted({x.strip() for x in diff if x.strip()} | set(result_sources))
    files = []
    for text in wanted:
        raw = git_show(source_repo, source_rev, text)
        if raw is None:
            raise ValueError('missing source in commit ' + text)
        mirror_path = 'project/Source/' + text[len('Game/Source/'):] if text.startswith('Game/Source/') else text
        mirror_raw = git_show(source_repo, mirror_rev, mirror_path)
        if mirror_raw is not None and sha_bytes(mirror_raw) != sha_bytes(raw):
            raise ValueError('source/mirror mismatch ' + text)
        dst = dest / 'SOURCE-CHANGES' / mirror_path
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(raw)
        files.append(dict(production_path=text, mirror_path=(Path(MIRROR) / 'SOURCE-CHANGES' / mirror_path).as_posix(),
                          sha256=sha_bytes(raw), bytes=len(raw), source_commit=source_rev,
                          technical_mirror_commit=mirror_rev,
                          changed_since_production_baseline=(text in diff),
                          matches_mirror=sha_bytes(mirror_raw) if mirror_raw is not None else None))
    # stage tools/ce1 from mirror for independent DriveCompare/ReceiptAudit reproducibility
    tool_names = subprocess.run(['git', '-C', str(source_repo), 'ls-tree', '-r', '--name-only', mirror_rev, 'tools/ce1'],
                                capture_output=True, text=True, encoding='utf-8', check=True).stdout.splitlines()
    tools = []
    for name in sorted(x.strip() for x in tool_names if x.strip()):
        raw = git_show(source_repo, mirror_rev, name)
        if raw is None:
            continue
        rel = name[len('tools/ce1/'):]
        dst = dest / 'TOOLS/ce1' / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(raw)
        tools.append(dict(path=(Path(MIRROR) / 'TOOLS/ce1' / rel).as_posix(), sha256=sha_bytes(raw), bytes=len(raw),
                          source_commit=mirror_rev))
    inv = dict(source_revision=source_rev, mirror_revision=mirror_rev, production_baseline=PRODUCTION,
               changed_files=len(files), files=files, tools=tools)
    (dest / 'SOURCE-INVENTORY.json').write_text(json.dumps(inv, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
    return inv


def build_import(root, audit):
    root = Path(root); mirror = root / MIRROR
    z = zipfile.ZipFile(Path(audit.get('_archive_path', ''))) if audit.get('_archive_path') else None
    def read_mirror(rel):
        return (mirror / rel).read_text(encoding='utf-8')
    D = lambda rel: json.loads(read_mirror(rel))
    results = D('evidence/results.json')
    delta = D('KNOWLEDGE-DELTA.json')
    task = D('RESEARCH-TASK.json')
    result_doc = D('RESEARCH-RESULT.json')
    progress = D('PROGRESS.json')
    contract_delta = D('CONTRACT-DELTA.json')
    frontier_delta = D('RESEARCH-FRONTIER-DELTA.json')
    owner_delta = D('OWNER-DECISIONS-DELTA.json')
    candidates_doc = D('CANDIDATES.json')
    sysdeps = D('SYSTEM-DEPENDENCIES.json')
    final_editor = D('evidence/final-editor.json')
    client = D('evidence/client.json')
    profiles = D('evidence/profiles.json')
    manifest = D('MANIFEST.json')
    facts, edges, conflicts = [], [], []
    M = MIRROR + '/'

    def add(id, kind, title, systems, data, files, proof='ce1-report', trust='reported',
            scope='historical', section=None, line=1):
        files = [f if f.startswith(('research/', 'project/', 'knowledge/')) else M + f for f in files]
        facts.append(dict(id=id, kind=kind, title=title, systems=sorted(set(systems)), data=data,
                          files=files, proof=proof, trust=trust, scope=scope,
                          section=section or ('line:' + str(line)), line=line, last=line))

    # 1. main 17 results + experiment + system + contract records
    for r in results:
        rid = r['id']; tags = SYSTEM_TAGS[rid]
        claim = r['claim']
        data = dict(campaign='CE1', result_id=rid, stage=r['stage'], systems=r['systems'],
                    source_commit=r['commit'], source=r['source'], source_sha256=r['sha256'],
                    evidence_type=r['evidence'], reported_status=r['status'],
                    audit_status='ARTIFACT_AUDIT_CONFIRMED_UE_RERUN_NOT_RUN' if r['evidence'] != 'standalone-production' else 'ARTIFACT_AUDIT_CONFIRMED_STANDALONE_RERUN_NOT_RUN',
                    independent_rerun='NOT_RUN', claim=claim, contracts=r['contracts'], tests=r['tests'],
                    measurements=r['measurements'], limitations=r['limitations'],
                    dependencies=r['dependencies'], conflicts=r['conflicts'],
                    owner_decisions=r['owner_decisions'], evidence_revision=r['evidence_revision'],
                    integration_present=(r['status'] == 'VERIFIED_IN_ENGINE'),
                    production_merge_status='CE1 integration branch / source commit 0a782ca; master unchanged by KB3')
        add('ce1-result:' + rid, 'results', rid + ' ' + claim, tags + ['CE1'], data,
            ['evidence/results.json', 'INTEGRATION-STATUS.csv', r['measurements']])
        add('ce1-experiment:' + rid, 'experiments', rid + ' experiment: ' + claim, tags + ['CE1'],
            dict(campaign='CE1', stage=r['stage'], source_commit=r['commit'], evidence_type=r['evidence'],
                 reported_status=r['status'], tests=r['tests'], measurements=r['measurements'],
                 limitations=r['limitations'], rerun_scope='artifact audit only; UE/Win64/GPU rerun NOT_RUN'),
            ['evidence/results.json', 'TEST-REPORT.md', 'PERFORMANCE-REPORT.md'])
        add('ce1-system:' + rid, 'systems', rid + ' ' + r['systems'], tags + ['CE1'],
            dict(name=rid, systems=r['systems'], functions=[claim], contracts=r['contracts'],
                 tests=r['tests'], measurements=r['measurements'], limitations=r['limitations'],
                 dependencies=r['dependencies'], integration_status=r['status'],
                 evidence_type=r['evidence'], source=r['source'], source_sha256=r['sha256'],
                 independent_rerun='NOT_RUN'),
            ['INTEGRATION-STATUS.csv', 'SYSTEM-DEPENDENCIES.json', 'evidence/results.json'])
        add('ce1-contract:' + rid, 'contracts', 'CE1 contract ' + rid + ': ' + r['contracts'], tags + ['CE1'],
            dict(contract_id=rid, systems=r['systems'], scope=r['contracts'], limit=r['limitations'],
                 authority='CE1 implementation/test contract; owner policy unchanged',
                 owner_decisions=r['owner_decisions'], status=r['status'], source_commit=r['commit'],
                 source=r['source'], source_sha256=r['sha256'], implementation_present=(r['status'] == 'VERIFIED_IN_ENGINE'),
                 independent_rerun='NOT_RUN'),
            ['CONTRACT-DELTA.json', 'evidence/results.json'], trust='reported')
        edges.append(['ce1-system:' + rid, 'DEPENDS_ON', 'CE1', 'declared'])
        for t in tags:
            if t not in ('CE1', 'SNAPSHOT', 'INDEX', 'LEASE', 'MATTER', 'CHEMISTRY', 'ENTHALPY',
                         'CONDUCTIVITY', 'FIELDS', 'CHARGE', 'CATALOG', 'CASCADE', 'SLICE', 'LAB',
                         'CONTROLS', 'THERMAL', 'BUOYANCY', 'WORKSHOP', 'SUPPORT', 'VEGETATION',
                         'PERSISTENCE', 'STEAMDRIVE', 'ADAPTIVE_TIME', 'FRAME'):
                edges.append(['ce1-system:' + rid, 'DEPENDS_ON', t, 'declared'])
        edges.append(['ce1-contract:' + rid, 'IMPLEMENTS', 'ce1-system:' + rid, 'declared'])
        for t in r['tests']:
            edges.append(['ce1-result:' + rid, 'VALIDATES', t, 'declared'])

    # 2. all 227 editor tests + 39 client attempts
    for name, val in sorted(final_editor['tests'].items()):
        tags = sorted(set(re.findall(r'(?:Game|WMS|CE1)\.([A-Za-z0-9]+)', name)))
        add('ce1-editor-test:' + name, 'tests', name, tags + ['CE1'],
            dict(actual='Success', state=val.get('state'), errors=val.get('errors'), warnings=val.get('warnings'),
                 environment='UE 5.8.4 GameEditor Win64', source='evidence/final-editor.json',
                 revision=final_editor['revision'], run=final_editor['run'],
                 report_sha256=final_editor['report_sha256'], log_sha256=final_editor['log_sha256'],
                 build_sha256=final_editor['build_sha256'], independent_rerun='NOT_RUN'),
            ['evidence/final-editor.json'], proof='ue-automation', trust='reported', section='test:' + name)
    reruns = {'Full-Win60': ['Fixed60', 'Real60', 'Pair60'], 'Full-WinSupport': ['Full-Stand', 'Full-Stand repeat']}
    for x in client:
        label = x['label']; case = x.get('case', 'report0')
        tags = sorted(set(x['test'].split('.')))[:4]
        add('ce1-client:' + label + ':' + case, 'tests', label + ' ' + x['test'], tags + ['CE1'],
            dict(actual=('PASS' if x.get('passed') else 'FAIL_INITIAL'), passed=bool(x.get('passed')),
                 test=x['test'], revision=x.get('revision'), rtx3060_d3d12=x.get('rtx3060_d3d12'),
                 report_sha256=x.get('report'), log_sha256=x.get('log'),
                 rerun_after_fix=reruns.get(label) if not x.get('passed') else None,
                 independent_rerun='NOT_RUN'),
            ['evidence/client.json'], proof='ce1-client-report', trust='reported',
            section='client:' + label + ':' + case)

    # 3. performance profiles (recomputed from CSV) + 1M standalone index
    for p in profiles:
        label = p['label']; ps = audit['profiles'].get(label, {})
        add('ce1-perf:' + label, 'performance', 'CE1 runtime profile ' + label, ['CE1', 'PERFORMANCE'],
            dict(campaign='CE1', profile=label, revision=p['revision'], frames=p['frames'], command=p['command'],
                 phases=p.get('phases'), events=p.get('events'), csv_sha256=p.get('csv_sha256'),
                 recomputed=ps.get('stats'), frames_match=ps.get('frames_match'),
                 recompute_mismatches=ps.get('mismatches', []),
                 interpretation='Measured on RTX 3060 Laptop / i5-10200H / 32 GiB / Win64 D3D12 1280x720 offscreen; not FPS guarantee.',
                 independent_rerun='NOT_RUN'),
            ['evidence/' + label + '.csv', 'evidence/profiles.json', 'PERFORMANCE-REPORT.md'],
            proof='ce1-evidence-csv', trust='reported')
    add('ce1-perf:index-1m', 'performance', 'CE1 standalone exact-dedup index 1M receipts', ['CE1', 'WMS', 'INDEX', 'PERSISTENCE'],
        dict(campaign='CE1', scope='standalone Windows C++ receipt index, monotonic keys, retry on Busy',
             submitted=1000000, published=1000000, failed=0, retryable=1270, batches=62,
             peak_queue=32768, peak_queue_bytes=4456448, merges=1, maintenance_errors=0,
             write_ms=20237.6, reopen_ms=2376.14, disk=1000000, peak_working_set_bytes=18960384,
             readback='INDEX-READBACK.txt PASS 1,000,000 records, 30 active segments',
             not_run=['10M rows', 'random key distribution', 'media power loss', 'hardware fault',
                      'full game saves at 1M scale', 'durable individual physical transaction journal'],
             interpretation='Derived frame/effect receipt index only; not authoritative heat ledger.'),
        ['INDEX-1M.txt', 'INDEX-FAULT.txt', 'INDEX-READBACK.txt', 'evidence/results.json'],
        proof='ce1-evidence-text', trust='reported')

    # 4. limitations / defects and reassessment of old save-stall defect
    add('ce1-reassessment:DEFECT-042', 'defects', 'DEFECT-042 reassessed: save capture reduced, full-save and post-cut peaks remain', ['WMS', 'FRAME', 'CE1'],
        dict(severity='P1', status='PARTIALLY_MITIGATED_REMAINDER_OPEN',
             previous_observed='82.572 / 81.3138 ms inclusive synchronous save call',
             new_observed='async game-thread capture 13.504-16.456 ms (Full-WholeWorld 15.0243 ms); window max 35.357 ms; full-save background costs separate',
             supersedes='DEFECT-042', remaining=['post-cut peak 87.4307 ms at scenario 3 frame 33',
             'background ledger/serialize/poll 49-206 ms', 'no power-loss guarantee during volume failure',
             'object preparation/serialization on game thread remains']),
        ['PERFORMANCE-REPORT.md', 'evidence/Full-WholeWorld.csv', 'evidence/results.json'])
    edges.append(['ce1-reassessment:DEFECT-042', 'SUPERSEDES', 'DEFECT-042', 'declared'])
    limitations = [
        ('CE1-L01', 'Durable individual physical transaction journal B->A remains blocked', ['WMS', 'FRAME', 'HEAT', 'MATTER', 'CE1'],
         'Derived frame receipts cannot acknowledge individual heat effects across restarts; owner must approve operation IDs, saturation policy and journal/effect reconciliation.'),
        ('CE1-L02', 'Post-cut frame peak not localized', ['SMS', 'SLICE', 'K5', 'CE1'],
         'Full-WholeWorld max wall_ms 87.4307 at scenario 3 frame 33 near cut aftermath; save capture at frame 120 is 15.0243 ms.'),
        ('CE1-L03', 'Concrete support-neighbor delivery not proven for cut granite', ['SMS', 'SUPPORT', 'K5', 'CE1'],
         'CE1_SUPPORT verts=1 targets=0 delivered=0; dedicated SupportInput stand and 50k fair-wake graph do not prove a concrete neighbor wake chain.'),
        ('CE1-L04', '1M receipt scale limits', ['WMS', 'INDEX', 'CE1'],
         '1M monotonic keys standalone only; 10M, random distribution, media power loss, hardware fault and rebuild-from-arbitrary-journal not run; full game save not tested.'),
        ('CE1-L05', 'Universal material palette not implemented', ['CATALOG', 'SPF', 'MATTER', 'CE1'],
         'Only pinned catalog consumer/projection and concrete samples/workshop batches; no unrestricted placement of arbitrary catalog materials, no independent source of truth.'),
        ('CE1-L06', '30-minute stability soak not run', ['SPH', 'SIMLOAD', 'SIM', 'CE1'],
         '720/1440-frame profiles only; owner runs long soak separately; no long-term stability claim.'),
        ('CE1-L07', 'No general multiphysics or FPS-invariance proof', ['FIELDS', 'RUNES', 'MATTER', 'HEAT', 'CE1'],
         'Specific pair/contact scenarios verified; no joint proof for arbitrary rune/material/contact composition, all frequencies or distant regions.'),
        ('CE1-L08', 'Legacy path keys and two-phase scope limited', ['MATTER', 'HEAT', 'RUNES', 'CE1'],
         'Tagged reserve/finalize is test-only; ordinary contact reaction still uses legacy policy and no arbitrary constant keys.'),
        ('CE1-L09', 'Post-cut support/fracture solver scope', ['SMS', 'FRACTURE', 'CE1'],
         'No new FEM/PD; arbitrary assembly support loss and cascading loaded structures not proven; only dedicated stand and stored remote fire progression.'),
    ]
    for lid, title, tags, detail in limitations:
        add('ce1-defect:' + lid, 'defects', 'CE1 limitation ' + lid + ': ' + title, tags,
            dict(campaign='CE1', severity='LIMITATION', finding_status='OPEN_OR_NOT_RUN', observed=detail,
                 evidence='LIMITATIONS.md / evidence/results.json', acceptance='Requires separately scoped owner-approved test.'),
            ['LIMITATIONS.md', 'evidence/results.json'])

    # 5. task, owner questions, candidates, frontier updates
    add('ce1-task:TERRALAB-CONVERGENCE-ENGINE-INTEGRATION-1', 'tasks',
        'TERRALAB-CONVERGENCE-ENGINE-INTEGRATION-1', ['CE1', 'WMS', 'HEAT', 'SPH', 'SMS', 'FIELDS'],
        dict(goal='Integrate compatible IMP2 candidates in L_TerraLab while preserving authority and defaults.',
             status='PARTIAL', campaign='CE1', base=PRODUCTION, source_commit=CE1_SOURCE, package_commit=CE1_PACKAGE,
             knowledge_commit=KB2_COMMIT, branch='integration/terralab-convergence-engine-1',
             stage_states={k: v['state'] for k, v in progress['stages'].items()},
             acceptance='Validated task/result/delta; fresh KB2 copy zero conflicts; duplicate recognised; independent artifact audit by KB3 confirms hashes and recomputation; UE/Win64/GPU rerun NOT_RUN.',
             required=['RESEARCH-TASK.json', 'RESEARCH-RESULT.json', 'evidence/results.json'],
             knowledge=['CE1'], environment='Windows 11, UE 5.8.4 GameEditor/Win64 D3D12, RTX 3060 Laptop; KB3 Linux sandbox read-only artifact audit',
             test='ce1-result:CE1-01..17', return_files=['knowledge/ce1-import.json']),
        [M + 'RESEARCH-TASK.json', M + 'RESEARCH-RESULT.json', M + 'PROGRESS.json'])
    add('ce1-frontier:linux-only-research', 'frontier', 'CE1 frontier update: linux-only research remains open', ['CE1', 'RESEARCH'],
        dict(campaign='CE1', prior='OPEN', ce1='BLOCKED', scope='No new Linux replication in CE1? CE1 used Windows; KB3 runs Linux-sandbox artifact checks only.',
             status='BLOCKED', requires_windows=False, requires_ue=False, requires_gpu=False, independent_linux_only=True),
        ['RESEARCH-FRONTIER-DELTA.json', 'LIMITATIONS.md'])
    for item in frontier_delta['items']:
        add('ce1-frontier-update:' + item['id'], 'frontier', 'CE1 frontier update: ' + item['id'], ['CE1', 'RESEARCH'],
            dict(campaign='CE1', old_frontier_id=item['id'], prior=item['prior'], ce1=item['ce1'], scope=item['scope'],
                 status=item['ce1'], requires_windows=('windows' in item['id']), requires_ue=('ue' in item['id'] or 'ue-uht' in item['id']),
                 requires_gpu=('gpu' in item['id']), independent_linux_only=('linux' in item['id'])),
            ['RESEARCH-FRONTIER-DELTA.json'])
        edges.append(['ce1-frontier-update:' + item['id'], 'SUPERSEDES', item['id'], 'declared'])

    owner_questions = [
        ('OD-CE1-01', 'Physical transaction journal: approve operation IDs, saturation policy and journal/effect reconciliation before B->A durable adapter.', 'new-01 / RV-02'),
        ('OD-CE1-02', 'Universal material palette scope: choose catalog-driven arbitrary placement vs sample/workshop-only progression and authoritative source of truth.', 'D-2 / CE1-L05'),
        ('OD-CE1-03', 'Owner-run 30-minute stability soak protocol and acceptance thresholds (frame-time, memory, water mass/energy ledgers).', 'CE1-L06'),
        ('OD-CE1-04', 'Acceptable claim wording for CE1 save latency (game-thread capture vs full wall window) and WMS 1M (receipt index vs game saves).', 'CE1 audit findings'),
    ]
    for oid, text, alias in owner_questions:
        add('ce1-owner-question:' + oid, 'decisions', 'CE1 owner question ' + oid, ['GLOBAL', 'CE1'],
            dict(state='open', status='OPEN', text=text, aliases=[alias], applied_in_production=False,
                 authority='KB3 audit question; requires owner decision'),
            ['OWNER-DECISIONS-DELTA.json', 'LIMITATIONS.md'], proof='proposal', trust='proposed')

    for c in candidates_doc['candidates']:
        add('ce1-candidate-audit:' + c['candidate'], 'candidates',
            'CE1 audit of ' + c['file'], ['CE1', 'IMP2'],
            dict(campaign='CE1', candidate=c['candidate'], file=c['file'], stage=c['stage'],
                 matches=c.get('matches'), ce1_status=c.get('status'), audit_status=c.get('audit_status'),
                 ce1_blob=c.get('ce1_blob'), verified_scope=c.get('verified_scope'),
                 raw_sha=c.get('raw_sha'), proposal=c.get('proposal'), patch=c.get('patch'),
                 integration_present=False, authority='CE1 candidate disposition; preserve KB2 candidate facts'),
            ['CANDIDATES.json', 'IMPLEMENTATION-REPORT.md'])

    # 6. commits (production stages and technical mirror stages)
    commits = [
        ('84bccbc8a03631a6a2d0ef5db5528cfca3ba1c5d', 'CE1 stage 0: pin production and KB2, classify IMP2 and baseline tests'),
        ('85ce628e081f8f4d01d210494619996baa866309', 'CE1 stage 1: matter and contacts'),
        ('474e8dd13b1ff637d673d2ee9d3db3906dbc36ad', 'CE1 stage 2: adaptive wake and time'),
        ('87a4ec7d3b977c4f5c304b6a7b0042dc3e4a9574', 'CE1 stage 3: structural dispatch and slice checks'),
        ('87774293c60dbae2d68a59f0588906fbf2fdb7c5', 'CE1 stage 4: Playable lab controls'),
        ('03d9c6a86c14bd052beb3d0f46db4c090d132cd4', 'CE1 stage 5: Win64 verification and save profiling'),
        ('175619c99b27c9ebc541f20e6208fb09483f9cbd', 'CE1 stage 6: verification and ledger'),
        ('d3365641f6367f422f3fec48f428a227b3bda5ed', 'CE1 packaging commit: reports and evidence'),
        ('f011897d055119016be7db56edce5df28be54ed5', 'CE1 integrated source snapshot'),
        ('5d2697c989d0', 'CE1 profile timing source commit (prefix)'),
        ('ad8d247aaee6fbb1d7951f958a4070906bcb192c', 'CE1 profile binary source tree'),
        ('0a782ca4716f48515d4dc30dca5b12b5ae1c0a74', 'CE1 final source: paired drive mode'),
        ('5f20dfb7ac3cb7d9a532460e0c4f62bdcfefdb9f', 'CE1 technical mirror stage 0'),
        ('f166e8a4144196b18abab83e439f2e1a32e5d1fd', 'CE1 technical mirror stage 1'),
        ('86996cf0b66ebd27d7c4da535de799c9d283e895', 'CE1 technical mirror stage 2'),
        ('ef3c11bb8b1d8734f9b5ab217e0c481d682984ae', 'CE1 technical mirror stage 3'),
        ('3b213803a7180cc96801d1772066a098a7583c20', 'CE1 technical mirror stage 4'),
        ('63d3f124e1c4c410e78611dc32e8b72ebf38c16e', 'CE1 technical mirror stage 5'),
        ('591a049aaab28f93003ee4a796287c0e1f421f8a6', 'CE1 technical mirror stage 6'),
        ('9f2ac7b475abfb52f2adc25c0fa8fc7a706ea1b7', 'CE1 technical mirror stage 7 evidence and handoff'),
    ]
    for sha, title in commits:
        add('ce1-commit:' + sha[:12], 'commits', title, ['CE1'], dict(sha=sha, subject=title, campaign='CE1'),
            ['MANIFEST.json', 'HANDOFF.md'], proof='git', trust='reported', section='commit:' + sha)

    # 7. audit claims and conflicts
    for f in audit['findings']:
        add('ce1-audit:' + f['id'], 'claims', 'CE1 audit finding: ' + f['id'], ['CE1', 'GLOBAL'],
            dict(finding_id=f['id'], severity=f['severity'], statement=f['statement'],
                 archive_sha256=audit['archive_sha256'], independent_rerun='NOT_RUN'),
            ['evidence/results.json'], proof='ce1-audit', trust='reported')
    conflict_defs = [
        ('editor-vs-client-pass-scope',
         'CE1 summary says 227/227 editor and 39 verified cases',
         'client.json contains 37/39 initial passes; Full-Win60 and Full-WinSupport failed then passed on corrected reruns',
         'Both facts true in different scopes: 227 GameEditor automation tests vs 39 runtime attempts with two documented fixture failures and passing reruns.'),
        ('save-latency-scope',
         'Claim: world save latency reduced 82.57 -> 15.02 ms on game thread',
         '15.0243 ms is async capture only; full save window max 35.357 ms and background worker/serialize/poll 49-206 ms are separate; baseline includes write',
         'Do not present 15.02 ms as total full-save duration or FPS guarantee; compare same scope/flags/version.'),
        ('wms-1m-scope',
         'Claim: WMS one million records and restore verified',
         'CE1 evidence is a standalone exact-dedup receipt index (1M monotonic keys) with full readback; not 1M full game saves and not durable physical transaction journal',
         'Keep WMS 1M claim scoped to derived receipt index; full game save scale and durable physical journal remain NOT_RUN/BLOCKED.'),
    ]
    for slug, left, right, resolution in conflict_defs:
        for side, text in (('a', left), ('b', right)):
            add('ce1-conflict-claim:' + slug + ':' + side, 'claims', 'CONFLICT CE1 ' + slug + ' ' + side, ['CE1', 'GLOBAL'],
                dict(campaign='CE1', conflict=slug, side=side, statement=text, resolution=resolution,
                     status='open', audit_created=True),
                ['LIMITATIONS.md'], proof='ce1-audit', trust='open')
        conflicts.append(dict(id='ce1-conflict:' + slug, subject=left + ' vs ' + right,
                              left='ce1-conflict-claim:' + slug + ':a', right='ce1-conflict-claim:' + slug + ':b',
                              status='open'))

    # 8. edges from CE1 system dependency delta
    for e in sysdeps.get('ce1_edges', []):
        rel = e.get('type')
        if rel not in ('CALLS', 'READS', 'WRITES', 'OWNS', 'DEPENDS_ON', 'PRODUCES', 'CONSUMES', 'VALIDATES', 'CONFLICTS_WITH', 'SUPERSEDES', 'IMPLEMENTS', 'TESTS'):
            rel = 'DEPENDS_ON'
        edges.append([e['source'], rel, e['target'], 'declared'])
    out = dict(schema_version=1, import_format='ce1-kb3-v1',
               campaign='TERRALAB-CONVERGENCE-ENGINE-INTEGRATION-1',
               archive=audit['archive'], production_baseline=PRODUCTION, source_commit=CE1_SOURCE,
               package_commit=CE1_PACKAGE, mirror_commit=CE1_MIRROR, kb2_commit=KB2_COMMIT,
               pinned_source_baseline=PINNED, audit=dict(checksums=audit['checksums'],
                    editor=audit['editor'], client=audit['client'], results=audit['results'],
                    pair_compare=audit['pair_compare'], source_all_match=audit['source_all_match'],
                    findings=audit['findings']),
               facts=facts, edges=edges, conflicts=conflicts,
               owner_questions=[dict(id=a, question=b, alias=c) for a, b, c in owner_questions],
               provenance_policy='Every CE1 fact references the staged CE1 mirror or existing KB sources; archive SHA256 and per-file hashes in ARCHIVE-INVENTORY.json; no status promotion beyond reported status.')
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--archive', type=Path, required=True)
    ap.add_argument('--root', type=Path, default=ROOT)
    ap.add_argument('--source-repo', type=Path)
    ap.add_argument('--source-rev', default=CE1_SOURCE)
    ap.add_argument('--mirror-rev', default=CE1_MIRROR)
    ap.add_argument('--check-only', action='store_true')
    o = ap.parse_args()
    root = o.root.resolve()
    info = verify_archive(o.archive)
    if o.source_repo and not o.check_only:
        stage_source_snapshot(root, o.source_repo, o.archive, o.source_rev, o.mirror_rev)
    if not o.check_only:
        inv = stage_archive(o.archive, root)
    audit = audit_archive(o.archive, root / MIRROR)
    audit['_archive_path'] = str(o.archive)
    if not o.check_only:
        delta = build_import(root, audit)
        (root / 'knowledge').mkdir(parents=True, exist_ok=True)
        (root / 'knowledge/ce1-import.json').write_text(json.dumps(delta, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
        (root / MIRROR / 'AUDIT-CE1.json').write_text(json.dumps({k: v for k, v in audit.items() if k != '_archive_path'}, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
        print(json.dumps(dict(status='OK', archive=info, mirror=inv, facts=len(delta['facts']),
                              edges=len(delta['edges']), conflicts=len(delta['conflicts']),
                              source_all_match=audit['source_all_match'],
                              pair_compare={k: v['returncode'] for k, v in audit['pair_compare'].items()}),
                         ensure_ascii=False, indent=1))
    else:
        print(json.dumps({k: v for k, v in audit.items() if k != '_archive_path'}, ensure_ascii=False, indent=1))


if __name__ == '__main__':
    main()
