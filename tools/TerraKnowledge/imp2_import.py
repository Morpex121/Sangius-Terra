"""Read-only inventory and structured ingestion of TERRALAB-CONVERGENCE-IMPLEMENTATION-2.

The original ZIP is never modified.  The script verifies its SHA256/CRC, walks nested
archives, stages a sanitized technical mirror under research/terralab-convergence-
implementation-2/ and writes knowledge/imp2-import.json for the rebuildable SQLite
projection.  It never executes downloaded code.
"""
import argparse, collections, csv, hashlib, io, json, os, re, shutil, subprocess, sys, tempfile, zipfile
from pathlib import Path

HOME = Path(__file__).resolve().parent
ROOT = HOME.parents[1]
ARCHIVE_NAME = 'TERRALAB-CONVERGENCE-IMPLEMENTATION-2-FINAL.zip'
ARCHIVE_SHA = 'f24420e0ca1cb3d1b27c4b34a6a93b760f5fa843bac589a49c9ad3f91f460397'
ARCHIVE_BYTES = 52926288
PINNED = '0c4a83f4f4d2c227c5c6eacb695287c810329f9a'
CURRENT = '877a84ad77f8194a78be740f8e2af65b0dfa2d9d'
MIRROR = 'research/terralab-convergence-implementation-2'
STATUS_ENUM = ['DESIGN_ONLY', 'RESEARCH_PROTOTYPE', 'STANDALONE_TESTED', 'ENGINE_INTEGRATED',
               'UE_RUNTIME_VERIFIED', 'GPU_VERIFIED', 'PARTIAL', 'BLOCKED', 'SUPERSEDED',
               'REJECTED', 'UNKNOWN']
EXCLUDE_TOP = {'CAMPAIGN.md', 'PROGRESS.json', 'MANIFEST.json', 'SHA256SUMS'}
EXCLUDE_DIRS = {'INPUT', 'UNVERIFIED'}
SANITIZE_RX = re.compile(r'(?i)(?:/home/[A-Za-z0-9_.-]+/|C:[\\/]Users[\\/][^\\/\s"\']+[\\/]?)')
SENSITIVE_LINE = re.compile(r'(?i)\b[a-z]:[\\/](?:Users|Temp|Windows|Program Files)[\\/]|/home/\w+/|[\w.%-]+@[\w.-]+\.[a-z]{2,}|\b(?:ghp_|github_pat_|AKIA)[a-z0-9_]{14,}|-----BEGIN (?:RSA |EC )?PRIVATE KEY')


def sha_bytes(b):
    return hashlib.sha256(b).hexdigest()


def sanitize(text):
    return SANITIZE_RX.sub('sandbox/', text)


def safe_member(name):
    if not name or name.startswith('/') or '\\' in name or any(p in ('', '.', '..') for p in name.split('/')):
        raise ValueError('unsafe archive member ' + repr(name))
    return name


def verify_archive(path, expected_sha=ARCHIVE_SHA):
    path = Path(path)
    raw = path.read_bytes()
    got = sha_bytes(raw)
    if expected_sha and got != expected_sha:
        raise ValueError(f'archive SHA256 mismatch: {got}')
    with zipfile.ZipFile(path) as z:
        bad = z.testzip()
        if bad is not None:
            raise ValueError('archive CRC error: ' + bad)
        names = z.namelist()
        if len(names) != len(set(names)):
            raise ValueError('duplicate archive member names')
        for n in names:
            safe_member(n)
    return dict(name=path.name, sha256=got, bytes=len(raw), members=len(names))


def _nested_zip_info(zpath, rel, data):
    out = dict(path=rel, sha256=sha_bytes(data), bytes=len(data), kind='nested_zip')
    try:
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            bad = z.testzip()
            if bad is not None:
                raise ValueError('CRC ' + bad)
            members = []
            for info in z.infolist():
                if info.is_dir():
                    continue
                safe_member(info.filename)
                b = z.read(info.filename)
                members.append(dict(path=info.filename, sha256=sha_bytes(b), bytes=len(b)))
            out.update(crc_ok=True, members=members, member_count=len(members))
    except Exception as e:
        out.update(crc_ok=False, error=str(e), members=[])
    return out


def inventory_archive(path):
    entries = []
    nested = []
    with zipfile.ZipFile(path) as z:
        for info in z.infolist():
            if info.is_dir():
                continue
            rel = safe_member(info.filename)
            data = z.read(rel)
            rec = dict(path=rel, sha256=sha_bytes(data), bytes=len(data))
            if rel.lower().endswith('.zip'):
                rec['nested'] = _nested_zip_info(rel, rel, data)
                nested.append(rec['nested'])
            elif rel.lower().endswith('.bundle'):
                rec['kind'] = 'git_bundle'
            entries.append(rec)
    # exact duplicate content groups among outer entries
    by_hash = collections.defaultdict(list)
    for e in entries:
        by_hash[e['sha256']].append(e['path'])
    duplicates = {h: ps for h, ps in by_hash.items() if len(ps) > 1}
    # compare nested final envelopes with staged outer payload files
    return dict(archive=ARCHIVE_NAME, sha256=ARCHIVE_SHA, bytes=ARCHIVE_BYTES,
                entries=entries, nested_archives=nested,
                duplicate_hash_groups=len(duplicates),
                duplicate_groups=[dict(sha256=h, paths=ps) for h, ps in sorted(duplicates.items())])


def should_stage(rel):
    parts = rel.split('/')
    top = parts[0]
    if top in EXCLUDE_TOP:
        return False
    if any(p in EXCLUDE_DIRS for p in parts):
        return False
    if rel.lower().endswith(('.zip', '.bundle')):
        return False
    if top == 'PATCHES' and not rel.lower().endswith('.patch'):
        return False
    return True


def stage_mirror(path, root):
    dest_root = Path(root) / MIRROR
    if dest_root.exists():
        shutil.rmtree(dest_root)
    dest_root.mkdir(parents=True)
    copied = {}
    with zipfile.ZipFile(path) as z:
        for info in z.infolist():
            if info.is_dir():
                continue
            rel = safe_member(info.filename)
            if not should_stage(rel):
                continue
            raw = z.read(rel)
            try:
                text = raw.decode('utf-8')
            except UnicodeDecodeError:
                # binary not needed for technical mirror; keep only text payloads
                continue
            clean = sanitize(text)
            dst = dest_root / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_text(clean, encoding='utf-8', newline='\n')
            copied[rel] = dict(shadow_path=(Path(MIRROR) / rel).as_posix(),
                               source_sha256=sha_bytes(raw), mirror_sha256=sha_bytes(clean.encode('utf-8')),
                               bytes=len(clean.encode('utf-8')), sanitized=(clean != text),
                               source_bytes=len(raw))
    return copied


def read_stage(root, rel):
    p = (Path(root) / rel) if rel.startswith('project/') else (Path(root) / MIRROR / rel)
    return p.read_text(encoding='utf-8')


def find_line(root, rel, needle):
    t = read_stage(root, rel)
    for i, l in enumerate(t.splitlines(), 1):
        if needle.lower() in l.lower():
            return i
    return 1


def fact(id, kind, title, systems, data, files, root, mirror_rel, needle=None, proof='research', trust='reported', scope='historical', line=None, section=None):
    if line is None:
        line = find_line(root, mirror_rel, needle) if needle else 1
    prefix = MIRROR + '/'
    files = [prefix + f if not f.startswith(('project/', 'knowledge/', 'research/')) else f for f in files]
    return dict(id=id, kind=kind, title=title, systems=systems, data=data, files=files,
                proof=proof, trust=trust, scope=scope, section=section or ('line:' + str(line)),
                line=line, last=line, mirror_source=mirror_rel)


SYSTEMS = {'A': ['WMS', 'FRAME', 'SIM', 'IMP2'], 'B': ['UCT', 'AM', 'HEAT', 'RUNES', 'IMP2'],
           'C': ['SIM', 'K5', 'ARS', 'SPH', 'IMP2']}
TASK_INFO = {
    'IMP2-01A': ('A', '01', 'bounded compaction + durable receipts'),
    'IMP2-01B': ('B', '01', 'atomic physical commit ledger'),
    'IMP2-01C': ('C', '01', 'bounded resident frontier/resumable cursor'),
    'IMP2-02A': ('A', '02', 'bounded worker, platform backend, WAL reconciliation'),
    'IMP2-02B': ('B', '02', 'conductivity migration analysis and refused heat semantics'),
    'IMP2-02C': ('C', '02', 'real capacity counters, age/debt, model-only adapters'),
    'IMP2-03A': ('A', '03', 'cross-review of B physics/commit contract'),
    'IMP2-03B': ('B', '03', 'cross-review of C bounded frontier'),
    'IMP2-03C': ('C', '03', 'cross-review of A persistence worker'),
    'IMP2-04A': ('A', '04', 'final persistence candidate: duplicate-only batch, retry, durability'),
    'IMP2-04B': ('B', '04', 'final physics candidate: two-phase receipt, conflict, fail-closed'),
    'IMP2-04C': ('C', '04', 'final runtime candidate: stale ResumeBits fix, bounds and fairness'),
}
INTERMEDIATE_SUPERSEDES = {t: 'IMP2-04' + t[-1] for t in TASK_INFO if t[5:7] in ('01', '02', '03')}
FINAL_COMMITS = {'A': '1a7e519d9c0775d61d80e794669e6970c6f46348',
                 'B': '17336c50bffaf7be4c6281a0febb0f84bfa1dfaa',
                 'C': '90ca8b95a7724813835c436000a534d5fa701a8c'}


