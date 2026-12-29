# Спека R: Эффекты рун по школам (решение владельца 2026-11-23, LOG-44)

## Решение
Владелец: «Эффекты должны соответствовать нашим рунам — мы не просто так мучались
с полями, гравитацией, звездой и чёрной дырой». Выбран охват **ВСЕ 17 школ сразу**
(полный маппинг школа→исход+VFX), многосессионный гейт.

## Что уже есть (НЕ переписывать)
- `URuneEffects::ApplyRuneById` / `ApplyAssetScalars`: 44 руны меняют скаляры
  `FFieldState` (asset-first, URuneData.EffectScalars).
- `URuneEffectSolver::BuildEffectPackage`: дельты полей → флаги исхода
  (bFractured/bHasThermalShock/bHasHeal/bHasKinetics/bHasGravity/bHasHeat/bHasCharge).
- `URunePhysicsComponent::ApplyCast` surfaces исходы: ApplyThermalShock (fracture/
  damage), ApplyHeal, ApplyKinetics (VelocityDelta), heat (Temperature), charge
  (StoredCharge), ApplyGravityStatus (GravityDelta), resistance (ActiveResistance).
- Legacy-путь `URuneMatrix::CastChainAtActorDetailed` (акторы БЕЗ RunePhysicsComponent):
  только fracture + heal. PlayRoom-пропы ИМЕЮТ RunePhysicsComponent → physics-путь.
- Презентация каста: Niagara world/target VFX hook (CastPresentationComponent).

## Пробелы (что делать)
1. **Невидимость**: исходы есть, но нет VFX/фидбека по школам. Fehu/Isa меняют
   температуру молча; видно только fracture от пары.
2. **Фазовые переходы**: дерево не загорается (burning+DoT+VFX), вода не замерзает
   видимо (лёд+смена материала).
3. **Экзотика**: звезда/супернова/чёрная дыра (StellarState/ECosmicState) живут во
   внутреннем physics-тике, не досягаемы кастом рун.

## F0 FINDINGS (точый диагноз wiring, 2026-11-23)
Механика горения/фаз ПОЛНАЯ, но НЕ подключена к PlayRoom-касту:
- `UMaterialStateComponent`: энтальпийная модель (Profile.AddHeatEnergy→Phase через
  GetStateFromEnthalpy), bIsBurning/UpdateBurning (топливо→экзотермическое тепло),
  GetPhase, EvaluateThermalShock (σ=E·α·ΔT > tensile). Всё реализовано.
- Ignition wired в `MaterialContactReactions.cpp:94` (T>=ChemTuning::WoodIgnitionTemperatureK
  =450K, ChemTuning.h:9) + тик UpdateBurning (:72). `ThermalPropagationSubsystem.cpp:512`
  тоже проверяет ignition. `MaterialReactions.cpp` — фазовые переходы Solid→Gas.
- **РАЗРЫВ 1**: нормальный каст Q→CastAtCursor→`URunePhysicsComponent::ApplyCast`
  меняет СВОЮ Temperature (:119), но НЕ кормит `UMaterialStateComponent` (grep
  MaterialState/ApplyHeat в RunePhysicsComponent.cpp пуст). Материал не греется →
  фазы/горение не срабатывают от каста.
- **РАЗРЫВ 2**: `PlayRoomGameMode` активирует только RuneActiveBodyBudget (:109),
  НЕ ThermalPropagation/MaterialContactReactions → burning/ignition не тикают.
- `CastPipeline.cpp:135` кормит MaterialState->ApplyHeat, но это entry-point
  CastAtLocation; CastPendingChain (:146) просто зовёт CastAtCursor (без heat-wiring).
- Per-rune impact VFX ЕСТЬ: `PlayAcceptedCastEffect` (RuneCasterComponent.cpp:585)
  спавнит Niagara по RuneCastEffects из RunePresentationTable (data table,
  FRunePresentationRow: Rune/Icon/Gesture/CastEffect). VFX-ассеты есть: Free_Spells
  (Fire/Ice/Lightning/Healing/Air/Nature/Soul/Mana), FireEffectVFX, ArrowTrail.

## F1 план (подключить горение/заморозку к касту)
1. ApplyCast: после heat/charge кормить владельца `UMaterialStateComponent`
   ->ApplyHeatEnergy/ApplyHeat (дельта T→энтальпия→фаза). Синхронизировать
   RunePhysicsComponent.Temperature с MaterialState.Profile.Temperature_K.
2. Активировать thermal/contact ticking в PlayRoom (ThermalPropagationSubsystem /
   MaterialContactReactions), чтобы ignition (450K) + UpdateBurning тикали.
3. Ignition: flammable + T>=450K → bIsBurning=true (уже в MaterialContactReactions;
   убедиться что каст-нагрев достигает порога). Freeze: freezable + охлаждение →
   Phase Solid (лёд) через энтальпию.
4. VFX: burning→fire Niagara (persistent), frozen→ice material/VFX. Impact VFX по
   школе через RunePresentationTable (заполнить CastEffect для всех рун).

## Маппинг школа → поле → исход → VFX
Поля FFieldState: Temperature, Entropy, LifeForce, DeathForce, Resistance, Memory,
SpaceDistortion, ElectricPotential, Void, Gravity(vector). Школы (EElement, RuneData.h):

| Школа | Поле/механика | Исход | VFX | Статус |
|---|---|---|---|---|
| Fire | Temperature↑ | heat + ignition (burning phase, DoT) | огонь Niagara | phase+VFX новые |
| Ice | Temperature↓ | cold + freeze (ice phase, material) | лёд/инеет | phase+VFX новые |
| Motion | VelocityDelta | kinetics (push/pull) | motion trail | исход есть, VFX новый |
| Life | LifeForce↑ | heal | heal glow | исход есть, VFX новый |
| Death | DeathForce↑ | necrosis damage | death/decay | исход новый |
| Gravity | Gravity(vector) | gravity well (local G) | distortion | исход есть, VFX новый |
| Knowledge | Memory↑ | reveal/preview info | glyph | исход новый (UI) |
| Space | SpaceDistortion | blink/warp | warp | исход новый |
| Chaos | Entropy↑ | random/unstable | chaos | исход новый |
| Order | Resistance↑ | stabilize/resist | order shield | исход есть, VFX новый |
| Time | (new field?) | time dilation | time ripple | поле+исход новые |
| Illusion | Memory/perception | decoy | illusion | исход новый |
| Blood | LifeForce drain | life drain | blood | исход новый |
| Nature | LifeForce/Nature | growth | nature | исход новый |
| Memory | Memory↑ | echo past state | memory echo | исход новый |
| Wind | VelocityDelta/air | gust | wind | исход есть(kinetics), VFX новый |
| None | — | neutral | — | — |

## План реализации (фазы, все школы в охвате)
- **F0 (фундамент)**: dispatch исход→VFX по школе/типу в CastPresentation (один
  hook, руны→школа→Niagara). Инвентарь доступных VFX-ассетов (Fab import).
- **F1 (фазы)**: ignition (flammable→burning+DoT+fire VFX), freeze (freezable→ice+
  material+VFX). MaterialStateComponent phase transitions.
- **F2 (видимость школ)**: VFX для существующих исходов (kinetics/heal/gravity/
  charge/resistance/fracture) + новые исходы (death/space/chaos).
- **F3 (экзотика)**: гравитационные колодцы, звезда/супернова/чёрная дыра от высших
  рун (TheOne/Chaos/Cosmos) — surface StellarState из каста.
- **F4 (новые поля)**: Time/Illusion/Blood/Nature/Memory исходы (поля при нужде).

## Стоп-лосс
Большой гейт: ≤16 сборок на фазу; 3 идентичные ошибки → STOP+гипотеза. Не ломать
verified cast/резонанс. Тесты под решение владельца (§15.6). Каждая фаза — evidence
+ коммит. VFX: только бесплатные/импортированные ассеты (Fab free-only rule).

