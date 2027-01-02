#pragma once

#include "Materials/MaterialProfile.h"
#include "Materials/MaterialHeatDebitContract.h"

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
    // LOG-17/F2b: скорость = Arrhenius k(T) = A*exp(-Ea/(R*T)), интеграция
    // progress += k(T)*DeltaSeconds (bounded, не более одного события за вызов).
    // Тепло реакции добавляется через энтальпию (AddHeatEnergy) РОВНО один раз
    // на потреблённую массу, Temperature_K/Phase/InternalEnergy_J согласованы.
    // DeltaSeconds обязателен: reaction-path fixed-step (1/60 s) или тик контактов.
    GAME_API bool ApplyContactReaction(FMaterialProfile& A, FMaterialProfile& B, float Temperature, float Entropy,
        float MassKgA, float MassKgB, float DeltaSeconds, float AirA=1.f, float AirB=1.f);
    // IMP2-01B: transactional overload (stable scope/sequence/generation key, optional revision guard).
    GAME_API MaterialHeatDebitContract::ECommitStatus ApplyContactReactionTxn(
        FMaterialProfile& A, FMaterialProfile& B, float Temperature, float Entropy,
        float MassKgA, float MassKgB, float DeltaSeconds,
        const MaterialHeatDebitContract::FTxnKey& Key, uint64_t ExpectedRevision = 0,
        bool bCheckRevision = false, float AirA = 1.f, float AirB = 1.f);
    GAME_API void ApplyOxidation(FMaterialProfile& Material, float Temperature, float Entropy, float DeltaSeconds);
    GAME_API const TArray<FMaterialReaction>& GetTable();
    GAME_API bool TryReact(const FMaterialProfile& A, const FMaterialProfile& B,
        float Temperature, float Entropy, FMaterialReaction& Out);
}
