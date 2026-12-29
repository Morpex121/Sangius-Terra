# INTEGRATION_HANDOFF — STRUCTURAL-MATTER-NATIVE-1

Status: `NATIVE_SOURCE_CANDIDATE_UNVERIFIED` / scope `PARTIAL`; `BUILD=NOT_RUN`,
`TEST_EXECUTION=NOT_RUN`, `RUNTIME=NOT_RUN`, `INDEPENDENT_REVIEW_PENDING`,
`PRODUCTION_ACCEPTANCE=false`. Все изменения только в новых `Game/Source/Game/SMS/*`
и `Game/docs/STRUCTURAL-MATTER-NATIVE-1/*`.

## 1. API и владение

- Namespace `SmsNative`; публичные заголовки: `SmsTypes.h`, `SmsHash.h`, `SmsOracles.h`,
  `SmsSparse.h`, `SmsNodeBeam.h`, `SmsLattice.h`, `SmsFEM.h`, `SmsPeridynamics.h`,
  `SmsThermal.h`, `SmsConnectivity.h`, `SmsFragments.h`, `SmsCriteria.h`.
- Units: строго SI (m, kg, s, N, Pa, J, K) внутри SMS. Конверсия в UE cm/кг/с — только
  на границе через существующий `Physics/PhysicalUnits.h` (`CmPerM`, `ForceToUE` и т.д.);
  в SMS core конверсий и дублирования гравитации нет.
- Ownership: SMS — только локальные кинетические ядра/DTO/fragment candidate. Chaos
  остаётся владельцем rigid contacts/engine stepping; `SliceRouter`/`FractureGC`/
  `RunePhysicsComponent` не изменялись и остаются authoritative. WMS provider нет;
  SPF runtime link нет; AM water/SPF заголовки не изменялись; ARS/SAR только proposal DTO.
- Runtime activation отсутствует: ни один production-вызов, subsystem, command,
  GameMode или cook path не ссылается на `SMS/*`. Только будущие automation-тесты
  (в `WITH_DEV_AUTOMATION_TESTS`) используют код.

## 2. Что делает Codex / шестая задача

1. Первый разрешённый build в worktree/интеграции; ожидается автоматическое включение
   новых `.cpp` в модуль `Game` (Build.cs не менялся; если UBT не увидит папку —
   точечно добавить только при необходимости, не менять defaults).
2. Запустить exact tests (по одному или группами; wildcard запрещён):
   `Game.SMS.Native.E1AffinePatch`, `Game.SMS.Native.E2Cantilever`,
   `Game.SMS.Native.E3FixedNominalGc`, `Game.SMS.Native.E3PostPeakCandidateIsolated`,
   `Game.SMS.Native.E4ImpactFracture`, `Game.SMS.Native.E5FragmentsLifecycle`,
   `Game.SMS.Native.E6Connectivity`, `Game.SMS.Native.E7CostBenchmark`,
   `Game.SMS.Native.High01ManifestEol`, `Game.SMS.Native.High02NominalGf`,
   `Game.SMS.Native.High03CrackBandIntegral`, `Game.SMS.Native.High04VelocityLedger`,
   `Game.SMS.Native.High05StateBasedAffine`, `Game.SMS.Native.High06ThermalOracle`,
   `Game.SMS.Native.High07LatticeOracle`.
   Тесты `EditorContext`; E2/E3 тяжёлые (NOT_MEASURED): при таймауте разделить/увеличить
   таймаут, но НЕ ослаблять критерии и записать факт таймаута.
3. Если появятся compile/link ошибки — править только `Game/Source/Game/SMS/*`;
   чужие символы/заголовки/`using namespace` в файле отсутствуют намеренно.
   Ожидаемые ошибки-риски статического review: включения STL (`<algorithm>`, `<cmath>`,
   `<vector>`), template-выведение, unity-конфликты имён (все имена с префиксом `Sms`/`FSms`,
   без анонимных namespace и file-level `using namespace`).
4. Не включать SMS в production-runtime. Никаких изменений Chaos dispatcher, WMS provider
   registry, SPF math/headers, AM water headers, Config/Content/uproject/Build.cs не
   требуется для этой задачи.
5. Если владелец ратифицирует SMS contract позже: точки подключения — отдельный будущий
   адаптер (не созданный здесь) вокруг `FSmsFragmentRegistry::TryCommitSplit` /
   `FSmsChaosHandoff` (один authoritative handoff, без дублирования body), `FSmsWmsIdentityMapping`
   (proposed key `sms:structural:<id>`, provider absent), `FSmsBoundedWorkToken`
   (bounded observe-only continuation для SAR/ARS, без actuator).

## 3. Lifecycle / order / rollback / migration

- Порядок SMS-кандидата: validate (finite/range/IDs, fail-closed) → stage в draft →
  connectivity/proxy/ledger → atomic commit revision (`FSmsFragmentRegistry`) → один
  `FSmsChaosHandoff` (proposal) → read-only telemetry/visual token (proposal).
- Split transaction: stale `BaseRevision`, duplicate/invalid child, mass mismatch → отказ
  до мутации; `Rollback` возвращает parent и восстанавливает revision только если нет
  более новой ревизии; tombstone/ID не воскрешаются.
- Lifecycle: `static → support_lost → dynamic → sleep` по dwell/hysteresis; ниже
  `WakeImpulse` импульс игнорируется; stale revision/generation отклоняется событиями.
- Rollback интеграции: удалить `Game/Source/Game/SMS/*` и docs пакета; production-файлы
  не менялись, миграция не требуется. Существующий cut/GC/Chaos путь продолжает работать.
- Migration: только shadow/observe сравнение mass/COM/p/L/ledger с committed fragment DTO
  до любого переключения; никакого автоматического переноса существующих тел.

## 4. Известные ограничения / вопросы Codex

- E3 FAIL сохранён (LAT zero-tangent mechanism; FEM V1 limit/snap); post-peak candidate
  изолирован и `BLOCKED/EXPERIMENTAL_UNVERIFIED`, не runtime.
- FULL RD-2 HIGH-04 dynamic 30000-step state-based PD velocity ledger не перенесён;
  перенесены классификация/E0-нормировка и NB impact ledger. Нужно ли отдельное
  кинетическое ядро — решение Codex/владельца.
- WMS structural provider, SPF link, SPH OFF, SMS contract unratified, WGS recipe
  unratified остаются открытыми блокерами; SMS ни их, ни Chaos не подменяет.
- Вопрос Codex: принимать ли `CHANGED_LEDGER` для LAT work-ledger (работа до первого
  разрыва учтена трапецией, residual closes, G_f/A_nominal не меняется) как допустимую
  запись факта, а не parity с сырым RD-1 W_ext=0.
