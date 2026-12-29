# CODEX-HANDOFF — минимальные гейты (RD-2)

TERRALAB-FIELD-MATTER-COUPLING-RD-2 · исследовательский handoff, НЕ назначение работы.
База: `2c3a6fe7` (RD-1 HEAD), ветка `terralab/field-matter-coupling-rd-2`,
worktree `Game-Field-Matter-Coupling-RD2`. Runtime NOT RUN.
Все UE/UBT/GPU-прогоны — только Codex после явного разрешения владельца.
Подсессии не запускаются этим документом.

## 0. Условия запуска (общие для всех гейтов)

- Явное разрешение владельца на UE-прогон; runtime lease свободен.
- WMS experimental OFF (`ST.Wms.CopperRuntime=0`); SPH stepping OFF; SAR observe-only;
  ARS default OFF. Не включать подсистемы.
- Только точные имена тестов (не полный suite — Water.dll crash, SIM-LOAD §13).
- Baseline: 0 новых Error против 19 строк (15 Condition failed + 4 CDO,
  CENTRAL-CHAOS-STATE-SYNC-1/manifest.json baseline).
- Бюджет тел ≤350 (WorldRulesData.h:43); выпуклая часть ≤64 вершины.
- Энергия: внешние источники (Cast-инъекция) и стоки в леджере; замкнутость НЕ
  заявляется; UNKNOWN маркировать.
- Низкий риск ≠ runtime PASS. Каждый гейт имеет отрицательные контроли.

## 1. Приоритетные демонстрации (выбраны 4 из 6 RD-1)

EXP-01 (термошоковый пресс), EXP-15 (time-stop), EXP-14 (blink), EXP-18 (некроз+вампиризм).
Запасные: EXP-17 (реген), EXP-28 (Void+Безмолвный). Обоснование: видимый причинный
исход, низкий риск, высокое покрытие тестами (EXPERIMENT-CATALOG-R2.json demo_evaluation).

## 2. Гейты (PASS/FAIL заранее определены)

### RD2-G0 — приёмка исследования (владелец, без UE)
- **PASS**: REPORT/SOURCE-MAP/матрица/каталог/анализатор приняты; 44 руны покрыты;
  ≥8 контрастов; ≥3 новых применения; 3 архитектуры; 4 демонстрации; блокеры зафиксированы.
- **FAIL**: пробелы покрытия; клейма без исходника и без маркировки «гипотеза».
- Артефакты: все deliverables RD-2, manifest.json.

### RD2-G1 — низкорисковые демонстрации (Codex, разрешение владельца)
- Скоуп: EXP-01/15/14/18 в TerraLab/комнате, WMS off.
- **PASS** (все):
  - EXP-01: Stone fracture shock>50, осколки source-mesh; **отрицательный**: Water не fracture.
  - EXP-15: Kairos×4 M10 → CustomTimeDilation 0, процессы остановлены; **отрицательный**: Kairos×1 M1 → 0.75 (не стоп).
  - EXP-14: Aether×10 M10 → blink 1000 см; **отрицательный**: Ehwaz×1 M1 → 80 см; стена блокирует sweep.
  - EXP-18: Thanatos → DeathDamage цели + Blood lifesteal 0.5×урона кастеру; **отрицательный**: мёртвая цель не дренируется.
  - 0 новых Error; леджер инъекций без двойного счёта; бюджет ≤350.
- **FAIL**: любой новый Error, NaN/Inf, двойной счёт, выход за бюджет, отсутствие отрицательного контроля.
- Оракулы: FRuneCastOutcome флаги, OnRuneCastObserved predicted/actual, логи
  IMPACTFRACTURE/RESONANCE; анализатор chains.json как эталон ЗАПРОСА (не runtime).

