import json, sys, unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from kb import HOME, ROOT, sha
import research_io, ce1_import

REPO = HOME.parents[1]
MIRROR = 'research/terralab-convergence-engine-1'


class KB3Deliverable(unittest.TestCase):
    def test_01_ce1_import_and_mirror_integrity(self):
        inv = json.loads((REPO / MIRROR / 'ARCHIVE-INVENTORY.json').read_text(encoding='utf-8'))
        self.assertEqual(inv['archive']['sha256'], ce1_import.ARCHIVE_SHA)
        self.assertEqual(len(inv['entries']), 54)
        self.assertEqual(inv['sanitized_files'], 0)
        for e in inv['entries']:
            p = REPO / MIRROR / e['path']
            self.assertTrue(p.is_file(), e['path'])
            self.assertEqual(sha(p.read_bytes()), e['mirror_sha256'], e['path'])
        imp = json.loads((REPO / 'knowledge/ce1-import.json').read_text(encoding='utf-8'))
        self.assertEqual(len(imp['facts']), 426)
        self.assertEqual(len(imp['conflicts']), 3)
        results = json.loads((REPO / MIRROR / 'evidence/results.json').read_text(encoding='utf-8'))
        by_id = {x['id']: x for x in results}
        for it in json.loads((REPO / MIRROR / 'delta.json').read_text(encoding='utf-8'))['items']:
            self.assertEqual(it['data'], by_id[it['data']['id']])
        self.assertEqual(len(by_id), 17)

    def test_02_source_snapshot_hashes(self):
        inv = json.loads((REPO / MIRROR / 'SOURCE-INVENTORY.json').read_text(encoding='utf-8'))
        mp = {x['production_path']: x['sha256'] for x in inv['files']}
        results = json.loads((REPO / MIRROR / 'evidence/results.json').read_text(encoding='utf-8'))
        for r in results:
            self.assertIn(r['source'], mp, r['id'])
            self.assertEqual(mp[r['source']], r['sha256'], r['id'])
            p = REPO / MIRROR / 'SOURCE-CHANGES/project/Source' / r['source'][len('Game/Source/'):]
            self.assertTrue(p.is_file())
            self.assertEqual(sha(p.read_bytes()), r['sha256'], r['id'])

    def test_03_frontier_and_linux_tasks(self):
        cur = json.loads((REPO / 'knowledge/kb3-curation.json').read_text(encoding='utf-8'))
        self.assertEqual(len(cur['items']), 26)
        self.assertEqual(len(cur['linux_tasks']), 8)
        self.assertEqual(len([x for x in cur['items'] if x.get('origin') == 'KB2/IMP2']), 14)
        ids = {f['id'] for f in cur['facts'] if f['kind'] == 'tasks'}
        for i in range(1, 13):
            self.assertIn('KB3-F%02d' % i, ids)
        for i in range(1, 9):
            self.assertIn('KB3-L%02d' % i, ids)

    def test_04_required_reports_exist(self):
        req = ['OWNER-SUMMARY-RU.md', 'AUDIT-REPORT.md', 'INGESTION-REPORT.md', 'KNOWLEDGE-DELTA.json',
               'SYSTEM-DEPENDENCIES.json', 'CONTRACT-DELTA.json', 'RESEARCH-COVERAGE.json', 'RESEARCH-FRONTIER.json',
               'COMPUTATIONAL-BOTTLENECKS.json', 'CROSS-DOMAIN-RESEARCH-MAP.json', 'IMPLEMENTATION-CANDIDATES.json',
               'KNOWLEDGE-CONFLICTS.md', 'REJECTED-APPROACHES.md', 'LIMITATIONS.md', 'OWNER-DECISIONS-RU.md',
               'OWNER-DECISIONS-RU.json', 'CODEX-HANDOFF.md', 'DOT-QUICKSTART.txt', 'AGENT-QUICKSTART.txt',
               'PORTABLE-COVERAGE.json', 'TEST-REPORT.md', 'PERFORMANCE-REPORT.md', 'PUBLICATION-REPORT.md',
               'SECURITY-AUDIT.json', 'MIGRATION-REPORT.md']
        for n in req:
            self.assertTrue((HOME / n).is_file(), n)

    def test_05_templates_and_owner_decisions(self):
        task = research_io.load(HOME / 'RESEARCH-TASK.json')
        res = research_io.load(HOME / 'RESEARCH-RESULT.json')
        self.assertEqual(research_io.validate_task(task), [])
        self.assertEqual(research_io.validate_result(res), [])
        od = json.loads((HOME / 'OWNER-DECISIONS-RU.json').read_text(encoding='utf-8'))
        self.assertEqual(od['kb2_decisions'], 39)
        self.assertEqual(od['new_ce1_questions'], 4)
        self.assertEqual(od['applied_in_production'], 0)
        self.assertEqual(od['counts']['total'], 43)
        self.assertTrue(all(not d.get('applied_in_production') for d in od['decisions']))

    def test_06_no_status_promotion_in_import(self):
        imp = json.loads((REPO / 'knowledge/ce1-import.json').read_text(encoding='utf-8'))
        self.assertEqual(sum(1 for f in imp['facts'] if f['id'].startswith('ce1-result:')), 17)
        for f in imp['facts']:
            if f['id'].startswith('ce1-'):
                self.assertIn(f['trust'], ('reported', 'open', 'proposed'), f['id'])
                self.assertNotIn(f['trust'], ('verified', 'approved'), f['id'])
        for f in imp['facts']:
            if f['id'].startswith('ce1-result:'):
                self.assertIn('NOT_RUN', f['data']['independent_rerun'])


if __name__ == '__main__':
    unittest.main()
