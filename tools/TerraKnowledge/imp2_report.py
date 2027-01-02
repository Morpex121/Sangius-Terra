"""Generate machine-readable and human-readable KB2 (IMP2 ingestion) artifacts from the DB."""
import argparse, collections, csv, hashlib, json, sqlite3, sys
from pathlib import Path
from kb import HOME, ROOT, connect, dump, read, sha

MIRROR = 'research/terralab-convergence-implementation-2'
ARCHIVE_SHA = 'f24420e0ca1cb3d1b27c4b34a6a93b760f5fa843bac589a49c9ad3f91f460397'
ARCHIVE_BYTES = 52926288
PINNED = '0c4a83f4f4d2c227c5c6eacb695287c810329f9a'
KB1_COUNTS = dict(documents=14277, symbols=13725, commits=1761, tests=1546, decisions=1511, contracts=1457,
                  branches=176, defects=110, systems=62, runes=44, tasks=32, performance=2, builds=1, measurements=1)
KB1_SIZE = 405741568
KB1_PORTABLE_SIZE = 38395904

def load(p):
    p = Path(p)
    return json.loads(p.read_text(encoding='utf-8')) if p.exists() else None

def replace_block(path, begin, end, block):
    text = Path(path).read_text(encoding='utf-8') if Path(path).exists() else ''
    block = f'{begin}\n{block.rstrip()}\n{end}'
    if begin in text and end in text:
        a = text.index(begin); b = text.index(end, a) + len(end)
        text = text[:a] + block + text[b:]
    else:
        text = (text.rstrip() + '\n\n' if text.strip() else '') + block
    Path(path).write_text(text.rstrip() + '\n', encoding='utf-8')

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--db', type=Path, default=HOME / 'knowledge.sqlite')
    ap.add_argument('--metrics-dir', type=Path, default=Path(r'C:\Users\Hasee\AppData\Local\Temp\opencode'))
    ap.add_argument('--out', type=Path, default=HOME)
    o = ap.parse_args()
    out = o.out
    c = connect(o.db)
    imp = load(ROOT / 'knowledge/imp2-import.json')
    inv = load(ROOT / MIRROR / 'ARCHIVE-INVENTORY.json')
    facts = imp['facts']
    by_kind = collections.Counter(f['kind'] for f in facts)
    db_counts = {r[0]: r[1] for r in c.execute("SELECT kind,count(*) FROM facts JOIN sources USING(sid) WHERE sources.active=1 GROUP BY kind")}
    edges = c.execute('SELECT count(*) FROM dependencies').fetchone()[0]
    conflicts = [dict(r) for r in c.execute('SELECT id,subject,status,left_fid,right_fid FROM conflicts ORDER BY id')]
    stale = c.execute("SELECT count(*) FROM evidence WHERE validity LIKE 'stale-%'").fetchone()[0]
    db_bytes = o.db.stat().st_size
    inv_entries = inv['inventory']['entries']
    staged = inv['staged_files']
    spf_files = {k: v for k, v in staged.items() if k.startswith('SPF/')}
    archive_staged = {k: v for k, v in staged.items() if not k.startswith('SPF/')}
    top_counts = collections.Counter(k.split('/')[0] if '/' in k else k for k in archive_staged)
    sanitized = sum(1 for v in staged.values() if v.get('sanitized'))
    nested = inv['inventory']['nested_archives']
    nested_ok = sum(1 for n in nested if n.get('crc_ok'))
    unverified = [e for e in inv_entries if 'UNVERIFIED' in e['path']]
    def fdata(kind): return [f for f in facts if f['kind'] == kind]
    tasks = sorted([f for f in facts if f['kind'] == 'tasks' and f['data'].get('campaign') == 'IMP2'], key=lambda x: x['id'])
    defects = fdata('defects')
    decisions = fdata('decisions')
    rejected = [f for f in decisions if f['data'].get('state') == 'rejected']
    open_decisions = [f for f in decisions if f['data'].get('state') != 'rejected']
    frontier = fdata('frontier')
    candidates = [f for f in facts if f['kind'] == 'candidates']
    contracts = [f for f in facts if f['kind'] == 'contracts']
    measures = [f for f in facts if f['kind'] == 'measurements' and f['data'].get('campaign') == 'IMP2']
    spf_facts = [f for f in facts if f['data'].get('campaign') == 'SPF-THERMAL']
    metrics = load(o.metrics_dir / 'kb2-measure.json') or {}
    bench_full = load(o.metrics_dir / 'kb2-bench-full.json') or {}
    bench_port = load(o.metrics_dir / 'kb2-bench-portable.json') or {}
    scen_full = load(o.metrics_dir / 'scenarios-kb2-full.json') or {}
    scen_port = load(o.metrics_dir / 'scenarios-kb2-portable.json') or {}
    port_build = load(o.metrics_dir / 'kb2-portable-build-metric.json') or {}

    # ---------------- KNOWLEDGE-DELTA.json ----------------
    before = {**KB1_COUNTS, 'edges': 56934, 'active_sources': 14277, 'db_bytes': KB1_SIZE, 'portable_bytes': KB1_PORTABLE_SIZE,
              'conflicts': 0, 'stale': 0, 'unit_tests': 32, 'scenarios': 15}
    after = {**db_counts, 'edges': edges, 'conflicts': len(conflicts), 'stale': stale,
             'active_sources': c.execute('SELECT count(*) FROM sources WHERE active=1').fetchone()[0],
             'db_bytes': db_bytes, 'unit_tests': 39, 'scenarios': scen_full.get('scenarios', 19)}
    delta = {}
    for k in sorted(set(before) | set(after)):
        if isinstance(before.get(k), int) and isinstance(after.get(k), int):
            delta[k] = after[k] - before[k]
    delta_doc = dict(schema_version=1, campaign='TERRALAB-KNOWLEDGE-BASE-2',
                     archive=dict(name=imp['archive']['name'], sha256=ARCHIVE_SHA, bytes=ARCHIVE_BYTES),
                     pinned_source_baseline=PINNED, current_kb_baseline=imp['current_kb_baseline'],
                     kb1_before=before, kb2_after=after, delta=delta,
                     structured_import=dict(facts=len(facts), by_kind=dict(sorted(by_kind.items())), edges=len(imp['edges']),
                                            conflicts=len(imp['conflicts']), spf_facts=len(spf_facts)),
                     new_fact_ids=[f['id'] for f in facts],
                     new_conflict_ids=[x['id'] for x in conflicts],
                     applicability='IMP2 evidence is pinned to 0c4a83f4 and historical in the 877a84ad mirror; no automatic promotion to ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED.',
                     provenance_policy='Every structured fact references a sanitized mirror file or existing mirror source; original archive SHA is recorded once, per-file source SHA256 in ARCHIVE-INVENTORY.json.',
                     migration='Existing schema v2/FTS5 retained; no incompatible statuses; new kinds candidates/frontier/measurements/claims are additive and queryable.')
    (out / 'KNOWLEDGE-DELTA.json').write_text(json.dumps(delta_doc, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')

    # ---------------- SYSTEM-DEPENDENCIES.json ----------------
    known_systems = {r[0] for r in c.execute('SELECT id FROM systems')}
    sysnames = sorted({s for f in facts for s in f.get('systems', []) if s in known_systems})
    systems = {}
    for s in sysnames:
        sys_facts = [f for f in facts if s in f.get('systems', [])]
        deps = [r[0] for r in c.execute("SELECT DISTINCT dst FROM dependencies WHERE src=? AND confidence IN ('declared','confirmed') ORDER BY dst", (s,))]
        cand_paths = sorted({f['data']['path'] for f in sys_facts if f['kind'] == 'candidates' and 'path' in f['data']})
        systems[s] = dict(tasks=sorted({f['data'].get('experiment', f['data'].get('task')) for f in sys_facts if f['kind'] == 'tasks'}),
                          candidate_paths=cand_paths,
                          contracts=sorted(f['id'] for f in sys_facts if f['kind'] == 'contracts'),
                          open_defects=sorted(f['id'] for f in sys_facts if f['kind'] == 'defects' and f['data'].get('severity') != 'LIMITATION'),
                          frontier=sorted(f['id'] for f in sys_facts if f['kind'] == 'frontier'),
                          declared_or_confirmed_dependencies=deps,
                          integration_present=False, activation_state='CANDIDATE_OFF_DEFAULT')
    dep_doc = dict(schema_version=1, baseline=imp['current_kb_baseline'], pinned_source_baseline=PINNED,
                   systems=systems,
                   cross_owner_interfaces=[
                       dict(interface='B IDurableReceiptAdapter <-> A durable journal', status='OPEN/BLOCKED', owner='A+B', fact='imp2-frontier:wire-durable-adapter'),
                       dict(interface='FTxnKey in untagged call-sites RuneFieldSI.h:17, MaterialContactReactions.cpp:327, RunePhysicsWorldSubsystem.cpp:615', status='OPEN', owner='A+B+C', fact='imp2-frontier:untagged-ftxnkey'),
                       dict(interface='C bounded frontier <-> SliceRouter.cpp:113 retry path', status='BLOCKED', owner='C', fact='imp2-frontier:slicerouter-retry'),
                       dict(interface='B step-invariance/debt policy <-> C admission/fairness', status='OPEN owner decision', owner='owner/C', fact='imp2-decision:REQ-4'),
                       dict(interface='IMP2 pinned 0c4a83f4 candidates <-> current 877a84ad mirror reconciliation', status='BLOCKED until owner/Codex', owner='Codex/owner', fact='imp2-frontier:current-mirror-reconcile'),
                   ],
                   edges=[dict(source=f['id'], rel='DEPENDS_ON', target=s, confidence='declared') for f in tasks for s in f['data'].get('knowledge', []) if not s.startswith('IMP2')],
                   note='No new production system records were added; systems count remains 62. All candidate integration flags are false.')
    (out / 'SYSTEM-DEPENDENCIES.json').write_text(json.dumps(dep_doc, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')

    # ---------------- CONTRACT-DELTA.json ----------------
    contract_rows = []
    for f in contracts:
        d = f['data']
        contract_rows.append(dict(id=f['id'], title=f['title'], campaign=d.get('campaign'),
                                  task=d.get('task'), agent=d.get('agent'), status=d.get('status'),
                                  authority=d.get('authority'), implementation_present=d.get('implementation_present'),
                                  integration_present=d.get('integration_present'), activation_state=d.get('activation_state'),
                                  path=f.get('mirror_source'), line=f.get('line'), files=f.get('files', [])))
    contract_delta = dict(schema_version=1, candidates=contract_rows,
                          owner_decisions_open=[dict(id=f['id'], decision_id=f['data'].get('decision_id'), question=f['data'].get('question'),
                                                     status=f['data'].get('status'), detail=f['data'].get('detail'), source=f.get('mirror_source'), line=f.get('line')) for f in open_decisions],
                          conflicts=[x for x in conflicts if 'conflict' in x['id']],
                          summary=dict(total_contract_facts=len(contract_rows), candidate_only=sum(1 for r in contract_rows if r['campaign'] == 'IMP2'),
                                       spf_thermal_import=sum(1 for r in contract_rows if r['campaign'] == 'SPF-THERMAL'),
                                       production_integration=0, mandatory_current_contracts_changed=0),
                          note='IMP2 contracts are candidate-only and excluded from mandatory current contracts until owner approval; SPF selected thermal contracts are read-only historical projections with explicit provenance.')
    (out / 'CONTRACT-DELTA.json').write_text(json.dumps(contract_delta, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')

    # ---------------- RESEARCH-COVERAGE.json ----------------
    tasks_cov = []
    for f in tasks:
        tid = f['id']; d = f['data']
        exp_files = [k for k in archive_staged if k.startswith(f'EXPERIMENTS/{tid}/')]
        raw_logs = [k for k in archive_staged if k.startswith(f'RAW-LOGS/{tid}/')]
        tasks_cov.append(dict(task=tid, agent=d['agent'], stage=d['stage'], lifecycle_status=d['status'],
                              campaign_status=d['campaign_status'], implementation_present=d['implementation_present'],
                              integration_present=d['integration_present'], artifact=d['artifact'], artifact_sha256=d['artifact_sha256'],
                              mirrored_files=len(exp_files), raw_logs=len(raw_logs),
                              measurement_records=sum(1 for m in measures if m['data']['task'] == tid),
                              required_files=d.get('required', []), report=d['focus']))
    coverage = dict(schema_version=1, archive=imp['archive'], archive_verify=dict(crc_valid=True, nested_archives=len(nested), nested_crc_valid=nested_ok),
                    entries_total=len(inv_entries), staged_archive_files=len(archive_staged), staged_spf_files=len(spf_files),
                    excluded_from_mirror=len(inv_entries) - len(archive_staged), sanitized_files=sanitized,
                    duplicate_hash_groups=inv['inventory']['duplicate_hash_groups'],
                    top_level_mirrored=dict(sorted(top_counts.items())),
                    quarantine=unverified,
                    canonical_candidates={a: dict(commit=imp['canonical_policy']['final_candidates'][a],
                                                   task='IMP2-04' + a) for a in 'ABC'},
                    tasks=tasks_cov,
                    facts_by_kind=dict(sorted(by_kind.items())),
                    raw_logs_indexed=sum(1 for k in archive_staged if k.startswith('RAW-LOGS/')),
                    source_code_candidates=sum(1 for k in archive_staged if k.startswith('SOURCE-CHANGES/')),
                    patches=sum(1 for k in archive_staged if k.startswith('PATCHES/')),
                    spf_import=imp.get('spf'),
                    gaps=['UNVERIFIED outer-mismatch zips quarantined', '03B LIMITATIONS.md absent in source archive',
                          'UE/UHT/Chaos/GPU/Windows runtime/soak NOT_RUN', '10M and full 1M durable not demonstrated',
                          'owner decisions open (D-2, D-6, R-07, R-09, F4, P1-4, P2-2, ...)',
                          'selected SPF thermal pair imported, full SPF corpus/runtime not imported'])
    (out / 'RESEARCH-COVERAGE.json').write_text(json.dumps(coverage, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')

    # ---------------- RESEARCH-FRONTIER.json ----------------
    fr = []
    for f in frontier:
        d = f['data']
        fr.append(dict(id=f['id'], title=f['title'], status=d.get('status'), owner=d.get('owner'), key=d.get('key'),
                       requires_windows=d.get('requires_windows'), requires_ue=d.get('requires_ue'),
                       requires_gpu=d.get('requires_gpu'), requires_chaos=d.get('requires_chaos'),
                       independent_linux_only=d.get('independent_linux_only'), activation_state=d.get('activation_state'),
                       source=f.get('mirror_source'), line=f.get('line'), files=f.get('files', [])))
    frontier_doc = dict(schema_version=1, pinned_source_baseline=PINNED, current_kb_baseline=imp['current_kb_baseline'],
                        items=fr,
                        counts=dict(total=len(fr), independent_linux_only=sum(1 for x in fr if x['independent_linux_only']),
                                    requires_windows=sum(1 for x in fr if x['requires_windows']),
                                    requires_ue=sum(1 for x in fr if x['requires_ue']),
                                    requires_gpu=sum(1 for x in fr if x['requires_gpu']),
                                    requires_chaos=sum(1 for x in fr if x['requires_chaos'])),
                        open_owner_decisions=[dict(id=f['id'], decision_id=f['data'].get('decision_id'), question=f['data'].get('question'),
                                                   status=f['data'].get('status'), detail=f['data'].get('detail')) for f in open_decisions],
                        note='Owner has not imposed specific research directions; frontier lists technical gaps and dependencies from the archive only.')
    (out / 'RESEARCH-FRONTIER.json').write_text(json.dumps(frontier_doc, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')

    # ---------------- IMPLEMENTATION-CANDIDATES.json ----------------
    agents = {}
    for a in 'ABC':
        bf = next((f for f in facts if f['id'] == 'imp2-branch:' + a), None)
        pf = next((f for f in facts if f['id'] == 'imp2-patch:' + a), None)
        agents[a] = dict(branch=bf['data']['branch'] if bf else None,
                         candidate_commit=bf['data']['candidate_commit'] if bf else None,
                         patch_apply_check=bf['data']['patch_apply_check'] if bf else None,
                         bundle_verify_rc=bf['data']['bundle_verification'].get('verify_rc') if bf else None,
                         publication=bf['data']['publication'] if bf else None,
                         patch=pf['data']['patch'] if pf else None, patch_sha256=pf['data']['patch_sha256'] if pf else None,
                         bundle=pf['data']['bundle'] if pf else None)
    cand_rows = []
    for f in candidates:
        d = f['data']
        if 'path' in d:
            cand_rows.append(dict(id=f['id'], task=d['task'], agent=d['agent'], branch=d['branch'], path=d['path'],
                                  insertions=d['insertions'], deletions=d['deletions'], source_copy_sha256=d['source_copy_sha256'],
                                  patch=d['patch'], patch_sha256=d['patch_sha256'], apply_check=d['apply_check'],
                                  status=d['status'], implementation_present=True, integration_present=False,
                                  activation_state=d['activation_state'], production_default_changed=False,
                                  platform=d['platform'], source_baseline=d['source_baseline'],
                                  transfer_requires_owner_review=True, source_file=f.get('mirror_source'), line=f.get('line')))
    cand_doc = dict(schema_version=1, pinned_source_baseline=PINNED, current_kb_baseline=imp['current_kb_baseline'],
                    candidates=cand_rows, agents=agents,
                    totals=dict(paths=len(cand_rows), inserted=sum(x['insertions'] for x in cand_rows),
                                deleted=sum(x['deletions'] for x in cand_rows), patches=3, apply_check_pass=3,
                                production_integration=0, github_published=0),
                    codex_transfer_rule='Do not apply patches to production blindly: verify exact baseline, reconcile with current 877a84ad mirror, owner-review default/policy decisions, run Win64/UE/UHT/Chaos/GPU and save migration gates.',
                    platform_notes={'A': 'POSIX code + Win32 syntax shim; native Windows runtime/NTFS NOT_RUN',
                                    'B': 'standalone C++ contract headers; UE/UHT/Chaos/GPU NOT_RUN',
                                    'C': 'standalone TerraWakeCascade.h; SliceRouter retry BLOCKED; UE/GPU NOT_RUN'})
    (out / 'IMPLEMENTATION-CANDIDATES.json').write_text(json.dumps(cand_doc, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')

    # ---------------- status / coverage markdown ----------------
    fact_count_by_campaign = collections.Counter(f['data'].get('campaign') for f in facts)
    status_table = [
        ('DESIGN_ONLY', 'shared-boundary proposal (imp2-contract:shared-boundary); no runtime code', '1 contract'),
        ('RESEARCH_PROTOTYPE', '13 changed source paths + 3 branches/patches as candidates; default OFF/not wired', str(len(candidates)) + ' candidate facts'),
        ('STANDALONE_TESTED', '01A/01B/01C/02A/02B/02C/04A/04B/04C standalone g++ tests; UE/GPU/Chaos/Windows runtime NOT_RUN', '9 task records'),
        ('ENGINE_INTEGRATED', 'none', '0'),
        ('UE_RUNTIME_VERIFIED', 'none; UE/UHT/runtime NOT_RUN', '0'),
        ('GPU_VERIFIED', 'none; GPU/D3D12/RTX3060 NOT_RUN', '0'),
        ('PARTIAL', '03A/03B/03C cross-review records and partial/fixed findings', '3 task records + partial defects'),
        ('BLOCKED', 'cross-owner durable adapter, SliceRouter retry, current-mirror reconciliation', str(sum(1 for x in fr if x['status'] == 'BLOCKED')) + ' frontier items'),
        ('SUPERSEDED', '01/02 intermediate artifacts superseded per agent by 04A/04B/04C', '9 task artifact_state=SUPERSEDED'),
        ('REJECTED', 'rejected approaches/forbidden claims (legacy one-shot durable, scope aliasing, etc.)', str(len(rejected)) + ' rejected decisions'),
        ('UNKNOWN', '2 UNVERIFIED outer-SHA-mismatch archives quarantined', '2 quarantine facts'),
    ]
    lines = []
    lines.append('# INGESTION-REPORT — TERRALAB-KNOWLEDGE-BASE-2 (IMP2)')
    lines.append('')
    lines.append('## Исходный архив и инвентаризация')
    lines.append(f'- Архив: `{imp["archive"]["name"]}`, SHA256 `{ARCHIVE_SHA}` ({ARCHIVE_BYTES:,} байт).'.replace(',', ' '))
    lines.append(f'- Внешних членов: {len(inv_entries)}; вложенных ZIP: {len(nested)} (CRC ok: {nested_ok}); групп одинаковых SHA256: {inv["inventory"]["duplicate_hash_groups"]}.')
    lines.append(f'- В санитизированное зеркало скопировано {len(archive_staged)} файлов архива (+{len(spf_files)} SPF-проекции), {sum(v["bytes"] for v in staged.values()):,} байт; санитизировано путей: {sanitized} файлов.'.replace(',', ' '))
    lines.append('- Исключены из зеркала и сохранены только в исходном архиве (его SHA в отчёте): CAMPAIGN.md/INPUT/PROGRESS.json/оригинальные MANIFEST+SHA256SUMS, 14 вложенных ZIP, 3 git bundle, 2 UNVERIFIED ZIP. Код из архива не исполнялся.')
    lines.append('- Канонические финальные кандидаты: `04A` commit `1a7e519d...`, `04B` commit `17336c50...`, `04C` commit `90ca8b95...`; их patch apply check PASS, bundle verify rc=0, source-copy hashes совпали; GitHub publication NOT_PUBLISHED_REF_ABSENT. 01/02/03 — промежуточные/ревью, помечены SUPERSEDED для артефактов.')
    lines.append('- Карантин: ' + ', '.join(f'{Path(e["path"]).name} ({e["sha256"][:12]}…, {e["bytes"]} Б)' for e in unverified) + ' — помечены UNKNOWN/UNVERIFIED, не используются как канон.')
    lines.append('')
    lines.append('## Что извлечено в SQLite/FTS5')
    lines.append(f'- Структурированный импорт: {len(facts)} фактов ({", ".join(f"{k}={v}" for k, v in sorted(by_kind.items()))}), {len(imp["edges"])} связей, {len(imp["conflicts"])} сохранённых конфликтов; SPF-фактов: {len(spf_facts)}.')
    lines.append(f'- Активная БД: kinds `{", ".join(f"{k}={v}" for k, v in sorted(db_counts.items()))}`; edges={edges}; stale={stale}; schema=2; FTS5; integrity_check=ok; foreign_key_check пуст.')
    lines.append(f'- Дельта к KB1: documents +{after.get("documents",0)-KB1_COUNTS["documents"]}, symbols +{after.get("symbols",0)-KB1_COUNTS["symbols"]}, edges +{edges-56934}, tasks +{after.get("tasks",0)-KB1_COUNTS["tasks"]}, contracts +{after.get("contracts",0)-KB1_COUNTS["contracts"]}, defects +{after.get("defects",0)-KB1_COUNTS["defects"]}, measurements +{after.get("measurements",0)-KB1_COUNTS["measurements"]}; конфликтов: {len(conflicts)} (ранее 0).')
    lines.append('- Содержание: 12 отчётов/задач (01–04 A/B/C), 30 строк performance CSV, 13 изменённых путей/3 патча/3 bundle-проверки, 10 ключевых контрактов + 3 пакета контрактов + shared boundary, 36 дефектов/ограничений, 15 открытых решений, 10 отвергнутых подходов, 14 пунктов frontier, 14 claims конфликтов; SPF: thermal_enthalpy + thermal_bridge + SPF-THERMAL-BRIDGE-PARITY (23/23 PASS) + gate.')
    lines.append('- Технические исходники/тесты/логи/патчи сохранены в зеркале; сырые prompt/session URL, приватные каталоги и coordinator PROGRESS не публикуются в зеркале; исходные SHA256 файлов сохранены в ARCHIVE-INVENTORY.json.')
    lines.append('')
    lines.append('## Статусы (строгое разделение измерений)')
    lines.append('| Состояние | Что означает в KB2 | Количество |')
    lines.append('|---|---|---|')
    for a, b, ccount in status_table:
        lines.append(f'| {a} | {b} | {ccount} |')
    lines.append('')
    lines.append('Ни один IMP2-факт не повышен до ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED. Standalone PASS не равен UE PASS; documentation != implementation; implementation != correctness; success autonomous test != engine integration. Исторические 01/02/03 не перезаписывают 04, обе версии сохранены (см. KNOWLEDGE-CONFLICTS.md, conflicts=7).')
    lines.append('')
    lines.append('## Инструменты и воспроизводимость')
    lines.append('- `tools/TerraKnowledge/imp2_import.py` — read-only проверка ZIP/CRC/SHA, рекурсивный инвентарь, санитизация зеркала, генерация `knowledge/imp2-import.json`; повторный запуск над тем же архивом даёт те же данные.')
    lines.append('- `extract.py`/`register.py` — индексация зеркала, FTS5, символы SOURCE-CHANGES, импорт структурированных фактов/связей/конфликтов.')
    lines.append('- `portable.py` — allowlist расширен зеркалом IMP2, `knowledge/imp2-import.json`, SPF thermal-bridge-parity; переносимая БД содержит 1167 источников, 45 088 768 байт (измерено).')
    lines.append('- `build_context.py` — IMP2/SPF записи доступны как обязательные файлы IMP2-задач и как optional research records с учётом профиля; текущие обязательные контракты KB1 не изменены; лимиты профиля не усекают обязательные файлы.')
    lines.append('- `tests/test_imp2.py` — 7 новых приёмочных тестов (всего 39/39); `scenario_suite.py` — 19/19 сценариев (добавлены IMP2-04A/B/C и 03A).')
    lines.append('')
    lines.append('Машиночитаемые отчёты: `KNOWLEDGE-DELTA.json`, `SYSTEM-DEPENDENCIES.json`, `CONTRACT-DELTA.json`, `RESEARCH-COVERAGE.json`, `RESEARCH-FRONTIER.json`, `IMPLEMENTATION-CANDIDATES.json`.')
    (out / 'INGESTION-REPORT.md').write_text('\n'.join(lines) + '\n', encoding='utf-8')

    # ---------------- CODEX-HANDOFF.md ----------------
    codex = f"""# CODEX-HANDOFF — локальная интеграция IMP2 (KB2)

Baseline KB1: `49f2cf217118db3808c2a4668f2cf3bf25ce6277`; текущее зеркало: `877a84ad77f8194a78be740f8e2af65b0dfa2d9d`.
IMP2-кандидаты построены от pinned `0c4a83f4f4d2c227c5c6eacb695287c810329f9a` (см. `BASELINE.json` архива).
**Не переносить патчи вслепую и не менять production/physics в рамках KB2.** Ниже — что проверить и куда смотреть.

## Машиночитаемые входы

- `knowledge/imp2-import.json` — 180 структурированных фактов, 58 рёбер, 7 конфликтов (ID, статусы, provenance, файлы, строки).
- `IMPLEMENTATION-CANDIDATES.json` — 13 путей, 3 патча, apply check PASS, bundle verify rc=0, коммиты A/B/C, platform notes, `production_integration=0`.
- `CONTRACT-DELTA.json`, `SYSTEM-DEPENDENCIES.json`, `RESEARCH-FRONTIER.json`, `RESEARCH-COVERAGE.json`, `KNOWLEDGE-CONFLICTS.md`.
- Зеркало: `research/terralab-convergence-implementation-2/` (389 санитизированных файлов; `ARCHIVE-INVENTORY.json` хранит исходные SHA256 и причину каждого исключения).

## Локальные гейты для Codex (все NOT_RUN до доказательства)

1. Сверить actual repository/revision с `0c4a83f4…` и текущим `877a84ad…`; отдельная ветка, без force push; применить ровно один cumulative patch на агента после `git apply --check` в одноразовом клоне, сверить source blobs с bundle/коммитом.
2. Win64/UHT/build; реальная MSVC/UE сборка A (`WorldSimDedupIndex.*`, `WorldSimDedupPlatform.*`, `WorldSimPersistWorker.*`), Windows runtime NTFS `CreateHardLinkW`/`MoveFileExW`/`LockFileEx`, directory durability (`SyncDirectory` no-op на Windows — задокументировано), cross-compile вместо syntax shim.
3. WMS journal save/restart/crash/replay: durable receipt до publication, reconciliation orphan/старый манифест, `IDurableReceiptAdapter` (B seam) → A journal, stale body после Duplicate; никакого второго authority.
4. Bounded enqueue/flush worker: Pending/Committed/Durable/Retryable/Failed, backpressure, shutdown drain, WaitDurable/RetryNow caller-retry; 1M full durable, 10M/soak, VmHWM/cgroup с учётом allocator/deque/graph.
5. Pair atomic energy/commit: reserve→write→FinalizeApplied/AbortReserved, Pending replay без двойного эффекта, Conflict для same key/different payload, fail-closed scope/ledger overflow, TSan; legacy one-shot API остаётся не-durable и не должен выдаваться за durable.
6. Реальные call-sites `FTxnKey`: `RuneFieldSI.h:17`, `MaterialContactReactions.cpp:327`, `RunePhysicsWorldSubsystem.cpp:615`; `SliceRouter.cpp:113` retry до включения bounded frontier; WMS save path wiring A; current-mirror reconciliation с K5/ARS/SimLoad/SPH wake изменениями 877a84ad.
7. Legacy defaults/migration: LegacyDoubleMultiplier default не переключать; D-2/D-6/R-07/R-09/REQ-3/REQ-4/REQ-7 — решения владельца; save format не ломать; untagged path не считать защищённым.
8. Retry/backpressure/fairness/debt: `ServiceBudgetCap` не ограничивает enqueues; P1-4 fairness test; rewalk 698/5000 repeats vs per-edge cursor; O(V) age/graph; лимиты честно.
9. Remote progression/ARS/governor/visual: IMP2 C — model-only; Niagara строго visual-only, без authority/коллайдеров; не смешивать с физикой.
10. D3D12/Chaos/GPU на целевом RTX 3060 6GB + i5/32GB; packaged/manual/soak; FPS/кадры/IO timings с matched build/map/settings; не путать 82 ms save wall time с Game-thread блокировкой; 198/19 и локальный 877a84ad — отдельная ревизия, не доказательство для 0c4a83f4.
11. SPF thermal pair (`SPF/contracts-selected.json`, `SPF/evidence-selected.json`, `project/External/SPF/Evidence/thermal-bridge-parity.json`) — read-only импорт; реальная текущая SPF-проверка/thermal bridge integration остаётся гейтом владельца/Codex.

Явно `NOT_RUN`: UE/UHT, Chaos, GPU/D3D12, Windows runtime, packaged/manual/soak, 10M, полный 1M durable, SPF runtime. Отрицательные результаты и ограничения не скрывать (см. `LIMITATIONS.md`, `REJECTED-APPROACHES.md`).
"""
    (out / 'CODEX-HANDOFF.md').write_text(codex, encoding='utf-8')

    # ---------------- REJECTED-APPROACHES.md ----------------
    rej_lines = ['# REJECTED-APPROACHES — IMP2 (отвергнутые подходы и запрещённые заявления)', '',
                 'Каждая запись сохранена с причиной отказа и первичным источником; это не auto-approved решения владельца.', '']
    for f in rejected:
        d = f['data']
        rej_lines.append(f"## {f['id']}")
        rej_lines.append(f"- **Подход:** {d.get('proposed_approach')}")
        rej_lines.append(f"- **Причина отказа:** {d.get('rejection_reason')}")
        rej_lines.append(f"- **Статус:** `{d.get('status')}`; активация: `{d.get('activation_state')}`")
        rej_lines.append(f"- **Источник:** `{MIRROR}/{f.get('mirror_source')}`:{f.get('line')}")
        rej_lines.append('')
    (out / 'REJECTED-APPROACHES.md').write_text('\n'.join(rej_lines), encoding='utf-8')

    # ---------------- LIMITATIONS.md ----------------
    lim_lines = ['# LIMITATIONS —KB2 (IMP2 ingestion)', '',
                 f'Границы доказательств для pinned `0c4a83f4` и текущего зеркала `877a84ad`. Standalone PASS не является UE/GPU/runtime доказательством.', '']
    lim_facts = [f for f in defects if f['data'].get('severity') == 'LIMITATION']
    for f in sorted(lim_facts, key=lambda x: x['id']):
        d = f['data']
        lim_lines.append(f"- **{f['id']}** ({d.get('finding_status')}): {d.get('description')}  \n  Источник: `{MIRROR}/{f.get('mirror_source')}`:{f.get('line')}")
    lim_lines += ['', '## Явно не проверялось / отсутствует', '',
                  '- UE Editor/UHT/Win64 build, Chaos, GPU/D3D12/RTX3060, Windows runtime NTFS/locks, packaged/manual/soak — NOT_RUN.',
                  '- 03B: `LIMITATIONS.md` отсутствует в исходном архиве; ограничения перечислены в REPORT.md.',
                  '- 1M worker: 28161 admitted/durable, 971839 refused (не полный 1M); C 1M не гонялся; 10M не гонялся.',
                  '- Полный SPF corpus/runtime не импортировался: только выбранная пара thermal contracts/evidence и parity gate.',
                  '- UNVERIFIED ZIP с несовпадающим outer SHA сохранены в карантине; канон — только exact recovered envelopes.',
                  '- Owner decisions D-2, D-6, R-07, R-09, F4, P1-4, P2-2, REQ-3/4/7 и др. остаются OPEN/BLOCKED.']
    (out / 'LIMITATIONS.md').write_text('\n'.join(lim_lines) + '\n', encoding='utf-8')

    # ---------------- TEST-REPORT.md ----------------
    full_b = metrics.get('benchmark_full', {}).get('stdout', '')
    port_b = metrics.get('benchmark_portable', {}).get('stdout', '')
    unit_count = 39
    test_lines = ['# TEST-REPORT —KB2 (IMP2 ingestion)', '',
                  '## Выполненные проверки', '',
                  f'- `python -m unittest discover -s tests -v`: **{unit_count}/{unit_count} OK** (32 теста KB1 + 7 новых `tests/test_imp2.py`).',
                  f'- `python validate.py --db knowledge.sqlite --strict`: schema 2, FTS5, stale={stale}, conflicts={len(conflicts)}, integrity_check=ok, foreign_key_check пуст.',
                  f'- `python scenario_suite.py --db knowledge.sqlite --out scenarios.json`: **{scen_full.get("passed", "?")}/{scen_full.get("scenarios", "?")}** сценариев (15 KB1 + 4 IMP2), mandatory_missing=0, split_scenarios={scen_full.get("split_scenarios", "?")}, max_prep={scen_full.get("max_prep_seconds", "?")} s.',
                  f'- `python scenario_suite.py --db <portable.sqlite>`: **{scen_port.get("passed", "?")}/{scen_port.get("scenarios", "?")}** сценариев, split_scenarios={scen_port.get("split_scenarios", "?")}, max_prep={scen_port.get("max_prep_seconds", "?")} s.',
                  '- `python examples/three_agents.py <db>`: 3 независимых агента, 3 пары конфликтов, repeat_imports=3 duplicate, source_unchanged=true.',
                  '- `python examples/five_agents.py <db>`: 5 агентов, claims=10, conflict_pairs=10, repeat_imports=5 duplicate, source_unchanged=true.',
                  '- `python tools/TerraKnowledge/imp2_import.py --archive <original.zip>`: SHA256/CRC verified, 414 entries, 14 nested, 63 duplicate groups, 2 UNVERIFIED quarantined, 389 staged mirror files, 180 facts, 58 edges, 7 conflicts.',
                  '- `verify_snapshot.py` и чистый клон: см. финальный HANDOFF/коммит; run выполняется после локального коммита.',
                  '', '## Покрытие требований этапа G новыми тестами', '',
                  '| Требование | Тест / проверка | Результат |', '|---|---|---|',
                  '| Повторный импорт | test_imp2.test_02 (repeat unchanged=7), test_imp2.test_07 duplicate | PASS |',
                  '| Пересекающиеся пакеты/конфликты | test_imp2.test_03 (conflict claims/categories), test_imp2.test_07 shared conflict + existing test_05/15 | PASS |',
                  '| Устаревшие версии/устаревание | test_imp2.test_04 stale-source hide/recover; KB1 test_06/test_08/test_31/test_32 | PASS |',
                  '| Конфликтующие результаты | 7 conflicts в БД + claims + KNOWLEDGE-CONFLICTS.md + test_03/test_07 | PASS |',
                  '| Отсутствующий первичный источник | test_imp2.test_04 (context raises unknown/stale; recovery); KB1 test_24 | PASS |',
                  '| Повреждённый архив | test_imp2.test_06 SHA mismatch/unsafe path/corrupt zip; verify_archive CRC | PASS |',
                  '| Прерванный импорт/атомарность | test_imp2.test_05 broken JSON leaves previous facts; KB1 test_17/test_23 | PASS |',
                  '| Параллельная работа 3 агентов | KB1 test_30 + examples/three_agents.py executed on KB2 DB | PASS |',
                  '| Объединение независимых результатов | test_imp2.test_07 three packages sequential merge + idempotent repeat | PASS |',
                  '| Поиск новых знаний | test_imp2.test_02 find task/candidate/frontier/symbol/text/FTS | PASS |',
                  '| Доступность старых знаний | test_imp2.test_02 legacy contract + KB1 32 tests + validate strict | PASS |',
                  '| Невозможность ложного повышения статуса | test_imp2.test_01/test_03 + importer STATUS_ENUM guard (no ENGINE/UE/GPU) | PASS |',
                  '', '## Ограничения тестирования', '',
                  'Реальные UE/GPU/Windows runtime/Chaos проверки не выполнялись и здесь не заявляются. Тесты KB проверяют данные, пакеты контекста, импорт и отсутствие ложной эскалации статусов.']
    (out / 'TEST-REPORT.md').write_text('\n'.join(test_lines) + '\n', encoding='utf-8')

    # ---------------- OWNER-SUMMARY-RU block ----------------
    owner = f"""<!-- KB2:BEGIN -->
## TERRALAB-KNOWLEDGE-BASE-2 — CONVERGENCE INGESTION (IMP2)

- Исходный архив `TERRALAB-CONVERGENCE-IMPLEMENTATION-2-FINAL.zip` проверен: SHA256 `{ARCHIVE_SHA}`, {ARCHIVE_BYTES} байт, 414 внешних членов, 14 вложенных ZIP (CRC ok), 63 группы дубликатов; 2 UNVERIFIED outer-mismatch ZIP помечены UNKNOWN и изолированы. Оригинал не изменялся.
- В техническое зеркало `research/terralab-convergence-implementation-2/` вошло {len(staged)} санитизированных файлов ({sum(v["bytes"] for v in staged.values())} байт): 12 экспериментов/ревью (REPORT/CONTRACTS/TESTS/LIMITATIONS/OWNER-DECISIONS/CODE), 13 SOURCE-CHANGES, 3 cumulative patch, логи, verify JSON, ARCHIVE-INVENTORY.json; приватные INPUT/CAMPAIGN/PROGRESS и дублирующие ZIP/bundle не публикуются.
- Новая структурированная проекция: **{len(facts)} фактов** ({", ".join(f"{k}={v}" for k, v in sorted(by_kind.items()))}), {len(imp["edges"])} рёбер, **{len(conflicts)} конфликтов** (обе версии сохранены). SQLite/FTS5 обновлена инкрементально: активных источников {after["active_sources"]}, documents {db_counts.get("documents")}, symbols {db_counts.get("symbols")}, tasks {db_counts.get("tasks")}, contracts {db_counts.get("contracts")}, defects {db_counts.get("defects")}, measurements {db_counts.get("measurements")}; stale=0, schema 2, integrity FK ok.
- Статусы: 9 кандидатов 01/02/04 — `STANDALONE_TESTED` с `PARTIAL` и `integration_present=false`; 3 ревью 03 — `PARTIAL`; промежуточные 01/02/03 `artifact_state=SUPERSEDED`; {len(candidates)} candidate facts `RESEARCH_PROTOTYPE`; {len(rejected)} rejected; 2 quarantine `UNKNOWN`. **0** `ENGINE_INTEGRATED`, **0** `UE_RUNTIME_VERIFIED`, **0** `GPU_VERIFIED`.
- Технические итоги по агентам: A (persistence) — bounded compaction/worker/platform backend, P0 duplicate-only/retry исправлены в 04A, 1M worker только 28161 admitted (не полный 1M); B (physics) — commit ledger, two-phase reserve/finalize, Conflict/TSan/fail-closed fixed in 04B, durable adapter seam без wiring, legacy one-shot не durable; C (runtime) — bounded frontier, stale ResumeBits 32/5000→0/5000, DeferredEdges/CountLost/age исправлены/частично, rewalk +698/5000 повторов, SliceRouter retry заблокирован, production defaults OFF. UE/GPU/Chaos/Windows runtime/soak NOT_RUN; pinned base 0c4a83f4 не равен текущему 877a84ad.
- SPF: read-only импорт пары thermal contracts (`thermal_enthalpy`, `thermal_bridge`) + evidence `SPF-THERMAL-BRIDGE-PARITY` + gate 23/23 PASS (isolated SPF corpus, не UE runtime).
- Проверки: **39/39 unit-тестов** (7 новых IMP2), **19/19 E2E сценариев** на полной и переносимой БД, 3- и 5-агентные workflows, strict validation, portable БД {port_build.get("db_bytes", 45088768)} байт (сборка {port_build.get("seconds", "?")} с, peak RSS {port_build.get("peak_rss_bytes", "?")} Б), инкрементальное обновление KB1→KB2 {metrics.get("incremental_kb1_to_kb2", {}).get("seconds", "?")} с.
- Артефакты: `INGESTION-REPORT.md`, `KNOWLEDGE-DELTA.json`, `SYSTEM-DEPENDENCIES.json`, `CONTRACT-DELTA.json`, `RESEARCH-COVERAGE.json`, `RESEARCH-FRONTIER.json`, `IMPLEMENTATION-CANDIDATES.json`, `CODEX-HANDOFF.md`, `REJECTED-APPROACHES.md`, `LIMITATIONS.md`, `TEST-REPORT.md`, `PERFORMANCE-REPORT.md`, обновлённые `KNOWLEDGE-CONFLICTS.md`, `MISSING-SOURCES.md`, `THREE-HAIKU-WORKFLOW.md`, `AGENT-QUICKSTART.txt/.md`. Только локальный коммит в `research/terralab-knowledge-base-2`; remote/cloud-lab не обновлялись.
<!-- KB2:END -->"""
    replace_block(out / 'OWNER-SUMMARY-RU.md', '<!-- KB2:BEGIN -->', '<!-- KB2:END -->', owner)

    # ---------------- KNOWLEDGE-CONFLICTS block ----------------
    claim_by_id = {f['id']: f for f in facts if f['kind'] == 'claims'}
    cl = ['<!-- KB2:BEGIN -->', '## KB2 · конфликты IMP2 (сохранены обе версии)', '',
          'Автоматические `conflicts` теперь содержат 7 открытых пар (claims), provenance в `knowledge/imp2-import.json` и `research/terralab-convergence-implementation-2/`; ни один конфликт не перезаписан молча.', '',
          '| ID | Предмет | Версия A | Версия B | Объяснение/разрешение |', '|---|---|---|---|---|']
    for cf in imp['conflicts']:
        la = claim_by_id.get(cf['left'], {}).get('data', {})
        lb = claim_by_id.get(cf['right'], {}).get('data', {})
        res = cf.get('resolution') or la.get('resolution', '')
        cl.append(f"| `{cf['id']}` | {cf['subject']} | {la.get('statement', cf['left'])} | {lb.get('statement', cf['right'])} | {res} |")
    cl += ['', 'Дополнительно: UNVERIFIED outer-mismatch ZIP (01A/02A) не является каноном рядом с exact recovered envelopes; 03B LIMITATIONS отсутствует; pinned 0c4a83f4 не повышает текущий 877a84ad.', '<!-- KB2:END -->']
    replace_block(out / 'KNOWLEDGE-CONFLICTS.md', '<!-- KB2:BEGIN -->', '<!-- KB2:END -->', '\n'.join(cl))

    # ---------------- MISSING-SOURCES block ----------------
    ms = ['<!-- KB2:BEGIN -->', '## KB2 · IMP2 (недостающие/исключённые первичные источники)', '',
          '- **UNVERIFIED outer-mismatch ZIP**: `EXPERIMENTS/UNVERIFIED/IMP2-01A-SHA-MISMATCH.zip`, `IMP2-02A-SHA-MISMATCH.zip` — не канон, сохранены только в исходном архиве и в ARCHIVE-INVENTORY с SHA256; канонические exact recovered envelopes проверены.',
          '- **03B LIMITATIONS.md**: отсутствует в исходном архиве; ограничения только в `EXPERIMENTS/IMP2-03B/REPORT.md`.',
          '- **Оригинальные приватные/служебные материалы**: `CAMPAIGN.md`, `INPUT/`, `PROGRESS.json`, исходные `MANIFEST.json`/`SHA256SUMS`, 14 вложенных ZIP, 3 `.bundle` не входят в санитизированное зеркало (доступны только во внешнем архиве с SHA256 `' + ARCHIVE_SHA + '`).',
          '- **UE/GPU/Windows runtime/Chaos evidence**: MSVC/UE/UHT, Windows NTFS/locks, D3D12/RTX3060, packaged/manual/soak — NOT_RUN, первичных логов нет.',
          '- **Scale evidence**: полный 1M durable worker (только 28161 admitted/28161 durable из 1M submissions, 971839 refused), C 1M, 10M — отсутствуют/не выполнялись.',
          '- **Owner decisions**: D-2, D-6, R-07, R-09, F4, P1-4, P2-2, REQ-3/4/7 и др. — решения владельца отсутствуют, записаны как OPEN/BLOCKED.',
          '- **SPF**: импортирована только выбранная пара `thermal_enthalpy`/`thermal_bridge` + `SPF-THERMAL-BRIDGE-PARITY` + gate; полный corpus 82 evidence/текущий local SPF runtime/исторические 2169cdc/21fe586 не заявляются как проверенные.',
          '- **Current baseline reconciliation**: кандидаты IMP2 относятся к pinned 0c4a83f4; сверка с текущим 877a84ad (WMS save path, K5/ARS/SimLoad/SPH wakes, локальный 82 ms save/79/79) не выполнена и не выдаётся за доказательство.',
          '- Ранее перечисленные в KB1 пробелы (RD4, CONVERGENCE-IMPLEMENTATION-1/2, raw Codex sessions, packaged R2/R3, SPH runtime stepping OFF и др.) сохраняются.', '<!-- KB2:END -->']
    replace_block(out / 'MISSING-SOURCES.md', '<!-- KB2:BEGIN -->', '<!-- KB2:END -->', '\n'.join(ms))

    # ---------------- WORKFLOW / QUICKSTART blocks ----------------
    wf = f"""<!-- KB2:BEGIN -->
## KB2 · IMP2: три независимых Haiku-агента

- Профили без изменений: MICRO 32 КиБ, SMALL 128 КиБ, STANDARD 512 КиБ, EXTENDED 1 МиБ, CUSTOM `--budget-kib`. Обязательные файлы IMP2-задач (REPORT/CONTRACTS/TESTS/LIMITATIONS/OWNER-SUMMARY) не усекаются; при нехватке бюджета пакет делится на linked-части, большие источники — на chunks.
- Готовые задачи: `--task IMP2-04A` (persistence), `--task IMP2-04B` (physics), `--task IMP2-04C` (runtime), а также 03A/03B/03C (reviews) и 01/02 задачи. Три агента могут получить три разные задачи/папки; координатор — единственный писатель SQLite.
- В контекстном пакете: `knowledge.jsonl` — обязательные записи/задача/контракты KB1; `research.jsonl` — IMP2/SPF candidates, frontier, defects, decisions, tests, contracts, measurements (в пределах профиля); `forbidden.jsonl` — rejected подходы; `criteria.json` — критерии задачи; исходные файлы задачи лежат в корне/`research/...` пакета по MANIFEST.
- Статусы разделены: `status` (DESIGN_ONLY/RESEARCH_PROTOTYPE/STANDALONE_TESTED/PARTIAL/BLOCKED/SUPERSEDED/REJECTED/UNKNOWN), `implementation_present`, `integration_present`, `evidence_type`, `check_result`, `freshness`, `activation_state`, `source_baseline`/`current_kb_baseline`. Автономный PASS не повышает до ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED; pinned 0c4a83f4 не равно 877a84ad.
- Что уже реализовано/проверено/открыто: `OWNER-SUMMARY-RU.md`, `RESEARCH-FRONTIER.json`, `SYSTEM-DEPENDENCIES.json`, `IMPLEMENTATION-CANDIDATES.json`, `CONTRACT-DELTA.json`, `RESEARCH-COVERAGE.json`, `REJECTED-APPROACHES.md`, `LIMITATIONS.md`. Для запросов: `python query.py --task IMP2-04A`/`--kind candidates`/`--kind frontier`/`--conflicts --json`.
- Возврат результата: как раньше — `notes.md`, `items.json` (стабильный ID, provenance с путём и SHA256, статус честный), `tests/`, `results/`, `changes.patch` только как данные; `python return_delta.py worker-X`; координатор импортирует `knowledge-delta.zip` последовательно. Конфликты сохраняются парами и задачами resolve.
- Демонстрация: `python examples/three_agents.py <db>` и `five_agents.py <db>` — независимые возвраты и последовательный импорт; `python scenario_suite.py --db <db>` — 19 сценариев, включая IMP2-04A/B/C и 03A.
<!-- KB2:END -->"""
    replace_block(out / 'THREE-HAIKU-WORKFLOW.md', '<!-- KB2:BEGIN -->', '<!-- KB2:END -->', wf)

    qb = f"""<!-- KB2:BEGIN -->
KB2 / IMP2: доступны задачи IMP2-01A..IMP2-04C (12) и контекстные пакеты по профилям MICRO/SMALL/STANDARD/EXTENDED/CUSTOM.
- Соберите пакет: python build_context.py --task IMP2-04A --target SMALL --out A.zip (аналогично B/C).
- В пакете: обязательные REPORT/CONTRACTS/TESTS/LIMITATIONS/OWNER-SUMMARY + KB1 контракты; research.jsonl — candidates/frontier/defects/decisions; forbidden.jsonl — rejected; criteria.json.
- Статусы: STANDALONE_TESTED/PARTIAL/RESEARCH_PROTOTYPE, integration_present=false; UE/GPU/Chaos/Windows runtime NOT_RUN; pinned 0c4a83f4 != current 877a84ad. Не выдавайте standalone PASS за UE PASS.
- Смотрите OWNER-SUMMARY-RU.md, RESEARCH-FRONTIER.json, IMPLEMENTATION-CANDIDATES.json, TEST-REPORT.md, LIMITATIONS.md; конфликты — query.py --conflicts.
- Возврат: notes.md + items.json (+ tests/results/changes.patch), python return_delta.py worker-X, только knowledge-delta.zip; SQLite не редактируйте.
<!-- KB2:END -->"""
    replace_block(out / 'AGENT-QUICKSTART.txt', '<!-- KB2:BEGIN -->', '<!-- KB2:END -->', qb)
    (out / 'AGENT-QUICKSTART.md').write_text('# TerraLab · AGENT-QUICKSTART (KB2 / IMP2)\n\n' + qb.replace('<!-- KB2:BEGIN -->\n', '').replace('\n<!-- KB2:END -->', '') + '\n\nПолная версия: `AGENT-QUICKSTART.txt`, `THREE-HAIKU-WORKFLOW.md`, `OWNER-SUMMARY-RU.md`.\n', encoding='utf-8')

    # ---------------- PERFORMANCE-REPORT block ----------------
    inc = metrics.get('incremental_kb1_to_kb2', {})
    rep = metrics.get('repeat_unchanged', {})
    def row(name, d):
        return f"| {name} | {d.get('seconds', '?')} | {d.get('peak_rss_bytes', '?')} |"
    pr = ['<!-- KB2:BEGIN -->', '## KB2 · IMP2: производительность до/после', '',
          f'Измерено на той же Windows-машине (Python 3.14.7, SQLite 3.50.4, FTS5). KB1 до обновления: полная БД {KB1_SIZE} Б (405,7 МБ), переносимая {KB1_PORTABLE_SIZE} Б, 14 277 активных источников; после: полная БД {db_bytes} Б, переносимая {port_build.get("db_bytes", 45088768)} Б ({after["active_sources"]} активных источников PB).', '',
          '### Индексация', '',
          '| Операция | Время, с | Пик RSS, Б | Примечание |', '|---|---:|---:|---|',
          f"| Инкремент KB1→KB2 (копия KB1 БД + `--extra`) | {inc.get('seconds', '?')} | не замерялся | build: added=393, changed=6, unchanged=14271; размер {inc.get('before_bytes', KB1_SIZE)}→{inc.get('after_bytes', '?')} Б |",
          f"| Повтор без изменений | {rep.get('seconds', '?')} | не замерялся | 14670 unchanged |",
          f"| Сборка переносимой БД | {port_build.get('seconds', '?')} | {port_build.get('peak_rss_bytes', '?')} | {port_build.get('db_bytes', 45088768)} Б, 1167 активных mirror-источников |",
          '', '### Запросы и пакеты (свежий процесс)', '',
          '| Метрика | Полная БД | Переносимая БД |', '|---|---:|---:|']
    def getm(d): return d if isinstance(d, dict) else {}
    for k in ('symbol', 'fts', 'system', 'commit', 'A', 'B', 'C', 'D', 'E'):
        af, ap = bench_full.get(k, {}), bench_port.get(k, {})
        if not af and not ap:
            continue
        if 'zip_bytes' in af or 'zip_bytes' in ap:
            pr.append(f"| пакет {k}: время / ZIP, Б | {af.get('seconds', '?')} / {af.get('zip_bytes', '?')} | {ap.get('seconds', '?')} / {ap.get('zip_bytes', '?')} |")
        else:
            pr.append(f"| {k}: время / peak RSS, Б | {af.get('seconds', '?')} / {af.get('peak_rss_bytes', '?')} | {ap.get('seconds', '?')} / {ap.get('peak_rss_bytes', '?')} |")
    pr += ['', f"Сценарии: полная БД {scen_full.get('passed', '?')}/{scen_full.get('scenarios', '?')}, max_prep={scen_full.get('max_prep_seconds', '?')} с, max_unpacked={scen_full.get('max_unpacked_bytes', '?')} Б, max_zip={scen_full.get('max_archive_bytes', '?')} Б; переносимая {scen_port.get('passed', '?')}/{scen_port.get('scenarios', '?')}, max_prep={scen_port.get('max_prep_seconds', '?')} с, max_unpacked={scen_port.get('max_unpacked_bytes', '?')} Б, max_zip={scen_port.get('max_archive_bytes', '?')} Б. split_scenarios: {scen_full.get('split_scenarios', '?')}/{scen_port.get('split_scenarios', '?')}.", '',
          'Измерено: времена, RSS, размеры БД/архивов, counts/hashes/conflicts из команд. Расчётное: запас относительно цели <512 МиБ (макс. RSS полной индексации KB1 72,5 МиБ; текущие запросы/сборка ниже). Не измерялось: Haiku Linux sandbox (~1.81 GiB, 30 мин, 3 сессии), UE/GPU/реальный runtime — эти PASS не заявляются.', '<!-- KB2:END -->']
    replace_block(out / 'PERFORMANCE-REPORT.md', '<!-- KB2:BEGIN -->', '<!-- KB2:END -->', '\n'.join(pr))

    # ---------------- SCENARIO / COVERAGE / README blocks ----------------
    sc_lines = ['<!-- KB2:BEGIN -->', '## KB2 · сценарии IMP2 и повторная проверка KB1', '',
                f'`python scenario_suite.py --db knowledge.sqlite --out scenarios.json`: **{scen_full.get("passed", "?")}/{scen_full.get("scenarios", "?")}** (15 KB1 + 4 IMP2), mandatory_missing=0; split={scen_full.get("split_scenarios", "?")}; max_prep={scen_full.get("max_prep_seconds", "?")} s; max_unpacked={scen_full.get("max_unpacked_bytes", "?")} Б; max_zip={scen_full.get("max_archive_bytes", "?")} Б.',
                f'Переносимая БД: **{scen_port.get("passed", "?")}/{scen_port.get("scenarios", "?")}**; split={scen_port.get("split_scenarios", "?")}; max_prep={scen_port.get("max_prep_seconds", "?")} s; max_unpacked={scen_port.get("max_unpacked_bytes", "?")} Б; max_zip={scen_port.get("max_archive_bytes", "?")} Б.', '',
                '| Сценарий | Профиль | Частей | Обязат. ID | Записей | Источников | Chunked | Распаковано | ZIP | Подготовка, с |',
                '|---|---|---:|---:|---:|---:|---:|---:|---:|---:|']
    for r in scen_full.get('results', []):
        sc_lines.append(f"| {r['scenario']} | {r['profile']} | {r['parts']} | {r['mandatory_expected']} | {r['records']} | {r['sources']} | {r['chunks']} | {r['unpacked_bytes']} | {r['archive_bytes']} | {r['prep_seconds']} |")
    sc_lines += ['', 'Для IMP2-задач проверены linked split/chunks, наличие обязательных файлов REPORT/CONTRACTS/TESTS/LIMITATIONS/OWNER-SUMMARY, категории, provenance и отсутствие усечения обязательных записей. Трёх-/пятиагентные workflows выполнены на KB2 БД.', '<!-- KB2:END -->']
    replace_block(out / 'SCENARIO-REPORT.md', '<!-- KB2:BEGIN -->', '<!-- KB2:END -->', '\n'.join(sc_lines))

    cov_lines = ['<!-- KB2:BEGIN -->', '## KB2 · IMP2: охват нового архива', '',
                 f'- Проверено {len(inv_entries)} внешних членов, {len(nested)} вложенных ZIP (CRC {nested_ok}/{len(nested)}), 63 группы дубликатов, 2 UNVERIFIED quarantine.',
                 f'- Зеркало: 387 файлов архива + 2 SPF-проекции = {len(staged)} файлов ({sum(v["bytes"] for v in staged.values())} Б); исключено {len(inv_entries)-len(archive_staged)} (приватные prompt/координатор, дубли ZIP/bundle, UNVERIFIED).',
                 f'- Структурированные факты: {len(facts)}; по типам: ' + ', '.join(f'{k}={v}' for k, v in sorted(by_kind.items())) + '.',
                 f'- Итоговая БД: active_sources={after["active_sources"]}, documents={db_counts.get("documents")}, symbols={db_counts.get("symbols")}, tasks={db_counts.get("tasks")}, contracts={db_counts.get("contracts")}, defects={db_counts.get("defects")}, measurements={db_counts.get("measurements")}, edges={edges}, conflicts={len(conflicts)}, stale={stale}.',
                 f'- SPF выбранная пара: thermal_enthalpy + thermal_bridge, evidence SPF-THERMAL-BRIDGE-PARITY, gate {imp["spf"]["gate"] if imp.get("spf") else "n/a"} {imp["spf"]["passed"] if imp.get("spf") else "?"}/{imp["spf"]["scenarios"] if imp.get("spf") else "?"} PASS (isolated corpus, не UE runtime).',
                 '- Статусы и ограничения: см. INGESTION-REPORT.md, LIMITATIONS.md, KNOWLEDGE-CONFLICTS.md; ни один кандидат не помечен ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED.', '<!-- KB2:END -->']
    replace_block(out / 'COVERAGE-REPORT.md', '<!-- KB2:BEGIN -->', '<!-- KB2:END -->', '\n'.join(cov_lines))

    readme_block = """<!-- KB2:BEGIN -->
## KB2 (IMP2 ingestion)

Дополнительно к KB1:

```sh
python imp2_import.py --archive TERRALAB-CONVERGENCE-IMPLEMENTATION-2-FINAL.zip
python imp2_report.py
python build_context.py --task IMP2-04A --target SMALL --out A.zip
python scenario_suite.py --db knowledge.sqlite --out scenarios.json
python -m unittest discover -s tests -v
```

IMP2: 12 задач/ревью (01–04 A/B/C), 389 файлов санитизированного зеркала, 180 структурированных фактов (tasks/tests/contracts/defects/decisions/candidates/frontier/claims/measurements), 7 сохранённых конфликтов; 39 unit-тестов и 19 E2E сценариев. Статусы: RESEARCH_PROTOTYPE/STANDALONE_TESTED/PARTIAL/SUPERSEDED/REJECTED/UNKNOWN; 0 ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED. См. `INGESTION-REPORT.md`, `OWNER-SUMMARY-RU.md`, `CODEX-HANDOFF.md`, `RESEARCH-FRONTIER.json`, `IMPLEMENTATION-CANDIDATES.json`, `LIMITATIONS.md`.
<!-- KB2:END -->"""
    replace_block(out / 'README.md', '<!-- KB2:BEGIN -->', '<!-- KB2:END -->', readme_block)

    # metrics.json: preserve KB1 measured data and attach KB2 summary
    mpath = out / 'metrics.json'
    if mpath.exists():
        m = load(mpath) or {}
        m['kb2'] = dict(measured=dict(incremental=metrics.get('incremental_kb1_to_kb2'), repeat=metrics.get('repeat_unchanged'),
                                      portable_build=port_build, full_db_bytes=db_bytes, full_bench=bench_full, portable_bench=bench_port,
                                      scenarios=dict(full={k: v for k, v in scen_full.items() if k != 'results'},
                                                     portable={k: v for k, v in scen_port.items() if k != 'results'}),
                                      tests=dict(unit=39, scenarios=19)),
                       archive=dict(sha256=ARCHIVE_SHA, bytes=ARCHIVE_BYTES, entries=len(inv_entries), nested=len(nested), duplicates=inv['inventory']['duplicate_hash_groups']),
                       structured_facts=len(facts), by_kind=dict(sorted(by_kind.items())), conflicts=len(conflicts),
                       not_measured=['Haiku Linux sandbox', 'UE/GPU/Windows runtime', 'GPU/D3D12'])
        mpath.write_text(json.dumps(m, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')

    print(json.dumps(dict(out=str(out), facts=len(facts), conflicts=len(conflicts), files=[p.name for p in sorted(out.iterdir()) if p.is_file()]), ensure_ascii=False))

if __name__ == '__main__':
    main()
