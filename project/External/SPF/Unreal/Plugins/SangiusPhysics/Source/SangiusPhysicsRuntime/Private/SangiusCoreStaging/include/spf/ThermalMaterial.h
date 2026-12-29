// Sangius Physics Framework - standalone thermodynamic material state.
//
// Adapted from Sangius Terra @ de595b56:
//   Game/Source/Game/Materials/MaterialProfile.h
//   Game/Source/Game/Materials/MaterialProfile.cpp
//
// Local modifications (formulas unchanged):
//   - USTRUCT/UPROPERTY/GAME_API/UENUM replaced with plain C++17 declarations;
//   - FMath::Max/Min/Clamp replaced with equivalent std::max/min/clamp helpers;
//   - UE_LOG warning sink replaced with per-profile diagnostics strings;
//   - FFieldState::ApplyFieldDelta is not part of the first SPF vertical slice.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace spf
{
// Matches UE_SPF_SMALL_NUMBER (Engine/Source/Runtime/Core/Public/Math/UnrealMathUtility.h).
inline constexpr float SPF_SMALL_NUMBER = 1.e-8f;

enum class EMaterialPhase : int
{
    Solid = 0,
    Liquid = 1,
    Gas = 2,
    Plasma = 3
};

enum class EBrittlenessResponse : int
{
    Constant = 0,
    IncreasesWhenHeated = 1,
    DecreasesWhenHeated = 2
};

struct FMaterialProfile
{
    std::string MaterialName;
    float Density_kgm3 = 2600.f;
    float HeatCapacity_JkgK = 840.f;
    float ThermalConductivity_WmK = 2.f;
    float Emissivity = 0.f;
    float MeltingPoint_K = 1700.f;
    float BoilingPoint_K = 3000.f;

    float SpecificHeatSolid_JkgK = 0.f;
    float SpecificHeatLiquid_JkgK = 0.f;
    float SpecificHeatGas_JPerKgK = 0.f;
    float LatentHeatFusion_JPerKg = 0.f;
    float LatentHeatVaporization_JPerKg = 0.f;

    float CompressionCurve[10] = {0.f, 0.05f, 0.12f, 0.22f, 0.35f, 0.5f, 0.67f, 0.8f, 0.92f, 1.f};
    float InternalEnergy_J = 0.f;
    float Temperature_K = 293.f;
    EMaterialPhase Phase = EMaterialPhase::Solid;
    float SolidFraction = 1.f;

    float ElectricalConductivity = 0.f;
    float DielectricStrength = 0.f;
    float YoungModulus_GPa = 0.f;
    float Plasticity = 0.f;
    float ThermalExpansion_1perK = 0.f;
    float Porosity = 0.f;
    float TensileStrength_MPa = 0.f;
    float ActivationEnergy_Jmol = 0.f;
    float ContactReactionProgress = 0.f;
    float TransformProgressSeconds = 0.f;
    float PlasticDeformation = 0.f;

    bool bIsFlammable = false;
    bool bIsMagnetic = false;
    bool bCanOxidize = false;
    bool bCharsWhenHeated = false;
    bool bCracksWhenFrozen = false;
    bool bIsFreezable = false;
    bool bDecomposesInsteadOfMelting = false;

    float MagicalConductivity = 0.f;
    EBrittlenessResponse BrittlenessResponse = EBrittlenessResponse::Constant;
    float MagnetizationLevel = 0.f;
    float OxidationLevel = 0.f;
    float FractureThreshold = 1.f;
    float Brittleness = 0.f;

    // Local adaptation of the UE_LOG Warning-once sink. Presentation only.
    mutable std::vector<std::string> Warnings;

    float GetEffectiveBrittleness() const;
    float GetEffectiveStrength() const;
    float GetMagicalConductivity() const;
    float GetEffectiveConductivity() const
    {
        return std::max(0.f, ElectricalConductivity * (1.f - Clamp(OxidationLevel, 0.f, 1.f)));
    }

    float GetYoungModulusPa() const { return std::max(0.f, YoungModulus_GPa) * 1.0e9f; }
    float GetTensileStrengthPa() const { return std::max(0.f, TensileStrength_MPa) * 1.0e6f; }

    float GetSpecificHeatForPhase(EMaterialPhase InPhase) const;
    float EnthalpyJPerKgAtTemperature(float TemperatureK) const;
    void GetStateFromEnthalpy(float EnthalpyJPerKg, float& OutTemperatureK, EMaterialPhase& OutPhase) const;
    float AddHeatEnergy(float HeatJoules, float MassKg);
    float AddVolumetricHeatEnergy(float HeatJoules, float MassKg);

    static float Max(float A, float B) { return std::max(A, B); }
    static float Clamp(float V, float Lo, float Hi) { return std::max(Lo, std::min(V, Hi)); }
};

inline const char* PhaseName(EMaterialPhase Phase)
{
    switch (Phase)
    {
    case EMaterialPhase::Solid: return "Solid";
    case EMaterialPhase::Liquid: return "Liquid";
    case EMaterialPhase::Gas: return "Gas";
    case EMaterialPhase::Plasma: return "Plasma";
    }
    return "Unknown";
}

// Structure-preserving copy of MaterialProfile.cpp helpers.
struct FMaterialEnthalpyAnchors
{
    float CpSolid = 0.f;
    float CpLiquid = 0.f;
    float CpGas = 0.f;
    float MeltK = 0.f;
    float BoilK = 0.f;
    float HMeltStart = 0.f;
    float HMeltEnd = 0.f;
    float HBoilStart = 0.f;
    float HBoilEnd = 0.f;
    bool bMeltValid = false;
    bool bBoilValid = false;
    bool bNoLiquid = false;
};

FMaterialEnthalpyAnchors BuildEnthalpyAnchors(const FMaterialProfile& Profile);

} // namespace spf
