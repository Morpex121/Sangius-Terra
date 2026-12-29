#pragma once
#include "CoreMinimal.h"
#include "Materials/MaterialProfile.h"
#include "Misc/EngineVersion.h"
#include "Misc/App.h"

#ifndef TERRA_R3_STAMP
#define TERRA_R3_STAMP "UNSTAMPED"
#endif
namespace TerraR3
{
    inline FString Identity()
    {
        return FString::Printf(TEXT("R3 %s %s UE %s"), TEXT(TERRA_R3_STAMP),
            LexToString(FApp::GetBuildConfiguration()), *FEngineVersion::Current().ToString());
    }

    // Only for new lab samples, before registration. Never hydrate a saved state here.
    inline bool PrepareBasin(FMaterialProfile& P, float Kg)
    {
        if (!FMath::IsFinite(Kg) || Kg <= SMALL_NUMBER || !FMath::IsFinite(P.Temperature_K) ||
            P.Temperature_K <= 0.f || !FMath::IsFinite(P.InternalEnergy_J) || P.InternalEnergy_J < 0.f ||
            P.MaterialName != FName(TEXT("Water")) ||
            P.MeltingPoint_K != TerraWaterCatalog::t_melt || P.BoilingPoint_K != TerraWaterCatalog::t_boil ||
            P.Density_kgm3 != TerraWaterCatalog::density ||
            P.SpecificHeatSolid_JkgK != TerraWaterCatalog::specific_heat_solid ||
            P.SpecificHeatLiquid_JkgK != TerraWaterCatalog::specific_heat_liquid ||
            P.SpecificHeatGas_JPerKgK != TerraWaterCatalog::specific_heat_gas ||
            P.LatentHeatFusion_JPerKg != TerraWaterCatalog::latent_fusion ||
            P.LatentHeatVaporization_JPerKg != TerraWaterCatalog::latent_vaporization) return false;
        FMaterialProfile Ready = P;
        const float H = Ready.EnthalpyJPerKgAtTemperature(Ready.Temperature_K) * Kg;
        if (!FMath::IsFinite(H) || H <= 0.f) return false;
        if (Ready.InternalEnergy_J > 0.f && !FMath::IsNearlyEqual(Ready.InternalEnergy_J,H,0.1f)) return false;
        Ready.AddHeatEnergy(0.f, Kg);
        if (!FMath::IsNearlyEqual(Ready.Temperature_K,P.Temperature_K,0.01f) ||
            !FMath::IsNearlyEqual(Ready.InternalEnergy_J,H,0.1f) ||
            !FMath::IsFinite(Ready.SolidFraction) || Ready.SolidFraction < 0.f || Ready.SolidFraction > 1.f) return false;
        P = Ready;
        return true;
    }
}