### RD2-G2 — средовая связность (Codex)
- Скоуп: CT-01/02/03/04/06/09 + NEW-01/02/03 (среда меняет тот же каст).
- **PASS** (все):
  - CT-01: шок Stone 300 vs Water 0; Water не fracture.
  - CT-02: шок Stone 300 vs Metal 225 (brittleness 0.6/0.8).
  - CT-03/NEW-03: влажность 1 делит dT пополам; поджиг сухого, не влажного.
  - CT-04: dT Stone 100 vs Metal ~50.9 (HC 1.964).
  - CT-06: MagicBackground 1 удваивает dT, шок не меняет.
  - CT-09/NEW-01: градиентный fracture Granite (σ>tensile); **отрицательный**: равномерный нагрев не fracture, Wood без tensile не решает.
  - NEW-02: каскад A→B→C по графу; **отрицательный**: разрыв ребра останавливает spread.
- **FAIL**: среда не меняет пакет; fracture при равномерном нагреве; spread без контакта; двойное применение влажности.
- Оракулы: GetContactEdges/GetContactFeedStats, GetThermalShockStressPa, T/Phase, FI1/FI2/FI3 green.

### RD2-G3 — регулятор/память (Codex)
- Скоуп: EXP-24 (Balance), EXP-19 (эхо запись).
- **PASS**:
  - EXP-24: LF 0.9 → сходимость к 0.5; **отрицательный**: Balance в 0.5 — no-op; T НЕ регулируется (Balance не термостат).
  - EXP-19: EchoTemperatureK = снимок T, MemoryEchoLevel>0; **отрицательный**: отрицательная Memory не записывается.
- **FAIL**: Balance стабилизирует T (ложный термостат); эхо не записывает T; replay заявлен без реализации.
- Оракулы: getters LF/DF/Ent/T, GetMemoryEchoLevel; reference-модель feedback_reference.json (гипотеза, не оракул runtime).

### RD2-G4 — заблокированные подсистемы (ТОЛЬКО после решений владельца)
- Скоуп: EXP-05/06/07/09/10/11/20/21, CT-05/10 — по одному, после FB-01..FB-05.
- **PASS**: определяется отдельной спекой на каждую подсистему (EM/Stellar/SPH/WMS-water).
- **FAIL**: запуск до решения владельца; обход SAR observe-only / WGS shape / Chaos inertia; расширение WMS scoped на группы.
- Условия: water property authority решён (FB-01); SPH model/CFL/REST решён (FB-02); EM field-интеграция решена (FB-04).

## 3. Минимальные изменения (если владелец разрешит)

Приоритет — docs/UI/наблюдение, НЕ ядро:
1. Приборы: HUD T/Charge/Entropy/TimeRate + predicted/actual (OnRuneCastObserved есть).
2. Редактор пакетного предпросмотра (BuildEffectPackage есть); пометить «запрос ≠ runtime».
3. Журнал кастов (OnCastFeedback есть).
4. Вариант C: URuneRegulatorComponent (замкнутый контур) — после решения о регуляторе T.
НЕ менять: RuneMatrix/RuneEffects формулы, RuneTuning, контракты SPF/ARS/SAR/WGS/WMS,
существующие тесты/пороги, forbidden-edit ядра (SIM-LOAD §13).

## 4. Зависимости, исключаемые из первой демонстрации

- WMS-save (scoped один TT5; multibody не верифицирован) — исключить; демонстрации в обычной игре WMS off.
- SPH water stepping — исключить (OFF); вода только через энтальпию/фазу, не SPH.
- EM field-каналы / Stellar acceptance — исключить из G1-G3; только после G4 решений.
- Replay эха / персистентное поле — исключить (не реализованы).
- Первая демонстрация (G1) самодостаточна на opt-in компоненте + FractureGC + Health.

## 5. Запреты (напоминание)

Production edits, изменение тестов/порогов, UE/UBT/GPU/cook без разрешения,
включение WMS/SPH/SAR/ARS в обычной игре, вмешательство в чужие ветки, изменение
контрактов, объявление runtime PASS, расширение алфавита рун, выдуманная физика,
повышение статусов подсистем. Self-review не называется независимым.
