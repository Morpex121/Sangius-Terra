#pragma once
#include "Runes/RunePhysicsComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "GameFramework/Actor.h"

namespace RuneChargeMaterial
{
    // Dimensionless contact k only. Keep the existing metal calibration at
    // copper (catalogue elec=100); never treat Spark units as coulombs.
    inline float Conductivity(const URunePhysicsComponent* Body)
    {
        const auto* Owner = Body->GetOwner();
        if (Owner)
        {
            if (const auto* State = Owner->FindComponentByClass<UMaterialStateComponent>())
            {
                if (!State->IsRegistered()) return 0.f;
                const float K = State->Profile.GetEffectiveConductivity();
                static const float CopperK = FRunePhysicsProfile::FromMaterial(EMaterialType::Metal,0.f).GetEffectiveConductivity();
                return K * (CopperK / 100.f);
            }
        }
        return Body->GetProfile().GetEffectiveConductivity();
    }

    inline void ArcHeat(URunePhysicsComponent* Body, float DeltaK)
    {
        if (auto* State = Body->GetOwner()->FindComponentByClass<UMaterialStateComponent>())
        {
            // Use the existing lightning heat calibration as a thermal pulse,
            // allowing latent heat to absorb it without a forced phase jump.
            auto& P = State->Profile;
            State->ApplyVolumetricHeatEnergy(State->GetMassKg()*P.GetSpecificHeatForPhase(P.Phase)*DeltaK);
            Body->ApplyContactHeatDelta(P.Temperature_K-Body->GetTemperature());
        }
        else Body->ApplyContactHeatDelta(DeltaK);
    }
}
