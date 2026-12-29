# AM-SPH-FINAL-INTEGRATION-FREEZE-1 — итоговый freeze отчёт (RU)

**Вердикт: `AM_SPH_FROZEN_FOR_CENTRAL_INTEGRATION_WITH_OPEN_BLOCKERS`.**

Кандидат `37700454` заморожен как независимо проверенная offline/reference основа для будущего
UE-port. Это **не production acceptance**: production SPH stepping **OFF**, automatic actuator
**OFF**, UE-port/heavy runs/merge/push и новые production edits в этом гейте **не выполнялись** и
не разрешены. После финального docs-only коммита работа остановлена до центральной интеграции.

## Зафиксированные SHA

| Артефакт | SHA |
|---|---|
| База (main `master` внутри ветки кандидата) | `edf378e7f6949f5e3a51b5ea863ffaf34461367d` |
| Утверждённый offline/reference кандидат | `377004545ea54cff1089f810b3b72f3162b5c713` |
| Candidate evidence/docs commit | `309547a2caaa01a210ac3a8f41757da8e7ddf495` |
| Immutable SPEC (`SPEC.json`, введён в `77879ebc`) | `975058c6bf45386e31ac59c577ba26de32186c2aae41f1aa732afb68b7afcf6a` |
| Freeze docs-only commit | HEAD поверх `309547a2` (точный SHA — в handoff сообщении; коммит не может содержать собственный хеш) |

Worktree: `C:/Users/Hasee/Desktop/projekt/Game-AM-SPH-CANDIDATE`, ветка
`terralab/am-sph-physical-candidate-1`. Freeze-артефакты — только в
`Game/docs/AM-SPH-FINAL-INTEGRATION-FREEZE-1/`; production `Game/Source` не изменялся; чужие
worktree не тронуты.

## Применённые решения владельца

1. Кандидат `37700454` принят как offline/reference основа (не production acceptance).
2. Утверждён scope C1/C2 uniform-patch + local CFL; mixed-resolution interactions остаются
   unsupported (атомарный отказ `MIXED_RESOLUTION_UNSUPPORTED`).
3. OPT-R2 (физическая диссипация + thermal ledger) — направление отдельного будущего гейта;
   реализация сейчас не начиналась.
4. Merge/split Uc jump — разрешён диагностический report с `compensation=0`; автоматические
   переходы с нарушением энергетических инвариантов запрещены.
5. SPF material catalog утверждён целевым authority свойств; миграция явная, версионированная,
   с совместимостью исторических состояний (реализация — отдельный gate).
6. WMS water provider, ARS visual port, SAR telemetry/budget приняты как архитектурные
   предложения для центральной интеграции; не считать окончательно ратифицированными до сверки
   актуальных кандидатов всех сторон.
7. Production SPH stepping OFF; automatic actuator OFF; UE-port/heavy/merge/push/new production
   edits в текущем гейте запрещены.

## Артефакты freeze (self-contained для Codex)

- `manifest.json` — машиночитаемый freeze-манифест (SHA, решения, флаги, ссылки).
- `FROZEN-SPEC.json` + `FROZEN-SPEC.sha256` — неизменяемая копия predeclared SPEC (hash совпадает
  с `975058c6...`).
- `CODEX-INTEGRATION-TASK.md` — самодостаточное задание Codex (можно начинать без истории).
- `SOURCE-MAP.md` — перечень переиспользуемых компонентов и карта source→UE-port.
- `DEPENDENCY-MAP.json` — зависимости, pins, authority, статусы после решений владельца.
- `INTEGRATION-ORDER.md` — порядок интеграции и stop-условия.
- `ACCEPTANCE-MATRIX.json` — acceptance matrix (offline PASS, owner decisions, pending UE gates).
- `OPEN-BLOCKERS.md` — открытые физические и контрактные блокеры.
- `REBASELINE-COMMANDS.md` — команды/критерии UE re-baseline (только после отдельного слота).
- `ROLLBACK.md` — откат и ограничения.
- `REPORT.md` — этот отчёт.

Базовый frozen evidence: `Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1/` @ `37700454`/`309547a2`
(`evidence/offline-summary.json`, native/oracle/SPF parity/legacy CFL/REST/contract evidence,
`evidence/independent-review.md` — verdict `INDEPENDENT_REVIEW_ACCEPT_WITH_NOTES`, без HIGH/MED).

## Что подтверждено offline (без повторных проверок в freeze-гейте)

- C1/C2/local CFL native tests 9/9 pass: атомарный отказ mixed, mid-step policy refusal с откатом
  к последнему завершённому подшагу, gap/boundary/invalid, kernel/EOS, mass/momentum/angular
  conservation, discretized work identity, convergence order `0.959/0.980` (finest `6.83e-4 J`),
  local CFL ratios ≤0.8/≤1 + атомарный budget refusal, determinism bitwise, transitions M/P/L.
- Python oracle max rel `1.45e-16`; SPF committed C1 parity `6.07e-16..1.38e-15`; C2 policy 5/5;
  transition parity ΔU `-0.407124104 J` / pressure `+20.59121333 Pa`.
- Legacy CFL control нарушает ratio `2.567`/`1.029`; contracts 14/14, 21/21, 19/19, 15/15 pass.
- REST research: R0 mirror с baseline viscosity 26/27 active vmax 11.29 cm/s, без viscosity
  24/27 vmax 221.75 cm/s; candidate C1 с гравитацией −9.8 m/s² bath 27/27 vmax 0.9486 m/s,
  L-column 64/64 vmax 1.019 m/s. Критерии/допуски не менялись, zeroing/damping отсутствует.

## Открытые блокеры (не скрыты)

- **B2 REST non-termination / диссипация:** OPEN; OPT-R2 одобрен только как направление будущего
  гейта, реализация не начата; known-red REST остаются red.
- **B3 merge/split Uc jump:** OPEN; диагностический report compensation=0 разрешён, автоматические
  переходы с нарушением энергетических инвариантов запрещены; физический закон — решение владельца.
- **B4 mixed-resolution:** unsupported by design; не расширять.
- **B5 integrator:** explicit kick-drift Euler 1-го порядка сохранён; смена интегратора не одобрена.
- **B6 material migration:** SPF catalog authority утверждён; реализация/миграция не начата.
- **B1 UE port / heavy slot:** NOT_IMPLEMENTED / `LEASE_BLOCKED`; UE-порт, UE-тесты, RHI/perf не
  выполнялись; это задача будущего отдельного слота.
- **B7 WMS/ARS/SAR:** архитектурные предложения приняты, но не ратифицированы окончательно до
  сверки текущих кандидатов всех сторон; runtime-мостов/actuator нет.
- **B8 SPF pin bookkeeping:** внешний head SPF сдвинулся на `37e777ae` во время сбора evidence;
  C1/C2 блобы/доки/material CSV идентичны pinned `d737d47a` (LOW note, отдельное hardening позже).

## Что дальше

Центральный интегратор/Codex читает `CODEX-INTEGRATION-TASK.md`, проверяет SHA/pins read-only,
выделяет отдельный эксклюзивный UE-слот и выполняет UE-port за default-OFF флагом по
`REBASELINE-COMMANDS.md`; OPT-R2, material migration и WMS/ARS/SAR ратификация — отдельные будущие
гейты. До центральной интеграции никаких действий не выполнять.
