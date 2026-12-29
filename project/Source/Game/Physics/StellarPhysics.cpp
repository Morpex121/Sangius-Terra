#pragma push_macro("UENUM")
#pragma push_macro("USTRUCT")
#pragma push_macro("GENERATED_BODY")
#pragma push_macro("UPROPERTY")
#pragma push_macro("GAME_API")
#define STELLAR_STANDALONE_TEST
#include "StellarPhysics.h"

FStellarState EvaluateStellar(
    const FStellarState& Current,
    float GravityZ, float Temperature, float Entropy, float Resonance, float DeltaSeconds,
    float& OutLightFluxDelta, float& OutTemperatureDelta,
    float& OutTimeRateDelta, float& OutGravityMultiplier, bool& bSupernovaTriggered)
{
    using namespace StellarThresholds;
    (void)Entropy;
    FStellarState Next = Current;
    OutLightFluxDelta = OutTemperatureDelta = OutTimeRateDelta = 0.f;
    OutGravityMultiplier = 1.f;
    bSupernovaTriggered = false;
    ++Next.PhaseTickCount;
    Next.SchwarzschildRadiusM = Next.AggregatedMassKg * Schwarzschild;

    // Усиление гравитации: зависит от числа кастов Гебо, резонанса и массы.
    // Физический смысл: gravity/EM ~ 10^-36 в природе.
    // amp > 50  → гравитация локально превосходит EM (HotGravity)
    // amp > 100 → звёздная гравитация (Protostar)
    // amp > 500 → коллапс (BlackHole)
    Next.GravityAmplification = ComputeGravityAmplification(
        Next.GeboCastCount, Resonance, Next.AggregatedMassKg);

    const float G = std::max(0.f, GravityZ);
    const float PressureGain = (G / BH_Gravity) * (std::max(0.f, Temperature) / Star_Temp)
                               * DeltaSeconds * 0.1f;
    Next.StellarPressure = std::max(0.f, std::min(1.f, Next.StellarPressure + PressureGain));
    if (G < HotGravity_Temp * 0.001f)
        Next.StellarPressure = std::max(0.f, Next.StellarPressure - DeltaSeconds * StellarPressureDecay_PerSecond);

    switch (Next.CosmicPhase)
    {
    case ECosmicState::None:
        if (Next.GravityAmplification > EM_Dominance && Temperature > HotGravity_Temp) {
            Next.CosmicPhase = ECosmicState::HotGravity;
            OutGravityMultiplier = Next.GravityAmplification;
        }
        break;

    case ECosmicState::HotGravity:
        OutGravityMultiplier = Next.GravityAmplification;
        if (Temperature > Protostar_Temp
            && Next.GravityAmplification > Stellar_Gravity
            && Next.AggregatedMassKg > Protostar_MassKg)
            Next.CosmicPhase = ECosmicState::Protostar;
        else if (Next.GravityAmplification < EM_Dominance * 0.5f)
            Next.CosmicPhase = ECosmicState::None;
        break;

    case ECosmicState::Protostar:
        OutGravityMultiplier = Next.GravityAmplification;
        OutLightFluxDelta = ProtostarLightFlux_PerSecond * DeltaSeconds;  // тусклое свечение
        if (Temperature > Star_Temp && Next.StellarPressure > Star_Pressure) {
            Next.CosmicPhase = ECosmicState::Star;
            Next.PhaseTickCount = 0;
            OutLightFluxDelta = StarBirthLightFluxBurst;  // вспышка рождения звезды
        }
        break;

    case ECosmicState::Star:
        OutGravityMultiplier = Next.GravityAmplification;
        OutTemperatureDelta = StarTemperatureGain_PerSecond * DeltaSeconds;  // синтез — самонагрев
        OutLightFluxDelta   = StarLightFlux_PerSecond * DeltaSeconds;  // звезда светит

        // Форсированный коллапс в чёрную дыру
        if (Next.GravityAmplification > BH_Gravity && Next.AggregatedMassKg > BH_MassKg) {
            Next.CosmicPhase = ECosmicState::BlackHole;
            OutLightFluxDelta   = -999999.f;
            OutTemperatureDelta = 0.f;
            OutTimeRateDelta    = -0.9f * DeltaSeconds;
        }
        // Потеря давления → сверхновая
        else if (Next.StellarPressure < Supernova_Drop) {
            Next.CosmicPhase = ECosmicState::Supernova;
            bSupernovaTriggered = true;
            Next.PhaseTickCount = 0;
            OutLightFluxDelta   = SupernovaLightFluxBurst;
            OutTemperatureDelta = SupernovaTemperatureBurst;
        }
        break;

    case ECosmicState::Supernova:
        OutLightFluxDelta   = SupernovaLightFlux_PerSecond * DeltaSeconds;
        OutTemperatureDelta = SupernovaTemperatureGain_PerSecond * DeltaSeconds;
        if (Next.PhaseTickCount > 60)   // ~1 сек при 60Hz
            Next.CosmicPhase = ECosmicState::None;
        break;

    case ECosmicState::BlackHole:
        OutGravityMultiplier = Next.GravityAmplification;  // максимальная гравитация
        OutLightFluxDelta    = -999999.f;    // свет не выходит (зажмётся в Clamp)
        OutTimeRateDelta     = -0.9f * DeltaSeconds;  // замедление времени
        break;
    }
    return Next;
}

bool StellarCapture::CaptureWithinRadius(FStellarState& BlackHole, FBody& Body, float DistanceM)
{
    if (BlackHole.CosmicPhase != ECosmicState::BlackHole
        || Body.bCaptured || Body.MassKg <= 0.f
        || DistanceM >= BlackHole.SchwarzschildRadiusM)
        return false;

    BlackHole.AggregatedMassKg     += Body.MassKg;
    BlackHole.SchwarzschildRadiusM  = BlackHole.AggregatedMassKg * StellarThresholds::Schwarzschild;
    Body.bCaptured = true;
    return true;
}

#undef STELLAR_STANDALONE_TEST
#pragma pop_macro("GAME_API")
#pragma pop_macro("UPROPERTY")
#pragma pop_macro("GENERATED_BODY")
#pragma pop_macro("USTRUCT")
#pragma pop_macro("UENUM")
