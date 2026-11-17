#include "MaterialProfile.h"

float FMaterialProfile::GetEffectiveBrittleness() const
{
    const float TemperatureRatio = MeltingPoint_K > SMALL_NUMBER
        ? FMath::Clamp(Temperature_K / MeltingPoint_K, 0.f, 1.f)
        : 0.f;

    if (MaterialName == FName(TEXT("Stone")))
        return Brittleness * (1.f + (1.f - TemperatureRatio));
    if (MaterialName == FName(TEXT("Iron")) || MaterialName == FName(TEXT("Copper")))
        return Brittleness * (1.f - TemperatureRatio * 0.5f);
    return Brittleness;
}

float FMaterialProfile::GetEffectiveStrength() const
{
    const float TemperatureRatio = MeltingPoint_K > SMALL_NUMBER
        ? FMath::Clamp(Temperature_K / MeltingPoint_K, 0.f, 1.f)
        : 0.f;
    return YoungModulus_GPa * (1.f - TemperatureRatio * 0.5f);
}

float FMaterialProfile::GetMagicalConductivity() const
{
    const FName CrystalName(TEXT("Crystal"));
    const FName AirName(TEXT("Air"));
    const FName WaterName(TEXT("Water"));
    const FName StoneName(TEXT("Stone"));
    const FName IronName(TEXT("Iron"));
    const FName CopperName(TEXT("Copper"));

    float Conductivity = 0.f;
    if (MaterialName == CrystalName)
        Conductivity = 2.f;
    else if (MaterialName == AirName)
        Conductivity = 1.5f;
    else if (MaterialName == WaterName)
        Conductivity = 1.f;
    else if (MaterialName == StoneName)
        Conductivity = 0.7f;
    else if (MaterialName == IronName || MaterialName == CopperName)
        Conductivity = 0.3f;

    return Conductivity * (1.f - 0.5f * FMath::Clamp(OxidationLevel, 0.f, 1.f));
}

void FMaterialProfile::ApplyFieldDelta(const FFieldState& Delta, float dt_s, float mass_kg)
{
    const float dT = Delta.Temperature * dt_s;
    const float dQ = mass_kg * HeatCapacity_JkgK * dT;
    InternalEnergy_J += dQ;
    Temperature_K += dT;

    if (Temperature_K >= BoilingPoint_K)
        Phase = EMaterialPhase::Gas;
    else if (Temperature_K >= MeltingPoint_K)
        Phase = EMaterialPhase::Liquid;
    else
        Phase = EMaterialPhase::Solid;
}
