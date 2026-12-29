# АНАЛИЗ: ЧТО НУЖНО ЗАРАНЕЕ ДЛЯ ЭТАПА 1

## Обязательные UE5-паттерны из дизайн-дока

### 1. Enhanced Input (не Action/Axis Mappings)
**Статус:** ✅ **УЖЕ ЕСТЬ**
- `IA_RuneSlot1..5` в Content
- `RuneInputRuntimeBindings.h/cpp` (113 упоминаний Enhanced Input в коде)
- Привязки: 1-5 → AddSlotToChain, Q → CastAtCursor

### 2. Subsystems вместо синглтонов
**Статус:** ✅ **УЖЕ ЕСТЬ**
- `UWorldSubsystem`: PhysicsRoomLifecycleSubsystem, RunePhysicsSceneSubsystem
- `UGameInstanceSubsystem`: RuneCaptureJournalSubsystem

### 3. GameplayTags вместо enum/bool для состояний
**Статус:** ❌ **НЕТ**
- Поиск `GameplayTag` → 0 результатов
- `EResonanceRejection`, `EMaterialType` — enum class
- Нужно: GameplayTags для статусов (Burning, Frozen, Stunned, Poisoned), event'ов (OnCastAccepted, OnOverload, OnSilentOneArrived)

### 4. Data Assets (UPrimaryDataAsset) вместо хардкода
**Статус:** ⚠️ **ЧАСТИЧНО**
- `DT_Runes` (DataTable) ✅
- Статы рун в `RuneEffects.h` — хардкод констант ❌
- Статы оружия, врагов — НЕТ ❌

### 5. GAS (Gameplay Ability System) — для статусов/баффов
**Статус:** ❌ **НЕТ**
- Build.cs не содержит `GameplayAbilities`, `GameplayTags`, `GameplayTasks`
- Нужно: для Burning (от Феу), Frozen (от Иса), Stunned (от парирования), Regeneration (от Уруз)

### 6. TObjectPtr/TSoftObjectPtr (не raw UObject*)
**Статус:** ✅ **УЖЕ ИСПОЛЬЗУЕТСЯ**
- 47 упоминаний `TObjectPtr` в Runes
- 8 упоминаний `TSoftObjectPtr` (AcceptedCastEffect, RunePresentationTable)

### 7. No Tick by default (bCanEverTick = false)
**Статус:** ✅ **ПОЧТИ ЧИСТО**
- 10 из 12 Actor/Component — `bCanEverTick = false` ✅
- 2 исключения: `RuneHybridConvexActor` (нужен для визуала) и `RuneVoxelBlock` (нужен для fracture) — оба валидны
- `ResonanceComponent` — `bStartWithTickEnabled = false` ✅ (tick включается только при активном статусе)

### 8. Enhanced Input в Config
**Статус:** ✅ **НАСТРОЕНО**
- `DefaultInput.ini`: `DefaultPlayerInputClass=/Script/EnhancedInput.EnhancedPlayerInput`
- `DefaultInputComponentClass=/Script/EnhancedInput.EnhancedInputComponent`
- 5 InputAction assets (IA_RuneSlot1..5, IA_CastRune) в Content
- `APhysicsRoomPlayerController::SetupInputComponent` — runtime bindings

---

## Что нужно добавить ПЕРЕД Волной 1

### A. GameplayTags + GAS инфраструктура

#### Зачем
- **Burning (Феу)**: DoT урон, распространение на соседей, гаснет в воде
- **Frozen (Иса)**: замедление, хрупкость (+урон от физики), тает от тепла
- **Stunned (парирование)**: inability to attack, движение ok
- **Regeneration (Уруз)**: HoT
- **Poisoned**: DoT, замедление
- **Electrified (молния)**: chain damage, металл усиливает

#### Что делать
1. Build.cs: добавить `"GameplayAbilities", "GameplayTags", "GameplayTasks"`
2. Config/DefaultGameplayTags.ini: создать базовые теги
   - `Status.Burning`, `Status.Frozen`, `Status.Stunned`, `Status.Regeneration`
   - `Event.Cast.Accepted`, `Event.Cast.Rejected`, `Event.Resonance.Overload`, `Event.SilentOne.Arrived`
3. `GameplayEffect` классы:
   - `GE_Burning` (DoT)
   - `GE_Frozen` (MovementSpeed -50%, Brittleness +0.5)
   - `GE_Stunned` (AttackSpeed -100%, MovementSpeed ok)
   - `GE_Regeneration` (HoT)
4. `AbilitySystemComponent` на `APlayerCharacter`, `AEnemyCharacter`

**Владелец файлов:** Я (не планировщики). Это инфраструктура.

### B. Data Assets для балансировки

#### Зачем
- Статы врагов (HP, скорость, урон, AI-параметры) должны жить в `.uasset`, не в C++
- Статы оружия (урон, скорость, вес) — тоже
- Константы рун (Fehu +10K, Isa -10K) — сейчас хардкод в `RuneEffects.h`, нужно вынести

#### Что делать
1. `URuneDataAsset : UPrimaryDataAsset`
   - `TMap<ERuneId, FRuneStats>` (Temperature, Charge, Velocity...)
   - Загружается в `URuneMatrix::BeginPlay()`
