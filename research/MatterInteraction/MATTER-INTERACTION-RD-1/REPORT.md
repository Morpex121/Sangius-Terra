# MATTER-INTERACTION-RD-1 — итоговый отчёт (RU)

Дата: 2026-12-24. Baseline: `edf378e7f6949f5e3a51b5ea863ffaf34461367d`.
Worktree: `C:/Users/Hasee/Desktop/projekt/Game-MatterInteraction-RD-1`, branch
`terralab/matter-interaction-rd-1`. Production `Source/Config/Content/Game.Build.cs/.uproject`
не менялись; UE/UBT/GPU/Monolith не запускались; merge/push нет; внешний код/ассеты не копировались.
Главный checkout оставался грязным (1 tracked + 65 untracked foreign, см. `00-PREFLIGHT.md`) и не
трогался.Все результаты ниже — **офлайн R&D evidence**, не production acceptance.

## 1. Статусы gate

| Gate | Статус | Evidence |
|---|---|---|
| A — первичные источники, лицензии, preflight, карта проекта | **PASS** | `GATE-A.md`, `SOURCE_MAP.md`, `LICENSE_MATRIX.md`, `evidence/gate-a-sources.json`, commit `fc974e81` |
| B — замороженная спецификация до реализации | **PASS** | `SPEC.json`, `SPEC.md`, `CHANGELOG.md`; commits `2b78f7a4`, `a77cf53e` (CL-01); CL-02/CL-03 в Gate C commit |
| C — независимые офлайн CPU-эксперименты | **PASS** | `raw/gate-c-results.json`, `raw/gate-c-run.log`, `raw/test-run.log`; commits `54eab47d` (initial), `20e99e90` (review notes) |
| D — архитектурное сопоставление и адаптеры | **PASS** | `INTEGRATION_HANDOFF.md` |
| E — handoff, manifest, независимое ревью | **PARTIAL / ACCEPT_WITH_NOTES (follow-up confirmed; owner acceptance pending)** | артефакты готовы; `manifest.json` + `scripts/verify_manifest.py`; `evidence/independent-review.md`; ревью `1c234eb5` -> `ACCEPT_WITH_NOTES`, follow-up `18f305ca` -> `ACCEPT_WITH_NOTES` (no HIGH/MEDIUM) |

Независимая приёмка владельцем запрещена к самовыдаче; production acceptance не заявляется.

## 2. Gate A: что установлено из первоисточников и проекта

Пины на 2026-12-24: TPT `302ef02aa...` (GPL-3.0, reference-only), SS14 `d42c9c4e...` (код MIT,
ассеты CC-BY-SA/частично NC), RobustToolbox `e78a51d5...` (код GPLv3 до 2019-03-13 / MIT после,
ассеты CC-BY-SA). Лицензии и ограничения — `LICENSE_MATRIX.md`; транзитивные зависимости TPT
не аудированы (`UNKNOWN/PARTIAL`). Никакой внешний код/данные/ассеты не копировались.

- TPT: клеточная модель, полный проход частиц, `HeatConduct`/`HeatCapacity`/temperature
  transitions, coarse air grid с явным stencil; нет атомного/видового ledger, есть случайные gates.
- SS14: control-volume tile-atmosphere, ideal gas `P=nRT/V` (mol species), `GasMinMoles`
  zeroing threshold, archived pre-step mixture для order-independent LINDA, excited groups,
  stage/time-budgeted processing, Monstermos zone average, exothermic gas reactions с priority.
- RobustToolbox: топологический порядок систем `UpdatesBefore/After`, fixed-tick accumulator с
  `MaxQueuedTicks=5`, chunk partition, physics islands/sleep, bounded overflow queue.
- Проект: `FMaterialProfile`/`UMaterialStateComponent` — энтальпия/фаза/скрытая теплота; Chaos
  PreSolve contact graph `UThermalPropagationSubsystem` (0.25 s, expiry 0, conduction scale
  20000); contact reactions 0.25 s с hard-coded 3-entry table и отдельным gameplay fire-radius
  3000 cm/+20 K/cap 24; EM network на том же графе; поля рун `FFieldState`/`FEnvironmentState`,
  `FieldResolution` (Full/Partial/Outside, split/ledger QFieldJ), `URuneMatrix`/`URuneEffectSolver`;
  SPH water tiers/ledger/latent 350016 с property split `MakeWaterProfile` 334000/2090; бюджет
  `SimLoadGovernor`; WMS copper-only default off; ARS render-only default off; SAR advisory/no
  actuator; SPF `SpatialThermal.h` bounded control-volume thermal graph (reference-only).

## 3. Вывод по архитектуре (Gate D кратко)

