# Stellar Physics — Instructions for Worker

## КОНТЕКСТ ИГРЫ

SANGIUS TERRA: игрок может создать звезду или чёрную дыру через накопление рун.
Это позднее состояние — требует много кастов с высоким Resonance.

### Ключевая идея: гравитация слабее EM в 10^36 раз, но побеждает при концентрации массы

В реальности: гравитационная постоянная G / EM постоянная k = ~10^-36.
Но звёзды существуют, потому что масса концентрируется.

В игре: каждый каст Гебо увеличивает GravityAmplification множитель.
При достаточном накоплении гравитация превосходит EM в зоне действия.
Это делает возможными протозвезду, звезду, чёрную дыру.

```
Базовая гравитация: -9.81 м/с²
Гебо(1):            amplification = 2.5    → gravity = -24.5
Гебо(5) × 5 кастов: amplification = 15     → gravity = -147
Много Гебо + масса: amplification > 50     → gravity > EM (HotGravity)
Протозвезда:        amplification > 100    → звёздная гравитация
Звезда:             amplification > 300    → синтез идёт сам
Чёрная дыра:        amplification > 500    → ничто не выходит
```

### Физика звезды
- Гравитация сжимает → давление → температура
- T > 500000K + Pressure > 0.7 → термоядерный синтез → звезда светит сама
- Баланс: синтез (распирает) vs гравитация (сжимает)
- Нарушение баланса → Supernova (взрыв) или коллапс (черная дыра)

### Физика чёрной дыры
- Гравитация > предела → коллапс
- Радиус Шварцшильда: r_s = MassKg * 0.001 метров
- LightFlux → 0 (свет не выходит)
- TimeRate → 0.1 (замедление рядом — Chronos руна уже меняет это!)

---

## ЧТО УЖЕ СУЩЕСТВУЕТ — ЧИТАЙ ПРЕЖДЕ ВСЕГО

```
Source/Game/Runes/FieldState.h                ← FFieldState: Temperature, Gravity, LightFlux, TimeRate, Void
Source/Game/Runes/RuneEffects.h               ← Gebo_GravityDelta, Chronos_TimeRateDelta и др.
Source/Game/Runes/RunePhysicsComponent.h/cpp  ← TickFixedStep, State (FFieldState)
Source/Game/Runes/RunePhysicsWorldSubsystem.h ← StepWorld, ContactPairs, компоненты
Source/Game/Materials/MaterialProfile.h       ← EMaterialPhase (включает Plasma)
Source/Game/Runes/RuneCaptureSI.h             ← захват тел
```

Важно: TimeRate, Void (с VoidMax=10), LightFlux, Gravity — уже в FFieldState и уже работают.

---

## GATE FILE

Читай Source/Game/Physics/stellar-gates.json (папка уже создана).
Формат:
```json
{"gates":{"S1":"open","S2":"open","S3":"open","S4":"open","S5":"open"},"status":"in_progress"}
```

Все pass → status:"done" → НЕМЕДЛЕННО ЗАВЕРШАЙ.
Любой blocked → status:"blocked" + причина → ЗАВЕРШАЙ.

## КРИТЕРИЙ

Ворота закрываются когда:
1. Код написан корректно
2. Standalone C++17 тест проходит БЕЗ UE build (clang/MSVC -std=c++17)

---

## ШАГ 1 — S1: FStellarState + ECosmicState

Создай Source/Game/Physics/StellarPhysics.h:

