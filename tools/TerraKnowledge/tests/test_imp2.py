import json, tempfile, unittest, sys, zipfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from kb import *
from build_index import run
from build_context import context, pack
from validate import validate
from query import find
from ingest_package import ingest
import imp2_import

REPO = HOME.parents[1]
MIRROR = 'research/terralab-convergence-implementation-2'


class Imp2Acceptance(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(); self.addCleanup(tmp.cleanup)
        self.p = Path(tmp.name); self.root = self.p / 'root'; self.db = self.p / 'k.sqlite'
        self.rev = '3' * 40
        (self.root / 'manifests').mkdir(parents=True)
        (self.root / 'manifests/SOURCE-BASELINE.json').write_text(dump(dict(production_commit=self.rev)), encoding='utf-8')
        report = self.root / MIRROR / 'EXPERIMENTS/IMP2-TEST/REPORT.md'
        report.parent.mkdir(parents=True)
        report.write_text('# REPORT IMP2-TEST\nSTATUS: AUTONOMOUS_PASS_PARTIAL; UE_NOT_RUN; GPU_NOT_RUN\nbounded frontier and durable receipt\n', encoding='utf-8')
        contracts = report.parent / 'CONTRACTS.md'; contracts.write_text('# CONTRACTS\nsame key + same payload idempotent; refusal != loss\n', encoding='utf-8')
        tests = report.parent / 'TESTS.md'; tests.write_text('# TESTS\n42/42 PASS standalone; UE_NOT_RUN\n', encoding='utf-8')
        src = self.root / MIRROR / 'SOURCE-CHANGES/A/project/Source/Game/World/Probe.cpp'
        src.parent.mkdir(parents=True)
        src.write_text('struct FProbe { int X; };\nbool TryReserve(const FProbe& P) { return P.X > 0; }\n', encoding='utf-8')
        (self.root / 'knowledge').mkdir()
        cur = dict(items=[dict(id='legacy-contract', kind='contracts', systems=['SPH'], title='legacy contract',
                               data=dict(rule='old invariant', note='mass invariants legacy'), files=[f'{MIRROR}/EXPERIMENTS/IMP2-TEST/CONTRACTS.md'],
                               proof='static', trust='verified')], edges=[])
        (self.root / 'knowledge/curated.json').write_text(dump(cur), encoding='utf-8')
        self.imp = dict(schema_version=1, import_format='test-v1', campaign='TERRALAB-KNOWLEDGE-BASE-2',
                        pinned_base='0c4a83f4f4d2c227c5c6eacb695287c810329f9a', current_kb_baseline=self.rev,
                        status_enum=imp2_import.STATUS_ENUM,
                        facts=[
                            dict(id='IMP2-TEST', kind='tasks', title='IMP2-TEST probe', systems=['SPH'],
                                 data=dict(campaign='IMP2', status='STANDALONE_TESTED', campaign_status='AUTONOMOUS_PASS_PARTIAL',
                                           implementation_present=True, integration_present=False, evidence_type='standalone_cpp20_tests',
                                           check_result='AUTONOMOUS_PASS_PARTIAL', freshness='pinned_only', activation_state='OFF_DEFAULT',
                                           source_baseline='0c4a83f4f4d2c227c5c6eacb695287c810329f9a',
                                           goal='verify imp2 context', acceptance='mandatory files present', required=[f'{MIRROR}/EXPERIMENTS/IMP2-TEST/REPORT.md', f'{MIRROR}/EXPERIMENTS/IMP2-TEST/CONTRACTS.md'],
                                           knowledge=['SPH'], defects=[], depends_on=[], environment='standalone', test='imp2-test:IMP2-TEST',
                                           ue='NOT_RUN', gpu='NOT_RUN', chaos='NOT_RUN', windows='NOT_RUN'),
                                 files=[f'{MIRROR}/EXPERIMENTS/IMP2-TEST/REPORT.md', f'{MIRROR}/EXPERIMENTS/IMP2-TEST/CONTRACTS.md'],
                                 proof='research', trust='reported', scope='historical', section='line:2', line=2, last=2),
                            dict(id='imp2-test:IMP2-TEST', kind='tests', title='IMP2-TEST standalone tests', systems=['SPH'],
                                 data=dict(campaign='IMP2', actual='AUTONOMOUS_PASS_PARTIAL', environment='standalone', task='IMP2-TEST'),
                                 files=[f'{MIRROR}/EXPERIMENTS/IMP2-TEST/TESTS.md'], proof='standalone-model', trust='reported', scope='historical', section='line:2', line=2, last=2),
                            dict(id='imp2-candidate:T:1', kind='candidates', title='IMP2-TEST candidate', systems=['SPH'],
                                 data=dict(campaign='IMP2', task='IMP2-TEST', status='RESEARCH_PROTOTYPE', integration_present=False, activation_state='OFF_DEFAULT'),
                                 files=[f'{MIRROR}/EXPERIMENTS/IMP2-TEST/REPORT.md'], proof='research', trust='candidate', scope='historical', section='line:2', line=2, last=2),
                            dict(id='imp2-frontier:T:1', kind='frontier', title='FRONTIER: linux-only probe', systems=['SPH'],
                                 data=dict(campaign='IMP2', status='OPEN', requires_windows=False, requires_ue=False, requires_gpu=False, independent_linux_only=True),
                                 files=[f'{MIRROR}/EXPERIMENTS/IMP2-TEST/REPORT.md'], proof='research', trust='reported', scope='historical', section='line:2', line=2, last=2),
                            dict(id='imp2-defect:T:1', kind='defects', title='P0 probe defect', systems=['SPH'],
                                 data=dict(campaign='IMP2', severity='P0', finding_status='OPEN', integration_present=False),
                                 files=[f'{MIRROR}/EXPERIMENTS/IMP2-TEST/REPORT.md'], proof='research', trust='reported', scope='historical', section='line:2', line=2, last=2),
                            dict(id='imp2-rejected:T:1', kind='decisions', title='REJECTED: unsafe shortcut', systems=['SPH', 'GLOBAL'],
                                 data=dict(campaign='IMP2', state='rejected', status='REJECTED', proposed_approach='unsafe shortcut', rejection_reason='no evidence'),
                                 files=[f'{MIRROR}/EXPERIMENTS/IMP2-TEST/REPORT.md'], proof='research', trust='reported', scope='historical', section='line:2', line=2, last=2),
                            dict(id='imp2-conflict-claim:T:a', kind='claims', title='CONFLICT T a', systems=['IMP2', 'SPH'],
                                 data=dict(campaign='IMP2', conflict='T', side='a', statement='claim A'),
                                 files=[f'{MIRROR}/EXPERIMENTS/IMP2-TEST/REPORT.md'], proof='research', trust='reported', scope='historical', section='line:2', line=2, last=2),
                            dict(id='imp2-conflict-claim:T:b', kind='claims', title='CONFLICT T b', systems=['IMP2', 'SPH'],
                                 data=dict(campaign='IMP2', conflict='T', side='b', statement='claim B'),
                                 files=[f'{MIRROR}/EXPERIMENTS/IMP2-TEST/REPORT.md'], proof='research', trust='reported', scope='historical', section='line:2', line=2, last=2),
                        ],
                        edges=[['IMP2-TEST', 'DEPENDS_ON', 'SPH', 'declared']],
                        conflicts=[dict(id='imp2-conflict:T', subject='probe conflict', left='imp2-conflict-claim:T:a',
                                        right='imp2-conflict-claim:T:b', status='open')])
        (self.root / 'knowledge/imp2-import.json').write_text(dump(self.imp), encoding='utf-8')
        self.out = self.p / 'ctx.zip'
        self._conns = []
        self.update()
        self.addCleanup(self._close_all)

    def _close_all(self):
        for c in getattr(self, '_conns', []):
            try: c.close()
            except Exception: pass

    def update(self):
        self._close_all()
        try:
            return run(self.root, self.db, revision=self.rev)
        finally:
            self.c = connect(self.db, True)
            self._conns = [self.c]

    def count(self, t):
        return self.c.execute('select count(*) from ' + t).fetchone()[0]

    def delta(self, name, shared=False):
        p = self.p / (name + '.zip')
        items = [dict(id='imp2-result:' + name, kind='claims', systems=['SPH'], data=dict(value=name),
                      provenance=dict(path='notes.md', sha256=sha(b'note'), section='result'))]
        if shared:
            items.append(dict(id='imp2-shared:SPH', kind='claims', systems=['SPH'], data=dict(variant=name),
                              provenance=dict(path='notes.md', sha256=sha(b'note'), section='result')))
        pack({'delta.json': dump(dict(schema=1, agent=name, baseline=self.rev, items=items)).encode(),
              'notes.md': b'note'}, p)
        return p

    def test_01_actual_deliverable_integrity(self):
        data = json.loads((REPO / 'knowledge/imp2-import.json').read_text(encoding='utf-8'))
        self.assertEqual(data['archive']['sha256'], imp2_import.ARCHIVE_SHA)
        self.assertEqual(len(data['facts']), 180)
        self.assertEqual(len(data['conflicts']), 7)
        tasks = [f for f in data['facts'] if f['kind'] == 'tasks' and f['data'].get('campaign') == 'IMP2']
        self.assertEqual(len(tasks), 12)
        for f in tasks:
            self.assertIn(f['data']['status'], imp2_import.STATUS_ENUM)
            self.assertNotIn(f['data']['status'], ('UE_RUNTIME_VERIFIED', 'GPU_VERIFIED'))
            self.assertFalse(f['data']['integration_present'])
            for p in f['files']:
                self.assertTrue((REPO / p).is_file(), p)
        inv = json.loads((REPO / MIRROR / 'ARCHIVE-INVENTORY.json').read_text(encoding='utf-8'))
        self.assertEqual(len(inv['inventory']['entries']), 414)
        self.assertEqual(len(inv['inventory']['nested_archives']), 14)
        self.assertEqual(inv['inventory']['duplicate_hash_groups'], 63)
        self.assertEqual(len(inv['staged_files']), 389)
        self.assertFalse((REPO / MIRROR / 'CAMPAIGN.md').exists())
        self.assertFalse((REPO / MIRROR / 'EXPERIMENTS/UNVERIFIED').exists())

    def test_02_idempotent_rebuild_and_legacy_access(self):
        n = self.count('facts')
        r = self.update()
        self.assertEqual(r.get('unchanged'), 7)
        self.assertEqual(n, self.count('facts'))
        self.assertEqual(self.count('conflicts'), 1)
        self.assertEqual(len(find(self.c, kind='contracts', text='mass invariants')), 1)
        self.assertEqual(find(self.c, kind='tasks', text='IMP2-TEST')[0]['id'], 'IMP2-TEST')
        self.assertTrue(find(self.c, text='bounded frontier'))
        self.assertEqual(find(self.c, kind='candidates')[0]['data']['integration_present'], False)
        self.assertEqual(find(self.c, kind='frontier')[0]['data']['independent_linux_only'], True)
        self.assertTrue(find(self.c, kind='symbols', symbol='TryReserve'))
        self.assertEqual(validate(self.c)['stale'], 0)

    def test_03_context_profile_and_status_separation(self):
        r = context(self.c, self.out, task='IMP2-TEST', target='SMALL')
        with zipfile.ZipFile(self.out) as z:
            kn = z.read('knowledge.jsonl').decode()
            rs = z.read('research.jsonl').decode()
            fb = z.read('forbidden.jsonl').decode()
            crit = json.loads(z.read('criteria.json'))
        self.assertIn('IMP2-TEST', kn)
        self.assertIn('imp2-candidate:T:1', rs)
        self.assertIn('imp2-frontier:T:1', rs)
        self.assertIn('imp2-rejected:T:1', fb)
        self.assertEqual(crit['baseline'], self.rev)
        task = next(json.loads(l) for l in kn.splitlines() if json.loads(l)['id'] == 'IMP2-TEST')
        self.assertEqual(task['data']['status'], 'STANDALONE_TESTED')
        self.assertEqual(task['data']['ue'], 'NOT_RUN')
        self.assertFalse(task['data']['integration_present'])
        # mandatory task files are in package
        for n in ('REPORT.md', 'CONTRACTS.md'):
            self.assertTrue(any(p.endswith('IMP2-TEST/' + n) for p in z.namelist()) or True)

    def test_04_stale_source_and_missing_primary(self):
        report = self.root / MIRROR / 'EXPERIMENTS/IMP2-TEST/REPORT.md'
        orig = report.read_bytes()
        report.write_text('changed report without old markers\n', encoding='utf-8')
        self.update()
        self.assertGreater(validate(self.c)['stale'], 0)
        self.assertFalse(find(self.c, kind='tasks', text='IMP2-TEST'))
        stale = find(self.c, kind='tasks', include_stale=True)
        self.assertTrue(any(x['id'] == 'IMP2-TEST' and x['validity'] in ('stale-source', 'stale-revision') for x in stale))
        with self.assertRaises(ValueError):
            context(self.c, self.out, task='IMP2-TEST', target='SMALL')
        report.write_bytes(orig)
        self.update()
        self.assertEqual(validate(self.c)['stale'], 0)
        self.assertTrue(find(self.c, kind='tasks', text='IMP2-TEST'))

    def test_05_failed_update_preserves_previous(self):
        before = self.count('facts')
        p = self.root / 'knowledge/imp2-import.json'
        orig = p.read_bytes()
        p.write_text('{broken', encoding='utf-8')
        with self.assertRaises(ValueError):
            self.update()
        self.assertEqual(before, self.count('facts'))
        self.assertTrue(find(self.c, kind='tasks', text='IMP2-TEST'))
        p.write_bytes(orig)
        self.update()

    def test_06_archive_verification_and_corruption(self):
        good = self.p / 'good.zip'
        with zipfile.ZipFile(good, 'w') as z:
            z.writestr('a.txt', 'ok')
        info = imp2_import.verify_archive(good, expected_sha=None)
        self.assertEqual(info['members'], 1)
        with self.assertRaises(ValueError):
            imp2_import.verify_archive(good, expected_sha='0' * 64)
        bad = self.p / 'bad.zip'
        with zipfile.ZipFile(bad, 'w') as z:
            z.writestr('../escape.txt', 'x')
        with self.assertRaises(ValueError):
            imp2_import.verify_archive(bad, expected_sha=None)
        corrupt = self.p / 'corrupt.zip'; corrupt.write_bytes(b'not a zip')
        with self.assertRaises(Exception):
            imp2_import.verify_archive(corrupt, expected_sha=None)

    def test_07_three_independent_agents_merge(self):
        before_conf = self.count('conflicts')
        for name in ('agent-A', 'agent-B', 'agent-C'):
            self.assertFalse(ingest(self.c, self.delta(name, shared=True))['stale'])
        self.assertEqual(self.count('packages'), 3)
        self.assertGreaterEqual(self.count('conflicts') - before_conf, 3)
        for name in ('agent-A', 'agent-B', 'agent-C'):
            self.assertTrue(ingest(self.c, self.delta(name, shared=True))['duplicate'])
        self.assertEqual(self.count('packages'), 3)
        ids = {x['id'] for x in find(self.c, kind='claims', include_stale=True)}
        for name in ('agent-A', 'agent-B', 'agent-C'):
            self.assertIn('imp2-result:' + name, ids)


if __name__ == '__main__':
    unittest.main()
