# Спека B / C1 (EM1) — резистивная сеть поверх графа контактов

Ты — одноразовая подсессия, один гейт. Пишешь код и тесты своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируешь репо.

## Зона владения (писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Physics\EM* (новые файлы):
- Physics\EMNetworkSubsystem.h/.cpp — сеть
- Physics\EMNetworkTests.cpp — тесты
Помощники с префиксом EMNetwork*. Чужие файлы НЕ править (нужен чужой API → needs-api).

## Читать разрешено (read-only)
- Materials\ThermalPropagationSubsystem.h — граф: GetContactEdges() → TArray<FMaterialContactEdgeView>
  (A/B: UMaterialStateComponent*, Normal/Location: FVector, AreaM2: float),
  GetRegisteredBodyCount(), RegisterMaterial/UnregisterMaterial
- Materials\MaterialStateComponent.h — узел: Profile (публично, :20), ApplyHeatEnergy(float Джоули) (:46), GetMassKg() (:43)
- Materials\MaterialProfile.h — ElectricalConductivity (игровая шкала: Iron 1.0, Copper 5.8, Wood 1e-4),
  GetEffectiveConductivity() = max(0, elec×(1−clamp(OxidationLevel))), Phase, DielectricStrength, bIsMagnetic
- Runes\FieldState.h — FEnvironmentState.Humidity (0..1)
- Physics\EMTuning.h — 5 констант (LightningChargeThreshold=10 и т.д.)
- Скилл фикстур (ОБЯЗАТЕЛЬНО перед тестами):
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки), чужие .cpp.
- НЕ трогай Runes/* (включая старый молния-путь RunePhysicsComponent), Magic/*, StellarPhysics.*,
  ThermalPropagationSubsystem.* (аксессор уже публичный — правки не нужны), Materials/*.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1).
  Массовые regex запрещены. using namespace — только внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз от основной). Исследование внутри гейта запрещено.
- Assert'ы не ослаблять. Отчёт ровно 4 строки, код в чат не выводить.

## Инвентаризация C0 (факты, проверены оркестратором)
- EM сейчас: URunePhysicsComponent.ComputeLorentzForce, молния при StoredCharge>10
  с фиксированным нагревом 500/250 K — карантинный паттерн, НЕ трогать (долг).
- MagneticField в production никто не пишет (сила Лоренца всегда 0); ElectricPotential осиротел.
- Граф контактов публичен, единственный потребитель — MaterialContactReactions (тепло/горение).
- Заряд на узлах графа НЕ хранится: заряд живёт отдельно в URunePhysicsComponent.StoredCharge.
  Решение спеки: сеть владеет зарядом узлов сама (TMap<узел,float>), публичный GetNodeCharge.
  Унификация со StoredCharge — долг, Runes в этой сессии закрыт.

## Модель (канон уже учтён здесь, не пересматривать)
Квазистатика, Кирхгоф. Сеть ПОВЕРХ графа контактов, новой сетки не строить.
1. Узлы = тела (UMaterialStateComponent). Рёбра = GetContactEdges().
   G ребра = σ_eff × A / L, где A = AreaM2 ребра (уже overlap world-AABB),
   L = расстояние между центрами тел-владельцев (метры),
   σ_eff = GetEffectiveConductivity() × PhaseFactor × HumidityFactor.
   ElectricalConductivity трактуется как См/м игровой шкалы (документировать в заголовке):
   G в См, R в Ом, V в В, I в А, E в Дж — сеть SI-эквивалентна, джоули идут в ApplyHeatEnergy.
2. PhaseFactor — ЯВНАЯ таблица (MaterialType, Phase): Water+Liquid → 1.0,
   Water+Solid (лёд) → 1e-6; остальные пары → 1.0. Вода проводит, лёд нет.
3. HumidityFactor = 0.1 + 0.9×humidity (монотонный рост, dry 0.1 → wet 1.0).
   Humidity per-node из среды сейчас недоступна (C0) → публичный SetAmbientHumidity(0..1)
   на подсистеме, default 0.5. Per-node humidity из FEnvironmentState — долг, не делать.
4. Решатель: разреженный лапласиан по узлам, Гаусс-Зейдель 5–10 итераций/тик.
   Ядро — ПУБЛИЧНАЯ чистая функция SolveNetwork(узлы, рёбра, инжекции, земля) → потенциалы/токи
   (тестируется без физики). Подсистема тиком喂 граф GetContactEdges → ядро.
5. Заземление: узлы PhysicalType Soil/Water — сток V=0.
6. Публичный InjectCurrent(AActor*, float Amperes, float Seconds) — инжекция в узел.
7. Релаксация заряда ОБЯЗАТЕЛЬНА: τ = ε/σ, dQ/dt = −Q/τ каждый шаг.
   ε = ε0×εr, ε0 = 8.854e-12 Ф/м, εr — явная таблица по классам в C++
   (вода 80, лёд ~3, камень ~6, дерево ~2, металл — проводник, τ→0).
8. Джоулев нагрев P = G·ΔV² в этом гейте НЕ делать (это C3) — только сеть и токи.
9. Async не включать. Публикация полей GT — как сейчас; при async将来 atomic FAdmission
   как RuneFieldChaos — долг.

## Тесты (написать, основной прогонит сам) — Physics\EMNetworkTests.cpp
Ядро SolveNetwork тестируется напрямую с сконструированными рёбрами (точные R):
- Game.Physics.EM.SeriesCircuit — R1=2, R2=4, V=12 → I=2, V1=4, V2=8 (допуск 1e-3)
- Game.Physics.EM.ParallelCircuit — R1=2, R2=4, V=12 → I1=6, I2=3, Σ=9 (1e-3)
- Game.Physics.EM.NodeConservation — Σ I_in = Σ I_out на незаземлённых узлах (1e-6)
- Game.Physics.EM.PhaseConductivity — вода/лёд: отношение токов >1e4 (явная таблица)
- Game.Physics.EM.HumidityConductivity — монотонный рост тока с humidity (0→0.5→1)
- Game.Physics.EM.ChargeRelaxation — 1000 шагов инжекции: заряд ограничен (τ=ε/σ)
Плюс один интеграционный: InjectCurrent течёт через РЕАЛЬНЫЙ контакт графа
(фикстуры: скилл целиком — scene-frame, ++GFrameCounter, dt=0.1, root-компоненты,
уникальные имена миров, NotifyBeginPlay; тела регистрировать RegisterMaterial).

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: <точные имена тестов через +>
NOTE: ≤1 строка (долги: per-node humidity, унификация заряда со StoredCharge)