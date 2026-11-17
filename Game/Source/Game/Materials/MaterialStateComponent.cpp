#include "MaterialStateComponent.h"

UMaterialStateComponent::UMaterialStateComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

void UMaterialStateComponent::ApplyHeat(float DeltaKelvin)
{
    const float HeatCapacity = FMath::Max(Profile.HeatCapacity_JkgK, SMALL_NUMBER);
    const float MassKg = FMath::Max(Profile.Density_kgm3, SMALL_NUMBER);
    const float HeatJoules = DeltaKelvin * HeatCapacity * MassKg;
    Profile.InternalEnergy_J += HeatJoules;
    Profile.Temperature_K = FMath::Max(0.f, Profile.Temperature_K + HeatJoules / (HeatCapacity * MassKg));
    Profile.Phase = GetPhase();
}

void UMaterialStateComponent::UpdateThermal(float DeltaSeconds)
{
    if (DeltaSeconds <= 0.f)
        return;
    const float CoolingRate = DissipationCoefficient * Profile.GetEffectiveConductivity();
    const float TemperatureDifference = Profile.Temperature_K - AmbientTemperatureK;
    const float TemperatureDelta = -CoolingRate * TemperatureDifference * DeltaSeconds;
    Profile.Temperature_K = FMath::Max(0.f, Profile.Temperature_K + TemperatureDelta);
    Profile.Phase = GetPhase();
}

EMaterialPhase UMaterialStateComponent::GetPhase() const
{
    if (Profile.Temperature_K >= Profile.BoilingPoint_K)
        return EMaterialPhase::Gas;
    if (Profile.Temperature_K >= Profile.MeltingPoint_K)
        return EMaterialPhase::Liquid;
    return EMaterialPhase::Solid;
}

bool UMaterialStateComponent::ShouldFracture(float ThermalShock) const
{
    return ThermalShock > Profile.FractureThreshold;
}

float UMaterialStateComponent::GetMagicalConductivity() const
{
    return Profile.GetMagicalConductivity();
}
