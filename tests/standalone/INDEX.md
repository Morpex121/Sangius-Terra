# INDEX — тесты зеркала

Полный машинный реестр: `manifests/TESTS.json`.

## CPU python (74 файла) — запускаются в облаке

- Раннер: `python tests/standalone/run_standalone.py [--only <substr>] [--list]`.
- Каждый тест запускается из своего каталога (`python -B`), логи и exit-коды —
  `tests/standalone/results/`.
- Основные группы:
  - `research/<Cat>/<PKG>/tests/test_package.py` — пакетные self-test'ы
    (sparse/time/optimization и др.);
  - `research/*/…/selftest*.py`, `test_*.py` — численные эталоны и оракулы;
  - `project/External/SPF/**/test_*.py` — тесты фреймворка SPF;
  - `project/External/SAR/**/test_*.py` — тесты SAR.
- Known-red: три REST-сбоя воды — UE-уровень; CPU-модели могут объявлять свои
  ожидаемые красные в задаче. PASS без evidence не присваивать.

## CPU C++ standalone (clang++/g++ -std=c++17)

- `tests/standalone/central-harness/` — харнесы центральной интеграции:
  `CMakeLists.txt`, `audit.cpp`, `branches.cpp`, `CatalogBridge.cpp`,
  `runtime2/` (CMake), `sms/check.cpp`. Эталонные флаги проекта:
  `-O2 -ffp-contract=off -fno-fast-math`.
- Reference-реализации research-пакетов (C++): см. `tests/reference/README.md`.

## UE_REQUIRED (170 файлов) — в облаке НЕ запускать

- `project/Source/Game/**/*Tests.cpp` — UE automation (GameEditor).
- Локальный запуск: `tools/ue-reference/ue/build_ue.ps1 -Tests "Имя+Имя"`
  (только интегратор, UE 5.8.4). Cast-семья — через `_run_tests_game.ps1` (-game).
- Имена тестов нужны в HANDOFF для интегратора.

## GPU_REQUIRED (6 HLSL)

- `research/Optimization/AM-D3D12-PHYSICS-COMPUTE-RD-1/**` — прототип GPU,
  не подтверждён; только статический анализ в облаке.

## Эталонные численные реализации

- `tests/numerical/README.md`, `tests/reference/README.md`,
  `tests/contracts/README.md` — индексы по категориям.

## Известные ограничения CPU-прогона (честный baseline)

- SPF-тесты требуют скомпилированного ядра `Core/bin/spf-core` (в зеркале
  бинарников нет). Сборка: Windows `Tools/build_core.ps1` (CMake+VS),
  Linux/macOS `cmake -S Core -B Core/build && cmake --build Core/build`
  (исходники Core включены). Раннер классифицирует отсутствие ядра как
  BLOCKED_NATIVE_CORE.
- `test_client_config.test_real_opencode_evidence_is_honest` ожидает
  `Evidence/opencode-onboarding-session.jsonl` — транскрипт реальной
  агент-сессии НЕ публикуется (приватность/объём). Ожидаемый FAIL.
- `test_spf_ue_runtime_validation_runtime` ожидает evidence UE-прогона
  (UE_REQUIRED). Ожидаемый FAIL/BLOCKED в облаке.
- Часть SPF parity-тестов сверяется с evidence, снятым на конкретной сборке
  ядра; при пересборке из исходников f57118ec возможны расхождения —
  фиксировать в REPORT, не подгонять assert.
- Research self-test'ы (`tests/test_package.py`) запускать из корня пакета
  (раннер делает это автоматически, PYTHONPATH=корень пакета); они сверяют
  sha256 evidence-файлов (evidence ≤1 МБ включён; крупные трейсы исключены).
- Байтовые хеши манифестов воспроизведены из raw git-блобов + пер-файловая
  CRLF-нормализация по хешу манифеста (508 совпадений, 64 конверсии).
  Ожидаемые остаточные FAIL: `tools/common.hpp` (смешанные окончания,
  documented в CENTRAL-FINAL), `raw/source_audit_evidence.txt`, exe-записи
  манифестов (бинарники не публикуются), проверка «production Game/Source
  unchanged vs base» (требует исходный worktree/историю, в зеркале layout иной).
- BLOCKED_GIT_ANCESTRY: evidence-тесты SPF/SAR сверяют `merge-base
  --is-ancestor` с оригинальными коммитами — лёгкое зеркало не наследует
  историю SPF/SAR. Проверять против оригинального репозитория или записанных
  evidence; в облаке это ожидаемый BLOCKED, не дефект зеркала.
