#pragma once

#include "CoreMinimal.h"
#include "MaterialProfile.h"

// Простая таблица реакций между материалами
struct FMaterialReaction
{
    FName ProductMaterial;
    float TemperatureChange;
    float EnergyRelease;
};

namespace ReactionTable
{
    // Iron + высокая температура + наличие кислорода -> окисление
    inline bool TryOxidation(FMaterialProfile& Iron, float DeltaSeconds)
    {
        if (Iron.MaterialName != FName(TEXT("Iron"))) return false;
        if (Iron.Temperature_K < 600.f) return false;
        Iron.Temperature_K += 5.f * DeltaSeconds;
        Iron.InternalEnergy_J += 1000.f * DeltaSeconds;
        return true;
    }

    // Iron + Charge > 5 -> намагничивание
    inline bool TryMagnetization(FMaterialProfile& Iron, float StoredCharge)
    {
        if (Iron.MaterialName != FName(TEXT("Iron"))) return false;
        if (StoredCharge < 5.f) return false;
        // TODO: добавить флаг IsMagnetized в FMaterialProfile в будущем
        return true;
    }
}
