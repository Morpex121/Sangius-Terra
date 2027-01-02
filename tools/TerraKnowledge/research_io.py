"""Research task/result schema validation and conversion to Knowledge-Delta v1 packages.

Python 3 stdlib only. A result package is inert data: the coordinator imports it with
ingest_package.py; workers never edit SQLite. No downloaded code is executed.
"""
import argparse, hashlib, json, re, sys, zipfile
from pathlib import Path
from kb import safe_path

HOME = Path(__file__).resolve().parent
STATUS = {'NOT_RUN', 'IN_PROGRESS', 'DESIGN_ONLY', 'RESEARCH_PROTOTYPE', 'STANDALONE_TESTED',
          'PARTIAL', 'BLOCKED', 'UE_RUNTIME_VERIFIED', 'GPU_VERIFIED', 'SUPERSEDED', 'REJECTED', 'UNKNOWN'}
KINDS = {'claims', 'statuses', 'tests', 'performance', 'defects', 'decisions', 'tasks', 'contracts',
         'systems', 'patches', 'experiments', 'results', 'proposals'}
REQUIRED_TASK = ['schema_version', 'task_id', 'agent_id', 'baseline', 'scope', 'prerequisites',
                 'evidence', 'contracts', 'hypotheses', 'acceptance_criteria', 'status']
REQUIRED_RESULT = ['schema_version', 'task_id', 'agent_id', 'baseline', 'scope', 'prerequisites', 'evidence',
                   'contracts', 'hypotheses', 'acceptance_criteria', 'results', 'reproduce_commands',
                   'measurements', 'limitations', 'negative_results', 'conflicts',
                   'implementation_candidates', 'hashes', 'status']


def sha(b):
    return hashlib.sha256(b).hexdigest()


def load(path):
    return json.loads(Path(path).read_text(encoding='utf-8'))


def _nonempty(s):
    return isinstance(s, str) and bool(s.strip())


def _check_common(o, required):
    errs = []
    if not isinstance(o, dict):
        return ['root must be an object']
    for k in required:
        if k not in o:
            errs.append('missing field: ' + k)
    if o.get('schema_version') != 1:
        errs.append('schema_version must be 1')
    for k in ('task_id', 'agent_id'):
        if k in o and not (isinstance(o[k], str) and re.fullmatch(r'[a-zA-Z0-9._:-]{1,120}', o[k])):
            errs.append(k + ' must match [a-zA-Z0-9._:-]{1,120}')
    if 'baseline' in o and not (isinstance(o['baseline'], str) and re.fullmatch(r'[0-9a-f]{40}', o['baseline'])):
        errs.append('baseline must be 40 lowercase hex')
    if 'status' in o and o['status'] not in STATUS:
        errs.append('status must be one of ' + ','.join(sorted(STATUS)))
    for k in ('prerequisites', 'evidence', 'contracts', 'hypotheses', 'acceptance_criteria'):
        if k in o and not isinstance(o[k], list):
            errs.append(k + ' must be a list')
    for k in ('scope',):
        if k in o and not (isinstance(o[k], (str, dict)) and bool(o[k])):
            errs.append(k + ' must be a non-empty string or object')
    if 'acceptance_criteria' in o and isinstance(o['acceptance_criteria'], list) and not o['acceptance_criteria']:
        errs.append('acceptance_criteria must not be empty')
    return errs


def validate_task(o):
    errs = _check_common(o, REQUIRED_TASK)
    if isinstance(o, dict):
        if not isinstance(o.get('status'), str) or o.get('status') not in {'NOT_RUN', 'DESIGN_ONLY', 'RESEARCH_PROTOTYPE', 'BLOCKED', 'UNKNOWN'}:
            errs.append('task status should be NOT_RUN/DESIGN_ONLY/RESEARCH_PROTOTYPE/BLOCKED/UNKNOWN')
    return errs


def validate_result(o):
    errs = _check_common(o, REQUIRED_RESULT)
    if not isinstance(o, dict):
        return errs
    for k in ('results', 'reproduce_commands', 'measurements', 'limitations', 'negative_results', 'conflicts',
              'implementation_candidates'):
        if k in o and not isinstance(o[k], list):
            errs.append(k + ' must be a list')
    if 'hashes' in o and not isinstance(o['hashes'], dict):
        errs.append('hashes must be an object')
    if 'results' in o and isinstance(o['results'], list) and not o['results'] and o.get('status') not in ('NOT_RUN', 'IN_PROGRESS'):
        errs.append('results should not be empty unless status is NOT_RUN/IN_PROGRESS')
    if isinstance(o.get('status'), str) and o['status'] in ('UE_RUNTIME_VERIFIED', 'GPU_VERIFIED'):
        # Allowed only if the result explicitly carries matching evidence type/environment markers.
        ev = str(o.get('environment', '')) + ' ' + ' '.join(str(x) for x in o.get('evidence', []))
        if not any(x in ev for x in ('UE', 'Unreal', 'GPU', 'D3D12', 'RTX')):
            errs.append('status promotion requires explicit UE/GPU runtime evidence, not standalone claims')
    return errs