Рекомендуется **sparse active control-volume graph** (CVG) как узкий адаптер/расширение
существующих владельцев состояния, а не клон клеточной игры и не новая глобальная система:
- клеточная CA проигрывает по order-dependence (E6: naive in-place 2.36 K vs archived CVG 0),
  full-grid стоимости и отсутствию консервативного ledger;
- CVG даёт сохраняемые mass/species/elements/energy, archived sym fluxes, активные чанки и
  совместим с существующим contact graph и SPF reference;
- SPH/SPF остаются владельцами объёмного течения/воды (mixed resolution unsupported,
  production SPH OFF/BLOCKED), обмен только через явный интерфейс/ledger;
- руны подключаются одним полевым контуром **внешний источник (`FFieldState`/`FRuneEffectPackage`
  + coverage) → среда (`FEnvironmentState` + `FieldResolution`) → результат (`QFieldJ`/
  `TemperatureDelta`/`ThermalShock`/owner `AddHeatEnergy`)**, а не отдельным скриптом на каждую
  из 44 рун; 44 руны = композиция полей.
- минимальные адаптеры, ownership, порядок кадра, lifecycle/determinism/fault-tolerance,
  миграция/rollback и advisory бюджет — в `INTEGRATION_HANDOFF.md` и `OPEN_BLOCKERS.json`.

## 4. Gate C: эксперименты и сырые числа

Команда: `python scripts/run_all.py raw` (exit 0, ~40.9 s, stdlib only; Python 3.14.7,
Windows-10-19045, i5-10200H 8 threads). Юнит-тесты: `python -m unittest discover -s tests -v`
— 10/10 OK, exit 0. Raw: `raw/gate-c-results.json` (digest
`3ad293138b08186b1909865a038507b86a92397ad6eb56b0e276f6d416c6e9b7`; SPEC SHA-256
`d1a3d318473b5dd4562055ab1c6d0d3ecbb6c6c08c5690fed9b678a977e0633e`),
`raw/gate-c-run.log`, `raw/run-all-stdout.log`, `raw/test-run.log`.

| ID | Проверка | Ключевой результат |
|---|---|---|
| E1 | теплопроводность vs аналитический косинус (1D CN CVG, N=64..1024) | N=256 rel L2 `7.93e-7` (<=1e-4); порядок `2.0002` (>=1.8); drift max `4.06e-13`; p50 64/256/1024: `19.5/90.0/409 ms` |
| E2 | обмен газа N2/O2, цепочка 8 объёмов, t=1200 s | main N=8: species closure `1.33e-15`/`1.14e-15`; pressure spread `7.78e-15` (критерий `1e-9` относится к main N=8 fixture); open-boundary ledger `1.60e-15`; negative/stale/duplicate rejected; sweep N=16 spread `2.84e-5` — scaling info, ожидаемое O(N²) замедление |
| E3 | фазовый цикл 1 кг воды (3000 +1200 Дж / 3000 −1200 Дж) | fusion/vapor latent ratios `1.0/1.0`; released `1.0/1.0`; plateau steps 292/1959; phases visited `Solid/Liquid/Gas`, rank jump <=1; цикл T/H residual `0`; мутация без latent обнаружена |
| E4 | CH4+2O2→CO2+2H2O, element ledger | extent `0.75` (O2 limiting); C/H/O residual `1.31e-16`; mass `0`; heat `0`; post-exhaust/duplicate/stale zero; мутации elements/double-heat обнаружены |
| E5 | абстрактный каскад огня/тепла 12 объёмов, `GAMEPLAY_ABSTRACT` | energy residual `1.32e-15`; elements `<=2.47e-16`; mass `4.87e-16`; все 12 ячеек сожгли топливо; O2=0 и холодный контроль =0 burn; double-heat mutation `0.68` detected |
| E6 | перестановка порядка обновлений (32 узла, 7 порядков) | CVG order diff `0 K`; naive in-place diff `2.359 K`; replay hash идентичен |
| E7 | активные чанки vs полный update (64×64, 8×8 chunks, 10 шагов) | diff `5.68e-14 K`; work reduction `27.06x`; active chunk fraction `0.1125`; p50 ratio `0.28` (4.85 vs 17.32 ms); drop-boundary mutation `6.27e-4 K` detected |
| E8 | fine↔coarse консервативный перенос (64/256/1024, factor 2) | mass/volume/species/enthalpy closure `0`; homogeneous roundtrip `0`; remainder mutation `0.01538`; gradient loss (refine) `1.226/0.307/0.0767 K` — честно измерена; `coarse_temp_error_K=0` — тождество H/C, не метрика точности |
| E9 | negative/edge/environment | все случае true; open-boundary ledger residual `3.16e-15`; negative/stale/duplicate/nonfinite rejected; `rejection_state_hash_unchanged=true`; gas-path nonfinite rejected |
| mutations | 8 обязательных мутаций (actual mutant paths) | **8/8 detected**: double_apply_heat, negative_mass_accept (`GasChain.inject` mutant), stale_event_apply (`Reactor.add_heat_direct` mutant), phase_without_latent, reaction_without_elements, coarse_drop_remainder, order_inplace, active_drop_boundary; см. `mutant_controls` в raw |

