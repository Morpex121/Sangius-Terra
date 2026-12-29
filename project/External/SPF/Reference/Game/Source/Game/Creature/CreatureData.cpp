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
                // Canon 9 / BESTIARY-CANON 2.1: distorted Life, stationary life-drainer.
                // Killing the Devourer salts the earth (Soil -> SaltPanSoil).
                Definition->DisplayName = FText::FromString(TEXT("Blightbloom Devourer"));
                Definition->Origin = ECreatureOrigin::Distorted;
                Definition->bEcologicalKeystone = true;
                Definition->EcologicalEffectOnDeath = FName(TEXT("SaltPanSoil"));
                // Resistance multipliers follow the CANON 5 convention (1 neutral, 0 block, negative absorbs):
                // fire nearly useless (charred shell), cold works, Life feeds the distorted creature.
                Definition->Resistance.Add(EElement::Fire, 0.1f);
                Definition->Resistance.Add(EElement::Ice, 1.5f);
                Definition->Resistance.Add(EElement::Life, -0.5f);
                FCreatureDrop Core;
                Core.MaterialId = FName(TEXT("VoidseedCore"));
                Core.Chance = 1.0f;
                Definition->Drops.Add(Core);
                FCreatureDrop Ichor;
                Ichor.MaterialId = FName(TEXT("VoidIchor"));
                Ichor.Chance = 0.5f;
                Definition->Drops.Add(Ichor);
            }
            else if (CreatureId == FName(TEXT("OssuaryScorpion")))
            {
                // BESTIARY-CANON 3.1: distorted Death; Order magic breaks the bonds between bones.
                Definition->DisplayName = FText::FromString(TEXT("Ossuary Scorpion"));
                Definition->Origin = ECreatureOrigin::Distorted;
                Definition->Resistance.Add(EElement::Death, -0.5f);
                Definition->Resistance.Add(EElement::Order, 1.5f);
                FCreatureDrop Bone;
                Bone.MaterialId = FName(TEXT("CryptBone"));
                Bone.Chance = 1.0f;
                Definition->Drops.Add(Bone);
            }
            else if (CreatureId == FName(TEXT("Yearner")))
            {
                // BESTIARY-CANON 3.2: does not fight; destroying the anchor body is the only path to peace.
                Definition->DisplayName = FText::FromString(TEXT("The Yearner"));
                Definition->Origin = ECreatureOrigin::Distorted;
                Definition->bUnkillable = true;
                Definition->Resistance.Add(EElement::Death, -0.5f);
                FCreatureDrop Ectoplasm;
                Ectoplasm.MaterialId = FName(TEXT("Ectoplasm"));
                Ectoplasm.Chance = 1.0f;
                Definition->Drops.Add(Ectoplasm);
            }
            Definitions.Add(Definition);
        }
    }
    return Definitions;
}

// Creature definitions are data-only assets; runtime behavior belongs to creature actors/components.
