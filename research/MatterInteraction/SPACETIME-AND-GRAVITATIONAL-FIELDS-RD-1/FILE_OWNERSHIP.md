# FILE_OWNERSHIP — SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1

ID: SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1
Ветка: `terralab/spacetime-and-gravitational-fields-rd-1`
Worktree: `C:/Users/Hasee/Desktop/projekt/Game-SpacetimeFieldsRD1`
База: `codex/central-integration-1` @ `7abb51be6d543091abc9835c6a63f0f2b225ccae`
Ancestry к `edf378e7`: подтверждён (`git merge-base --is-ancestor edf378e7 7abb51be` -> 0).

## Правило владения

Все изменения этой сессии находятся ТОЛЬКО в `Game/docs/SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1/`.
Существующие production-файлы, Build.cs, Config, Content, `.uproject`, `tools/` не изменяются.
Компиляция C++/HLSL, UBT/UHT, UE Editor, cook, GPU/RHI и тяжёлые движковые тесты запрещены и не запускались.

## Таблица владения

| Путь внутри пакета | Владелец (агент) | Тип | Можно менять | Примечание |
|---|---|---|---|---|
| FILE_OWNERSHIP.md | DeepSeek RD-1 | doc | да | этот файл |
| SPEC.md, SPEC.json | DeepSeek RD-1 | frozen spec | до запуска экспериментов | после первых результатов только CHANGELOG.md, старые raw сохраняются |
| CHANGELOG.md | DeepSeek RD-1 | doc | да | изменения SPEC/результатов |
| CURRENT_SYSTEM_AUDIT.md | DeepSeek RD-1 | audit | да | GATE A |
| ROOT_CAUSE_MATRIX.json | DeepSeek RD-1 | audit data | да | GATE A |
| SOURCE_MAP.md | DeepSeek RD-1 | audit | да | GATE A/B |
| LICENSE_MATRIX.md, LICENSE_NOTICES.md | DeepSeek RD-1 | audit | да | GATE B |
| MODEL_COMPARISON.md | DeepSeek RD-1 | design | да | GATE C/F |
| GRAVITY_FIELD_CONTRACT.md | DeepSeek RD-1 | contract | да | |
| CLOCK_DOMAIN_CONTRACT.md | DeepSeek RD-1 | contract | да | |
| SPATIAL_TOPOLOGY_CONTRACT.md | DeepSeek RD-1 | contract | да | |
| FICTIONAL_LAWS.md | DeepSeek RD-1 | contract | да | |
| CAUSALITY_AND_BOUNDARIES.md | DeepSeek RD-1 | contract | да | |
| RUNE_FIELD_MAPPING.md | DeepSeek RD-1 | mapping | да | |
| ENERGY_BALANCE.md | DeepSeek RD-1 | contract | да | |
| PERFORMANCE.md | DeepSeek RD-1 | measurement report | да | GATE F, Python CPU only |
| GPU_ARCHITECTURE.md | DeepSeek RD-1 | design only | да | GATE F |
| INTEGRATION_HANDOFF.md | DeepSeek RD-1 | handoff | да | GATE H |
| PORT_MATRIX.json | DeepSeek RD-1 | handoff data | да | GATE G/H |
| OPEN_BLOCKERS.json | DeepSeek RD-1 | status | да | |
| ACCEPTANCE_MATRIX.json | DeepSeek RD-1 | status | да | |
| REPORT.md | DeepSeek RD-1 | report (RU) | да | GATE I |
| manifest.json | DeepSeek RD-1 | manifest | генерируется скриптом | self-exclusion: manifest.json не включён в собственный список |
| src/cpp/SPACETIME_FIELDS_CORE.h, .cpp | DeepSeek RD-1 | source-only C++ | да | НЕ собирался |
| src/cpp/tests/SPACETIME_FIELDS_GOLDEN_TESTS.cpp | DeepSeek RD-1 | source-only test | да | НЕ собирался |
| src/hlsl/FieldSampleTiledCS.hlsl | DeepSeek RD-1 | source-only HLSL | да | НЕ компилировался, GPU_NOT_MEASURED |
| scripts/spacetime_core.py | DeepSeek RD-1 | executable CPU model | да | Python 3.14.7, numpy 2.5.2 |
| scripts/experiments_s01_s05.py, s06_s10.py, s11_s15.py | DeepSeek RD-1 | executable CPU experiments | да | |
| scripts/bench_perf.py | DeepSeek RD-1 | benchmark | да | Python timing only |
| scripts/run_all.py | DeepSeek RD-1 | runner | да | |
| scripts/verify_manifest.py | DeepSeek RD-1 | verifier | да | |
| tests/test_core.py | DeepSeek RD-1 | unittest | да | |
| raw/*.json | DeepSeek RD-1 | raw evidence | append-only после запуска | не редактировать вручную после фиксации |

## Внешние (read-only) зоны

Production-код в `Game/Source/Game/**` только читался (grep/sed). Сторонние источники
(GATE B) не копировались: реализация в `scripts/` и `src/cpp/` написана независимо по
опубликованной математике; коды лицензий зафиксированы в LICENSE_MATRIX.md.

## Запреты сессии

- Нет merge/push, нет активации runtime.
- Нет компиляции C++/HLSL, UBT/UHT, UE Editor, cook, GPU/RHI, тяжёлых движковых тестов.
- Чужие worktree не изменяются; чтение контекстных веток только через `git show`/`ls-tree`/файловое чтение.