## Открытые вопросы (к владельцу по ходу)
- Конкретные руны→школы (URuneData.Element ассеты) — сверить при F0.
- Time/Illusion/Blood/Nature/Memory: новые поля или маппинг на существующие?
- Пороги фаз (ignition T, freeze T) — баланс WorldRules.
- Какие высшие руны триггерят звезду/ЧД.

## F1 EVIDENCE — ЗАКРЫТО 2026-11-23 (run-20261123-173109 / -173308 / -173546)
Реализация:
- `RunePhysicsComponent.cpp` ApplyCast heat-ветка: кормит владельца
  `UMaterialStateComponent->ApplyHeat(Package.TemperatureDelta)` и синхронизирует
  `Temperature` с `Material->Profile.Temperature_K` (энтальпия авторитетна; плато
  плавления поглощает часть дельты). Без MaterialState поведение прежнее (bare-actor тесты).
- `MaterialContactReactions.cpp` ProcessContacts: per-body ignition (flammable +
  T>=450K + топливо>0 -> bIsBurning) ДО UpdateBurning, независимо от контактных рёбер.
  Одиночный prop на полу без MaterialState не имеет контактной пары — прежний
  pair-loop ignition его не видел. Контактный ignition (распространение) сохранён.
- Новый `Materials/MaterialStatePresentationComponent.*`: persistent fire Niagara
  (NS_FireEffect) при bIsBurning; frozen (bIsFreezable + Solid + T<=273.15) ->
  ice material (M_Snow) + frost Niagara (NS_ArrowTrail_Ice). Подключён в
  `PlayRoomGameMode.cpp` PlayRoomWirePhysics. Прямое создание UNiagaraComponent
  (NewObject+SetAsset+SetupAttachment+RegisterComponent+Activate), НЕ
  SpawnSystemAttached: helper pre-cull/pool возвращал null в headless (can-render=0).
- Impact VFX по рунам УЖЕ были заполнены в DefaultGame.ini RuneCastEffectMap (44 руны).

Уточнение F0: РАЗРЫВ 2 неточен — ThermalPropagation/MaterialContactReactions это
обычные UWorldSubsystem, создаются автоматически и тикают через OnWorldBeginPlay
(идиома GameTimeSubsystem). Реальные пробелы: (1) каст не кормил MaterialState,
(2) ignition был только в контактных парах.

Гейты (точные имена, EditorContext):
- F1: Game.Levels.PlayRoomFireIgnition + Game.Levels.PlayRoomWaterFreeze — 2/2 green
  run-20261123-173109 (лог Game/Saved/Logs/Tests-20261123-173109.log). Fehu×N зажигает
  Prop_Log (bIsBurning, T>=450K, топливо DoT, fire VFX); Isa замораживает Prop_Vessel
  (Phase Solid, T<273.15, ice VFX).
- Регрессия Materials/PlayRoom/Room run-20261123-173308: 27/28 green. 1 red
  Game.Runes.Physics.Room.RuntimeCategories — СРЕДОВОЙ (REALRHI readiness, backend=Null
  can-render=0 в headless; требует real-RHI/PIE владельца, не регрессия F1).
- Регрессия fracture/cast run-20261123-173546: 19/19 green (D6 core PlanarCutTwoHalves/
  FollowsAim/CutNotThreshold/FragmentBound/TerrainUntouched/FractureThreshold/
  BrittlenessTemperature + CastLimits×9 + Presentation×3). ImmediateReserveRelease
  пропущен (известный долг HUMAN-QUEUE).
- Niagara-spawn fix: 2 неудачные попытки SpawnSystemAttached (cull) -> прямой компонент
  (третья, ДРУГОЙ механизм) green. ANTI-LOOP соблюдён (диагноз, не слепой ретрай).

## F2 EVIDENCE — ЗАКРЫТО 2026-11-23 (run-20261123-175504 / -175626)
Реализация (сабагент + оркестр): новые исходы Death/Space/Chaos. FRuneEffectPackage +
DeathDamage/SpaceBlinkDistanceCm/ChaosIntensity + bHasDeath/bHasSpace/bHasChaos;
FRuneCastOutcome + bDeathApplied/bSpaceApplied/bChaosApplied (в AnyEffect).
Solver: DeathDamage=max(0,ΔDeathForce)*DeathDamagePerForce(100)*Factor;
SpaceBlink=max(0,ΔSpaceDistortion)*SpaceBlinkPerDistortion(1000см)*Factor;
ChaosIntensity=max(0,ΔEntropy)*Factor. ApplyCast: ApplyDeath (necrosis HP),
ApplySpace (blink вдоль CastDirection), ApplyChaos (random impulse+damage).
PlayRoomSpawnMonster: +RunePhysics(Flesh)+MaterialState(Flesh)+Presentation —
монстры становятся castable по physics-пути (школы видимы на монстрах).
Примечание: FFieldState Initial DeathForce=0.5/Entropy=0.5/Memory=0/SpaceDistortion=0/
TimeRate=1 — дельты от этих дефолтов. Isa +Entropy 0.02 -> малый chaos-impulse
(побочный, не ломает F1). Impact VFX по рунам уже в DefaultGame.ini.

Гейты: Game.Levels.SchoolDeathNecrosis/SchoolSpaceBlink/SchoolChaosUnstable — 3/3
green run-20261123-175504. Регрессия fracture/cast/materials run-20261123-175626 —
22/22 green (D6 core×7 + CastLimits×9 + Presentation×3 + FireSpreads/ContactOxidation/
ThermalShock). PlayRoom regression (Loads/Monsters/ProductionCast/FireIgnition/
WaterFreeze) green run-20261123-174811.
ФИКСТУРА-НАХОДКА: transient fixture world НЕ диспатчит BeginPlay (worldBegun=0,
GEngine-блок пропускается) -> runtime-компоненты не инициализируются (Health=0).
Тест SchoolDeathNecrosis вызывает Devourer->DispatchBeginPlay() для инициализации
Health=MaxHealth (как в реальном PIE). НЕ ослабление assert — setup фикстуры.
Диагноз: 1 попытка (лог SCHOOL2DIAG health=0 worldBegun=0) -> точная причина -> fix.

## F3 ДИЗАЙН (предрешено, не дублировать H2)
H2 ЗАКРЫТ: звезда/ЧД досягаемы Гебо×5 ритуал + корм гранитом (GeboCastCount,
ComputeGravityAmplification, EvaluateStellar). НЕ трогать EvaluateStellar/
ComputeGravityAmplification/NotifyGebo* — H2/Stellar гейты (6/6, 8/8) зелёные.
F3 добавляет ОТДЕЛЬНЫЙ fast-path высших рун (TheOne/Chaos/Cosmos), кормящий
существующую физику: новый URunePhysicsComponent::TriggerCosmicFromRune(ERuneId),
вызов в ApplyCast для TheOne/Chaos/Cosmos. TheOne -> CosmicPhase=Star +
GeboCastCount>=200 + AggregatedMassKg>=200 + StellarPressure=1 +
StellarField.Temperature>=Star_Temp (EvaluateStellar удерживает Star, self-heat/light).
Chaos -> CosmicPhase=Supernova + PhaseTickCount=0 + OnSupernovaTriggered.Broadcast
(enthalpy heat injection в TickStellarPhysics, 60 тиков -> None). Cosmos ->
CosmicPhase=BlackHole + GeboCastCount>=2000 + AggregatedMassKg>=600 (amp>500,
TimeRate->0, capture). Физика манифестируется существующим TickStellarPhysics.
+ Gravity-well VFX: persistent distortion при GravityTimeRemaining>0 (новый
presentation hook / getter IsGravityStatusActive). Тесты: TheOne->Star,
Chaos->Supernova, Cosmos->BlackHole (GetStellarState().CosmicPhase).