def _systems(result):
    sc = result.get('scope', {})
    if isinstance(sc, dict):
        s = sc.get('systems') or sc.get('system') or []
        if isinstance(s, str): s = [s]
    else:
        s = []
    return [str(x)[:80] for x in s] or ['GLOBAL']


def _pack(files, path):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(path, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for n, b in sorted(files.items()):
            safe_path(n)
            info = zipfile.ZipInfo(n, (2000, 1, 1, 0, 0, 0)); info.create_system = 3; info.external_attr = 0o100644 << 16
            z.writestr(info, b, compress_type=zipfile.ZIP_DEFLATED, compresslevel=6)


def package_result(result, out, task=None, notes=None):
    """Convert a validated RESEARCH-RESULT into a Knowledge-Delta v1 zip.

    Uses result.json as the provenance source for all generated items. The source
    database is never modified.
    """
    errs = validate_result(result)
    if errs:
        raise ValueError('invalid research result: ' + '; '.join(errs))
    task_id = result['task_id']; agent = result['agent_id']; baseline = result['baseline']; systems = _systems(result)
    result_bytes = (json.dumps(result, ensure_ascii=False, indent=1, sort_keys=True) + '\n').encode('utf-8')
    notes_text = notes if notes is not None else (
        f"# Research result {task_id} by {agent}\nBaseline: {baseline}\nStatus: {result.get('status')}\n\n"
        + '\n'.join(f"- {x}" for x in (result.get('limitations') or [])) + '\n')
    notes_bytes = notes_text.encode('utf-8')
    files = {'result.json': result_bytes, 'notes.md': notes_bytes}
    if task is not None:
        files['task.json'] = (json.dumps(task, ensure_ascii=False, indent=1, sort_keys=True) + '\n').encode('utf-8')
    rsha = sha(result_bytes)
    items = []
    def add_item(iid, kind, data, section='result.json'):
        items.append(dict(id=iid, kind=kind, title=data.get('title', iid), systems=systems, data=data,
                          provenance=dict(path='result.json', sha256=rsha, section=section)))
    add_item('result:' + task_id + ':' + agent, 'results', dict(task_id=task_id, agent_id=agent, baseline=baseline,
             status=result.get('status'), scope=result.get('scope'), results=result.get('results'),
             reproduce_commands=result.get('reproduce_commands'), measurements=result.get('measurements'),
             limitations=result.get('limitations'), negative_results=result.get('negative_results'),
             conflicts=result.get('conflicts'), implementation_candidates=result.get('implementation_candidates'),
             hashes=result.get('hashes')), 'results')
    for i, r in enumerate(result.get('results') or []):
        if isinstance(r, dict) and r.get('id') and r.get('kind') in KINDS:
            d = r.get('data') if isinstance(r.get('data'), dict) else {'value': r.get('value')}
            add_item(str(r['id']), r['kind'], d, 'results/' + str(i))
    for i, m in enumerate(result.get('measurements') or []):
        d = m if isinstance(m, dict) else {'value': m}
        add_item('result:' + task_id + ':measure:' + str(i), 'performance', d, 'measurements/' + str(i))
    for i, c in enumerate(result.get('conflicts') or []):
        d = c if isinstance(c, dict) else {'statement': str(c)}
        add_item('result:' + task_id + ':conflict:' + str(i), 'claims', d, 'conflicts/' + str(i))
    for i, c in enumerate(result.get('implementation_candidates') or []):
        d = c if isinstance(c, dict) else {'path': str(c)}
        add_item('result:' + task_id + ':candidate:' + str(i), 'proposals', d, 'implementation_candidates/' + str(i))
    delta = dict(schema=1, agent=agent, baseline=baseline, items=items)
    files['delta.json'] = json.dumps(delta, ensure_ascii=False, sort_keys=True).encode('utf-8')
    files['SHA256SUMS'] = ''.join(sha(b) + '  ' + n + '\n' for n, b in sorted(files.items()) if n != 'SHA256SUMS').encode('utf-8')
    _pack(files, out)
    return dict(path=str(out), agent=agent, baseline=baseline, items=len(items), sha256=sha(Path(out).read_bytes()))


def main():
    a = argparse.ArgumentParser(description=__doc__)
    sub = a.add_subparsers(dest='cmd', required=True)
    v1 = sub.add_parser('validate-task'); v1.add_argument('file')
    v2 = sub.add_parser('validate-result'); v2.add_argument('file')
    p = sub.add_parser('package'); p.add_argument('result'); p.add_argument('--task'); p.add_argument('--out', required=True); p.add_argument('--notes')
    o = a.parse_args()
    if o.cmd == 'validate-task':
        e = validate_task(load(o.file))
    elif o.cmd == 'validate-result':
        e = validate_result(load(o.file))
    else:
        res = load(o.result); task = load(o.task) if o.task else None
        if task:
            e = validate_task(task) + validate_result(res)
        else:
            e = validate_result(res)
        if e:
            print(json.dumps(dict(ok=False, errors=e))); sys.exit(1)
        print(json.dumps(dict(ok=True, **package_result(res, o.out, task, Path(o.notes).read_text(encoding='utf-8') if o.notes else None)))); return
    if e:
        print(json.dumps(dict(ok=False, errors=e))); sys.exit(1)
    print(json.dumps(dict(ok=True)))


if __name__ == '__main__':
    main()
