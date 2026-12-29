# AM-SPH-PHYSICAL-CANDIDATE-1 — отчёт владельцу (RU)

**Статус: `OFFLINE_VERIFIED_PENDING_OWNER_AND_UE_REBASELINE`.** Ограниченный кандидат v1
реализован и проверен offline/native lightweight; production-код Game не изменён; **production
SPH stepping остаётся OFF**; тяжёлые UE/UBT/RHI/Monolith прогоны не выполнялись
(`LEASE_BLOCKED`). Это не production acceptance и не разрешение merge/push.

## Ветка / база / артефакты

- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-AM-SPH-CANDIDATE`,
  ветка `terralab/am-sph-physical-candidate-1`, база `edf378e7f6949f5e3a51b5ea863ffaf34461367d`
  (main `master` с принятым диагностическим пакетом preflight).
- Коммит предикларации: `77879ebc3889f16bc2ae305d4e4f9e42d20a27e2` (`SPEC.json` SHA-256
  `975058c6bf45386e31ac59c577ba26de32186c2aae41f1aa732afb68b7afcf6a`, `MATH-SPEC.md`).
- Реализация/тесты/исследования: `5de008ae`; контракты/валидаторы: `53d59a13`; remediation
  после первого ревью (C2 per-substep policy, tolerance grouping, gravity/T10, SAR/WMS checks):
  `37700454`; финальный handoff-кандидат и точный SHA зафиксированы в `manifest.json` / handoff
  сообщении. Независимое ревью кандидата `37700454`: `ACCEPT_WITH_NOTES`
  (`evidence/independent-review.md`).

## Что сделано (в рамках разрешённого пакета)

1. **OPT-F1 / SPF C1** внутри однородного патча: симметричная парная поддержка
   `H_ij=max(H_i,H_j)`, плотность `rho_i=m_i W(0,H_i)+Σm_j W(r_ij,H_ij)`, сила
   `F_i=-Σ m_i m_j(P_i/rho_i²+P_j/rho_j²)grad W(r_ij,H_ij)`, пара считается один раз с
   противоположными знаками. Tait EOS/Poly6/`u(rho)` сохранены.
2. **OPT-M2 / SPF C2**: policy-проверка до публикации плотности/сил/состояния; mixed-class
   пересечение поддержек -> атомарный отказ `MIXED_RESOLUTION_UNSUPPORTED` (конфликты, affected
   ids, `mixed_physics_computed=false`), непересекающиеся классы `d>=max(H)` разрешены,
   same-class граница `d==max(H)` разрешена; near-coincident/invalid/budget отказы.
   SPLIT/MERGE — только явным proposal: проверка результирующей конфигурации, M/P/L инвариантов
   (abs/rel 1e-12), атомарный commit, отчёт `delta_U`/`pressure_energy_jump`, `compensation_J=0`,
   `safe_for_automatic_adaptation=false`; автоматических transitions в Step нет.
3. **OPT-C1/C2 локальный CFL**: пересчёт на каждом подшаге по текущим `H_min,c_max,v_max,a_max,nu`,
   safety factor 0.8, post-acoustic проверка ≤1, явный отказ `CFL_WORK_EXHAUSTED` (budget не
   меняет dt/CFL), сохранён production-интегратор explicit kick-drift Euler (изменение
   интегратора не разрешалось).
4. **Standalone C++17 ядро** (`candidate/sph_candidate.{h,cpp}`), native tests
   (`candidate/candidate_tests.cpp`, собрано MSVC cl lightweight в temp, без UE), research runner,
   независимый Python oracle, SPF parity через изолированный архив exact pin, legacy CFL
   reproducer.
5. **Контракты (proposal only, без правок чужих репозиториев):**
   MakeWaterProfile → SPF catalog migration (версионирование/fingerprint/provenance/явная
   миграция без молчаливой замены), WMS water provider (snapshot/ownership/quiescence/mutation
   admission/restore/rollback/conservation ledger), ARS read-only visual port (stable identity/
   state version/invalidation/tombstones), SAR read-only telemetry + budget proposal через
   существующий SimLoadGovernor (actuator запрещён, CFL не переопределяется).
6. **Отдельное исследование** REST non-termination и merge/split Uc jump — `REST-TOPOLOGY-RESEARCH.md`.

## Что доказано (offline/native lightweight, все проверки pass)

- **T1 policy:** mixed overlap -> `MIXED_RESOLUTION_UNSUPPORTED` (1 конфликт, affected [1,2]),
  `Step` отказывает и состояние байт-идентично; gap `d=0.08` -> `SEPARATE_RESOLUTIONS_NO_OVERLAP`;
  `d=0.08*(1-1e-9)` -> `MIXED_RESOLUTION_UNSUPPORTED`; same-class `d=0.04` -> uniform; invalid/
  duplicate/mass<=0/near-coincident/budget отказы работают; mid-step сближение SEPARATE-классов
  до mixed overlap -> атомарный `MIXED_RESOLUTION_UNSUPPORTED`, состояние байт-идентично
  (проверка policy на каждом tentative substep до публикации post-substep density/force/EOS;
  при mid-step нарушении — откат к последнему завершённому подшагу); tolerance-
  группа H с разницей 5e-10 при H=1.0 -> `UNIFORM_INTERACTION_SUPPORTED`.
- **T2 kernel/EOS:** Poly6 integral `0.999999999999998`; grad vs FD rel `9.24e-11`; dP/drho
  `7.76e-11`; u'(rho) vs P/rho² `3.59e-10`.
- **T3 oracle + SPF parity:** C1 density/pressure/acceleration vs независимый Python oracle:
  max rel `1.45e-16` (F1), `0` (F2/F3); vs SPF committed C1: `6.07e-16`/`1.38e-15`/`2.90e-16`;
  SPF C2 policy statuses 5/5 совпадают; SPF transition parity: split `delta_U=-0.407124104 J`,
  pressure jump `+20.59121333 Pa` совпадают с candidate до `<1e-9`; moving merge invariant refusal
  совпадает.
- **T4 conservation:** масса exact (поля не меняются), momentum drift `3.58e-18`, angular drift
  `7.09e-20` (rel), g=0/no boundary.
- **T5 discrete work:** power identity `Kdot=0.61657797 W`, `Udot=-0.61657797 W`, residual `0`,
  normalized `0`; FD force vs −dU/dx rel `3.18e-10`; R0 legacy normalized power residual на том же
  фикстуре `4.277e-3` (>=1e-4), C1 `9.0e-17`.
- **T6 convergence/energy:** closed compressed uniform patch, horizon 4 ms, dt ladder
  [4e-4,2e-4,1e-4] s -> dE `[-2.619e-3,-1.347e-3,-0.683e-3] J`, order `0.959/0.980` (>=0.9),
  finest |dE|=6.83e-4 J <=1e-3 J. Интегратор explicit Euler первого порядка — не менялся.
- **T7 CFL:** accepted fixture start ratios acoustic `0.3868`, accel `0.1567` (<=0.8), post
  acoustic `0.4040` (<=1.0); violent fixture явно `CFL_POST_CHECK_FAILED` (post ratio 1.02894);
  work-budget refusal атомарен (`CFL_WORK_EXHAUSTED`, substeps=0, state unchanged), budget-equals-
  CFL test pass (dt/состояние совпадают с MaxSubsteps refusal); legacy HMax/N-once reproducer
  нарушает acoustic ratio `2.567` (spacing .95) и `1.029` (spacing .85) — local CFL исправляет.
- **T8 determinism:** repeat и reversed input order -> одинаковый hash `9680591190837954884` и
  bitwise arrays.
- **T9/T11 transitions:** static merge/split M/P/L exact allowed, `delta_U/pressure jump`
  отчитаны, `compensation=0`, input unchanged при Evaluate; moving transverse merge ->
  `TRANSITION_REFUSED_INVARIANT_VIOLATION` (L error `3.2e-5`); mixed-neighbor merge ->
  `TRANSITION_REFUSED_MIXED_RESOLUTION`; isolated coarse↔8 fine split/merge jump ±0.407124 J /
  ±20.5912 Pa без компенсации.
- **Контракты:** material migration — catalog provenance/hash/row 3400, fingerprints
  legacy `f84fd49c...`, catalog `7fafe215...`, явная миграция 10 кг воды 300 K даёт
  `delta_enthalpy_J=166485.5 J` (refuse by default, accept with owner decision ref/preserve energy
  policies; 14/14 tests); WMS schema/semantic/session tests 21/21; ARS schema/session tests 19/19;
  SAR telemetry/budget tests 15/15 (все pass, см. `evidence/offline-summary.json`).

## Что НЕ доказано / остаётся блокерами

- **UE/UBT/RHI/Monolith НЕ запускались: `LEASE_BLOCKED`.** Нет UE-порта, UE-тестов, RHI/perf
  evidence; standalone C++17 SI double не является `WaterSphCore` cm/float binary.
- Mixed-resolution физика НЕ решена — mixed interactions явно отказываются (как требуется).
- **REST non-termination** не исправлен и не маскировался: candidate C1/local-CFL без диссипации
  с гравитацией −9.8 m/s² даёт vmax 0.9486 m/s (bath 600 кадров) и 1.019 m/s (column 120 кадров);
  production R0 mirror с baseline viscosity — 11.29 cm/s, без viscosity — 221.75 cm/s; нужна
  отдельная физическая модель диссипации/теплового ledger (OPT-R2) либо stepping OFF.
- **Merge/split Uc jump** не компенсирован (compensation=0) и зависит от направления; нужно
  решение владельца по политике C2/физическому закону изменения разрешения.
- Интегратор остался explicit Euler первого порядка (изменение интегратора не разрешено);
  энергетическая ошибка 6.8e-4 J на finest dt уменьшается с порядком ~1, но не консервативна.
- Контракты material/WMS/ARS/SAR — **proposal only**, без runtime-мостов и без ратификации
  владельцами; межсистемная совместимость не заявлена (SAR_SCHEMA_MATCH=false).
- Независимое read-only ревью кандидата `37700454` выполнено: `ACCEPT_WITH_NOTES` (HIGH/MED
  замечаний нет; LOW-замечания зафиксированы в `evidence/independent-review.md` и `manifest.json`);
  это не owner acceptance и не разрешение production stepping.

## Какие решения нужны владельцу

1. Принять/отклонить candidate v1 (C2 uniform-patch + C1 force + local CFL) как основу UE-port;
   выделить **отдельный эксклюзивный слот** для UE re-baseline по `UE-REBASELINE-PLAN.md`.
2. Решить судьбу REST/sleep: (a) оставить stepping OFF (текущее), или (b) разрешить отдельный
   gate физической диссипации + теплового ledger (OPT-R2) с пере-базисом known-red тестов.
3. Утвердить политику merge/split Uc jump (C2 report/jump compensation=0 без автоматической
   адаптации) или отдельный физический закон.
4. Утвердить миграционный контракт MakeWaterProfile (каталог — authority; legacy replay/явная
   миграция) и контракты WMS water provider / ARS visual port / SAR telemetry-budget.

## Следующий шаг Codex

Прочитать `INTEGRATION_HANDOFF.md`, `MATH-SPEC.md`, `UE-REBASELINE-PLAN.md`, `SPEC.json`,
`REST-TOPOLOGY-RESEARCH.md`, `contracts/`, `evidence/offline-summary.json`; перезапустить offline
команды; при получении слота — портировать кандидата за default-OFF флагом, добавить UE тесты
T1–T11, провести полный legacy regression + fresh independent review; не включать production
stepping и не менять известные допуски ради PASS. Откат — feature flag OFF/возврат к base
`edf378e7`; чужие worktree не трогать.