def build_facts(root, inv, copied):
    facts, edges, conflicts = [], [], []
    # --- top-level task rows from STATE.tsv / TEST-RESULTS.csv / BRANCHES.json
    state = {}
    for r in csv.DictReader(read_stage(root, 'STATE.tsv').splitlines(), delimiter='\t'):
        state[r['task']] = r
    tests = {r['task']: r for r in csv.DictReader(read_stage(root, 'TEST-RESULTS.csv').splitlines())}
    branches = json.loads(read_stage(root, 'BRANCHES.json'))
    status_map = {}
    for tid, (agent, stage, focus) in TASK_INFO.items():
        st = state[tid]
        tr = tests[tid]
        report = f'EXPERIMENTS/{tid}/REPORT.md'
        contracts = f'EXPERIMENTS/{tid}/CONTRACTS.md'
        tests_md = f'EXPERIMENTS/{tid}/TESTS.md'
        lim = f'EXPERIMENTS/{tid}/LIMITATIONS.md'
        owner = f'EXPERIMENTS/{tid}/OWNER-DECISIONS.md'
        code_dir = f'EXPERIMENTS/{tid}/CODE'
        is_review = stage == '03'
        lifecycle = 'PARTIAL' if is_review else 'STANDALONE_TESTED'
        version_state = 'SUPERSEDED' if tid in INTERMEDIATE_SUPERSEDES else 'RESEARCH_PROTOTYPE'
        status_map[tid] = lifecycle
        required = [MIRROR + '/' + report, MIRROR + '/' + contracts, MIRROR + '/' + tests_md, MIRROR + '/OWNER-SUMMARY-RU.md']
        if lim in copied:
            required.append(MIRROR + '/' + lim)
        files = [report, contracts, tests_md, owner, f'EXPERIMENTS/{tid}/BASELINE.json', f'EXPERIMENTS/{tid}/CHANGES.tsv',
                 'OWNER-SUMMARY-RU.md', 'LIMITATIONS.md', 'REQUIRED-FIXES.md', 'OWNER-DECISIONS.md']
        if lim in copied:
            files.append(lim)
        log_files = [p for p in copied if p.startswith(f'RAW-LOGS/{tid}/')]
        files.extend(log_files[:12])
        d = dict(
            campaign='IMP2', experiment=tid, agent=agent, stage=stage, focus=focus,
            status=lifecycle, campaign_status=st['status'], implementation_present=not is_review,
            integration_present=False, evidence_type=('cross_review_and_probes' if is_review else 'standalone_cpp20_tests'),
            check_result=('REVIEW_COMPLETE_FINDINGS' if is_review else 'AUTONOMOUS_PASS_PARTIAL'),
            freshness=('pinned_0c4a83f4_only; historical' if tid in INTERMEDIATE_SUPERSEDES else 'pinned_0c4a83f4_only; candidate'),
            activation_state=('NOT_WIRED_DEFAULT_OFF' if not is_review else 'NO_RUNTIME_CHANGE'),
            artifact_state=version_state, superseded_by=INTERMEDIATE_SUPERSEDES.get(tid),
            source_baseline=PINNED, current_kb_baseline=CURRENT,
            applicability='research evidence on pinned 0c4a83f4; NEVER promoted to 877a84ad/UE/GPU',
            artifact=st['artifact'], artifact_sha256=st['sha'], summary=st['blocker'],
            reported_scope=tr['reported_or_verified_scope'], ue=tr['UE'], gpu=tr['GPU'],
            chaos=tr['Chaos'], windows=tr['Windows'],
            goal=f'{tid} ({agent}) — {focus}',
            acceptance=st['blocker'],
            required=required, knowledge=SYSTEMS[agent], defects=[], depends_on=[],
            environment='Linux sandbox, standalone g++ 14.2.0 C++20; UE/GPU/Chaos/Windows runtime NOT_RUN',
            test=f'imp2-test:{tid}', return_files=['notes.md', 'items.json'],
        )
        if agent in branches and branches[agent].get('selected_task') == tid:
            d['branch'] = branches[agent].get('branch')
            d['candidate_commit'] = branches[agent].get('candidate_commit_reported')
            d['publication'] = branches[agent].get('publication')
            d['patch_apply_check'] = branches[agent].get('patch_apply_check')
        facts.append(fact(tid, 'tasks', f'{tid} {focus}', SYSTEMS[agent], d,
                          files, root, report, 'Статус' if 'Статус' in read_stage(root, report) else '# REPORT'))
        # one compact test record per task
        td = dict(actual=st['status'], environment='standalone g++ 14.2.0; no UE', task=tid,
                  test_suite=f'EXPERIMENTS/{tid}/TESTS.md', log_files=log_files,
                  reported_scope=tr['reported_or_verified_scope'], ue='NOT_RUN', gpu='NOT_RUN',
                  chaos='NOT_RUN', windows=tr['Windows'], verification_level='PARTIAL_STANDALONE',
                  note='Autonomous standalone PASS is not UE/engine integration evidence.')
        facts.append(fact('imp2-test:' + tid, 'tests', f'{tid} standalone test evidence', SYSTEMS[agent], td,
                          [tests_md] + log_files[:6] + ['TEST-RESULTS.csv'], root, tests_md, 'SUMMARY' if 'SUMMARY' in read_stage(root, tests_md) else 'Результаты'))
        # branch record for final commits
        if agent in branches and tid == 'IMP2-04' + agent:
            b = branches[agent]
            bd = dict(branch=b.get('branch'), candidate_commit=b.get('candidate_commit_reported'),
                      pinned_base=PINNED, required_previous_commit=b.get('required_previous_commit'),
                      patch_apply_check=b.get('patch_apply_check'), remote_sha=b.get('remote_sha'),
                      remote_verification=b.get('remote_verification'), publication=b.get('publication'),
                      bundle_verification={k: b.get('bundle_verification', {}).get(k) for k in ('verify_rc', 'heads', 'pinned_ancestor_rc', 'prior_ancestor_rc', 'path_set_matches')},
                      note='Verified bundle/ancestry; not pushed to GitHub; not production integration.')
            facts.append(fact('imp2-branch:' + agent, 'branches', f'IMP2 branch {agent} final candidate', ['IMP2'] + SYSTEMS[agent], bd,
                              ['BRANCHES.json', b.get('patch') or 'BRANCHES.json', f'EXPERIMENTS/{tid}/REPORT.md'], root, 'BRANCHES.json', f'"candidate_commit_reported": "{b.get("candidate_commit_reported")}"'))
    # --- measurements (30 rows from PERFORMANCE-RESULTS.csv)
    perf_rel = 'PERFORMANCE-RESULTS.csv'
    rows = list(csv.DictReader(read_stage(root, perf_rel).splitlines()))
    for i, r in enumerate(rows, 2):
        tid = r['task']
        agent = TASK_INFO[tid][0]
        ev = r['evidence_path']
        files = [perf_rel]
        if ev in copied:
            files.append(ev)
        d = dict(campaign='IMP2', task=tid, workload=r['workload'], metric=r['metric'], value=r['value'],
                 unit=r['unit'], evidence_path=ev, scope=r['scope'], source_baseline=PINNED,
                 environment='standalone C++ microbenchmark', note='Not FPS; not UE runtime measurement.')
        facts.append(fact(f'imp2-measure:{tid}:{i}', 'measurements', f'{tid} {r["metric"]} {r["workload"]}', SYSTEMS[agent], d,
                          files, root, perf_rel, f'{tid},{r["workload"]},{r["metric"]}' if False else None, line=i, section=f'csv:{i}'))
        facts[-1]['files'] = [MIRROR + '/' + f for f in files]
        facts[-1]['mirror_source'] = perf_rel
    # --- source-change candidates
    cs_rel = 'CHANGESET-MANIFEST.csv'
    crows = list(csv.DictReader(read_stage(root, cs_rel).splitlines()))
    for i, r in enumerate(crows, 2):
        agent = r['agent']
        tid = r['selected_task']
        src_copy = 'SOURCE-CHANGES/' + agent + '/' + r['path']
        patch = r['patch']
        files = [cs_rel, patch]
        if src_copy in copied:
            files.append(src_copy)
        platform = {'A': 'POSIX backend; Win32 syntax shim only; native Windows runtime NOT_RUN',
                    'B': 'standalone C++ contract headers; UE/UHT/Chaos/Windows NOT_RUN',
                    'C': 'standalone TerraWakeCascade.h; native SliceRouter binding BLOCKED'}[agent]
        d = dict(campaign='IMP2', task=tid, agent=agent, branch=r['branch'], path=r['path'],
                 insertions=int(r['insertions']), deletions=int(r['deletions']),
                 pinned_base_sha256=r['pinned_base_sha256'], source_copy_sha256=r['source_copy_sha256'],
                 patch_sha256=r['patch_sha256'], patch=patch, apply_check=r['apply_check'],
                 source_copy_status=r['source_copy_status'], status='RESEARCH_PROTOTYPE',
                 implementation_present=True, integration_present=False,
                 activation_state='CANDIDATE_OFF_DEFAULT', production_default_changed=False,
                 platform=platform, source_baseline=PINNED, transfer_requires_owner_review=True)
        facts.append(fact(f'imp2-candidate:{tid}:{i}', 'candidates', f'{tid} candidate change {r["path"]}', SYSTEMS[agent], d,
                          files, root, cs_rel, line=i, section=f'csv:{i}'))
    # patch records
    for agent in 'ABC':
        b = branches[agent]
        if b.get('patch') and b['patch'] in copied:
            d = dict(campaign='IMP2', task='IMP2-04' + agent, agent=agent, patch=b['patch'],
                     patch_sha256=b.get('patch_sha256'), apply_check=b.get('patch_apply_check'),
                     base=PINNED, commit=b.get('candidate_commit_reported'), bundle=b.get('bundle_verification', {}).get('bundle'),
                     bundle_verify_rc=b.get('bundle_verification', {}).get('verify_rc'),
                     publication=b.get('publication'), production_integration=False,
                     status='RESEARCH_PROTOTYPE', activation_state='CANDIDATE_OFF_DEFAULT')
            facts.append(fact(f'imp2-patch:{agent}', 'candidates', f'IMP2-04{agent} cumulative patch/bundle', SYSTEMS[agent], d,
                              [b['patch'], 'BRANCHES.json'], root, 'BRANCHES.json', f'"patch": "{b["patch"]}"'))
    # --- contracts: final contract package rows + shared boundary + key extracted contracts
    con_rel = 'CONTRACTS.csv'
    for i, r in enumerate(csv.DictReader(read_stage(root, con_rel).splitlines()), 2):
        agent = r['agent']
        rel = r['contract_path']
        d = dict(campaign='IMP2', agent=agent, task=r['task'], ownership=r['ownership'],
                 contract_path=rel, contract_sha256=r['contract_sha256'], scope=r['scope'],
                 status='RESEARCH_PROTOTYPE', authority='candidate branch; owner approval open',
                 implementation_present=True, integration_present=False, activation_state='CANDIDATE_OFF_DEFAULT',
                 source_baseline=PINNED)
        facts.append(fact(f'imp2-contract:{agent}', 'contracts', f'IMP2-04{agent} candidate contract package', SYSTEMS[agent], d,
                          [rel, con_rel, 'OWNER-SUMMARY-RU.md'], root, rel, '#', trust='candidate'))
    facts.append(fact('imp2-contract:shared-boundary', 'contracts', 'IMP2 shared boundary contract (proposal)',
                      ['IMP2', 'WMS', 'UCT', 'SIM'], dict(
                          campaign='IMP2', rule=read_stage(root, 'SHARED-CONTRACTS.md').strip(),
                          authority='shared proposal; not owner approval of open policy',
                          status='DESIGN_ONLY', implementation_present=False, integration_present=False,
                          activation_state='PROPOSAL_ONLY', source_baseline=PINNED),
                      ['SHARED-CONTRACTS.md'], root, 'SHARED-CONTRACTS.md', 'Shared record semantic fields', trust='candidate'))
    key_contracts = [
        ('01A-compaction', 'EXPERIMENTS/IMP2-01A/CONTRACTS.md', '| Память |', 'IMP2-01A compaction memory guarantee and generation/manifest contract', 'A'),
        ('01B-atomic-ledger', 'EXPERIMENTS/IMP2-01B/CONTRACTS.md', 'ECommitStatus', 'Atomic physical commit ledger: Commit/Pair/Duplicate/Refused/StaleRevision, fail-closed', 'B'),
        ('01C-resident-frontier', 'EXPERIMENTS/IMP2-01C/CONTRACTS.md', 'K5 counters', 'Bounded resident frontier with resumable cursor; default OFF; requests identity counter invariant', 'C'),
        ('02A-platform-backend', 'EXPERIMENTS/IMP2-02A/CONTRACTS.md', 'SyncDirectory', 'POSIX/Windows persistence backend mapping (fsync/FlushFileBuffers, link/CreateHardLinkW, locks)', 'A'),
        ('02B-R05-migration', 'EXPERIMENTS/IMP2-02B/CONTRACTS.md', 'K4', 'R-05 conductivity migration analysis only; original baseline required; default Legacy unchanged', 'B'),
        ('02B-R07-refusal', 'EXPERIMENTS/IMP2-02B/CONTRACTS.md', 'K5', 'R-07 refused reaction heat leaves state unchanged; no release/carry; counters descriptive', 'B'),
        ('02B-R09-magical', 'EXPERIMENTS/IMP2-02B/CONTRACTS.md', 'K6', 'R-09 magical conductivity remains separate contract', 'B'),
        ('04A-worker-final', 'EXPERIMENTS/IMP2-04A/CONTRACTS.md', 'Caller-retry', '04A final worker contract: duplicate-only success, WaitDurable/RetryNow, caller-retry, opt-in RebuildMaxRecords', 'A'),
        ('04B-two-phase', 'EXPERIMENTS/IMP2-04B/CONTRACTS.md', 'Pending', '04B two-phase reserve/finalize receipt contract, conflict status, fail-closed durable seam', 'B'),
        ('04C-rewalk', 'EXPERIMENTS/IMP2-04C/CONTRACTS.md', 'ResumeBits', '04C stale ResumeBits/cursor fix and bounded frontier invariants', 'C'),
    ]
    for slug, rel, needle, title, agent in key_contracts:
        if rel not in copied:
            continue
        d = dict(campaign='IMP2', contract_id=slug, task='IMP2-01' + agent if slug.startswith(('01A', '01B', '01C')) else ('IMP2-02' + agent if slug.startswith('02') else 'IMP2-04' + agent),
                 authority='candidate code/contract; owner decisions open', status='RESEARCH_PROTOTYPE',
                 implementation_present=True, integration_present=False, activation_state='CANDIDATE_OFF_DEFAULT',
                 production_default_changed=False, source_baseline=PINNED,
                 summary=read_stage(root, rel).splitlines()[max(0, find_line(root, rel, needle) - 2):find_line(root, rel, needle) + 1][:4])
        facts.append(fact('imp2-contract:' + slug, 'contracts', title, SYSTEMS[agent], d,
                          [rel], root, rel, needle, trust='candidate'))
    # --- defects/findings/limitations
    defect_source = [
        # id, task, severity, status, title, detail, source_rel, needle
        ('R-04-compaction-memory', 'IMP2-01A', 'P1', 'FIXED_IN_CANDIDATE', 'Journal replay RSS +403572 KiB baseline vs +20016 KiB bounded compaction',
         'Bounded sparse compaction reduces measured peak delta; O(N/64) sparse keys and disk amplification remain. F4/F10/F11 later tracked in 04A.', 'EXPERIMENTS/IMP2-01A/REPORT.md', 'R-04'),
        ('01B-P1-refused-mutates', 'IMP2-01B', 'P1', 'FIXED', 'Refused debit mutated lazy state in pre-fix headers',
         'Pre-fix confirmed on 6cd578f; fixed committed/refused isolation, canon 16/16 and legacy 5/5.', 'EXPERIMENTS/IMP2-01B/REPORT.md', 'P1 refused debit'),
        ('01B-P2-duplicate-double-apply', 'IMP2-01B', 'P2', 'FIXED', 'Duplicate event applied twice in pre-fix contract',
         'Duplicate now returns recorded energy, applied delta 0; untagged callers still lack FTxnKey guard.', 'EXPERIMENTS/IMP2-01B/REPORT.md', 'P2 duplicate event'),
        ('01C-R02-backlog-bypass', 'IMP2-01C', 'P0', 'FIXED', 'Old bound allowed backlog 199 over cap 4 (bypass 195)',
         'Reproduced on ec6450db; candidate bounds residents_max=16 for fanout200 bound16 with bypass 0 and default OFF.', 'EXPERIMENTS/IMP2-01C/REPORT.md', 'R02'),
        ('03A-P0-01-receipt-before-effect', 'IMP2-03A', 'P0', 'FIXED_IN_04B_NEW_API', 'Receipt in ledger written before effect; crash then replay reports Duplicate and skips effect',
         '03A repro showed commit1 status=Committed then replay Duplicate applied=0. 04B adds Reserve/Finalize Pending API; old one-shot API remains non-durable.', 'EXPERIMENTS/IMP2-03A/REPORT.md', 'P0-1'),
        ('03A-P0-02-cross-restart-double-apply', 'IMP2-03A', 'P0', 'BLOCKED_ON_DURABLE_ADAPTER', 'Static in-memory ledger loses dedup across restart; same key reapplies',
         '04B provides IDurableReceiptAdapter seam fail-closed; real cross-restart wiring with A journal remains REQ-1.', 'EXPERIMENTS/IMP2-03A/REPORT.md', 'P0-2'),
        ('03A-P1-01-step-invariance', 'IMP2-03A', 'P1', 'OPEN_POLICY', 'Step-size changes outcome for equal total request',
         'One-shot -1000 J refused, 100x -10 J commits 10 times, U=0; not a proven invariant; owner must decide accumulation/debt or documented limitation.', 'EXPERIMENTS/IMP2-03A/REPORT.md', 'P1-1'),
        ('03A-P1-02-untagged-duplicate-payload', 'IMP2-03A', 'P1', 'PARTIAL', 'Same key + different payload returned Duplicate and untagged callers bypass ledger',
         '04B adds Conflict for tagged path; untagged call sites (RuneFieldSI.h:17, MaterialContactReactions.cpp:327, RunePhysicsWorldSubsystem.cpp:615) remain OPEN.', 'EXPERIMENTS/IMP2-03A/REPORT.md', 'P1-2'),
        ('03A-P1-03-tsan-race', 'IMP2-03A', 'P1', 'FIXED_IN_04B', 'TSan data race on static atomic ledger',
         '04B guards ledger/reset/refusal with recursive mutex; TSan 0 warnings (4 threads x 200).', 'EXPERIMENTS/IMP2-03A/REPORT.md', 'P1-3'),
        ('03A-P2-01-scope-aliasing', 'IMP2-03A', 'P2', 'FIXED_IN_04B', 'Scope overflow aliased last scope and bumped revision without entry',
         '04B EnsureScope returns nullptr fail-closed; entry-full refuses without revision bump.', 'EXPERIMENTS/IMP2-03A/REPORT.md', 'P2-1'),
        ('03A-P2-02-migration-validation', 'IMP2-03A', 'P2', 'FIXED_IN_04B', 'Migration accepted negative baseline/inconsistent stored and roundtrip tautology',
         '04B validates stored <= baseline >= 0, fail-closed AnalyzeMigration on non-finite, real round-trip check.', 'EXPERIMENTS/IMP2-03A/REPORT.md', 'P2-2'),
        ('03A-P2-03-magical-nan-comment', 'IMP2-03A', 'P2', 'FIXED_COMMENT_D6_OPEN', 'Magical legacy NaN behavior comment wrong',
         'Legacy magical returns 0.5*base for NaN Ox; comment fixed in 04B, behavior and D-6 open.', 'EXPERIMENTS/IMP2-03A/REPORT.md', 'P2-3'),
        ('03B-P0-01-stale-resumebits', 'IMP2-03B', 'P0', 'FIXED_IN_04C_REWALK', 'Stale ResumeBits/cursor loses wake bit on re-admission (32/5000 random cases)',
         '04C same seed 0/5000, lost_bit_instances 0; rewalk adds repeat enqueues 698/5000; per-edge cursor alternative not implemented.', 'EXPERIMENTS/IMP2-03B/REPORT.md', 'P0-1'),
        ('03B-P1-01-deferred-vacuum', 'IMP2-03B', 'P1', 'FIXED_IN_04C', 'DeferredEdges always 0 because bServed never set',
         '04C computes deferred from fixed bResume/ResumeCursor state; max_deferred 183/195/199873 measured.', 'EXPERIMENTS/IMP2-03B/REPORT.md', 'P1-1'),
        ('03B-P1-02-lost-false-positive', 'IMP2-03B', 'P1', 'FIXED_IN_04C', 'CountLostOrInconsistent false positive on re-admission',
         '04C after_serve=0, after_readmit=0; bitwise invariant Pending & Seen and Distinct == Live.', 'EXPERIMENTS/IMP2-03B/REPORT.md', 'P1-2'),
        ('03B-P1-03-age-mixed', 'IMP2-03B', 'P1', 'PARTIAL', 'Age units mixed and deferred work unaged',
         '04C adds ResumeTick/ResumeSeq age; legacy OldestPendingAge remains mixed alias pending cleanup.', 'EXPERIMENTS/IMP2-03B/REPORT.md', 'P1-3'),
        ('03B-P1-04-services-vs-enqueues', 'IMP2-03B', 'P1', 'PARTIAL', 'BudgetCap bounds services not enqueues per tick',
         '04C reports max_accepted_per_drain 64 (bound64) and 127 on 200k; enqueue cap not introduced due fairness/owner decision.', 'EXPERIMENTS/IMP2-03B/REPORT.md', 'P1-4'),
        ('03B-P2-01-c11-label', 'IMP2-03B', 'P2', 'FIXED_IN_02C', 'C11 evidence label inverted', '02C/04C print index_refused=int(!Ok); behavior was correct.', 'EXPERIMENTS/IMP2-03B/REPORT.md', 'P2-1'),
        ('03B-P2-02-slicerouter-retry', 'IMP2-03B', 'P2', 'BLOCKED_CROSS_OWNER', 'SliceRouter.cpp:113 ignores refusal, no retry path; P0 if bound enabled',
         'Production default OFF; retry path must be added before enabling bound; C does not own SliceRouter.', 'EXPERIMENTS/IMP2-03B/REPORT.md', 'P2-2'),
        ('03B-P2-03-served-once-wording', 'IMP2-03B', 'P2', 'PARTIAL_DOCUMENTED', 'Bounded rewalk repeats services per vertex; served-once wording imprecise',
         'Reworded to each bit crosses each vertex once; repeats 698/5000 documented in 04C.', 'EXPERIMENTS/IMP2-03B/REPORT.md', 'P2-3'),
        ('03C-P0-duplicate-only-batch', 'IMP2-03C', 'P0', 'FIXED_IN_04A', 'Duplicate-only batch stuck retry/shutdown; RetryNow did not drain',
         '04A ProcessBatch succeeds when no new pending; WaitDurable returns true only at target; RetryNow drains until empty/no progress; 24/24 neg4 and 10/10 reviewer probes pass.', 'EXPERIMENTS/IMP2-03C/REPORT.md', 'P0'),
        ('03C-P1-01-waitdurable-stop', 'IMP2-03C', 'P1', 'FIXED_IN_04A', 'WaitDurable returned true on stop with unreachable target',
         '04A returns false on stop unless DurableCount >= Target; target-reached test passes.', 'EXPERIMENTS/IMP2-03C/REPORT.md', 'WaitDurable'),
        ('03C-P1-02-retrynow', 'IMP2-03C', 'P1', 'FIXED_IN_04A', 'RetryNow returned false leaving retryqueue',
         '04A drains retry queue by batches until empty or no progress; verified left=0.', 'EXPERIMENTS/IMP2-03C/REPORT.md', 'RetryNow'),
        ('03C-P1-03-untagged-caller-retry', 'IMP2-03C', 'P1', 'PARTIAL_CONTRACT_ONLY', 'Caller-retry contract missing; refusal != loss not guaranteed',
         '04A documents caller-retry contract and tests convergence; production call-sites/wiring remain outside window.', 'EXPERIMENTS/IMP2-03C/REPORT.md', 'caller-retry'),
        ('03C-P1-04-auto-compact-fail', 'IMP2-03C', 'P1', 'OPEN', 'Flush returns false after commit when auto-compact fails; batch re-queued as retryable',
         '04A leaves F8 OPEN; need explicit committed/compaction-degraded status.', 'EXPERIMENTS/IMP2-03C/REPORT.md', 'auto-compact'),
        ('03C-P2-01-temp-names', 'IMP2-03C', 'P2', 'OPEN', 'Temp file uses pid only; stale temp not cleaned in Open',
         '04A leaves F7 OPEN; unique pid+seq and stale temp cleanup required.', 'EXPERIMENTS/IMP2-03C/REPORT.md', 'temp'),
        ('03C-P2-02-windows-runtime', 'IMP2-03C', 'P2', 'OPEN_NOT_RUN', 'Windows backend syntax shim only; no cross-compile/runtime/NTFS test',
         '04A leaves F10 PARTIAL; ssize_t changed to int64_t, real MSVC/UE build and runtime NOT_RUN.', 'EXPERIMENTS/IMP2-03C/REPORT.md', 'Windows'),
        ('03C-P2-03-counters-stats', 'IMP2-03C', 'P2', 'PARTIAL', 'Worker stats counters partially unsynchronized',
         '04A Stats returns copy under mutex; some worker counters still written outside mutex; TSan not rerun for this path.', 'EXPERIMENTS/IMP2-03C/REPORT.md', 'Stats'),
        # final limitations
        ('LIM-UE-GPU-CHAOS', 'IMP2-04A', 'LIMITATION', 'OPEN_NOT_RUN', 'UE/UHT/Chaos/GPU/Windows runtime not run for any IMP2 candidate',
         'All evidence is standalone g++ 14.2.0 on Linux; UE automation/manual/soak/GPU NOT_RUN. Autonomous PASS != UE PASS.', 'LIMITATIONS.md', 'UE/GPU/Chaos'),
        ('LIM-WINDOWS', 'IMP2-04A', 'LIMITATION', 'OPEN_BLOCKED', 'Windows/NTFS durability/lock semantics unverified',
         'Win32 backend syntax shim only; CreateHardLinkW/MoveFileExW/LockFileEx runtime and MSVC/UE build not verified; directory fsync no-op documented.', 'LIMITATIONS.md', 'Windows'),
        ('LIM-NO-WIRING', 'IMP2-04A', 'LIMITATION', 'OPEN_BLOCKED', 'No production wiring: worker, durable adapter, untagged FTxnKey, SliceRouter retry',
         'Production defaults unchanged; candidate components not connected to game runtime; owner/integration gates required.', 'LIMITATIONS.md', 'production'),
        ('LIM-MEMORY-BOUND', 'IMP2-04C', 'LIMITATION', 'PARTIAL', 'Reported memory is payload bytes, not total allocator/graph/age overhead',
         'FMemoryReport excludes allocator/deque overhead; O(V) fixed arrays/graph/age remain; true whole-memory bound not proven.', 'EXPERIMENTS/IMP2-04C/LIMITATIONS.md', 'FMemoryReport'),
        ('LIM-SCALE', 'IMP2-04A', 'LIMITATION', 'PARTIAL', '1M worker path admitted only 28161/971839 refused; 10M and full 1M durable not demonstrated',
         '04A 1M submissions queued 28161 refused 971839 durable 28161 peak VmHWM 11016 KiB; C 1M not run; 10M not run.', 'EXPERIMENTS/IMP2-04A/LIMITATIONS.md', 'F11'),
        ('LIM-BASELINE', 'IMP2-04A', 'LIMITATION', 'HISTORICAL_BOUNDARY', 'IMP2 evidence applies to pinned 0c4a83f4, not current 877a84ad',
         'Do not import IMP2 PASS into 877a84ad/cloud runtime claims; reconcile contracts with current mirror before integration.', 'LOCAL-KB-HANDOFF.md', 'Do not import these PASS counts'),
    ]
    for slug, tid, sev, st, title, detail, rel, needle in defect_source:
        if rel not in copied:
            continue
        agent = TASK_INFO[tid][0]
        d = dict(campaign='IMP2', severity=sev, finding_status=st, original_task=tid, owner=agent,
                 description=detail, source_baseline=PINNED, current_kb_baseline=CURRENT,
                 implementation_present=('FIXED' in st and 'OPEN' not in st and 'BLOCKED' not in st),
                 integration_present=False, evidence_type='standalone_tests_or_cross_review',
                 check_result=st, freshness='pinned_0c4a83f4', activation_state='CANDIDATE_OFF_DEFAULT',
                 resolution_required=('owner_decision' if 'OWNER' in st or 'POLICY' in st else 'integration_or_verification'))
        facts.append(fact('imp2-defect:' + slug, 'defects', f'{sev} {title}', SYSTEMS[agent], d,
                          [rel, 'LIMITATIONS.md', 'REQUIRED-FIXES.md'] if rel != 'LIMITATIONS.md' else [rel, 'REQUIRED-FIXES.md'],
                          root, rel, needle))
    # --- owner decisions/open questions
    decisions = [
        ('D-2', 'conductivity_model_migration', 'OPEN', 'Conductivity canonical model/migration policy', 'LegacyDoubleMultiplier vs CanonLinearFromBaseline; default Legacy unchanged; migration needs original baseline and owner approval.', 'OWNER-DECISIONS.md', 'D-2', 'B'),
        ('D-6', 'nan_policy', 'OPEN', 'Hidden/NaN pre-existing state handling', 'Legacy magical returns 0.5*base for NaN Ox; electrical legacy differs; behavior unchanged; comment fixed only.', 'OWNER-DECISIONS.md', 'D-6', 'B'),
        ('R-07', 'refused_heat_ownership', 'OPEN', 'Refused reaction heat ownership', 'Refusal leaves state unchanged, no release/carry; where refused heat goes is unresolved.', 'OWNER-DECISIONS.md', 'R-07', 'B'),
        ('R-09', 'magical_conductivity_contract', 'OPEN', 'Magical conductivity coefficient', 'Separate 0.5*Ox contract kept separate; canonical choice open.', 'OWNER-DECISIONS.md', 'R-09', 'B'),
        ('04C-P0-shape', 'rewalk_vs_cursor', 'OPEN', 'Stale ResumeBits fix shape: copy/rewalk vs per-edge bit cursor', 'Rewalk gives 0/5000 lost but +698/5000 repeat enqueues; per-edge cursor not implemented; owner decides.', 'EXPERIMENTS/IMP2-04C/OWNER-DECISIONS.md', 'P0-1', 'C'),
        ('bound-enable', 'enable_resident_bound', 'OPEN', 'Re-enable ResidentBound/BacklogCap in production', 'NO: defaults stay OFF until SliceRouter retry and target-scale regression are resolved.', 'EXPERIMENTS/IMP2-04C/OWNER-DECISIONS.md', 'Ре-включение', 'C'),
        ('P1-4', 'enqueue_cap_fairness', 'OPEN', 'Add enqueue cap / fairness starvation test', 'Current cap bounds services not enqueues; changing it affects fairness and needs separate test.', 'EXPERIMENTS/IMP2-04C/OWNER-DECISIONS.md', 'P1-4', 'C'),
        ('P2-2', 'slicerouter_retry', 'BLOCKED', 'SliceRouter retry loop before enabling bound', 'Cross-owner change; production default OFF; must add retry path before bound.', 'EXPERIMENTS/IMP2-04C/REQUIRED-FIXES.md', 'SliceRouter', 'C'),
        ('F4', 'streaming_rebuild_policy', 'OPEN', 'Streaming rebuild or official RebuildMaxRecords policy', '04A adds opt-in RebuildMaxRecords fail-closed; streaming rebuild remains open; full 1M VmHWM/cgroup run required.', 'REQUIRED-FIXES.md', 'F4', 'A'),
        ('F9', 'stats_synchronization', 'OPEN', 'Synchronize all worker Stats writers and run TSan', 'Partial mutex copy; writer-side race remains.', 'REQUIRED-FIXES.md', 'F9', 'A'),
        ('F10', 'msvc_windows_lock_policy', 'OPEN', 'Real MSVC/UE build, NTFS semantics and lock policy', 'int64_t replaces ssize_t; real Windows runtime, CreateHardLinkW/MoveFileExW and lock policy open.', 'REQUIRED-FIXES.md', 'F10', 'A'),
        ('REQ-3', 'refusal_telemetry_counters', 'OPEN', 'Canonical refusal telemetry counters', 'RefusedEvents vs RefusedPairEvents/per-side fields left to owner.', 'EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md', 'REQ-3', 'B'),
        ('REQ-4', 'step_invariance_policy', 'OPEN', 'Step-invariance policy for split requests', 'Outcome depends on request magnitude; accumulation/debt not added; owner/C decision.', 'EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md', 'REQ-4', 'B'),
        ('REQ-7', 'old_c6_test_policy', 'OPEN', 'Old C6 test scope-aliasing semantics', 'Old driver_imp201b C6 fails 15/16 under fail-closed scopes; equivalent one-scope passes; update or keep both.', 'EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md', 'REQ-7', 'B'),
        ('orphan-policy', 'orphan_auto_adopt', 'OPEN', 'Orphan journal policy', 'Fail-closed + explicit RebuildFromRecords; automatic recover/adopt policy not enabled.', 'EXPERIMENTS/IMP2-02A/OWNER-DECISIONS.md', 'orphan', 'A'),
    ]
    for slug, qid, st, title, detail, rel, needle, agent in decisions:
        if rel not in copied:
            continue
        d = dict(campaign='IMP2', decision_id=qid, question=title, state=('open' if st == 'OPEN' else 'blocked'),
                 status=st, detail=detail, owner_decision_required=True, source_baseline=PINNED,
                 implementation_present=False, integration_present=False, activation_state='NOT_ACTIVATED')
        facts.append(fact('imp2-decision:' + slug, 'decisions', f'OWNER DECISION OPEN: {title}', SYSTEMS[agent], d,
                          [rel, 'OWNER-DECISIONS.md'], root, rel, needle))
    # --- explicitly rejected approaches / forbidden claims
    rejected = [
        ('legacy-oneshot-durable', 'Treat legacy one-shot CommitPairAtomic as durable/crash-safe', 'Only reserve->finalize path is two-phase; legacy path still can skip effect on replay; do not claim durable idempotency.', 'EXPERIMENTS/IMP2-04B/LIMITATIONS.md', 'one-shot', 'B'),
        ('scope-aliasing', 'Alias scope overflow to last scope', 'Rejected fail-closed semantics in 04B; EnsureScope returns nullptr no revision bump.', 'EXPERIMENTS/IMP2-04B/REPORT.md', 'P2-1', 'B'),
        ('auto-migrate-without-baseline', 'Auto-migrate stored conductivity without original baseline', 'Migration requires original baseline; impossible inputs refused; default model unchanged; owner decision D-2 open.', 'EXPERIMENTS/IMP2-02B/CONTRACTS.md', 'K4', 'B'),
        ('merge-magical-electrical', 'Merge magical conductivity into electrical conductivity contract', 'R-09 keeps magical contract separate; arithmetic independent.', 'EXPERIMENTS/IMP2-02B/CONTRACTS.md', 'K6', 'B'),
        ('release-refused-heat', 'Release or carry refused reaction heat', 'Refused pair leaves state unchanged and does not release/carry heat; ownership open R-07.', 'EXPERIMENTS/IMP2-02B/CONTRACTS.md', 'K5', 'B'),
        ('claim-true-ram-bound', 'Claim true memory bound from payload counters only', 'FMemoryReport excludes allocator/deque/graph overhead; whole-memory bound/1M full durable not proven.', 'EXPERIMENTS/IMP2-04C/LIMITATIONS.md', 'FMemoryReport', 'C'),
        ('claim-1m-durable', 'Claim 1M durable worker run from submission test', '1M submissions: 28161 admitted/durable, 971839 refused; not full 1M persisted.', 'EXPERIMENTS/IMP2-04A/REPORT.md', 'F11', 'A'),
        ('claim-rewalk-free', 'Claim rewalk fix has zero cost or is production-ready', 'Rewalk gives 0/5000 lost bits but +698/5000 repeat enqueues; bound remains default OFF and owner open.', 'EXPERIMENTS/IMP2-04C/LIMITATIONS.md', 'rewalk', 'C'),
        ('claim-step-invariance', 'Claim step-size invariance for physical commit requests', 'Outcome depends on request magnitude; documented limitation/policy open.', 'EXPERIMENTS/IMP2-04B/REPORT.md', 'step invariance', 'B'),
        ('claim-standalone-is-ue', 'Promote standalone autonomous PASS to UE/GPU/runtime PASS', 'UE/GPU/Chaos/Windows runtime NOT_RUN; standalone PASS is not UE integration evidence.', 'OWNER-SUMMARY-RU.md', 'UE/GPU/Chaos NOT_RUN', 'A'),
    ]
    for slug, title, reason, rel, needle, agent in rejected:
        if rel not in copied:
            continue
        d = dict(campaign='IMP2', state='rejected', proposed_approach=title, rejection_reason=reason,
                 status='REJECTED', owner_decision_required=False, source_baseline=PINNED,
                 implementation_present=False, integration_present=False, activation_state='FORBIDDEN_IN_PRODUCTION')
        facts.append(fact('imp2-rejected:' + slug, 'decisions', 'REJECTED: ' + title, SYSTEMS[agent] + ['GLOBAL'], d,
                          [rel, 'LIMITATIONS.md'], root, rel, needle))
    # --- open research frontier items
    frontier = [
        ('wire-durable-adapter', 'Wire B IDurableReceiptAdapter to A durable journal with exact receipt and reconciliation on load', 'A+B', ['A', 'B'], ['Windows', 'UE'], True, True, 'REQ-1', 'EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md'),
        ('untagged-ftxnkey', 'Adopt FTxnKey at untagged real call sites (RuneFieldSI.h:17, MaterialContactReactions.cpp:327, RunePhysicsWorldSubsystem.cpp:615)', 'A+B+C', ['A', 'B', 'C'], ['Windows', 'UE'], True, True, 'REQ-2', 'EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md'),
        ('streaming-rebuild', 'Implement streaming rebuild or formally accept RebuildMaxRecords policy; run 1M with VmHWM/cgroup', 'A', ['A'], ['Linux'], False, False, 'F4', 'REQUIRED-FIXES.md'),
        ('per-edge-cursor', 'Implement per-edge bit cursor alternative to rewalk, or accept repeat enqueues by owner decision', 'C', ['C'], ['Linux'], False, False, '04C-P0-shape', 'EXPERIMENTS/IMP2-04C/OWNER-DECISIONS.md'),
        ('slicerouter-retry', 'Add SliceRouter.cpp retry path before enabling bounded frontier in production', 'C', ['C'], ['Windows', 'UE'], True, True, 'P2-2', 'EXPERIMENTS/IMP2-04C/REQUIRED-FIXES.md'),
        ('enqueue-cap-fairness', 'Decide enqueue cap and add fairness/starvation test', 'C+owner', ['C'], ['Linux'], False, False, 'P1-4', 'EXPERIMENTS/IMP2-04C/OWNER-DECISIONS.md'),
        ('windows-build-runtime', 'MSVC/UE build, Windows runtime NTFS CreateHardLinkW/MoveFileExW/locks, cross-compile and shim replacement', 'A+owner', ['A'], ['Windows', 'MSVC'], True, True, 'F10/03C-P2-02', 'REQUIRED-FIXES.md'),
        ('ue-uht-chaos-gpu', 'UE/UHT/Chaos/GPU/D3D12/soak verification of candidate call sites and real target hardware', 'owner+Codex', ['A', 'B', 'C'], ['Windows', 'UE', 'GPU', 'Chaos'], True, True, 'REQ-8/LIM-UE-GPU-CHAOS', 'REQUIRED-FIXES.md'),
        ('scale-1m-10m', '1M full durable worker and 10M/soak with total memory accounting (allocator/deque/graph included)', 'A+C', ['A', 'C'], ['Linux'], False, False, 'LIM-SCALE/LIM-MEMORY-BOUND', 'LIMITATIONS.md'),
        ('owner-physics-policy', 'Resolve owner policy D-2, D-6, R-07, R-09, step invariance and refusal telemetry', 'owner+B', ['B'], [], False, False, 'REQ-3/REQ-4/D-2', 'OWNER-DECISIONS.md'),
        ('current-mirror-reconcile', 'Reconcile IMP2 pinned 0c4a83f4 candidates with current 877a84ad mirror (WMS save paths, K5/ARS/SimLoad/SPH wakes)', 'owner+Codex+KB', ['A', 'B', 'C'], ['Windows', 'UE'], True, True, 'LOCAL-KB-HANDOFF', 'LOCAL-KB-HANDOFF.md'),
        ('spf-thermal-bridge', 'Verify current local SPF thermal contract/evidence pair and integrate runtime bridge after owner approval', 'owner+Codex', ['B'], ['Windows', 'UE', 'GPU'], True, True, 'LOCAL-KB-HANDOFF/SPF-THERMAL-BRIDGE-1', 'LOCAL-KB-HANDOFF.md'),
        ('linux-only-research', 'Independent Linux-only research/probes on standalone contracts, bounded frontiers, migration edge cases (no Windows/UE/GPU)', 'A/B/C Haiku', ['A', 'B', 'C'], [], False, False, 'available independently', 'OWNER-SUMMARY-RU.md'),
        ('windows-only-gates', 'Gates requiring Windows/UE/GPU/Chaos: MSVC/UHT, NTFS durability, WMS save/restart/crash, D3D12/RTX3060, soak', 'Codex/owner', ['A', 'B', 'C'], ['Windows', 'UE', 'GPU', 'Chaos'], True, True, 'Codex handoff', 'CODEX-HANDOFF.md'),
    ]
    for slug, title, owner, agents, req, rwin, rue, key, rel in frontier:
        if rel not in copied:
            continue
        rques = (key.upper().find('GPU') >= 0)
        d = dict(campaign='IMP2', title=title, status=('BLOCKED' if (rwin or rue) else 'OPEN'), owner=owner,
                 requires_windows=('Windows' in req), requires_ue=('UE' in req), requires_gpu=('GPU' in req),
                 requires_chaos=('Chaos' in req), independent_linux_only=not (rwin or rue), agents=agents,
                 key=key, source_baseline=PINNED, current_kb_baseline=CURRENT,
                 implementation_present=False, integration_present=False, activation_state='OPEN_RESEARCH')
        facts.append(fact('imp2-frontier:' + slug, 'frontier', 'FRONTIER: ' + title, SYSTEMS[agents[0]] + ['IMP2'], d,
                          [rel], root, rel, None))
    # --- conflict claim pairs (both versions preserved; no automatic promotion)
    conflict_specs = [
        ('baseline-applicability', 'Pinned 0c4a83f4 IMP2 evidence vs current 877a84ad runtime claims',
         'IMP2 evidence is valid only for pinned 0c4a83f4; current 877a84ad local reports are USER_REPORTED and not a re-run of IMP2.',
         'Keep applicability separate; require fresh UE/runtime evidence on current mirror before any promotion.',
         'task:IMP2-04A'),
        ('conductivity-legacy-vs-canon', 'LegacyDoubleMultiplier vs CanonLinearFromBaseline conductivity',
         'Both formulas exist; canonical choice/migration is owner decision D-2; default remains Legacy.',
         'Preserve both contracts and provenance; do not switch default silently; owner decides.',
         'contract:01B-atomic-ledger'),
        ('unverified-outer-sha', 'Unverified outer envelope SHA mismatch vs recovered canonical envelope',
         'Archive contains UNVERIFIED zip mismatches for 01A/02A plus recovered exact sender hashes in STATE.tsv; only verified exact envelopes are canonical.',
         'Quarantine UNVERIFIED copies; canonical artifacts are exact recovered envelopes verified by SHA256SUMS.',
         'task:IMP2-02A'),
        ('step-invariance', 'Claim that equal total request implies equal physical commit outcome vs measured step-size dependence',
         'One-shot -1000 J refused, 100x -10 J commits 10 times; step-size invariance is not an invariant; policy open.',
         'Document limitation; owner/C decide accumulation/debt; do not present as invariant.',
         'contract:04B-two-phase'),
        ('old-c6-test', 'Old C6 test encodes 266-scope aliasing (15/16 canon) vs new fail-closed semantics (16/16 with one-scope equivalent)',
         'Old test retained as historical evidence; equivalent one-scope passes under new fail-closed contract.',
         'Keep both records; update or keep old test per owner REQ-7.',
         'defect:03A-P2-01-scope-aliasing'),
        ('rewalk-vs-cursor', 'Rewalk P0 fix (0/5000 lost bits, +698/5000 repeats) vs unimplemented per-edge bit cursor',
         'Both trade-offs documented; production bound stays OFF pending owner decision.',
         'Preserve both options; do not claim rewalk is free/production-ready.',
         'contract:04C-rewalk'),
        ('one-shot-vs-two-phase', 'Legacy one-shot receipt commits before effect vs new reserve->finalize two-phase API',
         'Old one-shot path still reproduces P0-1 on replay; new API is opt-in and durable adapter wiring blocked on A.',
         'Keep both APIs explicit; do not advertise durable idempotency for old callers.',
         'task:IMP2-04B'),
    ]
    conflict_class = {
        'baseline-applicability': 'baseline-related',
        'conductivity-legacy-vs-canon': 'architectural',
        'unverified-outer-sha': 'version-related',
        'step-invariance': 'architectural',
        'old-c6-test': 'version-related',
        'rewalk-vs-cursor': 'architectural',
        'one-shot-vs-two-phase': 'architectural',
    }
    for slug, subject, left_txt, resolution, _anchor in conflict_specs:
        lid, rid = 'imp2-conflict-claim:' + slug + ':a', 'imp2-conflict-claim:' + slug + ':b'
        for fid, side, text in [(lid, 'version_a', left_txt.split(' vs ')[0]), (rid, 'version_b', left_txt.split(' vs ')[-1])]:
            d = dict(campaign='IMP2', conflict=slug, side=side, statement=text, full_subject=subject,
                     classification=conflict_class.get(slug, 'evidence-insufficient'),
                     resolution=resolution, source_baseline=PINNED, status='CONFLICT_PRESERVED',
                     implementation_present=False, integration_present=False, activation_state='NOT_ACTIVATED')
            facts.append(fact(fid, 'claims', 'CONFLICT ' + slug + ' — ' + side, ['IMP2'] + SYSTEMS['A'], d,
                              ['OWNER-SUMMARY-RU.md', 'LIMITATIONS.md'], root, 'OWNER-SUMMARY-RU.md', None))
        conflicts.append(dict(id='imp2-conflict:' + slug, subject=subject, left=lid, right=rid, status='open',
                              classification=conflict_class.get(slug, 'evidence-insufficient'), resolution=resolution))
    # quarantine facts for UNVERIFIED outer mismatches
    for zrel, actual in [('EXPERIMENTS/UNVERIFIED/IMP2-01A-SHA-MISMATCH.zip', 'outer_sha_mismatch_preserved'),
                         ('EXPERIMENTS/UNVERIFIED/IMP2-02A-SHA-MISMATCH.zip', 'outer_sha_mismatch_preserved')]:
        # use inventory hashes
        ent = next((e for e in inv['entries'] if e['path'] == zrel), None)
        if ent:
            d = dict(campaign='IMP2', artifact=zrel, sha256=ent['sha256'], bytes=ent['bytes'],
                     status='UNKNOWN', artifact_state='UNVERIFIED_QUARANTINED', reason=actual,
                     canonical_policy='Do not use as canonical; preserve for audit only; canonical recovered envelope is verified in EXPERIMENTS/<task>/TL-<task>.zip',
                     implementation_present=False, integration_present=False, activation_state='QUARANTINE')
            facts.append(fact('imp2-quarantine:' + Path(zrel).stem, 'defects', 'QUARANTINED unverified archive ' + Path(zrel).name,
                              ['IMP2'], d, ['OWNER-SUMMARY-RU.md', 'LIMITATIONS.md'], root, 'OWNER-SUMMARY-RU.md', None))
    # edges: task->systems, candidate->path, dependencies
    for tid, (agent, stage, focus) in TASK_INFO.items():
        for s in SYSTEMS[agent]:
            if s != 'IMP2':
                edges.append([tid, 'DEPENDS_ON', s, 'declared'])
    for s in ('WMS', 'FRAME', 'SIM', 'UCT', 'AM', 'HEAT', 'RUNES', 'K5', 'ARS', 'SPH'):
        edges.append(['IMP2', 'DEPENDS_ON', s, 'declared'])
    edges.append(['IMP2', 'DEPENDS_ON', 'IMP2-A-PERSISTENCE', 'declared'])
    # no unknown systems as facts; actor nodes are contract ids not systems; avoid invalid? edges allow arbitrary strings.
    return facts, edges, conflicts