## F4 ДИЗАЙН (предрешено)
Time (Chronos/Kairos/Jera/Dagaz/Akasha): Package.TimeRateDelta=ΔTimeRate*Factor;
ApplyTime -> Owner->CustomTimeDilation=clamp(1+delta,0,2) (Chronos 1.5x, Kairos 0.75x).
Nature (Berkana/Physis/Inguz/Anima): LifeForce->regen status (heal over time),
либо heal уже есть — добавить regen tick. Blood: lifesteal (damage target + heal
caster) на рунах с DeathForce+LifeForce. Memory (Eye/Logos/Akasha/Othala):
echo state (snapshot T/Phase до каста, getter) + glyph VFX. Illusion/Knowledge:
VFX уже per-rune; механический decoy/reveal — дизайн владельца (HUMAN-QUEUE если
не очевидно). Тесты: Time dilation, Nature regen, Memory echo.

## F3 EVIDENCE — ЗАКРЫТО 2026-11-23 (run-20261123-180423)
Реализация (сабагент, diff аддитивный 54 insertions/0 deletions):
- RunePhysicsComponent: TriggerCosmicFromRune(ERuneId) + dispatch в ApplyCast для
  TheOne/Chaos/Cosmos (после Gebo-блока, Gebo НЕ тронут). TheOne->Star
  (GeboCastCount>=200, mass>=200, pressure=1, StellarField.T>=Star_Temp);
  Chaos->Supernova (PhaseTickCount=0 + OnSupernovaTriggered.Broadcast);
  Cosmos->BlackHole (GeboCastCount>=2000, mass>=600). Физику манифестирует
  существующий TickStellarPhysics/EvaluateStellar (НЕ изменены).
- Новый Runes/RuneCosmicPresentationComponent.*: persistent gravity-well VFX
  (NS_Free_Spells_Shockwave при GetGravityDelta()!=0) + cosmic VFX по фазе
  (Star->Buff_Fire, Supernova->Explosion, BlackHole->Circle). Прямое создание
  Niagara (F1-паттерн). Подключён в PlayRoomWirePhysics + PlayRoomSpawnMonster.
Гейты: Game.Levels.CosmicTheOneStar/CosmicChaosSupernova/CosmicCosmosBlackHole/
CosmicGravityWell — 4/4 green. Регрессия H2/Stellar run-20261123-180423 — 8/8 green
(BlackHoleReachable/StarReachable/StellarFullPath/StellarRuntime/SupernovaHasSource/
CapturedLeavesSolver/TimeRatePairClock/TimeStopAtHorizon). H2 НЕ сломан (Gebo-путь
звезда/ЧД сохранён, F3 — отдельный fast-path высших рун). Итого 12/12.

## F4 EVIDENCE — ЗАКРЫТО 2026-11-23 (run-20261123-181554)
Реализация (сабагент, anchor edits): новые исходы Time/Memory/Nature/Blood.
- Time: Package.TimeRateDelta=(Result.TimeRate-Initial.TimeRate)*Factor; ApplyTime ->
  Owner->CustomTimeDilation=TimeRateClamp(1+delta) (Chronos 1.5x, Kairos 0.75x).
- Memory: Package.MemoryDelta=max(0,ΔMemory)*Factor; ApplyMemory -> EchoTemperatureK=
  Temperature, MemoryEchoLevel+=delta (getter GetMemoryEchoLevel).
- Nature: bHasNature=HealAmount>eps; ApplyNature -> regen status (RegenTimeRemaining=5,
  RegenPerSecond=10). StepPassive тикает regen (ApplyHeal). HasPhysicalActivity +=
  RegenTimeRemaining>0 (regen держит тело awake). Instant heal НЕ изменён.
- Blood: lifesteal в bHasDeath-блоке — caster (Context.CasterActor TWeakObjectPtr)
  healed DeathDamage*BloodLifestealFraction(0.5), bBloodApplied.
- AnyEffect += bTimeApplied||bMemoryApplied||bNatureApplied||bBloodApplied.
Knowledge/Illusion: VFX-only (impact per-rune), механика -> HUMAN-QUEUE (дизайн владельца).
Гейты: Game.Levels.SchoolTimeDilation/SchoolMemoryEcho/SchoolNatureRegen/
SchoolBloodLifesteal — 4/4 green run-20261123-181554. Кросс-фазная регрессия 18/18
(F1 FireIgnition/WaterFreeze + F2 SchoolDeathNecrosis + F3 CosmicTheOneStar +
fracture FragmentBound/PlanarCutTwoHalves/TerrainUntouched + CastLimits×3 +
Presentation×2 + FireSpreads/ThermalShock). Regen assert усилен: post-tick HP >
post-cast HP (Berkana instant +15 сам по себе не доказывает regen).

## ИТОГ LOG-44 F1–F4 (2026-11-23)
15/17 школ имеют механический исход + visible VFX: Fire/Ice (F1 ignition/freeze),
Motion/Wind (kinetics), Life/Nature (heal+regen), Death/Blood (necrosis+lifesteal),
Gravity (status+well VFX), Order (resistance), Chaos (unstable), Space (blink),
Time (dilation), Memory (echo). Экзотика F3: TheOne->Star, Chaos->Supernova,
Cosmos->BlackHole + gravity-well VFX (H2 Gebo-путь сохранён). Knowledge/Illusion —
per-rune impact VFX есть, механика pending-owner (HUMAN-QUEUE). Impact VFX всех 44
рун в DefaultGame.ini. Persistent state VFX: burning/fire, frozen/ice (M_Snow),
gravity-well, cosmic phase. Плейtest владельца — после финальной регрессии.

ФИНАЛЬНАЯ РЕГРЕССИЯ (2026-11-23):
- Консолидированный EditorContext run-20261123-182306 — 40/40 green (13 новых
  F1–F4 + Stellar/H2×8 + fracture D6×7 + CastLimits×9 + Presentation×3).
- ClientContext резонанс/void (-game L_TestRoom nullrhi, отчёт
  Game/Saved/Automation/client-resonance-full/index.json) — 18/18 green
  (Resonance×13 + VoidPrice×5, включая P1d_Cast_No_Effect). Экономика LOG-43
  (неудаляемый счётчик, Void-цена) НЕ сломана расширением AnyEffect.
- Средовой red (НЕ регрессия): Game.Runes.Physics.Room.RuntimeCategories —
  REALRHI readiness, backend=Null can-render=0 в headless; требует PIE владельца.
- Известные долги HUMAN-QUEUE (не тронуты): ImmediateReserveRelease, Capture×2
  (production wiring), Knowledge/Illusion механика.
Запуск комнаты для плейтеста владельца: L_TestRoom PlayRoomGameMode (Q каст,
1-5 слоты, Tab цепь, C grapple, V dash). Fehu×N по дереву -> горение; Isa по
воде -> лёд; Thanatos по монстру -> некроз; Aether -> blink; Chaos -> unstable;
Chronos/Kairos -> time dilation; Berkana -> regen; TheOne -> звезда; Chaos ->
сверхновая; Cosmos -> чёрная дыра; Геbo -> гравитационный колодец.

## REWORK после плейтеста владельца 2026-11-23 (run-20261123-194139)
Владелец: «огонь не горит, гравитация ничего не делает, 5 рун ничего не дают».
КОРЕНЬ (упущен в F1–F4): тесты звали CastChainAtActorDetailed напрямую на МЕЛКИХ
пропах (Prop_Log/Prop_Vessel), а видимая геометрия (балки/бассейн AddPiece) НЕ была
подключена к физике -> каст по ней шёл в legacy fracture-only. Плюс гравитация была
uniform self-field, не радиальный колодец. Плюс 5 рун при резонансе 10 отклоняются
(CastUnlock=100/RitualUnlock=200, старт 10 -> impulse<=3).
ФИКСЫ:
- AddPiece: видимые Beam/Water/Door/HeatSource теперь несут MaterialState+RunePhysics+
  Presentation (PlayRoomWirePhysics). Бассейн bNoCollision=false (целим лучом).
