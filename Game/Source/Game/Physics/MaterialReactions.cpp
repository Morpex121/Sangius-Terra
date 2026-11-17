#include "MaterialReactions.h"
#include "ChemTuning.h"

namespace
{
    bool HasNames(const FMaterialProfile& A, const FMaterialProfile& B, FName First, FName Second)
    {
        return (A.MaterialName == First && B.MaterialName == Second) ||
               (A.MaterialName == Second && B.MaterialName == First);
    }
}

namespace MaterialReactions
{
    void ApplyOxidation(FMaterialProfile& Material, float Temperature, float Entropy)
    {
        if ((Material.MaterialName == FName(TEXT("Iron")) || Material.MaterialName == FName(TEXT("Copper"))) &&
            Temperature > ChemTuning::MetalOxidationTemperatureK && Entropy > ChemTuning::MetalOxidationEntropyThreshold)
        {
            const float Previous = Material.OxidationLevel;
            Material.OxidationLevel = FMath::Clamp(Previous + ChemTuning::OxidationLevelStep, 0.f, 1.f);
            Material.ElectricalConductivity *= 1.f - (Material.OxidationLevel - Previous) * ChemTuning::OxidationConductivityLoss;
        }
    }

    bool ApplyContactReaction(FMaterialProfile& A, FMaterialProfile& B, float Temperature, float Entropy)
    {
        FMaterialReaction Reaction;
        if (!TryReact(A, B, Temperature, Entropy, Reaction)) return false;
        A.Temperature_K += Reaction.TemperatureDelta;
        B.Temperature_K += Reaction.TemperatureDelta;
        return true;
    }

    const TArray<FMaterialReaction>& GetTable()
    {
        static const TArray<FMaterialReaction> Table = {
            {EMaterialPhase::Solid, EMaterialPhase::Gas, ChemTuning::WoodIgnitionTemperatureK, 0.0f,
             FName(TEXT("Ash")), ChemTuning::WoodBurnTemperatureDelta, ChemTuning::WoodBurnEntropyDelta, true},
            {EMaterialPhase::Solid, EMaterialPhase::Liquid, ChemTuning::WaterFreezeTemperatureK, 0.0f,
             FName(TEXT("CrackedStone")), ChemTuning::StoneCrackTemperatureDelta, ChemTuning::StoneCrackEntropyDelta, false},
            {EMaterialPhase::Solid, EMaterialPhase::Plasma, 0.0f, 0.0f,
             FName(TEXT("MagnetizedMetal")), 0.0f, 0.0f, false}
        };
        return Table;
    }

    bool TryReact(const FMaterialProfile& A, const FMaterialProfile& B,
        float Temperature, float Entropy, FMaterialReaction& Out)
    {
        if (HasNames(A, B, FName(TEXT("Wood")), FName(TEXT("Air"))) &&
            Temperature >= ChemTuning::WoodIgnitionTemperatureK)
        {
            Out = GetTable()[0];
            return true;
        }
        if (HasNames(A, B, FName(TEXT("Stone")), FName(TEXT("Water"))) &&
            Temperature <= ChemTuning::WaterFreezeTemperatureK)
        {
            Out = GetTable()[1];
            return true;
        }
        if ((A.MaterialName == FName(TEXT("Iron")) || A.MaterialName == FName(TEXT("Copper"))) &&
            B.MaterialName == FName(TEXT("Lightning")))
        {
            Out = GetTable()[2];
            return true;
        }
        if (Entropy < 0.0f) return false;
        return false;
    }
}