def stage_spf(root, copied):
    """Sanitized thermal contract projection + selected SPF evidence refs (read-only source)."""
    repo = Path(root)
    contracts_p = repo / 'project/External/SPF/Data/Knowledge/contracts.json'
    evidence_p = repo / 'project/External/SPF/Data/Knowledge/evidence.json'
    parity_p = repo / 'project/External/SPF/Evidence/thermal-bridge-parity.json'
    if not (contracts_p.exists() and evidence_p.exists() and parity_p.exists()):
        return None
    c = json.loads(contracts_p.read_text(encoding='utf-8'))
    e = json.loads(evidence_p.read_text(encoding='utf-8'))
    selected_c = {}
    for k in ('thermal_enthalpy', 'thermal_bridge'):
        obj = json.loads(json.dumps(c['contracts'][k], ensure_ascii=False))
        prov = obj.get('provenance', {})
        if isinstance(prov, dict):
            prov['source_repository'] = '<redacted-local-repo>'
            prov['sanitized_copy_note'] = 'Original contracts.json contains a local Windows repository path; this projection redacts it. Source path and SHA256 recorded within import metadata.'
        selected_c[k] = obj
    proj = dict(schema_version=1.0, source_path='project/External/SPF/Data/Knowledge/contracts.json',
                source_sha256=sha_bytes(contracts_p.read_bytes()), note='Sanitized selected thermal contracts; read-only projection, not a second authority.',
                contracts=selected_c)
    dest = Path(root) / MIRROR / 'SPF'
    dest.mkdir(parents=True, exist_ok=True)
    cp = dest / 'contracts-selected.json'
    cp.write_text(json.dumps(proj, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
    ev_id = 'SPF-THERMAL-BRIDGE-PARITY'
    ev = next((x for x in e['entries'] if x.get('id') == ev_id), None)
    if not ev:
        return None
    ev_proj = dict(schema_version=1.0, source_path='project/External/SPF/Data/Knowledge/evidence.json',
                   source_sha256=sha_bytes(evidence_p.read_bytes()), selected_evidence=[ev],
                   note='One actual thermal contract/evidence pair imported read-only; historical entries are not current runtime proof.')
    ep = dest / 'evidence-selected.json'
    ep.write_text(json.dumps(ev_proj, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
    br = json.loads(parity_p.read_text(encoding='utf-8'))
    tainted = []
    for rel, p in [('SPF/contracts-selected.json', cp), ('SPF/evidence-selected.json', ep)]:
        if SENSITIVE_LINE.search(p.read_text(encoding='utf-8')):
            tainted.append(rel)
    if tainted:
        raise ValueError('sensitive pattern in SPF projection: ' + ','.join(tainted))
    return dict(contract_path=(Path(MIRROR) / 'SPF/contracts-selected.json').as_posix(),
                evidence_path=(Path(MIRROR) / 'SPF/evidence-selected.json').as_posix(),
                parity_path='project/External/SPF/Evidence/thermal-bridge-parity.json',
                contracts_source_sha=proj['source_sha256'], evidence_source_sha=ev_proj['source_sha256'],
                parity_sha=sha_bytes(parity_p.read_bytes()), evidence_id=ev_id,
                parity_status=br.get('status'), scenarios=br.get('scenario_count'),
                passed=br.get('passed'), failed=br.get('failed'), gate=br.get('gate'))


def build_spf_facts(root, spf):
    if not spf:
        return [], [], []
    facts = []
    c = json.loads((Path(root) / spf['contract_path']).read_text(encoding='utf-8'))
    for key in ('thermal_enthalpy', 'thermal_bridge'):
        obj = c['contracts'][key]
        facts.append(fact('spf-contract:' + key, 'contracts', f'SPF thermal contract {key}', ['HEAT', 'SPF', 'UCT'],
                          dict(campaign='SPF-THERMAL', contract_key=key, contract=obj,
                               source_path='project/External/SPF/Data/Knowledge/contracts.json',
                               source_sha256=spf['contracts_source_sha'],
                               status=obj.get('status'), authority='SPF knowledge registry projection; not a second authority',
                               implementation_present=True, integration_present=False,
                               activation_state='READ_ONLY_IMPORT', evidence_applicability='current mirror projection; runtime UE/GPU not claimed'),
                          [spf['contract_path']], root, 'SPF/contracts-selected.json', f'"{key}"', proof='registry', trust='reported', scope='historical', line=1, section=key))
    ev = json.loads((Path(root) / spf['evidence_path']).read_text(encoding='utf-8'))['selected_evidence'][0]
    facts.append(fact('spf-evidence:' + spf['evidence_id'], 'tests', f'SPF thermal evidence {spf["evidence_id"]}', ['HEAT', 'SPF', 'UCT'],
                      dict(campaign='SPF-THERMAL', evidence=ev, source_path='project/External/SPF/Data/Knowledge/evidence.json',
                           source_sha256=spf['evidence_source_sha'], status=ev.get('status'),
                           implementation_present=True, integration_present=False,
                           activation_state='READ_ONLY_IMPORT', check_result=ev.get('status'),
                           environment='SPF Core CLI/MCP/Python API/oracle corpus (not UE runtime)'),
                      [spf['evidence_path']], root, 'SPF/evidence-selected.json', spf['evidence_id'], proof='research', trust='reported', scope='historical'))
    parity = json.loads((Path(root) / spf['parity_path']).read_text(encoding='utf-8'))
    facts.append(fact('spf-gate:SPF-THERMAL-BRIDGE-1', 'measurements', 'SPF-THERMAL-BRIDGE-1 parity corpus result', ['HEAT', 'SPF', 'UCT'],
                      dict(campaign='SPF-THERMAL', status=parity.get('status'), gate=parity.get('gate'),
                           scenarios=parity.get('scenario_count'), passed=parity.get('passed'), failed=parity.get('failed'),
                           timings_ms=parity.get('timings_ms'), tolerances=parity.get('tolerances'),
                           source_path=spf['parity_path'], source_sha256=spf['parity_sha'],
                           evidence_type='independent oracle + CLI/MCP/Python parity', environment='SPF isolated core, not UE/GPU runtime',
                           check_result='PASS_23_OF_23', implementation_present=True, integration_present=False,
                           activation_state='READ_ONLY_IMPORT'),
                      [spf['parity_path'], spf['evidence_path']], root, 'project/External/SPF/Evidence/thermal-bridge-parity.json', 'scenario_count', proof='standalone-model', trust='reported', scope='historical'))
    return facts, [['spf-contract:thermal_enthalpy', 'IMPLEMENTS', 'HEAT', 'declared'],
                   ['spf-contract:thermal_bridge', 'DEPENDS_ON', 'HEAT', 'declared'],
                   ['spf-gate:SPF-THERMAL-BRIDGE-1', 'VALIDATES', 'spf-contract:thermal_bridge', 'declared']], []


def check_no_sensitive(root):
    bad = []
    for p in (Path(root) / MIRROR).rglob('*'):
        if p.is_file():
            t = p.read_text(encoding='utf-8', errors='replace')
            m = SENSITIVE_LINE.search(t)
            if m:
                bad.append((p.relative_to(root).as_posix(), m.group(0)[:80]))
    if bad:
        raise ValueError('sensitive content in staged mirror: ' + repr(bad[:5]))
    return True


def main():
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument('--archive', type=Path, required=True)
    a.add_argument('--root', type=Path, default=ROOT)
    a.add_argument('--facts-out', type=Path)
    a.add_argument('--inventory-out', type=Path)
    a.add_argument('--verify-only', action='store_true')
    o = a.parse_args()
    ver = verify_archive(o.archive)
    inv = inventory_archive(o.archive)
    print(json.dumps(dict(verified=ver, entries=len(inv['entries']), nested=len(inv['nested_archives']),
                          duplicate_hash_groups=inv['duplicate_hash_groups'], unverified_outer=[e['path'] for e in inv['entries'] if 'UNVERIFIED' in e['path']])))
    if o.verify_only:
        return
    root = o.root.resolve()
    copied = stage_mirror(o.archive, root)
    if not check_no_sensitive(root):
        raise ValueError('sensitive scan failed')
    spf = stage_spf(root, copied)
    if spf:
        copied['SPF/contracts-selected.json'] = dict(shadow_path=spf['contract_path'], source_sha256=spf['contracts_source_sha'], mirror_sha256=sha_bytes((root / spf['contract_path']).read_bytes()), bytes=(root / spf['contract_path']).stat().st_size, sanitized=True)
        copied['SPF/evidence-selected.json'] = dict(shadow_path=spf['evidence_path'], source_sha256=spf['evidence_source_sha'], mirror_sha256=sha_bytes((root / spf['evidence_path']).read_bytes()), bytes=(root / spf['evidence_path']).stat().st_size, sanitized=False)
    # write inventory (includes staged/sanitized mapping, canonical rules, nested CRC)
    inv_out = dict(inventory=inv, staged_files=copied,
                   canonical_policy=dict(
                       pinned_base=PINNED,
                       rule='Exact recovered envelopes verify against STATE.tsv artifact_sha256; UNVERIFIED SHA-mismatch zips are quarantined; 01/02/03 are intermediate/superseded by 04 per agent; 04A/B/C are final candidates, never production integration.',
                       final_candidates={'A': FINAL_COMMITS['A'], 'B': FINAL_COMMITS['B'], 'C': FINAL_COMMITS['C']},
                       excluded_from_mirror=['CAMPAIGN.md/private session URLs', 'INPUT/private prompts', 'PROGRESS.json', 'nested *.zip duplicates', '*.bundle binaries', 'UNVERIFIED zip payloads'],
                       sanitized='sandbox paths replaced; original source SHA256 recorded per file in staged_files.'),
                   spf=spf)
    inv_path = o.inventory_out or (root / MIRROR / 'ARCHIVE-INVENTORY.json')
    inv_path.parent.mkdir(parents=True, exist_ok=True)
    inv_path.write_text(json.dumps(inv_out, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
    # facts from archive + SPF
    facts, edges, conflicts = build_facts(root, inv, copied)
    sfacts, sedges, sconf = build_spf_facts(root, spf)
    facts += sfacts
    edges += sedges
    conflicts += sconf
    # sanity: allowed statuses / no promotion to UE/GPU
    for f in facts:
        st = f['data'].get('status')
        if st is not None and st not in STATUS_ENUM and f['kind'] == 'tasks':
            raise ValueError('invalid task status ' + str(st))
        if f['kind'] == 'tasks' and f['data'].get('status') in ('UE_RUNTIME_VERIFIED', 'GPU_VERIFIED'):
            raise ValueError('forbidden status promotion')
    out = dict(schema_version=1, import_format='imp2-structured-v1', campaign='TERRALAB-KNOWLEDGE-BASE-2',
               archive=dict(name=ARCHIVE_NAME, sha256=ARCHIVE_SHA, bytes=ARCHIVE_BYTES, members=len(inv['entries'])),
               pinned_base=PINNED, current_kb_baseline=CURRENT,
               status_enum=STATUS_ENUM,
               mirror_root=MIRROR,
               canonical_policy=inv_out['canonical_policy'],
               spf=spf,
               facts=facts, edges=edges, conflicts=conflicts)
    facts_out = o.facts_out or (root / 'knowledge/imp2-import.json')
    facts_out.parent.mkdir(parents=True, exist_ok=True)
    facts_out.write_text(json.dumps(out, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
    print(json.dumps(dict(copied=len(copied), facts=len(facts), edges=len(edges), conflicts=len(conflicts),
                          spf_contracts=len(sfacts), mirror_copied_bytes=sum(x['bytes'] for x in copied.values()),
                          facts_bytes=facts_out.stat().st_size)))


if __name__ == '__main__':
    main()