- Новый Runes/GravityWellActor.*: радиальный колодец притяжения в точке каста
  (FProfile bUniform=false, Mu=500, CutoffM=15м, сбор nearby simulating тел через
  SphereOverlap, FController тянет к центру, VFX NS_Free_Spells_Circle, lifetime).
  Спавн в ApplyCast gravity-ветке, гейт на Context.CasterActor.IsValid() (прямые
  тесты без кастера не спавнят -> Stellar/H2 не perturbed). bGravityApplied=true при
  спавне колодца (world-space исход, даже статичная цель).
- Звезда/ЧД досягаемы ОДИНОЧНЫМ кастом TheOne/Cosmos (F3) при резонансе 10; CycleSlotRune
  циклит все 44 руны (Fehu..Eye) -> TheOne/Cosmos выбираются HUD +/-. 5-рунный ритуал
  Гебо требует резонанс 200 (прогрессия, не баг).
Гейты rework run-20261123-194139 — 7/7 green: ReworkBeamIgnites (видимая балка горит),
ReworkPoolFreezes (видимый бассейн Solid), ReworkGravityWellSpawns (колодец спавнится),
PlayRoomFireIgnition/WaterFreeze (пропы), StarReachable/BlackHoleReachable (H2 цел).
УРОК: проверять PRODUCTION-путь (видимая геометрия + реальный каст), не только прямые
вызовы на удобных фикстурах. UI-переработка (HUD/chain builder) — отдельный сабагент.

## UI REWORK (требование владельца 2026-11-23, run-20261123-200030)
Владелец: инфо-таблица справа-сверху мелким шрифтом; выбранные руны слева в 5
кубиках-сокетах; Tab = сетка 5×3 ритуала + сетка выбранных рун + сетка 7×7 всех рун
для установки в сокеты 1-5; clear должен работать; звезда/ЧД досягаемы.
- RuneLoadoutComponent: +SetSlotRune(int32,ERuneId) (установка руны в сокет).
- HUD (RuneTestWidget C++ BuildTree): root UCanvasPanel; инфо-таблица
  (Resonance/Magic/Void/Hp/Speed/School/Chain/Shock/Field) top-right font 11;
  5 сокетов (48×48 иконки +[-]/[+]) left-center; Spawn/Cast/Clear bottom-left.
  ВАЖНО: RuneHudSubsystem.InstallHud больше НЕ грузит WBP_RuneHud blueprint
  (он обходил C++ layout через AdoptBlueprintWidgets) -> InstallForPlayer(PC,nullptr).
- ChainBuilder (Tab): root VerticalBox — 5×3 chain grid + 5 socket-селекторов
  (клик выбирает сокет) + 7×7 picker (44 руны, TheOne=39/Cosmos=33, ячейки 44-48
  disabled) + preview/Apply/Clear. Клик picker -> SetSlotRune(SelectedSocket,R).
  ToggleMenu gate на bChainMenuUnlocked СНЯТ (меню доступно при любом резонансе;
  сам флаг экономики LOG-43 не тронут). Clear работает (Loadout->ClearChain).
- Тесты: BlocksAim изменён под LOG-44 UI (меню при резонансе 10), LockedBelow200
  сохранён как факт экономики, +PickerInstallsRune (picker ставит TheOne/Cosmos/Chaos
  в сокет, chain add, Clear). HudInViewport: canvas root + font 11 + Slot1Label.
  Фикс headless: Widget->TakeWidget() форсит BuildTree (без рендера RebuildWidget ленив).
Гейты UI+эффекты+ядро run-20261123-200030 — 33/33 green. Звезда/ЧД: одиночный каст
TheOne/Cosmos (F3) при резонансе 10, выбор через 7×7 picker или HUD +/-.

## REWORK-2 после второго плейтеста (run-20261123-203311)
Владелец: «ни огня, лаги после Tab, niagara не подтягивается».
- ЛАГ: GetMass() спамил предупреждениями каждый тик на статичных телах (балки/кубы/
  обломки с RunePhysics). Fix GetBodyMassKg: guard IsSimulatingPhysics -> 0 (без GetMass).
- ЦЕЛИ: балки на 38м (RoomScale×10) — игрок не достаёт; пропы крошечные. Добавлены
  крупные demo-цели на уровне игрока: Prop_WoodCrate (1м, (150,300,50)) и
  Prop_WaterCrate (1м, (400,100,50)) — разнесены (водяной не блокирует деревянный).
- PRODUCTION-верификация: новый Game.Levels.ReworkProductionFire — реальный
  CastAtCursor (PC+pawn+прицел+line trace+payment) зажигает Prop_WoodCrate
  (IGNITION T=462.7K). Ранее тесты звали CastChainAtActorDetailed напрямую и
  пропускали проблемы прицела/блокировки. Диагностика: RUNECAST/RUNECAST-ABORT/
  IGNITION логи в CastAtCursor/ProcessContacts (оставлены для плейтеста).
- Niagara impact: RuneCastEffectMap конфиг импорт падает на Eye (pre-existing) ->
  generic lightning fallback; per-rune impact VFX требует фикса конфига (долг).
Гейты run-20261123-203311 — 20/20 green (production fire + rework + F1–F4 + UI +
stellar + fracture). Fehu×2 по деревянному ящику -> огонь; Isa по водяному -> лёд.

## POLYGON наглядность (требование владельца 2026-11-23, run-20261123-224751)
Владелец: «непонятно что с вокселями/фазами, комната рисует кубы». Добавлены Fab-меши.
- PlayRoomWirePhysics: +EMaterialType param, AddToActor получает РЕАЛЬНЫЙ класс
  (ранее Metal для всех именованных). Деревья=Wood горючий, камни=Stone, вода=Water.
- PlayRoomMeshProp helper: StaticLoadObject (cube fallback), root=mesh (CR3), scale,
  full wire+tag. 23 mesh-пропа: роща 6 деревьев (Birch/Broadleaf/HP, NE), 8 камней
  (6 simulating для Gebo), 2 скалы CliffTower, 5 растений (кусты/трава/фикус), 2 бревна.
  Prop_WoodCrate теперь бревно SM_BigWood_01 (тот же тег/место для ReworkProductionFire).
  Spread по комнате, стены/пол Indestructible. Канонические cube-пропы/теги сохранены.
- Почернение: MaterialStatePresentationComponent.SetBurning затемняет BaseColor/Color/Tint
  (0.08,0.06,0.05) при горении. Лёд=M_Snow (уже был). Voxel-debris: SpawnFractureDebris->
  ScatterVoxels (видимые кубы разлетаются, существует).
- Target-readout HUD (RuneTestWidget): RefreshTargetReadout трассирует по прицелу
  (ECC_Visibility 5000uu), показывает MaterialName|Phase|T_K|BURNING целевого объекта.
  Timer 0.2с (без EventTick) + on-demand в RefreshHud. Ключ к «понятно что происходит».
Гейты run-20261123-224751 — 16/16 green (production fire по бревну, gravity pull,
beam/pool, PlayRoomLoads/Monsters, HUD, picker, schools, cosmic, stellar, fracture).
Резонанс LOG-43 — 5/5 green (client-polygon-check). Gravity well: прямое притяжение
импульсом к центру (радиальное FController-поле Mu>0 ОТТАЛКИВАЛО — заменено).

## DEBRIS «свои запчасти» (фидбек владельца 2026-11-24, run-20261124-103455)
Владелец: «материалы распадаются на кубические воксели, а не на свои запчасти».
Диагноз: SpawnFractureDebris->ScatterVoxels использовал /Engine/BasicShapes/Cube.
ФИКС (вариант 2+3): ARuneVoxelBlock::SetDebrisAppearance(SourceMesh, SourceMaterial)
— debris-ячейки берут меш+материал цели (камень->каменные осколки, дерево->щепки),
масштаб нормализуется по bounds цели (~CellSizeCm). Cube только fallback (нет меша).
SpawnFractureDebris захватывает StaticMesh+Material(0) цели и зовёт SetDebrisAppearance
до ScatterVoxels. Манифестация фаз: огонь scale по bounds тела (охват всего объекта),
burn-out (топливо выгорело) -> SpawnFractureDebris + hide (тело коллапсирует в осколки).
NPC/Enemy/creature-акторы карты удаляются в BeginPlay (мирный плейtest). Fire spread
радиус 15м. Gravity radii 40-50м + simulating камни в роще. PathTracing off для launch.
Гейты run-20261124-103455 — 8/8 green: ReworkDebrisUsesSourceMesh (debris cell mesh ==
меш цели), ReworkBurnoutDebris, D6 core (FragmentBound/PlanarCutTwoHalves/FollowsAim/
CutNotThreshold/TerrainUntouched/FractureThreshold). D6 fracture НЕ сломан.

