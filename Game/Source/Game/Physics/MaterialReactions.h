#pragma once

#include "Materials/MaterialProfile.h"

struct FMaterialReaction
{
    EMaterialPhase PhaseA = EMaterialPhase::Solid;
    EMaterialPhase PhaseB = EMaterialPhase::Solid;
    float MinTemperature_K = 0.0f;
    float MinEntropy = 0.0f;
    FName ProductMaterial = NAME_None;
    float TemperatureDelta = 0.0f;
    float EntropyDelta = 0.0f;
    bool bIsExothermic = false;
};

namespace MaterialReactions
{
    GAME_API bool ApplyContactReaction(FMaterialProfile& A, FMaterialProfile& B, float Temperature, float Entropy);
    GAME_API void ApplyOxidation(FMaterialProfile& Material, float Temperature, float Entropy);
    GAME_API const TArray<FMaterialReaction>& GetTable();
    GAME_API bool TryReact(const FMaterialProfile& A, const FMaterialProfile& B,
        float Temperature, float Entropy, FMaterialReaction& Out);
}
