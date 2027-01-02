import json, subprocess, sys, tempfile, unittest, zipfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from kb import *
from build_index import run
from build_context import context, pack
from ingest_package import ingest
from validate import validate
from query import find
import research_io
import bootstrap_kb2

REPO = HOME.parents[1]
BASE = '877a84ad77f8194a78be740f8e2af65b0dfa2d9d'
MIRROR = 'research/terralab-convergence-implementation-2'


class KB2AuditTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(); self.addCleanup(tmp.cleanup)
        self.p = Path(tmp.name); self.root = self.p / 'root'; self.db = self.p / 'k.sqlite'
        (self.root / 'manifests').mkdir(parents=True)
        (self.root / 'manifests/SOURCE-BASELINE.json').write_text(dump(dict(production_commit=BASE)), encoding='utf-8')
        report = self.root / MIRROR / 'EXPERIMENTS/IMP2-04A/REPORT.md'
        report.parent.mkdir(parents=True)
        report.write_text('# REPORT\nbounded frontier durable ledger; standalone only; UE/GPU NOT_RUN.\n', encoding='utf-8')
        (self.root / 'knowledge').mkdir()
        cur = dict(items=[
            dict(id='OWNER-01', kind='decisions', systems=['GLOBAL'], title='owner rule', data=dict(rule='no status promotion'), proof='owner', trust='approved'),
            dict(id='IMP2-04A', kind='tasks', systems=['SPH'], title='IMP2-04A probe',
                 data=dict(goal='compact context', acceptance='required files present', required=[f'{MIRROR}/EXPERIMENTS/IMP2-04A/REPORT.md'],
                           knowledge=['SPH'], defects=[], depends_on=[], status='proposed', environment='Linux', test='probe', return_files=[]),
                 files=[f'{MIRROR}/EXPERIMENTS/IMP2-04A/REPORT.md'], proof='static', trust='verified'),
            dict(id='legacy', kind='contracts', systems=['SPH'], title='legacy contract', data=dict(rule='old invariant'), proof='static', trust='verified'),
        ], edges=[])
        (self.root / 'knowledge/curated.json').write_text(dump(cur), encoding='utf-8')
        self._conns = []
        self.update(BASE)
        self.addCleanup(self._close_all)

    def _close_all(self):
        for c in getattr(self, '_conns', []):
            try: c.close()
            except Exception: pass
        self._conns = []

    def update(self, rev=BASE, root=None):
        self._close_all()
        try:
            r = run(root or self.root, self.db, revision=rev)
        finally:
            self.c = connect(self.db, True)
            self._conns = [self.c]
        return r

    def result(self, task='IMP2-04A', agent='worker-A', position='one', shared_data=None, extra_items=None):
        r = dict(schema_version=1, template=False, task_id=task, agent_id=agent, baseline=BASE, status='RESEARCH_PROTOTYPE',
                 scope=dict(systems=['SPH'], description='probe'), prerequisites=[], evidence=['ctx'], contracts=['preserve conflicts'],
                 hypotheses=['h1'], acceptance_criteria=['valid package'],
                 results=[dict(id='study:' + agent + ':result', kind='claims', data=dict(v=position, simulated=True)),
                          dict(id='study:shared', kind='claims', data=shared_data if shared_data is not None else dict(shared='same'))],
                 reproduce_commands=['none'], measurements=[dict(metric='m', value=1, unit='count')],
                 limitations=['simulation only'], negative_results=['none'], conflicts=[], implementation_candidates=[],
                 hashes={}, environment=dict(runtime='Linux', ue_gpu_chaos='NOT_RUN'))
        if extra_items: r['results'].extend(extra_items)
        return r

    def test_01_schemas_and_templates(self):
        task = research_io.load(HOME / 'RESEARCH-TASK.json'); res = research_io.load(HOME / 'RESEARCH-RESULT.json')
        self.assertEqual(research_io.validate_task(task), [])
        self.assertEqual(research_io.validate_result(res), [])
        self.assertTrue((HOME / 'schemas/research-task.schema.json').is_file())
        self.assertTrue((HOME / 'schemas/research-result.schema.json').is_file())
        bad = dict(task); bad.pop('acceptance_criteria'); self.assertTrue(research_io.validate_task(bad))
        bad2 = dict(res); bad2['status'] = 'UE_RUNTIME_VERIFIED'; bad2['results'] = [dict(id='x')]
        self.assertTrue(any('promotion' in e for e in research_io.validate_result(bad2)))

    def test_02_research_package_ingest_overlap_conflict_idempotent(self):
        a = self.result('IMP2-04A', 'worker-A', 'A')
        b = self.result('IMP2-04A', 'worker-B', 'B', shared_data=dict(shared='same'))
        pa, pb = self.p / 'a.zip', self.p / 'b.zip'
        ia = research_io.package_result(a, pa)
        ib = research_io.package_result(b, pb)
        self.assertEqual(ia['items'], 4)
        for p in (pa, pb):
            with zipfile.ZipFile(p) as z:
                self.assertIn('result.json', z.namelist())
                self.assertEqual(z.testzip(), None)
                for line in z.read('SHA256SUMS').decode().splitlines():
                    h, n = line.split('  ', 1); self.assertEqual(sha(z.read(n)), h)
        before = self.c.execute('select count(*) from conflicts').fetchone()[0]
        r1 = ingest(self.c, pa); self.assertEqual(r1['conflicts'], 0)
        r2 = ingest(self.c, pb)
        # study:shared same payload => no conflict; study:worker-B:result unique; measurement ids unique.
        self.assertEqual(r2['conflicts'], 0)
        self.assertTrue(ingest(self.c, pa)['duplicate'])
        self.assertTrue(ingest(self.c, pb)['duplicate'])
        # intentionally conflicting same stable id
        c = self.result('IMP2-04A', 'worker-C', 'C', extra_items=[dict(id='study:shared', kind='claims', data=dict(shared='different'))])
        pc = self.p / 'c.zip'; research_io.package_result(c, pc)
        r3 = ingest(self.c, pc)
        self.assertGreaterEqual(r3['conflicts'], 1)
        self.assertEqual(validate(self.c)['stale'], 0)
        self.assertEqual(find(self.c, kind='claims', text='simulated')[0]['validity'], 'unverified')

    def test_03_bootstrap_offline_db(self):
        ctx = self.p / 'ctx.zip'
        p = subprocess.run([sys.executable, str(HOME / 'bootstrap_kb2.py'), '--db', str(self.db),
                            '--task', 'IMP2-04A', '--profile', 'SMALL', '--out-context', str(ctx)],
                           capture_output=True, text=True, encoding='utf-8')
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        out = json.loads(p.stdout)
        self.assertEqual(out['status'], 'OK')
        self.assertEqual(out['database']['baseline'], BASE)
        self.assertTrue(out['database']['integrity'] == 'ok')
        self.assertTrue(ctx.is_file())
        self.assertGreater(out['context']['bytes'], 0)
        self.assertGreaterEqual(out['smoke']['hits'], 1)

    def test_04_bootstrap_rejects_bad_sha_and_unsafe_zip(self):
        good = self.p / 'good.zip'
        with zipfile.ZipFile(good, 'w') as z: z.writestr('a.txt', 'x')
        p = subprocess.run([sys.executable, str(HOME / 'bootstrap_kb2.py'), '--archive', str(good),
                            '--sha256', '0' * 64, '--out-context', str(self.p / 'no.zip')],
                           capture_output=True, text=True, encoding='utf-8')
        self.assertNotEqual(p.returncode, 0)
        self.assertEqual(json.loads(p.stdout)['status'], 'ERROR')
        bad = self.p / 'bad.zip'
        with zipfile.ZipFile(bad, 'w') as z: z.writestr('../escape.txt', 'x')
        with self.assertRaises(ValueError):
            bootstrap_kb2.safe_extract(bad, self.p / 'dest')

    def test_05_study_cycle_new_baseline_temp_only(self):
        # baseline -> research package -> import -> audit -> publication copy -> new baseline
        # canonical fixture copy is kept byte-identical; research/import runs only on temp DBs
        import shutil
        canonical = self.p / 'canonical.sqlite'; shutil.copyfile(self.db, canonical)
        before = canonical.read_bytes()
        pa = self.p / 'cycle1.zip'; research_io.package_result(self.result('IMP2-04A', 'worker-A', 'cycle'), pa)
        self.assertEqual(ingest(self.c, pa)['conflicts'], 0)
        v1 = validate(self.c)
        self.assertEqual(v1['baseline'], BASE)
        # simulated publication snapshot copy (not canonical)
        pub = self.p / 'published.sqlite'; pub.write_bytes(self.db.read_bytes())
        self.assertTrue(pub.is_file())
        # new baseline in a new temp root/revision; old package is stale there, new-baseline package imports cleanly
        newrev = 'b' * 40
        root2 = self.p / 'root2'
        import shutil
        shutil.copytree(self.root, root2)
        (root2 / 'manifests/SOURCE-BASELINE.json').write_text(dump(dict(production_commit=newrev)), encoding='utf-8')
        db2 = self.p / 'new.sqlite'
        run(root2, db2, revision=newrev)
        c2 = connect(db2, True); self._conns.append(c2)
        old = ingest(c2, pa)
        self.assertTrue(old['stale'])
        res2 = self.result('IMP2-04A', 'worker-A', 'new-cycle'); res2['baseline'] = newrev
        # shared item uses new baseline
        pb = self.p / 'cycle2.zip'; research_io.package_result(res2, pb)
        new = ingest(c2, pb)
        self.assertFalse(new['stale'])
        self.assertEqual(validate(c2)['baseline'], newrev)
        # canonical fixture copy unchanged by cycle operations on temp copies
        self.assertEqual(before, canonical.read_bytes())

    def test_06_audit_artifacts_and_owner_decisions(self):
        dec = json.loads((HOME / 'OWNER-DECISIONS.json').read_text(encoding='utf-8'))
        self.assertGreaterEqual(len(dec['decisions']), 30)
        ids = {d['id'] for d in dec['decisions']}
        for req in ('D-2', 'D-6', 'R-07', 'R-09', 'F4', 'P1-4', 'P2-2', 'REQ-3', 'REQ-4', 'REQ-7'):
            self.assertIn(req, ids)
        for d in dec['decisions']:
            for k in ('status', 'essence', 'primary_sources', 'options', 'dependencies', 'consequences', 'reversibility', 'deferability', 'recommendation_if_evidence'):
                self.assertIn(k, d)
            self.assertTrue(d['owner_decision_required'])
            self.assertFalse(d['applied_in_production'])
            for s in d['primary_sources']:
                p = REPO / s['path']
                self.assertTrue(p.is_file(), s['path'])
                self.assertEqual(sha(p.read_bytes()), s['sha256'])
                if s.get('line'):
                    self.assertGreaterEqual(s['line'], 1)
        fr = json.loads((HOME / 'RESEARCH-FRONTIER.json').read_text(encoding='utf-8'))
        self.assertEqual(fr['schema_version'], 2)
        for it in fr['items']:
            for k in ('evidence', 'prerequisites', 'dependencies', 'acceptance_criteria', 'category', 'confidence', 'required_environment'):
                self.assertIn(k, it)
        self.assertGreaterEqual(len(fr['parallel_map_for_three_haiku']), 3)
        cand = json.loads((HOME / 'IMPLEMENTATION-CANDIDATES.json').read_text(encoding='utf-8'))
        self.assertEqual(cand['totals']['production_integration'], 0)
        self.assertEqual(len(cand['transfer_conflict_map']), 3)
        self.assertEqual(cand['one_million_worker_analysis']['numbers']['durable'], 28161)
        self.assertIn('EXPECTED_BOUNDED_BACKPRESSURE', cand['one_million_worker_analysis']['classification'])
        pc = json.loads((HOME / 'PORTABLE-COVERAGE.json').read_text(encoding='utf-8'))
        self.assertTrue(pc['knowledge_parity']['imp2_all_present'])
        self.assertTrue(pc['knowledge_parity']['conflicts_preserved'])
        sec = json.loads((HOME / 'SECURITY-AUDIT.json').read_text(encoding='utf-8'))
        self.assertEqual(sec['secret_candidates'], 0)
        self.assertEqual(sec['new_or_changed_files']['windows_user_path_matches'], 0)
        self.assertTrue(sec['conclusion']['publishable_new_files_clean'])

    def test_07_no_production_physics_diff(self):
        if not (REPO / '.git').exists():
            self.skipTest('not a git clone')
        p = subprocess.run(['git', 'diff', '--name-only', '49f2cf217118db3808c2a4668f2cf3bf25ce6277..HEAD'], cwd=REPO, capture_output=True, text=True)
        self.assertEqual(p.returncode, 0, p.stderr)
        names = [x for x in p.stdout.splitlines() if x]
        self.assertFalse([x for x in names if x.startswith('project/Source/')])
        self.assertTrue((HOME / 'AUDIT-REPORT.md').is_file())
        self.assertTrue((HOME / 'BOOTSTRAP.md').is_file())


if __name__ == '__main__':
    unittest.main()