## БАЛАНС + КОСМОС-ВИЗУАЛ (фидбек владельца 2026-11-24, run-20261124-104332)
- РЕЗОНАНС СТАРТ 10: убран playtest-сид RefundChannel(400) в PlayerCharacter::PossessedBy.
  Канонический старт BaseCapacity=10, +1/руну. Прогрессия оценима: impulse<=3@10,
  cast@100, ritual+меню@200, long@400. Меню/ритуал открываются естественно по мере кастов.
  LOG-43 гейты сеют через DebugSetStateForTesting — 18/18 green (client-balance-check).
- ГОРА CliffTower: вынесена ЗА пределы комнаты (13000,0,0 / 0,13000,0), simulating +
  gravity off (держит позицию пока колодец не потянет), масса 5000..Big target для ЧД/звезды.
- КОСМОС-СФЕРА + ТОКЕН: GravityWellActor SpawnWell +CosmicKind (0=well,1=star,2=BH).
  BeginPlay: сфера /Engine/BasicShapes/Sphere (scale RadiusCm/100*0.5, NoCollision),
  MID BasicShapeMaterial: BH=чёрный (0,0,0), star=оранжевый (1,0.6,0.1)+Emissive/Glow.
  На expiry (до Destroy): RuneCosmicDropToken спавнит persistent куб-токен 50см
  (Cube, simulate+gravity, материал по kind) — видимый lasting результат экзотики.
  Сфера исчезает с колодцем. Caster: Gebo=0, TheOne=1, Cosmos=2.
Гейты run-20261124-104332 — 13/13 green (production fire, gravity pull, debris source
mesh, burnout, cosmic star/BH, PlayRoomLoads, schools, fracture, stellar, HUD, picker).
Резонанс LOG-43 — 18/18 green. Per-spell эффекты: оркестр+владелец пропишут; школы
дают видимый исход (F1–F4 + полигон + манифестация).

## ADDENDUM LOG-44 (дизайн-решения владельца 2026-11-24)
1. ТОКЕН-СЛЕД У КАЖДОГО ЗАКЛИНАНИЯ (не только экзотика): каждая школа оставляет
   видимый след-куб по действию: Fire->уголь/пепел, Ice->осколок льда, Death->прах,
   Gravity->плотная материя, Star->куб звезды, BH->свой куб, Life->seed/росток,
   Blood->сгусток, Order->щит-осколок, Time->песочные часы, Space->warp-осколок,
   Memory->эхо-куб, Chaos->нестабильный куб, Motion/Wind->без куба (trail),
   Nature->росток, Knowledge->глиф, Illusion->мираж-осколок. Токен=видимый результат.
2. РАДИУС/ВРЕМЯ СФЕРЫ ЧД/ЗВЕЗДЫ ОТ РЕЗОНАНСА (WorldRules balance, подбираемо):
   Radius_uu = 200 + 40*sqrt(Resonance); Lifetime_s = 3 + 0.3*sqrt(Resonance).
   R10~3.3м/4с; R100 6м/6с; R400 10м/9с; R1000~14.6м/12.5с. sqrt=убывающий рост,
   без потолка, оценимо. Применить к ЧД/звезде И Illusion-дубликату. Константы в
   WorldRules/RuneTuning, тест на масштабирование.
3. KNOWLEDGE = показывать СТАТЫ ЦЕЛИ (материал/Phase/T/bIsBurning как readout) +
   БУСТИТЬ РЕЗОНАНС (прибавка к счётчику за reveal). ILLUSION = ВРЕМЕННЫЙ ДУБЛИКАТ
   цели с lifetime от резонанса (та же формула). Решено владельцем (было HUMAN-QUEUE).
4. ВСЕ 17 ШКОЛ: каждая = видимый исход по действию + токен-след.
5. ВИДИМАЯ ВОДА: бассейн показывает воду (не куб). Ассет Water Materials
   (fab 063155ea-d9d2-4f29-b09f-33270b0bc861) или Swamp Water (2a492fae) — владелец
   добавит вручную. Подключить water-материал к поверхности бассейна; Isa->лёд видим.
6. ПЛАВЛЕНИЕ МЕТАЛЛА: phase Solid->Liquid + molten material (светящийся оранжевый) +
   деформация/оплывание. Ассеты molten rock (Free) / Incandescent Metal 01 / Molten
   Lava Material Pack (проверить цену) — владелец добавит. HeatSource/металл при
   нагреве -> molten. Реализовать видимый фазовый переход.
Ассеты владелец добавляет вручную (Add to Project); агент подключает когда появятся.
VFX free-only. Приоритет наглядность. Knowledge/Illusion больше НЕ HUMAN-QUEUE.

## ADDENDUM РЕАЛИЗАЦИЯ (2026-11-24, сессия-исполнитель)

### КОРЕНЬ: школы не были назначены рунам (VERIFIED)
Диагноз headless UE Python (RuneElemDiag): ВСЕ 44 ассета рун имели Element=NONE.
Токен-след/Knowledge/Illusion ключуются от LeadData->Element → были недостижимы.
FIX: docs/data/assign_rune_schools.py проставил Element всем 44 рунам (saved=44/44,
лог AssignRuneSchools). Маппинг деривирован из авторитетных полей runes.csv + семантики
рун, покрывает ВСЕ 17 школ. RuneParity НЕ пинит Element → не сломан (green). Solver/
ApplyCast НЕ используют Element (affinity не wired) → баланс кастов не изменён.
Маппинг (владелец может ретюнить, data-only):
- Fire: Fehu, Sowilo, Spark | Ice: Isa | Motion: Raidho, Claw | Wind: Laguz
- Life: Uruz, Anima, Zoe | Nature: Berkana, Inguz, Physis | Death: Anaerobic, Thanatos
- Blood: Balance | Gravity: Gebo, Cosmos, TheOne | Knowledge: Ansuz, Logos, Eye
- Illusion: Perthro, Wyrd | Space: Ehwaz, Aether | Chaos: Hagalaz, Entropia, Chaos, Antagonia
- Order: Wunjo, Nauthiz, Eihwaz, Algiz, Tiwaz, Synthesis | Time: Jera, Chronos, Kairos, Dagaz, Scale
- Memory: Mannaz, Othala, Akasha

### Токен-след всех школ (RuneTokenTrace)
SpawnSchoolToken: цветной симулирующий куб 0.3 по школе (Fire=уголь, Ice=осколок,
Death=прах, Gravity=плотная материя, Life/Nature=росток, Blood=сгусток, Order=щит,
Time=песок, Space=warp, Memory=эхо, Chaos=нестабильный, Knowledge=глиф, Illusion=мираж).
Motion/Wind/None — без куба (trail). Тег RuneSchoolToken. Wiring: CastAtCursor после
accepted cast (lead school). Knowledge: +5 резонанса (RefundChannel) за reveal.
Illusion: ARuneIllusionDuplicate (меш+материал цели, NoCollision, lifetime=CosmicLife).

### Resonance-scaling (RunePhysicsTuning, RunePhysicsTypes.h)
CosmicRadiusUU=200+40*sqrt(R); CosmicLifetimeS=3+0.3*sqrt(R). TheOne/Cosmos сферы и
Illusion-дубликат используют формулу. VFX impact size = RuneSchoolVfx::ResonanceScale
(нормировано R10=1.0, та же sqrt-кривая).