```cpp
#pragma once
#include "CoreMinimal.h"

UENUM(BlueprintType)
enum class ECosmicState : uint8
{
    None       = 0,  // обычное состояние
    HotGravity = 1,  // Gravity > EM локально (amplification > 50)
    Protostar  = 2,  // масса > 100кг + T > 50000K + amplification > 100
    Star       = 3,  // самоподдерживающийся синтез
    Supernova  = 4,  // взрыв при нарушении баланса
    BlackHole  = 5   // гравитационный коллапс
};

namespace StellarThresholds
{
    // Усиление гравитации — пороги
    constexpr float EM_Dominance    = 50.f;   // gravity > EM локально
    constexpr float Stellar_Gravity = 100.f;  // звёздная гравитация
    constexpr float BH_Gravity      = 500.f;  // коллапс в ЧД

    // Фазовые пороги
    constexpr float HotGravity_Temp    = 5000.f;
    constexpr float Protostar_Temp     = 50000.f;
    constexpr float Protostar_MassKg   = 100.f;
    constexpr float Star_Temp          = 500000.f;
    constexpr float Star_Pressure      = 0.7f;
    constexpr float Supernova_Drop     = 0.3f;
    constexpr float BH_MassKg         = 500.f;

    // Формула amplification: (1 + CastCount * 0.1) * (1 + Resonance * 0.01) * log10(Mass + 1)
    constexpr float CastGain       = 0.1f;
    constexpr float ResonanceGain  = 0.01f;
    constexpr float Schwarzschild  = 0.001f;   // r_s = MassKg * this (метры)
}

USTRUCT(BlueprintType)
struct GAME_API FStellarState
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Stellar")
    ECosmicState CosmicPhase = ECosmicState::None;

    // Масса захваченных тел, кг
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Stellar")
    float AggregatedMassKg = 0.f;

    // Звёздное давление 0..1 (растёт при Gravity+Temp, спадает без поддержки)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Stellar")
    float StellarPressure = 0.f;

    // Радиус Шварцшильда в метрах (только при BlackHole)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Stellar")
    float SchwarzschildRadiusM = 0.f;

    // Число тиков в текущей фазе (для Supernova таймера)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Stellar")
    int32 PhaseTickCount = 0;

    // КЛЮЧЕВОЙ МНОЖИТЕЛЬ: усиление гравитации относительно базовой
    // 1.0 = нормальная, 50+ = сильнее EM, 500+ = чёрная дыра
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Stellar")
    float GravityAmplification = 1.f;

    // Накопленные касты Гебо — вклад в amplification
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Stellar")
    int32 GeboCastCount = 0;
};

// Обновить amplification на основе кастов, резонанса и массы
inline float ComputeGravityAmplification(int32 GeboCasts, float Resonance, float MassKg)
{
    const float castFactor     = 1.f + GeboCasts * StellarThresholds::CastGain;
    const float resonanceFactor = 1.f + Resonance * StellarThresholds::ResonanceGain;
    const float massFactor      = FMath::LogX(10.f, MassKg + 1.f) + 1.f;
    return castFactor * resonanceFactor * massFactor;
}

// Чистая функция: вычислить следующее состояние
FStellarState EvaluateStellar(
    const FStellarState& Current,
    float GravityZ,           // |Gravity.Z| из FFieldState
    float Temperature,        // Temperature из FFieldState
    float Entropy,
    float DeltaSeconds,
    float& OutLightFluxDelta,
    float& OutTemperatureDelta,
    float& OutTimeRateDelta,
    float& OutGravityMultiplier,  // что умножить на Gravity.Z
    bool& bSupernovaTriggered);
```

Создай Source/Game/Physics/StellarPhysics.cpp с реализацией EvaluateStellar.

Тест (Source/Game/Physics/StellarTests.cpp), standalone без UE:

```cpp
#include <cassert>
#include <iostream>
#include <cmath>

// --- minimal mock без UE ---
enum class ECosmicState : unsigned char { None=0,HotGravity,Protostar,Star,Supernova,BlackHole };
struct FStellarState {
    ECosmicState CosmicPhase = ECosmicState::None;
    float AggregatedMassKg = 0.f;
    float StellarPressure = 0.f;
    float SchwarzschildRadiusM = 0.f;
    int32_t PhaseTickCount = 0;
    float GravityAmplification = 1.f;
    int32_t GeboCastCount = 0;
};
float ComputeGravityAmplification(int32_t casts, float resonance, float mass) {
    return (1.f + casts * 0.1f) * (1.f + resonance * 0.01f) * (std::log10(mass + 1.f) + 1.f);
}

void TestS1_AmplificationScaling() {
    // 0 кастов: amplification = 1.0 * 1.0 * 1.0 = 1.0
    assert(std::abs(ComputeGravityAmplification(0, 0.f, 0.f) - 1.f) < 0.01f);
    // 50 кастов Гебо + резонанс 80% + масса 100кг: должно быть > 50 (EM_Dominance)
    float amp = ComputeGravityAmplification(50, 80.f, 100.f);
    assert(amp > 50.f);
    // 200 кастов + масса 500кг: должно быть > 500 (BlackHole threshold)
    amp = ComputeGravityAmplification(200, 95.f, 500.f);
    assert(amp > 500.f);
    std::cout << "S1 PASS: GravityAmplification scales correctly\n";
    std::cout << "  50 casts, res=80, mass=100: amp=" << ComputeGravityAmplification(50,80.f,100.f) << "\n";
    std::cout << "  200 casts, res=95, mass=500: amp=" << ComputeGravityAmplification(200,95.f,500.f) << "\n";
}

int main() { TestS1_AmplificationScaling(); return 0; }
```

