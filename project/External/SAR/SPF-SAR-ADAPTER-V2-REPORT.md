# SPF-SAR-ADAPTER-V2-REPORT — SAR-ADAPTER-V2-MIGRATION-1

Статус гейта (локальная проверка исполнителя): **`SAR_ADAPTER_V2_VERIFIED`** (contract-only, самопроверка; НЕ независимая приёмка).
Флаги: `SAR_V2_SCHEMA_VALIDATED=true` (локально), **`SAR_SCHEMA_MATCH=false` — не заявляется**, `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`.

## 1. Preflight и границы

- Ожидаемый базовый SAR commit `bbed321a4012885e7138f7a50497f9ff4a917856` является линейным предком фактического pre-gate HEAD `f822eda663edc728846c8dfdcb0d162921fb3ad4` (`SAR-UE-SHADOW-RHI-1`). Reset/checkout/stash не выполнялись; изменения продолжены поверх фактического HEAD.
- Pinned SPF commit `68edae4ad49508b4877595a1544a983bade03a01` разрешён однозначно; все канонические артефакты читались через read-only `git show` в pinned git objects, не из mutable рабочего дерева SPF. В SPF рабочее дерево имело внешние параллельные изменения — SAR их не использовал и ничего в SPF не писал.
- Game наблюдался read-only (`game_read_only_observation.status=OBSERVED_READ_ONLY`, HEAD `9058f15d63cf09731f010c7a13bc63494ad06069`, 65 внешних dirty entries); SAR в Game ничего не писал.
- Baseline до изменений: `Core/bin/sar_tests.exe` — 20/20 PASS exit 0; `python -m unittest discover -s Tests -v` — 28/28 OK exit 0.
- SHA-256 pinned SAR baseline из migration packet проверены через `git show bbed321a:<path>`: 10/10 совпали. Мигрированные файлы закономерно отличаются после гейта.

## 2. Что мигрировано

- `Data/SPFContract/` — vendored canonical snapshot (34 entry, `PROVENANCE-MANIFEST.json`, SHA-256; immutable `legacy-v1/`; `requirements-jsonschema.txt`). Каноническая schema v2: SHA-256 `3de6de13580f74fac2fe01988f0939669bb377032f975aa0e69560fe22e19563`, SPF-SAR-2.0, Draft 2020-12. `Tools/vendor_spf_v2_contract.py` воспроизводимо вендорит из pinned git objects.
- C++17 Core (stdlib only): `Core/include/sar/JsonValue.h` (минимальный JSON parser/serializer), `Core/include/sar/SpfContractV2.h`, `Core/src/SpfContractV2.cpp` (реальная транзакционная state machine/ledger SAR), CLI `sar-core spf-v2-session` (canonical JSON-lines boundary), C++ тесты `TestSpfContractV2Adapter`.
- Python boundary: `Core/python/sar/spf_contract_v2.py` — явная version negotiation (REJECT_EXPLICIT, без silent downgrade), реальный `jsonschema==4.26.0` Draft 2020-12 validator (MIT; pinned transitive deps), `BridgeSession.wire_apply` (входная schema validation -> C++ adapter -> валидация SAR-generated `DECISION`), canonical encode/decode/roundtrip, behavioral runner.
- CLI: `python CLI/sar.py spf-v2-scenario` и `spf-v2-check`.
- Legacy `SpfContract/SpfContract.cpp/SpfScenario.cpp/scenario-spf` оставлены нетронутыми как **LEGACY_TEST_ONLY** историческая регрессия; v2 boundary их не вызывает, автоматического fallback нет. `scenario-spf-legacy` — явный алиас.
- Документы/реестры: `SPF-UE-INTERFACE.md`, `Data/Knowledge/contracts.json` (`SPF-SAR-CONTRACT-V2`), `known_issues.json`, `THIRD-PARTY-NOTICES/manifest.json` + `README.md`, `EXTERNAL-TECH-REGISTRY.json` (5 MIT Python-зависимостей), `SAR-STATUS.md`, `SAR-NEXT.md`, `CHANGELOG.md`, `Tools/verify_all.py`.
- SPF migration packet и SPF schema/fixtures не изменялись. SPF/Game не изменялись. UE не запускался. Физические формулы/решатели/actuator не изменялись.

## 3. Acceptance