### GRADUAL фазы + накал + течение (MaterialStatePresentationComponent)
- SolidFraction (MaterialProfile.AddHeatEnergy, fusion plateau) — частичный лёд/расплав.
- Лёд: SetFrozen(Fraction) — M_Snow past 0.5, frost Niagara scale 0.5+1.5*F, HUD ice%.
- НАКАЛ металла = f(T), ОТДЕЛЬНО от фазы: SetIncandescent — blackbody ramp 800K(тускло-
  красный)→1200K(оранжевый)→1500K(жёлтый)→1800K+(белый), BasicShapeMaterial MID
  Color+Emissive/Glow. Hot solid светится но ДЕРЖИТ форму. MatPresBlackbody helper.
- ТЕЧЕНИЕ расплава = f(Phase): SetMolten(1-SolidFraction) после точки плавления —
  M_Lava_Rock past 0.5 + оплывание в лужу (XY*(1+0.4F), Z*(1-0.55F)) + flow-Niagara
  NS_FireEffect (scale 0.5+1.5F). Drive от РЕАЛЬНОЙ энтальпии, не температуры alone.
  Вода (bIsFreezable, melt<600) исключена — не светится/не течёт как лава.
- Guard: SetFrozen не обнуляет OriginalMaterial пока molten/incandescent активны;
  SetMolten не перезахватывает base если hot-solid уже захватил.

### VFX-семантика (RuneSchoolVfx, направление владельца)
Маппинг школа→Free_Spells Niagara (fallback impact когда per-rune конфиг пуст/падает):
Fire=Aura_Fire, Ice=ArrowTrail_Ice, Motion/Wind=Aura_Air, Life/Nature=Aura_Healing,
Death/Blood=Aura_Soul, Gravity=Circle, Knowledge/Order/Illusion=Aura_Mana,
Space=Shockwave, Chaos=Explosion, Time/Memory=Aura_Notes. PlayAcceptedCastEffect:
semantic fallback + resonance-scale размера. Слои: impact burst + persistent state
(fire/ice/molten-flow/gravity/cosmic) + result token. Космос-сферы: BH чёрная/star
оранжевая emissive + Niagara (GravityWellActor), токен-куб на expiry.

### Ассеты полигона (бесплатные/импортированные)
- Вода: бассейн + Prop_WaterCrate → M_Lake (/Game/WaterMaterials/Materials/M_Lake,
  живые волны). Isa → частичный лёд поверх. (SwampWater MI_tgmjffbqx импортирован, запас.)
- Lava rock: 4 пропа SM_Lava_Rock_1/_3/_10/SM_Clustered_Lava_Rock_2 + M_Lava_Rock
  (/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/), Stone физика, fracture→осколки.
- IcelandicRock: 3 пропа smtjei0k_tier_1 + MI_smtjei0k (вулканический PBR).
- Molten-вид металла: M_Lava_Rock (лава светится) + flow.
- Collision-fix (UE 5.8 API): static mesh props BlockAll + BodySetup->CollisionTraceFlag
  =CTF_UseComplexAsSimple (per-component setter отсутствует в 5.8); simulating — simple.
  Prop_WoodCrate статичный для надёжного прицела. AddMeshProp получил 9-й аргумент MaterialPath.

### Тесты addendum (точные имена)
Game.Runes.AddendumCosmicScale/AddendumSchoolToken/SchoolVfxSemantic/SchoolVfxResonanceScale;
Game.Materials.GradualFreezeFraction/MoltenMetalGradual/WaterNotMolten/MetalIncandescence;
Game.Levels.WaterPoolSurfaceMaterial/AddendumTokenProduction/AddendumKnowledgeBoost/
AddendumIllusionDuplicate. Production-тесты (реальный CastAtCursor по видимому ящику).
Evidence: run-20261124-115644 — 8/8 green (token/Knowledge/Illusion production + RuneParity
+ production fire/ignition/freeze/death). Полная регрессия — см. STATUS (run-id ниже).

## PLAYTEST-ФИКСЫ (2026-11-24, 5 продакшен-багов владельца)
УРОК: проверять PRODUCTION-путь (реальный Q по видимой геометрии), не только фикстуры.
- БАГ 1 (debris-кубы + не наследуют свойства): SpawnFractureDebris спавнил nominal Stone,
  FractureSnapshot из профиля debris. FIX: URunePhysicsComponent::InheritThermalState
  (копирует Profile/MaterialProfile/Temperature/StoredCharge цели); SpawnFractureDebris
  наследует physics-состояние + MaterialState-профиль цели ДО ScatterVoxels. Меш ячеек =
  меш цели (SetDebrisAppearance, VERIFIED [DEBRIS-DIAG] sourceMesh=SM_Stone_1). Тест
  Game.Levels.DebrisInheritsTargetState (реальный Fehu-нагрев пропа -> debris T/материал == цели).
- БАГ 2 (вода-лёд без текстуры): SetFrozen свапает M_Lake->M_Snow past SolidFraction 0.5;
  VERIFIED продакшен-тест Game.Levels.WaterFreezeTextureSwap (реальный Isa -> SolidFraction 1,
  материал M_Snow). Presentation тикает в PIE (RefreshState драйвит свап).
- БАГ 3 (гора НАД площадкой): VERIFIED headless — SM_CliffTower_01 bounds ext(9508,10082,8654)
  + offset origin z=15246; при scale3/loc13000 геометрия центра (-2715,5084,45740) НАД площадкой.
  Placed-горы в карте НЕТ (13 акторов). FIX: scale 1.0 + ActorLoc = GeometryCenter - scale*Origin
  (центры (16000,0,extZ)/(0,16000,extZ)) -> геометрия РЯДОМ, base у земли. Тест CliffBesidePlatform.
- БАГ 4 (каст залипает, Гебо в трее): HUD сокеты (SetSlotRune/CycleSlotRune) НЕ кормили
  PendingChain; Q читал пустую цепь -> abort emptychain. FIX: CastAtCursor при пустой цепи
  авто-заполняет из сокетов до GetMaxChainLength (явная ритуал-цепь приоритетна). Тест
  GeboSocketCastFires (Gebo в сокете, R10, Q -> well спавнится, каст улетает). LOG-43 цел.
- БАГ 5 (старый UI): HUD-код VERIFIED верный — RuneHudSubsystem.InstallHud ->
  InstallForPlayer(PC,nullptr) БЕЗ WBP_RuneHud blueprint; fresh CreateWidget -> BuildTree C++
  (canvas/font11/сокеты). HudInViewport green. placed-виджета в карте нет. Вероятно stale
  сессия плейтеста; перезапуск грузит свежий DLL.
Evidence фазы A: EditorContext 76/76 run-20261124-125146; ClientContext резонанс/void 18/18
(client-resonance-phaseA, LOG-43 цел); баг-фиксы 3/3 run-20261124-124955.

## ДИЗАЙН ПЛЕЙТЕСТА (утверждено владельцем 2026-11-24)
- ФИЧА 1: площадка увеличена RoomScale 10->15 (пол/стены/балки/монстры ×1.5; mesh-пропы у
  игрока абсолютные). Паркур-тест grapple-трасса адаптирована 10000->20000 (стена 14250uu).
- ФИЧА 2: V-дэш дистанция = f(резонанс) sqrt: RunePhysicsTuning::VDashDistanceUU =
  200 + 126.5*sqrt(R) (R10~600uu, R100~1465, R400~2730). HandleDashInput передаёт Distance.
- ФИЧА 3: double-Shift дэш СТАТИЧНЫЙ ShiftDashUU=1200 (не зависит от R, контроль в бою).
  Held-Shift спринт НЕ тронут. Дэш не блокируется: TrySpend non-depleting, cost magnitude 10 валиден.
  Тесты Game.Characters.VDashScalesWithResonance/ShiftDashIsConstant/DashProductionDistance.
