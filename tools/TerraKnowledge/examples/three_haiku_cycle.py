"""Practical simulation of three independent Haiku-style workers on a temp DB copy.

NOT real Haiku launches. It performs: context extraction -> prior-knowledge search ->
RESEARCH-TASK/RESEARCH-RESULT -> knowledge-delta packages -> sequential coordinator
ingest -> overlap dedup + intentional conflict detection -> re-import idempotency ->
audit/validate, while proving the source DB bytes are unchanged.
"""
import hashlib, json, shutil, subprocess, sys, tempfile, zipfile
from pathlib import Path
HOME = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HOME))
from kb import connect, sha, DB
from build_context import context
from ingest_package import ingest
from research_io import validate_task, validate_result, package_result
from validate import validate

TASKS = ['IMP2-04A', 'IMP2-04B', 'IMP2-04C']
AGENTS = ['worker-A', 'worker-B', 'worker-C']


def sh(*args, cwd=None):
    p = subprocess.run([sys.executable, *map(str, args)], capture_output=True, text=True, encoding='utf-8', cwd=cwd)
    if p.returncode != 0:
        raise SystemExit(f'command failed ({p.returncode}): {args}\n{p.stderr}\n{p.stdout}')
    return p.stdout


def main(db=DB):
    src = Path(db).resolve()
    before = sha(src.read_bytes())
    with tempfile.TemporaryDirectory(prefix='kb2-three-') as td:
        t = Path(td)
        work = t / 'work.sqlite'
        shutil.copyfile(src, work)
        c = connect(work, True)
        base_conf = c.execute('SELECT count(*) FROM conflicts').fetchone()[0]
        base_pk = c.execute('SELECT count(*) FROM packages').fetchone()[0]
        packages = []
        worker_summaries = []
        for idx, (task_id, agent) in enumerate(zip(TASKS, AGENTS)):
            wdir = t / agent; wdir.mkdir()
            ctx = wdir / 'context.zip'
            r = context(c, ctx, task=task_id, target='SMALL')
            with zipfile.ZipFile(ctx) as z:
                bad = z.testzip()
                if bad: raise SystemExit('context CRC error')
                for line in z.read('SHA256SUMS').decode().splitlines():
                    h, n = line.split('  ', 1)
                    if sha(z.read(n)) != h: raise SystemExit('context SHA mismatch ' + n)
                manifest = json.loads(z.read('MANIFEST.json'))
                cats = json.loads(z.read('categories.json'))
                knowledge_lines = z.read('knowledge.jsonl').decode().splitlines()
                research_lines = z.read('research.jsonl').decode().splitlines()
                # prior knowledge search from extracted context (read-only)
                prior_hits = []
                for line in research_lines + knowledge_lines:
                    if not line: continue
                    obj = json.loads(line)
                    text = json.dumps(obj, ensure_ascii=False).lower()
                    if any(k in text for k in ('bounded', 'durable', 'conflict', 'rewalk')):
                        prior_hits.append(obj.get('id'))
            baseline = manifest['baseline']; systems = manifest.get('systems', ['IMP2'])[:8]
            task = dict(schema_version=1, template=False, task_id='CYCLE-' + task_id, agent_id=agent,
                        baseline=baseline, scope=dict(systems=systems, description='Simulated independent Haiku-style review task for ' + task_id),
                        prerequisites=['bootstrap verified', 'context package SHA256SUMS verified'],
                        evidence=['context.zip MANIFEST/SHA256SUMS verified'],
                        contracts=['Preserve conflicts; do not promote standalone PASS to UE/GPU/runtime PASS'],
                        hypotheses=['Prior KB2 frontier and contracts can be recovered from compact context'],
                        acceptance_criteria=['result package validates, imports without touching source DB, repeat import is duplicate'],
                        environment=dict(runtime='Linux sandbox Python 3 stdlib + SQLite', ue_gpu_chaos='NOT_RUN'),
                        status='RESEARCH_PROTOTYPE')
            result = dict(schema_version=1, template=False, task_id='CYCLE-' + task_id, agent_id=agent,
                          baseline=baseline, status='RESEARCH_PROTOTYPE',
                          scope=dict(systems=systems, description='Simulated result; not a real Haiku run'),
                          prerequisites=task['prerequisites'], evidence=task['evidence'], contracts=task['contracts'],
                          hypotheses=task['hypotheses'], acceptance_criteria=task['acceptance_criteria'],
                          results=[
                              dict(id='cycle:' + agent + ':result', kind='claims', title='simulated result ' + agent,
                                   data=dict(agent=agent, task=task_id, prior_hits=prior_hits[:8], simulated=True,
                                             note='Simulation only; no UE/GPU/runtime claim.')),
                              dict(id='cycle:shared:overlap', kind='claims', title='overlapping shared contract observation',
                                   data=dict(shared='same-payload', statement='Refusal is not loss; keep caller retry.', simulated=True)),
                              dict(id='cycle:conflict:step-policy', kind='claims', title='intentional policy disagreement ' + agent,
                                   data=dict(agent=agent, question='step invariance policy / accumulation',
                                             position='documented limitation' if idx % 2 == 0 else 'accumulation candidate',
                                             simulated=True)),
                          ],
                          reproduce_commands=['simulation only; no shell experiments executed'],
                          measurements=[dict(metric='context_bytes', value=r['bytes'], unit='bytes'),
                                        dict(metric='context_parts', value=r['total_parts'], unit='count')],
                          limitations=['Simulation of workflow, not real Haiku models; no UE/GPU/Windows runtime.'],
                          negative_results=['Template-only workflow does not claim empirical physics or engine evidence.'],
                          conflicts=[dict(id='cycle:conflict:step-policy', statement='Intentional disagreement to exercise conflict detection; owner decision REQ-4 open.')],
                          implementation_candidates=[dict(path='none', note='no production candidate in simulation')],
                          hashes={'context_sha256': r['sha256'], 'context_bytes': r['bytes']},
                          environment=task['environment'])
            et = validate_task(task); er = validate_result(result)
            if et or er: raise SystemExit('invalid task/result: ' + repr(et + er))
            (wdir / 'RESEARCH-TASK.json').write_text(json.dumps(task, ensure_ascii=False, indent=1), encoding='utf-8')
            (wdir / 'RESEARCH-RESULT.json').write_text(json.dumps(result, ensure_ascii=False, indent=1), encoding='utf-8')
            pkg = wdir / 'knowledge-delta.zip'
            pinfo = package_result(result, pkg, task)
            packages.append(pkg)
            worker_summaries.append(dict(agent=agent, task=task_id, context_bytes=r['bytes'], context_parts=r['total_parts'],
                                         context_sha256=r['sha256'], prior_hits=len(prior_hits), package_items=pinfo['items'],
                                         package_sha256=pinfo['sha256']))
        ingested = [ingest(c, pkg) for pkg in packages]
        added_conf = c.execute('SELECT count(*) FROM conflicts').fetchone()[0] - base_conf
        added_pk = c.execute('SELECT count(*) FROM packages').fetchone()[0] - base_pk
        repeated = [ingest(c, pkg) for pkg in packages]
        if not all(x.get('duplicate') for x in repeated):
            raise SystemExit('repeat import not idempotent')
        val = validate(c, True)
        after = sha(src.read_bytes())
        if after != before:
            raise SystemExit('source DB changed')
        out = dict(simulation=True, real_haiku_runs=0, agents=3, packages=added_pk,
                   ingested_items=sum(x['items'] for x in ingested), conflicts_added=added_conf,
                   repeat_imports_duplicate=sum(1 for x in repeated if x.get('duplicate')),
                   source_unchanged=(before == after), strict_validate=val,
                   workers=worker_summaries,
                   note='Simulation of three independent Haiku-style workflows on a temp DB copy; canonical DB untouched.')
        print(json.dumps(out, ensure_ascii=False, indent=1))
        c.close()


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else DB)
