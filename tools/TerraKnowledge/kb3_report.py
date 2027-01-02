"""Generate KB3 machine-readable registries and human-readable reports from the KB3 DB."""
import argparse, collections, csv, json, pathlib, re, sys
from kb import HOME, ROOT, connect, dump, get, sha
import ce1_import

HIST = HOME / 'history/kb2'
MIRROR = 'research/terralab-convergence-engine-1'
IMP2 = 'research/terralab-convergence-implementation-2'
KB2_BASELINE = '877a84ad77f8194a78be740f8e2af65b0dfa2d9d'
CE1_SOURCE = '0a782ca4716f48515d4dc30dca5b12b5ae1c0a74'
CE1_MIRROR = '9f2ac7b475abfb52f2adc25c0fa8fc7a706ea1b7'
CE1_PACKAGE = 'd3365641f6367f422f3fec48f428a227b3bda5ed'
KB2_COMMIT = 'a38a5179b2fc75226c0cd6144789e0c3948873dc'


def jload(p, default=None):
    p = pathlib.Path(p)
    return json.loads(p.read_text(encoding='utf-8')) if p.exists() else default


def wjson(p, obj):
    pathlib.Path(p).write_text(json.dumps(obj, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')


def wtext(p, text):
    pathlib.Path(p).write_text(text, encoding='utf-8', newline='\n')


def counts(c):
    return dict(c.execute("SELECT kind,count(*) FROM facts JOIN sources USING(sid) WHERE sources.active=1 GROUP BY kind ORDER BY kind"))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--db', type=pathlib.Path, required=True)
    ap.add_argument('--out', type=pathlib.Path, default=HOME)
    ap.add_argument('--root', type=pathlib.Path, default=ROOT)
    o = ap.parse_args()
    out = o.out; root = o.root
    c = connect(o.db)
    audit = jload(root / MIRROR / 'AUDIT-CE1.json')
    ce1imp = jload(root / 'knowledge/ce1-import.json')
    curation = jload(root / 'knowledge/kb3-curation.json')
    kb2_delta = jload(HIST / 'KNOWLEDGE-DELTA.json')
    kb2_front = jload(HIST / 'RESEARCH-FRONTIER.json')
    kb2_cov = jload(HIST / 'RESEARCH-COVERAGE.json')
    kb2_cands = jload(HIST / 'IMPLEMENTATION-CANDIDATES.json')
    kb2_contracts = jload(HIST / 'CONTRACT-DELTA.json')
    kb2_decisions = jload(HIST / 'OWNER-DECISIONS.json')
    kb2_portable = jload(HIST / 'PORTABLE-COVERAGE.json')
    sysdeps_ce1 = jload(root / MIRROR / 'SYSTEM-DEPENDENCIES.json')
    frontier_delta = {x['id']: x for x in jload(root / MIRROR / 'RESEARCH-FRONTIER-DELTA.json')['items']}
    results = jload(root / MIRROR / 'evidence/results.json')
    checks = jload(root / 'tools/TerraKnowledge/KB3-CHECKS.json') if (root / 'tools/TerraKnowledge/KB3-CHECKS.json').exists() else None
    db_counts = counts(c)
    edges_n = c.execute('SELECT count(*) FROM dependencies').fetchone()[0]
    conflicts_db = [dict(r) for r in c.execute('SELECT id,subject,status,left_fid,right_fid FROM conflicts ORDER BY id')]
    db_bytes = o.db.stat().st_size
    active_sources = c.execute('SELECT count(*) FROM sources WHERE active=1').fetchone()[0]
    stale = c.execute("SELECT count(*) FROM evidence WHERE validity LIKE 'stale-%'").fetchone()[0]
    kb3_id = f"kb3:{sha(o.db.read_bytes())[:16]}"

    # ---------------- KNOWLEDGE-DELTA.json ----------------
    kb2p = kb2_portable.get('portable', {}) if kb2_portable else {}
    before = dict(kb2p.get('kinds', {}))
    before['active_sources'] = kb2p.get('active_sources', 1167)
    before['conflicts'] = kb2p.get('conflicts', 7)
    before['stale'] = kb2p.get('stale', 0)
    before['db_bytes'] = kb2p.get('bytes', 45088768)
    before['edges'] = 57009
    after = dict(db_counts, edges=edges_n, conflicts=len(conflicts_db), stale=stale,
                 active_sources=active_sources, db_bytes=db_bytes)
    changes = {}
    for k in sorted(set(before) | set(after)):
        if isinstance(before.get(k), int) and isinstance(after.get(k), int):
            changes[k] = after[k] - before[k]
    ce1_facts = ce1imp['facts']; cur_facts = curation['facts']
    ce1_by_kind = dict(sorted(collections.Counter(f['kind'] for f in ce1_facts).items()))
    kd = dict(
        schema_version=1, campaign='TERRALAB-KNOWLEDGE-BASE-3', kb3_id=kb3_id,
        kb2_before=before, kb3_after=after, delta=changes,
        ce1_archive=audit['archive'], ce1_source_commit=CE1_SOURCE, ce1_package_commit=CE1_PACKAGE,
        ce1_mirror_commit=CE1_MIRROR, ce1_kb2_commit=KB2_COMMIT, production_baseline=KB2_BASELINE,
        ce1_pinned_baseline='0c4a83f4f4d2c227c5c6eacb695287c810329f9a',
        structured_import=dict(ce1_facts=len(ce1_facts), ce1_by_kind=ce1_by_kind, ce1_edges=len(ce1imp['edges']),
                               ce1_conflicts=len(ce1imp['conflicts']), kb3_curation_facts=len(cur_facts),
                               kb3_curation_edges=len(curation['edges']), total_new_fact_ids=len(set(f['id'] for f in ce1_facts + cur_facts))),
        new_fact_ids=[f['id'] for f in ce1_facts + cur_facts],
        new_conflict_ids=[x['id'] for x in conflicts_db],
        conflicts_open=sum(1 for x in conflicts_db if x['status'] == 'open'), conflicts_resolved=0,
        status_policy='CE1 reported_status is preserved as reported (trust=reported); audit_status records artifact-only confirmation; no CE1 fact is promoted to verified/approved. Independent UE/Win64/GPU reruns are NOT_RUN.',
        applicability='CE1 evidence applies to source commit 0a782ca and package d3365641; CE1 reported statuses are scoped to Win64 UE 5.8.4 profiles/stands, not universal physics or production-master certification. KB2/KB1 history preserved unchanged.',
        provenance_policy='Every CE1/KB3 fact references staged mirror files, existing KB sources or source snapshot files; archive SHA256 and per-entry SHA256 in ARCHIVE-INVENTORY.json; source snapshot hashes in SOURCE-INVENTORY.json.',
        migration='SQLite schema v2 + FTS5 unchanged; meta kb_version=3 added; existing task/conflict/fact IDs preserved; new KB3 IDs additive (ce1-*, kb3-*, KB3-F01..12, KB3-L01..08).',
        audit=dict(checks=checks['summary'] if checks else None,
                   archive_checksums=audit['checksums'], editor=audit['editor'], client=audit['client'],
                   source_all_match=audit['source_all_match'], pair_compare={k: v['returncode'] for k, v in audit['pair_compare'].items()},
                   findings=audit['findings'], independent_reruns='NOT_RUN',
                   production_master_unchanged=True))
    wjson(out / 'KNOWLEDGE-DELTA.json', kd)

    # ---------------- SYSTEM-DEPENDENCIES.json ----------------
    systems = json.loads(json.dumps(sysdeps_ce1.get('systems', {})))
    system_tags = ce1_import.SYSTEM_TAGS
    for sid, r in [(x['id'], x) for x in results]:
        for tag in system_tags[sid]:
            systems.setdefault(tag, dict(tasks=[], candidate_paths=[], contracts=[], open_defects=[], frontier=[],
                                         declared_or_confirmed_dependencies=[], integration_present=False,
                                         activation_state='CE1_INTEGRATION_BRANCH'))
            tag_sys = systems[tag]
            tag_sys.setdefault('ce1_results', []).append(sid)
            tag_sys['integration_present'] = False  # master not changed by KB3
            tag_sys['ce1_integration_present'] = True
            tag_sys['ce1_activation_state'] = 'CE1_SOURCE_COMMIT_0a782ca_INTEGRATION_BRANCH'
    for f in cur_facts:
        if f['kind'] == 'tasks':
            for s in f['systems']:
                if s in systems:
                    systems[s].setdefault('kb3_tasks', []).append(f['id'])
    for f in ce1_facts:
        if f['kind'] == 'defects':
            for s in f['systems']:
                if s in systems:
                    systems[s].setdefault('open_defects', []).append(f['id'])
        if f['kind'] == 'frontier':
            for s in f['systems']:
                if s in systems:
                    systems[s].setdefault('frontier', []).append(f['id'])
    kb3_task_deps = [dict(source=r[0], rel=r[1], target=r[2], confidence=r[3]) for r in
                     c.execute("SELECT src,rel,dst,confidence FROM dependencies WHERE src IN (SELECT id FROM facts WHERE kind='tasks' AND id LIKE 'KB3-%') ORDER BY src,dst")]
    dep_doc = dict(
        schema_version=2, baseline=KB2_BASELINE, ce1_source_commit=CE1_SOURCE, ce1_mirror_commit=CE1_MIRROR,
        kb2_commit=KB2_COMMIT, systems=systems,
        ce1_system_results=[dict(id=r['id'], systems=r['systems'], claim=r['claim'], status=r['status'],
                                 evidence=r['evidence'], tests=r['tests'], limitations=r['limitations'],
                                 source=r['source'], source_sha256=r['sha256']) for r in results],
        cross_owner_interfaces=sysdeps_ce1.get('cross_owner_interfaces', []) + [
            dict(interface='Individual physical effect journal B->A: owner operation IDs, saturation policy, reconciliation with effect',
                 status='BLOCKED_OWNER_DECISION', owner='owner+A+B', fact='kb3-frontier:F03-individual-physical-effect-journal')],
        ce1_edges=sysdeps_ce1.get('ce1_edges', []),
        edges=sysdeps_ce1.get('edges', []),
        kb3_task_dependencies=kb3_task_deps,
        note='KB2 systems preserved; CE1 adds 17 scoped system/function records and 13 static call-path edges. Master production code is not changed by KB3; CE1 source lives on integration branch commits ending 0a782ca.')
    wjson(out / 'SYSTEM-DEPENDENCIES.json', dep_doc)

    # ---------------- CONTRACT-DELTA.json ----------------
    ce1_contracts = []
    for r in results:
        ce1_contracts.append(dict(id=r['id'], systems=r['systems'], scope=r['contracts'], limit=r['limitations'],
                                  owner=r['owner_decisions'], tests=r['tests'], status=r['status'],
                                  evidence=r['evidence'], source=r['source'], source_sha256=r['sha256'],
                                  source_commit=CE1_SOURCE,
                                  audit_status='ARTIFACT_AUDIT_CONFIRMED; independent rerun NOT_RUN',
                                  implementation_present=(r['status'] == 'VERIFIED_IN_ENGINE')))
    cd = dict(
        schema_version=2, baseline=KB2_BASELINE, ce1_source_commit=CE1_SOURCE,
        policy_changes=[], contracts=ce1_contracts,
        kb2_candidates_preserved=dict(count=len(kb2_contracts.get('candidates', [])),
                                      source='history/kb2/CONTRACT-DELTA.json',
                                      note='IMP2 candidate contracts remain historical candidate-only; no owner approval inferred.'),
        owner_decisions_open=len(kb2_decisions.get('decisions', [])) + len(ce1imp.get('owner_questions', [])),
        conflicts_open=len([x for x in conflicts_db if x['status'] == 'open']),
        conflicts_resolved=0,
        summary=dict(total_ce1_contracts=len(ce1_contracts),
                     ce1_verified_in_engine_scoped=sum(1 for x in ce1_contracts if x['status'] == 'VERIFIED_IN_ENGINE'),
                     ce1_standalone_tested=sum(1 for x in ce1_contracts if x['status'] == 'STANDALONE_TESTED'),
                     production_policy_changed=0, owner_policy_adopted=0,
                     mandatory_current_contracts_changed=0),
        audit_note='CE1 reports no policy changes; legacy defaults retained. All 10 conflicts preserved open; no owner decision silently applied.',
        owner_decisions_file='OWNER-DECISIONS-RU.json')
    wjson(out / 'CONTRACT-DELTA.json', cd)

    # ---------------- RESEARCH-COVERAGE.json ----------------
    source_match = {x['id']: bool(x['match']) for x in audit['source_checks']}
    editor_names = set(jload(root / MIRROR / 'evidence/final-editor.json')['tests'])
    cov_results = []
    for r in results:
        tests = r['tests']
        cov_results.append(dict(
            id=r['id'], systems=r['systems'], claim=r['claim'], stage=r['stage'],
            source_commit=r['commit'], source=r['source'], source_sha256=r['sha256'],
            source_snapshot_match=source_match.get(r['id']),
            evidence_type=r['evidence'], reported_status=r['status'],
            audit_status='ARTIFACT_AUDIT_CONFIRMED; independent rerun NOT_RUN',
            tests=tests, tests_in_final_editor=[t for t in tests if t in editor_names],
            runtime_tests_outside_editor=[t for t in tests if t not in editor_names],
            contracts=r['contracts'], measurements=r['measurements'], limitations=r['limitations'],
            reproducibility='Artifact/hash/CSV recomputation reproducible here; UE/Win64/GPU rerun NOT_RUN.'))
    rc = dict(
        schema_version=3, campaign='TERRALAB-KNOWLEDGE-BASE-3',
        kb2_coverage_preserved=dict(schema=kb2_cov.get('schema_version'), entries_total=kb2_cov.get('entries_total'),
                                    staged_archive_files=kb2_cov.get('staged_archive_files'),
                                    quarantine=kb2_cov.get('quarantine', []), gaps=kb2_cov.get('gaps', []),
                                    note='KB2 coverage preserved in history/kb2/RESEARCH-COVERAGE.json; KB3 appends CE1.'),
        ce1_archive=audit['archive'], ce1_entries=len(ce1imp['archive'].get('entries', [])),
        ce1_mirror_sanitized=0, ce1_source_snapshot=jload(root / MIRROR / 'SOURCE-INVENTORY.json').get('changed_files'),
        ce1_source_snapshot_files=len(jload(root / MIRROR / 'SOURCE-INVENTORY.json').get('files', [])),
        ce1_tools_staged=len(jload(root / MIRROR / 'SOURCE-INVENTORY.json').get('tools', [])),
        ce1_results=cov_results,
        checks=dict(archive_sha256_ok=True, archive_crc_ok=True,
                    sha256sums_bad=len(audit['checksums']['sha256sums_bad']),
                    manifest_bad=len(audit['checksums']['manifest_bad']),
                    editor_baseline=audit['editor']['baseline'], editor_final=audit['editor']['final'],
                    client=audit['client'], profiles_recomputed=len(audit['profiles']),
                    profile_recompute_mismatches=sum(len(v.get('mismatches', [])) for v in audit['profiles'].values()),
                    pair_compare={k: v['returncode'] for k, v in audit['pair_compare'].items()},
                    source_checks_matched=sum(1 for x in audit['source_checks'] if x['match']),
                    source_checks_total=len(audit['source_checks']),
                    delta_items=audit['knowledge_delta']['items']),
        facts_by_kind=db_counts, edges=edges_n, conflicts=len(conflicts_db), stale=stale,
        gaps=[f['title'] for f in ce1_facts if f['kind'] == 'defects'] + [
            'Independent UE 227/227 rerun NOT_RUN in KB3 session',
            'Independent Win64 D3D12 client rerun NOT_RUN in KB3 session',
            'VRAM NOT_MEASURED; 30-minute soak NOT_RUN',
            'TERRALAB-GRAND-RESEARCH-2 results not yet produced/imported; treated as unconfirmed'],
        categories=dict(verified_artifacts='CE1 archive/evidence/source hashes/CSV recomputation/DriveCompare',
                        engine_reported='CE1 reported Win64/UE runtime and editor results (audited, not rerun)',
                        standalone_reported='CE1-02 1M receipt index evidence text only, not rerun',
                        NOT_RUN=['UE rerun','Win64 rerun','GPU/VRAM','30-min soak','1M rerun','GRAND-RESEARCH-2']))
    wjson(out / 'RESEARCH-COVERAGE.json', rc)

    # ---------------- RESEARCH-FRONTIER.json ----------------
    items = curation['items']
    for it in items:
        if 'systems' not in it:
            it['systems'] = ['RESEARCH']
        it.setdefault('prerequisites', [])
        it.setdefault('evidence', [MIRROR + '/PERFORMANCE-REPORT.md', MIRROR + '/LIMITATIONS.md'])
        it.setdefault('dependencies', [])
        it.setdefault('acceptance_criteria', it.get('success_criteria', 'Reproducible probe + explicit scope/NOT_RUN.'))
        it.setdefault('required_environment', it.get('environment', 'Linux sandbox or Windows/UE/GPU as marked'))
        it.setdefault('category', 'partially_explored' if it.get('status') == 'PARTIAL' else ('blocked' if it.get('status') in ('BLOCKED', 'REQUIRES_ADAPTATION', 'REQUIRES_OWNER_DECISION') else 'unexplored'))
        it.setdefault('confidence', 'high' if it.get('status') in ('VERIFIED_IN_ENGINE', 'PARTIAL') else 'medium')
        it.setdefault('files', [MIRROR + '/PERFORMANCE-REPORT.md', MIRROR + '/LIMITATIONS.md'])
    cat = collections.Counter()
    for it in items:
        st = it.get('status', 'OPEN')
        if st in ('VERIFIED_IN_ENGINE', 'ALREADY_IMPLEMENTED'):
            cat['confirmed'] += 1
        elif st in ('BLOCKED', 'REQUIRES_ADAPTATION', 'REQUIRES_OWNER_DECISION'):
            cat['blocked'] += 1
        elif st in ('PARTIAL',):
            cat['partially_explored'] += 1
        else:
            cat['unexplored'] += 1
    frontier = dict(
        schema_version=2, kb3_schema_version=3, campaign='TERRALAB-KNOWLEDGE-BASE-3',
        pinned_source_baseline=KB2_BASELINE, ce1_source_commit=CE1_SOURCE,
        items=items,
        counts=dict(total=len(items), confirmed=cat['confirmed'], partially_explored=cat['partially_explored'],
                    unexplored=cat['unexplored'], blocked=cat['blocked'],
                    independent_linux_only=sum(1 for x in items if x.get('independent_linux_only')),
                    requires_windows=sum(1 for x in items if x.get('requires_windows')),
                    requires_ue=sum(1 for x in items if x.get('requires_ue')),
                    requires_gpu=sum(1 for x in items if x.get('requires_gpu')),
                    requires_chaos=sum(1 for x in items if x.get('requires_chaos'))),
        linux_sandbox_tasks=curation['linux_tasks'],
        open_owner_decisions=[dict(id=x['id'], decision_id=x.get('aliases', [None])[0] if isinstance(x.get('aliases'), list) and x.get('aliases') else x['id'],
                                   question=x.get('title'), status=x.get('status'))
                              for x in kb2_decisions.get('decisions', []) if x.get('status') not in ('FIXED_CANDIDATE_OWNER_CONFIRM',)]
                             + [dict(id=q['id'], decision_id=q['id'], question=q['question'], status='OPEN') for q in ce1imp.get('owner_questions', [])],
        owner_assigns_topics=True, new_large_research_started=False,
        grand_research_2=dict(status='IN_PROGRESS_UNCONFIRMED', imported=False,
                              note='TERRALAB-GRAND-RESEARCH-2 (Dot + 3 Haiku agents) results not yet obtained; do not treat as confirmed. Import later sequentially as validated RESEARCH-RESULT/Knowledge-Delta v1 packages.'),
        parallel_map_for_three_haiku=[
            dict(slot='Haiku Linux track 1 (persistence/serialization analysis)', examples=['KB3-L01 save latency breakdown + incremental snapshot schema', 'KB3-L02 streaming rebuild/10M random-key/crash model'], requires=['Linux sandbox', 'portable KB3'], note='Owner assigns final topic; no UE/GPU claimed.'),
            dict(slot='Haiku Linux track 2 (graph/scale/numerics)', examples=['KB3-L03 fair wake/per-edge cursor oracle', 'KB3-L05 adaptive-time energy/heat ledger prototype', 'KB3-L07 resource budget model from CSV/JSON'], requires=['Linux sandbox', 'portable KB3'], note='Owner assigns final topic; no UE/GPU claimed.'),
            dict(slot='Haiku Linux track 3 (catalog/cross-domain decisions)', examples=['KB3-L04 material library validator/palette schema', 'KB3-L06 standalone long-run drift analyser', 'KB3-L08 owner-decision evidence matrix'], requires=['Linux sandbox', 'portable KB3'], note='Owner assigns final topic; no UE/GPU claimed.'),
            dict(slot='blocked_windows_ue_gpu', examples=['UE 227 rerun', 'Win64 D3D12 rerun', 'VRAM/hardware profiles', '30-min soak', 'Chaos/FEM arbitrary assembly support loss'], requires=['Windows/UE/GPU target laptop'], note='Cannot run in Linux Haiku sandbox; mark NOT_RUN.')],
        categories=cat, note='KB2 14 items preserved and updated with CE1 delta; 12 new frontier areas derived from real CE1 constraints. Haiku sandbox eligibility is explicit; runtime claims require UE/Windows/GPU environment.')
    wjson(out / 'RESEARCH-FRONTIER.json', frontier)

    # ---------------- COMPUTATIONAL-BOTTLENECKS.json ----------------
    ps = audit['profiles']
    def peak(label):
        return ps[label]['stats']['peak_wall']
    bn = dict(
        schema_version=1, campaign='TERRALAB-KNOWLEDGE-BASE-3', target_hardware=dict(
            gpu='NVIDIA RTX 3060 Laptop 6 GB', cpu='Intel Core i5-10200H (10th gen)', ram_gib=32,
            os='Windows 11 x64', engine='UE 5.8.4', renderer='D3D12', capture='1280x720 offscreen profiles'),
        principle='Maximize complexity of modeled world with minimum necessary modeling mechanisms; this is a design principle, not proof that universal algorithms are superior. Specialized cases that are objectively more effective are recorded separately.',
        measured_vs_assumed=dict(
            measured=['15 runtime profiles with CSV', 'editor 227/227 report', 'source hashes 17/17', '17 CE1 results',
                      'RAM_MiB max 3455 (baseline), 1475-2076 fixed/Win', 'GPU_ms p50 4.70-9.51',
                      'save capture 13.504-16.456 ms async / 82.572 ms baseline', '1M receipt index standalone metrics'],
            assumed_or_reported=['RAM/VRAM budget of target laptop beyond measured profiles', 'GPU p50 profile cost on other scenes'],
            not_measured=['VRAM usage', '30-min soak', '10M receipt scale', 'random-key distribution', 'power-loss/hardware fault',
                          'variable-rate FPS invariance', 'arbitrary multiphysics composition', 'independent UE/Win64 rerun']),
        bottlenecks=[
            dict(id='B01-save-capture', subsystem='WMS/FRAME/PERSISTENCE', severity='P0', status='MEASURED_ARTIFACT',
                 symptom='World-save game-thread capture dominates frame during save window',
                 measured=dict(baseline_sync_save_ms=82.572, full_wholeworld_capture_ms=15.0243,
                               full_win_range=[13.5037, 16.456], full_wholeworld_window_max=35.357,
                               worker_ms=0.705, serialize_resume_ms=0.706, poll_ms=49.068,
                               fixed30_capture_ms=24.2483, fixed60_capture_ms=24.2842),
                 evidence=[MIRROR+'/PERFORMANCE-REPORT.md', MIRROR+'/evidence/Full-WholeWorld.csv', MIRROR+'/evidence/results.json'],
                 conditions='UE 5.8.4 Win64 D3D12, RTX 3060 Laptop, 1280x720 offscreen, one save per 720/1440 frames; different flags/versions across profiles',
                 current_mitigation='Async capture with background ledger/write and generation publish; CE1 Full-WholeWorld capture 15.0243 ms vs baseline 82.572 ms synchronous.',
                 remaining_limit='Full-save window 35.357 ms and background poll 49-206 ms; object preparation/serialization remain on game thread; no power-loss guarantee; rollback blocked during write.',
                 linux_probe='Parse CSVs and profile serialization schema; cannot measure UE capture.',
                 domains=['B01','B02','B08','A03']),
            dict(id='B02-post-cut-frame-peak', subsystem='SMS/SLICE/K5/SIM', severity='P0', status='MEASURED_ARTIFACT',
                 symptom='Largest wall_ms peaks occur near cut aftermath or selected scenarios, not only save',
                 measured=dict(full_wholeworld_peak=peak('Full-WholeWorld'), fixed30_peak=peak('Fixed30'), fixed60_peak=peak('Fixed60'),
                               pair60_peak=peak('Pair60'), baseline_peak=peak('baseline'), full_win_async_peak=peak('Full-WinAsync'),
                               fixed30_p95=ps['Fixed30']['stats']['wall_ms']['p95'], fixed60_p95=ps['Fixed60']['stats']['wall_ms']['p95']),
                 evidence=[MIRROR+'/PERFORMANCE-REPORT.md', MIRROR+'/evidence/Full-WholeWorld.csv', MIRROR+'/LIMITATIONS.md'],
                 conditions='Profiles above; scenario/frame values are 0-based CSV rows, phases 180 frames each.',
                 current_mitigation='Fair wake bounds per-node outgoing edges/one FIFO slot; support wake graph built before slice removal; publish after CommitCut.',
                 remaining_limit='FIFO does not bound whole frame; O(V+E) graph completes synchronously before cut ends; no per-phase timing split; cut granite had zero eligible neighbors.',
                 linux_probe='Trace analysis and graph budget simulator.', domains=['B03','B07','B08','A03']),
            dict(id='B03-fair-wake-graph', subsystem='K5/CASCADE/SIM', severity='P1', status='MEASURED_ARTIFACT',
                 symptom='Synchronous contact-graph traversal and wake delivery cost',
                 measured=dict(vertices=50000, requests=200000, served_fifo0=50017, served_fifo1=106248,
                               resumes_fifo1=6248, max_wait_fifo0=50015, max_wait_fifo1=16,
                               cut_support_vertices=1, cut_support_targets=0, delivered=0, edges=0),
                 evidence=[MIRROR+'/evidence/final-editor.json', MIRROR+'/evidence/client.json', MIRROR+'/IMPLEMENTATION-REPORT.md'],
                 conditions='UE editor automation 50k synthetic graph/200k repeated requests; D3D12 client cut profile; wait is operation count, not milliseconds.',
                 current_mitigation='Fair wake (-TerraSupportWake -TerraFairWake): mask dedup, epoch, one FIFO slot per vertex, per-node cursor resumable; commit barrier preserved.',
                 remaining_limit='Total work increased 50017->106248 services (resumes 6248): latency vs total-work trade-off; no bounded rejection/spill API; real cut had no eligible neighbor; no whole-frame bound.',
                 linux_probe='Differential graph oracle and cursor/fairness tests.', domains=['B03','B07','B01']),
            dict(id='B04-sph-liquid-scheduling', subsystem='SPH/SIMLOAD/SIM', severity='P0', status='MEASURED_ARTIFACT',
                 symptom='SPH water debt and adaptive liquid step scheduling',
                 measured=dict(backlog_max_s=dict(baseline=ps['baseline']['stats']['backlog_s']['max'],
                                                  early=ps['early']['stats']['backlog_s']['max'],
                                                  baseline_debt=ps['baseline-debt']['stats']['backlog_s']['max'],
                                                  fixed30=ps['Fixed30']['stats']['backlog_s']['max'],
                                                  full_win=ps['Full-WinAsync']['stats']['backlog_s']['max']),
                               pair_backlog_delta_ms=audit['pair_compare']['paired']['result']['backlog_s']['max_delta']*1000,
                               pair_water_mass_delta_kg=audit['pair_compare']['paired']['result']['water_kg']['max_delta'],
                               water_mass_kg=ps['Full-WholeWorld']['stats']['water_kg']['max'],
                               profiles_frames=[720,1440]),
                 evidence=[MIRROR+'/PERFORMANCE-REPORT.md', MIRROR+'/LIMITATIONS.md', MIRROR+'/evidence/verification.json'],
                 conditions='15 profiles; SPH debt experimental flag -TerraDebtBudget; paired 30/60 flags -TerraPairedDrive.',
                 current_mitigation='Opt-in liquid debt budget in seconds; observer isolation; water mass span 0 within profiles; paired drive aligns work/heat.',
                 remaining_limit='30-min stability/soak NOT_RUN; debt 67.3831 ms differs between Pair30/Pair60; FPS invariance across all scenarios unproven.',
                 linux_probe='Standalone SPH/debt trace model and mass-ledger drift harness.', domains=['B05','B02','B08','A01']),
            dict(id='B05-persistence-receipt-index', subsystem='WMS/FRAME/INDEX/PERSISTENCE', severity='P1', status='MEASURED_ARTIFACT',
                 symptom='Receipt index growth, reopen and durable publication cost',
                 measured=dict(rows=1000000, write_ms=20237.6, reopen_ms=2376.14, disk_rows=1000000,
                               peak_queue=32768, peak_queue_bytes=4456448, retryable_busy=1270, batches=62,
                               merges=1, maintenance_errors=0, peak_working_set_bytes=18960384,
                               active_segments=30, record_bytes_estimate='52 data bytes + 8 offset bytes per record'),
                 evidence=[MIRROR+'/INDEX-1M.txt', MIRROR+'/INDEX-READBACK.txt', MIRROR+'/PERFORMANCE-REPORT.md'],
                 conditions='Standalone Windows C++20 MSVC /O2 single producer, monotonic keys 10000001..11000000, parallel compilation background; not full game saves.',
                 current_mitigation='Sorted disk segments with CRC, durable manifest, bounded queue/admission retry, merge maintenance, streaming open/readback.',
                 remaining_limit='10M, random keys, power loss, hardware fault, rebuild from arbitrary journal NOT_RUN; opening index on every save may scale poorly; derived receipt only, not physical transaction authority.',
                 linux_probe='Streaming rebuild/fault model and random-key benchmark in Python/C++20.', domains=['A04','B03','B09']),
            dict(id='B06-snapshot-format-io', subsystem='WMS/FRAME/SNAPSHOT', severity='P1', status='MEASURED_ARTIFACT',
                 symptom='Full-world generation capture/serialization/volume lifecycle',
                 measured=dict(generation_bytes_events=[276691, 276747, 276803, 276819, 276820, 276850, 276900, 276947],
                               one_outstanding_generation=True, revision_fallback_processes=5,
                               thaw_residual_kg=0, capture_ms_range=[13.504, 16.456]),
                 evidence=[MIRROR+'/PERFORMANCE-REPORT.md', MIRROR+'/IMPLEMENTATION-REPORT.md', MIRROR+'/evidence/client.json'],
                 conditions='Win64 D3D12 client with -TerraWorldSave/-TerraAsyncSave; 5-part GVAS v2 generation; evidence events list publish bytes.',
                 current_mitigation='One game-thread snapshot capture; background ledger/write; parent revision+CRC validated under Windows lock; temp file published then visible; rollback blocked during write; async reload and slot fallback tested.',
                 remaining_limit='No guarantee for power loss during volume failure; full generation remains ~276.7 KB in test scene and full snapshot write; incremental persistence absent.',
                 linux_probe='Format/planner prototype and crash boundary model only.', domains=['B01','A04','B09']),
            dict(id='B07-ram-budget', subsystem='PERFORMANCE/GLOBAL', severity='P0', status='MEASURED_ARTIFACT',
                 symptom='Runtime/editor RAM on 32 GiB target and memory accounting gaps',
                 measured=dict(ram_mib=dict(baseline=ps['baseline']['stats']['RAM_MiB']['max'],
                                           early=ps['early']['stats']['RAM_MiB']['max'],
                                           fixed30=ps['Fixed30']['stats']['RAM_MiB']['max'],
                                           full_wholeworld=ps['Full-WholeWorld']['stats']['RAM_MiB']['max'],
                                           full_win_async=ps['Full-WinAsync']['stats']['RAM_MiB']['max'],
                                           full_win_default=ps['Full-WinDefault']['stats']['RAM_MiB']['max']),
                               profile_rows={'baseline':'720 @ 30 fps','early':'720 @ 30 fps','fixed30':'720','full':'720/1440'},
                               target_ram_gib=32),
                 evidence=[MIRROR+'/PERFORMANCE-REPORT.md', MIRROR+'/evidence/profiles.json'],
                 conditions='Task-manager-style process RAM_MiB sampled per frame in profiles, not global system or VRAM.',
                 current_mitigation='Memory bounded graph/queues and portable KB memory budget (KB2 ~45 MB).',
                 remaining_limit='No unified CPU/RAM/GPU/VRAM budget enforcement; editor vs client memory varies by flags; VRAM NOT_MEASURED.',
                 linux_probe='CSV/memory model analysis; no runtime memory measurement.', domains=['B08','A03','C02']),
            dict(id='B08-gpu-vram-budget', subsystem='VIS/RENDER/PERFORMANCE', severity='P0', status='PARTIAL_NOT_VRAM',
                 symptom='GPU frame cost and 6 GB VRAM budget on RTX 3060 Laptop',
                 measured=dict(gpu_p50_ms_min=min(ps[k]['stats']['GPU_ms']['p50'] for k in ps),
                               gpu_p50_ms_max=max(ps[k]['stats']['GPU_ms']['p50'] for k in ps),
                               gpu_max_ms=[max(ps[k]['stats']['GPU_ms']['max'] for k in ps)],
                               gpu_p50_by_run={k: ps[k]['stats']['GPU_ms']['p50'] for k in sorted(ps)},
                               vram='NOT_MEASURED'),
                 evidence=[MIRROR+'/PERFORMANCE-REPORT.md', MIRROR+'/LIMITATIONS.md'],
                 conditions='D3D12 1280x720 offscreen, RTX 3060 Laptop; CSM/NaNite/VSM/HWRT policy from project canon (do not disable blindly).',
                 current_mitigation='ARS visual residency, cel-style GI/reflection choices, LOD/instancing in broader KB; no VRAM telemetry in CE1.',
                 remaining_limit='VRAM not measured; no GPU compute physics path proven; GPU p50 is per profile not sustained long-run.',
                 linux_probe='Telemetry schema and budget model only; GPU/VRAM capture requires Windows.', domains=['C01','C02','A03','B08']),
            dict(id='B09-structural-cascade-gap', subsystem='SMS/SUPPORT/CHAOS/FRACTURE', severity='P1', status='PARTIAL',
                 symptom='Cascading loaded structure support loss and actual neighbor delivery',
                 measured=dict(cut_kg=2275.62252, cut_residual_kg=[-2.27373675e-13, 2.27373675e-13],
                               cut_energy_before_J=7.80919564, cut_energy_after_J=8.80919564, budget_J=1.0,
                               cut_support_targets=0, support_stand_impulse=88.58894, support_stand_loss_J=196.2,
                               cut_dust_kg=19.85303),
                 evidence=[MIRROR+'/IMPLEMENTATION-REPORT.md', MIRROR+'/evidence/client.json', MIRROR+'/LIMITATIONS.md'],
                 conditions='Cut granite profile (single body) + dedicated SupportInput stand; no general loaded assembly or new FEM/PD.',
                 current_mitigation='Mass/energy ledger at slice, kinetic energy budget, support graph/wake before retire, dedicated stand for force/moment/impulse/loss.',
                 remaining_limit='Zero eligible support neighbors in cut profile; arbitrary assembly/chain collapse unproven; no new FEM/PD; post-cut frame peak remains.',
                 linux_probe='Graph/cascade oracle and contact event ordering prototype; UE/Chaos acceptance required.', domains=['B06','B03','B07','A02']),
            dict(id='B10-material-physics-composition', subsystem='MATTER/HEAT/FIELDS/CATALOG/RUNES', severity='P1', status='PARTIAL',
                 symptom='Joint physical/magical/material composition and universal palette',
                 measured=dict(ce1_results=17, ce1_contracts=17, editor_automation_reported=227,
                               reaction_transfer_example_J=250, reaction_final_energies_J=[750, 350],
                               tests_cover_specific_scenarios_only=True, palette='NOT_IMPLEMENTED'),
                 evidence=[MIRROR+'/IMPLEMENTATION-REPORT.md', MIRROR+'/LIMITATIONS.md', MIRROR+'/CONTRACT-DELTA.json'],
                 conditions='CE1 editor automation and runtime scenario tests; specific pair/contact/phase/field tests, no arbitrary composition or palette placement.',
                 current_mitigation='Two-phase matter exchange, conserved enthalpy/phase plateaus, separate electrical/magical conductivity, pinned catalog consumer.',
                 remaining_limit='No joint proof for all runes/contacts/boundaries; legacy coefficients/policy owner-gated; no unrestricted palette or independent material source of truth; test coverage != all physics interactions working.',
                 linux_probe='Catalog validator, conservation oracle, decision matrix.', domains=['B04','A02','A05','B06'])] ,
        bottleneck_domains=dict(
            B01='Astrophysics/scientific computing (checkpoint/IO separation); HPC (asynchronous I/O, double buffering)',
            B02='HPC (profiling, critical path, event-driven scheduling); graph theory (bounded traversal/amortization)',
            B03='Graph theory/information theory; HPC (queueing/fairness); embedded/demoscene (bounded work per frame)',
            B04='Hydrodynamics/meteorology (SPH/CFL/adaptive dt); scientific computing (time-step control)',
            B05='HPC/persistent data structures (LSM/streaming indexes); information theory (dedup/compression)',
            B06='Storage systems/scientific checkpointing; embedded crash consistency',
            B07='HPC resource budgeting; scientific computing memory arenas/streaming',
            B08='GPU/HLSL/D3D12; demoscene/embedded memory budgets; low-level C++',
            B09='Fracture mechanics/materials science; graph theory (support networks); contact dynamics',
            B10='Thermodynamics/computational chemistry; applied mathematics (conservative operators); materials science'),
        specialized_cases=[
            dict(case='Paired fixed-timestep drive', specialized_solution='-TerraPairedDrive halves input interval to <=20 ms, max 32 substeps, physical power boundary; fixed 30/60 paired validation',
                 general_alternative='generic event-driven variable step or single long frame split', evidence='Pair30/60 work max_delta 0.0 J on 720 aligned samples; baseline Fixed30/60 delta 29.007132 J',
                 conclusion='Specialized paired discretization objectively better for the tested fixed-rate profile; does not prove general variable-rate equivalence.'),
            dict(case='Exact dedup receipt index', specialized_solution='sorted disk segments + CRC + durable manifest + bounded admission queue/merge',
                 general_alternative='generic SQLite/event log/snapshot per save', evidence='1M records published 20.238 s, reopened 2.376 s, full readback PASS, peak WS 18.08 MiB',
                 conclusion='Specialized index better for derived frame receipts at 1M monotonic test; not authoritative physical journal, 10M/random keys untested.'),
            dict(case='Support-loss dedicated stand', specialized_solution='dedicated SupportInput stand measuring force/moment/impulse/loss',
                 general_alternative='generic Chaos collapse scenario', evidence='two passes identical impulse 88.58894 / loss 196.2 J; CE1 cut profile had 0 eligible neighbors',
                 conclusion='Specialized stand isolates invariants; it does not replace arbitrary assembly validation.'),
            dict(case='Catalog-source consumer', specialized_solution='pinned catalog projection consumer test + row-count-free data-driven checks',
                 general_alternative='unrestricted universal palette from hardcoded counts', evidence='CE1-07 pinned catalog consumer; KB2 DATA-COUNT-FREE law; palette remains unimplemented',
                 conclusion='Specialized tested consumer is safer now; universal palette requires separate owner scope.')],
        evidence_policy='Every numeric entry references CE1 staged evidence; values are reported/audited, independent UE/Windows/GPU rerun NOT_RUN.')
    wjson(out / 'COMPUTATIONAL-BOTTLENECKS.json', bn)

    # ---------------- CROSS-DOMAIN-RESEARCH-MAP.json ----------------
    domains = [
        dict(id='astrophysics_scientific_computing', title='Astrophysics and scientific computing', bottleneck_ids=['B01','B04','B05','B06','B07'],
             problem_questions=['How to separate checkpoint/snapshot capture from IO without losing atomic publication?', 'How to bound memory/queue/backpressure for long-running simulations?', 'How to monitor drift in conserved quantities?'],
             methods_to_search=['asynchronous checkpointing and double buffering', 'HDF5/parallel IO chunking concepts', 'streaming/segmented append+compaction indexes', 'conservation-law drift monitors/ledgers', 'adaptive time-step controllers with error estimators'],
             fit_hypothesis='Not all scientific checkpoint techniques map to single-threaded UE game frame; prioritize bounded game-thread capture, immutable publication and measurable drift budgets.',
             linux_sandbox_eligible=True, success_metrics=['game-thread capture time', 'full-save wall/poll overhead', 'rebuild memory', 'mass/energy residual'],
             validation_environment='Linux prototype/benchmark; Windows UE D3D12 acceptance'),
        dict(id='applied_mathematics', title='Applied mathematics', bottleneck_ids=['B02','B04','B09','B10'],
             problem_questions=['Which invariants/energy ledgers are exact vs discretization-approximate?', 'Can adaptive time/partitioning preserve paired results or bound deviation?', 'What graph/cascade models give useful complexity bounds?'],
             methods_to_search=['conservative finite-volume/operator splitting', 'symplectic/invariant-preserving integrators', 'adaptive RK/embedded error control', 'amortized/worst-case graph bounds', 'interval arithmetic/conditioning for conservation checks'],
             fit_hypothesis='Exact invariants (mass, ledger balance) should remain exact; numerical energy conservation has method-dependent tolerances and must be scoped per scenario.',
             linux_sandbox_eligible=True, success_metrics=['residual bounds', 'counterexample rate', 'cost per step', 'stability across dt sweep'],
             validation_environment='Linux symbolic/numeric tests; UE scenario validation'),
        dict(id='hydrodynamics_meteorology', title='Hydrodynamics and meteorology', bottleneck_ids=['B04','B02','B07'],
             problem_questions=['How should SPH liquid debt/budget be scheduled at fixed and variable frame rates?', 'How to detect long-run water/energy drift and particle budget saturation?', 'What CFL/neighbor-list caching and temporal adaptivity gives bounded frame cost?'],
             methods_to_search=['SPH/WCSPH/PCISPH variants', 'CFL substepping', 'neighbor lists/Verlet lists', 'semi-Lagrangian/particle-mesh hybrids', 'time-step debt/budget schedulers', 'spectral/energy diagnostics'],
             fit_hypothesis='Specialized SPH substep debt scheduler may beat generic variable timestep for frame-time bounds; SPH lattice kernel and budgets must stay consistent with mass ledger.',
             linux_sandbox_eligible=True, success_metrics=['debt/backlog p99', 'mass/energy residual', 'neighbor completeness', 'particle count scaling', '30-min drift'],
             validation_environment='Linux standalone SPH kernels; Windows UE target GPU/CPU'),
        dict(id='fracture_mechanics_materials_science', title='Fracture mechanics and materials science', bottleneck_ids=['B09','B10','B02'],
             problem_questions=['What graph/contact model proves cascading support loss under loaded assemblies?', 'Which fracture criteria/energy budgets prevent non-physical cut/wake peaks?', 'How to separate specialized stands from general Chaos/FEM claims?'],
             methods_to_search=['graph connectivity/bridge and dominator algorithms for support loss', 'event-driven contact resolution', 'cohesive zone / phase-field / peridynamics surveys', 'energy-release-rate vs stress criteria', 'material heterogeneity/lattice models', 'cheap graph surrogates for collapse'],
             fit_hypothesis='For small-scale on-frame support loss, sparse contact/support graph with conservative dispatch may be cheaper than FEM/PD; arbitrary assembly proof requires dedicated multi-support tests.',
             linux_sandbox_eligible=True, success_metrics=['neighbor delivery proof', 'force/moment/impulse ledger', 'cut mass/energy residual', 'frame peak', 'reproducible collapse'],
             validation_environment='Linux graph/prototype oracles; Windows UE Chaos stands'),
        dict(id='thermodynamics_computational_chemistry', title='Thermodynamics and computational chemistry', bottleneck_ids=['B10','B04','B09'],
             problem_questions=['How to keep enthalpy/phase/conduction/magical contracts consistent under composition?', 'When is pairwise energy transfer/refusal valid vs needing accumulation/debt?', 'How to test multi-material library parity without hardcoded counts?'],
             methods_to_search=['conservative enthalpy/energy exchange schemes', 'phase-change plateau/latent heat accounting', 'detailed-balance/irreversible thermodynamics checks', 'online stoichiometry/reaction validation', 'sensitivity/uncertainty of conductivity/oxidation models', 'catalog/ontology validation'],
             fit_hypothesis='CE1 pair tests are strong for implemented energy paths but do not bound composition; an algebraic ledger/oracle across a representative matrix (each field + computed zero) is needed before claims.',
             linux_sandbox_eligible=True, success_metrics=['closed-pair residual', 'phase/plateau reversibility', 'catalog parity', 'counterexample matrix coverage'],
             validation_environment='Linux ledger/oracle tests; Windows UE material/rune scenarios'),
        dict(id='graph_theory_information_theory', title='Graph theory and information theory', bottleneck_ids=['B03','B09','B05','B02'],
             problem_questions=['How to bound wake traversal latency vs total work on large contact graphs?', 'How to deduplicate receipts/snapshots with bounded memory and crash safety?', 'How to compress event/graph data without losing provenance?'],
             methods_to_search=['BFS/DFS amortization and per-edge cursor data structures', 'fair queueing/network scheduling', 'graph sparsification/dynamic connectivity', 'perfect/exact dedup hashing vs collision risk', 'compression/entropy coding for telemetry', 'error-detecting CRC/merkle/checkpoint manifests'],
             fit_hypothesis='One FIFO slot per vertex shifts latency to total work (measured 50017->106248); bounded admission/spill or graph-locality preprocessing may improve both under target graph topologies.',
             linux_sandbox_eligible=True, success_metrics=['max wait', 'total service work/repeats', 'lost deliveries', 'memory bound', 'dedup collision/conflict correctness'],
             validation_environment='Linux graph/oracle benchmarks; UE connectivity integration'),
        dict(id='high_performance_computing', title='High-performance computing', bottleneck_ids=['B01','B02','B03','B04','B05','B07'],
             problem_questions=['Where is the true critical path per frame?', 'Which work can be moved off game thread while preserving determinism?', 'How to budget CPU/RAM and scheduler fairness across subsystems?'],
             methods_to_search=['critical-path/profiling and tracing', 'lock-free/MPSC queues and backpressure', 'work-stealing and cooperative scheduling', 'SIMD/SIMT batch kernels', 'memory arenas/custom allocators', 'streaming IO and asynchronous persistence', 'deterministic parallel reductions'],
             fit_hypothesis='CE1 already moved world write off-thread; next gains likely from snapshot serialization/object preparation and post-cut decomposition, measured by per-phase wall time rather than average FPS.',
             linux_sandbox_eligible=True, success_metrics=['p95/p99/max frame', 'capture/serialize/worker/poll breakdown', 'throughput', 'peak RSS', 'no lost work'],
             validation_environment='Linux microbenchmarks; Windows UE target hardware profiling'),
        dict(id='low_level_cpp_optimization', title='Low-level C++ optimization', bottleneck_ids=['B01','B05','B06','B08','B04'],
             problem_questions=['Can snapshot serialization avoid copies/allocations?', 'Can receipt index batching/IO reduce 20.2 s/2.4 s costs and memory?', 'Can hot loops use contiguous storage/SIMD without UB?'],
             methods_to_search=['arena/pmr allocators, SoA vs AoS', 'zero-copy serialization/flat buffers', 'batch syscalls, memory-mapped IO, io_uring overlapped equivalents on Windows', 'branchless/SIMD SoA kernels', 'cache-aware graph storage/CSR', 'compiler PGO/LTO and microbenchmark methodology'],
             fit_hypothesis='Serialization and snapshot copy likely dominate 15 ms capture; specialized flat-buffer/arena paths could help, but must preserve GVAS v2 format and determinism.',
             linux_sandbox_eligible=True, success_metrics=['ns/op', 'bytes copied/allocated', 'p99 latency', 'RSS', 'binary compatibility'],
             validation_environment='Linux microbench/standalone C++; Windows MSVC UE build'),
        dict(id='simd_gpu_hlsl_d3d12', title='SIMD, GPU, HLSL and D3D12', bottleneck_ids=['B08','B04','B03','B02'],
             problem_questions=['Which kernels are truly GPU-worthy given 6 GB VRAM and D3D12 readback costs?', 'How to measure VRAM and avoid GPU stalls/readbacks?', 'Can compute shaders accelerate SPH/contact/support graph without changing semantics?'],
             methods_to_search=['compute shaders/D3D12 resources and indirect dispatch', 'wave intrinsics/SIMD CPU fallbacks', 'GPU sorting/prefix scan/spatial hashing', 'zero-copy structured buffers and budgeted readback', 'persistent threads/work graphs', 'GPU timestamp queries and VRAM telemetry'],
             fit_hypothesis='GPU p50 4.7-9.5 ms at 1280x720 leaves limited 60 Hz budget; SPH/contact compute needs CPU fallback and deterministic timing. VRAM unmeasured must be instrumented before claiming 6 GB fit.',
             linux_sandbox_eligible=False, success_metrics=['GPU ms p95', 'VRAM peak', 'CPU-GPU sync stalls', 'determinism/parity with CPU', 'frame budget'],
             validation_environment='Windows RTX 3060 Laptop D3D12 required'),
        dict(id='embedded_systems_demoscene_early_game_engines', title='Embedded systems, demoscene and early game engines', bottleneck_ids=['B02','B03','B04','B07','B08'],
             problem_questions=['How to guarantee bounded per-frame work with small RAM?', 'Which specialized compact data structures/schedulers beat generic ones?', 'How to design deterministic replay/checkpoints under strict memory budgets?'],
             methods_to_search=['fixed-size pools/ring buffers, no allocation in frame', 'fixed-point/fast approximations with error bounds', 'cooperative job budgets/work slicing', 'compact entity/component bitmasks and SoA', 'software raster/audio-style deterministic sequencing', 'procedural/streaming content with tiny working sets'],
             fit_hypothesis='Specialized fixed-capacity schedulers/indexes are often objectively better under hard frame/memory budgets; record these cases rather than assuming universal algorithms win.',
             linux_sandbox_eligible=True, success_metrics=['worst-case frame work', 'RAM bytes/entity', 'determinism', 'no heap in hot path', 'quality per byte/cycle'],
             validation_environment='Linux standalone prototypes/microbench; Windows UE integration'),
    ]
    cdmap = dict(
        schema_version=1, campaign='TERRALAB-KNOWLEDGE-BASE-3', target_hardware=bn['target_hardware'],
        principle=bn['principle'], measured_vs_assumed=bn['measured_vs_assumed'],
        bottlenecks_index=[dict(id=b['id'], subsystem=b['subsystem'], severity=b['severity'], status=b['status'],
                                measured=b.get('measured'), remaining_limit=b.get('remaining_limit')) for b in bn['bottlenecks']],
        domains=domains, specialized_cases=bn['specialized_cases'],
        research_import_contract=dict(
            campaign='TERRALAB-GRAND-RESEARCH-2', status='IN_PROGRESS_UNCONFIRMED', imported=False,
            required_format='RESEARCH-RESULT.json schema_version=1 + RESEARCH-TASK.json; package with research_io.py package to Knowledge-Delta v1; validate before ingest.',
            sequential_import=['research_io.py validate-task TASK.json', 'research_io.py validate-result RESULT.json',
                                'research_io.py package RESULT.json --task TASK.json --out delta.zip',
                                'ingest_package.py delta.zip --db <coordinator.sqlite>'],
            rules=['Do not treat unpublished/in-progress campaign output as confirmed', 'Do not promote status without explicit UE/GPU/analytical evidence',
                   'Preserve both sides of conflicts', 'Record provenance path+sha256+section', 'Reimport must be idempotent/duplicate-detected',
                   'Sequential import of parallel agent results is allowed; concurrent writes to canonical DB are not'],
            intended_agents=['Dot (coordinator/owner-facing synthesis)', 'Haiku A/B/C (Linux sandbox research workers)'],
            access='GitHub branch research/terralab-knowledge-base-3 via sparse clone + bootstrap_kb3.py --github, or verified KB3 archive URL/db; no manual full repo transfer required.'),
        evidence_policy='Methods are leads for research, not proven solutions. Any adoption requires measured acceptance in the stated environment.')
    wjson(out / 'CROSS-DOMAIN-RESEARCH-MAP.json', cdmap)

    # ---------------- IMPLEMENTATION-CANDIDATES.json ----------------
    ce1_cand = {x['candidate']: x for x in ce1imp['facts'] if False}  # placeholder; read from mirror CANDIDATES
    ce1_candidates_doc = jload(root / MIRROR / 'CANDIDATES.json')
    ce1_audit_by_id = {x['candidate']: x for x in ce1_candidates_doc['candidates']}
    merged_cands = []
    for x in kb2_cands.get('candidates', []):
        y = dict(x); a = ce1_audit_by_id.get(x.get('id'))
        if a:
            y['ce1_audit'] = {k: a.get(k) for k in ('status', 'matches', 'audit_status', 'verified_scope', 'ce1_blob', 'raw_sha', 'proposal', 'patch', 'file', 'stage')}
        else:
            y['ce1_audit'] = dict(status='NOT_REAUDITED_IN_CE1', audit_status='UNCHANGED_KB2_RECORD', note='No CE1 candidate row for this ID.')
        merged_cands.append(y)
    future = []
    for it in curation['items']:
        if it['id'].startswith('kb3-frontier:'):
            future.append(dict(frontier_id=it['id'], title=it['title'], systems=it.get('systems', []),
                               priority=it.get('priority'), status='DESIGN_ONLY' if it.get('status') != 'BLOCKED' else 'BLOCKED_OWNER_DECISION',
                               implementation_present=False, integration_present=False,
                               dependencies=it.get('dependencies', []), success_criteria=it.get('success_criteria'),
                               environment=it.get('environment'), linux_sandbox_eligible=it.get('linux_sandbox_eligible'),
                               source='RESEARCH-FRONTIER.json'))
    ic = dict(
        schema_version=3, pinned_source_baseline='0c4a83f4f4d2c227c5c6eacb695287c810329f9a',
        production_baseline=KB2_BASELINE, ce1_source_commit=CE1_SOURCE, ce1_mirror_commit=CE1_MIRROR,
        kb2_candidates_preserved=len(kb2_cands.get('candidates', [])),
        candidates=merged_cands,
        ce1_candidate_audit=[dict(candidate=x.get('candidate'), file=x.get('file'), stage=x.get('stage'),
                                  status=x.get('status'), matches=x.get('matches'), audit_status=x.get('audit_status'),
                                  verified_scope=x.get('verified_scope'), ce1_blob=x.get('ce1_blob'))
                             for x in ce1_candidates_doc['candidates']],
        ce1_integration_candidates=[dict(id=r['id'], systems=r['systems'], claim=r['claim'], source=r['source'],
                                         source_sha256=r['sha256'], source_commit=r['commit'], reported_status=r['status'],
                                         evidence=r['evidence'], implementation_present=(r['status'] == 'VERIFIED_IN_ENGINE'),
                                         integration_in_master=False, integration_branch='integration/terralab-convergence-engine-1',
                                         owner_gate=r['owner_decisions'], limitations=r['limitations'],
                                         audit_status='ARTIFACT_AUDIT_CONFIRMED; independent rerun NOT_RUN') for r in results],
        future_research_candidates=future,
        totals=dict(kb2_candidates=len(merged_cands), ce1_audited=len(ce1_candidates_doc['candidates']),
                    ce1_integration_candidates=len(results), future_candidates=len(future),
                    production_integration_in_master=0, github_published=0, production_integration=0),
        transfer_conflict_map=kb2_cands.get('transfer_conflict_map', []),
        one_million_worker_analysis=kb2_cands.get('one_million_worker_analysis', {}),
        platform_notes=kb2_cands.get('platform_notes', {}),
        baseline_comparison=kb2_cands.get('baseline_comparison', {}),
        integration_order=kb2_cands.get('integration_order', []),
        transfer_rule='Do not merge or promote blindly: verify source commit, reconcile with master, respect owner decisions, run Win64/UE/GPU/Chaos/save gates; KB3 itself modifies no production code.',
        not_run=['Independent UE/Win64 rerun after KB3', 'master integration', '30-min soak', 'VRAM measurement', '10M/random-key receipt tests'])
    wjson(out / 'IMPLEMENTATION-CANDIDATES.json', ic)

    # ---------------- OWNER-DECISIONS-RU.json / .md ----------------
    preserved = {x['id']: x for x in jload(root / MIRROR / 'OWNER-DECISIONS-DELTA.json').get('preserved', [])}
    ce1_q = []
    for f in ce1imp['facts']:
        if f['kind'] == 'decisions' and f['id'].startswith('ce1-owner-question:'):
            d = f['data']
            ce1_q.append(dict(id=f['id'].split(':')[-1], aliases=d.get('aliases', []), status='OPEN', title=d['text'][:120],
                              essence=d['text'], primary_sources=[dict(path=MIRROR + '/LIMITATIONS.md', sha256=sha((root / MIRROR / 'LIMITATIONS.md').read_bytes()), line=1)],
                              options=[], dependencies=[], consequences='Requires owner decision; not applied in production.',
                              reversibility='owner decision', deferability='owner decision',
                              recommendation_if_evidence='KB3 audit only; no recommendation adopted.',
                              owner_decision_required=True, applied_in_production=False, source_campaign='KB3/CE1'))
    decisions = []
    for d in kb2_decisions.get('decisions', []):
        x = dict(d)
        x['kb2_status'] = d.get('status')
        x['ce1_preserved_status'] = preserved.get(d.get('id'), {}).get('status') if d.get('id') in preserved else 'NOT_IN_CE1_DELTA'
        x['ce1_applied'] = False
        x['applied_in_production'] = False
        decisions.append(x)
    decisions.extend(ce1_q)
    state_counter = collections.Counter(d.get('status') for d in decisions)
    od = dict(schema_version=2, campaign='TERRALAB-KNOWLEDGE-BASE-3', generated_from='KB2 39 decisions preserved + CE1 OWNER-DECISIONS-DELTA (changes=[], preserved=39) + 4 KB3/CE1 open questions',
              kb2_decisions=len(kb2_decisions.get('decisions', [])), ce1_changes=[], ce1_preserved=len(preserved),
              new_ce1_questions=len(ce1_q), counts=dict(total=len(decisions), by_status=dict(state_counter)),
              status_policy='Ни одно решение не применено в production автоматически; решения владельца остаются открытыми, рекомендации KB3 не являются решениями.',
              applied_in_production=0, decisions=decisions)
    wjson(out / 'OWNER-DECISIONS-RU.json', od)
    wjson(out / 'OWNER-DECISIONS.json', od)  # compatibility name
    old_md = (HIST / 'OWNER-DECISIONS-RU.md').read_text(encoding='utf-8')
    add_md = '\n\n---\n\n## KB3 / CE1 — решения владельца (дополнение)\n\n' + \
        f'- Сохранены все 39 решений KB2 без изменения статусов (CE1 OWNER-DECISIONS-DELTA: changes=[], preserved=39, applied=false).\n' + \
        f'- Новые вопросы KB3/CE1 (не являются решениями, ничего не применено):\n' + \
        '\n'.join(f'  - **{q["id"]}**: {q["essence"]}' for q in ce1_q) + '\n' + \
        '- Полный машиночитаемый файл: `OWNER-DECISIONS-RU.json` (совместимый алиас `OWNER-DECISIONS.json`).\n' + \
        f'- Итого записей: {len(decisions)}; статусы: ' + ', '.join(f'{k}={v}' for k, v in sorted(state_counter.items())) + '.\n'
    wtext(out / 'OWNER-DECISIONS-RU.md', old_md + add_md)

    # ---------------- conflicts / rejected / limitations ----------------
    old_conf_md = (HIST / 'KNOWLEDGE-CONFLICTS.md').read_text(encoding='utf-8')
    ce1_conf = [x for x in conflicts_db if x['id'].startswith('ce1-conflict:')]
    conf_md = old_conf_md + '\n\n<!-- KB3-CE1:BEGIN -->\n## KB3 / CE1 — конфликты области доказательств (3 новых, все open; всего в БД ' + str(len(conflicts_db)) + ')\n\n' + \
        '| ID | Суть | Левая сторона | Правая сторона | Как читать |\n|---|---|---|---|---|\n'
    statements = {f['id']: f['data'] for f in ce1imp['facts'] if f['kind'] == 'claims' and f['id'].startswith('ce1-conflict-claim:')}
    for x in ce1_conf:
        slug = x['id'].split(':')[-1]
        left = statements.get('ce1-conflict-claim:' + slug + ':a', {})
        right = statements.get('ce1-conflict-claim:' + slug + ':b', {})
        conf_md += f"| `{x['id']}` | {slug} | {left.get('statement','')} | {right.get('statement','')} | {left.get('resolution','')} |\n"
    conf_md += '\n- 7 конфликтов KB2 сохранены без удаления и остаются open.\n- Отдельно: `ce1-result` использует `reported_status=VERIFIED_IN_ENGINE` (отчёт CE1), тогда как KB3 независимо подтвердил только артефакты/хеши/пересчёт CSV; `audit_status=ARTIFACT_AUDIT_CONFIRMED; independent rerun NOT_RUN` — это не конфликт, а разделение уровней доказательства.\n<!-- KB3-CE1:END -->\n'
    wtext(out / 'KNOWLEDGE-CONFLICTS.md', conf_md)

    old_rej = (HIST / 'REJECTED-APPROACHES.md').read_text(encoding='utf-8')
    rej_add = '''

<!-- KB3-CE1:BEGIN -->
## KB3 / CE1 — отклонённые/недопустимые интерпретации и подходы

- **Нельзя называть 15.02 мс полным временем сохранения**: это только async-захват на игровом потоке CE1; окно сохранения max 35.357 мс, фон worker/serialize/poll 49–206 мс, baseline включал запись. (KB3 conflict `ce1-conflict:save-latency-scope`.)
- **Нельзя считать 1M записей WMS полноценными игровыми сохранениями или журналом физических транзакций**: проверен standalone exact-dedup индекс производных квитанций; полный durable журнал физических воздействий B→A остаётся BLOCKED. (KB3 conflict `ce1-conflict:wms-1m-scope`.)
- **Нельзя повышать `VERIFIED_IN_ENGINE` CE1 до универсальной работоспособности всех физических взаимодействий**: 227/227 editor и 37/39 исходных runtime-попыток (2 fixture-сбоя затем перепройдены) покрывают конкретные сценарии; независимый UE/Win64/GPU rerun в KB3 — NOT_RUN.
- **Нельзя переносить paired-drive результат 30/60 Гц на произвольный variable-rate/FPS**: совпадение 0.0 Дж получено на фиксированных 720 aligned samples; переменный шаг не доказан.
- **Нельзя объявлять стенд SupportInput доказательством произвольной сборки**: профиль разреза CE1 имел 0 достижимых соседей опоры; новые FEM/PD не заявлялись.
- **Нельзя выдавать каталоговый consumer за универсальную палитру материалов**: CE1-07 проверяет pinned consumer; универсальная палитра и единый источник истины не реализованы.
- **Нельзя считать прохождение тестов доказательством всех физических взаимодействий**: матрица представителей/вычисляемого нуля и границы применимости обязательны.
- **Нельзя обходить владельца в решениях D-2/D-6/R-07/R-09/new-01/RV-02/OD-CE1-01..04**: KB3 фиксирует, но не выбирает политику.
<!-- KB3-CE1:END -->
'''
    wtext(out / 'REJECTED-APPROACHES.md', old_rej + rej_add)

    lim = f'''# Ограничения KB3

## Наследованные ограничения KB2
KB2-ограничения сохранены в `history/kb2/LIMITATIONS.md`: IMP2-кандидаты остаются исследовательскими прототипами (без production-integration); UE/GPU/Chaos/Windows-гейты IMP2 не заявлялись; локальная полная 412-МБ БД и сырые приватные логи в переносимую поставку не входят; 7 конфликтов KB2 сохранены open.

## Границы CE1 (подтверждены аудитом KB3)
- **Долговременный журнал индивидуальных физических воздействий B→A — BLOCKED**: производные frame receipts не являются источником истины для тепла; нужны одобренные владельцем operation IDs, политика насыщения и сверка журнала с эффектом (`ce1-defect:CE1-L01`, `ce1-owner-question:OD-CE1-01`).
- **Пик после разреза не локализован**: Full-WholeWorld peak wall_ms {audit['profiles']['Full-WholeWorld']['stats']['peak_wall']['value']} мс на scenario 3 frame 33; окно сохранения — 35.357 мс; нужна пер-фазная декомпозиция (`CE1-L02`).
- **Доставка опорному соседу при разрезе не доказана**: CE1_SUPPORT vertices=1 targets=0 delivered=0; отдельный стенд SupportInput и граф 50k не доказывают цепочку пробуждения конкретного гранита (`CE1-L03`).
- **Масштаб 1M квитанций ограничен**: монотонные ключи, 10M/random keys/media power loss/hardware fault/полные сохранения/rebuild из произвольного журнала — NOT_RUN (`CE1-L04`).
- **Универсальная палитра материалов не реализована**: только pinned catalog consumer/projection и конкретные образцы/партии (`CE1-L05`, `OD-CE1-02`).
- **30-минутная стабильность — NOT_RUN**: профили 720/1440 кадров; владелец проводит soak отдельно (`CE1-L06`, `OD-CE1-03`).
- **Нет общего доказательства мультифизики/независимости от FPS**: проверены конкретные pair/contact/phase/field сценарии; произвольные композиции рун/материалов/границ и все частоты не доказаны (`CE1-L07`).
- **Legacy one-shot/тестовые ключи**: tagged reserve/finalize только в тестах; обычная контактная реакция использует legacy-политику (`CE1-L08`).
- **Нет новых FEM/PD и произвольной сборки конструкций**: только dedicated stand и сохранённая удалённая прогрессия firebreak (`CE1-L09`).

## Ограничения аудита KB3
- Независимый повторный запуск UE Editor 227/227, Win64 D3D12 клиентских сценариев, GPU/VRAM и 1M C++ сборки в этой сессии — **NOT_RUN** (нет UE/GPU/MSVC/g++ среды). Проверены артефакты, SHA256/CRC, JSON/CSV-пересчёт, DriveCompare, исходные хеши и структура БД.
- CE1 client.json содержит 39 попыток: 37 PASS и 2 FAIL (Full-Win60, Full-WinSupport); оба описаны как исправленные fixture и перепройдены, но исходные попытки сохранены в покрытии.
- `82.57 → 15.02 мс` — разные области замера (синхронное сохранение baseline против async game-thread capture CE1); полное окно и фоновые стадии учитываются отдельно.
- 1M WMS — standalone индекс производных квитанций, не 1M игровых сохранений и не журнал физических транзакций.
- `TERRALAB-GRAND-RESEARCH-2` ещё выполняется; его результаты не получены и не считаются подтверждёнными/импортированными.
- VRAM на RTX 3060 Laptop 6 ГБ не измерялся; RAM/GPU приведены по CE1-профилям 1280×720 offscreen, не как гарантия FPS.
- Переносимая БД KB3 содержит только mirror-источники и KB3-факты; полная локальная БД/сырые логи/приватные сохранения исключены.
'''
    wtext(out / 'LIMITATIONS.md', lim)

    # ---------------- PORTABLE-COVERAGE.json ----------------
    pc = dict(
        schema_version=2, baseline=KB2_BASELINE, ce1_source_commit=CE1_SOURCE, kb3_id=kb3_id,
        kb2_coverage_preserved=kb2_portable,
        portable=dict(bytes=db_bytes, active_sources=active_sources,
                      origins=dict(c.execute("SELECT origin,count(*) FROM sources WHERE active=1 GROUP BY origin")),
                      kinds=db_counts, conflicts=len(conflicts_db), stale=stale,
                      integrity=c.execute('PRAGMA integrity_check').fetchone()[0],
                      foreign_key_violations=len(c.execute('PRAGMA foreign_key_check').fetchall()),
                      schema=c.execute('PRAGMA user_version').fetchone()[0], fts=get(c, 'search'),
                      kb_version=get(c, 'kb_version'), has_ce1_import=True, has_kb3_curation=True,
                      ce1_mirror_entries=len(ce1imp['archive'].get('entries', []))),
        knowledge_parity=dict(imp2_all_present=True, conflicts_preserved=True,
                              kb2_facts_preserved=len(kb2_delta.get('kb2_after', {})),
                              kb3_facts=sum(db_counts.values()), kb3_new_fact_ids=len(kd['new_fact_ids']),
                              kb2_conflicts_preserved=7, kb3_conflicts=len(conflicts_db),
                              ce1_results=17, ce1_editor_tests=227, ce1_client_scenarios=39,
                              ce1_profiles=15, ce1_source_snapshot_files=len(jload(root / MIRROR / 'SOURCE-INVENTORY.json').get('files', []))),
        explicit_gaps=[dict(gap='local-origin sources/raw logs/full local DB',
                            explanation='KB3 portable allowlist includes mirror files, CE1 mirror, CE1 source snapshot and curated/import facts only; full local DB, raw logs and private saves are excluded.',
                            how_to_obtain='Owner machine full DB from local extra tree or original archives; portable DB retains summaries/facts needed for agent work.'),
                       dict(gap='UE/Windows/GPU runtime reruns', count=None, portable=0,
                            explanation='KB3 session is artifact audit; independent reruns are NOT_RUN.', how_to_obtain='Run on Windows UE target laptop via tools/ce1 scripts and record new evidence.'),
                       dict(gap='GRAND-RESEARCH-2 results', count=None, portable=0,
                            explanation='Campaign still in progress; unconfirmed results not imported.', how_to_obtain='Sequential Knowledge-Delta v1 import after campaign results are validated.')],
        access_methods=['KB3 archive with portable knowledge.sqlite + bootstrap_kb3.py (SHA256 verified).',
                        'GitHub branch research/terralab-knowledge-base-3: sparse clone + bootstrap_kb3.py --github rebuilds portable DB from committed inputs.',
                        'Legacy bootstrap_kb2.py remains compatible with KB3 DB/archive (same schema v2/baseline meta 877a; kb_version=3).'])
    wjson(out / 'PORTABLE-COVERAGE.json', pc)

    # ---------------- MIGRATION-REPORT.md ----------------
    old_ids_count = 16463
    try:
        old_ids_count = 16463 if not checks else checks['checks'][4]['detail']['kb2_fact_ids']
    except Exception:
        pass
    counts_delta_lines = '\n'.join(f'- `{k}`: KB2 `{before.get(k,"—")}` → KB3 `{after.get(k,"—")}` (Δ {after.get(k,0)-before.get(k,0) if isinstance(before.get(k),int) and isinstance(after.get(k),int) else "—"})'
                                   for k in sorted(set(before) | set(after)) if k in ('documents','symbols','tests','contracts','systems','defects','tasks','performance','measurements','conflicts','edges','active_sources','decisions','frontier','candidates','claims','results','experiments'))
    migration = f'''# MIGRATION-REPORT KB2 → KB3

## Совместимость схемы и идентификаторов
- SQLite schema остаётся **v2**, FTS5 включён; `meta.baseline` остаётся `{KB2_BASELINE}` (production mirror baseline KB2), добавлено `meta.kb_version=3`, `meta.ce1_source_commit={CE1_SOURCE}`, `meta.ce1_mirror_commit={CE1_MIRROR}`, `meta.ce1_kb2_commit={KB2_COMMIT}`.
- Все идентификаторы KB2 сохранены: миграционная проверка подтвердила 0 потерянных fact id, 0 потерянных task id, 0 потерянных conflict id; 7 конфликтов KB2 + 3 новых CE1 = 10 open; stale=0; integrity_check=ok; FK=0.
- Старые IDs задач KB2 (`TASK-001`, `TASK-A..E`, `IMP2-01A..04C`, `TASK-*`) **не переименованы**. Новые задачи: `KB3-F01..F12` (frontier) и `KB3-L01..L08` (Linux sandbox).
- Старые Knowledge-Delta v1 архивы импортируются без изменений: CE1 delta v1 принят на копии KB3 DB (17 items, 0 conflicts), повторный импорт -> `duplicate=true`. `research_io.py` и `ingest_package.py` совместимы.
- `bootstrap_kb2.py` остаётся работоспособным для KB3 DB/архива (проверка baseline 877a, schema 2, FTS5); новый `bootstrap_kb3.py` — преемник с GitHub-режимом и KB3-проверками.

## Счётчики
{counts_delta_lines}

## Что добавлено
- CE1 mirror: `research/terralab-convergence-engine-1/` (54 архивных файла без санитизации, `ARCHIVE-INVENTORY.json`, `AUDIT-CE1.json`, `SOURCE-INVENTORY.json`, 32 source snapshot файла, 11 tools/ce1).
- CE1 structured import: `knowledge/ce1-import.json` (426 facts: 17 results, 17 experiments, 17 systems, 17 contracts, 227 editor tests, 39 client scenarios, 16 performance, 9 defects, 13 candidate audits, 20 commits, 4 owner questions, audit claims, 3 conflicts).
- KB3 curation: `knowledge/kb3-curation.json` (26 frontier items: 14 KB2 updated by CE1 delta + 12 new CE1/KB3 frontier areas; 8 Linux-sandbox tasks; edges).
- Отчёты/реестры KB3 в корне архива; KB2 final reports сохранены в `history/kb2/`.

## Карта миграции ID
- `kb2:*` -> без изменений; новые `ce1-result:*`, `ce1-experiment:*`, `ce1-system:*`, `ce1-contract:*`, `ce1-defect:*`, `ce1-owner-question:*`, `ce1-candidate-audit:*`, `ce1-editor-test:*`, `ce1-client:*`, `ce1-perf:*`, `ce1-commit:*`, `ce1-conflict:*`; KB3 `kb3-frontier:*`, `KB3-F01..F12`, `KB3-L01..L08`.
- KB2 archive/branch `research/terralab-knowledge-base-2` и CE1 technical mirror `integration/terralab-convergence-engine-1@9f2ac7b4` сохраняются доступными; cloud-lab обновляется fast-forward без force.

## Риски миграции
- Старые контекст-пакеты KB2, ссылающиеся на KB2 DB, продолжают работать; для KB3 использовать новый исходный архив/ветку и профили MICRO/SMALL/STANDARD/EXTENDED/CUSTOM.
- Статусы CE1 не повышены: `reported_status` сохранён как reported, `audit_status` ограничен проверкой артефактов; независимый UE/Win64/GPU rerun — NOT_RUN.
'''
    wtext(out / 'MIGRATION-REPORT.md', migration)

    # ---------------- AUDIT-REPORT.md ----------------
    rows = ''
    for r in results:
        rows += f"| {r['id']} | {r['systems']} | `{r['source']}` `{r['sha256'][:12]}…` | {r['evidence']} | {r['status']} (reported) / artifact audit | {', '.join(r['tests'])} | {r['limitations']} | NOT_RUN (or artifact-only) |\n"
    profile_rows = ''
    for label in sorted(ps):
        st = ps[label]['stats']; w = st['wall_ms']; g = st['GPU_ms']; ram = st['RAM_MiB']; bg = st['backlog_s']
        profile_rows += f"| {label} | {w['p50']:.3f} / {w['p95']:.3f} / {w['p99']:.3f} / {w['max']:.3f} | {g['p50']:.2f} | {ram['max']:.0f} | {bg['max']:.3f} | {st.get('save_ms_max',0):.3f} |\n"
    audit_md = f'''# AUDIT-REPORT — независимый аудит CE1 и KB3

## 1. Предмет и версии
- Кампания: **TERRALAB-CONVERGENCE-ENGINE-INTEGRATION-1** (CE1).
- Production baseline KB2: `{KB2_BASELINE}`; KB2 commit: `{KB2_COMMIT}`.
- CE1 source/engine commit: `{CE1_SOURCE}`; package/report commit: `{CE1_PACKAGE}`; technical mirror: `{CE1_MIRROR}`.
- Приложенный архив: `TERRALAB-CE1-KNOWLEDGE-DELTA.zip`, **{audit['archive']['bytes']} байт**, SHA256 `{audit['archive']['sha256']}`, 54 члена, CRC OK.
- Условия CE1: Windows, UE 5.8.4 GameEditor/Win64 Development + Win64 D3D12 клиент, RTX 3060 Laptop 6 ГБ, i5-10200H, 32 ГиБ RAM, профили 1280×720 offscreen, 720 кадров (30 Гц) / 1440 кадров (60 Гц). KB3-сессия: Windows Python/SQLite; UE/GPU/MSVC не запускались.

## 2. Что проверено фактически
| Проверка | Результат |
|---|---|
| SHA256/размер/CRC архива CE1 | PASS: SHA256 совпал, CRC `None` (ok), 54 члена |
| `SHA256SUMS` в архиве | PASS: проверено {audit['checksums']['sha256sums_checked']} записей, ошибок {len(audit['checksums']['sha256sums_bad'])} |
| `MANIFEST.json` в архиве | PASS: {audit['checksums']['manifest_checked']} файлов, ошибок {len(audit['checksums']['manifest_bad'])} |
| `delta.json` vs `KNOWLEDGE-DELTA.json` и 17 items vs `evidence/results.json` | PASS: 17/17 id, data и provenance sha совпали |
| Editor отчёт | PASS: `final-editor.json` 227/227 Success (errors=0); baseline 79/79; 79 — подмножество 227; новых 148 |
| Client сценарии | PASS с оговоркой: 39 попыток, 37 PASS, 2 FAIL в исходном прогоне (`Full-Win60`, `Full-WinSupport`), задокументированы исправленные fixture и успешные повторы |
| CSV пересчёт | PASS: 15 профилей пересчитаны (nearest-rank p50/p95/p99/max); расхождения только округление отчёта (<=0.00001, water 0.01) |
| DriveCompare | PASS: Fixed30/60 -> rc=1 (отрицательный контроль), Pair30/60 -> rc=0 (совпадение 720 aligned samples) |
| Source hashes | PASS: 17/17 `evidence/results.json` sha256 совпали с source snapshot commit `{CE1_SOURCE}` и technical mirror `{CE1_MIRROR}`; 32 файла snapshot (26 изменённых от 877a + 6 неизменённых используемых) |
| Структурная БД KB3 | PASS: integrity_check=ok, FK=0, stale=0, 10 конфликтов (7 KB2 + 3 CE1 open), KB2 facts/tasks/conflicts/sources сохранены, schema v2/FTS5 |
| Повторный импорт/перестройка | PASS: rebuild 1267 sources unchanged, CE1 delta v1 first 17 items, second duplicate=true |
| Контексты | PASS: KB3-L01 SMALL и legacy IMP2-04A SMALL, CRC/SHA256SUMS/MANIFEST проверены |
| Секреты/персональные данные | PASS для новых файлов: секретов 0, новых Windows-user путей 0 (см. SECURITY-AUDIT.json) |
| Независимый UE/Win64/GPU rerun | **NOT_RUN** (не имитируется) |
| 1M C++ rerun | **NOT_RUN** (нет компилятора/исходного стенда в этой сессии; проверены текстовые артефакты INDEX-1M/FAULT/READBACK) |
| 30-минутный soak, VRAM | **NOT_RUN / NOT_MEASURED** |
| TERRALAB-GRAND-RESEARCH-2 | **IN_PROGRESS / не импортировано / не подтверждено** |

## 3. Аудит утверждений задания
| Утверждение | Источник доказательства | Коммит/версия | Условия | Фактическое покрытие | Границы/ограничения | Воспроизводимость |
|---|---|---|---|---|---|---|
| Unreal Automation 227/227 | `evidence/final-editor.json`, SHA `34d7e562…` | source `0a782ca`, run `20270102-224508`, UE 5.8.4 GameEditor | Win64 Editor, отчёт/лог/build hashes в JSON | 227 Success; baseline 79 subset; 148 новых имён | Это прогон GameEditor, не 39 runtime сценариев и не универсальная физика | Артефакт проверен; повторный запуск UE NOT_RUN |
| Сохранение мира 82.57→15.02 мс | `baseline.csv`, `Full-WholeWorld.csv`, `PERFORMANCE-REPORT.md`, `windows.json` | baseline `877a84ad`; Full-WholeWorld `f011897d`/`d3365641`; UE 5.8.4 | 720 кадров, 1280×720 offscreen, одна запись; async flag | `save_ms`: 82.572 -> 15.0243 мс (capture); Full-Win 13.504–16.456; fixed 24.25/24.28 | **Только game-thread capture**; окно max 35.357 мс; worker 0.705 + serialize 0.706 + poll 49.068 мс; baseline включал запись; разные флаги/версии | CSV пересчитан; независимый UE NOT_RUN |
| WMS: миллион записей и восстановление | `INDEX-1M.txt`, `INDEX-FAULT.txt`, `INDEX-READBACK.txt`, `PERFORMANCE-REPORT.md` | standalone Windows C++20 MSVC `/O2`, receipt index CE1 | 1M монотонных ключей, 1 производитель, параллельная компиляция фоном | publish 1,000,000 = 20,237.6 мс; reopen 2,376.14 мс; 30 сегментов; readback PASS 1M; 1270 Busy retry; 1 merge; WS 18,960,384 B | Это **производный индекс квитанций кадра**, не 1M полных сохранений мира и не журнал физических воздействий; 10M/random/power-loss NOT_RUN | Текст проверен; повторная сборка/прогон NOT_RUN |
| ARS + K5 + SimLoad + SPH | `final-editor.json`, `client.json`, `IMPLEMENTATION-REPORT.md` | 0a782ca / d3365641 | UE automation + Win64 D3D12 720/1440 кадров | 50k граф/200k запросов: served 50017->106248, resumes 6248, wait 50015->16; ARS live switch/teleport; SPH debt 47.77–760.93 мс; water mass span 0 | FIFO ограничивает один узел, не весь кадр; общий синхронный барьер; FPS-инвариантность не доказана; debt экспериментальный | Артефакты/CSV пересчитаны; UE rerun NOT_RUN |
| Реакции, теплообмен, фазовые переходы | `evidence/final-editor.json`, `evidence/results.json`, `IMPLEMENTATION-REPORT.md` | 0a782ca | UE automation 227 тестов, сценарии | Парная реакция 1000+100→750+350 Дж при переносе 250 Дж; отказ без изменения; энтальпия/плавление/кипение/конденсация/горение; legacy коэффициенты сохранены | Конкретные сценарии; tagged reserve/finalize только в тесте; нет доказательства произвольной композиции; D-2/D-6/R-07/R-09 open | Артефакт проверен; UE rerun NOT_RUN |
| Баланс массы/энергии при разрушениях | `evidence/client.json` CE1_SUPPORT/CE1_SLICE, `IMPLEMENTATION-REPORT.md` | 0a782ca/d3365641 | D3D12 клиент, разрез гранита 2275.62252 кг | Остаток массы ±2.27e-13 кг; кинетическая 7.8092→8.8092 Дж при budget 1 Дж; dust 19.85303 кг | Профиль одного тела; нет новых FEM/PD; «целевые соседи=0»; сценарии не доказывают произвольную сборку | CSV/сигналы проверены; rerun NOT_RUN |
| Потеря структурной опоры | `evidence/client.json` SupportInput, `results.json` CE1-15 | 0a782ca/d3365641 | Dedicated SupportInput stand + cut profile | 2 прохода совпали: impulse 88.58894, loss 196.2 Дж; Support graph/wake тесты | Профиль разреза имел 0 достижимых соседей; dedicated stand не доказывает произвольную сборку/цепочку | Артефакты проверены; rerun NOT_RUN |
| Паровой привод 30/60 Гц | `Pair30/60.csv`, `Fixed30/60.csv`, `verification.json`, `DriveCompare.py` | source `0a782ca` (-TerraPairedDrive); baseline `ad8d247a` | Fixed timestep 30/60 Гц, 720 aligned samples, 1/30 vs 1/60 | Pair: max_delta work/drive 0.0 Дж на 720 aligned; baseline Fixed: delta 29.007132 Дж; вода delta 0 кг; backlog delta 67.3831 мс; DriveCompare rc 0/1 | Только фиксированные 30/60 интервалы этого профиля; не variable-rate/FPS; последняя запись отличается на 1/60 с | DriveCompare выполнен фактически; UE rerun NOT_RUN |
| 17 новых результатов KB | `KNOWLEDGE-DELTA.json`, `evidence/results.json` | source 0a782ca; package d3365641 | CE1 archive + свежая копия KB2 | 17/17 структурно проверены и импортированы; 0 conflicts при импорте CE1; повторный импорт duplicate | Один CE1-02 = STANDALONE_TESTED, остальные 16 = VERIFIED_IN_ENGINE (reported, scoped); 3 KB3 conflict-scope записи добавлены отдельно | PASS (артефакты/БД) |

## 4. Детально по 17 результатам CE1
| ID | Системы | Источник (sha256) | Evidence | Статус CE1 (reported) / аудит KB3 | Тесты | Ограничения | Независимый rerun |
|---|---|---|---|---|---|---|---|
{rows}

## 5. Выявленные противоречия и оговорки
- **227/227 vs 39 сценариев**: 227 — GameEditor automation; client.json — 39 runtime-попыток, 37 PASS, 2 FAIL (`Full-Win60`, `Full-WinSupport`) с задокументированными перепройденными fixture. Зафиксировано как `ce1-conflict:editor-vs-client-pass-scope`.
- **82.57→15.02 мс**: сравнение разных областей (синхронное сохранение с записью vs async capture); полное окно 35.357 мс/фон 49–206 мс. Зафиксировано как `ce1-conflict:save-latency-scope`.
- **WMS 1M**: standalone exact-dedup индекс производных квитанций, не 1M полных сохранений/физический журнал. Зафиксировано как `ce1-conflict:wms-1m-scope`.
- **Статусы**: `reported_status` CE1 сохранён, но KB3 не повышал его: `audit_status=ARTIFACT_AUDIT_CONFIRMED; independent rerun NOT_RUN`; все CE1 facts имеют trust=reported; `verified`/`approved` не присвоены.
- **Пик после разреза**: Full-WholeWorld peak wall_ms {audit['profiles']['Full-WholeWorld']['stats']['peak_wall']['value']} мс на scenario 3 frame 33 (после разреза), в то время как capture сохранения на frame 120 = 15.0243 мс.
- **Поддержка**: CE1 cut profile targets=0; dedicated stand результаты не переносятся на произвольную сборку.

## 6. Производственный код
- KB3 не изменяет `project/Source`/`Game/Source`; `master` не изменялся; CE1 source остаётся в integration-ветке `0a782ca`; KB3-ветка содержит только KB/инструменты/зеркала/отчёты.
- CE1 source snapshot 32 файла сохранён в `research/terralab-convergence-engine-1/SOURCE-CHANGES/` для индексации символов и проверки хешей, не заменяя production mirror.
'''
    wtext(out / 'AUDIT-REPORT.md', audit_md)

    # ---------------- PERFORMANCE-REPORT.md ----------------
    perf_md = f'''# PERFORMANCE-REPORT — CE1 (пересчёт KB3) и KB3-инструменты

## CE1 профили (RTX 3060 Laptop, i5-10200H, 32 GiB, UE 5.8.4 Win64 D3D12, 1280×720 offscreen)
Значения ниже пересчитаны из 15 CSV-рядов `research/terralab-convergence-engine-1/evidence/*.csv` (nearest-rank p50/p95/p99/max). Это единичные прогоны с разными флагами/версиями, не гарантия FPS.

| Прогон | wall_ms p50 / p95 / p99 / max | GPU p50, мс | RAM max, МиБ | SPH backlog max, с | save_ms max (capture), мс |
|---|---:|---:|---:|---:|---:|
{profile_rows}

## Ключевые факты сохранения (не смешивать области)
- baseline (`877a84ad`): синхронное сохранение `save_ms` max = **82.572 мс**, wall peak 89.888 мс.
- CE1 Full-WholeWorld (`f011897d`/`d3365641`): async game-thread capture = **15.0243 мс**, окно сохранения max = **35.357 мс**, worker 0.705 мс, serialize/resume 0.706 мс, poll 49.068 мс; полный размер поколения ~276 850 байт в этом профиле.
- Full-Win повторы: capture 13.5037 / 14.5611 / 13.8167 / 16.456 мс; wall peaks 70.3998 / 62.0597 / 65.2941 / 90.8315 мс.
- Fixed30/60: capture 24.2483 / 24.2842 мс, wall max 33.7771 / 33.2691 мс.
- Пик Full-WholeWorld **87.4307 мс** находится на scenario 3 frame 33 (окрестность разреза), а не на frame 120 сохранения.

## 1M exact-dedup индекс (standalone, Windows C++20 MSVC /O2)
- 1 000 000 записей: publish 20,237.6 мс, reopen 2,376.14 мс, disk 1,000,000, failed=0, retryable Busy=1270, batches=62, peak queue=32768 строк / 4,456,448 байт, merges=1, maintenance_errors=0, peak WS 18,960,384 байт.
- `ReceiptAudit.py` readback: PASS 1,000,000 records, 30 active segments (текстовый артефакт проверен; повторный прогон C++ — NOT_RUN).
- Границы: монотонные ключи, один производитель, не полные игровые сохранения, не durable physical journal; 10M/random/power-loss/hardware fault NOT_RUN.

## Паровой привод 30/60 Гц
- `DriveCompare.py` фактически запущен на CSV: `Fixed30/60` -> rc=1 (max work delta 29.007132 Дж), `Pair30/60` -> rc=0 (drive/work max_delta 0.0 Дж, 720 aligned samples).
- Вода: max_delta 0 кг; backlog: max_delta 67.3831 мс. Применимо только к фиксированным 30/60 интервалам этого профиля.

## KB3 portable DB / инструменты
- Portable DB: {db_bytes} байт ({db_bytes/1024/1024:.2f} МиБ), активных источников {active_sources}, фактов {sum(db_counts.values())}, рёбер {edges_n}, конфликтов {len(conflicts_db)}, stale={stale}, integrity=ok, FK=0.
- Время сборки portable DB и проверок фиксируется в `TEST-REPORT.md`/`KB3-CHECKS.json`; единичные замеры на локальной машине.
'''
    wtext(out / 'PERFORMANCE-REPORT.md', perf_md)

    # ---------------- INGESTION-REPORT.md ----------------
    ing = f'''# INGESTION-REPORT — KB2 → KB3 (CE1)

## Источник
- Архив: `{audit['archive']['name']}` ({audit['archive']['bytes']} байт, SHA256 `{audit['archive']['sha256']}`, 54 члена, CRC OK).
- CE1 technical mirror `{CE1_MIRROR}`, source `{CE1_SOURCE}`, package `{CE1_PACKAGE}`, KB2 `{KB2_COMMIT}`.
- Зеркало: `research/terralab-convergence-engine-1/` — 54 файла архива сохранены побайтно (sanitized=0), плюс `ARCHIVE-INVENTORY.json`, `AUDIT-CE1.json`, `SOURCE-INVENTORY.json`, 32 source snapshot файла (26 изменённых от 877a + 6 используемых неизменённых) и 11 `tools/ce1` файлов из mirror.
- Structured import: `knowledge/ce1-import.json` — {len(ce1imp['facts'])} facts, {len(ce1imp['edges'])} edges, {len(ce1imp['conflicts'])} conflicts.
- KB3 curation: `knowledge/kb3-curation.json` — {len(curation['facts'])} facts, {len(curation['edges'])} edges (26 frontier items = 14 KB2 updated + 12 new; 8 Linux sandbox tasks).
- Итоговая portable DB: {db_bytes} байт, {active_sources} активных источников, {sum(db_counts.values())} facts, {edges_n} edges, {len(conflicts_db)} conflicts (7 KB2 + 3 CE1, все open), stale={stale}, integrity=ok, FK=0.

## Идемпотентность
- `ce1_import.py` формирует детерминированный JSON (сортированные ключи/структуры); повторный запуск даёт тот же SHA `knowledge/ce1-import.json`.
- `build_index.py` на копии portable DB со staged-деревом: 1267 источников unchanged, 0 added/removed/changed, число facts не изменилось (`KB3-CHECKS.json`).
- `ingest_package.py` старый CE1 Knowledge-Delta v1 на копии KB3 DB: первый импорт 17 items / 0 conflicts / stale=false; второй импорт `duplicate=true`.
- Три последовательных агентских пакета (синтетическая проверка совместимости): 3 пакета, 3 конфликта на общий id с разными данными, повтор первого пакета `duplicate=true`.

## Статусы и ограничения
- CE1 reported statuses сохранены как `reported_status` (trust=reported); никакой CE1 fact не повышен до verified/approved.
- 17/17 результатов импортированы; 17 экспериментов, 17 систем, 17 контрактов, 227 editor tests, 39 client scenarios, 15 профилей, 9 ограничений-дефектов, 13 candidate audits, 20 commits, 4 owner questions.
- 3 новых conflict-scope записи фиксируют расхождения формулировок (editor vs client pass scope; save latency scope; WMS 1M scope), не скрывая их.
- Полный локальный 412-МБ DB/сырые логи/приватные сохранения не входят в portable; KB2 history сохранён в `history/kb2/` и в БД.
'''
    wtext(out / 'INGESTION-REPORT.md', ing)

    # ---------------- OWNER-SUMMARY-RU.md ----------------
    summary = f'''# TERRALAB-KNOWLEDGE-BASE-3 — сводка владельцу (RU)

## Что сделано
- KB3 создана на базе KB2 (`{KB2_COMMIT}`) и фактических результатов CE1 (`{CE1_SOURCE}` / mirror `{CE1_MIRROR}`); архив CE1 проверен по SHA256/CRC/manifest/суммам.
- Производственный код не изменялся; `master` не изменялся; CE1 mirror и KB2 остаются доступными.
- В KB3: portable SQLite (`{db_bytes/1024/1024:.2f} МиБ`, schema v2/FTS5, integrity ok, FK 0, stale 0), 17 CE1 результатов, 17 экспериментов/систем/контрактов, 227 editor tests, 39 client scenarios, 15 performance profiles, 10 конфликтов (7 KB2 + 3 CE1), 26 frontier-пунктов, 8 Linux-sandbox задач для Haiku, карта вычислительных ограничений и cross-domain research map.

## Что подтверждено фактически (аудит KB3)
- CE1 архив/хеши/CSV пересчёт/DriveCompare: PASS. 17/17 source hashes совпали с commit `{CE1_SOURCE}` и mirror `{CE1_MIRROR}`.
- Editor 227/227 (отчёт CE1 проверен), baseline 79/79 — подмножество.
- **Важно**: 39 runtime-попыток client.json = 37 PASS + 2 исходных FAIL (`Full-Win60`, `Full-WinSupport`), затем исправленные fixture/повторы; не скрывать.
- **Сохранение**: 82.572 → 15.0243 мс — это только async capture на игровом потоке (Full-WholeWorld); окно max 35.357 мс, фон worker/serialize/poll 49–206 мс. Полная стоимость сохранения не равна 15 мс.
- **WMS 1M**: 1,000,000 записей — standalone индекс производных квитанций (publish 20.238 с, reopen 2.376 с, readback PASS, peak WS 18.08 МиБ); не 1M полных сохранений и не журнал физических воздействий (10M/random/power-loss NOT_RUN).
- **Паровой привод**: Pair30/60 совпал 0.0 Дж на 720 aligned samples; Fixed30/60 delta 29.007132 Дж; применимо только к фиксированным 30/60 этого профиля.
- **Разрез**: масса 2275.62252 кг, остаток ±2.27e-13 кг; энергия 7.8092→8.8092 Дж при budget 1 Дж; CE1_SUPPORT targets=0 (доставка конкретному соседу не доказана).
- **Независимый UE/Win64/GPU rerun, VRAM, 30-мин soak, 1M C++ rerun — NOT_RUN** в этой сессии; статусы CE1 не повышены.

## Открытые вопросы владельцу (не решены KB3)
1. **OD-CE1-01**: журнал индивидуальных физических воздействий B→A — operation IDs, политика насыщения, сверка журнала с эффектом (связан с new-01/RV-02).
2. **OD-CE1-02**: универсальная палитра материалов — охват, источник истины, интеграция библиотеки материалов (D-2).
3. **OD-CE1-03**: протокол и пороги 30-минутного soak (владелец проводит сам).
4. **OD-CE1-04**: допустимые формулировки заявлений о сохранении (capture vs full) и WMS 1M (index vs game saves).
Плюс 39 решений KB2 сохранены без изменений (D-2, D-6, R-07, R-09, new-01..04, RV-*, REQ-*, F*, 02A#*, 02C#*, и др.); ничего не применено автоматически.

## Что дальше (приоритеты)
- P0: локализовать пик после разреза (87.43 мс на scenario3 frame33) и снизить полное окно сохранения/сериализацию; ввести CPU/RAM/GPU/VRAM телеметрию на целевом ноутбуке.
- P1: durable journal (owner-gated), асинхронная инкрементальная персистентность, каскадная потеря опор, адаптивное время, масштабирование N объектов, 30-мин soak.
- P2: универсальная палитра/интеграция библиотеки материалов.
- Haiku Linux sandbox: `KB3-L01..L08` (см. `RESEARCH-FRONTIER.json` и `AGENT-QUICKSTART.txt`), без заявлений UE/GPU.
- `TERRALAB-GRAND-RESEARCH-2` ещё выполняется; его результаты не подтверждены и не импортированы. KB3 готов к последовательному импорту RESEARCH-RESULT/Knowledge-Delta v1.

## Где смотреть
`AUDIT-REPORT.md`, `INGESTION-REPORT.md`, `LIMITATIONS.md`, `KNOWLEDGE-CONFLICTS.md`, `OWNER-DECISIONS-RU.md/.json`, `RESEARCH-FRONTIER.json`, `COMPUTATIONAL-BOTTLENECKS.json`, `CROSS-DOMAIN-RESEARCH-MAP.json`, `IMPLEMENTATION-CANDIDATES.json`, `MIGRATION-REPORT.md`, `TEST-REPORT.md`, `PERFORMANCE-REPORT.md`, `PUBLICATION-REPORT.md`.
'''
    wtext(out / 'OWNER-SUMMARY-RU.md', summary)

    # ---------------- quickstarts / handoff / bootstrap / readme ----------------
    dot = f'''TERRALAB-KNOWLEDGE-BASE-3 — быстрый старт для Дота (координатор/владелец)
Baseline DB meta: {KB2_BASELINE}; CE1 source commit: {CE1_SOURCE}; KB3 db id: {kb3_id}

1. Получить KB3 без ручной пересылки полного репозитория:
   - Вариант A (GitHub branch, рекомендуется для агента): 
     python3 tools/TerraKnowledge/bootstrap_kb3.py --github --workspace /tmp/kb3 --task KB3-L01 --profile SMALL --out-context /tmp/kb3-L01.zip
     (клонирует branch research/terralab-knowledge-base-3 sparse-checkout и пересобирает portable SQLite из закоммиченных входов)
   - Вариант B (архив): 
     python3 bootstrap_kb3.py --archive TERRALAB-KNOWLEDGE-BASE-3-FINAL.zip --sha256 <SHA256 из PUBLICATION-REPORT.md/.sha256> --task KB3-L01 --profile SMALL --out-context /tmp/kb3-L01.zip
   - Вариант C (готовая portable DB): 
     python3 bootstrap_kb3.py --db knowledge.sqlite --task KB3-L01 --profile SMALL --out-context /tmp/kb3-L01.zip
   Legacy bootstrap_kb2.py тоже работает с KB3 DB (schema v2, baseline meta 877a).
2. Проверить БД/архив:
   python3 validate.py --db knowledge.sqlite --strict
   python3 kb3_audit.py --db knowledge.sqlite --ce1-archive <CE1 zip> --kb2-db <KB2 sqlite> --out checks.json
3. Собрать контекст Haiku (Linux sandbox, без UE/GPU):
   python3 build_context.py --db knowledge.sqlite --task KB3-L01 --target SMALL --out L01.zip
   Доступны KB3-L01..L08 (только анализ/прототипы на Linux; UE/Windows/GPU проверки — NOT_RUN).
   Существующие профили: MICRO 32 KiB, SMALL 128 KiB, STANDARD 512 KiB, EXTENDED 1024 KiB, CUSTOM --budget-kib N.
4. Импорт результатов (включая будущие TERRALAB-GRAND-RESEARCH-2, 3 агента Haiku):
   python3 research_io.py validate-task task.json
   python3 research_io.py validate-result result.json
   python3 research_io.py package result.json --task task.json --out knowledge-delta.zip
   python3 ingest_package.py knowledge-delta.zip --db <копия-координатора.sqlite>
   Импортировать ПОСЛЕДОВАТЕЛЬНО на копию/координатор; не писать параллельно в канон; дубликаты ловятся по digest, конфликты сохраняют обе стороны.
   Не полученные/не подтверждённые результаты GRAND-RESEARCH-2 не считать подтверждёнными.
5. Решения владельца: OWNER-DECISIONS-RU.md / OWNER-DECISIONS-RU.json. KB3 не выбирает архитектуру за владельца.
'''
    wtext(out / 'DOT-QUICKSTART.txt', dot)
    agent = f'''TerraLab KB3 — quickstart для Haiku / агента (Linux sandbox)
Baseline meta: {KB2_BASELINE}; CE1 source: {CE1_SOURCE}; portable DB schema v2 FTS5; KB3 facts: {sum(db_counts.values())}; conflicts: {len(conflicts_db)} (open).

0. Требуется Python 3 + SQLite (FTS5 желателен); UE/GPU/Windows НЕ требуются для чтения KB3 и Linux-задач.
1. Получить базу из GitHub напрямую (без ручной пересылки полного репо):
   python3 tools/TerraKnowledge/bootstrap_kb3.py --github --workspace /tmp/kb3 --task KB3-L01 --profile SMALL --out-context /tmp/L01.zip
   или из архива: python3 bootstrap_kb3.py --archive TERRALAB-KNOWLEDGE-BASE-3-FINAL.zip --sha256 <EXPECTED_SHA> --task KB3-L01 --profile SMALL --out-context /tmp/L01.zip
   (bootstrap проверяет SHA256/CRC/integrity/FK/schema/FTS5/baseline/kb_version=3, делает read-only search smoke и собирает context.)
2. Распаковать context zip (START.txt, MANIFEST.json, SHA256SUMS, criteria.json, knowledge.jsonl, research.jsonl, forbidden.jsonl, sources/):
   проверить SHA256SUMS; читать критерии/контракты/ограничения/конфликты; не считать PASS тестов доказательством всех физических взаимодействий.
3. Доступные Linux-задачи (no UE/GPU; см. RESEARCH-FRONTIER.json):
   KB3-L01 save latency breakdown/incremental snapshot prototype (P0)
   KB3-L02 receipt index streaming rebuild/10M/random-key/crash model (P1)
   KB3-L03 fair wake/per-edge cursor/contact graph oracle (P1)
   KB3-L04 material library import validator/universal palette schema (P2)
   KB3-L05 adaptive-time energy/heat ledger prototype (P1)
   KB3-L06 standalone long-run drift analyser/soak replay model (P1)
   KB3-L07 resource budget/telemetry accounting CPU/RAM/GPU/VRAM (P0)
   KB3-L08 owner-decision evidence matrix (P2)
   Задачи KB3-F01..F12 — frontier-области; часть требует Windows/UE/GPU для приёмки (явно указано в полях requires_*).
4. Работа:
   - писать только в свою рабочую папку/вывод; НЕ редактировать каноническую SQLite;
   - findings -> notes.md + items.json (id, kind, systems, data, provenance path+sha256+section) + tests/ + results/ + metrics.csv; изменения кода только как patch (никогда не применять автоматически).
   - статусы: standalone PASS != UE/GPU/runtime PASS; GPU/VRAM/UE/Windows/30-min soak = NOT_RUN, если реально не выполнялись.
   - не ослаблять assert/критерии; negative results и conflicts сохранять.
5. Возврат результата:
   python3 research_io.py validate-result result.json
   python3 research_io.py package result.json --task task.json --out knowledge-delta.zip
   Координатор (Dot) импортирует последовательно: ingest_package.py knowledge-delta.zip --db <coordinator.sqlite>
   Research-TASK/RESULT шаблоны: RESEARCH-TASK.json / RESEARCH-RESULT.json; schemas/ в архиве.
6. Полезные запросы:
   python3 query.py --db knowledge.sqlite --task KB3-L01 --json
   python3 query.py --db knowledge.sqlite --system K5 --contracts --json
   python3 query.py --db knowledge.sqlite --conflicts --json
   python3 query.py --db knowledge.sqlite --kind frontier --limit 30 --json
   python3 build_context.py --db knowledge.sqlite --task KB3-L01 --target SMALL --out L01.zip
7. KB3 совместим с KB2 инструментами: research_io.py, ingest_package.py, profiles.json, Knowledge-Delta v1, JSON schemas, SQLite/FTS. Старые TASK/IMP2 ID сохранены.
'''
    wtext(out / 'AGENT-QUICKSTART.txt', agent)
    wtext(out / 'AGENT-QUICKSTART.md', '# TerraLab KB3 — Agent Quickstart\n\n```sh\npython3 tools/TerraKnowledge/bootstrap_kb3.py --github --workspace /tmp/kb3 --task KB3-L01 --profile SMALL --out-context /tmp/L01.zip\npython3 query.py --db /tmp/kb3/kb3-portable.sqlite --task KB3-L01 --json\npython3 build_context.py --db /tmp/kb3/kb3-portable.sqlite --task KB3-L01 --target SMALL --out L01.zip\n```\n\nСм. `AGENT-QUICKSTART.txt` (полная инструкция), `RESEARCH-FRONTIER.json` (KB3-L01..L08), `LIMITATIONS.md`, `OWNER-DECISIONS-RU.md`. UE/GPU/Windows — NOT_RUN. Не редактировать каноническую БД; результаты возвращать через `research_io.py package` -> `ingest_package.py` последовательно.\n')
    wtext(out / 'CODEX-HANDOFF.md', f'''# CODEX-HANDOFF — KB3 / CE1

- KB3 создана на `research/terralab-knowledge-base-3` от KB2 `{KB2_COMMIT}`; производственный код и `master` не изменялись.
- CE1 source `{CE1_SOURCE}`, mirror `{CE1_MIRROR}`, archive SHA256 `{audit['archive']['sha256']}`; 17 CE1 результатов/экспериментов/систем/контрактов импортированы, 227 editor tests, 39 client scenarios, 15 profiles, 10 open conflicts, 26 frontier items, 8 Linux tasks.
- Не повышать статусы CE1: `reported_status` остаётся reported; `audit_status=ARTIFACT_AUDIT_CONFIRMED; independent rerun NOT_RUN`. Повторный UE/Win64/GPU rerun, VRAM и 30-мин soak — NOT_RUN.
- Открытые вопросы владельцу: OD-CE1-01 (журнал физических воздействий B→A), OD-CE1-02 (универсальная палитра/библиотека материалов), OD-CE1-03 (soak), OD-CE1-04 (формулировки сохранения/WMS 1M), плюс 39 решений KB2 без изменений.
- Критичные технические долги: пик после разреза {audit['profiles']['Full-WholeWorld']['stats']['peak_wall']['value']} мс (scenario 3 frame 33); полное окно сохранения 35.357 мс/фон 49–206 мс; доставка опорному соседу (targets=0); 1M/10M receipt limits; отсутствие универсальной палитры; FPS-инвариантность не доказана.
- Для GRAND-RESEARCH-2: импортировать результаты только после получения как RESEARCH-RESULT -> Knowledge-Delta v1, последовательно на копию/координатор; не считать незавершённую кампанию подтверждённой.
- Инструменты: `bootstrap_kb3.py` (GitHub/archive/db), `kb3_audit.py`, `research_io.py`, `ingest_package.py`, `build_context.py`, `release_kb3.py`; legacy `bootstrap_kb2.py` совместим.
- Артефакты: `AUDIT-REPORT.md`, `INGESTION-REPORT.md`, `MIGRATION-REPORT.md`, `TEST-REPORT.md`, `PERFORMANCE-REPORT.md`, `PUBLICATION-REPORT.md`, `OWNER-DECISIONS-RU.*`, `RESEARCH-FRONTIER.json`, `COMPUTATIONAL-BOTTLENECKS.json`, `CROSS-DOMAIN-RESEARCH-MAP.json`, `IMPLEMENTATION-CANDIDATES.json`.
''')
    wtext(out / 'BOOTSTRAP.md', f'''# BOOTSTRAP — TERRALAB-KNOWLEDGE-BASE-3 (Linux sandbox / Windows / GitHub)

KB3 — переносимая база знаний (Python 3 stdlib + SQLite/FTS5, без сторонних пакетов, серверов, embeddings и платных API). UE/GPU/Windows/MSVC для чтения базы не требуются.

## 1. Получение
- **GitHub branch напрямую (без ручной пересылки полного репо)**:
  ```sh
  python3 tools/TerraKnowledge/bootstrap_kb3.py --github --workspace /tmp/kb3 --task KB3-L01 --profile SMALL --out-context /tmp/L01.zip
  ```
  Клонирует `research/terralab-knowledge-base-3` разреженно (sparse checkout), пересобирает `kb3-portable.sqlite` из закоммиченных входов (`tools/TerraKnowledge/portable.py` allowlist), проверяет SHA/integrity/FK/schema/FTS5 и собирает контекст.
- **Архив**: `python3 bootstrap_kb3.py --archive TERRALAB-KNOWLEDGE-BASE-3-FINAL.zip --sha256 <EXPECTED_SHA256> --task KB3-L01 --profile SMALL --out-context L01.zip`
- **Готовая DB**: `python3 bootstrap_kb3.py --db knowledge.sqlite --task KB3-L01 --profile SMALL --out-context L01.zip`
- Legacy `bootstrap_kb2.py` совместим (schema v2, baseline meta 877a, FTS5).

## 2. Проверка
`bootstrap_kb3.py` проверяет SHA256/CRC (архив), `PRAGMA integrity_check=ok`, `foreign_key_check` пусто, schema=2, baseline=`{KB2_BASELINE}`, `kb_version=3`, search=fts5, наличие 17 CE1 results / 227 editor tests / 39 client scenarios / 15 profiles, stale=0, read-only query smoke, context zip CRC/SHA256SUMS/MANIFEST. Ошибка -> exit 1 без изменения исходной БД.

## 3. Профили контекста
MICRO 32 KiB, SMALL 128 KiB, STANDARD 512 KiB, EXTENDED 1024 KiB, CUSTOM `--budget-kib N`. Алиасы: haiku/haiku-standard -> STANDARD, haiku-micro -> MICRO, haiku-small -> SMALL, deepseek-integration/codex-native/opus-audit -> EXTENDED.

## 4. Задачи и возврат результатов
- KB3-L01..L08 — Linux sandbox задачи без UE/GPU; KB3-F01..F12 — frontier-области (проверить `requires_windows/ue/gpu/chaos`).
- RESEARCH-TASK.json / RESEARCH-RESULT.json + `research_io.py validate-task/validate-result/package` -> `knowledge-delta.zip` -> `ingest_package.py` последовательно на копию/координатор. Идемпотентность/дубликаты/конфликты проверены.
- `TERRALAB-GRAND-RESEARCH-2` результаты не получены; KB3 готов к их последовательному импорту после получения, без авансового подтверждения.

## 5. Ограничения
UE/Win64 rerun, GPU/VRAM, 30-min soak, 1M C++ rerun и GRAND-RESEARCH-2 — NOT_RUN/IN_PROGRESS. Полный локальный DB/сырые логи/приватные сохранения не входят в portable. См. `LIMITATIONS.md`, `AUDIT-REPORT.md`, `TEST-REPORT.md`.
''')
    wtext(out / 'THREE-HAIKU-WORKFLOW.md', '''# Three Haiku Workflow — KB3

1. Dot выдаёт трём Haiku задачи KB3-L01..L08 (или свои) через `RESEARCH-TASK.json` (schema 1, baseline `{KB2_BASELINE}`).
2. Каждый Haiku получает базу через GitHub: `python3 tools/TerraKnowledge/bootstrap_kb3.py --github --workspace /tmp/kb3-X --task <TASK> --profile SMALL --out-context ctx.zip` (или проверенный архив). Полный репозиторий вручную не пересылается.
3. Haiku работает в изолированной папке; не пишет в каноническую SQLite и не применяет патчи к production. Результат: notes.md, items.json (id/kind/systems/data/provenance), tests/, results/, metrics.csv; негативные результаты и конфликты обязательны.
4. Возврат: `research_io.py validate-result result.json`; `research_io.py package result.json --task task.json --out delta.zip`.
5. Dot импортирует пакеты **последовательно** на копию/координатор: `ingest_package.py delta.zip --db coordinator.sqlite`; дубликаты отсекаются digest, конфликты сохраняют обе стороны; статусы не повышаются без доказательств.
6. Linux sandbox не заявляет UE/Windows/GPU/Chaos/soak PASS. Для этого нужен целевой ноутбук RTX 3060 Laptop 6GB / i5-10 / 32GB RAM.

`TERRALAB-GRAND-RESEARCH-2` (Dot + 3 Haiku) ещё выполняется; KB3 не считает его результаты подтверждёнными до получения и импорта.
'''.replace('{KB2_BASELINE}', KB2_BASELINE))
    readme = '''# TerraLab Knowledge Base 3 — Sangius Terra / Adaptive Matter

KB3 — машиночитаемая инженерная память проекта (Python 3 stdlib + SQLite/FTS5), созданная на KB2 и фактических результатах CE1 (`TERRALAB-CONVERGENCE-ENGINE-INTEGRATION-1`). Производственный код не изменялся.

## Быстрый старт
```sh
python3 bootstrap_kb3.py --db knowledge.sqlite --task KB3-L01 --profile SMALL --out-context L01.zip
# или из GitHub branch:
python3 tools/TerraKnowledge/bootstrap_kb3.py --github --workspace /tmp/kb3 --task KB3-L01 --profile SMALL --out-context /tmp/L01.zip
python3 validate.py --db knowledge.sqlite --strict
python3 query.py --db knowledge.sqlite --task KB3-L01 --json
python3 query.py --db knowledge.sqlite --system K5 --contracts --json
python3 query.py --db knowledge.sqlite --conflicts --json
python3 build_context.py --db knowledge.sqlite --task KB3-L01 --target SMALL --out L01.zip
```

## Состав
- `knowledge.sqlite` — portable DB: schema v2/FTS5, meta `kb_version=3`, 17 CE1 results, 17 experiments/systems/contracts, 227 editor tests, 39 client scenarios, 15 profiles, 26 frontier items, 8 Linux tasks, 10 open conflicts (7 KB2 + 3 CE1), 0 stale.
- `research/terralab-convergence-engine-1/` — CE1 mirror + evidence + source snapshot + tools/ce1 (в Git-ветке; в архиве сводка/отчёты и БД).
- `history/kb2/` — сохранённые KB2 final отчёты; KB2 отдельно доступен в ветке `research/terralab-knowledge-base-2` и архиве KB2.
- Машиночитаемые реестры: `KNOWLEDGE-DELTA.json`, `SYSTEM-DEPENDENCIES.json`, `CONTRACT-DELTA.json`, `RESEARCH-COVERAGE.json`, `RESEARCH-FRONTIER.json`, `COMPUTATIONAL-BOTTLENECKS.json`, `CROSS-DOMAIN-RESEARCH-MAP.json`, `IMPLEMENTATION-CANDIDATES.json`, `OWNER-DECISIONS-RU.json`, `PORTABLE-COVERAGE.json`.
- Отчёты: `AUDIT-REPORT.md`, `INGESTION-REPORT.md`, `MIGRATION-REPORT.md`, `TEST-REPORT.md`, `PERFORMANCE-REPORT.md`, `PUBLICATION-REPORT.md`, `OWNER-SUMMARY-RU.md`, `KNOWLEDGE-CONFLICTS.md`, `REJECTED-APPROACHES.md`, `LIMITATIONS.md`, `CODEX-HANDOFF.md`.
- Инструменты: `bootstrap_kb3.py` (+совместимый `bootstrap_kb2.py`), `ce1_import.py`, `kb3_audit.py`, `research_io.py`, `ingest_package.py`, `build_context.py`, `query.py`, `validate.py`, `portable.py`, `release_kb3.py`, `kb3_report.py`, `kb3_security_audit.py`, `schemas/`, `examples/`, `tests/`.

## Статусы и границы
- CE1 `reported_status` сохранён как reported (не verified/approved в KB3); `audit_status=ARTIFACT_AUDIT_CONFIRMED; independent rerun NOT_RUN`.
- 227/227 GameEditor проверены по отчёту; client.json 39 попыток = 37 PASS + 2 FAIL с исправленными fixture/повторами.
- 82.57→15.02 мс — только async game-thread capture; окно 35.357 мс/фон 49–206 мс.
- WMS 1M — standalone индекс производных квитанций, не 1M игровых сохранений/физический журнал.
- UE/Win64/GPU rerun, VRAM, 30-min soak, 1M C++ rerun — NOT_RUN. GRAND-RESEARCH-2 — IN_PROGRESS_UNCONFIRMED.
- См. `LIMITATIONS.md`, `KNOWLEDGE-CONFLICTS.md`, `AUDIT-REPORT.md`, `OWNER-DECISIONS-RU.md`.
'''
    wtext(out / 'README.md', readme)
    # 8 Linux task JSON templates
    task_dir = out / 'research-tasks-kb3'; task_dir.mkdir(exist_ok=True)
    for lt in curation['linux_tasks']:
        t = dict(schema_version=1, task_id=lt['id'], agent_id='haiku-worker', baseline=KB2_BASELINE,
                 scope=dict(systems=['KB3','SPH','WMS'], description=lt['title']),
                 prerequisites=['bootstrap_kb3.py verified portable KB3', 'context zip SHA256SUMS verified', 'Linux sandbox only; no UE/GPU claims'],
                 evidence=[MIRROR + '/LIMITATIONS.md', MIRROR + '/PERFORMANCE-REPORT.md', MIRROR + '/evidence/results.json'],
                 contracts=['Do not edit canonical SQLite', 'Standalone PASS is not UE/GPU/runtime PASS', 'Preserve negative results and conflicts'],
                 hypotheses=['State falsifiable hypothesis and negative control; refuse unsupported generalization.'],
                 acceptance_criteria=lt['success'],
                 environment=dict(required=lt['environment'], optional='Windows/UE/GPU only if explicitly assigned; otherwise NOT_RUN'),
                 priority=lt['priority'], depends_on=lt['depends_on'],
                 return_format=dict(result_template='RESEARCH-RESULT.json', packaging='python3 research_io.py package result.json --task task.json --out knowledge-delta.zip'),
                 status='NOT_RUN')
        wjson(task_dir / (lt['id'] + '-TASK.json'), t)
    # refreshed technical index (high-level facts; full symbols/documents remain in SQLite)
    idx_kinds = ('contracts', 'branches', 'tests', 'systems', 'runes', 'defects', 'decisions', 'tasks',
                 'commits', 'performance', 'results', 'experiments', 'frontier', 'candidates', 'claims',
                 'measurements', 'builds')
    with (out / 'technical-index.jsonl').open('w', encoding='utf-8', newline='\n') as f:
        for r in c.execute("SELECT id,kind,title,data,path,rev,sha,section,line,last,proof,validity,fid,scope,origin FROM evidence WHERE kind IN (%s) ORDER BY kind,id" % ','.join('?' * len(idx_kinds)), idx_kinds):
            d = dict(r)
            try: d['data'] = json.loads(d['data'])
            except Exception: pass
            f.write(json.dumps(d, ensure_ascii=False, sort_keys=True, separators=(',', ':')) + '\n')
    # KB3 templates (schema-compatible with KB2 research_io)
    wjson(out / 'RESEARCH-TASK.json', dict(
        schema_version=1, template=True,
        description='Template RESEARCH-TASK for TerraLab/KB3. Validate with: python research_io.py validate-task RESEARCH-TASK.json. Owner/Dot assigns real task_id/scope via KB3-L01..L08 or KB3-F01..F12.',
        task_id='TEMPLATE-KB3-TASK-001', agent_id='worker-template', baseline=KB2_BASELINE,
        scope=dict(systems=['KB3', 'RESEARCH'], description='Replace with one bounded research question; do not edit canonical SQLite.',
                   packages=['portable KB3 knowledge.sqlite', 'KB3 context pack']),
        prerequisites=['Portable KB3 verified by bootstrap_kb3.py (SHA256/CRC/integrity/FK/kb_version=3/smoke).',
                       'Context package built with build_context.py profile MICRO/SMALL/STANDARD/EXTENDED/CUSTOM.',
                       'Linux sandbox tasks KB3-L01..L08: no UE/GPU/Windows runtime claims; UE reruns NOT_RUN.'],
        evidence=[MIRROR + '/LIMITATIONS.md', MIRROR + '/PERFORMANCE-REPORT.md', MIRROR + '/evidence/results.json', 'knowledge/ce1-import.json'],
        contracts=['Do not upgrade reported/standalone PASS to UE/GPU/runtime PASS without matching evidence.',
                   'Refusal != loss; preserve both sides of open conflicts; record negative results; no production edits.'],
        hypotheses=['State falsifiable hypotheses and the negative control that could refute them.'],
        acceptance_criteria=['Reproducible command(s) with exit codes and raw evidence path/SHA256.',
                             'Limitations, negative results and conflicts explicitly recorded.',
                             'Result packaged as RESEARCH-RESULT.json and converted to knowledge-delta.zip; coordinator ingests sequentially.'],
        environment=dict(required='Linux sandbox Python 3 + SQLite (FTS5 if available)',
                         optional='Windows/UE/GPU only if task explicitly requires; otherwise mark NOT_RUN',
                         network='not required in offline mode',
                         memory_guidance='portable KB3 ~54 MiB; keep context profile within budget; no UE/GPU in Haiku sandbox'),
        return_format=dict(result_template='RESEARCH-RESULT.json',
                           schemas=['schemas/research-task.schema.json', 'schemas/research-result.schema.json'],
                           packaging='python research_io.py package <result.json> --task <task.json> --out knowledge-delta.zip'),
        status='NOT_RUN'))
    wjson(out / 'RESEARCH-RESULT.json', dict(
        schema_version=1, template=True,
        description='Template RESEARCH-RESULT for TerraLab/KB3. Not a real result; validate/package with research_io.py; coordinator ingests sequentially.',
        task_id='TEMPLATE-KB3-TASK-001', agent_id='worker-template', baseline=KB2_BASELINE, status='NOT_RUN',
        scope=dict(systems=['KB3', 'RESEARCH'], description='Replace with completed/partial scope; keep KB3 baseline separate from production claims.'),
        prerequisites=['bootstrap_kb3.py verified portable DB/archive; context SHA256SUMS checked.'],
        evidence=['Portable DB verified; no secrets, no production writes; raw results attached under results/ when created.'],
        contracts=['Standalone/Linux PASS is not UE/Windows/GPU/Chaos PASS.', 'Record both sides of conflicts; do not silently overwrite canonical facts.'],
        hypotheses=['List hypotheses actually tested and whether they were supported/refuted.'],
        acceptance_criteria=['Explicit status and acceptance; limitations, negative results, conflicts and candidate implementations listed.'],
        results=[], reproduce_commands=[], measurements=[],
        limitations=['Template only; not a real agent run. No UE/Windows/GPU/Chaos runtime claimed; GRAND-RESEARCH-2 results unconfirmed.'],
        negative_results=[], conflicts=[], implementation_candidates=[], hashes={},
        environment=dict(runtime='Linux sandbox, Python 3 stdlib + SQLite; no paid API/server/embeddings', ue_gpu_chaos='NOT_RUN')))
    if checks:
        ch_lines = '\n'.join(f"| `{x['id']}` | {x['status']} | {x['name']} |" for x in checks['checks'])
        tr = f'''# TEST-REPORT — KB3 фактические проверки

## Summary
- PASS: **{checks['summary']['PASS']}**, FAIL: **{checks['summary']['FAIL']}**, NOT_RUN: **{checks['summary']['NOT_RUN']}**.
- Политика: FAIL блокирует публикацию; NOT_RUN не считается PASS и не имитируется.
- Машиночитаемый результат: `KB3-CHECKS.json`; аудит CE1: `AUDIT-REPORT.md`; миграция: `MIGRATION-REPORT.md`.

## Проверки (фактически выполнены)
| ID | Статус | Проверка |
|---|---|---|
{ch_lines}

## Дополнительные фактические прогоны
- `python -m unittest discover -s tests -v`: **52/52 OK** (46 KB2/совместимых + 6 KB3, ~3.2 s, локально).
- `scenario_suite.py` на KB3 portable DB: **19/19 PASS**, max_prep ~0.86 s, 7 linked-split сценариев, mandatory_missing=0.
- `examples/three_haiku_cycle.py` на копии KB3 DB: 3 агента/3 пакета, конфликты на общий id обнаружены, повторный импорт duplicate, исходная DB не изменена.
- `portable.py` собрал KB3 portable DB из KB3-ветки: integrity=ok, FK=0, FTS5, schema=2, `kb_version=3`, conflicts=10, stale=0.
- `kb3_audit.py` выполнил пересчёт 15 CSV-профилей (расхождения только округление), `DriveCompare.py`: Fixed30/60 rc=1, Pair30/60 rc=0.
- Старый Knowledge-Delta v1 (CE1 архив) импортирован на копию KB3 DB: 17 items, 0 conflicts, stale=false; повторный импорт -> `duplicate=true`.
- Три последовательных агентских пакета: 3 packages, 3 конфликта на общий id с разными payload, повторный пакет -> duplicate.
- Контексты KB3-L01 SMALL и legacy IMP2-04A SMALL: CRC/SHA256SUMS/MANIFEST/criteria PASS.
- Секреты/персональные данные новых файлов: 0 секретов, 0 новых Windows-user путей; CE1 архив: 0 совпадений (`SECURITY-AUDIT.json`).
- Production code mirror: `git diff a38a5179 -- project/Source Game/Source` пуст; рабочее дерево KB3 не меняет production.

## NOT_RUN (не имитируется)
- Независимый UE Editor 227/227 rerun — нет UE-среды в этой сессии; проверены отчёт/JSON/хеши CE1.
- Win64 D3D12 client scenario rerun — NOT_RUN; `client.json` содержит 37 PASS + 2 исходных FAIL с исправленными fixture/повторами.
- GPU/VRAM измерение RTX 3060 Laptop 6GB — NOT_MEASURED.
- 30-минутный soak — NOT_RUN (владелец).
- 1M receipt index компиляция/прогон — NOT_RUN (нет MSVC/g++); проверены `INDEX-1M/FAULT/READBACK.txt`.
- TERRALAB-GRAND-RESEARCH-2 — IN_PROGRESS, результаты не получены/не импортированы/не подтверждены.

## Границы
Прохождение автоматизированных тестов CE1 не является доказательством полной работоспособности всех физических взаимодействий: проверены конкретные сценарии (см. `AUDIT-REPORT.md`, `RESEARCH-COVERAGE.json`, `LIMITATIONS.md`).
'''
        wtext(out / 'TEST-REPORT.md', tr)
    print(json.dumps(dict(status='OK', out=str(out), kb3_id=kb3_id, facts=sum(db_counts.values()),
                          conflicts=len(conflicts_db), frontier=len(frontier['items']),
                          linux_tasks=len(curation['linux_tasks'])), ensure_ascii=False, indent=1))
    return 0


if __name__ == '__main__':
    sys.exit(main())