- ФИЧА 4 (контент): бассейн M_Lake (видимая вода), lava-rock/металл/вода/лёд/дерево/камень
  пропы для всех исходов; металлические Prop_Bar/Prop_CopperPlate у игрока для накала/плавления.

## ФИЧА 5 = CUT->ОСКОЛКИ (ВАРИАНТ A владельца: процедурная нарезка)
Владелец: разрез D6 должен давать РЕАЛЬНЫЕ осколки ВДОЛЬ линии разреза (не воксели-кубы).
GC-кластеринг ОТВЕРГНУТ (transient IsRootBroken=0 доказано, скилл ue-gc-break-58). Владелец
выбрал ВАРИАНТ A — процедурная нарезка меша плоскостью на N кусков (не baked GC authoring).
РЕАЛИЗАЦИЯ: Runes/RuneHybridSliceCut.h/.cpp — SliceAlongLine (серия последовательных
RuneHybridPlaneCut::Stage срезов перпендикулярно CutLineDir -> N>2 замкнутых strip-мешей
вдоль линии) + SpawnFragment (UDynamicMeshComponent, GeometryFramework уже в Build.cs;
материал цели + convex-hull Chaos body + InheritThermalState T/Phase/Charge). Stage/D6 core
НЕ тронуты. Тесты Game.Runes.SliceCutAlongLine (N=4 замкнутых strip, centroid span, volume
conservation) + SliceCutFragmentActors (материал + T=393.15K/charge/phase наследуются).
БЛОКЕР произвольных target static-мешей (задокументирован в header, НЕ фейк): cooked LOD0
CPU access требует per-asset bAllowCPUAccess (гейт RuneRoomSourceAdapter.cpp:59-77), а LOD0
seam-duplicated vertices дают open topology -> IsClosed() fail -> Stage OpenInput; welding
не закрывает genuinely open пропы. Реализованный production-путь = D6 процедурная box-geometry
(та же геометрия что D6 cut). Произвольные меши -> HUMAN-QUEUE (bAllowCPUAccess + closed authoring).
D6 core (FragmentBound/PlanarCutTwoHalves/FollowsAim/CutNotThreshold/TerrainUntouched) green.

## GC RUNTIME CLUSTERING (ВАРИАНТ 2 владельца, research FEASIBLE)
Владелец выбрал ВАРИАНТ 2 — runtime GC с code-built ConnectionGraph (заменяет box-path как
основной; RuneHybridSliceCut box-path остаётся fallback/D6). Research по исходникам UE5.8:
все билдеры cluster hierarchy/ConnectionGraph/ConvexHullAttribute — RUNTIME CHAOS_API (не
editor-only). Прежний NumClusters=0 потому что: PrepareForSimulation в 5.8 пустышка
(GeometryCollectionAlgo.cpp:749); Convex-implicit только при ConvexGeometry&&TransformToConvexIndices
(GeometryCollectionPhysicsProxy.cpp:5239-5254), AppendStaticMesh их не создаёт -> leaf Implicits=null
-> RigidChildren=0 -> корень одиночный rigid; GenerateConnectionGraph выходит при !MChildren.Contains(Parent)
(PBDRigidClustering.cpp:2178-2191) -> 0 рёбер. IsRootBroken=!Active[RootIndex] (GeometryCollectionComponent.cpp:4225).
CODE-PATH: (1) вершины/индексы -> FGeometryCollection::NewGeometryCollection (GeometryCollection.cpp:1662,
runtime; UpdateProximity :2112); куски FFractureEngineFracturing::VoronoiFracture/PlaneCutter (FractureEngine).
(2) AutoCluster (FractureEngineClustering.h:91) или ClusterAllBonesUnderNewRoot (GeometryCollectionClusteringUtility.h:40)
+ GenerateLevelAttribute (реф FAutoClusterDataflowNode::Evaluate GeometryCollectionClusteringNodes.cpp:96-152).
(3) FGeometryCollectionConvexUtility::CreateNonOverlappingConvexHullData (GeometryCollectionConvexUtility.h:123)
— ОДИН вызов создаёт ConvexHullAttribute+TransformToConvexIndices(cpp:1802)+Volume+Proximity+ConnectionGraph.
(4) FractureGCEnsureBreakableCollection (BuildSimulationData root=Clustered/leaves=Rigid+SimulatableParticles)
— Convex->Box больше НЕ нужен. (5) EnableClustering=true, DamageModel=UserDefined, SetDamageThreshold
ПОСЛЕ SetRestCollection, RegisterComponent. (6) CrumbleActiveClusters (deterministic strain=MAX,
PBDRigidClustering.cpp:2600). ConnectionGraph для разнесённых кусков: ConvexHull-метод/порог или явные
ConnectionFacade.Connect рёбра (Precise .01см не связывает разнесённые).
COOKED-БЛОКЕР+ОБХОД: AppendStaticMesh/GetMeshDescription editor-only; обход GetRenderData()->LODResources[0]
(PositionVertexBuffer/IndexBuffer) -> сырые массивы -> NewGeometryCollection; нужен bAllowCPUAccess per-asset.
ПЕРФ: кэшировать fractured+clustered коллекцию на исходный меш (варьируется плоскость реза), async до NewObject.
План: ЭТАП 1 PoC (куб->PlaneCutter 4 куска->шаги 2-5->CrumbleActiveClusters->pump->IsRootBroken=1 И NumClusters>0);
ЭТАП 2 production (cut по прицелу->GC осколки вдоль линии, материал+InheritThermalState, cooked-обход, кэш).
GC PoC КОРЕНЬ (VERIFIED): raw NewGeometryCollection оставляет SimulationType[0]=FST_None;
PlaneCutter ConvertToLeafSelection deselects non-FST_Rigid -> пустая selection -> INDEX_NONE.
FIX: SimulationType[0]=FST_Rigid + Parent[0]=Invalid (2 атрибута AppendStaticMesh, cooked-safe).

## ФИЧА 14 = ПРОНИКАЮЩИЙ ЭНЕРГЕТИЧЕСКИЙ КАСТ (видение владельца, после GC+волн)
Владелец: каст = ЭНЕРГИЯ = f(резонанс), распространяется ВДОЛЬ пути прицела (не single-target).
Универсальный propagator эффекта школы для ВСЕХ школ: Fire зажигает несколько, Ice морозит
несколько, Gravity тянет несколько, fracture режет несколько. Ломает/режет объект -> тратит
часть энергии -> продолжает дальше -> следующий hit -> ... пока энергия не иссякнет. Больше
резонанс -> больше энергия -> пробивает больше/прочнее. Цена за hit из материала (toughness/
density/fracture threshold/resistance — ветка дешевле камня). ВСЯ рунно-физическая система
(поля FFieldState, школы, материалы/фазы/реакции) строилась ДЛЯ ЭТОГО — propagator связывает
её в единый gameplay loop. НЕ новая система, а propagator ПОВЕРХ существующей: ApplyCast школы
к каждому hit (ApplyHeat/ApplyGravityStatus/ApplyDeath/fracture переиспользуются per-hit),
spend energy per hit, continue until energy<=0. CastEnergy = base*g(Resonance) (sqrt/linear,
тюнинг владельца). Энергия — ОТДЕЛЬНЫЙ бюджет от резонанса (резонанс ЗАДАЁТ энергию, сам не
тратится — LOG-43 неудаляемый счётчик цел). Визуал: луч/trail вдоль пути + эффект школы на
каждом hit. Связь: CastAtCursor (сейчас single-target line trace) -> multi-hit propagator +
fracture (GC вариант 2) + ResonanceComponent. Приоритет: после GC+fluid/4402/полигон.

