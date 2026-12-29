# Physics Full Skeleton — Instructions for Worker

## ЧТО УЖЕ ЕСТЬ — ЧИТАЙ ПРЕЖДЕ ВСЕГО

Эти файлы уже реализованы. Не переписывай — расширяй:
- Source/Game/Runes/FieldState.h       ← FFieldState (Temperature, Charge, Gravity, Velocity, Entropy...)
- Source/Game/Runes/RuneEffects.h      ← ВСЕ 44 руны с константами + парные + тройные взаимодействия
- Source/Game/Runes/RuneMatrix.h/cpp   ← ApplyChain, ApplyPairInteraction, ApplyTripleInteraction
- Source/Game/Runes/RuneEffectSolver.h ← ValidateChain, BuildEffectPackage, ComputeHeatExchange, ComputeChargeOutflow
- Source/Game/Runes/RunePhysicsComponent.h/cpp ← ApplyCast, TickFixedStep, ApplyContactHeatDelta
- Source/Game/Runes/RunePhysicsWorldSubsystem.h/cpp ← фиксированный шаг 1/60, тепловой обмен, заряд
- Source/Game/Runes/RuneHybridMaterialModel.h ← ResistanceFraction, Exchange, ApplyHeat
- Source/Game/Materials/MaterialProfile.h/cpp ← FMaterialProfile (уже создан P4 воркером)

## ПРАВИЛО ОСТАНОВКИ

Читай Source/Game/Physics/physics-skeleton-gates.json.
Если отсутствует — создай папку Source/Game/Physics/ и файл:
```json
{"gates":{"EM1":"open","EM2":"open","EM3":"open","CHEM1":"open","CHEM2":"open","CHEM3":"open","MAT1":"open","MAT2":"open"},"status":"in_progress"}
```

Все ворота "pass" → status:"done" → НЕМЕДЛЕННО ЗАВЕРШАЙ сессию.
Любой "blocked" с причиной → status:"blocked" → ЗАВЕРШАЙ.

## БЛОК 1 — ЭЛЕКТРОМАГНЕТИЗМ

### EM1: Расширить FFieldState

Добавь в Source/Game/Runes/FieldState.h (только добавить, не менять существующее):
```cpp
FVector MagneticField = FVector::ZeroVector;  // Tesla-эквивалент
float ElectricPotential = 0.0f;                // Volt-эквивалент
```
В Clamp(): `ElectricPotential = FMath::Clamp(ElectricPotential, -1000.f, 1000.f);`

Тест в Source/Game/Physics/EMTests.cpp:
- MagneticField = FVector(0,0,1) → сохраняется после Clamp
- ElectricPotential = 5000 → после Clamp = 1000

### EM2: Сила Лоренца

F = q * (v × B). Добавь в RunePhysicsComponent:
```cpp
void ApplyLorentzForce(float DeltaSeconds, const FVector& ExternalMagneticField);
```
Реализация: получить velocity из primitive, вычислить F = Charge * CrossProduct(v, B), AddImpulse.
Вызывать в TickFixedStep.

Тест: Charge > 0 + MagneticField != zero + velocity != zero → импульс применён.

### EM3: Молния — разряд при Charge > 10

В RunePhysicsWorldSubsystem добавь CheckLightningDischarge():
- Charge > 10 → найти ближайший проводник (Metal conductivity > 1.0)
- Перенести заряд мгновенно
- Temperature spike 500K на источнике, 250K на цели
- Сбросить Charge до 0
- Добавить OnLightningDischarge delegate в RunePhysicsComponent

Тест: Charge=15 → разряд → Charge==0, Temperature выросла.

## БЛОК 2 — ХИМИЯ

### CHEM1: Таблица реакций материалов

Создай Source/Game/Physics/MaterialReactions.h/cpp:
```cpp
struct FMaterialReaction {
    EMaterialPhase PhaseA, PhaseB;
    float MinTemperature_K, MinEntropy;
    FName ProductMaterial;
    float TemperatureDelta, EntropyDelta;
    bool bIsExothermic;
};
namespace MaterialReactions {
    const TArray<FMaterialReaction>& GetTable();
    bool TryReact(const FMaterialProfile& A, const FMaterialProfile& B,
                  float Temperature, float Entropy, FMaterialReaction& Out);
}
```
Минимум 3 реакции: Wood+Air T>450K=горение, Stone+Water T<273K=растрескивание, Iron+Lightning=намагничивание.

Тест: Wood+Air T=500K → bIsExothermic=true.

### CHEM2: Реакции в ContactPairs

В StepWorld() — после теплообмена — проверять существующие ContactPairs на реакции.
Используй MaterialReactions::TryReact.

Тест: Wood+Air T=500K в контакте → реакция срабатывает каждый step.

### CHEM3: Окисление и намагничивание

Добавь в MaterialProfile.h:
```cpp
float MagnetizationLevel = 0.f;   // нарастает при lightning
float OxidationLevel = 0.f;       // нарастает при нагреве + кислород
```
При lightning на металл: MagnetizationLevel += 0.1.
При нагреве металла > 600K + Entropy > 0.3: OxidationLevel += 0.001/step.
Окисленный металл: Conductivity снижается пропорционально.

Тест: Iron + lightning → MagnetizationLevel > 0.

## БЛОК 3 — МАТЕРИАЛОВЕДЕНИЕ

### MAT1: Расширенные профили материалов

Добавь в MaterialProfile.h:
```cpp
float ElectricalConductivity = 0.f;    // 0=изолятор, 1=медь
float DielectricStrength = 0.f;       // В/м, порог пробоя
float YoungModulus_GPa = 1.f;          // жёсткость
float Plasticity = 0.f;               // 0=хрупкий, 1=пластичный
float ThermalExpansion_1perK = 1e-5f;
float PlasticDeformation = 0.f;
bool bIsFlammable = false;
bool bIsMagnetic = false;
```
Добавь фабричные методы: MakeIronProfile (магнитный, проводник), MakeWoodProfile (горючий, изолятор), MakeWaterProfile (проводник, жидкий), MakeCopperProfile (отличный проводник).

Тест: MakeIronProfile() → bIsMagnetic=true, ElectricalConductivity > 0.4.

### MAT2: Пластическая деформация

В TickFixedStep при сильном импульсе:
- Plasticity > 0.5 → накопить PlasticDeformation
- Plasticity < 0.2 → событие OnFracturePressure

Тест: Iron + сильный удар → PlasticDeformation > 0.
Тест: Stone + сильный удар → OnFracturePressure.

## ВАЖНЫЕ ПРАВИЛА

- Не удаляй существующие тесты
- Не меняй константы в RuneTuning:: (только добавляй)
- Не трогай RuneMatrix.cpp — там всё работает
- Каждый блок независим: если EM3 blocked → переходи к CHEM1
- Charge уже есть в FFieldState — не дублируй
- WorldSubsystem уже имеет ContactPairs — используй их
- Не добавляй VFX, Blueprint, Niagara, Actor — только C++ логика и тесты