2. `UEnemyDataAsset : UPrimaryDataAsset`
   - `float Health, Speed, AttackDamage, DetectionRadius, AttackRange`
3. `UWeaponDataAsset : UPrimaryDataAsset`
   - `float Damage, AttackSpeed, Weight, Reach`

**Владелец:** Я (инфраструктура).

### C. Базовые компоненты для всех Actor'ов

#### Что нужно на всех
- `UAbilitySystemComponent` (GAS) — на Player, Enemy
- `UHealthComponent` — уже есть ✅
- `UResonanceComponent` — только на Player ✅
- `URuneCasterComponent` — только на Player ✅
- `URuneLoadoutComponent` — только на Player ✅

#### Новое
- `UStatusEffectComponent` — обёртка над ASC для упрощённого API
  - `ApplyStatus(GameplayTag, float Duration)`
  - `RemoveStatus(GameplayTag)`
  - `HasStatus(GameplayTag)`

**Владелец:** Я.

### D. PlayerCharacter blueprint-ready

#### Зачем
- Планировщики будут делать SwordComponent, EnemyComponent, TestRoomGameMode
- Им нужен готовый `APlayerCharacter` с Resonance, Loadout, Caster, Health, ASC

#### Что делать
1. `APlayerCharacter : ACharacter`
   - `UResonanceComponent* Resonance`
   - `URuneLoadoutComponent* Loadout`
   - `URuneCasterComponent* Caster`
   - `UHealthComponent* Health`
   - `UAbilitySystemComponent* AbilitySystem`
   - `UCameraComponent* Camera`
   - `USpringArmComponent* CameraBoom`
2. Enhanced Input bindings (уже есть в `RuneInputRuntimeBindings`)
3. Blueprint `BP_PlayerCharacter` в `Content/SangiusTerra/Characters/`

**Владелец:** Я.

### E. EnemyCharacter blueprint-ready

#### Зачем
- Планировщик C-группы делает `UEnemyComponent` (AI)
- Ему нужен готовый `AEnemyCharacter` с Health, ASC, меш

#### Что делать
1. `AEnemyCharacter : ACharacter`
   - `UHealthComponent* Health`
   - `UAbilitySystemComponent* AbilitySystem`
   - `USkeletalMeshComponent* Mesh` (уже от ACharacter)
2. Blueprint `BP_EnemyCharacter` в `Content/SangiusTerra/Characters/`

**Владелец:** Я.

---

## Итоговый чеклист

| ID | Компонент | Зачем | Владелец | Время |
|---|---|---|---|---|
| INF-01 | GAS + GameplayTags setup | Статусы (Burning, Frozen...) | Я | 2 часа |
| INF-02 | Data Assets (Rune, Enemy, Weapon) | Вынести балансировку из C++ | Я | 3 часа |
| INF-03 | UStatusEffectComponent | Упрощённый API над ASC | Я | 1 час |
| INF-04 | APlayerCharacter + BP | Готовая основа для Sword, Magic | Я | 2 часа |
| INF-05 | AEnemyCharacter + BP | Готовая основа для AI | Я | 1 час |
| INF-06 | Enhanced Input audit | bCanEverTick = false всюду | Я | 1 час |

**Итого:** ~10 часов (1.5 дня) перед запуском планировщиков.

---

## Альтернатива: минимальный путь

Если нужно запустить планировщиков СЕЙЧАС (без GAS):

1. **StatusEffects — через таймеры и делегаты**, не GAS
   - `UStatusEffectComponent` с `TMap<FName, FTimerHandle>`
   - `ApplyBurning(float Duration)` → запускает таймер → каждую секунду `OnBurningTick`
   - Планировщик C-группы делает `USwordComponent`, `UHealthComponent` — работает без GAS

2. **Data Assets — откладываем**
   - Константы остаются в `RuneEffects.h`
   - Статы врагов — хардкод в `UEnemyComponent`

3. **PlayerCharacter — минимальный**
   - Без ASC, без Status
   - Только Resonance + Loadout + Caster + Health

**Время:** 3-4 часа (APlayerCharacter + AEnemyCharacter + StatusEffectComponent без GAS).

**Цена:** технический долг. Потом всё равно придётся переписывать на GAS для масштабируемости.

---

## Рекомендация

**Делаю INF-01..06 сейчас (10 часов).** Планировщики стартуют с чистой инфраструктурой, без костылей. GAS — это не "потом", это Unreal-стандарт для статусов/баффов. Без него Burning/Frozen будут разными костылями в разных компонентах.

**Порядок:**
1. INF-01 (GAS + Tags) — 2 часа
2. INF-04 (PlayerCharacter) — 2 часа (зависит от INF-01)
3. INF-05 (EnemyCharacter) — 1 час
4. INF-03 (StatusEffectComponent) — 1 час
5. INF-02 (Data Assets) — 3 часа (можно параллельно с 4-5)
6. INF-06 (Tick audit) — 1 час

Готовлю recipe для себя на INF-01..06, или стартуем минимальный путь?
