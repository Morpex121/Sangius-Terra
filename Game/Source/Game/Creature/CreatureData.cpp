#include "CreatureData.h"

const TArray<UCreatureDefinition*>& UCreatureDefinition::GetCanonicalDefinitions()
{
    static TArray<UCreatureDefinition*> Definitions;
    if (Definitions.Num() == 0)
    {
        const TArray<FName> CanonicalIds = {
            FName(TEXT("BlightbloomDevourer")),
            FName(TEXT("HedonisticSymbiote")),
            FName(TEXT("Carniflora")),
            FName(TEXT("OssuaryScorpion")),
            FName(TEXT("Yearner")),
            FName(TEXT("RunicPlagueCarrier")),
            FName(TEXT("EchoOfTheSilentOne")),
            FName(TEXT("GroveWarden")),
            FName(TEXT("ChronovoreSandworm")),
            FName(TEXT("GolemOfAForgottenAge")),
            FName(TEXT("WanderingShard"))
        };

        for (const FName CreatureId : CanonicalIds)
        {
            UCreatureDefinition* Definition = NewObject<UCreatureDefinition>(GetTransientPackage());
            Definition->CreatureId = CreatureId;
            if (CreatureId == FName(TEXT("BlightbloomDevourer")))
            {
                // Canon 9: killing the Devourer salts the earth (Soil -> SaltPanSoil).
                Definition->bEcologicalKeystone = true;
                Definition->EcologicalEffectOnDeath = FName(TEXT("SaltPanSoil"));
            }
            Definitions.Add(Definition);
        }
    }
    return Definitions;
}

// Creature definitions are data-only assets; runtime behavior belongs to creature actors/components.