Скомпилируй: `cl /std:c++17 StellarTests.cpp` или `clang++ -std=c++17 StellarTests.cpp -o StellarTests`
Запусти → "S1 PASS" → stellar-gates.json S1:"pass".

---

## ШАГ 2 — S2: EvaluateStellar — конечный автомат

Реализуй в StellarPhysics.cpp:

```cpp
#include "StellarPhysics.h"
#include <cmath>
#include <algorithm>

FStellarState EvaluateStellar(
    const FStellarState& Cur,
    float GravityZ, float Temp, float Entropy, float Dt,
    float& OutLF, float& OutTemp, float& OutTR, float& OutGravMult, bool& bSV)
{
    using T = StellarThresholds;
    FStellarState Next = Cur;
    OutLF = 0.f; OutTemp = 0.f; OutTR = 0.f; OutGravMult = 1.f; bSV = false;

    Next.PhaseTickCount++;
    Next.SchwarzschildRadiusM = Next.AggregatedMassKg * T::Schwarzschild;

    // Обновить amplification каждый шаг
    Next.GravityAmplification = ComputeGravityAmplification(
        Next.GeboCastCount, 0.f /*Resonance добавим в S3*/, Next.AggregatedMassKg);

    // Нарастание звёздного давления
    const float PressureGain = (GravityZ / T::BH_Gravity) * (Temp / T::Star_Temp) * Dt * 0.1f;
    Next.StellarPressure = std::min(1.f, Next.StellarPressure + PressureGain);
    if (GravityZ < T::HotGravity_Temp * 0.001f) // гравитация ослабла
        Next.StellarPressure = std::max(0.f, Next.StellarPressure - Dt * 0.05f);

    switch (Next.CosmicPhase)
    {
    case ECosmicState::None:
        if (Next.GravityAmplification > T::EM_Dominance && Temp > T::HotGravity_Temp)
        {
            Next.CosmicPhase = ECosmicState::HotGravity;
            OutGravMult = Next.GravityAmplification; // гравитация усиливается
        }
        break;

    case ECosmicState::HotGravity:
        OutGravMult = Next.GravityAmplification;
        if (Temp > T::Protostar_Temp && Next.GravityAmplification > T::Stellar_Gravity
            && Next.AggregatedMassKg > T::Protostar_MassKg)
            Next.CosmicPhase = ECosmicState::Protostar;
        else if (Next.GravityAmplification < T::EM_Dominance * 0.5f)
            Next.CosmicPhase = ECosmicState::None;
        break;

    case ECosmicState::Protostar:
        OutGravMult = Next.GravityAmplification;
        OutLF = 100.f * Dt; // тусклое свечение протозвезды
        if (Temp > T::Star_Temp && Next.StellarPressure > T::Star_Pressure)
        {
            Next.CosmicPhase = ECosmicState::Star;
            Next.PhaseTickCount = 0;
            OutLF = 10000.f; // вспышка рождения
        }
        break;

    case ECosmicState::Star:
        OutGravMult = Next.GravityAmplification;
        OutTemp = 1000.f * Dt;   // синтез — само-нагрев
        OutLF   = 500.f  * Dt;  // звезда светит
        OutTR   = 0.f;           // нормальное время

        if (Next.StellarPressure < T::Supernova_Drop)
        {
            Next.CosmicPhase = ECosmicState::Supernova;
            bSV = true;
            Next.PhaseTickCount = 0;
            OutLF = 100000.f;
            OutTemp = 50000.f;
        }
        if (Next.GravityAmplification > T::BH_Gravity && Next.AggregatedMassKg > T::BH_MassKg)
            Next.CosmicPhase = ECosmicState::BlackHole;
        break;

    case ECosmicState::Supernova:
        OutLF = 10000.f * Dt;
        OutTemp = 10000.f * Dt;
        if (Next.PhaseTickCount > 60)
            Next.CosmicPhase = ECosmicState::None;
        break;

    case ECosmicState::BlackHole:
        OutGravMult = Next.GravityAmplification; // максимальная гравитация
        OutLF  = -999999.f;  // свет не выходит
        OutTR  = -0.9f * Dt; // замедление времени
        break;
    }

    return Next;
}
```

