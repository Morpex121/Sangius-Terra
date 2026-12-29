#pragma once
#ifndef STELLAR_STANDALONE_TEST
#include "CoreMinimal.h"
#include "StellarPhysics.generated.h"
#else
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
using uint8 = std::uint8_t;
using int32 = std::int32_t;
#define UENUM(...)
#define USTRUCT(...)
#define GENERATED_BODY()
#define UPROPERTY(...)
#define GAME_API
#endif

UENUM(BlueprintType)
enum class ECosmicState : uint8 { None=0, HotGravity, Protostar, Star, Supernova, BlackHole };

namespace StellarThresholds {
    // Пороги усиления гравитации (безразмерный множитель к -9.81 м/с²)
    //
    // Физический контекст: gravity/EM ~ 10^-36 в природе.
    // Здесь мы масштабируем в игровые единицы через GravityAmplification.
    // Формула: amp = (1 + Casts*0.1) * (1 + Resonance*0.01) * (log10(Mass+1)+1)
    //
    // Прогрессия игрока:
    //   ~60 кастов + res=80 + mass=150кг  → amp ~50  → HotGravity
    //   ~120 кастов + res=85 + mass=300кг → amp ~80  → Protostar
    //   ~200 кастов + res=95 + mass=600кг → amp ~150 → Star
    //   ~250 кастов + res=99 + mass=800кг → amp ~200 → BlackHole
    //
    constexpr float EM_Dominance    = 50.f;   // gravity > EM локально
    constexpr float Stellar_Gravity = 100.f;  // звёздная гравитация
    constexpr float BH_Gravity      = 500.f;  // порог коллапса

    constexpr float HotGravity_Temp  = 5000.f;
    constexpr float Protostar_Temp   = 50000.f;
    constexpr float Protostar_MassKg = 100.f;
    constexpr float Star_Temp        = 500000.f;
    constexpr float Star_Pressure    = 0.7f;
    constexpr float Supernova_Drop   = 0.3f;
    constexpr float BH_MassKg        = 500.f;

    // Параметры формулы amplification:
    //   amp = (1 + GeboCasts * CastGain)
    //       * (1 + Resonance  * ResonanceGain)
    //       * (log10(MassKg + 1) + 1)
    // При CastGain=0.1: 50 кастов Гебо → castFactor = 6.0
    // При ResonanceGain=0.01: Resonance=80 → resonanceFactor = 1.8
    // При MassKg=150: massFactor = log10(151)+1 ≈ 3.18
    // Итого: 6.0 * 1.8 * 3.18 ≈ 34.3  (ещё не > 50, нужно больше кастов)
    // При 80 кастах, Resonance=80, MassKg=150: (9)*(1.8)*(3.18) ≈ 51.5 → HotGravity!
    constexpr float CastGain       = 0.25f;  // H2: звезда за 3-4 ритуала, ЧД за 6-8 при res 400+ / mass 5400
    constexpr float ResonanceGain  = 0.01f;
    constexpr float Schwarzschild  = 0.001f;  // r_s = MassKg * 0.001 метров
    constexpr float Schwarzschild_Factor = Schwarzschild;
    constexpr float MaximumStepSeconds = 0.25f;

    // B1: именованные потоки и спад давления EvaluateStellar. Только именование:
    // значения H2-калибровки сохранены, CastGain не тронут.
    constexpr float StellarPressureDecay_PerSecond     = 0.05f;    // спад давления без поддержки
    constexpr float ProtostarLightFlux_PerSecond       = 100.f;    // тусклое свечение протозвезды
    constexpr float StarBirthLightFluxBurst            = 10000.f;  // вспышка рождения звезды
    constexpr float StarTemperatureGain_PerSecond      = 1000.f;   // синтез — самонагрев
    constexpr float StarLightFlux_PerSecond            = 500.f;    // звезда светит
    constexpr float SupernovaLightFluxBurst            = 100000.f; // вспышка сверхновой
    constexpr float SupernovaLightFlux_PerSecond       = 10000.f;  // остаточное свечение сверхновой
    constexpr float SupernovaTemperatureGain_PerSecond = 10000.f;  // самонагрев остатка сверхновой
    constexpr float SupernovaTemperatureBurst          = 50000.f;  // разовый выброс K (H1: магическая инъекция)
}

USTRUCT(BlueprintType)
struct GAME_API FStellarState {
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Runes|Stellar")
    ECosmicState CosmicPhase = ECosmicState::None;

    // Масса захваченных тел (кг) — вклад в amplification и радиус Шварцшильда
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Runes|Stellar")
    float AggregatedMassKg = 0.f;

    // Звёздное давление 0..1 (растёт при Gravity+Temp, спадает без поддержки)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Runes|Stellar")
    float StellarPressure = 0.f;

    // Радиус Шварцшильда в метрах (только при BlackHole)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Runes|Stellar")
    float SchwarzschildRadiusM = 0.f;

    // Тики в текущей фазе (для Supernova таймера)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Runes|Stellar")
    int32 PhaseTickCount = 0;

    // Ключевой множитель усиления гравитации.
    // 1.0 = нормальная (-9.81 м/с²)
    // 50+ = сильнее EM локально
    // 100+ = звёздная
    // 500+ = чёрная дыра
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Runes|Stellar")
    float GravityAmplification = 1.f;

    // Накопленные касты Гебо — главный вклад в amplification
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Runes|Stellar")
    int32 GeboCastCount = 0;
};

// Формула: (1 + Casts*CastGain) * (1 + Resonance*ResonanceGain) * (log10(MassKg+1)+1)
// Resonance — текущая пропускная способность канала (0..BaseCapacity=50 по умолчанию)
// Передавай реальный резонанс из ResonanceComponent для честного расчёта
inline float ComputeGravityAmplification(int32 Casts, float Resonance, float MassKg) {
    const float M = std::max(0.f, MassKg);
#ifdef STELLAR_STANDALONE_TEST
    const float MassFactor = std::log10(M + 1.f) + 1.f;
#else
    const float MassFactor = FMath::LogX(10.f, M + 1.f) + 1.f;
#endif
    return (1.f + Casts * StellarThresholds::CastGain)
         * (1.f + Resonance * StellarThresholds::ResonanceGain)
         * MassFactor;
}

// Полная версия: принимает Resonance для честного расчёта amplification
FStellarState EvaluateStellar(
    const FStellarState& Current,
    float GravityZ,       // |Gravity.Z| из FFieldState
    float Temperature,    // FFieldState::Temperature
    float Entropy,        // FFieldState::Entropy
    float Resonance,
    float DeltaSeconds,
    float& OutLightFluxDelta,
    float& OutTemperatureDelta,
    float& OutTimeRateDelta,
    float& OutGravityMultiplier,   // на сколько умножить Gravity.Z
    bool& bSupernovaTriggered);

// Перегрузка для обратной совместимости (Resonance=0)
inline FStellarState EvaluateStellar(
    const FStellarState& Current, float GravityZ, float Temperature,
    float Entropy, float DeltaSeconds,
    float& OutLightFluxDelta, float& OutTemperatureDelta,
    float& OutTimeRateDelta, bool& bSupernovaTriggered)
{
    float GM = 1.f;
    return EvaluateStellar(Current, GravityZ, Temperature, Entropy,
        0.f /*Resonance*/, DeltaSeconds,
        OutLightFluxDelta, OutTemperatureDelta, OutTimeRateDelta, GM, bSupernovaTriggered);
}

namespace StellarCapture {
    struct FBody { float MassKg = 0.f; bool bCaptured = false; };
    bool CaptureWithinRadius(FStellarState&, FBody&, float DistanceM);
}
