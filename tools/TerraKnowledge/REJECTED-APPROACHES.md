# REJECTED-APPROACHES — IMP2 (отвергнутые подходы и запрещённые заявления)

Каждая запись сохранена с причиной отказа и первичным источником; это не auto-approved решения владельца.

## imp2-rejected:legacy-oneshot-durable
- **Подход:** Treat legacy one-shot CommitPairAtomic as durable/crash-safe
- **Причина отказа:** Only reserve->finalize path is two-phase; legacy path still can skip effect on replay; do not claim durable idempotency.
- **Статус:** `REJECTED`; активация: `FORBIDDEN_IN_PRODUCTION`
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/LIMITATIONS.md`:5

## imp2-rejected:scope-aliasing
- **Подход:** Alias scope overflow to last scope
- **Причина отказа:** Rejected fail-closed semantics in 04B; EnsureScope returns nullptr no revision bump.
- **Статус:** `REJECTED`; активация: `FORBIDDEN_IN_PRODUCTION`
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/REPORT.md`:3

## imp2-rejected:auto-migrate-without-baseline
- **Подход:** Auto-migrate stored conductivity without original baseline
- **Причина отказа:** Migration requires original baseline; impossible inputs refused; default model unchanged; owner decision D-2 open.
- **Статус:** `REJECTED`; активация: `FORBIDDEN_IN_PRODUCTION`
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02B/CONTRACTS.md`:10

## imp2-rejected:merge-magical-electrical
- **Подход:** Merge magical conductivity into electrical conductivity contract
- **Причина отказа:** R-09 keeps magical contract separate; arithmetic independent.
- **Статус:** `REJECTED`; активация: `FORBIDDEN_IN_PRODUCTION`
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02B/CONTRACTS.md`:33

## imp2-rejected:release-refused-heat
- **Подход:** Release or carry refused reaction heat
- **Причина отказа:** Refused pair leaves state unchanged and does not release/carry heat; ownership open R-07.
- **Статус:** `REJECTED`; активация: `FORBIDDEN_IN_PRODUCTION`
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02B/CONTRACTS.md`:22

## imp2-rejected:claim-true-ram-bound
- **Подход:** Claim true memory bound from payload counters only
- **Причина отказа:** FMemoryReport excludes allocator/deque/graph overhead; whole-memory bound/1M full durable not proven.
- **Статус:** `REJECTED`; активация: `FORBIDDEN_IN_PRODUCTION`
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04C/LIMITATIONS.md`:13

## imp2-rejected:claim-1m-durable
- **Подход:** Claim 1M durable worker run from submission test
- **Причина отказа:** 1M submissions: 28161 admitted/durable, 971839 refused; not full 1M persisted.
- **Статус:** `REJECTED`; активация: `FORBIDDEN_IN_PRODUCTION`
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04A/REPORT.md`:25

## imp2-rejected:claim-rewalk-free
- **Подход:** Claim rewalk fix has zero cost or is production-ready
- **Причина отказа:** Rewalk gives 0/5000 lost bits but +698/5000 repeat enqueues; bound remains default OFF and owner open.
- **Статус:** `REJECTED`; активация: `FORBIDDEN_IN_PRODUCTION`
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04C/LIMITATIONS.md`:5

## imp2-rejected:claim-step-invariance
- **Подход:** Claim step-size invariance for physical commit requests
- **Причина отказа:** Outcome depends on request magnitude; documented limitation/policy open.
- **Статус:** `REJECTED`; активация: `FORBIDDEN_IN_PRODUCTION`
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/REPORT.md`:20

## imp2-rejected:claim-standalone-is-ue
- **Подход:** Promote standalone autonomous PASS to UE/GPU/runtime PASS
- **Причина отказа:** UE/GPU/Chaos/Windows runtime NOT_RUN; standalone PASS is not UE integration evidence.
- **Статус:** `REJECTED`; активация: `FORBIDDEN_IN_PRODUCTION`
- **Источник:** `research/terralab-convergence-implementation-2/OWNER-SUMMARY-RU.md`:24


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