Память: `tracemalloc` peak E1 N=1024 `245 KB`, E8 N=1024 `1.10 MB` (<<128 MiB budget);
total wall `40.9 s` (<=120 s). **GPU/RHI/UE/FPS не измерялись (`NOT_RUN_LEASE_BLOCKED`)**;
никакие Python-цифры не выдаются за RTX 3060/FPS.

### Изменения спецификации (раскрыто)

- **CL-01** до Gate C: E5 duration 40→400 s (оценка `C/G ~16 s/cell`, 40 s физически не доходит
  до cell 11).
- **CL-02/CL-03** после первого аудит-прогона: E2 duration 120→1200 s (медленная мода цепочки
  `~0.038 1/s` даёт ~2% spread при 120 s) и element-consistent molar masses (округлённые массы
  нарушали stoichiometric mass на `1.4e-5`). PASS-критерии не менялись; первый сырой прогон
  сохранён `raw/gate-c-results-pre-cl02-cl03.json`.
- **Коррекции реализации после первого raw run** (не изменения критериев, раскрыто в
  `CHANGELOG.md`): E1 CN коэффициент 0.5 (пре-ран drift ~1.0); E2/E9 guard отклоняет любое
  отрицательное внесение (не только overdraft); E7 активный шаг переписан на инкрементальный
  (пре-ран p50 ratio 1.055 -> 0.28, результат active-vs-full тот же); E3 усилен
  `no_phase_skip` (все фазы + jump<=1); E9 явный `rejection_state_hash_unchanged` + gas
  nonfinite; E8 пояснение про H/C identity; добавлены реальные mutant paths
  `src/matter_rd/mutants.py`; manifest verifier переведён на HEAD + package completeness.
  Независимый ревьюер отметил это как MEDIUM/LOW notes; см. `evidence/independent-review.md`.

## 5. Негативные выводы/ловушки проекта

Текущие `MaterialContactReactions` fire-radius/+20 K/cap 24 и `ThermalConductionScale=20000` —
игровые/калибровочные правила, не чистая SI-физика; их нельзя использовать как oracle
теплопроводности/реакций. `MaterialReactions` — hard-coded 3-строчная таблица без atom ledger;
`MakeWaterProfile` расходится с CSV/SPF по latent/cp; WMS покрывает только copper default-off,
water/SPH вне v1; ARS не имеет AM mutable contract; SAR schema mismatch/no actuator; SPF
mixed resolution unsupported/SPH blocked. Всё это — `OPEN_BLOCKERS.json`.

## 6. Воспроизведение и handoff

```
cd C:/Users/Hasee/Desktop/projekt/Game-MatterInteraction-RD-1/Game/docs/MATTER-INTERACTION-RD-1
python -m unittest discover -s tests -v
python scripts/run_all.py raw
python scripts/verify_manifest.py
```
Файлы: `REPORT.md`, `SOURCE_MAP.md`, `LICENSE_MATRIX.md`, `SPEC.json`, `SPEC.md`,
`INTEGRATION_HANDOFF.md`, `ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`, `manifest.json`,
`scripts/run_all` (+ `run_all.py`/`.cmd`), `scripts/verify_manifest.py`, `src/matter_rd/`,
`tests/`, `raw/`, `evidence/`. Manifest привязан к Git blob bytes (OID + SHA-256 blob-байтов);
`scripts/verify_manifest.py` проверяет независимо и не зависит от рабочего дерева (читает
staged/blob через git). Независимое read-only ревью кандидата `1c234eb5`: `ACCEPT_WITH_NOTES`
(без HIGH; замечания исправлены в `20e99e90`/`18f305ca`); follow-up проверка кандидата
`18f305ca`: `ACCEPT_WITH_NOTES`, HIGH/MEDIUM не осталось, только LOW traceability notes
(см. `evidence/independent-review.md`); `verify_manifest.py` -> `RESULT=PASS` на frozen HEAD.
Owner acceptance не заявляется, Gate E остаётся `PARTIAL / ACCEPT_WITH_NOTES` до отдельного
акта владельца; работа не самопринята.