Тест (добавь в StellarTests.cpp):
```cpp
void TestS2_PhaseTransitions() {
    FStellarState s;
    s.GeboCastCount = 60;       // много кастов Гебо
    s.AggregatedMassKg = 150.f; // масса > 100кг
    float lf, temp, tr, gm; bool sv;

    // Первый шаг с высокой температурой → HotGravity
    // amplification = (1+6.0)*(1.0)*(log10(151)+1) = 7 * 3.18 = 22.3 — ещё не > 50
    // Нужно больше кастов:
    s.GeboCastCount = 150;
    // amplification = (1+15)*(1.0)*(log10(151)+1) = 16 * 3.18 = 50.9 — > EM_Dominance(50)
    // Пересчитается внутри EvaluateStellar
    s = EvaluateStellar(s, 300.f, 6000.f, 0.5f, 1.f, lf, temp, tr, gm, sv);
    assert(s.CosmicPhase == ECosmicState::HotGravity);
    assert(gm > 50.f); // гравитация усилена

    std::cout << "S2 PASS: HotGravity triggered, amplification=" << gm << "\n";
}
int main() { TestS1_AmplificationScaling(); TestS2_PhaseTransitions(); return 0; }
```

stellar-gates.json: S2:"pass".

---

## ШАГ 3 — S3: Интеграция с RunePhysicsComponent

Добавь в RunePhysicsComponent.h:
```cpp
#include "../Physics/StellarPhysics.h"

private:
    FStellarState StellarState;

public:
    const FStellarState& GetStellarState() const { return StellarState; }
    void NotifyGeboCast(); // вызывается при каждом касте Гебо
    void TickStellarPhysics(float DeltaSeconds);

    DECLARE_MULTICAST_DELEGATE(FSupernovaDelegate);
    FSupernovaDelegate OnSupernovaTriggered;
```

В RunePhysicsComponent.cpp:
```cpp
void URunePhysicsComponent::NotifyGeboCast()
{
    StellarState.GeboCastCount++;
}

void URunePhysicsComponent::TickStellarPhysics(float DeltaSeconds)
{
    const float GravityZ = FMath::Abs(State.Gravity.Z);
    const float Temp     = State.Temperature;
    const float Entropy  = State.Entropy;

    float OutLF = 0.f, OutTemp = 0.f, OutTR = 0.f, OutGM = 1.f;
    bool bSV = false;

    StellarState = EvaluateStellar(
        StellarState, GravityZ, Temp, Entropy,
        DeltaSeconds, OutLF, OutTemp, OutTR, OutGM, bSV);

    // Применяем результат к FFieldState этого компонента
    State.LightFlux    = FMath::Max(0.f, State.LightFlux + OutLF * DeltaSeconds);
    State.Temperature += OutTemp * DeltaSeconds;
    State.TimeRate     = FMath::Clamp(State.TimeRate + OutTR, 0.05f, 2.f);

    // Применяем усиление гравитации к полю
    if (OutGM > 1.f)
        State.Gravity.Z = -9.81f * OutGM;  // гравитация усилена

    // Void price за экстремальные состояния
    switch (StellarState.CosmicPhase) {
        case ECosmicState::Protostar:
            State.Void = FMath::Clamp(State.Void + 0.5f * DeltaSeconds, 0.f, 10.f); break;
        case ECosmicState::Star:
            State.Void = FMath::Clamp(State.Void + 1.0f * DeltaSeconds, 0.f, 10.f); break;
        case ECosmicState::BlackHole:
            State.Void = 10.f; break;
        default: break;
    }

    if (bSV) OnSupernovaTriggered.Broadcast();
}
```