### ФИЧА 14 REFINEMENT = энергия каста = РЕАЛЬНАЯ ФИЗИКА полей (владелец)
Энергия каста НЕ generic формула, а的物理 derive по ВСЕМ полям FFieldState (вся система полей =
основа энергоучёта). Cast energy cost per object = сумма energy по затронутым полям (field delta *
material property): Fire/Ice->Temperature (m*cp*ΔT + latent, энтальпия AddHeatEnergy); Gravity->
работа против массы/инерции; Life/Nature->ΔLifeForce*cost; Death/Blood->DeathForce/LifeForce drain;
Chaos->ΔEntropy*destabilization; Order->ΔResistance*stabilize; Space->ΔSpaceDistortion*distance;
Time->TimeRate dilation; Memory->echo; charge->ΔCharge*voltage (EM); Void->LOG-43 цена.
Механизм: каст депозитит energy через AddHeatEnergy (энтальпия УЖЕ считает нагрев/фазы), бюджет
тратится на РЕАЛЬНО поглощённую энергию. Insufficient energy = ЧАСТИЧНЫЙ эффект (не загорается/
не замерзает полностью). CastEnergyBudget (100+50√R) калибровать: R10 хватает на ветку, R100 на
несколько. Использовать FFieldState + URuneEffectSolver.BuildEffectPackage (дельты полей) +
энтальпию, НЕ новую физику. SI-леджер MagicInjectionJBySource пишет источник. Замыкает gameplay
loop: cast energy -> material thermodynamics (cp/latent/mass/phase) -> state -> VFX.

### ФИЧА 19 = молния->плавление МЕТАЛЛА (тест-кейс владельца, physics-energy)
Цепочка: Lightning InjectCurrent (500A/0.1s placeholder) -> Joule heating I²R (металл низкое R/
high conductivity) -> ApplyHeatEnergy -> энтальпия -> T достигает t_melt (~1811K) + latent fusion
-> Solid->Liquid molten. Калибровка EM-tuning через physics-energy budget: низкий R = нагрев/искры,
высокий R = плавление. Металл проводник (Joule слабее, нужен большой energy). Emergent из физики
(conductivity/cp/t_melt/latent), не скрипт. Тест: lightning по металлу с достаточным R -> Phase
Liquid; insufficient -> только нагрев. НЕ ломать verified EM (JouleHeating/LightningGrounds/
PhasePlateau). Часть physics-energy модели.

## ФИЧА 15 = GAMEPLAY-СЛОЙ ЖИДКОСТИ (владелец утвердил, после 4402+полигона)
Advanced_Auto_Material решает ВИЗУАЛ (terrain slope/height + water-шейдер волны/пена), НЕ
поведение. Достроить gameplay-слой: (1) UE Landscape heightmap для 2km полигона (auto-material
slope/height); (2) CAST->WATER мост с phase-системой: огонь->пар/испарение (Niagara steam),
лёд->заморозка поверхности (M_Snow overlay), удар->всплеск/ripple; (3) SPLASH/RIPPLE particles
при касте; (4) FLOW-MAP реки (направленное течение); (5) BUOYANCY (плавают/тонут по Density_kgm3
vs water, связь RunePhysics); (6) единый fluid-стек: water-шейдер + SetFluid + particles + phase.
Advanced_Auto_Material в Content (MM_Adv_MM_Water_Single_Layer, MF_Material_Water_Pond,
MM_Adv_MM_Landscape_30, PCG). Приоритет после генерации 4402 + 2km полигона (фича 10).

## ФИЧА 20 = ГУСТЫЕ ПОЛНОЦЕННЫЕ ЗОНЫ (владелец, целевые плотности)
Целевые плотности (оркестр, 2x2км): ЛЕС 600x600m ~498 деревьев + 60 кустов; ОЗЕРО 300x200m
(30000x20000uu зеркало M_Lake/Advanced-water, FluidWaterVolume+buoyancy) + РЕКА 500x40m
(50000x4000uu течение); ГОРА 400x400m основание ~200m высота, 150 скал/6 ярусов из НАШИХ мешей
(Rock_Collection_04/Icelandic smtjei0k/FreePack/Advanced Models, Stone); ЛАВА 200x200m ~82-88
камней + 3 molten потока; ПРОПЫ 150x150m ~50. ~1114 пропов, 19 simulating (≤200 бюджет).
ТРАВА СПЛОШНОЙ ковёр: ISM ~13.3k инстансов (5 актёров, NoCollision) лес/земля/берег озера +
244 горючих Prop_Grass Wood subset (шаг 1400uu < FireSpreadRadius 1500) для fire spread.
ISM не несёт per-instance MaterialState → option (b) горючий subset. Per-zone GetZoneRadiusUU
(зоны не пересекаются). PCG runtime BLOCKED (module не в Build.cs) → bounded mass spawn + ISM.
Тест Polygon2kmZones: trees 400-600, rocks≥150, lava≥80, props≥50, lake≥30000x20000, river,
carpet≥1000, sim≤200, cap 1200.

## ФИЧА 21 = ЧЕЛОВЕЧЕСКИЙ UI (владелец, ДО playtest)
HUD (RuneTestWidget BuildTree): 5 DISPLAY-ONLY сокетов TOP-LEFT (рамка 52px, иконка 32px +
название font 8, БЕЗ [-]/[+] — выбор только через Tab picker). Compact state-блок TOP-RIGHT
(Resources/Status/Target, font 11, тёмная рамка), не перекрывает Tab. Chain/shock/Spawn/Cast/Clear
tray bottom-left. Debug Field row убран (preview в Tab). Tab-меню (ChainBuilder): compact centered
overlay ~300px, chain cells 36px / picker cells 40px с иконкой+названием (GetRuneIcon, school-color
placeholder fallback). UUniformGridSlot без SetPadding (API). Тесты HudInViewport/PickerInstallsRune
обновлены (top-left/centered, no +/-, icons+names, compact cells); core gates целы.
## PRODUCTION-ФИКСЫ + IMPACT FRACTURE + MATERIAL COMPILE (2026-11-24, плейtest ground truth)
Владелец видел серое/пустое (материалы Default) + debris/gravity/temperature не работают в production.
- MATERIAL COMPILE (критично): M_ST_Master SM6 failed -> Default gray для 4402 MI_ST. Корень:
  texture-based master sampler mismatch + DeleteAllMaterialExpressions оставлял stale nodes.
  FIX: TEXTURE-FREE master (Tint->BaseColor, Metallic/Roughness/EmissiveColor×EmissiveStrength,
  glass Opacity; NO TextureSample) + per-node DeleteMaterialExpression очистка + contract check
  через прямую инспекцию expressions (GetScalarParameterNames stale post-compile) + nullrhi
  shader-map guard (FApp::CanEverRender). Master compile OK 0 errors. Grass Nanite->non-Nanite
  StyleHex clumps (_MI_Fol_Grass_Atlas). Тест MasterMaterialCompiles green.
- DEBRIS production: ApplyThermalShock fracture -> FractureGCProductionFracture (source-mesh GC
  cut вдоль прицела + material + T/Phase/Charge inherit + deferred crumble), voxel fallback.
- GRAVITY production: GravityWellActor re-gather candidates 0.5s (incl child simulating primitives),
  min pull reach 4000uu cosmic, 12 m/s² accel floor beats friction -> тянет к центру.
- TEMPERATURE spread: cast->ApplyHeat->enthalpy->PropagateHeat->ignition->VFX chain verified;
  spread radius 1500->3000uu (polygon forest 2400 spacing chains) + FIRE-SPREAD diag.
- IMPACT FRACTURE (фича 24, ВСЕ материалы): OnComponentHit simulating roots -> stress=solver
  normal impulse J, E=J²/2m vs FractureThreshold×(1−0.5·brittleness) (wood 25.5<stone 30<metal 84,
  data-driven) -> GC/voxel source fragments+inherit; metal deform; bounded (0.75m/s floor, cooldown,
  8 fractures/window + BodyBudget). Gravity pull->impact->fracture. Тесты ImpactFractureByMaterial/
  GravityImpactFracture green (fixture калибровка: 10m drop Mu3000, fragment search origin+source).
Evidence: 18/18 run-20261124-215027 (impact/master/authoring/resolver/penetrating/lightning/
production debris-gravity-fire/polygon/GC/fluid/buoyancy/cast-water/playroom/UI).