| Критерий | Результат | Evidence |
|---|---|---|
| Provenance snapshot + schema meta-validation | PASS; pinned SPF 68edae4, 34/34 blob hash match; `Draft202012Validator` meta schema PASS; jsonschema 4.26.0 MIT + 4 transitive MIT pinned | `Evidence/spf-adapter-v2.json`, `Evidence/spf-adapter-v2-cross-repo.json` |
| 26 canonical fixtures | PASS 26/26: 10 positive valid; 16 negative rejected с ожидаемыми path/keyword; expected не менялись | `fixture_validation.fixtures` |
| Legacy v1 regression | REPRODUCED 2 ошибки `NOT_MEASURED_UE` at `physical_operations/1/measured_cost/status`, `safe_adaptation_options/0/measured_cost/status`; legacy файлы immutable; mapping `NOT_MEASURED` + `UE_RUNTIME` + null | `legacy_defect_reproduction` |
| 14 behavioral scenarios | PASS 14/14 через реальный C++ adapter/ledger (`sar-core spf-v2-session`), SPF Python state machine не вызывался | `behavioral_state_machine.scenarios` |
| Additional SAR regressions | PASS 6/6: simultaneous pending peak; duplicate IDs changed owner/payload; incompatible units no implicit conversion; estimated savings not credited; SAR DECISION canonical roundtrip; schema-invalid boundary reject before ledger | `additional_regressions.cases` |
| Actual adapter boundary paths | PASS: canonical JSON decoded, schema validated, C++ ledger executed, generated SAR `DECISION` validated/round-tripped; negative fixtures rejected at boundary | `wire_boundary.messages`, `boundary_paths` |
| Full SAR tests | C++ 23/23 PASS exit 0; Python 39/39 OK exit 0 (baseline 20/28; +3 C++ and +11 Python) | `Evidence/core-tests.json`, `Evidence/python-tests.log` |
| Migration coverage | INC-001..INC-012 + 8 actions traced; no unaddressed applicable item; INC-012 = scope rule (global SAR_SCHEMA_MATCH not claimed) | `migration_coverage` |
| Scope isolation | SPF/Game writes = 0; legacy mock isolated; source audit no actuator/physics/UE path; no UE run | `scope_isolation`, `actuator_absence_source_audit` |

## 4. INC и migration actions (кратко; подробно в Evidence)

- INC-001 version negotiation — RESOLVED: explicit SPF-SAR-2.0 negotiation/reject; tests behavioral `unsupported_version_rejected`, `test_unsupported_version_explicit_reject_no_silent_downgrade`.
- INC-002 locality — RESOLVED: structured locality/coordinate/representation checks; behavioral `locality_mismatch_rejected`.
- INC-003 cost vector/units/status — RESOLVED: canonical per-component costVector validation; strict MEMORY/MB no implicit conversion; additional incompatible units test.
- INC-004 measured vs theoretical — RESOLVED: theoretical never credited; measured reconcile once; estimated savings refused no credit.
- INC-005 validity_epoch — RESOLVED: full revision set checked; stale/missing refused; stale ACK rejected.
- INC-006 predicates/preconditions — RESOLVED at contract boundary: canonical structured predicates/preconditions preserved & enforced by schema/protected policy; SAR does not execute physics.
- INC-007 lifecycle/decision enums — RESOLVED: separate `decision_outcome`/`lifecycle_state`; SAR DECISION canonical schema-valid.
- INC-008 typed ACK/RECONCILE/CANCEL/EXPIRE — RESOLVED: canonical messages accepted/validated; idempotency/late/owner/mandatory behavior verified.
- INC-009 protected support shape — RESOLVED: mandatory-first, never rotated/cancelled/released; over-cap refusal all required unsatisfied, zero optional.
- INC-010 capacity shrink — RESOLVED: canonical notice, explicit overcommitted UNRESOLVED, no forced deallocation, new allocations refused.
- INC-011 legacy v1 fixture defect — RESOLVED_BY_V2_AUTHORITY: defect reproduced immutable; v2 semantic mapping applied.
- INC-012 SAR_SCHEMA_MATCH not claimed — RESOLVED_AS_SCOPE_RULE: local flag true only; global false; independent audit handoff.
- 8 migration actions — все закрыты доказательствами; action 8 явно `RESOLVED_LOCAL_ONLY_NO_RUNTIME_BRIDGE`.

## 5. Ловушки и честные ограничения

- Неверный unit `GB` в memory vector отклоняется явно (`INVALID_COST_VALUE ... no implicit conversion`), а не трактуется как MB.
- Смешанные/оценочные measured_savings отклоняются без кредита и без освобождения резерва.
- Schema-invalid fixture отклоняется wire boundary до любых изменений ledger.
- Legacy v1.0 не «исправлялся»; его дефект воспроизведён реальным валидатором.
- SAR_SCHEMA_MATCH НЕ заявлен; runtime integration отсутствует; actuator не разрешён; независимая проверка ещё впереди.
- Не проверялось/не существует: UE/runtime bridge, production physics/SPH/Chaos, реальный actuator, реальная телеметрия/RHI, thread-safety/atomicity вне детерминированной in-process модели.
- Game наблюдался read-only с внешними dirty entries; это не сертификация чистоты.

## 6. Воспроизведение и handoff

Команды с чистого SAR checkout (vendored snapshot не требует mutable SPF checkout для основных проверок; cross-repo audit требует pinned SPF commit, иначе честно фиксирует NOT_INSPECTED):

```
powershell -ExecutionPolicy Bypass -File Tools/build_core.ps1
python -m unittest discover -s Tests -v
python Tools/audit_spf_adapter_v2_cross_repo.py --write
python Tools/run_spf_adapter_v2_gate.py
```

Ожидаемо: C++ 23/23 PASS; Python 39/39 OK; schema meta PASS; fixtures 26/26 (10+/16−); legacy defect 2; behavioral 14/14; additional 6/6; cross-repo PASS; gate status `SAR_ADAPTER_V2_VERIFIED` с `SAR_SCHEMA_MATCH=false`, `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`.

Следующий bounded gate: **независимая межрепозиторная проверка/приёмка** артефактов этого гейта другим исполнителем/сессией. Runtime bridge, UE-интеграция, actuator и performance tuning — только отдельные owner-approved гейты после этого.