Вызови `TickStellarPhysics(DeltaSeconds)` в конце `TickFixedStep`.

Уведомляй об Гебо касте из ApplyCast() когда Id == ERuneId::Gebo.

Тест (StellarTests.cpp): mock компонент, State.Gravity.Z = -9.81, 200 NotifyGeboCast,
вызов TickStellarPhysics 100 раз → StellarState.CosmicPhase != None.

stellar-gates.json: S3:"pass".

---

## ШАГ 4 — S4: Чёрная дыра захватывает в радиусе Шварцшильда

В RunePhysicsWorldSubsystem.cpp добавь вызов StepBlackHoles в StepWorld():

```cpp
void URunePhysicsWorldSubsystem::StepBlackHoles(float DeltaSeconds)
{
    for (auto& CompWeak : Components)
    {
        URunePhysicsComponent* BH = CompWeak.Get();
        if (!BH || BH->GetStellarState().CosmicPhase != ECosmicState::BlackHole) continue;

        const float Rs = BH->GetStellarState().SchwarzschildRadiusM * 100.f; // → UE cm
        if (Rs < 1.f) continue;

        const FVector Origin = BH->GetOwner() ? BH->GetOwner()->GetActorLocation() : FVector::ZeroVector;

        for (auto& OtherWeak : Components)
        {
            URunePhysicsComponent* Other = OtherWeak.Get();
            if (!Other || Other == BH || !Other->GetOwner()) continue;

            const float Dist = FVector::Dist(Origin, Other->GetOwner()->GetActorLocation());
            if (Dist < Rs)
            {
                // Масса поглощается
                BH->StellarState.AggregatedMassKg += Other->GetBodyMassKg();
                // Тело убирается из симуляции (временно)
                Other->GetOwner()->SetActorHiddenInGame(true);
            }
        }
    }
}
```

Тест (StellarTests.cpp): mock с двумя компонентами, BH в BlackHole фазе с Rs=10м,
второй компонент в 5м → AggregatedMassKg увеличилась.

stellar-gates.json: S4:"pass".

---

## ШАГ 5 — S5: Валидация

Напиши финальный тест всего пути:

```cpp
void TestS5_FullPath() {
    FStellarState s;
    float lf, temp, tr, gm; bool sv;

    // Симулируем 200 кастов Гебо
    s.GeboCastCount = 200;
    s.AggregatedMassKg = 600.f; // > BH_MassKg(500)

    // amplification = (1+20)*(1.0)*(log10(601)+1) = 21 * 3.78 = 79.4 — Protostar level
    // Нагреем до Star_Temp
    float temperature = 600000.f;
    s.StellarPressure = 0.8f;   // > Star_Pressure(0.7)

    // Один шаг: должен перейти в Star или хотя бы Protostar/HotGravity
    s = EvaluateStellar(s, 300.f, temperature, 0.2f, 1.f, lf, temp, tr, gm, sv);
    bool reached_advanced = (s.CosmicPhase == ECosmicState::Star ||
                              s.CosmicPhase == ECosmicState::Protostar ||
                              s.CosmicPhase == ECosmicState::HotGravity ||
                              s.CosmicPhase == ECosmicState::BlackHole);
    assert(reached_advanced);
    assert(gm > 1.f); // гравитация усилена

    std::cout << "S5 PASS: Full path works. Phase=" << (int)s.CosmicPhase
              << " GravAmp=" << gm << " LightFlux=" << lf << "\n";
}
```

Скомпилируй все тесты → все проходят → stellar-gates.json S5:"pass".

---

## ФИНАЛ

Если S1-S5 все pass:
1. stellar-gates.json: status:"done"
2. Итог: что создано, что работает
3. ЗАВЕРШАЙ — не добавляй VFX, Niagara, Blueprint, Actor

Если blocked:
1. Точная причина (файл + строка)
2. status:"blocked"
3. ЗАВЕРШАЙ
