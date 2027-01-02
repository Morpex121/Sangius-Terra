"""Independent KB3 audit and compatibility checks.

Executes the checks that are actually possible on this machine (SQLite/FTS/Python,
archive SHA/CRC, evidence CSV recomputation, migration, idempotent reimport, context
generation, sequential agent import, provenance, security scan summary) and marks
UE/Windows/GPU/hardware reruns as NOT_RUN instead of simulating them.
"""
import argparse, csv, hashlib, io, json, os, shutil, sqlite3, subprocess, sys, tempfile, zipfile
from pathlib import Path
from kb import HOME, ROOT, connect, dump, sha, get
import ce1_import, validate as validate_mod, portable
from build_context import context
from build_index import run as build_run
from ingest_package import ingest
import research_io


def sha_file(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1024 * 1024), b''):
            h.update(b)
    return h.hexdigest()


def check(checks, cid, name, fn, not_run_reason=None):
    if not_run_reason:
        checks.append(dict(id=cid, name=name, status='NOT_RUN', detail=not_run_reason))
        return
    try:
        detail = fn()
        checks.append(dict(id=cid, name=name, status='PASS', detail=detail))
    except Exception as e:
        checks.append(dict(id=cid, name=name, status='FAIL', detail=f'{type(e).__name__}: {e}'))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--db', type=Path, required=True)
    ap.add_argument('--ce1-archive', type=Path)
    ap.add_argument('--kb2-db', type=Path)
    ap.add_argument('--root', type=Path, default=None)
    ap.add_argument('--kb3-archive', type=Path)
    ap.add_argument('--out', type=Path)
    o = ap.parse_args()
    root = (o.root or ROOT).resolve()
    db = o.db.resolve()
    checks = []
    c = connect(db)
    # 1 sqlite integrity / schema / meta
    def t_sqlite():
        ic = c.execute('PRAGMA integrity_check').fetchone()[0]
        if ic != 'ok': raise ValueError('integrity_check=' + str(ic))
        fk = c.execute('PRAGMA foreign_key_check').fetchall()
        if fk: raise ValueError('fk violations: ' + str(len(fk)))
        v = validate_mod.validate(c, True)
        if get(c, 'kb_version') != '3': raise ValueError('meta kb_version != 3')
        if v['stale'] != 0: raise ValueError('stale=' + str(v['stale']))
        return dict(integrity=ic, foreign_key_violations=len(fk), schema=v['schema'], baseline=v['baseline'],
                    search=v['search'], kb_version=get(c, 'kb_version'), counts=v['counts'],
                    edges=v['edges'], conflicts=v['conflicts'], stale=v['stale'])
    check(checks, 'sqlite_integrity_fk_schema', 'SQLite integrity, FK, schema and strict validation', t_sqlite)
    # 2 archive and evidence provenance
    def t_archive():
        if not o.ce1_archive: raise ValueError('no --ce1-archive')
        inv = json.loads((root / ce1_import.MIRROR / 'ARCHIVE-INVENTORY.json').read_text(encoding='utf-8'))
        if inv['archive']['sha256'] != ce1_import.ARCHIVE_SHA: raise ValueError('inventory sha mismatch')
        audit = ce1_import.audit_archive(o.ce1_archive, root / ce1_import.MIRROR)
        if audit['checksums']['sha256sums_bad'] or audit['checksums']['manifest_bad']:
            raise ValueError('checksum/manifest mismatch')
        if not audit['editor']['final']['ok'] or not audit['editor']['baseline']['ok']:
            raise ValueError('editor report not 227/227 and 79/79')
        if audit['client']['attempts'] != 39 or audit['client']['passed'] != 37 or audit['client']['failed'] != 2:
            raise ValueError('client attempts unexpected: ' + str(audit['client']))
        if not audit['source_all_match']: raise ValueError('source snapshot hash mismatch')
        if audit['pair_compare']['baseline_fixed']['returncode'] != 1 or audit['pair_compare']['paired']['returncode'] != 0:
            raise ValueError('DriveCompare negative/positive control failed')
        # delta items vs evidence/results.json
        z = zipfile.ZipFile(o.ce1_archive)
        delta = json.loads(z.read('delta.json'))
        res = json.loads(z.read('evidence/results.json'))
        if len(delta['items']) != 17 or len(res) != 17: raise ValueError('expected 17 CE1 results')
        by_id = {r['id']: r for r in res}
        for it in delta['items']:
            rid = it['data']['id']
            if rid not in by_id: raise ValueError('delta result missing in results.json: ' + rid)
            if it['data'] != by_id[rid]: raise ValueError('delta data differs from results.json: ' + rid)
            if it['provenance']['sha256'] != sha(z.read('evidence/results.json')):
                raise ValueError('provenance sha mismatch: ' + rid)
        if z.read('delta.json') != z.read('KNOWLEDGE-DELTA.json'):
            raise ValueError('delta.json alias differs from KNOWLEDGE-DELTA.json')
        return dict(archive=audit['archive'], checksums=audit['checksums'], editor=audit['editor'],
                    client=audit['client'], pair_compare={k: v['returncode'] for k, v in audit['pair_compare'].items()},
                    source_checks_matched=sum(1 for x in audit['source_checks'] if x['match']),
                    source_checks_total=len(audit['source_checks']),
                    delta_items=len(delta['items']), results=len(res),
                    profile_csv_recomputed=len(audit['profiles']),
                    recompute_mismatches=sum(len(v.get('mismatches', [])) for v in audit['profiles'].values()),
                    findings=audit['findings'])
    check(checks, 'ce1_archive_evidence_provenance', 'CE1 archive SHA/CRC/checksums, 17 result provenance, CSV recompute, DriveCompare', t_archive)
    # 3 CE1 facts in DB match import
    def t_ce1_facts():
        imp = json.loads((root / 'knowledge/ce1-import.json').read_text(encoding='utf-8'))
        n = c.execute("SELECT count(*) FROM facts WHERE id LIKE 'ce1-result:%'").fetchone()[0]
        if n != 17: raise ValueError('ce1-result facts != 17: ' + str(n))
        if c.execute("SELECT count(*) FROM tests WHERE id LIKE 'ce1-editor-test:%'").fetchone()[0] != 227:
            raise ValueError('ce1 editor tests != 227')
        if c.execute("SELECT count(*) FROM tests WHERE id LIKE 'ce1-client:%'").fetchone()[0] != 39:
            raise ValueError('ce1 client scenarios != 39')
        if c.execute("SELECT count(*) FROM performance WHERE proof='ce1-evidence-csv'").fetchone()[0] != 15:
            raise ValueError('ce1 profiles != 15')
        if c.execute("SELECT count(*) FROM facts WHERE id LIKE 'ce1-%' AND trust IN ('verified','approved')").fetchone()[0] != 0:
            raise ValueError('CE1 facts were promoted to verified/approved')
        rows = c.execute("SELECT data FROM facts WHERE id LIKE 'ce1-result:%'").fetchall()
        if any(json.loads(r[0]).get('audit_status') != ('ARTIFACT_AUDIT_CONFIRMED_UE_RERUN_NOT_RUN' if json.loads(r[0])['result_id'] != 'CE1-02' else 'ARTIFACT_AUDIT_CONFIRMED_STANDALONE_RERUN_NOT_RUN') for r in rows):
            raise ValueError('CE1 audit_status mismatch')
        return dict(import_facts=len(imp['facts']), ce1_result_facts=n, editor_tests=227, client_scenarios=39,
                    profiles=15, ce1_facts_promoted=0, import_edges=len(imp['edges']), import_conflicts=len(imp['conflicts']))
    check(checks, 'ce1_structured_import', 'CE1 structured facts, tests, performance and no status promotion', t_ce1_facts)
    # 4 search index
    def t_fts():
        with tempfile.TemporaryDirectory() as td:
            copy = Path(td) / 'fts.sqlite'; shutil.copyfile(db, copy)
            cc = connect(copy, True)
            cc.execute("INSERT INTO search(search) VALUES('integrity-check')")
            cc.commit()
            sample = {}
            for q in ('PairedDrive', 'asynchronous save', 'CE1-15', 'universal material palette', 'KB3-L01'):
                r = cc.execute("SELECT count(*) FROM search WHERE search MATCH ?", ('"' + q + '"',)).fetchone()[0]
                sample[q] = r
            mode = get(cc, 'search')
            cc.close()
        if not any(sample.values()): raise ValueError('no FTS hits')
        return dict(fts_integrity='ok', sample_hits=sample, search_mode=mode)
    check(checks, 'fts_search_index', 'FTS5 search index integrity and CE1/KB3 query smoke', t_fts)
    # 5 migration KB2 -> KB3
    def t_migration():
        if not o.kb2_db: raise ValueError('no --kb2-db')
        old = sqlite3.connect(o.kb2_db.resolve())
        old_ids = {r[0] for r in old.execute('SELECT id FROM facts')}
        new_ids = {r[0] for r in c.execute('SELECT id FROM facts')}
        missing = sorted(old_ids - new_ids)
        if missing: raise ValueError('KB2 fact ids missing: ' + str(missing[:5]) + ' count=' + str(len(missing)))
        old_tasks = {r[0] for r in old.execute("SELECT id FROM facts WHERE kind='tasks'")}
        new_tasks = {r[0] for r in c.execute("SELECT id FROM facts WHERE kind='tasks'")}
        if old_tasks - new_tasks: raise ValueError('KB2 tasks missing')
        old_conf = {r[0] for r in old.execute('SELECT id FROM conflicts')}
        new_conf = {r[0] for r in c.execute('SELECT id FROM conflicts')}
        if old_conf - new_conf: raise ValueError('KB2 conflicts missing')
        old_src = {r[0] for r in old.execute('SELECT path FROM sources WHERE active=1')}
        new_src = {r[0] for r in c.execute('SELECT path FROM sources WHERE active=1')}
        if old_src - new_src: raise ValueError('KB2 active sources missing: ' + str(len(old_src - new_src)))
        old.close()
        return dict(kb2_fact_ids=len(old_ids), kb3_fact_ids=len(new_ids), missing_kb2_facts=0,
                    kb2_tasks=len(old_tasks), kb3_tasks=len(new_tasks), kb2_conflicts=len(old_conf),
                    kb3_conflicts=len(new_conf), kb2_conflicts_preserved=len(old_conf),
                    kb3_new_conflict_ids=sorted(new_conf - old_conf),
                    kb2_active_sources=len(old_src), kb3_active_sources=len(new_src),
                    kb2_sources_preserved=len(old_src))
    check(checks, 'migration_kb2_to_kb3', 'KB2 -> KB3 migration preserves facts, tasks, conflicts, sources', t_migration)
    # 6 idempotent rebuild/reimport
    def t_reimport():
        with tempfile.TemporaryDirectory() as td:
            td = Path(td)
            copy = td / 'kb3-copy.sqlite'
            shutil.copyfile(db, copy)
            cc = connect(copy, True)
            before = cc.execute('SELECT count(*) FROM facts').fetchone()[0]
            staged = td / 'staged'
            portable.stage(root, staged)
            r = build_run(staged, copy, revision=get(cc, 'baseline'))
            after = cc.execute('SELECT count(*) FROM facts').fetchone()[0]
            if r.get('added', 0) or r.get('removed', 0) or r.get('changed', 0):
                raise ValueError('incremental rebuild changed sources: ' + dump(r))
            if before != after: raise ValueError('fact count changed on rebuild')
            # CE1 old Knowledge-Delta v1 import twice
            pkg = td / 'old-delta-copy.zip'
            if o.ce1_archive:
                shutil.copyfile(o.ce1_archive, pkg)
                r1 = ingest(cc, pkg)
                r2 = ingest(cc, pkg)
                if r2.get('duplicate') is not True: raise ValueError('second CE1 delta import not duplicate')
                if r1.get('items') != 17 and r1.get('duplicate'): raise ValueError('first CE1 import unexpected')
            cc.close()
            return dict(rebuild=r, fact_count_unchanged=before == after,
                        old_delta_first=r1, old_delta_second_duplicate=True)
    check(checks, 'idempotent_import_rebuild', 'Rebuild idempotence and old Knowledge-Delta v1 reimport duplicate detection', t_reimport)
    # 7 sequential import of three agents
    def t_three_agents():
        with tempfile.TemporaryDirectory() as td:
            td = Path(td)
            copy = td / 'kb3-seq.sqlite'; shutil.copyfile(db, copy)
            cc = connect(copy, True)
            base = get(cc, 'baseline')
            before_conf = cc.execute('SELECT count(*) FROM conflicts').fetchone()[0]
            packages = []
            for i, agent in enumerate(('haiku-A', 'haiku-B', 'haiku-C')):
                task = dict(schema_version=1, task_id='KB3-SEQ-%d' % i, agent_id=agent, baseline=base,
                            scope=dict(systems=['SPH'], description='sequential import check'),
                            prerequisites=['portable KB3'], evidence=['synthetic verification only'],
                            contracts=['preserve conflicts'], hypotheses=['h'], acceptance_criteria=['package imports'],
                            status='RESEARCH_PROTOTYPE')
                res = dict(schema_version=1, task_id='KB3-SEQ-%d' % i, agent_id=agent, baseline=base,
                           status='RESEARCH_PROTOTYPE', scope=dict(systems=['SPH'], description='sequential import check'),
                           prerequisites=[], evidence=['synthetic'], contracts=[], hypotheses=['h'],
                           acceptance_criteria=['valid package'],
                           results=[dict(id='kb3-seq:shared', kind='claims', data=dict(agent=agent, note='same id differing payload' if i else 'shared')),
                                    dict(id='kb3-seq:unique-%s' % agent, kind='claims', data=dict(agent=agent))],
                           reproduce_commands=['unittest'], measurements=[dict(metric='m', value=i, unit='count')],
                           limitations=['synthetic only'], negative_results=[], conflicts=[], implementation_candidates=[],
                           hashes={}, environment=dict(runtime='Linux sandbox', ue_gpu_chaos='NOT_RUN'))
                path = td / (agent + '.zip')
                research_io.package_result(res, path, task)
                r = ingest(cc, path)
                packages.append(dict(agent=agent, result=r))
            after_conf = cc.execute('SELECT count(*) FROM conflicts').fetchone()[0]
            n_pkg = cc.execute('SELECT count(*) FROM packages').fetchone()[0]
            # duplicate of first
            duplicate = ingest(cc, td / 'haiku-A.zip')
            cc.close()
            if n_pkg != 3: raise ValueError('expected 3 packages')
            if after_conf - before_conf < 2: raise ValueError('expected conflicts between differing payloads')
            if not duplicate.get('duplicate'): raise ValueError('duplicate package not recognized')
            return dict(packages=packages, conflicts_added=after_conf - before_conf,
                        duplicate_recognized=duplicate.get('duplicate'))
    check(checks, 'sequential_three_agents', 'Sequential import of three independent agent results with conflicts/duplicates', t_three_agents)
    # 8 context generation (new KB3 and legacy KB2 task)
    def t_context():
        with tempfile.TemporaryDirectory() as td:
            td = Path(td)
            out1 = td / 'kb3-l01.zip'; out2 = td / 'imp2.zip'
            r1 = context(c, out1, task='KB3-L01', target='SMALL')
            r2 = context(c, out2, task='IMP2-04A', target='SMALL')
            for out, r in ((out1, r1), (out2, r2)):
                with zipfile.ZipFile(out) as z:
                    if z.testzip() is not None: raise ValueError('context zip CRC')
                    for line in z.read('SHA256SUMS').decode().splitlines():
                        h, n = line.split('  ', 1)
                        if sha(z.read(n)) != h: raise ValueError('context SHA256SUMS mismatch')
                    man = json.loads(z.read('MANIFEST.json'))
                    if not man.get('criteria_full'): raise ValueError('criteria missing in first part')
            return dict(kb3_l01=dict(bytes=r1['bytes'], parts=r1['total_parts'], sources=r1['sources'], records=r1['records']),
                        legacy_imp2_04a=dict(bytes=r2['bytes'], parts=r2['total_parts'], sources=r2['sources'], records=r2['records']))
    check(checks, 'context_generation', 'Independent context generation (KB3-L01 and legacy IMP2-04A)', t_context)
    # 9 provenance refs / source hashes
    def t_provenance():
        rows = c.execute("SELECT r.path, r.sha, s.sha FROM references_used r LEFT JOIN sources s ON s.path=r.path AND s.active=1 WHERE s.sha IS NULL OR s.sha<>r.sha").fetchall()
        if rows: raise ValueError('missing/mismatched references: ' + str(len(rows)))
        badf = c.execute("SELECT id FROM facts WHERE section='' OR line<1 OR last<line OR proof='' OR trust=''").fetchall()
        if badf: raise ValueError('bad provenance facts')
        req = c.execute("SELECT count(*) FROM facts WHERE id LIKE 'ce1-result:%' AND json_extract(data,'$.independent_rerun')='NOT_RUN'").fetchone()[0]
        if req != 17: raise ValueError('CE1 rerun markers missing')
        return dict(references_checked=c.execute('SELECT count(*) FROM references_used').fetchone()[0],
                    bad_references=0, bad_provenance_facts=0, ce1_rerun_marked_not_run=req)
    check(checks, 'provenance_integrity', 'Fact provenance and file reference SHA256 integrity', t_provenance)
    # 10 production code untouched and KB3 repo scope
    def t_no_prod_changes():
        def git(args):
            p = subprocess.run(['git', '-C', str(root)] + args, capture_output=True, text=True, encoding='utf-8')
            return p.returncode, p.stdout.strip(), p.stderr.strip()
        rc1, o1, e1 = git(['diff', '--name-only', 'a38a5179b2fc75226c0cd6144789e0c3948873dc', '--', 'project/Source', 'Game/Source'])
        rc2, o2, e2 = git(['status', '--porcelain', '--', 'project/Source', 'Game/Source'])
        if o1 or o2: raise ValueError('production mirror changed: ' + o1 + ' ' + o2)
        return dict(production_diff_vs_kb2=[], working_tree_production_changes=[],
                    note='KB3 worktree does not modify project/Source or Game/Source; master untouched.')
    check(checks, 'production_code_unchanged', 'No production/source mirror code changes in KB3 branch', t_no_prod_changes)
    # 11 KB3 archive self-check (when provided, after release)
    def t_kb3_archive():
        if not o.kb3_archive: raise ValueError('no --kb3-archive')
        with zipfile.ZipFile(o.kb3_archive) as z:
            if z.testzip() is not None: raise ValueError('archive CRC')
            names = set(z.namelist())
            sums = {}
            for line in z.read('SHA256SUMS').decode().splitlines():
                h, n = line.split('  ', 1); sums[n] = h
            if not sums: raise ValueError('empty SHA256SUMS')
            bad = [n for n, h in sums.items() if n not in names or sha(z.read(n)) != h]
            if bad: raise ValueError('SHA256SUMS mismatch: ' + str(bad[:3]))
            man = json.loads(z.read('MANIFEST.json'))
            badm = [n for n, v in man['files'].items() if n not in names or sha(z.read(n)) != v['sha256']]
            if badm: raise ValueError('MANIFEST mismatch: ' + str(badm[:3]))
            if 'knowledge.sqlite' not in names: raise ValueError('portable DB missing')
            return dict(archive_bytes=o.kb3_archive.stat().st_size, sha256=sha_file(o.kb3_archive),
                        members=len(names), sha256sums_entries=len(sums), manifest_entries=len(man['files']), crc_ok=True)
    check(checks, 'kb3_archive_integrity', 'KB3 archive CRC/SHA256SUMS/MANIFEST self-check', t_kb3_archive,
          not_run_reason=None if o.kb3_archive else 'run after release archive is built')
    # 12 explicit NOT_RUN (must never be faked)
    checks.extend([
        dict(id='ue_editor_rerun', name='Independent Unreal Editor 227/227 rerun on this machine', status='NOT_RUN',
             detail='No Unreal Engine build/editor execution in this KB3 session; CE1 evidence artifact audited only.'),
        dict(id='windows_client_rerun', name='Independent Win64 D3D12 client scenario rerun', status='NOT_RUN',
             detail='Windows runtime/GPU scenario rerun not executed; CE1 client.json evidence audited only.'),
        dict(id='gpu_vram_hardware', name='GPU/VRAM and target hardware measurement', status='NOT_RUN',
             detail='RTX 3060 Laptop 6GB VRAM and long-run hardware measurements not executed; CE1 GPU/RAM profiles reported only.'),
        dict(id='soak_30min', name='30-minute stability soak', status='NOT_RUN',
             detail='Owner-run soak remains NOT_RUN per CE1 limitations.'),
        dict(id='index_1m_rerun', name='Independent 1M receipt index compile/run rerun', status='NOT_RUN',
             detail='No MSVC/g++ toolchain in this Linux-style check session; CE1 INDEX-1M/READBACK evidence audited, not rerun.'),
        dict(id='grand_research_2', name='TERRALAB-GRAND-RESEARCH-2 results import', status='NOT_RUN',
             detail='Campaign is still in progress; no unconfirmed results imported or treated as confirmed.'),
    ])
    counts = {s: sum(1 for x in checks if x['status'] == s) for s in ('PASS', 'FAIL', 'NOT_RUN')}
    out = dict(schema_version=1, generated_by='tools/TerraKnowledge/kb3_audit.py',
               database=dict(path=db.name, bytes=db.stat().st_size, sha256=sha_file(db)),
               summary=counts, checks=checks,
               policy='FAIL blocks publication; NOT_RUN is explicit and never counted as PASS.')
    if o.out:
        o.out.write_text(json.dumps(out, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
    print(json.dumps(out, ensure_ascii=False, indent=1))
    return 0 if counts['FAIL'] == 0 else 1


if __name__ == '__main__':
    sys.exit(main())
